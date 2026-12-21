// ShimmerDesc — card description of the Shimmer & Freeze module (§4 "Модуль 4", v3 stage 14).
// IDs, ranges, defaults and enum order are those of BuzzRig's shimmer* parameters; steps match too, so the same
// host value gives the same float in both shells. Header-only; link buzzrig_card_params.
#pragma once

#include "card/ModuleParams.h"

#include <array>

namespace buzzrig::card {

// Playback ratio per "pitch" choice (-12, 0, +5, +7, +12, +24 st, equal temperament). Same literals as BuzzRig.
inline constexpr std::array<float, 6> kShimmerPitchRatios{0.5f, 1.0f, 1.33483985f, 1.49830708f, 2.0f, 4.0f};

inline ModuleDesc shimmerModuleDesc() {
    ModuleDesc d;
    d.module = "shimmer";
    d.schemaVersion = 1;
    d.params = {
        {"pitch",   ParamKind::Enum,  0,   5,     4,    {"-12", "0", "+5", "+7", "+12", "+24"}},
        {"decay",   ParamKind::Float, 0.2, 15,    4.5,  {}},
        {"damping", ParamKind::Float, 200, 14000, 6500, {}},
        {"duck",    ParamKind::Float, 0,   100,   35,   {}},
        {"mix",     ParamKind::Float, 0,   100,   30,   {}},
        {"freeze",  ParamKind::Bool,  0,   1,     0,    {}},
        {"bypass",  ParamKind::Bool,  0,   1,     0,    {}},
    };
    return d;
}

inline RegisterOptions shimmerRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"Pitch",   "st", 0.0, 1.0},
        {"Decay",   "s",  0.1, 1.0},
        {"Damping", "Hz", 1.0, 1.0},
        {"Duck",    "%",  1.0, 1.0},
        {"Mix",     "%",  1.0, 1.0},
        {"Freeze",  "",   0.0, 1.0},
        {"Bypass",  "",   0.0, 1.0},
    };
    return o;
}

} // namespace buzzrig::card
