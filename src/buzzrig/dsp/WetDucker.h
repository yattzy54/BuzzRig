#pragma once

#include <algorithm>
#include <cmath>

namespace buzzrig {

// Linked peak detector. The depth is in dB and applied exclusively to the wet output.
class WetDucker {
public:
    void prepare(double sampleRate) noexcept {
        attack_ = static_cast<float>(-std::expm1(-1.0 / (0.005 * sampleRate)));
        release_ = static_cast<float>(-std::expm1(-1.0 / (0.200 * sampleRate)));
        reset();
    }

    void reset() noexcept { reductionDb_ = 0.0f; }

    float process(float left, float right, float depth) noexcept {
        if (depth <= 0.0f && reductionDb_ == 0.0f)
            return 1.0f;
        // Full reduction above -18 dBFS peak, proportional below it.
        constexpr float fullScale = 0.12589254f;
        const float activity = std::min(1.0f, std::max(std::abs(left), std::abs(right)) / fullScale);
        const float target = 18.0f * std::clamp(depth, 0.0f, 1.0f) * activity;
        const float coefficient = target > reductionDb_ ? attack_ : release_;
        reductionDb_ += coefficient * (target - reductionDb_);
        if (reductionDb_ < 1.0e-5f) {
            reductionDb_ = 0.0f;
            return 1.0f;
        }
        return std::exp(-0.11512925465f * reductionDb_);
    }

    float reductionDb() const noexcept { return reductionDb_; }

private:
    float attack_ = 0.0f, release_ = 0.0f;
    float reductionDb_ = 0.0f;
};

} // namespace buzzrig
