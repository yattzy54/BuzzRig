#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>

#include "ChugLimits.h"
#include "ChugSubVoice.h"
#include "PitchStage.h"

namespace buzzrig {

// 1b. Zero-Latency Continuous CHUG Tightener (TC-09: crossover low-band ducker)
//
// Measured on Thall Amp 1.1.2 (Tighten Chug, Frequency 0.5) in TC-09: for any knob
// position above 0 the output is G(t)*LP2(x) - HP2(x) with a Linkwitz-Riley 2nd-order
// crossover at 226 Hz. With G = 1 this is a 1st-order allpass (|H| = 1); with G < 1 the
// magnitude is (G + x^2)/(1 + x^2), x = f/226, with no notch and a phase that does not
// depend on G. G is driven by a transient detector (fast/slow envelope ratio of the
// band above ~840 Hz with an absolute floor): a peak-held trigger strength releases
// linearly, depth and release time grow with the knob.
class ChugShaper {
public:
    enum class Topology { Legacy, Advanced };
    struct AdvancedParameters {
        float lowCutHz = 85.0f;
        float focusHz = 145.0f;
        float trimDb = 0.0f;
        bool wide = false;
        bool bypass = false;
        float subMix01 = 0.0f;
    };

    // Host-facing values of the Chug module card (ids chug, low_cut, focus_freq, out_trim, mode, bypass, sub_mix),
    // in the card's physical units. BuzzRig (chugAdv_*) and the satellite both call processModule() with them,
    // so the Advanced path exists once.
    struct ModuleValues {
        float chugPct = 50.0f;
        float lowCutHz = 85.0f;
        float focusHz = 145.0f;
        float trimDb = 0.0f;
        int mode = 0;               // 0 = Tight (Q 1.4), 1 = Wide (Q 0.7)
        bool bypass = false;
        float subMixPct = 0.0f;
    };
    static AdvancedParameters toAdvanced(const ModuleValues& v) noexcept {
        return {v.lowCutHz, v.focusHz, v.trimDb, v.mode != 0, v.bypass,
                std::min(v.subMixPct, kChugSubMixMaxPct) * 0.01f};   // R8: the only audio ceiling
    }
    // Advanced topology only: applies the card values and processes the block in place.
    void processModule(juce::AudioBuffer<float>& buffer, const ModuleValues& values, bool stereoLink = true) {
        advanced_ = toAdvanced(values);
        process(buffer, values.chugPct * 0.01f, stereoLink);
    }

    // Select topology when preparing the graph, with transport stopped.
    void prepare(double sampleRate, Topology topology = Topology::Legacy);
    // Advanced only (04-chug-switch). Off: the octave voice, nearly all of the CPU, is skipped and counts as silence, while
    // filters, detector and delays keep running, so an engine kept ready for a switch costs little. On again: from reset.
    void setSubVoiceEnabled(bool enabled) {
        if (enabled && !subVoiceEnabled_)
            subVoice_.reset();
        subVoiceEnabled_ = enabled;
    }
    // Audio-thread parameter snapshot; continuously smoothed in Advanced.
    void setAdvancedParameters(AdvancedParameters parameters) noexcept { advanced_ = parameters; }
    int latencySamples() const noexcept { return topology_ == Topology::Advanced ? subVoice_.getLatencySamples() : 0; }
    void reset();
    void process(juce::AudioBuffer<float>& buffer, float amount01, bool stereoLink = true);
    float getActivity() const noexcept { return lastActivity_; }

private:
    struct TptSvf {
        float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        float ic1eq = 0.0f, ic2eq = 0.0f;

        void reset() noexcept { ic1eq = ic2eq = 0.0f; }
        void setStandard(double sampleRate, double cutoffHz, double q) noexcept;
        // Retune keeping the state (TPT is safe to modulate); g = tan(pi * fc / sr).
        inline void setGFast(float newG) noexcept {
            g = newG;
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }
        inline float processNormalizedBand(float v0) noexcept {
            const float v3 = v0 - ic2eq;
            const float v1 = a1 * ic1eq + a2 * v3;
            const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0f * v1 - ic1eq;
            ic2eq = 2.0f * v2 - ic2eq;
            return k * v1;
        }
        inline float processHPF(float v0) noexcept {
            const float v3 = v0 - ic2eq;
            const float v1 = a1 * ic1eq + a2 * v3;
            const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0f * v1 - ic1eq;
            ic2eq = 2.0f * v2 - ic2eq;
            return v0 - k * v1 - v2;
        }
    };

    // TPT one-pole low-pass (= bilinear); the matching high-pass is x - lp.
    struct OnePole {
        float s = 0.0f;
        inline float lp(float x, float G) noexcept {
            const float v = (x - s) * G;
            const float y = v + s;
            s = y + v;
            return y;
        }
    };

    struct ChannelState {
        TptSvf tightHpf;            // audio HPF, retuned 2..20 Hz by the knob (TC-07)
        TptSvf advancedHpf, focus;
        OnePole xoA, xoB, xoC;      // LR2 crossover: LP2 = B(A(x)), HP2 = h - C(h), h = x - A(x)
        OnePole detA, detB;         // 2nd-order detector high-pass (two 1st-order stages)
        float envFast = 0.0f, envSlow = 0.0f;
        float trigger = 0.0f;       // peak-held strength 0..1, linear release
        float cutDb = 0.0f;         // smoothed gain reduction of the low band, dB (>= 0)
        float lowGain = 1.0f;       // linear low-band gain, attack-smoothed against modulation clicks

        void reset() noexcept {
            tightHpf.reset();
            advancedHpf.reset();
            focus.reset();
            xoA = xoB = xoC = detA = detB = OnePole{};
            envFast = envSlow = trigger = cutDb = 0.0f;
            lowGain = 1.0f;
        }
    };

    Topology topology_ = Topology::Legacy;
    AdvancedParameters advanced_;
    juce::SmoothedValue<float> lowCutG_, focusG_, focusK_, trimGain_, advancedWet_, subMix_;
    ChugSubVoice subVoice_;
    bool subVoiceEnabled_ = true;
    FixedDelay mainDelay_, dryDelay_;
    static constexpr int kChunk = 256;
    std::array<std::array<float, kChunk>, 2> subBuffer_{}, dryBuffer_{};
    void processMain(juce::AudioBuffer<float>& buffer, float amount01, bool stereoLink);
    void updateAdvancedTargets(bool snap) noexcept;
    // Starting musical range for the localized dynamic band in Advanced.
    static constexpr float kAdvancedMaxCutDb = 12.0f;

    double sampleRate_ = 48000.0;
    std::array<ChannelState, 2> state_;
    float smoothedMix_ = 0.0f;
    float mixSmoothCoeff_ = 0.002f;
    // TC-07: the knob retunes the 20 Hz HPF instead of a parallel dry/HPF mix, which
    // dipped intermediate positions below both ends (-2 dB at 20 Hz). Below
    // kHpfBlendEnd the HPF stays at kHpfMinHz and is crossfaded with dry.
    static constexpr float kHpfMinHz = 2.0f, kHpfMaxHz = 20.0f, kHpfBlendEnd = 0.1f;
    float hpfMixApplied_ = -1.0f;
    bool snapMix_ = true;  // first block after reset() starts at the knob value (TC-07)
    float hpfBlend_ = 0.0f;
    void updateTightHpf(float mix) noexcept;
    void updateDucker(float mix) noexcept;

    // TC-09 tuning (fitted to Thall onset windows, see docs/archive/fixes/tc09-attack-lows.md).
    static constexpr double kXoverHz = 226.0;
    static constexpr double kDetHz = 837.4;
    static constexpr double kFastRelSec = 0.003785, kSlowAtkSec = 0.003501, kSlowRelSec = 0.018962;
    static constexpr float kRatioThrDb = 9.2705f, kRatioRangeDb = 5.6669f, kRatioEps = 3.858e-5f;
    static constexpr float kAbsThrDb = -63.607f, kAbsRangeDb = 9.8171f;
    static constexpr float kDepthDbPerPct = 0.79806f;
    static constexpr double kReleaseBaseSec = 0.0225155, kReleasePctScale = 44.6636;
    static constexpr double kCutAtkSec = 0.0002, kCutRelSec = 0.0113374;
    static constexpr double kGainAtkSec = 0.0015;  // linear G fall: 0.2 ms gave +20 dB clicks at 1-5 kHz
    static constexpr double kWetFadeSec = 0.020;  // dry <-> crossover path when leaving/reaching 0 %

    float xoG_ = 0.0f, detG_ = 0.0f;
    float fastRel_ = 0.0f, slowAtk_ = 0.0f, slowRel_ = 0.0f;
    float cutAtk_ = 0.0f, cutRel_ = 0.0f, gainAtk_ = 0.0f;
    float duckMixApplied_ = -1.0f, depthDb_ = 0.0f, releaseStep_ = 1.0f;
    float wetBlend_ = 0.0f, wetStep_ = 0.0f;
    float lastActivity_ = 0.0f;
};

} // namespace buzzrig
