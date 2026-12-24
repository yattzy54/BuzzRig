// ModuleParams — ModuleDesc -> host (JUCE) parameters, v3 stage 03b.
//
// ModuleDesc stays the single source of IDs, ranges, defaults and enum order; this file only adds
// what a host needs on top (display name, unit, step) and the registration rules:
//  * every param gets  ID = idPrefix + desc id  and  ParameterID version = versionHint, so a module
//    embedded in BuzzRig can be namespaced ("chugAdv_low_cut") while the satellite keeps "low_cut";
//  * new params are appended AFTER everything already in the list (existing IDs/order never move);
//  * registration is atomic: any error (size mismatch, duplicate ID, bad range) adds nothing;
//  * host values are physical units (Float/Int), 0/1 (Bool), choice index (Enum) — the same numbers
//    a card holds, so applying a card is a plain setValueNotifyingHost(convertTo0to1(value)).
// Message thread only (builds the layout); nothing here runs on the audio thread.
#pragma once

#include "card/ModuleCard.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace buzzrig::card {

struct ParamHostInfo {
    std::string name;       // host display name
    std::string unit;       // label, e.g. "Hz"
    double step = 0.0;      // Float/Int host step; 0 = continuous
    double skew = 1.0;      // Float only; 1 = linear
    double textMax = std::numeric_limits<double>::infinity();  // Float only; host text shows at most this value
    std::function<juce::String(float)> toText = {};          // Float only; own host text, takes precedence over textMax
    std::function<float(const juce::String&)> fromText = {}; // Float only; reads it back
};

struct RegisterOptions {
    std::string idPrefix;               // "" for a satellite, e.g. "chugAdv_" inside BuzzRig
    int versionHint = 1;                // JUCE ParameterID version (>=1 so AU/Logic keep order stable)
    std::vector<ParamHostInfo> info;    // one entry per ModuleDesc::params, same order
};

using ParamList = std::vector<std::unique_ptr<juce::RangedAudioParameter>>;

// Appends all params of `desc` to the end of `list`. Returns false (error filled, `list` untouched) on failure.
bool appendModuleParams(ParamList& list, const ModuleDesc& desc, const RegisterOptions& opt, std::string& error);

// Choice parameter that also accepts the names its choices had before a renaming (same order) when a host sends text.
juce::AudioParameterChoiceAttributes readsOldNames(const juce::StringArray& now, const juce::StringArray& old);

// Host-side id of one descriptor param.
std::string hostParamId(const RegisterOptions& opt, const ParamDesc& p);

// Physical card value -> normalised 0..1 for the registered parameter, and back (uses the parameter's own range).
float cardValueToNormalised(const juce::RangedAudioParameter& host, double value);
double normalisedToCardValue(const juce::RangedAudioParameter& host, float normalised);

// Host raw value (what getRawParameterValue returns: float32, physical units) -> card value. Float params with a
// step are snapped to the step's decimal grid in double, so exporting a card never writes -3.4999998 for -3.5.
double hostRawToCardValue(const ParamDesc& desc, const ParamHostInfo& info, float raw);

// §4 Module 3 CHUG verbatim (single source for BuzzRig and the satellite).
ModuleDesc chugModuleDesc();
RegisterOptions chugRegisterOptions(const std::string& idPrefix, int versionHint);

} // namespace buzzrig::card
