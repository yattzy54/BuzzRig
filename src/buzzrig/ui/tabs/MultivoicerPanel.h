// MultivoicerPanel — the large device of the Multivoicer on PITCH (16-ui-pitch, R84, R92): key and scale, four voices in
// columns around one screen where they are moved by the mouse, the common knobs and two footswitches. A view: its bars are
// sliders and its switches buttons that the editor attaches; the screen moves the same sliders, so a drag is one gesture of the
// host like any other. The editor tells it what sounds with show().
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cmath>
#include <functional>
#include <memory>

#include "buzzrig/ui/IntegrationWidgets.h"
#include "buzzrig/ui/ModeSwitch.h"
#include "buzzrig/ui/Pedal.h"

namespace buzzrig {

// One setting of one voice: a bar with its number, filled from its zero.
class VoiceBar : public RigSlider {
public:
    VoiceBar() {
        setSliderStyle(juce::Slider::LinearBar);
        setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    }
    juce::Colour ink = tokens::text::secondary;
    juce::String dead; // why it does nothing now; "" = it works
    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colour{0xff17191f});
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(juce::Colour{0xff30343d});
        g.drawRoundedRectangle(r, 3.0f, 1.0f);
        const bool bipolar = getMinimum() < 0.0 && std::abs(getMinimum() + getMaximum()) < 1.0e-6;
        const float at = static_cast<float>(valueToProportionOfLength(getValue())), from = bipolar ? 0.5f : 0.0f;
        const float width = r.getWidth() - 2.0f;
        if (dead.isEmpty()) {
            const float a = r.getX() + 1.0f + juce::jmin(at, from) * width, w = std::abs(at - from) * width;
            g.setColour(ink.withAlpha(0.35f));
            g.fillRect(a, r.getY() + 1.0f, w, r.getHeight() - 2.0f);
            g.setColour(ink);
            g.fillRect(a, r.getBottom() - 3.5f, w, 2.5f);
        }
        g.setColour(dead.isEmpty() ? tokens::text::primary : tokens::text::muted);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
        g.drawText(dead.isEmpty() ? getTextFromValue(getValue()) : dead, getLocalBounds(), juce::Justification::centred);
    }
};

class MultivoicerPanel : public juce::Component {
public:
    static constexpr int kVoices = 4, kWidth = 1028, kHeight = 462;
    enum Field { Degree = 0, Semitones, Level, Pan, Detune, Delay, kBars };

    struct Sound {
        bool on = false, mono = false; // mono: PRE with one channel, the panorama has no effect
        int mode = 0;                  // Diatonic, Chordal, MIDI
        int played = -1, last = -1;    // the note of the guitar now and the last one heard
        std::array<int, kVoices> notes{-1, -1, -1, -1};
        int held = 0; // MIDI keys held
        bool operator==(const Sound&) const = default;
    };

    static juce::Colour voiceInk(int k) {
        static const juce::Colour inks[kVoices] = {juce::Colour{0xff8FB8FF}, juce::Colour{0xffFF9D8A}, juce::Colour{0xffA8E07A},
                                                   juce::Colour{0xffD3A2FF}};
        return inks[k];
    }
    static juce::Colour guitarInk() { return juce::Colour{0xffFFEFCF}; }

    // The words of a bar, as the mock-up writes them.
    static juce::String words(Field f, double v) {
        const int n = juce::roundToInt(v);
        const auto sign = juce::String(n > 0 ? "+" : n < 0 ? "-" : "");
        switch (f) {
            case Degree: {
                static const char* const ord[] = {"UNISON", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "OCT"};
                const int step = n - 7; // the choice holds steps + 7
                return step == 0 ? juce::String(ord[0]) : juce::String(step > 0 ? "+" : "-") + ord[juce::jmin(7, std::abs(step))];
            }
            case Semitones: return n == 0 ? juce::String("UNISON") : sign + juce::String(std::abs(n)) + " st";
            case Level:     return v <= -59.9 ? juce::String("-inf") : juce::String(v > 0.05 ? "+" : "") + juce::String(std::abs(v) < 0.05 ? 0.0 : v, 1) + " dB";
            case Pan:       return n == 0 ? juce::String("C") : juce::String(n < 0 ? "L " : "R ") + juce::String(std::abs(n));
            case Detune:    return sign + juce::String(std::abs(n)) + " ct";
            default:        return juce::String(v, 0) + " ms";
        }
    }

    // One circle of the screen: a voice, or the guitar (voice -1), which moves MIX.
    class Dot : public juce::Component, public juce::SettableTooltipClient {
    public:
        Dot(MultivoicerPanel& p, int v) : panel(p), voice(v) {
            setWantsKeyboardFocus(true);
            setHasFocusOutline(true);
            setTitle(v < 0 ? juce::String("Guitar on the screen") : "Voice " + juce::String(v + 1) + " on the screen");
            setComponentID(v < 0 ? juce::String("mvDotDI") : "mvDot" + juce::String(v + 1));
        }
        bool hitTest(int x, int y) override { return juce::Point<int>(x, y).getDistanceFrom(getLocalBounds().getCentre()) <= getWidth() / 2; }
        void paint(juce::Graphics& g) override {
            const auto r = getLocalBounds().toFloat().reduced(3.0f);
            const auto ink = !panel.sound.on ? tokens::border::control : voice < 0 ? guitarInk() : voiceInk(voice);
            const bool sounds = panel.sound.on && (voice < 0 ? panel.sound.played >= 0 : panel.sound.notes[static_cast<size_t>(voice)] >= 0);
            g.setColour(sounds ? ink : juce::Colour{0xff0c0d11});
            g.fillEllipse(r);
            g.setColour(ink);
            if (sounds) g.drawEllipse(r, 2.0f);
            else { // a voice that is on but silent: a broken edge
                juce::Path circle, dashed;
                circle.addEllipse(r);
                const float dashes[] = {4.0f, 3.0f};
                juce::PathStrokeType(2.0f).createDashedStroke(dashed, circle, dashes, 2);
                g.fillPath(dashed);
            }
            g.setColour(sounds ? tokens::surface::bgBase : tokens::text::primary);
            g.setFont(tokens::typography::displayFont(17.0f));
            g.drawText(voice < 0 ? juce::String("DI") : juce::String(voice + 1), getLocalBounds(), juce::Justification::centred);
        }
        void mouseDown(const juce::MouseEvent& e) override {
            if (e.mods.isPopupMenu()) return;
            grabKeyboardFocus();
            panel.beginDrag(voice);
        }
        void mouseDrag(const juce::MouseEvent& e) override { panel.drag(voice, e.getOffsetFromDragStart()); }
        void mouseUp(const juce::MouseEvent&) override { panel.endDrag(); }
        void mouseDoubleClick(const juce::MouseEvent&) override { panel.reset(voice); }
        bool keyPressed(const juce::KeyPress& k) override {
            const int x = k.isKeyCode(juce::KeyPress::rightKey) ? 1 : k.isKeyCode(juce::KeyPress::leftKey) ? -1 : 0;
            const int y = k.isKeyCode(juce::KeyPress::upKey) ? 1 : k.isKeyCode(juce::KeyPress::downKey) ? -1 : 0;
            if (x == 0 && y == 0) return false;
            panel.nudge(voice, x, y);
            return true;
        }
        MultivoicerPanel& panel;
        const int voice;
    };

    MultivoicerPanel() {
        for (int k = 0; k < kVoices; ++k) {
            const auto i = static_cast<size_t>(k);
            head[i].setButtonText("VOICE " + juce::String(k + 1));
            head[i].setClickingTogglesState(true);
            head[i].setHasFocusOutline(true);
            head[i].setColour(juce::TextButton::textColourOnId, voiceInk(k));
            head[i].getProperties().set("btnStyle", "lamp");
            head[i].getProperties().set("accent", voiceInk(k).toString());
            addAndMakeVisible(head[i]);
            for (int f = 0; f < kBars; ++f) {
                auto& b = bars[i][static_cast<size_t>(f)];
                b.ink = voiceInk(k);
                b.onValueChange = [this] { placeDots(); };
                addChildComponent(b);
            }
        }
        for (juce::Component* c : std::initializer_list<juce::Component*>{&key, &scale, &harmony, &humanize, &place, &useNote, &viewLevel,
                                                                           &viewTime, &midiFoot, &onFoot})
            addAndMakeVisible(c);
        key.setSelectedIndex(0);
        useNote.setComponentID("mvUseNote");
        viewLevel.setComponentID("mvViewLevel");
        viewTime.setComponentID("mvViewTime");
        for (auto* b : {&viewLevel, &viewTime}) {
            b->setClickingTogglesState(true);
            b->setRadioGroupId(7801);
            b->setHasFocusOutline(true);
        }
        viewLevel.setToggleState(true, juce::dontSendNotification);
        viewLevel.onClick = [this] { showTime(false); };
        viewTime.onClick = [this] { showTime(true); };
        useNote.setHasFocusOutline(true);
        useNote.onClick = [this] { if (onUseNote && sound.last >= 0) onUseNote(sound.last % 12); };
        midiFoot.setComponentID("mvMidi");
        midiFoot.setTitle("Multivoicer: the voices sing the MIDI keys you hold");
        onFoot.setTitle("Multivoicer on or off");
        for (auto* b : {&midiFoot, &onFoot}) {
            b->getProperties().set("btnStyle", "footswitch");
            b->setHasFocusOutline(true);
        }
        for (int k = -1; k < kVoices; ++k) {
            auto& d = dots[static_cast<size_t>(k + 1)];
            d = std::make_unique<Dot>(*this, k);
            addAndMakeVisible(*d);
        }
    }

    std::function<void(int keyIndex)> onUseNote;

    std::array<juce::TextButton, kVoices> head;
    std::array<std::array<VoiceBar, kBars>, kVoices> bars;
    ModeSwitch key{"mv_key", {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}};
    ModeSwitch scale{"mv_scale", {"MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "MIXOLYDIAN"}, ModeSwitch::Style::Window}; // R92
    ModeSwitch harmony{"mvHarmony", {"DIATONIC", "CHORDAL"}};
    ModeSwitch humanize{"mv_humanize", {"OFF", "LOW", "HIGH"}};
    ModeSwitch place{"mv_position", {"PRE", "POST"}};
    juce::TextButton useNote{"LAST NOTE"}, viewLevel{"LEVEL / PAN"}, viewTime{"DETUNE / DELAY"}, midiFoot, onFoot;
    std::array<std::unique_ptr<Dot>, kVoices + 1> dots;
    Sound sound;

    // MIX and DETUNE ALL: knobs of the editor.
    void adopt(int which, juce::Slider& slider, juce::Label& title, juce::Label& value) { knobs[static_cast<size_t>(which)] = {&slider, &title, &value}; }

    bool showsTime() const { return time; }
    void showTime(bool t) {
        time = t;
        viewLevel.setToggleState(!t, juce::dontSendNotification);
        viewTime.setToggleState(t, juce::dontSendNotification);
        arrange();
        repaint();
    }

    void show(const Sound& s) {
        bool voicesMoved = false;
        for (int k = 0; k < kVoices; ++k) {
            const auto i = static_cast<size_t>(k);
            voicesMoved = voicesMoved || head[i].getToggleState() != shownOn[i];
            shownOn[i] = head[i].getToggleState();
        }
        const int mix = knobs[0].slider == nullptr ? 0 : juce::roundToInt(knobs[0].slider->getValue());
        if (s == sound && !voicesMoved && laid && mix == shownMix) return;
        shownMix = mix;
        const bool rearrange = s.mode != sound.mode || s.mono != sound.mono || voicesMoved || !laid;
        sound = s;
        laid = true;
        useNote.setButtonText(sound.last < 0 ? juce::String("LAST NOTE") : "USE " + noteName(sound.last, false));
        useNote.setEnabled(sound.last >= 0 && sound.mode == 0);
        key.setEnabled(sound.mode == 0);
        scale.setEnabled(sound.mode == 0);
        harmony.setEnabled(sound.mode != 2);
        if (rearrange) arrange();
        else placeDots();
        repaint();
    }

    void resized() override { arrange(); }

    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        pedal::body(g, b, tokens::chassis::graphite);
        drawInsetPanel(g, {17.0f, 15.0f, 994.0f, 359.0f}, 7.0f, tokens::surface::bgPanel,
                       sound.on ? juce::Colour{0xff2b6a70} : tokens::border::strong, false);
        const auto caption = [&g](const juce::String& s, int x, int y, int w, bool live, juce::Justification j = juce::Justification::centredLeft) {
            g.setColour(live ? tokens::text::primary : tokens::text::muted);
            g.setFont(tokens::typography::displayFont(tokens::typography::size::caption));
            g.drawText(s, x, y, w, 16, j);
        };
        caption("KEY", 33, 29, 30, sound.mode == 0);
        caption("SCALE", 405, 29, 50, sound.mode == 0);
        caption("HARMONY", 806, 29, 66, sound.mode != 2);
        g.setColour(juce::Colours::white.withAlpha(0.09f));
        g.fillRect(33, 55, 962, 1);
        g.fillRect(33, 274, 962, 1);
        for (const int x : {167, 861}) g.fillRect(x, 62, 1, 200);

        for (int k = 0; k < kVoices; ++k) {
            const auto i = static_cast<size_t>(k);
            const int x = columnX(k);
            const bool on = head[i].getToggleState(), live = on && sound.on;
            const int note = sound.notes[i];
            g.setColour(note >= 0 ? voiceInk(k) : tokens::text::secondary);
            g.setFont(tokens::typography::displayFont(note >= 0 ? 30.0f : 24.0f));
            const juce::String sign = note >= 0 && sound.played >= 0 && note != sound.played
                                          ? juce::String::fromUTF8(note > sound.played ? "\xe2\x96\xb2 " : "\xe2\x96\xbc ") : juce::String();
            g.drawText(!on ? juce::String("OFF") : note < 0 ? juce::String("--") : sign + noteName(note, true), x, 93, 124, 32,
                       juce::Justification::centred);
            const char* const names[3] = {sound.mode == 2 ? "MIDI KEY" : "INTERVAL", time ? "DELAY" : "LEVEL", time ? "DETUNE" : "PAN"};
            for (int row = 0; row < 3; ++row) caption(names[row], x, 128 + 46 * row, 124, live);
        }
        paintScreen(g);
        caption("HUMANIZE", 554, 284, 120, true, juce::Justification::centred);
        caption("PLACE", 754, 284, 120, true, juce::Justification::centred);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::displayFont(20.0f));
        g.drawText("MIDI", 144, 402, 70, 20, juce::Justification::centredLeft);
        g.drawText(sound.on ? "ON" : "OFF", 804, 402, 80, 20, juce::Justification::centredRight);
        g.setColour(sound.on ? tokens::text::primary : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(52.0f, true, 0.16f));
        g.drawText("MULTIVOICER", 264, 384, 500, 56, juce::Justification::centred);
    }

    // The screen: LEVEL / PAN, or DETUNE / DELAY.
    static juce::Rectangle<int> screen() { return {345, 88, 338, 162}; }

    // ---- moving a circle: the two sliders it stands for, one gesture each from the press to the release ----
    struct Held {
        juce::Slider* x = nullptr;
        juce::Slider* y = nullptr;
        double x0 = 0.0, y0 = 0.0;
    };
    Held heldBy(int k) {
        Held h;
        if (k < 0) h.y = time ? nullptr : knobs[0].slider;
        else {
            h.x = time ? static_cast<juce::Slider*>(&bar(k, Detune)) : sound.mono ? nullptr : &bar(k, Pan);
            h.y = &bar(k, time ? Delay : Level);
        }
        if (h.x != nullptr) h.x0 = time ? detuneTo01(h.x->getValue()) : h.x->getValue();
        if (h.y != nullptr) h.y0 = k < 0 ? juce::jmin(1.0, levelTo01(juce::jmin(12.0, guitarDb()))) : time ? h.y->getValue() / 50.0 : levelTo01(h.y->getValue());
        return h;
    }
    void beginDrag(int k) {
        endDrag();
        held = heldBy(k);
        if (held.x != nullptr) gestureX = std::make_unique<juce::Slider::ScopedDragNotification>(*held.x);
        if (held.y != nullptr) gestureY = std::make_unique<juce::Slider::ScopedDragNotification>(*held.y);
    }
    void drag(int k, juce::Point<int> by) {
        if (held.x != nullptr) {
            double v = time ? detuneFrom01(held.x0 + by.x / 145.0) : held.x0 + by.x / kPanPixels;
            if (!time && std::abs(v) < 3.0) v = 0.0;
            held.x->setValue(v, juce::sendNotificationSync);
        }
        if (held.y != nullptr) {
            const double n = held.y0 - by.y / static_cast<double>(kBottom - kTop);
            held.y->setValue(k < 0 ? mixFor(levelFrom01(n)) : time ? 50.0 * n : levelFrom01(juce::jmin(levelTo01(6.0), n)), juce::sendNotificationSync);
        }
    }
    void endDrag() {
        gestureX.reset();
        gestureY.reset();
        held = {};
    }
    void nudge(int k, int x, int y) {
        const auto h = heldBy(k);
        const auto move = [](juce::Slider* s, double by) {
            if (s == nullptr || juce::exactlyEqual(by, 0.0)) return;
            const juce::Slider::ScopedDragNotification gesture(*s);
            s->setValue(s->getValue() + by, juce::sendNotificationSync);
        };
        move(h.x, time ? x : 5.0 * x);
        move(h.y, k < 0 ? -y : time ? y : 0.5 * y);
    }
    void reset(int k) {
        const auto h = heldBy(k);
        for (auto* s : {h.x, h.y}) {
            if (s == nullptr || !s->isDoubleClickReturnEnabled()) continue;
            const juce::Slider::ScopedDragNotification gesture(*s);
            s->setValue(s->getDoubleClickReturnValue(), juce::sendNotificationSync);
        }
    }

private:
    struct Knob { juce::Slider* slider = nullptr; juce::Label* title = nullptr; juce::Label* value = nullptr; };
    static int columnX(int k) {
        static constexpr int x[kVoices] = {33, 177, 727, 871};
        return x[k];
    }
    static juce::String noteName(int note, bool octave) { return juce::MidiMessage::getMidiNoteName(note, true, octave, 4); }

    VoiceBar& bar(int k, Field f) { return bars[static_cast<size_t>(k)][static_cast<size_t>(f)]; }
    Field interval() const { return sound.mode == 1 ? Semitones : Degree; }

    void arrange() {
        key.setBounds(64, 23, 92, 28);
        useNote.setBounds(164, 23, 90, 28);
        scale.setBounds(458, 23, 156, 28);
        harmony.setBounds(880, 21, harmony.idealSize().x, harmony.idealSize().y);
        viewLevel.setBounds(345, 60, 165, 24);
        viewTime.setBounds(518, 60, 165, 24);
        for (int k = 0; k < kVoices; ++k) {
            const auto i = static_cast<size_t>(k);
            const int x = columnX(k);
            head[i].setBounds(x, 62, 124, 26);
            for (int f = 0; f < kBars; ++f) bars[i][static_cast<size_t>(f)].setVisible(false);
            const Field rows[3] = {interval(), time ? Delay : Level, time ? Detune : Pan};
            for (int row = 0; row < 3; ++row) {
                auto& b = bar(k, rows[row]);
                b.setBounds(x, 145 + 46 * row, 124, 25);
                b.dead = row == 0 && sound.mode == 2 ? (sound.notes[i] >= 0 ? noteName(sound.notes[i], true) : juce::String("--"))
                         : rows[row] == Pan && sound.mono ? juce::String("MONO") : juce::String();
                b.ink = head[i].getToggleState() && sound.on ? voiceInk(k) : tokens::border::control;
                b.setEnabled(b.dead.isEmpty());
                b.setVisible(true);
                b.repaint();
            }
        }
        for (size_t i = 0; i < knobs.size(); ++i) {
            if (knobs[i].slider == nullptr) continue;
            const int cx = i == 0 ? 214 : 414;
            knobs[i].title->setBounds(cx - 55, 284, 110, 16);
            knobs[i].slider->setBounds(cx - 24, 302, 48, 48);
            knobs[i].value->setBounds(cx - 55, 352, 110, 18);
        }
        humanize.setBounds(614 - humanize.idealSize().x / 2, 306, humanize.idealSize().x, humanize.idealSize().y);
        place.setBounds(814 - place.idealSize().x / 2, 312, place.idealSize().x, place.idealSize().y);
        midiFoot.setBounds(49, 381, 74, 62);
        onFoot.setBounds(905, 381, 74, 62);
        placeDots();
    }

    // ---- the screen ----
    static constexpr float kTop = 20.0f, kBottom = 140.0f, kPanPixels = 1.45f;
    static double levelTo01(double db) { return std::pow(juce::jlimit(0.0, 1.0, (db + 60.0) / 72.0), 2.59); }
    static double levelFrom01(double n) { return 72.0 * std::pow(juce::jlimit(0.0, 1.0, n), 1.0 / 2.59) - 60.0; }
    static double detuneTo01(double ct) { return std::copysign(std::pow(std::abs(ct) / 50.0, 0.6), ct); } // finer near zero
    static double detuneFrom01(double n) { return std::copysign(50.0 * std::pow(juce::jmin(1.0, std::abs(n)), 1.0 / 0.6), n); }
    int voicesOn() const {
        int n = 0;
        for (const auto& h : head) n += h.getToggleState() ? 1 : 0;
        return n;
    }
    // How much louder the guitar is than a voice at LEVEL 0 dB: the code divides the sum of the voices by the root of their number.
    double guitarDb() const {
        const double m = knobs[0].slider == nullptr ? 0.5 : knobs[0].slider->getValue() / 100.0;
        if (m <= 0.0) return 99.0;
        if (m >= 1.0) return -99.0;
        return 20.0 * std::log10((1.0 - m) / m * std::sqrt(static_cast<double>(juce::jmax(1, voicesOn()))));
    }
    double mixFor(double db) const {
        const double n = std::sqrt(static_cast<double>(juce::jmax(1, voicesOn())));
        return juce::jlimit(0.0, 100.0, 100.0 * n / (std::pow(10.0, db / 20.0) + n));
    }
    float yOf(double n01) const { return kBottom - (kBottom - kTop) * static_cast<float>(n01); }

    juce::Point<float> spot(int k) { // on the screen, from its top left corner
        const float centre = screen().getWidth() * 0.5f;
        if (k < 0) return {centre, time ? kBottom : yOf(levelTo01(juce::jmin(12.0, guitarDb())))};
        if (time)
            return {centre + 145.0f * static_cast<float>(detuneTo01(bar(k, Detune).getValue())),
                    yOf(bar(k, Delay).getValue() / 50.0)};
        return {centre + (sound.mono ? 0.0f : kPanPixels * static_cast<float>(bar(k, Pan).getValue())), yOf(levelTo01(bar(k, Level).getValue()))};
    }
    void placeDots() {
        std::array<juce::Point<float>, kVoices + 1> at;
        for (int k = -1; k < kVoices; ++k) at[static_cast<size_t>(k + 1)] = spot(k);
        // circles that would cover one another step aside; the leg stays at the true place
        std::array<juce::Point<float>, kVoices + 1> moved = at;
        for (size_t i = 1; i < moved.size(); ++i)
            for (int tries = 0; tries < 12; ++tries) {
                bool covers = false;
                for (size_t j = 0; j < i; ++j)
                    covers = covers || ((j == 0 || head[j - 1].getToggleState()) && moved[i].getDistanceFrom(moved[j]) < 30.0f);
                if (!covers) break;
                const float side = i <= 2 ? -1.0f : 1.0f;
                moved[i].x = juce::jlimit(18.0f, static_cast<float>(screen().getWidth()) - 18.0f,
                                          at[i].x + side * (tries % 2 == 0 ? 1.0f : -1.0f) * static_cast<float>(16 * (tries / 2 + 1)));
            }
        for (int k = -1; k < kVoices; ++k) {
            const auto i = static_cast<size_t>(k + 1);
            auto& d = *dots[i];
            const bool shown = k < 0 || head[static_cast<size_t>(k)].getToggleState();
            d.setVisible(shown);
            const int size = k < 0 ? (time ? 36 : 46) : 36;
            d.setBounds(juce::Rectangle<int>(size, size).withCentre(screen().getPosition() + moved[i].toInt()));
            d.setInterceptsMouseClicks(!(k < 0 && time), false); // the guitar is neither detuned nor delayed
            d.setWantsKeyboardFocus(!(k < 0 && time));
            d.setTooltip(k < 0 ? "Guitar: drag up or down to change MIX"
                               : time ? "Drag sideways for DETUNE, up and down for DELAY of this voice"
                                      : "Drag sideways for PAN, up and down for LEVEL of this voice");
            d.repaint();
        }
        legs = at;
        repaint(screen().expanded(40, 20));
    }
    void paintScreen(juce::Graphics& g) {
        const auto r = screen().toFloat();
        drawInsetPanel(g, r, 5.0f, juce::Colour{0xff0c0d11}, tokens::border::strong, false);
        const float base = r.getBottom() - 6.0f;
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.fillRect(r.getX() + 12.0f, base, r.getWidth() - 24.0f, 1.0f);
        g.fillRect(r.getCentreX(), r.getY() + 8.0f, 1.0f, r.getHeight() - 14.0f);
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::status, true));
        const auto mark = [&](const juce::String& s, double n01) {
            g.drawText(s, juce::Rectangle<float>(r.getX() - 34.0f, r.getY() + yOf(n01) - 8.0f, 30.0f, 16.0f), juce::Justification::centredRight);
        };
        if (time) {
            mark("50", 1.0);
            mark("25", 0.5);
            mark("0", 0.0);
            g.drawText("ms", juce::Rectangle<float>(r.getX() - 34.0f, r.getY(), 30.0f, 14.0f), juce::Justification::centredRight);
        } else {
            mark("+6", levelTo01(6.0));
            mark("0", levelTo01(0.0));
            mark("-12", levelTo01(-12.0));
            mark("-inf", 0.0);
        }
        for (int k = -1; k < kVoices; ++k) {
            const auto i = static_cast<size_t>(k + 1);
            if (!dots[i]->isVisible()) continue;
            const auto ink = !sound.on ? tokens::border::control : k < 0 ? guitarInk() : voiceInk(k);
            const auto to = dots[i]->getBounds().getCentre().toFloat();
            if (!time) {
                g.setColour(ink.withAlpha(0.7f));
                g.drawLine(r.getX() + legs[i].x, base, to.x, to.y, k < 0 ? 5.0f : 4.0f);
                g.fillEllipse(r.getX() + legs[i].x - 3.0f, base - 3.0f, 6.0f, 6.0f);
            }
            const int note = k < 0 ? sound.played : sound.notes[static_cast<size_t>(k)];
            if (note >= 0) {
                g.setColour(ink);
                g.setFont(tokens::typography::displayFont(17.0f));
                g.drawText(noteName(note, true), juce::Rectangle<float>(to.x - 27.0f, to.y - static_cast<float>(dots[i]->getHeight()) * 0.5f - 15.0f, 54.0f, 16.0f),
                           juce::Justification::centred);
            }
        }
        // one line under the screen: what matters now
        juce::String foot;
        if (!sound.on) foot = "MULTIVOICER IS OFF";
        else if (sound.mode == 2 && sound.held == 0) foot = "HOLD MIDI KEYS";
        else if (sound.played < 0) foot = "PLAY ONE NOTE";
        else if (voicesOn() == 0) foot = "SWITCH A VOICE ON";
        g.setColour(sound.on ? tokens::status::warning : tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
        g.drawText(foot, juce::Rectangle<float>(r.getX(), r.getBottom() + 4.0f, r.getWidth(), 16.0f), juce::Justification::centred);
        g.setColour(tokens::text::secondary);
        if (foot.isEmpty()) {
            g.drawText(time ? "-50 ct" : sound.mono ? "MONO" : "L", juce::Rectangle<float>(r.getX(), r.getBottom() + 4.0f, 60.0f, 16.0f), juce::Justification::centredLeft);
            g.drawText(time ? "+50 ct" : sound.mono ? "" : "R", juce::Rectangle<float>(r.getRight() - 60.0f, r.getBottom() + 4.0f, 60.0f, 16.0f), juce::Justification::centredRight);
        }
    }

    std::array<Knob, 2> knobs{};
    std::array<juce::Point<float>, kVoices + 1> legs{};
    std::array<bool, kVoices> shownOn{};
    Held held;
    std::unique_ptr<juce::Slider::ScopedDragNotification> gestureX, gestureY;
    int shownMix = -1;
    bool time = false, laid = false;
};

} // namespace buzzrig
