// CabTab — the CAB tab (16-ui-amp-cab, R53, R57, R58, R66): the picture with the two microphones, a card for each cabinet, the
// knobs of the chosen microphone and what the IR tab does meanwhile. A view: it holds no parameter. The editor makes the
// controls with the tab as their parent, attaches them and says what the lines read.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

#include "buzzrig/ui/BuzzRigLookAndFeel.h"
#include "buzzrig/ui/tabs/CabStage.h"

namespace buzzrig {

// A control of the tabs CAB and IR that has its parameter attached: the slider and, if the tab draws them, its two texts.
struct TabKnob {
    juce::Slider* slider = nullptr;
    juce::Label* title = nullptr;
    juce::Label* value = nullptr;
    void place(int centreX, int top, int size) const { // title, knob and value, one below the other
        title->setBounds(centreX - 42, top, 84, 16);
        slider->setBounds(centreX - size / 2, top + 16, size, size);
        value->setBounds(centreX - 42, top + 18 + size, 84, 16);
    }
    void show(bool on) const {
        for (juce::Component* c : {static_cast<juce::Component*>(slider), static_cast<juce::Component*>(title), static_cast<juce::Component*>(value)})
            if (c != nullptr) c->setVisible(on);
    }
    void dim(float alpha) const {
        for (juce::Component* c : {static_cast<juce::Component*>(slider), static_cast<juce::Component*>(title), static_cast<juce::Component*>(value)})
            if (c != nullptr) c->setAlpha(alpha);
    }
};

// A place that takes a click and draws nothing of its own but the focus: the tab has painted what stands there.
class HotSpot : public juce::Button {
public:
    HotSpot() : juce::Button({}) {
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void paintButton(juce::Graphics& g, bool over, bool) override {
        if (!over && !hasKeyboardFocus(false)) return;
        g.setColour(hasKeyboardFocus(false) ? tokens::border::active : tokens::border::control.withAlpha(0.6f));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), tokens::radii::md, 1.2f);
    }
};

inline const juce::Colour kSlotInk[6] = {juce::Colour{0xff8FB8FF}, juce::Colour{0xffFF9D8A}, juce::Colour{0xffA8E67A},
                                         juce::Colour{0xffD2A8FF}, juce::Colour{0xffFF9AD0}, juce::Colour{0xffE6D89A}};

inline void drawSlotLetter(juce::Graphics& g, juce::Rectangle<float> at, int slot, bool filled, bool dim) {
    const auto ink = dim ? juce::Colour{0xffA6AFBC} : kSlotInk[juce::jlimit(0, 5, slot)];
    g.setColour(filled ? ink : juce::Colour{0xe6101115});
    g.fillEllipse(at);
    g.setColour(ink);
    g.drawEllipse(at.reduced(0.8f), 1.6f);
    g.setColour(filled ? juce::Colour{0xff101115} : ink);
    g.setFont(tokens::typography::displayFont(15.0f, true));
    g.drawText(juce::String::charToString(static_cast<juce::juce_wchar>('A' + slot)), at, juce::Justification::centred);
}

inline void drawTabPanel(juce::Graphics& g, juce::Rectangle<float> r) {
    drawIndustrialChassis(g, r, juce::Colour{0xff292d34}, juce::Colour{0xff13151a}, 8.0f, 0.06f, false);
    for (const auto p : {r.getTopLeft().translated(10, 10), r.getTopRight().translated(-10, 10), r.getBottomLeft().translated(10, -10),
                         r.getBottomRight().translated(-10, -10)})
        drawSocketScrew(g, p, 3.2f);
}

class CabTab : public juce::Component {
public:
    static constexpr int kCardX = 596, kCardW = 254, kCardGap = 266;

    struct Card {
        juce::ComboBox* box = nullptr;
        juce::Button *prev = nullptr, *next = nullptr, *power = nullptr;
        juce::Label* status = nullptr;
        HotSpot pick;              // the title: shows the knobs of this microphone
        juce::TextButton action;   // FILE ON IR, FIX ON IR or PUT BACK
    };
    struct Mic {
        TabKnob pos, dist, level, pan, delay, hpf, lpf;
        juce::Button *phase = nullptr, *solo = nullptr, *mute = nullptr;
    };
    struct Content {
        std::array<juce::String, 2> state, name;
        std::array<bool, 2> lit{};
        juce::String irLine, ballLine;
        bool operator==(const Content&) const = default;
    };

    DualSpeakerStack stage;
    std::array<Card, 2> cards;
    std::array<Mic, 2> mics;
    TabKnob dynamics;
    juce::TextButton openIr{"OPEN IR"};

    CabTab() {
        addAndMakeVisible(stage);
        for (int i = 0; i < 2; ++i) {
            auto& c = cards[static_cast<size_t>(i)];
            const juce::String letter = i == 0 ? "A" : "B";
            c.pick.setComponentID("cabPick" + letter);
            c.pick.setTitle("Microphone " + letter + ", show its knobs");
            c.pick.onClick = [this, i] { stage.select(i); };
            c.action.setComponentID("cabGo" + letter);
            c.action.setHasFocusOutline(true);
            addAndMakeVisible(c.pick);
            addChildComponent(c.action);
        }
        openIr.setComponentID("openIr");
        openIr.setHasFocusOutline(true);
        addAndMakeVisible(openIr);
    }

    void show(const Content& c) {
        if (c == content_) return;
        content_ = c;
        repaint();
    }
    const Content& content() const noexcept { return content_; }

    // The knobs of the chosen microphone stand in the panel, those of the other one are hidden.
    void selectMic(int mic) {
        mic_ = juce::jlimit(0, 1, mic);
        for (int i = 0; i < 2; ++i) {
            const auto& m = mics[static_cast<size_t>(i)];
            const bool on = i == mic_;
            for (const auto* k : {&m.pos, &m.dist, &m.level, &m.pan, &m.delay, &m.hpf, &m.lpf}) k->show(on);
            for (auto* b : {m.phase, m.solo, m.mute})
                if (b != nullptr) b->setVisible(on);
        }
        repaint();
    }
    int selectedMic() const noexcept { return mic_; }

    void resized() override {
        stage.setBounds(DualSpeakerStack::place());
        for (int i = 0; i < 2; ++i) {
            auto& c = cards[static_cast<size_t>(i)];
            const int x = kCardX + i * kCardGap;
            c.pick.setBounds(x + 12, 16, kCardW - 68 - 58, 28);
            if (c.power != nullptr) c.power->setBounds(x + kCardW - 50, 16, 36, 28);
            if (c.prev != nullptr) c.prev->setBounds(x + 12, 49, 26, 26);
            if (c.box != nullptr) c.box->setBounds(x + 40, 49, kCardW - 80, 26);
            if (c.next != nullptr) c.next->setBounds(x + kCardW - 38, 49, 26, 26);
            if (c.status != nullptr) c.status->setBounds(x + 12, 80, c.action.isVisible() ? 136 : kCardW - 24, 22);
            c.action.setBounds(x + kCardW - 104, 80, 92, 22);
        }
        for (const auto& m : mics) {
            if (m.pos.slider == nullptr) continue;
            m.pos.place(678, 174, 58);
            m.dist.place(810, 174, 58);
            m.level.place(936, 174, 58);
            m.pan.place(1044, 174, 58);
            m.delay.place(660, 282, 42);
            m.hpf.place(746, 282, 42);
            m.lpf.place(832, 282, 42);
            int x = 884;
            for (auto* b : {m.phase, m.mute, m.solo}) {
                b->setBounds(x, 304, 62, 28);
                x += 72;
            }
        }
        if (dynamics.slider != nullptr) dynamics.place(666, 419, 42);
        openIr.setBounds(1002, 428, 90, 28);
    }
    // The card shows or hides its action: the status beside it takes the rest of the line.
    void setAction(int i, const juce::String& text) {
        auto& c = cards[static_cast<size_t>(i)];
        const bool on = text.isNotEmpty();
        if (c.action.getButtonText() == text && c.action.isVisible() == on) return;
        c.action.setButtonText(text);
        c.action.setVisible(on);
        resized();
    }

    void paint(juce::Graphics& g) override {
        for (int i = 0; i < 2; ++i) {
            const int x = kCardX + i * kCardGap;
            const bool chosen = i == mic_, lit = content_.lit[static_cast<size_t>(i)];
            const juce::Rectangle<float> r(static_cast<float>(x), 7.0f, static_cast<float>(kCardW), 106.0f);
            drawTabPanel(g, r);
            if (chosen) {
                g.setColour(kSlotInk[i]);
                g.drawRoundedRectangle(r.reduced(2.0f), 7.0f, 1.4f);
            }
            drawSlotLetter(g, {static_cast<float>(x) + 22.0f, 18.0f, 24.0f, 24.0f}, i, chosen, !lit);
            g.setColour(tokens::text::primary);
            g.setFont(tokens::typography::displayFont(17.0f, true, 0.04f));
            g.drawText(juce::String("CABINET ") + (i == 0 ? "A" : "B"), x + 52, 20, 90, 20, juce::Justification::centredLeft);
            g.setColour(lit ? tokens::accent::neonCyan : tokens::text::primary);
            g.setFont(tokens::typography::monoFont(12.0f, true));
            g.drawText(content_.state[static_cast<size_t>(i)], x + 126, 21, 76, 18, juce::Justification::centredRight);
        }

        drawTabPanel(g, {596.0f, 120.0f, 520.0f, 282.0f});
        drawInsetPanel(g, {612.0f, 136.0f, 488.0f, 34.0f}, 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        const bool lit = content_.lit[static_cast<size_t>(mic_)];
        drawSlotLetter(g, {620.0f, 141.0f, 24.0f, 24.0f}, mic_, true, !lit);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::displayFont(20.0f, true, 0.04f));
        g.drawText(juce::String("MIC ") + (mic_ == 0 ? "A" : "B"), 652, 142, 80, 22, juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(12.0f, false));
        g.drawText(content_.name[static_cast<size_t>(mic_)], 732, 144, 358, 18, juce::Justification::centredRight, true);
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(13.0f, true, 0.04f));
        for (const auto& [x, word] : {std::pair{612, "CENTER"}, std::pair{704, "EDGE"}, std::pair{744, "CLOSE"}, std::pair{844, "FAR"}})
            g.drawText(word, x - 8, 250, 56, 16, juce::Justification::centred);
        g.setColour(juce::Colours::black);
        g.fillRect(614, 273, 484, 1);
        juce::Path edge, dashed;
        edge.addRoundedRectangle(juce::Rectangle<float>(622.0f, 366.0f, 468.0f, 24.0f), 4.0f);
        const float line[] = {4.0f, 4.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, edge, line, 2);
        g.setColour(tokens::border::control);
        g.fillPath(dashed);
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(12.0f, false));
        g.drawText("MIC TYPE, 6 TO CHOOSE FROM", 634, 369, 300, 18, juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(12.0f, true));
        g.drawText("PLANNED", 990, 369, 90, 18, juce::Justification::centredRight);

        drawTabPanel(g, {596.0f, 411.0f, 520.0f, 98.0f});
        g.setColour(juce::Colours::black);
        g.fillRect(730, 427, 1, 66);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(11.0f, false));
        g.drawText(content_.irLine, 746, 432, 250, 18, juce::Justification::centredLeft, true);
        g.setColour(tokens::text::secondary);
        g.drawText(content_.ballLine, 746, 454, 250, 18, juce::Justification::centredLeft, true);
    }

private:
    Content content_;
    int mic_ = 0;
};

} // namespace buzzrig
