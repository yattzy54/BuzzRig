#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace buzzrig {

// Studio Palm EQ core (12-palm-eq). A dynamic bell cut in the 80-250 Hz range
// for palm-muted low-string "boom". It sits after the cabinet and works as
//   y = x - (1 - g) * BP(x)
// where BP is a unity-gain band-pass at the bell frequency (the same band the
// detector reads) and g is the linear cut gain. With g = 1 or Bypass the output
// equals the input exactly.
//
// Detection is spectral, not level based. A palm mute keeps the low band and
// loses the strings' upper harmonics quickly; an open chord keeps both. The
// controller measures mud = 10*log10(lowBandEnergy / energyAbove600Hz) and
// maps it linearly from 0 to Max GR between Threshold and Threshold + Width.
// An absolute floor on the low band keeps noise and silence untouched. There
// is no lookahead (latency 0) and no link to Chug: the wrapper owns Enable.
class PalmEq {
public:
    struct Parameters {
        float freqHz = 145.0f;     // 80..250
        float q = 1.0f;            // 0.5..4 (skirt of the cut)
        float maxGrDb = 3.0f;      // 0..12
        float thresholdDb = 11.0f; // low/high energy ratio where the cut starts
        float widthDb = 6.0f;      // ratio span up to the full cut
        float floorDb = -55.0f;    // low-band mean-square level (dBFS) below which nothing happens
        float attackMs = 5.0f;     // 1..50, time constant of the cut growing
        float releaseMs = 100.0f;  // 20..1000, time constant of the cut recovering
        bool bypass = false;
    };

    static constexpr int kControlPeriod = 16; // samples between detector decisions

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::max(8000.0, sampleRate);
        smoothCoef_ = oneMinusExp(0.015);
        bypassStep_ = static_cast<float>(1.0 / (0.015 * sampleRate_));
        detCoef_ = oneMinusExp(0.008);
        const double hg = std::tan(std::numbers::pi * 600.0 / sampleRate_);
        hbG_ = static_cast<float>(hg);
        const float k = std::numbers::sqrt2_v<float>;
        hbA1_ = 1.0f / (1.0f + hbG_ * (hbG_ + k));
        hbA2_ = hbG_ * hbA1_;
        hbA3_ = hbG_ * hbA2_;
        hbK_ = k;
        setParameters(parameters_);
        reset();
    }

    void reset() noexcept {
        for (auto& c : ch_) c = {};
        lowMs_ = 0.0f;
        highMs_ = 0.0f;
        grDb_ = 0.0f;
        gain_ = 1.0f;
        gainTarget_ = 1.0f;
        gainStep_ = 0.0f;
        tick_ = 0;
        bypassMix_ = bypassTarget_;
        curG_ = targetG_;
        curK_ = targetK_;
        updateCoefficients();
    }

    // Call once per parameter snapshot; frequency, Q and bypass slew (15 ms).
    void setParameters(const Parameters& p) noexcept {
        parameters_ = p;
        const double f = std::clamp(p.freqHz, 80.0f, 250.0f);
        targetG_ = static_cast<float>(std::tan(std::numbers::pi * f / sampleRate_));
        targetK_ = 1.0f / std::clamp(p.q, 0.5f, 4.0f);
        maxGr_ = std::clamp(p.maxGrDb, 0.0f, 12.0f);
        threshold_ = std::clamp(p.thresholdDb, 0.0f, 40.0f);
        invWidth_ = 1.0f / std::clamp(p.widthDb, 1.0f, 30.0f);
        floorMs_ = std::pow(10.0f, std::clamp(p.floorDb, -100.0f, 0.0f) * 0.1f);
        const double tick = kControlPeriod / sampleRate_;
        attackCoef_ = oneMinusExp(std::clamp(p.attackMs, 1.0f, 50.0f) * 0.001, tick);
        releaseCoef_ = oneMinusExp(std::clamp(p.releaseMs, 20.0f, 1000.0f) * 0.001, tick);
        bypassTarget_ = p.bypass ? 1.0f : 0.0f;
    }

    // In-place; right may be null (mono). Frames are independent of block size.
    void process(float* left, float* right, int numSamples) noexcept {
        for (int n = 0; n < numSamples; ++n) {
            float l = left[n];
            float r = right != nullptr ? right[n] : l;
            processFrame(l, r);
            left[n] = l;
            if (right != nullptr) right[n] = r;
        }
    }

    float currentReductionDb() const noexcept { return grDb_ * (1.0f - bypassMix_); }
    int latencySamples() const noexcept { return 0; }

private:
    struct Channel {
        float ic1 = 0.0f, ic2 = 0.0f;       // bell band-pass state
        float hc1 = 0.0f, hc2 = 0.0f;       // detector high-pass state
    };

    double oneMinusExp(double seconds, double dt = 0.0) const noexcept {
        if (dt <= 0.0) dt = 1.0 / sampleRate_;
        return 1.0 - std::exp(-dt / std::max(seconds, 1.0e-6));
    }

    void updateCoefficients() noexcept {
        a1_ = 1.0f / (1.0f + curG_ * (curG_ + curK_));
        a2_ = curG_ * a1_;
        a3_ = curG_ * a2_;
    }

    void processFrame(float& left, float& right) noexcept {
        if (bypassMix_ != bypassTarget_) {
            // Linear 15 ms crossfade; exactly 0 or 1 once finished.
            const float d = bypassTarget_ - bypassMix_;
            bypassMix_ = std::abs(d) <= bypassStep_ ? bypassTarget_ : bypassMix_ + (d > 0.0f ? bypassStep_ : -bypassStep_);
        }
        if (curG_ != targetG_ || curK_ != targetK_) {
            curG_ += static_cast<float>(smoothCoef_) * (targetG_ - curG_);
            curK_ += static_cast<float>(smoothCoef_) * (targetK_ - curK_);
            if (std::abs(curG_ - targetG_) < 1.0e-7f) curG_ = targetG_;
            if (std::abs(curK_ - targetK_) < 1.0e-7f) curK_ = targetK_;
            updateCoefficients();
        }

        float in[2] = {left, right};
        float bp[2];
        float hpEnergy = 0.0f;
        float bpEnergy = 0.0f;
        for (int c = 0; c < 2; ++c) {
            Channel& s = ch_[c];
            const float v3 = in[c] - s.ic2;
            const float v1 = a1_ * s.ic1 + a2_ * v3;
            const float v2 = s.ic2 + a2_ * s.ic1 + a3_ * v3;
            s.ic1 = 2.0f * v1 - s.ic1;
            s.ic2 = 2.0f * v2 - s.ic2;
            bp[c] = curK_ * v1;

            const float hv3 = in[c] - s.hc2;
            const float hv1 = hbA1_ * s.hc1 + hbA2_ * hv3;
            const float hv2 = s.hc2 + hbA2_ * s.hc1 + hbA3_ * hv3;
            s.hc1 = 2.0f * hv1 - s.hc1;
            s.hc2 = 2.0f * hv2 - s.hc2;
            const float hp = in[c] - hbK_ * hv1 - hv2;
            hpEnergy += hp * hp;
            bpEnergy += bp[c] * bp[c];
        }
        // Energy sum keeps the ratio valid for stereo and opposite polarity.
        lowMs_ += static_cast<float>(detCoef_) * (0.5f * bpEnergy - lowMs_);
        highMs_ += static_cast<float>(detCoef_) * (0.5f * hpEnergy - highMs_);

        if (++tick_ >= kControlPeriod) {
            tick_ = 0;
            control();
        }
        gain_ += gainStep_;

        const float cut = (1.0f - gain_) * (1.0f - bypassMix_);
        left = in[0] - cut * bp[0];
        right = in[1] - cut * bp[1];
    }

    void control() noexcept {
        constexpr float tiny = 1.0e-20f;
        const float lowDb = 10.0f * std::log10(lowMs_ + tiny);
        const float ratioDb = lowDb - 10.0f * std::log10(highMs_ + tiny);
        const float ratioAmount = std::clamp((ratioDb - threshold_) * invWidth_, 0.0f, 1.0f);
        const float levelAmount = std::clamp((lowDb - 10.0f * std::log10(floorMs_ + tiny)) * (1.0f / 6.0f), 0.0f, 1.0f);
        const float target = maxGr_ * ratioAmount * levelAmount;
        const float coef = static_cast<float>(target > grDb_ ? attackCoef_ : releaseCoef_);
        grDb_ += coef * (target - grDb_);
        if (std::abs(grDb_ - target) < 1.0e-4f) grDb_ = target;
        gainTarget_ = std::pow(10.0f, -grDb_ * 0.05f);
        gainStep_ = (gainTarget_ - gain_) * (1.0f / kControlPeriod);
    }

    double sampleRate_ = 48000.0;
    Parameters parameters_;
    double smoothCoef_ = 0.0, detCoef_ = 0.0, attackCoef_ = 0.0, releaseCoef_ = 0.0;
    float targetG_ = 0.0f, targetK_ = 1.0f, curG_ = 0.0f, curK_ = 1.0f;
    float a1_ = 0.0f, a2_ = 0.0f, a3_ = 0.0f;
    float hbG_ = 0.0f, hbK_ = 1.0f, hbA1_ = 0.0f, hbA2_ = 0.0f, hbA3_ = 0.0f;
    float maxGr_ = 3.0f, threshold_ = 11.0f, invWidth_ = 1.0f / 6.0f, floorMs_ = 3.0e-6f;
    float bypassTarget_ = 0.0f, bypassMix_ = 0.0f, bypassStep_ = 0.001f;
    float lowMs_ = 0.0f, highMs_ = 0.0f, grDb_ = 0.0f;
    float gain_ = 1.0f, gainTarget_ = 1.0f, gainStep_ = 0.0f;
    int tick_ = 0;
    Channel ch_[2];
};

} // namespace buzzrig
