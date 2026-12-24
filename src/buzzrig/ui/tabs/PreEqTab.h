// PreEqTab — the Pre-EQ on the EQ tab (16-ui-mod-eq, R48, R55, R61): three bands in the style of the Classic EQ, shown by the
// PRE-EQ button beside the console models, and the strip of the planned Palm EQ. Views: they hold no parameter. The editor makes
// the faders, knobs and the footswitch with the pane as their parent, attaches them and says what the lines under the rack read.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

#include "buzzrig/ui/BuzzRigLookAndFeel.h"

namespace buzzrig {

class PreEqPane : public juce::Component {
public:
    static constexpr int kBands = 3;

    struct Knob { juce::Slider* slider = nullptr; juce::Label* title = nullptr; juce::Label* value = nullptr; };
    struct Band { Knob gain, freq, q; };
    std::array<Band, kBands> bands{};
    juce::Button* foot = nullptr;

    PreEqPane() {
        setTitle("Pre-EQ");
        setInterceptsMouseClicks(false, true); // FLAT and the model buttons lie beneath
    }

    // state: ON, OFF or BYPASSED. together: what plays along with it, the line under the rack.
    void show(const juce::String& state, const juce::String& together) {
        if (state == state_ && together == together_) return;
        state_ = state;
        together_ = together;
        setDescription("PRE-EQ " + state);
        repaint();
    }
    const juce::String& stateShown() const noexcept { return state_; }
    const juce::String& togetherShown() const noexcept { return together_; }

    void resized() override {
        for (int i = 0; i < kBands; ++i) {
            auto& b = bands[static_cast<size_t>(i)];
            if (b.gain.slider == nullptr) continue;
            const int x = 282 + i * 261; // the fader of the band
            b.gain.value->setBounds(x - 16, 178, 68, 16);
            b.gain.slider->setBounds(x, 198, 36, 218);
            b.gain.title->setBounds(x - 16, 420, 68, 16);
            int kx = x + 58;
            for (const Knob* k : {&b.freq, &b.q}) {
                k->title->setBounds(kx - 4, 250, 80, 16);
                k->slider->setBounds(kx, 271, 72, 72);
                k->value->setBounds(kx - 12, 352, 96, 16);
                kx += 82;
            }
        }
        if (foot != nullptr) foot->setBounds(132, 362, 72, 60);
    }

    void paint(juce::Graphics& g) override {
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(12.5f, true, tokens::typography::labelTracking));
        g.drawText("3-BAND PRE-EQ", 120, 131, 150, 20, juce::Justification::centredLeft);
        g.setColour(tokens::accent::neonCyan);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::status, true));
        g.drawText("BEFORE AMP", 272, 131, 100, 20, juce::Justification::centredLeft);
        const juce::Rectangle<float> bay{254.0f, 166.0f, 782.0f, 286.0f};
        drawInsetPanel(g, bay, 5.0f, juce::Colour{0xff101216}, tokens::border::strong.withAlpha(0.75f), false);
        g.setColour(tokens::border::subtle);
        for (int i = 1; i < kBands; ++i)
            g.fillRect(bay.getX() + bay.getWidth() / kBands * static_cast<float>(i), bay.getY() + 12.0f, 1.0f, bay.getHeight() - 24.0f);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::displayFont(tokens::typography::size::caption, true, 0.08f));
        for (int i = 0; i < kBands; ++i)
            g.drawText("BAND " + juce::String(i + 1), 370 + i * 261, 178, 90, 16, juce::Justification::centred);
        const bool on = state_ == "ON";
        g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
        g.setColour(on ? tokens::accent::neonCyan : tokens::text::secondary);
        g.drawText(state_, 110, 335, 116, 16, juce::Justification::centred);
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
        g.drawText(together_, 92, 500, 956, 18, juce::Justification::centred);
    }

private:
    juce::String state_, together_;
};

// A planned module that is named and takes no input (R15).
class PlannedStrip : public juce::Component {
public:
    explicit PlannedStrip(const juce::String& name) : name_(name) {
        setTitle(name + ", planned");
        setInterceptsMouseClicks(false, false);
    }
    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat().reduced(1.0f);
        juce::Path edge, dashed;
        edge.addRoundedRectangle(r, tokens::radii::md);
        const float line[] = {5.0f, 4.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, edge, line, 2);
        g.setColour(tokens::border::control);
        g.fillPath(dashed);
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(16.0f, true, 0.05f));
        g.drawText(name_, r.reduced(14.0f, 0.0f), juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::status, true));
        g.drawText("PLANNED", r.reduced(14.0f, 0.0f), juce::Justification::centredRight);
    }

private:
    const juce::String name_;
};

} // namespace buzzrig
