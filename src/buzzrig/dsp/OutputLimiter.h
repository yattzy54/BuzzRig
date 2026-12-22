#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>

namespace buzzrig {

// Output limiter core (24-limiter): stereo-linked sample-peak limiter for the end of the chain.
// No lookahead, zero latency, no allocation, no locks, no JUCE.
//
//   detector : max |ch| over the channels, held for kHoldMs..2*kHoldMs (two-bucket window maximum), so that the
//              gain does not recover between the crests of a low note; that recovery is what distorts bass.
//   gain     : target = ceiling / held peak (1 below the ceiling). Falls instantly, rises with a one-pole
//              (kReleaseMs is its time constant). One gain for all channels.
//   output   : x * gain, clamped to the ceiling against float rounding. The first crest of an attack is therefore
//              shaped like a hard clip at the ceiling (the price of zero latency), the following ones are scaled.
//
// The ceiling is a SAMPLE peak in dBFS. Inter-sample (true) peaks can be higher; nothing here measures them.
// |output| <= ceiling holds for any input while the ceiling is constant and the limiter is fully on. Ceiling changes
// ramp over kFadeMs, on/off is a crossfade of the same length: during these the bound is not guaranteed.
// Off (after the fade) the buffer is not touched at all. While on, NaN/Inf input samples are replaced by 0.
class OutputLimiter {
public:
    struct Params {
        bool on = false;
        float ceilingDb = -1.0f; // dBFS, sample peak; clamped to kMinCeilingDb..0
    };

    static constexpr float kMinCeilingDb = -60.0f;
    static constexpr double kHoldMs = 25.0;     // one period of 40 Hz: an asymmetric note has one high crest per period
    static constexpr double kReleaseMs = 100.0;
    static constexpr double kFadeMs = 10.0;

    // The hold and release arguments exist for measurements; the product uses the defaults.
    void prepare(double sampleRate, double holdMs = kHoldMs, double releaseMs = kReleaseMs) noexcept {
        const double sr = std::max(8000.0, sampleRate);
        holdSamples_ = std::max(1, static_cast<int>(std::lround(sr * 0.001 * holdMs)));
        releaseCoef_ = 1.0 - std::exp(-1.0 / (sr * 0.001 * releaseMs));
        fadeSamples_ = std::max(1, static_cast<int>(std::lround(sr * 0.001 * kFadeMs)));
        reset();
    }

    // Audio thread, or with processing stopped. The first process() after it starts at its parameters, without fades.
    void reset() noexcept {
        clearDetector();
        fadePos_ = 0;
        ceilingRamp_ = 0;
        snap_ = true;
        minGain_.store(1.0f, std::memory_order_relaxed);
    }

    // In place; right may be null (mono). n may be any length; the result does not depend on the block size.
    void process(float* left, float* right, int n, const Params& p) noexcept {
        if (left == nullptr || n <= 0) return;
        if (snap_) {
            fadePos_ = p.on ? fadeSamples_ : 0;
        } else if (fadePos_ == 0 && p.on) {
            clearDetector(); // the state is as old as the last switch-off
        }
        const bool idle = fadePos_ == 0;
        setCeiling(p.ceilingDb, snap_ || idle);
        snap_ = false;
        if (idle && !p.on) return;

        float blockMin = 1.0f;
        for (int i = 0; i < n; ++i) {
            if (p.on) {
                if (fadePos_ < fadeSamples_) ++fadePos_;
            } else if (--fadePos_ <= 0) {
                fadePos_ = 0;
                break; // the rest of the block is dry
            }
            if (ceilingRamp_ > 0) ceiling_ = --ceilingRamp_ == 0 ? ceilingTarget_ : ceiling_ + ceilingStep_;

            const float l = finiteOrZero(left[i]);
            const float r = right != nullptr ? finiteOrZero(right[i]) : 0.0f;
            advanceGain(std::max(std::abs(l), std::abs(r)));

            const float gain = static_cast<float>(gain_);
            float applied = gain;
            if (fadePos_ == fadeSamples_) {
                left[i] = limit(l * gain);
                if (right != nullptr) right[i] = limit(r * gain);
            } else {
                const float amount = static_cast<float>(fadePos_) / static_cast<float>(fadeSamples_);
                applied = 1.0f + amount * (gain - 1.0f);
                left[i] = l * applied;
                if (right != nullptr) right[i] = r * applied;
            }
            blockMin = std::min(blockMin, applied);
        }
        publish(blockMin);
    }

    // UI thread: the largest gain reduction in dB (>= 0) applied since the previous call, and starts a new window.
    // For ONE reader: a second one would take the maximum away from the first. No locks.
    float takeMaxReductionDb() noexcept {
        const float g = minGain_.exchange(1.0f, std::memory_order_relaxed);
        return g < 1.0f ? -20.0f * std::log10(std::max(g, FLT_MIN)) : 0.0f;
    }

    static constexpr int latencySamples() noexcept { return 0; }

private:
    // On the bits, so that it also works in a build with fast-math.
    static float finiteOrZero(float x) noexcept {
        return (std::bit_cast<std::uint32_t>(x) & 0x7f800000u) == 0x7f800000u ? 0.0f : x;
    }

    float limit(float x) const noexcept { return std::clamp(x, -ceiling_, ceiling_); }

    void clearDetector() noexcept {
        bucket_ = previousBucket_ = 0.0f;
        bucketPos_ = 0;
        gain_ = 1.0;
    }

    void setCeiling(float db, bool jump) noexcept {
        if (!(db >= kMinCeilingDb)) db = kMinCeilingDb; // also NaN
        db = std::min(db, 0.0f);
        if (db != ceilingDb_) {
            ceilingDb_ = db;
            ceilingTarget_ = std::pow(10.0f, db * 0.05f);
            ceilingStep_ = (ceilingTarget_ - ceiling_) / static_cast<float>(fadeSamples_);
            ceilingRamp_ = fadeSamples_;
        }
        if (jump) {
            ceiling_ = ceilingTarget_;
            ceilingRamp_ = 0;
        }
    }

    void advanceGain(float peak) noexcept {
        if (bucketPos_ == holdSamples_) {
            previousBucket_ = bucket_;
            bucket_ = 0.0f;
            bucketPos_ = 0;
        }
        ++bucketPos_;
        bucket_ = std::max(bucket_, peak);
        const float held = std::max(bucket_, previousBucket_);
        const double target = held > ceiling_ ? static_cast<double>(ceiling_) / held : 1.0;
        if (target <= gain_) {
            gain_ = target;
        } else {
            gain_ += releaseCoef_ * (target - gain_);
            // Ends the tail, so that a signal below the ceiling is bit-exact again (the step is < 0.0001 dB).
            if (gain_ > 1.0 - 1.0e-5) gain_ = target;
        }
    }

    // Lock-free running minimum. The exchange can only fail when the UI has just started a new window.
    void publish(float g) noexcept {
        float seen = minGain_.load(std::memory_order_relaxed);
        while (g < seen && !minGain_.compare_exchange_weak(seen, g, std::memory_order_relaxed)) {}
    }

    static_assert(std::atomic<float>::is_always_lock_free);

    int holdSamples_ = 600, fadeSamples_ = 480;
    double releaseCoef_ = 2.0e-4;

    float bucket_ = 0.0f, previousBucket_ = 0.0f;
    int bucketPos_ = 0;
    double gain_ = 1.0; // in float the release step rounds to nothing near 1 and the gain sticks below it

    float ceilingDb_ = 0.0f, ceilingTarget_ = 1.0f, ceiling_ = 1.0f, ceilingStep_ = 0.0f;
    int ceilingRamp_ = 0;
    int fadePos_ = 0; // 0 = off, fadeSamples_ = fully on
    bool snap_ = true;

    std::atomic<float> minGain_{1.0f};
};

} // namespace buzzrig
