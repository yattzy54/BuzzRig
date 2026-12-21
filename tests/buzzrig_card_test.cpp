// buzzrig_card_test — module card JSON adapter (03a). Exit 0 = all PASS.
#include "card/ModuleCard.h"

#pragma clang diagnostic ignored "-Wfloat-equal"  // exact compares are intended: values are parsed literals
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

using namespace buzzrig::card;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

// §4 Module 3 (CHUG) verbatim.
static ModuleDesc chugDesc() {
    ModuleDesc d; d.module = "chug"; d.schemaVersion = 1;
    d.params = {
        {"chug",       ParamKind::Float, 0,   100, 50,  {}},
        {"low_cut",    ParamKind::Float, 40,  250, 85,  {}},
        {"focus_freq", ParamKind::Float, 80,  300, 145, {}},
        {"out_trim",   ParamKind::Float, -12, 12,  0,   {}},
        {"mode",       ParamKind::Enum,  0,   1,   0,   {"Tight", "Wide"}},
        {"bypass",     ParamKind::Bool,  0,   1,   0,   {}},
    };
    return d;
}
// Int coverage (Transpose-style semitone step).
static ModuleDesc stepDesc() {
    ModuleDesc d; d.module = "transpose"; d.schemaVersion = 2;
    d.params = {{"st", ParamKind::Int, -24, 24, 0, {}}, {"cents", ParamKind::Float, -50, 50, 0, {}}};
    return d;
}

static const char* kSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789ABCDEF";

static void expectReject(const ModuleDesc& d, const std::string& name, const std::string& json) {
    const auto r = parseCard(json, d);
    check(! r.ok && ! r.error.empty(), "reject: " + name, r.error);
}

int main() {
    const auto d = chugDesc();

    { // spec example verbatim
        const auto r = parseCard(R"({"schemaVersion":1,"module":"chug","params":{"chug":50,"bypass":false},"assets":[]})", d);
        check(r.ok && r.card.values[0] == 50 && r.card.values[5] == 0, "spec example parses");
        check(r.ok && r.card.values[1] == 85 && r.card.values[2] == 145 && r.card.values[4] == 0,
              "missing params take factory defaults");
    }
    { // minimal card, no params/assets
        const auto r = parseCard(R"({"schemaVersion":1,"module":"chug"})", d);
        const auto def = defaultCard(d);
        check(r.ok && r.card.values == def.values && r.card.assets.empty(), "minimal card == defaults");
    }
    { // unknown fields ignored (top level, params, asset entry); secrets are not carried
        const auto r = parseCard(R"({"schemaVersion":1,"module":"chug","token":"SECRET","future":{"a":1},
            "params":{"chug":10,"zzz":5,"mode":"Wide"},
            "assets":[{"id":"ir1","path":"ir/a.wav","sha256":")" + std::string(kSha) + R"(","extra":true}]})", d);
        check(r.ok && r.card.values[0] == 10 && r.card.values[4] == 1, "unknown fields ignored, enum key -> index");
        check(r.ok && r.card.assets.size() == 1 && r.card.assets[0].sha256 == juce::String(kSha).toLowerCase().toStdString(),
              "asset parsed, sha256 lower-cased");
        check(r.ok && serializeCard(r.card, d).containsIgnoreCase("SECRET") == false, "serialize never emits unknown/secret fields");
    }
    { // range edges accepted
        const auto r = parseCard(R"({"schemaVersion":1,"module":"chug","params":{"chug":0,"low_cut":250,"focus_freq":80,"out_trim":-12}})", d);
        check(r.ok && r.card.values[0] == 0 && r.card.values[1] == 250 && r.card.values[3] == -12, "range bounds inclusive");
        const auto r2 = parseCard(R"({"schemaVersion":1,"module":"chug","params":{"chug":100,"out_trim":12.0,"bypass":true,"mode":"Tight"}})", d);
        check(r2.ok && r2.card.values[0] == 100 && r2.card.values[3] == 12 && r2.card.values[5] == 1, "upper bounds + bool true");
    }
    { // round trip
        Card c = defaultCard(d);
        c.values = {37.5, 123.25, 201.125, -3.75, 1, 1};
        c.assets.push_back({"nam1", "full", "models/x/a.nam", std::string(64, 'a')});
        const auto txt = serializeCard(c, d);
        const auto r = parseCard(txt, d);
        bool same = r.ok && r.card.values == c.values && r.card.assets.size() == 1
                    && r.card.assets[0].id == "nam1" && r.card.assets[0].variant == "full"
                    && r.card.assets[0].path == "models/x/a.nam" && r.card.assets[0].sha256 == std::string(64, 'a');
        check(same, "serialize -> parse round trip is exact", r.error);
        const auto txt2 = serializeCard(r.card, d);
        check(txt2 == txt, "re-serialize is byte-identical");
    }

    { // trailing whitespace is fine; braces/quotes inside strings must not confuse the tail check
        const auto r = parseCard("  {\"schemaVersion\":1,\"module\":\"chug\",\"note\":\"} \\\" {\"}\n\t ", d);
        check(r.ok, "whitespace around root + braces inside strings accepted", r.error);
    }

    // ---- rejections (every one must return no card) ----
    expectReject(d, "empty string", "");
    expectReject(d, "malformed JSON", R"({"schemaVersion":1,"module":"chug")");
    expectReject(d, "trailing garbage", R"({"schemaVersion":1,"module":"chug"} xyz)");
    expectReject(d, "root array", R"([1,2,3])");
    expectReject(d, "no schemaVersion", R"({"module":"chug"})");
    expectReject(d, "schemaVersion string", R"({"schemaVersion":"1","module":"chug"})");
    expectReject(d, "schemaVersion fractional", R"({"schemaVersion":1.5,"module":"chug"})");
    expectReject(d, "schemaVersion 0", R"({"schemaVersion":0,"module":"chug"})");
    expectReject(d, "newer schemaVersion", R"({"schemaVersion":2,"module":"chug"})");
    expectReject(d, "foreign module", R"({"schemaVersion":1,"module":"grind"})");
    expectReject(d, "module missing", R"({"schemaVersion":1})");
    expectReject(d, "module not string", R"({"schemaVersion":1,"module":7})");
    expectReject(d, "params not object", R"({"schemaVersion":1,"module":"chug","params":[1]})");
    expectReject(d, "params null", R"({"schemaVersion":1,"module":"chug","params":null})");
    expectReject(d, "float as string", R"({"schemaVersion":1,"module":"chug","params":{"chug":"50"}})");
    expectReject(d, "float as bool", R"({"schemaVersion":1,"module":"chug","params":{"chug":true}})");
    expectReject(d, "float null", R"({"schemaVersion":1,"module":"chug","params":{"out_trim":null}})");
    expectReject(d, "above max", R"({"schemaVersion":1,"module":"chug","params":{"chug":100.001}})");
    expectReject(d, "below min", R"({"schemaVersion":1,"module":"chug","params":{"low_cut":39.99}})");
    expectReject(d, "overflow to +inf", R"({"schemaVersion":1,"module":"chug","params":{"chug":1e999}})");
    expectReject(d, "overflow to -inf", R"({"schemaVersion":1,"module":"chug","params":{"out_trim":-1e999}})");
    expectReject(d, "NaN literal", R"({"schemaVersion":1,"module":"chug","params":{"chug":NaN}})");
    expectReject(d, "NaN string", R"({"schemaVersion":1,"module":"chug","params":{"chug":"NaN"}})");
    expectReject(d, "unknown enum key", R"({"schemaVersion":1,"module":"chug","params":{"mode":"Narrow"}})");
    expectReject(d, "enum as index", R"({"schemaVersion":1,"module":"chug","params":{"mode":1}})");
    expectReject(d, "enum key wrong case", R"({"schemaVersion":1,"module":"chug","params":{"mode":"tight"}})");
    expectReject(d, "bool as number", R"({"schemaVersion":1,"module":"chug","params":{"bypass":1}})");
    expectReject(d, "bool as string", R"({"schemaVersion":1,"module":"chug","params":{"bypass":"false"}})");
    // partial-application guard: first params valid, the LAST one invalid
    expectReject(d, "valid params then one invalid (atomic)",
                 R"({"schemaVersion":1,"module":"chug","params":{"chug":10,"low_cut":100,"focus_freq":150,"out_trim":1,"mode":"Wide","bypass":"yes"}})");
    expectReject(d, "valid params then invalid asset (atomic)",
                 R"({"schemaVersion":1,"module":"chug","params":{"chug":10},"assets":[{"id":"a","path":"../x","sha256":")" + std::string(kSha) + R"("}]})");
    expectReject(d, "assets not array", R"({"schemaVersion":1,"module":"chug","assets":{}})");
    expectReject(d, "asset not object", R"({"schemaVersion":1,"module":"chug","assets":[1]})");
    expectReject(d, "asset no id", R"({"schemaVersion":1,"module":"chug","assets":[{"path":"a.wav","sha256":")" + std::string(kSha) + R"("}]})");
    expectReject(d, "asset no sha", R"({"schemaVersion":1,"module":"chug","assets":[{"id":"a","path":"a.wav"}]})");
    expectReject(d, "asset sha short", R"({"schemaVersion":1,"module":"chug","assets":[{"id":"a","path":"a.wav","sha256":"abcd"}]})");
    expectReject(d, "asset sha non-hex", R"({"schemaVersion":1,"module":"chug","assets":[{"id":"a","path":"a.wav","sha256":")" + std::string(63, 'a') + R"(g"}]})");
    for (const char* bad : {"/etc/passwd", "../x.wav", "a/../../x", "a/./b", "a//b", "C:/x.wav", "a\\\\b", "~/x", "", "a/"})
        expectReject(d, std::string("asset path '") + bad + "'",
                     std::string(R"({"schemaVersion":1,"module":"chug","assets":[{"id":"a","path":")") + bad
                         + R"(","sha256":")" + kSha + R"("}]})");

    // ---- Int kind + older schema accepted by a newer reader ----
    const auto s = stepDesc();
    {
        const auto r = parseCard(R"({"schemaVersion":1,"module":"transpose","params":{"st":-7,"cents":12.5}})", s);
        check(r.ok && r.card.values[0] == -7 && r.card.values[1] == 12.5, "int param + older schemaVersion accepted");
        const auto r2 = parseCard(R"({"schemaVersion":2,"module":"transpose","params":{"st":24}})", s);
        check(r2.ok && r2.card.values[0] == 24, "current schemaVersion accepted");
    }
    expectReject(s, "int fractional", R"({"schemaVersion":1,"module":"transpose","params":{"st":3.5}})");
    expectReject(s, "int out of range", R"({"schemaVersion":1,"module":"transpose","params":{"st":25}})");
    expectReject(s, "schemaVersion 3 vs reader 2", R"({"schemaVersion":3,"module":"transpose"})");

    // ---- mutation sweep: no crash, and anything accepted is fully in range ----
    {
        const std::string base = serializeCard(defaultCard(d), d).toStdString();
        uint32_t rng = 12345u;
        auto next = [&] { rng = rng * 1664525u + 1013904223u; return rng >> 8; };
        int accepted = 0, rejected = 0; bool allInRange = true;
        for (int it = 0; it < 20000; ++it) {
            std::string m = base;
            const int nm = 1 + static_cast<int>(next() % 3);
            for (int k = 0; k < nm; ++k) {
                const size_t pos = next() % m.size();
                switch (next() % 3) {
                    case 0: m[pos] = static_cast<char>(32 + next() % 95); break;
                    case 1: m.erase(pos, 1); break;
                    default: m.insert(pos, 1, static_cast<char>(32 + next() % 95)); break;
                }
            }
            const auto r = parseCard(m, d);
            if (! r.ok) { ++rejected; continue; }
            ++accepted;
            for (size_t i = 0; i < d.params.size(); ++i) {
                const auto& p = d.params[i]; const double v = r.card.values[i];
                if (! std::isfinite(v) || v < p.min || v > p.max) allInRange = false;
            }
        }
        check(allInRange, "mutation sweep: every accepted card is finite and in range",
              std::to_string(accepted) + " accepted / " + std::to_string(rejected) + " rejected of 20000");
        check(rejected > 0, "mutation sweep actually rejects corrupted input");
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
