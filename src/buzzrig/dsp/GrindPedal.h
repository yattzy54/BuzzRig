#pragma once

#include "BuzzRigEffects.h"   // Oversampler4x

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <utility>

namespace buzzrig {

// Grind / Boost pedal (07-grind). First in the Pre-FX section.
//
// Modes:
//  * PreEq    - linear LTI filter fitted to the measured Fortin Grind (00e-boost): wide low shelf (~7 dB/oct), flat 0.8..2 kHz,
//               gentle fall above 3 kHz, no resonant peak, no clipper. The shape is fixed; Boost only changes the gain
//               (table of the reference at 1 kHz, 0 % = silence).
//  * Grind    - HPF 120 Hz + bell +6 dB at 1.5 kHz (Q 0.8) -> gain -> switchable tanh saturation (4x oversampled) (spec, 07 row).
//  * TightMid - narrower band: HPF 250 Hz + bell +8 dB at 1.5 kHz (Q 2.5) + LPF 5 kHz, same gain/saturation.
// In the two saturating modes Boost = pre-clip gain 0..+20 dB with the makeup 1/sqrt(g) after the clipper (small-signal gain
// +0..+10 dB, ceiling 1/sqrt(g)). Trim is the final output gain (-24..+12 dB) in every mode.
//
// lowCutHz / midBoostDb voice the two saturating modes (Pre-EQ ignores them); the defaults 120 Hz / +6 dB give the shapes
// above. Grind uses them directly, Tight Mid keeps its offsets (HPF x250/120, bell +2 dB). Changes glide with a 10 ms one-pole,
// coefficients are updated in place every kVoiceStep samples (independent of the block size).
//
// Off = exact input (nothing is touched). On/off and mode/saturation changes are 15 ms crossfades; Boost, trim are
// smoothed with a 10 ms one-pole. Latency 0 in PreEq, ~4.5 samples @1x group delay of the oversampler with saturation
// (not reported to the host, dry/wet mix only during the 15 ms fade). No allocation, no locks in process().
//
// prepare(rate, align) with align > 0 (07-drive-chain): the pedal is `align` samples late in every mode and also when it is off.
// The dry signal and the voicings without the oversampler wait for it, the oversampled ones bring their own delay.
class GrindPedal {
public:
    enum Mode { PreEq = 0, Grind = 1, TightMid = 2 };
    static constexpr int kModes = 3;

    struct Parameters {
        bool on = false;
        int mode = PreEq;
        float boostPct = 50.0f;   // 0..100
        bool saturation = true;   // Grind / TightMid only
        float trimDb = 0.0f;      // -24..+12
        float lowCutHz = 120.0f;  // 40..280, Grind / TightMid only
        float midBoostDb = 6.0f;  // -6..+12, Grind / TightMid only
    };
    static constexpr int kVoiceStep = 32;

    // ---- Boost law of the reference (00e-boost, gain at 1 kHz, dB) ----------------------------------------------------
    static constexpr int kKnots = 7;
    static constexpr double kKnotPct[kKnots] = {5, 10, 15, 25, 50, 75, 100};
    static constexpr double kKnotDb[kKnots] = {-17.92, -11.28, -7.12, -1.37, 8.18, 15.55, 22.18};
    // Gain in dB (monotone cubic through the knots); defined for boost >= 5 %. Below 5 % use boostAmplitude().
    static double boostDb(double pct) noexcept {
        pct = std::clamp(pct, kKnotPct[0], kKnotPct[kKnots - 1]);
        double h[kKnots - 1], d[kKnots - 1], m[kKnots];
        for (int i = 0; i < kKnots - 1; ++i) { h[i] = kKnotPct[i + 1] - kKnotPct[i]; d[i] = (kKnotDb[i + 1] - kKnotDb[i]) / h[i]; }
        m[0] = d[0]; m[kKnots - 1] = d[kKnots - 2];
        for (int i = 1; i < kKnots - 1; ++i) {
            if (d[i - 1] * d[i] <= 0.0) { m[i] = 0.0; continue; }
            const double w1 = 2.0 * h[i] + h[i - 1], w2 = h[i] + 2.0 * h[i - 1];
            m[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i]);
        }
        int k = 0;
        while (k < kKnots - 2 && pct > kKnotPct[k + 1]) ++k;
        const double t = (pct - kKnotPct[k]) / h[k], t2 = t * t, t3 = t2 * t;
        return (2 * t3 - 3 * t2 + 1) * kKnotDb[k] + (t3 - 2 * t2 + t) * h[k] * m[k] +
               (-2 * t3 + 3 * t2) * kKnotDb[k + 1] + (t3 - t2) * h[k] * m[k + 1];
    }
    // Linear amplitude of the Pre-EQ law: 0 % = exactly 0, linear in amplitude from 0 to the 5 % knot.
    static double boostAmplitude(double pct) noexcept {
        pct = std::clamp(pct, 0.0, 100.0);
        if (pct <= 0.0) return 0.0;
        if (pct < kKnotPct[0]) return std::pow(10.0, kKnotDb[0] / 20.0) * pct / kKnotPct[0];
        return std::pow(10.0, boostDb(pct) / 20.0);
    }
    static constexpr double kClipMaxDb = 20.0;
    static double clipPreGain(double pct) noexcept { return std::pow(10.0, kClipMaxDb * std::clamp(pct, 0.0, 100.0) / 100.0 / 20.0); }

    // ---- filter design (shared with the tests) ------------------------------------------------------------------------
    struct Coefs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    enum class Kind { Peak, LowShelf, HighShelf, HighPass, LowPass };
    // RBJ cookbook. q: Q for Peak/HighPass/LowPass, shelf slope S for the shelves.
    static Coefs design(Kind k, double sr, double f, double gainDb, double q) noexcept {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * std::numbers::pi * std::min(f, 0.45 * sr) / sr;
        const double c = std::cos(w), s = std::sin(w);
        double b0, b1, b2, a0, a1, a2;
        switch (k) {
            case Kind::Peak: {
                const double al = s / (2.0 * q);
                b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A; break;
            }
            case Kind::LowShelf: case Kind::HighShelf: {
                const double al = s / 2.0 * std::sqrt((A + 1 / A) * (1 / q - 1) + 2), sq = 2 * std::sqrt(A) * al;
                if (k == Kind::LowShelf) {
                    b0 = A * ((A + 1) - (A - 1) * c + sq); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - sq);
                    a0 = (A + 1) + (A - 1) * c + sq; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - sq;
                } else {
                    b0 = A * ((A + 1) + (A - 1) * c + sq); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - sq);
                    a0 = (A + 1) - (A - 1) * c + sq; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - sq;
                }
                break;
            }
            case Kind::HighPass: {
                const double al = s / (2.0 * q);
                b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; break;
            }
            default: {
                const double al = s / (2.0 * q);
                b0 = (1 - c) / 2; b1 = 1 - c; b2 = (1 - c) / 2; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; break;
            }
        }
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }
    static double magnitude(const Coefs& c, double sr, double f) noexcept {
        const double w = 2.0 * std::numbers::pi * f / sr;
        const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
        return std::abs((c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2));
    }

    // Fit of the reference shape (00e-boost table, 48 kHz, rms 0.023 dB, max 0.05 dB over 31 points).
    static constexpr double kFitLsHz = 275.7, kFitLsDb = -19.68, kFitLsS = 0.643;
    static constexpr double kFitPkHz = 806.5, kFitPkDb = 3.71, kFitPkQ = 0.569;
    static constexpr double kFitHsHz = 10747.7, kFitHsDb = -4.25, kFitHsS = 1.5;

    static constexpr int kMaxSections = 4;
    struct Layout {
        int n = 0;
        Coefs c[kMaxSections];
        bool clip = false;       // saturating mode
        double normalise = 1.0;  // PreEq: 1 / |H(1 kHz)|
    };
    static Layout layout(int mode, double sr, double lowCutHz = 120.0, double midBoostDb = 6.0) noexcept {
        Layout l;
        switch (mode) {
            case Grind:
                l.n = 2;
                l.c[0] = design(Kind::HighPass, sr, lowCutHz, 0.0, 0.7071);
                l.c[1] = design(Kind::Peak, sr, 1500.0, midBoostDb, 0.8);
                l.clip = true; break;
            case TightMid:
                l.n = 3;
                l.c[0] = design(Kind::HighPass, sr, lowCutHz / 120.0 * 250.0, 0.0, 0.7071);
                l.c[1] = design(Kind::Peak, sr, 1500.0, midBoostDb + 2.0, 2.5);
                l.c[2] = design(Kind::LowPass, sr, 5000.0, 0.0, 0.7071);
                l.clip = true; break;
            default: {
                l.n = 3;
                l.c[0] = design(Kind::LowShelf, sr, kFitLsHz, kFitLsDb, kFitLsS);
                l.c[1] = design(Kind::Peak, sr, kFitPkHz, kFitPkDb, kFitPkQ);
                l.c[2] = design(Kind::HighShelf, sr, kFitHsHz, kFitHsDb, kFitHsS);
                double m = 1.0;
                for (int i = 0; i < l.n; ++i) m *= magnitude(l.c[i], sr, 1000.0);
                l.normalise = 1.0 / m;
                break;
            }
        }
        return l;
    }

    static constexpr int kMaxAlign = 8;

    void prepare(double sampleRate, int align = 0) noexcept {
        sampleRate_ = std::max(8000.0, sampleRate);
        align_ = std::clamp(align, 0, kMaxAlign);
        smooth_ = 1.0 - std::exp(-1.0 / (0.010 * sampleRate_));
        fadeStep_ = 1.0f / static_cast<float>(0.015 * sampleRate_);
        fadeLen_ = std::max(1, static_cast<int>(0.015 * sampleRate_));
        voiceSmooth_ = 1.0 - std::exp(-kVoiceStep / (0.010 * sampleRate_));
        reset();
    }

    void reset() noexcept {
        forget();
        for (auto& l : dry_) l.fill(0.0f);
    }

    // Drops the wet side only: the dry signal goes on.
    void forget() noexcept {
        cur_ = Chain{}; prev_ = Chain{};
        active_ = false; mix_ = 0.0f; fadeLeft_ = 0; snap_ = true;
        appliedMode_ = -1; voicePhase_ = 0;
    }

    // In place; ch[0..numCh-1] hold n samples each. n is the real block length.
    void process(float* const* ch, int numCh, int n, const Parameters& p) noexcept {
        if (numCh <= 0 || n <= 0) return;
        numCh = std::min(numCh, 2);
        const float target = p.on ? 1.0f : 0.0f;
        if (!p.on && mix_ == 0.0f) {      // fully off: exact input, state dropped
            if (active_) forget();
            for (int s = 0; align_ > 0 && s < n; ++s, next())
                for (int c = 0; c < numCh; ++c) ch[c][s] = late(dry_[c], ch[c][s]);
            return;
        }
        const int mode = std::clamp(p.mode, 0, kModes - 1);
        const bool sat = p.saturation;
        const double tLowCut = std::isfinite(p.lowCutHz) ? std::clamp<double>(p.lowCutHz, 40.0, 280.0) : 120.0;
        const double tMid = std::isfinite(p.midBoostDb) ? std::clamp<double>(p.midBoostDb, -6.0, 12.0) : 6.0;
        if (!active_) { lowCut_ = tLowCut; mid_ = tMid; }
        const int sig = mode * 2 + (sat ? 1 : 0);
        if (!active_) {                   // (re)entering: start from a clean state, settled gains
            cur_ = Chain{}; setup(cur_, mode, sat);
            appliedMode_ = mode; appliedSat_ = sat; appliedSig_ = sig; snap_ = true; fadeLeft_ = 0; active_ = true;
        } else if (sig != appliedSig_) {  // mode / saturation change: crossfade from the old chain
            prev_ = cur_;
            cur_ = Chain{}; setup(cur_, mode, sat);
            appliedMode_ = mode; appliedSat_ = sat; appliedSig_ = sig; fadeLeft_ = fadeLen_;
        }
        const double pct = std::isfinite(p.boostPct) ? std::clamp<double>(p.boostPct, 0.0, 100.0) : 0.0;
        const double tPre = boostAmplitude(pct);
        const double tClip = clipPreGain(pct);
        const double trimDb = std::isfinite(p.trimDb) ? std::clamp<double>(p.trimDb, -24.0, 12.0) : 0.0;
        const double tTrim = std::pow(10.0, trimDb / 20.0);
        if (snap_) { gPre_ = tPre; gClip_ = tClip; gTrim_ = tTrim; snap_ = false; }

        for (int s = 0; s < n; ++s) {
            if (voicePhase_ == 0 && (lowCut_ != tLowCut || mid_ != tMid)) glide(tLowCut, tMid);
            voicePhase_ = (voicePhase_ + 1) % kVoiceStep;
            gPre_ += (tPre - gPre_) * smooth_;
            gClip_ += (tClip - gClip_) * smooth_;
            gTrim_ += (tTrim - gTrim_) * smooth_;
            if (mix_ != target) {
                const float d = target - mix_;
                mix_ = std::abs(d) <= fadeStep_ ? target : mix_ + (d > 0.0f ? fadeStep_ : -fadeStep_);
            }
            const float xf = fadeLeft_ > 0 ? 1.0f - static_cast<float>(fadeLeft_) / static_cast<float>(fadeLen_) : 1.0f;
            for (int c = 0; c < numCh; ++c) {
                const float in = ch[c][s];
                float w = run(cur_, c, in);
                if (fadeLeft_ > 0) w = run(prev_, c, in) * (1.0f - xf) + w * xf;
                w *= static_cast<float>(gTrim_);
                const float dry = align_ > 0 ? late(dry_[c], in) : in;
                ch[c][s] = mix_ >= 1.0f ? w : dry + (w - dry) * mix_;
            }
            next();
            if (fadeLeft_ > 0) --fadeLeft_;
        }
        if (!p.on && mix_ == 0.0f) forget();
    }

    int latencySamples() const noexcept { return align_; }

private:
    using Line = std::array<float, kMaxAlign>;
    float late(Line& line, float x) noexcept { return std::exchange(line[static_cast<std::size_t>(pos_)], x); }
    void next() noexcept { if (++pos_ >= align_) pos_ = 0; }

    struct Chain {
        Layout lay;
        int mode = PreEq;
        bool sat = false;
        double z[2][kMaxSections][2] = {};
        Oversampler4x os[2];
        Line line[2] = {};
    };

    void setup(Chain& c, int mode, bool sat) noexcept {
        c.lay = layout(mode, sampleRate_, lowCut_, mid_);
        c.mode = mode; c.sat = sat && c.lay.clip;
    }

    // One control step towards the new voicing; filter states are kept.
    void glide(double tLowCut, double tMid) noexcept {
        lowCut_ += (tLowCut - lowCut_) * voiceSmooth_;
        mid_ += (tMid - mid_) * voiceSmooth_;
        if (std::abs(tLowCut - lowCut_) < 0.01) lowCut_ = tLowCut;
        if (std::abs(tMid - mid_) < 0.001) mid_ = tMid;
        if (cur_.lay.clip) cur_.lay = layout(cur_.mode, sampleRate_, lowCut_, mid_);
    }

    float run(Chain& c, int ch, float x) noexcept {
        double y = x;
        for (int i = 0; i < c.lay.n; ++i) {
            const Coefs& k = c.lay.c[i];
            double* z = c.z[ch][i];
            const double o = k.b0 * y + z[0];
            z[0] = k.b1 * y - k.a1 * o + z[1];
            z[1] = k.b2 * y - k.a2 * o;
            y = o;
        }
        const auto aligned = [&](float v) { return align_ > 0 ? late(c.line[ch], v) : v; };
        if (!c.lay.clip) return aligned(static_cast<float>(y * c.lay.normalise * gPre_));
        const double root = std::sqrt(gClip_);
        if (!c.sat) return aligned(static_cast<float>(y * root));
        const float u = static_cast<float>(y * gClip_);
        float s0, s1, s2, s3;
        c.os[ch].upsample(u, s0, s1, s2, s3);
        const float inv = static_cast<float>(1.0 / root);
        return c.os[ch].downsample(fastTanh(s0), fastTanh(s1), fastTanh(s2), fastTanh(s3)) * inv;
    }

    // tanh by the 7/6 Pade (continued fraction), |error| < 1e-4 up to |x| = 4.9, then +-1 (the step there is below 1e-4).
    static float fastTanh(float x) noexcept {
        if (x >= 4.9f) return 1.0f;
        if (x <= -4.9f) return -1.0f;
        const float x2 = x * x;
        return x * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2))) / (135135.0f + x2 * (62370.0f + x2 * (3150.0f + 28.0f * x2)));
    }

    Chain cur_, prev_;
    Line dry_[2] = {};
    int align_ = 0, pos_ = 0;
    double sampleRate_ = 48000.0, smooth_ = 0.002;
    double gPre_ = 1.0, gClip_ = 1.0, gTrim_ = 1.0;
    float mix_ = 0.0f, fadeStep_ = 0.001f;
    int fadeLen_ = 720, fadeLeft_ = 0;
    int appliedMode_ = -1, appliedSig_ = -1;
    double lowCut_ = 120.0, mid_ = 6.0, voiceSmooth_ = 0.06;
    int voicePhase_ = 0;
    bool appliedSat_ = false, active_ = false, snap_ = true;
};

} // namespace buzzrig
