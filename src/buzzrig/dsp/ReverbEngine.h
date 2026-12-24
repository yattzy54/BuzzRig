#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "TailLaw.h"
#include "WetDucker.h"

#include <array>
#include <cmath>
#include <vector>

namespace buzzrig {

class LiveScreen;

// 8-channel modulated FDN Reverb, with Legacy mono and independent stereo Shimmer modes.
// Pre-allocates all memory in prepare() so process() is strictly allocation-free.
class FdnShimmerReverb {
public:
    static constexpr int kNumLines = 8;
    enum class Mode { Legacy, Room, Hall, Plate, Shimmer };

    void prepare(double sampleRate, int maxBlockSize = 2048);
    void reset();
    // freeze (Mode::Shimmer only) holds the tail that sounds now, and new notes do not enter it. Pressed on an empty Shimmer, also
    // when it comes pressed with a project or with Shimmer On, it waits for the first note above -40 dBFS, lets the tail build up
    // for a quarter of Decay (0.1 .. 1 s) and holds it then; until then the Shimmer sounds as without it (14-shimmer-freeze).
    // mix 0..1: wet = min(1, mix / 0.75), dry = min(1, (1 - mix) / 0.25) (reference law, see .cpp).
    void process(juce::AudioBuffer<float>& buffer,
                 bool enabled,
                 float decay,
                 float mix,
                 float shimmerAmt,
                 bool darkMode,
                 float lowCutHz,
                 float highCutHz,
                 Mode mode = Mode::Legacy,
                 float duck = 0.0f,
                 float pitchRatio = 2.0f,
                 bool freeze = false);
    // The same sound, and the screen gets the tail alone, what Duck takes away and the state of FREEZE (16-post-live). Between
    // LiveScreen::begin() and end().
    void process(LiveScreen& live, juce::AudioBuffer<float>& buffer, bool enabled, float decay, float mix, float shimmerAmt, bool darkMode,
                 float lowCutHz, float highCutHz, Mode mode, float duck, float pitchRatio = 2.0f, bool freeze = false);
    // Seconds in which the tail falls by 60 dB at this frequency, from the knobs alone: for the screen. The octave feed of Shimmer
    // in Mode::Legacy is not in it.
    static double decayTime(double hz, Mode mode, float decay, float shimmerAmt, bool darkMode, double sampleRate) noexcept;
    // What OFF does to the tail, see TailLaw.h. isRinging(): switched off, and the tail still sounds. Audio thread, both.
    void setTailLaw(TailLaw law) noexcept { tailLaw_ = law; }
    bool isRinging() const noexcept { return ring_ && wasEnabled_ && !on_; }

private:
    // Coefficients and state in double: in float the low cut adds roundoff noise that grows with the sample rate
    // (20 Hz: -61 dB at 96 kHz, 11-amp-double).
    template <typename Sample>
    struct BiquadOf {
        Sample b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        Sample z1 = 0, z2 = 0;

        void reset() noexcept { z1 = z2 = 0; }
        void setHPF(double sr, double freq, double q = 0.70710678) noexcept;
        void setLPF(double sr, double freq, double q = 0.70710678) noexcept;

        inline Sample process(Sample x) noexcept {
            const Sample y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    using Biquad = BiquadOf<double>;

    struct OnePoleLP {
        float a = 0.0f;
        float z = 0.0f;

        void reset() noexcept { z = 0.0f; }
        inline float process(float x) noexcept {
            z = (1.0f - a) * x + a * z;
            return z;
        }
    };

    // In double for the same reason: the 8-12 Hz loop filter in float left -109 dB of noise in the FDN.
    struct OnePoleHP {
        double a = 0.0;
        double xPrev = 0.0;
        double yPrev = 0.0;

        void reset() noexcept { xPrev = yPrev = 0.0; }
        void setCutoff(double sr, double freq) noexcept;
        inline double process(double x) noexcept {
            const double y = a * (yPrev + x - xPrev);
            xPrev = x;
            yPrev = y;
            return y;
        }
    };

    static inline float hermite4(float xm1, float x0, float x1, float x2, float t) noexcept {
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    struct ShimmerShifter {
        std::vector<float> buf;
        int writePos = 0;
        int mask = 0;
        int bufSize = 0;
        float grainSize = 4096.0f;
        float phase0 = 0.0f;
        float phase1 = 0.5f;

        void prepare(double sampleRate, double grainSeconds = 0.085);
        void reset();
        inline float process(float x, float ratio = 2.0f) noexcept {
            if (bufSize <= 0)
                return 0.0f;

            buf[writePos] = x;

            // Advance by the read/write speed difference. Negative increments
            // increase delay for downward shifts; both directions wrap within the grain.
            const float inc = (ratio - 1.0f) / grainSize;
            phase0 += inc;
            if (phase0 >= 1.0f) phase0 -= 1.0f;
            if (phase0 < 0.0f) phase0 += 1.0f;
            phase1 += inc;
            if (phase1 >= 1.0f) phase1 -= 1.0f;
            if (phase1 < 0.0f) phase1 += 1.0f;

            const float d0 = (1.0f - phase0) * grainSize + 2.0f;
            const float d1 = (1.0f - phase1) * grainSize + 2.0f;

            // Hann-squared / raised-cosine window sum = 1.0 at phase offset 0.5
            const float w0 = 0.5f - 0.5f * std::cos(6.283185307f * phase0);
            const float w1 = 0.5f - 0.5f * std::cos(6.283185307f * phase1);

            const float s0 = readHermite(d0);
            const float s1 = readHermite(d1);

            if (++writePos >= bufSize)
                writePos = 0;

            return s0 * w0 + s1 * w1;
        }

        // 4-point 3rd-order Hermite (Catmull-Rom). Was linear: its HF loss depended on the sample rate.
        // delaySamples >= 2 keeps the newest tap (i0 + 2) at or behind writePos.
        inline float readHermite(float delaySamples) const noexcept {
            float r = static_cast<float>(writePos) - delaySamples;
            while (r < 0.0f) r += static_cast<float>(bufSize);
            while (r >= static_cast<float>(bufSize)) r -= static_cast<float>(bufSize);
            int i0 = static_cast<int>(r);
            if (i0 >= bufSize) i0 = bufSize - 1;
            const float frac = r - static_cast<float>(i0);
            const int im1 = (i0 == 0) ? bufSize - 1 : i0 - 1;
            const int i1 = (i0 + 1 >= bufSize) ? i0 + 1 - bufSize : i0 + 1;
            const int i2 = (i0 + 2 >= bufSize) ? i0 + 2 - bufSize : i0 + 2;
            return hermite4(buf[im1], buf[i0], buf[i1], buf[i2], frac);
        }
    };

    template <class ProbeType>
    void run(juce::AudioBuffer<float>& buffer, bool enabled, float decay, float mix, float shimmerAmt, bool darkMode, float lowCutHz,
             float highCutHz, Mode mode, float duck, float pitchRatio, bool freeze, ProbeType probe);
    struct DecayTargets { float mid, high; }; // RT60 of the loop, seconds: at 500 Hz and at 8 kHz
    static DecayTargets decayTargets(Mode mode, float d, float s, bool darkMode) noexcept;
    static double hermiteMagnitude(double w) noexcept;
    void clearAudioState();
    void endTail();
    enum class FreezeStage { released, waiting, gathering, held };
    bool freezeMayHold() noexcept;
    void configureMode(Mode mode) noexcept;
    void updateFilterParams(float lowCutHz, float highCutHz, bool darkMode) noexcept;
    void updateFeedbackParams(float decay, float shimmerAmt, bool darkMode) noexcept;
    static float solveOnePoleAlpha(float targetMag, float omega) noexcept;

    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 2048;

    // Predelay (~51 ms, sample-rate independent)
    std::vector<float> predelayBuf_;
    std::vector<float> predelaySide_;
    int predelayLen_ = 0;
    int predelayWrite_ = 0;
    Mode mode_ = Mode::Legacy;
    float modeGain_ = 1.0f;
    WetDucker ducker_;
    std::array<int, 4> earlySamples_{};

    // 8 FDN delay lines
    std::array<std::vector<float>, kNumLines> delayBufs_;
    std::array<int, kNumLines> delayMaxLen_{};
    std::array<float, kNumLines> delayBaseSamples_{};
    std::array<int, kNumLines> writePos_{};

    // LFO modulation for each delay line
    std::array<float, kNumLines> lfoPhase_{};
    std::array<float, kNumLines> lfoInc_{};
    float lfoDepthSamples_ = 0.0f;
    float interpMag8k_ = 1.0f; // mean |Hermite read| at 8 kHz, divided out of the loop damping

    // Per-line feedback gain and damping filters
    std::array<float, kNumLines> lineGain_{};
    std::array<float, kNumLines> targetLineGain_{};
    std::array<float, kNumLines> targetDampLpA_{};
    std::array<OnePoleLP, kNumLines> dampLP_;
    std::array<OnePoleHP, kNumLines> dampHP_;

    // Shimmer pitch shifter (+12 st) in the feedback loop
    ShimmerShifter shimmer_;
    ShimmerShifter shimmerLeft_, shimmerRight_;
    std::array<std::array<Biquad, 2>, 2> stereoPitchLP_;
    float lastStereoPitchCutoff_ = -1.0f;
    float smoothPitchRatio_ = 2.0f;
    FreezeStage freezeStage_ = FreezeStage::released;
    int freezeGatherLeft_ = 0;
    // Samples until the last value of at least kFreezeEmpty / kFreezeOnset in the lines is overwritten; 0 = there is none. Kept with
    // every write, Shimmer only: looking through the lines when FREEZE is pressed took up to a fifth of a block of 64 at 192 kHz.
    int soundLeft_ = 0, onsetLeft_ = 0;
    bool freezeNeedsOnset_ = false; // FREEZE takes only a tail as loud as a note
    float freezeAmount_ = 0.0f;
    float freezeStep_ = 0.0f;
    float freezePowerCoef_ = 0.0f;
    int freezeSettleSamples_ = 0;
    int freezeHoldSamples_ = 0;
    float freezeWetPower_ = 0.0f;
    float freezeReferencePower_ = 0.0f;
    float freezeWetGain_ = 1.0f;
    std::array<int, kNumLines> frozenDelaySamples_{};
    OnePoleLP shimWetLPL_;
    OnePoleLP shimWetLPR_;
    OnePoleLP shimFeedLP_; // tames the +12 st feed above ~fc so 8 kHz RT60 on Shimmer is not over-fed

    // Input/output tone shaping
    Biquad inHPF_;
    Biquad sideHPF_, sideLPF_;
    Biquad inLPF_;
    Biquad outHPFL_;
    Biquad outHPFR_;
    Biquad outLPFL_;
    Biquad outLPFR_;

    // Enable/disable crossfade state (10 ms linear ramp)
    bool wasEnabled_ = false;
    bool firstBlock_ = true;
    float enableGain_ = 0.0f;
    float enableStep_ = 0.002f;

    // The tail after OFF (TailLaw.h)
    TailLaw tailLaw_ = TailLaw::cut;
    bool ring_ = false, on_ = false;  // the law of the last block that was on; on in the last block
    int tailSamples_ = 0, quiet_ = 0; // since the input has closed; of them, the last ones without a sound
    float release_ = 0.0f;            // 0..1: how much of the extra release is in
    std::array<float, kNumLines> releaseLineGain_{};

    // Parameter smoothing state (15 ms one-pole)
    float smoothCoef_ = 0.0f;
    float smoothSubCoef_ = 0.0f;
    float smoothMix_ = 0.0f;
    float smoothShimmer_ = 0.0f;
    float smoothDecay_ = 0.5f;
    float smoothLowCut_ = 120.0f;
    float smoothHighCut_ = 10000.0f;
    float smoothLogLc_ = 4.787f;  // log(120)
    float smoothLogHc_ = 9.210f;  // log(10000)
    // Previous block's targets: in-block linear ramps of host automation
    float prevTargetMix_ = 0.0f;
    float prevTargetShim_ = 0.0f;
    float prevTargetDecay_ = 0.5f;
    float prevTargetLowCut_ = 120.0f;
    float prevTargetHighCut_ = 10000.0f;
    bool paramsInitialized_ = false;

    // Cached parameters to avoid recomputing coefficients every block
    float lastLowCut_ = -1.0f;
    float lastHighCut_ = -1.0f;
    bool lastFilterDarkMode_ = false;
    bool filterCoeffsValid_ = false;
    float lastDecay_ = -1.0f;
    float lastShimmer_ = -1.0f;
    bool lastFbDarkMode_ = false;
    bool fbParamsValid_ = false;
    bool prepared_ = false;
};

} // namespace buzzrig
