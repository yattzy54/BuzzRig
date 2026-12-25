// buzzrig_pedal_ui_test — v3 card 05-pedal-ui: Pedal NAM controls and typed local-file loading in the BuzzRig editor, headless.
// Real editor + real processor, synthetic models, no network, no modal file chooser (the chooser callback calls
// BuzzRigEditor::loadLocalModelFile, which is what is driven here). Optional argv[1]: PNG snapshot of the Pre-FX page,
// argv[2]: PNG snapshot of the Amp page.
//
// Code inside #ifndef PEDAL_UI_BASELINE uses the API added by this card; the rest compiles against the pre-card code and was
// run on it as the baseline (see iterations/05-pedal-ui.md). Exit code 0 = all PASS.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/HardwareWidgets.h"
#include "buzzrig/ui/ModeSwitch.h"
#include "buzzrig/ui/Pedal.h"
#include "buzzrig/ui/tabs/NamTab.h"
#include "buzzrig/ui/tabs/MultivoicerPanel.h"

#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <cmath>
#include <functional>
#include <iostream>
#include <memory>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
float getParam(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void setParam(BuzzRigProcessor& p, const char* id, float v) {
    if (auto* prm = p.getAPVTS().getParameter(id)) prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
bool pump(const std::function<bool()>& done, int timeoutMs = 6000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
    }
    return true;
}
void settle(int ms) { pump([] { return false; }, ms); }

juce::File writeLinearModel(const juce::File& dir, const juce::String& name, int taps, float scale, uint32_t seed) {
    juce::String w;
    uint32_t s = seed;
    for (int i = 0; i < taps; ++i) {
        s = s * 1664525u + 1013904223u;
        const double r = (static_cast<double>(s >> 8) / 16777216.0 - 0.5) * 2.0;
        w += (i ? "," : "") + juce::String(r * scale * std::exp(-4.0 * i / taps), 8);
    }
    const auto f = dir.getChildFile(name);
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":" + juce::String(taps) +
                      ",\"bias\":false},\"weights\":[" + w + "],\"sample_rate\":48000.0}");
    return f;
}
juce::File writeIr(const juce::File& dir, const juce::String& name) {
    constexpr int n = 2048;
    juce::AudioBuffer<float> b(1, n);
    for (int i = 0; i < n; ++i) b.setSample(0, i, (i == 0 ? 1.0f : 0.1f * std::sin(0.37f * i)) * std::exp(-4.0f * i / n));
    const auto f = dir.getChildFile(name);
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, n); }
    return f;
}

juce::Component* findById(juce::Component& c, const juce::String& id) {
    for (int i = 0; i < c.getNumChildComponents(); ++i) {
        auto* ch = c.getChildComponent(i);
        if (ch->getComponentID() == id) return ch;
        if (auto* d = findById(*ch, id)) return d;
    }
    return nullptr;
}
template <class T> T* byId(juce::Component& root, const juce::String& id) {
    return dynamic_cast<T*>(findById(root, id));
}
template <class T> T* firstOf(juce::Component& c) {
    for (int i = 0; i < c.getNumChildComponents(); ++i) {
        if (auto* t = dynamic_cast<T*>(c.getChildComponent(i))) return t;
        if (auto* d = firstOf<T>(*c.getChildComponent(i))) return d;
    }
    return nullptr;
}
bool visibleInEditor(juce::Component& c, juce::Component& ed) {
    for (auto* p = &c; p != nullptr; p = p->getParentComponent()) {
        if (p == &ed) return true;   // the editor itself is never shown in a headless run
        if (!p->isVisible()) return false;
    }
    return false;
}
void writePng(juce::Component& c, const char* path) {
    const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
    juce::File f(path);
    juce::FileOutputStream out(f);
    out.setPosition(0); out.truncate();
    juce::PNGImageFormat().writeImageToStream(img, out);
    std::cout << "snapshot " << f.getFullPathName() << "\n";
}
// This test puts real windows on screen. AppKit animates their appearance / closing on a background thread, and one such
// animation still running when main() returns crashed the exiting routing test (SIGSEGV in _NSWindowTransformAnimation).
// Switch the animations off for this process only (registration domain: in memory, nothing is written to disk).
void disableWindowAnimations() {
    const id defaults = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(objc_getClass("NSUserDefaults"), sel_registerName("standardUserDefaults"));
    const void* keys[] = {CFSTR("NSAutomaticWindowAnimationsEnabled")};
    const void* values[] = {kCFBooleanFalse};
    const auto dict = CFDictionaryCreate(nullptr, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    reinterpret_cast<void (*)(id, SEL, CFDictionaryRef)>(objc_msgSend)(defaults, sel_registerName("registerDefaults:"), dict);
    CFRelease(dict);
}

// 16-ui-pedal: the compact body on OCT and the common mode switch (R68).
struct Gestures : juce::AudioProcessorParameter::Listener {
    int began = 0, ended = 0, values = 0;
    void parameterValueChanged(int, float) override { ++values; }
    void parameterGestureChanged(int, bool starting) override { ++(starting ? began : ended); }
};
void compactPedal(const juce::File& shots) { // shots: directory for PITCH with OCT lit and held, or none
    const auto snap = [&shots](juce::Component& c, const char* name) {
        if (shots != juce::File()) writePng(c, shots.getChildFile(name).getFullPathName().toRawUTF8());
    };
    namespace pedal = buzzrig::pedal;
    check(pedal::stepsFor(0.0f) == 0 && pedal::stepsFor(0.01f) == 0 && pedal::stepsFor(0.5f) == 4 && pedal::stepsFor(1.0f) == 8,
          "PD1 eight steps follow the knob: 0 and 1 % none, 50 % four, 100 % all");

    BuzzRigProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    auto editor = std::make_unique<buzzrig::BuzzRigEditor>(proc);
    editor->setSize(1140, 780);
    firstOf<buzzrig::SignalChainNavBar>(*editor)->onSelectTab(buzzrig::SignalChainNavBar::Pitch);
    setParam(proc, P::kOctOn, 1.0f);
    settle(150);
    auto* foot = byId<juce::Button>(*editor, P::kOctOn);
    const auto dark = [&] { return static_cast<bool>(foot->getProperties()["dark"]); };
    const auto lampCyan = [&] { // any cyan on the footswitch: its ring or its lamp
        const auto img = foot->createComponentSnapshot(foot->getLocalBounds(), true, 1.0f);
        int n = 0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x) {
                const auto c = img.getPixelAt(x, y);
                n += c.getGreen() > 180 && c.getBlue() > 180 && c.getRed() < 100 ? 1 : 0;
            }
        return n;
    };
    check(foot != nullptr && !dark() && foot->getToggleState() && lampCyan() > 20, "PD2 OCT on: the lamp of its footswitch is lit");
    snap(*editor, "pitch-oct-on.png");
    proc.setSectionOn(BuzzRigProcessor::Area::Pitch, false);
    settle(150);
    check(dark() && foot->getToggleState() && getParam(proc, P::kOctOn) >= 0.5f && lampCyan() == 0,
          "PD3 PITCH off: no false ON on OCT, the saved switch stays", juce::String(lampCyan()));
    snap(*editor, "pitch-oct-section-off.png");
    proc.setSectionOn(BuzzRigProcessor::Area::Pitch, true);
    settle(150);
    check(!dark() && lampCyan() > 20, "PD4 PITCH on again: lit");

    juce::StringArray line;
    for (const char* id : {P::kOct1, P::kOct2, P::kOctDry}) {
        auto* knob = byId<juce::Slider>(*editor, id);
        if (knob == nullptr || knob->getWidth() != 54) line.add(id);
    }
    check(line.isEmpty() && foot->getY() == 52 + pedal::kFootY && foot->getWidth() == pedal::kFootW,
          "PD5 OCT: three knobs of 54 and the footswitch on the common line", line.joinIntoString(", ") + " " + foot->getBounds().toString());
}
void modeSwitch() {
    using buzzrig::ModeSwitch;
    BuzzRigProcessor proc;
    struct Case { const char* id; ModeSwitch::Style style; };
    juce::StringArray wrong;
    for (const auto& c : {Case{P::kCompMode, ModeSwitch::Style::Lever}, Case{P::kWowMode, ModeSwitch::Style::Lamps},
                          Case{"mv_key", ModeSwitch::Style::Window}}) {
        auto* param = dynamic_cast<juce::AudioParameterChoice*>(proc.getAPVTS().getParameter(c.id));
        if (param == nullptr) { wrong.add(juce::String(c.id) + " missing"); continue; }
        ModeSwitch sw(c.id, param->choices);
        juce::ParameterAttachment attach(*param, [&sw](float v) { sw.setSelectedIndex(juce::roundToInt(v)); });
        sw.onChange = [&attach](int i) { attach.setValueAsCompleteGesture(static_cast<float>(i)); };
        attach.sendInitialUpdate();
        const auto size = sw.idealSize();
        sw.setSize(size.x, size.y);
        Gestures heard;
        param->addListener(&heard);
        const int n = param->choices.size(), from = sw.getSelectedIndex();
        sw.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
        const bool stepped = sw.getSelectedIndex() == (from + 1) % n && param->getIndex() == (from + 1) % n;
        sw.choose(sw.getSelectedIndex()); // the same again: nothing
        const bool once = heard.began == 1 && heard.ended == 1 && heard.values == 1;
        *param = 0; // from the host: shown, not written back
        settle(20);
        const bool followed = sw.getSelectedIndex() == 0 && heard.began == 1;
        auto* handler = sw.getAccessibilityHandler();
        juce::ignoreUnused(handler);
        bool names = true;
        if (sw.style() != ModeSwitch::Style::Window)
            for (int i = 0; i < n; ++i) names = names && sw.getLocalBounds().contains(sw.itemBounds(i));
        if (sw.style() != c.style || !stepped || !once || !followed || !names || sw.getTitle() != c.id || !sw.hasFocusOutline())
            wrong.add(juce::String(c.id) + " " + juce::String(int(sw.style())) + juce::String(int(stepped)) + juce::String(int(once))
                      + juce::String(int(followed)) + juce::String(int(names)));
        param->removeListener(&heard);
    }
    check(wrong.isEmpty(), "MS1 lever, lamps and window: one host gesture for a change, none for the host's own value, names inside",
          wrong.joinIntoString("; "));
}
void modeSheet(const juce::File& file) { // the three styles beside each other, for the eye
    juce::Component sheet;
    buzzrig::ModeSwitch two("VCA", {"VCA", "OPT"}), three("MODE", {"PRE-EQ", "GRIT", "TIGHT MID"}),
        five("BEND", {"+2 OCT", "+1 OCT", "-1 OCT", "-2 OCT", "FIFTH +7"}), key("KEY", {"C", "C#", "D", "D#", "E", "F", "F#"});
    buzzrig::LampButton off("SATURATE"), on("MONO");
    on.setToggleState(true, juce::dontSendNotification);
    two.setSelectedIndex(1);
    three.setSelectedIndex(1);
    five.setSelectedIndex(1);
    int y = 12;
    for (auto* sw : {&two, &three, &five, &key}) {
        sheet.addAndMakeVisible(sw);
        const auto size = sw->idealSize();
        sw->setBounds(12, y, size.x, size.y);
        y += size.y + 14;
    }
    for (auto* b : {&off, &on}) {
        sheet.addAndMakeVisible(b);
        b->setBounds(12, y, 120, 26);
        y += 34;
    }
    sheet.setSize(260, y);
    juce::Image image(juce::Image::RGB, 520, y * 2, true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        g.fillAll(buzzrig::tokens::chassis::graphite.top);
        sheet.paintEntireComponent(g, false);
    }
    file.deleteFile();
    juce::FileOutputStream out(file);
    juce::PNGImageFormat().writeImageToStream(image, out);
}
// 16-ui-nam: four slots in the order they play.
void namTab(const juce::File& dir, const juce::File& shots) {
    using buzzrig::NamTab;
    BuzzRigProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    auto editor = std::make_unique<buzzrig::BuzzRigEditor>(proc);
    editor->setSize(1140, 780);
    firstOf<buzzrig::SignalChainNavBar>(*editor)->onSelectTab(buzzrig::SignalChainNavBar::Nam);
    auto* tab = firstOf<NamTab>(*editor);
    check(tab != nullptr, "N1 the NAM tab is there");
    if (tab == nullptr) return;
    const auto places = [tab] {
        std::vector<std::pair<int, int>> x;
        for (int p = 0; p < NamTab::kSlots; ++p) x.push_back({tab->slot(p).getX(), p});
        std::sort(x.begin(), x.end());
        juce::String s;
        for (const auto& [at, p] : x) s << p + 1;
        return s;
    };
    const auto text = [&editor](const juce::String& id) {
        auto* l = byId<juce::Label>(*editor, id);
        return l == nullptr ? juce::String("?") : l->getText();
    };
    settle(150);
    check(places() == "1234" && text("pedalNamStatus") == "EMPTY" && text("pedalNam4State") == "SIGNAL PASSES",
          "N2 a new instance: four empty slots, the signal passes", places() + " " + text("pedalNamStatus"));

    const juce::String names[] = {"Tight Boost", "Mid Push Overdrive", "Velvet Fuzz"};
    for (int p = 0; p < 3; ++p)
        tab->slot(p).filesDropped({writeLinearModel(dir, names[p] + ".nam", 200, 0.5f, 100u + static_cast<uint32_t>(p)).getFullPathName()}, 10, 10);
    pump([&] { return proc.getPedalNamInfo(0).hasModel && proc.getPedalNamInfo(1).hasModel && proc.getPedalNamInfo(2).hasModel; });
    settle(150);
    check(text("pedalNam2Status") == "Mid Push Overdrive" && text("pedalNam2State") == "ON" && getParam(proc, P::kPedalNam[1].on) >= 0.5f
              && !tab->slot(3).isInterestedInFileDrag({"a.wav"}),
          "N3 a .nam dropped on a slot loads there and switches it on", text("pedalNam2Status") + " " + text("pedalNam2State"));

    byId<juce::Button>(*editor, "pedalNam2Earlier")->onClick();
    settle(150);
    const auto swapped = places();
    tab->onMove(3, 0);
    settle(150);
    check(swapped == "2134" && places() == "4213" && text("pedalNam2Status") == "Mid Push Overdrive"
              && getParam(proc, P::kPedalNam[1].on) >= 0.5f,
          "N4 the order changes by a button and by a drag, a pedal takes its model and parameters along", swapped + " " + places());

    setParam(proc, P::kPedalNam[2].on, 0.0f);
    settle(150);
    check(text("pedalNam3State") == "OFF", "N5 a pedal switched off says OFF", text("pedalNam3State"));
    if (shots != juce::File()) writePng(*editor, shots.getChildFile("nam-four.png").getFullPathName().toRawUTF8());
    proc.setSectionOn(BuzzRigProcessor::Area::Drive, false);
    settle(150);
    auto* foot = byId<juce::Button>(*editor, "pedalNamOn");
    check(text("pedalNamState") == "SECTION OFF" && static_cast<bool>(foot->getProperties()["dark"]) && foot->getToggleState(),
          "N6 DRIVE off: the slots say so, the lamp is dark, the saved switch stays", text("pedalNamState"));
    if (shots != juce::File()) writePng(*editor, shots.getChildFile("nam-drive-off.png").getFullPathName().toRawUTF8());
    proc.setSectionOn(BuzzRigProcessor::Area::Drive, true);

    byId<juce::Button>(*editor, "pedalNam2Clear")->onClick();
    settle(200);
    check(!proc.getPedalNamInfo(1).hasModel && text("pedalNam2Status") == "EMPTY" && proc.getPedalNamInfo(0).hasModel,
          "N7 CLEAR empties its slot only", text("pedalNam2Status"));

    { // a project whose model file is gone: the slot says MISSING, offers to find it, and is silent
        const auto gone = writeLinearModel(dir, "Gone Screamer.nam", 200, 0.5f, 7u);
        tab->slot(1).filesDropped({gone.getFullPathName()}, 10, 10);
        pump([&] { return proc.getPedalNamInfo(1).hasModel; });
        juce::MemoryBlock saved;
        proc.getStateInformation(saved);
        gone.deleteFile();
        BuzzRigProcessor again;
        again.setRateAndBufferSizeDetails(48000.0, 512);
        again.prepareToPlay(48000.0, 512);
        again.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        auto other = std::make_unique<buzzrig::BuzzRigEditor>(again);
        other->setSize(1140, 780);
        firstOf<buzzrig::SignalChainNavBar>(*other)->onSelectTab(buzzrig::SignalChainNavBar::Nam);
        settle(300);
        auto* lost = byId<juce::Label>(*other, "pedalNam2State");
        auto* locate = byId<juce::Button>(*other, "pedalNam2Locate");
        check(lost != nullptr && lost->getText() == "MISSING" && locate != nullptr && locate->isVisible() && !again.getPedalNamInfo(1).hasModel,
              "N9 a model that is not on the disk: MISSING and LOCATE FILE on its slot", lost == nullptr ? juce::String() : lost->getText());
        if (shots != juce::File()) writePng(*other, shots.getChildFile("nam-missing.png").getFullPathName().toRawUTF8());
    }

    buzzrig::NamOverload watch;
    int said = 0;
    for (int i = 0; i < 14; ++i) said += watch.tick(0.9f, true) ? 1 : 0;
    const bool rises = said == 0 && watch.tick(0.9f, true);
    for (int i = 0; i < 200; ++i) watch.tick(i % 2 == 0 ? 0.6f : 0.9f, true); // crossing the line does not make it blink
    const bool holds = watch.shown;
    for (int i = 0; i < 90; ++i) watch.tick(0.3f, true);
    const bool falls = !watch.shown;
    for (int i = 0; i < 40; ++i) watch.tick(0.99f, false);
    buzzrig::NamOverload light;
    for (int i = 0; i < 300; ++i) light.tick(0.4f, true);
    check(rises && holds && falls && !watch.shown && !light.shown,
          "N8 the overload words come after half a second, stay while the load crosses the line, go after three; never without a NAM pedal "
          "or on a light load");
}
// 16-ui-pitch: the two views of PITCH and the large device of the Multivoicer.
void pitchTab(const juce::File& shots) {
    using buzzrig::MultivoicerPanel;
    BuzzRigProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    auto editor = std::make_unique<buzzrig::BuzzRigEditor>(proc);
    editor->setSize(1140, 780);
    firstOf<buzzrig::SignalChainNavBar>(*editor)->onSelectTab(buzzrig::SignalChainNavBar::Pitch);
    settle(150);
    auto* panel = firstOf<MultivoicerPanel>(*editor);
    const auto button = [&editor](const char* id) { return byId<juce::Button>(*editor, id); };
    check(panel != nullptr && !panel->isVisible() && button("pitchViewPedals")->getToggleState(), "PT1 PITCH opens on its pedals");
    if (panel == nullptr) return;

    struct Count : juce::AudioProcessorListener {
        int values = 0, begun = 0, ended = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++values; }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override { ++begun; }
        void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override { ++ended; }
    } heard;
    proc.addListener(&heard);
    button("pitchViewMulti")->onClick();
    panel->showTime(true);
    panel->showTime(false);
    button("pitchViewPedals")->onClick();
    button("pitchViewMulti")->onClick();
    settle(100);
    check(panel->isVisible() && heard.values == 0, "PT2 opening a view or a screen writes no parameter", juce::String(heard.values));

    auto* on = button("mv_bypass");
    on->onClick();
    settle(100);
    check(getParam(proc, "mv_bypass") < 0.5f && on->getToggleState() && button("mvPower")->getToggleState() && heard.begun == 1 && heard.ended == 1,
          "PT3 the footswitch and the key of the row switch the Multivoicer on, one gesture");

    const auto dot = [&](const char* id) { return byId<MultivoicerPanel::Dot>(*editor, id); };
    auto* one = dot("mvDot1");
    const auto pan = getParam(proc, "mv_v1_pan"), level = getParam(proc, "mv_v1_level");
    heard = {};
    one->panel.beginDrag(0);
    one->panel.drag(0, {29, 30});
    one->panel.endDrag();
    check(getParam(proc, "mv_v1_pan") > pan + 15.0f && getParam(proc, "mv_v1_level") < level - 3.0f && heard.begun == 2 && heard.ended == 2,
          "PT4 a circle dragged right and down: more right and quieter, one gesture of PAN and one of LEVEL",
          juce::String(getParam(proc, "mv_v1_pan")) + " " + juce::String(getParam(proc, "mv_v1_level")) + " " + juce::String(heard.begun));
    panel->showTime(true);
    dot("mvDot2")->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    dot("mvDot2")->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    check(getParam(proc, "mv_v2_detune") > 0.5f && getParam(proc, "mv_v2_delay") > 0.5f,
          "PT5 on DETUNE / DELAY the arrows of a circle move those two");
    panel->showTime(false);
    const auto mix = getParam(proc, "mv_mix");
    dot("mvDotDI")->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    check(getParam(proc, "mv_mix") < mix, "PT6 the guitar up on the screen: less MIX");

    button("mvMidi")->onClick();
    settle(100);
    const bool midi = getParam(proc, "mv_mode") > 1.5f;
    button("mvMidi")->onClick();
    settle(100);
    panel->harmony.choose(1);
    settle(100);
    const bool chordal = panel->bars[0][MultivoicerPanel::Semitones].isVisible() && !panel->bars[0][MultivoicerPanel::Degree].isVisible();
    button("mvMidi")->onClick();
    button("mvMidi")->onClick();
    settle(100);
    check(midi && chordal && juce::roundToInt(getParam(proc, "mv_mode")) == 1 && !panel->key.isEnabled(),
          "PT7 MIDI and back returns to the harmony of the lever; CHORDAL shows semitones and leaves KEY alone");
    button("mv_v4_on")->setToggleState(true, juce::sendNotificationSync);
    settle(100);
    check(getParam(proc, "mv_v4_on") >= 0.5f && dot("mvDot4")->isVisible(), "PT8 a voice switched on gets its circle");
    proc.removeListener(&heard);
    if (shots != juce::File()) writePng(*editor, shots.getChildFile("multivoicer.png").getFullPathName().toRawUTF8());

    button("pitchViewPedals")->onClick();
    setParam(proc, P::kSubLevel, 0.0f);
    setParam(proc, P::kAirMix, 40.0f);
    auto* sub = byId<juce::Slider>(*editor, P::kSubLevel);
    auto* air = byId<juce::Slider>(*editor, P::kAirMix);
    sub->setValue(60.0, juce::sendNotificationSync);
    check(sub != nullptr && air != nullptr && sub->getParentComponent() == air->getParentComponent()
              && getParam(proc, P::kSubLevel) > 59.0f && std::abs(getParam(proc, P::kAirMix) - 40.0f) < 0.1f,
          "PT9 SUB and AIR stand on one body, each its own parameter");
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    disableWindowAnimations();
    std::cout << "INFO  displays=" << juce::Desktop::getInstance().getDisplays().displays.size() << "\n";
    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("buzzrig_pedal_ui_test-" + juce::Uuid().toString());
    dir.createDirectory();
    const juce::ScopeGuard removeDir { [&dir] { dir.deleteRecursively(); } };
    const auto namP = writeLinearModel(dir, "Pedal One.nam", 300, 0.6f, 11);
    const auto namA = writeLinearModel(dir, "Amp One.nam", 400, 0.5f, 22);
    const auto namC = writeLinearModel(dir, "Amp Cab One.nam", 500, 0.5f, 33);
    const auto irA  = writeIr(dir, "Cab One.wav");

    BuzzRigProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.setNonRealtime(true);
    proc.prepareToPlay(48000.0, 512);
    proc.performHousekeeping();

    juce::MemoryBlock stateNoEditor;
    proc.getStateInformation(stateNoEditor);

    auto editor = std::make_unique<buzzrig::BuzzRigEditor>(proc);
    editor->setSize(1140, 780);
    auto* nav = firstOf<buzzrig::SignalChainNavBar>(*editor);
    check(nav != nullptr, "editor has the signal chain bar");
    if (!nav) return 1;
    nav->onSelectTab(buzzrig::SignalChainNavBar::Nam); // the Pedal NAM strip is here (16-ui-nav)
    settle(120);

    std::cout << "== U. Pedal NAM strip on the Pre-FX page\n";
    auto* onBtn   = byId<juce::Button>(*editor, "pedalNamOn");
    auto* label   = byId<juce::Label>(*editor, "pedalNamStatus");
    auto* loadBtn = byId<juce::Button>(*editor, "pedalNamLoad");
    auto* clrBtn  = byId<juce::Button>(*editor, "pedalNamClear");
    auto* inSl    = byId<juce::Slider>(*editor, "pedalNamIn");
    auto* outSl   = byId<juce::Slider>(*editor, "pedalNamOut");
    check(onBtn && label && loadBtn && clrBtn && inSl && outSl, "U1 strip has On, status, Load, Clear, In, Out");
    if (onBtn && label && loadBtn && clrBtn && inSl && outSl) {
        for (auto* c : std::vector<juce::Component*>{onBtn, label, loadBtn, inSl, outSl}) {
            check(visibleInEditor(*c, *editor) && editor->getLocalBounds().contains(c->getScreenBounds() - editor->getScreenPosition()),
                  "U2 visible and inside the editor: " + c->getComponentID());
        }
        // no overlap between strip controls
        std::vector<juce::Component*> all{onBtn, label, loadBtn, inSl, outSl};
        bool overlap = false;
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t j = i + 1; j < all.size(); ++j)
                if (all[i]->getScreenBounds().intersects(all[j]->getScreenBounds())) overlap = true;
        check(!overlap, "U3 strip controls do not overlap each other");
        // R71: the pedal stands on its own body of the NAM tab
        check(onBtn->getParentComponent() == label->getParentComponent() && inSl->getParentComponent() == label->getParentComponent(),
              "U4 the controls of pedal 1 stand on one slot");
        check(label->getText().containsIgnoreCase("no ") || label->getText().containsIgnoreCase("empty"), "U5 empty slot is stated", label->getText());
        check(!clrBtn->isVisible(), "U6 Clear hidden while the slot is empty");

        // parameter binding both ways
        setParam(proc, P::kPedalNamOn, 1.0f); settle(80);
        check(onBtn->getToggleState(), "U7 automation pedalNamOn=1 moves the button");
        onBtn->setToggleState(false, juce::sendNotificationSync);
        check(getParam(proc, P::kPedalNamOn) < 0.5f, "U8 button edit reaches pedalNamOn");
        inSl->setValue(6.0, juce::sendNotificationSync);
        outSl->setValue(-3.0, juce::sendNotificationSync);
        check(std::abs(getParam(proc, P::kPedalNamIn) - 6.0f) < 0.06f && std::abs(getParam(proc, P::kPedalNamOut) + 3.0f) < 0.06f,
              "U9 In/Out sliders reach pedalNamIn/Out (dB)");
        setParam(proc, P::kPedalNamIn, -9.0f);
        settle(60);
        check(std::abs(inSl->getValue() + 9.0) < 0.06, "U10 automation moves the In slider");
        check(std::abs(inSl->getMinimum() + 24.0) < 1e-6 && std::abs(inSl->getMaximum() - 24.0) < 1e-6, "U11 In range is -24..+24 dB");
        setParam(proc, P::kPedalNamIn, 0.0f); setParam(proc, P::kPedalNamOut, 0.0f);
    }

#ifndef PEDAL_UI_BASELINE
    std::cout << "== L. Typed local load\n";
    using buzzrig::ModelKind;
    auto loadLocal = [&](ModelKind k, int slot, const juce::File& f, const std::function<bool()>& done) {
        editor->loadLocalModelFile(k, slot, f);
        const bool ok = pump(done);
        settle(80);
        return ok;
    };
    if (onBtn && label && clrBtn) {
        setParam(proc, P::kPedalNamOn, 0.0f);
        const bool ok = loadLocal(ModelKind::Pedal, 0, namP, [&] { return proc.getPedalNamInfo().hasModel; });
        check(ok, "L1 local Pedal load lands in the Pedal NAM slot");
        check(getParam(proc, P::kPedalNamOn) > 0.5f && onBtn->getToggleState(), "L2 successful load switches the pedal on and the button follows");
        check(label->getText().contains("Pedal One"), "L3 status shows the model name", label->getText());
        check(clrBtn->isVisible(), "L4 Clear visible with a model");
        for (int c = 0; c < 4; ++c)
            if (proc.getNamSlotInfo(c).hasModel) check(false, "L5 Amp slots untouched by a Pedal load", "slot " + juce::String(c));
        check(true, "L5 Amp slots untouched by a Pedal load (checked)");
        const auto info = proc.getPedalNamInfo();
        check(info.gear == "pedal", "L6 slot metadata gear = pedal", info.gear);

        setParam(proc, P::kPedalNamOn, 0.0f); settle(80);
        auto* state = byId<juce::Label>(*editor, "pedalNamState");
        check(state != nullptr && state->getText() == "OFF", "L7 off state is stated while a model is loaded", state == nullptr ? juce::String("missing") : state->getText());
        setParam(proc, P::kPedalNamOn, 1.0f); settle(80);

        // rejected: WAV into the pedal slot; previous model and its label stay, error is shown
        editor->loadLocalModelFile(ModelKind::Pedal, 0, irA);
        pump([&] { return label->getText().containsIgnoreCase("fail") || label->getText().containsIgnoreCase("not"); }, 3000);
        settle(100);
        check(proc.getPedalNamInfo().hasModel && proc.getPedalNamInfo().displayName.contains("Pedal One"), "L8 rejected file keeps the previous Pedal model");
        check(label->getText().isNotEmpty() && !label->getText().contains("Pedal One: "), "L9 rejected load shows an error in the strip", label->getText());
        // a following successful load clears the error
        loadLocal(ModelKind::Pedal, 0, namP, [&] { return false; });
        check(label->getText().contains("Pedal One") && !label->getText().containsIgnoreCase("fail"), "L10 next good load clears the error", label->getText());

        // Clear
        clrBtn->onClick();
        settle(120);
        check(!proc.getPedalNamInfo().hasModel && !clrBtn->isVisible(), "L11 Clear empties the slot and hides itself");
        check(label->getText().containsIgnoreCase("no ") || label->getText().containsIgnoreCase("empty"), "L12 label returns to the empty text", label->getText());
    }

    // other kinds route to their own slot only
    {
        const int ch = (int) std::lround(getParam(proc, P::kAmpChannel));
        loadLocal(ModelKind::Amp, ch, namA, [&] { return proc.getNamSlotInfo(ch).hasModel; });
        check(proc.getNamSlotInfo(ch).hasModel && !proc.getNamSlotInfo(ch).isAmpCab && !proc.getPedalNamInfo().hasModel, "L13 local Amp load: Amp slot only");
        loadLocal(ModelKind::AmpCab, ch, namC, [&] { return proc.getNamSlotInfo(ch).isAmpCab; });
        check(proc.getNamSlotInfo(ch).isAmpCab && !proc.getPedalNamInfo().hasModel, "L14 local Amp+Cab load: Amp slot flagged amp-cab");
        check(proc.isAmpCabOfferPending() || getParam(proc, P::kCabSecOn) < 0.5f, "L15 Amp+Cab load raises the Cab offer (or already applied)");
        loadLocal(ModelKind::IR, 1, irA, [&] { return proc.getCabSlotInfo(1).isCustomIr; });
        check(proc.getCabSlotInfo(1).isCustomIr && !proc.getPedalNamInfo().hasModel, "L16 local IR load: Cab B slot only");
        for (auto* m = juce::ModalComponentManager::getInstance(); m->getNumModalComponents() > 0;) { m->getModalComponent(0)->exitModalState(2); settle(50); }
    }
#endif

    // The UI never writes state by itself.
    {
        auto fresh = std::make_unique<BuzzRigProcessor>();
        juce::MemoryBlock a, b;
        fresh->getStateInformation(a);
        {
            auto ed2 = std::make_unique<buzzrig::BuzzRigEditor>(*fresh);
            ed2->setSize(1140, 780);
            settle(200);
        }
        fresh->getStateInformation(b);
        check(a == b, "S1 opening and closing the editor does not change the saved state");
    }

    if (argc > 1) { nav->onSelectTab(buzzrig::SignalChainNavBar::Nam); settle(150); writePng(*editor, argv[1]); }
    if (argc > 2) { nav->onSelectTab(buzzrig::SignalChainNavBar::Amp); settle(150); writePng(*editor, argv[2]); }
    editor.reset();
    compactPedal(argc > 3 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]).getParentDirectory() : juce::File());
    modeSwitch();
    pitchTab(argc > 3 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]).getParentDirectory() : juce::File());
    namTab(dir, argc > 3 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]).getParentDirectory() : juce::File());
    if (argc > 3) modeSheet(juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]));
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
