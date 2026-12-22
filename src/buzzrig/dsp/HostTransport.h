#pragma once

namespace buzzrig {

// Host transport at the first sample of a block, for tempo-synced cores (v3 stage 23).
// Same fields as GlitchCore::Transport. No host or JUCE dependencies: the processor fills it.
struct HostTransport {
    bool playing = false;
    bool hasPpq = false;
    double ppq = 0.0;                       // quarter notes
    bool hasBpm = false;
    double bpm = 120.0;
    bool looping = false;
    double loopStart = 0.0, loopEnd = 0.0;  // quarter notes
};

} // namespace buzzrig
