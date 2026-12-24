// buzzrig_mod_eq_ui_test — the MOD tab and the Pre-EQ on the EQ tab (16-ui-mod-eq), headless: the real editor. Every control of
// the three pedals and of the Pre-EQ moves its own parameter and follows the host, is a MIDI Learn target and has a tip; the
// screens say what the settings do and follow the LFO of the sound; the PRE-EQ button changes nothing in the project.
// With an argument: a directory for PNG pictures of both views.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/HardwareWidgets.h"
#include "buzzrig/ui/IntegrationWidgets.h"

#include <cmath>
#include <functional>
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
bool shown(juce::Component* c) {
    for (; c != nullptr; c = c->getParentComponent())
        if (!c->isVisible() && c->getParentComponent() != nullptr) return false;
    return true;
}
void set(BuzzRigProcessor& p, const juce::String& id, float value) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(value));
}
float get(BuzzRigProcessor& p, const juce::String& id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
std::vector<float> values(BuzzRigProcessor& p) {
    std::vector<float> v;
    for (auto* prm : p.getParameters()) v.push_back(prm->getValue());
    return v;
}
void tick(BuzzRigEditor& e) { ((juce::Timer*) &e)->timerCallback(); } // private base
void render(BuzzRigProcessor& p, int blocks) {
    juce::AudioBuffer<float> buffer(juce::jmax(p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b) {
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int i = 0; i < 512; ++i) buffer.setSample(c, i, 0.2f * std::sin(0.03f * static_cast<float>(b * 512 + i)));
        p.processBlock(buffer, midi);
    }
}
void png(BuzzRigEditor& e, const juce::File& file) {
    file.deleteFile();
    juce::FileOutputStream out(file);
    juce::PNGImageFormat().writeImageToStream(e.createComponentSnapshot(e.getLocalBounds(), true, 2.0f), out);
}

// Every listed control, on screen: moves its own parameter alone, follows the host, is a MIDI Learn target, has a tip.
juce::String controlFaults(BuzzRigProcessor& proc, BuzzRigEditor& editor, const std::vector<juce::String>& ids) {
    juce::StringArray faults, targets;
    auto* learn = dynamic_cast<juce::Button*>(byId(editor, "midiLearn"));
    learn->setToggleState(true, juce::sendNotificationSync);
    for (const auto& t : firstOf<buzzrig::MidiLearnLayer>(editor)->targets()) targets.add(t.paramId);
    learn->setToggleState(false, juce::sendNotificationSync);
    for (const auto& id : ids) {
        auto* control = byId(editor, id);
        auto* own = dynamic_cast<juce::RangedAudioParameter*>(proc.getAPVTS().getParameter(id));
        if (control == nullptr || own == nullptr || !shown(control)) { faults.add(id + " not on screen"); continue; }
        if (!targets.contains(id)) faults.add(id + " no MIDI Learn target");
        auto* tip = dynamic_cast<juce::TooltipClient*>(control);
        if (tip == nullptr || tip->getTooltip().isEmpty()) faults.add(id + " no tip");
        const auto was = values(proc);
        if (auto* slider = dynamic_cast<juce::Slider*>(control)) slider->setValue(slider->proportionOfLengthToValue(0.8), juce::sendNotificationSync);
        else if (auto* button = dynamic_cast<juce::Button*>(control)) button->setToggleState(!button->getToggleState(), juce::sendNotificationSync);
        const auto now = values(proc);
        for (int i = 0; i < static_cast<int>(now.size()); ++i)
            if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(id + " moves " + juce::String(i));
        own->setValueNotifyingHost(0.25f);
        if (auto* slider = dynamic_cast<juce::Slider*>(control); slider && std::abs(slider->getValue() - own->convertFrom0to1(own->getValue())) > 1.0e-3)
            faults.add(id + " does not follow the host");
        own->setValueNotifyingHost(own->getDefaultValue());
    }
    return faults.joinIntoString("; ");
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
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    auto* nav = firstOf<Nav>(*editor);
    auto* mod = firstOf<buzzrig::ModTab>(*editor);
    auto* pane = firstOf<buzzrig::PreEqPane>(*editor);
    auto* view = dynamic_cast<juce::Button*>(byId(*editor, "preEqView"));
    auto* selector = firstOf<buzzrig::EqModeSelector>(*editor);
    check(nav && mod && pane && view && selector, "M0 the MOD tab, the Pre-EQ pane, its button and the model selector");
    if (!(nav && mod && pane && view && selector)) return 1;

    // ---- MOD
    nav->onSelectTab(Nav::Mod);
    tick(*editor);
    std::vector<juce::String> modIds{P::kPhsrOn, P::kPhsrRate, P::kPhsrDepth, P::kPhsrFb, P::kPhsrMix, P::kFlangerOn, P::kFlangerRate,
                                     P::kFlangerDepth, P::kFlangerFeedback, P::kFlangerMix, P::kChrOn, P::kChrRate, P::kChrDepth,
                                     P::kChrFb, P::kChrMix};
    auto faults = controlFaults(proc, *editor, modIds);
    check(faults.isEmpty(), "M1 fifteen controls of the three pedals: own parameter, automation, MIDI Learn, tip", faults);
    tick(*editor);
    const auto& phaser = mod->phaser.screen;
    const auto& flanger = mod->flanger.screen;
    const auto& chorus = mod->chorus.screen;
    check(phaser.stateText() == "OFF" && flanger.stateText() == "OFF" && chorus.stateText() == "OFF", "M2 off by default");
    check(phaser.info().contains("NOTCHES") && flanger.info().contains("1ST NOTCH") && chorus.info().contains("DELAY"),
          "M3 the lines of the screens", phaser.info() + " | " + flanger.info() + " | " + chorus.info());
    set(proc, P::kFlangerMix, 0.0f);
    tick(*editor);
    check(flanger.info() == "MIX 0: DRY SIGNAL", "M4 MIX 0 is the dry signal", flanger.info());
    set(proc, P::kFlangerMix, 70.0f);
    for (auto* id : {P::kPhsrOn, P::kFlangerOn, P::kChrOn}) set(proc, id, 1.0f);
    tick(*editor);
    check(phaser.stateText() == "NO SIGNAL" && !phaser.live(), "M5 on with a silent input: NO SIGNAL", phaser.stateText());
    render(proc, 20);
    tick(*editor);
    const float before[] = {phaser.shown().phase, flanger.shown().phase, chorus.shown().phase};
    render(proc, 7);
    tick(*editor);
    check(phaser.live() && flanger.live() && chorus.live() && phaser.shown().phase != before[0] && flanger.shown().phase != before[1]
              && chorus.shown().phase != before[2] && phaser.stateText() == "ON",
          "M6 with a signal the screens stand where the LFOs of the sound stand",
          juce::String(phaser.shown().phase, 3) + " " + juce::String(flanger.shown().phase, 3) + " " + juce::String(chorus.shown().phase, 3));
    if (argc > 1) png(*editor, shots.getChildFile("mod-on.png"));
    proc.setSectionOn(BuzzRigProcessor::Area::Mod, false);
    tick(*editor);
    check(phaser.stateText() == "SECTION OFF" && flanger.stateText() == "SECTION OFF" && chorus.stateText() == "SECTION OFF"
              && get(proc, P::kPhsrOn) > 0.5f,
          "M7 MOD off: the pedals say SECTION OFF and keep their setting");
    if (argc > 1) png(*editor, shots.getChildFile("mod-section-off.png"));
    proc.setSectionOn(BuzzRigProcessor::Area::Mod, true);

    // ---- Pre-EQ
    nav->onSelectTab(Nav::Eq);
    auto* palm = firstOf<buzzrig::PlannedStrip>(*editor);
    check(palm != nullptr && shown(palm) && palm->getParentComponent()->getLocalBounds().contains(palm->getBounds()),
          "E0 PALM EQ is a planned strip on the EQ tab, whole inside the window");
    nav->onSelectTab(Nav::Mod);
    auto state = values(proc);
    dynamic_cast<juce::Button*>(byId(*editor, "toPreEq"))->onClick();
    tick(*editor);
    check(nav->getActiveTab() == Nav::Eq && shown(pane) && values(proc) == state, "E1 PRE-EQ on MOD opens the Pre-EQ and changes nothing");
    selector->onPicked();
    check(!pane->isVisible() && values(proc) == state, "E2 a press on the chosen model brings the console back and changes nothing");
    view->onClick();
    check(pane->isVisible() && view->getToggleState() && values(proc) == state && !shown(byId(*editor, P::kDoublerLayout)),
          "E3 the PRE-EQ button shows the Pre-EQ, the Doubler list stands aside");
    std::vector<juce::String> preIds{P::kPreEqOn};
    for (int i = 0; i < 3; ++i)
        for (const char* id : {P::kPreEqFreq[i], P::kPreEqQ[i], P::kPreEqGain[i]}) preIds.push_back(id);
    faults = controlFaults(proc, *editor, preIds);
    check(faults.isEmpty(), "E4 ten controls of the Pre-EQ: own parameter, automation, MIDI Learn, tip", faults);
    set(proc, P::kPreEqOn, 1.0f);
    tick(*editor);
    check(pane->stateShown() == "ON" && view->getButtonText().startsWith(juce::String::fromUTF8("\xe2\x97\x8f"))
              && pane->togetherShown().contains("CLASSIC"), "E5 on: ON, a full dot, and what plays with it", pane->togetherShown());
    proc.setSectionOn(BuzzRigProcessor::Area::Mod, false);
    tick(*editor);
    check(pane->stateShown() == "ON" && proc.describeOversampling(BuzzRigProcessor::Area::Mod) == "PRE-EQ 1x", "E6 MOD off leaves the Pre-EQ on");
    proc.setSectionOn(BuzzRigProcessor::Area::Mod, true);
    for (int i = 0; i < 3; ++i) set(proc, P::kPreEqGain[i], 4.0f);
    set(proc, P::kEqBand[2], 3.0f);
    const float freq = get(proc, P::kPreEqFreq[0]);
    tick(*editor);
    if (argc > 1) png(*editor, shots.getChildFile("pre-eq.png"));
    juce::Button* flat = nullptr;
    std::function<void(juce::Component&)> find = [&](juce::Component& c) {
        for (auto* child : c.getChildren()) {
            if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && b->getButtonText() == "FLAT") flat = b;
            find(*child);
        }
    };
    find(*editor);
    flat->onClick();
    check(std::abs(get(proc, P::kPreEqGain[0])) < 0.001f && std::abs(get(proc, P::kPreEqGain[1])) < 0.001f && std::abs(get(proc, P::kPreEqGain[2])) < 0.001f
              && std::abs(get(proc, P::kEqBand[2]) - 3.0f) < 0.05f && get(proc, P::kPreEqFreq[0]) == freq,
          "E7 FLAT on the Pre-EQ zeroes its three gains and nothing else");
    selector->onPicked();
    state = values(proc);
    check(shown(byId(*editor, P::kEqBand[2])) && shown(byId(*editor, P::kDoublerLayout)) && !pane->isVisible(), "E8 the console rack is back");
    if (argc > 1) png(*editor, shots.getChildFile("eq-classic.png"));
    flat->onClick();
    check(std::abs(get(proc, P::kEqBand[2])) < 0.001f, "E9 FLAT on a console zeroes the console");

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
