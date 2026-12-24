#pragma once

#include <atomic>
#include <cmath>

#include "buzzrig/dsp/SpectralFreeze.h"

namespace buzzrig {

// SpectralFreeze in the rig (25-freeze, CHORD HOLD): one stereo instance after the Cab, in front of Tremolo, Delay and Reverb (R26).
// Adds to the core what depends on a host; the sound is the core's, bit for bit.
//
//  - Call process() for every block, also while the module is off: the core then only records what is played (the buffer is
//    not touched), so that a press right after switching on finds the chord.
//  - Stop: when the transport goes from playing to stopped, the held sound is let go with the set Release. Without a running
//    transport (live playing) nothing is let go. The switch stays where it is and has to be pressed again.
//  - reset(): silence at once, nothing old comes back. A Hold that stays pressed, or comes pressed with a project, a preset
//    or a side of the rig, is silent until it is pressed again: the held sound is not part of a project.
//  - Parameters are read once per block, so a press takes effect at the start of the next block.
//  - Latency 0. The held sound begins onsetDelaySamples() after the press (18..20 ms), then the Attack.
class SpectralFreezeStage {
public:
    struct Params {
        bool on = false, hold = false;
        float levelPercent = 50.0f, attackMs = 50.0f, releaseMs = 500.0f;
    };

    // get(id) returns the raw value of "<prefix>id". Times have a step of 1, but the skewed range leaves them a few ULP off.
    template <typename Get>
    static Params read(Get&& get) {
        return {get("on") >= 0.5f, get("hold") >= 0.5f, get("level"), std::round(get("attack")), std::round(get("release"))};
    }

    void prepare(double sampleRate) { // allocates
        core_.prepare(sampleRate);
        clear();
    }
    void reset() noexcept {
        core_.reset();
        clear();
    }

    // In place, any n; channels above the second pass through.
    void process(float* const* ch, int numCh, int n, const Params& p, bool playing) noexcept { process(ch, numCh, n, p, playing, NoProbe{}); }
    // As above, with the probe of the core (16-post-live). Let go by the transport with Hold still pressed: Hold::lettingGo, then none.
    template <class ProbeType>
    void process(float* const* ch, int numCh, int n, const Params& p, bool playing, ProbeType&& probe) noexcept {
        if (n <= 0) return;
        if (wasPlaying_ && !playing) letGo_ = true;
        wasPlaying_ = playing;
        if (!p.hold) letGo_ = false;
        core_.setParameters({p.on, p.hold && !letGo_, p.levelPercent, p.attackMs, p.releaseMs});
        core_.process(ch, numCh, n, probe);
        holding_.store(p.on && core_.holding(), std::memory_order_relaxed);
    }

    static constexpr int latencySamples() noexcept { return 0; }
    int onsetDelaySamples() const noexcept { return core_.onsetDelaySamples(); }
    // From the parameters alone, for getTailLengthSeconds(): it may be called from any thread.
    static bool endless(const Params& p) noexcept { return p.on && p.hold; }
    static double tailSeconds(const Params& p) noexcept { return p.on ? 0.001 * static_cast<double>(p.releaseMs) : 0.0; }
    // Any thread, for the card: a chord is held now. False with Hold pressed: nothing was sounding, or it was let go.
    bool holding() const noexcept { return holding_.load(std::memory_order_relaxed); }

private:
    void clear() noexcept {
        letGo_ = false;
        wasPlaying_ = false;
        holding_.store(false, std::memory_order_relaxed);
    }

    SpectralFreeze core_;
    bool letGo_ = false, wasPlaying_ = false;
    std::atomic<bool> holding_{false};
};

} // namespace buzzrig
