// IrTab — the IR tab (16-ui-amp-cab, variant 1 of 16-ui-ir-loader, R57, R58, R67): the ball, the slots A..F as rows, the file and
// the rare knobs of the chosen slot and the alignment of the slots. A view: it holds no parameter. The editor makes the controls
// with the tab as their parent, attaches them and says what the lines read.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

#include "buzzrig/ui/IntegrationWidgets.h"
#include "buzzrig/ui/IrSlots.h"
#include "buzzrig/ui/IrSphereView.h"
#include "buzzrig/ui/tabs/CabTab.h"

namespace buzzrig {

// The LEVEL of a slot, lying in its row: a mark at 0 dB.
class SlotFader : public RigSlider {
public:
    SlotFader() { setSliderStyle(juce::Slider::LinearHorizontal); }
    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat().reduced(6.0f, 0.0f);
        const float y = r.getCentreY(), x = r.getX() + static_cast<float>(valueToProportionOfLength(getValue())) * r.getWidth(),
                    zero = r.getX() + static_cast<float>(valueToProportionOfLength(0.0)) * r.getWidth();
        g.setColour(juce::Colour{0xff050608});
        g.fillRoundedRectangle(r.getX() - 1.0f, y - 3.0f, r.getWidth() + 2.0f, 6.0f, 3.0f);
        g.setColour(tokens::accent::neonCyan.withAlpha(0.85f));
        g.fillRoundedRectangle(r.getX(), y - 1.7f, juce::jmax(0.0f, x - r.getX()), 3.4f, 1.7f);
        g.setColour(tokens::border::control);
        g.fillRect(zero - 0.5f, y - 9.0f, 1.0f, 4.0f);
        g.fillRect(zero - 0.5f, y + 5.0f, 1.0f, 4.0f);
        const juce::Rectangle<float> cap(x - 5.5f, y - 9.5f, 11.0f, 19.0f);
        g.setColour(juce::Colour{0xff3a3f49});
        g.fillRoundedRectangle(cap, 2.0f);
        g.setColour(hasKeyboardFocus(true) ? tokens::border::active : juce::Colour{0xff6b727e});
        g.drawRoundedRectangle(cap, 2.0f, 1.0f);
        g.setColour(tokens::accent::neonCyan);
        g.fillRect(x - 0.8f, y - 7.0f, 1.6f, 14.0f);
    }
};

// ROTATION and TILT of the ball: the number alone. The ball turns them; a drag, the wheel, the arrows and typing work here.
class NumberDial : public RigSlider {
public:
    void paint(juce::Graphics& g) override {
        if (hasKeyboardFocus(true)) {
            g.setColour(tokens::border::active);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 3.0f, 1.0f);
        }
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(13.0f, true));
        g.drawText(juce::String(getValue(), 1) + juce::String::fromUTF8("\xc2\xb0"), getLocalBounds(), juce::Justification::centred);
    }
};

class IrTab : public juce::Component {
public:
    static constexpr int kSlots = 6;
    static constexpr int kRowX = 476, kRowW = 624, kRowY = 62, kRowPitch = 47, kRowsH = 284;

    struct Slot {
        juce::Button *on = nullptr, *phase = nullptr, *solo = nullptr, *mute = nullptr;
        TabKnob level, pan, delay, hpf, lpf;
        HotSpot row, empty; // a filled slot is a row, an empty one a place to load into
    };
    struct Row {
        juce::String name, sub, share;
        juce::Colour ink = tokens::text::secondary; // of the second line
        bool filled = false, lit = false;
        bool operator==(const Row&) const = default;
    };
    struct Content {
        std::array<Row, kSlots> rows;
        juce::String cabLine, hint, status, file;
        bool sectionOff = false, warn = false;
        bool operator==(const Content&) const = default;
    };

    IrSphereView ball;
    std::array<Slot, kSlots> slots;
    juce::Button* ballOn = nullptr;
    TabKnob focus, rotation, tilt;
    juce::TextButton openCab{"OPEN CAB"}, ballHome{"RESET"}, prev{"<"}, next{">"}, load{"LOAD IR"}, clear{"CLEAR"}, mic{"MIC ON CAB"},
        putBack{"PUT BACK"}, locate{"LOCATE"}, align{"ALIGN SLOTS"}, apply{"APPLY"}, levels{"MATCH LEVELS"}, undo{"UNDO"};
    juce::ComboBox reference;
    std::function<void(int slot)> onSelected;

    IrTab() {
        ball.setPlain(true);
        ball.setInks({kSlotInk[0], kSlotInk[1], kSlotInk[2], kSlotInk[3], kSlotInk[4], kSlotInk[5]});
        ball.setBackdrop(tokens::surface::bgBase);
        addAndMakeVisible(ball);
        for (int i = 0; i < kSlots; ++i) {
            auto& s = slots[static_cast<size_t>(i)];
            const juce::String letter = DualCabIR::getSlotName(i);
            s.row.setComponentID("irRow" + letter);
            s.empty.setComponentID("irEmpty" + letter);
            for (auto* b : {&s.row, &s.empty}) {
                b->onClick = [this, i] { select(i); };
                addChildComponent(b);
            }
        }
        const std::pair<juce::TextButton*, const char*> buttons[] = {{&openCab, "openCab"}, {&ballHome, "irBallHome"}, {&prev, "irPrev"},
            {&next, "irNext"}, {&load, "irLoad"}, {&clear, "irClear"}, {&mic, "irMic"}, {&putBack, "irPutBack"}, {&locate, "irLocate"},
            {&align, "irAlign"}, {&apply, "irApply"}, {&levels, "irLevels"}, {&undo, "irUndo"}};
        for (const auto& [b, id] : buttons) {
            b->setComponentID(id);
            b->setHasFocusOutline(true);
            addAndMakeVisible(b);
        }
        reference.setComponentID("irRef");
        reference.setTitle("Compare with slot");
        reference.addItem("AUTO", 1);
        for (int i = 0; i < kSlots; ++i) reference.addItem(DualCabIR::getSlotName(i), i + 2);
        addAndMakeVisible(reference);
    }

    int selected() const noexcept { return selected_; }
    void select(int slot) {
        slot = juce::jlimit(0, kSlots - 1, slot);
        const bool changed = slot != selected_;
        selected_ = slot;
        resized(); // a chosen empty slot stands as a row: its ON and LEVEL are there to see and to learn
        repaint();
        if (changed && onSelected) onSelected(slot);
    }
    void show(const Content& c) {
        if (c == content_) return;
        bool moved = false;
        for (size_t i = 0; i < c.rows.size(); ++i) moved = moved || c.rows[i].filled != content_.rows[i].filled;
        content_ = c;
        for (int i = 0; i < kSlots; ++i) {
            const auto& row = content_.rows[static_cast<size_t>(i)];
            auto& s = slots[static_cast<size_t>(i)];
            const auto said = "Slot " + DualCabIR::getSlotName(i) + (row.filled ? ", " + row.name : juce::String(", empty")) + ", " + row.sub;
            s.row.setTitle(said);
            s.empty.setTitle(said);
        }
        if (moved) resized();
        repaint();
    }
    const Content& content() const noexcept { return content_; }

    // What ALIGN, MATCH LEVELS and the ball have to say, in full; the tab shows the parts of it.
    juce::String alignState;
    juce::StringArray alignLines, ballLines;

    // A row of its own: every slot that holds something, and the chosen one even while it is empty.
    bool asRow(int slot) const { return content_.rows[static_cast<size_t>(slot)].filled || slot == selected_; }

    // Where the slot stands in the tab: for files dropped on it.
    juce::Rectangle<int> place(int slot) const {
        int filled = 0, empty = 0, at = 0;
        for (int i = 0; i < kSlots; ++i) {
            const bool full = asRow(i);
            if (i < slot) at += full == asRow(slot) ? 1 : 0;
            (full ? filled : empty)++;
        }
        if (asRow(slot)) return {kRowX, kRowY + at * kRowPitch, kRowW, 44};
        const int top = kRowY + filled * kRowPitch, h = juce::jmin(116, kRowsH - filled * kRowPitch), w = (kRowW - (empty - 1) * 8) / juce::jmax(1, empty);
        return {kRowX + at * (w + 8), top, w, h};
    }

    void resized() override {
        ball.setBounds(40, 62, 420, 336);
        openCab.setBounds(1000, 24, 92, 26);
        if (ballOn != nullptr) ballOn->setBounds(56, 424, 54, 30);
        if (focus.slider != nullptr) focus.place(166, 404, 46);
        for (const auto& [k, x] : {std::pair{&rotation, 220}, std::pair{&tilt, 302}})
            if (k->slider != nullptr) k->slider->setBounds(x, 428, 78, 22);
        ballHome.setBounds(390, 418, 68, 28);
        for (int i = 0; i < kSlots; ++i) {
            auto& s = slots[static_cast<size_t>(i)];
            const bool full = asRow(i);
            const auto r = place(i);
            s.row.setVisible(full);
            s.empty.setVisible(!full);
            s.row.setBounds(r.getX() + 42, r.getY() + 4, r.getWidth() - 318, 36);
            s.empty.setBounds(r);
            if (s.on == nullptr) continue;
            s.on->setVisible(full);
            s.on->setBounds(r.getX() + 6, r.getY() + 8, 34, 28);
            s.level.slider->setVisible(full);
            s.level.slider->setBounds(r.getRight() - 270, r.getY() + 8, 140, 28);
            s.level.value->setVisible(full);
            s.level.value->setBounds(r.getRight() - 128, r.getY() + 13, 72, 18);
            s.level.title->setVisible(false);
            const int top = 390;
            s.pan.place(516, top, 38);
            s.delay.place(601, top, 38);
            s.hpf.place(686, top, 38);
            s.lpf.place(771, top, 38);
            int x = 838;
            for (auto* b : {s.phase, s.mute, s.solo}) {
                b->setBounds(x, top + 22, 80, 28);
                x += 88;
            }
        }
        align.setBounds(476, 470, 104, 24);
        apply.setBounds(586, 470, 66, 24);
        levels.setBounds(658, 470, 112, 24);
        undo.setBounds(776, 470, 62, 24);
        reference.setBounds(994, 470, 106, 24);
        showSelected();
    }

    void paint(juce::Graphics& g) override {
        drawTabPanel(g, {24.0f, 6.0f, 1092.0f, 506.0f});
        drawInsetPanel(g, {40.0f, 20.0f, 1060.0f, 34.0f}, 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::displayFont(20.0f, true, 0.08f));
        g.drawText("IR LOADER", 52, 26, 130, 22, juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(12.0f, false));
        g.setColour(content_.sectionOff ? tokens::status::warning : tokens::text::secondary);
        g.drawText(content_.cabLine, 194, 28, 796, 18, juce::Justification::centredLeft, true);

        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(14.0f, true, 0.05f));
        g.drawText("BALL", 56, 404, 54, 16, juce::Justification::centred);
        g.drawText("ROTATION", 220, 410, 78, 16, juce::Justification::centred);
        g.drawText("TILT", 302, 410, 78, 16, juce::Justification::centred);
        g.setFont(tokens::typography::monoFont(11.0f, false));
        g.drawText(content_.hint, 206, 462, 260, 30, juce::Justification::topLeft, true);

        bool anyEmpty = false;
        int filled = 0;
        for (int i = 0; i < kSlots; ++i) {
            const auto& row = content_.rows[static_cast<size_t>(i)];
            const auto r = place(i);
            const bool chosen = i == selected_;
            if (asRow(i)) {
                ++filled;
                drawInsetPanel(g, r.toFloat(), 6.0f, chosen ? juce::Colour{0xff262a33} : juce::Colour{0xff1a1d23},
                               chosen ? kSlotInk[i] : tokens::border::strong, false);
                drawSlotLetter(g, {static_cast<float>(r.getX()) + 44.0f, static_cast<float>(r.getY()) + 10.0f, 24.0f, 24.0f}, i, chosen, !row.lit);
                g.setColour(row.lit ? tokens::text::primary : tokens::text::secondary);
                g.setFont(tokens::typography::monoFont(12.0f, false));
                g.drawText(irCutName(row.filled ? row.name : juce::String("EMPTY SLOT"), g.getCurrentFont(), r.getWidth() - 354), r.getX() + 76, r.getY() + 5, r.getWidth() - 354, 17,
                           juce::Justification::centredLeft, false);
                g.setColour(row.ink);
                g.setFont(tokens::typography::monoFont(10.5f, false));
                g.drawText(row.filled || row.sub.isNotEmpty() ? row.sub : juce::String("DROP WAV, AIFF OR FLAC, OR LOAD IR"), r.getX() + 76, r.getY() + 23, r.getWidth() - 354, 16, juce::Justification::centredLeft, true);
                g.setColour(row.share.containsChar('%') ? tokens::accent::neonCyan : tokens::text::muted);
                g.setFont(tokens::typography::monoFont(12.0f, true));
                g.drawText(row.share, r.getRight() - 54, r.getY() + 13, 46, 18, juce::Justification::centredRight);
            } else {
                anyEmpty = true;
                juce::Path edge, dashed;
                edge.addRoundedRectangle(r.toFloat().reduced(1.0f), 6.0f);
                const float line[] = {4.0f, 4.0f};
                juce::PathStrokeType(1.0f).createDashedStroke(dashed, edge, line, 2);
                g.setColour(chosen ? kSlotInk[i] : tokens::border::control);
                g.fillPath(dashed);
                const float cx = static_cast<float>(r.getCentreX()), cy = static_cast<float>(r.getCentreY());
                const bool tall = r.getHeight() > 60;
                drawSlotLetter(g, {tall ? cx - 12.0f : static_cast<float>(r.getX()) + 8.0f, tall ? cy - 26.0f : cy - 12.0f, 24.0f, 24.0f}, i, false, true);
                const bool fault = row.sub.isNotEmpty();
                g.setColour(fault ? irAlarm() : tokens::text::primary);
                g.setFont(fault ? tokens::typography::monoFont(10.0f, false) : tokens::typography::displayFont(15.0f, true, 0.04f));
                const auto text = tall ? juce::Rectangle<int>(r.getX() + 4, r.getCentreY() + 4, r.getWidth() - 8, 30)
                                       : r.withTrimmedLeft(36).reduced(2, 0);
                g.drawFittedText(fault ? row.sub : juce::String("+ LOAD IR"), text, juce::Justification::centred, 2, 0.8f);
            }
        }
        if (anyEmpty && kRowsH - filled * kRowPitch >= 138) {
            g.setColour(tokens::text::secondary);
            g.setFont(tokens::typography::monoFont(11.0f, false));
            g.drawText("DROP WAV, AIFF OR FLAC ON A LETTER OR ON A ROW", kRowX, kRowY + filled * kRowPitch + 124, kRowW, 16, juce::Justification::centred);
        }

        g.setColour(juce::Colours::black);
        g.fillRect(kRowX, 350, kRowW, 1);
        g.fillRect(kRowX, 465, kRowW, 1);
        const auto& row = content_.rows[static_cast<size_t>(selected_)];
        drawSlotLetter(g, {static_cast<float>(kRowX), 360.0f, 24.0f, 24.0f}, selected_, true, !row.filled);
        if (!name_.isEmpty()) {
            drawInsetPanel(g, name_.toFloat(), 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
            g.setColour(tokens::text::primary);
            g.setFont(tokens::typography::monoFont(11.0f, true));
            const int w = name_.getWidth() - (prev.isVisible() ? 60 : 16);
            g.drawText(irCutName(content_.file, g.getCurrentFont(), w), name_.withSizeKeepingCentre(w, name_.getHeight()),
                       juce::Justification::centred, false);
        }
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(14.0f, true, 0.04f));
        g.drawText("TO SLOT", 920, 473, 68, 18, juce::Justification::centredRight);
        g.setColour(content_.warn ? tokens::status::warning : tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(11.0f, false));
        g.drawText(content_.status, kRowX, 494, kRowW, 15, juce::Justification::centredLeft, true);
    }

    // The buttons of the file line take their places from the right; the name has what is left.
    void layoutFile() {
        int right = kRowX + kRowW;
        const std::pair<juce::TextButton*, int> buttons[] = {{&clear, 62}, {&locate, 70}, {&mic, 96}, {&putBack, 82}, {&load, 82}};
        for (const auto& [b, w] : buttons) {
            if (!b->isVisible()) continue;
            right -= w;
            b->setBounds(right, 358, w, 28);
            right -= 6;
        }
        name_ = {kRowX + 32, 358, juce::jmax(0, right - kRowX - 32), 28};
        prev.setBounds(name_.getX() + 2, 360, 24, 24);
        next.setBounds(name_.getRight() - 26, 360, 24, 24);
        repaint();
    }

private:
    void showSelected() {
        for (int i = 0; i < kSlots; ++i) {
            const auto& s = slots[static_cast<size_t>(i)];
            const bool on = i == selected_;
            for (const auto* k : {&s.pan, &s.delay, &s.hpf, &s.lpf}) k->show(on);
            for (auto* b : {s.phase, s.mute, s.solo})
                if (b != nullptr) b->setVisible(on);
            const float alpha = content_.rows[static_cast<size_t>(i)].filled ? 1.0f : 0.45f; // an empty slot steps back
            for (const auto* k : {&s.pan, &s.delay, &s.hpf, &s.lpf}) k->dim(alpha);
            for (auto* b : {s.phase, s.mute, s.solo})
                if (b != nullptr) b->setAlpha(alpha);
        }
    }

    Content content_;
    juce::Rectangle<int> name_;
    int selected_ = 0;
};

} // namespace buzzrig
