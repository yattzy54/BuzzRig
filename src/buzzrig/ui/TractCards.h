// TractCards — the planned modules of the PITCH, DRIVE, MOD, AMP, EQ and CAB tabs as data (16-ui-tract). Only
// SUB (21-sub-block), PRE-EQ (10-eq-connect), HM-2 (21-hm2), ALIGN (11-cab-align), the IR slots (11-mir-ui), the IR ball (11-ir-sphere) and the EQ position (12-eq-position) are connected, by the editor; nothing here processes audio. The connecting tasks attach to control(id);
// card ids and control ids are stable. A control set holds only what the task card or the DSP header names; ranges and
// defaults are shown only where one of them defines them.
#pragma once

#include <cmath>

#include "buzzrig/dsp/DualCabIR.h"
#include "buzzrig/dsp/PalmEq.h"
#include "buzzrig/dsp/PreEq.h"
#include "buzzrig/ui/CardBuilder.h"
#include "buzzrig/ui/IrSlots.h"
#include "buzzrig/ui/IrSphereView.h"

namespace buzzrig {

// The place a connected module fills with a model, an IR or a result: fixed lines of text for now.
class TextReadout : public juce::Component {
public:
    TextReadout() { setInterceptsMouseClicks(false, false); }
    void setLines(juce::StringArray lines) { lines_ = std::move(lines); repaint(); }
    const juce::StringArray& lines() const noexcept { return lines_; }
    void setColumns() { justification_ = juce::Justification::centredLeft; } // lines of a table

    void paint(juce::Graphics& g) override {
        drawInsetPanel(g, getLocalBounds().toFloat(), 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        if (lines_.isEmpty()) return;
        auto area = getLocalBounds().reduced(6, 4);
        const int h = juce::jmin(20, area.getHeight() / lines_.size());
        area = area.withSizeKeepingCentre(area.getWidth(), h * lines_.size());
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(11.0f, true));
        for (const auto& line : lines_) g.drawText(line, area.removeFromTop(h), justification_);
    }

private:
    juce::StringArray lines_;
    juce::Justification justification_{juce::Justification::centred};
};

// 12-eq-position: where the EQ stands, and what that means with the present Doubler position. One row beside the Doubler
// list, so not a card.
class EqPositionRow : public juce::Component {
public:
    EqPositionRow() {
        setComponentID("eqPositionRow");
        for (auto* l : {&caption_, &place_}) {
            l->setFont(tokens::typography::displayFont(10.0f, true, tokens::typography::labelTracking));
            l->setColour(juce::Label::textColourId, tokens::text::secondary);
            l->setJustificationType(juce::Justification::centredLeft);
            l->setInterceptsMouseClicks(false, false);
            addAndMakeVisible(*l);
        }
        caption_.setText("EQ POSITION", juce::dontSendNotification);
        choice_.setTitle("EQ position");
        choice_.setWantsKeyboardFocus(true);
        choice_.setHasFocusOutline(true);
        addAndMakeVisible(choice_);
        showPlace(false);
    }
    EffectCard::Segments& choice() noexcept { return choice_; }
    void showPlace(bool doublerAtEnd) {
        place_.setText(choice_.getSelectedIndex() == 0 ? "BETWEEN AMP AND CAB"
                       : doublerAtEnd ? "END OF CHAIN, BEFORE THE DOUBLER" : "END OF CHAIN, AFTER THE DOUBLER", juce::dontSendNotification);
    }
    juce::String placeText() const { return place_.getText(); }
    void resized() override {
        auto area = getLocalBounds();
        caption_.setBounds(area.removeFromLeft(100));
        choice_.setBounds(area.removeFromLeft(140));
        place_.setBounds(area.withTrimmedLeft(8));
    }

private:
    juce::Label caption_, place_;
    EffectCard::Segments choice_{"eqPosition", {"PRE-CAB", "END"}};
};

namespace tract {

using Kind = EffectCard::Kind;
using Range = EffectCard::Range;

inline EffectCard::Control knob(const juce::String& id, const juce::String& label, juce::Rectangle<int> b, Range r = {}) {
    return {id, Kind::Knob, label, b, {}, 0, r};
}
inline EffectCard::Control button(const juce::String& id, const juce::String& label, juce::Rectangle<int> b) {
    return {id, Kind::Button, label, b};
}
inline EffectCard::Control footswitch(const juce::String& id, juce::Rectangle<int> b) {
    return {id, Kind::Footswitch, "ON", b};
}
inline EffectCard::Control caption(const juce::String& id, const juce::String& text, juce::Rectangle<int> b) {
    return {id, Kind::Label, text, b};
}
inline EffectCard::Control text(const juce::String& id, juce::Rectangle<int> b, juce::StringArray lines) {
    auto c = readout<TextReadout>("", "", b, [lines](TextReadout& view) { view.setLines(lines); });
    c.id = id;
    return c;
}
// Skew that puts the geometric mean in the middle of the travel.
inline double logSkew(double lo, double hi) { return std::log(0.5) / std::log((std::sqrt(lo * hi) - lo) / (hi - lo)); }

} // namespace tract

// ---- PITCH: 21-sub-block (R17). One knob, 0 % = off. ----
inline EffectCard::Spec subCardSpec() {
    return {"card.sub", "SUB", "PITCH", {tract::knob("sub", "SUB", {50, 180, 88, 88}, {0.0, 100.0, 0.0, 1.0, 1.0, "%"})}};
}

// ---- DRIVE page 2 ----
// 21-hm2: the four knobs of the reference in percent, its own switch, and its place in the chain or why it is silent (filled by the editor).
inline EffectCard::Spec hm2CardSpec() {
    const EffectCard::Range percent{0.0, 100.0, 50.0, 0.1, 1.0, "%"};
    return {"card.hm2", "SAW", "DRIVE",
            {tract::text("status", {20, 98, 260, 40}, {"LAST PEDAL OF DRIVE", "GRIT > OD > DIRT > FUZZ > SAW"}),
             tract::knob("drive", "DRIVE", {48, 158, 84, 84}, percent), tract::knob("level", "LEVEL", {168, 158, 84, 84}, percent),
             tract::knob("bass", "BASS", {48, 270, 84, 84}, percent), tract::knob("treble", "TREBLE", {168, 270, 84, 84}, percent),
             tract::footswitch("hm2On", {113, 374, 74, 60})}};
}

// 07-nam-capture: per pedal DSP / NAM capture (default DSP), load, clear, name and status, input and output trim in dB
// (no range given).
inline EffectCard::Spec namCaptureCardSpec() {
    EffectCard::Spec spec{"card.namCapture", "NAM CAPTURE", "DRIVE", {}};
    const char* ids[] = {"od", "drt", "grind", "fuzz"};
    const char* names[] = {"OD", "DIRT", "GRIT", "FUZZ"};
    for (int i = 0; i < 4; ++i) {
        const juce::String id = ids[i];
        const int x = 12 + 86 * i;
        spec.controls.push_back(tract::caption(id + "Name", names[i], {x, 98, 86, 14}));
        EffectCard::Control mode{id + "Mode", tract::Kind::Switch, {}, {x + 3, 122, 80, 24}, {"DSP", "NAM"}};
        spec.controls.push_back(mode);
        spec.controls.push_back(tract::text(id + "Model", {x + 3, 156, 80, 44}, {"NO", "MODEL"}));
        spec.controls.push_back(tract::button(id + "Load", "LOAD", {x + 3, 210, 80, 24}));
        spec.controls.push_back(tract::button(id + "Clear", "CLEAR", {x + 3, 240, 80, 24}));
        spec.controls.push_back(tract::knob(id + "In", "IN dB", {x + 17, 296, 52, 52}));
        spec.controls.push_back(tract::knob(id + "Out", "OUT dB", {x + 17, 372, 52, 52}));
    }
    return spec;
}

// 05-nam-pedal-chain: slots 2-4 (slot 1 is the Pedal NAM strip of page 1): On, model, name and status, In / Out trim,
// Clear, reorder arrows. No ranges given.
inline EffectCard::Spec pedalChainCardSpec() {
    EffectCard::Spec spec{"card.pedalChain", "PEDAL CHAIN", "NAM", {}};
    for (int i = 0; i < 3; ++i) {
        const auto n = juce::String(i + 2);
        const auto id = "slot" + n;
        const int x = 10 + 124 * i;
        spec.controls.push_back(tract::caption(id + "Name", "SLOT " + n, {x, 98, 124, 14}));
        spec.controls.push_back(tract::button(id + "On", "ON", {x + 12, 122, 100, 24}));
        spec.controls.push_back(tract::text(id + "Model", {x + 6, 156, 112, 54}, {"NO MODEL"}));
        spec.controls.push_back(tract::button(id + "Select", "SELECT", {x + 12, 220, 100, 24}));
        spec.controls.push_back(tract::button(id + "Clear", "CLEAR", {x + 12, 250, 100, 24}));
        spec.controls.push_back(tract::knob(id + "In", "IN", {x + 6, 306, 52, 52}));
        spec.controls.push_back(tract::knob(id + "Out", "OUT", {x + 66, 306, 52, 52}));
        spec.controls.push_back(tract::button(id + "Left", "<", {x + 26, 374, 32, 24}));
        spec.controls.push_back(tract::button(id + "Right", ">", {x + 66, 374, 32, 24}));
    }
    spec.controls.push_back(tract::caption("slotOne", "SLOT 1: PEDAL NAM ON PAGE 1", {16, 414, 360, 14}));
    return spec;
}

} // namespace buzzrig
