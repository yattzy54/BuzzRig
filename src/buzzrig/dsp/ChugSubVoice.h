#pragma once

#include "dsp/SplicePitchEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace buzzrig {

// Independent, fully wet lower octave for Chug Advanced. The owner supplies
// the signal before Chug's Low Cut and aligns the main branch to the latency.
class ChugSubVoice {
public:
    // Cutoff is a preparation-time choice for evaluating the filter; default
    // is the specified 125 Hz. No runtime parameter or extra latency is needed.
    void prepare(double sampleRate, int channels, double cutoffHz = 125.0) {
        sampleRate = std::max(8000.0, sampleRate);
        channels_ = std::clamp(channels, 1, 2);
        polypitch::SplicePitchEngine::Config config;
        config.stereoSideFallback = true;
        engine_.prepare(sampleRate, channels_, config);
        engine_.setSemitones(-12.0f);
        engine_.setMix(1.0f);

        // Bilinear transform of a second-order Butterworth low-pass. Double
        // precision keeps the small low-frequency coefficients accurate at 96 kHz.
        const double g = std::tan(std::numbers::pi * std::clamp(cutoffHz, 20.0, 0.49 * sampleRate) / sampleRate);
        const double norm = 1.0 / (1.0 + std::numbers::sqrt2 * g + g * g);
        b0_ = g * g * norm;
        a1_ = 2.0 * (g * g - 1.0) * norm;
        a2_ = (1.0 - std::numbers::sqrt2 * g + g * g) * norm;
        reset();
    }

    void reset() {
        engine_.reset();
        filter_ = {};
        started_ = false;
    }

    int getLatencySamples() const noexcept { return engine_.getLatencySamples(); }

    // Mono/stereo, arbitrary block sizes, no allocations. Use the same channel
    // layout as prepare(); inputs and outputs may alias as in Splice.
    // The splice engine schedules its work on sample counters that start at reset(), so its output depends on where
    // the signal falls on that grid. Exact digital silence right after reset() therefore does not advance it (the
    // output is zero anyway): a delayed copy of a signal gives a delayed copy of the output. This keeps BuzzRig
    // (Chug fed after the Transpose delay) and the Chug satellite sample-identical.
    void process(const float* const* inputs, float* const* outputs, int channels, int samples) {
        channels = std::clamp(channels, 1, channels_);
        int first = 0;
        if (! started_) {
            const auto silentAt = [&](int i) {
                for (int c = 0; c < channels; ++c)
                    if (inputs[c][i] != 0.0f) return false;
                return true;
            };
            while (first < samples && silentAt(first)) ++first;
            for (int c = 0; c < channels; ++c) std::fill(outputs[c], outputs[c] + first, 0.0f);
            if (first == samples) return;
            started_ = true;
        }
        std::array<const float*, 2> in {};
        std::array<float*, 2> out {};
        for (int c = 0; c < channels; ++c) {
            in[static_cast<size_t>(c)] = inputs[c] + first;
            out[static_cast<size_t>(c)] = outputs[c] + first;
        }
        engine_.process(in.data(), out.data(), channels, samples - first);
        for (int c = 0; c < channels; ++c) {
            auto& state = filter_[static_cast<size_t>(c)];
            auto* audio = out[static_cast<size_t>(c)];
            for (int i = 0; i < samples - first; ++i) {
                const double x = audio[i];
                const double y = b0_ * x + state.z1;
                state.z1 = 2.0 * b0_ * x - a1_ * y + state.z2;
                state.z2 = b0_ * x - a2_ * y;
                audio[i] = static_cast<float>(y);
            }
        }
    }

private:
    struct FilterState { double z1 = 0.0, z2 = 0.0; };
    polypitch::SplicePitchEngine engine_;
    std::array<FilterState, 2> filter_ {};
    int channels_ = 2;
    bool started_ = false;   // false until the first nonzero input after reset()
    double b0_ = 0.0, a1_ = 0.0, a2_ = 0.0;
};

} // namespace buzzrig
