#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace buzzrig {

// Fixed integer delay for up to 2 channels. Allocation only in prepare().
class FixedDelay {
public:
    void prepare(int delaySamples, int maxBlock) {
        delay_ = std::max(0, delaySamples);
        int size = 1;
        while (size < delay_ + maxBlock + 1) size <<= 1;
        mask_ = size - 1;
        for (auto& r : ring_) r.assign(static_cast<size_t>(size), 0.0f);
        reset();
    }
    void reset() {
        for (auto& r : ring_) std::fill(r.begin(), r.end(), 0.0f);
        write_ = 0;
    }
    int getDelay() const noexcept { return delay_; }

    // in and out may alias.
    void process(const float* const* in, float* const* out, int numCh, int n) noexcept {
        for (int i = 0; i < n; ++i) {
            const int w = (write_ + i) & mask_;
            const int r = (write_ + i - delay_) & mask_;
            for (int c = 0; c < numCh; ++c) {
                auto& ring = ring_[static_cast<size_t>(c)];
                ring[static_cast<size_t>(w)] = in[c][i];
                out[c][i] = ring[static_cast<size_t>(r)];
            }
        }
        write_ = (write_ + n) & mask_;
    }

private:
    std::array<std::vector<float>, 2> ring_;
    int delay_ = 0, mask_ = 0, write_ = 0;
};

/**
 * Latency-aligned pitch stage around a pitch engine (PolyPitchEngine, SplicePitchEngine, ...).
 *
 * - While the stage is enabled its output is always delayed by exactly the engine latency,
 *   whether the engine is active or not (e.g. Transpose at 0 st, WOW pedal at heel), so
 *   switching intervals never moves the audio in time and the latency reported to the host
 *   stays constant.
 * - Activating the engine: reset, warm up for `warmup` samples while the delayed dry signal
 *   (or silence) is still output, then an equal-power crossfade into the engine output.
 *   Deactivating: crossfade back, then the engine stops (no CPU when idle).
 * - Enabling/disabling the whole stage (pedal footswitch) crossfades between the undelayed
 *   input and the stage output; the delay line is fed all the time so no dropout occurs.
 * - keepEngineWarm(): the engine also runs while its output is not wanted, so that a later activation is only a
 *   crossfade (no 90 ms of unshifted signal before an HQ shift). startWithEngine(): the first block after a reset goes
 *   to the engine at once, the dry signal is not played while its history fills.
 * Real-time safe: blocks larger than maxBlock are processed in chunks.
 */
template <class Engine>
class PitchStage {
public:
    enum class OffOutput { DelayedDry, Silence };

    void prepare(int latencySamples, int maxBlock, int warmupSamples, int fadeSamples, OffOutput off) {
        maxBlock_ = std::max(16, maxBlock);
        warmup_ = std::max(0, warmupSamples);
        fade_ = std::max(1, fadeSamples);
        off_ = off;
        dry_.prepare(latencySamples, maxBlock_);
        for (auto& b : in_) b.assign(static_cast<size_t>(maxBlock_), 0.0f);
        for (auto& b : wet_) b.assign(static_cast<size_t>(maxBlock_), 0.0f);
        for (auto& b : del_) b.assign(static_cast<size_t>(maxBlock_), 0.0f);
        reset();
    }

    void reset() {
        dry_.reset();
        state_ = State::Off;
        counter_ = 0;
        enableGain_ = 0.0f;
        fed_ = engineFed_ = 0;
        engineStale_ = true;
        startWithEngine_ = false;
    }

    void keepEngineWarm(bool keep) noexcept { keepWarm_ = keep; }
    // For the stage that is heard right after prepare/reset: see the class comment.
    void startWithEngine() noexcept { startWithEngine_ = true; }

    // Samples still to be processed until the output is that of a settled stage: the delay line is filled and, with
    // `active`, the engine is warm and fully faded in.
    int samplesUntilSettled(bool active) const noexcept {
        const int fill = std::max(0, dry_.getDelay() - fed_);
        const int cold = std::max(0, warmup_ - (engineStale_ ? 0 : engineFed_));
        int engine = 0;
        switch (state_) {
            case State::Off:     engine = active ? (keepWarm_ ? cold : warmup_) + fade_ : (keepWarm_ ? cold : 0); break;
            case State::Warming: engine = active ? counter_ + fade_ : 0; break;
            case State::FadeIn:  engine = active ? fade_ - counter_ : counter_; break;
            case State::On:      engine = active ? 0 : fade_; break;
            case State::FadeOut: engine = active ? counter_ : fade_ - counter_; break;
        }
        return std::max(fill, engine);
    }

    // Drops the audio of the stage and of its engine but goes on where it is: a running engine starts from silence, with no
    // dry signal in its place. An engine that is not running is reset when it is started.
    void forget(Engine& engine) {
        dry_.reset();
        fed_ = 0;
        if (state_ != State::Off || (keepWarm_ && !engineStale_)) {
            engine.reset();
            engineFed_ = 0;
        }
    }

    // Start already enabled/disabled without the initial fade (call after prepare/reset).
    void setEnabledImmediately(bool enabled) noexcept { enableGain_ = enabled ? 1.0f : 0.0f; }

    int getLatencySamples() const noexcept { return dry_.getDelay(); }
    bool isEngineRunning() const noexcept { return state_ != State::Off; }

    // In place. `enabled` = stage in the signal path; `active` = engine output wanted.
    void process(Engine& engine, float* const* io, int numCh, int numSamples, bool enabled, bool active) noexcept {
        numCh = std::clamp(numCh, 1, 2);
        for (int pos = 0; pos < numSamples; pos += maxBlock_) {
            const int n = std::min(maxBlock_, numSamples - pos);
            float* chunk[2] = {io[0] + pos, numCh > 1 ? io[1] + pos : nullptr};
            processChunk(engine, chunk, numCh, n, enabled, active && enabled);
        }
    }

private:
    enum class State { Off, Warming, FadeIn, On, FadeOut };

    void processChunk(Engine& engine, float* const* io, int numCh, int n, bool enabled, bool active) noexcept {
        if (keepWarm_ && engineStale_)
            resetEngine(engine);
        // State transitions at chunk start
        switch (state_) {
            case State::Off:
                if (!active) break;
                if (!keepWarm_)
                    resetEngine(engine);
                if (startWithEngine_) {
                    state_ = State::On;
                    engineFed_ = warmup_;
                } else if (keepWarm_ && engineFed_ >= warmup_) {
                    state_ = State::FadeIn;
                    counter_ = 0;
                } else {
                    state_ = State::Warming;
                    counter_ = warmup_ - engineFed_;
                }
                break;
            case State::Warming:
                if (!active) state_ = State::Off;
                break;
            case State::FadeIn:
                if (!active) { state_ = State::FadeOut; counter_ = fade_ - counter_; }
                break;
            case State::On:
                if (!active) { state_ = State::FadeOut; counter_ = 0; }
                break;
            case State::FadeOut:
                if (active) { state_ = State::FadeIn; counter_ = fade_ - counter_; }
                break;
        }

        if (startWithEngine_ && keepWarm_ && !active)
            engineFed_ = warmup_; // the engine and the signal start together: nothing older to wait for
        startWithEngine_ = false;

        const float* inP[2];
        float* delP[2];
        float* wetP[2];
        for (int c = 0; c < numCh; ++c) {
            std::copy(io[c], io[c] + n, in_[static_cast<size_t>(c)].data());
            inP[c] = in_[static_cast<size_t>(c)].data();
            delP[c] = del_[static_cast<size_t>(c)].data();
            wetP[c] = wet_[static_cast<size_t>(c)].data();
        }
        dry_.process(inP, delP, numCh, n);
        fed_ = std::min(dry_.getDelay(), fed_ + n);
        if (state_ != State::Off || keepWarm_) {
            engine.process(inP, wetP, numCh, n);
            engineFed_ = std::min(warmup_, engineFed_ + n);
        }

        const float offGain = (off_ == OffOutput::DelayedDry) ? 1.0f : 0.0f;
        const float enableTarget = enabled ? 1.0f : 0.0f;
        const float enableStep = 1.0f / static_cast<float>(fade_);
        constexpr float kHalfPi = 1.57079632679f;

        for (int i = 0; i < n; ++i) {
            float gw = 0.0f;
            switch (state_) {
                case State::Off: break;
                case State::Warming:
                    if (--counter_ <= 0) { state_ = State::FadeIn; counter_ = 0; }
                    break;
                case State::FadeIn:
                    gw = static_cast<float>(counter_) / static_cast<float>(fade_);
                    if (++counter_ >= fade_) state_ = State::On;
                    break;
                case State::On: gw = 1.0f; break;
                case State::FadeOut:
                    gw = 1.0f - static_cast<float>(counter_) / static_cast<float>(fade_);
                    if (++counter_ >= fade_) state_ = State::Off;
                    break;
            }
            // Equal-power between dry/silence and the (uncorrelated) shifted signal
            const float a = std::sin(kHalfPi * gw);
            const float b = std::cos(kHalfPi * gw) * offGain;

            if (enableGain_ != enableTarget)
                enableGain_ = (enableGain_ < enableTarget) ? std::min(enableTarget, enableGain_ + enableStep)
                                                           : std::max(enableTarget, enableGain_ - enableStep);
            const float e = enableGain_;
            for (int c = 0; c < numCh; ++c) {
                const float stageOut = a * wet_[static_cast<size_t>(c)][static_cast<size_t>(i)]
                                     + b * del_[static_cast<size_t>(c)][static_cast<size_t>(i)];
                io[c][i] = e * stageOut + (1.0f - e) * in_[static_cast<size_t>(c)][static_cast<size_t>(i)];
            }
        }
    }

    void resetEngine(Engine& engine) noexcept {
        engine.reset();
        engineStale_ = false;
        engineFed_ = 0;
    }

    FixedDelay dry_;
    std::array<std::vector<float>, 2> in_, wet_, del_;
    int maxBlock_ = 512, warmup_ = 0, fade_ = 480;
    OffOutput off_ = OffOutput::DelayedDry;
    State state_ = State::Off;
    int counter_ = 0;
    float enableGain_ = 0.0f;
    int fed_ = 0, engineFed_ = 0; // samples since the reset, capped at the delay and at warmup_
    bool keepWarm_ = false, engineStale_ = true, startWithEngine_ = false;
};

/**
 * Hand-over between two PitchStages of different latency (Transpose Live <-> HQ).
 * The incoming stage is started first and runs unheard until it is settled (delay line filled, engine warm and faded
 * in); only then the output is crossfaded to it. So there is no hole and no return of the unshifted signal. heardHq()
 * changes when a crossfade ends: the latency of the audible signal, the one to report to the host, goes with it.
 */
class QualityHandover {
public:
    void snap(bool hq) noexcept {
        blend_ = hq ? 1.0f : 0.0f;
        heardHq_ = hq;
        liveRuns_ = !hq;
        hqRuns_ = hq;
    }
    bool heardHq() const noexcept { return heardHq_; }

    // Which stages have to run for this chunk; one that was idle is restarted from scratch.
    template <class Live, class Hq>
    void begin(Live& live, Hq& hq, bool wantHq) noexcept {
        const bool liveRuns = blend_ < 1.0f || !wantHq;
        const bool hqRuns = blend_ > 0.0f || wantHq;
        if (liveRuns && !liveRuns_) { live.reset(); live.setEnabledImmediately(true); }
        if (hqRuns && !hqRuns_) { hq.reset(); hq.setEnabledImmediately(true); }
        liveRuns_ = liveRuns;
        hqRuns_ = hqRuns;
    }
    bool liveRuns() const noexcept { return liveRuns_; }
    bool hqRuns() const noexcept { return hqRuns_; }

    // Both stages have run: mixes `hq` into `io`. `hold` = samplesUntilSettled() of the wanted stage, asked before it
    // ran. `blend` (optional) receives the HQ share of every sample.
    void mix(float* const* io, const float* const* hq, int numCh, int n, bool wantHq, int hold, float step,
             float* blend = nullptr) noexcept {
        const float target = wantHq ? 1.0f : 0.0f;
        for (int i = 0; i < n; ++i) {
            if (i >= hold && blend_ != target)
                blend_ = (blend_ < target) ? std::min(target, blend_ + step) : std::max(target, blend_ - step);
            const float b = blend_;
            if (b <= 0.0f) heardHq_ = false;
            if (b >= 1.0f) heardHq_ = true;
            if (blend != nullptr) blend[i] = b;
            for (int c = 0; c < numCh; ++c)
                io[c][i] = (1.0f - b) * io[c][i] + b * hq[c][i];
        }
    }

private:
    float blend_ = 0.0f;
    bool heardHq_ = false, liveRuns_ = true, hqRuns_ = false;
};

} // namespace buzzrig
