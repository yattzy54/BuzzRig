#pragma once

namespace buzzrig {

// The hook a core calls once per sample with a lambda that would describe its state (16-creative-live). This one never
// calls it, so a core processed without a screen compiles to what it was without the hook. LiveScreen::Probe is the other.
// sound() and tape() are for the POST-FX cores (16-post-live), see there.
struct NoProbe {
    template <class Describe>
    void operator()(int, Describe&&) const noexcept {}
    void sound(int, float, float) const noexcept {}
    void tape(int, float) const noexcept {}
};

}  // namespace buzzrig
