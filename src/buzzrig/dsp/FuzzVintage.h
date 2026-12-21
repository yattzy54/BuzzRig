#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace buzzrig {

// Fuzz core, voicings Vintage and Modern (stage 06). Host-free, JUCE-free, no allocation. One implementation for BuzzRig and satellites.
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
    enum class Mode { Vintage = 0, Modern = 1 };
    struct Parameters {
        Mode mode = Mode::Vintage;  // changing it crossfades the two voicings over 15 ms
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
        for (std::size_t v = 0; v < 2; ++v) envCoef_[v] = static_cast<float>(oneMinusExp(1.0 / (2.0 * std::numbers::pi * voicing(v).envHz), 1.0 / (4.0 * sampleRate_)));
        dcCoef_ = static_cast<float>(oneMinusExp(1.0 / (2.0 * std::numbers::pi * 8.0), 1.0 / sampleRate_));
        for (std::size_t v = 0; v < 2; ++v) { buildFixedPost(v); buildFuzzTangents(v); }
        setParameters(parameters_);
        reset();
    }

    void reset() noexcept {
        for (auto& c : ch_) { c = Channel{}; for (std::size_t v = 0; v < 2; ++v) primeClipper(c.v[v], v); }
        mix_ = mixTarget_;
        modeIdle_[0] = modeIdle_[1] = false;
        fuzz_ = fuzzTarget_;
        bass_ = bassTarget_;
        treble_ = trebleTarget_;
        levelGain_ = levelGainTarget_;
        bypass_ = bypassTarget_;
        ctl_ = 0;
        coefValid_ = false;
        wetIdle_ = false;
        updateControl(true);
        for (auto& vc : vc_) { vc.gainCur = vc.gainNext = vc.gainTarget; vc.gainStep = 0.0f; }
        levelCur_ = levelNext_ = levelGain_;
        levelStep_ = 0.0f;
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
        mixTarget_ = p.mode == Mode::Modern ? 1.0f : 0.0f;
    }

    int latencySamples() const noexcept { return kLatencySamples; }

    // In place. right == nullptr processes one channel.
    void process(float* left, float* right, int numSamples) noexcept {
        const bool stereo = right != nullptr;
        for (int i = 0; i < numSamples; ++i) {
            if (ctl_ == 0) { updateControl(false); ctl_ = kCtlStep; }
            --ctl_;
            for (auto& vc : vc_) vc.gainCur += vc.gainStep;
            levelCur_ += levelStep_;
            bypass_ = approach(bypass_, bypassTarget_, rampStep_);
            mix_ = approach(mix_, mixTarget_, rampStep_);

            // +-16 (+24 dBFS) bounds the bias follower, so a stray huge sample cannot park it for seconds
            const float inL = std::clamp(finite(left[i], 0.0f), -16.0f, 16.0f);
            const float inR = stereo ? std::clamp(finite(right[i], 0.0f), -16.0f, 16.0f) : inL;
            if (bypass_ >= 1.0f) {
                // Fully bypassed: keep the aligned dry path only and hold the wet state at rest.
                const float dl = delayDry(ch_[0], inL);
                const float dr = stereo ? delayDry(ch_[1], inR) : dl;
                if (!wetIdle_) { resetWet(); wetIdle_ = true; modeIdle_[0] = modeIdle_[1] = true; }
                left[i] = dl;
                if (stereo) right[i] = dr;
                continue;
            }
            wetIdle_ = false;
            updateIdle();
            const float wl = wetMix(ch_[0], inL);
            const float wr = stereo ? wetMix(ch_[1], inR) : wl;
            const float dl = delayDry(ch_[0], inL);
            const float dr = stereo ? delayDry(ch_[1], inR) : dl;
            const float w = 1.0f - bypass_;
            left[i] = w >= 1.0f ? wl : dl + w * (wl - dl);
            if (stereo) right[i] = w >= 1.0f ? wr : dr + w * (wr - dr);
        }
    }

    // ----- analysis helpers used by the acceptance test (not called from the audio thread) -----
    struct Anchor { double gainDb, hpHz, hpQ; };
    static Anchor fuzzAnchor(int i, Mode m = Mode::Vintage) noexcept { return voicing(static_cast<std::size_t>(m)).fuzz[static_cast<std::size_t>(i)]; }

private:
    // ---------- identified constants ----------
    // One Voicing per mode. Vintage: 06-vintage-fit.py; Modern: 06-vintage-fit.py --modern (iterations/06-modern.md).
    // The knee shape is shared (kKneeA/kKneeW); everything else is per voicing.
    static constexpr double kKneeA = 0.65032198, kKneeW = 0.34270960;  // see knee comment below
    struct Voicing {
        std::array<Anchor, 5> fuzz;      // Fuzz anchors at 0/25/50/75/100 %: gain dB, pre-HP corner Hz, Q
        double inPos, inRatio;           // input stage: levels (FS) of the +/- clip
        double clipPos, clipNegRatio;    // main clipper: positive level (FS), negative = ratio * positive
        double biasStatic;               // fixed offset ahead of the clipper (fraction of clipPos)
        double biasEnv;                  // bias follows the rectified drive
        double quadK, quadS;             // small-signal even-order curvature, dies out above drive s
        double envHz;                    // envelope corner of the bias follower
        double postLpHz, postShelfHz, postShelfDb;
        double postLp2Hz;                // optional second post low-pass pole, 0 = off
        double outputDb;                 // calibration so Level 0 dB = reference Level 50 %
        double bassCentreHz, bassZeroRatio, bassPoleRatio;  // Bass: zero = centre*zr^b, pole = centre*pr^-b, b = -1..1
        std::array<double, 4> trebleHz, trebleQ;
        std::array<std::array<double, 4>, 5> trebleDb;  // section gains at knob 0/0.25/0.5/0.75/1, piecewise linear
    };
    // Treble sections: LS (Q .7), bell, HS (Q .7), bell.
    static constexpr Voicing kVintage = {
        {{{43.0227, 59.6065, 0.2261}, {45.6201, 70.8957, 0.2665}, {49.58223, 86.85302, 0.30965},
          {55.6791, 123.7233, 0.4396}, {70.4067, 298.5809, 0.5267}}},
        0.35147, 0.62363,
        0.16346, 1.43818,
        -0.40051 * 0.16346,
        0.30335,
        0.37902, 0.116,
        4.36079,
        3105.56454, 399.97231, 1.34837,
        0.0,
        -12.09248,
        114.57, 3.0740, 3.0740,
        {320.0045, 545.997, 2282.014, 4220.470}, {0.7, 0.30039, 0.7, 0.34871},
        {{{3.3720, -0.6758, 12.2010, -12.7661},
          {1.3807, -0.6910, 4.4799, -5.5739},
          {0.0, 0.0, 0.0, 0.0},
          {-0.2098, 1.8259, 0.3794, 2.4987},
          {0.2809, 4.3369, 4.4904, 2.4314}}}};
    // Modern: fitted with 06-vintage-fit.py --modern on 06-modern-ref.csv and 00e-modern-*.csv (iterations/06-modern.md).
    // Fuzz >= 25 % shares one pre-HP (the reference LF roll-off does not move), Fuzz 0 is nearly linear and unfiltered.
    static constexpr Voicing kModern = {
        {{{0.4863, 7.5131, 0.2808}, {30.7587, 60.80965, 0.17127}, {36.84162, 60.80965, 0.17127},
          {40.0377, 60.80965, 0.17127}, {41.8532, 60.80965, 0.17127}}},
        1.93247, 0.21193,
        0.33398, 0.20014,
        0.5771 * 0.33398,
        0.06658,
        0.16305, 0.7597,
        4.55447,
        2926.877, 60.55989, 2.11782,
        9242.56,
        -9.57487,
        135.0, 3.4, 3.4,   // fitted on the clipped state (-12 dBFS): the small-signal Bass is shallower, see iterations/06-modern.md
        {289.35, 790.03, 1433.27, 9153.89}, {0.7, 0.5165, 0.7, 2.1536},
        {{{-0.2258, -7.5898, -15.0, 7.2627},
          {-0.0714, -3.8509, -4.5975, 3.0152},
          {0.0, 0.0, 0.0, 0.0},
          {0.0611, 3.5226, 3.9048, -2.0513},
          {-0.1475, 6.4296, 12.4684, -3.1705}}}};

    static constexpr std::array<double, 5> kFuzzPos = {0.0, 0.25, 0.5, 0.75, 1.0};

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
    // Everything the wet signal of one voicing owns, per channel.
    struct VoiceState {
        Adaa ad, adIn;
        BiquadState hp;
        float env = 0.0f;
        Over4x os;
        float dc = 0.0f;
        OnePoleState shelf, lp, lp2, bass;
        std::array<BiquadState, 4> tre{};
    };
    struct Channel {
        std::array<VoiceState, 2> v{};
        std::array<float, kDryLen> dry{};
        int dryPos = 0;
    };
    // Coefficients and ramps of one voicing, shared by both channels.
    struct VoiceCoef {
        double clipRest = 0.0;
        float outputGain = 1.0f;
        float gainTarget = 1.0f, gainCur = 1.0f, gainNext = 1.0f, gainStep = 0.0f;
        Biquad hp{};
        OnePole shelf{}, lp{}, lp2{}, bass{};
        std::array<Biquad, 4> treble{};
        std::array<std::array<double, 5>, 3> tang{};
    };
    static constexpr const Voicing& voicing(std::size_t v) noexcept { return v == 0 ? kVintage : kModern; }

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

    void buildFixedPost(std::size_t v) noexcept {
        const Voicing& d = voicing(v);
        VoiceCoef& c = vc_[v];
        const double k = warp(d.postShelfHz);
        c.shelf = shelfSection(k * std::pow(10.0, d.postShelfDb / 20.0), k);
        const double kl = warp(d.postLpHz);
        c.lp = {kl / (1.0 + kl), kl / (1.0 + kl), (kl - 1.0) / (1.0 + kl)};
        if (d.postLp2Hz > 0.0) { const double k2 = warp(d.postLp2Hz); c.lp2 = {k2 / (1.0 + k2), k2 / (1.0 + k2), (k2 - 1.0) / (1.0 + k2)}; }
        c.outputGain = static_cast<float>(std::pow(10.0, d.outputDb / 20.0));
        c.clipRest = asymPhi(d.biasStatic, d.clipPos, d.clipPos * d.clipNegRatio);  // clipper output for silence: removed so silence in = exact silence out
    }

    // Monotone cubic Hermite (Fritsch-Carlson) through the five Fuzz anchors for gain (dB), ln(hp Hz) and Q.
    void buildFuzzTangents(std::size_t v) noexcept {
        for (int k = 0; k < 3; ++k) {
            std::array<double, 5> y{};
            for (int i = 0; i < 5; ++i) y[static_cast<std::size_t>(i)] = fuzzValue(v, i, k);
            std::array<double, 4> d{};
            for (int i = 0; i < 4; ++i) d[static_cast<std::size_t>(i)] = (y[static_cast<std::size_t>(i + 1)] - y[static_cast<std::size_t>(i)]) / 0.25;
            auto& m = vc_[v].tang[static_cast<std::size_t>(k)];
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
    static double fuzzValue(std::size_t v, int i, int k) noexcept {
        const auto& a = voicing(v).fuzz[static_cast<std::size_t>(i)];
        return k == 0 ? a.gainDb : (k == 1 ? std::log(a.hpHz) : a.hpQ);
    }
    double fuzzInterp(std::size_t v, double x, int k) const noexcept {
        x = std::clamp(x, 0.0, 1.0);
        const int i = std::min(3, static_cast<int>(x * 4.0));
        const double h = 0.25, t = (x - i * h) / h, t2 = t * t, t3 = t2 * t;
        const auto& m = vc_[v].tang[static_cast<std::size_t>(k)];
        const double y0 = fuzzValue(v, i, k), y1 = fuzzValue(v, i + 1, k);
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

        const bool fuzzChanged = !coefValid_ || fuzz_ != lastFuzz_;
        const bool bassChanged = !coefValid_ || bass_ != lastBass_;
        const bool trebleChanged = !coefValid_ || treble_ != lastTreble_;
        lastFuzz_ = fuzz_; lastBass_ = bass_; lastTreble_ = treble_;
        for (std::size_t v = 0; v < 2; ++v) {
            const Voicing& d = voicing(v);
            VoiceCoef& vc = vc_[v];
            if (fuzzChanged) {
                const double gainDb = fuzzInterp(v, fuzz_, 0);
                vc.hp = rbj('x', std::exp(fuzzInterp(v, fuzz_, 1)), std::max(0.1, fuzzInterp(v, fuzz_, 2)), 0.0, designRate_);
                vc.gainTarget = static_cast<float>(std::pow(10.0, gainDb / 20.0));
            }
            if (bassChanged) {
                const double z = d.bassCentreHz * std::pow(d.bassZeroRatio, static_cast<double>(bass_));    // knob down: zero low, pole high = cut
                const double p = d.bassCentreHz * std::pow(d.bassPoleRatio, -static_cast<double>(bass_));
                vc.bass = shelfSection(warp(z), warp(p));
            }
            if (trebleChanged) {
                const double pos = std::clamp(static_cast<double>(treble_), 0.0, 1.0);
                const int seg = std::min(3, static_cast<int>(pos * 4.0));
                const double t = pos * 4.0 - seg;
                const char kinds[4] = {'l', 'p', 'h', 'p'};
                for (std::size_t sct = 0; sct < 4; ++sct) {
                    const double g = d.trebleDb[static_cast<std::size_t>(seg)][sct] * (1.0 - t) + d.trebleDb[static_cast<std::size_t>(seg + 1)][sct] * t;
                    vc.treble[sct] = rbj(kinds[sct], d.trebleHz[sct], d.trebleQ[sct], g, designRate_);
                }
            }
        }
        coefValid_ = true;
        // Linear ramps over the next control period; the very first update jumps.
        const float steps = static_cast<float>(kCtlStep);
        levelNext_ = levelGain_;
        for (auto& vc : vc_) {
            vc.gainNext = vc.gainTarget;
            if (jump) { vc.gainCur = vc.gainNext; vc.gainStep = 0.0f; }
            else vc.gainStep = (vc.gainNext - vc.gainCur) / steps;
        }
        if (jump) { levelCur_ = levelNext_; levelStep_ = 0.0f; }
        else levelStep_ = (levelNext_ - levelCur_) / steps;
    }

    float delayDry(Channel& c, float x) noexcept {
        const float out = c.dry[static_cast<std::size_t>((c.dryPos + kDryLen - kLatencySamples) % kDryLen)];
        c.dry[static_cast<std::size_t>(c.dryPos)] = x;
        c.dryPos = (c.dryPos + 1) % kDryLen;
        return out;
    }

    // Wet path of the active voicing; during a mode change both run and are crossfaded. The voicing that is
    // not heard sits at rest (reset once, in updateIdle, when it drops out).
    float wetMix(Channel& c, float x) noexcept {
        if (mix_ <= 0.0f) return wet(c, 0, x);
        if (mix_ >= 1.0f) return wet(c, 1, x);
        const float a = wet(c, 0, x), b = wet(c, 1, x);
        return a + mix_ * (b - a);
    }
    void updateIdle() noexcept {
        if (mix_ > 0.0f && mix_ < 1.0f) { modeIdle_[0] = modeIdle_[1] = false; return; }
        const std::size_t idle = mix_ <= 0.0f ? 1 : 0;
        if (modeIdle_[idle]) return;
        for (auto& c : ch_) resetVoice(c.v[idle], idle);
        modeIdle_[idle] = true;
    }
    float wet(Channel& c, std::size_t vi, float x) noexcept {
        const Voicing& d = voicing(vi);
        const VoiceCoef& k = vc_[vi];
        VoiceState& st = c.v[vi];
        const double clipNeg = d.clipPos * d.clipNegRatio;
        float s[4];
        st.os.up(x, s[0], s[1], s[2], s[3]);
        for (float& v : s) {
            // input stage (asymmetric, antialiased), pre high-pass and Fuzz gain, all at the 4x rate
            const double xi = adaa(st.adIn, static_cast<double>(v), d.inPos, d.inPos * d.inRatio);
            const float u = run2(k.hp, st.hp, static_cast<float>(xi)) * k.gainCur;
            st.env += envCoef_[vi] * (std::abs(u) - st.env);
            const double ud = static_cast<double>(u), r = ud / d.quadS;
            const double arg = ud + d.biasStatic + d.biasEnv * static_cast<double>(st.env) + d.quadK * ud * ud / (1.0 + r * r);
            float y = static_cast<float>(adaa(st.ad, arg, d.clipPos, clipNeg) - k.clipRest);
            // Tone network at the 4x rate: its warping then stays out of the audible band.
            y = run1(k.shelf, st.shelf, y);
            y = run1(k.lp, st.lp, y);
            if (d.postLp2Hz > 0.0) y = run1(k.lp2, st.lp2, y);
            y = run1(k.bass, st.bass, y);
            for (std::size_t i = 0; i < 4; ++i) y = run2(k.treble[i], st.tre[i], y);
            v = y;
        }
        float y = st.os.down(s[0], s[1], s[2], s[3]);
        st.dc += dcCoef_ * (y - st.dc);
        y -= st.dc;
        return y * levelCur_ * k.outputGain;
    }

    static void primeClipper(VoiceState& st, std::size_t v) noexcept {  // ADAA memory at the silent operating point
        const Voicing& d = voicing(v);
        st.ad.x1 = d.biasStatic;
        st.ad.f1 = asymF(d.biasStatic, d.clipPos, d.clipPos * d.clipNegRatio);
        st.adIn = {};
    }
    static void resetVoice(VoiceState& st, std::size_t v) noexcept {
        st.hp = {}; st.env = 0.0f; st.os = {}; st.dc = 0.0f; st.shelf = {}; st.lp = {}; st.lp2 = {}; st.bass = {}; st.tre = {};
        primeClipper(st, v);
    }

    void resetWet() noexcept {
        for (auto& c : ch_) for (std::size_t v = 0; v < 2; ++v) resetVoice(c.v[v], v);
    }

    Parameters parameters_{};
    double sampleRate_ = 48000.0, designRate_ = 192000.0;
    float smoothCoef_ = 0.0f, rampStep_ = 0.0f, dcCoef_ = 0.0f;
    std::array<float, 2> envCoef_{};
    float fuzzTarget_ = 0.5f, bassTarget_ = 0.0f, trebleTarget_ = 0.5f, levelGainTarget_ = 1.0f, bypassTarget_ = 0.0f, mixTarget_ = 0.0f;
    float fuzz_ = 0.5f, bass_ = 0.0f, treble_ = 0.5f, levelGain_ = 1.0f, bypass_ = 0.0f, mix_ = 0.0f;
    float lastFuzz_ = -1.0f, lastBass_ = -2.0f, lastTreble_ = -1.0f;
    float levelCur_ = 1.0f, levelNext_ = 1.0f, levelStep_ = 0.0f;
    int ctl_ = 0;
    bool coefValid_ = false;
    bool wetIdle_ = false;
    std::array<bool, 2> modeIdle_{};
    std::array<VoiceCoef, 2> vc_{};
    std::array<Channel, 2> ch_{};
};

}  // namespace buzzrig
