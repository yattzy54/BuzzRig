#pragma once

// NoteTracker - monophonic guitar note analysis (v3 stage 18). Shared core for the
// Guitar Synth (19) and Multivoicer (20). Header only, no JUCE, no BuzzRigProcessor.
//
// Use
//   buzzrig::NoteTracker tracker;            // ~80 KB: make it a member, not a stack local
//   tracker.prepare(sampleRate);             // message thread / prepareToPlay
//   tracker.reset();                         // transport jump, bypass re-enable
//   tracker.process(mono, numSamples, [&](const buzzrig::NoteTracker::Event& e) { ... });
//
// Feed the clean DI (before any non-linearity), mono. The input is only read. The tracker adds
// no audio latency; it is causal, so a NoteOn arrives some time after the pick (onsetAge).
//
// Events (delivered synchronously from process(), sampleOffset in [0, numSamples), non-decreasing):
//   NoteOn  - voice starts. midiNote, frequencyHz, cents, confidence, level (linear input peak,
//             use for velocity), onsetAge = samples from the detected attack to this event
//             (0 when legato). legato = pitch changed without a new pick.
//   NoteOff - voice with midiNote ends. On a note change NoteOff precedes NoteOn at the same offset.
//   Pitch   - about every 4 ms while a note sounds and the estimate is reliable: continuous
//             frequencyHz / cents (relative to midiNote, may reach +-70 on bends and vibrato).
//             midiNote does not change. While no Pitch arrives, hold the last frequency.
// Guarantees: at most one voice; every NoteOn gets exactly one NoteOff before the next NoteOn,
// given continued process() calls (silence releases). reset() drops the voice WITHOUT NoteOff,
// so the consumer must release its own voices there. Results do not depend on host block size.
//
// Low confidence releases the voice (after releaseHoldMs); it never guesses. A jump by an octave,
// twelfth or double octave without a new pick must persist for about harmonicConfirmMs.
//
// Limits: monophonic only. A root+fifth power chord reports the root; other chords give no note
// or an arbitrary one (possibly below the lowest chord note). Fundamental range
// minHz..maxHz; the first NoteOn after a pick is not earlier than minAttackMs and attackPeriods periods.
//
// Re-picks of a sounding note. A pick stands out from the last 24 ms in level (attackRatio) or in pick
// noise (pickRatio). A soft one has only a small burst above 2 kHz (softPickRatio): it counts if the
// waveform also stops repeating with the old period right after it (softPickDip, softPickMs), so finger
// noise over a ringing string does not re-trigger; a bend is followed and is not such a break. A re-pick
// near the sounding pitch is the same note (sameNote).
//
// Audio thread: process() and reset() do not allocate, lock or do I/O. The callback must obey
// the same rules. Not thread safe: one thread at a time.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace buzzrig {

class NoteTracker {
public:
    struct Config {
        float minHz = 40.0f;              // E1 with a margin; clamped to >= 40
        float maxHz = 1400.0f;
        float a4Hz = 440.0f;
        float openThreshold = 0.005f;     // input peak, -46 dBFS
        float closeThreshold = 0.0025f;   // -52 dBFS
        float onConfidence = 0.87f;       // needed to start or change a note
        float holdConfidence = 0.70f;     // needed to keep a note
        float minAttackMs = 28.0f;        // time after a pick before a note may start
        float attackPeriods = 2.0f;       // ... and at least this many periods of the note
        float releaseHoldMs = 40.0f;      // unreliable estimate tolerated this long
        float harmonicConfirmMs = 56.0f;  // octave/twelfth jump without a pick
        float dyadFloor = 0.01f;          // power-chord rule (partials 1+5+7 below this share); 0 = off
        int dyadPeriods = 3;              // longest analysis of that rule
        float attackRatio = 1.4f;         // pick: peak rise over the previous 24 ms
        float pickRatio = 2.5f;           // pick: same for the first difference (pick transient); 0 = off
        float softPickRatio = 1.3f;       // soft re-pick: same for the band above 2 kHz; 0 = off
        float softPickDip = 0.96f;        // ... and the old period must stop fitting: NSDF dips below this
        float softPickDrop = 0.04f;       // ... by at least this much from its fit before the burst
        float softPickMs = 20.0f;         // ... and within this time after the burst
        float sameNote = 0.5f;            // re-pick within this many semitones of the sounding pitch is the same note
        float sameConfidence = 0.77f;     // ... and needs only this confidence
        float restartRatio = 4.0f;        // the pick was only a touch of the string if a stroke this much louder
        float restartAfterMs = 16.0f;     // ... follows, not sooner than this: the attack counts from the stroke
    };

    enum class EventType { NoteOn, NoteOff, Pitch };

    struct Event {
        EventType type = EventType::NoteOff;
        int sampleOffset = 0;
        int midiNote = 0;
        float frequencyHz = 0.0f;
        float cents = 0.0f;
        float confidence = 0.0f;
        float level = 0.0f;
        int onsetAge = 0;
        bool legato = false;
    };

    struct State {
        bool active = false;
        int midiNote = 0;
        float frequencyHz = 0.0f;
        float confidence = 0.0f;
        float level = 0.0f;
    };

    void prepare(double sampleRate) noexcept { prepare(sampleRate, Config{}); }

    void prepare(double sampleRate, const Config& config) noexcept {
        cfg_ = config;
        sr_ = std::clamp(sampleRate, 8000.0, 192000.0);
        cfg_.minHz = std::max(40.0f, cfg_.minHz);
        factor_ = std::max(1, static_cast<int>(std::lround(sr_ / 12000.0)));
        decSr_ = sr_ / factor_;
        maxLag_ = std::min(kMaxLag, static_cast<int>(std::ceil(decSr_ / cfg_.minHz)) + 1);
        minLag_ = std::max(2, static_cast<int>(decSr_ / cfg_.maxHz));
        minWindow_ = static_cast<int>(decSr_ * 0.008);
        hop_ = std::max(16, static_cast<int>(std::lround(sr_ * 0.004)));
        edgeLag_ = std::clamp(static_cast<int>(std::lround(sr_ / 48000.0)), 1, 4);
        hpR_ = static_cast<float>(std::exp(-2.0 * kPi * 25.0 / sr_));
        const double lpHz = std::min(2000.0, sr_ * 0.2);
        lp_[0].setLowPass(sr_, lpHz, 0.541196);
        lp_[1].setLowPass(sr_, lpHz, 1.306563);
        noise_.setHighPass(sr_, std::min(2000.0, sr_ * 0.2), 0.7071);
        reset();
    }

    void reset() noexcept {
        full_.fill(0.0f);
        dec_.fill(0.0f);
        peaks_.fill(0.0f);
        edges_.fill(0.0f);
        noises_.fill(0.0f);
        past_.fill(0.0f);
        hopEdge_ = refEdge_ = 0.0f;
        hopNoise_ = refNoise_ = 0.0f;
        noise_.clear();
        soft_ = false;
        fitBefore_ = 1.0f;
        softTime_ = 0;
        steadyMidi_ = 0.0f;
        lp_[0].clear();
        lp_[1].clear();
        hpX_ = hpY_ = 0.0f;
        fullPos_ = decPos_ = decCount_ = hopCount_ = 0;
        hopPeak_ = refPeak_ = 0.0f;
        hopAttackAt_ = -1;
        time_ = 0;
        attackTime_ = -(1LL << 40);
        lastGood_ = 0;
        pending_ = false;
        state_ = {};
        releasedNote_ = -1;
        voiceDyad_ = false;
        clearCandidate();
    }

    State getState() const noexcept { return state_; }

    template <typename Callback>
    void process(const float* mono, int numSamples, Callback&& onEvent) noexcept {
        if (mono == nullptr)
            return;
        for (int i = 0; i < numSamples; ++i) {
            float x = mono[i];
            if (!(std::abs(x) < 64.0f)) // NaN / Inf / garbage must not poison the filters
                x = 0.0f;
            const float y = x - hpX_ + hpR_ * hpY_;
            hpX_ = x;
            hpY_ = y;
            const float mag = std::abs(y);
            hopPeak_ = std::max(hopPeak_, mag);
            const float edge = std::abs(y - past_[static_cast<size_t>(time_ & 3)]); // over 1/48000 s at any rate
            past_[static_cast<size_t>((time_ + edgeLag_) & 3)] = y;
            hopEdge_ = std::max(hopEdge_, edge);
            const float noise = std::abs(noise_.tick(y));
            hopNoise_ = std::max(hopNoise_, noise);
            if (hopAttackAt_ < 0
                && (mag > std::max(cfg_.attackRatio * refPeak_, cfg_.openThreshold) || isPickEdge(edge) || isSoftPick(noise)))
                hopAttackAt_ = time_;

            const float f = lp_[1].tick(lp_[0].tick(y));
            full_[static_cast<size_t>(fullPos_)] = f;
            fullPos_ = (fullPos_ + 1) & (kFullSize - 1);
            if (++decCount_ >= factor_) {
                decCount_ = 0;
                dec_[static_cast<size_t>(decPos_)] = f;
                decPos_ = (decPos_ + 1) & (kDecSize - 1);
            }
            ++time_;
            if (++hopCount_ >= hop_) {
                hopCount_ = 0;
                analyseHop(i, onEvent);
            }
        }
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr int kFullSize = 16384;
    static constexpr int kDecSize = 2048; // lags up to 40 Hz plus six-period harmonic analysis
    static constexpr int kMaxLag = 510;
    static constexpr int kPeakHops = 6; // 24 ms: one period at 41 Hz

    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void setLowPass(double sr, double hz, double q) noexcept {
            const double w = 2.0 * kPi * hz / sr, c = std::cos(w), al = std::sin(w) / (2.0 * q);
            const double a0 = 1.0 + al;
            b0 = static_cast<float>((1.0 - c) * 0.5 / a0);
            b1 = 2.0f * b0;
            b2 = b0;
            a1 = static_cast<float>(-2.0 * c / a0);
            a2 = static_cast<float>((1.0 - al) / a0);
        }
        void setHighPass(double sr, double hz, double q) noexcept {
            const double w = 2.0 * kPi * hz / sr, c = std::cos(w), al = std::sin(w) / (2.0 * q);
            const double a0 = 1.0 + al;
            b0 = static_cast<float>((1.0 + c) * 0.5 / a0);
            b1 = -2.0f * b0;
            b2 = b0;
            a1 = static_cast<float>(-2.0 * c / a0);
            a2 = static_cast<float>((1.0 - al) / a0);
        }
        void clear() noexcept { z1 = z2 = 0; }
        float tick(float x) noexcept {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct Estimate {
        float hz = 0.0f;
        float midi = 0.0f;
        float confidence = 0.0f;
        bool dyad = false; // corrected from the virtual pitch of a root+fifth
    };

    // Normalised square difference over the newest samples; window grows with the lag, so a
    // period T needs only 2T of signal.
    template <size_t N>
    static float nsdf(const std::array<float, N>& ring, int writePos, int lag, int window,
                      int stride = 1) noexcept {
        float acf = 0.0f, energy = 1.0e-12f;
        int a = writePos - window;
        for (int j = 0; j < window; j += stride) {
            const float u = ring[static_cast<size_t>(a + j) & (N - 1)];
            const float v = ring[static_cast<size_t>(a + j - lag) & (N - 1)];
            acf += u * v;
            energy += u * u + v * v;
        }
        return 2.0f * acf / energy;
    }

    static void parabola(float y0, float y1, float y2, float& offset, float& value) noexcept {
        const float den = y0 - 2.0f * y1 + y2;
        offset = den < -1.0e-9f ? std::clamp(0.5f * (y0 - y2) / den, -0.5f, 0.5f) : 0.0f;
        value = y1 - 0.25f * (y0 - y2) * offset;
    }

    // Power of harmonic k of the period `lag` (Goertzel, Hann window). A whole number of periods
    // (2 to 6, as much as follows the pick) keeps the other harmonics out of the bin.
    float harmonicPower(float lag, int k) const noexcept {
        const double sincePick = static_cast<double>(time_ - attackTime_) / factor_;
        const int periods = static_cast<int>(std::clamp(sincePick / lag, 2.0, static_cast<double>(cfg_.dyadPeriods)));
        const int n = std::min(kDecSize - 1, static_cast<int>(std::lround(static_cast<float>(periods) * lag)));
        const double w = 2.0 * kPi * k / lag;
        if (w >= 0.8 * kPi)
            return 0.0f;
        const float coeff = static_cast<float>(2.0 * std::cos(w));
        const float rot = static_cast<float>(2.0 * std::cos(2.0 * kPi / n));
        float c0 = 1.0f, c1 = 0.5f * rot, s1 = 0.0f, s2 = 0.0f; // c: cos(2 pi i / n) recursion
        for (int i = 0; i < n; ++i) {
            const float x = dec_[static_cast<size_t>(decPos_ - n + i) & (kDecSize - 1)];
            const float s0 = x * (0.5f - 0.5f * c0) + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
            const float c2 = rot * c0 - c1;
            c1 = c0;
            c0 = c2;
        }
        return std::max(0.0f, s1 * s1 + s2 * s2 - coeff * s1 * s2);
    }

    // A root plus fifth repeats with the period an octave below the root. A single string there
    // would have partials 1, 5 or 7; a fifth dyad has only 2, 3, 4, 6, 8, 9.
    bool isPowerChord(float lag) const noexcept {
        std::array<float, 10> p{};
        float total = 1.0e-20f;
        for (int k = 1; k <= 9; ++k)
            total += p[static_cast<size_t>(k)] = harmonicPower(lag, k);
        return p[1] + p[5] + p[7] < cfg_.dyadFloor * total && p[2] > 0.05f * total && p[3] > 0.02f * total;
    }

    Estimate analyse() noexcept {
        for (int lag = 0; lag <= maxLag_ + 1; ++lag)
            curve_[static_cast<size_t>(lag)] = nsdf(dec_, decPos_, lag, std::max(lag, minWindow_));

        // McLeod key maxima: the highest point of every positive lobe after the first zero.
        constexpr int kMaxPeaks = 24;
        std::array<float, kMaxPeaks> lags{}, values{};
        int count = 0, lag = 1;
        while (lag <= maxLag_ && curve_[static_cast<size_t>(lag)] > 0.0f)
            ++lag;
        int best = -1;
        for (; lag <= maxLag_ && count < kMaxPeaks; ++lag) {
            const float v = curve_[static_cast<size_t>(lag)];
            if (v > 0.0f) {
                if (best < 0 || v > curve_[static_cast<size_t>(best)])
                    best = lag;
            }
            if (best >= 0 && (v <= 0.0f || lag == maxLag_)) {
                const float y0 = curve_[static_cast<size_t>(best - 1)];
                const float y1 = curve_[static_cast<size_t>(best)];
                const float y2 = curve_[static_cast<size_t>(best + 1)];
                if (best >= minLag_ && y1 >= y0 && y1 >= y2) {
                    float off = 0, val = 0;
                    parabola(y0, y1, y2, off, val);
                    lags[static_cast<size_t>(count)] = static_cast<float>(best) + off;
                    values[static_cast<size_t>(count)] = std::min(1.0f, val);
                    ++count;
                }
                best = -1;
            }
        }
        if (count == 0)
            return {};

        float coarseMax = 0.0f;
        for (int k = 0; k < count; ++k)
            coarseMax = std::max(coarseMax, values[static_cast<size_t>(k)]);

        // Refine the plausible peaks at the full rate (coarse sampling blurs high notes).
        float refinedMax = 0.0f;
        int refined = 0;
        for (int k = 0; k < count; ++k) {
            const size_t s = static_cast<size_t>(k);
            if (values[s] < coarseMax - 0.2f || refined >= 8) {
                values[s] = -1.0f;
                continue;
            }
            ++refined;
            if (factor_ > 1) {
                // +-4 steps around the coarse lag. The signal is low-passed at 2 kHz, so above
                // 48 kHz both the lag step and the window can skip samples (bounded cost).
                const int step = std::max(1, factor_ / 4), stride = std::max(1, factor_ / 2);
                const int centre = static_cast<int>(std::lround(lags[s] * factor_));
                std::array<float, 11> r{};
                int top = 1;
                for (int d = -5; d <= 5; ++d) {
                    const size_t idx = static_cast<size_t>(d + 5);
                    const int l = centre + d * step;
                    r[idx] = nsdf(full_, fullPos_, l, std::max(l, minWindow_ * factor_), stride);
                    if (d >= -4 && d <= 4 && r[idx] > r[static_cast<size_t>(top)])
                        top = static_cast<int>(idx);
                }
                float off = 0, val = 0;
                parabola(r[static_cast<size_t>(top - 1)], r[static_cast<size_t>(top)],
                         r[static_cast<size_t>(top + 1)], off, val);
                lags[s] = (static_cast<float>(centre) + (static_cast<float>(top - 5) + off) * static_cast<float>(step))
                          / static_cast<float>(factor_);
                values[s] = std::min(1.0f, val);
            }
            refinedMax = std::max(refinedMax, values[s]);
        }

        // The shortest period that explains the signal about as well as the best one.
        const float limit = (1.0f - refinedMax) * 1.5f + 0.025f;
        for (int k = 0; k < count; ++k) {
            const size_t s = static_cast<size_t>(k);
            if (values[s] >= 0.0f && 1.0f - values[s] <= limit) {
                Estimate e;
                e.hz = static_cast<float>(decSr_) / lags[s];
                if (e.hz < 160.0f && isPowerChord(lags[s])) {
                    e.hz *= 2.0f; // report the chord root, not the virtual pitch below it
                    e.dyad = true;
                }
                if (e.hz < cfg_.minHz || e.hz > cfg_.maxHz)
                    return {};
                e.midi = 69.0f + 12.0f * std::log2(e.hz / cfg_.a4Hz);
                e.confidence = std::clamp(values[s], 0.0f, 1.0f);
                return e;
            }
        }
        return {};
    }

    static bool isHarmonicJump(float semitones) noexcept {
        const float d = std::abs(semitones);
        return std::abs(d - 12.0f) < 0.8f || std::abs(d - 19.0f) < 0.8f
            || std::abs(d - 24.0f) < 0.8f || std::abs(d - 28.0f) < 0.8f;
    }

    void clearCandidate() noexcept {
        candCount_ = 0;
        candMidi_ = 0.0f;
    }

    float soundingMidi() const noexcept { return 69.0f + 12.0f * std::log2(std::max(1.0f, state_.frequencyHz) / cfg_.a4Hz); }

    void accumulate(float midi) noexcept {
        candCount_ = (candCount_ > 0 && std::abs(midi - candMidi_) < 0.6f) ? candCount_ + 1 : 1;
        candMidi_ = midi;
    }

    int hops(float ms) const noexcept {
        return std::max(1, static_cast<int>(std::ceil(ms * 0.001 * sr_ / hop_)));
    }
    int64_t samples(float ms) const noexcept { return static_cast<int64_t>(ms * 0.001 * sr_); }

    template <typename Callback>
    void release(int offset, Callback& onEvent) noexcept {
        if (!state_.active)
            return;
        Event e;
        e.type = EventType::NoteOff;
        e.sampleOffset = offset;
        e.midiNote = state_.midiNote;
        e.frequencyHz = state_.frequencyHz;
        e.level = state_.level;
        state_.active = false;
        releasedNote_ = state_.midiNote;
        onEvent(static_cast<const Event&>(e));
    }

    template <typename Callback>
    void emit(EventType type, int offset, const Estimate& est, bool legato, Callback& onEvent) noexcept {
        Event e;
        e.type = type;
        e.sampleOffset = offset;
        e.midiNote = state_.midiNote;
        e.frequencyHz = est.hz;
        e.cents = (est.midi - static_cast<float>(state_.midiNote)) * 100.0f;
        e.confidence = est.confidence;
        e.level = state_.level;
        e.legato = legato;
        e.onsetAge = (type == EventType::NoteOn && !legato)
                         ? static_cast<int>(std::min<int64_t>(time_ - attackTime_, 1 << 30)) : 0;
        state_.frequencyHz = est.hz;
        state_.confidence = est.confidence;
        onEvent(static_cast<const Event&>(e));
    }

    template <typename Callback>
    void start(int offset, const Estimate& est, bool legato, Callback& onEvent) noexcept {
        // A pick bends the string sharp: with a guitar tuned off A440 the same note may round to its
        // neighbour. A re-pick near the pitch that sounded is numbered by that settled pitch.
        const bool same = !legato && state_.active && std::abs(est.midi - soundingMidi()) < cfg_.sameNote;
        if (!same)
            steadyMidi_ = est.midi;
        const bool keep = same && std::abs(steadyMidi_ - static_cast<float>(state_.midiNote)) < 0.55f;
        const int number = keep ? state_.midiNote : static_cast<int>(std::lround(steadyMidi_));
        release(offset, onEvent);
        state_.active = true;
        state_.midiNote = number;
        voiceDyad_ = est.dyad;
        pending_ = soft_ = false;
        lastGood_ = time_;
        clearCandidate();
        emit(EventType::NoteOn, offset, est, legato, onEvent);
    }

    bool isPickEdge(float edge) const noexcept {
        return cfg_.pickRatio > 0.0f && edge > std::max(cfg_.pickRatio * refEdge_, 0.5f * cfg_.openThreshold);
    }

    bool isSoftPick(float noise) const noexcept {
        return cfg_.softPickRatio > 0.0f && noise > std::max(cfg_.softPickRatio * refNoise_, 0.05f * cfg_.openThreshold);
    }

    // How well the signal still repeats with the period of the voice. A bend is followed, not a break.
    float periodFit(const Estimate& est) const noexcept {
        if (std::abs(est.midi - soundingMidi()) < 0.6f)
            return est.confidence;
        const int lag = std::min(kFullSize / 2 - 1, static_cast<int>(std::lround(sr_ / static_cast<double>(state_.frequencyHz))));
        return nsdf(full_, fullPos_, lag, std::max(lag, minWindow_ * factor_), std::max(1, factor_ / 2));
    }

    template <typename Callback>
    void analyseHop(int offset, Callback& onEvent) noexcept {
        // Level and attack on the unfiltered-band peaks.
        const float peak = hopPeak_;
        const bool picked = peak > cfg_.attackRatio * refPeak_
            || (isPickEdge(hopEdge_) && peak > 0.3f * refPeak_);
        // A soft pick only re-triggers a sounding voice, and only if the waveform breaks (see below).
        // A later burst replaces the one that waits: the break belongs to the nearest burst.
        const bool softPicked = !picked && state_.active && !pending_ && isSoftPick(hopNoise_) && peak > 0.3f * refPeak_;
        const bool free = time_ - attackTime_ > samples(50.0f);
        const bool restarted = pending_ && !free && time_ - attackTime_ > samples(cfg_.restartAfterMs) && peak > cfg_.restartRatio * refPeak_;
        if (peak > cfg_.openThreshold && (restarted || (picked && free))) {
            attackTime_ = hopAttackAt_ >= 0 ? hopAttackAt_ : time_;
            pending_ = true;
            soft_ = false;
            clearCandidate();
        } else if (softPicked && free && peak > cfg_.openThreshold) {
            if (!soft_)
                fitBefore_ = state_.confidence;
            softTime_ = hopAttackAt_ >= 0 ? hopAttackAt_ : time_;
            soft_ = true;
        }
        for (int k = kPeakHops - 1; k > 0; --k)
            peaks_[static_cast<size_t>(k)] = peaks_[static_cast<size_t>(k - 1)];
        peaks_[0] = peak;
        refPeak_ = *std::max_element(peaks_.begin(), peaks_.end());
        hopPeak_ = 0.0f;
        hopAttackAt_ = -1;
        state_.level = refPeak_;
        for (int k = kPeakHops - 1; k > 0; --k)
            edges_[static_cast<size_t>(k)] = edges_[static_cast<size_t>(k - 1)];
        edges_[0] = hopEdge_;
        refEdge_ = *std::max_element(edges_.begin(), edges_.end());
        hopEdge_ = 0.0f;
        for (int k = kPeakHops - 1; k > 0; --k)
            noises_[static_cast<size_t>(k)] = noises_[static_cast<size_t>(k - 1)];
        noises_[0] = hopNoise_;
        refNoise_ = *std::max_element(noises_.begin(), noises_.end());
        hopNoise_ = 0.0f;

        if (refPeak_ < (state_.active ? cfg_.closeThreshold : cfg_.openThreshold)) {
            release(offset, onEvent);
            pending_ = soft_ = false;
            state_.confidence = 0.0f;
            clearCandidate();
            return;
        }

        Estimate est = analyse();
        if (soft_) {
            if (!state_.active || time_ - softTime_ > samples(cfg_.softPickMs)) {
                soft_ = false;
            } else if (periodFit(est) < std::min(cfg_.softPickDip, fitBefore_ - cfg_.softPickDrop)) {
                soft_ = false;
                pending_ = true;
                attackTime_ = softTime_;
                clearCandidate();
            }
        }
        const int64_t age = time_ - attackTime_;
        const bool settled = est.hz > 0.0f && age >= samples(cfg_.minAttackMs)
            && age >= static_cast<int64_t>(cfg_.attackPeriods * sr_ / est.hz);

        if (!state_.active || pending_) {
            const bool same = state_.active && std::abs(est.midi - soundingMidi()) < cfg_.sameNote;
            if (settled && est.confidence >= (same ? cfg_.sameConfidence : cfg_.onConfidence)) {
                accumulate(est.midi);
                // A voice that faded out must not come back an octave away without a pick.
                const bool doubtful = !pending_ && releasedNote_ >= 0
                    && isHarmonicJump(est.midi - static_cast<float>(releasedNote_));
                if (candCount_ >= (doubtful ? hops(cfg_.harmonicConfirmMs) : 2))
                    start(offset, est, !pending_, onEvent);
            } else {
                clearCandidate();
            }
            // Re-pick that never became a clear note: let the old voice go.
            if (state_.active && pending_ && time_ - attackTime_ > samples(cfg_.minAttackMs + 40.0f))
                release(offset, onEvent);
            return;
        }

        // Latch: while a chord root sounds, its virtual pitch stays the root until a new pick.
        if (voiceDyad_ && !est.dyad && std::abs(est.midi + 12.0f - static_cast<float>(state_.midiNote)) < 0.7f) {
            est.midi += 12.0f;
            est.hz *= 2.0f;
        }
        const float delta = est.midi - static_cast<float>(state_.midiNote);
        if (est.confidence >= cfg_.holdConfidence && std::abs(delta) <= 0.7f) {
            clearCandidate();
            lastGood_ = time_;
            steadyMidi_ += 0.1f * (est.midi - steadyMidi_); // about 40 ms
            emit(EventType::Pitch, offset, est, false, onEvent);
            return;
        }
        if (est.confidence >= cfg_.onConfidence) {
            accumulate(est.midi);
            const bool harmonic = isHarmonicJump(delta) && !(est.dyad && delta > 0.0f);
            if (!harmonic)
                lastGood_ = time_; // sliding between notes: keep the voice
            if (candCount_ >= (harmonic ? hops(cfg_.harmonicConfirmMs) : 3)) {
                start(offset, est, true, onEvent);
                return;
            }
        } else {
            clearCandidate();
        }
        state_.confidence = est.confidence;
        if (time_ - lastGood_ > samples(cfg_.releaseHoldMs))
            release(offset, onEvent);
    }

    Config cfg_;
    double sr_ = 48000.0, decSr_ = 12000.0;
    int factor_ = 4, minLag_ = 8, maxLag_ = 268, minWindow_ = 96, hop_ = 192;
    float hpR_ = 0.997f, hpX_ = 0.0f, hpY_ = 0.0f;
    std::array<Biquad, 2> lp_{};
    std::array<float, 4> past_{};
    int edgeLag_ = 1;
    std::array<float, kFullSize> full_{};
    std::array<float, kDecSize> dec_{};
    std::array<float, kMaxLag + 2> curve_{};
    std::array<float, kPeakHops> peaks_{}, edges_{}, noises_{};
    float hopEdge_ = 0.0f, refEdge_ = 0.0f, hopNoise_ = 0.0f, refNoise_ = 0.0f;
    Biquad noise_{};
    float steadyMidi_ = 0.0f; // smoothed pitch of the voice
    float fitBefore_ = 1.0f; // confidence of the voice before a soft pick
    int64_t softTime_ = 0;
    bool soft_ = false;    // soft pick waiting for that dip
    int fullPos_ = 0, decPos_ = 0, decCount_ = 0, hopCount_ = 0;
    float hopPeak_ = 0.0f, refPeak_ = 0.0f;
    int64_t time_ = 0, hopAttackAt_ = -1, attackTime_ = 0, lastGood_ = 0;
    bool pending_ = false;
    State state_;
    int releasedNote_ = -1, candCount_ = 0;
    bool voiceDyad_ = false;
    float candMidi_ = 0.0f;
};

} // namespace buzzrig
