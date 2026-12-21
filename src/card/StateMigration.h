// StateMigration — ordered registry of BuzzRig saved-state migrations (v3, stage 03c).
//
// The root attribute "t3kStateVersion" (absent = 1) says which format a saved APVTS XML has. Every format
// change appends ONE step here (toVersion = new version); migrateState() applies, in order, each step whose
// toVersion is above the saved version, then removes the attribute (the live state is always the current
// format). Steps only rewrite <PARAM id= value=> children of the XML they get: they never touch the audio
// engine, so the function is pure, message-thread only, and testable without a processor.
//
// Behaviour is the former inline chain of BuzzRigProcessor::setStateInformation, moved verbatim:
//  * a saved version NEWER than kCurrentStateVersion applies no step and is loaded as is (unchanged);
//  * ids are literals here; BuzzRigProcessor.cpp static_asserts they equal its param:: constants.
#pragma once

#include <juce_core/juce_core.h>

#include <array>

namespace buzzrig::state {

inline constexpr int kCurrentStateVersion = 7;   // BuzzRigProcessor::kStateVersion (static_assert there)

// Facts about the saved slots and engine calibration that older formats need (read from the XML's
// NAM_SLOTS / CAB_SLOTS siblings and from engine constants by the caller).
struct MigrationContext {
    std::array<bool, 4> namLoaded{};                      // slot has a model that actually loaded
    std::array<bool, 2> cabBuiltin{true, true};           // cab slot runs a built-in IR (not a custom file)
    std::array<float, 4> builtinTrimDb{};                 // NamAmpEngine::kBuiltinTrimDb
    float cabBuiltinLevelTrimDb = 0.0f;                   // DualCabIR::kBuiltinLevelTrimDb
};

struct MigrationStep {
    int toVersion;
    const char* what;
    void (*apply)(juce::XmlElement&, const MigrationContext&);
};

// All steps, ascending toVersion, one per format change after v1.
const std::array<MigrationStep, 5>& migrationSteps();

// Saved format version of `state` (1 when the attribute is absent).
int savedStateVersion(const juce::XmlElement& state);

// Applies every step newer than the saved version and removes "t3kStateVersion". Returns the number of steps applied.
int migrateState(juce::XmlElement& state, const MigrationContext& ctx);

} // namespace buzzrig::state
