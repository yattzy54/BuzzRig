// Multivoicer module card (v3 stage 20): gojira_ultimate_suite.md §4 module 9 plus `position` (PRE/POST,
// default POST) from IMPLEMENTATION.md, row 20. Header only.
//
// 20-voice-edit: the parameters of the four voices are a second description, multivoicerVoicesDesc(). They are registered
// after everything that exists, with a version hint of their own: the first nine keep their place in BuzzRig and in hosts.
// They act only under the law "own" (multivoice::Params::ownVoices); a state or a preset without kVoiceLaw="own" keeps the
// old law, where VOICES counts the voices.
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

inline constexpr const char* kVoiceLaw = "voiceLaw"; // attribute of a state, top-level field of a preset
inline constexpr const char* kVoiceLawOwn = "own";

inline constexpr int kVoiceCount = 4;
enum VoiceField { kVoiceOn = 0, kVoiceDegree, kVoiceSemitones, kVoiceLevel, kVoicePan, kVoiceDetune, kVoiceDelay, kVoiceFields };

// Parameter i of multivoicerVoicesDesc() is field i % kVoiceFields of voice i / kVoiceFields.
inline ModuleDesc multivoicerVoicesDesc() {
    ModuleDesc d;
    d.module = "multivoicer";
    d.schemaVersion = 1;
    // The unison is one choice; index = scale steps + 7.
    const std::vector<std::string> degrees = {"Octave down", "7th down", "6th down", "5th down", "4th down", "3rd down", "2nd down", "Unison",
                                              "2nd up", "3rd up", "4th up", "5th up", "6th up", "7th up", "Octave up"};
    struct Default { double on, degree, semitones, pan; };
    constexpr Default defaults[kVoiceCount] = {{1, 9, 3, -30}, {1, 11, 7, 30}, {1, 14, 12, 0}, {0, 0, -12, 15}};
    for (int k = 0; k < kVoiceCount; ++k) {
        const std::string v = "v" + std::to_string(k + 1) + "_";
        const auto& def = defaults[k];
        d.params.push_back({v + "on", ParamKind::Bool, 0, 1, def.on, {}});
        d.params.push_back({v + "degree", ParamKind::Enum, 0, 14, def.degree, degrees});
        d.params.push_back({v + "semitones", ParamKind::Int, -12, 12, def.semitones, {}});
        d.params.push_back({v + "level", ParamKind::Float, -60, 6, 0, {}});
        d.params.push_back({v + "pan", ParamKind::Float, -100, 100, def.pan, {}});
        d.params.push_back({v + "detune", ParamKind::Float, -50, 50, 0, {}});
        d.params.push_back({v + "delay", ParamKind::Float, 0, 50, 0, {}});
    }
    return d;
}

inline RegisterOptions multivoicerVoicesOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    const auto levelText = [](float v) { return v < -59.99f ? juce::String("-inf") : juce::String(std::round(v * 10.0f) / 10.0f + 0.0f, 1); };
    const auto levelValue = [](const juce::String& t) { return t.containsIgnoreCase("inf") ? -60.0f : t.getFloatValue(); };
    const auto panText = [](float v) {
        const int p = juce::roundToInt(v);
        return p == 0 ? juce::String("C") : (p < 0 ? "L" : "R") + juce::String(std::abs(p));
    };
    const auto panValue = [](const juce::String& t) {
        const auto s = t.trim();
        const float v = s.trimCharactersAtStart("LRlrCc ").getFloatValue();
        return s.startsWithIgnoreCase("L") ? -v : v;
    };
    for (int k = 0; k < kVoiceCount; ++k) {
        const std::string v = "Voice " + std::to_string(k + 1) + " ";
        o.info.push_back({v + "On", "", 0.0, 1.0});
        o.info.push_back({v + "Interval", "", 0.0, 1.0});
        o.info.push_back({v + "Semitones", "st", 1.0, 1.0});
        // 0.01 dB: a converted old state keeps its level; the skew gives the range around 0 dB most of the travel
        o.info.push_back({v + "Level", "dB", 0.01, 2.0, std::numeric_limits<double>::infinity(), levelText, levelValue});
        o.info.push_back({v + "Pan", "", 1.0, 1.0, std::numeric_limits<double>::infinity(), panText, panValue});
        o.info.push_back({v + "Detune", "ct", 1.0, 1.0});
        o.info.push_back({v + "Delay", "ms", 0.1, 1.0});
    }
    return o;
}

// Both descriptions as one, for the preset exchange.
inline ModuleDesc multivoicerFullDesc() {
    auto d = multivoicerModuleDesc();
    for (auto& p : multivoicerVoicesDesc().params) d.params.push_back(std::move(p));
    return d;
}

} // namespace buzzrig::card
