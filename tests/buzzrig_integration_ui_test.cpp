// buzzrig_integration_ui_test — v3 card 16-tabs: editor tabs (16-tabs-order), status strip, typed/keyboard entry, window scale,
// MIDI Learn and user presets. Real editor + real processor, headless. Optional argv[1]: directory for PNG snapshots.
// Exit code 0 = all PASS.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/SynthSatelliteProcessor.h" // the real parameters the SYNTH card must match

#include <atomic>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::MidiLearnLayer;
using Nav = buzzrig::SignalChainNavBar;
namespace P = buzzrig::param;

// operator new probe for the audio callback
namespace {
std::atomic<long long> g_allocs{0};
thread_local bool g_armed = false;
}
void* operator new(std::size_t n) {
    if (g_armed) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
template <class T> T* firstOf(juce::Component& c) {
    for (auto* child : c.getChildren()) {
        if (auto* t = dynamic_cast<T*>(child)) return t;
        if (auto* d = firstOf<T>(*child)) return d;
    }
    return nullptr;
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* d = byId(*child, id)) return d;
    }
    return nullptr;
}
bool shownUnder(juce::Component* c, juce::Component* root) {
    for (; c != nullptr && c != root; c = c->getParentComponent())
        if (!c->isVisible()) return false;
    return true;
}
void collectControls(juce::Component& c, juce::Component& root, std::vector<juce::Component*>& out) {
    for (auto* child : c.getChildren()) {
        if (!child->isVisible()) continue;
        if (dynamic_cast<juce::Slider*>(child) || dynamic_cast<juce::Button*>(child) || dynamic_cast<juce::ComboBox*>(child))
            out.push_back(child);
        else
            collectControls(*child, root, out);
    }
}
void writePng(juce::Component& c, const juce::File& f) {
    const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}

constexpr int kBlock = 256;
void prepare(BuzzRigProcessor& p) {
    p.setRateAndBufferSizeDetails(48000.0, kBlock);
    p.prepareToPlay(48000.0, kBlock);
    // juce::dsp::Convolution installs the cabinet IR from a background thread; without a warm-up two identical
    // instances differ (same on the build before this card). Same idea as buzzrig_render --warmup-sec.
    juce::Thread::sleep(500);
    juce::AudioBuffer<float> silence(2, kBlock);
    juce::MidiBuffer none;
    for (int i = 0; i < 200; ++i) {
        silence.clear();
        p.processBlock(silence, none);
    }
}
// Deterministic decaying saw plucks; returns the processed left+right samples.
std::vector<float> render(BuzzRigProcessor& p, int blocks, const std::function<void(int, juce::MidiBuffer&)>& onBlock = {}) {
    std::vector<float> out;
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    midi.ensureSize(512);
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < kBlock; ++i) {
            const int n = b * kBlock + i;
            const float phase = static_cast<float>(n % 873) / 873.0f;
            const float s = (2.0f * phase - 1.0f) * 0.25f * std::exp(-static_cast<float>(n % 12000) / 4000.0f);
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        midi.clear();
        if (onBlock) onBlock(b, midi);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < 2; ++c)
            out.insert(out.end(), buf.getReadPointer(c), buf.getReadPointer(c) + kBlock);
    }
    return out;
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
juce::String textOf(const juce::MemoryBlock& m) { // AudioProcessor binary = 8-byte header + XML text
    return m.getSize() > 9 ? juce::String::fromUTF8(static_cast<const char*>(m.getData()) + 8, static_cast<int>(m.getSize()) - 9)
                           : juce::String();
}
juce::MidiMessage cc(int number, int value) { return juce::MidiMessage::controllerEvent(1, number, value); }
// Component IDs of everything that is on screen: a control carries the ID of its parameter.
void shownIds(juce::Component& c, juce::StringArray& out) {
    for (auto* child : c.getChildren()) {
        if (!child->isVisible()) continue;
        if (child->getComponentID().isNotEmpty()) out.addIfNotAlreadyThere(child->getComponentID());
        shownIds(*child, out);
    }
}
void tick(BuzzRigEditor& e) { ((juce::Timer*) &e)->timerCallback(); } // the 30 Hz refresh, driven by hand (private base)
void click(juce::Component& c, juce::Point<float> at, bool right = false) {
    const auto now = juce::Time::getCurrentTime();
    c.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                                 juce::ModifierKeys(right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier),
                                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, 1, false));
}
using buzzrig::EffectCard;
std::vector<float> parameterValues(BuzzRigProcessor& p) {
    std::vector<float> v;
    for (auto* prm : p.getParameters()) v.push_back(prm->getValue());
    return v;
}
juce::MouseEvent mouseAt(juce::Component& c, juce::Point<float> at, int clicks = 1) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
            0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, clicks, false};
}
// What a user can do to whatever lies under `at` (editor coordinates): click, drag, double click, wheel.
void poke(juce::Component& editor, juce::Point<int> at) {
    auto* c = editor.getComponentAt(at);
    if (c == nullptr) return;
    const auto local = c->getLocalPoint(&editor, at).toFloat();
    c->mouseDown(mouseAt(*c, local));
    c->mouseDrag(mouseAt(*c, local.translated(0.0f, -40.0f)));
    c->mouseUp(mouseAt(*c, local.translated(0.0f, -40.0f)));
    c->mouseWheelMove(mouseAt(*c, local), {0.0f, 0.5f, false, false, false});
    c->mouseDoubleClick(mouseAt(*c, local, 2));
}
const juce::KeyPress kPokeKeys[] = {juce::KeyPress(juce::KeyPress::upKey), juce::KeyPress(juce::KeyPress::downKey),
                                    juce::KeyPress(juce::KeyPress::rightKey), juce::KeyPress(juce::KeyPress::returnKey),
                                    juce::KeyPress(juce::KeyPress::spaceKey), juce::KeyPress(juce::KeyPress::pageUpKey),
                                    juce::KeyPress(juce::KeyPress::endKey)};
void collectAll(juce::Component& c, std::vector<juce::Component*>& out) {
    for (auto* child : c.getChildren()) {
        out.push_back(child);
        collectAll(*child, out);
    }
}
// Labels, knobs, buttons and combos on screen below the top bar, in editor coordinates. inked: a label as the area of its text.
void collectBoxes(juce::Component& c, juce::Component& editor, std::vector<std::pair<juce::Rectangle<int>, juce::String>>& out, bool inked) {
    for (auto* child : c.getChildren()) {
        if (!child->isVisible()) continue;
        auto* label = dynamic_cast<juce::Label*>(child);
        if (label != nullptr || dynamic_cast<juce::Slider*>(child) || dynamic_cast<juce::Button*>(child)
            || dynamic_cast<juce::ComboBox*>(child)) {
            const auto a = editor.getLocalArea(child, child->getLocalBounds());
            const auto name = label != nullptr ? label->getText() : child->getComponentID();
            auto area = a;
            if (label != nullptr && inked) { // what is printed, not the box around it
                const auto font = label->getFont();
                const int w = juce::jmin(a.getWidth(), juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, label->getText())));
                const int h = juce::jmin(a.getHeight(), juce::roundToInt(font.getHeight()));
                const auto justify = label->getJustificationType();
                area = {justify.testFlags(juce::Justification::left) ? a.getX() + 5 : a.getCentreX() - w / 2, a.getCentreY() - h / 2, w, h};
            }
            if (a.getCentreY() > 154) out.push_back({area, name});
        } else
            collectBoxes(*child, editor, out, inked);
    }
}
// Everything a user can set on a control of a card, as one number.
double valueOf(juce::Component* c) {
    if (auto* s = dynamic_cast<juce::Slider*>(c)) return s->getValue();
    if (auto* b = dynamic_cast<juce::ComboBox*>(c)) return b->getSelectedId();
    if (auto* b = dynamic_cast<juce::Button*>(c)) return b->getToggleState() ? 1.0 : 0.0;
    if (auto* w = dynamic_cast<EffectCard::Segments*>(c)) return w->getSelectedIndex();
    return 0.0;
}
// Controls, read-outs and captions: inside the card, above the plate, clear of each other, captions whole.
void layoutFaults(EffectCard& c, const juce::String& card, juce::StringArray& out) {
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> boxes;
    for (auto* child : c.getChildren()) {
        auto area = child->getBounds();
        auto name = child->getComponentID();
        if (auto* l = dynamic_cast<juce::Label*>(child)) {
            name = l->getText();
            const int w = juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(l->getFont(), l->getText())));
            if (w > l->getWidth() - 8) out.add(card + " cut caption " + name);
            area = area.withSizeKeepingCentre(w, area.getHeight());
        }
        const auto inner = c.getLocalBounds().reduced(EffectCard::kMargin);
        if (!inner.withTrimmedBottom(36).withTrimmedTop(96).contains(area)) out.add(card + " outside " + name + " " + area.toString());
        for (const auto& [other, otherName] : boxes)
            if (other.intersects(area)) out.add(card + " " + name + " on " + otherName);
        boxes.emplace_back(area, name);
    }
}
// Pixels with a hue in one control of a card, as painted on screen.
int huedPixels(juce::Component& card, juce::Component& control) {
    const auto img = card.createComponentSnapshot(control.getBounds(), true, 1.0f);
    int hued = 0;
    for (int y = 0; y < img.getHeight(); ++y)
        for (int x = 0; x < img.getWidth(); ++x) {
            const auto px = img.getPixelAt(x, y);
            const int hi = juce::jmax(px.getRed(), px.getGreen(), px.getBlue()), lo = juce::jmin(px.getRed(), px.getGreen(), px.getBlue());
            hued += hi - lo > 60 ? 1 : 0;
        }
    return hued;
}
// Mouse, wheel and keys on a control and everything inside it.
void operate(juce::Component& editor, juce::Component& c) {
    poke(editor, editor.getLocalArea(&c, c.getLocalBounds()).getCentre());
    std::vector<juce::Component*> all {&c};
    collectAll(c, all);
    for (auto* child : all) {
        poke(editor, editor.getLocalArea(child, child->getLocalBounds()).getCentre());
        for (const auto& key : kPokeKeys) child->keyPressed(key);
        child->keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
        if (dynamic_cast<juce::Slider*>(child) != nullptr || dynamic_cast<juce::ComboBox*>(child) != nullptr)
            child->mouseWheelMove(mouseAt(*child, child->getLocalBounds().getCentre().toFloat()), {0.0f, -0.5f, false, false, false});
    }
}
// The shown tab at 100, 150 and 200 %: printed texts and controls that lie on each other. Leaves 100 %.
juce::StringArray scaleFaults(BuzzRigEditor& editor, const juce::File& shots, const juce::String& shot) {
    juce::StringArray faults;
    for (int pct : {100, 150, 200}) {
        editor.setUiScale(pct);
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> boxes;
        collectBoxes(editor, editor, boxes, true);
        for (size_t i = 0; i < boxes.size(); ++i)
            for (size_t j = i + 1; j < boxes.size(); ++j) {
                const auto x = boxes[i].first.getIntersection(boxes[j].first);
                if (x.getWidth() > 3 && x.getHeight() > 0 && !(boxes[i].second.isEmpty() && boxes[j].second.isEmpty()))
                    faults.add(juce::String(pct) + " " + boxes[i].second + " / " + boxes[j].second);
            }
        if (shots != juce::File()) writePng(editor, shots.getChildFile(shot + juce::String(pct) + ".png"));
    }
    editor.setUiScale(100);
    return faults;
}
struct Gestures : juce::AudioProcessorParameter::Listener {
    int begun = 0, ended = 0;
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int, bool starting) override { starting ? ++begun : ++ended; }
};
// 16-ui-tract: the working controls of one page: tree order with bounds and whether the pointer reaches them, the
// keyboard focus order and the MIDI Learn targets. What 16-ui-tract added (cards, the EQ position stub, page buttons) is
// left out, so the text compares with the build before it.
bool addedByTract(const juce::Component& c) {
    const auto id = c.getComponentID();
    return id.startsWith("card.") || id.startsWith("eqPosition") || id.contains("Page")
        || (id.startsWith("cab") && (id.endsWith("Mute") || id.endsWith("Solo") || id.endsWith("LoadIr"))); // 11-mir-ui: new in the racks of A and B
}
juce::String describe(juce::Component& editor, juce::Component& c) {
    const auto a = editor.getLocalArea(&c, c.getLocalBounds());
    auto* label = dynamic_cast<juce::Label*>(&c);
    return (label != nullptr && c.getComponentID().isEmpty() ? label->getText() : c.getComponentID()) + " " + a.toString();
}
void workingControls(juce::Component& editor, juce::Component& c, juce::StringArray& out) {
    for (auto* child : c.getChildren()) {
        if (!child->isVisible() || addedByTract(*child)) continue;
        if (dynamic_cast<juce::Label*>(child) || dynamic_cast<juce::Slider*>(child) || dynamic_cast<juce::Button*>(child)
            || dynamic_cast<juce::ComboBox*>(child)) {
            const auto a = editor.getLocalArea(child, child->getLocalBounds());
            if (a.getCentreY() <= 154 || a.getCentreY() >= 678) continue; // the stage only
            auto* top = editor.getComponentAt(a.getCentre());
            const bool hit = top != nullptr && (top == child || child->isParentOf(top));
            out.add(describe(editor, *child) + (hit ? " hit" : " -") + (child->isEnabled() ? "" : " disabled"));
        } else
            workingControls(editor, *child, out);
    }
}
juce::String pageLayout(BuzzRigEditor& editor) {
    juce::StringArray out;
    workingControls(editor, editor, out);
    auto& canvas = *editor.getChildComponent(0);
    for (auto* c : juce::KeyboardFocusTraverser().getAllComponents(&canvas)) {
        bool added = false;
        for (auto* p = c; p != nullptr && p != &canvas; p = p->getParentComponent()) added = added || addedByTract(*p);
        const auto a = editor.getLocalArea(c, c->getLocalBounds());
        if (!added && a.getCentreY() > 154 && a.getCentreY() < 678) out.add("focus " + describe(editor, *c));
    }
    if (auto* learn = dynamic_cast<juce::Button*>(byId(editor, "midiLearn"))) {
        auto* layer = firstOf<MidiLearnLayer>(editor);
        learn->setToggleState(true, juce::sendNotificationSync);
        for (const auto& t : layer->targets()) {
            const auto a = editor.getLocalArea(layer, t.area);
            if (t.paramId.startsWith("preEq") || t.paramId.startsWith("flanger_") || t.paramId.startsWith("hm2") || t.paramId == "subLevel" || t.paramId == "airMix" || t.paramId == "eqPosition"
                || (t.paramId.startsWith("cab") && (t.paramId.endsWith("Mute") || t.paramId.endsWith("Solo")))) continue; // on cards added by 16-ui-tract, connected later
            if (a.getCentreY() > 154 && a.getCentreY() < 678) out.add("learn " + t.paramId + " " + a.toString());
        }
        learn->setToggleState(false, juce::sendNotificationSync);
    }
    return out.joinIntoString("\n");
}
// 16-ui-tract: the second pages beside the one of POST-FX (16-ui-shell).
struct MorePages { int tab; const char* first; const char* second; };
const MorePages kMorePages[] = {{Nav::Drive, "drivePageMain", "drivePageMore"}, {Nav::Amp, "ampPageMain", "ampPageMore"},
                                {Nav::Ir, "cabPageMore", "cabPageBall"}, {Nav::Eq, "eqPageMain", "eqPageMore"},
                                {Nav::Creative, "creativePageMain", "creativePageMore"}}; // 25-cloud
// What a control of a card is and what it shows before anything is connected.
juce::String signature(juce::Component* c) {
    if (auto* s = dynamic_cast<juce::Slider*>(c)) {
        if (s->getTextBoxPosition() == juce::Slider::NoTextBox) return "knob";
        auto n = [](double v) { return juce::String(std::round(v * 1000.0) / 1000.0 + 0.0); };
        return "knob " + n(s->getMinimum()) + ".." + n(s->getMaximum()) + " " + n(s->getValue()) + s->getTextValueSuffix();
    }
    if (auto* w = dynamic_cast<EffectCard::Segments*>(c)) return "switch " + w->items().joinIntoString("|") + " " + juce::String(w->getSelectedIndex());
    if (auto* b = dynamic_cast<juce::Button*>(c)) {
        const bool foot = b->getProperties()["btnStyle"].toString() == "footswitch";
        return (foot ? juce::String("foot") : "button " + b->getButtonText()) + (b->getToggleState() ? " on" : "");
    }
    if (auto* l = dynamic_cast<juce::Label*>(c)) return "caption " + l->getText();
    if (dynamic_cast<buzzrig::TextReadout*>(c) != nullptr) return "readout";
    if (dynamic_cast<buzzrig::IrSlotDisplay*>(c) != nullptr) return "slot display";
    if (dynamic_cast<buzzrig::IrSphereView*>(c) != nullptr) return "ball";
    if (auto* h = dynamic_cast<buzzrig::HoldStatus*>(c)) return "hold " + h->text();
    if (dynamic_cast<buzzrig::GrainCloudView*>(c) != nullptr) return "cloud";
    if (dynamic_cast<buzzrig::CrushCurve*>(c) != nullptr) return "steps";
    return "?";
}
struct TractCard {
    int tab;
    const char* page;    // button of its page; nullptr: the tab has one page
    juce::String id;
    juce::Rectangle<int> box; // in the tab
    std::vector<std::pair<juce::String, juce::String>> controls; // id -> signature
    bool connected = false;
};
// The map of 16-ui-shell, written out from the task cards and the DSP headers (not from ui/TractCards.h).
std::vector<TractCard> tractCards() {
    std::vector<TractCard> cards;
    cards.push_back({Nav::Pitch, nullptr, "card.sub", {928, 78, 188, 368}, {{"sub", "knob 0..100 0 %"}}, true}); // 21-sub-block, R17
    cards.push_back({Nav::Pitch, nullptr, "card.air", {24, 78, 188, 368}, {{"airMix", "knob 0..100 0 %"}}, true}); // 25-air
    TractCard pre{Nav::Mod, nullptr, "card.preEq", {797, 52, 319, 396}, {{"preEqOn", "button PRE-EQ ON"}}}; // 10-eq-connect
    cards.push_back({Nav::Mod, nullptr, "card.flanger", {24, 52, 319, 396}, // 25-flanger
                     {{"on", "button FLANGER ON"}, {"rate", "knob 0.05..5 0.3 Hz"}, {"depth", "knob 0..100 60 %"},
                      {"feedback", "knob 0..100 40 %"}, {"mix", "knob 0..100 70 %"}}, true});
    const char* centre[] = {"200", "1500", "4500"};
    for (int i = 0; i < 3; ++i) {
        const juce::String n(i + 1);
        pre.controls.push_back({"band" + n, "caption BAND " + n});
        pre.controls.push_back({"preEq" + n + "Freq", juce::String("knob 40..16000 ") + centre[i] + " Hz"});
        pre.controls.push_back({"preEq" + n + "Q", "knob 0.3..8 1"});
        pre.controls.push_back({"preEq" + n + "Gain", "knob -12..12 0 dB"});
    }
    pre.connected = true;
    cards.push_back(pre);
    cards.push_back({Nav::Drive, "drivePageMore", "card.hm2", {24, 24, 300, 480}, // 21-hm2
                     {{"status", "readout"}, {"hm2On", "foot"}, {"drive", "knob 0..100 50 %"}, {"level", "knob 0..100 50 %"},
                      {"bass", "knob 0..100 50 %"}, {"treble", "knob 0..100 50 %"}}, true});
    TractCard capture{Nav::Drive, "drivePageMore", "card.namCapture", {340, 24, 368, 480}, {}}; // 07-nam-capture
    for (const auto& [pedal, caption] : {std::pair{"od", "OD"}, {"drt", "DIRT"}, {"grind", "GRIT"}, {"fuzz", "FUZZ"}}) {
        const juce::String id(pedal);
        capture.controls.insert(capture.controls.end(),
            {{id + "Name", juce::String("caption ") + caption}, {id + "Mode", "switch DSP|NAM 0"}, {id + "Model", "readout"},
             {id + "Load", "button LOAD"}, {id + "Clear", "button CLEAR"}, {id + "In", "knob"}, {id + "Out", "knob"}});
    }
    cards.push_back(capture);
    TractCard chain{Nav::Drive, "drivePageMore", "card.pedalChain", {724, 24, 392, 480}, // 05-nam-pedal-chain
                    {{"slotOne", "caption SLOT 1: PEDAL NAM ON PAGE 1"}}};
    for (int i = 2; i <= 4; ++i) {
        const juce::String id = "slot" + juce::String(i);
        chain.controls.insert(chain.controls.end(),
            {{id + "Name", "caption SLOT " + juce::String(i)}, {id + "On", "button ON"}, {id + "Model", "readout"},
             {id + "Select", "button SELECT"}, {id + "Clear", "button CLEAR"}, {id + "In", "knob"}, {id + "Out", "knob"},
             {id + "Left", "button <"}, {id + "Right", "button >"}});
    }
    cards.push_back(chain);
    cards.push_back({Nav::Amp, "ampPageMore", "card.namAmp", {24, 24, 420, 480}, // 11-nam-amp
                     {{"model", "readout"}, {"select", "button SELECT MODEL"}, {"slot", "switch A|B 0"},
                      {"shared", "caption GAIN, TONE, OUTPUT, NORM: AMP CONTROLS"}, {"namAmpOn", "foot"}}});
    cards.push_back({Nav::Amp, "ampPageMore", "card.piezo", {460, 24, 300, 480}, // 11-piezo
                     {{"path", "caption A PATH OF ITS OWN"}, {"open", "caption TONE CONTROLS: NOT DECIDED"}, {"on", "foot"}}});
    cards.push_back({Nav::Amp, "ampPageMore", "card.secondAmp", {776, 24, 340, 480}, // 21-dual-chain
                     {{"open", "caption CHANNEL SOURCE: NOT DECIDED"}, {"level", "knob"}, {"pan", "knob"},
                      {"mute", "button MUTE"}, {"solo", "button SOLO"}}});
    cards.push_back({Nav::Eq, "eqPageMore", "card.palmEq", {310, 24, 520, 480}, // 12-palm-eq, dsp/PalmEq.h
                     {{"freq", "knob 80..250 145 Hz"}, {"q", "knob 0.5..4 1"}, {"maxGr", "knob 0..12 3 dB"},
                      {"attack", "knob 1..50 5 ms"}, {"release", "knob 20..1000 100 ms"}, {"on", "foot"}}});
    TractCard slots{Nav::Ir, "cabPageMore", "card.irSlots", {24, 24, 740, 480}, {}, true}; // 11-mir-ui: ranges of the parameters of 11-mir-dsp
    for (auto* slot : {"c", "d", "e", "f"}) {
        const juce::String id(slot);
        slots.controls.insert(slots.controls.end(),
            {{id + "File", "slot display"}, {id + "Load", "button LOAD IR"}, {id + "Clear", "button CLEAR"},
             {id + "On", "button ON"}, {id + "Phase", "button PHASE"}, {id + "Mute", "button MUTE"}, {id + "Solo", "button SOLO"},
             {id + "Level", "knob -24..6 0 dB"}, {id + "Pan", "knob -1..1 0"}, {id + "Delay", "knob 0..10 0 ms"},
             {id + "Hpf", "knob 20..500 20 Hz"}, {id + "Lpf", "knob 2000..20000 20000 Hz"}});
    }
    cards.push_back(slots);
    cards.push_back({Nav::Ir, "cabPageMore", "card.align", {780, 24, 336, 314}, // 11-cab-align, 11-mir-align6
                     {{"align", "button ALIGN"}, {"apply", "button APPLY"}, {"levels", "button MATCH LEVELS"}, {"undo", "button UNDO"}, {"reference", "switch AUTO|A|B|C|D|E|F 0"}, {"result", "readout"}}, true});
    cards.push_back({Nav::Ir, "cabPageMore", "card.secondCab", {780, 346, 336, 158}, // 21-dual-chain
                     {{"open", "caption IR SOURCE: NOT DECIDED"}}});
    cards.push_back({Nav::Ir, "cabPageBall", "card.irBall", {24, 24, 1092, 480}, // 11-ir-sphere
                     {{"ball", "ball"}, {"on", "button BALL ON"}, {"rotation", "knob -180..180 0 deg"}, {"tilt", "knob -180..180 0 deg"},
                      {"focus", "knob 0..100 50 %"}, {"hint", "readout"}, {"toAlign", "button GO TO ALIGN"}}, true});
    cards.push_back({Nav::PostFx, "postFxPageHold", "card.spectral_freeze", {394, 24, 352, 480}, // 25-freeze
                     {{"status", "hold OFF"}, {"level", "knob 0..100 50 %"}, {"attack", "knob 5..2000 50 ms"}, {"release", "knob 20..5000 500 ms"},
                      {"hold_title", "caption HOLD"}, {"hold", "foot"}, {"on", "button ON"}}, true});
    cards.push_back({Nav::Creative, "creativePageMore", "card.cloud", {394, 24, 352, 480}, // 25-cloud
                     {{"density", "knob 1..80 20 /s"}, {"size", "knob 20..300 120 ms"}, {"spread", "knob 0..100 50 %"}, {"mix", "knob 0..100 35 %"},
                      {"view", "cloud"}, {"on", "button CLOUD ON"}}, true});
    cards.push_back({Nav::Creative, "creativePageMore", "card.bitcrusher", {24, 24, 352, 480}, // 26-crush
                     {{"steps", "steps"}, {"bits", "knob 4..16 8"}, {"rate", "knob 500..48000 12000 Hz"}, {"mix", "knob 0..100 100 %"}, {"on", "button ON"}}, true});
    return cards;
}
// 16-tooltips: everything on screen that shows a tip and that the pointer reaches at its centre.
std::vector<juce::Component*> tipOwners(juce::Component& editor) {
    std::vector<juce::Component*> all, out;
    collectAll(editor, all);
    for (auto* c : all) {
        if (!shownUnder(c, &editor) || buzzrig::TipWindow::ownerOf(c, &editor) != c) continue;
        auto* top = editor.getComponentAt(editor.getLocalArea(c, c->getLocalBounds()).getCentre());
        if (top != nullptr && (top == c || c->isParentOf(top))) out.push_back(c);
    }
    return out;
}
// 16-tooltips-fill: a control painted as one component can have places without a text of their own (the gaps between tabs):
// the pointer goes over it in steps until a tip comes. `area` in canvas coordinates.
bool hasTipIn(juce::Component& canvas, juce::Rectangle<int> area) {
    std::vector<juce::Point<int>> at{area.getCentre()};
    for (int y = 1; y < 8; ++y)
        for (int x = 1; x < 16; ++x) at.push_back({area.getX() + area.getWidth() * x / 16, area.getY() + area.getHeight() * y / 8});
    for (auto p : at) {
        auto* c = canvas.getComponentAt(p);
        if (c == nullptr || c == &canvas) continue;
        c->mouseMove(mouseAt(*c, c->getLocalPoint(&canvas, p).toFloat()));
        const bool found = buzzrig::TipWindow::ownerOf(c, &canvas) != nullptr;
        c->mouseExit(mouseAt(*c, {}));
        if (found) return true;
    }
    return false;
}
// Places of a planned card need no tip.
bool needsNoTip(juce::Component* c) {
    for (; c != nullptr; c = c->getParentComponent()) {
        if (auto* card = dynamic_cast<EffectCard*>(c); card != nullptr && card->getState() == EffectCard::State::NotConnected) return true;
    }
    return false;
}
int printedGlyphs(const juce::TextLayout& layout) { // spaces may count too
    int n = 0;
    for (const auto& line : layout)
        for (const auto* run : line.runs)
            for (const auto& glyph : run->glyphs) n += glyph.width > 0.0f ? 1 : 0;
    return n;
}
juce::String tipOf(juce::Component& c) { return dynamic_cast<juce::TooltipClient&>(c).getTooltip(); }

// Stage pixels of the window, and where the components of the shown page's cards are.
juce::RectangleList<int> cardAreas(juce::Component& editor, const std::vector<TractCard>& cards) {
    juce::RectangleList<int> areas;
    for (const auto& c : cards)
        if (auto* card = byId(editor, c.id))
            if (shownUnder(card, &editor)) areas.add(editor.getLocalArea(card, card->getLocalBounds()));
    for (auto* id : {"card.synth", "card.bitcrusher"})
        if (auto* card = byId(editor, id))
            if (shownUnder(card, &editor)) areas.add(editor.getLocalArea(card, card->getLocalBounds()));
    return areas;
}
// ---------------- 16-panel-fixes ----------------
// A key press as the window delivers it: to the component with the focus, then to its parents.
bool pressKey(juce::Component& focused, const juce::KeyPress& key) {
    for (auto* c = &focused; c != nullptr; c = c->getParentComponent())
        if (c->keyPressed(key)) return true;
    return false;
}
// The panels that lie over the window, with the button that opens each one and the one that closes it.
void overlayPanels(const juce::File& shots) {
    BuzzRigProcessor proc;
    prepare(proc);
    const auto before = stateOf(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    auto* nav = firstOf<Nav>(*editor);
    const auto button = [&editor](const std::function<bool(juce::Button&)>& is) {
        std::vector<juce::Component*> all;
        collectAll(*editor, all);
        for (auto* c : all)
            if (auto* b = dynamic_cast<juce::Button*>(c); b != nullptr && is(*b)) return b;
        return static_cast<juce::Button*>(nullptr);
    };
    struct Panel {
        juce::String name;
        juce::Button* open;
        std::function<juce::Component*()> panel; // LICENSES is made when it is opened first
        bool keyShows;                           // the button stays lit while the panel is open
    };
    const auto idIs = [](const char* id) { return [id](juce::Button& b) { return b.getComponentID() == id; }; };
    auto& e = *editor;
    const std::vector<Panel> panels = {
        {"CHUG ADV", button(idIs("chugAdv")), [&e] { return firstOf<buzzrig::ChugAdvPanel>(e); }, true},
        {"STUDIO GATE", button(idIs("gateAdv")), [&e] { return firstOf<buzzrig::StudioGatePanel>(e); }, true},
        {"BOOST", button(idIs("boostSet")), [&e] { return firstOf<buzzrig::BoostPanel>(e); }, true},
        {"TUNER", button([](juce::Button& b) { return b.getButtonText().startsWith("TUNER"); }), [&e] { return firstOf<buzzrig::TunerOverlay>(e); }, true},
        {"MISSING FILES", button(idIs("missingOpen")), [&e] { return byId(e, "missingPanel"); }, false},
        {"LICENSES", button(idIs("noticesOpen")), [&e] { return byId(e, "noticesPanel"); }, false}};
    for (const auto& p : panels)
        if (p.open == nullptr) { check(false, "PF0 the button of " + p.name); return; }

    const auto press = [](const Panel& p) { // a click: a switch turns over, the others only report it
        p.keyShows ? p.open->setToggleState(!p.open->getToggleState(), juce::sendNotificationSync) : p.open->onClick();
    };
    const auto isOpen = [](const Panel& p) { auto* c = p.panel(); return c != nullptr && c->isVisible(); };
    const auto shown = [&] { // open panels; "!" = its button says something else
        juce::StringArray s;
        for (const auto& p : panels) {
            const bool wrongKey = p.keyShows && p.open->getToggleState() != isOpen(p);
            if (isOpen(p) || wrongKey) s.add(p.name + (wrongKey ? "!" : ""));
        }
        return s.joinIntoString(" + ");
    };
    const auto closeButton = [](const Panel& p) {
        std::vector<juce::Component*> all;
        collectAll(*p.panel(), all);
        for (auto* c : all)
            if (auto* b = dynamic_cast<juce::Button*>(c); b != nullptr && (b->getButtonText() == "X" || b->getButtonText() == "CLOSE")) return b;
        return static_cast<juce::Button*>(nullptr);
    };
    const auto closeAll = [&] { for (const auto& p : panels) if (isOpen(p)) closeButton(p)->onClick(); };

    juce::StringArray wrong;
    for (const auto& a : panels)
        for (const auto& b : panels) {
            if (&a == &b) continue;
            press(a);
            if (shown() != a.name) wrong.add(a.name + " alone: " + shown());
            press(b);
            if (shown() != b.name) wrong.add(a.name + " then " + b.name + ": " + shown());
            if (shots != juce::File() && a.name == "STUDIO GATE" && b.name == "CHUG ADV") writePng(*editor, shots.getChildFile("panels-gate-then-chug.png"));
            tick(*editor);
            if (shown() != b.name) wrong.add(b.name + " after a refresh: " + shown());
            closeAll();
            if (shown().isNotEmpty()) wrong.add(b.name + " closed: " + shown());
        }
    check(wrong.isEmpty(), "PF1 opening a panel closes the one before it, in every order, and the buttons say so", wrong.joinIntoString("; "));

    wrong.clear();
    for (const auto& p : panels) {
        if (!p.keyShows) continue;
        press(p);
        press(p);
        if (shown().isNotEmpty()) wrong.add(p.name + ": " + shown());
        closeAll();
    }
    check(wrong.isEmpty(), "PF2 a second click on the button closes its panel", wrong.joinIntoString("; "));

    wrong.clear();
    const juce::KeyPress escape(juce::KeyPress::escapeKey);
    for (const auto& p : panels) {
        for (const bool inside : {false, true}) { // the focus is on the button just clicked, or inside the panel
            press(p);
            const bool taken = pressKey(inside ? *closeButton(p) : static_cast<juce::Component&>(p.panel()->getComponentID() == "noticesPanel" ? *p.panel() : *p.open), escape);
            if (!taken || shown().isNotEmpty()) wrong.add(p.name + (inside ? " inside" : " button") + (taken ? "" : " not taken") + ": " + shown());
            closeAll();
        }
        if (pressKey(*p.open, escape)) wrong.add(p.name + ": Escape kept from the host with no panel open");
    }
    check(wrong.isEmpty(), "PF3 Escape closes every panel the same way and goes to the host when none is open", wrong.joinIntoString("; "));

    wrong.clear();
    for (const auto& p : panels) {
        press(p);
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            nav->onSelectTab(tab);
            tick(*editor);
            auto* c = p.panel();
            auto* top = editor->getComponentAt(editor->getLocalPoint(c, juce::Point<int>(c->getWidth() / 2, 6)));
            if (shown() != p.name || top == nullptr || (top != c && !c->isParentOf(top))) wrong.add(p.name + " on " + Nav::tabLabel(tab) + ": " + shown());
        }
        closeAll();
    }
    nav->onSelectTab(Nav::Amp);
    check(wrong.isEmpty(), "PF4 another tab leaves every panel open and on top", wrong.joinIntoString("; "));
    editor.reset();
    proc.performHousekeeping();
    check(stateOf(proc) == before, "PF5 the panels change nothing in the project");
}
// DOUBLER can be used exactly where it is heard: measured, for every channel layout and both input modes, with the window open.
void doublerAccess() {
    using Set = juce::AudioChannelSet;
    BuzzRigProcessor proc;
    for (auto* id : {P::kPitchSecOn, P::kPreFxSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn}) set(proc, id, 0.0f);
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    juce::Component *button = byId(*editor, P::kDoublerOn), *knob = byId(*editor, P::kDoublerSprd);
    check(button != nullptr && knob != nullptr, "DB0 DOUBLER button and knob");
    if (button == nullptr || knob == nullptr) return;
    const auto play = [&](int in, int out, bool on) { // L and R differ: a stereo input is not a mono one
        set(proc, P::kDoublerOn, on ? 1.0f : 0.0f);
        proc.prepareToPlay(48000.0, kBlock);
        std::vector<float> got;
        juce::AudioBuffer<float> buf(juce::jmax(proc.getTotalNumInputChannels(), out), kBlock);
        juce::MidiBuffer none;
        for (int b = 0; b < 12; ++b) {
            buf.clear();
            for (int c = 0; c < in; ++c)
                for (int i = 0; i < kBlock; ++i) buf.setSample(c, i, 0.1f * std::sin(0.03f * static_cast<float>((c + 1) * (b * kBlock + i))));
            proc.processBlock(buf, none);
            for (int c = 0; c < out; ++c) got.insert(got.end(), buf.getReadPointer(c), buf.getReadPointer(c) + kBlock);
        }
        return got;
    };
    juce::StringArray wrong, seen;
    for (const auto& [in, out, key] : {std::tuple{2, 2, false}, {1, 2, false}, {1, 1, false}, {1, 2, true}, {2, 2, true}, {1, 2, false}, {2, 2, false}}) {
        proc.releaseResources();
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add(in == 2 ? Set::stereo() : Set::mono());
        layout.inputBuses.add(key ? Set::stereo() : Set::disabled());
        layout.outputBuses.add(out == 2 ? Set::stereo() : Set::mono());
        if (!proc.setBusesLayout(layout)) { wrong.add("layout refused"); continue; }
        for (const float stereoIn : {1.0f, 0.0f, 1.0f}) {
            set(proc, P::kStereoIn, stereoIn);
            const auto off = play(in, out, false), on = play(in, out, true);
            float far = 0.0f;
            for (size_t i = 0; i < off.size(); ++i) far = juce::jmax(far, std::abs(on[i] - off[i]));
            const bool heard = far > 1.0e-3f;
            tick(*editor);
            const auto name = juce::String(in) + ">" + juce::String(out) + (key ? "+key " : " ") + (stereoIn > 0.5f ? "Stereo" : "Mono");
            seen.addIfNotAlreadyThere(name + (heard ? " heard" : " silent"));
            if (button->isEnabled() != heard || knob->isEnabled() != heard || (button->getAlpha() > 0.9f) != heard
                || static_cast<bool>(knob->getProperties()["dimmed"]) == heard)
                wrong.add(name + (heard ? " heard but locked" : " silent but free"));
        }
    }
    check(seen.size() == 10 && seen.contains("1>2 Stereo heard") && seen.contains("2>2 Stereo silent") && seen.contains("2>2 Mono heard"),
          "DB1 the measurement hears DOUBLER where it should", seen.joinIntoString(", "));
    check(wrong.isEmpty(), "DB2 DOUBLER is free exactly where it is heard, also after the channel layout changes", wrong.joinIntoString("; "));

    editor.reset(); // a window opened on a mono track is right from its first frame
    proc.releaseResources();
    juce::AudioProcessor::BusesLayout mono;
    mono.inputBuses.add(Set::mono());
    mono.inputBuses.add(Set::disabled());
    mono.outputBuses.add(Set::stereo());
    proc.setBusesLayout(mono);
    proc.prepareToPlay(48000.0, kBlock);
    set(proc, P::kDoublerOn, 1.0f);
    editor = std::make_unique<BuzzRigEditor>(proc);
    tick(*editor);
    auto* b = dynamic_cast<juce::Button*>(byId(*editor, P::kDoublerOn));
    const bool free = b->isEnabled();
    if (free) b->setToggleState(false, juce::sendNotificationSync);
    check(free && get(proc, P::kDoublerOn) < 0.5f, "DB3 mono track with INPUT MODE Stereo: the running DOUBLER can be switched off");
}
// ---------------- 16-gestures ----------------
// Hears every parameter like a host that records automation: a value may only come between the start and the end of a gesture.
struct GestureLog : juce::AudioProcessorParameter::Listener {
    struct Param { juce::String id; int open = 0, inside = 0, whole = 0, begun = 0; };
    BuzzRigProcessor& proc;
    std::vector<Param> params;
    juce::StringArray faults;
    bool paused = false; // the test itself is the host

    explicit GestureLog(BuzzRigProcessor& p) : proc(p) {
        for (auto* prm : p.getParameters()) {
            auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(prm);
            params.push_back({withId != nullptr ? withId->paramID : juce::String("?")});
            prm->addListener(this);
        }
    }
    ~GestureLog() override { for (auto* prm : proc.getParameters()) prm->removeListener(this); }
    void parameterValueChanged(int i, float) override {
        auto& p = params[static_cast<size_t>(i)];
        if (paused) return;
        if (p.open == 0) faults.addIfNotAlreadyThere(p.id + " written without a gesture");
        else ++p.inside;
    }
    void parameterGestureChanged(int i, bool starting) override {
        auto& p = params[static_cast<size_t>(i)];
        if (starting) {
            if (p.open++ != 0) faults.addIfNotAlreadyThere(p.id + " gesture inside a gesture");
            p.inside = 0;
            ++p.begun;
        } else {
            if (--p.open < 0) { faults.addIfNotAlreadyThere(p.id + " ends a gesture that never began"); p.open = 0; }
            if (p.inside > 0) ++p.whole;
        }
    }
    void host(const char* id, float v) { const juce::ScopedValueSetter<bool> quiet(paused, true); set(proc, id, v); }
    const Param& of(const char* id) const { return *std::find_if(params.begin(), params.end(), [id](const Param& p) { return p.id == id; }); }
    int whole(const char* id) const { return of(id).whole; }
    int begun() const { int n = 0; for (const auto& p : params) n += p.begun; return n; }
    juce::StringArray stillOpen() const {
        juce::StringArray s;
        for (const auto& p : params) if (p.open != 0) s.add(p.id);
        return s;
    }
    // After one action of the user: everything closed. Returns what was wrong and forgets it.
    juce::String take() {
        for (const auto& id : stillOpen()) faults.add(id + " left open");
        for (auto& p : params) p.open = 0;
        const auto text = faults.joinIntoString(", ");
        faults.clear();
        return text;
    }
};
// ---------------- 24-lead ----------------
// BOOST in the window: on every tab, its panel, what the panel says at the ends of the ranges, MIDI Learn above the stage.
void boostWindow(const juce::File& shots) {
    BuzzRigProcessor proc;
    prepare(proc);
    const auto untouched = stateOf(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    auto* nav = firstOf<Nav>(*editor);
    auto* key = dynamic_cast<juce::Button*>(byId(*editor, P::kBoostOn));
    auto* open = dynamic_cast<juce::Button*>(byId(*editor, "boostSet"));
    auto* panel = firstOf<buzzrig::BoostPanel>(*editor);
    check(key != nullptr && open != nullptr && panel != nullptr && !panel->isVisible() && !key->getToggleState() && key->getButtonText() == "BOOST", "BO1 the key is there, off, the panel closed");
    if (key == nullptr || open == nullptr || panel == nullptr) return;

    // the pointer reaches both keys on every tab and in every size, and nothing lies on them
    juce::StringArray wrong;
    juce::StringArray seen;
    const auto orange = [&] { // mean of red minus blue over the key, 0..255: the grey one is near 0, the lit one far from it
        const auto area = editor->getLocalArea(key, key->getLocalBounds());
        const auto img = editor->createComponentSnapshot(area, true, 1.0f);
        double sum = 0.0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x) sum += img.getPixelAt(x, y).getRed() - img.getPixelAt(x, y).getBlue();
        return sum / (img.getWidth() * img.getHeight());
    };
    for (const int pct : {100, 150, 200}) {
        editor->setUiScale(pct);
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            nav->onSelectTab(tab);
            for (const bool on : {false, true}) {
                set(proc, P::kBoostOn, on ? 1.0f : 0.0f); // as automation or a pedal
                tick(*editor);
                const auto where = juce::String(Nav::tabLabel(tab)) + " " + juce::String(pct) + (on ? " on" : " off");
                if (key->getToggleState() != on || (on ? orange() < 60.0 : orange() > 20.0)) wrong.add("not to be seen: " + where);
                if (tab == Nav::Amp) seen.add(juce::String(orange(), 0));
                for (auto* b : {key, open}) {
                    const auto a = editor->getLocalArea(b, b->getLocalBounds());
                    if (editor->getComponentAt(a.getCentre()) != b || !editor->getLocalBounds().contains(a)) wrong.add(b->getButtonText() + " not hit: " + where);
                    for (auto* other : b->getParentComponent()->getChildren())
                        if (other != b && other->isVisible() && other != nav && other->getBounds().intersects(b->getBounds())) wrong.add(b->getButtonText() + " over " + other->getComponentID() + ": " + where);
                }
            }
        }
    }
    check(wrong.isEmpty(), "BO2 on every tab at 100, 150 and 200 %: free, hit, and lit while it is on", wrong.joinIntoString("; ") + "orange " + seen.joinIntoString(" "));
    nav->onSelectTab(Nav::Amp);
    editor->setUiScale(100);

    { // one press, one gesture; it moves nothing else
        set(proc, P::kBoostOn, 0.0f);
        GestureLog log(proc);
        key->setToggleState(true, juce::sendNotificationSync);
        const auto faults = log.take();
        const bool alone = log.whole(P::kBoostOn) == 1 && log.begun() == 1;
        key->setToggleState(false, juce::sendNotificationSync);
        check(faults.isEmpty() && alone && log.begun() == 2 && stateOf(proc) == untouched, "BO3 a press is one gesture of boostOn alone, a second press leaves the project as it was", faults);
    }

    // the panel: whole words, inside, nothing overlaps, the sums as the sound makes them
    juce::StringArray cut, sums;
    const auto look = [&](const char* shot) {
        tick(*editor);
        sums.add(panel->sum(1) + " | " + panel->sum(2));
        for (int i = 0; i < 3; ++i)
            if (juce::GlyphArrangement::getStringWidth(buzzrig::tokens::typography::monoFont(10.0f, false), panel->sum(i)) > static_cast<float>(buzzrig::BoostPanel::kColumn - 4)) cut.add(panel->sum(i));
        for (auto* a : panel->getChildren())
            for (auto* b : panel->getChildren())
                if (a != b && a->isVisible() && b->isVisible() && a->getBounds().intersects(b->getBounds())) cut.add("overlap in the panel " + a->getBounds().toString() + " / " + b->getBounds().toString());
        if (!panel->getParentComponent()->getLocalBounds().contains(panel->getBounds())) cut.add("panel outside");
        if (shots != juce::File())
            for (const int pct : {100, 150, 200}) {
                editor->setUiScale(pct);
                tick(*editor);
                writePng(*editor, shots.getChildFile(juce::String("boost-") + shot + "-" + juce::String(pct) + ".png"));
            }
        editor->setUiScale(100);
    };
    set(proc, P::kAmpGain, 5.0f);
    look("closed-off");
    set(proc, P::kBoostOn, 1.0f);
    look("closed-on");
    open->setToggleState(true, juce::sendNotificationSync);
    check(panel->isVisible(), "BO4 SET opens the panel");
    look("panel-on");
    set(proc, P::kDlyOn, 1.0f);
    look("panel-delay");
    set(proc, P::kAmpGain, 9.0f);
    set(proc, P::kDlyMix, 60.0f);
    set(proc, P::kBoostDelay, 80.0f);
    look("panel-near-the-end");
    set(proc, P::kAmpGain, 10.0f);
    set(proc, P::kDlyMix, 100.0f);
    look("panel-full");
    set(proc, P::kPostFxSecOn, 0.0f);
    set(proc, P::kAmpSecOn, 0.0f);
    look("panel-sections-off");
    set(proc, P::kPostFxSecOn, 1.0f);
    set(proc, P::kAmpSecOn, 1.0f);
    set(proc, P::kBoostOn, 0.0f);
    look("panel-off");
    const juce::StringArray expected{"5.0 > 6.5 | own echoes, DLY off", "5.0 > 6.5 | own echoes, DLY off", "5.0 > 6.5 | own echoes, DLY off", "5.0 > 6.5 | MIX 25 > 45 %",
                                     "9.0 > 10.0 | MIX 60 > 100 %", "already at 10 | DLY MIX is full", "AMP is off | own echoes, DLY off", "already at 10 | DLY MIX is full"};
    check(sums == expected, "BO5 what each amount comes to, also at the ends", sums.joinIntoString("; "));
    check(cut.isEmpty(), "BO6 the panel: every word whole, nothing overlaps", cut.joinIntoString("; "));

    { // MIDI Learn: the layer lets the tabs through and catches BOOST
        auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
        auto* layer = firstOf<MidiLearnLayer>(*editor);
        learn->setToggleState(true, juce::sendNotificationSync);
        const auto at = editor->getLocalArea(key, key->getLocalBounds()).getCentre();
        const auto tabAt = editor->getLocalPoint(nav, nav->getSlotBounds(Nav::Cab).getCentre()).roundToInt();
        const bool caught = editor->getComponentAt(at) == layer, through = editor->getComponentAt(tabAt) == nav;
        layer->mouseDown(mouseAt(*layer, layer->getLocalPoint(editor.get(), at).toFloat()));
        const bool armed = proc.getMidiLearn().armedParam() == P::kBoostOn;
        juce::StringArray targets;
        for (const auto& t : layer->targets()) targets.add(t.paramId);
        proc.getMidiLearn().handleController(80, 127);
        proc.performHousekeeping();
        tick(*editor);
        const bool on = get(proc, P::kBoostOn) == 1.0f && key->getToggleState();
        if (shots != juce::File()) writePng(*editor, shots.getChildFile("boost-learn-100.png"));
        learn->setToggleState(false, juce::sendNotificationSync);
        proc.getMidiLearn().handleController(80, 0);
        proc.performHousekeeping();
        tick(*editor);
        check(caught && through && armed && on && !key->getToggleState() && proc.getMidiLearn().ccFor(P::kBoostOn) == 80, "BO7 MIDI Learn: click BOOST, press the pedal; the tabs still open");
        check(targets.contains(P::kBoostLevel) && targets.contains(P::kBoostGain) && targets.contains(P::kBoostDelay), "BO8 and the three knobs can be learned", targets.joinIntoString(" "));
    }
}
// ---------------- 16-ui-rig-safe: A > B and B > A over a side that is in use ----------------
void rigCopySafe(const juce::File& shots) {
    BuzzRigProcessor proc;
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    const auto key = [&](const char* id) { return dynamic_cast<juce::Button*>(byId(*editor, id)); };
    const auto click = [&](const char* id) { if (auto* b = key(id)) b->onClick(); tick(*editor); };
    const auto asked = [&] { auto* p = byId(*editor, "rigCopyPanel"); return p != nullptr && p->isVisible(); };
    const auto settle = [&] { for (int i = 0; i < 100 && (proc.getAbStatus().busy || i < 2); ++i) { juce::Thread::sleep(20); tick(*editor); } };
    juce::Thread::sleep(260); // no audio for a while: exchanged without waiting for a fade
    const auto programB = [&] { // of the stored side
        const auto m = stateOf(proc);
        const auto xml = juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
        const auto* ab = xml->getChildByName("AB_SIDES");
        return ab != nullptr ? ab->getFirstChildElement()->getIntAttribute("program", -1) : -2;
    };

    proc.setCurrentProgram(2);
    tick(*editor);
    click("rigCopyAB");
    check(!asked() && !proc.getAbStatus().otherEmpty && programB() == 2, "RS1 A > B with an empty B: copied at once, no question");

    proc.setCurrentProgram(9);
    tick(*editor);
    const auto before = stateOf(proc);
    juce::StringArray lost;
    for (const char* id : {"rigCopyAB", "rigCopyBA"}) {
        click(id);
        settle();
        if (stateOf(proc) != before) lost.add(juce::String(id) + " replaced the side without a word");
        else if (!asked()) lost.add(juce::String(id) + " does not ask");
        proc.setStateInformation(before.getData(), static_cast<int>(before.getSize()));
        editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        tick(*editor);
    }
    check(lost.isEmpty(), "RS2 a copy over a side that is in use asks first and changes nothing yet", lost.joinIntoString("; "));

    auto* panel = byId(*editor, "rigCopyPanel");
    if (panel == nullptr) return;
    const auto rigOf = [](const juce::XmlElement& rig) { // parameters, laws and slots, without the child that holds the other side
        juce::XmlElement copy(rig);
        copy.deleteAllChildElementsWithTagName("AB_SIDES");
        copy.removeAttribute("uiScale");
        return copy.toString();
    };
    const auto sides = [&] { // what plays, what is stored
        const auto m = stateOf(proc);
        const auto xml = juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
        const auto* ab = xml->getChildByName("AB_SIDES");
        return std::pair{rigOf(*xml), ab != nullptr ? rigOf(*ab->getFirstChildElement()) : juce::String()};
    };
    const auto reset = [&] { proc.setStateInformation(before.getData(), static_cast<int>(before.getSize())); tick(*editor); };

    juce::StringArray wrong;
    for (const char* id : {"rigCopyAB", "rigCopyBA"}) {
        const std::pair<const char*, std::function<void()>> ways[] = {
            {"CANCEL", [&] { click("rigCopyCancel"); }}, {"a second click", [&, id] { click(id); }},
            {"Escape", [&] { if (!pressKey(*key("rigCopyConfirm"), juce::KeyPress(juce::KeyPress::escapeKey))) wrong.add("Escape goes to the host"); }},
            {"another panel", [&] { key("chugAdv")->setToggleState(true, juce::sendNotificationSync); }}};
        for (const auto& [way, refuse] : ways) {
            click(id);
            const bool open = asked();
            refuse();
            settle();
            if (!open || asked() || stateOf(proc) != before) wrong.add(juce::String(id) + " " + way);
            editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        }
    }
    check(wrong.isEmpty(), "RS3 CANCEL, a second click, Escape and another panel: the question goes, both rigs stay byte for byte", wrong.joinIntoString("; "));

    const auto was = sides();
    click("rigCopyAB");
    click("rigCopyConfirm");
    settle();
    const auto ab = sides();
    const bool toB = !asked() && programB() == 9 && ab.first == was.first && proc.getAbStatus().active == 0 && proc.getAbStatus().error.isEmpty();
    reset();
    click("rigCopyBA");
    click("rigCopyConfirm");
    settle();
    const auto ba = sides();
    check(toB && !asked() && ba.second == was.second && proc.getProgramStatus().index == 2 && !proc.getProgramStatus().modified && proc.getAbStatus().active == 0,
          "RS4 the agreed copy goes through in both directions, its source stays", juce::String(static_cast<int>(toB)) + " program " + juce::String(proc.getProgramStatus().index));

    // The rigs change while the question is open: with the refresh of the window in between, and right before the click.
    wrong.clear();
    BuzzRigProcessor blank;
    const auto empty = stateOf(blank);
    const std::pair<const char*, std::function<void()>> changes[] = {
        {"the other side selected", [&] { proc.selectAbSide(1); for (int i = 0; i < 100 && proc.getAbStatus().busy; ++i) { juce::Thread::sleep(20); proc.performHousekeeping(); } }},
        {"a switch under way", [&] { proc.selectAbSide(1); }},
        {"a program", [&] { proc.setCurrentProgram(12); }},
        {"the same project again", [&] { proc.setStateInformation(before.getData(), static_cast<int>(before.getSize())); }},
        {"a project with an empty side", [&] { proc.setStateInformation(empty.getData(), static_cast<int>(empty.getSize())); }}};
    for (const char* id : {"rigCopyAB", "rigCopyBA"})
        for (const auto& [name, change] : changes)
            for (const bool refreshed : {false, true}) {
                reset();
                click(id);
                auto* yes = key("rigCopyConfirm");
                if (!asked()) wrong.add(juce::String(id) + " no question");
                change();
                if (refreshed) {
                    tick(*editor);
                    if (asked()) wrong.add(juce::String(id) + ", " + name + ": the question stays");
                }
                const bool switching = proc.getAbStatus().busy;
                const auto held = sides();
                yes->onClick(); // also when it has gone: the click was on its way
                const auto after = sides();
                if (asked() || (!switching && held != after)) wrong.add(juce::String(id) + ", " + name + (refreshed ? ", refreshed" : "") + ": copied all the same");
                settle();
                if (switching) { // the switch ends as without the click: the two rigs have changed places
                    const auto end = sides();
                    if (proc.getAbStatus().active != 1 || end != std::pair{was.second, was.first}) wrong.add(juce::String(id) + ", " + name + ": the switch did not end as asked");
                }
            }
    check(wrong.isEmpty(), "RS5 a rig changed while the question was open: the late answer copies nothing", wrong.joinIntoString("; "));

    reset();
    wrong.clear();
    for (const int pct : {100, 150, 200}) {
        editor->setUiScale(pct);
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            firstOf<Nav>(*editor)->onSelectTab(tab);
            click("rigCopyAB");
            for (const char* id : {"rigCopyCancel", "rigCopyConfirm"}) {
                auto* b = key(id);
                if (editor->getComponentAt(editor->getLocalArea(b, b->getLocalBounds()).getCentre()) != b || !panel->getLocalBounds().contains(b->getBounds()))
                    wrong.add(juce::String(id) + " " + Nav::tabLabel(tab) + " " + juce::String(pct));
                if (juce::GlyphArrangement::getStringWidth(b->getLookAndFeel().getTextButtonFont(*dynamic_cast<juce::TextButton*>(b), b->getHeight()), b->getButtonText()) > static_cast<float>(b->getWidth() - 8)) wrong.add("cut " + b->getButtonText());
            }
            if (shots != juce::File() && (tab == Nav::Amp || (tab == Nav::Eq && pct == 100))) writePng(*editor, shots.getChildFile("rig-copy-" + juce::String(tab) + "-" + juce::String(pct) + ".png"));
            click("rigCopyAB");
        }
    }
    editor->setUiScale(100);
    check(wrong.isEmpty() && stateOf(proc) == before, "RS6 both answers can be read and clicked on every tab at 100, 150 and 200 %", wrong.joinIntoString("; "));
}

// ---------------- 16-ui-preset-mark: the name of a preset file, and * once the rig is no longer what the file holds ----------------
void presetMark(const juce::File& temp, const juce::File& shots) {
    BuzzRigProcessor proc;
    prepare(proc);
    juce::Thread::sleep(260); // no audio from here on: sides are exchanged without waiting for a fade
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    const auto settle = [&] {
        for (int i = 0; i < 300; ++i) {
            bool busy = proc.getAbStatus().busy || proc.isPedalNamLoadPending();
            for (int k = 0; k < 4; ++k) busy = busy || proc.isNamLoadPending(k);
            for (int k = 0; k < 6; ++k) busy = busy || proc.isCabIrLoadPending(k);
            if (!busy && i > 3) return;
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false);
            tick(*editor);
        }
    };
    const auto box = [&]() -> juce::ComboBox& {
        std::vector<juce::Component*> all;
        collectAll(*editor, all);
        for (auto* c : all) if (auto* b = dynamic_cast<juce::ComboBox*>(c); b != nullptr && b->getTextWhenNothingSelected() == "NO PROGRAM") return *b;
        std::abort();
    };
    const auto text = [&] { settle(); tick(*editor); return box().getText(); };
    const auto click = [&](const char* id) { dynamic_cast<juce::Button*>(byId(*editor, id))->onClick(); settle(); };
    const auto dir = temp.getChildFile("preset-mark");
    dir.createDirectory();
    const auto ir = [&](const char* name, float level) {
        const auto file = dir.getChildFile(name);
        juce::AudioBuffer<float> data(1, 64);
        data.clear();
        data.setSample(0, 0, level);
        data.setSample(0, 9, 0.3f);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), 48000.0, 1, 24, {}, 0));
        writer->writeFromAudioSampleBuffer(data, 0, 64);
        return file;
    };
    juce::StringArray wrong;
    const auto expect = [&](const juce::String& what, const juce::String& want) { if (const auto got = text(); got != want) wrong.add(what + ": \"" + got + "\""); };
    const auto report = [&](const juce::String& name) { check(wrong.isEmpty(), name, wrong.joinIntoString("; ").substring(0, 900)); wrong.clear(); };

    const auto file = dir.getChildFile("My Rig.buzzpreset");
    proc.setCurrentProgram(9);
    set(proc, P::kAmpGain, 4.0f);
    editor->saveUserPresetFile(file);
    expect("saved", "USER: My Rig");
    set(proc, P::kAmpGain, 7.0f);
    expect("a knob turned after SAVE", "* USER: My Rig");
    editor->loadUserPresetFile(file);
    expect("loaded", "USER: My Rig");
    set(proc, P::kAmpGain, 7.0f);
    expect("a knob turned", "* USER: My Rig");
    set(proc, P::kAmpGain, 4.0f);
    expect("turned back", "USER: My Rig");
    set(proc, P::kOutputGain, -3.0f); // shared by A and B, but in the file
    expect("OUTPUT", "* USER: My Rig");
    set(proc, P::kOutputGain, 0.0f);
    expect("OUTPUT back", "USER: My Rig");
    report("PM1 a turned knob marks the preset, turned back it is the preset again");

    // the cabinets
    proc.loadBuiltinCab(1, 0);
    expect("another built-in cabinet", "* USER: My Rig");
    editor->loadUserPresetFile(file);
    const int cabB = proc.getCabSlotInfo(1).builtinPreset;
    proc.loadBuiltinCab(1, (cabB + 1) % 3);
    proc.loadBuiltinCab(1, cabB);
    expect("the first one again", "USER: My Rig");
    const auto one = ir("one.wav", 0.8f), two = ir("two.wav", 0.5f), same = dir.getChildFile("copy of one.wav");
    one.copyFileTo(same);
    proc.loadCabIrFileAsync(0, one, {}, 0, 0, {}, false);
    settle();
    const auto withIr = dir.getChildFile("With IR.buzzpreset");
    editor->saveUserPresetFile(withIr);
    expect("saved with an IR", "USER: With IR");
    editor->loadUserPresetFile(withIr);
    tick(*editor);
    if (box().getText() != "USER: With IR") wrong.add("while the IR is being read: " + box().getText());
    expect("its IR is in", "USER: With IR");
    proc.loadCabIrFileAsync(0, two, {}, 0, 0, {}, false);
    expect("another IR", "* USER: With IR");
    proc.loadCabIrFileAsync(0, one, {}, 0, 0, {}, false);
    expect("the first IR again", "USER: With IR");
    proc.loadCabIrFileAsync(0, same, {}, 0, 0, {}, false);
    expect("a copy of it under another name", "USER: With IR");
    proc.loadCabIrFileAsync(2, two, {}, 0, 0, {}, false);
    expect("an IR in slot C", "* USER: With IR");
    proc.clearCustomCabIr(2);
    expect("slot C empty again", "USER: With IR");
    editor->loadUserPresetFile(withIr);
    proc.loadCabIrFileAsync(0, two, {}, 0, 0, {}, false); // picked before the preset has read its own
    expect("an IR picked while the preset was loading", "* USER: With IR");
    report("PM2 cabinets and IRs count by content");

    // the name of the file is there without the file it needs
    editor->loadUserPresetFile(withIr);
    settle();
    const auto lostPreset = dir.getChildFile("Lost.buzzpreset");
    lostPreset.replaceWithText(withIr.loadFileAsString().replace("one.wav\"", "gone.wav\" missing=\"1\""));
    editor->loadUserPresetFile(lostPreset);
    expect("saved while its IR was missing", "USER: Lost");
    report("PM3 a preset that opens without its IR is not marked for that");

    // an old file: no laws, no Pre-EQ, no SHA-256
    {
        auto xml = juce::XmlDocument::parse(withIr);
        for (const char* law : {"drtFilterLaw", "odToneLaw", "odClipLaw", "cabCleanLaw", "cabLevelLaw", "ampBuzzLaw", "ampLeadLaw", "program"}) xml->removeAttribute(law);
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("preEq") || e->getStringAttribute("id").startsWith("flanger")) xml->removeChildElement(e, true);
            e = next;
        }
        for (auto* e : xml->getChildByName("CAB_SLOTS")->getChildIterator()) { e->removeAttribute("sha256"); e->removeAttribute("fileSize"); }
        const auto old = dir.getChildFile("Old.buzzpreset");
        xml->writeTo(old);
        editor->loadUserPresetFile(old);
        expect("an old file", "USER: Old");
        set(proc, P::kPreEqOn, 1.0f);
        expect("an old file, changed", "* USER: Old");
        report("PM4 a file of an older build");
    }

    // what is no change
    editor->loadUserPresetFile(file);
    for (int tab = 0; tab < Nav::kTabs; ++tab) { firstOf<Nav>(*editor)->onSelectTab(tab); expect(Nav::tabLabel(tab), "USER: My Rig"); }
    firstOf<Nav>(*editor)->onSelectTab(Nav::Amp);
    for (const int pct : {150, 200, 100}) { editor->setUiScale(pct); expect(juce::String(pct) + " %", "USER: My Rig"); }
    proc.getMidiLearn().set(40, P::kAmpBass);
    dynamic_cast<juce::Button*>(byId(*editor, "chugAdv"))->setToggleState(true, juce::sendNotificationSync);
    expect("a panel and a learned CC", "USER: My Rig");
    editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    editor.reset();
    editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    expect("the window closed and opened", "USER: My Rig");
    report("PM5 tabs, scale, panels, MIDI Learn and another window change nothing");

    // saving
    set(proc, P::kAmpGain, 8.0f);
    const auto held = file.loadFileAsString();
    editor->saveUserPresetFile(file.getChildFile("inside a file.buzzpreset")); // cannot be written
    expect("a failed SAVE", "* USER: My Rig");
    editor->loadUserPresetFile(dir.getChildFile("none.buzzpreset"));
    expect("a failed LOAD", "* USER: My Rig");
    if (file.loadFileAsString() != held) wrong.add("the file has changed");
    const auto second = dir.getChildFile("Second.buzzpreset");
    editor->saveUserPresetFile(second);
    expect("SAVE under another name", "USER: Second");
    set(proc, P::kAmpGain, 4.0f);
    expect("the value of the first file", "* USER: Second");
    report("PM6 a failed SAVE or LOAD keeps the mark and the name, a good SAVE is the new base");

    // the two sides
    editor->loadUserPresetFile(file);
    expect("A", "USER: My Rig");
    click("rigB"); // empty: starts as a copy
    expect("B, a copy of A", "USER: My Rig");
    set(proc, P::kAmpGain, 9.0f);
    expect("B changed", "* USER: My Rig");
    click("rigA");
    expect("A is untouched", "USER: My Rig");
    click("rigB");
    expect("B is still changed", "* USER: My Rig");
    editor->loadUserPresetFile(withIr);
    expect("another file on B", "USER: With IR");
    click("rigA");
    expect("A keeps its own", "USER: My Rig");
    click("rigB");
    expect("B with its IR", "USER: With IR");
    click("rigCopyBA");
    if (shots != juce::File()) writePng(*editor, shots.getChildFile("rig-copy-user.png"));
    click("rigCopyConfirm");
    click("rigA");
    expect("B copied onto A", "USER: With IR");
    proc.setCurrentProgram(9);
    expect("a program on A", "Saw Rhythm");
    click("rigB");
    expect("the file on B", "USER: With IR");
    click("rigCopyAB");
    click("rigCopyConfirm");
    expect("A copied onto the playing B", "Saw Rhythm");
    report("PM7 each side has its own name and mark, a copy takes them along");

    { // sides with equal knobs that differ in a law only
        auto xml = juce::XmlDocument::parse(file);
        xml->removeAttribute("cabLevelLaw");
        xml->removeAttribute("ampLeadLaw");
        const auto legacy = dir.getChildFile("Legacy.buzzpreset");
        xml->writeTo(legacy);
        editor->loadUserPresetFile(file); // on B
        click("rigA");
        editor->loadUserPresetFile(legacy);
        expect("A by the old laws", "USER: Legacy");
        click("rigB");
        expect("B by the new ones", "USER: My Rig");
        BuzzRigProcessor nameless;
        nameless.loadUserPreset(legacy);
        const auto other = stateOf(nameless);
        proc.setStateInformation(other.getData(), static_cast<int>(other.getSize())); // the same knobs from a project: no file
        click("rigB");
        editor->loadUserPresetFile(file);
        expect("a file on B", "USER: My Rig");
        click("rigA");
        const auto a = text();
        if (a.contains("USER")) wrong.add("A of the project: " + a);
        click("rigB");
        click("rigCopyAB");
        click("rigCopyConfirm");
        const auto copied = text();
        if (copied != a) wrong.add("A copied onto B: " + copied + " instead of " + a);
        report("PM8 sides that differ in a law only keep their names apart");
    }

    // Factory, User and none
    const auto twin = dir.getChildFile("Saw Rhythm.buzzpreset");
    proc.setCurrentProgram(9);
    expect("a program", "Saw Rhythm");
    editor->saveUserPresetFile(twin);
    expect("a file of the same name", "USER: Saw Rhythm");
    const auto tipOf = [&] { return box().getTooltip(); };
    if (!tipOf().startsWith("PRESET FILE")) wrong.add("tip " + tipOf());
    if (shots != juce::File()) for (const int pct : {100, 150, 200}) {
        editor->setUiScale(pct);
        set(proc, P::kAmpGain, 5.0f);
        tick(*editor);
        writePng(*editor, shots.getChildFile("preset-mark-" + juce::String(pct) + ".png"));
        editor->setUiScale(100);
        editor->loadUserPresetFile(twin);
        settle();
    }
    proc.setCurrentProgram(9);
    expect("the program again", "Saw Rhythm");
    // 24-t3k-remove: programs 8 and 9 got new names; a project keeps the number, so it shows the new name without a star
    for (const auto& [number, name] : {std::pair<int, const char*>{7, "Neutral Rig (Noon EQ)"}, {8, "BuzzOuter Signature (Custom IR)"}}) {
        proc.setCurrentProgram(number);
        expect("program", name);
        const auto project = stateOf(proc);
        proc.setCurrentProgram(9);
        settle();
        proc.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        expect("its project", name);
    }
    proc.setCurrentProgram(9);
    if (!tipOf().startsWith("PROGRAM")) wrong.add("tip " + tipOf());
    editor->loadUserPresetFile(twin);
    BuzzRigProcessor blank;
    const auto empty = stateOf(blank);
    proc.setStateInformation(empty.getData(), static_cast<int>(empty.getSize()));
    expect("a project without a name", "");
    report("PM9 a program, a file of the same name and a project without a name are told apart");

    { // looking changes nothing in the project
        editor->loadUserPresetFile(file);
        settle();
        const auto before = stateOf(proc);
        for (int i = 0; i < 20; ++i) tick(*editor);
        BuzzRigProcessor headless;
        headless.loadUserPreset(file);
        check(stateOf(proc) == before && !juce::String::fromUTF8(static_cast<const char*>(before.getData()), static_cast<int>(before.getSize())).contains("My Rig")
                  && headless.getUserPresetStatus().name == "My Rig" && !headless.getUserPresetStatus().modified, "PM10 the project is not touched and does not hold the name");
    }
}

struct TabView { int tab; const char* page; };
const TabView kAllViews[] = {{Nav::Synth, nullptr}, {Nav::Nam, nullptr}, {Nav::PreFx, nullptr}, {Nav::Pitch, nullptr}, {Nav::Drive, "drivePageMain"}, {Nav::Drive, "drivePageMore"},
                             {Nav::Mod, nullptr}, {Nav::Amp, "ampPageMain"}, {Nav::Amp, "ampPageMore"}, {Nav::Eq, "eqPageMain"}, {Nav::Eq, "eqPageMore"},
                             {Nav::Cab, nullptr}, {Nav::Ir, "cabPageMore"}, {Nav::Ir, "cabPageBall"}, {Nav::PostFx, "postFxPageTime"}, {Nav::PostFx, "postFxPageMod"},
                             {Nav::PostFx, "postFxPageHold"}, {Nav::Creative, "creativePageMain"}, {Nav::Creative, "creativePageMore"}};
// Buttons that write no single parameter: files and menus (they would open windows here), whole rigs and programs (they are
// not recorded as gestures), the window itself. Everything else that can be pressed is pressed.
bool notPressed(juce::Button& b) {
    static const juce::StringArray ids{"rigA", "rigB", "rigCopyAB", "rigCopyBA", "presetSave", "presetLoad", "uiScale", "midiLearn", "noticesOpen", "missingOpen",
                                       "chugAdv", "gateAdv", "boostSet", "pedalNamLoad", "ampLoadFile", "ampCabChoice", "cabALoadIr", "cabBLoadIr"};
    static const juce::StringArray texts{"LOAD IR", "LICENSES"};
    const auto* tip = dynamic_cast<juce::TooltipClient*>(&b);
    const auto text = tip != nullptr ? const_cast<juce::TooltipClient*>(tip)->getTooltip() : juce::String();
    return ids.contains(b.getComponentID()) || texts.contains(b.getButtonText()) || b.getComponentID().contains("Page")
        || b.getButtonText().startsWith("TUNER") || text == buzzrig::tips::forControl("presetPrev") || text == buzzrig::tips::forControl("presetNext");
}
struct GestureWalk {
    BuzzRigProcessor& proc;
    BuzzRigEditor& editor;
    GestureLog& log;
    juce::StringArray faults, expected; // expected: parameters with a control that MIDI Learn knows
    int actions = 0;
    std::vector<juce::Component*> done;

    void after(const juce::String& what) {
        ++actions;
        if (const auto f = log.take(); f.isNotEmpty()) faults.addIfNotAlreadyThere(what + ": " + f);
    }
    void go(const TabView& v) {
        firstOf<Nav>(editor)->onSelectTab(v.tab);
        if (v.page != nullptr) dynamic_cast<juce::Button*>(byId(editor, v.page))->onClick();
        tick(editor);
    }
    static void drag(juce::Component& c, juce::Point<float> at, float dy) {
        c.mouseDown(mouseAt(c, at));
        for (float part : {0.3f, 0.6f, 1.0f}) c.mouseDrag(mouseAt(c, at.translated(0.0f, dy * part)));
        c.mouseUp(mouseAt(c, at.translated(0.0f, dy)));
    }
    static void wheel(juce::Component& c, juce::Point<float> at, float by) { // no button held: a JUCE knob ignores the wheel during a drag
        const auto now = juce::Time::getCurrentTime();
        c.mouseWheelMove({juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, 1, false},
                         {0.0f, by, false, false, false});
        juce::Thread::sleep(1); // JUCE drops a second wheel event of the same millisecond
    }
    void mouse(juce::Component& c, juce::Point<float> at, const juce::String& name) {
        for (float dy : {-40.0f, 40.0f}) { drag(c, at, dy); after(name + " drag"); }
        for (float by : {0.5f, -0.5f}) {
            wheel(c, at, by);
            after(name + " wheel");
        }
        drag(c, at, 0.0f);
        c.mouseDoubleClick(mouseAt(c, at, 2));
        after(name + " double click");
    }
    void operate(juce::Component& c, const TabView& view) {
        const auto name = c.getComponentID().isNotEmpty() ? c.getComponentID() : juce::String(typeid(c).name());
        if (auto* s = dynamic_cast<juce::Slider*>(&c)) {
            mouse(c, c.getLocalBounds().getCentre().toFloat(), name);
            for (int key : {juce::KeyPress::upKey, juce::KeyPress::downKey, juce::KeyPress::rightKey, juce::KeyPress::leftKey}) {
                s->keyPressed(juce::KeyPress(key));
                after(name + " key");
            }
        } else if (auto* box = dynamic_cast<juce::ComboBox*>(&c)) {
            for (int i = 0; i < box->getNumItems(); ++i) {
                box->setSelectedItemIndex((box->getSelectedItemIndex() + 1) % box->getNumItems(), juce::sendNotificationSync);
                after(name + " list");
            }
        } else if (auto* b = dynamic_cast<juce::Button*>(&c)) {
            for (int i = 0; i < 2; ++i) {
                if (b->getClickingTogglesState() && b->getRadioGroupId() == 0) b->setToggleState(!b->getToggleState(), juce::sendNotificationSync);
                else if (b->onClick) b->onClick();
                after(name + " " + b->getButtonText() + " press");
            }
        } else { // painted as one component: every place of it
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 16; ++x) { // the trance gate has 16 columns
                    const juce::Point<float> at((static_cast<float>(x) + 0.5f) * static_cast<float>(c.getWidth()) / 16.0f,
                                                (static_cast<float>(y) + 0.5f) * static_cast<float>(c.getHeight()) / 8.0f);
                    mouse(c, at, name);
                }
            if (auto* bar = dynamic_cast<Nav*>(&c))
                for (int tab = 0; tab < Nav::kTabs; ++tab)
                    for (int i = 0; i < 2; ++i) { click(*bar, bar->getSlotBounds(tab).getCentre(), true); after(juce::String(Nav::tabLabel(tab)) + " section"); }
            go(view);
        }
    }
    void all(const TabView& view) {
        auto* learn = dynamic_cast<juce::Button*>(byId(editor, "midiLearn"));
        learn->setToggleState(true, juce::sendNotificationSync);
        for (const auto& t : firstOf<MidiLearnLayer>(editor)->targets()) expected.addIfNotAlreadyThere(t.paramId);
        learn->setToggleState(false, juce::sendNotificationSync);
        std::vector<juce::Component*> here;
        const std::function<void(juce::Component&)> collect = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (!child->isVisible() || dynamic_cast<buzzrig::TipWindow*>(child) != nullptr || dynamic_cast<MidiLearnLayer*>(child) != nullptr
                    || dynamic_cast<buzzrig::IrSlotDisplay*>(child) != nullptr) continue;
                bool a = false, b = false;
                child->getInterceptsMouseClicks(a, b);
                auto* button = dynamic_cast<juce::Button*>(child);
                auto* box = dynamic_cast<juce::ComboBox*>(child);
                const bool simple = button != nullptr || box != nullptr || dynamic_cast<juce::Slider*>(child) != nullptr;
                const bool skip = dynamic_cast<juce::Label*>(child) != nullptr || (button != nullptr && notPressed(*button))
                               || (box != nullptr && box->getNumItems() == BuzzRigProcessor::getFactoryPresetNames().size()) // the programs
                               || (!simple && child->getNumChildComponents() > 0 && dynamic_cast<Nav*>(child) == nullptr); // a page or a card: its controls are visited
                if (a && !skip && child->isEnabled() && std::find(done.begin(), done.end(), child) == done.end()) here.push_back(child);
                if (!simple && dynamic_cast<juce::Label*>(child) == nullptr) collect(*child);
            }
        };
        collect(*editor.getChildComponent(0));
        for (auto* c : here) {
            if (!shownUnder(c, &editor)) continue; // an action before it has hidden it: BRIGHT, the knobs of another EQ
            done.push_back(c);
            operate(*c, view);
        }
    }
};
void gestures(const juce::File& temp) {
    { // ---- every control of the window
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kChugAdvSubMix, 10.0f); // the knob is shown only where it is used
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        GestureLog log(proc);
        GestureWalk walk{proc, *editor, log, {}, {}, 0, {}};
        for (const float other : {0.0f, 1.0f}) { // what is locked in one state is free in the other
            for (auto* id : {P::kDlySync, P::kTremSync, P::kRdlSync, P::kTgTrigger, P::kStereoIn, P::kSslType}) log.host(id, other);
            log.host(P::kTremMode, 2.0f);
            for (const auto& view : kAllViews) {
                const int modes = view.tab == Nav::Eq && juce::String(view.page) == "eqPageMain" ? 4 : 1;
                for (int mode = 0; mode < modes; ++mode) {
                    if (modes > 1) log.host(P::kEqMode, static_cast<float>(mode));
                    log.host(P::kAmpChannel, 0.0f); // BRIGHT
                    log.host(P::kRevMode, 0.0f);    // SHIMMER
                    for (auto* id : {P::kDlySync, P::kTremSync, P::kRdlSync, P::kTgTrigger, P::kStereoIn, P::kSslType}) log.host(id, other);
                    walk.go(view);
                    walk.all(view);
                }
            }
        }
        for (auto* panel : {"chugAdv", "gateAdv", "boostSet"}) {
            auto* open = dynamic_cast<juce::Button*>(byId(*editor, panel));
            open->setToggleState(true, juce::sendNotificationSync);
            tick(*editor);
            walk.all(kAllViews[6]);
            open->setToggleState(true, juce::dontSendNotification); // CLOSE was among the buttons
            open->onClick();
            open->setToggleState(false, juce::sendNotificationSync);
        }
        check(walk.faults.isEmpty(), "GE1 every action on every control writes its parameters inside whole gestures",
              juce::String(walk.actions) + " actions; " + juce::String(walk.faults.size()) + " faults: " + walk.faults.joinIntoString("; ").substring(0, 4000));
        for (auto* id : {P::kAmpSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kAmpCabLink, P::kAmpBright, P::kDlyTime, P::kDlySync}) walk.expected.addIfNotAlreadyThere(id);
        juce::StringArray never;
        for (const auto& id : walk.expected)
            if (log.whole(id.toRawUTF8()) == 0) never.add(id);
        check(walk.expected.size() > 230 && never.isEmpty(), "GE2 every parameter with a control was moved by at least one whole gesture",
              juce::String(walk.expected.size()) + " parameters, without: " + never.joinIntoString(" "));

        // ---- one action, one gesture of each parameter it moves
        juce::StringArray wrong;
        const auto count = [&](const juce::String& what, const std::vector<std::pair<const char*, int>>& want, const std::function<void()>& act) {
            log.take();
            std::vector<int> was;
            for (const auto& [id, n] : want) was.push_back(log.whole(id));
            const int begun = log.begun();
            act();
            int total = 0;
            for (size_t i = 0; i < want.size(); ++i) {
                total += want[i].second;
                if (log.whole(want[i].first) - was[i] != want[i].second) wrong.add(what + ": " + want[i].first + " " + juce::String(log.whole(want[i].first) - was[i]));
            }
            if (log.begun() - begun != total) wrong.add(what + ": " + juce::String(log.begun() - begun) + " gestures in all");
            if (const auto f = log.take(); f.isNotEmpty()) wrong.add(what + ": " + f);
        };
        auto* stack = firstOf<buzzrig::DualSpeakerStack>(*editor);
        const auto speaker = [stack](float x) { return juce::Point<float>(static_cast<float>(stack->getWidth()) * x, static_cast<float>(stack->getHeight()) * 0.62f); };
        count("microphone A", {{P::kCabAMicPos, 1}, {P::kCabAMicDist, 1}}, [&] { GestureWalk::drag(*stack, speaker(0.28f), 20.0f); });
        count("microphone B", {{P::kCabBMicPos, 1}, {P::kCabBMicDist, 1}}, [&] { GestureWalk::drag(*stack, speaker(0.72f), 20.0f); });
        auto* treadle = firstOf<buzzrig::WowTreadleControl>(*editor);
        log.host(P::kWowPedal, 50.0f);
        tick(*editor);
        count("BEND pedal", {{P::kWowPedal, 1}}, [&] { GestureWalk::drag(*treadle, treadle->getLocalBounds().getCentre().toFloat(), 40.0f); });
        auto* ball = firstOf<buzzrig::IrSphereView>(*editor); // 11-ir-sphere: a parameter gets a gesture when it first moves
        const auto turnBall = [&](juce::Point<float> by) {
            const auto from = ball->ballCentre();
            ball->mouseDown(mouseAt(*ball, from));
            for (float part : {0.3f, 0.6f, 1.0f}) ball->mouseDrag(mouseAt(*ball, from + by * part));
            ball->mouseUp(mouseAt(*ball, from + by));
        };
        count("ball sideways", {{P::kIrBallRotation, 1}}, [&] { turnBall({30.0f, 0.0f}); });
        count("ball askew", {{P::kIrBallRotation, 1}, {P::kIrBallTilt, 1}}, [&] { turnBall({20.0f, 20.0f}); });
        count("ball wheel", {{P::kIrBallFocus, 1}}, [&] { GestureWalk::wheel(*ball, {5.0f, 5.0f}, 0.1f); });
        count("ball double click", {{P::kIrBallRotation, 1}, {P::kIrBallTilt, 1}, {P::kIrBallFocus, 1}}, [&] { ball->mouseDoubleClick(mouseAt(*ball, ball->ballCentre(), 2)); });
        log.host(P::kIrBallRotation, 179.0f);
        tick(*editor);
        firstOf<Nav>(*editor)->onSelectTab(Nav::Ir);
        tick(*editor);
        count("ball over the back", {{P::kIrBallRotation, 1}}, [&] { turnBall({30.0f, 0.0f}); });
        if (get(proc, P::kIrBallRotation) > -160.0f) wrong.add("over the back at " + juce::String(get(proc, P::kIrBallRotation)));
        count("BEND wheel", {{P::kWowPedal, 1}}, [&] { GestureWalk::wheel(*treadle, {5.0f, 5.0f}, 0.5f); });
        juce::Button* flat = nullptr;
        std::vector<juce::Component*> all;
        collectAll(*editor, all);
        for (auto* c : all) if (auto* b = dynamic_cast<juce::Button*>(c); b != nullptr && b->getButtonText() == "FLAT") flat = b;
        const std::vector<std::vector<const char*>> gains{{std::begin(P::kEqBand), std::end(P::kEqBand)},
            {P::kApiLfGain, P::kApiLmfGain, P::kApiHmfGain, P::kApiHfGain, P::kApiOut}, {P::kSslLfGain, P::kSslLmfGain, P::kSslHmfGain, P::kSslHfGain},
            {P::kNeveLfGain, P::kNeveMidGain, P::kNeveHfGain, P::kNeveInput, P::kNeveOut}};
        for (size_t mode = 0; flat != nullptr && mode < gains.size(); ++mode) {
            log.host(P::kEqMode, static_cast<float>(mode));
            std::vector<std::pair<const char*, int>> want;
            for (auto* id : gains[mode]) { log.host(id, 4.0f); want.push_back({id, 1}); }
            count("FLAT " + juce::String(static_cast<int>(mode)), want, [&] { flat->onClick(); });
            for (auto* id : gains[mode]) if (std::abs(get(proc, id)) > 1.0e-3f) wrong.add("FLAT leaves " + juce::String(id));
        }
        log.host(P::kInputGain, 0.0f);
        count("typed value", {{P::kInputGain, 1}}, [&] { editor->typeKnobValue(P::kInputGain, "3"); });
        count("a second gate click", {{P::kGateThresh, 2}}, [&] {
            for (auto* c : all) if (auto* b = dynamic_cast<juce::Button*>(c); b != nullptr && b->getTooltip() == buzzrig::tips::forControl("gateToggle"))
                for (int i = 0; i < 2; ++i) b->setToggleState(!b->getToggleState(), juce::sendNotificationSync);
        });
        // the controls that MIDI Learn does not know: the lists of the cabinets hold no parameter, LINK and the selector do
        auto* selector = firstOf<buzzrig::GlassAmpSelector>(*editor);
        log.host(P::kAmpChannel, 0.0f);
        count("amp selector", {{P::kAmpChannel, 1}}, [&] { click(*selector, buzzrig::GlassAmpSelector::ampArea(2).getCentre().toFloat()); });
        count("LINK", {{P::kAmpCabLink, 1}}, [&] { click(*selector, {10.0f, 30.0f}); });
        check(flat != nullptr && wrong.isEmpty(), "GE3 one press or drag is one gesture of each parameter that it moves", wrong.joinIntoString("; "));
    }
    { // ---- the window closes in the middle of a drag
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kChugAdvSubMix, 10.0f);
        GestureLog log(proc);
        juce::StringArray wrong, held;
        const auto grabAndClose = [&](const juce::String& what, const std::function<void(BuzzRigEditor&)>& grab) {
            auto editor = std::make_unique<BuzzRigEditor>(proc);
            editor->setVisible(true);
            log.take();
            grab(*editor);
            const auto open = log.stillOpen();
            if (open.isEmpty()) wrong.add(what + " holds nothing");
            held.addArray(open);
            editor.reset();
            if (const auto f = log.take(); f.isNotEmpty()) wrong.add(what + ": " + f.substring(0, 400));
        };
        const auto hold = [](juce::Component& c, juce::Point<float> at) {
            c.mouseDown(mouseAt(c, at));
            c.mouseDrag(mouseAt(c, at.translated(0.0f, 15.0f)));
        };
        grabAndClose("all knobs", [&](BuzzRigEditor& e) {
            std::vector<juce::Component*> all;
            collectAll(e, all);
            for (auto* c : all)
                if (dynamic_cast<juce::Slider*>(c) != nullptr && c->isEnabled()) hold(*c, c->getLocalBounds().getCentre().toFloat());
        });
        grabAndClose("BEND pedal", [&](BuzzRigEditor& e) { auto* c = firstOf<buzzrig::WowTreadleControl>(e); hold(*c, c->getLocalBounds().getCentre().toFloat()); });
        for (float x : {0.28f, 0.72f})
            grabAndClose("microphone", [&](BuzzRigEditor& e) {
                auto* c = firstOf<buzzrig::DualSpeakerStack>(e);
                hold(*c, {static_cast<float>(c->getWidth()) * x, static_cast<float>(c->getHeight()) * 0.62f});
            });
        grabAndClose("IR ball", [&](BuzzRigEditor& e) { auto* c = firstOf<buzzrig::IrSphereView>(e); hold(*c, c->ballCentre()); });
        grabAndClose("trance gate step", [&](BuzzRigEditor& e) { auto* c = firstOf<buzzrig::TranceGateSteps>(e); hold(*c, c->cellBounds(3).getCentre()); });
        check(wrong.isEmpty() && held.size() > 100, "GE4 a window closed in the middle of a drag closes the gesture", juce::String(held.size()) + " held; " + wrong.joinIntoString("; "));

        // a control that is locked while it is held: automation switches SYNC on under the hand
        wrong.clear();
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        for (const auto& [knob, lock] : {std::pair{P::kTremRate, P::kTremSync}, std::pair{P::kRdlTime, P::kRdlSync}, std::pair{P::kDoublerSprd, P::kStereoIn}}) {
            log.host(lock, 0.0f);
            tick(*editor);
            auto* c = byId(*editor, knob);
            hold(*c, c->getLocalBounds().getCentre().toFloat());
            log.host(lock, 1.0f);
            tick(*editor);
            c->mouseUp(mouseAt(*c, {5.0f, 5.0f}));
            if (const auto f = log.take(); f.isNotEmpty() || c->isEnabled()) wrong.add(juce::String(knob) + ": " + f);
        }
        check(wrong.isEmpty(), "GE5 a knob that is locked while it is held closes its gesture", wrong.joinIntoString("; "));
    }
    { // ---- what must not look like the user's hand
        BuzzRigProcessor proc;
        prepare(proc);
        const auto fresh = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        GestureLog log(proc);
        log.paused = true;
        juce::StringArray wrong;
        const auto silent = [&](const juce::String& what, const std::function<void()>& act) {
            const int was = log.begun();
            act();
            for (const auto& view : kAllViews) {
                firstOf<Nav>(*editor)->onSelectTab(view.tab);
                tick(*editor);
            }
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
            if (log.begun() != was) wrong.add(what + " " + juce::String(log.begun() - was));
        };
        for (const float v : {0.0f, 1.0f, 0.37f})
            silent("automation", [&] { for (auto* prm : proc.getParameters()) prm->setValueNotifyingHost(v); });
        silent("state", [&] { proc.setStateInformation(fresh.getData(), static_cast<int>(fresh.getSize())); });
        silent("programs", [&] { for (int i = 0; i < proc.getNumPrograms(); ++i) { proc.setCurrentProgram(i); tick(*editor); } });
        silent("rig B", [&] { proc.selectAbSide(1); });
        silent("rig A", [&] { proc.selectAbSide(0); });
        silent("bend pedal over MIDI", [&] { render(proc, 1, [](int, juce::MidiBuffer& m) { m.addEvent(cc(11, 40), 0); }); proc.performHousekeeping(); });
        check(wrong.isEmpty(), "GE6 automation, a project, programs, rig A / B and the MIDI pedal write no gestures", wrong.joinIntoString("; "));

        // A learned controller has always been published as a gesture by MidiLearn itself; the window adds nothing to it.
        std::array<int, 2> published{};
        for (const bool window : {true, false}) {
            if (!window) editor.reset();
            proc.getMidiLearn().set(20, P::kAmpGain);
            const int was = log.begun(), own = log.of(P::kAmpGain).begun;
            render(proc, 1, [window](int, juce::MidiBuffer& m) { m.addEvent(cc(20, window ? 30 : 90), 0); });
            proc.performHousekeeping();
            if (editor != nullptr) tick(*editor);
            published[window ? 0 : 1] = log.begun() - was;
            if (log.of(P::kAmpGain).begun - own != log.begun() - was) published[0] = -1;
        }
        check(published[0] == published[1] && published[0] == 1, "GE7 MIDI Learn: the window adds no gesture of its own", juce::String(published[0]) + " / " + juce::String(published[1]));
    }
    { // ---- files: what a load of the user switches on is his action, what a program loads is not
        BuzzRigProcessor proc;
        prepare(proc);
        juce::AudioBuffer<float> ring(1, 1024);
        for (int i = 0; i < 1024; ++i) ring.setSample(0, i, std::exp(-static_cast<float>(i) / 90.0f) * (i % 2 == 0 ? 0.5f : -0.3f));
        const auto ir = temp.getChildFile("gesture.wav"), nam = temp.getChildFile("gesture.nam");
        juce::WavAudioFormat wav;
        auto os = std::make_unique<juce::FileOutputStream>(ir);
        if (std::unique_ptr<juce::AudioFormatWriter> w{wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0)}) {
            os.release();
            w->writeFromAudioSampleBuffer(ring, 0, ring.getNumSamples());
        }
        nam.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":4,\"bias\":false},\"weights\":[0.0,0.1,0.2,0.5],\"sample_rate\":48000.0}");
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        GestureLog log(proc);
        juce::StringArray wrong;
        const auto settle = [&](const std::function<bool()>& ready) {
            for (int i = 0; i < 400 && !ready(); ++i) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false); proc.performHousekeeping(); }
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
            return ready();
        };
        const auto load = [&](const juce::String& what, const std::vector<std::pair<const char*, float>>& want, const std::function<void()>& act) {
            log.take();
            std::vector<int> was;
            for (const auto& [id, v] : want) was.push_back(log.whole(id));
            act();
            if (!settle([&] { return std::all_of(want.begin(), want.end(), [&](const auto& w) { return juce::approximatelyEqual(get(proc, w.first), w.second); }); }))
                wrong.add(what + " did not load: " + proc.getLastStatusMessage());
            for (size_t i = 0; i < want.size(); ++i)
                if (log.whole(want[i].first) - was[i] != 1) wrong.add(what + ": " + want[i].first + " " + juce::String(log.whole(want[i].first) - was[i]));
            if (const auto f = log.take(); f.isNotEmpty()) wrong.add(what + ": " + f);
        };
        using Kind = buzzrig::ModelKind;
        log.host(P::kCabSecOn, 0.0f);
        load("IR into slot C", {{P::kCabSlots[2].on, 1.0f}, {P::kCabSecOn, 1.0f}}, [&] { editor->loadIrFiles(2, {ir.getFullPathName()}); });
        log.host(P::kCabSlots[0].on, 0.0f);
        load("IR into cab A", {{P::kCabSlots[0].on, 1.0f}}, [&] { editor->loadLocalModelFile(Kind::IR, 0, ir); });
        log.host(P::kAmpChannel, 0.0f);
        log.host(P::kAmpUseNam, 0.0f);
        load("NAM into RHYTHM", {{P::kAmpUseNam, 1.0f}, {P::kAmpChannel, 1.0f}}, [&] { editor->loadLocalModelFile(Kind::Amp, 1, nam); });
        log.host(P::kPedalNamOn, 0.0f);
        load("pedal NAM", {{P::kPedalNamOn, 1.0f}}, [&] { editor->loadLocalModelFile(Kind::Pedal, 0, nam); });
        load("answer \"switch the Cab off\"", {{P::kCabSecOn, 0.0f}}, [&] { proc.resolveAmpCabOffer(true, false); });
        proc.setAmpCabChoice(buzzrig::AmpCabChoice::DisableCab);
        log.host(P::kCabSecOn, 1.0f);
        load("Amp + Cab capture", {{P::kCabSecOn, 0.0f}, {P::kAmpChannel, 0.0f}}, [&] { editor->loadLocalModelFile(Kind::AmpCab, 0, nam); });
        check(wrong.isEmpty(), "GE8 what a file loaded by the user switches is one whole gesture", wrong.joinIntoString("; "));

        // A program of the group YOUR NAM / IR brings the remembered IR back by itself.
        int program = 0;
        while (BuzzRigProcessor::getProgramGroup(program) != buzzrig::ProgramGroup::UserModel) ++program;
        proc.selectCabPreset(0, 0);
        settle([&] { return !proc.isCabIrLoadPending(0); });
        const int begun = log.begun();
        log.paused = true;
        proc.setCurrentProgram(program);
        log.host(P::kCabSecOn, 0.0f); // so that the loader has something to switch
        const bool loaded = settle([&] { return get(proc, P::kCabSecOn) > 0.5f && proc.getCabSlotInfo(0).isCustomIr; });
        tick(*editor);
        check(loaded && log.begun() == begun, "GE9 an IR that a program loads writes no gesture", juce::String(loaded ? "loaded, " : "not loaded, ") + juce::String(log.begun() - begun));
    }
}
// ---------------- pages ----------------
// Every page of the window, kept from 24-simple when its view went (24-simple-remove): room, tips, planned modules, keys, settings.
void go(BuzzRigEditor& editor, const TabView& v) {
    firstOf<Nav>(editor)->onSelectTab(v.tab);
    if (v.page != nullptr) dynamic_cast<juce::Button*>(byId(editor, v.page))->onClick();
    tick(editor);
}
juce::String nameOf(const TabView& v) { return (juce::String(v.tab).paddedLeft('0', 2) + "-" + juce::String(Nav::tabLabel(v.tab)).toLowerCase() + (v.page != nullptr ? "-" + juce::String(v.page) : juce::String())).replace("/", ""); }
std::vector<std::pair<TabView, int>> pageViews() { // every page, EQ with each of its four models
    std::vector<std::pair<TabView, int>> out;
    for (const auto& v : kAllViews)
        for (int mode = 0; mode < (juce::String(v.page) == "eqPageMain" ? 4 : 1); ++mode) out.push_back({v, mode});
    return out;
}
juce::String nameOf(const std::pair<TabView, int>& v) { return nameOf(v.first) + (v.second > 0 ? "-" + juce::String(v.second) : juce::String()); }
// --page-shots: every page at 100, 150 and 200 %, as the window opens and with everything on and knobs moved. For comparing two builds.
void pageShots(const juce::File& shots) {
    shots.createDirectory();
    BuzzRigProcessor proc;
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    for (const bool all : {false, true}) {
        if (all)
            for (auto* prm : proc.getParameters())
                if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(prm)) {
                    const auto& id = p->paramID;
                    if (id.endsWith("Bypass") || id.endsWith("_bypass")) prm->setValueNotifyingHost(0.0f);
                    else if ((id.endsWith("On") || id.endsWith("_on")) && id != "tunerMute") prm->setValueNotifyingHost(1.0f);
                    else if (id.endsWith("Sync")) prm->setValueNotifyingHost(1.0f);
                    else if (id.endsWith("Fb") || id.endsWith("Mix") || id.endsWith("Tone") || id.endsWith("Ratio") || id.endsWith("Q") || id.endsWith("Gain")) prm->setValueNotifyingHost(0.8f);
                }
        for (const int pct : {100, 150, 200}) {
            editor->setUiScale(pct);
            for (const auto& v : pageViews()) {
                set(proc, P::kEqMode, static_cast<float>(v.second));
                go(*editor, v.first);
                tick(*editor);
                writePng(*editor, shots.getChildFile((all ? "on-" : "new-") + nameOf(v) + "-" + juce::String(pct) + ".png"));
            }
        }
    }
}
// 16-ui-tokens, U02: every pair of meaning on the darkest and lightest ground it stands on, measured as sRGB relative
// luminance; with a directory, one sample of each pair is drawn into token-pairs.png.
double luminance(juce::Colour c) {
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.getFloatRed()) + 0.7152 * lin(c.getFloatGreen()) + 0.0722 * lin(c.getFloatBlue());
}
double contrast(juce::Colour a, juce::Colour b) {
    const double x = luminance(a), y = luminance(b);
    return (juce::jmax(x, y) + 0.05) / (juce::jmin(x, y) + 0.05);
}
void tokenPairs(const juce::File& shots) {
    namespace t = buzzrig::tokens;
    struct Pair { const char* name; juce::Colour ink, ground; double least; };
    std::vector<Pair> pairs;
    const auto text = [&](const char* name, juce::Colour ink, juce::Colour ground) { pairs.push_back({name, ink, ground, 4.5}); };
    const auto edge = [&](const char* name, juce::Colour ink, juce::Colour ground) { pairs.push_back({name, ink, ground, 3.0}); };
    const juce::Colour body = t::chassis::boost.top; // the lightest pedal body
    for (const auto& [name, ground] : {std::pair<const char*, juce::Colour>{"stage", t::surface::bgBase}, {"panel", t::surface::bgPanel},
                                       {"button", t::surface::bgPanelElevated}}) {
        juce::ignoreUnused(name);
        text("primary / dark", t::text::primary, ground);
        text("secondary / dark", t::text::secondary, ground);
        text("muted / dark", t::text::muted, ground);
        text("applied value / dark", t::accent::neonCyan, ground);
        text("warning / dark", t::status::warning, ground);
        text("in tune / dark", t::status::inTune, ground);
        edge("clip sign / dark", t::status::clipRed, ground);
        edge("control edge / dark", t::border::control, ground);
        edge("focus ring / dark", t::text::primary, ground);
    }
    text("primary / pedal body", t::text::primary, body);
    text("secondary / pedal body", t::text::secondary, body);
    text("muted on metal / pedal body", t::text::onMetal, body);
    text("applied value / pedal body", t::accent::neonCyan, body);
    edge("control edge / pedal body", t::border::control, body);
    edge("focus ring / pedal body", t::text::primary, body);
    text("dark text / lit button", t::surface::bgBase, t::accent::neonCyan);
    for (const auto* paint : {&t::chassis::graphite, &t::chassis::grit, &t::chassis::od, &t::chassis::dirt, &t::chassis::fuzz,
                              &t::chassis::saw, &t::chassis::boost}) {
        text("name ink / name window", paint->ink, t::surface::bgBase);
        text("muted on metal / body paint", t::text::onMetal, paint->top);
    }

    juce::StringArray low;
    juce::Image sheet(juce::Image::RGB, 460, 22 * static_cast<int>(pairs.size()), true, juce::SoftwareImageType());
    juce::Graphics g(sheet);
    for (size_t i = 0; i < pairs.size(); ++i) {
        const auto& p = pairs[i];
        const double got = contrast(p.ink, p.ground);
        const auto line = juce::String(p.name) + "  " + p.ink.toDisplayString(false) + " on " + p.ground.toDisplayString(false) + "  "
                          + juce::String(got, 2) + " : 1  (least " + juce::String(p.least, 1) + ")";
        std::cout << "      " << line << "\n";
        if (got < p.least) low.add(line);
        const juce::Rectangle<int> row(0, 22 * static_cast<int>(i), 460, 22);
        g.setColour(p.ground);
        g.fillRect(row);
        g.setColour(p.ink);
        g.setFont(t::typography::monoFont(12.0f));
        g.drawText(line, row.reduced(6, 0), juce::Justification::centredLeft);
    }
    check(low.isEmpty(), "TK1 every pair of meaning has its contrast: text 4.5 : 1, edges and signs 3 : 1", low.joinIntoString("; "));
    if (shots != juce::File()) {
        const auto f = shots.getChildFile("token-pairs.png");
        f.deleteFile();
        juce::FileOutputStream out(f);
        juce::PNGImageFormat().writeImageToStream(sheet, out);
    }
}
// 16-ui-settings: every size in the menu, Fit on small and large screens, what a project holds.
void windowSizes() {
    BuzzRigProcessor proc;
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    juce::StringArray items, wrong;
    const auto menu = editor->uiScaleMenu();
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().itemID != 0) items.add(juce::String(it.getItem().itemID));
    const auto values = [&proc] { std::vector<float> v; for (auto* p : proc.getParameters()) v.push_back(p->getValue()); return v; };
    const auto before = values();
    for (const int pct : BuzzRigProcessor::kUiScales) {
        editor->chooseUiScale(pct);
        if (editor->getWidth() != 1140 * pct / 100 || editor->getHeight() != 780 * pct / 100 || proc.getUiScalePercent() != pct)
            wrong.add(juce::String(pct));
    }
    editor->chooseUiScale(0);
    if (proc.getUiScalePercent() != 200) wrong.add("closing the menu changed the size");
    check(items.joinIntoString(" ") == "1 100 110 125 150 175 200" && wrong.isEmpty() && values() == before,
          "UI1 Fit and six sizes: the window takes each, no parameter moves", items.joinIntoString(" ") + " " + wrong.joinIntoString(", "));

    const auto fit = [](int w, int h) { return BuzzRigEditor::fitScale({0, 0, w, h}); };
    check(fit(1280, 775) == 100 && fit(1440, 875) == 100 && fit(1680, 1025) == 110 && fit(1920, 1055) == 125 && fit(2560, 1415) == 150
              && fit(3840, 2135) == 200 && fit(800, 600) == 100,
          "UI2 Fit takes the largest size that leaves room for the bar of the host, never under 100 %",
          juce::String(fit(1280, 775)) + " " + juce::String(fit(1440, 875)) + " " + juce::String(fit(1680, 1025)) + " "
              + juce::String(fit(1920, 1055)) + " " + juce::String(fit(2560, 1415)) + " " + juce::String(fit(3840, 2135)));

    juce::StringArray read;
    for (const int held : {100, 150, 200, 110, 175, 90, 500}) {
        proc.setUiScalePercent(held);
        juce::MemoryBlock state;
        proc.getStateInformation(state);
        BuzzRigProcessor other;
        other.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        read.add(juce::String(other.getUiScalePercent()));
    }
    check(read.joinIntoString(" ") == "100 150 200 110 175 100 200", "UI3 a project keeps its size, an unknown one takes the nearest",
          read.joinIntoString(" "));
}
// 16-ui-brand: one BUZZRIG in the window; the maker's name stays in preset names, files and licences only.
void oneBrand() {
    BuzzRigProcessor proc;
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    juce::StringArray found;
    const std::function<void(juce::Component&)> look = [&](juce::Component& c) {
        juce::StringArray texts;
        if (auto* l = dynamic_cast<juce::Label*>(&c)) texts.add(l->getText());
        if (auto* b = dynamic_cast<juce::Button*>(&c)) texts.add(b->getButtonText());
        if (auto* t = dynamic_cast<juce::TooltipClient*>(&c)) texts.add(t->getTooltip());
        if (auto* box = dynamic_cast<juce::ComboBox*>(&c))
            if (box->getNumItems() != BuzzRigProcessor::getFactoryPresetNames().size()) // a factory program keeps its name
                for (int i = 0; i < box->getNumItems(); ++i) texts.add(box->getItemText(i));
        for (const auto& text : texts)
            if (text.containsIgnoreCase("buzzouter") || text.containsIgnoreCase("buzz outer")) found.addIfNotAlreadyThere(text);
        for (auto* child : c.getChildren()) look(*child);
    };
    for (const int amp : {0, 3}) {
        set(proc, P::kAmpChannel, static_cast<float>(amp));
        for (const auto& v : pageViews()) {
            set(proc, P::kEqMode, static_cast<float>(v.second));
            go(*editor, v.first);
            tick(*editor);
            look(*editor);
        }
    }
    check(found.isEmpty(), "BR1 no text, tip or list of the window says the maker's name again", found.joinIntoString(" | "));
}
void tokenUse() {
    namespace t = buzzrig::tokens;
    BuzzRigProcessor proc;
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    auto* gate = dynamic_cast<juce::Slider*>(byId(*editor, "gateThresh"));
    juce::StringArray unringed; // every list of the window
    const std::function<void(juce::Component&)> lists = [&](juce::Component& c) {
        for (auto* child : c.getChildren()) {
            if (dynamic_cast<juce::ComboBox*>(child) == nullptr) lists(*child);
            else if (!child->hasFocusOutline()) unringed.add(child->getComponentID());
        }
    };
    lists(*editor);
    juce::Label latin, russian;
    latin.setFont(t::typography::displayFont(14.0f));
    russian.setFont(t::typography::displayFont(14.0f));
    latin.setText("Preset 1", juce::dontSendNotification);
    russian.setText(juce::String::fromUTF8("\xd0\x9c\xd0\xbe\xd0\xb9 \xd1\x80\xd0\xb8\xd0\xb3"), juce::dontSendNotification);
    auto& look = editor->getLookAndFeel();
    check(gate != nullptr && look.getLabelFont(latin).getTypefacePtr() == t::typography::typeface(t::typography::Face::displayBold)
              && look.getLabelFont(russian).getTypefacePtr() == t::typography::typeface(t::typography::Face::monoBold),
          "TK2 a name with Cyrillic letters is set in JetBrains Mono, a Latin one stays in Barlow Condensed");

    juce::Component parent, knob;
    parent.setBounds(0, 0, 200, 200);
    buzzrig::FocusRing aroundKnob(0.0f), aroundButton(t::focus::gap);
    parent.addToDesktop(0);
    parent.addAndMakeVisible(knob);
    knob.setBounds(50, 50, 40, 40);
    const auto screen = knob.getScreenBounds();
    const bool placed = aroundKnob.getOutlineBounds(knob) == screen.expanded(2) && aroundButton.getOutlineBounds(knob) == screen.expanded(4);
    juce::Image ring(juce::Image::ARGB, 48, 48, true, juce::SoftwareImageType());
    { juce::Graphics g(ring); aroundButton.drawOutline(g, 48, 48); }
    check(placed && ring.getPixelAt(24, 1) == t::text::primary && ring.getPixelAt(24, 3).getAlpha() == 0 && gate->hasFocusOutline()
              && unringed.isEmpty(),
          "TK3 the focus ring is light, 2 wide, with a gap of 2 around a button and none around a knob; lists and knobs have it",
          unringed.joinIntoString(", "));
    parent.removeFromDesktop();
}
// 16-ui-states: what a module says is what the tract does.
void states(const juce::File& shots) {
    BuzzRigProcessor proc;
    prepare(proc);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    auto* nav = firstOf<Nav>(*editor);
    const char* const switches[] = {P::kWowOn, P::kOctOn, P::kOdOn, P::kDrtOn, P::kGrindOn, P::kFuzzOn, P::kPhsrOn, P::kChrOn,
                                    P::kCompOn, P::kTgOn, P::kDlyOn, P::kRevOn, P::kShimmerOn, P::kShimmerFreeze, P::kTremOn, P::kRdlOn};
    for (const auto* id : switches) set(proc, id, 1.0f);
    const auto wrongAt = [&](bool held) {
        juce::StringArray wrong;
        tick(*editor);
        for (const auto* id : switches) {
            auto* b = dynamic_cast<juce::Button*>(byId(*editor, id));
            if (b == nullptr) { wrong.add(juce::String(id) + " missing"); continue; }
            const bool dark = static_cast<bool>(b->getProperties()["dark"]);
            if (dark != held || b->getDescription().startsWith("SECTION OFF") != held || !b->getToggleState() || b->getTitle().isEmpty())
                wrong.add(juce::String(id) + (dark ? " dark" : " lit") + " '" + b->getTitle() + "'");
        }
        return wrong.joinIntoString(", ");
    };
    const auto before = wrongAt(false);
    for (const auto area : {BuzzRigProcessor::Area::PreFx, BuzzRigProcessor::Area::Pitch, BuzzRigProcessor::Area::Drive,
                            BuzzRigProcessor::Area::Mod})
        proc.setSectionOn(area, false);
    set(proc, P::kPostFxSecOn, 0.0f);
    const auto held = wrongAt(true);
    if (shots != juce::File()) {
        const std::pair<int, const char*> pages[] = {{Nav::Drive, "drive"}, {Nav::Mod, "mod"}, {Nav::PostFx, "postfx"}};
        for (const auto& [tab, name] : pages) {
            nav->onSelectTab(tab);
            tick(*editor);
            writePng(*editor, shots.getChildFile(juce::String("section-off-") + name + ".png"));
        }
    }
    check(before.isEmpty() && held.isEmpty(), "ST1 sixteen footswitches: lit when their section runs; held, they keep the saved "
          "position, go dark, say why, and have a name to be read", before + " / " + held);

    juce::StringArray nameless;
    std::vector<juce::Component*> controls;
    for (const auto& v : pageViews()) {
        set(proc, P::kEqMode, static_cast<float>(v.second));
        go(*editor, v.first);
        controls.clear();
        collectControls(*editor, *editor, controls);
        for (auto* c : controls)
            if (dynamic_cast<juce::Slider*>(c) != nullptr && c->getTitle().isEmpty()) nameless.addIfNotAlreadyThere(c->getComponentID());
    }
    check(nameless.isEmpty(), "ST2 every knob has a name to be read", nameless.joinIntoString(", "));

    auto* doubler = dynamic_cast<juce::Slider*>(byId(*editor, P::kDoublerSprd));
    set(proc, P::kStereoIn, 1.0f);
    tick(*editor);
    check(doubler != nullptr && !doubler->isEnabled() && doubler->getDescription().startsWith("BYPASSED: "),
          "ST3 the Doubler with a stereo input is BYPASSED and says why", doubler == nullptr ? juce::String("missing") : doubler->getDescription());
}
void pages(const juce::File& temp) {
    BuzzRigProcessor proc;
    prepare(proc);
    for (int slot = 2; slot < 6; ++slot) proc.loadBuiltinCab(slot, slot - 2);
    proc.setCurrentProgram(3);
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    const auto views = pageViews();
    const auto show = [&](const std::pair<TabView, int>& v) { set(proc, P::kEqMode, static_cast<float>(v.second)); go(*editor, v.first); };

    {
        juce::StringArray faults, untipped;
        for (const bool on : {false, true}) {
            for (auto* id : {P::kDlySync, P::kTremSync, P::kRdlSync}) set(proc, id, on ? 1.0f : 0.0f);
            for (const auto& v : views) {
                show(v);
                for (const auto& f : scaleFaults(*editor, juce::File(), {})) faults.add(nameOf(v) + " " + f);
                std::vector<juce::Component*> controls;
                collectControls(*editor, *editor, controls);
                for (auto* c : controls) {
                    const auto area = editor->getLocalArea(c, c->getLocalBounds());
                    auto* top = editor->getComponentAt(area.getCentre());
                    if (!editor->getLocalBounds().contains(area) || (c->isEnabled() && top != c && !c->isParentOf(top))) faults.add(nameOf(v) + " not reached: " + c->getComponentID() + " " + area.toString());
                    if (auto* tip = dynamic_cast<juce::TooltipClient*>(c); c->isEnabled() && (tip == nullptr || tip->getTooltip().isEmpty()) && area.getCentreY() > 154
                        && dynamic_cast<EffectCard::Segments*>(c->getParentComponent()) == nullptr) untipped.addIfNotAlreadyThere(nameOf(v) + " " + c->getComponentID());
                }
            }
        }
        for (auto* id : {P::kDlySync, P::kTremSync, P::kRdlSync}) set(proc, id, 0.0f);
        check(faults.isEmpty(), "PG1 at 100, 150 and 200 %, free time and host tempo: nothing lies on anything, every control is reached", faults.joinIntoString("; ").substring(0, 1500));
        check(untipped.isEmpty(), "PG2 every control that can be used has its tip", untipped.joinIntoString("; ").substring(0, 1500));
    }

    { // planned modules (R15): there, named, inactive
        juce::StringArray wrong;
        int seen = 0;
        for (const auto& v : views) {
            show(v);
            const std::function<void(juce::Component&)> look = [&](juce::Component& c) {
                for (auto* child : c.getChildren()) {
                    auto* card = dynamic_cast<EffectCard*>(child);
                    if (card == nullptr) { look(*child); continue; }
                    if (card->getState() != EffectCard::State::NotConnected || !shownUnder(card, editor.get())) continue;
                    ++seen;
                    if (card->isEnabled() || card->stateText() != "PLANNED") wrong.add(card->getComponentID());
                }
            };
            look(*editor);
        }
        check(seen == 7 && wrong.isEmpty(), "PG3 the seven planned modules stand on their pages, inactive", juce::String(seen) + "; " + wrong.joinIntoString("; "));
    }

    { // controls of a page that is not open go on working
        go(*editor, {Nav::Amp, "ampPageMain"});
        set(proc, P::kCompRatio, 8.0f); // the host
        proc.getMidiLearn().set(44, P::kDrtFilter);
        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        midi.addEvent(cc(44, 127), 0);
        buf.clear();
        proc.processBlock(buf, midi);
        proc.performHousekeeping();
        tick(*editor);
        const float filter = get(proc, P::kDrtFilter);
        const auto* ratio = dynamic_cast<juce::Slider*>(byId(*editor, P::kCompRatio));
        const auto* knob = dynamic_cast<juce::Slider*>(byId(*editor, P::kDrtFilter));
        check(std::abs(filter - 10.0f) < 0.01f && ratio != nullptr && std::abs(ratio->getValue() - 8.0) < 0.01 && knob != nullptr && std::abs(knob->getValue() - 10.0) < 0.01,
              "PG4 automation and a learned CC of knobs that are not on screen reach the sound and the knobs", juce::String(filter, 2));
        proc.getMidiLearn().clear();
    }

    { // keys, panels
        juce::StringArray wrong;
        for (const auto& v : views) {
            show(v);
            for (auto* c : juce::KeyboardFocusTraverser().getAllComponents(editor->getChildComponent(0))) if (!shownUnder(c, editor.get())) wrong.addIfNotAlreadyThere(nameOf(v) + " " + c->getComponentID());
        }
        const auto toggle = [&](const char* id) { dynamic_cast<juce::Button*>(byId(*editor, id))->setToggleState(true, juce::sendNotificationSync); tick(*editor); };
        auto* chugPanel = firstOf<buzzrig::ChugAdvPanel>(*editor);
        auto* gatePanel = firstOf<buzzrig::StudioGatePanel>(*editor);
        toggle("chugAdv");
        const bool one = chugPanel->isVisible();
        toggle("gateAdv");
        const bool two = gatePanel->isVisible() && !chugPanel->isVisible();
        const bool closed = editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !gatePanel->isVisible();
        check(wrong.isEmpty() && one && two && closed, "PG5 Tab finds only what is shown, one panel at a time, Escape closes it", wrong.joinIntoString("; ").substring(0, 900));
    }

    { // the settings of the user: "view" was written by the builds with 24-simple
        const auto file = temp.getChildFile("view-settings.json");
        file.replaceWithText("{\"ampCabChoice\": \"keep\", \"view\": \"simple\", \"other\": 7}");
        const auto text = file.loadFileAsString();
        juce::StringArray wrong;
        BuzzRigProcessor a(file), plain;
        prepare(a);
        prepare(plain);
        const auto state = stateOf(a);
        {
            BuzzRigEditor w(a), other(plain);
            w.setVisible(true);
            other.setVisible(true);
            for (const auto& v : views) {
                for (auto* p : {&a, &plain}) set(*p, P::kEqMode, static_cast<float>(v.second));
                go(w, v.first);
                go(other, v.first);
                if (pageLayout(w) != pageLayout(other)) wrong.add(nameOf(v));
            }
            if (byId(w, "viewMode") != nullptr) wrong.add("the switch is there");
        }
        set(a, P::kEqMode, 0.0f);
        const bool untouched = file.loadFileAsString() == text && stateOf(a) == state;
        const bool written = a.saveAmpCabChoiceForNewProjects();
        const auto saved = juce::JSON::parse(file);
        check(wrong.isEmpty() && untouched && written && saved["view"].toString() == "simple" && saved["ampCabChoice"].toString() == "keep" && static_cast<int>(saved["other"]) == 7,
              "PG6 a \"view\" left in the settings file does nothing and stays there, beside the other keys", wrong.joinIntoString("; "));
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 2 && juce::String(argv[1]) == "--page-shots") {
        const juce::ScopedJuceInitialiser_GUI init;
        pageShots(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
        return 0;
    }
    if (argc > 1 && juce::String(argv[1]) == "--pages") { // this section alone
        const juce::ScopedJuceInitialiser_GUI init;
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-pages-" + juce::Uuid().toString());
        dir.createDirectory();
        pages(dir);
        dir.deleteRecursively();
        std::cout << g_pass << " PASS, " << g_fail << " FAIL" << std::endl;
        return g_fail == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String(argv[1]) == "--tokens") { // this section alone; argv[2]: directory for the sheet
        const juce::ScopedJuceInitialiser_GUI init;
        const auto dir = argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File();
        if (argc > 2) dir.createDirectory();
        tokenPairs(dir);
        tokenUse();
        std::cout << g_pass << " PASS, " << g_fail << " FAIL" << std::endl;
        return g_fail == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String(argv[1]) == "--preset-mark") {
        const juce::ScopedJuceInitialiser_GUI init;
        const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-mark-" + juce::Uuid().toString());
        const auto dir = argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File();
        if (argc > 2) dir.createDirectory();
        presetMark(work, dir);
        work.deleteRecursively();
        std::cout << g_pass << " PASS, " << g_fail << " FAIL" << std::endl;
        return g_fail == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String(argv[1]) == "--rig-copy") { // so is this one; argv[2]: directory for PNG snapshots
        const juce::ScopedJuceInitialiser_GUI init;
        const auto dir = argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File();
        if (argc > 2) dir.createDirectory();
        rigCopySafe(dir);
        std::cout << g_pass << " PASS, " << g_fail << " FAIL" << std::endl;
        return g_fail == 0 ? 0 : 1;
    }
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    if (argc > 1) shots.createDirectory();
    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                    .getChildFile("buzzrig16tabs-" + juce::Uuid().toString());
    temp.createDirectory();
    const juce::ScopeGuard removeTemp { [&temp] { temp.deleteRecursively(); } };

    states(shots);
    windowSizes();
    oneBrand();
    tokenPairs(shots);
    tokenUse();

    // ---------------- tabs ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto before = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* nav = firstOf<Nav>(*editor);
        check(nav != nullptr, "T1 navigation bar present");
        if (nav == nullptr) return 1;
        check(nav->getActiveTab() == Nav::Amp, "T1a a new window opens on AMP");

        // R12: the order and the names of the buttons, read from the bar itself
        juce::StringArray labels;
        for (int i = 0; i < Nav::kTabs; ++i) labels.add(Nav::tabLabel(i));
        check(labels.joinIntoString(" ") == "PRE-FX PITCH SYNTH NAM DRIVE MOD AMP EQ CAB IR POST-FX CREATIVE",
              "T1b order and labels of the buttons (R45, R51, R67)", labels.joinIntoString(" "));
        const float wordmarkRight = Nav::kWordmarkX + juce::GlyphArrangement::getStringWidth(Nav::wordmarkFont(), Nav::kWordmark);
        const float keysLeft = static_cast<float>(byId(*editor, P::kBoostOn)->getX()); // 24-lead: BOOST stands where the brand lettering was
        juce::StringArray cut, unclickable;
        float previousRight = wordmarkRight;
        bool ordered = true;
        for (int i = 0; i < Nav::kTabs; ++i) {
            const auto slot = nav->getSlotBounds(i);
            ordered = ordered && slot.getX() >= previousRight;
            previousRight = slot.getRight();
            const float text = juce::GlyphArrangement::getStringWidth(Nav::labelFont(), Nav::tabLabel(i));
            if (text > slot.getWidth() - 4.0f) cut.add(juce::String(Nav::tabLabel(i)) + " " + juce::String(text, 1));
            click(*nav, slot.getCentre());
            if (nav->getActiveTab() != i) unclickable.add(Nav::tabLabel(i));
        }
        check(ordered && previousRight <= keysLeft, "T1c buttons go left to right between the wordmark and BOOST",
              juce::String(wordmarkRight, 1) + " < " + juce::String(nav->getSlotBounds(0).getX(), 1) + " .. "
                  + juce::String(previousRight, 1) + " < " + juce::String(keysLeft, 1));
        juce::StringArray online; // 24-t3k-remove: nothing in the window, seen or hidden, speaks of the online library
        const auto speaksOfIt = [](const juce::String& t) { return t.containsIgnoreCase("t3k") || t.containsIgnoreCase("tone3000") || t.containsIgnoreCase("web pick"); };
        auto walked = std::make_unique<BuzzRigEditor>(proc); // a window of its own: the pages of this one stay on the first
        for (const auto& view : kAllViews) {
            firstOf<Nav>(*walked)->onSelectTab(view.tab);
            if (view.page != nullptr) dynamic_cast<juce::Button*>(byId(*walked, view.page))->onClick();
            tick(*walked);
            std::vector<juce::Component*> parts;
            collectAll(*walked, parts);
            for (auto* c : parts) {
                juce::StringArray said{c->getComponentID(), c->getName(), c->getTitle()};
                if (auto* tip = dynamic_cast<juce::TooltipClient*>(c)) said.add(tip->getTooltip());
                if (auto* b = dynamic_cast<juce::Button*>(c)) said.add(b->getButtonText());
                if (auto* l = dynamic_cast<juce::Label*>(c)) said.add(l->getText());
                if (auto* b = dynamic_cast<juce::ComboBox*>(c)) for (int i = 0; i < b->getNumItems(); ++i) said.add(b->getItemText(i));
                for (const auto& t : said) if (speaksOfIt(t)) online.addIfNotAlreadyThere(t);
            }
        }
        walked.reset();
        for (const auto& tip : buzzrig::tips::kControls) if (speaksOfIt(juce::String(tip.id) + juce::String::fromUTF8(tip.text))) online.add(tip.id);
        for (int i = 0; i < proc.getNumPrograms(); ++i) if (speaksOfIt(proc.getProgramName(i))) online.add(proc.getProgramName(i));
        check(online.isEmpty(), "T1d no control, tip, status or program speaks of TONE3000", online.joinIntoString("; "));
        check(cut.isEmpty(), "T1e every label fits its button", cut.joinIntoString("; "));
        check(unclickable.isEmpty(), "T1f a click on a button opens its tab", unclickable.joinIntoString("; "));

        static const char* kNames[Nav::kTabs] = {"prefx", "pitch", "synth", "nam", "drive", "mod", "amp", "eq", "cab", "ir", "postfx", "creative"};
        juce::StringArray overlaps, outside;
        std::vector<int> controls;
        std::vector<juce::StringArray> ids;
        int learnShown = 0; // 23-autogain: LEARN and its target are top-bar controls, on every tab
        auto inspect = [&](int tab, const juce::String& name, const std::vector<juce::Component*>& list) {
            for (size_t i = 0; i < list.size(); ++i) {
                const auto a = editor->getLocalArea(list[i], list[i]->getLocalBounds());
                if (!editor->getLocalBounds().contains(a)) outside.add(name + " " + a.toString());
                for (size_t j = i + 1; j < list.size(); ++j) {
                    const auto b = editor->getLocalArea(list[j], list[j]->getLocalBounds());
                    const auto x = a.getIntersection(b);
                    // EQ: the three "IN" switches of a console share the section parameter but never the pane
                    if (x.getWidth() > 3 && x.getHeight() > 3)
                        overlaps.addIfNotAlreadyThere(name + " " + a.toString() + " / " + b.toString());
                }
            }
            if (argc > 1) { tick(*editor); writePng(*editor, shots.getChildFile(juce::String(tab).paddedLeft('0', 2) + "-" + name + ".png")); }
        };
        juce::StringArray everywhere; // every control seen on any tab, EQ pane, page or overlay
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            nav->onSelectTab(tab);
            std::vector<juce::Component*> list;
            collectControls(*editor, *editor, list);
            controls.push_back(static_cast<int>(list.size()));
            ids.emplace_back();
            shownIds(*editor, ids.back());
            everywhere.addArray(ids.back());
            for (auto* id : {"inputLearn", "inputLearnTarget"})
                for (auto* c : list)
                    if (c->getComponentID() == id) ++learnShown;
            inspect(tab, kNames[tab], list);
            if (tab == Nav::PostFx) { // 23-tremolo: second page inside POST-FX
                auto* second = dynamic_cast<juce::Button*>(byId(*editor, "postFxPageMod"));
                auto* first = dynamic_cast<juce::Button*>(byId(*editor, "postFxPageTime"));
                check(first != nullptr && second != nullptr, "T1g POST-FX page buttons");
                if (first == nullptr || second == nullptr) continue;
                second->onClick();
                std::vector<juce::Component*> page2;
                collectControls(*editor, *editor, page2);
                shownIds(*editor, everywhere);
                inspect(tab, "postfx2", page2);
                auto* third = dynamic_cast<juce::Button*>(byId(*editor, "postFxPageHold")); // 25-freeze
                check(third != nullptr, "T1i POST-FX page 3: CHORD HOLD");
                if (third != nullptr) {
                    third->onClick();
                    std::vector<juce::Component*> page3;
                    collectControls(*editor, *editor, page3);
                    shownIds(*editor, everywhere);
                    inspect(tab, "postfx3", page3);
                }
                first->onClick();
            }
            for (const auto& more : kMorePages) { // 16-ui-tract: second pages of DRIVE, AMP, CAB and EQ
                if (more.tab != tab) continue;
                auto* second = dynamic_cast<juce::Button*>(byId(*editor, more.second));
                auto* first = dynamic_cast<juce::Button*>(byId(*editor, more.first));
                check(first != nullptr && second != nullptr, juce::String("T1h page buttons of ") + Nav::tabLabel(tab));
                if (first == nullptr || second == nullptr) continue;
                second->onClick();
                std::vector<juce::Component*> page2;
                collectControls(*editor, *editor, page2);
                shownIds(*editor, everywhere);
                inspect(tab, juce::String(kNames[tab]) + "2", page2);
                first->onClick();
            }
        }
        // the two new tabs: knob titles and readouts clear of each other (geometry of labels, not only of controls)
        juce::StringArray clash;
        for (int tab : {(int) Nav::Pitch, (int) Nav::Mod}) {
            nav->onSelectTab(tab);
            tick(*editor);
            std::vector<juce::Label*> text;
            std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
                for (auto* child : c.getChildren()) {
                    if (!child->isVisible() || child == nav) continue;
                    if (auto* l = dynamic_cast<juce::Label*>(child)) {
                        if (editor->getLocalArea(l, l->getLocalBounds()).getY() > 154) text.push_back(l); // below the top bar
                    } else walk(*child);
                }
            };
            walk(*editor);
            for (size_t i = 0; i < text.size(); ++i)
                for (size_t j = i + 1; j < text.size(); ++j)
                    if (editor->getLocalArea(text[i], text[i]->getLocalBounds())
                            .intersects(editor->getLocalArea(text[j], text[j]->getLocalBounds())))
                        clash.add(juce::String(Nav::tabLabel(tab)) + " " + text[i]->getText() + " / " + text[j]->getText());
        }
        check(clash.isEmpty(), "T3c PITCH and MOD: knob titles and readouts do not overlap", clash.joinIntoString("; "));
        check(outside.isEmpty(), "T2 every visible control is inside the window", outside.joinIntoString("; "));
        check(overlaps.isEmpty(), "T3 visible controls do not overlap", overlaps.joinIntoString("; "));
        auto* learnPanel = byId(*editor, "inputLearnPanel");
        check(learnShown == 2 * Nav::kTabs && learnPanel != nullptr && !learnPanel->isVisible(),
              "T3b LEARN and its target are on all eleven tabs; the LEARN panel is hidden when idle", juce::String(learnShown));
        // SYNTH (16-ui-synth): 8 knobs; 5 + 3 + 2 + 2 switch buttons and BYPASS. What is left is on every tab.
        nav->onSelectTab(Nav::Synth);
        std::vector<juce::Component*> onSynthCard;
        if (auto* synth = byId(*editor, "card.synth")) collectControls(*synth, *synth, onSynthCard);
        const int bare = controls[Nav::Synth] - static_cast<int>(onSynthCard.size());
        // CREATIVE (16-ui-creative): Glitch 8 knobs and fields, 1 list, 5 buttons; Radio 4 knobs, 8 buttons;
        // Multivoicer 2 knobs, 2 lists, 13 buttons (four of them switch the voices)
        check(onSynthCard.size() == 21 && controls[Nav::Creative] == bare + 14 + 12 + 17 + 2 && controls[Nav::PreFx] == bare + 21 && controls[Nav::Drive] > bare + 15,
              "T4 SYNTH adds the 21 of its card; CREATIVE adds the 43 of its three cards and two page buttons; PRE-FX adds its section switch, the compressor and the Trance Gate; DRIVE has its pedals",
              juce::String(bare) + " / " + juce::String(controls[Nav::PreFx]) + " / " + juce::String(controls[Nav::Creative])
                  + " / " + juce::String(controls[Nav::Drive]));

        // every effect's controls are on its own tab and on no other
        const std::vector<std::pair<int, std::vector<const char*>>> home = {
            {Nav::PreFx, {"secPreFx", P::kCompOn, P::kCompMode, P::kCompThresh, P::kCompRatio, P::kCompAttack,
                          P::kCompRelease, P::kCompMix, P::kCompMakeup, "tgStepEditor", P::kTgOn, P::kTgSteps, P::kTgRate,
                          P::kTgTrigger, P::kTgAttack, P::kTgRelease, P::kTgSwing, P::kTgMix, P::kTgThresh}},
            {Nav::Pitch, {"secPitch", P::kWowPedal, P::kWowMode, P::kWowMix, P::kWowOn, P::kOct1, P::kOct2, P::kOctDry, P::kOctOn, P::kSubLevel, P::kAirMix}},
            {Nav::Drive, {"secDrive", P::kOdOn, P::kOdDrive, P::kDrtOn, P::kDrtDist, P::kGrindOn, P::kFuzzOn}},
            {Nav::Nam, {"pedalNamOn", "pedalNamIn"}},
            {Nav::Mod, {"secMod", P::kPhsrOn, P::kPhsrRate, P::kPhsrDepth, P::kPhsrFb, P::kPhsrMix,
                        P::kFlangerOn, P::kFlangerRate, P::kFlangerDepth, P::kFlangerFeedback, P::kFlangerMix,
                        P::kChrOn, P::kChrRate, P::kChrDepth, P::kChrFb, P::kChrMix, P::kPreEqOn, P::kPreEqFreq[0], P::kPreEqQ[1], P::kPreEqGain[2]}},
            {Nav::Amp, {P::kAmpGain, P::kAmpOutput, "ampLoadFile"}},
            {Nav::Eq, {P::kEqMode, P::kDoublerLayout}},
            {Nav::Cab, {P::kCabAOn, P::kCabBOn, P::kCabALevel}},
            {Nav::PostFx, {P::kDlyOn, P::kRevOn, P::kShimmerOn, "postFxPageTime"}},
            {Nav::Creative, {P::kRadioLowCut, P::kRadioHighCut, P::kRadioDrive, P::kRadioMix, P::kRadioMono, P::kRadioBypass}},
        };
        juce::StringArray misplaced;
        for (const auto& [tab, list] : home)
            for (auto* id : list)
                for (int other = 0; other < Nav::kTabs; ++other)
                    if (ids[static_cast<size_t>(other)].contains(id) != (other == tab))
                        misplaced.add(juce::String(id) + " @ " + Nav::tabLabel(other));
        check(misplaced.isEmpty(), "T4b the controls of each effect are on its tab only", misplaced.joinIntoString("; "));

        // status strip: the readout follows the tab
        auto* strip = firstOf<buzzrig::StatusStrip>(*editor);
        auto readout = [&](int tab) { nav->onSelectTab(tab); return strip != nullptr ? strip->cell(2) : juce::String(); };
        set(proc, P::kWowOn, 1.0f);
        set(proc, P::kPhsrOn, 1.0f);
        check(readout(Nav::Pitch) == "PITCH 1x" && readout(Nav::Mod) == "MOD 1x" && readout(Nav::PreFx) == "-",
              "T4c oversampling readout of PITCH, MOD and PRE-FX", readout(Nav::Pitch) + " / " + readout(Nav::Mod) + " / " + readout(Nav::PreFx));
        set(proc, P::kWowOn, 0.0f);
        set(proc, P::kPhsrOn, 0.0f);
        proc.performHousekeeping();
        check(stateOf(proc) == before, "T5 opening the editor and visiting all tabs leaves the state byte-identical");
        check(!textOf(before).contains("uiScale") && !textOf(before).contains("MIDI_LEARN"),
              "T6 a state without MIDI Learn or scaling carries no new data");

        for (auto* id : {"gateAdv", "chugAdv", "boostSet"}) { // overlay panels (one at a time)
            auto* open = dynamic_cast<juce::Button*>(byId(*editor, id));
            check(open != nullptr, juce::String("T ") + id + " button");
            if (open == nullptr) continue;
            open->setToggleState(true, juce::dontSendNotification);
            open->onClick();
            shownIds(*editor, everywhere);
            if (argc > 1) writePng(*editor, shots.getChildFile(juce::String(id) + ".png"));
            open->setToggleState(false, juce::dontSendNotification);
            open->onClick();
        }

        // every automatable parameter has a control somewhere
        nav->onSelectTab(Nav::Eq);
        for (int mode = 0; mode < 4; ++mode) {
            set(proc, P::kEqMode, static_cast<float>(mode));
            tick(*editor);
            shownIds(*editor, everywhere);
            if (argc > 1) writePng(*editor, shots.getChildFile("eq-mode" + juce::String(mode) + ".png"));
        }
        set(proc, P::kAmpChannel, 0.0f); // BRIGHT exists on the first channel only
        nav->onSelectTab(Nav::Amp);
        tick(*editor);
        shownIds(*editor, everywhere);
        // The 32 step levels are drawn by one component. A step counts as having a control only if painting that step
        // on PRE-FX changes exactly its own parameter.
        {
            nav->onSelectTab(Nav::PreFx);
            auto* steps = dynamic_cast<buzzrig::TranceGateSteps*>(byId(*editor, "tgStepEditor"));
            const auto untouched = stateOf(proc);
            juce::StringArray wrong;
            auto values = [&] {
                std::vector<float> v;
                for (auto* prm : proc.getParameters()) v.push_back(prm->getValue());
                return v;
            };
            const float length = proc.getAPVTS().getParameter(P::kTgSteps)->getValue();
            for (int pattern : {16, 32}) {
                set(proc, P::kTgSteps, pattern == 32 ? 1.0f : 0.0f);
                tick(*editor);
                for (int i = 0; steps != nullptr && i < pattern; ++i) {
                    auto* own = proc.getAPVTS().getParameter(P::kTgStep[i]);
                    const float was = own->getValue();
                    const auto track = steps->trackBounds(i);
                    const float to = was > 0.5f ? 0.1f : 0.9f;
                    const auto before2 = values();
                    click(*steps, {track.getCentreX(), track.getBottom() - to * track.getHeight()});
                    steps->mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), track.getCentre(), {},
                                                    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, steps, steps, juce::Time::getCurrentTime(),
                                                    track.getCentre(), juce::Time::getCurrentTime(), 1, false));
                    const auto after = values();
                    int changed = 0;
                    bool onlyOwn = true;
                    for (int k = 0; k < static_cast<int>(after.size()); ++k)
                        if (after[static_cast<size_t>(k)] != before2[static_cast<size_t>(k)]) {
                            ++changed;
                            onlyOwn = onlyOwn && proc.getParameters()[k] == own;
                        }
                    if (changed == 1 && onlyOwn && std::abs(own->getValue() - to) < 0.1f) everywhere.addIfNotAlreadyThere(P::kTgStep[i]);
                    else wrong.add(juce::String(pattern) + "/" + juce::String(i + 1));
                    own->setValueNotifyingHost(was);
                }
            }
            proc.getAPVTS().getParameter(P::kTgSteps)->setValueNotifyingHost(length);
            tick(*editor);
            check(steps != nullptr && wrong.isEmpty() && stateOf(proc) == untouched,
                  "T6c painting step N of the Trance Gate changes exactly tgStepNN (16 and 32 steps)", wrong.joinIntoString(" "));
        }
        // switched without a control of their own ID: sections by the bar and their buttons (B1, B2), Amp/Cab link by the bottom rig switcher
        everywhere.addArray(juce::StringArray{P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kPitchSecOn, P::kPreFxSecOn, P::kAmpSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kAmpCabLink});
        juce::StringArray orphan;
        for (auto* prm : proc.getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(prm))
                if (!everywhere.contains(withId->paramID)) orphan.add(withId->paramID);
        // Sub Mix has no knob at 0 % on purpose (R10, 04-sub-remove); SV3 and SV4 check that it appears when used.
        // NAM pedals 2..4 (05-nam-pedal-chain) get theirs with the NAM tab: 16-ui-nam takes these lines out.
        // The Multivoicer has the switch of each voice; the other fields get theirs with 16-ui-pitch. mv_voices does nothing: the voices have switches.
        juce::StringArray without{P::kChugAdvSubMix, P::kMvVoices};
        for (size_t k = 1; k < P::kPedalNam.size(); ++k) without.addArray(juce::StringArray{P::kPedalNam[k].on, P::kPedalNam[k].in, P::kPedalNam[k].out});
        for (const auto& p2 : buzzrig::card::multivoicerVoicesDesc().params)
            if (p2.kind != buzzrig::card::ParamKind::Bool) without.add(P::kMvPrefix + juce::String(p2.id));
        check(orphan == without, "T6b every parameter but the unused Sub Mix and VOICES, NAM pedals 2..4 and the settings of the voices has a control",
              orphan.joinIntoString(" "));

        set(proc, P::kKgOn, 1.0f);
        nav->onSelectTab(Nav::Drive);
        { // 07-drive-chain: each of the five pedals has its own switch, and only that
            juce::StringArray faults;
            const char* pedals[] = {P::kGrindOn, P::kOdOn, P::kDrtOn, P::kFuzzOn, P::kHm2On};
            for (auto* id : pedals) {
                auto* button = dynamic_cast<juce::Button*>(byId(*editor, id));
                if (button == nullptr) { faults.add(juce::String(id) + " has no switch"); continue; }
                for (int turn = 0; turn < 2; ++turn) {
                    std::vector<float> was;
                    for (auto* other : pedals) was.push_back(get(proc, other));
                    button->setToggleState(!button->getToggleState(), juce::sendNotificationSync);
                    for (size_t k = 0; k < std::size(pedals); ++k)
                        if ((get(proc, pedals[k]) != was[k]) != (juce::String(pedals[k]) == juce::String(id))) faults.add(juce::String(id) + " / " + pedals[k]);
                }
            }
            check(faults.isEmpty(), "T7 five DRIVE switches, each moves its own pedal only", faults.joinIntoString("; "));
            check(byId(*editor, "driveLayout") == nullptr && byId(*editor, "driveSel") == nullptr, "T8 the lists of the layout and of the pedal are gone");
        }
        for (auto* id : {P::kGrindMode, P::kFuzzMode, P::kShimmerPitch, P::kDoublerLayout})
            check(byId(*editor, id) != nullptr, juce::String("T9 selector for ") + id);
    }

    // ---------------- section switches from every tab that they cover ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* nav = firstOf<Nav>(*editor);
        const std::vector<std::pair<int, const char*>> section = {
            {Nav::PreFx, P::kSecPreFxOn}, {Nav::Pitch, P::kSecPitchOn}, {Nav::Drive, P::kSecDriveOn}, {Nav::Mod, P::kSecModOn},
            {Nav::Amp, P::kAmpSecOn}, {Nav::Eq, P::kEqSecOn}, {Nav::Cab, P::kCabSecOn}, {Nav::PostFx, P::kPostFxSecOn}};
        const char* all[] = {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kPitchSecOn, P::kPreFxSecOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn};
        juce::StringArray wrong;
        for (const auto& [tab, id] : section) {
            for (const bool right : {true, false}) { // right click on the button, or a click on its bypass dot
                std::vector<float> was;
                for (auto* a : all) was.push_back(get(proc, a));
                const auto slot = nav->getSlotBounds(tab);
                click(*nav, right ? slot.getCentre() : juce::Point<float>(slot.getRight() - 8.0f, slot.getY() + 10.0f), right);
                for (size_t k = 0; k < std::size(all); ++k)
                    if ((get(proc, all[k]) != was[k]) != (juce::String(all[k]) == id))
                        wrong.add(juce::String(Nav::tabLabel(tab)) + " changes " + all[k]);
                tick(*editor);
                for (const auto& [other, otherId] : section)
                    if (nav->isSectionEnabled(other) != (get(proc, otherId) >= 0.5f))
                        wrong.add(juce::String("dot of ") + Nav::tabLabel(other));
            }
        }
        for (int tab : {(int) Nav::Synth, (int) Nav::Creative}) {
            const auto was = stateOf(proc);
            click(*nav, nav->getSlotBounds(tab).getCentre(), true);
            if (stateOf(proc) != was || nav->getActiveTab() != tab) wrong.add(juce::String(Nav::tabLabel(tab)) + " has a switch");
        }
        if (argc > 1) { // both shared flags off: slash and dot on PRE-FX, PITCH, DRIVE, MOD
            set(proc, P::kPitchSecOn, 0.0f);
            set(proc, P::kPreFxSecOn, 0.0f);
            nav->onSelectTab(Nav::Mod);
            tick(*editor);
            writePng(*editor, shots.getChildFile("sections-off.png"));
            set(proc, P::kPitchSecOn, 1.0f);
            set(proc, P::kPreFxSecOn, 1.0f);
            tick(*editor);
        }
        check(wrong.isEmpty(), "B1 every button of the bar switches exactly its section and shows it", wrong.joinIntoString("; "));

        const struct { int tab; const char* button; const char* own; const char* shared; int siblingTab; const char* label; } four[] = {
            {Nav::PreFx, "secPreFx", P::kSecPreFxOn, P::kPitchSecOn, Nav::Pitch, "PRE-FX"},
            {Nav::Pitch, "secPitch", P::kSecPitchOn, P::kPitchSecOn, Nav::PreFx, "PITCH"},
            {Nav::Drive, "secDrive", P::kSecDriveOn, P::kPreFxSecOn, Nav::Mod, "DRIVE"},
            {Nav::Mod, "secMod", P::kSecModOn, P::kPreFxSecOn, Nav::Drive, "MOD"}};
        for (const auto& s : four) {
            auto* b = dynamic_cast<juce::Button*>(byId(*editor, s.button));
            const juce::String name = juce::String("B2 ") + s.button;
            check(b != nullptr, name + " exists");
            if (b == nullptr) continue;
            nav->onSelectTab(s.tab);
            const bool shown = shownUnder(b, editor.get()) && b->getButtonText() == s.label && b->getToggleState();
            b->setToggleState(false, juce::sendNotificationSync);
            tick(*editor);
            const bool off = get(proc, s.own) < 0.5f && get(proc, s.shared) >= 0.5f && !nav->isSectionEnabled(s.tab) && nav->isSectionEnabled(s.siblingTab);
            b->setToggleState(true, juce::sendNotificationSync);
            check(shown && off && get(proc, s.own) >= 0.5f, name + " switches its own section and says which",
                  juce::String(shown ? "" : "not shown ") + (off ? "" : "not off ") + b->getButtonText());
            // the shared switch of an old project or its automation
            set(proc, s.shared, 0.0f);
            tick(*editor);
            // R96: the window draws no PAIR OFF; the button simply shows that the section does not run
            const bool pairOff = !b->getToggleState() && b->getButtonText() == s.label
                              && !nav->isSectionEnabled(s.tab) && !nav->isSectionEnabled(s.siblingTab);
            if (argc > 1) writePng(*editor, shots.getChildFile(juce::String("pair-off-") + s.button + ".png"));
            b->setToggleState(true, juce::sendNotificationSync);
            tick(*editor);
            check(pairOff && b->getToggleState() && b->getButtonText() == s.label && nav->isSectionEnabled(s.tab) && !nav->isSectionEnabled(s.siblingTab),
                  name + " held by the shared switch: unlit, no PAIR OFF; a click turns on this section only");
            click(*nav, nav->getSlotBounds(s.siblingTab).getCentre(), true);
            tick(*editor);
            check(nav->isSectionEnabled(s.tab) && nav->isSectionEnabled(s.siblingTab), name + " and the bar brings the other one back");
        }
    }

    // ---------------- 16-amp-glass: the amp page in the window ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        auto* nav = firstOf<Nav>(*editor);
        auto* page = firstOf<buzzrig::GlassAmpPage>(*editor);
        const auto button = [&](const char* id) { dynamic_cast<juce::Button&>(*byId(*editor, id)).onClick(); };
        juce::StringArray wrong;
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            nav->onSelectTab(tab);
            if (page->isVisible() != (tab == Nav::Amp)) wrong.add(Nav::tabLabel(tab));
        }
        nav->onSelectTab(Nav::Amp);
        button("ampPageMore");
        if (page->isVisible()) wrong.add("page 2");
        button("ampPageMain");
        if (!page->isVisible()) wrong.add("back on page 1");
        check(wrong.isEmpty(), "GA1 the amp picture is there on page 1 of AMP only", wrong.joinIntoString("; "));

        wrong.clear();
        for (const bool reopened : {false, true}) {
            for (int amp = 0; amp < 4; ++amp)
                for (const float on : {0.0f, 1.0f}) {
                    if (reopened) editor.reset();
                    set(proc, P::kAmpChannel, static_cast<float>(amp));
                    set(proc, "ampSecOn", on);
                    if (reopened) {
                        editor = std::make_unique<BuzzRigEditor>(proc);
                        editor->setVisible(true);
                    } else
                        tick(*editor);
                    page = firstOf<buzzrig::GlassAmpPage>(*editor);
                    nav = firstOf<Nav>(*editor);
                    if (page->getAmp() != amp || page->getOnAmount() != on || byId(*editor, P::kAmpBright)->isVisible() != (amp == 0))
                        wrong.add(juce::String(amp) + (on > 0 ? " on" : " off") + (reopened ? " reopened" : ""));
                }
        }
        check(wrong.isEmpty(), "GA2 automation of the channel and of AMP on / off reaches the open window; a new window opens like that",
              wrong.joinIntoString("; "));

        // a typed value: the box lies over the value of the knob and goes away afterwards
        auto* knob = dynamic_cast<buzzrig::GlassKnob*>(byId(*editor, P::kAmpGain));
        const auto typed = [&](const juce::String& text, const juce::KeyPress& key) {
            knob->onTypeValue();
            auto* box = firstOf<juce::TextEditor>(*knob->getParentComponent());
            if (box == nullptr) return juce::Rectangle<int>();
            const auto at = knob->getLocalArea(box->getParentComponent(), box->getParentComponent()->getLocalBounds());
            box->setText(text, false);
            box->keyPressed(key);
            for (int i = 0; i < 20 && firstOf<juce::TextEditor>(*knob->getParentComponent()) != nullptr; ++i) // the key arrives as a message
                CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, false);
            return at;
        };
        const auto at = typed("7.3", juce::KeyPress(juce::KeyPress::returnKey));
        const float value = proc.getAPVTS().getRawParameterValue(P::kAmpGain)->load();
        typed("2", juce::KeyPress(juce::KeyPress::escapeKey));
        check(at == buzzrig::GlassKnob::valueArea() && std::abs(value - 7.3f) < 0.01f && knob->valueText() == "7.3"
                  && std::abs(proc.getAPVTS().getRawParameterValue(P::kAmpGain)->load() - value) < 1.0e-6f,
              "GA3 a value typed over the knob: Enter takes it, Esc does not", at.toString() + " " + knob->valueText());
        int menus = 0;
        const auto menu = knob->onContextMenu;
        knob->onContextMenu = [&] { ++menus; };
        click(*knob, {44.0f, 66.0f}, true);
        check(menu != nullptr && menus == 1 && std::abs(proc.getAPVTS().getRawParameterValue(P::kAmpGain)->load() - value) < 1.0e-6f,
              "GA4 a right click on a knob asks for the menu and does not turn it");
        knob->onContextMenu = menu;

        // two windows with different amps
        BuzzRigProcessor other;
        prepare(other);
        set(other, P::kAmpChannel, 1.0f);
        set(proc, P::kAmpChannel, 3.0f);
        {
            BuzzRigEditor second(other);
            second.setVisible(true);
            tick(second);
            tick(*editor);
            check(firstOf<buzzrig::GlassAmpPage>(second)->getAmp() == 1 && page->getAmp() == 3, "GA5 two windows show their own amps");
        }
        const auto after = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        check(after.isValid() && page->pictureBytes() <= size_t{2} * 2280 * 1176 * 4, "GA6 the first window draws after the second is closed",
              juce::String(static_cast<int>(page->pictureBytes() / 1024)) + " KB");

        // the head on CAB: the same amp and state, a click opens AMP
        nav->onSelectTab(Nav::Cab);
        auto* stack = firstOf<buzzrig::DualSpeakerStack>(*editor);
        const auto snapshot = [&] { tick(*editor); return stack->createComponentSnapshot(stack->getLocalBounds(), true, 1.0f); };
        const juce::Rectangle<int> head(12, 4, 526, 151);
        const auto lit = snapshot();
        set(proc, "ampSecOn", 0.0f);
        const auto dark = snapshot();
        set(proc, P::kAmpChannel, 0.0f);
        const auto clean = snapshot();
        int inside = 0, outside = 0, change = 0;
        for (int y = 0; y < lit.getHeight(); ++y)
            for (int x = 0; x < lit.getWidth(); ++x) {
                if (lit.getPixelAt(x, y) != dark.getPixelAt(x, y)) ++(head.contains(x, y) ? inside : outside);
                if (clean.getPixelAt(x, y) != dark.getPixelAt(x, y)) ++(head.contains(x, y) ? change : outside);
            }
        check(inside > 5000 && change > 5000 && outside == 0, "GA7 the head on CAB follows the amp and its switch, nothing else moves",
              juce::String(inside) + " " + juce::String(change) + " " + juce::String(outside));
        click(*stack, {20.0f, 20.0f}); // beside the picture, inside the old area
        check(nav->getActiveTab() == Nav::Amp, "GA8 a click in the area of the head opens AMP");
    }

    // ---------------- 16-ui-tract: the working controls stay where they were ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        auto* nav = firstOf<Nav>(*editor);
        // Hashes of pageLayout() printed by the build before 16-ui-tract. AMP: from 16-amp-glass, which moved its knobs and BRIGHT
        // and draws the titles of the knobs without labels. DRIVE, AMP and CAB: from 24-t3k-remove, which took their TONE3000 buttons away;
        // DRIVE again from 07-drive-chain: the same text without the five lines of the two lists.
        struct Page { const char* name; int tab; const char* param; float value; int count; juce::int64 hash; };
        const Page pages[] = {
            {"prefx", Nav::PreFx, nullptr, 0.0f, 112, 4902883186545088961LL}, // 16-ui-nav: the Studio Gate strip stands here (R52)
            {"pitch", Nav::Pitch, nullptr, 0.0f, 35, -2649933241336747040LL}, // 16-ui-pedal: OCT on the compact body (R73, R87)
            {"drive", Nav::Drive, nullptr, 0.0f, 101, -1524274730053111755LL}, // 16-ui-nav: the Pedal NAM has its own tab (R51)
            {"mod", Nav::Mod, nullptr, 0.0f, 57, 3204438262519946742LL},
            {"amp", Nav::Amp, P::kAmpChannel, 0.0f, 40, 7366611146785690944LL},
            {"amp-buzz", Nav::Amp, P::kAmpChannel, 3.0f, 37, -794206847305785951LL}, // 16-ui-brand: the caption names the BUZZ engine
            {"eq0", Nav::Eq, P::kEqMode, 0.0f, 71, 7370288726898742156LL},
            {"eq1", Nav::Eq, P::kEqMode, 1.0f, 63, 5433173866746369898LL},
            {"eq2", Nav::Eq, P::kEqMode, 2.0f, 94, 4311886726427925985LL},
            {"eq3", Nav::Eq, P::kEqMode, 3.0f, 49, -2629272748081339215LL},
            {"cab", Nav::Cab, nullptr, 0.0f, 116, 661864383738493608LL}, // 11-cab-dynamics adds the linked knob
            {"postfx", Nav::PostFx, nullptr, 0.0f, 125, -5278019203575593184LL},
            {"postfx2", Nav::PostFx, nullptr, 0.0f, 69, 7751309589892131170LL},
        };
        juce::StringArray moved;
        for (const auto& page : pages) {
            if (page.param != nullptr) set(proc, page.param, page.value);
            nav->onSelectTab(page.tab);
            if (juce::String(page.name) == "postfx2") editor->showPostFxPage(1);
            tick(*editor);
            // 24-sections gave four buttons in the same places a parameter of their own: read as the shared one, the hashes hold.
            const auto text = pageLayout(*editor)
                .replace(juce::String("learn ") + P::kSecPreFxOn, juce::String("learn ") + P::kPitchSecOn)
                .replace(juce::String("learn ") + P::kSecPitchOn, juce::String("learn ") + P::kPitchSecOn)
                .replace(juce::String("learn ") + P::kSecDriveOn, juce::String("learn ") + P::kPreFxSecOn)
                .replace(juce::String("learn ") + P::kSecModOn, juce::String("learn ") + P::kPreFxSecOn)
                .replace("BUILT-IN AMP CLEAN ENGINE", "BUILT-IN CLEAN ENGINE"); // 24-names: the caption only, same place
            const int count = juce::StringArray::fromLines(text).size();
            if (count != page.count || text.hashCode64() != page.hash)
                moved.add(juce::String(page.name) + " " + juce::String(count) + " " + juce::String(text.hashCode64()));
            if (shots != juce::File()) {
                shots.getChildFile(juce::String("layout-") + page.name + ".txt").replaceWithText(text);
                writePng(*editor, shots.getChildFile(juce::String("p1-") + page.name + ".png"));
            }
            editor->showPostFxPage(0);
        }
        check(moved.isEmpty(), "U1 page 1: working controls keep bounds, hit test, focus order and MIDI Learn targets",
              moved.joinIntoString("; "));
    }

    // ---------------- 16-ui-tract: planned modules of the sound path ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto untouched = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        auto* nav = firstOf<Nav>(*editor);
        const auto cards = tractCards();
        auto button = [&](const char* id) { return dynamic_cast<juce::Button*>(byId(*editor, id)); };
        auto open = [&](int tab, const char* page) {
            nav->onSelectTab(tab);
            if (page != nullptr)
                if (auto* b = button(page)) b->onClick();
        };
        auto close = [&] {
            for (const auto& more : kMorePages)
                if (auto* b = button(more.first)) b->onClick();
            if (auto* b = button("postFxPageTime")) b->onClick();
        };

        // every place a user can look at: each tab, and the second page where there is one
        std::vector<std::pair<int, const char*>> places;
        for (int tab = 0; tab < Nav::kTabs; ++tab) places.push_back({tab, tab == Nav::Ir ? "cabPageMore" : nullptr}); // IR keeps its last page
        for (const auto& more : kMorePages) places.push_back({more.tab, more.second});
        places.push_back({Nav::PostFx, "postFxPageMod"});
        places.push_back({Nav::PostFx, "postFxPageHold"});

        juce::StringArray wrong;
        for (const auto& c : cards) {
            int seen = 0, right = 0;
            for (const auto& [tab, page] : places) {
                close();
                open(tab, page);
                auto* card = byId(*editor, c.id);
                if (card == nullptr || !shownUnder(card, editor.get())) continue;
                ++seen;
                // a tab without pages is its only place; with pages, nullptr is page 1
                if (tab == c.tab && juce::String(page) == juce::String(c.page)) ++right;
            }
            if (seen != 1 || right != 1) wrong.add(c.id + " seen " + juce::String(seen));
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, c.id));
            if (card == nullptr) { wrong.add(c.id + " missing"); continue; }
            if ((card->getState() == EffectCard::State::NotConnected) == c.connected) wrong.add(c.id + " state " + card->stateText());
            const auto box = card->getBox();
            if (box != c.box) wrong.add(c.id + " box " + box.toString());
        }
        check(wrong.isEmpty() && cards.size() == 18, "V1 eighteen modules, each shown in exactly one place; only SUB, AIR, FLANGER, PRE-EQ, HM-2, the IR slots, ALIGN, the IR ball, CHORD HOLD, GRAIN CLOUD and BITCRUSHER are connected",
              wrong.joinIntoString("; "));

        juce::StringArray data, layout;
        int total = 0;
        for (const auto& c : cards) {
            close();
            open(c.tab, c.page);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, c.id));
            if (card == nullptr) continue;
            total += static_cast<int>(c.controls.size());
            if (card->spec().controls.size() != c.controls.size())
                data.add(c.id + " has " + juce::String(static_cast<int>(card->spec().controls.size())));
            for (const auto& [id, expected] : c.controls) {
                auto* k = card->control(id);
                if (k == nullptr) { data.add(c.id + "." + id + " missing"); continue; }
                if (signature(k) != expected) data.add(c.id + "." + id + " is " + signature(k));
            }
            layoutFaults(*card, c.id, layout);
        }
        check(data.isEmpty(), "V2 ids, kinds, texts, ranges and defaults are those of the task cards and DSP headers",
              juce::String(total) + " controls " + data.joinIntoString("; "));
        check(layout.isEmpty(), "V3 captions whole, nothing overlaps or leaves its card", layout.joinIntoString("; "));

        // the EQ position selector: page 1 of EQ, under all four consoles
        auto* stub = byId(*editor, "eqPositionRow");
        auto* where = dynamic_cast<EffectCard::Segments*>(byId(*editor, "eqPosition"));
        juce::StringArray position;
        close();
        if (stub == nullptr || where == nullptr) position.add("missing");
        else {
            for (const auto& [tab, page] : places) {
                close();
                open(tab, page);
                if (shownUnder(where, editor.get()) != (tab == Nav::Eq && page == nullptr))
                    position.add(juce::String("shown on ") + Nav::tabLabel(tab));
            }
            close();
            open(Nav::Eq, nullptr);
            for (int mode = 0; mode < 4; ++mode) {
                set(proc, P::kEqMode, static_cast<float>(mode));
                tick(*editor);
                if (!shownUnder(where, editor.get())) position.add("hidden in mode " + juce::String(mode));
            }
            set(proc, P::kEqMode, 0.0f);
            tick(*editor);
            if (!where->isEnabled() || where->getSelectedIndex() != 0 || where->items().joinIntoString("|") != "PRE-CAB|END")
                position.add("not PRE-CAB by default");
            for (auto* child : stub->getChildren())
                if (auto* l = dynamic_cast<juce::Label*>(child))
                    if (juce::GlyphArrangement::getStringWidth(l->getFont(), l->getText()) > static_cast<float>(l->getWidth() - 8))
                        position.add("cut caption");
        }
        check(position.isEmpty(), "V4 the EQ position selector stands on EQ page 1 only, under all four consoles, at PRE-CAB",
              position.joinIntoString("; "));

        close();
        const auto values = parameterValues(proc);
        const auto before = stateOf(proc);
        juce::StringArray moved, learnable;
        auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
        auto* layer = firstOf<MidiLearnLayer>(*editor);
        auto learnOn = [&](juce::Rectangle<int> box, const juce::String& name) {
            learn->setToggleState(true, juce::sendNotificationSync);
            for (const auto& t : layer->targets())
                if (editor->getLocalArea(layer, t.area).intersects(box)) learnable.add(name + " " + t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
        };
        for (const auto& c : cards) {
            close();
            open(c.tab, c.page);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, c.id));
            if (card == nullptr) continue;
            if (c.connected) continue; // V11
            const auto box = editor->getLocalArea(card->getParentComponent(), card->getBox());
            std::vector<double> at;
            for (const auto& [id, expected] : c.controls) at.push_back(valueOf(card->control(id)));
            for (int x = box.getX() + 20; x < box.getRight(); x += 40)
                for (int y = box.getY() + 20; y < box.getBottom(); y += 40)
                    poke(*editor, {x, y});
            for (const auto& [id, expected] : c.controls)
                if (auto* k = card->control(id)) operate(*editor, *k);
            for (const auto& key : kPokeKeys) card->keyPressed(key);
            for (size_t i = 0; i < c.controls.size(); ++i)
                if (valueOf(card->control(c.controls[i].first)) != at[i]) moved.add(c.id + "." + c.controls[i].first);
            learnOn(box, c.id);
        }
        close();
        proc.performHousekeeping();
        check(moved.isEmpty() && parameterValues(proc) == values && stateOf(proc) == before && proc.getMidiLearn().armedParam().isEmpty(),
              "V5 mouse, wheel and keys on the planned modules change no control, parameter or state", moved.joinIntoString(" "));
        check(learnable.isEmpty(), "V6 no planned module is a MIDI Learn target", learnable.joinIntoString("; "));

        if (where != nullptr) { // 12-eq-position: click, arrow keys, MIDI Learn, automation, two hits of the pointer
            close();
            open(Nav::Eq, nullptr);
            juce::StringArray faults;
            auto only = [&](const std::vector<float>& was, float expected, const char* what) {
                const auto now = parameterValues(proc);
                int changed = 0;
                for (size_t i = 0; i < now.size(); ++i) changed += now[i] != was[i];
                if (changed != 1 || get(proc, P::kEqPosition) != expected) faults.add(what);
            };
            Gestures gestures;
            proc.getAPVTS().getParameter(P::kEqPosition)->addListener(&gestures);
            auto was = parameterValues(proc);
            auto* endBtn = dynamic_cast<juce::Button*>(byId(*where, "eqPosition.1"));
            if (editor->getComponentAt(editor->getLocalArea(endBtn, endBtn->getLocalBounds()).getCentre()) != endBtn) faults.add("END is covered");
            endBtn->onClick();
            only(was, 1.0f, "click");
            auto* row = dynamic_cast<buzzrig::EqPositionRow*>(stub);
            juce::StringArray told;
            for (const float layout2 : {1.0f, 0.0f}) {
                set(proc, P::kDoublerLayout, layout2);
                tick(*editor);
                told.add(row->placeText());
                for (auto* child : row->getChildren())
                    if (auto* l = dynamic_cast<juce::Label*>(child); l && juce::GlyphArrangement::getStringWidth(l->getFont(), l->getText()) > static_cast<float>(l->getWidth() - 8))
                        faults.add("cut " + l->getText());
            }
            if (told.joinIntoString("|") != "END OF CHAIN, BEFORE THE DOUBLER|END OF CHAIN, AFTER THE DOUBLER") faults.add(told.joinIntoString("|"));
            if (shots != juce::File())
                for (int pct : {100, 150, 200}) {
                    editor->setUiScale(pct);
                    tick(*editor);
                    writePng(*editor, shots.getChildFile("eq-position-end-" + juce::String(pct) + ".png"));
                    editor->setUiScale(100);
                }
            was = parameterValues(proc);
            where->keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
            only(was, 0.0f, "left key");
            if (gestures.begun != 2 || gestures.ended != 2) faults.add("gestures");
            proc.getAPVTS().getParameter(P::kEqPosition)->removeListener(&gestures);
            set(proc, P::kEqPosition, 1.0f);
            if (where->getSelectedIndex() != 1) faults.add("does not follow the host");
            set(proc, P::kEqPosition, 0.0f);
            tick(*editor);
            if (row->placeText() != "BETWEEN AMP AND CAB") faults.add(row->placeText());
            learnable.clear();
            learnOn(editor->getLocalArea(where, where->getLocalBounds()), "eq");
            if (learnable != juce::StringArray("eq eqPosition")) faults.add("MIDI Learn: " + learnable.joinIntoString(","));
            const auto scaled = scaleFaults(*editor, juce::File(), {});
            if (!scaled.isEmpty()) faults.add(scaled.joinIntoString("; "));
            check(faults.isEmpty(), "V16 EQ position: one parameter, click, keys, automation, MIDI Learn, clear at 100, 150 and 200 %", faults.joinIntoString("; "));
        }

        { // the connected card: every control moves its own parameter, is a MIDI Learn target and follows automation
            close();
            open(Nav::Mod, nullptr);
            tick(*editor);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.preEq"));
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets, faults;
            for (const auto& t : layer->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            const juce::String off = card->stateText();
            for (auto* prm : proc.getParameters()) {
                auto* own = dynamic_cast<juce::RangedAudioParameter*>(prm);
                if (own == nullptr || !own->paramID.startsWith("preEq")) continue;
                const auto was = parameterValues(proc);
                auto* k = card->control(own->paramID);
                if (k == nullptr || !targets.contains(own->paramID)) { faults.add(own->paramID + " missing"); continue; }
                if (auto* slider = dynamic_cast<juce::Slider*>(k)) slider->setValue(slider->proportionOfLengthToValue(0.8), juce::sendNotificationSync);
                else if (auto* button2 = dynamic_cast<juce::Button*>(k)) button2->setToggleState(true, juce::sendNotificationSync);
                const auto now = parameterValues(proc);
                for (int i = 0; i < static_cast<int>(now.size()); ++i)
                    if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(own->paramID + " moves " + juce::String(i));
                own->setValueNotifyingHost(0.25f);
                if (auto* slider = dynamic_cast<juce::Slider*>(k); slider && std::abs(slider->getValue() - own->convertFrom0to1(own->getValue())) > 1.0e-3)
                    faults.add(own->paramID + " does not follow");
            }
            set(proc, P::kPreEqOn, 1.0f);
            tick(*editor);
            const juce::String on = card->stateText();
            if (shots != juce::File()) writePng(*editor, shots.getChildFile("pre-eq-on.png"));
            check(faults.isEmpty() && off == "OFF" && on == "ON", "V11 PRE-EQ: ten controls, ten parameters; ON by its own button", faults.joinIntoString("; "));
            { // 10-eq-bypass: card, tips and status line of a new rig, of an old one and back
                juce::StringArray bad;
                BuzzRigProcessor rig; // of its own: it opens projects
                prepare(rig);
                auto window = std::make_unique<BuzzRigEditor>(rig);
                window->setVisible(true);
                firstOf<Nav>(*window)->onSelectTab(Nav::Mod);
                auto* own = dynamic_cast<EffectCard*>(byId(*window, "card.preEq"));
                set(rig, P::kPreEqOn, 1.0f);
                auto* section = dynamic_cast<juce::SettableTooltipClient*>(byId(*window, "secMod"));
                auto* button2 = dynamic_cast<juce::SettableTooltipClient*>(own->control(P::kPreEqOn));
                const auto expect = [&](const char* when, const char* shown, const char* status, const char* tip, bool linked) {
                    tick(*window);
                    if (own->stateText() != shown) bad.add(juce::String(when) + ": card " + own->stateText());
                    if (rig.describeOversampling(BuzzRigProcessor::Area::Mod) != status) bad.add(juce::String(when) + ": " + rig.describeOversampling(BuzzRigProcessor::Area::Mod));
                    if (button2->getTooltip() != buzzrig::tips::forControl(tip)) bad.add(juce::String(when) + ": tip of the button");
                    if (section->getTooltip().contains("Pre-EQ") != linked) bad.add(juce::String(when) + ": tip of the section");
                };
                const auto reopen = [&](bool legacy) {
                    const auto m = stateOf(rig);
                    auto xml = juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
                    if (legacy) xml->removeAttribute("preEqLaw"); else xml->setAttribute("preEqLaw", "own");
                    juce::MemoryBlock changed;
                    juce::AudioProcessor::copyXmlToBinary(*xml, changed);
                    rig.setStateInformation(changed.getData(), static_cast<int>(changed.getSize()));
                };
                expect("new, MOD on", "ON", "MOD 1x", "preEqOwn", false);
                rig.setSectionOn(BuzzRigProcessor::Area::Mod, false);
                expect("new, MOD off", "ON", "PRE-EQ 1x", "preEqOwn", false);
                if (shots != juce::File()) writePng(*window, shots.getChildFile("pre-eq-mod-off.png"));
                reopen(true);
                expect("old, MOD off", "MOD OFF", "SECTION OFF", "preEqLinked", true);
                if (shots != juce::File())
                    for (const int pct : {200, 150, 100}) {
                        window->setUiScale(pct);
                        tick(*window);
                        writePng(*window, shots.getChildFile("pre-eq-old-mod-off-" + juce::String(pct) + ".png"));
                    }
                rig.setSectionOn(BuzzRigProcessor::Area::Mod, true);
                expect("old, MOD on", "ON", "MOD 1x", "preEqLinked", true);
                set(rig, P::kPreFxSecOn, 0.0f);
                expect("old, pair off", "MOD OFF", "SECTION OFF", "preEqLinked", true);
                set(rig, P::kPreEqOn, 0.0f);
                expect("old, all off", "OFF", "SECTION OFF", "preEqLinked", true);
                reopen(false);
                expect("new again, all off", "OFF", "SECTION OFF", "preEqOwn", false);
                set(rig, P::kPreFxSecOn, 1.0f);
                check(bad.isEmpty(), "V11c PRE-EQ: MOD off leaves it on in a new rig, an old one says MOD OFF; the tips name the law", bad.joinIntoString("; "));
            }
            for (auto* prm : proc.getParameters())
                if (auto* own = dynamic_cast<juce::RangedAudioParameter*>(prm); own && own->paramID.startsWith("preEq")) own->setValueNotifyingHost(own->getDefaultValue());
            tick(*editor);
        }

        { // 25-flanger: every control moves its own parameter, is a MIDI Learn target and follows automation
            close();
            open(Nav::Mod, nullptr);
            tick(*editor);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.flanger"));
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets, faults;
            for (const auto& t : layer->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            const juce::String off = card->stateText();
            for (const auto& p : buzzrig::card::flangerModuleDesc().params) {
                const auto id = "flanger_" + juce::String(p.id);
                auto* own = proc.getAPVTS().getParameter(id);
                auto* k = card->control(p.id);
                if (k == nullptr || own == nullptr || !targets.contains(id)) { faults.add(id + " missing"); continue; }
                const auto was = parameterValues(proc);
                if (auto* slider = dynamic_cast<juce::Slider*>(k)) slider->setValue(slider->proportionOfLengthToValue(0.8), juce::sendNotificationSync);
                else if (auto* button2 = dynamic_cast<juce::Button*>(k)) button2->setToggleState(true, juce::sendNotificationSync);
                const auto now = parameterValues(proc);
                for (int i = 0; i < static_cast<int>(now.size()); ++i)
                    if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(id + " moves " + juce::String(i));
                own->setValueNotifyingHost(0.25f);
                if (auto* slider = dynamic_cast<juce::Slider*>(k); slider && std::abs(slider->getValue() - own->convertFrom0to1(own->getValue())) > 1.0e-3)
                    faults.add(id + " does not follow");
                own->setValueNotifyingHost(own->getDefaultValue());
            }
            set(proc, P::kFlangerOn, 1.0f);
            tick(*editor);
            const juce::String on = card->stateText();
            faults.addArray(scaleFaults(*editor, shots, "flanger-on-"));
            const auto strip = proc.describeOversampling(BuzzRigProcessor::Area::Mod);
            proc.setSectionOn(BuzzRigProcessor::Area::Mod, false);
            tick(*editor);
            check(faults.isEmpty() && off == "OFF" && on == "ON" && card->stateText() == "SECTION OFF" && strip == "MOD 1x",
                  "V11b FLANGER: five controls, five parameters, clear at 100, 150 and 200 %; ON only while the MOD section runs", faults.joinIntoString("; "));
            proc.setSectionOn(BuzzRigProcessor::Area::Mod, true);
            set(proc, P::kFlangerOn, 0.0f);
            tick(*editor);
        }

        { // SUB (21-sub-block): one knob, one parameter; lit above 0 % while PITCH runs
            close();
            open(Nav::Pitch, nullptr);
            tick(*editor);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.sub"));
            auto* knob = dynamic_cast<juce::Slider*>(card->control("sub"));
            learn->setToggleState(true, juce::sendNotificationSync);
            bool target = false;
            for (const auto& t : layer->targets()) target = target || t.paramId == P::kSubLevel;
            learn->setToggleState(false, juce::sendNotificationSync);
            juce::String seen = card->stateText();
            const auto was = parameterValues(proc);
            knob->setValue(40.0, juce::sendNotificationSync);
            const auto now = parameterValues(proc);
            int moved2 = 0;
            for (size_t i = 0; i < now.size(); ++i) moved2 += now[i] != was[i];
            tick(*editor);
            seen << " " << card->stateText();
            if (shots != juce::File()) writePng(*editor, shots.getChildFile("sub-on.png"));
            proc.setSectionOn(BuzzRigProcessor::Area::Pitch, false);
            tick(*editor);
            seen << " " << card->stateText();
            proc.setSectionOn(BuzzRigProcessor::Area::Pitch, true);
            set(proc, P::kSubLevel, 70.0f);
            const bool follows = knob->getValue() == 70.0;
            set(proc, P::kSubLevel, 0.0f);
            tick(*editor);
            seen << " " << card->stateText();
            check(target && moved2 == 1 && follows && seen == "OFF ON SECTION OFF OFF", "V15 SUB: one knob, its own parameter, learnable; ON above 0 % while PITCH runs", seen);
        }

        { // 25-freeze: every control moves its own parameter, is a MIDI Learn target and follows automation; the card says what is held
            close();
            open(Nav::PostFx, "postFxPageHold");
            tick(*editor);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.spectral_freeze"));
            auto* status = dynamic_cast<buzzrig::HoldStatus*>(card->control("status"));
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets, faults, seen;
            for (const auto& t : layer->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            for (const auto& p : buzzrig::card::spectralFreezeModuleDesc().params) {
                const auto id = "sfreeze_" + juce::String(p.id);
                auto* own = proc.getAPVTS().getParameter(id);
                auto* k = card->control(p.id);
                if (k == nullptr || own == nullptr || !targets.contains(id)) { faults.add(id + " missing"); continue; }
                const auto was = parameterValues(proc);
                if (auto* slider = dynamic_cast<juce::Slider*>(k)) slider->setValue(slider->proportionOfLengthToValue(0.8), juce::sendNotificationSync);
                else if (auto* button2 = dynamic_cast<juce::Button*>(k)) button2->setToggleState(true, juce::sendNotificationSync);
                const auto now = parameterValues(proc);
                for (int i = 0; i < static_cast<int>(now.size()); ++i)
                    if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(id + " moves " + juce::String(i));
                own->setValueNotifyingHost(0.25f);
                if (auto* slider = dynamic_cast<juce::Slider*>(k); slider && std::abs(slider->getValue() - own->convertFrom0to1(own->getValue())) > 1.0e-2)
                    faults.add(id + " does not follow");
                own->setValueNotifyingHost(own->getDefaultValue());
            }
            const auto play = [&] {
                juce::AudioBuffer<float> audio(2, kBlock);
                juce::MidiBuffer midi;
                for (int n = 0; n * kBlock < 48000; ++n) {
                    for (int i = 0; i < kBlock; ++i)
                        for (int ch = 0; ch < 2; ++ch) audio.setSample(ch, i, 0.2f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 164.814 * (n * kBlock + i) / proc.getSampleRate())));
                    proc.processBlock(audio, midi);
                }
                tick(*editor);
                seen.add(card->stateText() + " " + status->text());
            };
            play();
            set(proc, P::kSfreezeOn, 1.0f);
            play();
            set(proc, P::kSfreezeHold, 1.0f);
            play();
            faults.addArray(scaleFaults(*editor, shots, "chord-hold-on-"));
            set(proc, P::kSfreezeHold, 0.0f);
            play();
            set(proc, P::kSfreezeOn, 0.0f);
            play();
            check(faults.isEmpty() && seen.joinIntoString(", ") == "OFF OFF, ON READY, ON HOLDING, ON READY, OFF OFF",
                  "V19 CHORD HOLD: five controls, five parameters, clear at 100, 150 and 200 %; the card says what is held", faults.joinIntoString("; ") + " " + seen.joinIntoString(", "));
            close();
        }
        { // AIR (25-air): one knob, one parameter; lit above 0 % while PITCH runs
            close();
            open(Nav::Pitch, nullptr);
            tick(*editor);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.air"));
            auto* knob = dynamic_cast<juce::Slider*>(card->control("airMix"));
            learn->setToggleState(true, juce::sendNotificationSync);
            bool target = false;
            for (const auto& t : layer->targets()) target = target || t.paramId == P::kAirMix;
            learn->setToggleState(false, juce::sendNotificationSync);
            juce::String seen = card->stateText();
            const auto was = parameterValues(proc);
            knob->setValue(40.0, juce::sendNotificationSync);
            const auto now = parameterValues(proc);
            int moved2 = 0;
            for (size_t i = 0; i < now.size(); ++i) moved2 += now[i] != was[i];
            tick(*editor);
            seen << " " << card->stateText();
            if (shots != juce::File()) writePng(*editor, shots.getChildFile("air-on.png"));
            proc.setSectionOn(BuzzRigProcessor::Area::Pitch, false);
            tick(*editor);
            seen << " " << card->stateText();
            proc.setSectionOn(BuzzRigProcessor::Area::Pitch, true);
            set(proc, P::kAirMix, 70.0f);
            const bool follows = knob->getValue() == 70.0;
            set(proc, P::kAirMix, 0.0f);
            tick(*editor);
            seen << " " << card->stateText();
            check(target && moved2 == 1 && follows && seen == "OFF ON SECTION OFF OFF", "V17 AIR: one knob, its own parameter, learnable; ON above 0 % while PITCH runs", seen);
            const auto scaled = scaleFaults(*editor, shots, "pitch-");
            check(scaled.isEmpty(), "V18 PITCH at 100, 150 and 200 %: nothing lies on anything", scaled.joinIntoString("; "));
        }

        { // HM-2 (21-hm2): its controls, and that a switched-on but silent pedal says why, on both pages of DRIVE
            close();
            open(Nav::Drive, "drivePageMore");
            tick(*editor);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.hm2"));
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets, faults;
            for (const auto& t : layer->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            const std::pair<const char*, const char*> own[] = {{"hm2On", P::kHm2On}, {"drive", P::kHm2Drive}, {"bass", P::kHm2Bass},
                                                               {"treble", P::kHm2Treble}, {"level", P::kHm2Level}};
            for (const auto& [control, id] : own) {
                auto* prm = proc.getAPVTS().getParameter(id);
                const auto was = parameterValues(proc);
                auto* k = card->control(control);
                if (!targets.contains(id)) faults.add(juce::String(id) + " cannot be learned");
                if (auto* slider = dynamic_cast<juce::Slider*>(k)) slider->setValue(80.0, juce::sendNotificationSync);
                else if (auto* button2 = dynamic_cast<juce::Button*>(k)) button2->setToggleState(true, juce::sendNotificationSync);
                const auto now = parameterValues(proc);
                for (int i = 0; i < static_cast<int>(now.size()); ++i)
                    if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == prm)) faults.add(juce::String(id) + " moves " + juce::String(i));
                prm->setValueNotifyingHost(0.25f);
                if (auto* slider = dynamic_cast<juce::Slider*>(k); slider && std::abs(slider->getValue() - 25.0) > 0.051) faults.add(juce::String(id) + " does not follow");
            }
            check(faults.isEmpty(), "V12 HM-2: five controls, five parameters, all learnable", faults.joinIntoString("; "));

            auto* status = dynamic_cast<buzzrig::TextReadout*>(card->control("status"));
            juce::StringArray seen;
            auto look2 = [&](float on, float section, const char* shot) {
                set(proc, P::kHm2On, on);
                set(proc, P::kSecDriveOn, section);
                tick(*editor);
                seen.add(card->stateText() + ": " + status->lines().joinIntoString(" / "));
                for (const auto& line : status->lines())
                    if (juce::GlyphArrangement::getStringWidth(buzzrig::tokens::typography::monoFont(11.0f, true), line) > static_cast<float>(status->getWidth() - 12)) seen.add("cut " + line);
                if (shots != juce::File()) writePng(*editor, shots.getChildFile(juce::String("hm2-") + shot + ".png"));
            };
            look2(1.0f, 1.0f, "on");
            look2(1.0f, 0.0f, "section-off");
            look2(0.0f, 1.0f, "off");
            check(seen.joinIntoString("|") == "ON: LAST PEDAL OF DRIVE / GRIT > OD > DIRT > FUZZ > SAW|OFF: NO SOUND: DRIVE SECTION IS OFF / SWITCH IT ON ON PAGE 1|"
                                              "OFF: LAST PEDAL OF DRIVE / GRIT > OD > DIRT > FUZZ > SAW",
                  "V13 HM-2 says where it stands, or why it is silent; lit only while it sounds", seen.joinIntoString("|"));
            open(Nav::Drive, "drivePageMain");
            set(proc, P::kGrindOn, 1.0f);
            tick(*editor);
            const auto without = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
            set(proc, P::kHm2On, 1.0f);
            tick(*editor);
            const auto with = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
            if (shots != juce::File()) writePng(*editor, shots.getChildFile("hm2-page1.png"));
            int changed = 0;
            for (int y = 160; y < 672; ++y)
                for (int x = 0; x < 1140; ++x)
                    if (without.getPixelAt(x, y) != with.getPixelAt(x, y)) ++changed;
            check(changed == 0, "V14 the pedals of page 1 do not mind HM-2: they go on sounding", juce::String(changed));
            for (const char* id : {P::kGrindOn, P::kSecDriveOn, P::kHm2On, P::kHm2Drive, P::kHm2Bass, P::kHm2Treble, P::kHm2Level}) {
                auto* prm = proc.getAPVTS().getParameter(id);
                prm->setValueNotifyingHost(prm->getDefaultValue());
            }
            tick(*editor);
        }

        // page buttons: one place on every tab with pages, only on their tab, labels whole, off the amp selector
        buzzrig::BuzzRigLookAndFeel look;
        std::vector<MorePages> paged(std::begin(kMorePages), std::end(kMorePages));
        paged.push_back({Nav::PostFx, "postFxPageTime", "postFxPageMod"});
        paged.push_back({Nav::PostFx, "postFxPageTime", "postFxPageHold"});
        juce::Component* selector = firstOf<buzzrig::GlassAmpSelector>(*editor);
        juce::StringArray buttons;
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            close();
            nav->onSelectTab(tab);
            for (const auto& pg : paged)
                for (auto* id : {pg.first, pg.second}) {
                    auto* b = dynamic_cast<juce::TextButton*>(byId(*editor, id));
                    if (b == nullptr) { buttons.add(juce::String(id) + " missing"); continue; }
                    if (shownUnder(b, editor.get()) != (pg.tab == tab)) buttons.add(juce::String(id) + " @ " + Nav::tabLabel(tab));
                    if (pg.tab != tab) continue;
                    const auto a = editor->getLocalArea(b, b->getLocalBounds());
                    // three buttons share the place of two: evenly on CAB (11-ir-sphere), by the length of the label on POST-FX (25-freeze)
                    const juce::String name(id);
                    const auto place = tab == Nav::PostFx ? (name == "postFxPageTime" ? juce::Rectangle<int>(756, 697, 144, 26)
                                                             : name == "postFxPageMod" ? juce::Rectangle<int>(906, 697, 122, 26) : juce::Rectangle<int>(1034, 697, 88, 26))
                                       : tab == Nav::Creative ? (id == pg.first ? juce::Rectangle<int>(756, 697, 216, 26) : juce::Rectangle<int>(978, 697, 144, 26))
                                       : tab == Nav::Ir ? juce::Rectangle<int>(juce::String(id) == "cabPageMore" ? 880 : 1004, 697, 118, 26)
                                                       : juce::Rectangle<int>(id == pg.first ? 756 : 942, 697, 180, 26);
                    if (a != place) buttons.add(juce::String(id) + " at " + a.toString());
                    if (selector != nullptr && a.intersects(editor->getLocalArea(selector, selector->getLocalBounds())))
                        buttons.add(juce::String(id) + " on the amp selector");
                    if (editor->getComponentAt(a.getCentre()) != b) buttons.add(juce::String(id) + " covered");
                    if (juce::GlyphArrangement::getStringWidth(look.getTextButtonFont(*b, b->getHeight()), b->getButtonText())
                        > static_cast<float>(b->getWidth() - 12))
                        buttons.add(juce::String(id) + " cut label");
                }
        }
        check(selector != nullptr && buttons.isEmpty(), "V7 page buttons: one place beside the amp selector, on their tab only, labels whole",
              buttons.joinIntoString("; "));

        // page 2: none of the page-1 controls, none of the page-1 canvas art; back on page 1 everything as it was
        close();
        nav->onSelectTab(Nav::Synth);
        const auto plain = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        const auto plainCards = cardAreas(*editor, cards);
        juce::StringArray leaks;
        for (const auto& more : kMorePages) {
            close();
            nav->onSelectTab(more.tab);
            tick(*editor);
            const auto first = pageLayout(*editor);
            juce::StringArray onFirst, onSecond;
            shownIds(*editor, onFirst);
            open(more.tab, more.second);
            tick(*editor);
            shownIds(*editor, onSecond);
            std::vector<juce::Component*> list;
            collectControls(*editor, *editor, list);
            for (auto* control : list) {
                const auto a = editor->getLocalArea(control, control->getLocalBounds());
                if (a.getCentreY() <= 154 || a.getCentreY() >= 678) continue;
                bool inCard = false;
                for (auto* p = control; p != nullptr; p = p->getParentComponent()) inCard = inCard || p->getComponentID().startsWith("card.");
                if (!inCard) leaks.add(juce::String(Nav::tabLabel(more.tab)) + " page 2 shows " + control->getComponentID() + " " + a.toString());
            }
            const auto shot = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
            const auto here = cardAreas(*editor, cards);
            int differ = 0;
            for (int y = 160; y < 672; y += 3)
                for (int x = 0; x < 1140; x += 3)
                    if (!here.containsPoint(juce::Point<int>(x, y)) && !plainCards.containsPoint(juce::Point<int>(x, y))
                        && shot.getPixelAt(x, y) != plain.getPixelAt(x, y))
                        ++differ;
            if (differ != 0) leaks.add(juce::String(Nav::tabLabel(more.tab)) + " art " + juce::String(differ));
            open(more.tab, more.first);
            tick(*editor);
            if (pageLayout(*editor) != first) leaks.add(juce::String(Nav::tabLabel(more.tab)) + " page 1 changed after page 2");
        }
        check(leaks.isEmpty(), "V8 page 2 shows its cards only, without the art of page 1, and page 1 returns unchanged",
              leaks.joinIntoString("; "));
        proc.performHousekeeping();
        check(stateOf(proc) == untouched || stateOf(proc) == before, "V9 nothing of this is saved in the project");

        // the amp head on CAB leads to page 1 of AMP, where the head is
        close();
        open(Nav::Amp, "ampPageMore");
        nav->onSelectTab(Nav::Cab);
        if (auto* stack = firstOf<buzzrig::DualSpeakerStack>(*editor)) {
            if (stack->onAmpHeadClicked) stack->onAmpHeadClicked();
            auto* head = byId(*editor, "ampLoadFile");
            check(nav->getActiveTab() == Nav::Amp && head != nullptr && shownUnder(head, editor.get()),
                  "V10 the amp head on CAB opens the amp channels, not page 2");
        }

        if (shots != juce::File())
            for (int pct : {150, 200}) {
                editor->setUiScale(pct);
                std::vector<std::pair<int, const char*>> changed = {{Nav::Pitch, nullptr}, {Nav::Mod, nullptr}, {Nav::Drive, nullptr},
                    {Nav::Amp, nullptr}, {Nav::Eq, nullptr}, {Nav::Cab, nullptr}, {Nav::PostFx, nullptr}};
                for (const auto& more : kMorePages) changed.push_back({more.tab, more.second});
                for (const auto& [tab, page] : changed) {
                    close();
                    open(tab, page);
                    tick(*editor);
                    const juce::String name = page != nullptr ? juce::String(page) : "tab" + juce::String(tab);
                    writePng(*editor, shots.getChildFile("tract-" + name + "-" + juce::String(pct) + ".png"));
                }
                editor->setUiScale(100);
            }
    }

    // ---------------- 11-cab-align: the ALIGN card of CAB page 2 ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto writeIr = [&temp](const char* name, int start, float gain, bool noise) { // a decaying ring from `start` on
            juce::AudioBuffer<float> b(1, 2880);
            juce::Random r(static_cast<juce::int64>(name[0]));
            b.clear();
            b.setSample(0, 0, 0.001f); // keeps JUCE from trimming the silence
            for (int i = start; i < 2880; ++i) {
                const float t = static_cast<float>(i - start) / 48000.0f;
                b.setSample(0, i, noise ? 0.2f * (r.nextFloat() - 0.5f)
                                        : gain * (std::exp(-t * 1500.0f) * std::sin(16300.0f * t + 0.4f) + 0.4f * std::exp(-t * 300.0f) * std::sin(2600.0f * t)));
            }
            const auto file = temp.getChildFile(juce::String(name) + ".wav");
            juce::WavAudioFormat wav;
            auto os = std::make_unique<juce::FileOutputStream>(file);
            if (std::unique_ptr<juce::AudioFormatWriter> w{wav.createWriterFor(os.get(), 48000.0, 1, 32, {}, 0)}) {
                os.release();
                w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
            }
            return file;
        };
        const auto early = writeIr("early", 20, 0.5f, false), late = writeIr("late", 57, -0.5f, false);
        const auto hiss = writeIr("hiss", 1, 1.0f, true);
        const auto load = [&proc](int cab, const juce::File& f) {
            proc.loadCabIrFileAsync(cab, f, f.getFileNameWithoutExtension());
            for (int i = 0; i < 200 && proc.isCabIrLoadPending(cab); ++i) juce::Thread::sleep(5);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.1, false);
        };
        load(0, early);
        load(1, late);
        load(2, late);
        load(3, hiss);
        for (auto* id : {P::kCabSlots[2].on, P::kCabSlots[3].on}) set(proc, id, 0.0f); // first the pair, as before 11-mir-align6
        const float oldB = get(proc, P::kCabBDelay);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        firstOf<Nav>(*editor)->onSelectTab(Nav::Ir);
        dynamic_cast<juce::Button*>(byId(*editor, "cabPageMore"))->onClick();
        auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.align"));
        auto* text = card != nullptr ? dynamic_cast<buzzrig::TextReadout*>(card->control("result")) : nullptr;
        std::array<juce::Button*, 3> b{};
        for (size_t i = 0; card != nullptr && i < 3; ++i) b[i] = dynamic_cast<juce::Button*>(card->control(std::array{"align", "apply", "undo"}[i]));
        check(text != nullptr && b[0] && b[1] && b[2], "AL1 the three buttons and the result exist");
        if (text != nullptr && b[0] && b[1] && b[2]) {
            juce::StringArray cut;
            auto look = [&](const char* shot) {
                tick(*editor);
                for (const auto& line : text->lines())
                    if (juce::GlyphArrangement::getStringWidth(buzzrig::tokens::typography::monoFont(11.0f, true), line) > static_cast<float>(text->getWidth() - 12)) cut.add(line);
                const auto faults = scaleFaults(*editor, shots, juce::String("align-") + shot + "-");
                cut.addArray(faults);
                for (auto* button : b) { // reached by the pointer, and not a switch
                    if (editor->getComponentAt(editor->getLocalArea(button, button->getLocalBounds()).getCentre()) != button) cut.add("covered");
                    if (button->getClickingTogglesState() || button->getToggleState()) cut.add("toggles");
                }
                return card->stateText() + ": " + text->lines().joinIntoString(" / ") + " [" + (b[0]->isEnabled() ? "align" : "") + (b[1]->isEnabled() ? " apply" : "")
                     + (b[2]->isEnabled() ? " undo" : "") + "]";
            };
            juce::StringArray seen;
            const auto untouched = stateOf(proc);
            seen.add(look("ready"));
            b[0]->onClick();
            seen.add(look("suggested"));
            const bool only = stateOf(proc) == untouched;
            b[1]->onClick();
            seen.add(look("applied"));
            const float a1 = get(proc, P::kCabADelay), b1 = get(proc, P::kCabBDelay), ph = get(proc, P::kCabBPhase);
            b[0]->onClick();
            seen.add(look("aligned"));
            b[2]->onClick();
            seen.add(look("undone"));
            const bool back = stateOf(proc) == untouched;
            b[0]->onClick();
            load(1, hiss);
            seen.add(look("outdated"));
            const auto before = stateOf(proc);
            b[0]->onClick();
            seen.add(look("unsure"));
            const bool kept = stateOf(proc) == before;
            set(proc, P::kCabAOn, 0.0f);
            b[0]->onClick();
            seen.add(look("cab-off"));
            const float offDelay = get(proc, P::kCabADelay);
            load(1, late);
            for (auto* id : {P::kCabAOn, P::kCabSlots[2].on, P::kCabSlots[3].on}) set(proc, id, 1.0f); // four slots, one unlike the others
            b[0]->onClick();
            seen.add(look("four"));
            b[1]->onClick();
            seen.add(look("four-applied"));
            const bool four = std::abs(get(proc, P::kCabSlots[0].delay) - 0.77f) < 0.001f && get(proc, P::kCabSlots[2].delay) == 0.0f
                              && get(proc, P::kCabSlots[2].phase) > 0.5f && get(proc, P::kCabSlots[3].delay) == 0.0f && get(proc, P::kCabSlots[3].phase) < 0.5f;
            b[2]->onClick();
            auto* reference = dynamic_cast<EffectCard::Segments*>(card->control("reference"));
            b[0]->onClick();
            dynamic_cast<juce::Button*>(reference->getChildComponent(4))->onClick(); // D
            seen.add(look("reference"));
            b[0]->onClick();
            seen.add(look("reference-unlike"));
            set(proc, P::kCabSlots[3].mute, 1.0f);
            b[0]->onClick();
            seen.add(look("reference-off"));
            reference->keyPressed(juce::KeyPress(juce::KeyPress::leftKey)); // C
            b[0]->onClick();
            seen.add(look("reference-c"));
            set(proc, P::kCabSlots[3].mute, 0.0f);
            const juce::StringArray expected{
                "READY: PRESS ALIGN TO COMPARE / THE SLOTS THAT PLAY [align]",
                "SUGGESTED: A REF    0.77 ms  NORMAL / B 100%   0.00 ms  INVERTED / APPLY SETS DELAY AND PHASE [align apply]",
                "APPLIED: A REF    0.77 ms  NORMAL / B 100%   0.00 ms  INVERTED / UNDO BRINGS THE OLD VALUES BACK [align undo]",
                "ALIGNED: A REF    0.77 ms  NORMAL / B 100%   0.00 ms  INVERTED / ALREADY SET. NOTHING TO APPLY [align undo]",
                "READY: UNDONE / THE OLD VALUES ARE BACK [align]",
                "READY: AN IR, A SLOT OR A KNOB HAS CHANGED / PRESS ALIGN AGAIN [align]",
                "NOT SURE: A REF  / B   5%  KEPT: TOO DIFFERENT / NOTHING WAS CHANGED [align]",
                "READY: ALIGN NEEDS TWO SLOTS THAT PLAY / CHECK ON, MUTE AND SOLO [align]",
                "SUGGESTED: A REF    0.77 ms  NORMAL / B 100%   0.00 ms  INVERTED / C 100%   0.00 ms  INVERTED / D   5%  KEPT: TOO DIFFERENT / APPLY SETS DELAY AND PHASE, NOT D [align apply]",
                "APPLIED: A REF    0.77 ms  NORMAL / B 100%   0.00 ms  INVERTED / C 100%   0.00 ms  INVERTED / D   5%  KEPT: TOO DIFFERENT / UNDO BRINGS THE OLD VALUES BACK [align undo]",
                "READY: AN IR, A SLOT OR A KNOB HAS CHANGED / PRESS ALIGN AGAIN [align]",
                "NOT SURE: A   5%  KEPT: TOO DIFFERENT / B   5%  KEPT: TOO DIFFERENT / C   5%  KEPT: TOO DIFFERENT / D REF  / NOTHING WAS CHANGED [align]",
                "READY: SLOT D DOES NOT PLAY / COMPARE WITH ANOTHER ONE [align]",
                "SUGGESTED: A 100%   0.77 ms  INVERTED / B 100%   0.00 ms  NORMAL / C REF    0.00 ms  NORMAL / APPLY SETS DELAY AND PHASE [align apply]"};
            juce::StringArray wrong;
            for (int i = 0; i < expected.size(); ++i) if (seen[i] != expected[i]) wrong.add(seen[i]);
            check(wrong.isEmpty() && seen.size() == expected.size(), "AL2 what the card says and which buttons work in every state", wrong.joinIntoString(" | "));
            check(only && back && kept && four && offDelay == 0.0f && std::abs(a1 - 0.77f) < 0.001f && b1 == 0.0f && ph > 0.5f && oldB != b1,
                  "AL3 ALIGN and a doubtful result change nothing, APPLY sets the three values, UNDO restores the project");
            check(cut.isEmpty(), "AL4 texts whole, buttons reachable, nothing on top of anything at 100, 150 and 200 %", cut.joinIntoString("; "));

            // 11-mir-level: MATCH LEVELS with six slots, one of them far quieter by its tone knobs
            cut.clear();
            seen.clear();
            dynamic_cast<juce::Button*>(reference->getChildComponent(0))->onClick(); // AUTO
            load(1, early);
            load(3, early);
            load(4, early);
            load(5, early);
            for (size_t i = 0; i < 6; ++i) { set(proc, P::kCabSlots[i].on, 1.0f); set(proc, P::kCabSlots[i].lpf, 20000.0f); set(proc, P::kCabSlots[i].hpf, 20.0f); set(proc, P::kCabSlots[i].level, 0.0f); }
            set(proc, P::kCabBMicPos, get(proc, P::kCabAMicPos));
            set(proc, P::kCabBMicDist, get(proc, P::kCabAMicDist));
            set(proc, P::kCabSlots[1].level, -5.0f);
            auto* match = dynamic_cast<juce::Button*>(card->control("levels"));
            const auto levels = [&](const char* shot) {
                const auto line = look(shot);
                if (editor->getComponentAt(editor->getLocalArea(match, match->getLocalBounds()).getCentre()) != match || match->getClickingTogglesState()) cut.add("MATCH LEVELS covered");
                return line + (match->isEnabled() ? " match" : "");
            };
            b[0]->onClick();
            const auto start = stateOf(proc);
            match->onClick();
            seen.add(levels("levels"));
            const bool still = b[1]->isEnabled(); // the suggestion of ALIGN is still there
            set(proc, P::kCabSlots[0].level, 6.0f);
            set(proc, P::kCabSlots[5].lpf, 2000.0f);
            match->onClick();
            seen.add(levels("levels-moved"));
            b[2]->onClick();
            seen.add(levels("levels-undone"));
            const bool undone = get(proc, P::kCabSlots[0].level) > 5.99f;
            for (size_t i = 0; i < 6; ++i) set(proc, P::kCabSlots[i].mute, i == 0 ? 0.0f : 1.0f);
            match->onClick();
            seen.add(levels("levels-few"));
            for (size_t i = 0; i < 6; ++i) set(proc, P::kCabSlots[i].mute, 0.0f);
            seen.add(levels("levels-gone"));
            for (int i = 0; i < seen.size(); ++i) std::cout << "      " << seen[i] << "\n";
            check(start != stateOf(proc) && still && undone && seen[0].startsWith("LEVELS SET: A REF LEVEL") && seen[0].contains("BY AN AVERAGE GUITAR. PLAY, PRESS AGAIN [align apply undo] match")
                      && seen[1].contains("ALL MOVED") && seen[1].contains("F     LEVEL") && seen[2] == "READY: UNDONE / THE OLD LEVELS ARE BACK [align apply] match"
                      && seen[3] == "READY: MATCH LEVELS NEEDS TWO SLOTS THAT PLAY / CHECK ON, MUTE AND SOLO [align] match" && !seen[4].contains("LEVELS"),
                  "AL5 MATCH LEVELS: what the card says, UNDO belongs to it, the suggestion of ALIGN stays", seen.joinIntoString(" | "));
            check(cut.isEmpty(), "AL6 its texts whole and its button free at 100, 150 and 200 %", cut.joinIntoString("; "));
        }
    }

    // ---------------- 11-ir-sphere: the IR ball on CAB page 3 ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const char* names[] = {"SM57 cap edge", "e906", "MD421 off axis", "RE20", "U87 room 40 cm", "Ribbon 121 dark take 2"};
        for (int i = 0; i < 6; ++i) { // the same cabinet, each microphone a little later
            juce::AudioBuffer<float> b(1, 2880);
            b.clear();
            b.setSample(0, 0, 0.001f);
            for (int n = 20 + 12 * i; n < 2880; ++n) {
                const float t = static_cast<float>(n - 20 - 12 * i) / 48000.0f;
                b.setSample(0, n, 0.5f * (std::exp(-t * 1500.0f) * std::sin(16300.0f * t + 0.4f) + 0.4f * std::exp(-t * 300.0f) * std::sin(2600.0f * t)));
            }
            const auto file = temp.getChildFile(juce::String(names[i]) + ".wav");
            juce::WavAudioFormat wav;
            auto os = std::make_unique<juce::FileOutputStream>(file);
            if (std::unique_ptr<juce::AudioFormatWriter> w{wav.createWriterFor(os.get(), 48000.0, 1, 32, {}, 0)}) {
                os.release();
                w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
            }
            proc.loadCabIrFileAsync(i, file, names[i]);
            for (int k = 0; k < 200 && proc.isCabIrLoadPending(i); ++k) juce::Thread::sleep(5);
        }
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.1, false);
        const auto untouched = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        firstOf<Nav>(*editor)->onSelectTab(Nav::Ir);
        dynamic_cast<juce::Button*>(byId(*editor, "cabPageBall"))->onClick();
        tick(*editor);
        auto* card = dynamic_cast<EffectCard*>(byId(*editor, "card.irBall"));
        auto* ball = firstOf<buzzrig::IrSphereView>(*editor);
        auto* text = dynamic_cast<buzzrig::TextReadout*>(card->control("hint"));
        check(stateOf(proc) == untouched && ball->getWidth() >= 420 && ball->getHeight() >= 250, "IB1 opening the page changes nothing, the ball has its room", ball->getBounds().toString());

        juce::StringArray cut, seen;
        const auto look2 = [&](const char* shot) {
            tick(*editor);
            for (const auto& line : text->lines())
                if (juce::GlyphArrangement::getStringWidth(buzzrig::tokens::typography::monoFont(11.0f, true), line) > static_cast<float>(text->getWidth() - 12)) cut.add(line);
            cut.addArray(scaleFaults(*editor, shots, juce::String("ball-") + shot + "-"));
            seen.add(card->stateText() + ": " + text->lines().joinIntoString(" / "));
        };
        look2("off");
        dynamic_cast<juce::Button*>(byId(*editor, P::kIrBallOn))->setToggleState(true, juce::sendNotificationSync);
        look2("on");
        proc.measureCabAlignment();
        proc.applyCabAlignment();
        look2("aligned");
        dynamic_cast<juce::Button*>(card->control("toAlign"))->onClick();
        tick(*editor);
        const bool gone = !shownUnder(card, editor.get()) && shownUnder(byId(*editor, "card.align"), editor.get());
        if (shots != juce::File()) scaleFaults(*editor, shots, "ball-align-page-");
        dynamic_cast<juce::Button*>(byId(*editor, "cabPageBall"))->onClick();
        set(proc, P::kCabSlots[3].delay, 4.0f);
        look2("one-moved");
        set(proc, P::kCabSlots[3].mute, 1.0f); // the slot that is out of line plays no more
        look2("five");
        set(proc, P::kCabSlots[0].solo, 1.0f);
        look2("one");
        set(proc, P::kCabSecOn, 0.0f);
        look2("section-off");
        set(proc, P::kCabSecOn, 1.0f);
        set(proc, P::kCabSlots[0].mute, 1.0f);
        look2("none");
        set(proc, P::kCabSlots[0].mute, 0.0f);
        set(proc, P::kCabSlots[0].solo, 0.0f);
        set(proc, P::kCabSlots[3].mute, 0.0f);
        const juce::StringArray expected{
            "OFF: OFF: SLOTS PLAY BY THEIR LEVEL / PRESS ALIGN FIRST: NOT CHECKED YET. / UNALIGNED IRS CANCEL EACH OTHER",
            "ON: ON: THE FRONT SLOT IS THE LOUDEST / PRESS ALIGN FIRST: NOT CHECKED YET. / UNALIGNED IRS CANCEL EACH OTHER",
            "ON: ON: THE FRONT SLOT IS THE LOUDEST / THE SLOTS ARE ALIGNED",
            "ON: ON: THE FRONT SLOT IS THE LOUDEST / PRESS ALIGN FIRST: NOT CHECKED YET. / UNALIGNED IRS CANCEL EACH OTHER",
            "ON: ON: THE FRONT SLOT IS THE LOUDEST / THE SLOTS ARE ALIGNED",
            "ON: ON: THE FRONT SLOT IS THE LOUDEST / ONE SLOT PLAYS: NOTHING TO MIX",
            "OFF: NO SOUND: THE CAB SECTION IS OFF / ONE SLOT PLAYS: NOTHING TO MIX",
            "OFF: ON: THE FRONT SLOT IS THE LOUDEST / NO SLOT PLAYS: LOAD AN IR ON PAGE 2"};
        check(gone && seen == expected, "IB2 what the page says in every state, GO TO ALIGN opens page 2", seen.joinIntoString(" | "));
        check(cut.isEmpty(), "IB3 texts whole, nothing on top of anything at 100, 150 and 200 %", cut.joinIntoString("; "));

        // the ball moves the parameters, the knobs move the ball, the host moves both
        tick(*editor);
        juce::StringArray faults;
        const auto knob = [&](const char* id) { return dynamic_cast<juce::Slider*>(byId(*editor, id)); };
        const auto agree = [&](const juce::String& what) {
            tick(*editor);
            const auto p = ball->position();
            if (std::abs(p.rotation - get(proc, P::kIrBallRotation)) > 0.051 || std::abs(p.tilt - get(proc, P::kIrBallTilt)) > 0.051 || std::abs(p.focus * 100.0 - get(proc, P::kIrBallFocus)) > 0.051
                || std::abs(knob(P::kIrBallRotation)->getValue() - get(proc, P::kIrBallRotation)) > 0.001 || std::abs(knob(P::kIrBallFocus)->getValue() - get(proc, P::kIrBallFocus)) > 0.001)
                faults.add(what + " " + juce::String(p.rotation, 2) + " " + juce::String(p.tilt, 2) + " " + juce::String(p.focus, 3));
        };
        const auto drag = [&](juce::Point<float> by) {
            const auto from = ball->ballCentre();
            ball->mouseDown(mouseAt(*ball, from));
            for (int k = 1; k <= 8; ++k) { ball->mouseDrag(mouseAt(*ball, from + by * (static_cast<float>(k) / 8.0f))); tick(*editor); } // the timer runs under the hand
            ball->mouseUp(mouseAt(*ball, from + by));
        };
        drag({40.0f, 25.0f});
        const float r1 = get(proc, P::kIrBallRotation), t1 = get(proc, P::kIrBallTilt);
        if (r1 < 5.0f || t1 < 3.0f || get(proc, P::kIrBallFocus) != 50.0f) faults.add("drag to " + juce::String(r1) + " / " + juce::String(t1));
        agree("drag");
        ball->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        if (std::abs(get(proc, P::kIrBallRotation) - r1 - 5.0f) > 0.06f) faults.add("arrow key");
        agree("key");
        knob(P::kIrBallTilt)->setValue(-60.0, juce::sendNotificationSync);
        agree("knob");
        set(proc, P::kIrBallFocus, 90.0f);
        set(proc, P::kIrBallRotation, -150.0f);
        agree("host");
        if (knob(P::kIrBallRotation)->getTextFromValue(-150.0) != "-150.0 deg" || knob(P::kIrBallTilt)->getTextFromValue(0.0) != "0.0 deg") faults.add(knob(P::kIrBallRotation)->getTextFromValue(-150.0));
        if (!ball->getWantsKeyboardFocus()) faults.add("no keyboard");
        ball->mouseDoubleClick(mouseAt(*ball, ball->ballCentre(), 2));
        if (get(proc, P::kIrBallRotation) != 0.0f || get(proc, P::kIrBallTilt) != 0.0f || get(proc, P::kIrBallFocus) != 50.0f) faults.add("double click");
        agree("double click");
        check(faults.isEmpty(), "IB4 ball, knobs and host stay together", faults.joinIntoString("; "));

        // over the back the host gets a step from one end to the other, not a line through the front
        struct Values : juce::AudioProcessorParameter::Listener {
            juce::RangedAudioParameter& prm;
            std::vector<float> got;
            explicit Values(juce::RangedAudioParameter& p) : prm(p) { prm.addListener(this); }
            ~Values() override { prm.removeListener(this); }
            void parameterValueChanged(int, float v) override { got.push_back(prm.convertFrom0to1(v)); }
            void parameterGestureChanged(int, bool) override {}
        };
        set(proc, P::kIrBallRotation, 170.0f);
        tick(*editor);
        bool ends = false, wrongWay = false;
        {
            Values values(*proc.getAPVTS().getParameter(P::kIrBallRotation));
            drag({60.0f, 0.0f});
            for (size_t i = 1; i < values.got.size(); ++i) {
                ends = ends || (values.got[i - 1] == 180.0f && values.got[i] == -180.0f);
                wrongWay = wrongWay || (std::abs(values.got[i] - values.got[i - 1]) > 90.0f && !(values.got[i - 1] == 180.0f && values.got[i] == -180.0f));
            }
        }
        check(ends && !wrongWay && get(proc, P::kIrBallRotation) < -150.0f, "IB5 dragged over the back: 180, then -180, no other jump", juce::String(get(proc, P::kIrBallRotation), 1));

        auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
        learn->setToggleState(true, juce::sendNotificationSync);
        juce::StringArray targets;
        for (const auto& t : firstOf<MidiLearnLayer>(*editor)->targets()) targets.add(t.paramId);
        learn->setToggleState(false, juce::sendNotificationSync);
        check(targets.contains(P::kIrBallOn) && targets.contains(P::kIrBallRotation) && targets.contains(P::kIrBallTilt) && targets.contains(P::kIrBallFocus), "IB6 all four are MIDI Learn targets", targets.joinIntoString(" "));
        if (shots != juce::File()) { // for the owner: turned, sharp
            set(proc, P::kIrBallRotation, 35.0f);
            set(proc, P::kIrBallTilt, -20.0f);
            set(proc, P::kIrBallFocus, 80.0f);
            proc.measureCabAlignment();
            proc.applyCabAlignment();
            tick(*editor);
            scaleFaults(*editor, shots, "ball-turned-");
        }

        // For the report only: one frame of a turn, of the whole window through the part that changed.
        for (const int pct : {100, 200}) {
            editor->setUiScale(pct);
            tick(*editor);
            for (const float screen : {1.0f, 2.0f}) {
                std::vector<double> ms;
                for (int i = 0; i < 40; ++i) {
                    ball->setPosition({i * 9.0, i * 4.0, 0.5});
                    const auto area = editor->getLocalArea(ball, ball->getLocalBounds());
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    editor->createComponentSnapshot(area, true, screen);
                    ms.push_back(juce::Time::getMillisecondCounterHiRes() - t0);
                }
                std::sort(ms.begin(), ms.end());
                std::cout << "INFO  ball in the window, UI " << pct << " %, screen " << screen << "x: median " << ms[20] << " ms, slowest " << ms.back() << " ms\n";
            }
        }
        editor->setUiScale(100);
    }

    boostWindow(shots);

    // ---------------- 16-ui-shell: module cards of the modules that are not connected ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto untouched = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        auto* nav = firstOf<Nav>(*editor);
        const std::pair<int, const char*> cards[] = {{Nav::Synth, "card.synth"}, {Nav::Creative, "card.glitch"},
                                                     {Nav::Creative, "card.radio"}, {Nav::Creative, "card.multivoicer"}};
        juce::StringArray wrong;
        std::vector<juce::Rectangle<int>> boxes;
        for (const auto& [tab, id] : cards) {
            for (int other = 0; other < Nav::kTabs; ++other) {
                nav->onSelectTab(other);
                auto* found = byId(*editor, id);
                if (found == nullptr || shownUnder(found, editor.get()) != (other == tab)) wrong.add(juce::String(id) + " @ " + Nav::tabLabel(other));
            }
            nav->onSelectTab(tab);
            auto* card = dynamic_cast<EffectCard*>(byId(*editor, id));
            if (card == nullptr) continue;
            if (card->getState() != EffectCard::State::Off || card->stateText() != "OFF") // connected, bypassed in a new instance
                wrong.add(juce::String(id) + " state " + card->stateText());
            const auto box = editor->getLocalArea(card->getParentComponent(), card->getBox());
            if (!juce::Rectangle<int>(0, 154, 1140, 524).contains(box)) wrong.add(juce::String(id) + " outside " + box.toString());
            for (const auto& other : boxes)
                if (tab == Nav::Creative && other.intersects(box)) wrong.add(juce::String(id) + " overlaps " + other.toString());
            if (tab == Nav::Creative) boxes.push_back(box);
        }
        check(wrong.isEmpty() && juce::String(EffectCard::kCaption) == "PLANNED",
              "C1 SYNTH and CREATIVE show their cards inside the stage; all four are connected", wrong.joinIntoString("; "));

        // C2 and C3 checked the cards here that were not connected; none is left. The planned ones: V5 and V6.
        proc.performHousekeeping();
        check(stateOf(proc) == untouched, "C2 showing the cards changes no state");

        // the component with every kind of control, as the next tasks will describe their cards
        using K = EffectCard::Kind;
        juce::Component host;
        host.setSize(400, 440);
        host.setVisible(true);
        EffectCard card({"card.test", "TEST", "PLATE",
                         {{"knob", K::Knob, "RATE", {20, 128, 56, 56}},
                          {"choice", K::Choice, "MODE", {100, 128, 120, 24}, {"One", "Two"}},
                          {"button", K::Button, "SYNC", {240, 128, 80, 24}},
                          {"steps", K::Steps, "STEPS", {20, 220, 320, 24}, {}, 16},
                          {"group", K::Label, "ENVELOPE", {20, 260, 320, 14}},
                          {"foot", K::Footswitch, "ENGAGE", {143, 290, 74, 60}}}});
        card.setBox({20, 10, 360, 420});
        host.addAndMakeVisible(card);
        buzzrig::BuzzRigLookAndFeel look; // only for the snapshots
        auto snapshot = [&](const char* name) {
            if (shots == juce::File()) return;
            host.setLookAndFeel(&look);
            writePng(host, shots.getChildFile(name));
            host.setLookAndFeel(nullptr);
        };
        snapshot("card-not-connected.png");
        auto* knob = dynamic_cast<juce::Slider*>(card.control("knob"));
        auto* choice = dynamic_cast<juce::ComboBox*>(card.control("choice"));
        auto* button = dynamic_cast<juce::Button*>(card.control("button"));
        auto* foot = dynamic_cast<juce::Button*>(card.control("foot"));
        check(knob && choice && button && foot && card.control("steps") && card.control("group") && !card.control("none"),
              "C4 a card makes one component per entry of its description");
        if (knob && choice && button && foot) {
            auto hit = [&](juce::Component* c) { return host.getComponentAt(host.getLocalArea(c, c->getLocalBounds()).getCentre()); };
            auto touch = [&] {
                for (auto* c : std::initializer_list<juce::Component*>{knob, choice, button, foot}) {
                    poke(host, host.getLocalArea(c, c->getLocalBounds()).getCentre());
                    for (const auto& key : kPokeKeys) c->keyPressed(key);
                }
            };
            const double at = knob->getValue();
            bool inert = true;
            for (auto* c : std::initializer_list<juce::Component*>{knob, choice, button, foot})
                inert = inert && hit(c) == &host && !c->isEnabled() && !c->getWantsKeyboardFocus() && c->getAlpha() < 0.6f;
            touch();
            check(inert && knob->getValue() == at && choice->getSelectedId() == 1 && !button->getToggleState() && !foot->getToggleState(),
                  "C5 not connected: controls are greyed and deaf to mouse, wheel and keys");
            bool live = true;
            for (const auto state : {EffectCard::State::Off, EffectCard::State::Working}) {
                card.setState(state);
                for (auto* c : std::initializer_list<juce::Component*>{knob, choice, button, foot}) {
                    auto* under = hit(c);
                    live = live && under != nullptr && (under == c || c->isParentOf(under)) && c->isEnabled() && c->getWantsKeyboardFocus()
                           && c->getAlpha() > 0.99f;
                }
                live = live && card.stateText() == (state == EffectCard::State::Off ? "OFF" : "ON");
            }
            snapshot("card-working.png");
            card.setState(EffectCard::State::Off);
            snapshot("card-off.png");
            card.setState(EffectCard::State::Working);
            knob->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
            choice->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
            check(live && knob->getValue() > at && choice->getSelectedId() == 2, "C6 off and working: the same controls answer");
        }
    }

    // ---------------- 16-ui-creative: the control sets of Glitch, Radio and Multivoicer ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto untouched = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        auto* nav = firstOf<Nav>(*editor);
        nav->onSelectTab(Nav::Creative);
        namespace card = buzzrig::card;
        auto voicer = card::multivoicerModuleDesc(); // the switches of the voices stand in for their number
        voicer.params.erase(std::find_if(voicer.params.begin(), voicer.params.end(), [](const auto& p) { return p.id == "voices"; }));
        for (const auto& p : card::multivoicerVoicesDesc().params)
            if (p.kind == card::ParamKind::Bool) voicer.params.push_back(p);
        const struct { const char* id; card::ModuleDesc desc; const char* readout; int params; } modules[] = {
            {"card.glitch", card::glitchModuleDesc(), "steps", 12},
            {"card.radio", card::radioModuleDesc(), "band", 8},
            {"card.multivoicer", voicer, "lanes", 12}};
        juce::StringArray set_, data, layout, moved, coloured;
        std::vector<std::pair<juce::Component*, double>> values; // not connected
        int controls3 = 0;
        for (const auto& m : modules) {
            auto* c = dynamic_cast<EffectCard*>(byId(*editor, m.id));
            if (c == nullptr) { set_.add(juce::String(m.id) + " missing"); continue; }
            const bool connected = true; // the controls then carry the parameter ids
            const auto prefix = juce::String(m.id) == "card.multivoicer" ? juce::String("mv_") : juce::String(m.id).fromFirstOccurrenceOf("card.", false, false) + "_";
            if (static_cast<int>(m.desc.params.size()) != m.params) set_.add(juce::String(m.id) + " description changed");
            juce::StringArray expected, listed;
            for (const auto& p : m.desc.params) expected.add(p.id);
            expected.add(m.readout);
            for (const auto& k : c->spec().controls) if (k.kind != EffectCard::Kind::Label) listed.add(k.id);
            expected.sort(false);
            listed.sort(false);
            if (listed != expected) set_.add(juce::String(m.id) + " has " + listed.joinIntoString(",") + " not " + expected.joinIntoString(","));
            std::vector<juce::Component*> all;
            collectAll(*c, all);
            for (const auto& id : expected) {
                int n = 0;
                for (auto* child : all) n += child->getComponentID() == (connected && id != m.readout ? prefix + id : juce::String(m.id) + "." + id) ? 1 : 0;
                if (n != 1 || c->control(id) == nullptr) set_.add(juce::String(m.id) + "." + id + " x" + juce::String(n));
            }
            std::vector<juce::Component*> inputs; // nothing to press or turn that is not one of them
            collectControls(*c, *c, inputs);
            for (auto* in : inputs) {
                bool owned = false;
                for (const auto& p : m.desc.params)
                    if (auto* own = c->control(p.id)) owned = owned || own == in || own->isParentOf(in);
                if (!owned) set_.add(juce::String(m.id) + " stray " + in->getComponentID());
            }
            // kind, choices, range and default of every parameter
            for (const auto& p : m.desc.params) {
                auto* k = c->control(p.id);
                if (k == nullptr) continue;
                const juce::String name = juce::String(m.id) + "." + p.id;
                if (p.kind == card::ParamKind::Enum) {
                    juce::StringArray keys, items;
                    for (const auto& key : p.enumKeys) keys.add(key);
                    if (auto* box = dynamic_cast<juce::ComboBox*>(k))
                        for (int i = 0; i < box->getNumItems(); ++i) items.add(box->getItemText(i));
                    if (auto* sw = dynamic_cast<EffectCard::Segments*>(k)) items = sw->items();
                    const bool combo = dynamic_cast<juce::ComboBox*>(k) != nullptr;
                    if (items.size() != keys.size()
                        || items.joinIntoString("|").compareIgnoreCase(keys.joinIntoString("|")) != 0
                        || juce::roundToInt(valueOf(k)) != juce::roundToInt(p.def) + (combo ? 1 : 0))
                        data.add(name + " " + items.joinIntoString("|") + " = " + juce::String(valueOf(k)));
                } else if (p.kind == card::ParamKind::Bool) {
                    const double def = connected && p.id == "bypass" ? 1.0 : p.def; // the only default BuzzRig changes
                    if (dynamic_cast<juce::Button*>(k) == nullptr || valueOf(k) != def) data.add(name + " is not a button at its default");
                } else {
                    auto* s = dynamic_cast<juce::Slider*>(k);
                    if (s == nullptr || s->getMinimum() != p.min || s->getMaximum() != p.max || std::abs(s->getValue() - p.def) > (connected ? 1e-3 : 1e-9))
                        data.add(name + " range or default");
                    else if (s->getSliderStyle() != juce::Slider::IncDecButtons && juce::jmin(s->getWidth(), s->getHeight() - s->getTextBoxHeight()) < 44)
                        layout.add(name + " knob under 44 px");
                }
            }
            layoutFaults(*c, m.id, layout);
            for (const auto& k : c->spec().controls) {
                auto* made = c->control(k.id);
                if (made == nullptr || k.kind == EffectCard::Kind::Label) continue;
                ++controls3;
                if (connected) continue;
                values.emplace_back(made, valueOf(made));
                // colourless while not connected: no pixel of the control as painted on screen has a hue
                if (const int hued = huedPixels(*c, *made); hued > 0) coloured.add(juce::String(m.id) + "." + k.id + " " + juce::String(hued));
            }
        }
        check(set_.isEmpty() && controls3 == 35, "D1 every parameter of the three descriptions has exactly one control; the only others are steps, band, lanes",
              juce::String(controls3) + " " + set_.joinIntoString("; "));
        check(data.isEmpty(), "D2 choices, ranges and defaults are those of the descriptions", data.joinIntoString("; "));
        check(layout.isEmpty(), "D3 knobs of 44 px or more, captions whole, nothing overlaps or leaves its card", layout.joinIntoString("; "));
        check(coloured.isEmpty(), "D4 not connected: the controls have no accent colour", coloured.joinIntoString("; "));

        const auto parameters = parameterValues(proc);
        for (const auto& [c, was] : values) operate(*editor, *c);
        for (const auto& [c, was] : values)
            if (valueOf(c) != was || c->isEnabled() || c->getWantsKeyboardFocus()) moved.add(c->getComponentID());
        proc.performHousekeeping();
        check(moved.isEmpty() && parameterValues(proc) == parameters && stateOf(proc) == untouched,
              "D5 mouse, wheel and keys on Multivoicer move no control, parameter or state", moved.joinIntoString(" "));

        juce::StringArray scaled = scaleFaults(*editor, shots, "creative-");
        check(scaled.isEmpty(), "D6 CREATIVE at 100, 150 and 200 %: nothing lies on anything", scaled.joinIntoString("; "));

        for (const int module : {0, 1, 2}) { // 17-glitch-int, 15-radio-int, 20-multi-int: every control moves its own parameter, is a MIDI Learn target and follows automation
            auto* c = dynamic_cast<EffectCard*>(byId(*editor, modules[module].id));
            auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
            auto* layer = firstOf<MidiLearnLayer>(*editor);
            tick(*editor);
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets, faults;
            for (const auto& t : layer->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            const auto& desc = modules[module].desc;
            for (const auto& p : desc.params) {
                const juce::String id = juce::String(std::array{"glitch_", "radio_", "mv_"}[static_cast<size_t>(module)]) + juce::String(p.id);
                auto* own = proc.getAPVTS().getParameter(id);
                auto* k = c->control(p.id);
                if (own == nullptr || k == nullptr || !targets.contains(id)) { faults.add(id + " missing"); continue; }
                const auto was = parameterValues(proc);
                const float start = own->getValue();
                if (auto* slider = dynamic_cast<juce::Slider*>(k)) slider->setValue(slider->proportionOfLengthToValue(p.id == "voices" ? 1.0 : 0.8), juce::sendNotificationSync); // 0.8 is the default of VOICES
                else if (auto* sw = dynamic_cast<EffectCard::Segments*>(k)) dynamic_cast<juce::Button*>(sw->getChildComponent(sw->getSelectedIndex() == 1 ? 0 : 1))->onClick();
                else if (auto* box = dynamic_cast<juce::ComboBox*>(k)) box->setSelectedItemIndex(4, juce::sendNotificationSync);
                else if (auto* b = dynamic_cast<juce::Button*>(k)) b->setToggleState(!b->getToggleState(), juce::sendNotificationSync);
                const auto now = parameterValues(proc);
                for (int i = 0; i < static_cast<int>(now.size()); ++i)
                    if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(id + " moves " + juce::String(i));
                for (const float v : {0.0f, 1.0f, start}) { // as the host would
                    own->setValueNotifyingHost(v);
                    if (std::abs(valueOf(k) - (dynamic_cast<juce::ComboBox*>(k) != nullptr ? 1.0f : 0.0f) - own->convertFrom0to1(own->getValue())) > 1.0e-3) faults.add(id + " does not follow");
                }
            }
            check(faults.isEmpty(), std::array{"D11 GLITCH: twelve controls, twelve parameters, all learnable, all follow the host",
                                               "D11 RADIO: eight controls, eight parameters, all learnable, all follow the host",
                                               "D11 MULTIVOICER: nine controls, nine parameters, all learnable, all follow the host"}[static_cast<size_t>(module)], faults.joinIntoString("; "));
        }
        { // 25-cloud: page 2; every control moves its own parameter, is a MIDI Learn target and follows automation; the card says what is set
            auto* c = dynamic_cast<EffectCard*>(byId(*editor, "card.cloud"));
            dynamic_cast<juce::Button*>(byId(*editor, "creativePageMore"))->onClick();
            tick(*editor);
            auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets, faults, texts;
            for (const auto& t : firstOf<MidiLearnLayer>(*editor)->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            auto* view = dynamic_cast<buzzrig::GrainCloudView*>(c->control("view"));
            auto look3 = [&] { tick(*editor); texts.add(c->stateText() + ", " + view->overlapText() + ", " + view->reachText()); };
            look3();
            for (const char* name : {"on", "density", "size", "spread", "mix"}) {
                const juce::String id = "cloud_" + juce::String(name);
                auto* own = proc.getAPVTS().getParameter(id);
                auto* k = c->control(name);
                if (own == nullptr || k == nullptr || !targets.contains(id)) { faults.add(id + " missing"); continue; }
                const auto was = parameterValues(proc);
                const float start = own->getValue();
                if (auto* slider = dynamic_cast<juce::Slider*>(k)) slider->setValue(slider->proportionOfLengthToValue(0.8), juce::sendNotificationSync);
                else dynamic_cast<juce::Button*>(k)->setToggleState(true, juce::sendNotificationSync);
                const auto now = parameterValues(proc);
                for (int i = 0; i < static_cast<int>(now.size()); ++i)
                    if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(id + " moves " + juce::String(i));
                for (const float v : {0.0f, 1.0f, start}) {
                    own->setValueNotifyingHost(v);
                    if (std::abs(valueOf(k) - own->convertFrom0to1(own->getValue())) > 1.0e-3) faults.add(id + " does not follow");
                }
            }
            check(faults.isEmpty(), "GC1 GRAIN CLOUD: five controls, five parameters, all learnable, all follow the host", faults.joinIntoString("; "));
            set(proc, P::kCloudOn, 1.0f);
            set(proc, P::kCloudDensity, 80.0f);
            set(proc, P::kCloudSpread, 100.0f);
            look3();
            check(proc.describeOversampling(BuzzRigProcessor::Area::Creative) == "CLOUD 1x", "GC2 the status strip names the cloud while it runs");
            const auto scaledCloud = scaleFaults(*editor, shots, "cloud-on-");
            check(scaledCloud.isEmpty(), "GC3 page 2 at 100, 150 and 200 %: nothing lies on anything", scaledCloud.joinIntoString("; "));
            for (auto* id : {P::kCloudOn, P::kCloudDensity, P::kCloudSpread}) {
                auto* prm = proc.getAPVTS().getParameter(id);
                prm->setValueNotifyingHost(prm->getDefaultValue());
            }
            look3();
            check(texts == juce::StringArray{"OFF, 2.4 GRAINS AT ONCE, UP TO 510 ms BACK", "ON, 9.6 GRAINS AT ONCE, UP TO 1000 ms BACK", "OFF, 2.4 GRAINS AT ONCE, UP TO 510 ms BACK"},
                  "GC4 the card shows whether it sounds and what the knobs set", texts.joinIntoString(" | "));
            dynamic_cast<juce::Button*>(byId(*editor, "creativePageMain"))->onClick();
            tick(*editor);
        }
        { // 26-crush: page 2 of CREATIVE
            auto* c = dynamic_cast<EffectCard*>(byId(*editor, "card.bitcrusher"));
            auto page = [&](const char* id) { dynamic_cast<juce::Button*>(byId(*editor, id))->onClick(); };
            page("creativePageMore");
            tick(*editor);
            auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
            auto* layer = firstOf<MidiLearnLayer>(*editor);
            learn->setToggleState(true, juce::sendNotificationSync);
            juce::StringArray targets, faults;
            for (const auto& t : layer->targets()) targets.add(t.paramId);
            learn->setToggleState(false, juce::sendNotificationSync);
            if (!shownUnder(c, editor.get()) || shownUnder(byId(*editor, "card.radio"), editor.get()) || c->stateText() != "OFF") faults.add("page 2");
            for (const auto& p : card::bitcrusherModuleDesc().params) {
                const juce::String id = "crush_" + juce::String(p.id);
                auto* own = proc.getAPVTS().getParameter(id);
                auto* k = c->control(p.id);
                if (own == nullptr || k == nullptr || !targets.contains(id)) { faults.add(id + " missing"); continue; }
                const auto was = parameterValues(proc);
                const float start = own->getValue();
                if (auto* slider = dynamic_cast<juce::Slider*>(k)) slider->setValue(slider->proportionOfLengthToValue(0.8), juce::sendNotificationSync);
                else if (auto* b = dynamic_cast<juce::Button*>(k)) b->setToggleState(!b->getToggleState(), juce::sendNotificationSync);
                const auto now = parameterValues(proc);
                for (int i = 0; i < static_cast<int>(now.size()); ++i)
                    if ((now[static_cast<size_t>(i)] != was[static_cast<size_t>(i)]) != (proc.getParameters()[i] == own)) faults.add(id + " moves " + juce::String(i));
                for (const float v : {0.0f, 1.0f, start}) { // as the host would
                    own->setValueNotifyingHost(v);
                    if (std::abs(valueOf(k) - own->convertFrom0to1(own->getValue())) > 1.0e-3) faults.add(id + " does not follow");
                }
            }
            check(faults.isEmpty(), "BC1 BITCRUSHER: page 2, four controls, four parameters, all learnable, all follow the host", faults.joinIntoString("; "));
            set(proc, P::kCrushOn, 1.0f);
            set(proc, P::kCrushBits, 5.0f);
            tick(*editor);
            auto* curve = dynamic_cast<buzzrig::CrushCurve*>(c->control("steps"));
            check(c->stateText() == "ON" && curve->shows(5.0f, 12000.0f) && proc.describeOversampling(BuzzRigProcessor::Area::Creative) == "CRUSH 1x",
                  "BC2 the card shows whether it sounds and what the knobs do; the status strip names it");
            const auto crushScaled = scaleFaults(*editor, shots, "crush-on-");
            check(crushScaled.isEmpty(), "BC3 page 2 at 100, 150 and 200 %: nothing lies on anything", crushScaled.joinIntoString("; "));
            for (auto* id : {P::kCrushOn, P::kCrushBits}) {
                auto* prm = proc.getAPVTS().getParameter(id);
                prm->setValueNotifyingHost(prm->getDefaultValue());
            }
            page("creativePageMain");
            tick(*editor);
        }
        { // 17-glitch-int: the card shows whether it sounds, what each step does and which one plays
            auto* c = dynamic_cast<EffectCard*>(byId(*editor, "card.glitch"));
            tick(*editor);
            const auto off = c->stateText();
            set(proc, P::kGlitchBypass, 0.0f);
            juce::AudioBuffer<float> audio(2, kBlock);
            juce::MidiBuffer midi;
            juce::Array<int> seen;
            for (int n = 0; n < 200; ++n) { // no transport: the internal clock at FREE BPM 120, 1/16 = 6000 samples
                audio.clear();
                proc.processBlock(audio, midi);
                tick(*editor);
                seen.addIfNotAlreadyThere(dynamic_cast<EffectCard::StepView*>(c->control("steps"))->active());
            }
            const bool dim = c->control("pitch_drop")->getAlpha() < 0.5f;
            set(proc, P::kGlitchMode, 2.0f);
            tick(*editor);
            check(off == "OFF" && c->stateText() == "ON" && seen.size() == 9 && seen[0] == 0 && seen[8] == 8 && dim && c->control("pitch_drop")->getAlpha() > 0.9f,
                  "D14 GLITCH: OFF / ON, the lamp walks step by step, PITCH DROP is dim outside Laser", juce::String(seen.size()) + " steps");
            if (shots != juce::File()) scaleFaults(*editor, shots, "glitch-on-");
            check(proc.describeOversampling(BuzzRigProcessor::Area::Creative) == "GLITCH 1x", "D15 the status strip names Glitch while it runs");
            for (auto* id : {P::kGlitchMode, P::kGlitchBypass}) {
                auto* prm = proc.getAPVTS().getParameter(id);
                prm->setValueNotifyingHost(prm->getDefaultValue());
            }
            tick(*editor);
        }
        {
            auto* c = dynamic_cast<EffectCard*>(byId(*editor, "card.radio"));
            auto* band = dynamic_cast<buzzrig::BandReadout*>(c->control("band"));
            auto* title = c->caption("high_cut");
            const auto red = buzzrig::tokens::status::clipRed;
            juce::StringArray seen;
            auto look2 = [&] {
                tick(*editor);
                seen.add(c->stateText() + ", " + band->bandText() + ", " + band->limitText() + (title->findColour(juce::Label::textColourId) == red ? ", red" : ", grey"));
            };
            look2();
            set(proc, P::kRadioBypass, 0.0f);
            look2();
            if (shots != juce::File()) scaleFaults(*editor, shots, "radio-on-");
            set(proc, P::kRadioLowCut, 1500.0f);
            set(proc, P::kRadioHighCut, 1000.0f);
            set(proc, P::kRadioNoise, 2.0f);
            look2();
            if (shots != juce::File()) scaleFaults(*editor, shots, "radio-limited-");
            check(proc.describeOversampling(BuzzRigProcessor::Area::Creative) == "RADIO 2x", "D12 the status strip names Radio while it runs");
            for (auto* id : {P::kRadioLowCut, P::kRadioHighCut, P::kRadioNoise, P::kRadioBypass}) {
                auto* prm = proc.getAPVTS().getParameter(id);
                prm->setValueNotifyingHost(prm->getDefaultValue());
            }
            look2();
            const juce::StringArray expected2{"OFF, 420 Hz - 2.80 kHz, , grey", "ON, 420 Hz - 2.80 kHz, , grey",
                                              "ON, 1.50 kHz - 1.65 kHz, HIGH CUT LIMITED (set 1.00 kHz), red", "OFF, 420 Hz - 2.80 kHz, , grey"};
            check(seen == expected2, "D13 the card shows whether it sounds and the band in use; red while the High Cut is held up", seen.joinIntoString(" | "));
        }

        { // 20-multi-int: the lanes show the intervals and the notes that sound
            auto* c = dynamic_cast<EffectCard*>(byId(*editor, "card.multivoicer"));
            auto* lanes = dynamic_cast<buzzrig::VoiceLanes*>(c->control("lanes"));
            juce::StringArray seen;
            const auto look3 = [&] {
                juce::AudioBuffer<float> audio(2, kBlock);
                juce::MidiBuffer midi;
                for (int n = 0; n * kBlock < 24000; ++n) { // E3
                    for (int i = 0; i < kBlock; ++i)
                        for (int ch = 0; ch < 2; ++ch) audio.setSample(ch, i, 0.2f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 164.814 * (n * kBlock + i) / proc.getSampleRate())));
                    proc.processBlock(audio, midi);
                }
                tick(*editor);
                juce::String line = c->stateText();
                for (const auto& v : lanes->voices()) line << ", " << v.interval << " " << (v.active ? v.note : juce::String("OFF"));
                seen.add(line);
            };
            look3();
            set(proc, P::kMvBypass, 0.0f);
            look3();
            if (shots != juce::File()) scaleFaults(*editor, shots, "multivoicer-on-");
            check(proc.describeOversampling(BuzzRigProcessor::Area::Creative) == "VOICES 1x", "D16 the status strip names the Multivoicer while it runs");
            set(proc, P::kMvMode, 1.0f);
            set(proc, "mv_v4_on", 1.0f);
            look3();
            for (auto* id : {P::kMvBypass, P::kMvMode, "mv_v4_on"}) {
                auto* prm = proc.getAPVTS().getParameter(id);
                prm->setValueNotifyingHost(prm->getDefaultValue());
            }
            tick(*editor);
            const juce::StringArray expected3{"OFF, +3RD --, +5TH --, +12 ST --, -12 ST OFF", "ON, +3RD G#3, +5TH B3, +12 ST E4, -12 ST OFF",
                                              "ON, +3 ST G3, +7 ST B3, +12 ST E4, -12 ST E2"};
            check(seen == expected3, "D17 MULTIVOICER: OFF / ON, the lanes name the interval and the note", seen.joinIntoString(" | "));
        }

        // what the connecting tasks will use: the switches and read-outs answer once the card works
        auto* mv = dynamic_cast<EffectCard*>(byId(*editor, "card.multivoicer"));
        auto* radio = dynamic_cast<EffectCard*>(byId(*editor, "card.radio"));
        auto* glitch = dynamic_cast<EffectCard*>(byId(*editor, "card.glitch"));
        auto* place = mv != nullptr ? dynamic_cast<EffectCard::Segments*>(mv->control("position")) : nullptr;
        auto* band = radio != nullptr ? dynamic_cast<buzzrig::BandReadout*>(radio->control("band")) : nullptr;
        auto* steps = glitch != nullptr ? dynamic_cast<EffectCard::StepView*>(glitch->control("steps")) : nullptr;
        check(place != nullptr && band != nullptr && steps != nullptr, "D7 PRE/POST switch, band and step read-outs exist");
        if (place && band && steps) {
            int heard = -1;
            place->onChange = [&](int i) { heard = i; };
            for (auto* c : {mv, radio, glitch}) c->setState(EffectCard::State::Working);
            const int was = place->getSelectedIndex();
            auto* pre = dynamic_cast<juce::Button*>(place->getChildComponent(0));
            if (pre != nullptr) pre->onClick();
            const bool clicked = place->getSelectedIndex() == 0 && heard == 0;
            place->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
            check(was == 1 && clicked && place->getSelectedIndex() == 1 && heard == 1 && place->getComponentEffect() == nullptr,
                  "D8 working: PRE/POST starts on POST, follows a click and the arrow keys, and is coloured again");
            check(band->bandText() == "420 Hz - 2.80 kHz" && band->limitText().isEmpty() && steps->size() == 16,
                  "D9 the read-outs start from the defaults", band->bandText());
            band->setBand(1500.0f, 1650.0f, 1000.0f, true);
            std::vector<EffectCard::StepView::Step> pattern;
            for (int i = 0; i < 16; ++i) pattern.push_back({i % 4 == 0 ? 1.0f : 0.6f, buzzrig::tokens::accent::neonCyan});
            steps->set(pattern, 5);
            check(band->limitText() == "HIGH CUT LIMITED (set 1.00 kHz)", "D10 the High Cut read-out says when it is held up", band->limitText());
            if (shots != juce::File()) writePng(*editor, shots.getChildFile("creative-working.png"));
        }
    }

    // ---------------- 16-ui-synth: the control set of the Guitar Synth, against the satellite's own parameters ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto untouched = stateOf(proc);
        buzzrig::satellite::SynthSatelliteProcessor satellite;
        buzzrig::BuzzRigLookAndFeel look; // the font of the switch segments
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        firstOf<Nav>(*editor)->onSelectTab(Nav::Synth);
        auto* c = dynamic_cast<EffectCard*>(byId(*editor, "card.synth"));
        check(c != nullptr, "E0 the SYNTH card exists");
        if (c == nullptr) return 1;

        juce::StringArray expected, listed, set_, data, layout, missing;
        for (auto* prm : satellite.getParameters()) expected.add(dynamic_cast<juce::AudioProcessorParameterWithID*>(prm)->paramID);
        const int parameterCount = expected.size();
        expected.addArray({"envelope", "voices", "status"});
        for (const auto& k : c->spec().controls)
            if (k.kind != EffectCard::Kind::Label) listed.add(k.id);
        expected.sort(false);
        listed.sort(false);
        std::vector<juce::Component*> all;
        collectAll(*c, all);
        for (const auto& id : expected) {
            int n = 0;
            const auto key = proc.getAPVTS().getParameter("synth_" + id) ? "synth_" + id : "card.synth." + id;
            for (auto* child : all) n += child->getComponentID() == key ? 1 : 0;
            if (n != 1 || c->control(id) == nullptr) set_.add(id + " x" + juce::String(n));
        }
        std::vector<juce::Component*> inputs; // nothing to press or turn that is not a parameter
        collectControls(*c, *c, inputs);
        for (auto* in : inputs) {
            bool owned = false;
            for (auto* prm : satellite.getParameters())
                if (auto* own = c->control(dynamic_cast<juce::AudioProcessorParameterWithID*>(prm)->paramID))
                    owned = owned || own == in || own->isParentOf(in);
            if (!owned) set_.add("stray " + in->getComponentID());
        }
        check(parameterCount == 13 && listed == expected && set_.isEmpty(),
              "E1 every parameter of the satellite has exactly one control; the only others are envelope, voices, status",
              juce::String(parameterCount) + " parameters; " + listed.joinIntoString(",") + " " + set_.joinIntoString("; "));

        for (auto* prm : satellite.getParameters()) {
            auto* real = dynamic_cast<juce::RangedAudioParameter*>(prm);
            auto* k = c->control(real->paramID);
            if (k == nullptr) continue;
            const auto name = real->paramID;
            const auto& range = real->getNormalisableRange();
            const float def = real->convertFrom0to1(real->getDefaultValue());
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(real)) {
                auto* sw = dynamic_cast<EffectCard::Segments*>(k);
                if (sw == nullptr || sw->items().size() != choice->choices.size()
                    || sw->items().joinIntoString("|").compareIgnoreCase(choice->choices.joinIntoString("|")) != 0
                    || sw->getSelectedIndex() != juce::roundToInt(def))
                    data.add(name + " choices or default");
                else
                    for (auto* b : sw->getChildren()) // a segment keeps its whole word
                        if (auto* t = dynamic_cast<juce::TextButton*>(b))
                            if (juce::GlyphArrangement::getStringWidth(look.getTextButtonFont(*t, t->getHeight()), t->getButtonText())
                                > static_cast<float>(t->getWidth() - 4))
                                layout.add(name + " cut " + t->getButtonText());
            } else if (dynamic_cast<juce::AudioParameterBool*>(real) != nullptr) {
                if (dynamic_cast<juce::Button*>(k) == nullptr || valueOf(k) != 1.0) data.add(name + " must start bypassed");
            } else {
                auto* s = dynamic_cast<juce::Slider*>(k);
                const auto unit = real->getLabel();
                if (s == nullptr) { data.add(name + " is not a knob"); continue; }
                if (static_cast<float>(s->getMinimum()) != range.start || static_cast<float>(s->getMaximum()) != range.end) data.add(name + " range");
                if (std::abs(s->getValue() - static_cast<double>(def)) > 1e-3) data.add(name + " default " + juce::String(s->getValue()) + " / " + juce::String(def));
                if (static_cast<float>(s->getInterval()) != range.interval) data.add(name + " step");
                if (static_cast<float>(s->getSkewFactor()) != range.skew
                    || std::abs(s->proportionOfLengthToValue(0.5) - static_cast<double>(range.convertFrom0to1(0.5f))) > 1.0)
                    data.add(name + " skew");
                if (s->getTextValueSuffix() != (unit.isEmpty() ? juce::String() : " " + unit)) data.add(name + " unit '" + s->getTextValueSuffix() + "'");
                if (juce::jmin(s->getWidth(), s->getHeight() - s->getTextBoxHeight()) < 44) layout.add(name + " knob under 44 px");
            }
        }
        check(data.isEmpty(), "E2 ids, ranges, defaults, steps, skews, units and choices are those of the satellite", data.joinIntoString("; "));
        layoutFaults(*c, "card.synth", layout);
        check(layout.isEmpty(), "E3 knobs of 44 px or more, captions whole, nothing overlaps or leaves its card", layout.joinIntoString("; "));
        check(editor->getLocalArea(c->getParentComponent(), c->getBox()) == juce::Rectangle<int>(24, 178, 1092, 480),
              "E3b the card spans the three CREATIVE cards, same height and line",
              editor->getLocalArea(c->getParentComponent(), c->getBox()).toString());

        check(c->getState() == EffectCard::State::Off && stateOf(proc) == untouched,
              "E4 opening SYNTH keeps state and starts bypassed");
        auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
        learn->setToggleState(true, juce::sendNotificationSync);
        const auto targets = firstOf<MidiLearnLayer>(*editor)->targets();
        for (auto* prm : satellite.getParameters()) {
            auto key = "synth_" + dynamic_cast<juce::AudioProcessorParameterWithID*>(prm)->paramID;
            if (std::none_of(targets.begin(), targets.end(), [&](const auto& t) { return t.paramId == key; }))
                missing.add(key);
        }
        learn->setToggleState(false, juce::sendNotificationSync);
        check(missing.isEmpty(), "E5 every Synth control is a Learn target", missing.joinIntoString(" "));

        const auto scaled = scaleFaults(*editor, shots, "synth-");
        check(scaled.isEmpty(), "E6 SYNTH at 100, 150 and 200 %: nothing lies on anything", scaled.joinIntoString("; "));

        // Connected status follows automation.
        auto* status = dynamic_cast<buzzrig::SynthStatus*>(c->control("status"));
        auto* voices = dynamic_cast<buzzrig::VoiceNotes*>(c->control("voices"));
        auto* envelope = dynamic_cast<buzzrig::EnvelopeReadout*>(c->control("envelope"));
        check(status && voices && envelope, "E7 envelope, voices and status read-outs exist");
        if (status && voices && envelope) {
            check(status->sourceText() == "AUDIO MONO: note tracking of input" && status->subText() == "SUB OCTAVE: -12st (ON)"
                      && voices->text(0) == "--",
                  "E8 the read-outs start from the defaults", status->sourceText() + " | " + status->subText());
            set(proc, P::kSynthBypass, 0);
            set(proc, "synth_mode", 1);
            set(proc, "synth_source", 1);
            set(proc, "synth_osc_wave", 2);
            juce::AudioBuffer<float> block(2, 64);
            block.clear();
            juce::MidiBuffer notes;
            notes.addEvent(juce::MidiMessage::noteOn(1, 40, 1.0f), 0);
            proc.processBlock(block, notes);
            tick(*editor);
            check(status->sourceText() == "MIDI POLY: up to 8 keys" && status->subText() == "SUB OCTAVE: OFF"
                      && voices->text(0) == "E2" && voices->text(3) == "--",
                  "E9 the read-outs follow automation and MIDI", status->sourceText() + " | " + voices->text(0));
            if (shots != juce::File()) writePng(*editor, shots.getChildFile("synth-working.png"));
        }
    }

    // ---------------- 16-ui-shell: page switch ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        auto* nav = firstOf<Nav>(*editor);
        auto button = [&](const char* id) { return dynamic_cast<juce::Button*>(byId(*editor, id)); };
        juce::StringArray withPages;
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            nav->onSelectTab(tab);
            juce::StringArray shown;
            shownIds(*editor, shown);
            for (auto& id : shown)
                if (id.contains("Page")) { withPages.addIfNotAlreadyThere(Nav::tabLabel(tab)); }
        }
        check(withPages.joinIntoString(" ") == "DRIVE AMP EQ IR POST-FX CREATIVE", "P1 the tabs with a second page, and no other",
              withPages.joinIntoString(" "));
        nav->onSelectTab(Nav::PostFx);
        auto* first = button("postFxPageTime");
        auto* second = button("postFxPageMod");
        check(first && second && editor->getLocalArea(first, first->getLocalBounds()) == juce::Rectangle<int>(756, 697, 144, 26)
                  && editor->getLocalArea(second, second->getLocalBounds()) == juce::Rectangle<int>(906, 697, 122, 26),
              "P2 the POST-FX page buttons stand in the common place beside the amp selector");
        if (first && second) {
            auto shows = [&](const char* id) { auto* c = byId(*editor, id); return c != nullptr && shownUnder(c, editor.get()); };
            const auto before = stateOf(proc);
            bool ok = first->getToggleState() && shows(P::kDlyOn) && !shows(P::kTremOn);
            second->onClick();
            ok = ok && second->getToggleState() && !first->getToggleState() && !shows(P::kDlyOn) && shows(P::kTremOn) && shows(P::kRdlOn);
            nav->onSelectTab(Nav::Amp);
            nav->onSelectTab(Nav::PostFx);
            ok = ok && shows(P::kTremOn); // the page stays while the window is open
            check(ok && stateOf(proc) == before, "P3 the buttons change the page and nothing in the project");
            editor = std::make_unique<BuzzRigEditor>(proc);
            nav = firstOf<Nav>(*editor);
            nav->onSelectTab(Nav::PostFx);
            check(shows(P::kDlyOn) && !shows(P::kTremOn), "P4 a new window starts on page 1: the page is not saved");
        }
        nav->onSelectTab(Nav::PreFx);
        tick(*editor);
        auto* steps = dynamic_cast<buzzrig::TranceGateSteps*>(byId(*editor, "tgStepEditor"));
        Gestures gestures;
        for (int i = 0; i < 32; ++i) proc.getAPVTS().getParameter(P::kTgStep[i])->addListener(&gestures);
        if (steps != nullptr) {
            const auto track = steps->trackBounds(2);
            steps->mouseDown(mouseAt(*steps, {track.getCentreX(), track.getCentreY()}));
            const bool open = gestures.begun == 1 && gestures.ended == 0;
            editor->showPostFxPage(1);
            check(open && gestures.ended == 1, "P5 a page switch ends a running step drag",
                  juce::String(gestures.begun) + " / " + juce::String(gestures.ended));
        }
        for (int i = 0; i < 32; ++i) proc.getAPVTS().getParameter(P::kTgStep[i])->removeListener(&gestures);

        juce::Component host;
        buzzrig::PageSwitch three(host, host, {{"a", "A", ""}, {"b", "B", ""}, {"c", "C", ""}}, 7);
        three.layout({0, 0, 1140, 524});
        std::vector<int> seen;
        three.onChange = [&](int page) { seen.push_back(page); };
        three.show(2);
        three.show(9);
        three.show(-1);
        check(seen == std::vector<int>{2, 2, 0} && three.page(0).isVisible() && !three.page(2).isVisible()
                  && byId(host, "c")->getRight() == buzzrig::PageSwitch::kRight && byId(host, "a")->getX() == 756,
              "P6 three pages: one shown, out-of-range clamped, buttons right-aligned");
    }

    // ---------------- 16-ui-shell: nothing on top of anything, on every tab and page ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* nav = firstOf<Nav>(*editor);
        juce::StringArray clash;
        auto scan = [&](const juce::String& name) {
            tick(*editor);
            std::vector<std::pair<juce::Rectangle<int>, juce::String>> boxes;
            collectBoxes(*editor, *editor, boxes, true);
            for (size_t i = 0; i < boxes.size(); ++i)
                for (size_t j = i + 1; j < boxes.size(); ++j) {
                    const auto x = boxes[i].first.getIntersection(boxes[j].first);
                    if (x.getWidth() > 3 && x.getHeight() > 0 && !(boxes[i].second.isEmpty() && boxes[j].second.isEmpty()))
                        clash.add(name + " " + boxes[i].second + " " + boxes[i].first.toString() + " / "
                                  + boxes[j].second + " " + boxes[j].first.toString());
                }
        };
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            nav->onSelectTab(tab);
            scan(Nav::tabLabel(tab));
        }
        nav->onSelectTab(Nav::PostFx);
        editor->showPostFxPage(1);
        scan("POST-FX 2");
        editor->showPostFxPage(2);
        scan("POST-FX 3");
        editor->showPostFxPage(0);
        nav->onSelectTab(Nav::Eq);
        for (int mode = 0; mode < 4; ++mode) {
            set(proc, P::kEqMode, static_cast<float>(mode));
            scan("EQ mode " + juce::String(mode));
        }
        for (const auto& more : kMorePages) { // 16-ui-tract
            nav->onSelectTab(more.tab);
            auto* first = dynamic_cast<juce::Button*>(byId(*editor, more.first));
            auto* second = dynamic_cast<juce::Button*>(byId(*editor, more.second));
            if (first == nullptr || second == nullptr) continue;
            second->onClick();
            scan(juce::String(Nav::tabLabel(more.tab)) + " 2");
            first->onClick();
        }
        set(proc, P::kEqMode, 0.0f);
        check(clash.isEmpty(), "T3d every tab and page: printed texts and controls do not lie on each other", clash.joinIntoString("; "));

        // the two overlaps that were seen on screen
        auto boxOf = [&](juce::Component* c) { return editor->getLocalArea(c, c->getLocalBounds()); };
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> boxes;
        nav->onSelectTab(Nav::Drive);
        tick(*editor);
        collectBoxes(*editor, *editor, boxes, false);
        juce::Rectangle<int> fuzzValue, bassTitle;
        auto* fuzz = byId(*editor, P::kFuzzOn);
        for (const auto& [area, name] : boxes) {
            if (fuzz != nullptr && area.getCentreX() > boxOf(fuzz).getX() - 126) {
                if (name == "BASS") bassTitle = area;
                if (name.endsWith("%")) fuzzValue = area;
            }
        }
        check(!fuzzValue.isEmpty() && !bassTitle.isEmpty() && bassTitle.getY() >= fuzzValue.getBottom(),
              "T3e DRIVE: the FUZZ readout ends above the caption BASS", fuzzValue.toString() + " / " + bassTitle.toString());
        set(proc, P::kEqMode, 2.0f);
        nav->onSelectTab(Nav::Eq);
        tick(*editor);
        boxes.clear();
        collectBoxes(*editor, *editor, boxes, false);
        juce::StringArray onCaption;
        for (int filter = 0; filter < 2; ++filter)
            for (const auto& [area, name] : boxes)
                if (area.intersects(BuzzRigEditor::sslSlopeCaption(filter)))
                    onCaption.add(juce::String(filter) + " " + name + " " + area.toString());
        check(onCaption.isEmpty(), "T3f EQ SSL: the two dB/OCT texts are clear of every label and control",
              onCaption.joinIntoString("; "));

        juce::String ids, added;
        int position = 0;
        for (auto* prm : proc.getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(prm))
                (position++ < 245 ? ids : added) << withId->paramID << ";";
        check(proc.getParameters().size() == position && ids.hashCode64() == 3840429282386718423LL,
              "T10 the first 245 parameters keep their number and order (07-drive-chain took the two lists of DRIVE away)",
              juce::String(position) + " / " + juce::String(ids.hashCode64()));
        check(added == "secPreFxOn;secPitchOn;secDriveOn;secModOn;limOn;limCeiling;preEqOn;"
                       "preEq1Freq;preEq1Q;preEq1Gain;preEq2Freq;preEq2Q;preEq2Gain;preEq3Freq;preEq3Q;preEq3Gain;"
                       "hm2On;hm2Drive;hm2Bass;hm2Treble;hm2Level;subLevel;eqPosition;"
                       "radio_low_cut;radio_high_cut;radio_drive;radio_mode;radio_mono;radio_noise;radio_mix;radio_bypass;"
                       "glitch_mode;glitch_rate;glitch_grain_len;glitch_pitch_drop;glitch_chaos;glitch_filter;glitch_mix;glitch_sync_daw;glitch_bypass;"
                       "glitch_free_bpm;glitch_smooth;glitch_seed;cabDynamics;"
                       "cabAMute;cabASolo;cabBMute;cabBSolo;"
                       "cabCOn;cabCLevel;cabCPan;cabCDelay;cabCPhase;cabCHpf;cabCLpf;cabCMute;cabCSolo;"
                       "cabDOn;cabDLevel;cabDPan;cabDDelay;cabDPhase;cabDHpf;cabDLpf;cabDMute;cabDSolo;"
                       "cabEOn;cabELevel;cabEPan;cabEDelay;cabEPhase;cabEHpf;cabELpf;cabEMute;cabESolo;"
                       "cabFOn;cabFLevel;cabFPan;cabFDelay;cabFPhase;cabFHpf;cabFLpf;cabFMute;cabFSolo;"
                       "mv_key;mv_scale;mv_voices;mv_detune;mv_mix;mv_mode;mv_humanize;mv_bypass;mv_position;"
                       "synth_osc_wave;synth_cutoff;synth_resonance;synth_env_mod;synth_attack;synth_decay;synth_sustain;"
                       "synth_release;synth_mode;synth_mix;synth_bypass;synth_slope;synth_source;irBallOn;irBallRotation;irBallTilt;irBallFocus;"
                       "flanger_on;flanger_rate;flanger_depth;flanger_feedback;flanger_mix;airMix;"
                       "sfreeze_on;sfreeze_hold;sfreeze_level;sfreeze_attack;sfreeze_release;"
                       "cloud_on;cloud_density;cloud_size;cloud_spread;cloud_mix;"
                       "crush_on;crush_bits;crush_rate;crush_mix;boostOn;boostLevel;boostGain;boostDelay;"
                       "pedalNam2On;pedalNam2In;pedalNam2Out;pedalNam3On;pedalNam3In;pedalNam3Out;pedalNam4On;pedalNam4In;pedalNam4Out;"
                       "mv_v1_on;mv_v1_degree;mv_v1_semitones;mv_v1_level;mv_v1_pan;mv_v1_detune;mv_v1_delay;"
                       "mv_v2_on;mv_v2_degree;mv_v2_semitones;mv_v2_level;mv_v2_pan;mv_v2_detune;mv_v2_delay;"
                       "mv_v3_on;mv_v3_degree;mv_v3_semitones;mv_v3_level;mv_v3_pan;mv_v3_detune;mv_v3_delay;"
                       "mv_v4_on;mv_v4_degree;mv_v4_semitones;mv_v4_level;mv_v4_pan;mv_v4_detune;mv_v4_delay;", "T10b new parameters only at the end", added);

        if (argc > 1)
            for (int pct : {150, 200}) { // the tabs this card changed, at the other scales
                editor->setUiScale(pct);
                const std::pair<int, const char*> changed[] = {{Nav::Synth, "synth"}, {Nav::Drive, "drive"}, {Nav::Eq, "eq-ssl"},
                                                               {Nav::Creative, "creative"}, {Nav::PostFx, "postfx"}};
                for (const auto& [tab, name] : changed) {
                    nav->onSelectTab(tab);
                    tick(*editor);
                    writePng(*editor, shots.getChildFile(juce::String(name) + "-" + juce::String(pct) + ".png"));
                }
                editor->showPostFxPage(1);
                tick(*editor);
                writePng(*editor, shots.getChildFile("postfx2-" + juce::String(pct) + ".png"));
                editor->showPostFxPage(0);
                editor->setUiScale(100);
            }
    }

    // ---------------- EQ tab: first frame, texts ----------------
    for (int mode : {0, 2}) {
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kEqMode, static_cast<float>(mode));
        set(proc, P::kDoublerLayout, mode == 0 ? 0.0f : 1.0f);
        auto editor = std::make_unique<BuzzRigEditor>(proc); // no timer tick on purpose
        const juce::String m = " (eqMode " + juce::String(mode) + ")";
        auto* selector = firstOf<buzzrig::EqModeSelector>(*editor);
        check(selector != nullptr && selector->getMode() == mode, "Q1 model highlight matches the shown pane at once" + m,
              selector != nullptr ? juce::String(selector->getMode()) : juce::String());
        auto* doubler = dynamic_cast<juce::ComboBox*>(byId(*editor, P::kDoublerLayout));
        const juce::String expected = mode == 0 ? "Doubler: after Cab (Legacy)" : "Doubler: end of chain (Studio)";
        check(doubler != nullptr && doubler->getText() == expected && doubler->getSelectedId() == (mode == 0 ? 1 : 2),
              "Q2 Doubler position shows the choice" + m, doubler != nullptr ? doubler->getText() : juce::String());
        const auto dot = juce::String::charToString(0x00b7), stray = juce::String::charToString(0x00c2);
        const auto status = BuzzRigEditor::eqCurveStatus(mode, false);
        juce::Button* type = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* button = dynamic_cast<juce::Button*>(child))
                    if (button->getButtonText().endsWith("BLACK")) type = button;
                find(*child);
            }
        };
        find(*editor);
        check(status.contains(dot) && !status.contains(stray) && type != nullptr && type->getButtonText().contains(dot)
                  && !type->getButtonText().contains(stray),
              "Q3 middle dot without a stray letter: curve label and SSL type switch" + m, status);
    }

    // ---------------- tab switching and the editor do not change the sound ----------------
    {
        BuzzRigProcessor a, b;
        for (auto* p : {&a, &b}) {
            set(*p, P::kDlyOn, 1.0f);
            set(*p, P::kRevOn, 1.0f);
            set(*p, P::kChug, 60.0f);
            prepare(*p);
        }
        auto editor = std::make_unique<BuzzRigEditor>(b);
        auto* nav = firstOf<buzzrig::SignalChainNavBar>(*editor);
        g_allocs = 0;
        const auto ref = render(a, 60);
        const auto got = render(b, 60, [&](int block, juce::MidiBuffer&) { nav->onSelectTab(block % Nav::kTabs); });
        check(ref == got, "S1 output is bit-identical while tabs are switched");
    }

    // ---------------- MIDI Learn ----------------
    {
        BuzzRigProcessor proc, ref;
        prepare(proc);
        prepare(ref);
        auto& learn = proc.getMidiLearn();
        check(learn.arm(P::kOutputGain), "M1 arm a parameter");
        for (int protectedCc : {1, 11, 0, 32, 120, 123})
            render(proc, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(protectedCc, 100), 0); });
        check(learn.ccFor(P::kOutputGain) == -1 && learn.armedParam() == P::kOutputGain,
              "M2 CC1 / CC11 / bank / channel-mode messages never take an assignment");
        check(!learn.set(1, P::kOutputGain) && !learn.set(11, P::kAmpGain), "M3 a restored map cannot claim CC1 / CC11");
        render(proc, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(1, 0), 0); });
        render(ref, 8);
        learn.disarm();
        proc.performHousekeeping();
        check(get(proc, P::kWowPedal) < 0.5f, "M4 CC1 still drives the WOW pedal");

        // the learned value is heard in the very block that carries the CC, before any message-thread step
        BuzzRigProcessor x, y;
        prepare(x);
        prepare(y);
        x.getMidiLearn().arm(P::kOutputGain);
        const float target = y.getAPVTS().getParameter(P::kOutputGain)->convertFrom0to1(96.0f / 127.0f);
        g_allocs = 0;
        const auto viaCc = render(x, 20, [&](int block, juce::MidiBuffer& m) { if (block == 5) m.addEvent(cc(20, 96), 3); });
        const auto allocs = g_allocs.load();
        const auto viaParam = render(y, 20, [&](int block, juce::MidiBuffer&) { if (block == 5) set(y, P::kOutputGain, target); });
        check(viaCc == viaParam, "M5 learned CC = same audio as setting the parameter in that block");
        check(allocs == 0, "M6 no operator new in processBlock with MIDI Learn", juce::String(allocs));
        check(x.getMidiLearn().ccFor(P::kOutputGain) == 20 && std::abs(get(x, P::kOutputGain)) < 0.01f,
              "M7 assigned; parameter not yet published from the audio thread");
        x.performHousekeeping();
        check(std::abs(get(x, P::kOutputGain) - target) < 0.01f, "M8 housekeeping publishes the value to the parameter",
              juce::String(get(x, P::kOutputGain), 2));
        set(x, P::kOutputGain, -3.0f);
        const auto after = render(x, 2);
        check(std::abs(get(x, P::kOutputGain) + 3.0f) < 0.01f, "M9 after publishing, the parameter owns the value again");

        x.getMidiLearn().set(21, P::kOutputGain);
        check(x.getMidiLearn().ccFor(P::kOutputGain) == 21 && x.getMidiLearn().mappings().size() == 1, "M10 one CC per parameter");
        x.getMidiLearn().set(21, P::kPreFxSecOn);
        check(x.getMidiLearn().ccFor(P::kOutputGain) == -1 && x.getMidiLearn().ccFor(P::kPreFxSecOn) == 21, "M11 one parameter per CC");
        render(x, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(21, 0), 0); });
        x.performHousekeeping();
        check(get(x, P::kPreFxSecOn) < 0.5f, "M12 bool parameter: value < 64 = off");
        render(x, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(21, 127), 0); });
        x.performHousekeeping();
        check(get(x, P::kPreFxSecOn) > 0.5f, "M13 bool parameter: value >= 64 = on");

        // closed window: the map comes back with the project and works without any editor
        x.getMidiLearn().set(22, P::kPitchHq);
        const auto saved = stateOf(x);
        BuzzRigProcessor z;
        z.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        prepare(z);
        check(z.getMidiLearn().ccFor(P::kPreFxSecOn) == 21 && z.getMidiLearn().ccFor(P::kPitchHq) == 22, "M14 map restored with the state");
        const int liveLatency = z.getLatencySamples();
        render(z, 2, [&](int block, juce::MidiBuffer& m) { if (block == 0) m.addEvent(cc(22, 127), 0); });
        z.performHousekeeping();
        check(get(z, P::kPitchHq) > 0.5f && z.getLatencySamples() > liveLatency, "M15 closed window: CC switches HQ and PDC follows",
              juce::String(liveLatency) + " -> " + juce::String(z.getLatencySamples()));
        BuzzRigProcessor fresh;
        const auto plain = stateOf(fresh);
        z.setStateInformation(plain.getData(), static_cast<int>(plain.getSize()));
        check(z.getMidiLearn().mappings().empty(), "M16 a state without a map clears the previous one");

        // learn layer in the editor
        BuzzRigProcessor u;
        prepare(u);
        auto editor = std::make_unique<BuzzRigEditor>(u);
        auto* nav = firstOf<buzzrig::SignalChainNavBar>(*editor);
        auto* button = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
        auto* layer = firstOf<MidiLearnLayer>(*editor);
        check(button && layer && !layer->isVisible(), "M17 MIDI button; layer hidden by default");
        nav->onSelectTab(Nav::Amp);
        button->setToggleState(true, juce::sendNotificationSync);
        auto has = [&](const juce::String& id) {
            for (const auto& t : layer->targets()) if (t.paramId == id) return true;
            return false;
        };
        check(layer->isVisible() && has(P::kAmpGain) && has(P::kInputGain) && !has(P::kOdDrive),
              "M18 targets = controls of the open tab and the top bar", juce::String(static_cast<int>(layer->targets().size())));
        layer->onPick(P::kAmpGain, false);
        render(u, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(30, 64), 0); });
        u.performHousekeeping();
        nav->onSelectTab(Nav::Amp);
        bool tagged = false;
        for (const auto& t : layer->targets()) tagged = tagged || (t.paramId == P::kAmpGain && t.cc == 30);
        check(tagged, "M19 the assigned CC is shown on the control");
        if (argc > 1) writePng(*editor, shots.getChildFile("midi-learn.png"));
        check(has(P::kAmpChannel) && has(P::kStereoIn), "M19b amp channel switcher and input mode are targets");
        nav->onSelectTab(Nav::Pitch);
        check(has(P::kWowPedal) && has(P::kWowMode) && has(P::kWowMix) && has(P::kOctOn) && has(P::kOct1) && has(P::kSecPitchOn)
                  && !has(P::kPhsrRate), "M19c PITCH: WOW, OCT and the section switch are targets");
        nav->onSelectTab(Nav::Mod);
        check(has(P::kPhsrRate) && has(P::kPhsrOn) && has(P::kChrMix) && has(P::kSecModOn) && !has(P::kWowPedal),
              "M19d MOD: Phaser, Chorus and the section switch are targets");
        if (argc > 1) writePng(*editor, shots.getChildFile("midi-learn-mod.png"));
        nav->onSelectTab(Nav::PreFx);
        check(has(P::kSecPreFxOn) && !has(P::kWowPedal) && !has(P::kPhsrRate), "M19e PRE-FX: only its section switch");
        nav->onSelectTab(Nav::Amp);
        layer->onPick(P::kAmpGain, true);
        check(u.getMidiLearn().ccFor(P::kAmpGain) == -1, "M20 right-click forgets");
        layer->onPick(P::kAmpBass, false);
        button->setToggleState(false, juce::sendNotificationSync);
        check(!layer->isVisible() && u.getMidiLearn().armedParam().isEmpty(), "M21 closing learn mode disarms");
    }

    // ---------------- typed values and keyboard ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto typed = [&](const char* id, const juce::String& text, float expected, float tolerance) {
            const bool ok = editor->typeKnobValue(id, text);
            check(ok && std::abs(get(proc, id) - expected) <= tolerance, "N " + juce::String(id) + " <- \"" + text + "\"",
                  juce::String(get(proc, id), 3));
        };
        typed(P::kInputGain, "-3,5 dB", -3.5f, 0.01f);
        typed(P::kInputGain, "+12", 12.0f, 0.01f);
        typed(P::kInputGain, "999", 24.0f, 0.01f);
        typed(P::kRevHighCut, "4.5k", 4500.0f, 1.0f);
        typed(P::kDlyTime, "333 ms", 333.0f, 1.0f);
        typed(P::kApiHmfFreq, "3 kHz", 2.0f, 0.01f);
        typed(P::kNeveMidFreq, "1.6 kHz", 2.0f, 0.01f);
        typed(P::kSslLpf, "8 kHz", 8000.0f, 60.0f);
        typed(P::kSslHpf, "OUT", 16.0f, 4.0f);
        typed(P::kShimmerDecay, "7", 7.0f, 0.1f);
        set(proc, P::kInputGain, 2.0f);
        check(!editor->typeKnobValue(P::kInputGain, "loud") && std::abs(get(proc, P::kInputGain) - 2.0f) < 0.01f,
              "N11 text without a number changes nothing");

        juce::Slider* input = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* s = dynamic_cast<juce::Slider*>(child))
                    if (std::abs(s->getMaximum() - 24.0) < 0.01 && std::abs(s->getValue() - 2.0) < 0.01) input = s;
                find(*child);
            }
        };
        find(*editor);
        check(input != nullptr && input->getWantsKeyboardFocus(), "K1 knobs take keyboard focus");
        if (input) {
            input->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
            check(get(proc, P::kInputGain) > 2.0f, "K2 arrow key steps the value", juce::String(get(proc, P::kInputGain), 2));
            input->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            juce::Label* editing = nullptr;
            for (auto* child : input->getParentComponent()->getChildren())
                if (auto* l = dynamic_cast<juce::Label*>(child))
                    if (l->isBeingEdited()) editing = l;
            check(editing != nullptr, "K3 Return opens numeric entry");
            if (editing) {
                editing->getCurrentTextEditor()->setText("-6", false);
                editing->hideEditor(false);
                check(std::abs(get(proc, P::kInputGain) + 6.0f) < 0.01f, "K4 typed text is applied on commit");
            }
        }
    }

    // ---------------- Chug Sub Mix stops at 50 % (04-sub-limit, R8) ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kChugAdvSubMix, 70.0f);
        const auto before = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* open = dynamic_cast<juce::Button*>(byId(*editor, "chugAdv"));
        if (open) { open->setToggleState(true, juce::dontSendNotification); open->onClick(); }
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.4, false); // timers and async updates (macOS)
        juce::Slider* s = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* k = dynamic_cast<juce::Slider*>(child))
                    if (k->getTooltip().startsWith("SUB MIX")) s = k;
                find(*child);
            }
        };
        find(*editor);
        check(open != nullptr && s != nullptr, "SM1 Sub Mix knob found");
        check(get(proc, P::kChugAdvSubMix) == 70.0f && stateOf(proc) == before,
              "SM2 opening the editor does not rewrite Sub Mix 70 %", juce::String(get(proc, P::kChugAdvSubMix)));
        if (s) {
            check(s->getMinimum() == 0.0 && s->getMaximum() == 50.0 && s->getValue() == 50.0, "SM3 knob is 0..50 and shows 50",
                  juce::String(s->getMaximum()) + " / " + juce::String(s->getValue()));
            auto readout = [&](const juce::String& text) {
                for (auto* child : s->getParentComponent()->getChildren())
                    if (auto* l = dynamic_cast<juce::Label*>(child))
                        if (l->getText() == text) return true;
                return false;
            };
            check(readout("50%") && !readout("70%"), "SM4 readout shows 50%, not 70%");
            const auto now = juce::Time::getCurrentTime();
            auto event = [&](int seconds) {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {10.0f, 10.0f}, juce::ModifierKeys(), 0.0f,
                                        0.0f, 0.0f, 0.0f, 0.0f, s, s, now + juce::RelativeTime::seconds(seconds), {10.0f, 10.0f},
                                        now, 1, false);
            };
            s->mouseWheelMove(event(0), {0.0f, 0.5f, false, false, false});
            s->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
            check(get(proc, P::kChugAdvSubMix) == 70.0f, "SM5 wheel / arrow up at the top keep the stored 70 %",
                  juce::String(get(proc, P::kChugAdvSubMix)));
            s->mouseWheelMove(event(1), {0.0f, -0.5f, false, false, false});
            check(get(proc, P::kChugAdvSubMix) < 50.0f, "SM6 wheel down writes a value below 50");
            editor->typeKnobValue(P::kChugAdvSubMix, "80");
            check(get(proc, P::kChugAdvSubMix) == 50.0f, "SM7 typed 80 is limited to 50", juce::String(get(proc, P::kChugAdvSubMix)));
            editor->typeKnobValue(P::kChugAdvSubMix, "30 %");
            check(get(proc, P::kChugAdvSubMix) == 30.0f && readout("30%"), "SM8 typed 30 is applied",
                  juce::String(get(proc, P::kChugAdvSubMix)));
            set(proc, P::kChugAdvSubMix, 70.0f);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.1, false);
            check(s->getValue() == 50.0 && get(proc, P::kChugAdvSubMix) == 70.0f, "SM9 automation above 50 parks the knob at 50 only");
            s->mouseDoubleClick(event(2));
            check(get(proc, P::kChugAdvSubMix) == 0.0f, "SM10 double click resets to 0 %", juce::String(get(proc, P::kChugAdvSubMix)));
        }
    }

    // ---------------- Chug Sub Mix knob only for projects that use it (04-sub-remove, R10) ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        std::unique_ptr<BuzzRigEditor> editor;
        juce::Slider* sub = nullptr;
        auto pump = [] { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.4, false); };
        auto open = [&] {
            editor.reset();
            editor = std::make_unique<BuzzRigEditor>(proc);
            auto* adv = dynamic_cast<juce::Button*>(byId(*editor, "chugAdv"));
            if (adv) { adv->setToggleState(true, juce::dontSendNotification); adv->onClick(); }
            sub = nullptr;
            std::function<void(juce::Component&)> find = [&](juce::Component& c) {
                for (auto* child : c.getChildren()) {
                    if (auto* k = dynamic_cast<juce::Slider*>(child))
                        if (k->getTooltip().startsWith("SUB MIX")) sub = k;
                    find(*child);
                }
            };
            find(*editor);
            pump();
        };
        // Knobs of the overlay: `n` shown, evenly spread over the panel, nothing overlapping, titles follow the knobs.
        auto layout = [&](int n) {
            auto* panel = sub->getParentComponent();
            std::vector<juce::Slider*> knobs;
            std::vector<juce::Component*> parts;
            int subTitles = 0;
            for (auto* child : panel->getChildren()) {
                if (!child->isVisible()) continue;
                parts.push_back(child);
                if (auto* k = dynamic_cast<juce::Slider*>(child)) knobs.push_back(k);
                if (auto* l = dynamic_cast<juce::Label*>(child))
                    if (l->getText() == "SUB MIX") ++subTitles;
            }
            bool ok = static_cast<int>(knobs.size()) == n && subTitles == (n == 5 ? 1 : 0);
            for (size_t i = 0; ok && i < knobs.size(); ++i)
                ok = std::abs(knobs[i]->getBounds().getCentreX() - (2 * static_cast<int>(i) + 1) * panel->getWidth() / (2 * n)) <= 1;
            for (size_t i = 0; ok && i < parts.size(); ++i)
                for (size_t j = i + 1; ok && j < parts.size(); ++j)
                    ok = !parts[i]->getBounds().intersects(parts[j]->getBounds());
            return ok;
        };
        auto load = [&](float subValue) {
            BuzzRigProcessor other;
            set(other, P::kChugAdvSubMix, subValue);
            juce::MemoryBlock block;
            other.getStateInformation(block);
            proc.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
            pump();
        };
        auto shot = [&](const char* name) {
            if (shots != juce::File()) writePng(*editor, shots.getChildFile(name));
        };

        auto before = stateOf(proc);
        open();
        check(sub != nullptr && !sub->isVisible() && layout(4), "SV1 Sub 0 %: no knob, four knobs spread evenly");
        check(stateOf(proc) == before, "SV2 opening the editor at 0 % changes nothing");
        shot("chugadv-buzzrig-sub0.png");
        if (sub) {
            set(proc, P::kChugAdvSubMix, 30.0f);
            pump();
            check(sub->isVisible() && layout(5), "SV3 automation above 0 shows the knob");
            before = stateOf(proc);
            open();
            check(sub->isVisible() && layout(5) && stateOf(proc) == before, "SV4 Sub 30 %: knob shown at open, nothing changes");
            shot("chugadv-buzzrig-sub30.png");
            set(proc, P::kChugAdvSubMix, 0.0f);
            pump();
            check(sub->isVisible() && layout(5), "SV5 turned down to 0 % the knob stays until the window closes");
            open();
            check(!sub->isVisible() && layout(4), "SV6 reopened at 0 % the knob is gone");
            load(30.0f);
            check(sub->isVisible() && layout(5), "SV7 state with 30 % loaded into the open window shows the knob");
            load(0.0f);
            check(!sub->isVisible() && layout(4), "SV8 state with 0 % loaded into the open window hides it");
            set(proc, P::kChugAdvSubMix, 30.0f);
            pump();
            proc.setCurrentProgram((proc.getCurrentProgram() + 1) % proc.getNumPrograms());
            pump();
            check(!sub->isVisible() && layout(4), "SV9 factory preset (Sub 0 %) hides the knob");
        }
    }

    // ---------------- window scale ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true); // hit testing needs a visible root
        for (int pct : {150, 200, 100}) {
            editor->setUiScale(pct);
            check(editor->getWidth() == 1140 * pct / 100 && editor->getHeight() == 780 * pct / 100,
                  "Z window size at " + juce::String(pct) + " %", editor->getBounds().toString());
            // the control under a scaled point is the same control
            auto* scaleButton = byId(*editor, "uiScale");
            const auto centre = editor->getLocalArea(scaleButton, scaleButton->getLocalBounds()).getCentre();
            check(editor->getComponentAt(centre) == scaleButton, "Z hit test at " + juce::String(pct) + " %", centre.toString());
            auto* nav = firstOf<Nav>(*editor);
            bool onBar = true;
            for (int i = 0; i < Nav::kTabs; ++i) {
                const auto at = nav->getSlotBounds(i).getCentre().toInt();
                auto* hit = editor->getComponentAt(editor->getLocalPoint(nav, at));
                if (hit != nav) { onBar = false; std::cout << "      tab " << i << " hits " << (hit == nullptr ? juce::String("nothing") : hit->getComponentID() + " " + hit->getBounds().toString()) << "\n"; }
            }
            check(onBar, "Z all twelve tabs are hit at " + juce::String(pct) + " %");
            if (argc > 1) writePng(*editor, shots.getChildFile("scale-" + juce::String(pct) + ".png"));
        }
        editor->setUiScale(150);
        const auto saved = stateOf(proc);
        editor.reset();
        BuzzRigProcessor other;
        other.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        auto reopened = std::make_unique<BuzzRigEditor>(other);
        check(reopened->getWidth() == 1710, "Z4 scale restored with the project", juce::String(reopened->getWidth()));
    }

    // ---------------- 24-rig-ab: sides A and B of the whole rig ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto closed = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true);
        std::array<juce::Button*, 4> b{};
        for (size_t i = 0; i < 4; ++i) b[i] = dynamic_cast<juce::Button*>(byId(*editor, std::array{"rigA", "rigB", "rigCopyAB", "rigCopyBA"}[i]));
        auto* info = dynamic_cast<juce::Label*>(byId(*editor, "rigAbInfo"));
        check(b[0] && b[1] && b[2] && b[3] && info, "AB1 the four buttons and the note exist");
        if (b[0] && b[1] && b[2] && b[3] && info) {
            check(stateOf(proc) == closed && b[0]->getToggleState() && !b[1]->getToggleState() && b[2]->isEnabled() && !b[3]->isEnabled()
                      && info->getText().isEmpty() && b[1]->getButtonText().endsWith("EMPTY") && b[1]->getTooltip().contains("empty"), "AB2 new project: A plays, B is shown as empty", info->getText());
            b[1]->onClick();
            check(proc.getAbStatus().active == 1 && b[1]->getToggleState() && !b[0]->getToggleState() && b[3]->isEnabled() && info->getText().isEmpty(),
                  "AB3 a click on the empty B: it plays a copy");
            set(proc, P::kAmpGain, 2.0f);
            b[0]->onClick();
            juce::Thread::sleep(260); // no audio for a while: exchanged without waiting for a fade
            tick(*editor);
            check(proc.getAbStatus().active == 0 && get(proc, P::kAmpGain) > 2.5f, "AB4 back on A with its own knobs");
            b[3]->onClick();
            dynamic_cast<juce::Button*>(byId(*editor, "rigCopyConfirm"))->onClick(); // 16-ui-rig-safe: A is in use
            tick(*editor);
            check(proc.getAbStatus().active == 0 && std::abs(get(proc, P::kAmpGain) - 2.0f) < 0.01f, "AB5 B > A brings B onto the playing side");
            // a file that is gone: the reason stands next to the buttons
            auto xml = juce::AudioProcessor::getXmlFromBinary(stateOf(proc).getData(), static_cast<int>(stateOf(proc).getSize()));
            auto* cab = xml->getChildByName("AB_SIDES")->getFirstChildElement()->getChildByName("CAB_SLOTS")->getFirstChildElement();
            cab->setAttribute("isCustomIr", true);
            cab->setAttribute("filePath", "/no/such/Vintage 4x12.wav");
            cab->setAttribute("displayName", "Vintage 4x12");
            juce::MemoryBlock gone;
            juce::AudioProcessor::copyXmlToBinary(*xml, gone);
            proc.setStateInformation(gone.getData(), static_cast<int>(gone.getSize()));
            b[1]->onClick();
            check(proc.getAbStatus().active == 0 && b[0]->getToggleState() && info->getText() == "Missing IR: Vintage 4x12" && info->getTooltip() == info->getText(),
                  "AB6 a missing file keeps A and is named", info->getText());
            {   // 24-relink: the same file in the list
                tick(*editor);
                auto* open = dynamic_cast<juce::Button*>(byId(*editor, "missingOpen"));
                auto* panel = byId(*editor, "missingPanel");
                check(open != nullptr && panel != nullptr && open->isVisible() && open->getButtonText() == "MISSING FILES (1)" && !panel->isVisible(),
                      "RL1 a missing file: the button is there with the number", open != nullptr ? open->getButtonText() : juce::String());
                if (open != nullptr && panel != nullptr) {
                    juce::StringArray hidden;
                    for (int pct : {150, 200, 100}) {
                        editor->setUiScale(pct);
                        if (editor->getComponentAt(editor->getLocalArea(open, open->getLocalBounds()).getCentre()) != open) hidden.add(juce::String(pct));
                    }
                    for (auto* sibling : open->getParentComponent()->getChildren())
                        if (auto* nav = dynamic_cast<buzzrig::SignalChainNavBar*>(sibling))
                            for (int i = 0; i < buzzrig::SignalChainNavBar::kTabs; ++i)
                                if (nav->getSlotBounds(i).translated(static_cast<float>(nav->getX()), static_cast<float>(nav->getY())).intersects(open->getBounds().toFloat()))
                                    hidden.add("over " + juce::String(buzzrig::SignalChainNavBar::tabLabel(i)));
                    check(hidden.isEmpty(), "RL2 it can be clicked at 100, 150 and 200 % and covers no tab", hidden.joinIntoString(", "));
                    open->onClick();
                    check(panel->isVisible(), "RL3 a click opens the list");
                    if (shots != juce::File()) {
                        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("rl-ui/Vintage 4x12.wav");
                        file.getParentDirectory().createDirectory();
                        juce::AudioBuffer<float> ir(1, 64);
                        ir.clear();
                        ir.setSample(0, 0, 0.8f);
                        file.deleteFile();
                        juce::WavAudioFormat wav;
                        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), 48000.0, 1, 24, {}, 0));
                        writer->writeFromAudioSampleBuffer(ir, 0, 64);
                        writer.reset();
                        proc.startRelink(file.getParentDirectory(), proc.getMissingFiles());
                        for (int i = 0; i < 200 && proc.getRelinkStatus().searching; ++i) { juce::Thread::sleep(10); tick(*editor); }
                        writePng(*editor, shots.getChildFile("missing-files.png"));
                        file.getParentDirectory().deleteRecursively();
                    }
                    auto* close = dynamic_cast<juce::Button*>(byId(*editor, "missingClose"));
                    close->onClick();
                    tick(*editor);
                    check(!panel->isVisible() && open->isVisible() && proc.getMissingFiles().size() == 1, "RL4 CLOSE changes nothing");
                    proc.setStateInformation(closed.getData(), static_cast<int>(closed.getSize()));
                    tick(*editor);
                    check(!open->isVisible(), "RL5 a project with all its files: no button");
                    proc.setStateInformation(gone.getData(), static_cast<int>(gone.getSize()));
                    tick(*editor);
                    b[1]->onClick();
                }
            }
            juce::StringArray cut;
            for (int pct : {150, 200, 100}) {
                editor->setUiScale(pct);
                for (auto* button : b) {
                    const auto centre = editor->getLocalArea(button, button->getLocalBounds()).getCentre();
                    if (button->isVisible() && editor->getComponentAt(centre) != button) cut.add(button->getComponentID() + " not hit at " + juce::String(pct));
                }
                for (auto* button : b)
                    for (auto* other : button->getParentComponent()->getChildren())
                        if (other != button && other->isVisible() && !other->getBounds().contains(button->getBounds()) && other->getBounds().intersects(button->getBounds()))
                            cut.add(button->getComponentID() + " over " + other->getComponentID());
                if (argc > 1) writePng(*editor, shots.getChildFile("rig-ab-" + juce::String(pct) + ".png"));
            }
            check(cut.isEmpty(), "AB7 hit and free of overlaps at 100, 150 and 200 %", cut.joinIntoString("; "));
        }
    }

    // ---------------- 16-tooltips ----------------
    {
        using buzzrig::TipWindow;
        BuzzRigProcessor proc;
        prepare(proc);
        const auto before = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true); // for the hit test
        auto& canvas = *editor->getChildComponent(0);
        std::vector<juce::Component*> all;
        collectAll(*editor, all);
        int windows = 0;
        for (auto* c : all) windows += dynamic_cast<juce::TooltipWindow*>(c) != nullptr ? 1 : 0;
        auto* tips = firstOf<TipWindow>(*editor);
        check(windows == 1 && tips != nullptr && tips->getParentComponent() == &canvas && !tips->isVisible(),
              "TT1 one tooltip window inside the editor, hidden until needed", juce::String(windows));
        if (tips != nullptr) {
            auto press = [&](const char* id) {
                auto* b = dynamic_cast<juce::Button*>(byId(*editor, id));
                if (b == nullptr) return;
                if (b->getClickingTogglesState()) b->setToggleState(!b->getToggleState(), juce::dontSendNotification);
                b->onClick();
            };
            juce::StringArray seen, faults, jargon;
            auto* nav = firstOf<Nav>(*editor);
            juce::StringArray spotTexts, spotsDone;
            auto checkShown = [&](int pct, const juce::String& where) {
                auto checkTip = [&](juce::Component* c, juce::Point<int> pointer, juce::Rectangle<int> place) {
                    const auto text = tipOf(*c);
                    const auto name = where + " " + juce::String(pct) + ": " + text.substring(0, 40);
                    const auto spot = c->localPointToGlobal(pointer);
                    tips->displayTip(spot, text);
                    const auto tip = tips->getBounds();
                    if (!tips->isVisible() || !canvas.getLocalBounds().contains(tip)) faults.add("outside " + name + " " + tip.toString());
                    if (tip.intersects(canvas.getLocalArea(c, place))) faults.add("covers its control " + name);
                    // the printed text, laid out again in the room it has
                    const auto text_ = TipWindow::layout(text);
                    if (text_.getWidth() > static_cast<float>(tip.getWidth() - 2 * TipWindow::kPadX) + 0.5f
                        || text_.getHeight() > static_cast<float>(tip.getHeight() - 2 * TipWindow::kPadY) + 0.5f
                        || printedGlyphs(text_) < text.removeCharacters(" ").length()) faults.add("cut " + name);
                    if (editor->getLocalArea(&canvas, tip).getWidth() < tip.getWidth() * pct / 100 - 1) faults.add("not scaled " + name);
                    if (canvas.getComponentAt(tip.getCentre()) == tips) faults.add("takes the pointer " + name);
                    tips->hideTip();
                    if (tips->isVisible()) faults.add("stays " + name);
                    // the lettering of a control is no jargon: "HPF: cuts lows ..."
                    if (seen.addIfNotAlreadyThere(text))
                        for (const char* word : {"chugAdv", "smp", "<->", "STFT", "HPF", "LFO", "hysteresis", "processBlock", "PDC and", "dry"})
                            if (text.fromFirstOccurrenceOf(":", false, false).contains(word) || (text.contains(word) && !text.contains(":")))
                                jargon.add(juce::String(word) + " in " + text);
                };
                for (auto* c : tipOwners(*editor)) checkTip(c, c->getLocalBounds().getCentre(), c->getLocalBounds());
                // 16-tooltips-fill: the places inside controls that are painted as one component, once per scale: they are the same on every tab
                for (auto* c : all) {
                    auto* spots = dynamic_cast<buzzrig::SpotTips*>(c);
                    if (spots == nullptr || !shownUnder(c, editor.get()) || !spotsDone.addIfNotAlreadyThere(juce::String(pct) + " " + c->getBounds().toString())) continue;
                    juce::StringArray here;
                    for (int y = 3; y < c->getHeight(); y += 8)
                        for (int x = 3; x < c->getWidth(); x += 8) {
                            if (editor->getComponentAt(editor->getLocalPoint(c, juce::Point<int>(x, y))) != c) continue; // under a panel
                            c->mouseMove(mouseAt(*c, juce::Point<int>(x, y).toFloat()));
                            if (const auto text = tipOf(*c); text.isEmpty() || !here.addIfNotAlreadyThere(text)) continue;
                            if (spots->tipArea().isEmpty() || !c->getLocalBounds().contains(spots->tipArea())) faults.add("place " + tipOf(*c));
                            checkTip(c, {x, y}, spots->tipArea());
                            spotTexts.addIfNotAlreadyThere(tipOf(*c));
                        }
                    c->mouseExit(mouseAt(*c, {}));
                    if (tipOf(*c).isNotEmpty()) faults.add("stays after the pointer has left " + tipOf(*c));
                }
            };
            for (int pct : {100, 150, 200}) {
                editor->setUiScale(pct);
                for (int tab = 0; tab < Nav::kTabs; ++tab) {
                    nav->onSelectTab(tab);
                    tick(*editor);
                    juce::StringArray pages;
                    for (auto* id : {"drivePageMore", "ampPageMore", "cabPageBall", "cabPageMore", "eqPageMore", "postFxPageMod", "postFxPageHold", "creativePageMore",
                                     "drivePageMain", "ampPageMain", "cabPageMain", "eqPageMain", "postFxPageTime", "creativePageMain"})
                        if (auto* b = byId(*editor, id); b != nullptr && shownUnder(b, editor.get())) pages.add(id);
                    if (pages.isEmpty()) pages.add({});
                    for (const auto& page : pages) {
                        if (auto* b = dynamic_cast<juce::Button*>(byId(*editor, page)); b != nullptr && page.isNotEmpty()) b->onClick();
                        checkShown(pct, Nav::tabLabel(tab) + juce::String(" ") + page);
                    }
                    // what only one choice shows: the panes of the EQ, the buttons of the BUZZ channel
                    const char* choice = tab == Nav::Eq ? P::kEqMode : tab == Nav::Amp ? P::kAmpChannel : nullptr;
                    const float was = choice != nullptr ? get(proc, choice) : 0.0f;
                    for (int i = 0; choice != nullptr && i < 4; ++i) {
                        set(proc, choice, static_cast<float>(i));
                        tick(*editor);
                        checkShown(pct, Nav::tabLabel(tab) + juce::String(" ") + juce::String(i));
                    }
                    if (choice != nullptr) set(proc, choice, was);
                }
                nav->onSelectTab(Nav::Amp);
                for (auto* panel : {"chugAdv", "gateAdv", "boostSet"}) {
                    press(panel);
                    checkShown(pct, panel);
                    press(panel);
                }
                for (auto* overlay : {static_cast<juce::Component*>(firstOf<buzzrig::TunerOverlay>(*editor)), byId(*editor, "missingPanel"), byId(*editor, "rigCopyPanel")}) {
                    overlay->setVisible(true);
                    checkShown(pct, "overlay");
                    overlay->setVisible(false);
                }
            }
            // 16-tooltips-fill: every connected control has a tip. The MIDI Learn layer knows the parameter of each one on screen.
            editor->setUiScale(100);
            juce::StringArray params, silent, mute;
            auto lookFor = [&] {
                tick(*editor);
                auto* layer = firstOf<MidiLearnLayer>(*editor);
                press("midiLearn");
                const auto targets = layer->targets();
                press("midiLearn");
                for (const auto& t : targets) {
                    params.addIfNotAlreadyThere(t.paramId);
                    if (!hasTipIn(canvas, canvas.getLocalArea(layer, t.area))) silent.addIfNotAlreadyThere(t.paramId);
                }
            };
            for (int tab = 0; tab < Nav::kTabs; ++tab) {
                nav->onSelectTab(tab);
                for (const char* page : {"drivePageMore", "cabPageBall", "cabPageMore", "postFxPageMod", "postFxPageHold", "creativePageMore", "drivePageMain", "cabPageMain", "postFxPageTime", "creativePageMain"})
                    if (auto* b = dynamic_cast<juce::Button*>(byId(*editor, page)); b != nullptr && shownUnder(b, editor.get())) {
                        b->onClick();
                        lookFor();
                    }
                for (int mode = 0; mode < (tab == Nav::Eq ? 4 : 1); ++mode) {
                    if (tab == Nav::Eq) set(proc, P::kEqMode, static_cast<float>(mode));
                    lookFor();
                }
            }
            set(proc, P::kEqMode, 0.0f);
            for (auto* panel : {"chugAdv", "gateAdv", "boostSet"}) {
                press(panel);
                lookFor();
                press(panel);
            }
            check(params.size() > 200 && silent.isEmpty(), "TT14 every control on screen that stands for a parameter has a tip",
                  juce::String(params.size()) + " parameters, without: " + silent.joinIntoString(" "));
            // And all buttons, lists and knobs of the window, shown now or not.
            for (auto* c : all) {
                if (dynamic_cast<juce::Button*>(c) == nullptr && dynamic_cast<juce::Slider*>(c) == nullptr && dynamic_cast<juce::ComboBox*>(c) == nullptr) continue;
                if (needsNoTip(c) || TipWindow::ownerOf(c, editor.get()) != nullptr) continue;
                auto* b = dynamic_cast<juce::Button*>(c);
                mute.add(c->getComponentID() + "/" + (b != nullptr ? b->getButtonText() : c->getTitle()));
            }
            check(spotTexts.size() == Nav::kTabs + 3 + 3, "TT15a the tabs, the amp / cabinet strip and the speakers have a tip for each place", spotTexts.joinIntoString(" | "));
            check(mute.isEmpty(), "TT15 so has every other button, list and knob, shown or not", juce::String(mute.size()) + " without: " + mute.joinIntoString(" "));
            editor->setUiScale(100);
            check(faults.isEmpty(), "TT2 every tip whole, inside the window and off its control at 100, 150 and 200 %", faults.joinIntoString("; ").substring(0, 900));
            check(seen.size() >= 70, "TT3 all tabs, pages and both panels were visited", juce::String(seen.size()) + " texts");
            check(jargon.isEmpty(), "TT4 no internal names in the texts", jargon.joinIntoString("; "));
            if (argc > 1) shots.getChildFile("tooltips.txt").replaceWithText(seen.joinIntoString("\n"));

            // 16-tooltips-fill: the table
            juce::StringArray wrong, ids;
            for (const auto& t : buzzrig::tips::kParams) {
                const juce::String text(t.text);
                if (proc.getAPVTS().getParameter(t.id) == nullptr) wrong.add(juce::String(t.id) + " is no parameter");
                if (!params.contains(t.id) && !juce::StringArray{"ampSecOn", "cabSecOn", "postFxSecOn", "ampCabLink", "ampBright"}.contains(t.id)) wrong.add(juce::String(t.id) + " has no control on screen");
                if (!seen.contains(text)) wrong.add(juce::String(t.id) + " never shown");
            }
            for (const auto& t : buzzrig::tips::kControls) ids.add(t.id);
            for (const auto& t : buzzrig::tips::kParams) ids.add(t.id);
            for (const auto& id : ids) {
                const auto text = buzzrig::tips::find(buzzrig::tips::kParams, id) + buzzrig::tips::find(buzzrig::tips::kControls, id);
                if (text.length() < 20 || text.length() > 135) wrong.add(id + " " + juce::String(text.length()) + " characters");
            }
            const int entries = ids.size();
            ids.removeDuplicates(false);
            check(wrong.isEmpty() && ids.size() == entries, "TT16 every ID of the table is a parameter, stands once and is shown",
                  juce::String(entries) + " entries; " + wrong.joinIntoString("; "));

            // corners of the window, a tall control and a control with no room under or over it
            const juce::Rectangle<int> area{0, 0, 1140, 780};
            juce::StringArray bad;
            for (const auto avoid : {juce::Rectangle<int>(0, 0, 40, 40), {1100, 0, 40, 40}, {0, 740, 40, 40}, {1100, 740, 40, 40},
                                     {500, 10, 40, 760}, {10, 10, 60, 760}, {1080, 10, 50, 760}}) {
                const auto r = TipWindow::place({318, 60}, avoid, avoid.getCentreX(), area);
                if (!area.contains(r) || r.intersects(avoid)) bad.add(avoid.toString() + " -> " + r.toString());
            }
            check(bad.isEmpty(), "TT5 placement at the edges", bad.joinIntoString("; "));

            // a long file name without spaces (a failed load shows the whole reason)
            const auto longText = "IR file does not exist: /Users/someone/" + juce::String::repeatedString("Oversized_V30_SM57_", 9) + ".wav";
            const auto size = TipWindow::sizeOf(longText);
            check(size.x <= TipWindow::kMaxTextWidth + 2 * TipWindow::kPadX
                      && printedGlyphs(TipWindow::layout(longText)) >= longText.removeCharacters(" ").length(),
                  "TT6 a long file name is broken into lines and printed whole", juce::Point<int>(size).toString());

            if (argc > 1) {
                tips->displayTip(canvas.localPointToGlobal(juce::Point<int>(400, 300)), longText);
                writePng(*tips, shots.getChildFile("tip-long.png"));
                tips->hideTip();
                auto picture = [&](const char* name, int tab, const char* page, const char* id) {
                    nav->onSelectTab(tab);
                    if (auto* b = dynamic_cast<juce::Button*>(byId(*editor, page))) b->onClick();
                    tick(*editor);
                    for (int pct : {100, 150, 200}) {
                        editor->setUiScale(pct);
                        if (auto* c = byId(*editor, id)) tips->displayTip(c->localPointToGlobal(c->getLocalBounds().getCentre()), tipOf(*c));
                        writePng(*editor, shots.getChildFile(juce::String("tip-") + name + "-" + juce::String(pct) + ".png"));
                        tips->hideTip();
                    }
                    editor->setUiScale(100);
                };
                picture("section", Nav::Drive, "drivePageMain", "secDrive");
                picture("knob", Nav::PreFx, "", P::kCompMakeup);
                picture("steps", Nav::PreFx, "", "tgStepEditor");
                picture("corner", Nav::Amp, "ampPageMain", "midiLearn");
                picture("glitch", Nav::Creative, "", P::kGlitchChaos);
                picture("eq", Nav::Eq, "eqPageMain", "eq65");
                nav->onSelectTab(Nav::Cab);
                tick(*editor);
                for (auto* c : {static_cast<juce::Component*>(nav), static_cast<juce::Component*>(firstOf<buzzrig::DualSpeakerStack>(*editor)),
                                static_cast<juce::Component*>(firstOf<buzzrig::GlassAmpSelector>(*editor))}) {
                    const auto at = juce::Point<int>(c->getWidth() * 7 / 10, c->getHeight() * 6 / 10);
                    c->mouseMove(mouseAt(*c, at.toFloat()));
                    tips->displayTip(c->localPointToGlobal(at), tipOf(*c));
                    writePng(*editor, shots.getChildFile("tip-place-" + juce::String(c == nav ? "tabs" : c->getHeight() > 100 ? "speakers" : "rig") + ".png"));
                    tips->hideTip();
                    c->mouseExit(mouseAt(*c, {}));
                }
            }

            // The real way: a pointer that rests. The editor sits in a view, as in a host, but the view is in no window:
            // nothing appears on the screen, and the pointer is made up.
            nav->onSelectTab(Nav::PreFx);
            TipWindow::ignoreForeground = true;
            const auto send = [](id object, const char* message) {
                return reinterpret_cast<id (*)(id, SEL)>(objc_msgSend)(object, sel_registerName(message));
            };
            const id host = reinterpret_cast<id (*)(id, SEL, CGRect)>(objc_msgSend)(
                send(reinterpret_cast<id>(objc_getClass("NSView")), "alloc"), sel_registerName("initWithFrame:"), CGRectMake(0, 0, 1140, 780));
            const juce::ScopeGuard releaseHost{[&] { send(host, "release"); }};
            editor->addToDesktop(0, host);
            editor->setVisible(true);
            auto run = [](double s) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, s, false); };
            auto move = [&](juce::Component& c, juce::Point<int> off = {}) {
                editor->getPeer()->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse,
                    editor->getLocalPoint(&c, c.getLocalBounds().getCentre() + off).toFloat(), juce::ModifierKeys(), 0.0f, 0.0f,
                    juce::Time::currentTimeMillis());
            };
            // JUCE starts the 0.7 s again while the real mouse of this machine moves: wait for the tip, up to 10 s.
            const auto mouse = juce::Desktop::getMousePosition();
            auto wait = [&] {
                for (int i = 0; i < 100 && !tips->isVisible(); ++i) run(0.1);
                return tips->isVisible();
            };
            auto hover = [&](bool ok, const juce::String& name, const juce::String& detail = {}) {
                if (!ok && juce::Desktop::getMousePosition() != mouse) std::cout << "NOT CHECKED (the mouse of this machine was moving)  " << name << "\n";
                else check(ok, name, detail);
            };
            const float micBefore[2] = {get(proc, P::kCabAMicPos), get(proc, P::kCabAMicDist)};
            auto* ratio = byId(*editor, P::kCompRatio);
            auto* mode = byId(*editor, P::kCompMode);
            if (editor->getPeer() == nullptr || ratio == nullptr || mode == nullptr)
                check(false, "TT7 a window to hover in");
            else {
                run(0.8); // JUCE shows the next tip at once within half a second of the last one
                move(*ratio);
                run(0.4);
                const bool early = tips->isVisible();
                const bool came = wait();
                hover(!early && came, "TT7 a resting pointer: nothing after 0.4 s, then the tip",
                      juce::String(static_cast<int>(early)) + " " + juce::String(static_cast<int>(came)));
                const auto held = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
                juce::ModifierKeys::currentModifiers = held; // the native window does this for a real click
                editor->getPeer()->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, editor->getLocalPoint(ratio, ratio->getLocalBounds().getCentre()).toFloat(),
                    held, 0.5f, 0.0f, juce::Time::currentTimeMillis());
                check(!tips->isVisible(), "TT8 pressing the button hides it at once");
                run(0.9);
                check(!tips->isVisible(), "TT8b and it stays away while a control is held");
                juce::ModifierKeys::currentModifiers = {};
                move(*ratio);
                auto rest = [&](juce::Component& c) {
                    tips->hideTip();
                    move(*nav, {-400, 0}); // left of the tabs: no tip there
                    run(0.7);
                    move(c, {2, 0});
                    return wait();
                };
                const bool overBox = rest(*mode);
                nav->onSelectTab(Nav::Pitch);
                tick(*editor);
                hover(overBox && !tips->isVisible(), "TT9 another tab under the resting pointer hides it", juce::String(static_cast<int>(overBox)));
                nav->onSelectTab(Nav::PreFx);
                const bool overKnob = rest(*ratio);
                press("midiLearn");
                tick(*editor);
                const bool hidden = !tips->isVisible();
                move(*ratio, {4, 0});
                run(1.2);
                hover(overKnob && hidden && !tips->isVisible(), "TT10 MIDI Learn covers the controls: the tip goes and none comes",
                      juce::String(static_cast<int>(overKnob)) + " " + juce::String(static_cast<int>(hidden)));
                press("midiLearn");
                const bool open = rest(*mode);
                static_cast<juce::ComboBox*>(mode)->showPopup();
                tick(*editor);
                hover(open && !tips->isVisible(), "TT11 an open menu hides it", juce::String(static_cast<int>(open)));
                juce::PopupMenu::dismissAllActiveMenus();
                run(0.3);
                // 16-tooltips-fill: a tip over the speakers does not get in the way of the microphones
                nav->onSelectTab(Nav::Cab);
                tick(*editor);
                run(0.1);
                auto* stack = firstOf<buzzrig::DualSpeakerStack>(*editor);
                auto pointer = [&](juce::Point<int> at, bool down) {
                    juce::ModifierKeys::currentModifiers = down ? held : juce::ModifierKeys();
                    editor->getPeer()->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, editor->getLocalPoint(stack, at).toFloat(),
                        juce::ModifierKeys::currentModifiers, down ? 0.5f : 0.0f, 0.0f, juce::Time::currentTimeMillis());
                };
                stack->mouseMove(mouseAt(*stack, {stack->getWidth() * 0.27f, stack->getHeight() * 0.65f}));
                const auto cone = dynamic_cast<buzzrig::SpotTips*>(stack)->tipArea();
                const auto grip = cone.getCentre().translated(10, 0);
                tips->hideTip();
                pointer({2, 2}, false);
                run(0.7);
                pointer(grip, false);
                const bool overMic = wait();
                const bool clear = !canvas.getLocalArea(tips, tips->getLocalBounds()).intersects(canvas.getLocalArea(stack, cone));
                pointer(grip, true);
                const bool gone = !tips->isVisible();
                const float pos0 = get(proc, P::kCabAMicPos), dist0 = get(proc, P::kCabAMicDist);
                pointer(grip.translated(30, 30), true);
                run(0.9);
                const bool quiet = !tips->isVisible();
                pointer(grip.translated(30, 30), false);
                const float pos1 = get(proc, P::kCabAMicPos), dist1 = get(proc, P::kCabAMicDist);
                hover(overMic, "TT17 a tip over the microphone of CAB A");
                check(clear && gone && quiet && pos1 > pos0 + 0.1f && dist1 > dist0 + 0.1f, "TT17b the drag moves it, no tip meanwhile",
                      juce::String(pos0, 2) + "/" + juce::String(dist0, 2) + " -> " + juce::String(pos1, 2) + "/" + juce::String(dist1, 2)
                          + (clear ? "" : " covered") + (gone ? "" : " stays") + (quiet ? "" : " comes back"));
                set(proc, P::kCabAMicPos, micBefore[0]);
                set(proc, P::kCabAMicDist, micBefore[1]);

                // MIDI Learn: the click goes to the frame, not to the tip that was there
                nav->onSelectTab(Nav::PreFx);
                const bool overRatio = rest(*ratio);
                press("midiLearn");
                const auto at = editor->getLocalArea(ratio, ratio->getLocalBounds()).getCentre();
                auto* layer = firstOf<MidiLearnLayer>(*editor);
                auto* top = editor->getComponentAt(at);
                if (top != nullptr) click(*top, top->getLocalPoint(editor.get(), at).toFloat());
                bool armed = false;
                for (const auto& t : layer->targets()) armed = armed || (t.paramId == P::kCompRatio && t.armed);
                hover(overRatio && armed, "TT18 MIDI Learn takes a control that showed a tip", juce::String(static_cast<int>(overRatio)));
                proc.getMidiLearn().disarm();
                press("midiLearn");
                const bool last = rest(*ratio);
                editor->removeFromDesktop();
                hover(last, "TT12 a tip is open when the editor closes");
            }
            TipWindow::ignoreForeground = false;
        }
        editor.reset();
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.3, false);
        proc.setUiScalePercent(100);
        check(stateOf(proc) == before, "TT13 the tips change nothing in the saved state");
    }

    // ---------------- user presets ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        set(proc, P::kFuzzOn, 1.0f);
        set(proc, P::kAmpGain, 8.5f);
        set(proc, P::kShimmerMix, 61.0f);
        const auto file = temp.getChildFile("rig.buzzpreset");
        editor->saveUserPresetFile(file);
        check(file.existsAsFile(), "P1 preset saved");
        set(proc, P::kFuzzOn, 0.0f);
        set(proc, P::kAmpGain, 2.0f);
        set(proc, P::kShimmerMix, 5.0f);
        proc.getMidiLearn().set(40, P::kAmpBass);
        editor->setUiScale(150);
        editor->loadUserPresetFile(file);
        check(get(proc, P::kFuzzOn) > 0.5f && std::abs(get(proc, P::kAmpGain) - 8.5f) < 0.01f
                  && std::abs(get(proc, P::kShimmerMix) - 61.0f) < 0.5f, "P2 preset restores the rig");
        check(proc.getMidiLearn().ccFor(P::kAmpBass) == 40 && proc.getUiScalePercent() == 150, "P3 MIDI map and scale are kept");

        const auto good = file.loadFileAsString();
        auto rejected = [&](const juce::String& name, const juce::String& content) {
            const auto bad = temp.getChildFile(name + ".buzzpreset");
            bad.replaceWithText(content);
            set(proc, P::kAmpGain, 3.0f);
            const auto before = stateOf(proc);
            const auto error = proc.loadUserPreset(bad);
            check(error.isNotEmpty() && stateOf(proc) == before, "P rejected without any change: " + name, error);
        };
        rejected("garbage", "not xml at all");
        rejected("foreign", "<OTHER/>");
        rejected("newer", good.replace("t3kStateVersion=\"7\"", "t3kStateVersion=\"8\""));
        rejected("nan", good.replaceFirstOccurrenceOf("value=\"", "value=\"nan"));
        rejected("missing-model", good.replace("<CAB_SLOTS>",
                 "<PEDAL_NAM filePath=\"/no/such/model.nam\" displayName=\"gone\"/><CAB_SLOTS>"));

        { // 24-presets: the list
            auto editor = std::make_unique<BuzzRigEditor>(proc);
            const auto names = BuzzRigProcessor::getFactoryPresetNames();
            juce::ComboBox* list = nullptr;
            std::function<void(juce::Component&)> search = [&](juce::Component& c) {
                if (auto* box = dynamic_cast<juce::ComboBox*>(&c); box != nullptr && box->indexOfItemId(names.size()) >= 0 && box->getItemText(box->indexOfItemId(1)) == names[0]) list = box;
                for (auto* child : c.getChildren()) search(*child);
            };
            search(*editor);
            check(list != nullptr && list->getNumItems() == names.size(), "PL1 every program is in the list once");
            if (list != nullptr) {
                bool ids = true, sorted = true;
                juce::StringArray cut;
                for (int i = 0; i < list->getNumItems(); ++i) {
                    const int program = list->getItemId(i) - 1;
                    ids = ids && list->getItemText(i) == names[program];
                    sorted = sorted && (i == 0 || BuzzRigProcessor::getProgramGroup(program) >= BuzzRigProcessor::getProgramGroup(list->getItemId(i - 1) - 1));
                    juce::Label* label = nullptr;
                    for (auto* child : list->getChildren()) if (auto* l = dynamic_cast<juce::Label*>(child)) label = l;
                    list->setSelectedId(program + 1, juce::sendNotificationSync);
                    ids = ids && proc.getCurrentProgram() == program;
                    const auto font = list->getLookAndFeel().getComboBoxFont(*list);
                    const auto room = label != nullptr ? label->getBorderSize().subtractedFrom(label->getLocalBounds()).getWidth() : 0;
                    if (juce::GlyphArrangement::getStringWidth(font, names[program]) > static_cast<float>(room) && program >= 9) cut.add(names[program]);
                }
                check(ids, "PL2 a line of the list selects the program of its name, the numbers are those of the host");
                check(sorted, "PL3 the list is sorted by section");
                check(cut.isEmpty(), "PL4 every new name fits the box (6 and 8 of the released ones never did)", cut.joinIntoString(", "));
                juce::Button *prev = nullptr, *next = nullptr;
                for (auto* child : list->getParentComponent()->getChildren())
                    if (auto* b = dynamic_cast<juce::Button*>(child)) {
                        if (b->getButtonText() == "<") prev = b;
                        if (b->getButtonText() == ">") next = b;
                    }
                juce::Array<int> walked;
                bool back = prev != nullptr && next != nullptr;
                if (back) {
                    list->setSelectedId(list->getItemId(0), juce::sendNotificationSync);
                    for (int i = 0; i < names.size(); ++i) { walked.addIfNotAlreadyThere(proc.getCurrentProgram()); next->onClick(); }
                    back = proc.getCurrentProgram() == list->getItemId(0) - 1 && walked.size() == names.size();
                    prev->onClick();
                    back = back && proc.getCurrentProgram() == list->getItemId(names.size() - 1) - 1 && list->getSelectedId() == proc.getCurrentProgram() + 1;
                }
                check(back, "PL5 the arrows walk through the whole list in its order", juce::String(walked.size()));
                { // 24-program-state: the name in the box
                    auto shows = [&](const juce::String& text) { tick(*editor); return list->getText() == text; };
                    list->setSelectedId(4, juce::sendNotificationSync);
                    const bool plain = shows(names[3]);
                    const auto saved = stateOf(proc);
                    set(proc, P::kAmpGain, get(proc, P::kAmpGain) > 5.0f ? 2.0f : 8.0f);
                    const bool marked = shows("* " + names[3]);
                    const auto changed = stateOf(proc);
                    list->setSelectedId(4, juce::sendNotificationSync);
                    check(plain && marked && shows(names[3]) && stateOf(proc) == saved, "PL6 a turned knob marks the name, choosing the program again brings it back");
                    BuzzRigProcessor other, old;
                    const auto blank = stateOf(old);
                    other.setCurrentProgram(12);
                    editor->loadUserPresetFile(file);
                    const bool fileName = shows("USER: rig"); // 16-ui-preset-mark
                    proc.setStateInformation(changed.getData(), static_cast<int>(changed.getSize()));
                    const bool reopened = shows("* " + names[3]) && stateOf(proc) == changed;
                    proc.setStateInformation(blank.getData(), static_cast<int>(blank.getSize()));
                    const bool nameless = shows("") && list->getSelectedId() == 0 && list->getTextWhenNothingSelected() == "NO PROGRAM";
                    check(fileName && reopened && nameless, "PL7 the box follows a preset file, a project and an old project; showing it changes nothing",
                          juce::String(static_cast<int>(fileName)) + juce::String(static_cast<int>(reopened)) + juce::String(static_cast<int>(nameless)));
                    if (shots != juce::File()) writePng(*editor, shots.getChildFile("program-none.png"));
                    if (next != nullptr && prev != nullptr) {
                        next->onClick();
                        const bool first = proc.getCurrentProgram() == list->getItemId(0) - 1;
                        proc.setStateInformation(blank.getData(), static_cast<int>(blank.getSize()));
                        prev->onClick();
                        check(first && proc.getCurrentProgram() == list->getItemId(names.size() - 1) - 1, "PL8 from no program the arrows start at the ends of the list");
                    }
                    if (shots != juce::File()) {
                        proc.setStateInformation(changed.getData(), static_cast<int>(changed.getSize()));
                        tick(*editor);
                        writePng(*editor, shots.getChildFile("program-changed.png"));
                    }
                }
                if (shots != juce::File()) {
                    list->setSelectedId(10, juce::sendNotificationSync);
                    for (int pct : {100, 150, 200}) {
                        proc.setUiScalePercent(pct);
                        tick(*editor);
                        writePng(*editor, shots.getChildFile("presets-box-" + juce::String(pct) + ".png"));
                        // Inside the window instead of on the desktop: only so it can be painted here.
                        juce::Label label;
                        label.setSize(list->getWidth(), list->getHeight());
                        list->getRootMenu()->showMenuAsync(list->getLookAndFeel().getOptionsForComboBoxPopupMenu(*list, label).withParentComponent(editor.get()), [](int) {});
                        writePng(*editor, shots.getChildFile("presets-menu-" + juce::String(pct) + ".png"));
                        juce::PopupMenu::dismissAllActiveMenus();
                        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.1, false);
                    }
                    proc.setUiScalePercent(100);
                }
            }
        }

        // a factory preset must not inherit Fuzz / Saw from the previous rig
        set(proc, P::kFuzzOn, 1.0f);
        set(proc, P::kHm2On, 1.0f);
        set(proc, P::kKgOn, 1.0f);
        set(proc, P::kDoublerLayout, 1.0f);
        proc.setCurrentProgram(0);
        check(get(proc, P::kHm2On) < 0.5f && get(proc, P::kFuzzOn) < 0.5f && get(proc, P::kKgOn) >= 0.5f
                  && get(proc, P::kDoublerLayout) < 0.5f, "P9 factory preset resets the new switches, the Studio Gate stays as the user set it");
    }

    // ---------------- 16-panel-fixes ----------------
    overlayPanels(shots);
    rigCopySafe(shots);
    presetMark(temp, shots);
    doublerAccess();

    // ---------------- 16-gestures ----------------
    gestures(temp);
    pages(temp);

    // ---------------- readouts ----------------
    {
        using Area = BuzzRigProcessor::Area;
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kOdOn, 1.0f);
        set(proc, P::kDrtOn, 1.0f);
        check(proc.describeOversampling(Area::Drive) == "OD 4x + DIRT 4x", "R1 drive", proc.describeOversampling(Area::Drive));
        set(proc, P::kOdOn, 0.0f);
        set(proc, P::kFuzzOn, 1.0f);
        set(proc, P::kHm2On, 1.0f);
        set(proc, P::kGrindOn, 1.0f);
        set(proc, P::kGrindMode, 0.0f);
        check(proc.describeOversampling(Area::Drive) == "GRIT 1x + DIRT 4x + FUZZ 4x + SAW 4x", "R2 all that are on, in their order; Pre-EQ has no OS",
              proc.describeOversampling(Area::Drive));
        set(proc, P::kGrindMode, 1.0f);
        check(proc.describeOversampling(Area::Drive).startsWith("GRIT 4x"), "R3 saturating Grind", proc.describeOversampling(Area::Drive));
        set(proc, P::kEqMode, 2.0f);
        check(proc.describeOversampling(Area::Eq) == "CONSOLE 2x", "R4 console EQ");
        check(proc.describeOversampling(Area::Amp) == "AMP 1x", "R5 built-in amp");

        set(proc, P::kPitchHq, 1.0f);
        proc.performHousekeeping();
        render(proc, 40);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* strip = firstOf<buzzrig::StatusStrip>(*editor);
        check(strip != nullptr && strip->cell(1).startsWith(juce::String(proc.getLatencySamples()) + " smp"),
              "R6 PDC readout = reported latency", strip ? strip->cell(1) : juce::String());
        check(proc.getCpuLoad() > 0.0f && proc.getCpuLoad() < 1.0f, "R7 CPU load measured", juce::String(proc.getCpuLoad() * 100.0f, 2) + " %");
        check(strip != nullptr && strip->cell(3).startsWith("DI -") && strip->cell(3).endsWith("KEY --"), "R8 DI / Key readout",
              strip ? strip->cell(3) : juce::String());
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
