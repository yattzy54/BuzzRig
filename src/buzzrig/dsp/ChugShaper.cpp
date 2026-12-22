#include "ChugShaper.h"

#include <algorithm>
#include <cmath>

namespace buzzrig {
namespace {
constexpr double kPi = 3.14159265358979323846;
}

// ============================================================================
// 1b. ChugShaper (Zero-Latency CHUG Tightener: crossover low-band ducker, TC-09)
// ============================================================================

void ChugShaper::TptSvf::setStandard(double sampleRate, double cutoffHz, double q) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double fc = std::clamp(cutoffHz, 1.0, 0.45 * sr);
    g = static_cast<float>(std::tan(kPi * fc / sr));
    k = static_cast<float>(1.0 / std::max(q, 0.1));
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void ChugShaper::prepare(double sampleRate, Topology topology) {
    topology_ = topology;
    sampleRate_ = std::max(8000.0, sampleRate);
    for (auto& st : state_)
        st.tightHpf.setStandard(sampleRate_, 20.0, 0.78);

    auto onePoleG = [sr = sampleRate_](double fc) {
        const double g = std::tan(kPi * std::min(fc, 0.45 * sr) / sr);
        return static_cast<float>(g / (1.0 + g));
    };
    auto timeConst = [sr = sampleRate_](double sec) {
        return 1.0f - static_cast<float>(std::exp(-1.0 / std::max(1.0, sec * sr)));
    };
    xoG_ = onePoleG(kXoverHz);
    detG_ = onePoleG(kDetHz);
    mixSmoothCoeff_ = timeConst(0.010);
    fastRel_ = timeConst(kFastRelSec);
    slowAtk_ = timeConst(kSlowAtkSec);
    slowRel_ = timeConst(kSlowRelSec);
    cutAtk_ = timeConst(kCutAtkSec);
    cutRel_ = timeConst(kCutRelSec);
    gainAtk_ = timeConst(kGainAtkSec);
    wetStep_ = static_cast<float>(1.0 / std::max(1.0, kWetFadeSec * sampleRate_));

    for (auto* smoother : {&lowCutG_, &focusG_, &focusK_, &trimGain_, &advancedWet_})
        smoother->reset(sampleRate_, 0.020);
    subMix_.reset(sampleRate_, 0.015);
    if (topology_ == Topology::Advanced) {
        subVoice_.prepare(sampleRate_, 2);
        mainDelay_.prepare(latencySamples(), kChunk);
        dryDelay_.prepare(latencySamples(), kChunk);
    }
    reset();
}

void ChugShaper::reset() {
    for (auto& st : state_)
        st.reset();
    smoothedMix_ = 0.0f;
    lastActivity_ = 0.0f;
    hpfMixApplied_ = -1.0f;
    duckMixApplied_ = -1.0f;
    updateTightHpf(0.0f);
    updateDucker(0.0f);
    wetBlend_ = 0.0f;
    snapMix_ = true;
    if (topology_ == Topology::Advanced) {
        subVoice_.reset();
        mainDelay_.reset();
        dryDelay_.reset();
    }
}

void ChugShaper::updateTightHpf(float mix) noexcept {
    // Retune only when the smoothed knob moved; settled positions cost nothing.
    if (std::abs(mix - hpfMixApplied_) < 1e-6f)
        return;
    hpfMixApplied_ = mix;
    hpfBlend_ = std::min(1.0f, mix / kHpfBlendEnd);
    const float u = std::max(0.0f, (mix - kHpfBlendEnd) / (1.0f - kHpfBlendEnd));
    const float fc = kHpfMinHz + (kHpfMaxHz - kHpfMinHz) * u;
    const float g = static_cast<float>(std::tan(kPi * static_cast<double>(fc) / sampleRate_));
    for (auto& st : state_)
        st.tightHpf.setGFast(g);
}

void ChugShaper::updateDucker(float mix) noexcept {
    if (std::abs(mix - duckMixApplied_) < 1e-6f)
        return;
    duckMixApplied_ = mix;
    const double pct = 100.0 * static_cast<double>(mix);
    // Thall: depth ~0.8-0.9 dB per percent, release time grows exponentially with the knob
    // (~40 ms at 10 %, ~260 ms at 100 % until -1 dB).
    depthDb_ = topology_ == Topology::Advanced ? kAdvancedMaxCutDb * mix
                                               : kDepthDbPerPct * static_cast<float>(pct);
    const double releaseSec = kReleaseBaseSec * std::exp(pct / kReleasePctScale);
    releaseStep_ = static_cast<float>(1.0 / std::max(1.0, releaseSec * sampleRate_));
}

void ChugShaper::updateAdvancedTargets(bool snap) noexcept {
    const auto set = [snap](juce::SmoothedValue<float>& value, float target) {
        if (snap)
            value.setCurrentAndTargetValue(target);
        else
            value.setTargetValue(target);
    };
    const auto frequencyG = [this](float hz) {
        return static_cast<float>(std::tan(kPi * static_cast<double>(hz) / sampleRate_));
    };
    set(lowCutG_, frequencyG(std::clamp(advanced_.lowCutHz, 40.0f, 250.0f)));
    set(focusG_, frequencyG(std::clamp(advanced_.focusHz, 80.0f, 300.0f)));
    set(focusK_, 1.0f / (advanced_.wide ? 0.7f : 1.4f));
    set(trimGain_, std::pow(10.0f, std::clamp(advanced_.trimDb, -12.0f, 12.0f) / 20.0f));
    set(advancedWet_, advanced_.bypass ? 0.0f : 1.0f);
    set(subMix_, std::clamp(advanced_.subMix01, 0.0f, 1.0f));
}

void ChugShaper::process(juce::AudioBuffer<float>& buffer, float amount01, bool stereoLink) {
    if (topology_ == Topology::Legacy) {
        processMain(buffer, amount01, stereoLink);
        return;
    }
    const int channels = std::min(buffer.getNumChannels(), 2);
    if (channels == 0 || buffer.getNumSamples() == 0)
        return;
    updateAdvancedTargets(snapMix_);
    float* sub[] = {subBuffer_[0].data(), subBuffer_[1].data()};
    float* dry[] = {dryBuffer_[0].data(), dryBuffer_[1].data()};
    // Feed both branches continuously, including at zero mix and during bypass.
    // A held note can therefore be faded in immediately without replaying old state.
    for (int pos = 0; pos < buffer.getNumSamples(); pos += kChunk) {
        const int n = std::min(kChunk, buffer.getNumSamples() - pos);
        juce::AudioBuffer<float> chunk(buffer.getArrayOfWritePointers(), channels, pos, n);
        auto io = chunk.getArrayOfWritePointers();
        if (subVoiceEnabled_)
            subVoice_.process(io, sub, channels, n);
        else
            for (int c = 0; c < channels; ++c)
                std::fill(sub[c], sub[c] + n, 0.0f);
        dryDelay_.process(io, dry, channels, n);
        processMain(chunk, amount01, stereoLink);
        mainDelay_.process(io, io, channels, n);
        for (int i = 0; i < n; ++i) {
            const float mix = subMix_.getNextValue();
            const float trim = trimGain_.getNextValue();
            const float wet = advancedWet_.getNextValue();
            for (int c = 0; c < channels; ++c) {
                const float sum = trim * (io[c][i] + mix * sub[c][i]);
                io[c][i] = wet == 0.0f ? dry[c][i] : dry[c][i] + wet * (sum - dry[c][i]);
            }
        }
    }
}

void ChugShaper::processMain(juce::AudioBuffer<float>& buffer, float amount01, bool stereoLink) {
    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    const float targetMix = std::clamp(amount01, 0.0f, 1.0f);
    // After prepare/reset there is no previous knob value to glide from: without this
    // the first attack after transport start was cut up to 1 dB less for ~20 ms (TC-07).
    const bool advanced = topology_ == Topology::Advanced;
    if (snapMix_) {
        snapMix_ = false;
        smoothedMix_ = targetMix;
        wetBlend_ = targetMix > 1e-4f ? 1.0f : 0.0f;
    }

    // Legacy at 0 % is bit-exact dry. Both topologies keep their detectors and
    // filters running (TC-07): a cold detector took a held note for a new attack.
    float* chPtrs[2] = {
        buffer.getWritePointer(0),
        numCh > 1 ? buffer.getWritePointer(1) : nullptr
    };

    const bool linkStereo = (numCh > 1) && stereoLink;
    float blockActivity = 0.0f;
    constexpr float kDbToLog = 0.11512925465f;   // ln(10) / 20

    for (int i = 0; i < numSamples; ++i) {
        smoothedMix_ += mixSmoothCoeff_ * (targetMix - smoothedMix_);
        // The crossover path has an allpass phase (as in the reference), so it is faded
        // against dry only when the knob leaves or reaches 0 %, never at a static position.
        const bool wantWet = targetMix > 1e-4f;
        wetBlend_ = wantWet ? std::min(1.0f, wetBlend_ + wetStep_) : std::max(0.0f, wetBlend_ - wetStep_);
        const bool passThrough = !wantWet && wetBlend_ <= 0.0f && smoothedMix_ < 1e-4f;
        if (passThrough)
            smoothedMix_ = 0.0f;
        if (advanced) {
            const float hpfG = lowCutG_.getNextValue();
            const float bandG = focusG_.getNextValue();
            const float bandK = focusK_.getNextValue();
            for (auto& st : state_) {
                st.advancedHpf.k = 1.41421356237f;
                st.advancedHpf.setGFast(hpfG);
                st.focus.k = bandK;
                st.focus.setGFast(bandG);
            }
        } else {
            updateTightHpf(smoothedMix_);
        }
        updateDucker(smoothedMix_);

        float strength[2] = {0.0f, 0.0f};
        for (int ch = 0; ch < numCh; ++ch) {
            auto& st = state_[static_cast<size_t>(ch)];
            const float x = chPtrs[ch][i];
            // Detector: 2nd-order high-pass, instant-attack fast envelope vs slow envelope.
            const float h1 = x - st.detA.lp(x, detG_);
            const float h2 = h1 - st.detB.lp(h1, detG_);
            const float a = std::abs(h2);
            st.envFast = a > st.envFast ? a : st.envFast + fastRel_ * (a - st.envFast);
            st.envSlow += (a > st.envSlow ? slowAtk_ : slowRel_) * (a - st.envSlow);
            const float ratioDb = 20.0f * std::log10((st.envFast + kRatioEps) / (st.envSlow + kRatioEps));
            const float absDb = 20.0f * std::log10(st.envFast + 1e-12f);
            const float r = std::clamp((ratioDb - kRatioThrDb) / kRatioRangeDb, 0.0f, 1.0f);
            const float g = std::clamp((absDb - kAbsThrDb) / kAbsRangeDb, 0.0f, 1.0f);
            strength[ch] = r * g;
        }

        for (int ch = 0; ch < numCh; ++ch) {
            auto& st = state_[static_cast<size_t>(ch)];
            const float s = linkStereo ? std::max(strength[0], strength[1]) : strength[ch];
            st.trigger = std::max(s, st.trigger - releaseStep_);
            const float target = depthDb_ * st.trigger;
            st.cutDb += (target > st.cutDb ? cutAtk_ : cutRel_) * (target - st.cutDb);
            const float gainTarget = std::exp(-kDbToLog * st.cutDb);
            st.lowGain = gainTarget < st.lowGain ? st.lowGain + gainAtk_ * (gainTarget - st.lowGain) : gainTarget;
            const float lowGain = st.lowGain;

            const float dry = chPtrs[ch][i];
            if (advanced) {
                const float filtered = st.advancedHpf.processHPF(dry);
                const float band = st.focus.processNormalizedBand(filtered);
                // Subtract a normalized band-pass once: at Focus the static
                // gain is lowGain, and outside the band it approaches unity.
                chPtrs[ch][i] = filtered - (1.0f - lowGain) * band;
            } else {
                const float hp = st.tightHpf.processHPF(dry);
                const float u = dry + hpfBlend_ * (hp - dry);
                const float lpA = st.xoA.lp(u, xoG_);
                const float low = st.xoB.lp(lpA, xoG_);
                const float h = u - lpA;
                const float high = h - st.xoC.lp(h, xoG_);
                const float wet = lowGain * low - high;
                if (!passThrough)
                    chPtrs[ch][i] = dry + wetBlend_ * (wet - dry);
            }

            const float activity = advanced ? advancedWet_.getCurrentValue() * std::min(1.0f, st.cutDb / kAdvancedMaxCutDb)
                                            : std::min(1.0f, st.cutDb / 24.0f);
            blockActivity = std::max(blockActivity, activity);
        }
    }

    lastActivity_ = (blockActivity > lastActivity_)
                        ? (0.5f * lastActivity_ + 0.5f * blockActivity)
                        : (0.85f * lastActivity_ + 0.15f * blockActivity);
}

} // namespace buzzrig
