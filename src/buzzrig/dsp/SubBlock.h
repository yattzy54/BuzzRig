#pragma once

#include "buzzrig/dsp/ChugSubVoice.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace buzzrig {

// SUB block core (21-sub-block): a clean parallel octave down that goes around the Amp and the cabinet.
// No JUCE; everything is allocated in prepare(). Link with src/dsp/SplicePitchEngine.cpp (the voice).
//
// Signal path. The two halves run in the same host block, with the Amp and the IR between them:
//   capture() after Gate and Transpose:
//     x = mean of the channels -> -12 st + 12 dB/oct low-pass (ChugSubVoice, mono) -> ring buffer
//     gate gain of the same block -> second ring buffer
//   mix() after the Cab:
//     out[every channel] += sub(t - align) * gate(t - mainLatency - gateLatency) * SUB * on/off fade
//
// Timing. The voice is voiceLatencySamples() late by itself. setAlignment() tells the core how late the main path is
// between the two points: a later main path delays the sub to match, an earlier one cannot be matched, and
// lateSamples() then says by how much the sub trails. The core never asks for the main path to be delayed, so
// latencySamples() is 0 and switching the block does not change the PDC. The -12 st head also drifts behind its fixed
// latency (up to about one period of the note), as in OCT; that part cannot be compensated.
//
// Gate. The gain passed to capture() is applied to the finished sub at the moment the same gain reaches the main signal
// at the Cab output, so neither the head drift nor the low-pass can ring past the gate. Pass it for the Studio Gate
// (its gain is applied after the Amp, the captured signal is not gated). nullptr = 1.
//
// Off (on = false or SUB = 0): 15 ms fade, then the voice is reset and not run; the output buffer is not touched.
class SubBlock {
public:
    struct Params {
        bool on = false;
        float sub = 0.0f; // 0..100 %, linear amplitude, 100 % = kMaxGain
    };

    static constexpr double kCutoffHz = 125.0;
    static constexpr float kMaxGain = 1.0f;
    static constexpr double kFadeMs = 15.0;      // on/off
    static constexpr double kSmoothMs = 10.0;    // SUB, one-pole
    static constexpr double kRealignMs = 10.0;   // crossfade to a new alignment
    static constexpr double kMaxAlignMs = 500.0; // limit of mainLatency + gateLatency
    static constexpr double kIdleMs = 250.0;     // digital silence this long clears the voice (exact zero, no denormals)

    // cutoffHz is for evaluation (100/125/150 Hz); it is not a runtime parameter.
    void prepare(double sampleRate, int maxBlock, double cutoffHz = kCutoffHz) {
        const double sr = std::isfinite(sampleRate) ? std::max(8000.0, sampleRate) : 48000.0;
        voice_.prepare(sr, 1, cutoffHz);
        fadeLen_ = samples(sr, kFadeMs);
        realignLen_ = samples(sr, kRealignMs);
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
        const float pct = p.sub > 0.0f ? std::min(p.sub, 100.0f) : 0.0f; // NaN -> 0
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
    // host block (0..1) in detector time, or nullptr. Returns false if the block does not fit the buffer: then the sub
    // fades out at the end of the stored part and starts again with a fade in the next block.
    bool capture(const float* const* in, int numCh, int n, const float* gateGain = nullptr) noexcept {
        blockLen_ = 0;
        if (n <= 0 || numCh <= 0 || line_.empty()) return true;
        if (! enabled_ && fade_ <= 0.0f) return true;
        if (! running_) {
            running_ = true;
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

    // Adds the sub to every channel. Same n as in capture() of this host block; without a capture() nothing is added.
    void mix(float* const* out, int numCh, int n) noexcept {
        const int len = std::min(n, blockLen_);
        blockLen_ = 0;
        if (len <= 0) return;
        const float fadeStep = 1.0f / static_cast<float>(fadeLen_);
        for (int i = 0; i < len; ++i) {
            fade_ = enabled_ ? std::min(1.0f, fade_ + fadeStep) : std::max(0.0f, fade_ - fadeStep);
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
    int alignSamples() const noexcept { return wantedTap().sub; }                   // extra delay given to the sub
    int lateSamples() const noexcept { return std::max(0, voice_.getLatencySamples() - mainLatency_); }
    int maxCaptureSamples() const noexcept { return maxCapture_; }
    bool isRunning() const noexcept { return running_; }

private:
    struct Tap {
        int sub = 0, gate = 0;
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
        const std::int64_t s = t - tap.sub;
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
                voice_.reset();
                from = i + 1;
            }
        }
        callVoice(x + from, y + from, n - from);
    }
    void callVoice(const float* x, float* y, int n) noexcept {
        if (n > 0) voice_.process(&x, &y, 1, n);
    }

    void stopVoice() noexcept {
        voice_.reset();
        running_ = false;
        cut_ = false;
        write_ = 0; // the old ring contents are never read again: read() stops at 0
        blockLen_ = 0;
        zeroRun_ = 0;
    }

    ChugSubVoice voice_;
    std::vector<float> line_, gate_;
    std::int64_t mask_ = 0, write_ = 0; // write_ = samples since the voice was started
    int maxCapture_ = 0, maxAlign_ = 0, idleLen_ = 1, zeroRun_ = 0;
    int fadeLen_ = 1, realignLen_ = 1, realignPos_ = 1;
    int blockLen_ = 0;
    int mainLatency_ = 0, gateLatency_ = 0;
    Tap tap_, oldTap_;
    float smooth_ = 1.0f, gain_ = 0.0f, targetGain_ = 0.0f, fade_ = 0.0f;
    bool enabled_ = false, running_ = false, cut_ = false;
};

} // namespace buzzrig
