#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <mutex>
#include <vector>

namespace buzzrig {

struct CabSlotInfo {
    bool isCustomIr = false;
    int builtinPreset = 0; // 0 = Clean 2x12, 1 = Rust 4x12 Modern, 2 = Hot 4x12 OS, 3 = BuzzOuter 4x12 Custom
    int toneId = 0;
    int modelId = 0;
    juce::String displayName;
    juce::String filePath;

    // Remembered custom IR so switching away to Clean/Rust/Hot and back to slot 3 restores it
    juce::String lastCustomIrPath;
    juce::String lastCustomIrName;
    int lastCustomToneId = 0;
    int lastCustomModelId = 0;
};

struct CabChannelParams {
    bool enabled = true;
    float levelDb = 0.0f;    // -24..+6 dB
    float pan = 0.0f;        // -1..+1
    float delayMs = 0.0f;    // 0..20 ms (phase alignment)
    bool phaseInvert = false;
    float hpfHz = 65.0f;     // 20..500 Hz
    float lpfHz = 12000.0f;  // 2000..20000 Hz
    float micPos = 0.25f;    // 0.0 (cap center/bright) .. 1.0 (cone edge/dark)
    float micDist = 0.15f;   // 0.0 (close/proximity) .. 1.0 (far/airy)
};

/**
 * Dual Cabinet / Impulse Response Module (Cab A + Cab B)
 *
 * Uses JUCE partitioned FFT Convolution (real-time safe background IR swapping)
 * with built-in studio-voiced guitar cabinet IRs + custom .wav IR loading from
 * TONE3000 or disk + BuzzRig style Mic Position / Distance / Phase / Delay / EQ controls.
 */
class DualCabIR {
public:
    static constexpr int kNumCabs = 2; // Cab A, Cab B
    static constexpr int kNumBuiltinPresets = 4; // 0=Clean 2x12, 1=Rust 4x12, 2=Hot 4x12, 3=BuzzOuter 4x12 Custom
    // Built-in IR level vs the pre-v5 normalisation (RMS 0.38): −2.5 dB matches the reference Dynamic 57 cabs
    // (V2 stage 3, S1 impulse, 80 Hz–8 kHz energy within ±0.2 dB). States < v5 get +2.5 dB on Cab A/B Level.
    static constexpr float kBuiltinLevelTrimDb = -2.5f;

    DualCabIR();
    ~DualCabIR() = default;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    // Load a custom .wav/.aif/.flac IR into slot 0 (Cab A) or 1 (Cab B)
    // Returns empty string on success, error message on failure.
    juce::String loadCustomIR(int cabIndex,
                              const juce::File& irFile,
                              const juce::String& displayName = {},
                              int toneId = 0,
                              int modelId = 0);

    // Load one of the 4 built-in synthetic studio cabinet IRs (0=Clean 2x12, 1=Rust 4x12 Modern, 2=Hot 4x12 OS, 3=BuzzOuter 4x12 Custom)
    void loadBuiltinIR(int cabIndex, int builtinPresetIndex);

    // Clear any remembered custom IR on a cab slot and revert to BuzzOuter 4x12 built-in
    void clearCustomIR(int cabIndex);
    void setRememberedCustomIR(int cabIndex,
                               const juce::String& path,
                               const juce::String& name,
                               int toneId,
                               int modelId);

    CabSlotInfo getSlotInfo(int cabIndex) const;
    static juce::String getBuiltinName(int builtinPresetIndex);

    void process(juce::AudioBuffer<float>& buffer,
                 const CabChannelParams& cabA,
                 const CabChannelParams& cabB,
                 bool cabSectionEnabled);

private:
    struct Biquad {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void reset() noexcept { z1 = z2 = 0.0f; }
        void setHPF(double sr, double freq, double q = 0.707);
        void setLPF(double sr, double freq, double q = 0.707);
        void setLowShelf(double sr, double freq, double q, double gainDb);
        void setHighShelf(double sr, double freq, double q, double gainDb);
        void setPeak(double sr, double freq, double q, double gainDb);

        inline float process(float x) noexcept {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct CabUnit {
        juce::dsp::Convolution convolution;
        std::array<Biquad, 2> hpf, lpf, micAxisShelf, micConeDip, micProxShelf;
        std::array<std::vector<float>, 2> delayLine;
        int delayWritePos = 0;
        int delayMask = 2047;

        // Cached filter parameters so biquads are only recomputed on change
        bool coeffsValid = false;
        double lastSampleRate = 0.0;
        float lastHpfHz = 0.0f;
        float lastLpfHz = 0.0f;
        float lastMicPos = 0.0f;
        float lastMicDist = 0.0f;

        // Filter / mic-EQ glide (anti-zipper): HPF/LPF in log2(Hz), Position/Distance linear,
        // one-pole ~15 ms, coefficients recomputed every kFilterUpdateInterval samples while gliding.
        bool filterGlideInit = false;
        float curLog2Hpf = 0.0f;
        float curLog2Lpf = 0.0f;
        float curMicPos = 0.0f;
        float curMicDist = 0.0f;

        // Per-sample parameter smoothing state
        float smoothedGainL = 1.0f;
        float smoothedGainR = 1.0f;
        float smoothedDelaySamples = 0.0f;
        bool smoothInit = false;

        mutable std::mutex infoMutex;
        CabSlotInfo info;
    };

    static juce::AudioBuffer<float> synthesizeCabinetIR(int presetIndex, double sampleRate);
    void updateCabFilters(CabUnit& cab, float hpfHz, float lpfHz, float pos, float dist);

    static constexpr int kFilterUpdateInterval = 32;

    std::array<CabUnit, kNumCabs> cabs_;
    juce::AudioBuffer<float> scratchA_;
    juce::AudioBuffer<float> scratchB_;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
    float paramSmoothCoef_ = 0.002f;
    float filterGlideCoef_ = 0.04f; // per kFilterUpdateInterval samples, ~15 ms
    bool prepared_ = false;
};

} // namespace buzzrig
