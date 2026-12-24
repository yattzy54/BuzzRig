// buzzrig_ir_slots_ui_test - v3 card 11-mir-ui: the IR slots A..F on the IR tab and the microphones on CAB (16-ui-amp-cab), real editor and real processor, no file chooser.
// Optional argv[1]: directory for snapshots.
//
// Acceptance, fixed before the first run:
//   * each parameter of the slots (on CAB and on IR) has a control on its tab: it moves this parameter only, every key, wheel and drag is
//     whole gestures, it follows the host, is a MIDI Learn target and has a tip that starts with its lettering (P);
//   * files come through the window of the host (ComponentPeer): a good WAV, AIFF or FLAC fills the slot under the pointer and
//     switches it on; a broken one, another kind of file, two files or a drop beside the slots change neither the IR nor a parameter
//     nor one sample of the sound, and the slot says why (D);
//   * what the tab calls playing is what is heard: the output equals the one with exactly these slots on (S);
//   * a project whose file is gone names the file and says so, until another one is loaded or the slot is cleared (M);
//   * opening the window changes no byte of the state and no sample (O);
//   * with LINK on a click on an amp swaps Cab A for the cabinet of that amp, unless A holds a microphone or a file of the user, also
//     one that is still read or is gone; with LINK off A always stays; Cab B is never touched (L, R101);
//   * in all of these states, at 100, 150 and 200 %: everything inside the window, nothing on top of anything, texts whole (G).

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/GlassAmpSelector.h"

#include <CoreFoundation/CoreFoundation.h>

#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::DualCabIR;
using buzzrig::EffectCard;
using Nav = buzzrig::SignalChainNavBar;
namespace P = buzzrig::param;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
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
void tick(BuzzRigEditor& e) { ((juce::Timer*) &e)->timerCallback(); } // private base

juce::File writeIr(const juce::File& dir, const juce::String& name, float ring) {
    constexpr int n = 1500;
    juce::AudioBuffer<float> b(1, n);
    for (int i = 0; i < n; ++i) b.setSample(0, i, (i == 0 ? 0.9f : 0.3f * std::sin(ring * static_cast<float>(i))) * std::exp(-6.0f * static_cast<float>(i) / n));
    const auto f = dir.getChildFile(name);
    std::unique_ptr<juce::AudioFormat> format;
    if (f.hasFileExtension("wav")) format = std::make_unique<juce::WavAudioFormat>();
    else if (f.hasFileExtension("flac")) format = std::make_unique<juce::FlacAudioFormat>();
    else format = std::make_unique<juce::AiffAudioFormat>();
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(format->createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, n); }
    return f;
}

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
bool shownUnder(juce::Component* c, juce::Component* root) {
    for (; c != nullptr && c != root; c = c->getParentComponent())
        if (!c->isVisible()) return false;
    return c != nullptr;
}

constexpr int kBlock = 256;
void prepare(BuzzRigProcessor& p) {
    p.setRateAndBufferSizeDetails(48000.0, kBlock);
    p.prepareToPlay(48000.0, kBlock);
}
// From a fresh start, so that two renders of the same rig are the same samples.
std::vector<float> render(BuzzRigProcessor& p) {
    prepare(p);
    std::vector<float> out;
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    for (int b = 0; b < 60; ++b) {
        for (int i = 0; i < kBlock; ++i) {
            const int n = b * kBlock + i;
            const float s = (2.0f * static_cast<float>(n % 437) / 437.0f - 1.0f) * 0.25f * std::exp(-static_cast<float>(n % 6000) / 3000.0f);
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        midi.clear();
        p.processBlock(buf, midi);
        for (int c = 0; c < 2; ++c) out.insert(out.end(), buf.getReadPointer(c), buf.getReadPointer(c) + kBlock);
    }
    return out;
}
float peakOf(const std::vector<float>& a) { float m = 0; for (float v : a) m = std::max(m, std::abs(v)); return m; }
float difference(const std::vector<float>& a, const std::vector<float>& b) {
    float m = a.size() == b.size() ? 0.0f : 1.0e9f;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) m = std::max(m, std::abs(a[i] - b[i]));
    return m;
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) { juce::MemoryBlock m; p.getStateInformation(m); return m; }
juce::String textOf(const juce::MemoryBlock& m) { // AudioProcessor binary = 8-byte header + XML text
    return juce::String::fromUTF8(static_cast<const char*>(m.getData()) + 8, static_cast<int>(m.getSize()) - 9);
}
std::vector<float> values(BuzzRigProcessor& p) {
    std::vector<float> v;
    for (auto* prm : p.getParameters()) v.push_back(prm->getValue());
    return v;
}
juce::MouseEvent mouseAt(juce::Component& c, juce::Point<float> at, juce::Point<float> from, int clicks = 1, bool button = true) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(button ? juce::ModifierKeys::leftButtonModifier : 0),
            0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, at != from};
}
struct Gestures : juce::AudioProcessorParameter::Listener {
    int depth = 0, whole = 0;
    bool stray = false;
    void parameterValueChanged(int, float) override { stray = stray || depth != 1; }
    void parameterGestureChanged(int, bool starting) override {
        depth += starting ? 1 : -1;
        if (depth == 0) ++whole;
        stray = stray || depth < 0 || depth > 1;
    }
};

struct Rig {
    BuzzRigProcessor proc;
    std::unique_ptr<BuzzRigEditor> editor;
    Nav* nav = nullptr;

    explicit Rig(const juce::MemoryBlock* state = nullptr) {
        prepare(proc);
        if (state != nullptr) {
            proc.setStateInformation(state->getData(), static_cast<int>(state->getSize()));
            wait();
        }
    }
    void open() {
        editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setTopLeftPosition(-3000, 0);
        editor->addToDesktop(0); // files arrive through the window
        editor->setVisible(true);
        nav = firstOf<Nav>(*editor);
        page(0);
    }
    void page(int i) { // 0: CAB, 1: IR
        nav->onSelectTab(i == 0 ? Nav::Cab : Nav::Ir);
        tick(*editor);
    }
    void wait() {
        pump([this] {
            for (int i = 0; i < DualCabIR::kNumSlots; ++i) if (proc.isCabIrLoadPending(i)) return false;
            return true;
        });
        settle(60); // the message with the result
        if (editor != nullptr) tick(*editor);
    }
    buzzrig::IrTab& ir() { return *dynamic_cast<buzzrig::IrTab*>(byId(*editor, "irTab")); }
    buzzrig::CabTab& cab() { return *dynamic_cast<buzzrig::CabTab*>(byId(*editor, "cabTab")); }
    juce::String head() { return ir().content().cabLine; }
    void pick(int slot) {
        ir().select(slot);
        tick(*editor);
    }
    void press(int slot, juce::Button& b) {
        pick(slot);
        b.onClick();
        tick(*editor);
    }
    juce::String text(int slot) { // what the row, or the empty place, of the slot says
        const auto& row = ir().content().rows[static_cast<size_t>(slot)];
        juce::StringArray all{row.name, row.sub};
        all.removeEmptyStrings();
        return row.filled ? all.joinIntoString(" / ") : row.sub.isEmpty() ? juce::String("EMPTY") : "EMPTY / " + row.sub;
    }
    juce::String cardText(int slot) { return cab().cards[static_cast<size_t>(slot)].status->getText(); }
    // The middle of a slot in the window, on IR.
    juce::Point<int> placeOf(int slot) {
        auto* area = firstOf<buzzrig::IrDropArea>(*editor);
        return editor->getLocalPoint(area, area->place(slot).getCentre());
    }
    // As the Finder does it. The slot that lit up on the way is returned.
    int drop(juce::Point<int> at, const juce::StringArray& files, const juce::File& shot = {}) {
        auto* peer = editor->getPeer();
        juce::ComponentPeer::DragInfo info;
        info.files = files;
        info.position = at;
        peer->handleDragMove(info);
        auto* area = firstOf<buzzrig::IrDropArea>(*editor);
        const int lit = area->litSlot();
        if (shot != juce::File()) snapshot(shot);
        peer->handleDragDrop(info);
        settle(20);
        wait();
        return area->litSlot() == -1 ? lit : 99;
    }
    int drop(int slot, const juce::File& f) { page(1); return drop(placeOf(slot), {f.getFullPathName()}); }
    void snapshot(const juce::File& f) {
        const auto img = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        f.deleteFile();
        juce::FileOutputStream out(f);
        juce::PNGImageFormat().writeImageToStream(img, out);
    }
};

// Everything on the CAB stage: inside the window, clear of each other, texts whole.
juce::StringArray layoutFaults(Rig& rig, const juce::File& shots, const juce::String& name) {
    juce::StringArray faults;
    auto& editor = *rig.editor;
    for (int pct : {100, 150, 200}) {
        editor.setUiScale(pct);
        tick(editor);
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> boxes;
        std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (!child->isVisible()) continue;
                auto* label = dynamic_cast<juce::Label*>(child);
                auto* button = dynamic_cast<juce::Button*>(child);
                if (label == nullptr && button == nullptr && dynamic_cast<juce::Slider*>(child) == nullptr
                    && dynamic_cast<juce::ComboBox*>(child) == nullptr) { walk(*child); continue; }
                auto area = child->getLocalBounds();
                const auto what = name + " " + juce::String(pct) + " " + (label != nullptr ? label->getText() : child->getComponentID());
                if (label != nullptr) {
                    if (label->getText().isEmpty()) continue;
                    const int w = static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(label->getFont(), label->getText())));
                    if (w > area.getWidth() && label->getTooltip().isEmpty()) faults.add(what + " is cut"); // a file name may be
                    area = label->getJustificationType().testFlags(juce::Justification::left)
                         ? area.withWidth(juce::jmin(w, area.getWidth())) : area.withSizeKeepingCentre(juce::jmin(w, area.getWidth()), juce::jmin(area.getHeight(), 14));
                }
                if (auto* slider = dynamic_cast<juce::Slider*>(child))
                    for (auto* part : slider->getChildren())
                        if (auto* box = dynamic_cast<juce::Label*>(part))
                            if (juce::GlyphArrangement::getStringWidth(box->getFont(), box->getText()) > static_cast<float>(box->getWidth())) faults.add(what + " value " + box->getText());
                boxes.emplace_back(editor.getLocalArea(child, area), what);
            }
        };
        const bool onCab = firstOf<Nav>(editor)->getActiveTab() == Nav::Cab;
        walk(*byId(editor, onCab ? "cabTab" : "irTab"));
        for (size_t i = 0; i < boxes.size(); ++i) {
            if (!editor.getLocalBounds().contains(boxes[i].first)) faults.add(boxes[i].second + " outside");
            for (size_t j = i + 1; j < boxes.size(); ++j)
                if (const auto x = boxes[i].first.getIntersection(boxes[j].first); x.getWidth() > 2 && x.getHeight() > 2)
                    faults.add(boxes[i].second + " on " + boxes[j].second);
        }
        if (boxes.size() < 18) faults.add(name + " only " + juce::String(static_cast<int>(boxes.size())));
        if (shots != juce::File()) rig.snapshot(shots.getChildFile("cab-" + name + "-" + juce::String(pct) + ".png"));
    }
    editor.setUiScale(100);
    tick(editor);
    return faults;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig_ir_slots_ui_test-" + juce::Uuid().toString());
    dir.createDirectory();
    const juce::ScopeGuard removeDir{[&dir] { dir.deleteRecursively(); }};
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    if (argc > 1) shots.createDirectory();

    const std::array<juce::File, 6> good{writeIr(dir, "Oversized V30 SM57.wav", 0.05f), writeIr(dir, "Greenback R121.aiff", 0.09f),
                                         writeIr(dir, "Mesa 4x12 V30 SM57 cap edge 2 cm off axis take 07.wav", 0.13f), writeIr(dir, "Room.flac", 0.21f),
                                         writeIr(dir, "Creamback MD421.aif", 0.31f), writeIr(dir, "Fender 1x12 U87.wav", 0.4f)};
    const auto broken = dir.getChildFile("Broken.wav"), foreign = dir.getChildFile("Song.mp3"), folder = dir.getChildFile("Folder.wav");
    broken.replaceWithText("this is no audio at all");
    foreign.replaceWithText("ID3 neither is this");
    folder.createDirectory();
    juce::StringArray layout;

    { // ---- O: the window changes nothing ----
        Rig rig;
        rig.proc.performHousekeeping();
        const auto before = stateOf(rig.proc);
        const auto sound = render(rig.proc);
        rig.open();
        for (int p : {1, 0, 1}) rig.page(p);
        check(stateOf(rig.proc) == before && peakOf(sound) > 0.001f && difference(render(rig.proc), sound) == 0.0f,
              "O1 the open window changes no byte of the state and no sample");
        check(rig.head().startsWith("ON THE CAB TAB:") && rig.text(0).endsWith("MIC ON CAB") && rig.text(2) == "EMPTY"
                  && !rig.ir().clear.isVisible() && rig.ir().slots[2].empty.isVisible() && !rig.ir().slots[2].row.isVisible(),
              "O2 a new project: A and B play, C to F are empty and invite a file", rig.head() + " | " + rig.text(0) + " | " + rig.text(2));
        rig.page(1);
        layout.addArray(layoutFaults(rig, shots, "2-empty"));
        rig.page(0);
        layout.addArray(layoutFaults(rig, shots, "1-new"));
    }

    { // ---- P: the forty parameters ----
        Rig rig;
        rig.open();
        juce::StringArray faults;
        int done = 0;
        auto* learn = dynamic_cast<juce::Button*>(byId(*rig.editor, "midiLearn"));
        auto* layer = firstOf<buzzrig::MidiLearnLayer>(*rig.editor);
        for (int place = 0; place < 8; ++place) { // CAB with the microphone A and B, then the six slots of IR
            const bool onCab = place < 2;
            const int slot = onCab ? place : place - 2;
            const auto& id = P::kCabSlots[static_cast<size_t>(slot)];
            std::vector<std::pair<const char*, const char*>> own{{id.mute, "MUTE"}, {id.solo, "SOLO"}, {id.level, "LEVEL"}, {id.pan, "PAN"},
                                                                 {id.delay, "DELAY"}, {id.phase, "PHASE"}, {id.hpf, "LOW CUT"}, {id.lpf, "HIGH CUT"}};
            rig.page(onCab ? 0 : 1);
            if (onCab) {
                rig.cab().stage.select(slot);
                own.insert(own.end(), {{slot == 0 ? P::kCabAMicPos : P::kCabBMicPos, "POSITION"}, {slot == 0 ? P::kCabAMicDist : P::kCabBMicDist, "DISTANCE"}});
            } else {
                rig.pick(slot);
                if (slot >= 2) set(rig.proc, id.on, 0.0f);
                own.push_back({id.on, "ON"});
                if (slot >= 2) rig.drop(slot, good[static_cast<size_t>(slot)]); // an empty slot has no row, so no ON and LEVEL
                rig.pick(slot);
            }
            tick(*rig.editor);
            auto& tab = onCab ? static_cast<juce::Component&>(rig.cab()) : static_cast<juce::Component&>(rig.ir());
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets;
            for (const auto& t : layer->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            for (const auto& [paramId, lettering] : own) {
                ++done;
                const juce::String name(paramId);
                juce::Component* c = nullptr; // the one that is shown: the knobs of the other slots are hidden
                for (auto* child : tab.getChildren())
                    if (child->getComponentID() == name && child->isVisible()) c = child;
                auto* prm = rig.proc.getAPVTS().getParameter(name);
                if (c == nullptr || !shownUnder(c, rig.editor.get())) { faults.add(name + " has no control"); continue; }
                const juce::String word(lettering);
                if (auto* b = dynamic_cast<juce::Button*>(c); b != nullptr && !b->getButtonText().endsWith(word)) faults.add(name + " reads " + b->getButtonText());
                if (!targets.contains(name)) faults.add(name + " cannot be learned");
                if (!c->getWantsKeyboardFocus()) faults.add(name + " takes no keys");
                if (!dynamic_cast<juce::TooltipClient*>(c)->getTooltip().startsWith(word == "ON" && slot < 2 ? juce::String("CAB ") : word + ":")) faults.add(name + " tip");
                Gestures g;
                prm->addListener(&g);
                std::vector<float> all;
                const auto look = [&](const char* what) {
                    const auto now = values(rig.proc);
                    int others = 0;
                    bool mine = false;
                    for (int i = 0; i < static_cast<int>(now.size()); ++i)
                        if (now[static_cast<size_t>(i)] != all[static_cast<size_t>(i)]) { if (rig.proc.getParameters()[i] == prm) mine = true; else ++others; }
                    if (!mine || others != 0) faults.add(name + " " + what + (mine ? " moves others" : " does nothing"));
                    all = now;
                };
                int actions = 0;
                if (auto* s = dynamic_cast<juce::Slider*>(c)) {
                    prm->setValueNotifyingHost(0.5f);
                    const double at = s->getValue();
                    if (std::abs(at - prm->convertFrom0to1(prm->getValue())) > 1.0e-3) faults.add(name + " does not follow");
                    g = {};
                    all = values(rig.proc);
                    s->keyPressed(juce::KeyPress(juce::KeyPress::upKey)); look("key"); ++actions;
                    s->mouseWheelMove(mouseAt(*s, {20, 20}, {20, 20}, 1, false), {0.0f, 0.4f, false, false, false}); look("wheel"); ++actions;
                    const juce::Point<float> from(20, 30);
                    s->mouseDown(mouseAt(*s, from, from));
                    s->mouseDrag(mouseAt(*s, from.translated(0, -20), from));
                    s->mouseDrag(mouseAt(*s, from.translated(0, -40), from));
                    s->mouseUp(mouseAt(*s, from.translated(0, -40), from));
                    look("drag"); ++actions;
                    s->mouseDoubleClick(mouseAt(*s, from, from, 2)); look("double click"); ++actions;
                    if (prm->getValue() != prm->getDefaultValue()) faults.add(name + " double click is not the default");
                    juce::Label* box = nullptr; // the number under the knob, typed after a double click on it
                    if (onCab) {
                        const auto& m = rig.cab().mics[static_cast<size_t>(slot)];
                        for (const auto* k : {&m.pos, &m.dist, &m.level, &m.pan, &m.delay, &m.hpf, &m.lpf})
                            if (k->slider == s) box = k->value;
                    } else {
                        const auto& r = rig.ir().slots[static_cast<size_t>(slot)];
                        for (const auto* k : {&r.level, &r.pan, &r.delay, &r.hpf, &r.lpf})
                            if (k->slider == s) box = k->value;
                    }
                    if (box == nullptr || !box->isVisible()) faults.add(name + " has no number");
                    else {
                        box->setText(slot % 2 == 0 ? "3000" : "-3000", juce::sendNotificationSync);
                        ++actions;
                        if (values(rig.proc) == all) // that end was the default: type the other one
                            box->setText(slot % 2 == 0 ? "-3000" : "3000", juce::sendNotificationSync);
                    }
                    look("typed value");
                } else {
                    all = values(rig.proc);
                    for (int i = 0; i < 2; ++i) {
                        const float at = prm->getValue();
                        c->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
                        pump([&] { return prm->getValue() != at; }, 2000);
                        look("key");
                        ++actions;
                    }
                    auto* b = dynamic_cast<juce::Button*>(c);
                    prm->removeListener(&g);
                    set(rig.proc, paramId, 1.0f);
                    if (!b->getToggleState()) faults.add(name + " does not follow");
                }
                prm->removeListener(&g);
                if (g.stray || g.depth != 0 || g.whole < actions) faults.add(name + " gestures " + juce::String(g.whole) + " of " + juce::String(actions) + (g.stray ? " stray" : ""));
                prm->setValueNotifyingHost(prm->getDefaultValue());
            }
        }
        check(done == 2 * 10 + 6 * 9 && faults.isEmpty(), "P1 the parameters of the slots and microphones on CAB and IR: own control, keys, wheel, drag, whole gestures, automation, MIDI Learn, tip", juce::String(done) + " " + faults.joinIntoString("; "));

        { // the neighbour between the racks (11-cab-dynamics) still works
            rig.page(0);
            learn->setToggleState(true, juce::sendNotificationSync);
            bool target = false;
            for (const auto& x : layer->targets()) target = target || x.paramId == P::kCabDynamics;
            learn->setToggleState(false, juce::sendNotificationSync);
            auto* knob = dynamic_cast<juce::Slider*>(byId(*rig.editor, P::kCabDynamics));
            if (knob != nullptr) knob->setValue(40.0, juce::sendNotificationSync);
            check(knob != nullptr && shownUnder(knob, rig.editor.get()) && target && get(rig.proc, P::kCabDynamics) == 40.0f
                      && knob->getTooltip().startsWith("DYNAMICS:"), "P3 DYNAMICS stays on CAB: turns its parameter, can be learned, has its tip");
            set(rig.proc, P::kCabDynamics, 0.0f);
        }

        // the keys reach the rows and every control of the chosen slot, named by slot
        rig.page(1);
        rig.pick(3);
        juce::StringArray order;
        for (auto* c : juce::KeyboardFocusTraverser().getAllComponents(rig.editor->getChildComponent(0)))
            if (rig.ir().isParentOf(c)) order.add(c->getComponentID());
        const auto& d = P::kCabSlots[3];
        juce::StringArray missing;
        for (const char* wanted : {d.on, d.level, d.pan, d.delay, d.hpf, d.lpf, d.phase, d.mute, d.solo, "irRowD", "irLoad", "irClear", "irAlign", "irRef"})
            if (!order.contains(wanted)) missing.add(wanted);
        check(missing.isEmpty() && !order.contains(P::kCabSlots[4].pan), "P2 Tab reaches the row and the controls of the chosen slot and no others",
              missing.joinIntoString(" ") + " | " + order.joinIntoString(", "));
    }

    { // ---- D: files ----
        Rig rig;
        rig.open();
        juce::StringArray faults;
        set(rig.proc, P::kCabSecOn, 0.0f);
        for (int slot = 0; slot < 6; ++slot) {
            const int lit = rig.drop(slot, good[static_cast<size_t>(slot)]);
            const auto info = rig.proc.getCabSlotInfo(slot);
            if (lit != slot) faults.add("lit " + juce::String(lit) + " for " + juce::String(slot));
            if (!info.isCustomIr || info.filePath != good[static_cast<size_t>(slot)].getFullPathName() || rig.proc.getCabSlotError(slot).isNotEmpty())
                faults.add(DualCabIR::getSlotName(slot) + " " + info.filePath + " " + rig.proc.getCabSlotError(slot));
            if (get(rig.proc, P::kCabSlots[static_cast<size_t>(slot)].on) < 0.5f || get(rig.proc, P::kCabSecOn) < 0.5f) faults.add("not switched on");
            for (int other = slot + 1; other < 6; ++other)
                if (rig.proc.getCabSlotInfo(other).isCustomIr) faults.add("also in " + juce::String(other));
        }
        rig.page(1);
        for (int slot = 0; slot < 6; ++slot)
            if (!rig.ir().content().rows[static_cast<size_t>(slot)].lit) faults.add(juce::String(slot) + " says " + rig.text(slot));
        check(faults.isEmpty(),
              "D1 WAV, AIFF, AIF and FLAC dropped on A to F: each in its slot, on, and the page says so", faults.joinIntoString("; "));
        layout.addArray(layoutFaults(rig, shots, "2-six"));

        faults.clear();
        const auto sound = render(rig.proc);
        const auto was = values(rig.proc);
        struct Case { juce::StringArray files; const char* says; };
        const Case cases[] = {{{broken.getFullPathName()}, "BROKEN OR UNSUPPORTED FILE"}, {{foreign.getFullPathName()}, "NOT WAV, AIFF OR FLAC"},
                              {{folder.getFullPathName()}, "NOT WAV, AIFF OR FLAC"}, {{good[0].getFullPathName(), good[1].getFullPathName()}, "ONE FILE AT A TIME"},
                              {{dir.getChildFile("Gone.wav").getFullPathName()}, "FILE NOT FOUND"}};
        for (int slot : {2, 5, 0, 1})
            for (const auto& c : cases) {
                rig.page(1);
                rig.drop(rig.placeOf(slot), c.files);
                const auto info = rig.proc.getCabSlotInfo(slot);
                const auto says = rig.text(slot);
                if (info.filePath != good[static_cast<size_t>(slot)].getFullPathName() || !info.isCustomIr) faults.add(juce::String(c.says) + ": the IR of " + juce::String(slot) + " changed");
                if (!says.contains(c.says)) faults.add(juce::String(slot) + " says " + says);
                if (!(says.endsWith("THE IR STAYS") && rig.ir().content().rows[static_cast<size_t>(slot)].lit)) faults.add(says);
                for (int i = 0; i < 40; ++i) tick(*rig.editor);
                if (rig.text(slot) != says) faults.add(juce::String(slot) + " forgets: " + rig.text(slot));
            }
        check(faults.isEmpty() && values(rig.proc) == was && difference(render(rig.proc), sound) == 0.0f,
              "D2 a broken file, an MP3, a folder, two files, a missing file: IR, parameters and sound stay, the slot says why", faults.joinIntoString("; "));
        rig.page(0);
        layout.addArray(layoutFaults(rig, shots, "1-errors"));
        rig.page(1);
        layout.addArray(layoutFaults(rig, shots, "2-errors"));

        const auto kept = stateOf(rig.proc);
        const int beside = rig.drop({200, 400}, {good[0].getFullPathName()}); // on the ball
        check(beside == -1 && stateOf(rig.proc) == kept, "D3 a file dropped beside the slots does nothing", juce::String(beside));
        rig.drop(2, good[5]);
        const auto right = rig.text(2);
        check(right == "Fender 1x12 U87 / FILE", "D4 the next good file takes the message away", right);
        if (argc > 1) {
            rig.page(1);
            rig.drop(rig.placeOf(3), {good[3].getFullPathName()}, shots.getChildFile("cab-2-drag.png"));
            rig.drop(rig.placeOf(4), {foreign.getFullPathName()}, shots.getChildFile("cab-2-drag-wrong.png"));
            rig.drop(rig.placeOf(0), {good[0].getFullPathName()}, shots.getChildFile("cab-2-drag-a.png"));
        }

        // CLEAR
        rig.press(4, rig.ir().clear);
        rig.press(2, rig.ir().clear);
        check(rig.proc.getCabSlotInfo(2).isEmpty && rig.proc.getCabSlotInfo(4).isEmpty && !rig.proc.getCabSlotInfo(3).isEmpty
                  && rig.text(2) == "EMPTY" && rig.text(4) == "EMPTY" && good[4].existsAsFile(),
              "D5 CLEAR empties its slot only, the file stays on the disk", rig.text(2) + " " + rig.text(4));
        rig.drop(2, broken);
        check(rig.text(2) == "EMPTY / BROKEN OR UNSUPPORTED FILE", "D6 a broken file on an empty slot", rig.text(2));
        rig.pick(0);
        const bool loaded = rig.ir().selected() == 0;
        rig.ir().slots[3].row.onClick();
        check(loaded && rig.ir().selected() == 3 && !rig.ir().slots[3].empty.isVisible() && rig.ir().slots[2].empty.isVisible(),
              "D7 an empty slot is a place to load into, a loaded one a row that shows its knobs");

        // the files of the folder, and the built-in cabinet of A and back to the file
        const auto takes = dir.getChildFile("takes");
        takes.createDirectory();
        std::vector<juce::File> three;
        for (const char* n : {"take 1.wav", "take 2.wav", "take 10.wav"}) three.push_back(writeIr(takes, n, 0.07f));
        takes.getChildFile("take 3.wav").replaceWithText("no audio");
        rig.drop(3, three[0]);
        juce::StringArray walked;
        const auto here = [&] { return juce::File(rig.proc.getCabSlotInfo(3).filePath).getFileName(); };
        for (auto* b : {&rig.ir().next, &rig.ir().next, &rig.ir().next, &rig.ir().next, &rig.ir().prev}) {
            rig.press(3, *b);
            rig.wait();
            walked.add(here());
        }
        check(walked == juce::StringArray{"take 2.wav", "take 2.wav", "take 10.wav", "take 1.wav", "take 10.wav"},
              "D8 < and > step through the folder by name, a broken file is passed over", walked.joinIntoString(", "));
        rig.drop(0, three[1]);
        rig.page(0);
        const auto own = rig.cardText(0);
        const auto action = rig.cab().cards[0].action.getButtonText();
        rig.proc.selectCabPreset(0, 1);
        tick(*rig.editor);
        const auto kept2 = rig.cardText(0);
        const bool back = rig.cab().cards[0].action.getButtonText() == "PUT BACK" && rig.cab().cards[0].box->getText() == "4x12 Modern";
        rig.cab().cards[0].action.onClick();
        rig.wait();
        check(action == "FILE ON IR" && kept2 == "YOUR IR IS KEPT" && back && rig.proc.getCabSlotInfo(0).filePath == three[1].getFullPathName()
                  && rig.cab().cards[0].box->getText().endsWith("take 2"),
              "D9 the card of CAB A: own file, the built-in cabinet with the file kept, and back", own + " | " + action + " | " + kept2);
    }

    { // ---- S: what is said to play is what is heard ----
        Rig rig;
        rig.open();
        for (int slot : {0, 1, 2, 3, 5}) rig.drop(slot, good[static_cast<size_t>(slot)]); // E stays empty
        rig.page(1);
        juce::Random random(11);
        juce::StringArray faults, seen;
        for (int round = 0; round < 40; ++round) {
            for (const auto& id : P::kCabSlots) {
                set(rig.proc, id.on, random.nextFloat() < 0.75f ? 1.0f : 0.0f);
                set(rig.proc, id.mute, random.nextFloat() < 0.25f ? 1.0f : 0.0f);
                set(rig.proc, id.solo, round % 2 == 1 && random.nextFloat() < 0.3f ? 1.0f : 0.0f);
            }
            tick(*rig.editor);
            juce::StringArray playing;
            for (int slot = 0; slot < 6; ++slot)
                if (rig.ir().content().rows[static_cast<size_t>(slot)].lit) playing.add(DualCabIR::getSlotName(slot));
            const auto label = rig.head().startsWith("ON THE CAB TAB") ? "NOW PLAYING: " + playing.joinIntoString(" ") : rig.head();
            seen.addIfNotAlreadyThere(label.upToFirstOccurrenceOf(":", false, false));
            const auto heard = render(rig.proc);
            if (label.startsWith("SILENT")) {
                if (peakOf(heard) > 0.0f) faults.add(label + " " + juce::String(peakOf(heard)));
                continue;
            }
            const bool dry = label.startsWith("ALL SLOTS OFF");
            for (int slot = 0; slot < 6; ++slot) {
                const auto& id = P::kCabSlots[static_cast<size_t>(slot)];
                set(rig.proc, id.on, !dry && playing.contains(DualCabIR::getSlotName(slot)) ? 1.0f : 0.0f);
                set(rig.proc, id.mute, 0.0f);
                set(rig.proc, id.solo, 0.0f);
            }
            if (const float d = difference(render(rig.proc), heard); d > 1.0e-6f || peakOf(heard) < 0.001f) faults.add(label + " differs by " + juce::String(d));
        }
        check(faults.isEmpty() && seen.contains("NOW PLAYING") && seen.contains("SILENT"), "S1 forty random settings of On, Mute and Solo: the slots said to play are the ones heard",
              seen.joinIntoString(", ") + " " + faults.joinIntoString("; "));

        for (const auto& id : P::kCabSlots) { set(rig.proc, id.on, 1.0f); set(rig.proc, id.mute, 0.0f); set(rig.proc, id.solo, 0.0f); }
        set(rig.proc, P::kCabSlots[2].solo, 1.0f);
        set(rig.proc, P::kCabSlots[5].mute, 1.0f);
        tick(*rig.editor);
        juce::StringArray says{rig.text(2), rig.text(3), rig.text(4), rig.text(5)};
        layout.addArray(layoutFaults(rig, shots, "2-solo"));
        for (int slot : {0, 1, 3, 5}) set(rig.proc, P::kCabSlots[static_cast<size_t>(slot)].solo, 1.0f); // the longest state, on E
        rig.drop(4, good[1]);
        const auto longest = rig.text(4);
        layout.addArray(layoutFaults(rig, shots, "2-solos"));
        rig.press(4, rig.ir().clear);
        for (int slot : {0, 1, 3, 5}) set(rig.proc, P::kCabSlots[static_cast<size_t>(slot)].solo, 0.0f);
        rig.page(0);
        set(rig.proc, P::kCabSlots[0].mute, 1.0f);
        tick(*rig.editor);
        says.addArray({rig.cardText(0), rig.cardText(1)});
        layout.addArray(layoutFaults(rig, shots, "1-solo"));
        set(rig.proc, P::kCabSecOn, 0.0f);
        rig.page(1);
        says.addArray({rig.text(2), rig.head()});
        const juce::StringArray expected{"Mesa 4x12 V30 SM57 cap edge 2 cm off axis take 07 / FILE  SOLO", "Room / SILENT: SOLO ON C", "EMPTY",
                                         "Fender 1x12 U87 / MUTED", "NOT HEARD: MUTED", "NOT HEARD: SOLO ON C",
                                         "Mesa 4x12 V30 SM57 cap edge 2 cm off axis take 07 / CAB IS OFF", "SECTION OFF: CAB AND IR ARE BYPASSED TOGETHER"};
        check(says == expected && longest == "Greenback R121 / SILENT: SOLO ON A B C D F", "S2 a silent slot says what silences it, on both tabs",
              says.joinIntoString(" | ") + " | " + longest);
    }

    { // ---- L: AMP/CAB LINK ----
        const auto click = [](Rig& rig, int amp) {
            auto* selector = firstOf<buzzrig::GlassAmpSelector>(*rig.editor);
            const auto at = buzzrig::GlassAmpSelector::ampArea(amp).getCentre().toFloat();
            selector->mouseDown(mouseAt(*selector, at, at));
        };
        const auto amps = [&](Rig& rig, const std::function<bool(int)>& right) {
            bool ok = true;
            const int b = rig.proc.getCabSlotInfo(1).builtinPreset;
            for (int amp : {0, 1, 3, 2, 0}) {
                click(rig, amp);
                rig.wait();
                ok = ok && juce::roundToInt(get(rig.proc, P::kAmpChannel)) == amp && right(amp) && rig.proc.getCabSlotInfo(1).builtinPreset == b;
            }
            return ok;
        };
        const auto holds = [](Rig& rig, int preset) { const auto i = rig.proc.getCabSlotInfo(0); return !i.isCustomIr && i.builtinPreset == preset; };
        const auto holdsFile = [](Rig& rig, const juce::File& f) { const auto i = rig.proc.getCabSlotInfo(0); return i.isCustomIr && i.filePath == f.getFullPathName(); };
        {
            Rig rig;
            rig.open();
            check(get(rig.proc, P::kAmpCabLink) > 0.5f && amps(rig, [&](int amp) { return holds(rig, amp); }), "L1 the cabinets of the amps follow the amp");
            bool kept = true;
            for (int mic = DualCabIR::kNumComputedPresets; mic < DualCabIR::kNumBuiltinPresets; ++mic) {
                rig.proc.selectCabPreset(0, mic);
                kept = kept && amps(rig, [&](int) { return holds(rig, mic); });
            }
            check(kept, "L2 each of the six microphones stays");
            rig.proc.selectCabPreset(0, 1);
            check(amps(rig, [&](int amp) { return holds(rig, amp); }), "L3 a cabinet of an amp again: it follows again");
            set(rig.proc, P::kAmpCabLink, 0.0f);
            rig.proc.selectCabPreset(0, 1);
            check(amps(rig, [&](int) { return holds(rig, 1); }), "L4 LINK off: nothing follows");
        }
        {
            Rig rig;
            rig.open();
            const auto big = dir.getChildFile("Big.wav"); // its fingerprint takes a while to read
            good[0].copyFileTo(big);
            {
                juce::FileOutputStream more(big);
                const juce::MemoryBlock zeros(1 << 20, true);
                for (int i = 0; i < 64; ++i) more.write(zeros.getData(), zeros.getSize());
            }
            rig.proc.loadCabIrFileAsync(0, big);
            const bool before = rig.proc.isCabIrLoadPending(0) && !rig.proc.getCabSlotInfo(0).isCustomIr;
            click(rig, 0);
            const bool after = rig.proc.isCabIrLoadPending(0);
            rig.wait();
            check(before && after && holdsFile(rig, big), "L5 a file that is still read stays, and arrives", juce::String(static_cast<int>(before)) + juce::String(static_cast<int>(after)));
            check(amps(rig, [&](int) { return holdsFile(rig, big); }), "L6 and stays once it is in");
            const auto state = stateOf(rig.proc);
            rig.proc.selectCabPreset(0, 1);
            check(amps(rig, [&](int amp) { return holds(rig, amp); }), "L10 the amp BUZZ puts its own cabinet too, not the IR of before");
            big.deleteFile();
            Rig lost(&state);
            lost.open();
            const auto error = lost.proc.getCabSlotError(0);
            check(error.isNotEmpty() && amps(lost, [&](int) { return lost.proc.getCabSlotError(0) == error && holds(lost, 2); }) && lost.proc.getMissingFiles().size() == 1,
                  "L7 the link to a file that is gone stays", error);
            lost.proc.copyAbSide(0); // A over the empty B
            lost.wait();
            const auto places = [&lost] {
                juce::StringArray all;
                for (const auto& m : lost.proc.getMissingFiles()) all.addArray(m.places);
                return all.joinIntoString("+");
            };
            const auto two = places();
            const bool stays = amps(lost, [&](int) { return lost.proc.getCabSlotError(0) == error; });
            lost.proc.selectCabPreset(0, 1);
            const auto one = places();
            const bool follows = amps(lost, [&](int amp) { return holds(lost, amp); });
            check(two == "RIG A CAB A+RIG B CAB A" && stays && one == "RIG B CAB A" && follows, "L8 with two sides only the file of the playing one counts",
                  lost.proc.getAbStatus().error + "; " + two + ", " + one + ", " + juce::String(static_cast<int>(stays)) + juce::String(static_cast<int>(follows)));
        }
        {
            Rig rig;
            rig.open();
            rig.proc.loadCabIrFileAsync(0, broken);
            rig.wait();
            check(rig.proc.getCabSlotError(0).isNotEmpty() && amps(rig, [&](int amp) { return holds(rig, amp); }), "L9 a file that could not be read is no choice: the cabinets follow");
        }
    }

    { // ---- M: a project whose file is gone ----
        juce::MemoryBlock project;
        {
            Rig rig;
            rig.open();
            rig.drop(2, good[2]);
            rig.drop(3, good[3]);
            project = stateOf(rig.proc);
        }
        const auto away = dir.getChildFile("away.bin");
        good[2].moveFileTo(away);
        Rig rig(&project);
        const auto lost = stateOf(rig.proc); // the project again, with the file marked as missing
        rig.open();
        rig.page(1);
        const auto says = rig.text(2);
        rig.pick(2);
        auto* missing = byId(*rig.editor, "missingOpen");
        check(says == "Mesa 4x12 V30 SM57 cap edge 2 cm off axis take 07 / FILE NOT FOUND, NO SOUND" && rig.ir().locate.isVisible()
                  && missing != nullptr && missing->isVisible() && rig.ir().content().rows[3].lit && stateOf(rig.proc) == lost
                  && textOf(lost).contains("cap edge 2 cm off axis take 07.wav\""),
              "M1 the slot names the lost file and offers LOCATE, D plays on, the project keeps the link", says);
        layout.addArray(layoutFaults(rig, shots, "2-missing"));
        rig.drop(2, good[4]);
        const auto replaced = rig.text(2);
        away.moveFileTo(good[2]);
        Rig back(&project);
        back.open();
        back.page(1);
        check(replaced == "Creamback MD421 / FILE" && back.text(2).startsWith("Mesa") && back.ir().content().rows[2].lit,
              "M2 another file, or the old one back in its place, brings the slot back", replaced + " | " + back.text(2));
        good[2].deleteFile();
        Rig cleared(&project);
        cleared.open();
        cleared.page(1);
        cleared.press(2, cleared.ir().clear);
        cleared.wait();
        check(cleared.text(2) == "EMPTY" && !byId(*cleared.editor, "missingOpen")->isVisible(), "M3 FORGET lets go of a lost file", cleared.text(2));
    }

    if (argc > 1) { // for the owner: the states of the accepted mock-ups, to set beside them
        Rig rig;
        rig.open();
        rig.page(0);
        set(rig.proc, P::kCabBMicPos, 0.7f);
        set(rig.proc, P::kCabBMicDist, 0.8f);
        rig.cab().stage.select(1);
        tick(*rig.editor);
        for (int pct : {100, 150, 200}) {
            rig.editor->setUiScale(pct);
            tick(*rig.editor);
            rig.snapshot(shots.getChildFile("pair-cab-mic-b-" + juce::String(pct) + ".png"));
        }
        rig.editor->setUiScale(100);
        const auto mine = writeIr(dir, "V30 SM57 Cap Edge.wav", 0.07f);
        rig.drop(0, mine);
        rig.page(0);
        rig.snapshot(shots.getChildFile("pair-cab-own-ir.png"));
        rig.proc.selectCabPreset(0, 2);
        rig.drop(2, mine);
        rig.drop(3, writeIr(dir, "V30 R121 Room Long Name Take 07 (Bright).wav", 0.11f));
        rig.drop(4, writeIr(dir, "G12M Fredman.wav", 0.17f));
        rig.drop(5, writeIr(dir, "Room pair.wav", 0.23f));
        set(rig.proc, P::kCabSlots[4].mute, 1.0f);
        set(rig.proc, P::kIrBallOn, 1.0f);
        set(rig.proc, P::kIrBallRotation, 22.0f);
        set(rig.proc, P::kIrBallTilt, 14.0f);
        set(rig.proc, P::kIrBallFocus, 60.0f);
        set(rig.proc, P::kCabSlots[2].phase, 1.0f);
        rig.pick(3);
        for (int pct : {100, 150, 200}) {
            rig.editor->setUiScale(pct);
            tick(*rig.editor);
            rig.snapshot(shots.getChildFile("pair-ir-six-" + juce::String(pct) + ".png"));
        }
        rig.editor->setUiScale(100);
        rig.proc.measureCabAlignment();
        tick(*rig.editor);
        rig.snapshot(shots.getChildFile("pair-ir-suggest.png"));
    }

    check(layout.isEmpty(), "G1 all states at 100, 150 and 200 %: inside the window, nothing on top of anything, texts whole", layout.joinIntoString("; "));
    std::cout << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
