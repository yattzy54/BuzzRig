#pragma once
// Studio Gate / Key-Input status shown in the editor (08-gate-ui). Pure logic, no JUCE: the editor feeds it the
// parameter values and the processor telemetry, tests/buzzrig_key_host_test.cpp checks every combination.

namespace buzzrig {

enum class KeyStatus {
    StudioOff,         // kgOn = 0: Legacy gate in the chain, Key is not used
    DetectorInternal,  // Studio Gate listens to the DI tap; a connected Key bus is ignored
    NoKeyBus,          // Key-Input selected but the host does not route a Key bus: the DI tap drives the detector
    KeySilent,         // Key bus connected and silent: connected silence stays silence (the gate closes)
    KeyActive          // Key bus connected and carrying signal
};

// Linear peak below this is "silence" (-80 dBFS, same as the lowest kgThresh).
inline constexpr float kKeySilencePeak = 1.0e-4f;

inline KeyStatus classifyKeyStatus(bool studioOn, bool detectorIsKey, bool busConnected, float peakLinear) noexcept {
    if (!studioOn)
        return KeyStatus::StudioOff;
    if (!detectorIsKey)
        return KeyStatus::DetectorInternal;
    if (!busConnected)
        return KeyStatus::NoKeyBus;
    return peakLinear >= kKeySilencePeak ? KeyStatus::KeyActive : KeyStatus::KeySilent;
}

} // namespace buzzrig
