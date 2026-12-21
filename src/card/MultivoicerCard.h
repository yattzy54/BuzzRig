// Multivoicer module card (v3 stage 20): gojira_ultimate_suite.md §4 module 9 plus `position` (PRE/POST,
// default POST) from IMPLEMENTATION.md, row 20. Header only so the shared ModuleParams.cpp stays untouched.
#pragma once

#include "card/ModuleParams.h"

namespace buzzrig::card {

inline ModuleDesc multivoicerModuleDesc() {
    ModuleDesc d;
    d.module = "multivoicer";
    d.schemaVersion = 1;
    d.params = {
        {"key", ParamKind::Enum, 0, 11, 8, {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}},
        {"scale", ParamKind::Enum, 0, 4, 1, {"Major", "Minor", "Dorian", "Phrygian", "Mixolydian"}},
        {"voices", ParamKind::Int, 1, 4, 3, {}},
        {"detune", ParamKind::Float, 0, 50, 15, {}},
        {"mix", ParamKind::Float, 0, 100, 45, {}},
        {"mode", ParamKind::Enum, 0, 2, 0, {"Diatonic", "Chordal", "MIDI"}},
        {"humanize", ParamKind::Enum, 0, 2, 1, {"Off", "Low", "High"}},
        {"bypass", ParamKind::Bool, 0, 1, 0, {}},
        {"position", ParamKind::Enum, 0, 1, 1, {"PRE", "POST"}},
    };
    return d;
}

inline RegisterOptions multivoicerRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {{"Key", "", 0.0, 1.0},       {"Scale", "", 0.0, 1.0},       {"Voices", "", 1.0, 1.0},
              {"Detune / Spread", "ct", 1.0, 1.0}, {"Mix", "%", 1.0, 1.0}, {"Mode", "", 0.0, 1.0},
              {"Humanize", "", 0.0, 1.0},  {"Bypass", "", 0.0, 1.0},      {"Position", "", 0.0, 1.0}};
    return o;
}

} // namespace buzzrig::card
