#pragma once

// Multivoicer / Harmonizer core (v3 stage 20). No JUCE, no BuzzRigProcessor.
//
// Up to four voices over a monophonic line. Two laws, chosen by Params::ownVoices (20-voice-edit):
//   false - as before: `voices` adds third, fifth, octave up, octave down in this order; the panorama follows
//           their number and the detune. VoiceParams are not read.
//   true  - every voice has its own VoiceParams. `voices` is not read; the detune does not move the panorama.
// Note analysis: NoteTracker (stage 18). Pitch shift: polypitch::PolyPitchEngine (src/dsp, Tight mode),
// one mono instance per voice. The dry path is delayed by the engine latency (getLatencySamples()),
// which is constant for a given sample rate, including bypass.
//
// Harmony (ownVoices = false; the interval of an own voice is VoiceParams::degree / semitones):
//   Diatonic - third / fifth are the scale notes 2 / 4 degrees above the played note. A note outside
//              the scale is first moved to the nearest scale note (the lower one on a tie).
//   Chordal  - fixed parallel intervals of the tonic triad of the scale.
//   MIDI     - the voices sing the last (up to `voices`, max 4) active MIDI notes.
//   Octave voices are always the played note +-12. Cents of the played note are kept (the shift is a
//   fixed ratio). A shift outside +-24 st is folded by octaves.
//
// Voices open on NoteOn (about 40-50 ms after the pick, see NoteTracker.h) and close on NoteOff.
// releaseAll() (all-notes-off, transport stop) closes them until the next NoteOn or MIDI note.
//
// Audio thread: process(), processSlot(), handleMidi(), setTransportPlaying(), reset() do not
// allocate, lock or do I/O. prepare() allocates. The object is large (NoteTracker ~80 KB): no stack.
//
// MIDI is sample accurate if the caller splits the block at event offsets:
//   process(up to offset); handleMidi(status, d1, d2); ... process(rest).

#include "NoteTracker.h"
#include "PitchStage.h"
#include "dsp/PolyPitchEngine.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace buzzrig::multivoice {

inline constexpr int kVoices = 4;
inline constexpr int kDefaultVoices = 3; // on in a new instance; sets the level of own voices

enum class Mode { Diatonic = 0, Chordal, Midi };
enum class Scale { Major = 0, Minor, Dorian, Phrygian, Mixolydian };
enum class Humanize { Off = 0, Low, High }; // 0 / 5 / 15 ms
enum class Position { Pre = 0, Post };

// One voice of the law ownVoices = true.
struct VoiceParams {
    bool on = true;
    int degree = 0;        // Diatonic: scale steps, -7..7. 0 = unison, +-7 = octave: both follow the played note itself
    int semitones = 0;     // Chordal: -12..12
    float levelDb = 0.0f;  // kMinLevelDb = silent .. kMaxLevelDb; never changes another voice
    float pan = 0.0f;      // -1 = left .. 1 = right, equal power
    float detuneCents = 0.0f; // -50..50, added to the global spread
    float delayMs = 0.0f;     // 0..50, after Humanize and the note envelope
};
inline constexpr int kMaxDegree = 7, kMaxSemitones = 12;
inline constexpr float kMinLevelDb = -60.0f, kMaxLevelDb = 6.0f;

struct Params {
    int key = 8;                 // 0 = C ... 11 = B
    Scale scale = Scale::Minor;
    int voices = 3;              // 1..4
    float detuneCents = 15.0f;   // 0..50, also spreads the voices in stereo
    float mixPct = 45.0f;        // linear dry / wet
    Mode mode = Mode::Diatonic;
    Humanize humanize = Humanize::Low;
    Position position = Position::Post; // used by processSlot() only
    bool bypass = false;
    bool ownVoices = false;
    std::array<VoiceParams, kVoices> voice{{{true, 2, 3, 0.0f, -0.3f}, {true, 4, 7, 0.0f, 0.3f},
                                            {true, 7, 12, 0.0f, 0.0f}, {false, -7, -12, 0.0f, 0.15f}}};
};

inline const std::array<int, 7>& scaleSemitones(Scale s) noexcept {
    static constexpr std::array<std::array<int, 7>, 5> t{{{0, 2, 4, 5, 7, 9, 11},
                                                          {0, 2, 3, 5, 7, 8, 10},
                                                          {0, 2, 3, 5, 7, 9, 10},
                                                          {0, 1, 3, 5, 7, 8, 10},
                                                          {0, 2, 4, 5, 7, 9, 10}}};
    return t[static_cast<size_t>(std::clamp(static_cast<int>(s), 0, 4))];
}

// The scale note `degree` steps away from the played one. A note outside the scale counts from the nearest scale
// note (the lower one on a tie); unison and octaves follow the played note itself.
inline int diatonicNote(int played, int key, Scale scale, int degree) noexcept {
    if (degree % 7 == 0)
        return played + 12 * (degree / 7);
    const auto& s = scaleSemitones(scale);
    // Searching downwards first makes ties go low.
    for (int dist = 0; dist <= 6; ++dist) {
        for (const int candidate : {played - dist, played + dist}) {
            const int rel = candidate - key + 120; // non-negative
            for (int d = 0; d < 7; ++d) {
                if (rel % 12 != s[static_cast<size_t>(d)])
                    continue;
                const int step = d + degree + 7; // one octave up: non-negative
                return candidate - s[static_cast<size_t>(d)] + 12 * (step / 7 - 1) + s[static_cast<size_t>(step % 7)];
            }
        }
    }
    return played;
}

// Target MIDI note of voice 0..3 for Diatonic / Chordal, ownVoices = false.
inline int harmonyNote(int played, int key, Scale scale, Mode mode, int voice) noexcept {
    if (voice >= 2)
        return voice == 2 ? played + 12 : played - 12;
    const int step = voice == 0 ? 2 : 4;
    return mode == Mode::Chordal ? played + scaleSemitones(scale)[static_cast<size_t>(step)]
                                 : diatonicNote(played, key, scale, step);
}

// The same for either law.
inline int targetNote(int played, const Params& p, Mode mode, int voice) noexcept {
    if (!p.ownVoices)
        return harmonyNote(played, p.key, p.scale, mode, voice);
    const auto& v = p.voice[static_cast<size_t>(voice)];
    return mode == Mode::Chordal ? played + v.semitones : diatonicNote(played, p.key, p.scale, v.degree);
}

inline bool isVoiceOn(const Params& p, int voice) noexcept {
    return p.ownVoices ? p.voice[static_cast<size_t>(voice)].on : voice < p.voices;
}
inline int countVoices(const Params& p) noexcept {
    int n = 0;
    for (int k = 0; k < kVoices; ++k)
        n += isVoiceOn(p, k) ? 1 : 0;
    return n;
}

// Share of the detune by voice count (ownVoices = false), also the share of the panorama.
inline constexpr float kPanPosition[kVoices][kVoices] = {
    {0, 0, 0, 0}, {-1, 1, 0, 0}, {-1, 1, 0, 0}, {-1, 1, -0.5f, 0.5f}};

// ownVoices = true: voices 1 and 2 are pulled apart as soon as they are not alone, voices 3 and 4 while both are on. For the
// voices of every old count this is the table above; a voice only ever has one offset of its own, or none.
inline float detunePosition(const Params& p, int voice) noexcept {
    if (!p.ownVoices)
        return kPanPosition[p.voices - 1][voice];
    const bool apart = voice < 2 ? countVoices(p) > 1 : p.voice[2].on && p.voice[3].on;
    return apart ? kPanPosition[kVoices - 1][voice] : 0.0f;
}

inline float levelGain(float db) noexcept { return db <= kMinLevelDb ? 0.0f : std::pow(10.0f, db * 0.05f); }

// The voices of the old law as own voices: same notes, pitch and panorama; the level holds the old 1 / sqrt(voices).
inline std::array<VoiceParams, kVoices> toOwnVoices(const Params& p) noexcept {
    auto out = Params{}.voice;
    const float level = 10.0f * std::log10(static_cast<float>(kDefaultVoices) / static_cast<float>(p.voices));
    for (int k = 0; k < kVoices; ++k) {
        auto& v = out[static_cast<size_t>(k)];
        v.on = k < p.voices;
        v.semitones = harmonyNote(60, 0, p.scale, Mode::Chordal, k) - 60;
        v.levelDb = v.on ? level : 0.0f;
        v.pan = kPanPosition[v.on ? p.voices - 1 : kVoices - 1][k] * p.detuneCents / 50.0f;
    }
    return out;
}

inline int foldShift(int semitones) noexcept {
    while (semitones > 24)
        semitones -= 12;
    while (semitones < -24)
        semitones += 12;
    return semitones;
}

// Held MIDI notes with sustain pedal (per channel). Fixed size, no allocation.
class MidiNotes {
public:
    void clear() noexcept {
        for (auto& e : entries_)
            e.used = false;
        sustain_.fill(false);
    }

    void noteOn(int channel, int note) noexcept {
        Entry* slot = nullptr;
        for (auto& e : entries_) {
            if (e.used && e.channel == channel && e.note == note) {
                slot = &e;
                break;
            }
            if (slot == nullptr || (slot->used && (!e.used || e.order < slot->order)))
                slot = &e; // a free entry, else the oldest
        }
        *slot = {true, true, channel, note, ++counter_};
    }

    void noteOff(int channel, int note) noexcept {
        for (auto& e : entries_)
            if (e.used && e.channel == channel && e.note == note) {
                e.keyDown = false;
                e.used = sustain_[static_cast<size_t>(channel)];
            }
    }

    void sustain(int channel, bool down) noexcept {
        sustain_[static_cast<size_t>(channel)] = down;
        if (!down)
            for (auto& e : entries_)
                if (e.used && e.channel == channel && !e.keyDown)
                    e.used = false;
    }

    // Newest distinct note numbers first; returns how many (<= maxNotes).
    int latest(std::array<int, kVoices>& out, int maxNotes) const noexcept {
        int count = 0;
        uint64_t below = ~uint64_t{0};
        while (count < std::min(maxNotes, kVoices)) {
            const Entry* best = nullptr;
            for (const auto& e : entries_)
                if (e.used && e.order < below && (best == nullptr || e.order > best->order))
                    best = &e;
            if (best == nullptr)
                break;
            below = best->order;
            if (std::find(out.begin(), out.begin() + count, best->note) == out.begin() + count)
                out[static_cast<size_t>(count++)] = best->note;
        }
        return count;
    }

    // Notes that are down or held by the pedal, one bit each: [0] 0..63, [1] 64..127.
    std::array<uint64_t, 2> mask() const noexcept {
        std::array<uint64_t, 2> m{};
        for (const auto& e : entries_)
            if (e.used)
                m[static_cast<size_t>(e.note >> 6)] |= uint64_t{1} << (e.note & 63);
        return m;
    }

private:
    struct Entry {
        bool used = false, keyDown = false;
        int channel = 0, note = 0;
        uint64_t order = 0;
    };
    std::array<Entry, 64> entries_{};
    std::array<bool, 16> sustain_{};
    uint64_t counter_ = 0;
};

// Linear ramp towards a target with a fixed time for a full-scale (1.0) move.
struct Ramp {
    float value = 0.0f, target = 0.0f, step = 1.0f;
    void setTime(double sampleRate, double seconds) noexcept {
        step = static_cast<float>(1.0 / std::max(1.0, sampleRate * seconds));
    }
    void snap(float v) noexcept { value = target = v; }
    float next(float s) noexcept {
        if (value < target)
            value = std::min(target, value + s);
        else if (value > target)
            value = std::max(target, value - s);
        return value;
    }
    float next() noexcept { return next(step); }
};

class Multivoicer {
public:
    static constexpr int kChunk = 256;
    static constexpr float kHumanizeShare[kVoices] = {0.6f, 1.0f, 0.8f, 0.4f}; // of the 5 / 15 ms

    void prepare(double sampleRate) {
        sampleRate_ = std::clamp(sampleRate, 8000.0, 192000.0);
        tracker_.prepare(sampleRate_);
        for (auto& v : voice_) {
            v.engine.prepare(sampleRate_, 1, polypitch::QualityMode::Tight);
            v.line.assign(kLineSize, 0.0f);
            v.timing.prepare(sampleRate_);
            v.gain.setTime(sampleRate_, 1.0);
        }
        latency_ = voice_[0].engine.getLatencySamples();
        dry_.prepare(latency_, kChunk);
        mix_.setTime(sampleRate_, 0.015);
        slotFade_.setTime(sampleRate_, 0.010);
        bypassFade_.setTime(sampleRate_, 0.010);
        attackStep_ = static_cast<float>(1.0 / (0.005 * sampleRate_));
        releaseStep_ = static_cast<float>(1.0 / (0.030 * sampleRate_));
        panStep_ = static_cast<float>(1.0 / (0.020 * sampleRate_));
        meterStep_ = static_cast<float>(1.0 / (0.100 * sampleRate_));
        slowStep_ = static_cast<float>(1.0 / (kFrameSeconds * sampleRate_));
        humanFadeStep_ = static_cast<float>(1.0 / (0.020 * sampleRate_));
        reset();
    }

    // Also forgets MIDI notes. Parameters are kept and applied without ramps.
    void reset() noexcept {
        tracker_.reset();
        midi_.clear();
        dry_.reset();
        armed_ = true;
        playing_ = false;
        sounding_ = false; // the note belongs to the audio that is forgotten here
        slotNote_.fill(-1);
        for (int k = 0; k < kVoices; ++k) {
            auto& v = voice_[static_cast<size_t>(k)];
            v.engine.reset();
            std::fill(v.line.begin(), v.line.end(), 0.0f);
            v.timing.clear();
            v.write = 0;
            v.running = false;
            v.gain.snap(0.0f);
            v.swapLeft = v.warm = v.slow = 0;
            v.meter = 0.0f;
            // A non-unison start: PolyPitchEngine picks its wet high-pass per process() call from the
            // current ratio, so leaving ratio 1 at the first note would depend on the host block size.
            // An own voice starts at its interval above the tonic: a unison one stays at ratio 1, see updateTargets().
            v.shift = params_.ownVoices && params_.mode != Mode::Midi
                          ? targetNote(60 + params_.key, params_, params_.mode, k) - 60 - params_.key
                          : harmonyNote(60, params_.key, params_.scale, Mode::Chordal, k) - 60;
            v.delay = v.oldDelay = 0;
            v.delayFade = 1.0f;
        }
        fresh_ = true;
        bypassed_ = params_.bypass;
        bypassFade_.snap(params_.bypass ? 0.0f : 1.0f);
        activeSlot_ = params_.position;
        slotFade_.snap(1.0f);
        publishKeys();
        publish();
    }

    void setParams(const Params& p) noexcept {
        const Params before = params_;
        params_ = p;
        params_.key = std::clamp(p.key, 0, 11);
        params_.voices = std::clamp(p.voices, 1, kVoices);
        params_.detuneCents = std::clamp(p.detuneCents, 0.0f, 50.0f);
        params_.mixPct = std::clamp(p.mixPct, 0.0f, 100.0f);
        for (size_t k = 0; k < params_.voice.size(); ++k) {
            auto& v = params_.voice[k];
            v.degree = std::clamp(v.degree, -kMaxDegree, kMaxDegree);
            v.semitones = std::clamp(v.semitones, -kMaxSemitones, kMaxSemitones);
            v.levelDb = std::clamp(v.levelDb, kMinLevelDb, kMaxLevelDb);
            v.pan = std::clamp(v.pan, -1.0f, 1.0f);
            v.detuneCents = std::clamp(v.detuneCents, -50.0f, 50.0f);
            v.delayMs = std::isfinite(v.delayMs) ? std::clamp(v.delayMs, 0.0f, 50.0f) : 0.0f;
            if (before.ownVoices && !params_.ownVoices)
                voice_[k].timing.clear();
            auto& level = voice_[k].level;
            if (!params_.ownVoices)
                level.target = 1.0f;
            else if (!before.ownVoices || std::abs(before.voice[k].levelDb - v.levelDb) > 0.0f)
                level.target = levelGain(v.levelDb);
        }
    }
    const Params& getParams() const noexcept { return params_; }
    int getLatencySamples() const noexcept { return latency_; }

    // Channel voice messages only; others are ignored.
    void handleMidi(int status, int data1, int data2) noexcept {
        const int type = status & 0xf0, ch = status & 0x0f;
        data1 &= 0x7f;
        if (type == 0x90 && data2 > 0) {
            midi_.noteOn(ch, data1);
            armed_ = true;
        } else if (type == 0x80 || type == 0x90) {
            midi_.noteOff(ch, data1);
        } else if (type == 0xb0) {
            if (data1 == 64)
                midi_.sustain(ch, data2 >= 64);
            else if (data1 == 121)
                midi_.sustain(ch, false);
            else if (data1 == 120 || data1 == 123)
                releaseAll();
        }
        publishKeys();
    }

    // Call once per block with the host transport state; a stop releases the voices.
    void setTransportPlaying(bool playing) noexcept {
        if (playing_ && !playing)
            releaseAll();
        playing_ = playing;
    }

    // State restore on the audio thread. Do not disturb dry compensation or old zero-delay sessions.
    void discardVoiceDelays() noexcept {
        bool delayed = false;
        for (auto& v : voice_) {
            delayed |= v.timing.delayed();
            v.timing.clear();
        }
        if (delayed)
            releaseAll();
    }

    void releaseAll() noexcept {
        midi_.clear();
        publishKeys();
        slotNote_.fill(-1);
        armed_ = false;
    }

    // In place, 1 or 2 channels. `analysis` = monophonic line for the note tracker (BuzzRig: before the
    // drive, after Transpose); nullptr = mono sum of the input (satellite).
    void process(float* const* io, int numCh, int numSamples, const float* analysis = nullptr) noexcept {
        numCh = std::clamp(numCh, 1, 2);
        for (int pos = 0; pos < numSamples; pos += kChunk) {
            const int n = std::min(kChunk, numSamples - pos);
            float* chunk[2] = {io[0] + pos, numCh > 1 ? io[1] + pos : io[0] + pos};
            processChunk(chunk, numCh, n, analysis != nullptr ? analysis + pos : nullptr);
        }
        publish();
    }

    // PRE/POST in a chain: call at both places in chain order (Pre first) every block; only the selected
    // one processes. A change fades out at the old place, then fades in at the new one (a few ms of
    // unprocessed signal; the total latency is unchanged once settled).
    void processSlot(Position slot, float* const* io, int numCh, int numSamples, const float* analysis) noexcept {
        if (slot == Position::Pre && activeSlot_ != params_.position && slotFade_.value <= 0.0f) {
            const MidiNotes held = midi_; // held keys and the transport state survive the move
            const bool playing = playing_;
            reset(); // takes params_.position
            midi_ = held;
            publishKeys();
            playing_ = playing;
            slotFade_.snap(0.0f);
        }
        if (slot != activeSlot_)
            return;
        numCh = std::clamp(numCh, 1, 2);
        slotFade_.target = params_.position == activeSlot_ ? 1.0f : 0.0f;
        for (int pos = 0; pos < numSamples; pos += kChunk) {
            const int n = std::min(kChunk, numSamples - pos);
            float* chunk[2] = {io[0] + pos, numCh > 1 ? io[1] + pos : io[0] + pos};
            for (int c = 0; c < numCh; ++c)
                std::copy(chunk[c], chunk[c] + n, unprocessed_[static_cast<size_t>(c)].begin());
            processChunk(chunk, numCh, n, analysis != nullptr ? analysis + pos : nullptr);
            for (int i = 0; i < n; ++i) {
                const float g = slotFade_.next();
                if (g < 1.0f)
                    for (int c = 0; c < numCh; ++c)
                        chunk[c][i] = g * chunk[c][i]
                                      + (1.0f - g) * unprocessed_[static_cast<size_t>(c)][static_cast<size_t>(i)];
            }
        }
        publish();
    }

    // Telemetry for the UI (any thread). -1 = no note / voice muted.
    int playedNote() const noexcept { return shownPlayed_.load(std::memory_order_relaxed); }
    int voiceNote(int v) const noexcept { return shownVoice_[static_cast<size_t>(v)].load(std::memory_order_relaxed); }
    // Held MIDI keys (down or under the pedal), known in every mode and while bypassed; see MidiNotes::mask().
    std::array<uint64_t, 2> heldKeys() const noexcept {
        return {shownKeys_[0].load(std::memory_order_relaxed), shownKeys_[1].load(std::memory_order_relaxed)};
    }
    // Peak of the voice with its own level, before the panorama and MIX; falls to 0 within 100 ms.
    float voiceLevel(int v) const noexcept { return shownLevel_[static_cast<size_t>(v)].load(std::memory_order_relaxed); }

private:
    static constexpr int kLineSize = 4096; // > 15 ms at 192 kHz
    static constexpr double kFrameSeconds = 0.085;

    // Delay the enveloped signal: even a MIDI note shorter than the delay comes out intact.
    // Keep history at zero too. Two stationary taps avoid a pitch sweep when the time jumps.
    struct VoiceDelay {
        std::vector<float> line;
        int write = 0, valid = 0, tap = 0, previous = 0;
        float fade = 1.0f;
        Ramp gate;

        void prepare(double rate) {
            line.resize(static_cast<size_t>(std::ceil(0.050 * rate)) + 1);
            gate.setTime(rate, 0.005);
        }
        void clear() noexcept {
            write = valid = tap = previous = 0;
            fade = 1.0f;
            gate.snap(1.0f);
        }
        bool delayed() const noexcept { return tap != 0 || fade < 1.0f; }

        void target(int samples, bool enabled) noexcept {
            if (valid == 0)
                tap = samples;
            if (samples != tap && fade >= 1.0f) {
                previous = tap;
                tap = samples;
                fade = 0.0f;
            }
            gate.target = enabled || !delayed() ? 1.0f : 0.0f;
        }

        float read(int age) const noexcept {
            if (age > valid) return 0.0f;
            const int pos = write - age;
            return line[static_cast<size_t>(pos < 0 ? pos + static_cast<int>(line.size()) : pos)];
        }

        float process(float x, float fadeStep) noexcept {
            line[static_cast<size_t>(write)] = x;
            float y = read(tap);
            if (fade < 1.0f) {
                const float old = read(previous);
                y = old + fade * (y - old);
                fade = std::min(1.0f, fade + fadeStep);
            }
            if (++write == static_cast<int>(line.size())) write = 0;
            valid = std::min(valid + 1, static_cast<int>(line.size()) - 1);
            const float g = gate.next();
            if (g == 0.0f) valid = 0;
            return y * g;
        }
    };

    struct Voice {
        VoiceDelay timing;
        polypitch::PolyPitchEngine engine;
        std::vector<float> line; // humanize delay
        int write = 0, delay = 0, oldDelay = 0;
        float delayFade = 1.0f;
        Ramp gain, level{1.0f, 1.0f, 1.0f};
        float left = 1.0f, right = 1.0f;
        int shift = 0;
        float cents = 0.0f;
        bool running = false;
        int warm = 0;                       // samples until a restarted engine sounds; the gain waits for them
        int slow = 0;                       // samples of the slow opening after a restart under a note
        int swapLeft = 0, nextShift = 0;    // fading out before a restart at the next interval
        float nextCents = 0.0f;
        float meter = 0.0f;
    };

    struct Note {
        int offset;
        bool on;
    };

    void processChunk(float* const* io, int numCh, int n, const float* analysis) noexcept {
        for (int i = 0; i < n; ++i)
            mono_[static_cast<size_t>(i)] = numCh > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];

        if (!params_.bypass && bypassed_) { // re-enabled: the tracker was not fed
            tracker_.reset();
            for (auto& v : voice_) {
                v.timing.clear();
                v.running = false;
            }
            bypassed_ = false;
        }
        bypassFade_.target = params_.bypass ? 0.0f : 1.0f;

        // NoteTracker emits at most a few events per 4 ms hop; 32 is far above a 256-sample chunk.
        std::array<Note, 32> notes{};
        int count = 0;
        if (!bypassed_) {
            tracker_.process(analysis != nullptr ? analysis : mono_.data(), n, [&](const NoteTracker::Event& e) {
                if (e.type == NoteTracker::EventType::Pitch || count >= static_cast<int>(notes.size()))
                    return;
                if (e.type == NoteTracker::EventType::NoteOn) {
                    notes[static_cast<size_t>(count++)] = {e.sampleOffset, true};
                    pendingNotes_[static_cast<size_t>(count - 1)] = e.midiNote;
                } else {
                    notes[static_cast<size_t>(count++)] = {e.sampleOffset, false};
                }
            });
        } else {
            sounding_ = false;
        }

        std::array<const float*, 2> in{io[0], io[1]};
        std::array<float*, 2> del{delayed_[0].data(), delayed_[1].data()};
        dry_.process(in.data(), del.data(), numCh, n);

        int start = 0, next = 0;
        while (start < n) {
            while (next < count && notes[static_cast<size_t>(next)].offset <= start) {
                sounding_ = notes[static_cast<size_t>(next)].on;
                if (sounding_) {
                    played_ = pendingNotes_[static_cast<size_t>(next)];
                    armed_ = true;
                }
                ++next;
            }
            const int end = next < count ? std::min(n, notes[static_cast<size_t>(next)].offset) : n;
            updateTargets();
            render(io, numCh, start, end - start);
            start = end;
        }
        for (; next < count; ++next) { // events on the last sample
            sounding_ = notes[static_cast<size_t>(next)].on;
            if (sounding_) {
                played_ = pendingNotes_[static_cast<size_t>(next)];
                armed_ = true;
            }
        }
        if (params_.bypass && bypassFade_.value <= 0.0f)
            bypassed_ = true;
    }

    void updateMidiSlots() noexcept {
        std::array<int, kVoices> want{};
        const int count = midi_.latest(want, countVoices(params_));
        const auto wanted = want.begin() + count;
        for (auto& s : slotNote_) // a held note keeps its voice
            if (s >= 0 && std::find(want.begin(), wanted, s) == wanted)
                s = -1;
        for (int k = 0; k < kVoices; ++k)
            if (!isVoiceOn(params_, k))
                slotNote_[static_cast<size_t>(k)] = -1;
        for (int i = 0; i < count; ++i) {
            const int note = want[static_cast<size_t>(i)];
            if (std::find(slotNote_.begin(), slotNote_.end(), note) != slotNote_.end())
                continue;
            for (int k = 0; k < kVoices; ++k)
                if (isVoiceOn(params_, k) && slotNote_[static_cast<size_t>(k)] < 0) {
                    slotNote_[static_cast<size_t>(k)] = note;
                    break;
                }
        }
    }

    static bool isUnison(int shift, float cents) noexcept { // |ratio - 1| <= 1e-3, the bound of PolyPitchEngine
        return std::abs(static_cast<float>(shift) * 100.0f + cents) < 1.75f;
    }

    void updateTargets() noexcept {
        const bool midiMode = params_.mode == Mode::Midi;
        updateMidiSlots();
        const float spread = params_.detuneCents / 50.0f;
        const int humanMs = params_.humanize == Humanize::Off ? 0 : (params_.humanize == Humanize::Low ? 5 : 15);
        for (int k = 0; k < kVoices; ++k) {
            auto& v = voice_[static_cast<size_t>(k)];
            const bool used = isVoiceOn(params_, k);
            const int midiNote = slotNote_[static_cast<size_t>(k)];
            const bool on = used && sounding_ && armed_ && !params_.bypass && (!midiMode || midiNote >= 0);
            v.gain.target = on ? 1.0f : 0.0f;
            int shift = v.swapLeft > 0 ? v.nextShift : v.shift;
            if (sounding_ && (!midiMode || midiNote >= 0)) { // a releasing voice keeps its interval
                const int target = midiMode ? midiNote : targetNote(played_, params_, params_.mode, k);
                shift = foldShift(target - played_);
            }
            const float position = detunePosition(params_, k);
            const auto& settings = params_.voice[static_cast<size_t>(k)];
            float cents = used ? position * params_.detuneCents : (v.swapLeft > 0 ? v.nextCents : v.cents);
            if (params_.ownVoices) {
                if (used) cents += settings.detuneCents;
                v.timing.target(static_cast<int>(std::lround(sampleRate_ * 0.001 * settings.delayMs)), used && armed_);
            }
            // A jump across zero on a unison voice can pass through the HPF threshold inside the glide.
            const bool crosses = shift == 0 && v.shift == 0 && cents * v.cents < 0.0f;
            if (params_.ownVoices && v.running
                && (v.swapLeft > 0 || crosses || isUnison(shift, cents) != isUnison(v.shift, v.cents))) {
                // PolyPitchEngine switches its high-pass off at ratio 1, per process() call and with a jump. Unison is
                // an ordinary interval here, so the voice goes there and back through a short silence and a restart.
                if (v.swapLeft == 0)
                    v.swapLeft = 1 + static_cast<int>(std::ceil(v.gain.value / attackStep_));
                v.nextShift = shift;
                v.nextCents = cents;
            } else {
                v.swapLeft = 0;
                v.shift = shift;
                v.cents = cents;
            }
            const float pan = params_.ownVoices ? params_.voice[static_cast<size_t>(k)].pan : (used ? position * spread : 0.0f);
            const float angle = 0.785398163f * (1.0f + pan);
            panTarget_[static_cast<size_t>(k)] = {1.41421356f * std::cos(angle), 1.41421356f * std::sin(angle)};
            const int delay = static_cast<int>(std::lround(sampleRate_ * 0.001 * humanMs * kHumanizeShare[k]));
            if (delay != v.delay && v.delayFade >= 1.0f) {
                v.oldDelay = v.delay;
                v.delay = delay;
                v.delayFade = 0.0f;
            }
        }
    }

    void render(float* const* io, int numCh, int start, int n) noexcept {
        if (n <= 0)
            return;
        std::fill(wet_[0].begin(), wet_[0].begin() + n, 0.0f);
        std::fill(wet_[1].begin(), wet_[1].begin() + n, 0.0f);
        mix_.target = params_.mixPct * 0.01f;
        // Own voices: a constant, that of the three voices of a new instance. Neither a switch nor a level moves the others.
        const float norm = 1.0f / std::sqrt(static_cast<float>(params_.ownVoices ? kDefaultVoices : params_.voices));
        normGain_.target = norm;
        if (fresh_) {
            mix_.snap(mix_.target);
            normGain_.snap(norm);
        }

        for (int k = 0; k < kVoices; ++k) {
            auto& v = voice_[static_cast<size_t>(k)];
            const bool fadingTail = v.timing.delayed() && v.timing.gate.value > 0.0f && v.timing.valid > 0;
            const bool need = !bypassed_ && (isVoiceOn(params_, k) || v.gain.value > 0.0f || fadingTail);
            if (!need) {
                v.timing.clear();
                v.running = false;
                v.gain.snap(0.0f);
                v.swapLeft = 0;
                v.meter = 0.0f;
                continue;
            }
            int done = 0;
            if (v.swapLeft > 0) {
                done = std::min(n, v.swapLeft);
                const float open = std::exchange(v.gain.target, 0.0f);
                renderVoice(k, numCh, start, 0, done, attackStep_);
                v.gain.target = open;
                v.swapLeft -= done;
                if (v.swapLeft == 0) {
                    v.shift = v.nextShift;
                    v.cents = v.nextCents;
                    v.running = false;
                }
            }
            if (done < n)
                renderVoice(k, numCh, start, done, n - done, v.gain.target > v.gain.value ? attackStep_ : releaseStep_);
        }

        for (int i = 0; i < n; ++i) {
            const float m = mix_.next() * bypassFade_.next();
            const float g = normGain_.next(panStep_);
            for (int c = 0; c < numCh; ++c)
                io[c][start + i] = (1.0f - m) * delayed_[static_cast<size_t>(c)][static_cast<size_t>(start + i)]
                                   + m * g * wet_[static_cast<size_t>(c)][static_cast<size_t>(i)];
        }
        fresh_ = false;
    }

    // Adds n samples of voice k to wet_, from sample `at` of the current piece on.
    void renderVoice(int k, int numCh, int start, int at, int n, float gainStep) noexcept {
        auto& v = voice_[static_cast<size_t>(k)];
        polypitch::EngineParams ep;
        ep.semitones = static_cast<float>(v.shift);
        ep.fineCents = v.cents;
        ep.mode = polypitch::QualityMode::Tight;
        v.engine.setParams(ep);
        const auto pan = panTarget_[static_cast<size_t>(k)];
        if (!v.running) {
            v.engine.reset();
            std::fill(v.line.begin(), v.line.end(), 0.0f);
            v.running = true;
            v.oldDelay = v.delay;
            v.delayFade = 1.0f;
            v.left = pan[0];
            v.right = pan[1];
            v.level.value = v.level.target;
            v.warm = v.slow = 0;
            if (params_.ownVoices) {
                // In the middle of a note the empty engine starts with a step, then swings by up to 50 % until its
                // analysis frame (85 ms) is full: open behind the step, and slowly.
                v.gain.value = 0.0f;
                v.warm = latency_ + v.delay;
                v.slow = sounding_ ? static_cast<int>(kFrameSeconds * sampleRate_) : 0;
            }
        }
        const float* in[1] = {mono_.data() + start + at};
        float* out[1] = {shifted_.data()};
        v.engine.process(in, out, 1, n);

        float peak = 0.0f;
        for (int i = 0; i < n; ++i) {
            v.line[static_cast<size_t>(v.write)] = shifted_[static_cast<size_t>(i)];
            float y = v.line[static_cast<size_t>((v.write - v.delay) & (kLineSize - 1))];
            if (v.delayFade < 1.0f) {
                const float old = v.line[static_cast<size_t>((v.write - v.oldDelay) & (kLineSize - 1))];
                y = old + v.delayFade * (y - old);
                v.delayFade = std::min(1.0f, v.delayFade + humanFadeStep_);
            }
            v.write = (v.write + 1) & (kLineSize - 1);
            if (v.warm > 0) {
                --v.warm;
            } else if (v.slow > 0 && v.gain.target > v.gain.value) {
                --v.slow;
                v.gain.next(slowStep_);
            } else {
                v.gain.next(gainStep);
            }
            y *= v.gain.value;
            if (params_.ownVoices)
                y = v.timing.process(y, humanFadeStep_);
            y *= v.level.next(panStep_);
            peak = std::max(peak, std::abs(y));
            v.left += std::clamp(pan[0] - v.left, -panStep_, panStep_);
            v.right += std::clamp(pan[1] - v.right, -panStep_, panStep_);
            if (numCh > 1) {
                wet_[0][static_cast<size_t>(at + i)] += y * v.left;
                wet_[1][static_cast<size_t>(at + i)] += y * v.right;
            } else {
                wet_[0][static_cast<size_t>(at + i)] += y; // one channel: no panorama, so no voice is lost
            }
        }
        v.meter = std::max(peak, v.meter * std::max(0.0f, 1.0f - meterStep_ * static_cast<float>(n)));
    }

    void publishKeys() noexcept {
        const auto m = midi_.mask();
        for (size_t i = 0; i < m.size(); ++i)
            shownKeys_[i].store(m[i], std::memory_order_relaxed);
    }

    void publish() noexcept {
        const bool live = sounding_ && !bypassed_;
        shownPlayed_.store(live ? played_ : -1, std::memory_order_relaxed);
        for (int k = 0; k < kVoices; ++k) {
            const auto& v = voice_[static_cast<size_t>(k)];
            shownVoice_[static_cast<size_t>(k)].store(live && v.gain.target > 0.0f ? played_ + (v.swapLeft > 0 ? v.nextShift : v.shift) : -1,
                                                      std::memory_order_relaxed);
            const float level = v.meter > 1.0e-6f ? v.meter : 0.0f;
            shownLevel_[static_cast<size_t>(k)].store(level, std::memory_order_relaxed);
        }
    }

    Params params_;
    double sampleRate_ = 48000.0;
    int latency_ = 0;
    NoteTracker tracker_;
    MidiNotes midi_;
    FixedDelay dry_;
    std::array<Voice, kVoices> voice_;
    std::array<int, kVoices> slotNote_{-1, -1, -1, -1};
    std::array<std::array<float, 2>, kVoices> panTarget_{};
    std::array<int, 32> pendingNotes_{};
    Ramp mix_, normGain_, slotFade_, bypassFade_;
    float attackStep_ = 1.0f, releaseStep_ = 1.0f, panStep_ = 1.0f, humanFadeStep_ = 1.0f, meterStep_ = 1.0f, slowStep_ = 1.0f;
    int played_ = 60;
    bool sounding_ = false, armed_ = true, playing_ = false, bypassed_ = false, fresh_ = true;
    Position activeSlot_ = Position::Post;
    std::array<float, kChunk> mono_{}, shifted_{};
    std::array<std::array<float, kChunk>, 2> delayed_{}, wet_{}, unprocessed_{};
    std::atomic<int> shownPlayed_{-1};
    std::array<std::atomic<int>, kVoices> shownVoice_{};
    std::array<std::atomic<float>, kVoices> shownLevel_{};
    std::array<std::atomic<uint64_t>, 2> shownKeys_{};
};

} // namespace buzzrig::multivoice
