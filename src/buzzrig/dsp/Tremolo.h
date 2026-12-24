#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

#include "HostTransport.h"
#include "LiveProbe.h"

namespace buzzrig {

// Tremolo core (23-tremolo-core). No JUCE, latency 0, no allocation or locks.
//
// Gain law: gain = 1 - d * m, where d = depth / 100 and m in [0, 1] is the LFO. So depth d swings the gain
// between 1 and 1 - d, and depth 100 reaches 0. LFO phase 0 is the start of a period:
//   Sine   m = (1 - cos 2*pi*phase) / 2                    (loudest at phase 0)
//   Square m = 0 for the first half, 1 for the second half (loud, then quiet)
//   Saw    m rises 0 -> 1 over the period (gain ramps down), then returns
// Square and Saw edges are linear ramps of 2 ms that START at the nominal edge; the period is unchanged.
// The ramp is limited to half a period: for periods of 4 ms or less (only reachable with host sync and a
// very short note) Square and Saw both degenerate to a triangle at the right frequency and full depth.
//
// Harmonic: one-pole low band at 700 Hz, high = input - low. The low band uses m, the high band 1 - m.
// Stereo: the right channel runs phaseDeg ahead of the left. With a mono buffer only the left is produced.
//
// Phase: with hostSync, a playing transport and ppq, phase = ppq / noteBeats per sample (loop wrap included).
// Otherwise an internal phase runs at the host tempo (hostSync) or at rateHz (free), continuing from the last
// value. Whenever the reduction d * m would step faster than the waveform itself (on/off, mode, shape, depth,
// stereo phase, loop, seek), the step is crossfaded out linearly over 10 ms. Once an off fade has finished the
// buffer is not touched and the LFO rests at phase 0. The first block after reset() starts without a fade.
class Tremolo {
public:
    enum Mode : int { Standard, Harmonic, Stereo };
    enum Shape : int { Sine, Square, Saw };

    struct Params {
        bool on = false;
        Mode mode = Standard;
        Shape shape = Sine;
        bool hostSync = false;
        float rateHz = 4.0f;      // 0.1 .. 20, free only
        float noteBeats = 0.75f;  // LFO period in quarter notes, hostSync only
        float depth = 50.0f;      // 0 .. 100 %
        float phaseDeg = 180.0f;  // 0 .. 180, Stereo only
    };

    static constexpr double kCrossoverHz = 700.0;
    static constexpr double kEdgeSeconds = 0.002;
    static constexpr double kFadeSeconds = 0.010;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(8000.0, sampleRate) : 48000.0;
        const double g = std::tan(std::numbers::pi * kCrossoverHz / sampleRate_);
        lpG_ = g / (1.0 + g);
        fadeLen_ = std::max(1, static_cast<int>(std::lround(kFadeSeconds * sampleRate_)));
        reset();
    }

    void reset() noexcept {
        phase_ = 0.0;
        primed_ = false;
        clearSignalState();
        idle_ = true;
    }

    int latencySamples() const noexcept { return 0; }

    // In place. `right` may be null (mono). Any block length.
    void process(float* left, float* right, int n, const Params& p, const HostTransport& t) noexcept {
        process(left, right, n, p, t, NoProbe{});
    }
    // As above; `probe` may read the phase, the gains and the output (16-post-live). The sound is the same.
    template <class ProbeType>
    void process(float* left, float* right, int n, const Params& p, const HostTransport& t, ProbeType&& probe) noexcept {
        if (left == nullptr || n <= 0) return;
        const bool first = !primed_;
        primed_ = true;
        if (!p.on && idle_) return;

        float* io[2] = {left, right};
        const int channels = right != nullptr ? 2 : 1;
        const Mode mode = p.mode == Harmonic || p.mode == Stereo ? p.mode : Standard;
        const Shape shape = p.shape == Square || p.shape == Saw ? p.shape : Sine;
        const double depth = p.on ? clean(p.depth, 0.0f, 100.0f, 50.0f) * 0.01 : 0.0;
        const double offset = mode == Stereo ? clean(p.phaseDeg, 0.0f, 180.0f, 180.0f) / 360.0 : 0.0;
        const double beats = clean(p.noteBeats, 1.0f / 64.0f, 64.0f, 0.75f);
        const double bpm = t.hasBpm && std::isfinite(t.bpm) && t.bpm > 0.0 ? std::clamp(t.bpm, 30.0, 300.0) : 120.0;
        const double freq = p.hostSync ? bpm / (60.0 * beats)
                                       : static_cast<double>(clean(p.rateHz, 0.1f, 20.0f, 4.0f));
        const double inc = freq / sampleRate_; // cycles per sample

        const bool hostClock = p.hostSync && t.playing && t.hasPpq && std::isfinite(t.ppq);
        const double beatInc = bpm / (60.0 * sampleRate_);
        const double loopLen = t.loopEnd - t.loopStart;
        const bool loop = hostClock && t.looping && std::isfinite(loopLen) && loopLen > 1.0e-6 && t.ppq < t.loopEnd;

        const double edge = std::min(0.5, kEdgeSeconds * freq);
        // Largest step of m between two samples of the running waveform; anything above it is a jump.
        const double slope = shape == Sine ? std::numbers::pi : 1.0 / edge;
        const double allowed = slope * inc * 1.01 + 1.0e-6;

        for (int i = 0; i < n; ++i) {
            if (!p.on && idle_) return;
            if (hostClock) {
                double ppq = t.ppq + i * beatInc;
                if (loop && ppq >= t.loopEnd - 1.0e-9)
                    ppq = t.loopStart + std::fmod(std::max(0.0, ppq - t.loopEnd), loopLen);
                phase_ = wrap(ppq / beats);
            }

            bool quiet = true;
            float seen[2] = {}; // for the screen: the output, L and R or the two bands
            for (int c = 0; c < channels; ++c) {
                const double m = depth > 0.0 ? lfo(shape, c == 1 ? wrap(phase_ + offset) : phase_, edge) : 0.0;
                const double lowR = smooth(band_[c][0], depth * m, allowed, first && i == 0);
                const double highR = smooth(band_[c][1], mode == Harmonic ? depth * (1.0 - m) : depth * m,
                                            allowed, first && i == 0);

                const float raw = io[c][i];
                const double x = std::isfinite(raw) ? static_cast<double>(raw) : 0.0;
                const double v = (x - lp_[c]) * lpG_;
                const double low = v + lp_[c];
                lp_[c] = low + v;
                if (std::abs(lp_[c]) < 1.0e-30) lp_[c] = 0.0;

                if (lowR != 0.0 || highR != 0.0) {
                    quiet = false;
                    io[c][i] = static_cast<float>(x - highR * x - (lowR - highR) * low);
                }
                if (mode == Harmonic) {
                    seen[0] = std::max(seen[0], static_cast<float>(std::abs((1.0 - lowR) * low)));
                    seen[1] = std::max(seen[1], static_cast<float>(std::abs((1.0 - highR) * (x - low))));
                } else {
                    seen[c] = io[c][i];
                    if (channels == 1) seen[1] = seen[0];
                }
            }
            probe.sound(i, seen[0], seen[1]);
            probe(i, [&](auto& s) noexcept {
                s.phase = static_cast<float>(phase_);
                s.gain = static_cast<float>(1.0 - band_[0][0].out);
                s.gain2 = static_cast<float>(1.0 - (mode == Harmonic ? band_[0][1].out : band_[channels - 1][0].out));
            });

            // Also with the host clock (overwritten on the next sample): after a stop the LFO goes on without a stall.
            phase_ = wrap(phase_ + inc);

            if (!p.on && quiet) {
                clearSignalState();
                phase_ = 0.0;
                idle_ = true;
            } else {
                idle_ = false;
            }
        }
    }

private:
    struct Smoother {
        double target = 0.0, out = 0.0, from = 0.0;
        int left = 0;
    };

    static float clean(float v, float lo, float hi, float fallback) noexcept {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
    }

    static double wrap(double x) noexcept { return x - std::floor(x); }

    static double lfo(Shape shape, double phase, double edge) noexcept {
        switch (shape) {
            case Square:
                if (phase < 0.5) return phase < edge ? 1.0 - phase / edge : 0.0;
                return phase < 0.5 + edge ? (phase - 0.5) / edge : 1.0;
            case Saw:
                return phase < edge ? 1.0 - phase / edge : (phase - edge) / (1.0 - edge);
            case Sine:
                break;
        }
        return 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * phase);
    }

    double smooth(Smoother& s, double target, double allowed, bool snap) const noexcept {
        if (!snap && std::abs(target - s.target) > allowed) {
            s.from = s.out;
            s.left = fadeLen_;
        }
        s.target = target;
        if (s.left > 0) {
            --s.left;
            s.out = target + (s.from - target) * (static_cast<double>(s.left) / fadeLen_);
        } else {
            s.out = target;
        }
        return s.out;
    }

    void clearSignalState() noexcept {
        for (int c = 0; c < 2; ++c) {
            lp_[c] = 0.0;
            band_[c][0] = band_[c][1] = Smoother{};
        }
    }

    double sampleRate_ = 48000.0;
    double lpG_ = 0.04;
    int fadeLen_ = 480;
    double phase_ = 0.0;
    double lp_[2] = {};
    Smoother band_[2][2];
    bool idle_ = true;
    bool primed_ = false;
};

} // namespace buzzrig
