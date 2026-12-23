// BOOST // GRIND module card (gojira_ultimate_suite.md §4, Module 2), used by the BuzzRigGrind satellite.
// Enum order is the order of the spec table (Grind, Tight Mid, Pre-EQ); it differs from GrindPedal::Mode.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc grindModuleDesc() {
    ModuleDesc d;
    d.module = "grind";
    d.schemaVersion = 1;
    d.params = {
        {"grind",     ParamKind::Float, 0,   100, 72,   {}},
        {"low_cut",   ParamKind::Float, 40,  280, 110,  {}},
        {"mid_boost", ParamKind::Float, -6,  12,  4.5,  {}},
        {"out_trim",  ParamKind::Float, -12, 12,  -1.5, {}},
        {"mode",      ParamKind::Enum,  0,   2,   0,    {"Grit", "Tight Mid", "Pre-EQ"}, {"Grind", "Tight Mid", "Pre-EQ"}},
        {"clip",      ParamKind::Bool,  0,   1,   1,    {}},
        {"bypass",    ParamKind::Bool,  0,   1,   0,    {}},
    };
    return d;
}

inline RegisterOptions grindRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"Grit",      "%",  1.0, 1.0},
        {"Low Cut",   "Hz", 1.0, 1.0},
        {"Mid Boost", "dB", 0.1, 1.0},
        {"Out Trim",  "dB", 0.1, 1.0},
        {"Mode",      "",   0.0, 1.0},
        {"Clip",      "",   0.0, 1.0},
        {"Bypass",    "",   0.0, 1.0},
    };
    return o;
}

} // namespace buzzrig::card
