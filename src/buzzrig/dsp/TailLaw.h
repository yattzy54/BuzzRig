#pragma once

#include <cmath>

namespace buzzrig {

// What OFF does to what Delay, Reverse Delay, Reverb and Shimmer still hold (13-fx-tails, R91). Shared by the four cores.
//
//   cut   the wet sound fades out in 10 ms (Reverse Delay 15 ms) and is forgotten: every project from before this law.
//   ring  the input of the effect closes in the same time and the tail rings out with the settings of the effect: its knobs, the
//         tempo and DUCK go on working on it, new notes do not enter. The dry sound goes from the level Mix gives it to unity.
//         ON again while it rings opens the input, nothing is cleared. FREEZE lets go at OFF.
//
// A tail is over, and the effect costs nothing, once the wet sound has stayed below kSilence for one pass through its memory.
// Until kFreeSeconds after OFF it is exactly the tail of an effect that stays on and hears silence. One that sounds still then
// (Feedback close to its maximum) loses kReleaseDbPerSecond on top of its own decay, inside the loop: no fade that an ON would
// have to take back.
//
// setTailLaw(): audio thread, any time. Read while the effect is on: a tail that rings already ends as it began.
enum class TailLaw { cut, ring };

namespace tail {
constexpr float kSilence = 1.0e-5f; // -100 dBFS, wet sound before Mix and Duck
constexpr double kFreeSeconds = 20.0;
constexpr double kReleaseDbPerSecond = 30.0;
// Nothing above -80 dBFS is heard later than this after OFF, whatever the settings (buzzrig_fx_tails_test): for the host.
constexpr double kMaxSeconds = 30.0;

// Extra gain of a loop of this length while the release is on.
inline float releaseGain(double loopSeconds) noexcept {
    return static_cast<float>(std::pow(10.0, -kReleaseDbPerSecond * loopSeconds / 20.0));
}
} // namespace tail

} // namespace buzzrig
