// NamTab — the NAM tab (16-ui-nam, R51 and R71): four pedal slots in the order they play, before DRIVE. A view: it holds no
// parameter and calls no processor. The editor makes the knobs and footswitches, hands them to a slot, attaches them, tells the
// tab what each slot holds and does what the callbacks ask.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

#include "buzzrig/ui/Pedal.h"

namespace buzzrig {

// 16-ui-nam, R100: when to say that the NAM pedals are too much for the machine. It takes a while above kOn to say it and a
// longer while below kOff to take it back, so the words do not blink. Ticks are the 30 Hz of the window.
struct NamOverload {
    static constexpr float kOn = 0.80f, kOff = 0.65f; // load of the block: the time spent over the time there is
    static constexpr int kRise = 15, kFall = 90;
    bool shown = false;
    int ticks = 0;
    bool tick(float load, bool playing) {
        if (!playing) { shown = false; ticks = 0; return false; }
        const bool towards = shown ? load < kOff : load >= kOn;
        ticks = towards ? ticks + 1 : 0;
        if (ticks >= (shown ? kFall : kRise)) { shown = !shown; ticks = 0; }
        return shown;
    }
};

class NamTab : public juce::Component {
public:
    static constexpr int kSlots = 4;
    static constexpr int kSlotW = 264, kSlotY = 52, kFirstX = 24, kPitch = 276;

    struct State {
        juce::String name;    // of the model, "" for an empty slot
        juce::String path;    // for the tip
        juce::String note;    // a failed load, the hint of R93, a missing file
        bool warning = false; // the note asks for something to be done
        bool on = false, missing = false, loading = false;
        bool operator==(const State& o) const {
            return name == o.name && path == o.path && note == o.note && warning == o.warning && on == o.on && missing == o.missing
                   && loading == o.loading;
        }
    };

    // The pedal of a callback is its number 0..3 (the one that picks the parameters), a place is where it stands.
    std::function<void(int pedal)> onLoad, onClear, onLocate;
    std::function<void(int pedal, const juce::File&)> onFile;
    std::function<void(int fromPlace, int toPlace)> onMove;

    // The parameter ids, file and button ids of pedal 0 carry no number: "pedalNamOn", "pedalNam2On".
    static juce::String id(int pedal, const char* what) { return "pedalNam" + (pedal > 0 ? juce::String(pedal + 1) : juce::String()) + what; }

    class Slot : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient {
    public:
        Slot(NamTab& t, int p) : tab(t), pedal(p) {
            setTitle("NAM pedal " + juce::String(p + 1));
            name.setComponentID(id(p, "Status"));
            name.setFont(tokens::typography::displayFont(24.0f, true, 0.02f));
            name.setMinimumHorizontalScale(0.7f);
            name.setInterceptsMouseClicks(false, false);
            state.setComponentID(id(p, "State"));
            state.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            state.setInterceptsMouseClicks(false, false);
            note.setComponentID(id(p, "Note"));
            note.setFont(tokens::typography::monoFont(tokens::typography::size::status));
            note.setJustificationType(juce::Justification::centred);
            note.setMinimumHorizontalScale(1.0f);
            note.setInterceptsMouseClicks(false, false);
            load.setComponentID(id(p, "Load"));
            clear.setComponentID(id(p, "Clear"));
            locate.setComponentID(id(p, "Locate"));
            earlier.setComponentID(id(p, "Earlier"));
            later.setComponentID(id(p, "Later"));
            load.onClick = [this] { if (tab.onLoad) tab.onLoad(pedal); };
            clear.onClick = [this] { if (tab.onClear) tab.onClear(pedal); };
            locate.onClick = [this] { if (tab.onLocate) tab.onLocate(pedal); };
            earlier.onClick = [this] { if (tab.onMove) tab.onMove(place, place - 1); };
            later.onClick = [this] { if (tab.onMove) tab.onMove(place, place + 1); };
            earlier.setTooltip("Play this pedal one place earlier. You can also drag it by its name");
            later.setTooltip("Play this pedal one place later. You can also drag it by its name");
            locate.setTooltip("Find the model file of this pedal on the disk");
            for (juce::Component* c : std::initializer_list<juce::Component*>{&name, &state, &note, &load, &clear, &locate, &earlier, &later}) {
                addChildComponent(c);
                c->setVisible(true);
            }
            for (auto* b : {&load, &clear, &locate, &earlier, &later}) b->setHasFocusOutline(true);
        }

        // The controls of the editor: the knob with its caption and value, and the footswitch.
        void adopt(int which, juce::Slider& slider, juce::Label& title, juce::Label& value) { knobs[static_cast<size_t>(which)] = {&slider, &title, &value}; }
        void adopt(juce::Button& footswitch) { foot = &footswitch; }

        void show(const State& s, int at, bool runs) {
            const bool same = s == held && at == place && runs == sectionRuns && laid;
            held = s;
            place = at;
            sectionRuns = runs;
            const bool empty = held.name.isEmpty() && !held.missing;
            name.setText(empty ? juce::String("EMPTY") : held.name, juce::dontSendNotification);
            state.setText(held.loading ? juce::String("LOADING") : held.missing ? juce::String("MISSING") : empty ? juce::String("SIGNAL PASSES")
                                       : juce::String(pedal::stateText(runs, held.on)), juce::dontSendNotification);
            note.setText(held.note, juce::dontSendNotification);
            if (same) return;
            const bool lit = isLit();
            name.setColour(juce::Label::textColourId, lit ? paintOf().ink : tokens::text::secondary);
            state.setColour(juce::Label::textColourId, held.missing ? tokens::status::warning : lit ? paintOf().ink : tokens::text::secondary);
            note.setColour(juce::Label::textColourId, held.warning ? tokens::status::warning : tokens::text::secondary);
            setTooltip(held.path);
            load.setButtonText(empty ? juce::String("LOAD .NAM...") : juce::String("REPLACE..."));
            clear.setVisible(!empty);
            locate.setVisible(held.missing);
            earlier.setEnabled(place > 0);
            later.setEnabled(place < kSlots - 1);
            for (auto& k : knobs) // an empty slot has nothing to level: the knobs stand back, their parameters stay reachable
                for (juce::Component* c : std::initializer_list<juce::Component*>{k.slider, k.title, k.value})
                    if (c != nullptr) c->setAlpha(empty ? 0.4f : 1.0f);
            laid = true;
            resized();
            repaint();
        }

        void resized() override {
            const auto b = getLocalBounds();
            const bool empty = held.name.isEmpty() && !held.missing;
            name.setBounds(24, 24, b.getWidth() - 48, 30);
            state.setBounds(24, 54, b.getWidth() - 48, 18);
            note.setBounds(17, 84, b.getWidth() - 34, held.missing ? 30 : 46);
            locate.setBounds(b.getCentreX() - 75, 116, 150, 26);
            for (size_t i = 0; i < knobs.size(); ++i) {
                const int cx = i == 0 ? 74 : 190;
                if (knobs[i].slider == nullptr) continue;
                knobs[i].title->setBounds(cx - 50, 148, 100, 16);
                knobs[i].slider->setBounds(cx - 37, 168, 74, 74);
                knobs[i].value->setBounds(cx - 50, 246, 100, 18);
            }
            load.setBounds(17, 290, empty ? b.getWidth() - 34 : 146, 28);
            clear.setBounds(169, 290, b.getWidth() - 186, 28);
            if (foot != nullptr) foot->setBounds(pedal::footswitch(b));
            earlier.setBounds(17, b.getHeight() - 38, 34, 28);
            later.setBounds(b.getWidth() - 51, b.getHeight() - 38, 34, 28);
        }

        void paint(juce::Graphics& g) override {
            const auto box = getLocalBounds().toFloat();
            const auto& paint = paintOf();
            const bool lit = isLit(), empty = held.name.isEmpty() && !held.missing;
            pedal::body(g, box, paint);
            g.setColour(paint.ink.withAlpha(lit ? 1.0f : 0.6f));
            g.fillRect(box.reduced(30.0f, 0.0f).withHeight(3.0f).translated(0.0f, 9.0f));
            drawInsetPanel(g, {17.0f, 18.0f, box.getWidth() - 34.0f, 62.0f}, tokens::radii::md, tokens::surface::bgBase,
                           held.missing ? tokens::status::warning : lit ? paint.ink : tokens::border::strong, false);
            if (!sectionRuns && !empty) pedal::savedState(g, getLocalBounds(), held.on);
            drawIndustrialNameplate(g, {56.0f, box.getHeight() - 35.0f, box.getWidth() - 112.0f, 22.0f}, "NAM", lit,
                                    juce::String(place + 1) + " OF " + juce::String(kSlots));
            if (over) {
                g.setColour(tokens::accent::neonCyan);
                g.drawRoundedRectangle(box.reduced(2.0f), tokens::radii::chassis, 2.0f);
            }
        }

        // A .nam file dropped on the slot is loaded into it.
        bool isInterestedInFileDrag(const juce::StringArray& files) override { return files.size() == 1 && files[0].endsWithIgnoreCase(".nam"); }
        void fileDragEnter(const juce::StringArray&, int, int) override { over = true; repaint(); }
        void fileDragExit(const juce::StringArray&) override { over = false; repaint(); }
        void filesDropped(const juce::StringArray& files, int, int) override {
            over = false;
            repaint();
            if (tab.onFile && isInterestedInFileDrag(files)) tab.onFile(pedal, juce::File(files[0]));
        }
        // Dragged by its name window to another place.
        void mouseUp(const juce::MouseEvent& e) override {
            if (!e.mouseWasDraggedSinceMouseDown() || e.getMouseDownY() > 80 || !tab.onMove) return;
            const int x = e.getEventRelativeTo(&tab).x;
            const int to = juce::jlimit(0, kSlots - 1, (x - kFirstX) / kPitch);
            if (to != place) tab.onMove(place, to);
        }

        bool isLit() const { return sectionRuns && held.on && held.name.isNotEmpty() && !held.missing; }
        // The paint belongs to the pedal and goes with it.
        const tokens::chassis::Paint& paintOf() const {
            static const tokens::chassis::Paint paints[kSlots] = {
                {juce::Colour{0xff26322c}, juce::Colour{0xff111713}, juce::Colour{0xff7FE0B0}},
                {juce::Colour{0xff282e3a}, juce::Colour{0xff12151c}, juce::Colour{0xff8FB8FF}},
                {juce::Colour{0xff33262b}, juce::Colour{0xff181113}, juce::Colour{0xffFF9DB5}},
                {juce::Colour{0xff2f2f25}, juce::Colour{0xff151510}, juce::Colour{0xffD8E27A}}};
            return paints[pedal];
        }

        struct Knob { juce::Slider* slider = nullptr; juce::Label* title = nullptr; juce::Label* value = nullptr; };
        NamTab& tab;
        const int pedal;
        juce::Label name, state, note;
        juce::TextButton load{"LOAD .NAM..."}, clear{"CLEAR"}, locate{"LOCATE FILE..."};
        juce::TextButton earlier{juce::String::fromUTF8("\xe2\x80\xb9")}, later{juce::String::fromUTF8("\xe2\x80\xba")};
        std::array<Knob, 2> knobs{};
        juce::Button* foot = nullptr;
        State held;
        int place = 0;
        bool sectionRuns = true, over = false, laid = false;
    };

    NamTab() {
        for (int p = 0; p < kSlots; ++p) {
            slots_[static_cast<size_t>(p)] = std::make_unique<Slot>(*this, p);
            addAndMakeVisible(*slots_[static_cast<size_t>(p)]);
        }
        overload_.setComponentID("namOverload");
        overload_.setFont(tokens::typography::monoFont(tokens::typography::size::status, true));
        overload_.setColour(juce::Label::textColourId, tokens::status::warning);
        overload_.setMinimumHorizontalScale(0.8f);
        overload_.setText("CPU AT THE LIMIT: switch a NAM pedal off, raise the buffer or load a lighter model", juce::dontSendNotification);
        addChildComponent(overload_);
    }

    Slot& slot(int pedal) { return *slots_[static_cast<size_t>(pedal)]; }

    // order[place] = the pedal that stands there.
    void show(const std::array<int, kSlots>& order, const std::array<State, kSlots>& states, bool sectionRuns) {
        for (int at = 0; at < kSlots; ++at) {
            const int p = order[static_cast<size_t>(at)];
            auto& s = slot(p);
            s.setBounds(kFirstX + at * kPitch, kSlotY, kSlotW, pedal::kHeight);
            s.show(states[static_cast<size_t>(p)], at, sectionRuns);
        }
    }
    void showOverload(bool on) {
        if (on == overload_.isVisible()) return;
        overload_.setVisible(on);
        repaint(0, 0, getWidth(), kSlotY - 4);
    }

    void resized() override { overload_.setBounds(24, 14, 870, 26); }

    void paint(juce::Graphics& g) override {
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
        if (!overload_.isVisible())
            g.drawText(juce::String::fromUTF8("SIGNAL: 1 \xe2\x86\x92 2 \xe2\x86\x92 3 \xe2\x86\x92 4 \xe2\x86\x92 DRIVE.  DRIVE OFF SWITCHES NAM OFF TOO"),
                       24, 14, 870, 26, juce::Justification::centredLeft);
        g.setColour(tokens::accent::neonCyan);
        for (int i = 1; i < kSlots; ++i) { // the way of the signal between the bodies
            const float x = static_cast<float>(kFirstX + i * kPitch) - 6.0f, y = static_cast<float>(kSlotY) + 110.0f;
            juce::Path arrow;
            arrow.startNewSubPath(x - 3.0f, y - 7.0f);
            arrow.lineTo(x + 3.0f, y);
            arrow.lineTo(x - 3.0f, y + 7.0f);
            g.strokePath(arrow, juce::PathStrokeType(2.0f));
        }
    }

private:
    std::array<std::unique_ptr<Slot>, kSlots> slots_;
    juce::Label overload_;
};

} // namespace buzzrig
