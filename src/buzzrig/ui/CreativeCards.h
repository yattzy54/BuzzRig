// CreativeCards — the Multivoicer card as data (16-ui-creative), shown on CREATIVE until it stands on PITCH (16-ui-pitch).
// Every parameter of its module description (src/card/) has exactly one control whose id is that parameter id; ranges,
// defaults, units and choices are read from the description. "lanes" is a read-out, not a parameter. The editor connects it.
// Glitch and Radio are screens: ui/tabs/CreativeTab.h (16-ui-post).
#pragma once

#include <array>
#include <cmath>

#include "buzzrig/ui/CardBuilder.h"
#include "card/MultivoicerCard.h"

namespace buzzrig {

// Multivoicer: one lane per voice with its interval and the note it sings now.
class VoiceLanes : public juce::Component {
public:
    static constexpr int kVoices = 4;
    struct Voice {
        juce::String interval, note {"--"};
        bool active = true;
    };

    VoiceLanes() { setInterceptsMouseClicks(false, false); }
    void setVoices(std::array<Voice, kVoices> voices) { voices_ = std::move(voices); repaint(); }
    const std::array<Voice, kVoices>& voices() const noexcept { return voices_; }

    void paint(juce::Graphics& g) override {
        drawInsetPanel(g, getLocalBounds().toFloat(), 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        const int w = getWidth() / kVoices;
        for (int k = 0; k < kVoices; ++k) {
            const auto& v = voices_[static_cast<size_t>(k)];
            auto lane = juce::Rectangle<int>(k * w, 0, w, getHeight()).reduced(4, 6);
            g.setColour(v.active ? tokens::accent::neonCyan : tokens::border::strong);
            g.fillRect(lane.removeFromTop(2));
            g.setColour(v.active ? tokens::text::primary : tokens::text::muted);
            g.setFont(tokens::typography::displayFont(12.0f, true, 0.04f));
            g.drawText(v.interval, lane.removeFromTop(20), juce::Justification::centred);
            g.setFont(tokens::typography::monoFont(14.0f, true));
            g.drawText(v.active ? v.note : juce::String("OFF"), lane, juce::Justification::centred);
        }
    }

private:
    std::array<Voice, kVoices> voices_;
};

namespace creative {

// The three cards share one grid: a switch row, a knob row, a second row of 66 px, a third of 26 px, BYPASS.
inline constexpr int kRow1 = 128, kRow2 = 184, kRow3 = 278, kRow4 = 372, kRow5 = 412;
inline constexpr int kLeft = 18, kWidth = 316, kKnobW = 64, kKnobH = 66;
inline constexpr int knobX(int column) { return 25 + 79 * column; } // four knobs across the card

struct Builder : ModuleBuilder {
    EffectCard::Control knob(const char* id, const char* label, int x, int y, int w = kKnobW) const {
        return make(id, EffectCard::Kind::Knob, label, {x, y, w, kKnobH});
    }
    EffectCard::Control bypass() const { return make("bypass", EffectCard::Kind::Button, "BYPASS", {116, kRow5, 120, 26}); }
};

} // namespace creative

inline EffectCard::Spec multivoicerCardSpec() {
    using namespace creative;
    using K = EffectCard::Kind;
    const Builder m{{card::multivoicerModuleDesc(), card::multivoicerRegisterOptions("", 1)}};
    const Builder v{{card::multivoicerVoicesDesc(), card::multivoicerVoicesOptions("", 1)}};
    const auto on = [&v](const char* id, const char* label, int column, int row) {
        return v.make(id, K::Button, label, {131 + 32 * column, kRow2 + 34 * row, 30, 30});
    };
    return {"card.multivoicer", "MULTIVOICER", "HARMONY",
            {m.make("mode", K::Switch, "MODE", {kLeft, kRow1, 228, 26}),
             m.make("position", K::Switch, "POSITION", {254, kRow1, 80, 26}),
             m.make("key", K::Choice, "KEY", {kLeft, kRow2, 104, 24}), m.make("scale", K::Choice, "SCALE", {kLeft, kRow2 + 44, 104, 24}),
             EffectCard::Control{"group.voices", K::Label, "VOICES", {131, kRow2 - 16, 62, 14}},
             on("v1_on", "1", 0, 0), on("v2_on", "2", 1, 0), on("v3_on", "3", 0, 1), on("v4_on", "4", 1, 1),
             m.knob("detune", "DETUNE", 200, kRow2, 62),
             m.knob("mix", "MIX", 269, kRow2, 62),
             readout<VoiceLanes>("lanes", "VOICES NOW", {kLeft, kRow3, kWidth, kKnobH},
                                 [](VoiceLanes& lanes) {
                                     lanes.setVoices({{{"+3RD", "--", true}, {"+5TH", "--", true}, {"+12 ST", "--", true}, {"-12 ST", "--", false}}});
                                 }),
             m.make("humanize", K::Switch, "HUMANIZE  0 / 5 / 15 ms", {kLeft, kRow4, kWidth, 26}),
             m.bypass()}};
}

} // namespace buzzrig
