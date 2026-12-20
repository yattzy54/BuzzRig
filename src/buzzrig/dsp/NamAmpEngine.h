#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace nam {
class DSP;
}

namespace buzzrig {

struct NamSlotInfo {
    bool hasModel = false;
    bool isAmpCab = false;
    bool hasLoudness = false;
    double loudnessDb = -18.0;
    double expectedSampleRate = 48000.0;
    int toneId = 0;
    int modelId = 0;
    juce::String displayName;
    juce::String filePath;
    juce::String gear; // "amp", "amp-cab", "pedal", etc.
};

struct AmpChannelParams {
    float gain = 5.0f;       // 0..10
    float bass = 5.0f;       // 0..10
    float mid = 5.0f;        // 0..10
    float treble = 5.0f;     // 0..10
    float presence = 5.0f;   // 0..10
    float depth = 5.0f;      // 0..10
    float master = 5.0f;     // 0..10
    float outputDb = 0.0f;   // Amp Output, dB (−60…+12, 0 dB = reference Output 50 %); post amp, pre EQ/Cab
    bool bright = false;     // Clean bright switch
    bool normalizeNam = true;// Auto loudness calibration for NAM
    bool useNam = true;      // Use loaded NAM if present, else Built-in fallback
};

/**
 * 4-Channel Amplifier Engine (0 = CLEAN, 1 = RUST, 2 = HOT, 3 = BUZZ)
 *
 * Each channel can run:
 *  - A real Neural Amp Modeler (.nam A1/A2) capture loaded from TONE3000 or disk
 *    with lock-free hot-swapping, automatic sample-rate conversion, and loudness calibration.
 *  - Or a built-in multi-stage tube amp model (Clean / Rust / Hot / Buzz) when no .nam is loaded.
 * Interactive Gain / Bass / Mid / Treble / Presence / Depth / Master / Bright controls
 * work musically on both Built-in and NAM modes.
 */
class NamAmpEngine {
public:
    static constexpr int kNumChannels = 4; // Clean, Rust, Hot, Buzz (BuzzÖuter T3K)

    // Built-in amp output trims (dB) applied after the tube stages since state v5 (19.12.2026): calibrate the built-in
    // channels to the reference amp at Amp Output 50 % (= 0 dB) on the SPEC-V2 §7 DI chains (Amp+Cab ΔLUFS ≈ 0, built-in cab
    // with kBuiltinLevelTrimDb); BUZZ follows HOT. Details: fixes/amp-level.md.
    // Saved states < v5 get ampOutput = −trim of their channel so old projects keep their loudness.
    static constexpr std::array<float, kNumChannels> kBuiltinTrimDb = {-1.55f, -10.00f, -8.85f, -8.85f};

    NamAmpEngine();
    ~NamAmpEngine();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    // Thread-safe model loading (call from background or message thread, never audio thread)
    // Returns error message on failure, empty string on success.
    juce::String loadNamModel(int ampChannel,
                              const juce::File& namFile,
                              const juce::String& displayName = {},
                              int toneId = 0,
                              int modelId = 0,
                              const juce::String& gear = "amp");

    void clearNamModel(int ampChannel);
    NamSlotInfo getSlotInfo(int ampChannel) const;

    // Must be called periodically on message thread to free retired NAM instances
    void collectGarbage();

    // Real-time audio thread processing (zero allocations, lock-free)
    void process(juce::AudioBuffer<float>& buffer,
                 int activeAmpChannel,
                 const AmpChannelParams& params,
                 bool stereoInput);

private:
    struct LoadedNam {
        std::unique_ptr<nam::DSP> dspL;
        std::unique_ptr<nam::DSP> dspR;
        double expectedSampleRate = 48000.0;
        double hostSampleRate = 48000.0;
        bool needsResample = false;
        float loudnessScale = 1.0f;
        NamSlotInfo info;

        juce::LagrangeInterpolator upL, upR;
        juce::LagrangeInterpolator downL, downR;
        std::vector<float> resampIn;
        std::vector<float> resampOut;
        std::vector<double> namIn;
        std::vector<double> namOut;

        void prepareForHost(double hostSr, int maxBlock);
        void processMono(float* data, int numSamples, bool isRight, bool applyLoudnessNorm);
    };

    struct Biquad {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void reset() noexcept { z1 = z2 = 0.0f; }
        void setLowShelf(double sr, double freq, double q, double gainDb);
        void setHighShelf(double sr, double freq, double q, double gainDb);
        void setPeak(double sr, double freq, double q, double gainDb);
        void setHPF(double sr, double freq, double q);
        void setLPF(double sr, double freq, double q);

        inline float process(float x) noexcept {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct ToneStack {
        Biquad preBright;
        Biquad preTightHpf;
        Biquad bassShelf;
        Biquad midPeak;
        Biquad trebleShelf;
        Biquad presencePeak;
        Biquad depthShelf;
        Biquad dcBlock;
        Biquad fizzLpf;

        bool coeffsValid = false;
        double lastSr = 0.0;
        int lastChannel = -1;
        bool lastIsNam = false;
        float lastBass = 0.0f;
        float lastMid = 0.0f;
        float lastTreble = 0.0f;
        float lastPresence = 0.0f;
        float lastDepth = 0.0f;
        bool lastBright = false;

        void reset() noexcept;
        void update(double sr, int ampChannel, const AmpChannelParams& p, bool isNamActive);
        // Automation smoothing (20.12.2026): knob-only changes are applied by the caller in 32-sample
        // sub-blocks with interpolated knob values (setToneFilters); structural changes snap via update().
        bool sameStructure(double sr, int ampChannel, const AmpChannelParams& p, bool isNamActive) const noexcept {
            return coeffsValid && lastSr == sr && lastChannel == ampChannel && lastIsNam == isNamActive
                && lastBright == p.bright;
        }
        bool sameKnobs(const AmpChannelParams& p) const noexcept {
            return lastBass == p.bass && lastMid == p.mid && lastTreble == p.treble
                && lastPresence == p.presence && lastDepth == p.depth;
        }
        void setToneFilters(double sr, int ampChannel, float bass, float mid, float treble, float presence, float depth);
    };

    struct BuiltinTubeState {
        Biquad stage1Hpf, stage2Hpf, stage3Lpf, powerLpf;
        Biquad voicingLow, voicingMid;
        Biquad rstPreHpf;   // RUST pre-emphasis before the first stage (fixes/pedal-rust-cab.md)
        float rstPreGain = 1.0f;
        double sr_ = 48000.0;
        int lastVoicingChannel_ = -1;
        float sagEnv = 0.0f;
        void reset() noexcept;
        void prepare(double sr);
        void updateVoicing(int ampChannel) noexcept;
        float processSample(float x, int ampChannel, float gain01, bool bright) noexcept;
    };

    struct Slot {
        std::atomic<LoadedNam*> active{nullptr};
        std::atomic<LoadedNam*> pending{nullptr};
        mutable std::mutex infoMutex;
        NamSlotInfo info;
    };

    static constexpr size_t kRetiredCap = 64;
    std::array<Slot, kNumChannels> slots_;
    std::array<std::atomic<LoadedNam*>, kRetiredCap> retiredSlots_{};
    std::mutex garbageMutex_;
    std::vector<std::unique_ptr<LoadedNam>> garbage_;

    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;

    std::array<ToneStack, 2> toneStack_;
    std::array<BuiltinTubeState, 2> tubeState_;

    int lastAmpChannel_ = -1;
    int crossfadeSamplesRemaining_ = 0;
    int crossfadeTotalSamples_ = 512;

    float gainSmoothCoef_ = 0.005f;
    float smoothedInputGain_ = 1.0f;
    float smoothedMasterGain_ = 1.0f;
    float smoothedTubeGain_ = 0.5f;
    float prevTargetMaster_ = 1.0f; // previous block's master target: in-block linear ramp before the one-pole
    bool smoothInit_ = false;
};

} // namespace buzzrig
