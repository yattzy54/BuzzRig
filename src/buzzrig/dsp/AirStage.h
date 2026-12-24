#pragma once

#include "buzzrig/dsp/AirBlock.h"

namespace buzzrig {

// Air Mix inside BuzzRig (25-air): the AirBlock core with the calls the processor makes, in the order of SUB.
// Audio thread only, except prepare(). In every host block:
//   begin()    before the gate: true = AIR runs in this block, so the gate has to give its gains, also when SUB is off;
//   capture()  after Transpose, with the alignment and the gate gains of SUB;
//   mix()      after the Cab, before the Doubler.
// Off (0 % or the PITCH section off): 15 ms fade, then nothing runs and the buffer is not touched.
class AirStage {
public:
    // cutoffHz is for evaluation only (300/400/600 Hz).
    void prepare(double sampleRate, int maxBlock, double cutoffHz = AirBlock::kCutoffHz) {
        core_.setParameters({});
        core_.prepare(sampleRate, maxBlock, cutoffHz);
        runs_ = false;
    }
    void reset() noexcept {
        core_.reset();
        runs_ = false;
    }
    // Tuner mute: drops the audio; AIR fades in again after it.
    void forget() noexcept {
        core_.setParameters({});
        reset();
    }

    // airMix: 0..100 %. snap: first block after prepare, on at once as the other effects.
    bool begin(float airMix, bool sectionOn, bool snap) noexcept {
        const bool on = airMix > 0.0f && sectionOn;
        core_.setParameters({on, airMix});
        if (snap && on) core_.reset();
        return runs_ = on || core_.isRunning();
    }
    // mainLatency: delay from here to mix(). gateLatency: delay from the gate detector to here (Transpose).
    void capture(const float* const* in, int numCh, int n, int mainLatency, int gateLatency, const float* gateGain) noexcept {
        if (! runs_) return;
        core_.setAlignment(mainLatency, gateLatency);
        core_.capture(in, numCh, n, gateGain);
    }
    void mix(float* const* out, int numCh, int n) noexcept {
        if (runs_) core_.mix(out, numCh, n);
    }

    bool runs() const noexcept { return runs_; }
    int maxCaptureSamples() const noexcept { return core_.maxCaptureSamples(); } // longest block that gets gate gains
    static constexpr int latencySamples() noexcept { return AirBlock::latencySamples(); }
    static constexpr double tailSeconds() noexcept { return 0.044; } // R37

private:
    AirBlock core_;
    bool runs_ = false;
};

} // namespace buzzrig
