// buzzrig_migration_test — saved-state migration registry (03c). Exit 0 = all PASS.
//   buzzrig_migration_test [real_state.xml ...]   extra args: real saved XML files (checked against the reference too)
//
// Two independent oracles:
//  1. `legacyMigrate` below is the VERBATIM pre-03c inline chain of BuzzRigProcessor::setStateInformation; the registry must
//     produce byte-identical XML on hand-made fixtures of every version and on a seeded fuzz.
//  2. Explicit expected values computed by hand from the migration comments (not from either implementation).
#include "card/StateMigration.h"

#include <iostream>
#include <random>
#include <string>

using namespace buzzrig::state;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    if (!ok || !detail.empty()) std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

// ---- reference: pre-03c code, only the surrounding variable names adapted -------------------------------------
static void legacyMigrate(juce::XmlElement* xmlState, const std::array<bool, 4>& savedNamLoaded,
                          const std::array<bool, 2>& savedCabBuiltin, const std::array<float, 4>& kBuiltinTrimDb,
                          float kBuiltinLevelTrimDb) {
    if (xmlState->getIntAttribute("t3kStateVersion", 1) < 2) {
        for (auto* el : xmlState->getChildWithTagNameIterator("PARAM")) {
            const auto id = el->getStringAttribute("id");
            if (!el->hasAttribute("value")) continue;
            const double v = el->getDoubleAttribute("value");
            if (id == "doublerSpread")
                el->setAttribute("value", juce::jlimit(3.0, 20.0, 7.5 + 0.095 * v));
            else if (id == "oct1")
                el->setAttribute("value", juce::jlimit(0.0, 100.0, v * 0.75));
            else if (id == "oct2")
                el->setAttribute("value", juce::jlimit(0.0, 100.0, v * 0.65));
        }
    }
    if (xmlState->getIntAttribute("t3kStateVersion", 1) < 3) {
        for (auto* el : xmlState->getChildWithTagNameIterator("PARAM")) {
            if (el->getStringAttribute("id") == "gateThresh" && el->hasAttribute("value")
                && el->getDoubleAttribute("value") <= -79.5)
                el->setAttribute("value", -96.0);
        }
    }
    if (xmlState->getIntAttribute("t3kStateVersion", 1) < 5) {
        int ch = 2;
        bool useNam = true;
        for (auto* el : xmlState->getChildWithTagNameIterator("PARAM")) {
            const auto id = el->getStringAttribute("id");
            if (id == "ampChannel") ch = juce::jlimit(0, 3, juce::roundToInt(el->getDoubleAttribute("value", 2.0)));
            else if (id == "ampUseNam") useNam = el->getDoubleAttribute("value", 1.0) >= 0.5;
        }
        const bool namRuns = useNam && savedNamLoaded[static_cast<size_t>(ch)];
        const double comp = namRuns ? 0.0 : -static_cast<double>(kBuiltinTrimDb[static_cast<size_t>(ch)]);
        auto* el = xmlState->getChildByAttribute("id", "ampOutput");
        if (el == nullptr) {
            el = xmlState->createNewChildElement("PARAM");
            el->setAttribute("id", "ampOutput");
        }
        el->setAttribute("value", comp);
        const char* cabLevelIds[2] = {"cabALevel", "cabBLevel"};
        const double cabDefaults[2] = {0.0, -2.5};
        for (int i = 0; i < 2; ++i) {
            if (!savedCabBuiltin[static_cast<size_t>(i)]) continue;
            auto* lv = xmlState->getChildByAttribute("id", cabLevelIds[i]);
            if (lv == nullptr) {
                lv = xmlState->createNewChildElement("PARAM");
                lv->setAttribute("id", cabLevelIds[i]);
                lv->setAttribute("value", cabDefaults[i]);
            }
            lv->setAttribute("value", juce::jlimit(-24.0, 6.0, lv->getDoubleAttribute("value", cabDefaults[i])
                                                               - static_cast<double>(kBuiltinLevelTrimDb)));
        }
    }
    const int savedVersion = xmlState->getIntAttribute("t3kStateVersion", 1);
    if (savedVersion < 6) {
        if (xmlState->getChildByAttribute("id", "eqMode") == nullptr) {
            auto* el = xmlState->createNewChildElement("PARAM");
            el->setAttribute("id", "eqMode");
            el->setAttribute("value", 0);
        }
    }
    if (savedVersion < 7) {
        if (auto* el = xmlState->getChildByAttribute("id", "eqAnalog"))
            xmlState->removeChildElement(el, true);
    }
    xmlState->removeAttribute("t3kStateVersion");
}

static const std::array<float, 4> kTrim{-1.55f, -10.00f, -8.85f, -8.85f};
static constexpr float kCabTrim = -2.5f;

static MigrationContext makeCtx(const std::array<bool, 4>& nam, const std::array<bool, 2>& cab) {
    MigrationContext c;
    c.namLoaded = nam; c.cabBuiltin = cab; c.builtinTrimDb = kTrim; c.cabBuiltinLevelTrimDb = kCabTrim;
    return c;
}

static std::unique_ptr<juce::XmlElement> parse(const juce::String& s) { return juce::XmlDocument::parse(s); }

static bool sameAsLegacy(const juce::XmlElement& src, const std::array<bool, 4>& nam, const std::array<bool, 2>& cab) {
    auto a = std::make_unique<juce::XmlElement>(src), b = std::make_unique<juce::XmlElement>(src);
    legacyMigrate(a.get(), nam, cab, kTrim, kCabTrim);
    migrateState(*b, makeCtx(nam, cab));
    return a->toString() == b->toString();
}

static double pv(const juce::XmlElement& s, const char* id, double fallback = -12345.0) {
    for (auto* e : s.getChildWithTagNameIterator("PARAM"))
        if (e->getStringAttribute("id") == id) return e->getDoubleAttribute("value", fallback);
    return fallback;
}
static bool has(const juce::XmlElement& s, const char* id) { return s.getChildByAttribute("id", id) != nullptr; }
static bool near(double a, double b) { return std::abs(a - b) < 1e-9; }

static juce::String xmlOf(int version, const juce::String& params) {
    return "<BUZZRIG_STATE" + (version > 0 ? juce::String(" t3kStateVersion=\"") + juce::String(version) + "\"" : juce::String())
           + ">" + params + "</BUZZRIG_STATE>";
}
#define P(id, v) "<PARAM id=\"" id "\" value=\"" #v "\"/>"

int main(int argc, char** argv) {
    // --- registry shape ---
    const auto& steps = migrationSteps();
    bool asc = true;
    for (size_t i = 1; i < steps.size(); ++i) asc = asc && steps[i].toVersion > steps[i - 1].toVersion;
    check(asc && steps.front().toVersion == 2, "steps ascend from v2");
    check(steps.back().toVersion == kCurrentStateVersion, "last step == current version");
    check(savedStateVersion(*parse(xmlOf(0, ""))) == 1 && savedStateVersion(*parse(xmlOf(5, ""))) == 5, "absent attr = v1");

    // --- hand-computed expectations (oracle 2) ---
    {   // v1: doublerSpread 50% -> 7.5+0.095*50 = 12.25 ms; oct1 80 -> 60; oct2 100 -> 65; gate -80 -> -96; gate -40 stays
        auto s = parse(xmlOf(0, P("doublerSpread", 50) P("oct1", 80) P("oct2", 100) P("gateThresh", -80)
                               P("ampChannel", 1) P("ampUseNam", 0)));
        const int n = migrateState(*s, makeCtx({}, {true, true}));
        check(n == 5, "v1 applies 5 steps", std::to_string(n));
        check(near(pv(*s, "doublerSpread"), 12.25) && near(pv(*s, "oct1"), 60.0) && near(pv(*s, "oct2"), 65.0), "v1 doubler/oct values");
        check(near(pv(*s, "gateThresh"), -96.0), "v1 gate off stays off");
        check(near(pv(*s, "ampOutput"), 10.0), "v1 RUST built-in: ampOutput = +10 dB");
        check(near(pv(*s, "cabALevel"), 2.5) && near(pv(*s, "cabBLevel"), 0.0), "v1 built-in cabs: A +2.5, B 0 (default -2.5 + 2.5)");
        check(near(pv(*s, "eqMode"), 0.0) && !s->hasAttribute("t3kStateVersion"), "v1 eqMode added, version attr removed");
    }
    {   // gate -40 (active) keeps its dB value; -79.4 is above the old off-threshold
        auto s = parse(xmlOf(2, P("gateThresh", -40)));
        migrateState(*s, makeCtx({}, {false, false}));
        check(near(pv(*s, "gateThresh"), -40.0), "v2 active gate untouched");
        auto t = parse(xmlOf(2, P("gateThresh", -79.4)));
        migrateState(*t, makeCtx({}, {false, false}));
        check(near(pv(*t, "gateThresh"), -79.4), "v2 -79.4 stays (> -79.5)");
        auto u = parse(xmlOf(2, P("gateThresh", -79.5)));
        migrateState(*u, makeCtx({}, {false, false}));
        check(near(pv(*u, "gateThresh"), -96.0), "v2 -79.5 -> off");
    }
    {   // v4 with a NAM that runs on channel 1: no loudness compensation; custom cab A: level untouched, built-in B compensated
        auto s = parse(xmlOf(4, P("ampChannel", 1) P("ampUseNam", 1) P("cabALevel", 1) P("cabBLevel", -2.5)));
        const int n = migrateState(*s, makeCtx({false, true, false, false}, {false, true}));
        check(n == 3, "v4 applies steps 5,6,7", std::to_string(n));
        check(near(pv(*s, "ampOutput"), 0.0), "v4 NAM runs: ampOutput 0");
        check(near(pv(*s, "cabALevel"), 1.0) && near(pv(*s, "cabBLevel"), 0.0), "v4 custom cab A kept, built-in cab B +2.5");
    }
    {   // v4: ampUseNam 0 although a model is loaded -> built-in path -> compensation; Clean channel trim -1.55 -> +1.55
        auto s = parse(xmlOf(4, P("ampChannel", 0) P("ampUseNam", 0)));
        migrateState(*s, makeCtx({true, true, true, true}, {true, true}));
        // kBuiltinTrimDb is float: -(-1.55f) = 1.5499999523 as double, so compare at float precision
        check(std::abs(pv(*s, "ampOutput") - 1.55) < 1e-6, "v4 ampUseNam=0: built-in compensation 1.55");
        check(near(pv(*s, "cabALevel"), 2.5) && near(pv(*s, "cabBLevel"), 0.0), "v4 missing cab levels start from defaults");
    }
    {   // v4 cab level clamps to [-24, 6]
        auto s = parse(xmlOf(4, P("cabALevel", 5)));
        migrateState(*s, makeCtx({}, {true, true}));
        check(near(pv(*s, "cabALevel"), 6.0), "v4 cab level clamps at +6");
    }
    {   // v6 -> v7: eqAnalog removed, eqMode untouched; v5 keeps an existing eqMode
        auto s = parse(xmlOf(6, P("eqMode", 2) P("eqAnalog", 1)));
        const int n = migrateState(*s, makeCtx({}, {false, false}));
        check(n == 1 && !has(*s, "eqAnalog") && near(pv(*s, "eqMode"), 2.0), "v6: only eqAnalog removed", std::to_string(n));
        auto t = parse(xmlOf(5, P("eqMode", 3)));
        migrateState(*t, makeCtx({}, {false, false}));
        check(near(pv(*t, "eqMode"), 3.0), "v5 keeps existing eqMode");
    }
    {   // v7: nothing applied, nothing added; attr removed
        const auto src = xmlOf(7, P("ampOutput", 3) P("eqAnalog", 1) P("cabALevel", 0));
        auto s = parse(src);
        const int n = migrateState(*s, makeCtx({}, {true, true}));
        check(n == 0 && near(pv(*s, "ampOutput"), 3.0) && has(*s, "eqAnalog") && !s->hasAttribute("t3kStateVersion"),
              "v7 is a no-op except the version attr", std::to_string(n));
    }
    {   // future version: loaded as is (legacy behaviour), attr removed
        auto s = parse(xmlOf(99, P("oct1", 80)));
        const int n = migrateState(*s, makeCtx({}, {true, true}));
        check(n == 0 && near(pv(*s, "oct1"), 80.0) && !s->hasAttribute("t3kStateVersion"), "newer version: no step applied");
    }
    {   // PARAM without value is skipped by v2, not crashed on
        auto s = parse(xmlOf(1, "<PARAM id=\"oct1\"/>" P("oct2", 10)));
        migrateState(*s, makeCtx({}, {false, false}));
        check(!s->getChildByAttribute("id", "oct1")->hasAttribute("value") && near(pv(*s, "oct2"), 6.5), "v2 skips PARAM without value");
    }
    {   // idempotence of the live format: a migrated state re-saved as v7 loads unchanged
        auto s = parse(xmlOf(1, P("oct1", 80)));
        migrateState(*s, makeCtx({}, {true, true}));
        s->setAttribute("t3kStateVersion", kCurrentStateVersion);
        auto expected = std::make_unique<juce::XmlElement>(*s);
        expected->removeAttribute("t3kStateVersion");   // loading always drops the attribute
        migrateState(*s, makeCtx({}, {true, true}));
        check(s->toString() == expected->toString(), "re-saved v7 round-trips unchanged");
    }

    // --- differential vs verbatim legacy chain (oracle 1) ---
    int diff = 0, total = 0;
    for (int ver = 0; ver <= 9; ++ver) {
        for (int nam = 0; nam < 16; ++nam) for (int cab = 0; cab < 4; ++cab) for (int ch = -1; ch < 5; ++ch) for (int use = -1; use < 2; ++use) {
            juce::String params = P("doublerSpread", 33) P("oct1", 70) P("oct2", 90) P("gateThresh", -80) P("eqAnalog", 1);
            if (ch >= 0) params += "<PARAM id=\"ampChannel\" value=\"" + juce::String(ch) + "\"/>";
            if (use >= 0) params += "<PARAM id=\"ampUseNam\" value=\"" + juce::String(use) + "\"/>";
            auto s = parse(xmlOf(ver, params));
            std::array<bool, 4> n4{(nam & 1) != 0, (nam & 2) != 0, (nam & 4) != 0, (nam & 8) != 0};
            std::array<bool, 2> c2{(cab & 1) != 0, (cab & 2) != 0};
            ++total; if (!sameAsLegacy(*s, n4, c2)) ++diff;
        }
    }
    check(diff == 0, "fixture matrix identical to legacy chain", std::to_string(total) + " cases, " + std::to_string(diff) + " differ");

    std::mt19937 rng(20261221);
    const char* ids[] = {"doublerSpread", "oct1", "oct2", "gateThresh", "ampChannel", "ampUseNam", "ampOutput", "cabALevel",
                         "cabBLevel", "eqMode", "eqAnalog", "chug", "other"};
    int fdiff = 0; const int kFuzz = 30000;
    for (int i = 0; i < kFuzz; ++i) {
        juce::XmlElement root("BUZZRIG_STATE");
        const int ver = static_cast<int>(rng() % 10);
        if (ver > 0) root.setAttribute("t3kStateVersion", ver);
        const int count = static_cast<int>(rng() % 14);
        for (int k = 0; k < count; ++k) {
            auto* e = root.createNewChildElement("PARAM");
            e->setAttribute("id", ids[rng() % 13]);
            if (rng() % 8) e->setAttribute("value", static_cast<double>(static_cast<int>(rng() % 4001) - 2000) / 20.0);
        }
        std::array<bool, 4> n4{}; std::array<bool, 2> c2{};
        for (auto& b : n4) b = rng() & 1;
        for (auto& b : c2) b = rng() & 1;
        if (!sameAsLegacy(root, n4, c2)) ++fdiff;
    }
    check(fdiff == 0, "fuzz identical to legacy chain", std::to_string(kFuzz) + " cases, " + std::to_string(fdiff) + " differ");

    // --- real saved states passed on the command line ---
    for (int a = 1; a < argc; ++a) {
        auto xml = juce::XmlDocument::parse(juce::File(argv[a]));
        if (!xml) { check(false, std::string("parse ") + argv[a]); continue; }
        // slot facts from the XML itself, as the processor derives them (no files on disk here -> models count as not loaded)
        std::array<bool, 2> c2{true, true};
        if (auto* cab = xml->getChildByName("CAB_SLOTS"))
            for (auto* e : cab->getChildIterator()) {
                const int i = e->getIntAttribute("index", -1);
                if (i >= 0 && i < 2) c2[static_cast<size_t>(i)] = !e->getBoolAttribute("isCustomIr", false);
            }
        xml->deleteAllChildElementsWithTagName("NAM_SLOTS"); xml->deleteAllChildElementsWithTagName("CAB_SLOTS");
        check(sameAsLegacy(*xml, {}, c2), std::string("real state identical to legacy: ") + argv[a],
              "v" + std::to_string(savedStateVersion(*xml)));
    }

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
