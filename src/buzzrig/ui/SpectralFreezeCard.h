// SpectralFreezeCard — the CHORD HOLD card as data (25-freeze). Every parameter of card/modules/SpectralFreezeDesc.h has one
// control whose id is that parameter id. "status" is a read-out: it says whether a chord is held, which the switch alone cannot.
#pragma once

#include "buzzrig/ui/CardBuilder.h"
#include "card/modules/SpectralFreezeDesc.h"

namespace buzzrig {

class HoldStatus : public juce::Component {
public:
    enum class State { Off, Ready, Holding, Empty }; // Empty: HOLD is pressed, but nothing is held

    HoldStatus() { setInterceptsMouseClicks(false, false); }
    static State stateOf(bool on, bool hold, bool holding) noexcept {
        return !on ? State::Off : holding ? State::Holding : hold ? State::Empty : State::Ready;
    }
    State getState() const noexcept { return state_; }
    void setState(State s) {
        if (std::exchange(state_, s) != s) repaint();
    }
    juce::String text() const {
        switch (state_) {
            case State::Ready:   return "READY";
            case State::Holding: return "HOLDING";
            case State::Empty:   return "NOTHING HELD";
            case State::Off:     break;
        }
        return "OFF";
    }
    juce::String hint() const {
        switch (state_) {
            case State::Ready:   return "PLAY A CHORD, THEN PRESS HOLD";
            case State::Holding: return "PRESS HOLD AGAIN TO LET GO";
            case State::Empty:   return "RELEASE HOLD, PLAY, PRESS AGAIN";
            case State::Off:     break;
        }
        return "SWITCH THE EFFECT ON FIRST";
    }

    void paint(juce::Graphics& g) override {
        const bool lit = state_ == State::Holding;
        drawInsetPanel(g, getLocalBounds().toFloat(), 4.0f, tokens::surface::bgBase, lit ? tokens::accent::neonCyan : tokens::border::strong, lit);
        auto area = getLocalBounds().reduced(8, 7);
        g.setColour(lit ? tokens::accent::neonCyanBright : state_ == State::Off ? tokens::text::muted : tokens::text::primary);
        g.setFont(tokens::typography::displayFont(20.0f, true, 0.05f));
        g.drawText(text(), area.removeFromTop(26), juce::Justification::centred);
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.drawText(hint(), area, juce::Justification::centred);
    }

private:
    State state_ = State::Off;
};

inline EffectCard::Spec spectralFreezeCardSpec() {
    using K = EffectCard::Kind;
    const ModuleBuilder m{card::spectralFreezeModuleDesc(), card::spectralFreezeRegisterOptions("", 1)};
    return {"card.spectral_freeze", "CHORD HOLD", "SUSTAIN",
            {readout<HoldStatus>("status", "", {18, 112, 316, 56}, [](HoldStatus&) {}),
             m.make("level", K::Knob, "LEVEL", {24, 188, 84, 82}), m.make("attack", K::Knob, "ATTACK", {134, 188, 84, 82}),
             m.make("release", K::Knob, "RELEASE", {244, 188, 84, 82}),
             {"hold_title", K::Label, "HOLD", {60, 296, 232, 14}},
             m.make("hold", K::Footswitch, "HOLD", {131, 314, 90, 84}),
             m.make("on", K::Button, "ON", {116, 412, 120, 26})}};
}

} // namespace buzzrig
