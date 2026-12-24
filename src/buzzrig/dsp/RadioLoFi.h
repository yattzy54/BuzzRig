#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace buzzrig {

// Radio / Lo-Fi core (stage 15). Chain per channel:
//   HPF (3rd-order Butterworth, 18 dB/oct) -> saturation (ADAA, 3 colours) -> LPF (3rd-order)
//   -> optional Mono (L+R)/2, wet only -> texture noise -> linear Dry/Wet.
// No host or JUCE dependencies, no allocation, zero latency (minimum-phase IIR).
// The wrapper owns parameter IDs and the card; this core takes physical units.
class RadioLoFi {
public:
    enum class Mode { tube = 0, transistor = 1, telephone = 2 };
    enum class Noise { off = 0, low = 1, high = 2 };

    static constexpr const char* kModeKeys[3] = {"tube", "transistor", "telephone"};
    static constexpr const char* kNoiseKeys[3] = {"off", "low", "high"};

    struct Parameters {
        float lowCutHz = 420.0f;     // 80 .. 1500
        float highCutHz = 2800.0f;   // 1000 .. 8000
        float drivePercent = 38.0f;  // 0 .. 100, exactly linear at 0
        Mode mode = Mode::telephone;
        bool mono = true;
        Noise noise = Noise::off;
        float mixPercent = 100.0f;   // 0 .. 100, linear
        bool bypass = false;
    };

    static constexpr float kMinHighOverLow = 1.1f;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::clamp(sampleRate, 8000.0, 384000.0);
        smoothCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (0.015 * sampleRate_)));
        ctlCoef_ = static_cast<float>(1.0 - std::exp(-static_cast<double>(kCtlStep) / (0.015 * sampleRate_)));
        rampStep_ = static_cast<float>(1.0 / (0.015 * sampleRate_));
        modeFadeStep_ = static_cast<float>(1.0 / (0.010 * sampleRate_));
        dcCoef_ = static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * 10.0 / (2.0 * sampleRate_)));
        crackleDecay_ = static_cast<float>(std::exp(-1.0 / (0.0004 * sampleRate_)));
        setParameters(parameters_);
        reset();
    }

    void reset() noexcept {
        for (auto& c : ch_) c = Channel{};
        lowLog_ = lowLogTarget_;
        highLog_ = highLogTarget_;
        pre_ = preTarget_;
        gain_ = gainTarget_;
        blend_ = blendTarget_;
        mix_ = mixTarget_;
        bypass_ = bypassTarget_;
        noiseGain_ = noiseTarget_;
        modeOld_ = modeNew_ = mode_;
        modeFade_ = 1.0f;
        gainOld_ = gain_;
        ctl_ = 0;
        noiseRng_ = {0x1234abcdu, 0x9e3779b9u};
        lastU_ = {0.0, 0.0};
        primeShapers();  // F(0) != 0 for the Tube colour; a stale zero would spike the first sample
    }

    // Snapshot of physical values. Safe to call every block; changes are smoothed (15 ms, cutoffs in log domain).
    void setParameters(const Parameters& in) noexcept {
        Parameters p = in;
        p.lowCutHz = std::clamp(finite(p.lowCutHz, 420.0f), 80.0f, 1500.0f);
        p.highCutHz = std::clamp(finite(p.highCutHz, 2800.0f), 1000.0f, 8000.0f);
        p.drivePercent = std::clamp(finite(p.drivePercent, 38.0f), 0.0f, 100.0f);
        p.mixPercent = std::clamp(finite(p.mixPercent, 100.0f), 0.0f, 100.0f);
        const bool modeChanged = p.mode != parameters_.mode;
        parameters_ = p;

        const double nyq = 0.45 * sampleRate_;
        const double low = std::min<double>(p.lowCutHz, 0.2 * sampleRate_);
        double high = std::max<double>(p.highCutHz, static_cast<double>(kMinHighOverLow) * low);
        high = std::min(high, nyq);
        effectiveHigh_ = static_cast<float>(high);
        highLimited_ = high > static_cast<double>(p.highCutHz) + 0.5;
        lowLogTarget_ = static_cast<float>(std::log(low));
        highLogTarget_ = static_cast<float>(std::log(high));

        const double d = p.drivePercent * 0.01;
        preTarget_ = static_cast<float>(std::pow(10.0, 30.0 * d / 20.0));
        blendTarget_ = static_cast<float>(std::min(1.0, d * 10.0));
        if (p.mode != compMode_ || p.drivePercent != compDrive_) {  // 64 tanh/atan evaluations: only on change
            compMode_ = p.mode;
            compDrive_ = p.drivePercent;
            gainTarget_ = static_cast<float>(compensation(p.mode, preTarget_));
        }
        if (modeChanged) {
            modeOld_ = modeNew_;  // a change during a fade drops the older branch
            gainOld_ = gain_;
            modeNew_ = p.mode;
            modeFade_ = 0.0f;
            primeShapers();
        }
        mode_ = p.mode;
        mixTarget_ = p.mixPercent * 0.01f;
        bypassTarget_ = p.bypass ? 1.0f : 0.0f;
        noiseTarget_ = (p.bypass || p.noise == Noise::off) ? 0.0f : (p.noise == Noise::low ? 1.0f : 2.0f);
    }

    // UI indication: the high cut actually used after the 1.1 x low_cut limit (and Nyquist guard).
    float effectiveHighCutHz() const noexcept { return effectiveHigh_; }
    bool highCutLimited() const noexcept { return highLimited_; }
    int latencySamples() const noexcept { return 0; }

    // For the screen (16-creative-live), from the knobs alone. Not for the audio thread.
    // The static curve of the saturation with its level make-up (without the DC blocker).
    static double saturationCurve(Mode mode, float drivePercent, double x) noexcept {
        const double d = std::clamp(finite(drivePercent, 38.0f), 0.0f, 100.0f) * 0.01;
        const double blend = std::min(1.0, d * 10.0);
        if (blend <= 0.0) return x;
        const double pre = std::pow(10.0, 30.0 * d / 20.0);
        return x + blend * (compensation(mode, pre) * shape(mode, pre * x) - x);
    }
    // Magnitude of low cut and high cut together at `hz`, the corners limited as setParameters() limits them.
    static double bandMagnitude(double hz, float lowCutHz, float highCutHz, double sampleRate) noexcept {
        const double sr = std::clamp(sampleRate, 8000.0, 384000.0);
        const double low = std::min<double>(std::clamp(finite(lowCutHz, 420.0f), 80.0f, 1500.0f), 0.2 * sr);
        double high = std::max<double>(std::clamp(finite(highCutHz, 2800.0f), 1000.0f, 8000.0f),
                                       static_cast<double>(kMinHighOverLow) * low);
        high = std::min(high, 0.45 * sr);
        const double w = std::tan(std::numbers::pi * std::clamp(hz, 0.0, 0.4999 * sr) / sr);
        const double hp = std::pow(w / std::tan(std::numbers::pi * low / sr), 3.0);
        const double lp = std::pow(w / std::tan(std::numbers::pi * high / sr), 3.0);
        return hp / std::sqrt(1.0 + hp * hp) / std::sqrt(1.0 + lp * lp);
    }

    // In place. right == nullptr processes one channel (dual-mono input, mono output).
    void process(float* left, float* right, int numSamples) noexcept {
        const bool stereo = right != nullptr;
        for (int i = 0; i < numSamples; ++i) {
            if (ctl_ == 0) { updateControl(); ctl_ = kCtlStep; }
            --ctl_;
            pre_ = glide(pre_, preTarget_);
            gain_ = glide(gain_, gainTarget_);
            blend_ += smoothCoef_ * (blendTarget_ - blend_);
            mix_ = snap(mix_ + smoothCoef_ * (mixTarget_ - mix_), mixTarget_);
            bypass_ = approach(bypass_, bypassTarget_, rampStep_);
            noiseGain_ += smoothCoef_ * (noiseTarget_ - noiseGain_);
            if (noiseTarget_ == 0.0f && noiseGain_ < 1e-6f) noiseGain_ = 0.0f;
            if (modeFade_ < 1.0f) modeFade_ = std::min(1.0f, modeFade_ + modeFadeStep_);

            const float dryL = finite(left[i], 0.0f);
            const float dryR = stereo ? finite(right[i], 0.0f) : dryL;
            float wl = wetPath(ch_[0], dryL, 0);
            float wr = stereo ? wetPath(ch_[1], dryR, 1) : wl;
            if (parameters_.mono) { wl = wr = 0.5f * (wl + wr); }
            if (noiseGain_ > 0.0f) {
                const float nl = noiseSample(0);
                const float nr = (parameters_.mono || !stereo) ? nl : noiseSample(1);
                wl += noiseGain_ * nl;
                wr += noiseGain_ * nr;
            } else {
                // keep generators and their filters running deterministically only while audible
            }
            const float w = mix_ * (1.0f - bypass_);
            if (w <= 0.0f) { left[i] = dryL; if (stereo) right[i] = dryR; }
            else if (w >= 1.0f) { left[i] = wl; if (stereo) right[i] = wr; }
            else {
                left[i] = dryL + w * (wl - dryL);
                if (stereo) right[i] = dryR + w * (wr - dryR);
            }
        }
    }

private:
    static constexpr int kCtlStep = 16;

    struct Biquad3 {  // TPT 1-pole + SVF (Q = 1) = 3rd-order Butterworth building blocks
        float s1 = 0.0f, ic1 = 0.0f, ic2 = 0.0f;
    };
    // 2x polyphase half-band allpass oversampler: same coefficients as Oversampler2x / Oversampler4x stage 1
    // (BuzzRigEffects.h: M=6, passband flat to 0.42 fs, stopband -94.9 dB). Kept local so this core stays JUCE-free.
    struct HalfBand2x {
        static constexpr std::array<float, 3> kA0 = {0.045362164f, 0.337149688f, 0.708064136f};
        static constexpr std::array<float, 3> kA1 = {0.168087481f, 0.522377854f, 0.897445591f};
        std::array<float, 3> up0{}, up1{}, dn0{}, dn1{};
        static float chain(std::array<float, 3>& st, const std::array<float, 3>& c, float x) noexcept {
            float y = x;
            for (std::size_t i = 0; i < 3; ++i) { const float w = y - c[i] * st[i]; y = c[i] * w + st[i]; st[i] = w; }
            return y;
        }
        void up(float x, float& s0, float& s1) noexcept { s0 = chain(up0, kA0, x); s1 = chain(up1, kA1, x); }
        float down(float c0, float c1) noexcept { return 0.5f * (chain(dn0, kA0, c1) + chain(dn1, kA1, c0)); }
    };
    struct AdaaState { double x1 = 0.0, f1 = 0.0; };
    struct Channel {
        Biquad3 hp, lp;
        HalfBand2x os;
        std::array<AdaaState, 3> adaa{};
        float dc = 0.0f;
        float noiseLp = 0.0f, noiseHp = 0.0f, crackle = 0.0f;
    };

    static float finite(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
    static float snap(float v, float target) noexcept { return std::abs(v - target) < 1e-7f ? target : v; }
    static float approach(float v, float target, float step) noexcept {
        if (v < target) return std::min(target, v + step);
        return std::max(target, v - step);
    }

    // Gains glide by ratio: the make-up gain falls about as fast as the pre gain rises. Linear glides let the level swell by up to
    // 5 dB when Drive jumps from 0 to 100 (15-radio-int).
    float glide(float v, float target) const noexcept {
        const float ratio = target / v;
        return std::abs(ratio - 1.0f) < 1e-5f ? target : v * std::exp(smoothCoef_ * std::log(ratio));
    }

    // ---- shapers ----------------------------------------------------------------
    // Telephone: carbon-mic style asymmetric hard limiter (even + odd harmonics, DC removed after).
    static constexpr double kTelHi = 0.35, kTelLo = 0.5;
    static double lnCosh(double x) noexcept {
        const double a = std::abs(x);
        return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
    }
    static double shape(Mode m, double x) noexcept {
        switch (m) {
            case Mode::tube: return std::tanh(x + 0.2) - std::tanh(0.2);
            case Mode::transistor: return (2.0 / std::numbers::pi) * std::atan(std::numbers::pi * 0.5 * x);
            default: return std::clamp(x, -kTelLo, kTelHi);
        }
    }
    static double shapeIntegral(Mode m, double x) noexcept {
        switch (m) {
            case Mode::tube: return lnCosh(x + 0.2) - std::tanh(0.2) * x;
            case Mode::transistor: {
                const double a = std::numbers::pi * 0.5;
                return (2.0 / std::numbers::pi) * (x * std::atan(a * x) - std::log1p(a * a * x * x) / (2.0 * a));
            }
            default: {
                if (x > kTelHi) return kTelHi * x - 0.5 * kTelHi * kTelHi;
                if (x < -kTelLo) return -kTelLo * x - 0.5 * kTelLo * kTelLo;
                return 0.5 * x * x;
            }
        }
    }
    // First-order antiderivative anti-aliasing.
    static double adaa(Mode m, AdaaState& s, double x) noexcept {
        const double f = shapeIntegral(m, x);
        const double dx = x - s.x1;
        const double y = std::abs(dx) > 1e-6 ? (f - s.f1) / dx : shape(m, 0.5 * (x + s.x1));
        s.x1 = x;
        s.f1 = f;
        return y;
    }
    // Output gain that makes the saturated branch match the input RMS for a -18 dBFS sine.
    static double compensation(Mode m, double pre) noexcept {
        constexpr int n = 64;
        constexpr double amp = 0.125;
        double mean = 0.0;
        std::array<double, n> y{};
        for (int i = 0; i < n; ++i) {
            y[i] = shape(m, pre * amp * std::sin(2.0 * std::numbers::pi * i / n));
            mean += y[i] / n;
        }
        double e = 0.0;
        for (int i = 0; i < n; ++i) e += (y[i] - mean) * (y[i] - mean) / n;
        const double rmsOut = std::sqrt(e);
        const double rmsIn = amp / std::sqrt(2.0);
        return rmsOut > 1e-9 ? std::clamp(rmsIn / rmsOut, 0.02, 4.0) : 1.0;
    }
    void primeShapers() noexcept {
        for (int c = 0; c < 2; ++c)
            for (int m = 0; m < 3; ++m) {
                ch_[c].adaa[m].x1 = lastU_[c];
                ch_[c].adaa[m].f1 = shapeIntegral(static_cast<Mode>(m), lastU_[c]);
            }
    }

    // ---- filters ------------------------------------------------------------------
    struct Coeffs { float g1 = 0, G1 = 0, g2 = 0, a1 = 0, a2 = 0, a3 = 0; };
    static Coeffs makeCoeffs(double fc, double sr) noexcept {
        const double g = std::tan(std::numbers::pi * fc / sr);
        Coeffs c;
        c.g1 = static_cast<float>(g);
        c.G1 = static_cast<float>(g / (1.0 + g));
        const double a1 = 1.0 / (1.0 + g * (g + 1.0));  // Q = 1
        c.g2 = static_cast<float>(g);
        c.a1 = static_cast<float>(a1);
        c.a2 = static_cast<float>(g * a1);
        c.a3 = static_cast<float>(g * g * a1);
        return c;
    }
    void updateControl() noexcept {
        lowLog_ += ctlCoef_ * (lowLogTarget_ - lowLog_);
        highLog_ += ctlCoef_ * (highLogTarget_ - highLog_);
        hpC_ = makeCoeffs(std::exp(static_cast<double>(lowLog_)), sampleRate_);
        lpC_ = makeCoeffs(std::exp(static_cast<double>(highLog_)), sampleRate_);
    }
    static float highpass3(Biquad3& s, const Coeffs& c, float x) noexcept {
        const float v = (x - s.s1) * c.G1;
        const float lp1 = v + s.s1;
        s.s1 = lp1 + v;
        const float x1 = x - lp1;  // 1-pole HP
        const float v3 = x1 - s.ic2;
        const float v1 = c.a1 * s.ic1 + c.a2 * v3;
        const float v2 = s.ic2 + c.a2 * s.ic1 + c.a3 * v3;
        s.ic1 = 2.0f * v1 - s.ic1;
        s.ic2 = 2.0f * v2 - s.ic2;
        return x1 - v1 - v2;  // k = 1/Q = 1
    }
    static float lowpass3(Biquad3& s, const Coeffs& c, float x) noexcept {
        const float v = (x - s.s1) * c.G1;
        const float lp1 = v + s.s1;
        s.s1 = lp1 + v;
        const float v3 = lp1 - s.ic2;
        const float v1 = c.a1 * s.ic1 + c.a2 * v3;
        const float v2 = s.ic2 + c.a2 * s.ic1 + c.a3 * v3;
        s.ic1 = 2.0f * v1 - s.ic1;
        s.ic2 = 2.0f * v2 - s.ic2;
        return v2;
    }

    // Saturation sub-step at 2x rate (called twice per input sample).
    float satStep(Channel& c, float x, int idx) noexcept {
        const float b = blend_;
        if (b <= 0.0f) { lastU_[idx] = 0.0; return x; }
        const double u = static_cast<double>(pre_) * static_cast<double>(x);
        lastU_[idx] = u;
        double s = static_cast<double>(gain_) * adaa(modeNew_, c.adaa[static_cast<int>(modeNew_)], u);
        if (modeFade_ < 1.0f) {
            const double so = static_cast<double>(gainOld_) * adaa(modeOld_, c.adaa[static_cast<int>(modeOld_)], u);
            s = so + static_cast<double>(modeFade_) * (s - so);
        }
        float sat = static_cast<float>(s);
        c.dc += dcCoef_ * (sat - c.dc);  // DC from asymmetric colours (coefficient already for the 2x rate)
        sat -= c.dc;
        return x + b * (sat - x);
    }

    float wetPath(Channel& c, float x, int idx) noexcept {
        const float y = highpass3(c.hp, hpC_, x);
        // The oversampler always runs (linear path included) so the wet delay does not depend on Drive.
        float s0, s1;
        c.os.up(y, s0, s1);
        const float z0 = satStep(c, s0, idx);
        const float z1 = satStep(c, s1, idx);
        return lowpass3(c.lp, lpC_, c.os.down(z0, z1));
    }

    // ---- texture noise -----------------------------------------------------------------
    float noiseSample(int idx) noexcept {
        auto& r = noiseRng_[idx];
        auto next = [&r]() {
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            return static_cast<float>(r) * (1.0f / 4294967296.0f);
        };
        Channel& c = ch_[idx];
        const bool high = parameters_.noise == Noise::high;
        const float hiss = (next() * 2.0f - 1.0f) * 1.7320508f * (high ? kHissHigh : kHissLow);
        // Pink-ish, band-limited by the same corners as the signal.
        c.noiseLp += lpC_.G1 * (hiss - c.noiseLp);
        c.noiseHp += hpC_.G1 * (c.noiseLp - c.noiseHp);
        const float rate = high ? 22.0f : 6.0f;
        if (next() < rate / static_cast<float>(sampleRate_))
            c.crackle = (next() < 0.5f ? -1.0f : 1.0f) * (0.4f + 0.6f * next()) * (high ? kCrackHigh : kCrackLow);
        c.crackle *= crackleDecay_;
        return (c.noiseLp - c.noiseHp) + c.crackle;
    }

    static constexpr float kHissLow = 0.0016f;    // calibrated in 15-core (-66 dBFS class)
    static constexpr float kHissHigh = 0.0063f;
    static constexpr float kCrackLow = 0.008f;
    static constexpr float kCrackHigh = 0.032f;

    double sampleRate_ = 48000.0;
    Parameters parameters_{};
    float smoothCoef_ = 0.0f, ctlCoef_ = 0.0f, rampStep_ = 0.0f, modeFadeStep_ = 0.0f, dcCoef_ = 0.0f, crackleDecay_ = 0.0f;
    float lowLog_ = 0.0f, highLog_ = 0.0f, lowLogTarget_ = 0.0f, highLogTarget_ = 0.0f;
    float pre_ = 1.0f, preTarget_ = 1.0f, gain_ = 1.0f, gainTarget_ = 1.0f, gainOld_ = 1.0f;
    float blend_ = 0.0f, blendTarget_ = 0.0f, mix_ = 1.0f, mixTarget_ = 1.0f;
    float bypass_ = 0.0f, bypassTarget_ = 0.0f, noiseGain_ = 0.0f, noiseTarget_ = 0.0f;
    float effectiveHigh_ = 2800.0f;
    bool highLimited_ = false;
    Mode compMode_ = Mode::telephone;
    float compDrive_ = -1.0f;
    Mode mode_ = Mode::telephone, modeOld_ = Mode::telephone, modeNew_ = Mode::telephone;
    float modeFade_ = 1.0f;
    int ctl_ = 0;
    Coeffs hpC_{}, lpC_{};
    std::array<Channel, 2> ch_{};
    std::array<std::uint32_t, 2> noiseRng_{0x1234abcdu, 0x9e3779b9u};
    std::array<double, 2> lastU_{};
};

}  // namespace buzzrig
