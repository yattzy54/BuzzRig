#pragma once

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>

namespace buzzrig {

// Speaker colour after the sum of the IRs. Only the nonlinear difference goes
// through the 2x filters: no round trip for the main signal or host PDC change.
class CabDynamics {
public:
    void prepare(double rate, int maxBlock) {
        const auto step = [rate](double seconds) { return static_cast<float>(-std::expm1(-1.0 / (rate * seconds))); };
        attack_ = step(0.006);
        release_ = step(0.095);
        recovery_ = step(0.150);
        shelf_ = step(1.0 / (juce::MathConstants<double>::twoPi * 3200.0));
        dc_ = step(1.0 / (juce::MathConstants<double>::twoPi * 12.0));
        amount_.reset(rate, 0.010);
        delta_.setSize(2, maxBlock);
        os_.initProcessing(static_cast<size_t>(maxBlock));
        reset();
    }

    void reset() noexcept {
        amount_.setCurrentAndTargetValue(0.0f);
        env_ = average_ = 0.0f;
        for (auto& s : state_) s = {};
        os_.reset();
    }

    bool active() const noexcept { return amount_.getCurrentValue() > 0.0f; }

    // DualCabIR supplies one prepared scratch chunk, including a short last one.
    void process(juce::AudioBuffer<float>& sum, int channels, int count, float target) noexcept {
        jassert(count <= delta_.getNumSamples() && channels >= 1 && channels <= 2);
        target = std::clamp(target, 0.0f, 1.0f);
        if (!active() && target == 0.0f) return;
        juce::ScopedNoDenormals noDenormals;
        amount_.setTargetValue(target);
        auto block = [channels, count](juce::AudioBuffer<float>& b) {
            return juce::dsp::AudioBlock<float>(b).getSubsetChannelBlock(0, static_cast<size_t>(channels))
                                                 .getSubBlock(0, static_cast<size_t>(count));
        };
        auto high = os_.processSamplesUp(block(sum));
        // Unity small-signal slope. Bound the asymmetric polynomial before
        // its negative branch can turn back on an overloaded input.
        for (int c = 0; c < channels; ++c) {
            auto* p = high.getChannelPointer(static_cast<size_t>(c));
            for (int i = 0; i < 2 * count; ++i) {
                constexpr float drive = 12.0f;
                const float v = std::clamp(p[i] * drive, -4.0f, 4.0f);
                p[i] = std::tanh(v + 0.08f * v * v) / drive - p[i];
            }
        }
        auto delta = block(delta_);
        os_.processSamplesDown(delta);

        for (int i = 0; i < count; ++i) {
            const float a = amount_.getNextValue();
            if (a == 0.0f) {
                reset();
                return;
            }
            float peak = std::abs(sum.getSample(0, i));
            if (channels == 2) peak = std::max(peak, std::abs(sum.getSample(1, i)));
            env_ += (peak > env_ ? attack_ : release_) * (peak - env_);
            const float excess = std::max(0.0f, env_ - 0.012f);
            const float load = excess / (excess + 0.085f);
            average_ += recovery_ * (load - average_);

            // Slow makeup restores part of sustained loss without cancelling
            // the faster sag. Fade it out with the load on quiet passages.
            const float depth = 0.45f * a * std::sqrt(std::sqrt(a));
            const float gain = 1.0f - depth * (load - 0.76f * std::min(load, average_));
            const float breakup = 0.22f * a * a * load;
            for (int c = 0; c < channels; ++c) {
                auto& s = state_[c];
                const float d = delta_.getSample(c, i);
                s.dc += dc_ * (d - s.dc);
                const float x = sum.getSample(c, i);
                const float y = gain * x + breakup * (d - s.dc);
                s.low += shelf_ * (y - s.low);
                sum.setSample(c, i, y - 0.25f * a * load * (y - s.low));
            }
        }
    }

private:
    struct Channel { float low = 0, dc = 0; } state_[2];
    float attack_{}, release_{}, recovery_{}, shelf_{}, dc_{}, env_{}, average_{};
    juce::LinearSmoothedValue<float> amount_;
    juce::AudioBuffer<float> delta_;
    juce::dsp::Oversampling<float> os_{2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR};
};

} // namespace buzzrig
