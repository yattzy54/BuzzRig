#pragma once

#include <algorithm>
#include <cmath>

namespace buzzrig {

// Input compressor core (10-comp): feed-forward, linked stereo detector,
// VCA and Opt modes, parallel Mix, makeup, 15 ms bypass crossfade.
// No lookahead, zero latency, no allocation, no JUCE.
//
// Signal path
//   detector : x = max |ch| over all channels; peak follower, instant attack,
//              exponential release (kDetectorMs) to bridge zero crossings.
//   computer : level dB -> static curve, soft quadratic knee kKneeDb wide,
//              gain reduction GR >= 0 dB (slope 1 - 1/ratio above the knee).
//   smoother : branching one-pole in the dB domain (GR rises with attack,
//              falls with release). Attack/Release parameters are 10-90 %
//              times of a GR step: tau = t / ln(9) = t / 2.197.
//   Opt      : release memory m in 0..1 ("cell charge"). m rises toward
//              clamp(target GR / kOptFullGrDb) with tau kOptChargeMs and falls with
//              tau kOptDischargeMs. Effective release = Release * (1 + kOptGain*m).
//              A 10 ms event leaves m ~ 0.03 (release ~1.1x), 1 s of compression
//              m ~ 0.96 (release ~3.9x).
//   output   : y = x + bypassGain * mix * x * (g - 1), g = 10^(-GR/20) * makeup.
//              Makeup acts on the wet path only, so Mix 0 is always bit-exact.
//              GR == 0, makeup 0 dB => g == 1.0f exactly => output bit-identical.
class InputComp {
public:
    enum class Mode { VCA, Opt };

    struct Parameters {
        Mode mode = Mode::VCA;
        float thresholdDb = -24.0f; // -60..0 dBFS (sine peak)
        float ratio = 4.0f;         // 1..20
        float attackMs = 10.0f;     // 0.1..100, 10-90 % time
        float releaseMs = 100.0f;   // 10..1000, 10-90 % time (Opt: base value)
        float mixPercent = 50.0f;   // 0..100
        float makeupDb = 0.0f;      // -12..12
        bool bypass = false;
    };

    static constexpr float kKneeDb = 6.0f;
    static constexpr float kDetectorMs = 1.0f;
    static constexpr float kOptFullGrDb = 6.0f;
    static constexpr float kOptChargeMs = 300.0f;
    static constexpr float kOptDischargeMs = 3000.0f;
    static constexpr float kOptGain = 3.0f;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::max(8000.0, sampleRate);
        detDecay_ = static_cast<float>(std::exp(-1.0 / (sampleRate_ * 0.001 * kDetectorMs)));
        paramCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate_ * 0.010)));
        bypassStep_ = static_cast<float>(1.0 / (sampleRate_ * 0.015));
        chargeCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate_ * 0.001 * kOptChargeMs)));
        dischargeCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate_ * 0.001 * kOptDischargeMs)));
        setParameters(params_);
        reset();
    }

    void reset() noexcept {
        env_ = 0.0f;
        grDb_ = 0.0f;
        memory_ = 0.0f;
        curThreshold_ = tgtThreshold_;
        curSlope_ = tgtSlope_;
        curMix_ = tgtMix_;
        curMakeupDb_ = tgtMakeupDb_;
        bypassGain_ = bypassTarget_;
    }

    // Call once per parameter snapshot; out-of-range values are clamped.
    // Threshold, ratio, mix and makeup slew with a 10 ms one-pole.
    void setParameters(const Parameters& p) noexcept {
        params_ = p;
        tgtThreshold_ = std::clamp(p.thresholdDb, -60.0f, 0.0f);
        tgtSlope_ = 1.0f - 1.0f / std::clamp(p.ratio, 1.0f, 20.0f);
        tgtMix_ = std::clamp(p.mixPercent, 0.0f, 100.0f) * 0.01f;
        tgtMakeupDb_ = std::clamp(p.makeupDb, -12.0f, 12.0f);
        const double attack = std::clamp(p.attackMs, 0.1f, 100.0f);
        const double release = std::clamp(p.releaseMs, 10.0f, 1000.0f);
        constexpr double kLn9 = 2.1972245773362196;
        attackCoef_ = static_cast<float>(1.0 - std::exp(-kLn9 / (sampleRate_ * 0.001 * attack)));
        releaseRate_ = static_cast<float>(kLn9 / (sampleRate_ * 0.001 * release)); // 1/tau in samples
        releaseCoef_ = static_cast<float>(1.0 - std::exp(-static_cast<double>(releaseRate_)));
        opt_ = p.mode == Mode::Opt;
        if (!opt_) memory_ = 0.0f;
        bypassTarget_ = p.bypass ? 0.0f : 1.0f; // bypassGain_: 1 = compressor active
    }

    // In place. ch[0..numCh-1], each n samples. All channels share one detector
    // and one gain (stereo link); mono works the same. n may be any length.
    void process(float* const* ch, int numCh, int n) noexcept {
        if (numCh <= 0 || n <= 0) return;
        for (int i = 0; i < n; ++i) {
            updateParameters();
            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c) peak = std::max(peak, std::abs(ch[c][i]));
            // An infinite sample would keep the envelope infinite and the output NaN until reset().
            env_ = std::max(std::min(peak, 1.0e6f), env_ * detDecay_);
            if (env_ < 1.0e-12f) env_ = 0.0f;
            advanceGainReduction(computeTargetDb(env_));

            const float g = gain();
            const float k = curMix_ * bypassGain_;
            if (g != 1.0f && k != 0.0f)
                for (int c = 0; c < numCh; ++c) {
                    const float x = ch[c][i];
                    ch[c][i] = x + k * (x * g - x);
                }
        }
    }

    // Current gain reduction in dB (>= 0), for the UI meter. Excludes makeup.
    float currentReductionDb() const noexcept { return grDb_ * bypassGain_; }
    // Opt release memory 0..1 (for tests / diagnostics).
    float optMemory() const noexcept { return memory_; }
    int latencySamples() const noexcept { return 0; }

    // Static curve of the gain computer: GR in dB for a steady level in dB.
    static float staticReductionDb(float levelDb, float thresholdDb, float ratio) noexcept {
        const float slope = 1.0f - 1.0f / std::clamp(ratio, 1.0f, 20.0f);
        return curve(levelDb, std::clamp(thresholdDb, -60.0f, 0.0f), slope);
    }

private:
    static float curve(float levelDb, float thresholdDb, float slope) noexcept {
        const float over = levelDb - thresholdDb;
        if (2.0f * over <= -kKneeDb) return 0.0f;
        if (2.0f * over < kKneeDb) {
            const float t = over + kKneeDb * 0.5f;
            return slope * t * t / (2.0f * kKneeDb);
        }
        return slope * over;
    }

    float computeTargetDb(float level) const noexcept {
        if (curSlope_ <= 0.0f || level <= 0.0f) return 0.0f;
        // Skip the log when well below the knee.
        const float floorDb = curThreshold_ - 0.5f * kKneeDb;
        if (level < std::exp2(floorDb * 0.16609640474f) * 0.999f) return 0.0f;
        return curve(20.0f * std::log10(level), curThreshold_, curSlope_);
    }

    void advanceGainReduction(float target) noexcept {
        float coef = attackCoef_;
        if (opt_) {
            const float c = std::min(1.0f, target * (1.0f / kOptFullGrDb));
            memory_ += (c > memory_ ? chargeCoef_ : dischargeCoef_) * (c - memory_);
            if (target <= grDb_) coef = 1.0f - std::exp(-releaseRate_ / (1.0f + kOptGain * memory_));
        } else if (target <= grDb_) {
            coef = releaseCoef_;
        }
        grDb_ += coef * (target - grDb_);
        if (grDb_ < 1.0e-6f) grDb_ = 0.0f;
    }

    float gain() const noexcept {
        float g = 1.0f;
        if (grDb_ != 0.0f) g = std::exp2(-grDb_ * 0.16609640474f);
        if (curMakeupDb_ != 0.0f) g *= std::exp2(curMakeupDb_ * 0.16609640474f);
        return g;
    }

    static void slew(float& cur, float target, float coef, float snap) noexcept {
        if (cur == target) return;
        cur += coef * (target - cur);
        if (std::abs(cur - target) < snap) cur = target;
    }

    void updateParameters() noexcept {
        slew(curThreshold_, tgtThreshold_, paramCoef_, 1.0e-4f);
        slew(curSlope_, tgtSlope_, paramCoef_, 1.0e-6f);
        slew(curMix_, tgtMix_, paramCoef_, 1.0e-6f);
        slew(curMakeupDb_, tgtMakeupDb_, paramCoef_, 1.0e-4f);
        if (bypassGain_ != bypassTarget_) {
            const float d = bypassTarget_ - bypassGain_;
            bypassGain_ = std::abs(d) <= bypassStep_ ? bypassTarget_ : bypassGain_ + (d > 0.0f ? bypassStep_ : -bypassStep_);
        }
    }

    Parameters params_;
    double sampleRate_ = 48000.0;
    bool opt_ = false;
    float detDecay_ = 0.0f, paramCoef_ = 0.0f, bypassStep_ = 0.0f;
    float chargeCoef_ = 0.0f, dischargeCoef_ = 0.0f;
    float attackCoef_ = 0.0f, releaseCoef_ = 0.0f, releaseRate_ = 0.0f;
    float tgtThreshold_ = -24.0f, tgtSlope_ = 0.75f, tgtMix_ = 0.5f, tgtMakeupDb_ = 0.0f;
    float curThreshold_ = -24.0f, curSlope_ = 0.75f, curMix_ = 0.5f, curMakeupDb_ = 0.0f;
    float bypassTarget_ = 1.0f, bypassGain_ = 1.0f;
    float env_ = 0.0f, grDb_ = 0.0f, memory_ = 0.0f;
};

} // namespace buzzrig
