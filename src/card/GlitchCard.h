// Glitch module card (§4 Module 6 GLITCH // STUTTER) — single source for the satellite and a later BuzzRig card.
// §4 order first; free_bpm, smooth and seed (v3 stage 17 additions) are appended after it.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc glitchModuleDesc() {
    const auto f = [](const char* id, double lo, double hi, double def) {
        return ParamDesc{id, ParamKind::Float, lo, hi, def, {}};
    };
    ModuleDesc d;
    d.module = "glitch";
    d.params = {
        {"mode", ParamKind::Enum, 0, 1, 0, {"Stutter", "Texture", "Laser"}},
        {"rate", ParamKind::Enum, 0, 1, 2, {"1/4", "1/8", "1/16", "1/16T", "1/32"}},
        f("grain_len", 10, 500, 45),
        f("pitch_drop", -24, 24, -12),
        f("chaos", 0, 100, 30),
        f("filter", -100, 100, 0),
        f("mix", 0, 100, 100),
        {"sync_daw", ParamKind::Bool, 0, 1, 1, {}},
        {"bypass", ParamKind::Bool, 0, 1, 0, {}},
        f("free_bpm", 40, 240, 120),
        f("smooth", 2, 5, 3),
        {"seed", ParamKind::Int, 0, 65535, 1, {}},
    };
    return d;
}

inline RegisterOptions glitchRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"Mode", ""},
        {"Rate", ""},
        {"Grain / Length", "ms", 1.0, 0.5},
        {"Pitch Drop", "st", 1.0},
        {"Chaos", "%", 1.0},
        {"Filter", "%", 1.0},
        {"Mix", "%", 1.0},
        {"DAW Sync", ""},
        {"Bypass", ""},
        {"Free BPM", "BPM", 0.1},
        {"Smooth", "ms", 0.1},
        {"Seed", ""},
    };
    return o;
}

} // namespace buzzrig::card
