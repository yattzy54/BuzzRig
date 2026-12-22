// buzzrig_params_test — ModuleDesc -> JUCE parameter registration (03b). Exit 0 = all PASS.
#include "card/ModuleParams.h"

#pragma clang diagnostic ignored "-Wfloat-equal"
#include <cmath>
#include <iostream>
#include <set>
#include <string>

using namespace buzzrig::card;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

struct Dummy : juce::AudioProcessor {
    Dummy(juce::AudioProcessorValueTreeState::ParameterLayout l)
        : AudioProcessor(BusesProperties().withInput("i", juce::AudioChannelSet::stereo()).withOutput("o", juce::AudioChannelSet::stereo())),
          apvts(*this, nullptr, "T", std::move(l)) {}
    const juce::String getName() const override { return "t"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    juce::AudioProcessorValueTreeState apvts;
};

// Stand-in for the "existing" BuzzRig list: ids/order/versions must survive an append untouched.
static ParamList legacyList() {
    ParamList p;
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"chug", 1}, "Chug", juce::NormalisableRange<float>(0, 100, 1), 0.f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"octOn", 1}, "Oct", false));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"mode", 1}, "Mode", juce::StringArray{"a", "b"}, 0));
    return p;
}
static std::vector<std::string> ids(const ParamList& l) {
    std::vector<std::string> r;
    for (auto& p : l) r.push_back(p->getParameterID().toStdString());
    return r;
}
static juce::AudioProcessorValueTreeState::ParameterLayout toLayout(ParamList&& l) {
    juce::AudioProcessorValueTreeState::ParameterLayout lay;
    for (auto& p : l) lay.add(std::move(p));
    return lay;
}

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    const auto desc = chugModuleDesc();
    std::string err;

    // --- 1. §4 descriptor verbatim -------------------------------------------------------------
    {
        bool ok = desc.module == "chug" && desc.params.size() == 7;
        const char* want[] = {"chug", "low_cut", "focus_freq", "out_trim", "mode", "bypass", "sub_mix"};   // sub_mix appended last (04-sub)
        const double mn[] = {0, 40, 80, -12, 0, 0, 0}, mx[] = {100, 250, 300, 12, 1, 1, 100}, df[] = {50, 85, 145, 0, 0, 0, 0};
        for (size_t i = 0; i < 7 && ok; ++i)
            ok = desc.params[i].id == want[i] && desc.params[i].min == mn[i] && desc.params[i].max == mx[i] && desc.params[i].def == df[i];
        check(ok, "chug descriptor = §4 (ids, order, ranges, defaults)");
    }

    // --- 2. satellite registration (no prefix, version 1) --------------------------------------
    {
        ParamList l;
        const bool ok = appendModuleParams(l, desc, chugRegisterOptions("", 1), err);
        check(ok && l.size() == 7, "satellite: 7 params registered", err);
        bool same = ok;
        for (size_t i = 0; i < l.size() && same; ++i) same = l[i]->getParameterID().toStdString() == desc.params[i].id;
        check(same, "satellite: host ids == descriptor ids in order");
        Dummy d(toLayout(std::move(l)));
        bool defs = true;
        for (auto& p : desc.params) {
            auto* h = d.apvts.getParameter(p.id);
            defs = defs && h != nullptr && std::abs(normalisedToCardValue(*h, h->getDefaultValue()) - p.def) < 1e-4;
        }
        check(defs, "satellite: host defaults == descriptor defaults (physical units)");
        auto* mode = dynamic_cast<juce::AudioParameterChoice*>(d.apvts.getParameter("mode"));
        check(mode && mode->choices == juce::StringArray{"Tight", "Wide"}, "enum order Tight, Wide preserved");
        check(dynamic_cast<juce::AudioParameterBool*>(d.apvts.getParameter("bypass")) != nullptr, "bypass is Bool");
        auto* lc = dynamic_cast<juce::AudioParameterFloat*>(d.apvts.getParameter("low_cut"));
        check(lc && lc->range.start == 40.f && lc->range.end == 250.f && lc->getLabel() == "Hz", "low_cut range 40..250 Hz");
    }

    // --- 3. embedded: prefix + versionHint, appended after existing params ---------------------
    {
        ParamList l = legacyList();
        const auto before = ids(l);
        const bool ok = appendModuleParams(l, desc, chugRegisterOptions("chugAdv_", 3), err);
        check(ok && l.size() == before.size() + 7, "embedded: appended 7 after 3 existing", err);
        bool prefixOk = true, verOk = true, headOk = true;
        for (size_t i = 0; i < before.size(); ++i) headOk = headOk && ids(l)[i] == before[i] && l[i]->getParameterID() == juce::String(before[i]);
        for (size_t i = 0; i < 7; ++i) {
            auto& p = *l[before.size() + i];
            prefixOk = prefixOk && p.getParameterID().toStdString() == "chugAdv_" + desc.params[i].id;
            verOk = verOk && dynamic_cast<juce::AudioProcessorParameterWithID&>(p).getVersionHint() == 3;
        }
        for (size_t i = 0; i < before.size(); ++i) verOk = verOk && l[i]->getVersionHint() == 1;
        check(headOk, "embedded: existing ids and order unchanged");
        check(prefixOk, "embedded: new ids carry the namespace prefix, descriptor order");
        check(verOk, "embedded: new params versionHint 3, old stay 1");
        // "chug" (legacy) and "chugAdv_chug" coexist: namespace prevents collision
        check(ids(l)[0] == "chug" && ids(l)[3] == "chugAdv_chug", "legacy 'chug' and 'chugAdv_chug' coexist");
    }

    // --- 4. atomic failure paths ---------------------------------------------------------------
    {
        ParamList l = legacyList();
        const auto before = ids(l);
        bool ok = appendModuleParams(l, desc, chugRegisterOptions("", 1), err);   // "chug" and "mode" collide
        check(!ok && err.find("duplicate") != std::string::npos && ids(l) == before, "collision with existing id: rejected, list untouched", err);

        auto o = chugRegisterOptions("x_", 1); o.info.pop_back();
        ok = appendModuleParams(l, desc, o, err);
        check(!ok && ids(l) == before, "info size mismatch: rejected, list untouched", err);

        o = chugRegisterOptions("x_", 0);
        ok = appendModuleParams(l, desc, o, err);
        check(!ok && ids(l) == before, "versionHint 0: rejected", err);

        auto bad = desc; bad.params.back().id = "mode";  // duplicate inside the descriptor itself, LAST param
        bad.params[4].id = "mode";
        ok = appendModuleParams(l, bad, chugRegisterOptions("x_", 1), err);
        check(!ok && ids(l) == before, "duplicate inside descriptor (last param): nothing added", err);

        bad = desc; bad.params[1].min = 300;           // min > max
        ok = appendModuleParams(l, bad, chugRegisterOptions("x_", 1), err);
        check(!ok && ids(l) == before, "inverted float range: rejected", err);

        bad = desc; bad.params[4].enumKeys = {"only"};
        ok = appendModuleParams(l, bad, chugRegisterOptions("x_", 1), err);
        check(!ok && ids(l) == before, "enum with one key: rejected", err);

        bad = desc; bad.params[1].def = 10;             // default below min
        ok = appendModuleParams(l, bad, chugRegisterOptions("x_", 1), err);
        check(!ok && ids(l) == before, "default outside range: rejected", err);

        bad = desc; bad.params[5].id = "bypass";
        auto o2 = chugRegisterOptions("x_", 1); o2.info[5].name.clear();
        ok = appendModuleParams(l, bad, o2, err);
        check(!ok && ids(l) == before, "empty display name: rejected", err);
    }

    // --- 4b. Sub Mix (04-sub-limit, R8): range stays 0..100, host text stops at 50 --------------------------
    {
        ParamList l;
        appendModuleParams(l, desc, chugRegisterOptions("", 1), err);
        Dummy d(toLayout(std::move(l)));
        auto* sub = d.apvts.getParameter("sub_mix");
        auto text = [&](float v) { return sub->getText(sub->convertTo0to1(v), 0); };
        check(text(0) == "0" && text(25) == "25" && text(49) == "49" && text(50) == "50",
              "sub_mix host text up to 50 is unchanged", (text(25) + " / " + text(50)).toStdString());
        check(text(51) == "50" && text(70) == "50" && text(100) == "50", "sub_mix host text above 50 shows 50",
              (text(51) + " / " + text(70) + " / " + text(100)).toStdString());
        check(sub->convertFrom0to1(sub->getValueForText("70")) == 70.0f && sub->convertFrom0to1(sub->getValueForText("30 %")) == 30.0f,
              "sub_mix text parsing is unchanged");
        auto* chug = d.apvts.getParameter("chug");
        check(chug->getText(chug->convertTo0to1(70.0f), 0) == "70", "other parameters keep their text above 50");
    }

    // --- 5. card <-> host round trip through a real APVTS --------------------------------------
    {
        ParamList l;
        appendModuleParams(l, desc, chugRegisterOptions("", 1), err);
        const auto opts = chugRegisterOptions("", 1);
        Dummy d(toLayout(std::move(l)));
        const char* json = R"({"schemaVersion":1,"module":"chug","params":{"chug":37,"low_cut":120,"focus_freq":200,"out_trim":-3.5,"mode":"Wide","bypass":true,"sub_mix":63}})";
        auto r = parseCard(json, desc);
        check(r.ok, "card parses against shared descriptor", r.error);
        for (size_t i = 0; i < desc.params.size(); ++i) {
            auto* h = d.apvts.getParameter(desc.params[i].id);
            h->setValueNotifyingHost(cardValueToNormalised(*h, r.card.values[i]));
        }
        Card back = r.card;
        double worst = 0;
        for (size_t i = 0; i < desc.params.size(); ++i) {
            auto* h = d.apvts.getParameter(desc.params[i].id);
            back.values[i] = hostRawToCardValue(desc.params[i], opts.info[i], d.apvts.getRawParameterValue(desc.params[i].id)->load());
            worst = std::max(worst, std::abs(back.values[i] - r.card.values[i]));
            (void)h;
        }
        check(worst == 0.0, "on-grid card -> host -> card values identical (exact)", "worst=" + std::to_string(worst));
        check(serializeCard(back, desc) == serializeCard(r.card, desc), "host raw -> serializeCard reproduces the card byte for byte",
              serializeCard(back, desc).toStdString() + " vs " + serializeCard(r.card, desc).toStdString());

        // off-grid: host quantises to its step (documented in 03a: the card does not enforce a step)
        auto* chug = d.apvts.getParameter("chug");
        chug->setValueNotifyingHost(cardValueToNormalised(*chug, 37.4));
        const float q = d.apvts.getRawParameterValue("chug")->load();
        check(std::abs(q - 37.0f) < 1e-4f, "off-grid 37.4 -> host snaps to step 1 (37)", "got " + std::to_string(q));

        // boundaries and extremes
        bool edge = true;
        for (auto& p : desc.params) {
            auto* h = d.apvts.getParameter(p.id);
            h->setValueNotifyingHost(cardValueToNormalised(*h, p.min));
            edge = edge && std::abs(d.apvts.getRawParameterValue(p.id)->load() - static_cast<float>(p.min)) < 1e-4f;
            h->setValueNotifyingHost(cardValueToNormalised(*h, p.max));
            edge = edge && std::abs(d.apvts.getRawParameterValue(p.id)->load() - static_cast<float>(p.max)) < 1e-4f;
        }
        check(edge, "min and max of every param reachable exactly through normalised host values");

        // normalised endpoints map to descriptor min/max
        bool norm = true;
        for (auto& p : desc.params) {
            auto* h = d.apvts.getParameter(p.id);
            norm = norm && std::abs(normalisedToCardValue(*h, 0.f) - p.min) < 1e-4 && std::abs(normalisedToCardValue(*h, 1.f) - p.max) < 1e-4;
        }
        check(norm, "normalised 0/1 <-> min/max for all kinds");
    }

    // --- 5b. full out_trim grid (241 points, step 0.1 dB) and low_cut/focus grids through the host ------
    {
        ParamList l;
        appendModuleParams(l, desc, chugRegisterOptions("", 1), err);
        Dummy d(toLayout(std::move(l)));
        const auto opts = chugRegisterOptions("", 1);
        int bad = 0, n = 0; std::string first;
        auto sweep = [&](size_t idx, double lo, double hi, double step, int decimals) {
            auto* h = d.apvts.getParameter(desc.params[idx].id);
            const double sc = std::pow(10.0, decimals);
            const long k = std::lround((hi - lo) / step);
            for (long i = 0; i <= k; ++i) {
                const double v = std::round((lo + static_cast<double>(i) * step) * sc) / sc;
                h->setValueNotifyingHost(cardValueToNormalised(*h, v));
                const double back = hostRawToCardValue(desc.params[idx], opts.info[idx], d.apvts.getRawParameterValue(desc.params[idx].id)->load());
                ++n;
                if (back != v) { ++bad; if (first.empty()) first = desc.params[idx].id + " " + std::to_string(v) + " -> " + std::to_string(back); }
            }
        };
        sweep(3, -12, 12, 0.1, 1); sweep(0, 0, 100, 1, 0); sweep(1, 40, 250, 1, 0); sweep(2, 80, 300, 1, 0);
        check(bad == 0, "grid sweep card->host->card exact (" + std::to_string(n) + " points)", first);
    }

    // --- 6. two modules in one list (BuzzRig embeds several) -----------------------------------
    {
        ParamList l = legacyList();
        bool a = appendModuleParams(l, desc, chugRegisterOptions("chugAdv_", 2), err);
        bool b = appendModuleParams(l, desc, chugRegisterOptions("chugSat_", 2), err);
        auto v = ids(l);
        std::set<std::string> u(v.begin(), v.end());
        check(a && b && u.size() == v.size() && v.size() == 17, "two namespaces side by side, 17 unique ids", err);
        bool again = appendModuleParams(l, desc, chugRegisterOptions("chugAdv_", 2), err);
        check(!again && l.size() == 17, "same namespace twice: rejected, nothing added");
    }

    // --- 7. AudioParameterInt coverage (Transpose-style) ---------------------------------------
    {
        ModuleDesc t; t.module = "transpose";
        t.params = {{"st", ParamKind::Int, -24, 24, 0, {}}};
        RegisterOptions o; o.idPrefix = "t_"; o.versionHint = 1; o.info = {{"Semitones", "st", 1, 1}};
        ParamList l;
        const bool ok = appendModuleParams(l, t, o, err);
        Dummy d(toLayout(std::move(l)));
        auto* h = d.apvts.getParameter("t_st");
        h->setValueNotifyingHost(cardValueToNormalised(*h, -7));
        check(ok && std::abs(d.apvts.getRawParameterValue("t_st")->load() + 7.f) < 1e-4f, "Int param -7 st round trip", err);
        t.params[0].def = 0.5;
        ParamList l2;
        check(!appendModuleParams(l2, t, o, err) && l2.empty(), "non-integer Int default rejected");
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
