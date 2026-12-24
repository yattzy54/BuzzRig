#pragma once

namespace buzzrig {

// The hook a core calls once per sample with a lambda that would describe its state (16-creative-live). This one never
// calls it, so a core processed without a screen compiles to what it was without the hook. LiveScreen::Probe is the other.
struct NoProbe {
    template <class Describe>
    void operator()(int, Describe&&) const noexcept {}
};

}  // namespace buzzrig
