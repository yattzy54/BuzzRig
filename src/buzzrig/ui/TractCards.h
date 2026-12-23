// TractCards — the planned modules of the PITCH, DRIVE, MOD, AMP, EQ and CAB tabs as data (16-ui-tract). Only
// SUB (21-sub-block), PRE-EQ (10-eq-connect), HM-2 (21-hm2), ALIGN (11-cab-align) and the EQ position (12-eq-position) are connected, by the editor; nothing here processes audio. The connecting tasks attach to control(id);
// card ids and control ids are stable. A control set holds only what the task card or the DSP header names; ranges and
// defaults are shown only where one of them defines them.
#pragma once

#include <cmath>

#include "buzzrig/dsp/DualCabIR.h"
#include "buzzrig/dsp/PalmEq.h"
#include "buzzrig/dsp/PreEq.h"
#include "buzzrig/ui/CardBuilder.h"

namespace buzzrig {

// The place a connected module fills with a model, an IR or a result: fixed lines of text for now.
class TextReadout : public juce::Component {
public:
    TextReadout() { setInterceptsMouseClicks(false, false); }
    void setLines(juce::StringArray lines) { lines_ = std::move(lines); repaint(); }
    const juce::StringArray& lines() const noexcept { return lines_; }

    void paint(juce::Graphics& g) override {
        drawInsetPanel(g, getLocalBounds().toFloat(), 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        if (lines_.isEmpty()) return;
        auto area = getLocalBounds().reduced(6, 4);
        const int h = juce::jmin(20, area.getHeight() / lines_.size());
        area = area.withSizeKeepingCentre(area.getWidth(), h * lines_.size());
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(11.0f, true));
        for (const auto& line : lines_) g.drawText(line, area.removeFromTop(h), juce::Justification::centred);
    }

private:
    juce::StringArray lines_;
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

// ---- MOD: 10-eq-connect. preEqOn (off) and three bell bands; ranges and defaults of dsp/PreEq.h. ----
inline EffectCard::Spec preEqCardSpec() {
    EffectCard::Spec spec{"card.preEq", "PRE-EQ", {}, {}};
    const PreEq::Parameters defaults;
    for (int i = 0; i < PreEq::kBands; ++i) {
        const auto n = juce::String(i + 1);
        const auto& band = defaults.band[i];
        const int x = 14 + 100 * i;
        spec.controls.push_back(tract::caption("band" + n, "BAND " + n, {x, 98, 92, 14}));
        spec.controls.push_back(tract::knob("preEq" + n + "Freq", "FREQ", {x + 10, 130, 72, 52},
            {PreEq::kMinFreq, PreEq::kMaxFreq, band.freqHz, 1.0, tract::logSkew(PreEq::kMinFreq, PreEq::kMaxFreq), "Hz"}));
        spec.controls.push_back(tract::knob("preEq" + n + "Q", "Q", {x + 10, 200, 72, 52},
            {PreEq::kMinQ, PreEq::kMaxQ, band.q, 0.1, tract::logSkew(PreEq::kMinQ, PreEq::kMaxQ), {}}));
        spec.controls.push_back(tract::knob("preEq" + n + "Gain", "GAIN", {x + 10, 270, 72, 52},
            {-PreEq::kMaxGainDb, PreEq::kMaxGainDb, band.gainDb, 0.1, 1.0, "dB"}));
    }
    spec.controls.push_back(tract::button("preEqOn", "PRE-EQ ON", {100, 332, 119, 26}));
    return spec;
}

// ---- DRIVE page 2 ----
// 21-hm2: the four knobs of the reference in percent, its own switch, and what it replaces or why it is silent (filled by the editor).
inline EffectCard::Spec hm2CardSpec() {
    const EffectCard::Range percent{0.0, 100.0, 50.0, 0.1, 1.0, "%"};
    return {"card.hm2", "HM-2", "DRIVE",
            {tract::text("status", {20, 98, 260, 40}, {"STUDIO LAYOUT ONLY"}),
             tract::knob("drive", "DRIVE", {48, 158, 84, 84}, percent), tract::knob("level", "LEVEL", {168, 158, 84, 84}, percent),
             tract::knob("bass", "BASS", {48, 270, 84, 84}, percent), tract::knob("treble", "TREBLE", {168, 270, 84, 84}, percent),
             tract::footswitch("hm2On", {113, 374, 74, 60})}};
}

// 07-nam-capture: per pedal DSP / NAM capture (default DSP), load, clear, name and status, input and output trim in dB
// (no range given).
inline EffectCard::Spec namCaptureCardSpec() {
    EffectCard::Spec spec{"card.namCapture", "NAM CAPTURE", "DRIVE", {}};
    const char* ids[] = {"od", "drt", "grind", "fuzz"};
    const char* names[] = {"OD", "DRT", "GRIND", "FUZZ"};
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

// ---- AMP page 2 ----
// 11-nam-amp: namAmpOn (off), slots A / B and the main model selector (name, author, AMP / AMP+CAB, source, Cab state).
// Gain, tone, Master, Output and NORM are the existing Amp controls, not new ones.
inline EffectCard::Spec namAmpCardSpec() {
    return {"card.namAmp", "NAM AMP", "AMP",
            {tract::text("model", {20, 118, 380, 130}, {"NO MODEL", "AUTHOR: --", "TYPE (AMP / AMP+CAB): --", "SOURCE: --",
                                                         "CAB: --"}),
             tract::button("select", "SELECT MODEL", {110, 260, 200, 28}),
             {"slot", tract::Kind::Switch, "SLOT", {150, 314, 120, 24}, {"A", "B"}},
             tract::caption("shared", "GAIN, TONE, OUTPUT, NORM: AMP CONTROLS", {20, 352, 380, 14}),
             tract::footswitch("namAmpOn", {173, 374, 74, 60})}};
}

// 11-piezo: a path of its own with its own parameter. Its tone controls come from the measurement iteration.
inline EffectCard::Spec piezoCardSpec() {
    return {"card.piezo", "PIEZO", "INPUT",
            {tract::caption("path", "A PATH OF ITS OWN", {20, 214, 260, 14}),
             tract::caption("open", "TONE CONTROLS: NOT DECIDED", {20, 246, 260, 14}),
             tract::footswitch("on", {113, 374, 74, 60})}};
}

// 21-dual-chain, amp side: Pan, Level, Mute, Solo of the second branch. Where its channel comes from is not decided.
inline EffectCard::Spec secondAmpCardSpec() {
    return {"card.secondAmp", "SECOND AMP", "BRANCH",
            {tract::caption("open", "CHANNEL SOURCE: NOT DECIDED", {20, 118, 300, 14}),
             tract::knob("level", "LEVEL", {56, 176, 80, 80}), tract::knob("pan", "PAN", {204, 176, 80, 80}),
             tract::button("mute", "MUTE", {46, 300, 100, 28}), tract::button("solo", "SOLO", {194, 300, 100, 28})}};
}

// ---- EQ page 2: 12-palm-eq. Enable belongs to the wrapper; ranges are the limits of PalmEq::setParameters(), defaults
// PalmEq::Parameters. Threshold, Width and Floor are internal values of the core. ----
inline EffectCard::Spec palmEqCardSpec() {
    const PalmEq::Parameters d;
    return {"card.palmEq", "PALM EQ", "EQ",
            {tract::knob("freq", "FREQ", {70, 140, 90, 84}, {80.0, 250.0, d.freqHz, 1.0, 1.0, "Hz"}),
             tract::knob("q", "Q", {215, 140, 90, 84}, {0.5, 4.0, d.q, 0.1, 1.0, {}}),
             tract::knob("maxGr", "MAX CUT", {360, 140, 90, 84}, {0.0, 12.0, d.maxGrDb, 0.1, 1.0, "dB"}),
             tract::knob("attack", "ATTACK", {142, 264, 90, 84}, {1.0, 50.0, d.attackMs, 1.0, 1.0, "ms"}),
             tract::knob("release", "RELEASE", {288, 264, 90, 84}, {20.0, 1000.0, d.releaseMs, 1.0, 1.0, "ms"}),
             tract::footswitch("on", {223, 374, 74, 60})}};
}

// ---- CAB page 2 ----
// 11-mir-dsp / 11-mir-ui: slots C-F: name, load, On (off), Mute, Solo, Level, Pan, Delay 0..10 ms, Phase, HPF, LPF.
// Level, Pan, HPF and LPF take the ranges and defaults of a cab channel (dsp/DualCabIR.h: CabChannelParams).
inline EffectCard::Spec irSlotsCardSpec() {
    EffectCard::Spec spec{"card.irSlots", "IR SLOTS C - F", "CAB", {}};
    const CabChannelParams d;
    const char* slots[] = {"c", "d", "e", "f"};
    for (int i = 0; i < 4; ++i) {
        const juce::String id = slots[i];
        const int x = 185 * i;
        spec.controls.push_back(tract::caption(id + "Name", "SLOT " + id.toUpperCase(), {x + 12, 98, 161, 14}));
        spec.controls.push_back(tract::text(id + "File", {x + 12, 118, 161, 32}, {"NO IR"}));
        spec.controls.push_back(tract::button(id + "Load", "LOAD IR", {x + 42, 156, 101, 24}));
        spec.controls.push_back(tract::button(id + "On", "ON", {x + 12, 186, 78, 22}));
        spec.controls.push_back(tract::button(id + "Phase", "PHASE", {x + 95, 186, 78, 22}));
        spec.controls.push_back(tract::button(id + "Mute", "MUTE", {x + 12, 212, 78, 22}));
        spec.controls.push_back(tract::button(id + "Solo", "SOLO", {x + 95, 212, 78, 22}));
        spec.controls.push_back(tract::knob(id + "Level", "LEVEL", {x + 18, 254, 70, 50},
                                            {-24.0, 6.0, d.levelDb, 0.1, 1.0, "dB"}));
        spec.controls.push_back(tract::knob(id + "Pan", "PAN", {x + 97, 254, 70, 50}, {-1.0, 1.0, d.pan, 0.1, 1.0, {}}));
        spec.controls.push_back(tract::knob(id + "Delay", "DELAY", {x + 18, 322, 70, 50}, {0.0, 10.0, 0.0, 0.1, 1.0, "ms"}));
        spec.controls.push_back(tract::knob(id + "Hpf", "HPF", {x + 97, 322, 70, 50},
                                            {20.0, 500.0, d.hpfHz, 1.0, tract::logSkew(20.0, 500.0), "Hz"}));
        spec.controls.push_back(tract::knob(id + "Lpf", "LPF", {x + 58, 390, 70, 50},
                                            {2000.0, 20000.0, d.lpfHz, 1.0, tract::logSkew(2000.0, 20000.0), "Hz"}));
    }
    return spec;
}

// 11-cab-align: suggest Delay and Phase for Cab A and B, apply by a button, undo. Connected by the editor.
inline EffectCard::Spec alignCardSpec() {
    return {"card.align", "ALIGN", {},
            {tract::button("align", "ALIGN", {24, 98, 90, 28}), tract::button("apply", "APPLY", {123, 98, 90, 28}),
             tract::button("undo", "UNDO", {222, 98, 90, 28}),
             tract::text("result", {24, 136, 288, 62}, {"DELAY: --   PHASE: --"})}};
}

// 21-dual-chain, cab side: where the IR of the second branch comes from is not decided, so there is no control.
inline EffectCard::Spec secondCabCardSpec() {
    return {"card.secondCab", "SECOND CAB", {}, {tract::caption("open", "IR SOURCE: NOT DECIDED", {20, 140, 296, 14})}};
}

} // namespace buzzrig
