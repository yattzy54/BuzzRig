// ModuleCard — JSON exchange format for one module card (v3, stage 03a).
//
// Contract (IMPLEMENTATION.md, "Контракт обработки"):
//   {"schemaVersion":1,"module":"chug","params":{"chug":50,"bypass":false},"assets":[]}
//  * numbers are in physical units, enums are stable string keys;
//  * missing params take factory defaults, unknown fields are ignored;
//  * wrong type, NaN/Inf, out-of-range, unknown enum key, newer schemaVersion
//    or a foreign module are rejected as a whole: parseCard() returns either a
//    fully validated Card or an error and NO values, so the caller can never
//    apply a partial card;
//  * assets are references (id, variant, relative path, SHA-256) — never weights or secrets.
//
// Pure data/validation code on top of juce_core. Not used on the audio thread.
#pragma once

#include <juce_core/juce_core.h>

#include <string>
#include <vector>

namespace buzzrig::card {

enum class ParamKind { Float, Int, Bool, Enum };

struct ParamDesc {
    std::string id;
    ParamKind kind = ParamKind::Float;
    double min = 0.0;                    // Float/Int: physical range (inclusive)
    double max = 1.0;
    double def = 0.0;                    // Float/Int: value; Bool: 0/1; Enum: index
    std::vector<std::string> enumKeys;   // Enum: stable keys, order == host choice order
    std::vector<std::string> oldKeys = {}; // Enum: the keys before a renaming, same order; read, never written
};

struct ModuleDesc {
    std::string module;                  // "chug", "grind", ...
    int schemaVersion = 1;               // highest schema this build understands
    std::vector<ParamDesc> params;
};

struct AssetRef {
    std::string id, variant, path, sha256;   // path is relative, sha256 lower-case hex
};

struct Card {
    std::vector<double> values;          // same order as ModuleDesc::params; Bool 0/1, Enum index
    std::vector<AssetRef> assets;
};

struct ParseResult {
    bool ok = false;
    std::string error;                   // empty when ok
    Card card;                           // only meaningful when ok
};

Card defaultCard(const ModuleDesc& desc);
ParseResult parseCard(const juce::String& json, const ModuleDesc& desc);
juce::String serializeCard(const Card& card, const ModuleDesc& desc);

} // namespace buzzrig::card
