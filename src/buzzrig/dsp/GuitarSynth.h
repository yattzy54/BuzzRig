#pragma once

// GuitarSynth - DSP core of Guitar Synth // Overlord (v3 stage 19). Header only, no JUCE, zero latency.
//
//   buzzrig::GuitarSynth synth;      // ~200 KB (tracker + chord analyser): a member, not a stack local
//   synth.prepare(sampleRate);
//   synth.setParams(p);              // once per block, before process()
//   synth.process(left, rightOrNull, n, midiEvents, numEvents, transport);
//
// Voice sources are explicit:
//   Mono + Audio : NoteTracker on the input.        Mono + MIDI : last held note.
//   Poly + Audio : ChordAnalyzer on the input (audio Poly; MIDI never feeds it).
//   Poly + MIDI  : up to 8 held notes (MIDI Poly).
//   Arp          : always the held MIDI notes, upwards in 1/8 notes on the host grid (step = floor(ppq * 2)).
// Held MIDI state is followed in every mode and during bypass, so switching never leaves a stuck note.
// Transport play -> stop releases every voice and forgets held notes.
//
// Audio thread: process() and reset() do not allocate, lock or do I/O. MIDI events must be sorted by offset.

#include "buzzrig/dsp/ChordAnalyzer.h"
#include "buzzrig/dsp/NoteTracker.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace buzzrig {

// Band-limited oscillator: 4 point (cubic B-spline) polyBLEP / polyBLAMP.
struct BandlimitedOsc {
    enum Wave { Sine = 0, Triangle, Saw, Square, SawSub };
    float phase = 0.0f, subPhase = 0.0f;

    static float blep(float x) noexcept { // x = samples from a unit rising step, |x| < 2
        const float a = std::abs(x);
        if (a >= 2.0f)
            return 0.0f;
        const float n = -a;
        float s;
        if (n < -1.0f) {
            const float u = n + 2.0f;
            s = u * u * u * u / 24.0f;
        } else {
            s = 0.5f + n * (2.0f / 3.0f) - n * n * n / 3.0f - n * n * n * n / 8.0f;
        }
        return x < 0.0f ? s : -s;
    }
    static float blamp(float x) noexcept { // integral of blep
        const float n = -std::abs(x);
        if (n <= -2.0f)
            return 0.0f;
        if (n < -1.0f) {
            const float u = n + 2.0f;
            return u * u * u * u * u / 120.0f;
        }
        const float n2 = n * n, n4 = n2 * n2;
        return 1.0f / 120.0f + 0.5f * (n + 1.0f) + (n2 - 1.0f) / 3.0f - (n4 - 1.0f) / 12.0f - (n4 * n + 1.0f) / 40.0f;
    }
    // Signed distance in samples from `at` to phase p.
    static float distance(float p, float at, float dt) noexcept {
        float d = p - at;
        d -= std::floor(d + 0.5f);
        return d / dt;
    }
    static float saw(float p, float dt) noexcept { return 2.0f * p - 1.0f - 2.0f * blep(distance(p, 0.0f, dt)); }
    static float square(float p, float dt) noexcept {
        return (p < 0.5f ? 1.0f : -1.0f) + 2.0f * blep(distance(p, 0.0f, dt)) - 2.0f * blep(distance(p, 0.5f, dt));
    }

    // dt = frequency / sample rate, at most 0.2.
    float tick(int wave, float dt) noexcept {
        const float p = phase;
        float y;
        switch (wave) {
            case Sine: y = std::sin(6.28318530718f * p); break;
            case Triangle:
                y = 1.0f - 4.0f * std::abs(p - 0.5f) + 8.0f * dt * (blamp(distance(p, 0.0f, dt)) - blamp(distance(p, 0.5f, dt)));
                break;
            case Square: y = square(p, dt); break;
            case SawSub: y = 0.65f * saw(p, dt) + 0.45f * square(subPhase, 0.5f * dt); break;
            default: y = saw(p, dt); break;
        }
        phase += dt;
        subPhase += 0.5f * dt;
        phase -= std::floor(phase);
        subPhase -= std::floor(subPhase);
        return y;
    }
};

struct Adsr {
    enum Stage { Idle, Attack, Decay, Release };
    Stage stage = Idle;
    float value = 0.0f;

    void on() noexcept { stage = Attack; } // from the current value: no click on retrigger
    void off() noexcept {
        if (stage != Idle)
            stage = Release;
    }
    // attackStep: linear per sample; decay/release coefficients reach -60 dB in the set time.
    float tick(float attackStep, float decayCoef, float sustain, float releaseCoef) noexcept {
        switch (stage) {
            case Idle: return 0.0f;
            case Attack:
                value += attackStep;
                if (value >= 1.0f) {
                    value = 1.0f;
                    stage = Decay;
                }
                break;
            case Decay: value = sustain + (value - sustain) * decayCoef; break;
            case Release:
                value *= releaseCoef;
                if (value < 0.001f) {
                    value = 0.0f;
                    stage = Idle;
                }
                break;
        }
        return value;
    }
};

// Trapezoidal state variable low-pass (stable under modulation).
struct SvfLowPass {
    float s1 = 0.0f, s2 = 0.0f;
    float tick(float x, float g, float k) noexcept {
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1;
        const float v3 = x - s2;
        const float v1 = a1 * s1 + a2 * v3;
        const float v2 = s2 + a2 * s1 + g * a2 * v3;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
        return v2;
    }
};

class GuitarSynth {
public:
    static constexpr int kVoices = 8;
    enum class Mode { Mono = 0, Poly, Arp };
    enum class Source { Audio = 0, Midi };

    struct Params {
        int wave = BandlimitedOsc::SawSub;
        float cutoffHz = 1400.0f;
        float resonance = 45.0f;  // %
        float envMod = 60.0f;     // %, 100 = envelope opens the filter by 4 octaves
        float attackMs = 5.0f;
        float decayMs = 120.0f;
        float sustain = 70.0f;    // %
        float releaseMs = 200.0f;
        Mode mode = Mode::Mono;
        Source source = Source::Audio;
        float mix = 35.0f;        // %
        bool slope24 = false;
        bool bypass = false;
        float transposeRatio = 1.0f; // BuzzRig only. The detector and held MIDI keys stay at input pitch.
    };

    struct MidiEvent {
        int offset = 0;
        std::uint8_t status = 0, data1 = 0, data2 = 0;
    };

    struct Transport {
        bool available = false; // false (Standalone): the arp free-runs at 120 BPM
        bool playing = false;
        double bpm = 120.0;
        double ppq = 0.0;       // at the first sample of the block
    };

    struct VoiceInfo {
        int midiNote = 0;
        float frequencyHz = 0.0f;
        bool gate = false;
        float envelope = 0.0f;
    };

    void prepare(double sampleRate) noexcept {
        sr_ = std::clamp(sampleRate, 8000.0, 192000.0);
        tracker_.prepare(sr_);
        chords_.prepare(sr_);
        smooth_ = coefTau(0.012);
        glide_ = coefTau(0.004);
        followRelease_ = coefTau(0.06);
        reset();
    }

    void setParams(const Params& p) noexcept { p_ = p; }

    void reset() noexcept {
        for (auto& v : voices_)
            v = {};
        tracker_.reset();
        chords_.reset();
        clearHeld();
        follower_ = 0.0f;
        counter_ = 0;
        age_ = 0;
        ratio_ = p_.transposeRatio;
        mix_ = p_.mix * 0.01f;
        active_ = p_.bypass ? 0.0f : 1.0f;
        cutoff_ = p_.cutoffHz;
        lastMode_ = p_.mode;
        lastSource_ = p_.source;
        lastBypass_ = p_.bypass;
        wasPlaying_ = false;
        arpStep_ = kNoStep;
        freePpq_ = 0.0;
    }

    // left (and right when not null) are processed in place: dry * (1 - mix) + synth * mix.
    void process(float* left, float* right, int numSamples, const MidiEvent* midi, int numMidi,
                 const Transport& transport) noexcept {
        if (p_.mode != lastMode_ || p_.source != lastSource_ || (p_.bypass && !lastBypass_)) {
            releaseVoices();
            tracker_.reset();
            chords_.reset();
            arpStep_ = kNoStep;
        }
        lastMode_ = p_.mode;
        lastSource_ = p_.source;
        lastBypass_ = p_.bypass;

        const bool playing = transport.available && transport.playing;
        if (wasPlaying_ && !playing)
            panic();
        wasPlaying_ = playing;

        const double bpm = transport.available && transport.bpm > 1.0 ? transport.bpm : 120.0;
        const double ppqPerSample = bpm / (60.0 * sr_);

        attackStep_ = static_cast<float>(1.0 / std::max(1.0, p_.attackMs * 0.001 * sr_));
        decayCoef_ = coef60(p_.decayMs);
        releaseCoef_ = coef60(p_.releaseMs);
        sustain_ = std::clamp(p_.sustain * 0.01f, 0.0f, 1.0f);

        int next = 0;
        for (int i = 0; i < numSamples; ++i) {
            while (next < numMidi && midi[next].offset <= i)
                handleMidi(midi[next++]);

            const float in = right != nullptr ? 0.5f * (left[i] + right[i]) : left[i];
            const float mag = std::abs(in) < 64.0f ? std::abs(in) : 0.0f;
            follower_ = mag > follower_ ? mag : mag + (follower_ - mag) * followRelease_;

            if (!p_.bypass) {
                if (p_.source == Source::Audio && p_.mode == Mode::Mono)
                    tracker_.process(&in, 1, [this](const NoteTracker::Event& e) { handleTracker(e); });
                else if (p_.source == Source::Audio && p_.mode == Mode::Poly) {
                    if (chords_.push(in))
                        applyChord(chords_.chord());
                } else if (p_.mode == Mode::Arp) {
                    if (!transport.available)
                        arpTick(freePpq_);
                    else if (transport.playing)
                        arpTick(transport.ppq + i * ppqPerSample);
                    else if (voices_[0].gate) {
                        release(voices_[0]);
                        arpStep_ = kNoStep;
                    }
                }
            }
            if (!transport.available)
                freePpq_ += ppqPerSample;

            const float wet = render();
            mix_ += (std::clamp(p_.mix * 0.01f, 0.0f, 1.0f) - mix_) * (1.0f - smooth_);
            active_ += ((p_.bypass ? 0.0f : 1.0f) - active_) * (1.0f - smooth_);
            if (p_.bypass && active_ < 1.0e-5f)
                active_ = 0.0f;
            const float m = mix_ * active_;
            if (m != 0.0f) {
                left[i] += m * (wet - left[i]);
                if (right != nullptr)
                    right[i] += m * (wet - right[i]);
            }
        }
        while (next < numMidi)
            handleMidi(midi[next++]);
    }

    int soundingVoices() const noexcept {
        int n = 0;
        for (const auto& v : voices_)
            n += v.env.stage != Adsr::Idle;
        return n;
    }
    int gatedVoices() const noexcept {
        int n = 0;
        for (const auto& v : voices_)
            n += v.gate;
        return n;
    }
    VoiceInfo voice(int i) const noexcept {
        const auto& v = voices_[static_cast<size_t>(i)];
        return {v.note, v.targetHz, v.gate, v.env.value};
    }

private:
    static constexpr std::int64_t kNoStep = INT64_MIN;

    struct Voice {
        int note = 0;
        float hz = 0.0f, targetHz = 0.0f, velocity = 0.0f, level = 0.0f, refLevel = 0.0f;
        bool gate = false, followInput = false;
        std::uint64_t age = 0;
        BandlimitedOsc osc;
        Adsr env;
        SvfLowPass lp[2];
        float g = 0.1f;
    };

    float coefTau(double seconds) const noexcept { return static_cast<float>(std::exp(-1.0 / (seconds * sr_))); }
    float coef60(float ms) const noexcept {
        return static_cast<float>(std::exp(-6.9077553 / std::max(1.0, ms * 0.001 * sr_)));
    }

    void startVoice(Voice& v, int note, float hz, float velocity, bool followInput, float refLevel) noexcept {
        if (v.env.stage == Adsr::Idle) {
            v.osc = {};
            v.lp[0] = {};
            v.lp[1] = {};
            v.hz = hz;
            v.level = velocity;
        }
        v.note = note;
        v.targetHz = hz;
        v.velocity = velocity;
        v.gate = true;
        v.followInput = followInput;
        v.refLevel = refLevel;
        v.age = ++age_;
        v.env.on();
    }
    static void release(Voice& v) noexcept {
        v.gate = false;
        v.env.off();
    }
    void releaseVoices() noexcept {
        for (auto& v : voices_)
            release(v);
    }

    static float velocityFromLevel(float level) noexcept {
        return std::clamp(std::sqrt(level / 0.3f), 0.3f, 1.0f);
    }
    static float noteHz(int note) noexcept { return 440.0f * std::pow(2.0f, (static_cast<float>(note) - 69.0f) / 12.0f); }

    void handleTracker(const NoteTracker::Event& e) noexcept {
        Voice& v = voices_[0];
        switch (e.type) {
            case NoteTracker::EventType::NoteOn:
                if (e.legato && v.env.stage != Adsr::Idle) { // slur: new pitch, envelope continues
                    v.note = e.midiNote;
                    v.targetHz = e.frequencyHz;
                    v.gate = true;
                    if (v.env.stage == Adsr::Release)
                        v.env.stage = Adsr::Decay;
                } else {
                    startVoice(v, e.midiNote, e.frequencyHz, velocityFromLevel(e.level), true, e.level);
                }
                break;
            case NoteTracker::EventType::NoteOff: release(v); break;
            case NoteTracker::EventType::Pitch: v.targetHz = e.frequencyHz; break;
        }
    }

    void applyChord(const ChordAnalyzer::Chord& c) noexcept {
        for (auto& v : voices_) {
            if (!v.gate)
                continue;
            bool kept = false;
            for (int k = 0; k < c.count; ++k)
                kept = kept || c.notes[static_cast<size_t>(k)].midiNote == v.note;
            if (!kept)
                release(v);
        }
        for (int k = 0; k < c.count; ++k) {
            const auto& n = c.notes[static_cast<size_t>(k)];
            Voice* same = nullptr;
            for (auto& v : voices_)
                if (v.gate && v.note == n.midiNote)
                    same = &v;
            if (same != nullptr)
                same->targetHz = n.frequencyHz;
            else
                startVoice(freeVoice(), n.midiNote, n.frequencyHz, velocityFromLevel(c.level), true, c.level);
        }
    }

    Voice& freeVoice() noexcept {
        Voice* best = &voices_[0];
        auto rank = [](const Voice& v) { return v.env.stage == Adsr::Idle ? 0 : (v.gate ? 2 : 1); };
        for (auto& v : voices_)
            if (rank(v) < rank(*best) || (rank(v) == rank(*best) && v.age < best->age))
                best = &v;
        return *best;
    }

    // ---- MIDI ----
    bool isHeld(int note) const noexcept { return (down_[static_cast<size_t>(note)] | pedalled_[static_cast<size_t>(note)]) != 0; }
    void clearHeld() noexcept {
        down_.fill(0);
        pedalled_.fill(0);
        order_.fill(0);
        velocity_.fill(0.0f);
        sustainMask_ = 0;
    }
    void panic() noexcept {
        clearHeld();
        releaseVoices();
        tracker_.reset();
        chords_.reset();
        arpStep_ = kNoStep;
    }

    bool midiDrivesVoices() const noexcept { return !p_.bypass && p_.source == Source::Midi && p_.mode != Mode::Arp; }

    void handleMidi(const MidiEvent& e) noexcept {
        const int type = e.status & 0xf0;
        const std::uint16_t bit = static_cast<std::uint16_t>(1u << (e.status & 0x0f));
        const int d1 = e.data1 & 0x7f, d2 = e.data2 & 0x7f;
        const size_t n = static_cast<size_t>(d1);
        if (type == 0x90 && d2 > 0) {
            down_[n] |= bit;
            pedalled_[n] &= static_cast<std::uint16_t>(~bit);
            order_[n] = ++age_;
            velocity_[n] = std::sqrt(static_cast<float>(d2) / 127.0f);
            if (midiDrivesVoices()) {
                if (p_.mode == Mode::Mono) {
                    startVoice(voices_[0], d1, noteHz(d1), velocity_[n], false, 0.0f);
                } else {
                    Voice* same = nullptr;
                    for (auto& v : voices_)
                        if (v.note == d1 && v.env.stage != Adsr::Idle)
                            same = &v;
                    startVoice(same != nullptr ? *same : freeVoice(), d1, noteHz(d1), velocity_[n], false, 0.0f);
                }
            }
        } else if (type == 0x80 || type == 0x90) {
            if ((down_[n] & bit) == 0)
                return;
            down_[n] &= static_cast<std::uint16_t>(~bit);
            if (sustainMask_ & bit)
                pedalled_[n] |= bit;
            followHeld();
        } else if (type == 0xb0) {
            if (d1 == 64) {
                if (d2 >= 64) {
                    sustainMask_ |= bit;
                } else {
                    sustainMask_ &= static_cast<std::uint16_t>(~bit);
                    liftPedal(bit);
                }
            } else if (d1 == 120 || d1 == 123) { // all sound off / all notes off
                for (size_t k = 0; k < 128; ++k) {
                    down_[k] &= static_cast<std::uint16_t>(~bit);
                    pedalled_[k] &= static_cast<std::uint16_t>(~bit);
                }
                if (d1 == 120)
                    for (auto& v : voices_)
                        if (!v.followInput)
                            v.env = {}, v.gate = false;
                followHeld();
            } else if (d1 == 121) { // reset controllers
                sustainMask_ &= static_cast<std::uint16_t>(~bit);
                liftPedal(bit);
            }
        }
    }

    void liftPedal(std::uint16_t bit) noexcept {
        for (auto& m : pedalled_)
            m &= static_cast<std::uint16_t>(~bit);
        followHeld();
    }

    // After a key left the held set: release or fall back.
    void followHeld() noexcept {
        if (!midiDrivesVoices())
            return;
        if (p_.mode == Mode::Poly) {
            for (auto& v : voices_)
                if (v.gate && !isHeld(v.note))
                    release(v);
            return;
        }
        Voice& v = voices_[0];
        if (!v.gate || isHeld(v.note))
            return;
        int last = -1;
        for (int k = 0; k < 128; ++k)
            if (isHeld(k) && (last < 0 || order_[static_cast<size_t>(k)] > order_[static_cast<size_t>(last)]))
                last = k;
        if (last < 0) {
            release(v);
        } else { // legato back to the previous key
            v.note = last;
            v.targetHz = noteHz(last);
        }
    }

    // ---- arpeggiator ----
    void arpTick(double ppq) noexcept {
        const double position = ppq * 2.0 + 1.0e-7;
        const auto step = static_cast<std::int64_t>(std::floor(position));
        Voice& v = voices_[0];
        int count = 0;
        for (int k = 0; k < 128; ++k)
            count += isHeld(k);
        if (count == 0) {
            if (v.gate)
                release(v);
            arpStep_ = kNoStep;
            return;
        }
        if (step != arpStep_) {
            const bool first = arpStep_ == kNoStep;
            arpStep_ = step;
            // Keys pressed well inside a step wait for the next grid line.
            if (first && position - static_cast<double>(step) > 0.05)
                return;
            auto index = static_cast<int>(((step % count) + count) % count);
            for (int k = 0; k < 128; ++k)
                if (isHeld(k) && index-- == 0) {
                    startVoice(v, k, noteHz(k), velocity_[static_cast<size_t>(k)], false, 0.0f);
                    v.hz = v.targetHz;
                    break;
                }
        } else if (v.gate && position - static_cast<double>(step) >= 0.75) {
            release(v);
        }
    }

    // ---- synthesis ----
    float render() noexcept {
        ratio_ = p_.transposeRatio + (ratio_ - p_.transposeRatio) * glide_;
        const bool updateFilter = (counter_++ & 15u) == 0;
        if (updateFilter)
            cutoff_ *= std::pow(std::max(20.0f, p_.cutoffHz) / cutoff_, 1.0f - std::pow(smooth_, 16.0f));
        const float res = std::clamp(p_.resonance * 0.01f, 0.0f, 1.0f);
        // 12 dB: one section, Q 0.71..12. 24 dB: Butterworth pair, resonance raises the second section.
        const float q = (p_.slope24 ? 1.3066f : 0.7071f) * std::pow(p_.slope24 ? 9.0f : 17.0f, res);
        const float k = 1.0f / q;
        const float comp = 1.0f / (1.0f + 1.5f * res); // keep the resonance peak in range
        float sum = 0.0f;
        for (auto& v : voices_) {
            if (v.env.stage == Adsr::Idle)
                continue;
            const float env = v.env.tick(attackStep_, decayCoef_, sustain_, releaseCoef_);
            v.hz = v.targetHz + (v.hz - v.targetHz) * glide_;
            const float dt = std::min(0.2f, (v.hz * ratio_) / static_cast<float>(sr_));
            if (updateFilter) {
                const float hz = std::clamp(cutoff_ * std::pow(2.0f, 4.0f * std::clamp(p_.envMod * 0.01f, 0.0f, 1.0f) * env),
                                            20.0f, static_cast<float>(0.45 * sr_));
                v.g = std::tan(3.14159265f * hz / static_cast<float>(sr_));
            }
            // Audio voices decay with the string: input level relative to the level at the note start.
            float target = v.velocity;
            if (v.followInput && v.gate && v.refLevel > 0.0f)
                target *= std::clamp(follower_ / v.refLevel, 0.0f, 1.0f);
            else if (v.followInput)
                target = v.level; // released: hold the last level, the ADSR fades it
            v.level += (target - v.level) * (1.0f - smooth_);
            float y = v.osc.tick(p_.wave, dt);
            y = v.lp[0].tick(y, v.g, p_.slope24 ? 1.8478f : k);
            if (p_.slope24)
                y = v.lp[1].tick(y, v.g, k);
            sum += y * env * v.level;
        }
        return sum * comp * (p_.mode == Mode::Poly ? 0.3f : 0.5f);
    }

    double sr_ = 48000.0, freePpq_ = 0.0;
    Params p_;
    NoteTracker tracker_;
    ChordAnalyzer chords_;
    std::array<Voice, kVoices> voices_{};
    std::array<std::uint16_t, 128> down_{}, pedalled_{}; // one bit per MIDI channel
    std::array<std::uint64_t, 128> order_{};
    std::array<float, 128> velocity_{};
    std::uint16_t sustainMask_ = 0;
    std::uint64_t age_ = 0;
    std::uint32_t counter_ = 0;
    std::int64_t arpStep_ = kNoStep;
    float follower_ = 0.0f, followRelease_ = 0.999f, smooth_ = 0.998f, glide_ = 0.995f;
    float ratio_ = 1.0f;
    float mix_ = 0.35f, active_ = 1.0f, cutoff_ = 1400.0f;
    float attackStep_ = 0.004f, decayCoef_ = 0.999f, releaseCoef_ = 0.999f, sustain_ = 0.7f;
    Mode lastMode_ = Mode::Mono;
    Source lastSource_ = Source::Audio;
    bool lastBypass_ = false, wasPlaying_ = false;
};

} // namespace buzzrig
