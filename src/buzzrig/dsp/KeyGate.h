#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace buzzrig {

// Studio gate core. The wrapper selects DI, External Key or Internal before
// calling detect(). The returned gain can be applied later in the audio graph.
class KeyGate {
public:
    struct Parameters {
        float thresholdDb = -42.0f;
        float releaseMs = 25.0f;
        float holdMs = 12.0f;
        float rangeDb = -60.0f;
        float hpfHz = 120.0f;
        bool bypass = false;
        // Expander (08-gate-expander): soft 2:1 downward expansion, no hysteresis. threshold is the -3 dB point.
        bool expander = false;
    };

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::max(8000.0, sampleRate);
        attackStep_ = 1.0f / samples(0.375f); // linear 10–90% = 0.3 ms
        bypassStep_ = 1.0f / samples(15.0f);
        filterStep_ = 1.0f / samples(15.0f);
        setParameters(parameters_);
        reset();
    }

    void reset() noexcept {
        filterState_.fill(0.0f);
        open_ = false;
        belowSamples_ = 0;
        openness_ = 0.0f;
        expEnv_ = 0.0f;
        expHold_ = 0;
        expGain_ = targetFloor_;
        bypassMix_ = bypassTarget_;
        currentFloor_ = targetFloor_;
        currentFilter_ = targetFilter_;
    }

    // Call once per parameter snapshot. Continuous cutoff and range changes
    // slew using stable first-order TPT coefficients and linear gain.
    void setParameters(const Parameters& p) noexcept {
        parameters_ = p;
        threshold_ = dbGain(std::clamp(p.thresholdDb, -80.0f, 0.0f));
        closeThreshold_ = threshold_ * dbGain(-4.5f);
        releaseStep_ = 1.0f / samples(std::clamp(p.releaseMs, 5.0f, 500.0f));
        holdSamples_ = static_cast<int>(std::round(sampleRate_ * 0.001 * std::clamp(p.holdMs, 0.0f, 100.0f)));
        targetFloor_ = dbGain(std::clamp(p.rangeDb, -90.0f, -10.0f));
        const double g = std::tan(std::numbers::pi * std::clamp(p.hpfHz, 20.0f, 400.0f) / sampleRate_);
        targetFilter_ = static_cast<float>(g / (1.0 + g));
        bypassTarget_ = p.bypass ? 1.0f : 0.0f;
        kneeCentreDb_ = std::clamp(p.thresholdDb, -80.0f, 0.0f) + kKneeDb * 0.5f;
        kneeTopLin_ = dbGain(kneeCentreDb_ + kKneeDb * 0.5f);
    }

    // Stereo linkage uses the maximum of independently filtered channels,
    // so an opposite-polarity key cannot cancel. Duplicate left for mono.
    float detect(float left, float right) noexcept {
        currentFilter_ += filterStep_ * (targetFilter_ - currentFilter_);
        currentFloor_ += filterStep_ * (targetFloor_ - currentFloor_);
        const float peak = std::max(std::abs(highPass(left, 0)), std::abs(highPass(right, 1)));
        if (parameters_.expander) return detectExpander(peak);
        if (peak >= threshold_) {
            open_ = true;
            belowSamples_ = 0;
        } else if (open_) {
            if (peak >= closeThreshold_) {
                belowSamples_ = 0;
            } else if (belowSamples_ >= holdSamples_) {
                open_ = false;
            } else {
                ++belowSamples_;
            }
        }
        openness_ = std::clamp(openness_ + (open_ ? attackStep_ : -releaseStep_), 0.0f, 1.0f);
        bypassMix_ += std::clamp(bypassTarget_ - bypassMix_, -bypassStep_, bypassStep_);
        const float gain = currentFloor_ + (1.0f - currentFloor_) * openness_;
        return gain + (1.0f - gain) * bypassMix_;
    }

    static float applyGain(float main, float gain) noexcept { return main * gain; }
    static constexpr int latencySamples() noexcept { return 0; }

private:
    static constexpr float kKneeDb = 6.0f;      // knee width; the -3 dB point of the law is the threshold parameter
    static constexpr float kExpRatio = 2.0f;    // 2:1 downward expansion below the knee

    // Expander: peak with exact hold -> static soft-knee law -> asymmetric gain slew (fast up, linear release).
    float detectExpander(float peak) noexcept {
        if (peak >= expEnv_) {
            expEnv_ = peak;
            expHold_ = 0;
        } else if (expHold_ < holdSamples_) {
            ++expHold_;
        } else {
            expEnv_ = peak;
        }
        float target = 1.0f;
        if (expEnv_ < kneeTopLin_) {
            const float x = 20.0f * std::log10(std::max(expEnv_, 1.0e-9f)) - kneeCentreDb_;
            const float half = kKneeDb * 0.5f;
            const float gDb = x >= half ? 0.0f
                            : x > -half ? -(kExpRatio - 1.0f) * (half - x) * (half - x) / (2.0f * kKneeDb)
                            : (kExpRatio - 1.0f) * x;
            target = std::max(dbGain(gDb), currentFloor_);
        }
        const float span = 1.0f - currentFloor_;
        if (target > expGain_) expGain_ = std::min(target, expGain_ + attackStep_ * span);
        else                   expGain_ = std::max(target, expGain_ - releaseStep_ * span);
        bypassMix_ += std::clamp(bypassTarget_ - bypassMix_, -bypassStep_, bypassStep_);
        return expGain_ + (1.0f - expGain_) * bypassMix_;
    }

    static float dbGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }
    float samples(float ms) const noexcept { return static_cast<float>(sampleRate_ * ms * 0.001); }

    float highPass(float input, std::size_t channel) noexcept {
        // Bilinear one-pole high pass, with a trapezoidal integrator state.
        float& state = filterState_[channel];
        const float v = currentFilter_ * (input - state);
        const float low = v + state;
        state = low + v;
        if (std::abs(state) < 1.0e-20f) state = 0.0f;
        return input - low;
    }

    Parameters parameters_{};
    double sampleRate_ = 48000.0;
    std::array<float, 2> filterState_{};
    float threshold_ = dbGain(-42.0f), closeThreshold_ = dbGain(-46.5f);
    float attackStep_ = 1.0f / 18.0f, releaseStep_ = 1.0f / 1200.0f;
    int holdSamples_ = 576, belowSamples_ = 0;
    float targetFloor_ = 0.001f, currentFloor_ = 0.001f;
    float targetFilter_ = 0.007793f, currentFilter_ = targetFilter_;
    float filterStep_ = 1.0f / 720.0f, bypassStep_ = filterStep_;
    float bypassTarget_ = 0.0f, bypassMix_ = 0.0f;
    float openness_ = 0.0f;
    bool open_ = false;
    float expEnv_ = 0.0f, expGain_ = 0.001f, kneeCentreDb_ = -39.0f, kneeTopLin_ = dbGain(-36.0f);
    int expHold_ = 0;
};

} // namespace buzzrig
