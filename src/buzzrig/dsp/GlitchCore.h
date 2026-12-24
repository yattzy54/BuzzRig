// GlitchCore — Glitch / Stutter / Laser DSP (v3 stage 17). No host or JUCE dependencies, zero latency.
//
// Grid: the step length is the `rate` division at the host tempo; step boundaries are placed per sample from the
// host PPQ (onset = first sample with ppq >= k * step). Without a usable PPQ (transport stopped, DAW Sync off)
// an internal clock starting at 0 is used; Free BPM applies when DAW Sync is off or the host gives no tempo.
//
//  Stutter: steps are grouped by four. The first step of a group captures a slice of min(grain_len, step) and
//           loops it; the next three steps replay that slice (Chaos: some are reversed or left live).
//  Texture: every grain of min(grain_len, step) replays an earlier grain (1..1+7*Chaos grains back, may reverse).
//  Laser:   every step restarts a pitch envelope 0 -> pitch_drop semitones over grain_len, then holds; a
//           resonant low-pass follows the pitch ratio. Upward sweeps read from the recorded past.
//
// Randomness is a pure hash of (seed, step, grain): independent of block size, identical after loop/seek and in
// repeated offline renders. Loop/seek/transport start/stop drop all captured material. Every switch between
// readers is a linear crossfade of `smooth` ms (2..5).
//
// Audio thread: prepare() allocates, process()/reset() never do.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

#include "buzzrig/dsp/LiveProbe.h"

namespace buzzrig {

class GlitchCore {
public:
    enum Mode { Stutter = 0, Texture = 1, Laser = 2 };
    enum class Action { Live = 0, Capture, Repeat, Reverse, Jump, Zap };

    struct Params {
        int mode = Stutter;
        int rate = 2;              // 0 = 1/4, 1 = 1/8, 2 = 1/16, 3 = 1/16T, 4 = 1/32
        float grainMs = 45.0f;     // 10..500
        float pitchDrop = -12.0f;  // -24..+24 st
        float chaos = 30.0f;       // 0..100 %
        float filter = 0.0f;       // -100 (low-pass) .. 0 (off) .. +100 (high-pass)
        float mix = 100.0f;        // 0..100 %
        bool syncDaw = true;
        bool bypass = false;
        float freeBpm = 120.0f;    // 40..240
        float smoothMs = 3.0f;     // 2..5
        uint32_t seed = 1;
    };

    struct Transport {             // describes the first sample of the block
        bool playing = false;
        bool hasPpq = false;
        double ppq = 0.0;          // quarter notes
        bool hasBpm = false;
        double bpm = 120.0;
        bool looping = false;
        double loopStart = 0.0, loopEnd = 0.0;
    };

    static double stepBeats(int rate) noexcept {
        static constexpr double b[] = {1.0, 0.5, 0.25, 1.0 / 6.0, 0.125};
        return b[std::clamp(rate, 0, 4)];
    }

    // Uniform [0, 1) from (seed, step, salt).
    static double random01(uint32_t seed, int64_t step, uint32_t salt) noexcept {
        uint64_t z = static_cast<uint64_t>(step) * 0x9E3779B97F4A7C15ull
                     + ((static_cast<uint64_t>(seed) << 32) | salt);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
    }

    // What a grid step does. Shared by the DSP and the step indicators of the editor.
    static Action stepAction(int mode, uint32_t seed, float chaosPct, int64_t step) noexcept {
        if (mode == Texture) return Action::Jump;
        if (mode == Laser) return Action::Zap;
        if (positiveMod(step, kGroup) == 0) return Action::Capture;
        const double c = std::clamp(chaosPct / 100.0f, 0.0f, 1.0f);
        if (random01(seed, step, 1) < 0.5 * c) return Action::Reverse;
        if (random01(seed, step, 2) < 0.25 * c) return Action::Live;
        return Action::Repeat;
    }

    void prepare(double sampleRate) {
        sr_ = std::max(8000.0, sampleRate);
        const auto size = static_cast<size_t>(sr_ * kHistorySeconds) + 8;
        for (auto& r : ring_)
            r.assign(size, 0.0f);
        size_ = static_cast<int64_t>(size);
        reset();
    }

    // fadeIn: the effect was switched on while the sound goes on. It then starts from the dry signal, as after a settled bypass.
    void reset(bool fadeIn = false) noexcept {
        fadeIn_ = fadeIn;
        now_ = 0;
        minValid_ = 0;
        internalPpq_ = 0.0;
        expectedPpq_ = 0.0;
        haveExpected_ = false;
        wasPlaying_ = false;
        lastSync_ = true;
        ran_ = false;
        clearVoices();
        for (auto& f : lpState_) f = {};
        for (auto& f : hpState_) f = {};
        smoothInit_ = false;
        lastWet_[0] = lastWet_[1] = 0.0f;
        declickLeft_ = 0;
        uiStep_.store(-1, std::memory_order_relaxed);
        lastOnset_ = -1;
        onsetCount_ = 0;
    }

    int latencySamples() const noexcept { return 0; }
    double tailSeconds() const noexcept { return 6.0; }

    // Indicators / diagnostics.
    int64_t uiStep() const noexcept { return uiStep_.load(std::memory_order_relaxed); }
    int64_t lastOnsetSample() const noexcept { return lastOnset_; } // samples since reset (audio thread / tests)
    int64_t onsetCount() const noexcept { return onsetCount_; }

    // In place. `right` may be null (mono). Any block length.
    void process(float* left, float* right, int numSamples, const Params& p, const Transport& t) noexcept {
        process(left, right, numSamples, p, t, NoProbe{});
    }

    // As above; `probe` may read what is being replayed (16-creative-live). The sound is the same.
    template <class ProbeType>
    void process(float* left, float* right, int numSamples, const Params& p, const Transport& t,
                 ProbeType&& probe) noexcept {
        if (size_ == 0 || left == nullptr || numSamples <= 0) return;
        float* io[2] = {left, right};
        const int channels = right != nullptr ? 2 : 1;

        const bool sync = p.syncDaw;
        double bpm = sync && t.hasBpm && std::isfinite(t.bpm) && t.bpm > 0.0
                         ? t.bpm : static_cast<double>(std::clamp(p.freeBpm, 40.0f, 240.0f));
        bpm = std::clamp(bpm, 30.0, 999.0); // the history holds four 1/4 steps at 30 BPM
        const double inc = bpm / (60.0 * sr_);
        const bool hostClock = sync && t.playing && t.hasPpq && std::isfinite(t.ppq);

        bool jump = t.playing != wasPlaying_ || sync != lastSync_;
        if (hostClock && haveExpected_ && std::abs(t.ppq - expectedPpq_) > kSeekToleranceBeats)
            jump = true;
        if (jump && ! hostClock) internalPpq_ = 0.0;
        wasPlaying_ = t.playing;
        lastSync_ = sync;

        double ppq = hostClock ? t.ppq : internalPpq_;
        const bool loop = hostClock && t.looping && t.loopEnd > t.loopStart && ppq < t.loopEnd;

        const int fade = std::max(1, static_cast<int>(std::lround(std::clamp(p.smoothMs, 2.0f, 5.0f) * 0.001 * sr_)));
        const double smoothK = 1.0 - std::exp(-1.0 / (0.004 * sr_)); // ~15 ms to 98 %
        const float mixT = std::clamp(p.mix * 0.01f, 0.0f, 1.0f);
        const float filterT = std::clamp(p.filter * 0.01f, -1.0f, 1.0f);
        const float bypassT = p.bypass ? 0.0f : 1.0f;
        const float laserT = p.mode == Laser ? 1.0f : 0.0f;
        if (! smoothInit_) {
            mix_ = mixT; filter_ = filterT; engaged_ = fadeIn_ ? 0.0f : bypassT; laserAmt_ = laserT;
            coeffFor_ = 2.0f;
            smoothInit_ = true;
        }

        const double beats = stepBeats(p.rate);
        const double grainSamples = std::clamp(p.grainMs, 10.0f, 500.0f) * 0.001 * sr_;

        for (int i = 0; i < numSamples; ++i, ppq += inc, ++now_) {
            if (loop && ppq >= t.loopEnd - kEps) {
                ppq -= t.loopEnd - t.loopStart;
                jump = true;
            }
            const size_t w = static_cast<size_t>(now_ % size_);
            float dry[2] = {0.0f, 0.0f};
            for (int c = 0; c < channels; ++c) {
                dry[c] = std::isfinite(io[c][i]) ? io[c][i] : 0.0f;
                ring_[static_cast<size_t>(c)][w] = dry[c];
            }

            // Bypassed: nothing recorded now may come back after re-engaging.
            if (p.bypass && engaged_ < 1.0e-4f) {
                engaged_ = 0.0f;
                minValid_ = now_ + 1;
                clearVoices();
            }

            if (jump) {
                jump = false;
                minValid_ = now_;
                clearVoices();
                for (auto& f : lpState_) f = {};
                for (auto& f : hpState_) f = {};
                if (ran_) { declickLeft_ = fade; declickLen_ = fade; declickPending_ = true; }
            }

            const int64_t step = static_cast<int64_t>(std::floor((ppq + kEps) / beats));
            const bool newStep = step != step_ || p.rate != rate_;
            const bool onGrid = ppq + kEps - static_cast<double>(step) * beats < inc;
            const double stepSamples = beats / inc;
            const double toNext = (static_cast<double>(step + 1) * beats - ppq) / inc;

            if (! curValid_) {
                startLive(0);
                aligned_ = false;
                mode_ = p.mode;
            } else if (p.mode != mode_) {
                mode_ = p.mode;
                aligned_ = false;
                startLive(fade);
            }

            if (newStep) {
                step_ = step;
                rate_ = p.rate;
                aligned_ = onGrid;
                if (onGrid) {
                    lastOnset_ = now_;
                    ++onsetCount_;
                    beginStep(p, step, stepSamples, grainSamples, fade);
                } else {
                    startLive(fade);
                }
                uiStep_.store(step, std::memory_order_relaxed);
            } else if (aligned_ && loopLen_ > 0 && ++sinceCycle_ >= loopLen_ && toNext > fade + 1) {
                nextCycle(p, fade);
            }

            // --- readers ---------------------------------------------------------------------------------------
            float wet[2] = {0.0f, 0.0f};
            const float g = fadeLen_ > 0 && fadePos_ < fadeLen_
                                ? static_cast<float>(fadePos_ + 1) / static_cast<float>(fadeLen_) : 1.0f;
            for (int c = 0; c < channels; ++c) {
                wet[c] = read(c, cur_);
                if (g < 1.0f) {
                    const float from = read(c, old_);
                    wet[c] = from + (wet[c] - from) * g;
                }
            }
            if (residualLeft_ > 0) {
                const float k = static_cast<float>(residualLeft_) / static_cast<float>(residualLen_);
                for (int c = 0; c < channels; ++c) wet[c] += residual_[c] * k;
                --residualLeft_;
            }
            probe(i, [&](auto& s) noexcept {
                const bool sliced = action_ == Action::Repeat || action_ == Action::Reverse;
                const bool live = ! aligned_ || (sliced && loopLen_ == 0); // nothing captured to repeat
                s.step = step_;
                s.action = static_cast<int32_t>(live ? Action::Live : action_);
                s.back = static_cast<int32_t>(now_ - cur_.base - static_cast<int64_t>(std::floor(cur_.offset())));
                s.length = static_cast<int32_t>(loopLen_);
                s.captureBack = captureValid_ ? static_cast<int32_t>(now_ - captureStart_) : -1;
                s.captureLength = captureValid_ ? static_cast<int32_t>(captureLen_) : 0;
                s.dir = cur_.dir;
                s.ratio = static_cast<float>(cur_.ratio());
            });
            const double ratio = cur_.ratio();
            cur_.advance();
            if (g < 1.0f) { old_.advance(); ++fadePos_; }

            // --- filters ---------------------------------------------------------------------------------------
            laserAmt_ = approach(laserAmt_, laserT, static_cast<float>(1.0 / fade));
            if (laserAmt_ > 0.0f) {
                const Svf s = design(std::clamp(4000.0 * ratio, 80.0, 0.45 * sr_), 2.5);
                for (int c = 0; c < channels; ++c) {
                    const float lp = tick(laserState_[c], s, wet[c]).low * 0.7f;
                    wet[c] += (lp - wet[c]) * laserAmt_;
                }
            } else {
                for (auto& f : laserState_) f = {};
            }

            smooth(filter_, filterT, smoothK);
            if (filter_ != coeffFor_) {
                coeffFor_ = filter_;
                const double lpHz = 20000.0 * std::pow(0.01, std::max(0.0f, -filter_)); // 20 kHz .. 200 Hz
                const double hpHz = 20.0 * std::pow(250.0, std::max(0.0f, filter_));    // 20 Hz .. 5 kHz
                lpCoeff_ = design(std::min(lpHz, 0.45 * sr_), 0.707);
                hpCoeff_ = design(std::min(hpHz, 0.45 * sr_), 0.707);
            }
            const float lpAmt = std::min(1.0f, std::max(0.0f, -filter_) * 25.0f); // fully in from 4 %
            const float hpAmt = std::min(1.0f, std::max(0.0f, filter_) * 25.0f);
            for (int c = 0; c < channels; ++c) {
                const float lp = tick(lpState_[c], lpCoeff_, wet[c]).low;
                wet[c] += (lp - wet[c]) * lpAmt;
                const float hp = tick(hpState_[c], hpCoeff_, wet[c]).high;
                wet[c] += (hp - wet[c]) * hpAmt;
            }

            if (declickLeft_ > 0) {
                if (declickPending_) {
                    declickPending_ = false;
                    for (int c = 0; c < channels; ++c) declick_[c] = lastWet_[c] - wet[c];
                }
                const float k = static_cast<float>(declickLeft_) / static_cast<float>(declickLen_ + 1);
                for (int c = 0; c < channels; ++c) wet[c] += declick_[c] * k;
                --declickLeft_;
            }
            for (int c = 0; c < channels; ++c) lastWet_[c] = wet[c];
            ran_ = true;

            smooth(mix_, mixT, smoothK);
            smooth(engaged_, bypassT, smoothK);
            const float amount = mix_ * engaged_;
            for (int c = 0; c < channels; ++c)
                if (amount > 0.0f) // Mix 0 % and settled bypass leave the input untouched
                    io[c][i] = amount >= 1.0f ? wet[c] : dry[c] + (wet[c] - dry[c]) * amount;
        }

        internalPpq_ = hostClock ? internalPpq_ : ppq;
        expectedPpq_ = ppq;
        haveExpected_ = hostClock;
    }

private:
    bool fadeIn_ = false;
    float residual_[2] = {0.0f, 0.0f};
    int residualLeft_ = 0, residualLen_ = 1;
    static constexpr int kGroup = 4;
    static constexpr double kHistorySeconds = 10.0;
    static constexpr double kSeekToleranceBeats = 0.02;
    static constexpr double kEps = 1.0e-9;

    // Read position = base + dir * travelled. The base is an integer and the fraction comes from `travelled` alone,
    // so a repeat renders identically wherever it sits on the timeline.
    struct Voice {
        int64_t base = 0;
        int dir = 1;
        double travelled = 0.0;
        double a = 0.0, len = 1.0, t = 0.0; // pitch envelope: ratio = exp(a * min(t, len) / len)
        double ratio() const noexcept { return a == 0.0 ? 1.0 : std::exp(a * std::min(t, len) / len); }
        void advance() noexcept { travelled += ratio(); t += 1.0; }
        double offset() const noexcept { return dir * travelled; }
        bool sameReadAs(const Voice& o) const noexcept {
            return a == 0.0 && o.a == 0.0 && dir == o.dir && static_cast<double>(base - o.base) + offset() == o.offset();
        }
    };
    struct Svf { float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f; };
    struct SvfState { float ic1 = 0.0f, ic2 = 0.0f; };
    struct SvfOut { float low, high; };

    static int64_t positiveMod(int64_t v, int64_t m) noexcept { return ((v % m) + m) % m; }
    static int64_t floorDiv(int64_t v, int64_t m) noexcept { return (v - positiveMod(v, m)) / m; }
    static float approach(float v, float target, float step) noexcept {
        return v < target ? std::min(target, v + step) : std::max(target, v - step);
    }
    static void smooth(float& v, float target, double k) noexcept {
        v += static_cast<float>(k) * (target - v);
        if (std::abs(target - v) < 1.0e-4f) v = target;
    }
    Svf design(double hz, double q) const noexcept {
        const double g = std::tan(3.14159265358979323846 * hz / sr_);
        const double k = 1.0 / q;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        return {static_cast<float>(a1), static_cast<float>(g * a1), static_cast<float>(g * g * a1), static_cast<float>(k)};
    }
    static SvfOut tick(SvfState& s, const Svf& c, float x) noexcept {
        const float v3 = x - s.ic2;
        const float v1 = c.a1 * s.ic1 + c.a2 * v3;
        const float v2 = s.ic2 + c.a2 * s.ic1 + c.a3 * v3;
        s.ic1 = 2.0f * v1 - s.ic1;
        s.ic2 = 2.0f * v2 - s.ic2;
        return {v2, x - c.k * v1 - v2};
    }

    int64_t oldestReadable() const noexcept { return std::max(minValid_, now_ - size_ + 4); }

    // 4-point Hermite, clamped to [oldest valid, now]; integer positions return the stored sample exactly.
    float read(int ch, const Voice& v) const noexcept {
        const int64_t lo = oldestReadable();
        const double off = v.offset();
        const double whole = std::floor(off);
        int64_t i1 = v.base + static_cast<int64_t>(whole);
        float f = static_cast<float>(off - whole);
        if (i1 < lo) { i1 = lo; f = 0.0f; }
        if (i1 >= now_) { i1 = now_; f = 0.0f; }
        const auto& r = ring_[static_cast<size_t>(ch)];
        const auto at = [&](int64_t i) { return r[static_cast<size_t>(std::clamp(i, lo, now_) % size_)]; };
        const float x1 = at(i1);
        if (f == 0.0f) return x1;
        const float x0 = at(i1 - 1), x2 = at(i1 + 1), x3 = at(i1 + 2);
        const float c1 = 0.5f * (x2 - x0);
        const float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
        const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
        return ((c3 * f + c2) * f + c1) * f + x1;
    }

    void clearVoices() noexcept {
        curValid_ = false;
        aligned_ = false;
        fadeLen_ = fadePos_ = 0;
        captureValid_ = false;
        step_ = INT64_MIN;
        rate_ = -1;
        loopLen_ = 0;
        residualLeft_ = 0;
        for (auto& f : laserState_) f = {};
    }

    void switchTo(const Voice& v, int fade) noexcept {
        // Mode or Rate changed just before a step: the crossfade under way loses its first reader. What that reader still added
        // dies away instead of being cut (17-glitch-int). The steps of a steady setting never come this close.
        if (curValid_ && fade > 0 && fadePos_ < fadeLen_) {
            const float rest = 1.0f - static_cast<float>(fadePos_ + 1) / static_cast<float>(fadeLen_);
            const float left = residualLeft_ > 0 ? static_cast<float>(residualLeft_) / static_cast<float>(residualLen_) : 0.0f;
            for (int c = 0; c < 2; ++c) residual_[c] = residual_[c] * left + (read(c, old_) - read(c, cur_)) * rest;
            residualLeft_ = residualLen_ = fade;
        }
        if (curValid_ && fade > 0 && ! v.sameReadAs(cur_)) {
            old_ = cur_;
            fadeLen_ = fade;
            fadePos_ = 0;
        } else {
            fadeLen_ = fadePos_ = 0;
        }
        cur_ = v;
        curValid_ = true;
    }
    Voice liveVoice() const noexcept { Voice v; v.base = now_; return v; }
    void startLive(int fade) noexcept {
        loopLen_ = 0;
        switchTo(liveVoice(), fade);
    }
    Voice sliceVoice(int64_t start, int64_t len, bool reverse) const noexcept {
        Voice v;
        v.base = reverse ? start + len - 1 : start;
        v.dir = reverse ? -1 : 1;
        return v;
    }

    void beginStep(const Params& p, int64_t step, double stepSamples, double grainSamples, int fade) noexcept {
        const auto len = std::max<int64_t>(1, std::llround(std::min(grainSamples, stepSamples)));
        sinceCycle_ = 0;
        cycle_ = 0;
        action_ = stepAction(p.mode, p.seed, p.chaos, step);
        switch (action_) {
        case Action::Capture:
            captureValid_ = true;
            captureStart_ = now_;
            captureLen_ = len;
            captureGroup_ = floorDiv(step, kGroup);
            captureRate_ = p.rate;
            loopLen_ = len;
            switchTo(liveVoice(), fade);
            break;
        case Action::Repeat:
        case Action::Reverse:
            if (captureValid_ && captureGroup_ == floorDiv(step, kGroup) && captureRate_ == p.rate
                && captureStart_ >= oldestReadable()) {
                loopLen_ = std::min(len, captureLen_);
                switchTo(sliceVoice(captureStart_, loopLen_, action_ == Action::Reverse), fade);
            } else {
                startLive(fade);
            }
            break;
        case Action::Jump:
            loopLen_ = len;
            startGrain(p, fade);
            break;
        case Action::Zap: {
            const double depth = 1.0 - 0.5 * std::clamp(p.chaos / 100.0f, 0.0f, 1.0f) * random01(p.seed, step, 3);
            Voice v;
            v.a = std::clamp(p.pitchDrop, -24.0f, 24.0f) * depth * (std::log(2.0) / 12.0);
            v.len = std::max(1.0, grainSamples);
            double ahead = 0.0; // how far an upward sweep gets ahead of real time within this step
            if (v.a > 0.0) {
                const double ramp = std::min(stepSamples, v.len);
                ahead = v.len / v.a * (std::exp(v.a * ramp / v.len) - 1.0)
                        + std::max(0.0, stepSamples - v.len) * std::exp(v.a) - stepSamples;
            }
            v.base = now_ - static_cast<int64_t>(std::ceil(ahead));
            loopLen_ = 0;
            if (v.base >= oldestReadable()) switchTo(v, fade);
            else startLive(fade);
            break;
        }
        case Action::Live:
            startLive(fade);
            break;
        }
    }

    void startGrain(const Params& p, int fade) noexcept {
        const double c = std::clamp(p.chaos / 100.0f, 0.0f, 1.0f);
        const auto salt = static_cast<uint32_t>(16 + 2 * cycle_);
        const int back = 1 + static_cast<int>(random01(p.seed, step_, salt) * (1.0 + 7.0 * c));
        const int64_t start = now_ - back * loopLen_;
        if (start >= oldestReadable())
            switchTo(sliceVoice(start, loopLen_, random01(p.seed, step_, salt + 1) < 0.5 * c), fade);
        else
            switchTo(liveVoice(), fade);
    }

    void nextCycle(const Params& p, int fade) noexcept {
        sinceCycle_ = 0;
        ++cycle_;
        if (action_ == Action::Jump) {
            startGrain(p, fade);
        } else if (captureValid_ && captureStart_ >= oldestReadable()) {
            switchTo(sliceVoice(captureStart_, loopLen_, action_ == Action::Reverse), fade);
        }
    }

    double sr_ = 48000.0;
    int64_t size_ = 0;
    std::vector<float> ring_[2];

    int64_t now_ = 0, minValid_ = 0;
    double internalPpq_ = 0.0, expectedPpq_ = 0.0;
    bool haveExpected_ = false, wasPlaying_ = false, lastSync_ = true, ran_ = false;

    Voice cur_, old_;
    bool curValid_ = false, aligned_ = false;
    int fadeLen_ = 0, fadePos_ = 0;
    int mode_ = Stutter, rate_ = -1, cycle_ = 0;
    int64_t step_ = INT64_MIN, sinceCycle_ = 0, loopLen_ = 0;
    Action action_ = Action::Live;
    bool captureValid_ = false;
    int64_t captureStart_ = 0, captureLen_ = 0, captureGroup_ = 0;
    int captureRate_ = 0;

    float lastWet_[2] = {}, declick_[2] = {};
    int declickLeft_ = 0, declickLen_ = 1;
    bool declickPending_ = false;

    bool smoothInit_ = false;
    float mix_ = 1.0f, filter_ = 0.0f, engaged_ = 1.0f, laserAmt_ = 0.0f, coeffFor_ = 2.0f;
    Svf lpCoeff_, hpCoeff_;
    SvfState lpState_[2], hpState_[2], laserState_[2];

    std::atomic<int64_t> uiStep_{-1};
    int64_t lastOnset_ = -1, onsetCount_ = 0;
};

} // namespace buzzrig
