// Guitar Synth // Overlord module card (v3 stage 19). Single source of IDs, ranges, defaults, enum order and host
// names for the satellite and the BuzzRig card (16-ui-synth). "slope" and "source" extend the module table: 12/24
// dB/oct and Audio/MIDI voice source. Keys and order are host automation values: append only.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline card::ModuleDesc synthModuleDesc() {
    using K = card::ParamKind;
    card::ModuleDesc d;
    d.module = "synth";
    d.schemaVersion = 1;
    d.params = {
        {"osc_wave",  K::Enum,  0,   4,     4,    {"Sine", "Tri", "Saw", "Square", "Saw+Sub"}},
        {"cutoff",    K::Float, 80,  12000, 1400, {}},
        {"resonance", K::Float, 0,   100,   45,   {}},
        {"env_mod",   K::Float, 0,   100,   60,   {}},
        {"attack",    K::Float, 1,   500,   5,    {}},
        {"decay",     K::Float, 10,  1000,  120,  {}},
        {"sustain",   K::Float, 0,   100,   70,   {}},
        {"release",   K::Float, 10,  1500,  200,  {}},
        {"mode",      K::Enum,  0,   2,     0,    {"Mono", "Poly", "Arp"}},
        {"mix",       K::Float, 0,   100,   35,   {}},
        {"bypass",    K::Bool,  0,   1,     0,    {}},
        {"slope",     K::Enum,  0,   1,     0,    {"12 dB", "24 dB"}},
        {"source",    K::Enum,  0,   1,     0,    {"Audio", "MIDI"}},
    };
    return d;
}

inline card::RegisterOptions synthRegisterOptions() {
    card::RegisterOptions o;
    o.versionHint = 1;
    o.info = {
        {"Oscillator", "",   0.0, 1.0},
        {"Cutoff",     "Hz", 1.0, 0.35},
        {"Resonance",  "%",  1.0, 1.0},
        {"Env Mod",    "%",  1.0, 1.0},
        {"Attack",     "ms", 1.0, 0.4},
        {"Decay",      "ms", 1.0, 0.5},
        {"Sustain",    "%",  1.0, 1.0},
        {"Release",    "ms", 1.0, 0.5},
        {"Mode",       "",   0.0, 1.0},
        {"Mix",        "%",  1.0, 1.0},
        {"Bypass",     "",   0.0, 1.0},
        {"Slope",      "",   0.0, 1.0},
        {"Source",     "",   0.0, 1.0},
    };
    return o;
}

} // namespace buzzrig::card
