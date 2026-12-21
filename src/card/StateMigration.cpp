#include "card/StateMigration.h"

#include <algorithm>

namespace buzzrig::state {
namespace {

// Ids frozen at the time of each migration (renaming a param:: constant must not rewrite history).
constexpr const char* kDoublerSprd = "doublerSpread";
constexpr const char* kOct1        = "oct1";
constexpr const char* kOct2        = "oct2";
constexpr const char* kGateThresh  = "gateThresh";
constexpr const char* kAmpChannel  = "ampChannel";
constexpr const char* kAmpUseNam   = "ampUseNam";
constexpr const char* kAmpOutput   = "ampOutput";
constexpr const char* kCabALevel   = "cabALevel";
constexpr const char* kCabBLevel   = "cabBLevel";
constexpr const char* kEqMode      = "eqMode";
constexpr const char* kEqAnalog    = "eqAnalog";

// v1 -> v2: doublerSpread was 0..100 % mapped to 7.5..17 ms -> now ms 3..20;
//           oct1/oct2 had hidden 0.75/0.65 trims -> now 100 % = unity, keep loudness.
void toV2(juce::XmlElement& s, const MigrationContext&) {
    for (auto* el : s.getChildWithTagNameIterator("PARAM")) {
        const auto id = el->getStringAttribute("id");
        if (!el->hasAttribute("value")) continue;
        const double v = el->getDoubleAttribute("value");
        if (id == kDoublerSprd)
            el->setAttribute("value", juce::jlimit(3.0, 20.0, 7.5 + 0.095 * v));
        else if (id == kOct1)
            el->setAttribute("value", juce::jlimit(0.0, 100.0, v * 0.75));
        else if (id == kOct2)
            el->setAttribute("value", juce::jlimit(0.0, 100.0, v * 0.65));
    }
}

// v2 -> v3: gateThresh range -80..0 (<= -79.5 = off) -> -96..0 (<= -95.5 = off). Keep "off" off; active
// values keep their plain dB value.
void toV3(juce::XmlElement& s, const MigrationContext&) {
    for (auto* el : s.getChildWithTagNameIterator("PARAM")) {
        if (el->getStringAttribute("id") == kGateThresh && el->hasAttribute("value")
            && el->getDoubleAttribute("value") <= -79.5)
            el->setAttribute("value", -96.0);
    }
}

// v3 -> v4 (pitchHq bool, default false) needs no step: a missing PARAM restores to its default.

// v4 -> v5: built-in amp channels got output trims and the new ampOutput knob. Keep the old loudness:
// ampOutput = -trim of the saved channel (0 if that channel runs a loaded NAM model). Built-in cab IRs are
// quieter since v5: keep the old level on Cab A/B Level (custom IRs unchanged).
void toV5(juce::XmlElement& s, const MigrationContext& ctx) {
    int ch = 2;
    bool useNam = true;
    for (auto* el : s.getChildWithTagNameIterator("PARAM")) {
        const auto id = el->getStringAttribute("id");
        if (id == kAmpChannel) ch = juce::jlimit(0, static_cast<int>(ctx.namLoaded.size()) - 1,
                                                 juce::roundToInt(el->getDoubleAttribute("value", 2.0)));
        else if (id == kAmpUseNam) useNam = el->getDoubleAttribute("value", 1.0) >= 0.5;
    }
    const bool namRuns = useNam && ctx.namLoaded[static_cast<size_t>(ch)];
    const double comp = namRuns ? 0.0 : -static_cast<double>(ctx.builtinTrimDb[static_cast<size_t>(ch)]);
    auto* el = s.getChildByAttribute("id", kAmpOutput);
    if (el == nullptr) {
        el = s.createNewChildElement("PARAM");
        el->setAttribute("id", kAmpOutput);
    }
    el->setAttribute("value", comp);
    const char* cabLevelIds[2] = {kCabALevel, kCabBLevel};
    const double cabDefaults[2] = {0.0, -2.5};
    for (size_t i = 0; i < 2; ++i) {
        if (!ctx.cabBuiltin[i]) continue;
        auto* lv = s.getChildByAttribute("id", cabLevelIds[i]);
        if (lv == nullptr) {
            lv = s.createNewChildElement("PARAM");
            lv->setAttribute("id", cabLevelIds[i]);
            lv->setAttribute("value", cabDefaults[i]);
        }
        lv->setAttribute("value", juce::jlimit(-24.0, 6.0, lv->getDoubleAttribute("value", cabDefaults[i])
                                                           - static_cast<double>(ctx.cabBuiltinLevelTrimDb)));
    }
}

// v5 -> v6: ensure eqMode exists (default Classic = 0).
// v6 -> v7 is a separate step below (the two format changes were always applied independently).
void toV6(juce::XmlElement& s, const MigrationContext&) {
    if (s.getChildByAttribute("id", kEqMode) == nullptr) {
        auto* el = s.createNewChildElement("PARAM");
        el->setAttribute("id", kEqMode);
        el->setAttribute("value", 0);
    }
}

// v6 -> v7: the legacy eqAnalog parameter is removed.
void toV7(juce::XmlElement& s, const MigrationContext&) {
    if (auto* el = s.getChildByAttribute("id", kEqAnalog))
        s.removeChildElement(el, true);
}

} // namespace

const std::array<MigrationStep, 5>& migrationSteps() {
    static const std::array<MigrationStep, 5> steps{{
        {2, "doublerSpread ms, oct1/oct2 trims", toV2},
        {3, "gateThresh -96 dB floor",           toV3},
        {5, "ampOutput + cab level trims",       toV5},
        {6, "eqMode default",                    toV6},
        {7, "remove eqAnalog",                   toV7},
    }};
    return steps;
}

int savedStateVersion(const juce::XmlElement& state) {
    return state.getIntAttribute("t3kStateVersion", 1);
}

int migrateState(juce::XmlElement& state, const MigrationContext& ctx) {
    const int saved = savedStateVersion(state);
    int applied = 0;
    for (const auto& step : migrationSteps()) {
        if (saved < step.toVersion) {
            step.apply(state, ctx);
            ++applied;
        }
    }
    state.removeAttribute("t3kStateVersion");
    return applied;
}

} // namespace buzzrig::state
