// Chord Hold module card (v3 25-freeze, core SpectralFreeze.h). Single source of IDs, ranges, defaults and host names.
// The name avoids "Freeze": Shimmer has a FREEZE of its own, which holds its reverb tail and not the guitar.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc spectralFreezeModuleDesc() {
    ModuleDesc d;
    d.module = "spectral_freeze";
    d.schemaVersion = 1;
    d.params = {
        {"on",      ParamKind::Bool,  0,  1,    0,   {}},
        {"hold",    ParamKind::Bool,  0,  1,    0,   {}}, // off -> on captures, on -> off lets go
        {"level",   ParamKind::Float, 0,  100,  50,  {}},
        {"attack",  ParamKind::Float, 5,  2000, 50,  {}},
        {"release", ParamKind::Float, 20, 5000, 500, {}},
    };
    return d;
}

// The times use a skewed host range: the short ones, where a step is heard, get most of the travel.
inline RegisterOptions spectralFreezeRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"CHORD HOLD On",      "",   0.0, 1.0},
        {"CHORD HOLD Hold",    "",   0.0, 1.0},
        {"CHORD HOLD Level",   "%",  1.0, 1.0},
        {"CHORD HOLD Attack",  "ms", 1.0, 0.3},
        {"CHORD HOLD Release", "ms", 1.0, 0.35},
    };
    return o;
}

} // namespace buzzrig::card
