// Bitcrusher module card (26-crush). Single source of IDs, ranges, defaults and host names; BuzzRig registers it with the
// prefix "crush_" (BitcrusherStage.h). Off by default.
//
// Bits starts at 4 and not at the 2 of the core: behind Amp and Cab a guitar peaks at -10 .. -16 dBFS, 2 bits mute it
// completely and 3 bits almost (iterations/26-crush.md).
#pragma once

#include "buzzrig/dsp/BitcrusherStage.h"
#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc bitcrusherModuleDesc() {
    const Bitcrusher::Params def;
    ModuleDesc d;
    d.module = "bitcrusher";
    d.schemaVersion = 1;
    d.params = {
        {"on",   ParamKind::Bool,  0, 1, 0, {}},
        {"bits", ParamKind::Float, BitcrusherStage::kMinBits, BitcrusherStage::kMaxBits, def.bits, {}},
        {"rate", ParamKind::Float, Bitcrusher::kMinRateHz, Bitcrusher::kMaxRateHz, def.rateHz, {}},
        {"mix",  ParamKind::Float, 0, 100, def.mix, {}},
    };
    return d;
}

// Rate is skewed so that the knob centre sits near the geometric mean of the range (about 5 kHz).
inline RegisterOptions bitcrusherRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"On",   "",   0.0, 1.0},
        {"Bits", "",   0.1, 1.0},
        {"Rate", "Hz", 1.0, 0.3},
        {"Mix",  "%",  1.0, 1.0},
    };
    return o;
}

} // namespace buzzrig::card
