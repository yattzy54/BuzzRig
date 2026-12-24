// TranceGate — tempo-synced step gate (v3 stage 23). No host or JUCE dependencies, zero latency,
// no allocation and no locks anywhere.
//
// Grid: step = 0.5, 0.25, 1/6 or 0.125 quarter notes (1/8, 1/16, 1/16T, 1/32). Steps are paired on the absolute
// grid from ppq 0. The even step of a pair starts at the pair start; the odd step is delayed by
// swing * 0.5 * step (swing 0..0.75, so at most 0.375 step). The pair length stays 2 * step, the order never
// changes and 0 % is the straight grid. An onset is the first sample with ppq >= step position (1e-9 epsilon).
//
// Envelope: whenever the target level changes, the gain goes linearly from its current value to the target in
// N samples, the onset sample already being the first moved one: g = from + (to - from) * (k + 1) / N.
// N = attack (rising) or release (falling), limited to the whole samples of the current (swung) step.
// Equal neighbouring levels do nothing. Seek, loop wrap, start mid-step, rate/steps/trigger changes and level
// edits are all just target changes, so they are ramped the same way.
//
// Clocks:
//  Host trigger with playing && hasPpq: ppq(i) = block ppq + i * increment (block-start tempo), wrapped at the
//    loop end. Only the current gain ramp survives a wrap; it carries on from the value reached.
//  Host trigger otherwise: internal clock from zero (restarted when the host clock is lost), host bpm or 120.
//  Input trigger: the pattern (re)starts from step 0 on an attack in `key` (left channel if key is null) and
//    loops at the host tempo until the next attack. Before the first attack (after prepare/reset or after
//    switching to Input) the gain is 1.
//
// Attack detector: peak follower (instant rise, 50 ms fall time constant). A start needs env >= threshold and
// either env having been below threshold - 6 dB, or env >= 9 dB above its minimum since the previous start.
// After a start the detector is blind for 60 ms.
//
// Output = x * (1 + amount * (gain - 1)), amount = mix when on, 0 when off, slewed over 5 ms. With amount 0 or
// gain exactly 1 the samples are not touched. The pattern keeps running while off.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "buzzrig/dsp/HostTransport.h"
#include "buzzrig/dsp/LiveProbe.h"

namespace buzzrig {

class TranceGate {
public:
    static constexpr int kMaxSteps = 32;
    enum Rate { Eighth = 0, Sixteenth = 1, SixteenthTriplet = 2, ThirtySecond = 3 };
    enum Trigger { Host = 0, Input = 1 };

    struct Params {
        bool on = false;
        int steps = 16;               // 16 or 32
        int rate = Sixteenth;
        float attackMs = 2.0f;        // 1..200
        float releaseMs = 10.0f;      // 1..200
        float swing = 0.0f;           // 0..75 %
        float mix = 100.0f;           // 0..100 %
        int trigger = Host;
        float thresholdDb = -30.0f;   // -60..0
        float level[kMaxSteps] = {    // the 16-step default, repeated for 17..32
            1, 1, 1, 1, 1, 1, 1, 1, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f,
            1, 1, 1, 1, 1, 1, 1, 1, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f};
    };

    static double stepBeats(int rate) noexcept {
        static constexpr double b[] = {0.5, 0.25, 1.0 / 6.0, 0.125};
        return b[std::clamp(rate, 0, 3)];
    }

    void prepare(double sampleRate) noexcept {
        sr_ = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
        envFall_ = static_cast<float>(std::exp(-1.0 / (0.050 * sr_)));
        holdSamples_ = static_cast<int>(std::lround(0.060 * sr_));
        amountStep_ = static_cast<float>(1.0 / (0.005 * sr_));
        reset();
    }

    void reset() noexcept {
        gain_ = from_ = to_ = 1.0f;
        pos_ = len_ = 0;
        free_ = {};
        input_ = {};
        wasHostClock_ = false;
        triggered_ = false;
        lastTrigger_ = -1;
        amount_ = 0.0f;
        first_ = true;
        env_ = 0.0f;
        valley_ = kNoValley;
        armed_ = true;
        hold_ = 0;
        uiStep_.store(-1, std::memory_order_relaxed);
    }

    int latencySamples() const noexcept { return 0; }
    int uiStep() const noexcept { return uiStep_.load(std::memory_order_relaxed); } // -1: off or waiting

    // In place. `right` and `key` may be null. `key` may alias `left`. Any block length.
    void process(float* left, float* right, const float* key, int n, const Params& p,
                 const HostTransport& t) noexcept {
        process(left, right, key, n, p, t, NoProbe{});
    }

    // As above; `probe` may read the gain and the place in the pattern (16-creative-live). The sound is the same.
    template <class ProbeType>
    void process(float* left, float* right, const float* key, int n, const Params& p, const HostTransport& t,
                 ProbeType&& probe) noexcept {
        if (left == nullptr || n <= 0) return;

        const int steps = p.steps == 32 ? 32 : 16;
        const double step = stepBeats(p.rate);
        const double swing = std::clamp(finite(p.swing, 0.0f) * 0.01f, 0.0f, 0.75f);
        const double oddAt = step * (1.0 + 0.5 * swing); // odd onset inside a pair
        const int attack = msToSamples(finite(p.attackMs, 2.0f));
        const int release = msToSamples(finite(p.releaseMs, 10.0f));
        const float mix = std::clamp(finite(p.mix, 100.0f) * 0.01f, 0.0f, 1.0f);
        const float amountTarget = p.on ? mix : 0.0f;
        const float thresh = std::pow(10.0f, std::clamp(finite(p.thresholdDb, -30.0f), -60.0f, 0.0f) / 20.0f);
        const int trigger = p.trigger == Input ? Input : Host;

        const double bpm = t.hasBpm && std::isfinite(t.bpm) && t.bpm > 0.0 ? std::clamp(t.bpm, 30.0, 300.0) : 120.0;
        const double inc = bpm / (60.0 * sr_);
        const bool hostClock = trigger == Host && t.playing && t.hasPpq && std::isfinite(t.ppq)
                               && std::abs(t.ppq) < 1.0e12;
        const double loopLen = t.loopEnd - t.loopStart;
        const bool loop = hostClock && t.looping && std::isfinite(loopLen) && loopLen > 1.0e-6 && t.ppq < t.loopEnd;

        if (wasHostClock_ && ! hostClock) free_ = {};
        wasHostClock_ = hostClock;
        free_.setIncrement(inc);
        input_.setIncrement(inc);
        if (trigger != lastTrigger_) {
            lastTrigger_ = trigger;
            triggered_ = false;
        }
        if (first_) {
            amount_ = amountTarget;
            first_ = false;
        }

        int shown = -1;
        for (int i = 0; i < n; ++i) {
            const float k = key != nullptr ? key[i] : left[i];
            if (detect(std::isfinite(k) ? std::abs(k) : 0.0f, thresh) && trigger == Input) {
                triggered_ = true;
                input_.restart();
            }

            float target = 1.0f;
            int64_t index = 0;
            double stepPpq = 0.0; // for the screen
            shown = -1;
            if (trigger == Host || triggered_) {
                double ppq;
                if (hostClock) {
                    ppq = t.ppq + static_cast<double>(i) * inc;
                    if (loop && ppq >= t.loopEnd - kEps) {
                        double r = std::fmod(ppq - t.loopStart, loopLen);
                        if (r < 0.0 || r >= loopLen - kEps) r = 0.0;
                        ppq = t.loopStart + r;
                    }
                } else {
                    ppq = (trigger == Input ? input_ : free_).next();
                }
                const double x = ppq + kEps;
                stepPpq = x;
                const double pair = std::floor(x / (2.0 * step));
                index = 2 * static_cast<int64_t>(pair) + (x - pair * 2.0 * step >= oddAt ? 1 : 0);
                shown = static_cast<int>(((index % steps) + steps) % steps);
                target = std::clamp(finite(p.level[shown], 1.0f), 0.0f, 1.0f);
            }

            if (target != to_) {
                from_ = gain_;
                to_ = target;
                pos_ = 0;
                const double beats = (index & 1) != 0 ? 2.0 * step - oddAt : oddAt;
                const int whole = static_cast<int>(beats / inc + 1.0e-6);
                len_ = std::max(1, std::min(target > from_ ? attack : release, whole));
            }
            if (pos_ < len_) {
                ++pos_;
                gain_ = pos_ >= len_ ? to_ : from_ + (to_ - from_) * (static_cast<float>(pos_) / static_cast<float>(len_));
            }

            if (amount_ < amountTarget) amount_ = std::min(amountTarget, amount_ + amountStep_);
            else if (amount_ > amountTarget) amount_ = std::max(amountTarget, amount_ - amountStep_);

            probe(i, [&](auto& s) noexcept {
                s.gain = amount_ > 0.0f && gain_ != 1.0f ? (amount_ >= 1.0f ? gain_ : 1.0f + amount_ * (gain_ - 1.0f)) : 1.0f;
                if (! p.on || shown < 0) return;
                const double within = stepPpq - std::floor(stepPpq / (2.0 * step)) * 2.0 * step;
                const double share = (index & 1) != 0 ? (within - oddAt) / (2.0 * step - oddAt) : within / oddAt;
                s.stepPos = static_cast<float>(shown + std::clamp(share, 0.0, 0.999999));
            });

            if (amount_ > 0.0f && gain_ != 1.0f) {
                const float g = amount_ >= 1.0f ? gain_ : 1.0f + amount_ * (gain_ - 1.0f);
                left[i] *= g;
                if (right != nullptr) right[i] *= g;
            }
        }
        uiStep_.store(p.on ? shown : -1, std::memory_order_relaxed);
    }

private:
    static constexpr double kEps = 1.0e-9;
    static constexpr float kNoValley = 1.0e30f;
    static constexpr float kRise = 2.8183829f; // +9 dB

    // ppq = origin + count * inc: no accumulation drift; rebased only when the tempo changes.
    struct Clock {
        double origin = 0.0, inc = 0.0;
        int64_t count = 0;
        void setIncrement(double v) noexcept {
            if (v == inc) return;
            origin += static_cast<double>(count) * inc;
            count = 0;
            inc = v;
        }
        void restart() noexcept { origin = 0.0; count = 0; }
        double next() noexcept { return origin + static_cast<double>(count++) * inc; }
    };

    static float finite(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
    int msToSamples(float ms) const noexcept {
        return static_cast<int>(std::lround(std::clamp(ms, 1.0f, 200.0f) * 0.001 * sr_));
    }

    bool detect(float x, float thresh) noexcept {
        env_ = std::max(x, env_ * envFall_);
        if (env_ < 1.0e-9f) env_ = 0.0f;
        if (hold_ > 0) {
            if (--hold_ == 0) valley_ = env_;
            return false;
        }
        valley_ = std::min(valley_, env_);
        if (env_ < 0.5f * thresh) armed_ = true;
        if (env_ < thresh || ! (armed_ || env_ >= valley_ * kRise)) return false;
        armed_ = false;
        valley_ = kNoValley;
        hold_ = holdSamples_;
        return true;
    }

    double sr_ = 48000.0;
    float envFall_ = 0.9996f, amountStep_ = 1.0f / 240.0f;
    int holdSamples_ = 2880;

    float gain_ = 1.0f, from_ = 1.0f, to_ = 1.0f, amount_ = 0.0f;
    int pos_ = 0, len_ = 0;
    Clock free_, input_;
    bool wasHostClock_ = false, triggered_ = false, first_ = true, armed_ = true;
    int lastTrigger_ = -1, hold_ = 0;
    float env_ = 0.0f, valley_ = kNoValley;
    std::atomic<int> uiStep_{-1};
};

} // namespace buzzrig
