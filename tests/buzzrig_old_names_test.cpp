// buzzrig_old_names_test - 24-names: choices, cabinets and one satellite were renamed. What was written with the old names is
// still read: text sent by a host, preset files of the Grit satellite, the cabinet names inside a saved project. The old
// names themselves are not shown in any parameter, program, cabinet or tooltip. Exit 0 = all PASS.
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/TipTexts.h"
#include "satellite/GrindSatelliteProcessor.h"

#include <CoreFoundation/CoreFoundation.h>
#include <juce_events/juce_events.h>

#include <cmath>
#include <iostream>
#include <vector>

using buzzrig::BuzzRigProcessor;
using Satellite = buzzrig::satellite::GrindSatelliteProcessor;
namespace P = buzzrig::param;

namespace {
int g_pass = 0, g_fail = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
}
int fromText(const juce::RangedAudioParameter& p, const juce::String& text) {
    return juce::roundToInt(p.convertFrom0to1(p.getValueForText(text)));
}

void hostText() {
    BuzzRigProcessor proc;
    int renamedLists = 0;
    for (auto* base : proc.getParameters()) {
        auto* c = dynamic_cast<juce::AudioParameterChoice*>(base);
        if (c == nullptr) continue;
        const auto old = BuzzRigProcessor::getOldChoiceNames(c->getParameterID());
        if (old.isEmpty()) continue;
        ++renamedLists;
        juce::StringArray wrong;
        for (int i = 0; i < c->choices.size(); ++i) {
            if (fromText(*c, c->choices[i]) != i) wrong.add(c->choices[i]);
            if (i >= old.size() || fromText(*c, old[i]) != i) wrong.add(old[i]);
        }
        check(wrong.isEmpty() && old.size() == c->choices.size() && old != c->choices,
              "H1 " + c->getParameterID() + ": the present and the old text give the same choice", wrong.joinIntoString(", "));
    }
    check(renamedLists == 5, "H2 five renamed lists", juce::String(renamedLists));
}

void satellite() {
    const char* old[] = {"Grind", "Tight Mid", "Pre-EQ"};
    for (int i = 0; i < 3; ++i) {
        Satellite p;
        auto& mode = *p.getValueTreeState().getParameter("mode");
        mode.setValueNotifyingHost(mode.convertTo0to1(static_cast<float>((i + 1) % 3)));
        std::string error;
        const bool ok = p.importPresetJson(R"({"schemaVersion":1,"module":"grind","params":{"grind":40,"mode":")" + juce::String(old[i])
                                               + R"("},"assets":[]})", error);
        check(ok && juce::roundToInt(mode.convertFrom0to1(mode.getValue())) == i && fromText(mode, old[i]) == i,
              juce::String("G1 an old preset file and an old host text: ") + old[i], error);
    }
    Satellite p;
    std::string error;
    const auto json = p.exportPresetJson();
    check(json.contains("\"Grit\"") && !json.contains("\"Grind\"") && p.importPresetJson(json, error), "G2 a new file holds the new name and is read", error);
    check(!p.importPresetJson(R"({"schemaVersion":1,"module":"grind","params":{"mode":"grind"},"assets":[]})", error), "G3 an unknown name is still refused");
}

// The state as the build before 24-names wrote it: only the names of the built-in cabinets differ.
juce::MemoryBlock withOldCabNames(const juce::MemoryBlock& state, int& renamed) {
    auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    std::function<void(juce::XmlElement&)> walk = [&](juce::XmlElement& e) {
        for (auto* child : e.getChildIterator()) {
            if (child->hasTagName("CAB") && !child->getBoolAttribute("isCustomIr")) {
                const int preset = child->getIntAttribute("builtinPreset");
                if (preset == 1) child->setAttribute("displayName", "Built-in: Rust 4x12 Modern (Dynamic 57 + 421)");
                if (preset == 2) child->setAttribute("displayName", "Built-in: Hot 4x12 Oversized (Modern 4x12)");
                renamed += preset == 1 || preset == 2;
            }
            walk(*child);
        }
    };
    walk(*xml);
    juce::MemoryBlock out;
    juce::AudioProcessor::copyXmlToBinary(*xml, out);
    return out;
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }
juce::MemoryBlock save(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}

void project() {
    juce::MemoryBlock now;
    {
        BuzzRigProcessor p;
        p.setCurrentProgram(0);
        p.performHousekeeping();
        p.selectAbSide(1); // side B starts as a copy, A is stored
        now = save(p);
    }
    int renamed = 0;
    const auto old = withOldCabNames(now, renamed);
    check(renamed == 4 && old != now, "P1 a project with the old cabinet names on both sides", juce::String(renamed));
    BuzzRigProcessor q;
    load(q, old);
    const auto status = q.getProgramStatus();
    check(status.index == 0 && !status.modified, "P2 the program is recognised and not marked as changed");
    check(q.getCabSlotInfo(0).displayName == buzzrig::DualCabIR::getBuiltinName(2), "P3 the cabinet shows its present name", q.getCabSlotInfo(0).displayName);

    // Equal sides: a switch exchanges nothing, so the rig is not put in place again (and the sound is not faded).
    const auto before = q.getProgramStatus().rig;
    q.selectAbSide(0);
    for (int i = 0; i < 400 && q.getAbStatus().busy; ++i) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
        q.performHousekeeping();
    }
    check(q.getAbStatus().active == 0 && !q.getAbStatus().busy && q.getProgramStatus().rig == before,
          "P4 equal sides that differ only in an old cabinet name count as equal");
}

void shownNames() {
    static const char* const kGone[] = {"API", "550B", "SSL", "4000", "Neve", "1073", "Marinair", "HM-2", "DRT", "Grind", "WOW", "Blade", "Fatso", "Rust", "Hot", "POG", "242", "292"};
    juce::StringArray texts, found;
    auto params = [&texts](juce::AudioProcessor& proc) {
        for (auto* p : proc.getParameters()) {
            texts.add(p->getName(128));
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p)) texts.addArray(c->choices);
        }
    };
    BuzzRigProcessor rig;
    Satellite sat;
    params(rig);
    params(sat);
    texts.add(sat.getName());
    texts.addArray(BuzzRigProcessor::getFactoryPresetNames());
    for (int i = 0; i < buzzrig::DualCabIR::kNumBuiltinPresets; ++i) texts.add(buzzrig::DualCabIR::getBuiltinName(i));
    for (const auto& t : buzzrig::tips::kParams) texts.add(t.text);
    for (const auto& t : buzzrig::tips::kControls) texts.add(t.text);
    for (const auto& t : texts)
        for (const char* word : kGone)
            if (t.containsWholeWordIgnoreCase(word)) found.add(t);
    check(texts.size() > 500 && found.isEmpty(), "N1 no old name in parameters, programs, cabinets and tooltips", found.joinIntoString(" | "));
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    hostText();
    satellite();
    project();
    shownNames();
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
