#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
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
 * Uses JUCE partitioned FFT Convolution. A convolution the audio thread runs is never loaded again: every pick
 * builds a new one on the calling thread, which process() takes over with a 50 ms crossfade (see CabUnit).
 * With built-in studio-voiced guitar cabinet IRs + custom .wav IR loading from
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
    ~DualCabIR();

    // Returns with the chosen IRs installed: the first process() already sounds through them. Reads IR files on
    // the calling thread (also the ones still queued on a loader thread) and never waits for that thread.
    void prepare(double sampleRate, int maxBlockSize);
    void reset(); // not while process() runs

    // Frees the convolutions process() has replaced. Any thread but the audio thread.
    void collectGarbage();
    int liveConvolutions() const { return live_.load(); }

    // An IR file the user (or a restored state) picked that is not in the convolution yet.
    struct IrRequest;
    using IrTicket = std::shared_ptr<IrRequest>;

    // Two-step load for a worker thread. requestCustomIR() registers the pick on the caller's thread, which fixes
    // its order against every other pick; completeRequest() then reads the file anywhere (not the audio thread).
    // announce: getSlotInfo() reports the pick from now on (state restore), not only once the file is in.
    // A pick overtaken by a newer one that is already in does nothing and sets *superseded.
    IrTicket requestCustomIR(int cabIndex, const juce::File& irFile, const juce::String& displayName,
                             int toneId, int modelId, bool announce);
    juce::String completeRequest(const IrTicket& request, bool* superseded = nullptr);
    bool isLoadPending(int cabIndex) const;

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

    // The IR of a slot exactly as its convolution holds it: a file trimmed and normalised by JUCE, everything at the
    // host rate. One channel for a mono IR, otherwise two. For IrAlign: a shift measured on the file would be wrong.
    // Not for the audio thread (runs an impulse through a convolution of its own). False before prepare(). While
    // isLoadPending() this is still the previous IR.
    bool getConvolvedIr(int cabIndex, juce::AudioBuffer<float>& ir, double& sampleRate);

    CabSlotInfo getSlotInfo(int cabIndex) const;
    static juce::String getBuiltinName(int builtinPresetIndex);

    void process(juce::AudioBuffer<float>& buffer,
                 const CabChannelParams& cabA,
                 const CabChannelParams& cabB,
                 bool cabSectionEnabled);

private:
    // Coefficients and state in Sample. In float the low-frequency filters add roundoff noise that grows with the
    // sample rate (up to -75 dB at 96 kHz, 11-cab-double).
    template <typename Sample>
    struct BiquadOf {
        Sample b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        Sample z1 = 0, z2 = 0;

        void reset() noexcept { z1 = z2 = 0; }
        void setHPF(double sr, double freq, double q = 0.707);
        void setLPF(double sr, double freq, double q = 0.707);
        void setLowShelf(double sr, double freq, double q, double gainDb);
        void setHighShelf(double sr, double freq, double q, double gainDb);
        void setPeak(double sr, double freq, double q, double gainDb);

        inline Sample process(Sample x) noexcept {
            const Sample y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    using Biquad = BiquadOf<double>;  // the signal path
    using IrBiquad = BiquadOf<float>; // synthesizeCabinetIR(): keeps the built-in IRs bit-exact

    // What a convolution is built from, kept so that prepare() can build it again at another rate.
    struct IrData {
        juce::AudioBuffer<float> buffer;
        double sampleRate = 0.0;
        bool fromFile = false; // files are trimmed and normalised by JUCE, the built-in IRs already are
    };

    struct CabUnit {
        // A loader publishes into `incoming` (a newer pick replaces an untaken one). process() takes it, crossfades
        // and hands the old one to `retired` for collectGarbage(); it never frees and never waits. `active` and
        // `fading` belong to the audio thread. Two retired slots: after any load has collected, only the running
        // fade and that load can still retire one, so the last pick arrives without further housekeeping.
        std::unique_ptr<juce::dsp::Convolution> active, fading;
        std::atomic<juce::dsp::Convolution*> incoming{nullptr};
        std::array<std::atomic<juce::dsp::Convolution*>, 2> retired{};
        juce::LinearSmoothedValue<float> fade; // gain of `fading`, 1 -> 0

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

        // loadMutex orders the picks of the slot and guards the request bookkeeping and `source`. The audio thread
        // never takes it. Order: load, then info.
        mutable std::mutex loadMutex;
        IrData source;
        std::vector<IrTicket> pending; // oldest first
        juce::uint64 lastSeq = 0, appliedSeq = 0, announcedSeq = 0;

        mutable std::mutex infoMutex;
        CabSlotInfo info;                     // what the convolution holds
        std::optional<CabSlotInfo> announced; // restored pick that is still being read
    };

    static juce::String readIr(const juce::File& irFile, IrData& out);
    IrData builtinIr(int builtinPresetIndex) const;
    void publishLocked(CabUnit& cab, IrData&& data);
    std::unique_ptr<juce::dsp::Convolution> build(const IrData& ir, int blockSize);
    void destroy(juce::dsp::Convolution* convolution);
    void takeIncoming(CabUnit& cab) noexcept;
    static void retireFading(CabUnit& cab) noexcept;
    static CabSlotInfo customInfo(CabSlotInfo info, const IrRequest& request);
    juce::String applyRequestLocked(const IrTicket& request, IrData&& data, juce::String error, bool* superseded);
    void loadBuiltinLocked(CabUnit& cab, int builtinPresetIndex);
    void loadActiveLocked(CabUnit& cab);

    static juce::AudioBuffer<float> synthesizeCabinetIR(int presetIndex, double sampleRate);
    void updateCabFilters(CabUnit& cab, float hpfHz, float lpfHz, float pos, float dist);

    static constexpr int kFilterUpdateInterval = 32;

    // One loader thread for every convolution built here (each would start its own). Declared before cabs_: it
    // outlives them. It takes one producer at a time, hence queueLock_ around whatever pushes into it.
    juce::dsp::ConvolutionMessageQueue queue_;
    juce::SpinLock queueLock_;
    std::atomic<int> live_{0};

    std::array<CabUnit, kNumCabs> cabs_;
    juce::AudioBuffer<float> fadeScratch_;
    juce::AudioBuffer<float> scratchA_;
    juce::AudioBuffer<float> scratchB_;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
    float paramSmoothCoef_ = 0.002f;
    float filterGlideCoef_ = 0.04f; // per kFilterUpdateInterval samples, ~15 ms
    std::atomic<bool> prepared_{false};
};

} // namespace buzzrig
