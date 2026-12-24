// buzzrig_post_ui_test — v3 card 16-ui-post: POST-FX and CREATIVE show one instrument at a time. Real editor + real processor,
// headless. Optional argv[1]: directory for PNG snapshots with sound. Exit code 0 = all PASS.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"

#include <cmath>
#include <iostream>
#include <memory>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::LampButton;
using buzzrig::LiveScreen;
using buzzrig::MidiLearnLayer;
using buzzrig::ModeSwitch;
using Nav = buzzrig::SignalChainNavBar;
namespace P = buzzrig::param;
namespace stage = buzzrig::stage;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
constexpr int kBlock = 256;
void prepare(BuzzRigProcessor& p) {
    p.setPlayConfigDetails(2, 2, 48000.0, kBlock);
    p.prepareToPlay(48000.0, kBlock);
}
float get(BuzzRigProcessor& p, const juce::String& id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const juce::String& id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
void tick(BuzzRigEditor& e) { ((juce::Timer*) &e)->timerCallback(); }
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* d = byId(*child, id)) return d;
    }
    return nullptr;
}
template <class T> T* firstOf(juce::Component& c) {
    for (auto* child : c.getChildren()) {
        if (auto* t = dynamic_cast<T*>(child)) return t;
        if (auto* d = firstOf<T>(*child)) return d;
    }
    return nullptr;
}
std::vector<float> values(BuzzRigProcessor& p) {
    std::vector<float> v;
    for (auto* prm : p.getParameters()) v.push_back(prm->getValue());
    return v;
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
void writePng(juce::Component& c, const juce::File& f) {
    const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}
void press(juce::Button& b) { // as a click: a toggle flips, then the action runs
    if (b.getClickingTogglesState()) b.setToggleState(!b.getToggleState(), juce::sendNotificationSync);
    else if (b.onClick) b.onClick();
}
// Moves a control by hand, whatever kind it is.
void move(juce::Component& c) {
    if (auto* s = dynamic_cast<juce::Slider*>(&c))
        s->setValue(s->proportionOfLengthToValue(std::abs(s->valueToProportionOfLength(s->getValue()) - 0.8) < 0.05 ? 0.3 : 0.8), juce::sendNotificationSync);
    else if (auto* m = dynamic_cast<ModeSwitch*>(&c)) m->step(1);
    else if (auto* b = dynamic_cast<juce::Button*>(&c)) press(*b);
}
double shownValue(juce::Component& c) {
    if (auto* s = dynamic_cast<juce::Slider*>(&c)) return s->getValue();
    if (auto* m = dynamic_cast<ModeSwitch*>(&c)) return m->getSelectedIndex();
    if (auto* b = dynamic_cast<juce::Button*>(&c)) return b->getToggleState() ? 1.0 : 0.0;
    return -1.0;
}

struct Device { bool post; int index; const char* id; const char* on; bool inverted; juce::StringArray params; };
const Device kDevices[] = {
    {true, 0, "postFx.chordHold", "sfreeze_on", false, {"sfreeze_level", "sfreeze_attack", "sfreeze_release"}},
    {true, 1, "postFx.tremolo", "tremOn", false, {"tremMode", "tremShape", "tremRate", "tremDepth", "tremPhase", "tremSync", "tremNote"}},
    {true, 2, "postFx.delay", "dlyOn", false, {"dlySync", "dlyNote", "dlyTime", "dlyFb", "dlyMix", "dlyTone", "dlyDrive", "dlyDuck", "dlyPingPong"}},
    {true, 3, "postFx.reverseDelay", "rdlOn", false, {"rdlSync", "rdlNote", "rdlTime", "rdlFb", "rdlMix", "rdlLowCut", "rdlHighCut"}},
    {true, 4, "postFx.reverb", "revOn", false, {"revMode", "revDecay", "revMix", "revDuck", "revLowCut", "revHighCut", "revShimmer", "revDark"}},
    {true, 5, "postFx.shimmer", "shimmerOn", false, {"shimmerPitch", "shimmerDecay", "shimmerMix", "shimmerDamping", "shimmerDuck"}},
    {false, 0, "creative.tranceGate", "tgOn", false, {"tgSteps", "tgRate", "tgTrigger", "tgAttack", "tgRelease", "tgSwing", "tgMix", "tgThresh"}},
    {false, 1, "creative.glitch", "glitch_bypass", true, {"glitch_mode", "glitch_grain_len", "glitch_pitch_drop", "glitch_chaos", "glitch_mix",
                                                         "glitch_rate", "glitch_sync_daw", "glitch_free_bpm", "glitch_smooth", "glitch_filter", "glitch_seed"}},
    {false, 2, "creative.bitcrusher", "crush_on", false, {"crush_bits", "crush_rate", "crush_mix"}},
    {false, 3, "creative.radio", "radio_bypass", true, {"radio_mode", "radio_low_cut", "radio_high_cut", "radio_drive", "radio_mix", "radio_noise", "radio_mono"}},
    {false, 4, "creative.cloud", "cloud_on", false, {"cloud_density", "cloud_size", "cloud_spread", "cloud_mix"}},
};

stage::StageTab& open(BuzzRigEditor& e, const Device& d) {
    firstOf<Nav>(e)->onSelectTab(d.post ? Nav::PostFx : Nav::Creative);
    auto& tab = d.post ? e.postFxTab() : e.creativeTab();
    press(*tab.slot(d.index).button);
    tick(e);
    return tab;
}
void play(BuzzRigProcessor& p, BuzzRigEditor& e, int blocks, int& at) {
    juce::AudioBuffer<float> audio(2, kBlock);
    juce::MidiBuffer midi;
    for (int n = 0; n < blocks; ++n) {
        for (int i = 0; i < kBlock; ++i, ++at) {
            const double t = at / 48000.0, env = std::exp(-6.0 * std::fmod(t, 0.25));
            const float v = static_cast<float>(0.4 * env * (std::sin(2.0 * juce::MathConstants<double>::pi * 164.8 * t) + 0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 659.0 * t)));
            audio.setSample(0, i, v);
            audio.setSample(1, i, v);
        }
        p.processBlock(audio, midi);
        if (n % 6 == 5) { // about the 30 Hz of the window
            juce::Thread::sleep(8);
            tick(e);
        }
    }
    juce::Thread::sleep(20);
    tick(e);
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const auto shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    if (shots != juce::File()) shots.createDirectory();

    BuzzRigProcessor proc;
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);

    { // ---- the row picks and writes nothing
        const auto before = stateOf(proc);
        juce::StringArray wrong;
        for (const auto& d : kDevices) {
            auto& tab = open(*editor, d);
            auto* button = byId(*editor, d.id);
            if (button != tab.slot(d.index).button.get()) wrong.add(juce::String(d.id) + " button");
            for (int i = 0; i < tab.size(); ++i)
                if (tab.slot(i).view->isVisible() != (i == d.index) || tab.slot(i).button->isOpen() != (i == d.index)) wrong.add(juce::String(d.id) + " shows " + juce::String(i));
        }
        check(wrong.isEmpty() && stateOf(proc) == before, "PX1 eleven buttons, one instrument shown at a time, nothing in the project changes",
              wrong.joinIntoString("; "));
    }

    for (const auto& d : kDevices) { // ---- every parameter has one control that moves it alone, is a MIDI Learn target and follows the host
        auto& tab = open(*editor, d);
        auto& inst = tab.instrument(d.index);
        auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
        learn->setToggleState(true, juce::sendNotificationSync);
        juce::StringArray targets, faults;
        for (const auto& t : firstOf<MidiLearnLayer>(*editor)->targets()) targets.add(t.paramId);
        learn->setToggleState(false, juce::sendNotificationSync);
        for (const auto& id : d.params) {
            auto* control = inst.findChildWithID(id);
            auto* own = proc.getAPVTS().getParameter(id);
            if (control == nullptr || own == nullptr || !targets.contains(id)) { faults.add(id + " missing"); continue; }
            auto* tip = dynamic_cast<juce::SettableTooltipClient*>(control);
            if (tip == nullptr || tip->getTooltip().isEmpty()) faults.add(id + " has no tip");
            const auto was = values(proc);
            const float start = own->getValue();
            if (!control->isEnabled()) { // NOTE, PHASE, THRESHOLD: locked in the default state
                for (const char* lock : {"tremSync", "tremMode", "dlySync", "rdlSync", "tgTrigger"})
                    if (id == "tremNote" ? juce::String(lock) == "tremSync" : id == "tremPhase" ? juce::String(lock) == "tremMode"
                        : id == "dlyNote" ? juce::String(lock) == "dlySync" : id == "rdlNote" ? juce::String(lock) == "rdlSync"
                        : id == "tgThresh" && juce::String(lock) == "tgTrigger")
                        proc.getAPVTS().getParameter(lock)->setValueNotifyingHost(1.0f);
                tick(*editor);
                if (!control->isEnabled()) faults.add(id + " stays locked");
                for (int i = 0; i < static_cast<int>(was.size()); ++i) proc.getParameters()[i]->setValueNotifyingHost(was[static_cast<size_t>(i)]);
                tick(*editor);
            }
            move(*control);
            const auto now = values(proc);
            for (int i = 0; i < static_cast<int>(now.size()); ++i)
                if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(id + " moves " + juce::String(i));
            for (const float v : {0.0f, 1.0f, start}) {
                own->setValueNotifyingHost(v);
                if (std::abs(shownValue(*control) - own->convertFrom0to1(own->getValue())) > 1.0e-3) faults.add(id + " does not follow");
            }
            tick(*editor);
        }
        auto& lamp = tab.slot(d.index).button->lamp;
        if (!targets.contains(d.on)) faults.add(juce::String(d.on) + " not learnable");
        for (juce::Button* b : {static_cast<juce::Button*>(&lamp), static_cast<juce::Button*>(&inst.power)}) {
            const float start = get(proc, d.on);
            press(*b);
            tick(*editor);
            const bool sounds = (get(proc, d.on) >= 0.5f) != d.inverted;
            if (get(proc, d.on) == start || lamp.getToggleState() != sounds || inst.power.getToggleState() != sounds
                || tab.slot(d.index).button->stateText() != (sounds ? "ON" : "OFF") || !inst.power.getButtonText().endsWith(sounds ? " ON" : " OFF"))
                faults.add(juce::String(d.on) + " by " + b->getComponentID());
            press(*b);
            tick(*editor);
        }
        check(faults.isEmpty(), "PX2 " + juce::String(d.id) + ": every parameter one control, learnable, follows; lamp and switch say what sounds",
              faults.joinIntoString("; "));
    }

    { // ---- a section switch holds its effects: the saved position stays, the page says why and turns the section on
        juce::StringArray wrong;
        for (const auto& d : kDevices) {
            if (!d.post && d.index != 0) continue;
            auto& tab = open(*editor, d);
            auto& inst = tab.instrument(d.index);
            set(proc, d.on, 1.0f);
            if (d.post) set(proc, P::kPostFxSecOn, 0.0f);
            else proc.setSectionOn(BuzzRigProcessor::Area::PreFx, false);
            tick(*editor);
            if (inst.stateText() != "SECTION OFF" || inst.power.getButtonText() != "SAVED ON" || !inst.sectionButton.isVisible()
                || tab.slot(d.index).button->stateText() != "SEC OFF" || get(proc, d.on) != 1.0f)
                wrong.add(juce::String(d.id) + " " + inst.stateText() + " " + inst.power.getButtonText());
            press(inst.sectionButton);
            tick(*editor);
            if (inst.stateText() != "ON" || inst.sectionButton.isVisible()) wrong.add(juce::String(d.id) + " section stays off");
            set(proc, d.on, proc.getAPVTS().getParameter(d.on)->getDefaultValue());
        }
        check(wrong.isEmpty(), "PX3 POST-FX off and PRE-FX off: SECTION OFF, the saved position kept, one button turns the section on",
              wrong.joinIntoString("; "));
    }

    { // ---- HOLD, TAP, FREEZE: in reach whichever instrument is open
        open(*editor, kDevices[2]);
        auto* hold = dynamic_cast<juce::Button*>(byId(*editor, P::kSfreezeHold));
        auto* freeze = dynamic_cast<juce::Button*>(byId(*editor, P::kShimmerFreeze));
        const bool offLocked = !hold->isEnabled() && !freeze->isEnabled();
        set(proc, P::kSfreezeOn, 1.0f);
        set(proc, P::kShimmerOn, 1.0f);
        tick(*editor);
        press(*hold);
        press(*freeze);
        const bool pressed = get(proc, P::kSfreezeHold) == 1.0f && get(proc, P::kShimmerFreeze) == 1.0f;
        set(proc, P::kSfreezeOn, 0.0f);
        set(proc, P::kShimmerOn, 0.0f);
        tick(*editor);
        const bool canLetGo = hold->isEnabled() && freeze->isEnabled();
        press(*hold);
        press(*freeze);
        check(offLocked && pressed && canLetGo && get(proc, P::kSfreezeHold) == 0.0f && get(proc, P::kShimmerFreeze) == 0.0f,
              "PX4 HOLD and FREEZE wait for their effect; a pressed one can always be let go");
        set(proc, P::kDlySync, 1.0f);
        const float was = get(proc, P::kDlyTime);
        auto& tap = *dynamic_cast<juce::Button*>(&*editor->postFxTab().getChildren().getUnchecked(editor->postFxTab().getIndexOfChildComponent(hold) + 1));
        press(tap);
        juce::Thread::sleep(250);
        press(tap);
        check(tap.getButtonText() == "TAP" && get(proc, P::kDlySync) == 0.0f && get(proc, P::kDlyTime) != was && get(proc, P::kDlyTime) >= 200.0f,
              "PX5 TAP sets the time of Delay and switches its SYNC off", juce::String(get(proc, P::kDlyTime)));
        set(proc, P::kDlySync, 0.0f);
        set(proc, P::kDlyTime, was);
    }

    { // ---- the live screens of CREATIVE: captured only while shown, moving with sound, still without
        int at = 0;
        juce::StringArray wrong;
        const LiveScreen::Device expected[] = {LiveScreen::Device::tranceGate, LiveScreen::Device::glitch, LiveScreen::Device::bitcrusher,
                                               LiveScreen::Device::radio, LiveScreen::Device::grainCloud};
        set(proc, P::kGlitchBypass, 0.0f);
        set(proc, P::kRadioBypass, 0.0f);
        set(proc, P::kCrushOn, 1.0f);
        set(proc, P::kCrushBits, 5.0f);
        set(proc, P::kCloudOn, 1.0f);
        set(proc, P::kTgOn, 1.0f);
        for (const auto& d : kDevices) {
            if (d.post) continue;
            auto& tab = open(*editor, d);
            auto* screen = tab.instrument(d.index).screen();
            if (proc.liveScreen().selected() != expected[d.index]) wrong.add(juce::String(d.id) + " not selected");
            if (screen->shows()) wrong.add(juce::String(d.id) + " moves without sound");
            play(proc, *editor, 200, at);
            if (!screen->shows()) wrong.add(juce::String(d.id) + " does not move");
            if (shots != juce::File()) writePng(*editor, shots.getChildFile(juce::String(d.id) + ".png"));
            juce::Thread::sleep(LiveScreen::kStaleMs + 60);
            tick(*editor);
            if (screen->shows()) wrong.add(juce::String(d.id) + " stays live after the sound stopped");
        }
        check(wrong.isEmpty(), "PX6 five screens of CREATIVE are captured while open, move with sound and stop without it", wrong.joinIntoString("; "));
        firstOf<Nav>(*editor)->onSelectTab(Nav::Amp);
        const bool offOnAmp = proc.liveScreen().selected() == LiveScreen::Device::none;
        open(*editor, kDevices[1]);
        const bool post = proc.liveScreen().selected() == LiveScreen::Device::tremolo;
        editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        check(offOnAmp && post && proc.liveScreen().selected() == LiveScreen::Device::none,
              "PX7 another tab and a closed window capture nothing; POST-FX asks for its open effect");
        for (const char* id : {"glitch_bypass", "radio_bypass", "crush_on", "crush_bits", "cloud_on", "tgOn"})
            proc.getAPVTS().getParameter(id)->setValueNotifyingHost(proc.getAPVTS().getParameter(id)->getDefaultValue());
    }

    { // ---- the six live screens of POST-FX, with sound and after it
        int at = 0;
        juce::StringArray wrong, tails;
        const LiveScreen::Device expected[] = {LiveScreen::Device::chordHold, LiveScreen::Device::tremolo, LiveScreen::Device::delay,
                                               LiveScreen::Device::reverseDelay, LiveScreen::Device::reverb, LiveScreen::Device::shimmer};
        for (const char* id : {"sfreeze_on", "tremOn", "dlyOn", "rdlOn", "revOn", "shimmerOn"}) set(proc, id, 1.0f);
        set(proc, P::kDlyDuck, 60.0f);
        for (const auto& d : kDevices) {
            if (!d.post) continue;
            auto& tab = open(*editor, d);
            auto* screen = tab.instrument(d.index).screen();
            if (proc.liveScreen().selected() != expected[d.index]) wrong.add(juce::String(d.id) + " not selected");
            if (screen->shows()) wrong.add(juce::String(d.id) + " moves without sound");
            play(proc, *editor, 300, at);
            if (d.index == 0) { // HOLD catches what was just played
                press(*dynamic_cast<juce::Button*>(byId(*editor, P::kSfreezeHold)));
                play(proc, *editor, 120, at);
                auto* chord = dynamic_cast<stage::ChordHoldScreen*>(screen);
                if (chord->stateWords() != "HOLDING") wrong.add("HOLD says " + chord->stateWords());
            }
            if (d.index == 5) { // FREEZE takes the tail
                press(*dynamic_cast<juce::Button*>(byId(*editor, P::kShimmerFreeze)));
                play(proc, *editor, 300, at);
                if (tab.history.last().hold != LiveScreen::Hold::held && tab.history.last().hold != LiveScreen::Hold::catching) wrong.add("FREEZE holds nothing");
            }
            if (!screen->shows()) wrong.add(juce::String(d.id) + " does not move");
            else if (tab.history.last().inPeak <= 0.0f && tab.history.last().outPeak <= 0.0f) wrong.add(juce::String(d.id) + " shows silence");
            if (shots != juce::File()) writePng(*editor, shots.getChildFile(juce::String(d.id) + ".png"));
            if (d.index == 2 || d.index == 4) { // switched off, the tail still sounds and the screen says so
                press(tab.slot(d.index).button->lamp);
                play(proc, *editor, 40, at);
                if (screen->status() != "OFF, TAIL RINGING") tails.add(juce::String(d.id) + " " + screen->status());
                press(tab.slot(d.index).button->lamp);
                tick(*editor);
            }
            juce::Thread::sleep(LiveScreen::kStaleMs + 60);
            tick(*editor);
            if (screen->shows()) wrong.add(juce::String(d.id) + " stays live after the sound stopped");
        }
        check(wrong.isEmpty(), "PY1 six screens of POST-FX are captured while open and move with sound; HOLD and FREEZE are seen", wrong.joinIntoString("; "));
        check(tails.isEmpty(), "PY2 Delay and Reverb switched off say that their tail still rings", tails.joinIntoString("; "));
        for (const char* id : {"sfreeze_on", "sfreeze_hold", "tremOn", "dlyOn", "dlyDuck", "rdlOn", "revOn", "shimmerOn", "shimmerFreeze"})
            proc.getAPVTS().getParameter(id)->setValueNotifyingHost(proc.getAPVTS().getParameter(id)->getDefaultValue());
        play(proc, *editor, 300, at); // the held chord lets go
    }

    { // ---- what the screens say from the knobs
        const auto screenOf = [&](int device) { return open(*editor, kDevices[device]).instrument(kDevices[device].index).screen(); };
        auto* radio = dynamic_cast<stage::RadioScreen*>(screenOf(9));
        const auto plain = radio->bandText() + "|" + radio->limitText();
        set(proc, P::kRadioLowCut, 1500.0f);
        set(proc, P::kRadioHighCut, 1000.0f);
        tick(*editor);
        check(plain == "420 Hz - 2.80 kHz|" && radio->bandText() == "1.50 kHz - 1.65 kHz" && radio->limitText() == "HIGH CUT LIMITED (set 1.00 kHz)",
              "PX8 Radio names the band in use and says when High Cut is held up", radio->bandText() + " " + radio->limitText());
        auto* hold = dynamic_cast<stage::ChordHoldScreen*>(screenOf(0));
        const auto off = hold->stateWords();
        set(proc, P::kSfreezeOn, 1.0f);
        tick(*editor);
        const auto ready = hold->stateWords();
        set(proc, P::kSfreezeHold, 1.0f);
        tick(*editor);
        check(off == "OFF" && ready == "READY" && hold->stateWords() == "NOTHING HELD", "PX9 Chord Hold says OFF, READY, NOTHING HELD",
              off + " " + ready + " " + hold->stateWords());
        auto* pitch = open(*editor, kDevices[7]).instrument(1).findChildWithID(P::kGlitchPitch);
        const bool dim = pitch->getAlpha() < 0.5f;
        set(proc, P::kGlitchMode, 2.0f);
        tick(*editor);
        check(dim && pitch->getAlpha() > 0.9f, "PX10 PITCH DROP is dim outside Laser");
        if (shots != juce::File())
            for (const auto& d : kDevices) {
                open(*editor, d);
                writePng(*editor, shots.getChildFile(juce::String("knobs-") + d.id + ".png"));
            }
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
