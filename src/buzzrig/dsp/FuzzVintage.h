#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace buzzrig {

// Fuzz "Vintage" core (stage 06). Host-free, JUCE-free, no allocation. One implementation for BuzzRig and satellites.
//
// Structure (identified from the Rabea X Colossus Fuzz Vintage sweeps, see iterations/06-vintage.md):
//   x -> pre high-pass (2nd order, corner and Q follow Fuzz) -> Fuzz gain 43...71 dB
//     -> 4x oversampling -> asymmetric hard-knee clipper (order 8) with a signal-driven bias -> 4x down
//     -> post: DC block, +1 dB low shelf, 1st-order low-pass 3.06 kHz, Bass shelf, Treble 4-section EQ -> Level.
// Clipping happens before the tone controls, so Bass/Treble/Level shape a signal of nearly constant amplitude
// (the reference limits to about -25 dBFS RMS for anything above -48 dBFS at the input).
//
// Latency: the 4x half-band oversampler, 4.49 samples at any rate. Reported as latencySamples() = 4; the dry
// path used by Bypass is delayed by the same amount so the crossfade is aligned.
class FuzzVintage {
public:
    struct Parameters {
        float fuzzPercent = 50.0f;  // 0 .. 100
        float bassDb = 0.0f;        // -12 .. +12 (full travel = reference Bass 0..100 %)
        float trebleDb = 0.0f;      // -12 .. +12 (full travel = reference Treble 0..100 %)
        float levelDb = 0.0f;       // -18 .. +18, 0 = reference Level 50 %
        bool bypass = false;
    };

    static constexpr int kLatencySamples = 4;
    static constexpr int kCtlStep = 16;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::clamp(sampleRate, 8000.0, 384000.0);
        designRate_ = 4.0 * sampleRate_;  // Pre/post filters run inside the 4x section, so the identification rate is kept
        smoothCoef_ = oneMinusExp(0.015, kCtlStep / sampleRate_);
        rampStep_ = static_cast<float>(1.0 / (0.015 * sampleRate_));
        envCoef_ = static_cast<float>(oneMinusExp(1.0 / (2.0 * std::numbers::pi * kEnvHz), 1.0 / (4.0 * sampleRate_)));
        dcCoef_ = static_cast<float>(oneMinusExp(1.0 / (2.0 * std::numbers::pi * 8.0), 1.0 / sampleRate_));
        buildFixedPost();
        buildFuzzTangents();
        setParameters(parameters_);
        reset();
    }

    void reset() noexcept {
        for (auto& c : ch_) { c = Channel{}; primeClipper(c); }
        fuzz_ = fuzzTarget_;
        bass_ = bassTarget_;
        treble_ = trebleTarget_;
        levelGain_ = levelGainTarget_;
        bypass_ = bypassTarget_;
        ctl_ = 0;
        coefValid_ = false;
        wetIdle_ = false;
        updateControl(true);
        gainCur_ = gainNext_ = gainTarget_;
        levelCur_ = levelNext_ = levelGain_;
        gainStep_ = levelStep_ = 0.0f;
    }

    void setParameters(const Parameters& in) noexcept {
        Parameters p = in;
        p.fuzzPercent = std::clamp(finite(p.fuzzPercent, 50.0f), 0.0f, 100.0f);
        p.bassDb = std::clamp(finite(p.bassDb, 0.0f), -12.0f, 12.0f);
        p.trebleDb = std::clamp(finite(p.trebleDb, 0.0f), -12.0f, 12.0f);
        p.levelDb = std::clamp(finite(p.levelDb, 0.0f), -18.0f, 18.0f);
        parameters_ = p;
        fuzzTarget_ = p.fuzzPercent * 0.01f;
        bassTarget_ = p.bassDb * (1.0f / 12.0f);                 // -1 .. 1
        trebleTarget_ = 0.5f + p.trebleDb * (1.0f / 24.0f);      // 0 .. 1, 0.5 = flat
        levelGainTarget_ = static_cast<float>(std::pow(10.0, p.levelDb / 20.0));
        bypassTarget_ = p.bypass ? 1.0f : 0.0f;
    }

    int latencySamples() const noexcept { return kLatencySamples; }

    // In place. right == nullptr processes one channel.
    void process(float* left, float* right, int numSamples) noexcept {
        const bool stereo = right != nullptr;
        for (int i = 0; i < numSamples; ++i) {
            if (ctl_ == 0) { updateControl(false); ctl_ = kCtlStep; }
            --ctl_;
            gainCur_ += gainStep_;
            levelCur_ += levelStep_;
            bypass_ = approach(bypass_, bypassTarget_, rampStep_);

            // +-16 (+24 dBFS) bounds the bias follower, so a stray huge sample cannot park it for seconds
            const float inL = std::clamp(finite(left[i], 0.0f), -16.0f, 16.0f);
            const float inR = stereo ? std::clamp(finite(right[i], 0.0f), -16.0f, 16.0f) : inL;
            if (bypass_ >= 1.0f) {
                // Fully bypassed: keep the aligned dry path only and hold the wet state at rest.
                const float dl = delayDry(ch_[0], inL);
                const float dr = stereo ? delayDry(ch_[1], inR) : dl;
                if (!wetIdle_) { resetWet(); wetIdle_ = true; }
                left[i] = dl;
                if (stereo) right[i] = dr;
                continue;
            }
            wetIdle_ = false;
            const float wl = wet(ch_[0], inL);
            const float wr = stereo ? wet(ch_[1], inR) : wl;
            const float dl = delayDry(ch_[0], inL);
            const float dr = stereo ? delayDry(ch_[1], inR) : dl;
            const float w = 1.0f - bypass_;
            left[i] = w >= 1.0f ? wl : dl + w * (wl - dl);
            if (stereo) right[i] = w >= 1.0f ? wr : dr + w * (wr - dr);
        }
    }

    // ----- analysis helpers used by the acceptance test (not called from the audio thread) -----
    struct Anchor { double gainDb, hpHz, hpQ; };
    static Anchor fuzzAnchor(int i) noexcept { return kFuzz[static_cast<std::size_t>(i)]; }

private:
    // ---------- identified constants (06-vintage fit, see iterations/06-vintage-fit.py) ----------
    static constexpr std::array<double, 5> kFuzzPos = {0.0, 0.25, 0.5, 0.75, 1.0};
    static constexpr std::array<Anchor, 5> kFuzz = {{
        {43.0227, 59.6065, 0.2261}, {45.6201, 70.8957, 0.2665}, {49.58223, 86.85302, 0.30965},
        {55.6791, 123.7233, 0.4396}, {70.4067, 298.5809, 0.5267}}};
    static constexpr double kKneeA = 0.65032198, kKneeW = 0.34270960;  // see knee comment below
    static constexpr double kInPos = 0.35147, kInRatio = 0.62363;      // input stage: levels (FS) of the +/- clip
    static constexpr double kClipPos = 0.16346;                        // main clipper, positive level (FS)
    static constexpr double kClipNegRatio = 1.43818;                   // negative level = ratio * positive
    static constexpr double kBiasStatic = -0.40051 * kClipPos;         // fixed offset ahead of the clipper
    static constexpr double kBiasEnv = 0.30335;                        // bias follows the rectified drive
    static constexpr double kQuadK = 0.37902;                          // small-signal even-order curvature (H2 of the reference, -54 dBc at -84 dBFS)
    static constexpr double kQuadS = 0.116;                            // ... which dies out above this drive so it does not touch the clipped waveform
    static constexpr double kEnvHz = 4.36079;                     // envelope corner of the bias follower
    static constexpr double kPostLpHz = 3105.56454;               // 1st-order post low-pass
    static constexpr double kPostShelfHz = 399.97231;             // fixed low shelf
    static constexpr double kPostShelfDb = 1.34837;
    static constexpr double kOutputDb = -12.09248;              // calibration so Level 0 dB = reference Level 50 %
    static constexpr double kBassCentreHz = 114.57;             // geometric mean of the Bass pole/zero pair
    static constexpr double kBassRatio = 3.0740;               // pole/zero spread at full travel: 37.3 Hz .. 352 Hz
    // Treble: LS 320 Hz (Q .7), bell 546 Hz (Q .30), HS 2282 Hz (Q .7), bell 4220 Hz (Q .349); gains (dB) at
    // knob positions 0, 0.25, 0.5 (all zero), 0.75, 1, piecewise linear in between.
    static constexpr std::array<double, 4> kTrebleHz = {320.0045, 545.997, 2282.014, 4220.470};
    static constexpr std::array<double, 4> kTrebleQ = {0.7, 0.30039, 0.7, 0.34871};
    static constexpr std::array<std::array<double, 4>, 5> kTrebleDb = {{
        {3.3720, -0.6758, 12.2010, -12.7661},
        {1.3807, -0.6910, 4.4799, -5.5739},
        {0.0, 0.0, 0.0, 0.0},
        {-0.2098, 1.8259, 0.3794, 2.4987},
        {0.2809, 4.3369, 4.4904, 2.4314}}};

    struct Biquad {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };
    struct BiquadState { double z1 = 0, z2 = 0; };
    struct OnePole { double b0 = 1, b1 = 0, a1 = 0; };
    struct OnePoleState { double z1 = 0; };

    // 4x polyphase half-band oversampler, coefficients identical to Oversampler4x (BuzzRigEffects.h).
    struct Over4x {
        static constexpr std::array<float, 3> kS1A0 = {0.045362164f, 0.337149688f, 0.708064136f};
        static constexpr std::array<float, 3> kS1A1 = {0.168087481f, 0.522377854f, 0.897445591f};
        static constexpr std::array<float, 2> kS2A0 = {0.046348300f, 0.411986516f};
        static constexpr std::array<float, 2> kS2A1 = {0.183358170f, 0.757790031f};
        std::array<float, 3> up1B0{}, up1B1{}, dn1B0{}, dn1B1{};
        std::array<float, 2> up2B0{}, up2B1{}, dn2B0{}, dn2B1{};
        template <std::size_t N>
        static float chain(std::array<float, N>& st, const std::array<float, N>& coef, float x) noexcept {
            float y = x;
            for (std::size_t i = 0; i < N; ++i) {
                const float w = y - coef[i] * st[i];
                y = coef[i] * w + st[i];
                st[i] = w;
            }
            return y;
        }
        void up(float x, float& s0, float& s1, float& s2, float& s3) noexcept {
            const float a = chain(up1B0, kS1A0, x), b = chain(up1B1, kS1A1, x);
            s0 = chain(up2B0, kS2A0, a); s1 = chain(up2B1, kS2A1, a);
            s2 = chain(up2B0, kS2A0, b); s3 = chain(up2B1, kS2A1, b);
        }
        float down(float c0, float c1, float c2, float c3) noexcept {
            const float r0 = 0.5f * (chain(dn2B0, kS2A0, c1) + chain(dn2B1, kS2A1, c0));
            const float r1 = 0.5f * (chain(dn2B0, kS2A0, c3) + chain(dn2B1, kS2A1, c2));
            return 0.5f * (chain(dn1B0, kS1A0, r1) + chain(dn1B1, kS1A1, r0));
        }
    };

    struct Adaa { double x1 = 0.0, f1 = 0.0; };
    static constexpr int kDryLen = 8;
    struct Channel {
        Adaa ad, adIn;
        BiquadState hp;
        float env = 0.0f;
        Over4x os;
        float dc = 0.0f;
        OnePoleState shelf, lp, bass;
        std::array<BiquadState, 4> tre{};
        std::array<float, kDryLen> dry{};
        int dryPos = 0;
    };

    static double oneMinusExp(double tau, double dt) noexcept { return 1.0 - std::exp(-dt / tau); }
    static float finite(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
    static float approach(float v, float target, float step) noexcept {
        if (v < target) return std::min(target, v + step);
        return std::max(target, v - step);
    }

    // Unit knee, odd: phi(v) and its even antiderivative G(v) = integral_0^v phi.
    static double kneePhi(double v) noexcept {
        const double m = std::abs(v);
        double y;
        if (m <= kKneeA) y = m;
        else if (m <= kKneeA + 2.0 * kKneeW) { const double t = m - kKneeA; y = m - t * t / (4.0 * kKneeW); }
        else y = kKneeA + kKneeW;
        return v < 0.0 ? -y : y;
    }
    static double kneeG(double v) noexcept {
        const double m = std::abs(v);
        constexpr double a = kKneeA, w = kKneeW, c = kKneeA + kKneeW;
        if (m <= a) return 0.5 * m * m;
        const double t = m - a;
        if (t <= 2.0 * w) return 0.5 * a * a + a * t + 0.5 * t * t - t * t * t / (12.0 * w);
        constexpr double g2 = 0.5 * a * a + 2.0 * a * w + 2.0 * w * w - 8.0 * w * w * w / (12.0 * w);
        return g2 + c * (m - a - 2.0 * w);
    }
    // Clipper with different positive/negative levels, value and antiderivative.
    static double asymPhi(double u, double ap, double an) noexcept {
        return u >= 0.0 ? ap * kneePhi(u / ap) : an * kneePhi(u / an);
    }
    static double asymF(double u, double ap, double an) noexcept {
        return u >= 0.0 ? ap * ap * kneeG(u / ap) : an * an * kneeG(u / an);
    }
    // First-order antiderivative anti-aliasing: mean of phi over the step [x1, x] = (F(x) - F(x1)) / (x - x1).
    static double adaa(Adaa& s, double x, double ap, double an) noexcept {
        const double f = asymF(x, ap, an), dx = x - s.x1;
        const double y = std::abs(dx) < 1e-6 ? asymPhi(0.5 * (x + s.x1), ap, an) : (f - s.f1) / dx;
        s.x1 = x; s.f1 = f;
        return y;
    }

    // 1st-order section (u + zero)/(u + pole) with u = (1-z^-1)/(1+z^-1); zero/pole are tan(pi f / fs) values.
    static OnePole shelfSection(double zeroK, double poleK) noexcept {
        const double a0 = 1.0 + poleK;
        return {(1.0 + zeroK) / a0, (zeroK - 1.0) / a0, (poleK - 1.0) / a0};
    }
    double warp(double hz) const noexcept {
        return std::tan(std::numbers::pi * std::min(hz, 0.45 * designRate_) / designRate_);
    }
    static float run1(const OnePole& c, OnePoleState& s, float x) noexcept {
        const double y = c.b0 * x + s.z1;
        s.z1 = c.b1 * x - c.a1 * y;
        return static_cast<float>(y);
    }
    static float run2(const Biquad& c, BiquadState& s, float x) noexcept {
        const double y = c.b0 * x + s.z1;
        s.z1 = c.b1 * x - c.a1 * y + s.z2;
        s.z2 = c.b2 * x - c.a2 * y;
        return static_cast<float>(y);
    }

    Biquad rbj(char kind, double hz, double q, double gainDb, double rate) const noexcept {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * std::numbers::pi * std::min(hz, 0.45 * rate) / rate;
        const double c = std::cos(w), al = std::sin(w) / (2.0 * q), r = 2.0 * std::sqrt(A) * al;
        double b0, b1, b2, a0, a1, a2;
        if (kind == 'p') {  // peaking
            b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A;
        } else if (kind == 'l') {  // low shelf
            b0 = A * ((A + 1) - (A - 1) * c + r); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - r);
            a0 = (A + 1) + (A - 1) * c + r; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - r;
        } else if (kind == 'h') {  // high shelf
            b0 = A * ((A + 1) + (A - 1) * c + r); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - r);
            a0 = (A + 1) - (A - 1) * c + r; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - r;
        } else {  // high pass
            b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al;
        }
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }

    void buildFixedPost() noexcept {
        const double k = warp(kPostShelfHz);
        shelfCoef_ = shelfSection(k * std::pow(10.0, kPostShelfDb / 20.0), k);
        const double kl = warp(kPostLpHz);
        lpCoef_ = {kl / (1.0 + kl), kl / (1.0 + kl), (kl - 1.0) / (1.0 + kl)};
        outputGain_ = static_cast<float>(std::pow(10.0, kOutputDb / 20.0));
        clipRest_ = asymPhi(kBiasStatic, kClipPos, kClipPos * kClipNegRatio);  // clipper output for silence: removed so silence in = exact silence out
    }

    // Monotone cubic Hermite (Fritsch-Carlson) through the five Fuzz anchors for gain (dB), ln(hp Hz) and Q.
    void buildFuzzTangents() noexcept {
        for (int k = 0; k < 3; ++k) {
            std::array<double, 5> y{};
            for (int i = 0; i < 5; ++i) y[static_cast<std::size_t>(i)] = fuzzValue(i, k);
            std::array<double, 4> d{};
            for (int i = 0; i < 4; ++i) d[static_cast<std::size_t>(i)] = (y[static_cast<std::size_t>(i + 1)] - y[static_cast<std::size_t>(i)]) / 0.25;
            auto& m = tang_[static_cast<std::size_t>(k)];
            m[0] = d[0]; m[4] = d[3];
            for (int i = 1; i < 4; ++i) {
                const double a = d[static_cast<std::size_t>(i - 1)], b = d[static_cast<std::size_t>(i)];
                m[static_cast<std::size_t>(i)] = (a * b <= 0.0) ? 0.0 : 2.0 * a * b / (a + b);
            }
            for (int i = 0; i < 4; ++i) {  // Fritsch-Carlson limiter
                const double di = d[static_cast<std::size_t>(i)];
                if (di == 0.0) { m[static_cast<std::size_t>(i)] = m[static_cast<std::size_t>(i + 1)] = 0.0; continue; }
                const double a = m[static_cast<std::size_t>(i)] / di, b = m[static_cast<std::size_t>(i + 1)] / di, s = a * a + b * b;
                if (s > 9.0) { const double t = 3.0 / std::sqrt(s); m[static_cast<std::size_t>(i)] = t * a * di; m[static_cast<std::size_t>(i + 1)] = t * b * di; }
            }
        }
    }
    static double fuzzValue(int i, int k) noexcept {
        const auto& a = kFuzz[static_cast<std::size_t>(i)];
        return k == 0 ? a.gainDb : (k == 1 ? std::log(a.hpHz) : a.hpQ);
    }
    double fuzzInterp(double x, int k) const noexcept {
        x = std::clamp(x, 0.0, 1.0);
        const int i = std::min(3, static_cast<int>(x * 4.0));
        const double h = 0.25, t = (x - i * h) / h, t2 = t * t, t3 = t2 * t;
        const auto& m = tang_[static_cast<std::size_t>(k)];
        const double y0 = fuzzValue(i, k), y1 = fuzzValue(i + 1, k);
        return (2 * t3 - 3 * t2 + 1) * y0 + (t3 - 2 * t2 + t) * h * m[static_cast<std::size_t>(i)]
             + (-2 * t3 + 3 * t2) * y1 + (t3 - t2) * h * m[static_cast<std::size_t>(i + 1)];
    }

    void updateControl(bool jump) noexcept {
        const float c = jump ? 1.0f : smoothCoef_;
        fuzz_ += c * (fuzzTarget_ - fuzz_);
        bass_ += c * (bassTarget_ - bass_);
        treble_ += c * (trebleTarget_ - treble_);
        levelGain_ += c * (levelGainTarget_ - levelGain_);
        if (std::abs(fuzz_ - fuzzTarget_) < 1e-5f) fuzz_ = fuzzTarget_;
        if (std::abs(bass_ - bassTarget_) < 1e-5f) bass_ = bassTarget_;
        if (std::abs(treble_ - trebleTarget_) < 1e-5f) treble_ = trebleTarget_;
        if (std::abs(levelGain_ - levelGainTarget_) < 1e-6f * levelGainTarget_) levelGain_ = levelGainTarget_;

        if (!coefValid_ || fuzz_ != lastFuzz_) {
            lastFuzz_ = fuzz_;
            const double gainDb = fuzzInterp(fuzz_, 0);
            hpCoef_ = rbj('x', std::exp(fuzzInterp(fuzz_, 1)), std::max(0.1, fuzzInterp(fuzz_, 2)), 0.0, designRate_);
            gainTarget_ = static_cast<float>(std::pow(10.0, gainDb / 20.0));
        }
        if (!coefValid_ || bass_ != lastBass_) {
            lastBass_ = bass_;
            const double z = kBassCentreHz * std::pow(kBassRatio, static_cast<double>(bass_));    // knob down: zero low, pole high = cut
            const double p = kBassCentreHz * std::pow(kBassRatio, -static_cast<double>(bass_));
            bassCoef_ = shelfSection(warp(z), warp(p));
        }
        if (!coefValid_ || treble_ != lastTreble_) {
            lastTreble_ = treble_;
            const double pos = std::clamp(static_cast<double>(treble_), 0.0, 1.0);
            const int seg = std::min(3, static_cast<int>(pos * 4.0));
            const double t = pos * 4.0 - seg;
            const char kinds[4] = {'l', 'p', 'h', 'p'};
            for (std::size_t s = 0; s < 4; ++s) {
                const double g = kTrebleDb[static_cast<std::size_t>(seg)][s] * (1.0 - t) + kTrebleDb[static_cast<std::size_t>(seg + 1)][s] * t;
                trebleCoef_[s] = rbj(kinds[s], kTrebleHz[s], kTrebleQ[s], g, designRate_);
            }
        }
        coefValid_ = true;
        // Linear ramps over the next control period; the very first update jumps.
        const float steps = static_cast<float>(kCtlStep);
        gainNext_ = gainTarget_;
        levelNext_ = levelGain_;
        if (jump) { gainCur_ = gainNext_; levelCur_ = levelNext_; gainStep_ = levelStep_ = 0.0f; }
        else {
            gainStep_ = (gainNext_ - gainCur_) / steps;
            levelStep_ = (levelNext_ - levelCur_) / steps;
        }
    }

    float delayDry(Channel& c, float x) noexcept {
        const float out = c.dry[static_cast<std::size_t>((c.dryPos + kDryLen - kLatencySamples) % kDryLen)];
        c.dry[static_cast<std::size_t>(c.dryPos)] = x;
        c.dryPos = (c.dryPos + 1) % kDryLen;
        return out;
    }

    float wet(Channel& c, float x) noexcept {
        float s[4];
        c.os.up(x, s[0], s[1], s[2], s[3]);
        for (float& v : s) {
            // input stage (asymmetric, antialiased), pre high-pass and Fuzz gain, all at the 4x rate
            const double xi = adaa(c.adIn, static_cast<double>(v), kInPos, kInPos * kInRatio);
            const float u = run2(hpCoef_, c.hp, static_cast<float>(xi)) * gainCur_;
            c.env += envCoef_ * (std::abs(u) - c.env);
            const double ud = static_cast<double>(u), r = ud / kQuadS;
            const double arg = ud + kBiasStatic + kBiasEnv * static_cast<double>(c.env) + kQuadK * ud * ud / (1.0 + r * r);
            float y = static_cast<float>(adaa(c.ad, arg, kClipPos, kClipPos * kClipNegRatio) - clipRest_);
            // Tone network at the 4x rate: its warping then stays out of the audible band.
            y = run1(shelfCoef_, c.shelf, y);
            y = run1(lpCoef_, c.lp, y);
            y = run1(bassCoef_, c.bass, y);
            for (std::size_t i = 0; i < 4; ++i) y = run2(trebleCoef_[i], c.tre[i], y);
            v = y;
        }
        float y = c.os.down(s[0], s[1], s[2], s[3]);
        c.dc += dcCoef_ * (y - c.dc);
        y -= c.dc;
        return y * levelCur_ * outputGain_;
    }

    static void primeClipper(Channel& c) noexcept {  // ADAA memory at the silent operating point
        c.ad.x1 = kBiasStatic;
        c.ad.f1 = asymF(kBiasStatic, kClipPos, kClipPos * kClipNegRatio);
        c.adIn = {};
    }

    void resetWet() noexcept {
        for (auto& c : ch_) {
            c.hp = {}; c.env = 0.0f; c.os = {}; c.dc = 0.0f; c.shelf = {}; c.lp = {}; c.bass = {}; c.tre = {};
            primeClipper(c);
        }
    }

    Parameters parameters_{};
    double sampleRate_ = 48000.0, designRate_ = 192000.0;
    double clipRest_ = 0.0;
    float smoothCoef_ = 0.0f, rampStep_ = 0.0f, envCoef_ = 0.0f, dcCoef_ = 0.0f, outputGain_ = 1.0f;
    float fuzzTarget_ = 0.5f, bassTarget_ = 0.0f, trebleTarget_ = 0.5f, levelGainTarget_ = 1.0f, bypassTarget_ = 0.0f;
    float fuzz_ = 0.5f, bass_ = 0.0f, treble_ = 0.5f, levelGain_ = 1.0f, bypass_ = 0.0f;
    float lastFuzz_ = -1.0f, lastBass_ = -2.0f, lastTreble_ = -1.0f;
    float gainTarget_ = 1.0f, gainCur_ = 1.0f, gainNext_ = 1.0f, gainStep_ = 0.0f;
    float levelCur_ = 1.0f, levelNext_ = 1.0f, levelStep_ = 0.0f;
    int ctl_ = 0;
    bool coefValid_ = false;
    bool wetIdle_ = false;
    Biquad hpCoef_{};
    OnePole shelfCoef_{}, lpCoef_{}, bassCoef_{};
    std::array<Biquad, 4> trebleCoef_{};
    std::array<std::array<double, 5>, 3> tang_{};
    std::array<Channel, 2> ch_{};
};

}  // namespace buzzrig
