// BitcrusherCard — the Bitcrusher card of the CREATIVE tab as data (26-crush). Every parameter of
// card/modules/BitcrusherDesc.h has one control whose id is that parameter id. "steps" is a read-out, not a parameter.
#pragma once

#include "buzzrig/ui/CardBuilder.h"
#include "card/modules/BitcrusherDesc.h"

namespace buzzrig {

// One period of a sine as the two knobs leave it: rounded to Bits, held for one sample of Rate. A picture of the settings,
// not of the signal: Rate is drawn against a sine of 250 Hz.
class CrushCurve : public juce::Component {
public:
    CrushCurve() { setInterceptsMouseClicks(false, false); }

    void set(float bits, float rateHz) {
        bits_ = bits; rate_ = rateHz;
        repaint();
    }
    bool shows(float bits, float rateHz) const noexcept { return bits_ == bits && rate_ == rateHz; }
    // The level below which the effect is silent: half a step.
    juce::String text() const {
        const double floorDb = -20.0 * std::log10(2.0 * Bitcrusher::stepsPerSide(static_cast<double>(bits_)));
        return "SILENT BELOW " + juce::String(juce::roundToInt(floorDb)) + " dB";
    }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat();
        drawInsetPanel(g, box, 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        auto plot = box.reduced(10.0f, 6.0f);
        const auto line = plot.removeFromBottom(16.0f);
        const float mid = plot.getCentreY(), half = plot.getHeight() * 0.5f - 1.0f;
        const double steps = Bitcrusher::stepsPerSide(static_cast<double>(bits_));
        const double holds = juce::jmax(2.0, static_cast<double>(rate_) / 250.0);
        juce::Path sine, crushed;
        for (int i = 0; i <= juce::roundToInt(plot.getWidth()); ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(plot.getWidth());
            const auto at = [](double u) { return std::sin(juce::MathConstants<double>::twoPi * u); };
            const float x = plot.getX() + static_cast<float>(i);
            const auto y = [&](double v) { return mid - half * static_cast<float>(v); };
            const float raw = y(at(t)), held = y(std::round(at((std::floor(t * holds) + 0.5) / holds) * steps) / steps);
            if (i == 0) { sine.startNewSubPath(x, raw); crushed.startNewSubPath(x, held); }
            else { sine.lineTo(x, raw); crushed.lineTo(x, held); }
        }
        g.setColour(tokens::text::muted);
        g.strokePath(sine, juce::PathStrokeType(1.0f));
        g.setColour(tokens::accent::neonCyan);
        g.strokePath(crushed, juce::PathStrokeType(1.5f));
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.drawText(text(), line, juce::Justification::centred);
    }

private:
    float bits_ = 8.0f, rate_ = 12000.0f;
};

inline EffectCard::Spec bitcrusherCardSpec() {
    using K = EffectCard::Kind;
    const ModuleBuilder m{card::bitcrusherModuleDesc(), card::bitcrusherRegisterOptions("", 1)};
    const float bits = static_cast<float>(m.desc.params[m.index("bits")].def);
    const float rate = static_cast<float>(m.desc.params[m.index("rate")].def);
    // The box of the three CREATIVE cards, 352 x 480, with larger knobs.
    return {"card.bitcrusher", "BITCRUSHER", "DIGITAL DIRT",
            {readout<CrushCurve>("steps", "STEPS", {18, 134, 316, 108}, [bits, rate](CrushCurve& c) { c.set(bits, rate); }),
             m.make("bits", K::Knob, "BITS", {30, 280, 76, 88}), m.make("rate", K::Knob, "RATE", {138, 280, 76, 88}),
             m.make("mix", K::Knob, "MIX", {246, 280, 76, 88}),
             m.make("on", K::Button, "ON", {116, 412, 120, 26})}};
}

} // namespace buzzrig
