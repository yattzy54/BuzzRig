// TransposeModule — Transpose DSP of the satellite (v3 stage 09) on polypitch_dsp + PitchStage.
//
// The engines and PitchStage are shared with BuzzRig. The orchestration around them (engine settings, warm-up and
// fade times, Live<->HQ crossfade) currently lives inline in BuzzRigProcessor::processBlock; this class restates it so
// that a shell can use it without the processor. tests/buzzrig_transpose_parity_test.cpp holds the two bit-identical
// for integer semitones, 0 cents, Mix 100 %. BuzzRig can later switch to this class.
// On top of BuzzRig: fractional semitones / cents, Step rounding, Mix and Bypass against a dry signal delayed by the
// latency of the current quality.
//
// prepare() allocates; process() does not.
#pragma once

#include "buzzrig/dsp/PitchStage.h"
#include "dsp/PolyPitchEngine.h"
#include "dsp/SplicePitchEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace buzzrig {

class TransposeModule {
public:
    struct Values {
        float semitones = 0.0f;   // -12..+12
        float cents = 0.0f;       // -50..+50
        float mixPct = 100.0f;    // 0..100, linear
        bool step = false;        // round semitones before adding cents
        bool bypass = false;
        bool hq = false;          // false = Live (Splice), true = HQ (PolyPitch Ultra)
    };

    static constexpr float kFormantPreserveHq = 0.35f;    // as BuzzRig
    static constexpr float kTransientPreserveHq = 0.88f;  // as BuzzRig

    // Semitone part after the Smooth/Step law, without cents.
    static float steppedSemitones(const Values& v) noexcept { return v.step ? std::round(v.semitones) : v.semitones; }
    static float shiftSemitones(const Values& v) noexcept { return steppedSemitones(v) + v.cents * 0.01f; }

    void prepare(double sampleRate, int maxBlock) {
        maxBlock_ = std::max(64, maxBlock);
        live_.prepare(sampleRate, 2);
        hq_.prepare(sampleRate, 2, polypitch::QualityMode::Ultra);
        const int spliceWarmup = static_cast<int>(std::lround(0.008 * sampleRate));
        const int hqWarmup = static_cast<int>(std::lround(0.09 * sampleRate));
        fade_ = std::max(1, static_cast<int>(std::lround(0.010 * sampleRate)));
        liveStage_.prepare(live_.getLatencySamples(), maxBlock_, spliceWarmup, fade_,
                           PitchStage<polypitch::SplicePitchEngine>::OffOutput::DelayedDry);
        hqStage_.prepare(hq_.getLatencySamples(), maxBlock_, hqWarmup, fade_,
                         PitchStage<polypitch::PolyPitchEngine>::OffOutput::DelayedDry);
        dryLive_.prepare(live_.getLatencySamples(), maxBlock_);
        dryHq_.prepare(hq_.getLatencySamples(), maxBlock_);
        for (auto* set : {&in_, &dryA_, &dryB_, &xfade_})
            for (auto& b : *set) b.assign(static_cast<size_t>(maxBlock_), 0.0f);
        blend_.assign(static_cast<size_t>(maxBlock_), 0.0f);
        reset();
    }

    void reset() noexcept {
        live_.reset();
        hq_.reset();
        liveStage_.reset();
        liveStage_.setEnabledImmediately(true);
        hqStage_.reset();
        hqStage_.setEnabledImmediately(true);
        dryLive_.reset();
        dryHq_.reset();
        snap_ = true;
    }

    int latencySamples(bool hq) const noexcept { return hq ? hq_.getLatencySamples() : live_.getLatencySamples(); }

    // In place, 1 or 2 channels.
    void process(float* const* io, int numCh, int numSamples, const Values& v) noexcept {
        numCh = std::clamp(numCh, 1, 2);
        const float hqTarget = v.hq ? 1.0f : 0.0f;
        const float wetTarget = v.bypass ? 0.0f : std::clamp(v.mixPct * 0.01f, 0.0f, 1.0f);
        if (snap_) {   // first block after prepare/reset: no fade from a stale setting
            hqBlend_ = hqTarget;
            wet_ = wetTarget;
            snap_ = false;
        }
        for (int pos = 0; pos < numSamples; pos += maxBlock_) {
            float* chunk[2] = {io[0] + pos, io[numCh - 1] + pos};
            processChunk(chunk, numCh, std::min(maxBlock_, numSamples - pos), v, hqTarget, wetTarget);
        }
    }

private:
    void processChunk(float* const* io, int numCh, int n, const Values& v, float hqTarget, float wetTarget) noexcept {
        const float* inP[2];
        float* aP[2];
        float* bP[2];
        for (int c = 0; c < numCh; ++c) {
            const auto s = static_cast<size_t>(c);
            std::copy(io[c], io[c] + n, in_[s].data());
            inP[c] = in_[s].data();
            aP[c] = dryA_[s].data();
            bP[c] = dryB_[s].data();
        }
        dryLive_.process(inP, aP, numCh, n);   // both lines always fed: a quality change has no hole
        dryHq_.process(inP, bP, numCh, n);

        const float total = shiftSemitones(v);
        const bool active = std::abs(total) > 0.0005f;   // 0.05 ct
        auto configureLive = [&] {
            live_.setSemitones(total);
            live_.setMix(1.0f);
        };
        auto configureHq = [&] {
            polypitch::EngineParams p;
            p.semitones = steppedSemitones(v);
            p.fineCents = v.cents;
            p.mix = 1.0f;
            p.formantPreserve = kFormantPreserveHq;
            p.transientPreserve = kTransientPreserveHq;
            p.chugMode = false;
            p.stereoLink = true;
            p.mode = polypitch::QualityMode::Ultra;
            hq_.setParams(p);
        };

        if (!v.hq && hqBlend_ <= 0.0f) {
            configureLive();
            liveStage_.process(live_, io, numCh, n, true, active);
            std::fill(blend_.begin(), blend_.begin() + n, 0.0f);
        } else if (v.hq && hqBlend_ >= 1.0f) {
            configureHq();
            hqStage_.process(hq_, io, numCh, n, true, active);
            std::fill(blend_.begin(), blend_.begin() + n, 1.0f);
        } else {
            if (hqBlend_ <= 0.0f && v.hq) {
                hqStage_.reset();
                hqStage_.setEnabledImmediately(true);
            } else if (hqBlend_ >= 1.0f && !v.hq) {
                liveStage_.reset();
                liveStage_.setEnabledImmediately(true);
            }
            configureLive();
            configureHq();
            float* hqP[2] = {xfade_[0].data(), xfade_[1].data()};
            for (int c = 0; c < numCh; ++c)
                std::copy(io[c], io[c] + n, hqP[c]);
            liveStage_.process(live_, io, numCh, n, true, active);
            hqStage_.process(hq_, hqP, numCh, n, true, active);
            const float step = 1.0f / static_cast<float>(fade_);
            for (int i = 0; i < n; ++i) {
                if (hqBlend_ != hqTarget)
                    hqBlend_ = (hqBlend_ < hqTarget) ? std::min(hqTarget, hqBlend_ + step)
                                                     : std::max(hqTarget, hqBlend_ - step);
                const float b = hqBlend_;
                blend_[static_cast<size_t>(i)] = b;
                for (int c = 0; c < numCh; ++c)
                    io[c][i] = (1.0f - b) * io[c][i] + b * hqP[c][i];
            }
        }

        // Mix / bypass. At 100 % wet the stage output is left untouched.
        const float step = 1.0f / static_cast<float>(fade_);
        for (int i = 0; i < n; ++i) {
            if (wet_ != wetTarget)
                wet_ = (wet_ < wetTarget) ? std::min(wetTarget, wet_ + step) : std::max(wetTarget, wet_ - step);
            if (wet_ >= 1.0f)
                continue;
            const float b = blend_[static_cast<size_t>(i)];
            for (int c = 0; c < numCh; ++c) {
                const auto s = static_cast<size_t>(c);
                const float dry = (1.0f - b) * dryA_[s][static_cast<size_t>(i)] + b * dryB_[s][static_cast<size_t>(i)];
                io[c][i] = (1.0f - wet_) * dry + wet_ * io[c][i];
            }
        }
    }

    polypitch::SplicePitchEngine live_;
    polypitch::PolyPitchEngine hq_;
    PitchStage<polypitch::SplicePitchEngine> liveStage_;
    PitchStage<polypitch::PolyPitchEngine> hqStage_;
    FixedDelay dryLive_, dryHq_;
    std::array<std::vector<float>, 2> in_, dryA_, dryB_, xfade_;
    std::vector<float> blend_;
    int maxBlock_ = 512, fade_ = 480;
    float hqBlend_ = 0.0f, wet_ = 1.0f;
    bool snap_ = true;
};

} // namespace buzzrig
