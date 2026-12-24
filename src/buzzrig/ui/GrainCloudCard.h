// GrainCloudCard — the card of the Grain Cloud (25-cloud) as data, on the grid of the other CREATIVE cards. Every parameter
// of src/card/modules/GrainCloudDesc.h has one control with that id; "view" is a read-out, not a parameter.
#pragma once

#include "buzzrig/ui/CreativeCards.h"
#include "card/modules/GrainCloudDesc.h"

namespace buzzrig {

// One second of the cloud as the knobs set it: every bar is a grain, its place from the left is how long ago the sound it
// repeats was played, its height is its place between L and R, its length is SIZE. The picture is fixed for a setting; it
// does not follow the grains that sound now.
class GrainCloudView : public juce::Component {
public:
    GrainCloudView() { setInterceptsMouseClicks(false, false); }

    void setCloud(float density, float sizeMs, float spread, bool on) {
        density_ = density; sizeMs_ = sizeMs; spread_ = spread; on_ = on;
        repaint();
    }
    bool shows(float density, float sizeMs, float spread, bool on) const noexcept {
        return density_ == density && sizeMs_ == sizeMs && spread_ == spread && on_ == on;
    }
    juce::String overlapText() const { return juce::String(density_ * sizeMs_ * 0.001f, 1) + " GRAINS AT ONCE"; }
    juce::String reachText() const { return "UP TO " + juce::String(juce::roundToInt(20.0f + 9.8f * spread_)) + " ms BACK"; }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat();
        drawInsetPanel(g, box, 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        auto inner = box.reduced(8.0f, 6.0f);
        const auto text = inner.removeFromBottom(16.0f);
        const auto axis = inner.removeFromBottom(14.0f);
        inner.removeFromLeft(14.0f);

        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.setColour(tokens::text::muted);
        g.drawText("L", box.withTrimmedLeft(8.0f).withWidth(12.0f).withY(inner.getY()).withHeight(12.0f), juce::Justification::centredLeft);
        g.drawText("R", box.withTrimmedLeft(8.0f).withWidth(12.0f).withY(inner.getBottom() - 12.0f).withHeight(12.0f), juce::Justification::centredLeft);
        g.drawText("NOW", axis.withTrimmedLeft(14.0f), juce::Justification::centredLeft);
        g.drawText("1 s AGO", axis, juce::Justification::centredRight);
        g.fillRect(inner.getX(), inner.getCentreY(), inner.getWidth(), 1.0f);

        juce::Random random(25);
        const float spread = spread_ * 0.01f, width = juce::jmax(3.0f, sizeMs_ * 0.001f * inner.getWidth());
        g.setColour((on_ ? tokens::accent::neonCyan : tokens::text::muted).withAlpha(0.35f));
        for (int i = 0; i < juce::roundToInt(density_); ++i) {
            const float back = 0.02f + random.nextFloat() * spread * 0.98f;
            const float side = 2.0f * random.nextFloat() - 1.0f;
            const float pan = spread * std::copysign(std::sqrt(std::abs(side)), side);
            const juce::Rectangle<float> bar(inner.getX() + back * inner.getWidth(), inner.getCentreY() + pan * (inner.getHeight() * 0.5f - 3.0f) - 2.0f, width, 4.0f);
            g.fillRoundedRectangle(bar.getIntersection(inner), 2.0f);
        }

        g.setColour(on_ ? tokens::text::primary : tokens::text::secondary);
        g.drawText(overlapText(), text, juce::Justification::centredLeft);
        g.drawText(reachText(), text, juce::Justification::centredRight);
    }

private:
    float density_ = 0.0f, sizeMs_ = 0.0f, spread_ = 0.0f;
    bool on_ = false;
};

inline EffectCard::Spec grainCloudCardSpec() {
    using namespace creative;
    using K = EffectCard::Kind;
    const Builder m{{card::grainCloudModuleDesc(), card::grainCloudRegisterOptions("", 1)}};
    const auto def = [&m](const char* id) { return static_cast<float>(m.desc.params[m.index(id)].def); };
    const float density = def("density"), size = def("size"), spread = def("spread");
    return {"card.cloud", "GRAIN CLOUD", "GRANULAR",
            {m.knob("density", "DENSITY", knobX(0), kRow1), m.knob("size", "SIZE", knobX(1), kRow1),
             m.knob("spread", "SPREAD", knobX(2), kRow1), m.knob("mix", "MIX", knobX(3), kRow1),
             readout<GrainCloudView>("view", "ONE SECOND OF THE CLOUD", {kLeft, 226, kWidth, 166},
                                     [=](GrainCloudView& v) { v.setCloud(density, size, spread, false); }),
             m.make("on", K::Button, "CLOUD ON", {116, kRow5, 120, 26})}};
}

} // namespace buzzrig
