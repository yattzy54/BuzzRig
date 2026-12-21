// Radio / Lo-Fi module card (v3 stage 15, gojira_ultimate_suite.md §4 module 7). Single source of IDs, ranges,
// defaults, enum order and host names for the satellite and a later embedded BuzzRig card. Enum keys are the stable
// keys of the DSP core (RadioLoFi::kModeKeys / kNoiseKeys); their order is the host choice order.
#pragma once

#include "buzzrig/dsp/RadioLoFi.h"
#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc radioModuleDesc() {
    ModuleDesc d;
    d.module = "radio";
    d.schemaVersion = 1;
    const auto& m = RadioLoFi::kModeKeys;
    const auto& n = RadioLoFi::kNoiseKeys;
    d.params = {
        {"low_cut",  ParamKind::Float, 80,   1500, 420,  {}},
        {"high_cut", ParamKind::Float, 1000, 8000, 2800, {}},
        {"drive",    ParamKind::Float, 0,    100,  38,   {}},
        {"mode",     ParamKind::Enum,  0,    2,    2,    {m[0], m[1], m[2]}},
        {"mono",     ParamKind::Bool,  0,    1,    1,    {}},
        {"noise",    ParamKind::Enum,  0,    2,    0,    {n[0], n[1], n[2]}},
        {"mix",      ParamKind::Float, 0,    100,  100,  {}},
        {"bypass",   ParamKind::Bool,  0,    1,    0,    {}},
    };
    return d;
}

// Cutoffs use a skewed host range so that the knob centre sits near the geometric mean of the range.
inline RegisterOptions radioRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"Low Cut",       "Hz", 1.0, 0.4},
        {"High Cut",      "Hz", 1.0, 0.5},
        {"Drive",         "%",  1.0, 1.0},
        {"Color Mode",    "",   0.0, 1.0},
        {"Mono",          "",   0.0, 1.0},
        {"Noise Crackle", "",   0.0, 1.0},
        {"Mix",           "%",  1.0, 1.0},
        {"Bypass",        "",   0.0, 1.0},
    };
    return o;
}

} // namespace buzzrig::card
