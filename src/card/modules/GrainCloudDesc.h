// Grain Cloud module card (25-cloud). Single source of IDs, ranges, defaults and host names. There is no satellite, so the
// names carry the module already. The seed of the core is not a parameter: it is always 1.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc grainCloudModuleDesc() {
    ModuleDesc d;
    d.module = "cloud";
    d.schemaVersion = 1;
    d.params = {
        {"on",      ParamKind::Bool,  0,  1,   0,   {}},
        {"density", ParamKind::Float, 1,  80,  20,  {}},
        {"size",    ParamKind::Float, 20, 300, 120, {}},
        {"spread",  ParamKind::Float, 0,  100, 50,  {}},
        {"mix",     ParamKind::Float, 0,  100, 35,  {}},
    };
    return d;
}

// Density is skewed: the knob centre is the geometric mean of the range, 8.9 grains per second.
inline RegisterOptions grainCloudRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"CLOUD On",      "",   0.0, 1.0},
        {"CLOUD Density", "/s", 0.1, 0.302},
        {"CLOUD Size",    "ms", 1.0, 1.0},
        {"CLOUD Spread",  "%",  1.0, 1.0},
        {"CLOUD Mix",     "%",  1.0, 1.0},
    };
    return o;
}

} // namespace buzzrig::card
