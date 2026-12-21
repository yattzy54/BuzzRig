#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace buzzrig {

struct SimpleBiquad {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() noexcept { z1 = z2 = 0.0f; }
    void setHPF(double sr, double freq, double q = 0.707);
    void setHPF1(double sr, double freq); // 1st-order (6 dB/oct) high-pass, bilinear
    void setLPF(double sr, double freq, double q = 0.707);
    void setLPF1(double sr, double freq); // 1st-order (6 dB/oct) low-pass, bilinear (TPT)
    void setPeak(double sr, double freq, double q, double gainDb);
    void setLowShelf(double sr, double freq, double q, double gainDb);
    void setHighShelf(double sr, double freq, double q, double gainDb);

    inline float process(float x) noexcept {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    inline double magnitudeSq(double cosW, double sinW) const noexcept {
        const double cos2W = 2.0 * cosW * cosW - 1.0;
        const double sin2W = 2.0 * sinW * cosW;
        const double nr = static_cast<double>(b0) + static_cast<double>(b1) * cosW + static_cast<double>(b2) * cos2W;
        const double ni = -(static_cast<double>(b1) * sinW + static_cast<double>(b2) * sin2W);
        const double dr = 1.0 + static_cast<double>(a1) * cosW + static_cast<double>(a2) * cos2W;
        const double di = -(static_cast<double>(a1) * sinW + static_cast<double>(a2) * sin2W);
        const double denom = dr * dr + di * di;
        return (nr * nr + ni * ni) / (denom > 1e-24 ? denom : 1e-24);
    }
};

// Zero-allocation 4x polyphase elliptic half-band IIR oversampler (2 cascaded 2x stages).
// Stage 1 (M=6, 3+3 allpass): passband flat to 0.42*fs (<1e-9 err), stopband -94.9 dB.
// Stage 2 (M=4, 2+2 allpass): passband flat to 0.56*fs (<1e-10 err), stopband -106.6 dB.
// Total round-trip DC group delay ≈ 4.488 samples @ 1x (sample-rate invariant).
struct Oversampler4x {
    static constexpr std::array<float, 3> kS1A0 = {0.045362164f, 0.337149688f, 0.708064136f};
    static constexpr std::array<float, 3> kS1A1 = {0.168087481f, 0.522377854f, 0.897445591f};
    static constexpr std::array<float, 2> kS2A0 = {0.046348300f, 0.411986516f};
    static constexpr std::array<float, 2> kS2A1 = {0.183358170f, 0.757790031f};

    std::array<float, 3> up1B0_{}, up1B1_{};
    std::array<float, 2> up2B0_{}, up2B1_{};
    std::array<float, 2> dn2B0_{}, dn2B1_{};
    std::array<float, 3> dn1B0_{}, dn1B1_{};

    void reset() noexcept {
        up1B0_.fill(0.0f); up1B1_.fill(0.0f);
        up2B0_.fill(0.0f); up2B1_.fill(0.0f);
        dn2B0_.fill(0.0f); dn2B1_.fill(0.0f);
        dn1B0_.fill(0.0f); dn1B1_.fill(0.0f);
    }

    template <std::size_t N>
    static inline float chain(std::array<float, N>& st, const std::array<float, N>& coef, float x) noexcept {
        float y = x;
        for (std::size_t i = 0; i < N; ++i) {
            const float a = coef[i];
            const float z = st[i];
            const float w = y - a * z;
            y = a * w + z;
            st[i] = w;
        }
        return y;
    }

    inline void upsample(float x, float& s0, float& s1, float& s2, float& s3) noexcept {
        const float a = chain(up1B0_, kS1A0, x);
        const float b = chain(up1B1_, kS1A1, x);
        s0 = chain(up2B0_, kS2A0, a);
        s1 = chain(up2B1_, kS2A1, a);
        s2 = chain(up2B0_, kS2A0, b);
        s3 = chain(up2B1_, kS2A1, b);
    }

    inline float downsample(float c0, float c1, float c2, float c3) noexcept {
        // Odd-index HIIR pairing: even sample into branch 1, odd sample into branch 0
        const float r0 = 0.5f * (chain(dn2B0_, kS2A0, c1) + chain(dn2B1_, kS2A1, c0));
        const float r1 = 0.5f * (chain(dn2B0_, kS2A0, c3) + chain(dn2B1_, kS2A1, c2));
        return 0.5f * (chain(dn1B0_, kS1A0, r1) + chain(dn1B1_, kS1A1, r0));
    }
};

// Zero-allocation 2x polyphase elliptic half-band IIR oversampler (reuses Oversampler4x stage 1).
// M=6 (3+3 allpass): passband flat to 0.42*fs (<1e-9 err), stopband -94.9 dB.
struct Oversampler2x {
    std::array<float, 3> upB0_{}, upB1_{};
    std::array<float, 3> dnB0_{}, dnB1_{};

    void reset() noexcept {
        upB0_.fill(0.0f); upB1_.fill(0.0f);
        dnB0_.fill(0.0f); dnB1_.fill(0.0f);
    }

    inline void upsample(float x, float& s0, float& s1) noexcept {
        s0 = Oversampler4x::chain(upB0_, Oversampler4x::kS1A0, x);
        s1 = Oversampler4x::chain(upB1_, Oversampler4x::kS1A1, x);
    }

    inline float downsample(float c0, float c1) noexcept {
        // Odd-index HIIR pairing: even sample into branch 1, odd sample into branch 0
        return 0.5f * (Oversampler4x::chain(dnB0_, Oversampler4x::kS1A0, c1)
                     + Oversampler4x::chain(dnB1_, Oversampler4x::kS1A1, c0));
    }
};

// EQ Topology / Character Modes
enum class EqMode : int {
    Classic = 0, // Constant-Q (1-octave ISO), neutral digital reference, no analog color
    Api     = 1, // API 560 Proportional-Q + subtle transformer/even-harmonic warmth
    Ssl     = 2  // SSL 4000-G focus Q + 18 dB/oct HPF + gentle console saturation
};
//    fixes/gate-eq.md). Knob −96…0 dB, ≤ kOffDb = off.
class NoiseGate {
public:
    static constexpr float kOffDb = -95.5f;   // threshold at/below this: gate bypassed

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, float thresholdDb);
    float getGateOpenAmount() const noexcept { return lastGain_; }

    // Static characteristic (exposed for tests/docs): knee position for a knob value and gain in dB
    // for a detector level (sine-peak calibrated dBFS).
    static float kneeDbForSetting(float settingDb) noexcept;
    static float staticGainDb(float settingDb, float levelDb) noexcept;

private:
    static constexpr int kCtrlInterval = 16;  // gain curve evaluated every N samples, linear ramp between
    double sampleRate_ = 48000.0;
    float msCoef_ = 0.0f;   // one-pole coefficient of the mean-square detector
    float ms_ = 0.0f;       // detector state (mean square, max of L/R)
    float gain_ = 1.0f;     // current linear gain
    float gainStep_ = 0.0f;
    int ctrlCount_ = 0;
    float lastGain_ = 1.0f;
};

// 1b. Zero-Latency Continuous CHUG Tightener (TC-09: crossover low-band ducker)
//
// Measured on Thall Amp 1.1.2 (Tighten Chug, Frequency 0.5) in TC-09: for any knob
// position above 0 the output is G(t)*LP2(x) - HP2(x) with a Linkwitz-Riley 2nd-order
// crossover at 226 Hz. With G = 1 this is a 1st-order allpass (|H| = 1); with G < 1 the
// magnitude is (G + x^2)/(1 + x^2), x = f/226, with no notch and a phase that does not
// depend on G. G is driven by a transient detector (fast/slow envelope ratio of the
// band above ~840 Hz with an absolute floor): a peak-held trigger strength releases
// linearly, depth and release time grow with the knob.
class ChugShaper {
public:
    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, float amount01, bool stereoLink = true);
    float getActivity() const noexcept { return lastActivity_; }

private:
    struct TptSvf {
        float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        float ic1eq = 0.0f, ic2eq = 0.0f;

        void reset() noexcept { ic1eq = ic2eq = 0.0f; }
        void setStandard(double sampleRate, double cutoffHz, double q) noexcept;
        // Retune keeping the state (TPT is safe to modulate); g = tan(pi * fc / sr).
        inline void setGFast(float newG) noexcept {
            g = newG;
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }
        inline float processHPF(float v0) noexcept {
            const float v3 = v0 - ic2eq;
            const float v1 = a1 * ic1eq + a2 * v3;
            const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0f * v1 - ic1eq;
            ic2eq = 2.0f * v2 - ic2eq;
            return v0 - k * v1 - v2;
        }
    };

    // TPT one-pole low-pass (= bilinear); the matching high-pass is x - lp.
    struct OnePole {
        float s = 0.0f;
        inline float lp(float x, float G) noexcept {
            const float v = (x - s) * G;
            const float y = v + s;
            s = y + v;
            return y;
        }
    };

    struct ChannelState {
        TptSvf tightHpf;            // audio HPF, retuned 2..20 Hz by the knob (TC-07)
        OnePole xoA, xoB, xoC;      // LR2 crossover: LP2 = B(A(x)), HP2 = h - C(h), h = x - A(x)
        OnePole detA, detB;         // 2nd-order detector high-pass (two 1st-order stages)
        float envFast = 0.0f, envSlow = 0.0f;
        float trigger = 0.0f;       // peak-held strength 0..1, linear release
        float cutDb = 0.0f;         // smoothed gain reduction of the low band, dB (>= 0)
        float lowGain = 1.0f;       // linear low-band gain, attack-smoothed against modulation clicks

        void reset() noexcept {
            tightHpf.reset();
            xoA = xoB = xoC = detA = detB = OnePole{};
            envFast = envSlow = trigger = cutDb = 0.0f;
            lowGain = 1.0f;
        }
    };

    double sampleRate_ = 48000.0;
    std::array<ChannelState, 2> state_;
    float smoothedMix_ = 0.0f;
    float mixSmoothCoeff_ = 0.002f;
    // TC-07: the knob retunes the 20 Hz HPF instead of a parallel dry/HPF mix, which
    // dipped intermediate positions below both ends (-2 dB at 20 Hz). Below
    // kHpfBlendEnd the HPF stays at kHpfMinHz and is crossfaded with dry.
    static constexpr float kHpfMinHz = 2.0f, kHpfMaxHz = 20.0f, kHpfBlendEnd = 0.1f;
    float hpfMixApplied_ = -1.0f;
    bool snapMix_ = true;  // first block after reset() starts at the knob value (TC-07)
    float hpfBlend_ = 0.0f;
    void updateTightHpf(float mix) noexcept;
    void updateDucker(float mix) noexcept;

    // TC-09 tuning (fitted to Thall onset windows, see docs/gojira-measurements/fixes/tc09-attack-lows.md).
    static constexpr double kXoverHz = 226.0;
    static constexpr double kDetHz = 837.4;
    static constexpr double kFastRelSec = 0.003785, kSlowAtkSec = 0.003501, kSlowRelSec = 0.018962;
    static constexpr float kRatioThrDb = 9.2705f, kRatioRangeDb = 5.6669f, kRatioEps = 3.858e-5f;
    static constexpr float kAbsThrDb = -63.607f, kAbsRangeDb = 9.8171f;
    static constexpr float kDepthDbPerPct = 0.79806f;
    static constexpr double kReleaseBaseSec = 0.0225155, kReleasePctScale = 44.6636;
    static constexpr double kCutAtkSec = 0.0002, kCutRelSec = 0.0113374;
    static constexpr double kGainAtkSec = 0.0015;  // linear G fall: 0.2 ms gave +20 dB clicks at 1-5 kHz
    static constexpr double kWetFadeSec = 0.020;  // dry <-> crossover path when leaving/reaching 0 %

    float xoG_ = 0.0f, detG_ = 0.0f;
    float fastRel_ = 0.0f, slowAtk_ = 0.0f, slowRel_ = 0.0f;
    float cutAtk_ = 0.0f, cutRel_ = 0.0f, gainAtk_ = 0.0f;
    float duckMixApplied_ = -1.0f, depthDb_ = 0.0f, releaseStep_ = 1.0f;
    float wetBlend_ = 0.0f, wetStep_ = 0.0f;
    float lastActivity_ = 0.0f;
};

// 2. OD (Tight Overdrive)
class OverdrivePedal {
public:
    void prepare(double sampleRate);
    void reset();
    // legacyTone = false: Tone is the reference law (v3 07-od-tone): 1st-order low-pass + five fixed peaking bands whose gains
    // follow the knob (table fitted to Gojira X OD S4 curves); true: the pre-v9 Butterworth low-pass 1.6..7.8 kHz that
    // sessions saved before the "odToneLaw" marker keep (bit-identical to the old build).
    void process(juce::AudioBuffer<float>& buffer, bool enabled, float drive, float tone, float level, bool legacyTone = false);

    // Tone law: eleven knots (0, 1/16, 1/8 .. 7/8, 15/16, 1), gains of the five bands (dB), low-pass corner (Hz) and overall gain (dB); linear in the
    // knob (log in the corner) between knots.
    static constexpr int kToneBands = 5;
    struct ToneLaw { double gainDb[kToneBands]; double lpHz; double offDb; };
    static ToneLaw toneLaw(double tone01) noexcept;
    static constexpr std::array<double, kToneBands> kToneBandHz = {150.0, 400.0, 1000.0, 2400.0, 5500.0};
    static constexpr double kToneBandQ = 1.0;

    // Low-frequency law of the wet path (v3 07-od-drive-lf): empirical (fitted to Gojira X S4 captures): one more 1st-order high-pass in the wet path whose
    // corner falls with Drive, f = kDriveLfHz * (1 - drive)^kDriveLfPow (27 Hz at Drive 0, < 1 Hz from Drive 50 %). Active only with the new law.
    static constexpr double kDriveLfHz = 27.0, kDriveLfPow = 5.0, kDriveLfMinHz = 0.5;
    static double driveLfCornerHz(double drive01) noexcept;

private:
    void designTone(double tone01);   // fills toneBand_/toneLp_ of both channels and toneGain_
    static constexpr int kSubBlock = 32;
    double sampleRate_ = 48000.0;
    std::array<SimpleBiquad, 2> preHpf_, midHump_, postLpf_, driveLf_;
    std::array<std::array<SimpleBiquad, kToneBands>, 2> toneBand_;
    std::array<SimpleBiquad, 2> toneLp_;
    float toneGain_ = 1.0f;
    double curTone_ = 0.5, lastToneDesigned_ = -1.0;
    double curDrive01_ = 0.0, lastDriveLfHz_ = -1.0;   // knob smoothed per sub-block; corner last designed
    bool lastLegacy_ = false;
    std::array<SimpleBiquad, 2> wetDcBlock_;   // 1st-order HPF 7 Hz after the asymmetric clipper (DC was −24…−27 dBc)
    std::array<Oversampler4x, 2> os_;
    std::array<std::array<float, 5>, 2> dryDelay_{};
    float smoothCoef_ = 0.0014f;
    double subSmoothCoef_ = 0.043;
    float smoothDriveGain_ = 1.6f;
    float smoothOutLevel_ = 1.0f;
    double curLpfHz_ = 4200.0;
    double lastLpfHz_ = -1.0;
    bool snapSmooth_ = true;
    bool wasEnabled_ = false;
};

// 3. DRT (Aggressive Distortion)
class DistortionPedal {
public:
    void prepare(double sampleRate);
    void reset();
    // legacyFilter = false: RAT RC low-pass, 1st order at the 4x rate (v3 07-drt-filter) and the reference low-frequency
    // law (v3 07-drt-lf); true: the pre-v8 2nd-order 9000..1200 Hz filter with the 80 Hz input high-pass and 60.5 Hz network
    // corner that sessions saved before state v8 keep (bit-identical to the old build).
    void process(juce::AudioBuffer<float>& buffer, bool enabled, float dist, float filter, float level, bool legacyFilter = false);

    // Filter law fitted to Gojira X DRT S4 curves (v3/iterations/07-drt-filter.md): the reference is a pure 1st-order RC
    // low-pass, 1/(2*pi*fc) = tau0 + tauPot * x^p (RAT: 3.3 nF, 1.94 k series, 100 k pot, audio taper x^2.59).
    static constexpr double kFilterTau0 = 6.4e-6, kFilterTauPot = 3.32e-4, kFilterTaper = 2.59;
    static double filterCutoffHz(double filter01) noexcept;

private:
    void applyLowLaw(bool legacy);   // input high-pass and network-1 corner of the selected law (07-drt-lf)
    static constexpr int kSubBlock = 32;
    double sampleRate_ = 48000.0;
    std::array<double, 2> lpState_{};    // 1-pole TPT state of the RC filter (4x rate)
    double rcG_ = 0.0;                   // TPT coefficient g/(1+g) of the RC filter
    bool lastLegacy_ = false;
    std::array<SimpleBiquad, 2> preHpf_, postFilter_;
    std::array<Oversampler4x, 2> os_;
    // RAT-style gain network before the clipper (fixes/pedal-rust-cab.md): 1 + R(dist)*(Y1 + Y2),
    // Y1 = 560 Ohm + 4.7 uF (60 Hz), Y2 = 47 Ohm + 2.2 uF (1.54 kHz); normalised to the calibrated 220 Hz drive.
    std::array<float, 2> ratHp1X_{}, ratHp1Y_{}, ratHp2X_{}, ratHp2Y_{};
    float ratA1_ = 0.0f, ratA2_ = 0.0f;
    std::array<double, 2> adaaPrev_{};   // ADAA tanh state (previous 4x-rate input)
    float smoothW1_ = 0.0f, smoothW2_ = 0.0f;
    static constexpr double kRatRmaxOhm = 100000.0;  // Dist pot, R = kRatRmaxOhm * dist
    static constexpr double kRatR1Ohm = 560.0;
    static constexpr double kRatF1Hz = 115.0;       // network 1 corner fitted to the reference (07-drt-lf)
    static constexpr double kRatF1LegacyHz = 60.5;  // 560 Ohm + 4.7 uF, legacy law
    static constexpr double kRatR2Ohm = 150.0, kRatF2Hz = 1539.0;  // RAT: 47 Ohm + 2.2 uF; 150 Ohm fits V2 drt_mid DI
    static constexpr double kPreHpfHz = 10.0;        // 1st-order input DC block (07-drt-lf); a 2nd-order 20-30 Hz float biquad fails H2 <= -90 dBc
    static constexpr double kPreHpfLegacyHz = 80.0;  // legacy 2nd-order input high-pass
    float smoothCoef_ = 0.0014f;
    double subSmoothCoef_ = 0.043;
    float smoothDrive_ = 3.0f;
    float smoothOutLevel_ = 1.0f;
    double curLpfHz_ = 3800.0;
    double lastLpfHz_ = -1.0;
    bool snapSmooth_ = true;
    bool wasEnabled_ = false;
};

// 4. PHSR (4-Stage Analog Phaser)
// Fitted to the reference phaser (V2 phaser_* S7_noise, time-domain + |H| fit; fixes/phaser-ref.md):
// two 2nd-order all-pass sections (Q 0.83, poles fc/2 and fc*2 -> N2/N1 ~4.9), HP 360 Hz + LP 9 kHz
// inside the feedback loop, dry 0.74 / wet 0.74 at Mix 100% (notch -12.7 dB, peak +4.5 dB).
// LFO: ln fc = 6.38 + 1.24*sin(p) - 0.149*sin(2p) (fc ~165..2090 Hz, N1 ~95..1000 Hz, N2 ~470..4980 Hz),
// rate taper g = 1/(1+(f/8.64)^2) (sweep narrows at high Rate), Rate 0.12..10 Hz.
// The reference has only Rate: it equals Depth 10, Fb 5.5, Mix 10 here.
class PhaserPedal {
public:
    static constexpr float kMinRateHz = 0.12f;
    static constexpr float kMaxRateHz = 10.0f;
    static constexpr float kCenterLn = 6.38f;       // ln(fc) at LFO zero (~590 Hz)
    static constexpr float kLfoAmpLn = 1.24f;       // LFO fundamental, ln units, at Depth 100% and slow Rate
    static constexpr float kLfoH2Ln = -0.149f;      // LFO 2nd harmonic (skewed sine of the reference)
    static constexpr float kTaperHz = 8.64f;        // sweep depth taper: g = 1 / (1 + (rate/kTaperHz)^2)
    static constexpr float kTaperShiftLn = 0.131f;  // centre rises by kTaperShiftLn*(1-g) as the sweep narrows
    static constexpr float kStageSpread = 2.0f;     // sections at fc/2 and fc*2
    static constexpr float kStageQ = 0.83f;
    static constexpr float kLoopHpHz = 360.0f;
    static constexpr float kLoopLpHz = 9000.0f;
    static constexpr float kDryAtFullMix = 0.74f;
    static constexpr float kWetAtFullMix = 0.74f;
    static constexpr float kFbScale = 0.40f / 0.4675f; // Fb 5.5 (0.4675 from the processor) -> loop gain 0.40

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, bool enabled, float rateHz, float depth, float feedback, float mix);

private:
    double sampleRate_ = 48000.0;
    float phase_ = 0.0f;
    float smoothCoef_ = 0.0014f;
    float smoothRateHz_ = 0.5f;
    float smoothDepth_ = 0.5f;
    float smoothFeedback_ = 0.3f;
    float smoothMix_ = 0.5f;
    bool snapSmooth_ = true;
    bool wasEnabled_ = false;
    float hpCoef_ = 0.95f;
    float lpCoef_ = 0.3f;
    std::array<std::array<float, 4>, 2> apZ_{};   // per channel: 2 sections x (z1, z2)
    std::array<float, 2> hpX_{}, hpY_{}, lpY_{};  // loop HP / LP states (lpY_ = wet = feedback source)
};

// 5. CHR (Stereo Analog BBD Chorus)
// Calibrated to V2 S7_noise / S7_tone / impulse measurements (fixes/modulation.md):
// base delay 1.5..5.0 ms, rate-tapered sinusoidal modulation (up to ±3.0 ms, taper 4.8 Hz),
// Rate 0.05..10.0 Hz, inverted feedback loop up to 0.72, constant unity dry + linear wet Mix (0.71).
// Preserves 90° quadrature stereo spread between L and R LFOs.
class ChorusPedal {
public:
    static constexpr float kMinRateHz = 0.05f;
    static constexpr float kMaxRateHz = 10.0f;
    static constexpr float kRateTaperHz = 4.8f;
    static constexpr float kMaxFeedback = 0.72f;
    static constexpr float kWetMaxGain = 0.71f;

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, bool enabled, float rateHz, float depth, float feedback, float mix);

private:
    double sampleRate_ = 48000.0;
    float phase_ = 0.0f;
    float smoothCoef_ = 0.0014f;
    float smoothRateHz_ = 0.5f;
    float smoothDepth_ = 0.5f;
    float smoothFeedback_ = 0.2f;
    float smoothMix_ = 0.5f;
    bool snapSmooth_ = true;
    bool wasEnabled_ = false;
    std::array<std::vector<float>, 2> delayLine_;
    int writePos_ = 0;
    int mask_ = 4095;
};

// 6. 9-Band Graphic EQ (65, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz) + HPF / LPF
class GraphicEQ9 {
public:
    static constexpr int kNumBands = 9;
    static constexpr std::array<double, kNumBands> kBandFreqs = {
        65.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
    };

    // Double-precision Cytomic TPT SVF (exact bilinear pre-warping up to Nyquist,
    // zero-delay feedback, zipper-free state updates).
    struct TptSvf {
        double g = 0.0, invG = 1.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
        double m0 = 1.0, m1 = 0.0, m2 = 0.0;
        double ic1eq = 0.0, ic2eq = 0.0;

        void reset() noexcept { ic1eq = ic2eq = 0.0; }
        void setBell(double sr, double freq, double q, double gainDb) noexcept;
        void setLowShelf(double sr, double freq, double q, double gainDb) noexcept;
        void setHighShelf(double sr, double freq, double q, double gainDb) noexcept;
        void setHPF(double sr, double freq, double q) noexcept;
        void setLPF(double sr, double freq, double q) noexcept;

        inline float process(float x) noexcept {
            const double v0 = static_cast<double>(x);
            const double v3 = v0 - ic2eq;
            const double v1 = a1 * ic1eq + a2 * v3;
            const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0 * v1 - ic1eq;
            ic2eq = 2.0 * v2 - ic2eq;
            return static_cast<float>(m0 * v0 + m1 * v1 + m2 * v2);
        }

        // Exact magnitude-squared at tan(w/2) = tan(pi * f / sr)
        inline double magnitudeSq(double tanHalfW) const noexcept {
            const double t = tanHalfW * invG;
            const double t2 = t * t;
            const double nr = (m0 + m2) - m0 * t2;
            const double ni = (m0 * k + m1) * t;
            const double dr = 1.0 - t2;
            const double di = k * t;
            const double denom = dr * dr + di * di;
            return (nr * nr + ni * ni) / (denom > 1e-30 ? denom : 1e-30);
        }
    };

    // Double-precision TPT 1-pole filter (trapezoidal integrator)
    struct TptOnePole {
        double g = 0.0, invG = 1.0, a = 0.0, s = 0.0;

        void reset() noexcept { s = 0.0; }
        void setCutoff(double sr, double freq) noexcept;

        inline float processLPF(float x) noexcept {
            const double v = (static_cast<double>(x) - s) * a;
            const double y = v + s;
            s = y + v;
            return static_cast<float>(y);
        }

        inline float processHPF(float x) noexcept {
            const double xd = static_cast<double>(x);
            const double v = (xd - s) * a;
            const double lp = v + s;
            s = lp + v;
            return static_cast<float>(xd - lp);
        }

        inline double hpfMagnitudeSq(double tanHalfW) const noexcept {
            const double t = tanHalfW * invG;
            const double t2 = t * t;
            return t2 / (t2 + 1.0);
        }
    };

    // Shared filter Q & topology constants (single source of truth for DSP + UI curve):
    //  * Classic: Constant-Q (kClassicQ = sqrt(2), 1-octave ISO) on bands, Butterworth kQ on shelves/HPF/LPF.
    //  * API:     Proportional-Q on bands: Q = kApiBaseQ * 10^(|gainDb| / 20), Butterworth kQ on shelves/HPF/LPF.
    //  * SSL:     4000-G focus Q on bands + gentle shelf Q + 3rd-order (18 dB/oct) HPF + kSslLpfQ LPF.
    // HPF <= kHpfOffHz and LPF >= kLpfOffHz are bypassed.
    static constexpr double kQ = 0.70710678118654752;
    static constexpr double kClassicQ = 1.41421356237309505;
    static constexpr double kApiBaseQ = 0.65;
    static constexpr double kSslBaseQ = 0.85;
    static constexpr double kSslMaxDeltaQ = 2.65;
    static constexpr double kSslQExp = 1.35;
    static constexpr double kSslMidFocus = 1.12;
    static constexpr double kSslShelfBaseQ = 0.78;
    static constexpr double kSslShelfDeltaQ = 0.22;
    static constexpr double kSslLpfQ = 0.76;
    static constexpr float kHpfOffHz = 22.0f;
    static constexpr float kLpfOffHz = 19800.0f;

    static double getEffectiveQ(int band, double gainDb, EqMode mode) noexcept;
    static double bandQ(int band, double gainDb) noexcept { return getEffectiveQ(band, gainDb, EqMode::Api); }

    static void designBandFilter(TptSvf& svf, double sampleRate, int band, double gainDb, EqMode mode) noexcept;
    static void designHpfFilters(TptSvf& hpf2, TptOnePole& hpf1, double sampleRate, double hpfHz, EqMode mode) noexcept;
    static void designLpfFilter(TptSvf& lpf2, double sampleRate, double lpfHz, EqMode mode) noexcept;

    static void evaluateResponseDb(double sampleRate,
                                   const std::array<float, kNumBands>& gainsDb,
                                   float hpfHz,
                                   float lpfHz,
                                   const float* freqsHz,
                                   float* outDb,
                                   int numPoints,
                                   EqMode mode = EqMode::Api) noexcept;

    void prepare(double sampleRate);
    void reset();   // clears filter state; next process() snaps smoothing to the targets
    void process(juce::AudioBuffer<float>& buffer,
                 bool enabled,
                 const std::array<float, kNumBands>& gainsDb,
                 float hpfHz,
                 float lpfHz,
                 EqMode mode = EqMode::Api,
                 bool analogColor = false);

private:
    static constexpr int kSubBlock = 32;   // smoothing / coefficient update granularity
    void setBandCoeffs(int band, EqMode mode);
    void setHpfCoeffs(EqMode mode);
    void setLpfCoeffs(EqMode mode);
    void resetAnalogState() noexcept;

    double sampleRate_ = 48000.0;
    std::array<std::array<TptSvf, kNumBands>, 2> bands_;
    std::array<TptSvf, 2> hpf_, lpf_;
    std::array<TptOnePole, 2> hpf1_;                // 3rd-order HPF stage for SSL (18 dB/oct), kept warm
    std::array<float, kNumBands> curDb_{};          // smoothed band gains (dB)
    std::array<float, kNumBands> coefDb_{};         // gains the band coefficients were computed for
    std::array<bool, kNumBands> bandActive_{};
    float curHpf_ = 20.0f, curLpf_ = 20000.0f, coefHpf_ = -1.0f, coefLpf_ = -1.0f;
    EqMode coefMode_ = EqMode::Api;
    bool hpfActive_ = false, lpfActive_ = false;
    bool snap_ = true;
    float smoothCoef_ = 0.0f;                       // per sub-block one-pole coefficient (tau ~ 15 ms)
    std::array<float, kNumBands> prevDb_{};         // targets of the previous process() call (in-block ramp start)
    float prevHpf_ = 20.0f, prevLpf_ = 20000.0f;
    int subPos_ = 0;                                // position inside the 32-sample update grid (kept across calls)
    float hpfMix_ = 0.0f, lpfMix_ = 0.0f;           // bypass <-> filter crossfade (filters always run "warm")
    float hpf1Mix_ = 0.0f;                          // 12 <-> 18 dB/oct HPF crossfade (SSL mode)
    float analogMix_ = 0.0f;                        // clean <-> 2x-oversampled analog color crossfade
    float mixStep_ = 0.0f;                          // per-sample crossfade step (5 ms)

    // 2x oversampled frequency-weighted analog color stage (zero allocation)
    std::array<Oversampler2x, 2> os_;
    std::array<TptOnePole, 2> apiLpf_;              // 1800 Hz weight (API warm even-harmonic low-mid)
    std::array<TptOnePole, 2> sslHpf_;              // 140 Hz weight (SSL console mid-focus)
    std::array<TptOnePole, 2> sslLpf_;              // 4500 Hz weight
    std::array<TptOnePole, 2> dcBlock_;             // 7 Hz DC blocker after asymmetric saturation
    std::array<std::array<float, 2>, 2> dryDelay2_{}; // 2-sample alignment for clean <-> analog crossfade
    bool wasAnalogActive_ = false;
};

// 6b. API 550B — 4-Band Stepped Proportional-Q Parametric EQ + 50Hz/15kHz Filter
struct Api550bParams {
    std::array<int, 4> freqIdx = {3, 3, 2, 3}; // defaults: 100 Hz, 240 Hz, 3 kHz, 10 kHz
    std::array<float, 4> gainDb = {0.0f, 0.0f, 0.0f, 0.0f}; // -12..+12 dB
    bool lfPeak = false;   // false = Shelf, true = Peak
    bool hfPeak = false;   // false = Shelf, true = Peak
    bool filterOn = false; // 50 Hz HPF + 15 kHz LPF (12 dB/oct Butterworth)
    float outputDb = 0.0f; // -12..+12 dB
};

class Api550bEQ {
public:
    static constexpr int kNumBands = 4;
    static constexpr int kNumFreqSteps = 7;
    static constexpr double kButterworthQ = 0.70710678118654752;
    static constexpr double kFilterHpfHz = 50.0;
    static constexpr double kFilterLpfHz = 15000.0;

    static constexpr std::array<double, kNumFreqSteps> kLfFreqs  = {30.0, 40.0, 50.0, 100.0, 200.0, 300.0, 400.0};
    static constexpr std::array<double, kNumFreqSteps> kLmfFreqs = {75.0, 150.0, 180.0, 240.0, 500.0, 700.0, 1000.0};
    static constexpr std::array<double, kNumFreqSteps> kHmfFreqs = {800.0, 1500.0, 3000.0, 5000.0, 8000.0, 10000.0, 12500.0};
    static constexpr std::array<double, kNumFreqSteps> kHfFreqs  = {2500.0, 5000.0, 7000.0, 10000.0, 12500.0, 15000.0, 20000.0};

    static double bandFreqHz(int band, int idx) noexcept;
    static double getBellQ(double gainDb) noexcept;
    static double getShelfQ(double gainDb) noexcept;

    static void designBand(GraphicEQ9::TptSvf& svf, double sr, int band, double freqHz, double gainDb, bool isPeak) noexcept;
    static void evaluateResponseDb(double sampleRate,
                                   const Api550bParams& p,
                                   const float* freqsHz,
                                   float* outDb,
                                   int numPoints) noexcept;

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, bool enabled, const Api550bParams& p);

private:
    static constexpr int kSubBlock = 32;
    double sampleRate_ = 48000.0;
    std::array<std::array<GraphicEQ9::TptSvf, kNumBands>, 2> bands_;
    std::array<GraphicEQ9::TptSvf, 2> filterHpf_, filterLpf_;
    std::array<float, kNumBands> curDb_{}, coefDb_{}, prevDb_{};
    std::array<float, kNumBands> curFreq_{}, coefFreq_{}, prevFreq_{};
    std::array<bool, kNumBands> bandActive_{};
    bool coefLfPeak_ = false, coefHfPeak_ = false;
    float curOutGain_ = 1.0f, prevOutGain_ = 1.0f;
    float filterMix_ = 0.0f;
    float mixStep_ = 0.0f;
    float smoothCoef_ = 0.0f;
    int subPos_ = 0;
    bool snap_ = true;

    std::array<Oversampler2x, 2> os_;
    std::array<GraphicEQ9::TptOnePole, 2> apiLpf_;
    std::array<GraphicEQ9::TptOnePole, 2> dcBlock_;
};

// 6c. SSL 4000 E/G — 4-Band Console EQ (E: 242 Black Knob / G: 292 Pink Knob) + 18 dB/oct HPF / 12 dB/oct LPF
struct Ssl4000Params {
    bool isGSeries = false;   // false = E (242 Black), true = G (292 Pink)
    float hpfHz = 16.0f;      // 16..350 Hz (<= 16.5 = OUT)
    float lpfHz = 22000.0f;   // 3000..22000 Hz (>= 21800 = OUT)
    float lfFreqHz = 100.0f;  // 30..450 Hz
    float lfGainDb = 0.0f;    // -15..+15 dB
    bool lfBell = false;      // active in E-242
    float lmfFreqHz = 600.0f; // 200..2500 Hz
    float lmfGainDb = 0.0f;   // -15..+15 dB
    float lmfQ = 1.2f;        // 0.5..3.5
    bool lmfDiv3 = false;     // active in G-292
    float hmfFreqHz = 2200.0f;// 600..7000 Hz
    float hmfGainDb = 0.0f;   // -15..+15 dB
    float hmfQ = 1.2f;        // 0.5..3.5
    bool hmfMul3 = false;     // active in G-292
    float hfFreqHz = 8000.0f; // 1500..16000 Hz
    float hfGainDb = 0.0f;    // -15..+15 dB
    bool hfBell = false;      // active in E-242
};

class Ssl4000EQ {
public:
    static constexpr float kHpfOffHz = 16.5f;
    static constexpr float kLpfOffHz = 21800.0f;
    static constexpr double kButterworthQ = 0.70710678118654752;

    static double effectiveLmfFreq(const Ssl4000Params& p) noexcept;
    static double effectiveHmfFreq(const Ssl4000Params& p) noexcept;
    static double getMidQ(double qKnob, double gainDb, bool isGSeries) noexcept;
    static double getShelfQ(double gainDb, bool isGSeries) noexcept;

    static void designLf(GraphicEQ9::TptSvf& svf, double sr, double freqHz, double gainDb, bool isGSeries, bool lfBell) noexcept;
    static void designHf(GraphicEQ9::TptSvf& svf, double sr, double freqHz, double gainDb, bool isGSeries, bool hfBell) noexcept;
    static void designMid(GraphicEQ9::TptSvf& svf, double sr, double freqHz, double qKnob, double gainDb, bool isGSeries) noexcept;
    static void designHpf(GraphicEQ9::TptSvf& hpf2, GraphicEQ9::TptOnePole& hpf1, double sr, double hpfHz) noexcept;
    static void designLpf(GraphicEQ9::TptSvf& lpf2, double sr, double lpfHz) noexcept;

    static void evaluateResponseDb(double sampleRate,
                                   const Ssl4000Params& p,
                                   const float* freqsHz,
                                   float* outDb,
                                   int numPoints) noexcept;

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, bool enabled, const Ssl4000Params& p);

private:
    static constexpr int kSubBlock = 32;
    double sampleRate_ = 48000.0;
    std::array<GraphicEQ9::TptSvf, 2> lf_, lmf_, hmf_, hf_;
    std::array<GraphicEQ9::TptSvf, 2> hpf2_, lpf2_;
    std::array<GraphicEQ9::TptOnePole, 2> hpf1_;

    float curHpf_ = 16.0f, coefHpf_ = -1.0f, prevHpf_ = 16.0f;
    float curLpf_ = 22000.0f, coefLpf_ = -1.0f, prevLpf_ = 22000.0f;
    float curLfF_ = 100.0f, coefLfF_ = -1.0f, prevLfF_ = 100.0f;
    float curLfG_ = 0.0f, coefLfG_ = 0.0f, prevLfG_ = 0.0f;
    float curLmfF_ = 600.0f, coefLmfF_ = -1.0f, prevLmfF_ = 600.0f;
    float curLmfG_ = 0.0f, coefLmfG_ = 0.0f, prevLmfG_ = 0.0f;
    float curLmfQ_ = 1.2f, coefLmfQ_ = 1.2f, prevLmfQ_ = 1.2f;
    float curHmfF_ = 2200.0f, coefHmfF_ = -1.0f, prevHmfF_ = 2200.0f;
    float curHmfG_ = 0.0f, coefHmfG_ = 0.0f, prevHmfG_ = 0.0f;
    float curHmfQ_ = 1.2f, coefHmfQ_ = 1.2f, prevHmfQ_ = 1.2f;
    float curHfF_ = 8000.0f, coefHfF_ = -1.0f, prevHfF_ = 8000.0f;
    float curHfG_ = 0.0f, coefHfG_ = 0.0f, prevHfG_ = 0.0f;

    bool coefG_ = false, coefLfBell_ = false, coefHfBell_ = false;
    bool lfActive_ = false, lmfActive_ = false, hmfActive_ = false, hfActive_ = false;
    bool hpfActive_ = false, lpfActive_ = false;
    float hpfMix_ = 0.0f, lpfMix_ = 0.0f;
    float mixStep_ = 0.0f;
    float smoothCoef_ = 0.0f;
    int subPos_ = 0;
    bool snap_ = true;

    std::array<Oversampler2x, 2> os_;
    std::array<GraphicEQ9::TptOnePole, 2> sslHpf_;
    std::array<GraphicEQ9::TptOnePole, 2> sslLpf_;
    std::array<GraphicEQ9::TptOnePole, 2> dcBlock_;
};

// 6d. Neve 1073 — 3-band inductor-style console EQ (stepped, reciprocal) + 18 dB/oct HPF,
//     Marinair input/output transformer colour.
//     HPF 50/80/160/300 Hz | LF shelf 35/60/110/220 Hz ±16 dB | MID peak 360/700/1.6k/3.2k/4.8k/7.2k Hz ±18 dB
//     | HF shelf 12 kHz ±16 dB.
struct Neve1073Params {
    int hpfIdx = 0;          // 0 = OUT, 1..4 = 50/80/160/300 Hz
    int lfIdx = 1;           // 0..3 = 35/60/110/220 Hz
    float lfGainDb = 0.0f;   // -16..+16 (2 dB detents)
    int midIdx = 2;          // 0..5 = 360/700/1600/3200/4800/7200 Hz
    float midGainDb = 0.0f;  // -18..+18 (3 dB detents)
    float hfGainDb = 0.0f;   // -16..+16 (2 dB detents)
    float inputDb = 0.0f;    // -12..+18 drive into the input transformer
    float outputDb = 0.0f;   // -12..+12 output trim
};

class Neve1073EQ {
public:
    static constexpr int kNumHpf = 5;
    static constexpr int kNumLf = 4;
    static constexpr int kNumMid = 6;
    static constexpr std::array<double, kNumHpf> kHpfHz = {0.0, 50.0, 80.0, 160.0, 300.0};
    static constexpr std::array<double, kNumLf>  kLfHz  = {35.0, 60.0, 110.0, 220.0};
    static constexpr std::array<double, kNumMid> kMidHz = {360.0, 700.0, 1600.0, 3200.0, 4800.0, 7200.0};
    static constexpr double kHfHz = 12000.0;

    static double getMidQ(double gainDb) noexcept;   // gently proportional (wider at low gain)
    static double getLfShelfQ() noexcept;            // inductor LF shelf: slight overshoot at the corner
    static double getHfShelfQ() noexcept;

    static void designHpf(GraphicEQ9::TptSvf& hpf2, GraphicEQ9::TptOnePole& hpf1, double sr, double hz) noexcept;
    static void designLf(GraphicEQ9::TptSvf& svf, double sr, double hz, double gainDb) noexcept;
    static void designMid(GraphicEQ9::TptSvf& svf, double sr, double hz, double gainDb) noexcept;
    static void designHf(GraphicEQ9::TptSvf& svf, double sr, double gainDb) noexcept;

    static void evaluateResponseDb(double sampleRate, const Neve1073Params& p,
                                   const float* freqsHz, float* outDb, int numPoints) noexcept;

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, bool enabled, const Neve1073Params& p);

private:
    static constexpr int kSubBlock = 32;
    double sampleRate_ = 48000.0;
    std::array<GraphicEQ9::TptSvf, 2> lf_, mid_, hf_, hpf2_;
    std::array<GraphicEQ9::TptOnePole, 2> hpf1_;

    float curLfF_ = 60.0f, curMidF_ = 1600.0f, curHpf_ = 0.0f;
    float curLfG_ = 0.0f, curMidG_ = 0.0f, curHfG_ = 0.0f;
    float curIn_ = 1.0f, curOut_ = 1.0f;
    float coefLfF_ = -1.0f, coefMidF_ = -1.0f, coefHpf_ = -1.0f;
    float coefLfG_ = 0.0f, coefMidG_ = 0.0f, coefHfG_ = 0.0f;
    bool lfActive_ = false, midActive_ = false, hfActive_ = false, hpfActive_ = false;
    float hpfMix_ = 0.0f, mixStep_ = 0.0f;
    float smoothCoef_ = 0.0f, gainSmooth_ = 0.0f;
    int subPos_ = 0;
    bool snap_ = true;

    // Transformer colour (2x oversampled): input stage = LF-weighted core saturation, output = light class-A
    std::array<Oversampler2x, 2> osIn_, osOut_;
    std::array<GraphicEQ9::TptOnePole, 2> coreLp_;   // splits the LF band that saturates earlier (at 2x rate)
    std::array<GraphicEQ9::TptOnePole, 2> dcBlock_;
};

// 7. Stereo Doubler
// Reference-style doubler (measured 19.12.2026): L stays exactly dry,
// R = mono sum (L+R)/2 through a CONSTANT delay = Spread (3..20 ms). No LFO, no EQ.
// Active only in Mono input mode; in Stereo mode it is bypassed (with a short fade).
class StereoDoubler {
public:
    static constexpr float kMinSpreadMs = 3.0f;
    static constexpr float kMaxSpreadMs = 20.0f;
    // Reference R level: +1.30 dB over the dry mono sum (noise 1.36 dB minus its 0.06 dB common offset; DI 1.27-1.34 dB)
    static constexpr float kWetGain = 1.1614f; // 10^(1.30/20)

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer, bool enabled, float spreadMs, bool stereoMode);

private:
    double sampleRate_ = 48000.0;
    std::vector<float> delayLine_;
    int writePos_ = 0;
    int mask_ = 4095;
    float curDelay_ = -1.0f;   // smoothed delay, samples (<0 = snap on first use)
    float wetGain_ = 0.0f;     // 0 = R dry (bypass), 1 = R fully replaced by delayed mono sum
    float delayCoef_ = 0.0f;   // one-pole coefficient for delay slew
    float maxSlew_ = 0.05f;    // max |d delay / d n| (limits pitch glitch while turning Spread)
    float gainStep_ = 0.0f;
};

// 8. DLY (Tape-Saturated Stereo / Ping-Pong Delay)
// Routing/timing follow the measured reference (fixes/delay.md):
//  - Ping Pong: input = mono sum (L+R)/2, L repeats at T, 3T, 5T…, R at 2T, 4T… (R = L delayed by T);
//  - every repeat (including the first) passes the Tone filter (Butterworth HPF + LPF) and the tape saturator;
//  - Mix law: wet = min(1, m/0.75), dry = min(1, (1-m)/0.25).
class TapeDelayPedal {
public:
    static constexpr float kMinDelayMs = 20.0f;
    static constexpr float kMaxDelayMs = 4000.0f;   // 1/2 at 30 BPM; buffer is sized for it in prepare()
    static constexpr int kNumNotes = 8;             // order = choices of param "dlyNote"
    // Host-sync note value -> ms (bpm clamped to 30..300). 0=1/2 1=1/4D 2=1/4 3=1/4T 4=1/8D 5=1/8 6=1/8T 7=1/16
    static float noteToMs(int noteIdx, double bpm) noexcept;
    // Feedback knob 0..1 -> loop gain (calibrated to the reference per-repeat decay; 1.0 -> 0.942, no runaway)
    static float feedbackToLoopGain(float feedback) noexcept;

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>& buffer,
                 bool enabled,
                 float timeMs,
                 float feedback,
                 float tone,
                 float tapeDrive,
                 float mix,
                 bool pingPong);

private:
    void clearLines() noexcept;

    double sampleRate_ = 48000.0;
    std::array<std::vector<float>, 2> delayLine_;
    int writePos_ = 0;
    int mask_ = 131071;
    float wowPhase_ = 0.0f;
    float smoothedTimeSamples_ = 18000.0f;
    float timeCoef_ = 0.0004f;     // one-pole glide of the delay time (tau 50 ms, tape-style, no clicks)
    bool timeInitialised_ = false; // first block after reset snaps to the target time
    bool wasEnabled_ = false;      // lines are cleared on re-enable (no stale repeats)
    float enableGain_ = 0.0f;
    float enableStep_ = 1.0f / 480.0f; // 10 ms linear bypass ramp
    bool firstBlock_ = true;
    // Automation smoothing (20.12.2026): time target, feedback, drive and mix ramp linearly across the block
    // from the previous block's values (no per-block steps -> no zipper); snapped on reset/re-enable.
    float prevTargetSamples_ = 0.0f;
    float prevG_ = 0.0f, prevDrive_ = 0.0f, prevMix_ = 0.0f;
    float lastTone_ = -1.0f;
    std::array<SimpleBiquad, 2> fbLpf_, fbHpf_;
};

// 9. Live Chromatic Guitar Tuner (Lock-free telemetry)
class ChromaticTuner {
public:
    struct Reading {
        bool valid = false;
        float freqHz = 0.0f;
        int midiNote = 0;
        float cents = 0.0f;
    };

    void prepare(double sampleRate);
    void reset();
    void pushSamples(const float* monoData, int numSamples);
    Reading getReading() const noexcept;

private:
    void analyzeFrame();

    double sampleRate_ = 48000.0;
    static constexpr int kFrameSize = 2048;
    std::array<float, kFrameSize> ring_{};
    int writePos_ = 0;
    int hopCount_ = 0;

    std::atomic<bool> valid_{false};
    std::atomic<float> freqHz_{0.0f};
    std::atomic<int> midiNote_{0};
    std::atomic<float> cents_{0.0f};
};

} // namespace buzzrig
