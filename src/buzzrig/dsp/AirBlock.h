#pragma once

#include "dsp/SplicePitchEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace buzzrig {

// AIR MIX core (25-air): a quiet parallel octave up that goes around the Amp and the cabinet. Same scheme as SubBlock.
// No JUCE; everything is allocated in prepare(). Link with src/dsp/SplicePitchEngine.cpp (the voice).
//
// Signal path:
//   capture() after Gate and Transpose:
//     x = mean of the channels -> +12 st (SplicePitchEngine, mono, fully wet) -> 12 dB/oct high-pass -> ring buffer
//     gate gain of the same block -> second ring buffer
//   mix() after the Cab:
//     out[every channel] += air(t - align) * gate(t - mainLatency - gateLatency) * MIX * on/off fade
//
// The main signal is only added to, never scaled or delayed: latencySamples() is 0.
//
// Timing. The same setAlignment() values as for SubBlock put both octaves at the same place. The voice is
// voiceLatencySamples() late by itself; its read head also moves around that delay (up to about one period of the
// note), which cannot be compensated. lateSamples() is how much the octave trails if the main path is shorter.
//
// Gate. As in SubBlock: the gain passed to capture() is applied to the finished octave at the moment the same gain
// reaches the main signal. nullptr = 1.
//
// Off (on = false or MIX = 0): 15 ms fade, then the voice is reset and not run; the output buffer is not touched.
class AirBlock {
public:
    struct Params {
        bool on = false;
        float mix = 0.0f; // 0..100 %, linear amplitude of the added octave, 100 % = kMaxGain
    };

    static constexpr double kCutoffHz = 400.0;  // low cut of the added octave
    static constexpr float kMaxGain = 0.5f;      // -6 dB: the octave stays behind the main sound
    static constexpr double kFadeMs = 15.0;      // on/off
    static constexpr double kSettleMs = 10.0;    // switched on: this long after the ramp of the input the octave starts to fade in
    static constexpr double kSmoothMs = 10.0;    // MIX, one-pole
    static constexpr double kRealignMs = 10.0;   // crossfade to a new alignment
    static constexpr double kMaxAlignMs = 500.0; // limit of mainLatency + gateLatency
    static constexpr double kIdleMs = 250.0;     // digital silence this long clears the voice (exact zero, no denormals)

    // cutoffHz is for evaluation; it is not a runtime parameter.
    void prepare(double sampleRate, int maxBlock, double cutoffHz = kCutoffHz) {
        const double sr = std::isfinite(sampleRate) ? std::max(8000.0, sampleRate) : 48000.0;
        voice_.prepare(sr, 1);
        voice_.setSemitones(12.0f); // before reset(): a reset voice starts at the target ratio, without a glide from unison
        voice_.setMix(1.0f);
        const double g = std::tan(std::numbers::pi * std::clamp(cutoffHz, 20.0, 0.45 * sr) / sr);
        const double norm = 1.0 / (1.0 + std::numbers::sqrt2 * g + g * g);
        b0_ = norm;
        a1_ = 2.0 * (g * g - 1.0) * norm;
        a2_ = (1.0 - std::numbers::sqrt2 * g + g * g) * norm;
        fadeLen_ = samples(sr, kFadeMs);
        realignLen_ = samples(sr, kRealignMs);
        settleLen_ = samples(sr, kSettleMs);
        idleLen_ = samples(sr, kIdleMs);
        maxAlign_ = samples(sr, kMaxAlignMs);
        smooth_ = static_cast<float>(1.0 - std::exp(-1.0 / (sr * 0.001 * kSmoothMs)));
        // A host block may be longer than announced: room for 4 announced blocks and at least 0.5 s.
        maxCapture_ = std::max(4 * std::max(1, maxBlock), samples(sr, 500.0));
        std::size_t size = 1;
        while (size < static_cast<std::size_t>(maxCapture_) + static_cast<std::size_t>(maxAlign_) + 1u) size <<= 1;
        line_.assign(size, 0.0f);
        gate_.assign(size, 1.0f);
        mask_ = static_cast<std::int64_t>(size) - 1;
        setAlignment(mainLatency_, gateLatency_);
        reset();
    }

    // Forget the audio; parameters jump to their targets (no fade on the next block).
    void reset() noexcept {
        stopVoice();
        gain_ = targetGain_;
        fade_ = enabled_ ? 1.0f : 0.0f;
    }

    void setParameters(const Params& p) noexcept {
        const float pct = p.mix > 0.0f ? std::min(p.mix, 100.0f) : 0.0f; // NaN -> 0
        targetGain_ = 0.01f * pct * kMaxGain;
        enabled_ = p.on && pct > 0.0f;
    }

    // mainLatency: delay of the main signal from the capture point to the mix point, samples.
    // gateLatency: delay from the gate detector to the capture point (Transpose). Cheap, call every block.
    void setAlignment(int mainLatency, int gateLatency = 0) noexcept {
        mainLatency_ = std::clamp(mainLatency, 0, std::max(0, maxAlign_));
        gateLatency_ = std::clamp(gateLatency, 0, std::max(0, maxAlign_ - mainLatency_));
    }

    // Call before anything changes the signal after Transpose. Does not modify the input. gateGain: n gains of this
    // host block (0..1) in detector time, or nullptr. Returns false if the block does not fit the buffer: then the octave
    // fades out at the end of the stored part and starts again with a fade in the next block.
    bool capture(const float* const* in, int numCh, int n, const float* gateGain = nullptr) noexcept {
        blockLen_ = 0;
        if (n <= 0 || numCh <= 0 || line_.empty()) return true;
        if (! enabled_ && fade_ <= 0.0f) return true;
        if (! running_) {
            running_ = true;
            // Switched on by the user (not right after reset()): the voice gets its input faded in. It would start in the
            // middle of a wave, and the high-pass lets that step through, later than the on/off fade by the alignment.
            // After a mute, Transpose first gives exact silence for its latency and then the same kind of step: the ramp starts
            // there. The voice then needs one jump of its read head to get out of the ramp, and that one does not match
            // well: the on/off fade waits until it has passed.
            const bool started = fade_ > 0.0f;
            rampPos_ = started ? fadeLen_ : -gateLatency_;
            settle_ = started ? 0 : gateLatency_ + fadeLen_ + settleLen_;
            gain_ = targetGain_;
            tap_ = oldTap_ = wantedTap();
            realignPos_ = realignLen_;
        }
        blockLen_ = std::min(n, maxCapture_);
        cut_ = blockLen_ < n;

        const float scale = 1.0f / static_cast<float>(numCh);
        for (int pos = 0; pos < blockLen_; pos += kChunk) {
            const int m = std::min(kChunk, blockLen_ - pos);
            float x[kChunk], y[kChunk];
            for (int i = 0; i < m; ++i) {
                float s = 0.0f;
                for (int c = 0; c < numCh; ++c) s += in[c][pos + i];
                s *= scale;
                x[i] = std::isfinite(s) ? std::clamp(s, -kInputLimit, kInputLimit) : 0.0f;
                if (rampPos_ < fadeLen_) x[i] *= static_cast<float>(std::max(0, rampPos_++)) / static_cast<float>(fadeLen_);
            }
            runVoice(x, y, m);
            for (int i = 0; i < m; ++i) {
                const auto k = static_cast<std::size_t>((write_ + pos + i) & mask_);
                line_[k] = std::abs(y[i]) < 1.0e-15f ? 0.0f : y[i];
                const float g = gateGain != nullptr ? gateGain[pos + i] : 1.0f;
                gate_[k] = g > 0.0f ? std::min(g, 1.0f) : 0.0f; // NaN -> closed
            }
        }
        return ! cut_;
    }

    // Adds the octave to every channel. Same n as in capture() of this host block; without a capture() nothing is added.
    void mix(float* const* out, int numCh, int n) noexcept {
        const int len = std::min(n, blockLen_);
        blockLen_ = 0;
        if (len <= 0) return;
        const float fadeStep = 1.0f / static_cast<float>(fadeLen_);
        for (int i = 0; i < len; ++i) {
            const bool waits = enabled_ && write_ + i - tap_.air < settle_;
            if (! waits) fade_ = enabled_ ? std::min(1.0f, fade_ + fadeStep) : std::max(0.0f, fade_ - fadeStep);
            if (! enabled_ && fade_ <= 0.0f) { // faded out: drop the old audio, the rest of the block stays as it is
                stopVoice();
                return;
            }
            gain_ += smooth_ * (targetGain_ - gain_);
            if (std::abs(targetGain_ - gain_) < 1.0e-6f) gain_ = targetGain_;

            const Tap want = wantedTap();
            if (realignPos_ >= realignLen_ && want != tap_) {
                oldTap_ = tap_;
                tap_ = want;
                realignPos_ = 0;
            }
            const std::int64_t t = write_ + i;
            float v = read(t, tap_);
            if (realignPos_ < realignLen_) {
                ++realignPos_;
                const float a = static_cast<float>(realignPos_) / static_cast<float>(realignLen_);
                v = a * v + (1.0f - a) * read(t, oldTap_);
            }
            v *= gain_ * fade_;
            if (cut_) v *= std::min(1.0f, static_cast<float>(len - 1 - i) * fadeStep);
            if (v != 0.0f)
                for (int c = 0; c < numCh; ++c) out[c][i] += v;
        }
        write_ += len;
        if (cut_) {
            stopVoice();
            fade_ = 0.0f;
        }
    }

    static constexpr int latencySamples() noexcept { return 0; }                   // added to the main path
    int voiceLatencySamples() const noexcept { return voice_.getLatencySamples(); } // fixed part of the voice
    int alignSamples() const noexcept { return wantedTap().air; }                   // extra delay given to the octave
    int lateSamples() const noexcept { return std::max(0, voice_.getLatencySamples() - mainLatency_); }
    int maxCaptureSamples() const noexcept { return maxCapture_; }
    bool isRunning() const noexcept { return running_; }

private:
    struct Tap {
        int air = 0, gate = 0;
        bool operator==(const Tap&) const = default;
    };
    static constexpr int kChunk = 64;
    static constexpr float kInputLimit = 64.0f; // +36 dBFS: a broken input must not stay in the voice envelopes

    static int samples(double sr, double ms) noexcept { return std::max(1, static_cast<int>(std::lround(sr * 0.001 * ms))); }

    Tap wantedTap() const noexcept {
        return {std::max(0, mainLatency_ - voice_.getLatencySamples()), mainLatency_ + gateLatency_};
    }

    // Positions before the start of the voice are silent; the gate there is taken as at the start.
    float read(std::int64_t t, const Tap& tap) const noexcept {
        const std::int64_t s = t - tap.air;
        if (s < 0) return 0.0f;
        const std::int64_t g = std::max<std::int64_t>(0, t - tap.gate);
        return line_[static_cast<std::size_t>(s & mask_)] * gate_[static_cast<std::size_t>(g & mask_)];
    }

    // The voice is cleared at an exact sample, so the result does not depend on the block size.
    void runVoice(const float* x, float* y, int n) noexcept {
        int from = 0;
        for (int i = 0; i < n; ++i) {
            zeroRun_ = x[i] == 0.0f ? std::min(zeroRun_ + 1, idleLen_ + 1) : 0;
            if (zeroRun_ == idleLen_) {
                callVoice(x + from, y + from, i + 1 - from);
                resetVoice();
                from = i + 1;
            }
        }
        callVoice(x + from, y + from, n - from);
    }
    // The voice schedules its work on sample counters that start at reset(), so exact silence right after a reset does
    // not advance it (as in ChugSubVoice): a delayed copy of the input gives a delayed copy of the octave.
    void callVoice(const float* x, float* y, int n) noexcept {
        if (! started_)
            for (; n > 0 && *x == 0.0f; ++x, ++y, --n) *y = 0.0f;
        if (n <= 0) return;
        started_ = true;
        voice_.process(&x, &y, 1, n);
        for (int i = 0; i < n; ++i) {
            const double in = y[i];
            const double out = b0_ * in + z1_;
            z1_ = -2.0 * b0_ * in - a1_ * out + z2_;
            z2_ = b0_ * in - a2_ * out;
            y[i] = static_cast<float>(out);
        }
    }
    void resetVoice() noexcept {
        voice_.reset();
        z1_ = z2_ = 0.0;
        started_ = false;
    }

    void stopVoice() noexcept {
        resetVoice();
        running_ = false;
        cut_ = false;
        write_ = 0; // the old ring contents are never read again: read() stops at 0
        blockLen_ = 0;
        zeroRun_ = 0;
    }

    polypitch::SplicePitchEngine voice_;
    double b0_ = 1.0, a1_ = 0.0, a2_ = 0.0, z1_ = 0.0, z2_ = 0.0;
    bool started_ = false; // false until the first nonzero input after a voice reset
    std::vector<float> line_, gate_;
    std::int64_t mask_ = 0, write_ = 0; // write_ = samples since the voice was started
    int maxCapture_ = 0, maxAlign_ = 0, idleLen_ = 1, zeroRun_ = 0;
    int fadeLen_ = 1, rampPos_ = 0, settleLen_ = 1, settle_ = 0, realignLen_ = 1, realignPos_ = 1;
    int blockLen_ = 0;
    int mainLatency_ = 0, gateLatency_ = 0;
    Tap tap_, oldTap_;
    float smooth_ = 1.0f, gain_ = 0.0f, targetGain_ = 0.0f, fade_ = 0.0f;
    bool enabled_ = false, running_ = false, cut_ = false;
};

} // namespace buzzrig
