#pragma once

#include "CabDynamics.h"
#include "IrSphere.h"
#include "PositionalIr.h"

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
    int builtinPreset = 0; // see DualCabIR::kNumBuiltinPresets
    int toneId = 0;
    int modelId = 0;
    juce::String displayName;
    juce::String filePath;

    // Remembered custom IR so switching away to Clean/Rust/Hot and back to slot 3 restores it
    juce::String lastCustomIrPath;
    juce::String lastCustomIrName;
    int lastCustomToneId = 0;
    int lastCustomModelId = 0;

    // Slots C..F only (A and B always hold an IR). Empty: silent and counted as switched off, even when On.
    bool isEmpty = false;
    // Why a restored file is not in the slot. filePath and displayName still name it, so that saving keeps the link.
    juce::String error;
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
    bool mute = false;       // silent, sounds the same as !enabled
    bool solo = false;       // while any enabled slot has it, only such slots sound. Mute wins over Solo
};

/**
 * Cabinet / Impulse Response Module: slots A..F, summed as 1/sqrt(N) over the N slots that sound (11-mir-dsp).
 * A and B are the original pair: built-in IRs or a file, with Mic Position / Distance. For the six microphone cabinets
 * those two pick the IR itself from a grid of places and distances (11-cab-positions, PositionalIr.h). C..F take an IR as it is
 * (micPos and micDist are ignored) and are empty until one is loaded.
 *
 * Uses JUCE partitioned FFT Convolution. A convolution the audio thread runs is never loaded again: every pick
 * builds a new one on the calling thread, which process() takes over with a 50 ms crossfade (see CabUnit).
 * With built-in studio-voiced guitar cabinet IRs + custom .wav IR loading from
 * disk + BuzzRig style Mic Position / Distance / Phase / Delay / EQ controls. A file of the user is left as it is by
 * Distance.
 */
class DualCabIR {
public:
    static constexpr int kNumSlots = 6; // A..F (R3)
    static constexpr int kNumCabs = 2;  // the original pair, Cab A and Cab B: old states and their migration know only these
    static_assert(kNumSlots >= kNumCabs && kNumSlots == IrSphere::kSlots);
    using SlotParams = std::array<CabChannelParams, kNumSlots>;
    using SlotMask = std::array<bool, kNumSlots>;
    // Computed: 0=Clean 2x12, 1=Rust 4x12, 2=Hot 4x12, 3=BuzzOuter 4x12 Custom. After them one closed 4x12 through six
    // microphones (11-cab-mics), files in BuzzRigAssets: a program built without those plays preset 3 instead.
    static constexpr int kNumComputedPresets = 4;
    static constexpr int kNumBuiltinPresets = kNumComputedPresets + 6;
    // Built-in IR level vs the pre-v5 normalisation (RMS 0.38): −2.5 dB matches the reference Dynamic 57 cabs
    // (V2 stage 3, S1 impulse, 80 Hz–8 kHz energy within ±0.2 dB). States < v5 get +2.5 dB on Cab A/B Level.
    static constexpr float kBuiltinLevelTrimDb = -2.5f;

    // Filters of built-in preset 0 (11-cln-cab): fit = the cabinet the owner chose by ear for new projects,
    // legacy = the one before it, bit for bit. One law for all slots, so that they cannot differ.
    enum class CleanLaw { legacy, fit };

    // Level of the IRs above 48 kHz (11-cab-96k), built-in and files. legacy: the energy of the IR is the same at every
    // rate, so the cabinet gets louder with it, +3 dB at 96 kHz. rate: as loud as at 48 kHz.
    enum class LevelLaw { legacy, rate };
    static bool levelLawMatters(double sampleRate) noexcept { return sampleRate > 48000.0; } // up to there both are the same, bit for bit

    DualCabIR();
    ~DualCabIR();

    // Audio thread, before process(). Applies only to the convolved sum.
    // drive: what the speaker detector hears, as a gain on the cabinet input (11-cab-cal). The sound is not scaled by it.
    void setDynamics(float amount, float drive = 1.0f) noexcept {
        dynamicsAmount_ = amount;
        dynamics_.setDrive(drive);
    }
    // Load of the speaker after the last process(), 0..1. It follows the input only (11-cab-load). Audio thread.
    float dynamicsLoad() const noexcept { return dynamics_.speakerLoad(); }
    // The speaker of a built-in cabinet (11-cab-excursion).
    static CabDynamics::Cabinet cabinetOf(int builtinPresetIndex) noexcept {
        return builtinPresetIndex == 0 ? CabDynamics::Cabinet::open2x12
             : builtinPresetIndex == 2 ? CabDynamics::Cabinet::oversized4x12 : CabDynamics::Cabinet::closed4x12;
    }

    // 11-ir-sphere. Audio thread, before process(). On, every slot that sounds is multiplied by N times its share of the ball (the
    // shares add up to 1), on top of its Level: at focus 0 all are as loud as without the ball. The gains glide over
    // kSwitchFadeSeconds, not the angles, which jump from 180 to -180 degrees. Off: the mix without the ball, bit for bit.
    struct Ball { bool on = false; float rotationDeg = 0.0f, tiltDeg = 0.0f, focus = 0.5f; };
    void setBall(const Ball& ball) noexcept { ball_ = ball; }

    // Returns with the chosen IRs installed: the first process() already sounds through them. Reads IR files on
    // the calling thread (also the ones still queued on a loader thread) and never waits for that thread.
    void prepare(double sampleRate, int maxBlockSize);
    void reset(); // not while process() runs
    // Any thread, without waiting: the next process() that runs the cabinet starts from silence, as after reset(). A call
    // with the section off asks for it too. While a loader thread is busy with the queue, that block is silent.
    void forget() noexcept { forget_.store(true, std::memory_order_release); }

    // Frees the convolutions process() has replaced. Any thread but the audio thread.
    void collectGarbage();
    int liveConvolutions() const { return live_.load(); }
    // Convolution calls process() has made so far: a slot that is off makes none (diagnostics, tests).
    juce::uint64 convolutionRuns() const { return runs_.load(std::memory_order_relaxed); }

    // An IR file the user (or a restored state) picked that is not in the convolution yet.
    struct IrRequest;
    using IrTicket = std::shared_ptr<IrRequest>;

    // Two-step load for a worker thread. requestCustomIR() registers the pick on the caller's thread, which fixes
    // its order against every other pick; completeRequest() then reads the file anywhere (not the audio thread).
    // announce: getSlotInfo() reports the pick from now on (state restore), not only once the file is in.
    // A pick overtaken by a newer one that is already in does nothing and sets *superseded.
    // A file that cannot be loaded leaves the slot as it was. Except an announced one for C..F: that slot becomes
    // empty and reports CabSlotInfo::error, instead of playing the IR of the previous project.
    IrTicket requestCustomIR(int cabIndex, const juce::File& irFile, const juce::String& displayName,
                             int toneId, int modelId, bool announce);
    juce::String completeRequest(const IrTicket& request, bool* superseded = nullptr);
    bool isLoadPending(int cabIndex) const;

    // Load a custom .wav/.aif/.flac IR into a slot, 0 (Cab A) .. 5 (Cab F)
    // Returns empty string on success, error message on failure.
    juce::String loadCustomIR(int cabIndex,
                              const juce::File& irFile,
                              const juce::String& displayName = {},
                              int toneId = 0,
                              int modelId = 0);

    // Load one of the kNumBuiltinPresets built-in cabinet IRs
    void loadBuiltinIR(int cabIndex, int builtinPresetIndex);

    // The setters decide what the next builds sound like; applyLaws() then exchanges, with the usual crossfade, the IR of
    // every slot that would sound different now. Files are not read again, and what is queued or remembered stays.
    // Separate, so that a state restore that picks the cabinets in between does not play one it is about to replace.
    // Not for the audio thread.
    void setCleanLaw(CleanLaw law) noexcept { cleanLaw_.store(law); }
    CleanLaw getCleanLaw() const noexcept { return cleanLaw_.load(); }
    void setLevelLaw(LevelLaw law) noexcept { levelLaw_.store(law); }
    LevelLaw getLevelLaw() const noexcept { return levelLaw_.load(); }
    void applyLaws();

    // Clear any remembered custom IR on a cab slot. A and B revert to BuzzOuter 4x12 built-in, C..F become empty
    void clearCustomIR(int cabIndex);
    void setRememberedCustomIR(int cabIndex,
                               const juce::String& path,
                               const juce::String& name,
                               int toneId,
                               int modelId);

    // The IR of a slot exactly as its convolution holds it: a file trimmed and normalised by JUCE, everything at the
    // host rate. One channel for a mono IR, otherwise two. For IrAlign: a shift measured on the file would be wrong.
    // Not for the audio thread (runs an impulse through a convolution of its own). False before prepare(). While
    // isLoadPending() this is still the previous IR. position, distance: the knobs of the slot as they are now, for a
    // microphone cabinet in A or B (see irFollowsKnobs()); C..F and every other IR do not use them.
    static constexpr float kReferencePosition = 0.25f, kReferenceDistance = 2.0f / 29.0f; // dust cap edge, 3 cm
    bool getConvolvedIr(int cabIndex, juce::AudioBuffer<float>& ir, double& sampleRate,
                        float position = kReferencePosition, float distance = kReferenceDistance);
    // Position / Distance of the slot choose its IR: a microphone cabinet in A or B. Not for the audio thread.
    bool irFollowsKnobs(int cabIndex) const;

    // +1 with every other IR a slot gets (also when it becomes empty); prepare() alone does not count. Any thread.
    juce::uint32 getIrRevision(int cabIndex) const noexcept {
        return cabIndex >= 0 && cabIndex < kNumSlots ? cabs_[static_cast<size_t>(cabIndex)].revision.load(std::memory_order_acquire) : 0;
    }

    // Who sounds: on, holds an IR, not muted, not silenced by the Solo of another one. The law of process().
    static SlotMask sounding(const SlotParams& slots, const SlotMask& hasIr) noexcept;
    SlotMask slotsWithIr() const noexcept;

    CabSlotInfo getSlotInfo(int cabIndex) const;
    static juce::String getBuiltinName(int builtinPresetIndex);
    // For a module that only measures what the knobs of a slot do (MATCH LEVELS): Position / Distance of `slot` act as on
    // `otherSlot` of `other`, whatever IR this one holds. Until the next IR of the slot; reset() makes it snap.
    void voiceAs(int slot, const DualCabIR& other, int otherSlot) noexcept {
        if (auto& engine = cabs_[static_cast<size_t>(slot)].active)
            engine->voicing = other.cabs_[static_cast<size_t>(otherSlot)].voicing.load();
    }
    static juce::String getSlotName(int cabIndex); // "A".."F"

    // On / Off, Mute, Solo and an IR arriving in an empty slot fade over kSwitchFadeSeconds. A slot that has faded
    // out is fed silence for the length of its IR, then costs nothing until it sounds again. With no slot on, the
    // input passes through; with every slot that is on muted, the output is silent.
    void process(juce::AudioBuffer<float>& buffer, const SlotParams& slots, bool cabSectionEnabled);

    // Cab A and Cab B alone, C..F off.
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
        CleanLaw cleanLaw = CleanLaw::fit; // of a built-in IR
        LevelLaw levelLaw = LevelLaw::rate;
        int voicing = kComputed; // what Position / Distance do with it: one of these, or the microphone 0..5
        CabDynamics::Cabinet cabinet = CabDynamics::Cabinet::unknown; // stays so for a file
    };

    static constexpr int kComputed = -1, kOwnFile = -2;
    // What Position / Distance do with the filters of a slot, glided from one IR to the next.
    struct MicLaw {
        float generic = 1.0f;    // the law of the computed cabinets: low and high shelf that follow Distance
        float own = 0.0f;        // a file of the user: nothing at Position 0.25, whatever the Distance
        float positional = 0.0f; // a microphone cabinet: both are in its IR, the filters stay flat
    };
    static MicLaw micLawOf(int voicing) noexcept;

    // What a slot convolves with (the IR it was given, or the grid of a microphone that Position and Distance move on),
    // and what belongs to that IR: the audio thread takes over both at once.
    struct Engine {
        std::unique_ptr<juce::dsp::Convolution> fixed;
        std::unique_ptr<PositionalConvolver> grid;
        int voicing = kComputed; // see IrData
        CabDynamics::Cabinet cabinet = CabDynamics::Cabinet::unknown;
        void process(juce::AudioBuffer<float>& buffer, int count, float position, float distance) noexcept;
        int irSize() const noexcept { return grid != nullptr ? grid->grid().length : fixed->getCurrentIRSize(); }
    };

    struct CabUnit {
        // A loader publishes into `incoming` (a newer pick replaces an untaken one). process() takes it, crossfades
        // and hands the old one to `retired` for collectGarbage(); it never frees and never waits. `active` and
        // `fading` belong to the audio thread. Two retired slots: after any load has collected, only the running
        // fade and that load can still retire one, so the last pick arrives without further housekeeping.
        std::unique_ptr<Engine> active, fading;
        std::atomic<Engine*> incoming{nullptr};
        std::array<std::atomic<Engine*>, 2> retired{};
        juce::LinearSmoothedValue<float> fade; // output gain of `fading`, 1 -> 0; the input of `active` gets 1 - fade
        std::atomic<bool> hasIr{false};        // set after `incoming`; the slot counts as off without it

        // Audio thread. A slot fades in at its input (then neither its delay nor its IR can start with a step) and
        // out at its output. flushLeft > 0: faded out, being fed silence until nothing of the old signal is left.
        bool running = false;
        int flushLeft = 0;
        juce::LinearSmoothedValue<float> inGain, outGain;

        std::array<Biquad, 2> hpf, lpf, micAxisShelf, micConeDip, micProxShelf;
        std::atomic<int> voicing{kComputed}; // of the IR published last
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
        MicLaw lastLaw;

        // Filter / mic-EQ glide (anti-zipper): HPF/LPF in log2(Hz), Position/Distance linear,
        // one-pole ~15 ms, coefficients recomputed every kFilterUpdateInterval samples while gliding.
        bool filterGlideInit = false;
        float curLog2Hpf = 0.0f;
        float curLog2Lpf = 0.0f;
        float curMicPos = 0.0f;
        float curMicDist = 0.0f;
        MicLaw curLaw;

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
        std::atomic<juce::uint32> revision{0}; // see getIrRevision(); written under loadMutex
        juce::uint64 lastSeq = 0, appliedSeq = 0, announcedSeq = 0;

        mutable std::mutex infoMutex;
        CabSlotInfo info;                     // what the convolution holds
        std::optional<CabSlotInfo> announced; // restored pick that is still being read
    };

    static juce::String readIr(const juce::File& irFile, IrData& out);
    static bool readIr(juce::AudioFormatReader& reader, IrData& out);
    IrData builtinIr(int builtinPresetIndex);
    IrData builtinCabinet(int builtinPresetIndex); // builtinIr() with the speaker it hangs on
    juce::AudioBuffer<float> microphoneIr(const IrData& file, double sampleRate, double trimDb);
    std::shared_ptr<const MicGrid> micGrid(int mic, const juce::AudioBuffer<float>& reference);
    void publishLocked(CabUnit& cab, IrData&& data);
    std::unique_ptr<Engine> build(const IrData& ir, int blockSize);
    std::unique_ptr<juce::dsp::Convolution> buildFixed(const IrData& ir, int blockSize);
    std::unique_ptr<juce::dsp::Convolution> convolve(const IrData& ir, double sampleRate, int blockSize);
    juce::AudioBuffer<float> readOut(std::unique_ptr<juce::dsp::Convolution> convolution, int numChannels, int blockSize);
    void destroy(juce::dsp::Convolution* convolution);
    void destroy(Engine* engine);
    void takeIncoming(CabUnit& cab) noexcept;
    static void takeIncomingSilently(CabUnit& cab) noexcept;
    static void clearSignal(CabUnit& cab) noexcept;
    void clearAllLocked() noexcept; // under queueLock_
    void runSlot(int index, const CabChannelParams& p, const juce::AudioBuffer<float>& input, int offset, int count);
    void mix(const juce::AudioBuffer<float>& from, int offset, juce::LinearSmoothedValue<float>& gain, int numCh, int count);
    static bool isOptional(int cabIndex) noexcept { return cabIndex >= kNumCabs; } // C..F: may be empty, no mic EQ
    static void supersedeAllLocked(CabUnit& cab);
    static void emptyLocked(CabUnit& cab);
    static void missingLocked(CabUnit& cab, const IrRequest& request);
    static void retireFading(CabUnit& cab) noexcept;
    static CabSlotInfo customInfo(CabSlotInfo info, const IrRequest& request);
    juce::String applyRequestLocked(const IrTicket& request, IrData&& data, juce::String error, bool* superseded);
    void loadBuiltinLocked(CabUnit& cab, int builtinPresetIndex);
    void loadActiveLocked(CabUnit& cab);

    static juce::AudioBuffer<float> synthesizeCabinetIR(int presetIndex, double sampleRate, CleanLaw cleanLaw, LevelLaw levelLaw);
    void updateCabFilters(CabUnit& cab, float hpfHz, float lpfHz, float pos, float dist, const MicLaw& law);

    static constexpr int kFilterUpdateInterval = 32;
    static constexpr double kSwitchFadeSeconds = 0.02;

    // One loader thread for every convolution built here (each would start its own). Declared before cabs_: it
    // outlives them. It takes one producer at a time, hence queueLock_ around whatever pushes into it.
    juce::dsp::ConvolutionMessageQueue queue_;
    juce::SpinLock queueLock_;
    std::atomic<int> live_{0};

    std::atomic<juce::uint64> runs_{0};

    // The grids of the microphones at the current rate, made on first use and shared by the slots that play them.
    std::mutex gridMutex_;
    std::array<std::shared_ptr<const MicGrid>, kNumBuiltinPresets - kNumComputedPresets> grids_;
    double gridRate_ = 0.0;

    std::array<CabUnit, kNumSlots> cabs_;
    juce::AudioBuffer<float> fadeScratch_, slotScratch_, sum_;
    CabDynamics dynamics_;
    float dynamicsAmount_ = 0.0f;
    Ball ball_;
    juce::LinearSmoothedValue<float> dryGain_; // the input, passed through while no slot is on
    bool snap_ = true;                         // the first block after prepare() / reset() starts without fades
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
    float paramSmoothCoef_ = 0.002f;
    float filterGlideCoef_ = 0.04f; // per kFilterUpdateInterval samples, ~15 ms
    std::atomic<bool> prepared_{false};
    std::atomic<bool> forget_{false};
    std::atomic<CleanLaw> cleanLaw_{CleanLaw::fit};
    std::atomic<LevelLaw> levelLaw_{LevelLaw::rate};
};

} // namespace buzzrig
