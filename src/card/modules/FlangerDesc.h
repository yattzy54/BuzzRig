// Flanger module card (25-flanger). Single source of IDs, ranges, defaults and host names for BuzzRig and a later satellite.
// Ranges and defaults are those of Flanger::Params. Off by default.
#pragma once

#include "card/ModuleParams.h"

#include <cmath>

namespace buzzrig::card {

inline ModuleDesc flangerModuleDesc() {
    ModuleDesc d;
    d.module = "flanger";
    d.schemaVersion = 1;
    d.params = {
        {"on",       ParamKind::Bool,  0,    1,   0,   {}},
        {"rate",     ParamKind::Float, 0.05, 5,   0.3, {}},
        {"depth",    ParamKind::Float, 0,    100, 60,  {}},
        {"feedback", ParamKind::Float, 0,    100, 40,  {}},
        {"mix",      ParamKind::Float, 0,    100, 70,  {}},
    };
    return d;
}

// Rate: 0.5 Hz, the geometric mean of its range, stands in the middle of the travel.
inline RegisterOptions flangerRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"On",       "",   0.0,  1.0},
        {"Rate",     "Hz", 0.01, std::log(0.5) / std::log((0.5 - 0.05) / (5.0 - 0.05))},
        {"Depth",    "%",  1.0,  1.0},
        {"Feedback", "%",  1.0,  1.0},
        {"Mix",      "%",  1.0,  1.0},
    };
    return o;
}

} // namespace buzzrig::card
