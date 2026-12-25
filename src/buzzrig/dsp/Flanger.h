#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace buzzrig {

// Flanger core (25-flanger). No JUCE, latency 0, no allocation or locks in process().
//
// Signal path, per channel (D = modulated fractional delay, HP = one-pole high-pass at 150 Hz):
//
//   x --+--> v = x + f * HP(w) --> delay line --> w = D(v)
//       |                                         |
//       |        flanged = g * (v + w)  <---------+
//       +--> y = x + mix * (flanged - x)
//
// Adding v, not x, to the delayed signal gives H = g * (1 + z) / (1 - f * HP * z), z = exp(-j*2*pi*F*tau).
// The numerator does not depend on the feedback, so the notches stay at (2k + 1) / (2 * tau) and keep their full
// depth at any Feedback; Feedback only raises and narrows the resonances between them. Mix 0 is bit-exact, Mix 100
// has the deepest notches. The dry signal is never delayed.
// g = (1 - f)^0.45 / sqrt(2) keeps the level of a broadband signal (an ideal loop needs the power 0.5; the rest makes
// up for what the high-pass and the interpolation take away). The high-pass acts inside the loop only: without it
// every low note sits on the resonance at 0 Hz and Feedback turns into a bass boost.
//
// Delay: tau = 1.5 ms * 2^(octaves * lfo), sine LFO, so the notches move evenly in pitch. octaves = 2 * depth /
// sqrt(1 + (rate / 1 Hz)^2): the taper keeps the pitch wobble roughly constant instead of growing with Rate. Range
// 0.375 .. 6 ms. Right LFO runs 90 degrees ahead of the left (as in Chorus). Mono produces the left channel.
//
// Stability: the read uses 6-point Lagrange in its centre interval, where its gain never exceeds 1 at any
// frequency; |HP| <= 1 and f <= 0.8. Hence loop gain < 1 for every fractional position. Catmull-Rom and cubic
// Lagrange are also safe there but lose more treble on each pass.
//
// Switching on: the input first fades into the empty line (15 ms, not audible yet), then the effect fades in over
// 15 ms. Feeding the line at once would put a step into it, and the loop would repeat that click. Switching off fades
// out over 15 ms and clears the line. The first block after reset() starts at full level.
class Flanger {
public:
    struct Params {
        bool on = false;
        float rateHz = 0.3f;    // 0.05 .. 5
        float depth = 60.0f;    // 0 .. 100 %; 0 = static comb at 1.5 ms
        float feedback = 40.0f; // 0 .. 100 %, loop gain 0 .. 0.8; no negative side
        float mix = 70.0f;      // 0 .. 100 %
    };

    static constexpr double kCentreSeconds = 0.0015;
    static constexpr double kMaxOctaves = 2.0;
    static constexpr double kRateTaperHz = 1.0;
    static constexpr double kMaxLoopGain = 0.8;
    static constexpr double kLoopHighPassHz = 150.0;
    static constexpr double kStereoPhase = 0.25; // cycles
    static constexpr double kFadeSeconds = 0.015;

    // Allocates; not for the audio thread.
    void prepare(double sampleRate) {
        sampleRate_ = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
        std::size_t size = 1;
        const double longest = kCentreSeconds * std::exp2(kMaxOctaves) * sampleRate_;
        while (static_cast<double>(size) < longest + 8.0) size <<= 1;
        mask_ = static_cast<int>(size) - 1;
        for (auto& c : ch_) c.line.assign(size, 0.0f);
        const double g = std::tan(std::numbers::pi * kLoopHighPassHz / sampleRate_);
        hpG_ = g / (1.0 + g);
        gainCoef_ = 1.0 - std::exp(-1.0 / (0.015 * sampleRate_));
        delayCoef_ = 1.0 - std::exp(-1.0 / (0.120 * sampleRate_)); // slower: a delay step is a pitch glide
        fadeStep_ = 1.0 / std::max(1.0, std::round(kFadeSeconds * sampleRate_));
        reset();
    }

    void reset() noexcept {
        for (auto& c : ch_) {
            std::fill(c.line.begin(), c.line.end(), 0.0f);
            c.low = 0.0;
        }
        write_ = 0;
        phase_ = 0.0;
        fade_ = warm_ = 0.0;
        primed_ = false;
        idle_ = true;
    }

    int latencySamples() const noexcept { return 0; }
    float lfoPhase() const noexcept { return static_cast<float>(phase_); } // cycles, for the screen; audio thread only

    // Upper bound of the time in which the tail falls 120 dB below the RMS level of the input, at the longest delay.
    // 18 dB on top cover the crest factor and the resonance at the moment the input stops.
    static double tailSeconds(float feedback) noexcept {
        const double f = loopGain(feedback);
        const double passes = f > 0.001 ? 138.0 / (-20.0 * std::log10(f)) : 0.0;
        return kCentreSeconds * std::exp2(kMaxOctaves) * (passes + 1.0) + 0.001; // + the width of the interpolation
    }

    // In place. `right` may be null (mono). Any block length.
    void process(float* left, float* right, int n, const Params& p) noexcept {
        if (left == nullptr || n <= 0 || mask_ == 0) return;
        const bool first = !primed_;
        primed_ = true;
        if (!p.on && idle_) return;

        const Smoothed target{std::log(clean(p.rateHz, 0.05f, 5.0f, 0.3f)), clean(p.depth, 0.0f, 100.0f, 60.0f) * 0.01,
                              loopGain(p.feedback), clean(p.mix, 0.0f, 100.0f, 70.0f) * 0.01};
        if (idle_) {
            now_ = target;
            if (first) fade_ = warm_ = 1.0;
            idle_ = false;
        }

        float* io[2] = {left, right};
        const int channels = right != nullptr ? 2 : 1;

        for (int i = 0; i < n; ++i) {
            glide(now_.logRate, target.logRate, delayCoef_); // even in log: Rate also sets the sweep width
            glide(now_.depth, target.depth, delayCoef_);
            glide(now_.loop, target.loop, gainCoef_);
            glide(now_.mix, target.mix, gainCoef_);
            if (!p.on) fade_ = std::max(0.0, fade_ - fadeStep_);
            else if (warm_ < 1.0) warm_ = std::min(1.0, warm_ + fadeStep_);
            else fade_ = std::min(1.0, fade_ + fadeStep_);
            if (!p.on && fade_ <= 0.0) {
                reset();
                primed_ = true;
                return;
            }

            const double rate = std::exp(now_.logRate);
            const double taper = rate / kRateTaperHz;
            const double octaves = kMaxOctaves * now_.depth / std::sqrt(1.0 + taper * taper);
            const double gain = std::numbers::sqrt2 * 0.5 * std::pow(1.0 - now_.loop, 0.45);
            const double wet = now_.mix * fade_;

            for (int c = 0; c < channels; ++c) {
                Channel& s = ch_[static_cast<std::size_t>(c)];
                const double lfo = std::sin(2.0 * std::numbers::pi * (phase_ + (c == 1 ? kStereoPhase : 0.0)));
                const double w = read(s.line, kCentreSeconds * sampleRate_ * std::exp2(octaves * lfo));

                const double d = (w - s.low) * hpG_;
                const double low = s.low + d;
                s.low = flush(low + d);

                // The clamp only keeps absurd input (above +120 dBFS) from overflowing the loop.
                const float raw = io[c][i];
                const double x = std::isfinite(raw) ? std::clamp(static_cast<double>(raw), -1.0e6, 1.0e6) : 0.0;
                const double v = flush(x * warm_ + now_.loop * (w - low));
                s.line[static_cast<std::size_t>(write_)] = static_cast<float>(v);

                if (wet > 0.0) io[c][i] = static_cast<float>(x + wet * (gain * (v + w) - x));
            }
            write_ = (write_ + 1) & mask_;
            phase_ += rate / sampleRate_;
            if (phase_ >= 1.0) phase_ -= 1.0;
        }
    }

private:
    struct Smoothed {
        double logRate = 0.0, depth = 0.6, loop = 0.0, mix = 0.7;
    };
    struct Channel {
        std::vector<float> line;
        double low = 0.0; // loop high-pass state
    };

    static double clean(float v, float lo, float hi, float fallback) noexcept {
        return static_cast<double>(std::isfinite(v) ? std::clamp(v, lo, hi) : fallback);
    }
    static double loopGain(float feedback) noexcept {
        return clean(feedback, 0.0f, 100.0f, 0.0f) * 0.01 * kMaxLoopGain;
    }
    // Ends the tail in exact zeros and keeps denormals out of the loop (-400 dBFS).
    static double flush(double v) noexcept { return std::abs(v) < 1.0e-20 ? 0.0 : v; }

    static void glide(double& v, double target, double coef) noexcept {
        v += coef * (target - v);
        if (std::abs(target - v) < 1.0e-6) v = target; // reaches Mix 0 exactly
    }

    // 6-point Lagrange; the wanted point lies between the third and the fourth tap.
    double read(const std::vector<float>& line, double delay) const noexcept {
        delay = std::clamp(delay, 3.0, static_cast<double>(mask_) - 3.0);
        const int whole = static_cast<int>(delay);
        const double t = delay - whole;
        const auto tap = [&](int k) {
            return static_cast<double>(line[static_cast<std::size_t>((write_ - whole - k) & mask_)]);
        };
        const double a = t + 2.0, b = t + 1.0, d = t - 1.0, e = t - 2.0, h = t - 3.0;
        return tap(-2) * (b * t * d * e * h) * (-1.0 / 120.0) + tap(-1) * (a * t * d * e * h) * (1.0 / 24.0)
             + tap(0) * (a * b * d * e * h) * (-1.0 / 12.0) + tap(1) * (a * b * t * e * h) * (1.0 / 12.0)
             + tap(2) * (a * b * t * d * h) * (-1.0 / 24.0) + tap(3) * (a * b * t * d * e) * (1.0 / 120.0);
    }

    double sampleRate_ = 48000.0;
    std::array<Channel, 2> ch_;
    Smoothed now_;
    double hpG_ = 0.01, gainCoef_ = 0.001, delayCoef_ = 0.0004, fadeStep_ = 0.001;
    double phase_ = 0.0, fade_ = 0.0, warm_ = 0.0;
    int write_ = 0, mask_ = 0;
    bool idle_ = true, primed_ = false;
};

} // namespace buzzrig
