#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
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
    // Latency (host-rate samples) of the host<->model sample-rate converter around this model; 0 when the model
    // runs at the host rate (or supports arbitrary rates). Reported in PDC while this model is the active amp (01c-nam).
    int resamplerLatencySamples = 0;
    double resamplerLatency = 0.0; // the same, not rounded: for several models in a row add these up and round the sum
    int toneId = 0;
    int modelId = 0;
    juce::String displayName;
    juce::String filePath;
    juce::String gear; // "amp", "amp-cab", "pedal", etc.
    juce::String fileGear; // metadata.gear_type of the file itself, "" while it is being read or if the file does not say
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
 *  - A real Neural Amp Modeler (.nam A1/A2) capture loaded from disk
 *    with lock-free hot-swapping, automatic sample-rate conversion, and loudness calibration.
 *  - Or a built-in multi-stage tube amp model (Clean / Rust / Hot / Buzz) when no .nam is loaded.
 * Interactive Gain / Bass / Mid / Treble / Presence / Depth / Master / Bright controls
 * work musically on both Built-in and NAM modes.
 */
class NamAmpEngine {
public:
    static constexpr int kNumChannels = 4; // Clean, Rust, Hot, Buzz (BuzzÖuter)

    // Built-in amp output trims (dB) applied after the tube stages since state v5 (19.12.2026): calibrate the built-in
    // channels to the reference amp at Amp Output 50 % (= 0 dB) on the SPEC-V2 §7 DI chains (Amp+Cab ΔLUFS ≈ 0, built-in cab
    // with kBuiltinLevelTrimDb); BUZZ follows HOT. Details: fixes/amp-level.md.
    // Saved states < v5 get ampOutput = −trim of their channel so old projects keep their loudness.
    static constexpr std::array<float, kNumChannels> kBuiltinTrimDb = {-1.55f, -10.00f, -8.85f, -8.85f};

    // Sound of the built-in BUZZ and LEAD (R39): BUZZ after the Mezzabarba MZero Overdrive, LEAD with a long note and a
    // forward midrange.

    NamAmpEngine();
    ~NamAmpEngine();

    // Returns with the picked models installed: the first process() already sounds through them. Reads .nam files on
    // the calling thread (also the ones still queued on a loader thread) and never waits for that thread.
    // The first process() after it takes its channel without the fade-in of a change.
    void prepare(double sampleRate, int maxBlockSize);
    // Clears the tone stack, the built-in tube stages and the state of the loaded NAM cores and their resamplers, so the
    // next block sounds like a fresh engine. Not real-time safe (NAM Core Reset allocates): call from prepare/release or
    // another control path while process() is not running, never from process().
    // No fade-in follows either: the channel last played is kept, so only a change from it (or a model published since)
    // fades in.
    // Waits for a collectGarbage() that is cleaning a core.
    void reset();

    // A .nam file the user (or a restored state) picked that is not in its slot yet.
    struct NamRequest;
    using NamTicket = std::shared_ptr<NamRequest>;

    // Two-step load for a worker thread. requestNam() / requestPedal() register the pick on the caller's thread, which
    // fixes its order against every other pick and clear; completeRequest() then builds the model anywhere (not the
    // audio thread). announce: getSlotInfo() / getPedalInfo() report the pick from now on (state restore), not only
    // once the model is in; its resampler latency stays 0 until then.
    // A pick overtaken by a newer one (or a clear) does nothing and sets *superseded.
    NamTicket requestNam(int ampChannel, const juce::File& namFile, const juce::String& displayName,
                         int toneId, int modelId, const juce::String& gear, bool announce);
    NamTicket requestPedal(int pedal, const juce::File& namFile, const juce::String& displayName, int toneId, int modelId,
                           bool announce);
    NamTicket requestPedal(const juce::File& namFile, const juce::String& displayName, int toneId, int modelId,
                           bool announce) { return requestPedal(0, namFile, displayName, toneId, modelId, announce); }
    juce::String completeRequest(const NamTicket& request, bool* superseded = nullptr);
    bool isLoadPending(int ampChannel) const;
    bool isPedalLoadPending(int pedal = 0) const;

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

    // Pedal NAM (05-pedal-nam): slots without a tone stack, in series with (not instead of) the amp. Same lock-free swap,
    // validation and rate conversion as the amp slots; a failed load keeps the previous model.
    // Four of them in a chain (05-nam-pedal-chain). A pedal is addressed by its number, 0 being the one there has always been;
    // the order in which they play is separate: moving a pedal moves its model and its parameters with it.
    static constexpr int kNumPedals = 4;
    juce::String loadPedalModel(int pedal, const juce::File& namFile, const juce::String& displayName = {}, int toneId = 0, int modelId = 0);
    juce::String loadPedalModel(const juce::File& namFile, const juce::String& displayName = {}, int toneId = 0, int modelId = 0) {
        return loadPedalModel(0, namFile, displayName, toneId, modelId);
    }
    void clearPedalModel(int pedal = 0);
    NamSlotInfo getPedalInfo(int pedal = 0) const;
    // Control thread only (allocates through NAM Core Reset), like reset(). All pedals.
    void resetPedal();
    bool isPedalFading(int pedal = 0) const noexcept;

    using PedalOrder = std::array<int, kNumPedals>; // the pedals from the first that plays to the last
    // Any thread, false (and no change) unless every pedal is in it once. Under a sounding chain the change goes through the
    // dry signal: 15 ms out, kPedalSettleMs unheard in the new order, 15 ms in. It is not heard, and takes effect at once, when
    // the pedals that play keep their order among themselves.
    bool setPedalOrder(const PedalOrder& order) noexcept;
    PedalOrder getPedalOrder() const noexcept;

    struct PedalParams {
        float inputDb = 0.0f, outputDb = 0.0f; // calibration before the model, trim after it
        bool on = false;
    };
    // Audio thread, zero allocations: the whole chain; params by the number of the pedal, not by its place. For every block, also
    // while all are off: a pedal that is off or empty and has faded out is not computed, and with none left the buffer is untouched.
    // A swap or a clear fades the old model into the dry signal (15 ms); a new one then plays unheard for kPedalSettleMs and
    // fades in (15 ms). Only one of them runs at a time (05-pedal-swap).
    void processPedals(juce::AudioBuffer<float>& buffer, const std::array<PedalParams, kNumPedals>& params, bool normalize, bool stereoInput);
    // Pedal 0 alone. Use one or the other, not both.
    void processPedal(juce::AudioBuffer<float>& buffer, float inputDb, float outputDb, bool normalize, bool stereoInput, bool enabled = true);

    // Audio thread, instead of process() while the amp section is off: playback has begun without the amp, so switching
    // it on later is a change and fades in, unlike the first block after prepare().
    // The built-in amp starts from silence after any pause, however short (05-amp-stale); a NAM core after kIdleMs.
    // numSamples: length of the block. Without it the length is taken from a pedal that played in this block, else from
    // earlier blocks (usualBlock_), which is exact only for a host with a constant block.
    void skipped(int numSamples = 0) noexcept;

    // Must be called periodically on the message thread (never the audio thread): frees retired NAM instances and
    // cleans the cores that have not played for kIdleMs (see LoadedNam::Core).
    void collectGarbage();

    // A core that has not played for this long starts from silence when it is used again. Long enough for switching
    // back and forth to cost nothing, short enough for a 20 Hz housekeeping to be done with it within 0.5 s.
    static constexpr double kIdleMs = 250.0;
    // Wall clock in milliseconds; tests replace it before the engine runs. Must be real-time safe.
    static double (*wallClockMs)() noexcept;

    // Real-time audio thread processing (zero allocations, lock-free).
    // Another model, or none, in the channel that is sounding (05-amp-swap): the old sound plays on while the new one settles
    // unheard for kSwapSettleMs, then the two crossfade in 15 ms. Both run meanwhile. A pick made during a change waits for its
    // end, the last one wins. A model that is not heard goes in at once; so does any after a pause, with the fade-in of a change.
    void process(juce::AudioBuffer<float>& buffer,
                 int activeAmpChannel,
                 const AmpChannelParams& params,
                 bool stereoInput);

    // Audio thread, after process(): the model heard in that block, nullptr for the built-in amp. getSlotInfo() tells what
    // was picked, which may still be loading or waiting; in a change (05-amp-swap) this is the old model until the
    // crossfade begins. Valid until the next call of the engine; its strings are not for the audio thread.
    const NamSlotInfo* heardModel() const noexcept { return heard_; }

private:
    const NamSlotInfo* heard_ = nullptr;
    enum class CoreStart { AsIs, FromSilence, Busy };

    struct LoadedNam {
        // A core that stops playing keeps its history and would play the rest of an old note on its return
        // (05-nam-stale). The audio thread owns it while state is Playing. Once it has been idle for kIdleMs the audio
        // thread hands it over (Stale); collectGarbage() takes it (Cleaning), runs it on silence and returns it (Clean).
        // The audio thread takes a Stale or Clean core back at any time and never waits for one that is Cleaning.
        struct Core {
            enum State : int { Playing, Stale, Cleaning, Clean };
            std::atomic<int> state{Playing};
            // Audio thread only (or a control thread while process() is not running)
            bool played = false; // has a history; false: as after resetState()
            bool used = false;   // in the current block
            juce::int64 idleSamples = 0;
            double idleSinceMs = 0.0;
        };
        std::array<Core, 2> cores; // of dspL, dspR
        // Audio thread, before a block that uses the core.
        CoreStart takeCore(bool isRight) noexcept;
        // Audio thread, at the end of every block, used or not.
        void endBlock(int numSamples, double nowMs) noexcept;
        // Not the audio thread, one caller at a time.
        void cleanIdleCores() noexcept;
        // Runs the core on silence until its history is gone. No allocation; the result depends only on the state of the
        // core, not on the thread: a render is the same whoever did it.
        void flush(bool isRight) noexcept;
        // Audio computed since the core went idle minus the time that took: the reserve a render (or a host working
        // ahead) has, so the audio thread can afford flush() by itself.
        bool aheadOfClock(const Core& core, double nowMs) const noexcept;

        std::unique_ptr<nam::DSP> dspL;
        std::unique_ptr<nam::DSP> dspR;
        double expectedSampleRate = 48000.0;
        double hostSampleRate = 48000.0;
        bool needsResample = false;
        float loudnessScale = 1.0f;
        NamSlotInfo info;

        // Continuous polyphase windowed-sinc stream converter (11-nam-resample).
        // Linearly interpolates between kNumPhases adjacent Kaiser-windowed sinc phases
        // with anti-aliasing cutoff scaling when downsampling (ratio > 1).
        // Zero allocations during pull(); tables are built in prepareForHost().
        struct ResamplerTable {
            static constexpr int kNumPhases = 256;
            enum class Window { Kaiser, Lanczos };

            int halfTaps = 0;
            int taps = 0;
            std::vector<float> coeffs; // (kNumPhases + 1) * taps, row kNumPhases wraps to row 0 shifted by 1

            void build(double ratio, int halfWidthBase = 24, Window window = Window::Kaiser,
                       double beta = 9.2, double cutoffFrac = 0.85);
            const float* phaseRow(int phase) const noexcept {
                return coeffs.data() + static_cast<size_t>(phase) * static_cast<size_t>(taps);
            }
        };

        struct StreamResampler {
            const ResamplerTable* table = nullptr;
            std::vector<float> fifo;
            int count = 0;
            int basePrime = 0;
            double pos = 0.0;
            int underruns = 0;

            void prepare(int maxIn, const ResamplerTable* tbl) {
                table = tbl;
                const int taps = table ? table->taps : 0;
                basePrime = (taps > 0) ? (taps - 1) : 0;
                fifo.assign(static_cast<size_t>(std::max(1, maxIn) + 2 * taps + 32), 0.0f);
                reset();
            }
            void reset() noexcept {
                count = std::min(basePrime, std::max(0, static_cast<int>(fifo.size()) - 8));
                pos = 0.0;
                std::fill(fifo.begin(), fifo.end(), 0.0f);
            }
            // reset() + prime(extraZeros), as if the constant x had been streaming through until now. Audio thread too.
            void settle(float x, int extraZeros) noexcept {
                const int total = std::min(basePrime + std::max(0, extraZeros), std::max(0, static_cast<int>(fifo.size()) - 8));
                count = total;
                pos = 0.0;
                std::fill(fifo.begin(), fifo.end(), x);
            }
            void prime(int extraZeros) noexcept {
                count = std::min(basePrime + std::max(0, extraZeros), std::max(0, static_cast<int>(fifo.size()) - 8));
            }
            void push(const float* in, int n) noexcept {
                const int maxCopy = static_cast<int>(fifo.size()) - 8 - count;
                n = std::min(n, std::max(0, maxCopy));
                if (n > 0) {
                    std::copy(in, in + n, fifo.begin() + count);
                    count += n;
                }
            }
            // Input samples a call producing n outputs would consume.
            int needFor(double ratio, int n) const noexcept {
                if (n <= 0 || !table || table->taps <= 0)
                    return 0;
                double p = pos;
                int consumed = 0;
                for (int i = 0; i < n - 1; ++i) {
                    p += ratio;
                    const int step = static_cast<int>(std::floor(p));
                    consumed += step;
                    p -= static_cast<double>(step);
                }
                return consumed + table->taps;
            }
            // Largest n whose input demand does not exceed what the FIFO holds.
            int availableOutputs(double ratio, int cap) const noexcept {
                if (!table || table->taps <= 0 || cap <= 0)
                    return 0;
                const int taps = table->taps;
                if (count < taps)
                    return 0;
                double p = pos;
                int consumed = 0;
                int n = 0;
                while (n < cap) {
                    if (consumed + taps > count)
                        break;
                    ++n;
                    p += ratio;
                    const int step = static_cast<int>(std::floor(p));
                    consumed += step;
                    p -= static_cast<double>(step);
                }
                return n;
            }
            // Produce exactly n outputs (zero-extended if the FIFO is short, counted as an underrun).
            void pull(double ratio, float* out, int n) noexcept {
                if (n <= 0 || !table || table->taps <= 0)
                    return;
                const int taps = table->taps;
                const int need = needFor(ratio, n);
                if (need > count) {
                    ++underruns;
                    const int room = static_cast<int>(fifo.size()) - count;
                    const int fillN = std::min(need - count, std::max(0, room));
                    if (fillN > 0)
                        std::fill(fifo.begin() + count, fifo.begin() + count + fillN, 0.0f);
                    count += fillN;
                }
                const int numPhases = ResamplerTable::kNumPhases;
                const double scaleP = static_cast<double>(numPhases);
                double p = pos;
                int consumed = 0;
                for (int i = 0; i < n; ++i) {
                    const double scaled = p * scaleP;
                    int ph = static_cast<int>(std::floor(scaled));
                    if (ph < 0) ph = 0;
                    if (ph >= numPhases) ph = numPhases - 1;
                    const float frac = static_cast<float>(scaled - static_cast<double>(ph));
                    const float* h0 = table->phaseRow(ph);
                    const float* h1 = table->phaseRow(ph + 1);
                    const float* x = fifo.data() + consumed;
                    float acc = 0.0f;
                    for (int k = 0; k < taps; ++k)
                        acc += x[k] * (h0[k] + frac * (h1[k] - h0[k]));
                    out[i] = acc;

                    p += ratio;
                    const int step = static_cast<int>(std::floor(p));
                    consumed += step;
                    p -= static_cast<double>(step);
                }
                pos = p;
                const int left = std::max(0, count - consumed);
                if (left > 0 && consumed > 0)
                    std::copy(fifo.begin() + consumed, fifo.begin() + consumed + left, fifo.begin());
                count = left;
            }
        };
        ResamplerTable upTable, downTable;
        StreamResampler upL, upR;
        StreamResampler downL, downR;
        double resamplerLatency = 0.0;
        double runRate = 48000.0;  // rate the NAM cores run at (model rate when resampling, else host rate)
        int maxRunBlock = 0;       // capacity passed to nam::DSP::Reset (reused by resetState)
        float silentLevel = 0.0f;  // constant output of the core at zero input, before the loudness gain (buildModel)
        int downPrime = 0;         // zeros priming the model -> host FIFO (see prepareForHost)
        std::vector<float> resampIn;
        std::vector<float> resampOut;
        std::vector<double> namIn;
        std::vector<double> namOut;

        static double measureResamplerLatency(double hostSr, double modelSr, int prime,
                                              const ResamplerTable& upTbl, const ResamplerTable& downTbl);
        void prepareForHost(double hostSr, int maxBlock);
        // Returns the NAM cores and both stream converters to the state right after prepareForHost (05-nam-reset).
        // Control thread only, while process() is not running: nam::DSP::Reset rebuilds and pre-warms the core and
        // therefore allocates.
        void resetState();
        // The channel starts playing (05-nam-switch-click, 05-nam-start-click). Restarts its converters as if the
        // core had been silent until now and returns the constant level processMono() puts out on silence.
        // Audio thread: constant time, no allocation; the core itself is not touched.
        float startFromSilence(bool isRight, bool applyLoudnessNorm) noexcept;
        float silentOutput(bool applyLoudnessNorm) const noexcept { return cleanOutput(silentLevel * normGain(applyLoudnessNorm)); }
        void processMono(float* data, int numSamples, bool isRight, bool applyLoudnessNorm);
        float normGain(bool applyLoudnessNorm) const noexcept {
            return (applyLoudnessNorm && info.hasLoudness) ? loudnessScale : 1.0f;
        }
        static float cleanOutput(float y) noexcept { return std::isfinite(y) ? std::clamp(y, -8.0f, 8.0f) : 0.0f; }
    };

    // Coefficients and state in double: in float the low-frequency filters add roundoff noise that grows with the sample
    // rate (preTightHpf 14 Hz: -58 dB at 96 kHz), and a clipper after them lifts it further (11-amp-double).
    template <typename Sample>
    struct BiquadOf {
        Sample b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        Sample z1 = 0, z2 = 0;

        void reset() noexcept { z1 = z2 = 0; }
        void setLowShelf(double sr, double freq, double q, double gainDb);
        void setHighShelf(double sr, double freq, double q, double gainDb);
        void setPeak(double sr, double freq, double q, double gainDb);
        void setHPF(double sr, double freq, double q);
        void setLPF(double sr, double freq, double q);

        inline Sample process(Sample x) noexcept {
            const Sample y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        // The state an endless constant input x leaves behind; returns the output it has settled to.
        inline Sample settle(Sample x) noexcept {
            const Sample y = x * (b0 + b1 + b2) / (Sample(1) + a1 + a2);
            z2 = b2 * x - a2 * y;
            z1 = b1 * x - a1 * y + z2;
            return y;
        }
        // As if the constant dx had always been added to the input: moves to another constant level, keeps the rest.
        inline void shift(Sample dx) noexcept {
            auto constant = *this;
            constant.settle(dx);
            z1 += constant.z1;
            z2 += constant.z2;
        }
    };
    using Biquad = BiquadOf<double>;

    // The built-in sounds: a legacy voice has the number of its channel, the new ones follow.
    static constexpr int kVoiceBuzz = kNumChannels, kVoiceLead = kNumChannels + 1;
    static constexpr int channelOfVoice(int voice) noexcept { return voice == kVoiceBuzz ? 3 : voice == kVoiceLead ? 2 : voice; }
    static constexpr int kVoiceRhythm = 1; // the channel's own number: RHYTHM has only this sound
    static constexpr bool isDriveVoice(int voice) noexcept { return voice == kVoiceRhythm || voice >= kNumChannels; }
    struct DriveVoice; // constants of a new voice
    static const DriveVoice* driveVoice(int voice) noexcept; // nullptr: a legacy voice

    // The curves of Biquad as a state variable filter whose coefficients can glide sample by sample: Biquad steps every
    // 32 samples, and a wide shelf stepped under a low note clicks. At 0 dB the sample passes untouched.
    struct KnobFilter {
        std::array<double, 6> c{0.0, 0.0, 0.0, 1.0, 0.0, 0.0}, to = c, step{}; // a1 a2 a3 of the filter, then dry, band, low
        double s1 = 0.0, s2 = 0.0;
        int left = 0;

        void reset() noexcept { s1 = s2 = 0.0; }
        void setLowShelf(double sr, double hz, double q, double db) noexcept {
            const double a = std::pow(10.0, db / 40.0), k = 1.0 / q;
            set(warp(sr, hz) / std::sqrt(a), k, 1.0, k * (a - 1.0), a * a - 1.0);
        }
        void setHighShelf(double sr, double hz, double q, double db) noexcept {
            const double a = std::pow(10.0, db / 40.0), k = 1.0 / q;
            set(warp(sr, hz) * std::sqrt(a), k, a * a, k * (1.0 - a) * a, 1.0 - a * a);
        }
        void setPeak(double sr, double hz, double q, double db) noexcept {
            const double a = std::pow(10.0, db / 40.0), k = 1.0 / (q * a);
            set(warp(sr, hz), k, 1.0, k * (a * a - 1.0), 0.0);
        }
        // Reach the coefficients just set in n samples, starting from those of `from`.
        void glide(const KnobFilter& from, int n) noexcept {
            c = from.c;
            left = n;
            for (size_t i = 0; i < c.size(); ++i) step[i] = (to[i] - c[i]) / n;
        }
        double process(double x) noexcept {
            if (left > 0) {
                if (--left == 0) c = to;
                else for (size_t i = 0; i < c.size(); ++i) c[i] += step[i];
            }
            const double v3 = x - s2, v1 = c[0] * s1 + c[1] * v3, v2 = s2 + c[1] * s1 + c[2] * v3;
            s1 = 2.0 * v1 - s1;
            s2 = 2.0 * v2 - s2;
            return c[3] * x + c[4] * v1 + c[5] * v2;
        }

    private:
        static double warp(double sr, double hz) noexcept { return std::tan(juce::MathConstants<double>::pi * hz / sr); }
        void set(double g, double k, double dry, double band, double low) noexcept {
            const double a1 = 1.0 / (1.0 + g * (g + k));
            c = to = {a1, g * a1, g * g * a1, dry, band, low};
            left = 0;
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
        std::array<KnobFilter, 5> rhythm; // Presence (3) and Depth (2) of the built-in RHYTHM instead of the two above
        Biquad dcBlock;
        Biquad fizzLpf;

        bool paused = false;        // not run in the previous block: the filters hold old sound
        bool dcFromBuiltin = false; // dcBlock holds the constant level of the built-in stages, not that of a NAM model
        double dcLevel = 0.0;       // the constant level of the NAM model dcBlock has settled to
        bool rhythmKnobs = false;   // Presence and Depth of the built-in RHYTHM (21-presence-shape), not of NAM or another amp
        bool coeffsValid = false;
        double lastSr = 0.0;
        int lastVoice = -1;
        bool lastIsNam = false;
        float lastBass = 0.0f;
        float lastMid = 0.0f;
        float lastTreble = 0.0f;
        float lastPresence = 0.0f;
        float lastDepth = 0.0f;
        bool lastBright = false;

        void reset() noexcept;
        void clearFilters() noexcept;
        void update(double sr, int voice, const AmpChannelParams& p, bool isNamActive);
        // Automation smoothing (20.12.2026): knob-only changes are applied by the caller in 32-sample
        // sub-blocks with interpolated knob values (setToneFilters); structural changes snap via update().
        bool sameStructure(double sr, int voice, const AmpChannelParams& p, bool isNamActive) const noexcept {
            return coeffsValid && lastSr == sr && lastVoice == voice && lastIsNam == isNamActive
                && lastBright == p.bright;
        }
        bool sameKnobs(const AmpChannelParams& p) const noexcept {
            return lastBass == p.bass && lastMid == p.mid && lastTreble == p.treble
                && lastPresence == p.presence && lastDepth == p.depth;
        }
        void setToneFilters(double sr, int ampChannel, float bass, float mid, float treble, float presence, float depth);
    };

    // The new voices: pre-emphasis, three triode stages at twice the host rate with a high-pass and a low-pass between
    // them, tone after the clipping. The half-band filters are all-pass pairs: about 2 samples of delay, no latency to
    // report, -70 dB from 0.6 of the host rate.
    struct DriveStages {
        const DriveVoice* voice = nullptr;
        std::array<Biquad, 2> pre;     // peak, low-pass
        std::array<Biquad, 4> between; // high-pass, low-pass after stages 1 and 2, at twice the rate
        std::array<Biquad, 4> post;    // high-pass, three peaks
        std::array<double, 3> offset{}, gain{}; // tanh(bias); gain of the stages at Gain 5
        double level = 1.0;
        struct AllPass {
            double x = 0.0, y = 0.0;
            double process(double in, double c) noexcept {
                const double out = (in - y) * c + x;
                x = in;
                return y = out;
            }
            double settle(double in) noexcept { return x = y = in; }
        };
        std::array<AllPass, 4> up, down;

        void reset() noexcept;
        void prepare(double sr, const DriveVoice& v) noexcept;
        template <bool Settle>
        double run(double x, float gain01, float sagComp) noexcept;
    };

    // The built-in CLEAN, after a 1973 Fender Twin Reverb (11-clean-twin): the scoop of its tone stack before one soft
    // clipper at twice the host rate, anti-aliased by its antiderivative, the rest of the response after it.
    struct CleanStages {
        std::array<Biquad, 4> pre, post;
        std::array<DriveStages::AllPass, 4> up, down;
        double last = 0.0, lastArea = 0.0; // of the clipper's input, for the anti-aliasing; set by reset()
        float knob = -1.0f;              // the Gain that drive and level were computed for
        double drive = 0.0, level = 0.0; // of the clipper and after it
        void reset() noexcept;
        void prepare(double sr) noexcept;
        double run(double x, float gain01) noexcept;
    };

    struct BuiltinTubeState {
        DriveStages driveStages;
        CleanStages cleanStages;
        float sagAttack = 0.004f, sagRelease = 0.0003f; // of the new voices: the same times at every rate
        Biquad stage1Hpf, stage2Hpf, stage3Lpf, powerLpf;
        Biquad voicingLow, voicingMid;
        double sr_ = 48000.0;
        int lastVoice_ = -1;
        float sagEnv = 0.0f;
        void reset() noexcept;
        void prepare(double sr);
        // True if the stages now belong to another voice than their state does: settle() has to follow.
        bool updateVoicing(int voice) noexcept;
        // Not in use (NAM, mono input or the amp section off): what the stages hold is out of date when they are used again.
        void bypassed() noexcept {
            lastVoice_ = -1;
            sagEnv = 0.0f;
        }
        float processSample(float x, int voice, float gain01) noexcept;
        // Biased stages put out a constant level at zero input. Starts every filter between them from the state long
        // silence leaves (from zero they click, 05-amp-click) and returns the constant output level. Constant time.
        float settle(int voice, float gain01) noexcept;
        template <bool Settle>
        float runStages(float x, int voice, float gain01) noexcept;
    };

    struct Slot {
        std::atomic<LoadedNam*> active{nullptr};
        std::atomic<LoadedNam*> pending{nullptr}; // published under loadMutex_, taken by the audio thread
        // Guarded by loadMutex_
        std::vector<NamTicket> requests;           // registered, not built yet; oldest first
        juce::uint64 lastSeq = 0, appliedSeq = 0;
        // Guarded by infoMutex
        mutable std::mutex infoMutex;
        NamSlotInfo info;                          // the model last published
        std::optional<NamSlotInfo> announced;      // a restored pick still on its way
        juce::uint64 announcedSeq = 0;
    };

    static bool looksLikeNamJson(const juce::File& f);
    static NamSlotInfo requestedInfo(const NamRequest& request);
    // Parses, validates and prepares a model for the given host rate. Touches no engine state.
    static juce::String buildModel(const NamRequest& request, double hostRate, int maxBlock,
                                   std::unique_ptr<LoadedNam>& out);
    NamTicket registerRequest(Slot& slot, NamTicket request, bool announce);
    juce::String applyRequestLocked(const NamTicket& request, std::unique_ptr<LoadedNam> model, juce::String error,
                                    bool* superseded);
    void publishLocked(Slot& slot, std::unique_ptr<LoadedNam> model);
    void prepareSlotLocked(Slot& slot);
    void installPublished(Slot& slot); // control thread only, while process() is not running
    void clearSlot(Slot& slot);
    void resetPedalLocked(); // under serviceMutex_
    struct Pedal {
        Slot slot;
        std::array<float, 2> mix{}; // per channel: one of them may have to wait for its core
        float inGain = 1.0f, outGain = 1.0f;
        bool gainsValid = false;
        int settleLeft = 0;
        bool wasOn = false;   // in the last block of the chain
        bool leaving = false; // the model fades out for the next one: its place in retiredSlots_ is spoken for
        bool heard() const noexcept { return std::max(mix[0], mix[1]) > 0.0f; }
        void restart() noexcept { // everything but the model
            mix.fill(0.0f);
            inGain = outGain = 1.0f;
            gainsValid = wasOn = leaving = false;
            settleLeft = 0;
        }
    };
    static bool isPedal(int pedal) noexcept { return pedal >= 0 && pedal < kNumPedals; }
    void playPedal(Pedal& pedal, juce::AudioBuffer<float>& buffer, const PedalParams& params, bool normalize, bool stereoInput,
                   bool hold) noexcept; // hold: no other model yet
    // Audio thread. A published model goes in only while there is a place for the one it replaces: until collectGarbage()
    // has made one, the pick waits and the old model plays on (05-nam-retire).
    bool canTakePending(const Slot& slot) const noexcept;
    bool takePending(Slot& slot) noexcept;
    // `numSamples` from `start` on with the model in the slot.
    void runPedal(Pedal& pedal, juce::AudioBuffer<float>& buffer, int start, int numSamples, float inputDb, float outputDb, bool normalize,
                  bool stereoInput, bool enabled) noexcept;
    void endBlock() noexcept; // audio thread, once per host block, after everything that plays a core

    // One amp sound with everything it remembers, except for the NAM cores and the built-in stages (tubeState_).
    struct Voice {
        std::array<ToneStack, 2> tone;
        std::array<int, 2> fadeInLeft{}; // equal, unless one channel had to wait for its core
        std::array<bool, 2> coreWasBusy{};
        int lastBuiltinVoice = -1; // of the previous block; -1: a NAM model or nothing played
        float inputGain = 1.0f;
        float masterGain = 1.0f;
        float tubeGain = 0.5f;
        float prevTargetMaster = 1.0f; // previous block's master target: in-block linear ramp before the one-pole
        bool gainsValid = false;
    };
    // `nam`: the model to play, nullptr: the built-in amp. tubesInUse: the other voice of a change plays the built-in stages.
    void playVoice(Voice& v, LoadedNam* nam, juce::AudioBuffer<float>& buffer, int ampChannel, const AmpChannelParams& params,
                   bool stereoInput, bool tubesInUse) noexcept;
    static LoadedNam* modelIn(LoadedNam* nam) noexcept { return nam != nullptr && nam->dspL != nullptr ? nam : nullptr; }
    void beginSwap(int ampChannel, bool audible) noexcept; // takes a published model for the channel that plays
    void installIncoming() noexcept;  // audio thread: the end of a change, early or not. The voice is not switched here.
    void dropSwap() noexcept;         // the change ends at once: the model goes in, the current voice stays
    void retire(LoadedNam* old) noexcept;
    void stopSwap();                  // control thread only, while process() is not running

    static constexpr size_t kRetiredCap = 64;
    std::array<Slot, kNumChannels> slots_;
    std::array<Pedal, kNumPedals> pedals_;
    std::vector<float> pedalDry_;
    // A model that takes over in the middle of a note answers with a jolt of its own before it settles: up to 30 ms (measured).
    static constexpr double kPedalSettleMs = 30.0;
    // The order asked for (two bits a place) and the one that plays. chainMix_: the chain against its input, 1 but for a change.
    static constexpr unsigned kPedalsAsNumbered = 0b11100100u;
    std::atomic<unsigned> wantedOrder_{kPedalsAsNumbered};
    unsigned order_ = kPedalsAsNumbered;
    static int pedalAt(unsigned order, int place) noexcept { return static_cast<int>((order >> (2 * place)) & 3u); }
    float chainMix_ = 1.0f;
    int chainSettleLeft_ = 0;
    bool chainCalled_ = false, chainPlayed_ = false; // processPedals() ran in this block, in the block before
    std::array<std::atomic<LoadedNam*>, kRetiredCap> retiredSlots_{};
    // Held by collectGarbage() and reset(): one thread at a time cleans, resets or frees models. Never the audio thread.
    std::mutex serviceMutex_;
    std::mutex garbageMutex_;
    std::vector<std::unique_ptr<LoadedNam>> garbage_;

    // Orders picks, clears, publication and prepare(). Never taken by the audio thread, never held while a loader
    // thread builds a model. sampleRate_ and maxBlockSize_ are read by loaders under it.
    mutable std::mutex loadMutex_;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;

    std::array<Voice, 2> voices_;     // the second one is for the new sound during a change
    int currentVoice_ = 0;
    std::array<BuiltinTubeState, 2> tubeState_;

    // Audio thread. A model taken from a slot that has not replaced the old one yet; a place in retiredSlots_ is kept for that.
    static constexpr double kSwapSettleMs = 30.0; // as kPedalSettleMs
    LoadedNam* incoming_ = nullptr;
    int incomingChannel_ = 0;
    int swapLeft_ = 0;                // samples to the end of the change
    bool playedLast_ = false;         // process() ran in the block before
    juce::AudioBuffer<float> swapBuffer_; // also the input of the pedals while their order changes

    int lastAmpChannel_ = -1;
    // Block lengths for skipped(), which may not know its own. 0: none yet
    int blockLength_ = 0;   // of the current block
    int previousBlock_ = 0;
    int usualBlock_ = 0;    // the shortest that came twice in a row since prepare(): an odd one out does not count, and
                            // too low only means that a core is not flushed on the audio thread
    int crossfadeTotalSamples_ = 512;

    float gainSmoothCoef_ = 0.005f;
};

} // namespace buzzrig
