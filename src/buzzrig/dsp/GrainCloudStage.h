#pragma once

#include "buzzrig/dsp/GrainCloud.h"

#include <algorithm>
#include <cmath>

namespace buzzrig {

namespace param {
// Grain Cloud (25-cloud): the module card (src/card/modules/GrainCloudDesc.h) registered with the prefix "cloud_". Off by default.
inline constexpr const char* kCloudPrefix  = "cloud_";
inline constexpr const char* kCloudOn      = "cloud_on";
inline constexpr const char* kCloudDensity = "cloud_density";
inline constexpr const char* kCloudSize    = "cloud_size";
inline constexpr const char* kCloudSpread  = "cloud_spread";
inline constexpr const char* kCloudMix     = "cloud_mix";
} // namespace param

// The granular cloud as BuzzRig runs it (25-cloud): GrainCloud, unchanged, plus a level law for Mix.
//
// The core mixes linearly, (1 - w) dry + w cloud. The two are unrelated, so they add in power and the sum drops: -2.8 dB
// at the default 35 %. The output is therefore multiplied by 1 / sqrt((1 - w)^2 + w^2), w being the share of the cloud
// at this sample, the on / off fade included. The balance of dry and cloud stays that of the core; at 0 % and 100 % the
// factor is exactly 1. It is at most +3 dB (at 50 %).
//
// Latency 0. Call process() in every block, also while off: it plays the 15 ms fade and then leaves the buffer alone.
// No allocation outside prepare(). `right` may be null.
class GrainCloudStage {
public:
    using Params = GrainCloud::Params;

    // `raw(id)` returns the host value of a parameter. Rounded to the step of the knob: a skewed range is a few ULP off.
    template <class Read>
    static Params read(Read&& raw) noexcept {
        Params p;
        p.on = raw(param::kCloudOn) >= 0.5f;
        p.density = std::round(raw(param::kCloudDensity) * 10.0f) / 10.0f;
        p.sizeMs = std::round(raw(param::kCloudSize));
        p.spread = std::round(raw(param::kCloudSpread));
        p.mix = std::round(raw(param::kCloudMix));
        return p;
    }

    static double levelGain(double w) noexcept { return 1.0 / std::sqrt((1.0 - w) * (1.0 - w) + w * w); }

    void prepare(double sampleRate) {
        const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0; // as the core
        core_.prepare(sr);
        mixCoef_ = 1.0 - std::exp(-1.0 / (0.015 * sr));
        fadeStep_ = 1.0 / std::max(1.0, std::round(GrainCloud::kFadeSeconds * sr));
        reset();
    }

    // Constant time. The next process() starts at once, without a fade, and knows nothing of what was played before.
    void reset() noexcept {
        core_.reset();
        idle_ = true;
        primed_ = false;
        fade_ = 0.0;
    }

    static constexpr int latencySamples() noexcept { return 0; }
    static constexpr double tailSeconds() noexcept { return GrainCloud::tailSeconds(); }
    bool running() const noexcept { return !idle_; }
    const GrainCloud& core() const noexcept { return core_; }

    void process(float* left, float* right, int n, const Params& p) noexcept {
        if (left == nullptr || n <= 0) return;
        core_.process(left, right, n, p);
        const bool first = !primed_;
        primed_ = true;
        if (idle_ && !p.on) return;

        // The share of the cloud, step by step as in the core.
        const double target = std::isfinite(p.mix) ? std::clamp(p.mix, 0.0f, 100.0f) * 0.01 : 0.35;
        if (idle_) {
            mix_ = target;
            fade_ = first ? 1.0 : 0.0;
            idle_ = false;
        }
        for (int i = 0; i < n; ++i) {
            fade_ = p.on ? std::min(1.0, fade_ + fadeStep_) : std::max(0.0, fade_ - fadeStep_);
            if (!p.on && fade_ <= 0.0) {
                idle_ = true;
                return;
            }
            mix_ += mixCoef_ * (target - mix_);
            if (std::abs(target - mix_) < 1.0e-6) mix_ = target;
            const auto gain = static_cast<float>(levelGain(mix_ * fade_));
            left[i] *= gain;
            if (right != nullptr) right[i] *= gain;
        }
    }

private:
    GrainCloud core_;
    double mix_ = 0.0, mixCoef_ = 0.001, fade_ = 0.0, fadeStep_ = 0.001;
    bool idle_ = true, primed_ = false;
};

} // namespace buzzrig
