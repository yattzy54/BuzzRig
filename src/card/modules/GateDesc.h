// Gate / Key-Input module card (v3 stage 08-gate-satellite). §4 "Module 5" plus the Gate/Expander mode of
// 08-gate-expander (appended last). Ranges, steps and skews are the ones of BuzzRig's kg* parameters, so a
// normalised automation value means the same physical value in both shells.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc gateModuleDesc() {
    ModuleDesc d;
    d.module = "gate";
    d.schemaVersion = 1;
    d.params = {
        {"threshold", ParamKind::Float, -80, 0,   -42, {}},
        {"release",   ParamKind::Float, 5,   500, 25,  {}},
        {"hold",      ParamKind::Float, 0,   100, 12,  {}},
        {"range",     ParamKind::Float, -90, -10, -60, {}},
        {"hpf_sc",    ParamKind::Float, 20,  400, 120, {}},
        {"detector",  ParamKind::Enum,  0,   1,   0,   {"Internal", "Key-Input (DI)"}},
        {"bypass",    ParamKind::Bool,  0,   1,   0,   {}},
        {"mode",      ParamKind::Enum,  0,   1,   0,   {"Gate", "Expander"}},
    };
    return d;
}

inline RegisterOptions gateRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"Threshold", "dB", 0.1, 1.0},
        {"Release",   "ms", 1.0, 0.45},
        {"Hold",      "ms", 1.0, 1.0},
        {"Range",     "dB", 1.0, 1.0},
        {"HPF SC",    "Hz", 1.0, 0.5},
        {"Detector",  "",   0.0, 1.0},
        {"Bypass",    "",   0.0, 1.0},
        {"Mode",      "",   0.0, 1.0},
    };
    return o;
}

} // namespace buzzrig::card
