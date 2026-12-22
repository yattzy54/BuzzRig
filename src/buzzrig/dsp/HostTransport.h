#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace buzzrig {

// Host transport at the first sample of a block, for tempo-synced cores (v3 stage 23).
// Same fields as GlitchCore::Transport. No host or JUCE dependencies: the processor fills it.
struct HostTransport {
    bool playing = false;
    bool hasPpq = false;
    double ppq = 0.0;                       // quarter notes
    bool hasBpm = false;
    double bpm = 120.0;
    bool looping = false;
    double loopStart = 0.0, loopEnd = 0.0;  // quarter notes
};

// Transport for an effect placed after stages with latency (23-trance-gate). It hears audio that is L samples
// late, so it needs the position the host had L samples ago: ppq - L * bpm / (60 * sampleRate), with the tempo
// taken from a short history (a tempo change stays exact at block starts) and, after the loop has wrapped,
// the position folded back into the tail of the loop. One instance per effect. No allocation, no locks.
//
// Call apply() once for EVERY audio block, also while the effect is off, otherwise the history has holes.
// The result is meant for cores that advance from ppq at the returned bpm and wrap at loopEnd themselves.
//
//  - No ppq or bpm, invalid values, stopped: returned unchanged, history cleared.
//  - L = 0: returned unchanged.
//  - Start and seek: plain shifted position (may be negative or before loopStart).
//  - A wrap is told from a seek by continuity with the previous block (position one loop length back).
//  - ppq at or beyond loopEnd, or a degenerate loop: looping is cleared in the result, so that the shifted
//    position is not wrapped by the core where the host does not wrap.
class TransportDelay {
public:
    static constexpr int kMaxLatency = 1 << 17; // samples; larger values are clamped

    void prepare(double sampleRate) noexcept {
        sr_ = std::isfinite(sampleRate) && sampleRate > 0.0 ? sampleRate : 48000.0;
        reset();
    }

    void reset() noexcept {
        clearHistory();
        running_ = false;
    }

    // `t` is the host transport at the first sample of a block of numSamples samples.
    HostTransport apply(const HostTransport& t, int latencySamples, int numSamples) noexcept {
        if (! (t.playing && t.hasPpq && t.hasBpm && std::isfinite(t.ppq) && std::abs(t.ppq) < 1.0e12
               && std::isfinite(t.bpm) && t.bpm > 0.0)) {
            reset();
            return t;
        }
        const double inc = std::clamp(t.bpm, 30.0, 300.0) / (60.0 * sr_); // same clamp as the cores
        const double len = t.loopEnd - t.loopStart;
        const bool loop = t.looping && std::isfinite(len) && len > 1.0e-6 && t.ppq < t.loopEnd;

        if (running_) {
            const bool sameLoop = loop && prevLoop_ && t.loopStart == prevStart_ && t.loopEnd == prevEnd_;
            const double tolerance = (0.5 * prevSamples_ + 2.0) * std::max(inc, prevInc_);
            const double passes = sameLoop ? std::nearbyint((expected_ - t.ppq) / len) : 0.0;
            const bool continuous = passes >= 0.0 && std::abs(expected_ - passes * len - t.ppq) <= tolerance
                                    && (passes == 0.0 || t.ppq >= t.loopStart - tolerance);
            if (! continuous) clearHistory();
            else if (! sameLoop) wraps_ = 0.0;
            else wraps_ += passes;
        }

        const int latency = std::clamp(latencySamples, 0, kMaxLatency);
        HostTransport out = t;
        if (latency > 0) {
            double delay = 0.0, delayedInc = inc, delayedBpm = t.bpm;
            int left = latency;
            for (int k = 0; k < size_ && left > 0; ++k) { // newest first
                const Segment& s = history_[static_cast<size_t>((head_ - k + kSegments) % kSegments)];
                const int n = std::min(left, s.samples);
                delay += n * s.inc;
                delayedInc = s.inc;
                delayedBpm = s.bpm;
                left -= n;
            }
            delay += left * delayedInc; // before the start of the history
            out.ppq = t.ppq - delay;
            if (delayedInc != inc) out.bpm = delayedBpm;
            if (loop) {
                const double u = out.ppq - t.loopStart;
                if (u < -1.0e-9) // fold back only over wraps that really happened
                    out.ppq += std::min(wraps_, std::ceil((-u - 1.0e-9) / len)) * len;
            } else {
                out.looping = false;
            }
        }

        if (numSamples > 0) {
            push(numSamples, inc, t.bpm);
            running_ = true;
            expected_ = t.ppq + numSamples * inc; // not wrapped
            prevInc_ = inc;
            prevSamples_ = numSamples;
            prevLoop_ = loop;
            prevStart_ = t.loopStart;
            prevEnd_ = t.loopEnd;
        }
        return out;
    }

private:
    static constexpr int kSegments = 256; // runs of constant tempo

    struct Segment {
        int samples = 0;
        double inc = 0.0, bpm = 120.0;
    };

    void clearHistory() noexcept {
        size_ = 0;
        head_ = 0;
        wraps_ = 0.0;
    }

    void push(int n, double inc, double bpm) noexcept {
        n = std::min(n, kMaxLatency);
        Segment& newest = history_[static_cast<size_t>(head_)];
        if (size_ > 0 && newest.inc == inc) {
            newest.samples = std::min(kMaxLatency, newest.samples + n);
            return;
        }
        head_ = (head_ + 1) % kSegments; // overwrites the oldest when full
        history_[static_cast<size_t>(head_)] = {n, inc, bpm};
        size_ = std::min(kSegments, size_ + 1);
    }

    std::array<Segment, kSegments> history_{};
    double sr_ = 48000.0;
    int head_ = 0, size_ = 0, prevSamples_ = 0;
    bool running_ = false, prevLoop_ = false;
    double expected_ = 0.0, prevInc_ = 0.0, prevStart_ = 0.0, prevEnd_ = 0.0, wraps_ = 0.0;
};

} // namespace buzzrig
