// buzzrig_synth_ui_test — the SYNTH tab (16-ui-synth-controls), headless: the real editor. Every parameter of the satellite's
// Guitar Synth has one control with its range, default and choices; the controls write their own parameter, work from the
// keyboard, are MIDI Learn targets and have a tip; the windows say what sounds, and a released note fades by RELEASE before
// the tab says WAITING; showing the tab plays nothing and changes nothing. With an argument: a directory for PNG pictures.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/IntegrationWidgets.h"
#include "satellite/SynthSatelliteProcessor.h" // the real parameters the tab must match

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;
using Nav = buzzrig::SignalChainNavBar;

namespace {
int g_pass = 0, g_fail = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? juce::String() : "  [" + detail + "]") << "\n";
}
template <typename T> T* firstOf(juce::Component& c) {
    for (auto* child : c.getChildren()) {
        if (auto* t = dynamic_cast<T*>(child)) return t;
        if (auto* t = firstOf<T>(*child)) return t;
    }
    return nullptr;
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* t = byId(*child, id)) return t;
    }
    return nullptr;
}
int countId(juce::Component& c, const juce::String& id) {
    int n = 0;
    for (auto* child : c.getChildren()) n += (child->getComponentID() == id ? 1 : 0) + countId(*child, id);
    return n;
}
void set(BuzzRigProcessor& p, const juce::String& id, float value) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(value));
}
std::vector<float> values(BuzzRigProcessor& p) {
    std::vector<float> v;
    for (auto* prm : p.getParameters()) v.push_back(prm->getValue());
    return v;
}
void tick(BuzzRigEditor& e) { ((juce::Timer*) &e)->timerCallback(); } // private base
void render(BuzzRigProcessor& p, int blocks, const juce::MidiMessage* first = nullptr) {
    juce::AudioBuffer<float> buffer(juce::jmax(p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), 512);
    juce::MidiBuffer midi;
    if (first != nullptr) midi.addEvent(*first, 0);
    for (int b = 0; b < blocks; ++b) {
        buffer.clear();
        p.processBlock(buffer, midi);
        midi.clear();
    }
}
void png(BuzzRigEditor& e, const juce::File& file) {
    file.deleteFile();
    juce::FileOutputStream out(file);
    juce::PNGImageFormat().writeImageToStream(e.createComponentSnapshot(e.getLocalBounds(), true, 2.0f), out);
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    if (argc > 1) shots.createDirectory();
    BuzzRigProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.setNonRealtime(true);
    proc.prepareToPlay(48000.0, 512);
    buzzrig::satellite::SynthSatelliteProcessor satellite;
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    auto* nav = firstOf<Nav>(*editor);
    auto* tab = firstOf<buzzrig::SynthTab>(*editor);
    check(nav != nullptr && tab != nullptr, "S0 the SYNTH tab exists");
    if (nav == nullptr || tab == nullptr) return 1;
    const auto untouched = values(proc);
    nav->onSelectTab(Nav::Synth);
    tick(*editor);
    check(values(proc) == untouched && !tab->shown().on && tab->noteHint() == "SYNTH IS OFF", "S1 opening SYNTH changes nothing; it starts switched off");

    juce::StringArray set_, data, missing, faults;
    int parameters = 0;
    auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
    learn->setToggleState(true, juce::sendNotificationSync);
    const auto targets = firstOf<buzzrig::MidiLearnLayer>(*editor)->targets();
    learn->setToggleState(false, juce::sendNotificationSync);
    for (auto* prm : satellite.getParameters()) {
        auto* real = dynamic_cast<juce::RangedAudioParameter*>(prm);
        const auto id = "synth_" + real->paramID;
        ++parameters;
        if (countId(*tab, id) != 1) { set_.add(id + " x" + juce::String(countId(*tab, id))); continue; }
        auto* control = byId(*tab, id);
        auto* own = dynamic_cast<juce::RangedAudioParameter*>(proc.getAPVTS().getParameter(id));
        if (std::none_of(targets.begin(), targets.end(), [&](const auto& t) { return t.paramId == id; })) missing.add(id);
        auto* tip = dynamic_cast<juce::TooltipClient*>(control);
        if (tip == nullptr || tip->getTooltip().isEmpty()) faults.add(id + " no tip");
        const auto was = values(proc);
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(real)) {
            auto* sw = dynamic_cast<buzzrig::ModeSwitch*>(control);
            if (sw == nullptr || sw->items().size() != choice->choices.size() // the tab writes them short, in capitals
                || sw->getSelectedIndex() != juce::roundToInt(real->convertFrom0to1(real->getDefaultValue()))) { data.add(id + " choices or default"); continue; }
            sw->keyPressed(juce::KeyPress(sw->getSelectedIndex() == 0 ? juce::KeyPress::rightKey : juce::KeyPress::leftKey));
        } else if (dynamic_cast<juce::AudioParameterBool*>(real) != nullptr) {
            auto* b = dynamic_cast<juce::Button*>(control);
            if (b == nullptr) { data.add(id + " is not a button"); continue; }
            b->setToggleState(true, juce::dontSendNotification);
            b->onClick();
        } else {
            auto* s = dynamic_cast<juce::Slider*>(control);
            const auto& range = real->getNormalisableRange();
            if (s == nullptr) { data.add(id + " is not a knob"); continue; }
            if (static_cast<float>(s->getMinimum()) != range.start || static_cast<float>(s->getMaximum()) != range.end) data.add(id + " range");
            if (std::abs(s->getValue() - static_cast<double>(real->convertFrom0to1(real->getDefaultValue()))) > 1.0e-3) data.add(id + " default");
            if (static_cast<float>(s->getSkewFactor()) != range.skew) data.add(id + " skew");
            if (!s->getWantsKeyboardFocus()) faults.add(id + " takes no keyboard");
            s->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
        }
        const auto now = values(proc);
        int moved = 0;
        for (int i = 0; i < static_cast<int>(now.size()); ++i)
            if (now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) moved += proc.getParameters()[i] == own ? 1 : 100;
        if (moved != 1) faults.add(id + " moved " + juce::String(moved));
        own->setValueNotifyingHost(own->getDefaultValue());
    }
    check(parameters == 13 && set_.isEmpty(), "S2 every parameter of the satellite has exactly one control", set_.joinIntoString("; "));
    check(data.isEmpty(), "S3 ranges, defaults, skews and choices are those of the satellite", data.joinIntoString("; "));
    check(missing.isEmpty(), "S4 every control is a MIDI Learn target", missing.joinIntoString(" "));
    check(faults.isEmpty(), "S5 each control writes its own parameter from the keyboard and has a tip", faults.joinIntoString("; "));

    // ---- what sounds
    tick(*editor);
    check(tab->shown().mode == 0 && tab->hearsText() == "LISTENS BEFORE THE GATES" && tab->howText() == "ONE STRING AT A TIME"
              && tab->subText() == "-12 st, ON",
          "S6 the lines start from the defaults");
    set(proc, P::kSynthBypass, 0);
    set(proc, "synth_mode", 1);
    set(proc, "synth_source", 1);
    set(proc, "synth_release", 600);
    tick(*editor);
    check(tab->noteText() == "WAITING" && tab->synthShare() == "SYNTH: NO NOTE", "S7 on with no note: WAITING", tab->noteText());
    const auto on = juce::MidiMessage::noteOn(1, 40, 1.0f);
    render(proc, 4, &on);
    tick(*editor);
    check(tab->noteText() == "E2" && tab->howText() == "UP TO 8 AT ONCE" && tab->synthShare() == "SYNTH 35%", "S8 a MIDI note is shown", tab->noteText());
    if (argc > 1) png(*editor, shots.getChildFile("synth-note.png"));
    const float held = tab->shown().level;
    const auto before = values(proc);
    nav->onSelectTab(Nav::Amp);
    render(proc, 2);
    nav->onSelectTab(Nav::Synth);
    tick(*editor);
    check(tab->noteText() == "E2" && values(proc) == before, "S9 leaving and opening the tab neither plays nor resets the voice");
    const auto off = juce::MidiMessage::noteOff(1, 40);
    render(proc, 6, &off);
    tick(*editor);
    const float falling = tab->shown().level;
    check(tab->fading() && tab->noteText() == "E2" && tab->noteHint() == "FADING BY RELEASE" && falling > 0.0f && falling < held,
          "S10 a released note stays while it fades by RELEASE", tab->noteText() + " " + tab->noteHint() + " " + juce::String(falling, 3));
    if (argc > 1) png(*editor, shots.getChildFile("synth-fading.png"));
    render(proc, 120);
    tick(*editor);
    check(!tab->fading() && tab->noteText() == "WAITING" && tab->shown().level == 0.0f, "S11 then WAITING", tab->noteText());
    if (argc > 1) png(*editor, shots.getChildFile("synth-waiting.png"));

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
