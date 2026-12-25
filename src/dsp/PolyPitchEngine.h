#pragma once

#include "AsymmetricWindow.h"
#include "RealFFT.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace polypitch {

enum class QualityMode : int {
    Tight = 0,     // ~10.6 ms @ 48 kHz (N=4096, M=512, H=128) - ultra-snappy live riffing
    Balanced = 1,  // ~16.0 ms @ 48 kHz (N=4096, M=768, H=192) - low-latency sweet spot
    Ultra = 2      // ~21.3 ms @ 48 kHz (N=8192, M=1024, H=256) - extreme chord & 8-string clarity
};

struct EngineParams {
    float semitones = 0.0f;         // [-24.0, +24.0], typically -12..+12
    float fineCents = 0.0f;         // [-100.0, +100.0]
    float mix = 1.0f;               // [0.0, 1.0] (1.0 = 100% wet transpose)
    float formantPreserve = 0.65f;  // [0.0, 1.0] spectral envelope / pickup tone preservation
    float transientPreserve = 0.85f;// [0.0, 1.0] attack sharpness & vertical phase locking
    float inputGainDb = 0.0f;       // [-18.0, +18.0]
    float outputGainDb = 0.0f;      // [-18.0, +18.0]
    bool stereoLink = true;         // link peak tracking & inter-channel phase across L/R
    bool chugMode = false;          // tight palm-mute low-end & pick-attack enhancer
    QualityMode mode = QualityMode::Balanced;
};

/**
 * Custom Polyphonic Guitar/Bass Pitch Shifter Engine.
 *
 * Key architectural pillars:
 *  1. Exact-COLA Asymmetric Analysis-Synthesis STFT (2048/4096-pt resolution at 10-21 ms latency)
 *  2. Stereo-linked Parabolic Peak Detection & Peak-to-Peak Instantaneous Frequency Tracking
 *  3. Rigid Peak Translation with 7-tap Windowed-Sinc Fractional-Bin Interpolation (zero AM warble)
 *  4. Transient Onset Detection with Sample-Accurate Vertical Phase Alignment (razor-sharp palm mutes)
 *  5. Upper-Envelope Bark-Band Formant Preservation (preserves guitar pickup resonance when down-tuned)
 *  6. Residual Broadband Gap Filling for Upward Shifts + Nyquist Anti-Aliasing + 10 Hz Sub-Rumble / DC HPF
 *
 * Strictly zero heap allocations inside process().
 */
class PolyPitchEngine {
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kMaxFFTSize = 16384;
    static constexpr int kMaxBins = kMaxFFTSize / 2 + 1;
    static constexpr int kMaxPeaks = 2048;
    static constexpr int kNumFormantBands = 32;

    PolyPitchEngine();

    // Allocates the FFT setups for every mode at this sample rate; setParams() may then change the mode
    // on the audio thread without heap or FFT setup calls.
    void prepare(double sampleRate, int numChannels, QualityMode mode = QualityMode::Balanced);
    void reset();

    void setParams(const EngineParams& params);
    const EngineParams& getParams() const noexcept { return params_; }

    int getLatencySamples() const noexcept { return latencySamples_; }
    // The latency a mode has at a sample rate, without touching an engine (safe from any thread).
    static int latencySamplesFor(double sampleRate, QualityMode mode) noexcept;
    double getLatencyMs() const noexcept {
        return sampleRate_ > 0.0 ? (1000.0 * static_cast<double>(latencySamples_) / sampleRate_) : 0.0;
    }

    /**
     * Process an arbitrary audio block (in-place or out-of-place).
     * Completely real-time safe (no allocations, no locks).
     */
    void process(const float* const* inputs, float* const* outputs, int numChannels, int numSamples);

    /**
     * Dual-mono shortcut (on by default): while both inputs have been bit-identical over the whole analysis
     * frame, each hop computes channel 0 once and reuses it for channel 1. The output is bit-identical to
     * processing both channels; switching it off exists for the test that proves that.
     */
    void setDualMonoShortcut(bool enabled) noexcept { dualMonoShortcut_ = enabled; }
    uint64_t getSharedHopCount() const noexcept { return sharedHopCount_; }
    // Hops in which the two-partial model (09-hq-low) rendered at least one pair.
    uint64_t getLowPairHopCount() const noexcept { return lowPairHopCount_; }

    // Lightweight telemetry for GUI visualization (lock-free friendly snapshot)
    float getLastTransientActivity() const noexcept { return lastTransientActivity_; }
    float getLastChugActivity() const noexcept { return lastChugActivity_; }
    float getLastInputLevelDb() const noexcept { return lastInputLevelDb_; }
    float getLastOutputLevelDb() const noexcept { return lastOutputLevelDb_; }
    void copyDisplaySpectrum(float* dest, int numPoints) const noexcept;

private:
    struct Peak {
        int bin = 0;            // integer bin index
        int measBin = 0;        // bin the trajectory's phase is measured at (held, may differ from `bin`)
        float exactBin = 0.0f;  // parabolic fractional bin
        float omega = 0.0f;     // instantaneous angular frequency (rad/sample)
        float mag = 0.0f;       // linked magnitude
        int domChannel = 0;     // channel with larger energy at this peak
        int roiLo = 0;          // region of influence lower bound (inclusive)
        int roiHi = 0;          // region of influence upper bound (inclusive)
        float synthPhase = 0.0f;// accumulated synthesis phase for dominant channel
        float prevOmegaShifted = 0.0f;
        float analysisPhase = 0.0f; // phase of the dominant channel at `measBin` in this frame
    };

    struct BiquadHPF {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1 = 0.0, z2 = 0.0;

        void configure(double sampleRate, double cutoffHz);
        void reset() { z1 = z2 = 0.0; }
        inline float process(float x) noexcept {
            const double xd = static_cast<double>(x);
            const double y = b0 * xd + z1;
            z1 = b1 * xd - a1 * y + z2;
            z2 = b2 * xd - a2 * y;
            return static_cast<float>(y);
        }
    };

    // Cytomic TPT State Variable Filter: unconditionally stable under per-sample modulation
    struct TptSvf {
        float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, m1 = 0.0f;
        float ic1eq = 0.0f, ic2eq = 0.0f;

        void reset() noexcept { ic1eq = ic2eq = 0.0f; }
        void setStandard(double sampleRate, double cutoffHz, double q) noexcept;
        void setBell(double sampleRate, double cutoffHz, double q, double gainDb) noexcept;
        inline void setBellGainFast(float q, float gainDb) noexcept {
            // Reuses precomputed g; ln(10)/40 = 0.05756462732485115
            const float A = std::exp(gainDb * 0.0575646273f);
            k = 1.0f / std::max(q * A, 1e-4f);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
            m1 = k * (A * A - 1.0f);
        }

        inline float processHPF(float v0) noexcept {
            const float v3 = v0 - ic2eq;
            const float v1 = a1 * ic1eq + a2 * v3;
            const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0f * v1 - ic1eq;
            ic2eq = 2.0f * v2 - ic2eq;
            return v0 - k * v1 - v2;
        }

        inline float processBPF(float v0) noexcept {
            const float v3 = v0 - ic2eq;
            const float v1 = a1 * ic1eq + a2 * v3;
            const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0f * v1 - ic1eq;
            ic2eq = 2.0f * v2 - ic2eq;
            return k * v1; // unit-gain peak at cutoff
        }

        inline float processBell(float v0) noexcept {
            const float v3 = v0 - ic2eq;
            const float v1 = a1 * ic1eq + a2 * v3;
            const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0f * v1 - ic1eq;
            ic2eq = 2.0f * v2 - ic2eq;
            return v0 + m1 * v1;
        }
    };

    struct ChugChannelState {
        TptSvf tightHpf;     // ~68 Hz Butterworth-tight sub-bass cleanup
        TptSvf boxCutBell;   // ~360 Hz anti-boxiness cut
        TptSvf focusBell;    // ~1750 Hz pick/mid tight boost
        TptSvf dynChugBell;  // ~185 Hz dynamic palm-mute boom control
        TptSvf detLowMid;    // ~185 Hz sidechain detector BPF
        TptSvf detAttack;    // ~2400 Hz pick-attack detector BPF

        float envFull = 0.0f;
        float envLowMid = 0.0f;
        float envAtkFast = 0.0f;
        float envAtkSlow = 0.0f;
        float smoothedDynCutDb = 0.0f;
        float smoothedAtkBoost = 0.0f;

        void reset() noexcept {
            tightHpf.reset();
            boxCutBell.reset();
            focusBell.reset();
            dynChugBell.reset();
            detLowMid.reset();
            detAttack.reset();
            envFull = envLowMid = envAtkFast = envAtkSlow = 0.0f;
            smoothedDynCutDb = smoothedAtkBoost = 0.0f;
        }
    };

    void configureChugFilters(double sampleRate);

    void configureGeometry(double sampleRate, QualityMode mode);
    void buildFormantBands();
    void processHop(int activeChannels);
    bool detectTransient(int activeChannels, float& onsetOffsetSamples);
    void estimateSpectralEnvelope();
    void detectAndTrackPeaks(int activeChannels, bool isTransient, float onsetOffset, float pitchRatio);
    void synthesizeShiftedSpectrum(int activeChannels, float pitchRatio, bool sharedMono);

    static inline float wrapPhase(float angle) noexcept;
    static void computeSincKernel11(float dFrac, float kernel[11]) noexcept;

    double sampleRate_ = 48000.0;
    int numChannels_ = 2;
    QualityMode currentMode_ = QualityMode::Balanced;
    EngineParams params_;

    AsymmetricWindow window_;       // capacity for the largest mode, rebuilt in place on a mode change
    std::array<RealFFT, 2> fftBank_; // the two sizes of the current sample rate: Tight / Balanced, Ultra
    RealFFT* fft_ = nullptr;         // the one of the current mode
    int fftSize_ = 2048;
    int numBins_ = 1025;
    int synthSize_ = 768;
    int hopSize_ = 192;
    int latencySamples_ = 767;

    // Smoothed real-time parameters
    float smoothedPitchRatio_ = 1.0f;
    float prevPitchRatio_ = 1.0f;
    float smoothedMix_ = 1.0f;
    float smoothedInGain_ = 1.0f;
    float smoothedOutGain_ = 1.0f;

    // Streaming ring buffers (power-of-2 masked)
    static constexpr int kRingSize = 32768;
    static constexpr int kRingMask = kRingSize - 1;
    std::array<std::vector<float>, kMaxChannels> inRing_;
    std::array<std::vector<float>, kMaxChannels> outRing_;
    std::array<std::vector<float>, kMaxChannels> dryDelay_;
    int inWritePos_ = 0;
    int outReadPos_ = 0;
    int dryPos_ = 0;
    int hopCounter_ = 0;

    // Trailing samples (saturated at kRingSize) over which both input rings hold the same bits.
    int identicalRun_ = kRingSize;
    bool dualMonoShortcut_ = true;
    uint64_t sharedHopCount_ = 0;

    // Per-hop working buffers (pre-allocated)
    std::vector<float> fftTimeBuf_;
    std::array<std::vector<float>, kMaxChannels> specRe_;
    std::array<std::vector<float>, kMaxChannels> specIm_;
    std::array<std::vector<float>, kMaxChannels> outRe_;
    std::array<std::vector<float>, kMaxChannels> outIm_;
    std::array<std::vector<float>, kMaxChannels> mag_;
    std::array<std::vector<float>, kMaxChannels> prevSpecRe_; // previous frame, for its phase at peak bins
    std::array<std::vector<float>, kMaxChannels> prevSpecIm_;
    std::array<std::vector<float>, kMaxChannels> prevMag_;

    std::vector<float> linkedMag_;
    std::vector<float> prevLinkedMag_;
    std::vector<float> binCoverage_;
    std::vector<float> nyquistTaper_;

    // Peak tracking buffers
    std::vector<Peak> peaks_;
    std::vector<Peak> prevPeaks_;
    int numPeaks_ = 0;
    int numPrevPeaks_ = 0;
    bool hasPrevFrame_ = false;

    // Transient detector state
    float runningFluxEma_ = 0.0f;
    int transientCooldownHops_ = 0;
    float lastTransientActivity_ = 0.0f;

    // Formant upper-envelope (Bark/log-spaced bands)
    std::array<int, kNumFormantBands + 1> bandEdges_{};
    std::array<float, kNumFormantBands> bandCenters_{};
    std::array<float, kNumFormantBands> bandEnvLog_{};
    std::vector<float> envLog_;
    std::vector<float> smoothEnvLog_;
    float prevFormantEnergyScale_ = 1.0f;

    // Synthesis-support energy compensation (processHop step 7). Per-peak ROI phase rotation and
    // shifting smears dense/noisy content across the whole N-point frame, so part of the (preserved)
    // spectral energy lands outside the short M-sample synthesis support and is discarded by w_s.
    // Matching the support energy fraction of the input frame removes the ~-1.3 dB loss on DI.
    // Energies are measured on the analytic signal (real + quadrature IFFT) so that low notes whose
    // period approaches M do not make the measured energy oscillate with phase (-> AM sidebands).
    std::array<std::vector<float>, kMaxChannels> synthTimeBuf_;
    std::vector<float> quadRe_;   // 90-degree rotated spectrum (quadrature / Hilbert part) scratch
    std::vector<float> quadIm_;
    std::vector<float> quadTime_;
    // Channel 0 support-energy terms (input, output, their quadratures), replayed for channel 1 on shared hops
    // so that the energy sums accumulate in the same order as with two computed channels.
    std::array<std::vector<double>, 4> supportTerms_;
    double supportTargetEma_ = 0.0;
    double supportActualEma_ = 0.0;
    float supportGain_ = 1.0f;

    // Onset-aligned phase init for new / re-articulated peaks (20.12.2026, tr_m12_A01 HQ).
    // A peak without a predecessor, or whose magnitude jumped > kReartRatio within one hop (same-pitch
    // re-articulation, legato), used to keep its analysis phase at the frame origin n0; inter-partial
    // coherence of the new attack then lands at n0 + d / ratio instead of at the onset n0 + d.
    // Time reassignment (STFT with (n - n0) * w_a) gives each such peak its energy centroid; the
    // table onsetCentroid_[d] (centroid of w_a over frame[d .. N-1]) inverts it to the onset position d
    // of a partial starting at d. Used only when the onset lies in the newest half of the synthesis
    // support [n0, N), otherwise the phase stays locked at n0 as before.
    static constexpr float kReartRatio = 2.0f;
    std::array<std::vector<float>, kMaxChannels> timeRe_;
    std::array<std::vector<float>, kMaxChannels> timeIm_;
    std::vector<float> timeWeightBuf_;
    std::vector<double> onsetCentroid_;
    bool reassignValid_ = false;
    float peakOnsetOffset(const Peak& pk) const noexcept;

    // Held phase measurement bin (09-hq-phase). The state lives in the Peak history of the instance, so reset(),
    // silence (no peak) and an attack drop it. Range in FFT bins: a peak or its held bin farther than this has
    // moved. The stationary criteria of the report hold for 0.85 .. 1.0 only.
    static constexpr float kAnchorRange = 0.9f;
    static constexpr float kAnchorWeakRatio = 0.3f; // held bin magnitude against the current maximum

    // Phase is only ever read at peak bins (a few hundred of thousands), so it is computed on demand.
    static float binPhase(const std::vector<float>& re, const std::vector<float>& im, int bin) noexcept {
        return std::atan2(im[static_cast<size_t>(bin)], re[static_cast<size_t>(bin)]);
    }

    // Two close low partials (09-hq-low, Ultra only). 5 .. 15 Hz apart they merge into one lobe of the frame, which
    // rigid translation cannot shift correctly. Over the last hops a bin of such a lobe obeys
    // X(m) = c1 X(m - D) + c2 X(m - 2 D), whose roots are the two frequencies. While that model and the current frame
    // agree, both partials are taken out of the spectrum and written back, each at its own shifted frequency.
    using Cplx = std::complex<float>;
    static constexpr int kLowBins = 64;    // bins kept: up to kLowMaxHz at any sample rate from 44.1 kHz
    static constexpr int kLowHistory = 64; // hops kept, >= kLowFitHops + 2 * kLowDelayHops
    static constexpr int kLowFitHops = 48;
    static constexpr int kLowDelayHops = 4;
    static constexpr int kMaxLowPairs = 4;
    static constexpr float kLowMinHz = 45.0f, kLowMaxHz = 200.0f;
    struct LowPair {
        float f[2] = {0.0f, 0.0f};     // bins
        float theta[2] = {0.0f, 0.0f}; // rotation applied to each partial
        int count = 0;                 // consecutive hops with the same two frequencies
        bool seen = false;
    };
    static constexpr int kLowConfirmHops = 8;
    std::array<std::vector<Cplx>, kMaxChannels> lowHistory_; // kLowHistory x kLowBins
    std::array<std::vector<float>, kMaxChannels> restRe_, restIm_; // spectrum without the modelled partials
    std::array<LowPair, kMaxLowPairs> lowPairs_{};
    int lowPos_ = 0, lowCount_ = 0;
    uint64_t lowPairHopCount_ = 0;

    Cplx windowTransform(float deltaBins) const noexcept;
    bool solveLowPair(int ch, const float f[2], Cplx amp[2], float& residual) const noexcept;
    bool fitLowFrequencies(int activeChannels, int bin, float f[2]) const noexcept;
    void trackLowPairs(int activeChannels);
    bool renderLowPairs(int builtChannels, float pitchRatio);
    float formantGainFor(int srcBin, int dstBin) const noexcept;

    // Post-processing DC / sub-rumble filter on wet path
    std::array<BiquadHPF, kMaxChannels> wetHpf_;

    // 09-hq-stop-di: decay-only output envelope limiter. The long analysis window keeps smearing a note
    // after a hard stop, so the wet path stays above the (delay-aligned) dry input for tens of ms. While the
    // dry envelope is >=15 dB below its own 100 ms peak (decay state) and no attack is coming, the wet
    // short-term power is held to dry + 3 dB. Attack detection looks ahead by the engine latency,
    // capped at 15 ms in Ultra mode.
    struct TailLimiter {
        float eDry = 0.0f, eWet = 0.0f, eFast = 0.0f, peak = 0.0f, gain = 1.0f;
        int hold = 0;
        void reset() noexcept { eDry = eWet = eFast = peak = 0.0f; gain = 1.0f; hold = 0; }
    };
    std::array<TailLimiter, kMaxChannels> tailLim_;
    float tailAlphaEnv_ = 0.0f, tailAlphaFast_ = 0.0f, tailAtk_ = 0.0f, tailRel_ = 0.0f, tailPeakDecay_ = 0.0f;
    int tailHoldSamples_ = 0;

    // CHUG tightener & dynamic palm-mute shaper state
    std::array<ChugChannelState, kMaxChannels> chugState_;
    float smoothedChugMix_ = 0.0f;
    float chugEnvAtk3ms_ = 0.0f;
    float chugEnvRel65ms_ = 0.0f;
    float chugAtkFastUp_ = 0.0f;
    float chugAtkFastDn_ = 0.0f;
    float chugAtkSlowUp_ = 0.0f;
    float chugAtkSlowDn_ = 0.0f;
    float lastChugActivity_ = 0.0f;

    // Display telemetry
    static constexpr int kDisplaySpecBins = 64;
    std::array<float, kDisplaySpecBins> displaySpectrum_{};
    float lastInputLevelDb_ = -96.0f;
    float lastOutputLevelDb_ = -96.0f;
    uint32_t rngState_ = 0x12345678u;
};

} // namespace polypitch
