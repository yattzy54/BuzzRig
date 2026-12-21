// TransposeDesc — §4 Module 1 TRANSPOSE card (v3 stage 09). IDs without prefix (satellite); a combine would register
// them with a prefix. Header-only; needs card/ModuleParams.h (buzzrig_card_params).
//
// `tonality` from §4 is deliberately ABSENT: neither PolyPitchEngine nor SplicePitchEngine has a frequency-limited
// transient path, so there is nothing a knob could drive. `quality` (Live/HQ) is appended after the §4 rows.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc transposeModuleDesc() {
    ModuleDesc d;
    d.module = "transpose";
    d.schemaVersion = 1;
    d.params = {
        {"semitones", ParamKind::Float, -12, 12,  0,   {}},                  // Step rounds, Smooth keeps fractions
        {"cents",     ParamKind::Float, -50, 50,  0,   {}},                  // added after the Step rounding
        {"mix",       ParamKind::Float, 0,   100, 100, {}},
        {"mode",      ParamKind::Enum,  0,   1,   0,   {"Smooth", "Step"}},
        {"bypass",    ParamKind::Bool,  0,   1,   0,   {}},
        {"quality",   ParamKind::Enum,  0,   1,   0,   {"Live", "HQ"}},
    };
    return d;
}

inline RegisterOptions transposeRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"Semitones", "st", 0.01, 1.0},
        {"Cents",     "ct", 0.1,  1.0},
        {"Mix",       "%",  0.1,  1.0},
        {"Mode",      "",   0.0,  1.0},
        {"Bypass",    "",   0.0,  1.0},
        {"Quality",   "",   0.0,  1.0},
    };
    return o;
}

} // namespace buzzrig::card
