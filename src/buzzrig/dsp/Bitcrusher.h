#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace buzzrig {

// Bitcrusher core (26-crush). No JUCE, reported latency 0, no allocation or locks anywhere.
//
//   x --+--> sample and hold at Rate --> quantise to Bits --> wet
//       +--> y = x + mix * (wet - x)
//
// Bits: M = 2^(bits - 1) - 1 steps on each side of zero, i.e. 2^bits - 1 levels between -1 and +1. Zero is a level,
// so silence stays silence; a signal below half a step (-6 - 20 log10(M) dBFS) is muted. The wet path clips at 0 dBFS.
// No dither: the steps are the effect.
//
// Rate: the input is sampled Rate times a second and held. There is no anti-alias filter: the images are the effect.
// A sample instant between two input samples is read by linear interpolation, so non-integer ratios sound alike at
// every host rate. At Rate >= host rate every sample passes. The hold delays low frequencies by about half a hold
// period, (sampleRate / Rate - 1) / 2 samples; the dry path is not delayed.
//
// Switching on and off cross-fades over 15 ms; the first block after reset() starts at full level.
class Bitcrusher {
public:
    struct Params {
        bool on = false;
        float bits = 8.0f;        // 2 .. 16
        float rateHz = 12000.0f;  // 500 .. 48000
        float mix = 100.0f;       // 0 .. 100 %
    };

    static constexpr float kMinBits = 2.0f, kMaxBits = 16.0f;
    static constexpr float kMinRateHz = 500.0f, kMaxRateHz = 48000.0f;
    static constexpr double kFadeSeconds = 0.015;

    static double stepsPerSide(double bits) noexcept { return std::exp2(bits - 1.0) - 1.0; }

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
        coef_ = 1.0 - std::exp(-1.0 / (0.015 * sampleRate_));
        fadeStep_ = 1.0 / std::max(1.0, std::round(kFadeSeconds * sampleRate_));
        reset();
    }

    void reset() noexcept {
        ch_ = {};
        phase_ = 0.0;
        fade_ = 0.0;
        primed_ = false;
        idle_ = true;
    }

    int latencySamples() const noexcept { return 0; }

    // In place. `right` may be null (mono). Any block length.
    void process(float* left, float* right, int n, const Params& p) noexcept {
        if (left == nullptr || n <= 0) return;
        const bool first = !primed_;
        primed_ = true;
        if (!p.on && idle_) return;

        const double bits = clean(p.bits, kMinBits, kMaxBits, 8.0f);
        const double rate = clean(p.rateHz, kMinRateHz, kMaxRateHz, 12000.0f);
        const double mix = clean(p.mix, 0.0f, 100.0f, 100.0f) * 0.01;
        bool fresh = false;
        if (idle_) {
            bits_ = bits;
            rate_ = rate;
            mix_ = mix;
            steps_ = stepsPerSide(bits_);
            fade_ = first ? 1.0 : 0.0;
            phase_ = 0.0;
            idle_ = false;
            fresh = true;
        }

        float* const io[2] = {left, right};
        const int channels = right != nullptr ? 2 : 1;

        for (int i = 0; i < n; ++i) {
            if (bits_ != bits) {
                bits_ += coef_ * (bits - bits_);
                if (std::abs(bits - bits_) < 1.0e-4) bits_ = bits;
                steps_ = stepsPerSide(bits_);
            }
            if (rate_ != rate) { // even in pitch
                rate_ *= std::pow(rate / rate_, coef_);
                if (std::abs(rate / rate_ - 1.0) < 1.0e-5) rate_ = rate;
            }
            if (mix_ != mix) {
                mix_ += coef_ * (mix - mix_);
                if (std::abs(mix - mix_) < 1.0e-6) mix_ = mix; // reaches Mix 0 exactly
            }
            fade_ = p.on ? std::min(1.0, fade_ + fadeStep_) : std::max(0.0, fade_ - fadeStep_);
            if (!p.on && fade_ <= 0.0) {
                reset();
                primed_ = true;
                return;
            }

            // The clock is counted in Hz, so that integer ratios give exact hold lengths.
            bool capture = fresh;
            double back = 0.0; // the sample instant lies this far before the current input sample
            if (!fresh) {
                phase_ += rate_;
                if (rate_ >= sampleRate_) {
                    capture = true;
                    phase_ = 0.0;
                } else if (phase_ >= sampleRate_ - 1.0e-6) {
                    capture = true;
                    phase_ = std::max(0.0, phase_ - sampleRate_);
                    back = std::min(1.0, phase_ / rate_);
                }
            }
            fresh = false;

            const double wet = mix_ * fade_;
            for (int c = 0; c < channels; ++c) {
                Channel& s = ch_[static_cast<std::size_t>(c)];
                const float raw = io[c][i];
                const double x = std::isfinite(raw) ? static_cast<double>(raw) : 0.0;
                const double clipped = std::clamp(x, -1.0, 1.0);
                if (capture) {
                    const double v = clipped - back * (clipped - s.previous);
                    s.sampled = v;
                }
                s.previous = clipped;
                if (capture || s.steps != steps_) {
                    s.steps = steps_;
                    s.held = std::clamp(std::round(s.sampled * steps_) / steps_, -1.0, 1.0);
                }
                if (wet > 0.0) io[c][i] = static_cast<float>(x + wet * (s.held - x));
            }
            if (channels == 1) ch_[1] = ch_[0]; // a later stereo block starts without an old right channel
        }
    }

private:
    struct Channel {
        double previous = 0.0, sampled = 0.0, held = 0.0, steps = 0.0;
    };

    static double clean(float v, float lo, float hi, float fallback) noexcept {
        return static_cast<double>(std::isfinite(v) ? std::clamp(v, lo, hi) : fallback);
    }

    double sampleRate_ = 48000.0, coef_ = 0.001, fadeStep_ = 0.001;
    double bits_ = 8.0, rate_ = 12000.0, mix_ = 1.0, steps_ = 127.0;
    double phase_ = 0.0, fade_ = 0.0;
    std::array<Channel, 2> ch_{};
    bool idle_ = true, primed_ = false;
};

} // namespace buzzrig
