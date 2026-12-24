// SimpleView - what the simple view of the window is made of (24-simple). The same controls as in the full view, fewer of them and
// in other places: nothing is made twice and nothing here writes a parameter. The view belongs to the window: no host parameter, not
// in the project; the choice is kept in the settings of the user. The editor lays the controls out (BuzzRigEditor::layoutSimple).
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>
#include <vector>

#include "buzzrig/ui/EffectCard.h"

namespace buzzrig {

namespace simple {

// The cards of a tab stand in one row, all alike: title window, one large knob, Mix beside it, the switch below.
inline constexpr int kCardW = 252, kCardH = 350, kGap = 16, kTop = 70;
// Card `index` of a row; `widths` of all cards of it. On the stage, 1140 wide.
inline juce::Rectangle<int> cardOf(const std::vector<int>& widths, int index) {
    int all = -kGap, x = 0;
    for (int i = 0; i < static_cast<int>(widths.size()); ++i) {
        if (i < index) x += widths[static_cast<size_t>(i)] + kGap;
        all += widths[static_cast<size_t>(i)] + kGap;
    }
    return {(1140 - all) / 2 + x, kTop, widths[static_cast<size_t>(index)], kCardH};
}
inline juce::Rectangle<int> card(int count, int index) { return cardOf(std::vector<int>(static_cast<size_t>(count), kCardW), index); }

// Inside a card.
inline const juce::Rectangle<int> kMain{26, 122, 108, 108}, kAlone{72, 122, 108, 108}, kMix{160, 142, 68, 68}, kFoot{89, 252, 74, 60};
inline constexpr int kCardValue = 16; // the value box of a knob of an EffectCard is part of its bounds
inline juce::Rectangle<int> withValue(juce::Rectangle<int> knob) { return knob.withHeight(knob.getHeight() + kCardValue); }
inline const juce::Rectangle<int> kButton{66, 272, 120, 28};
inline juce::Rectangle<int> hint(juce::Rectangle<int> box) { return {box.getX() + 20, box.getY() + 75, box.getWidth() - 40, 18}; }

} // namespace simple

// "2 CHANGED IN ADVANCED" on a card: controls that the simple view hides are not at their defaults while the effect runs. A click
// opens the full view.
class ChangedHint : public juce::TextButton {
public:
    juce::String prefix; // what it is about, for one that is not on a card

    ChangedHint() {
        setTooltip("Controls that SIMPLE hides on this card and that are not at their defaults. Click for ADVANCED");
        setWantsKeyboardFocus(true);
        setHasFocusOutline(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void show(const juce::StringArray& names) {
        const int n = names.size();
        setVisible(n > 0);
        if (n == 0) return;
        setButtonText(prefix + juce::String(n) + " CHANGED IN ADVANCED");
        auto list = names;
        if (n > 4) { list.removeRange(3, n); list.add("and " + juce::String(n - 3) + " more"); }
        setTooltip("Hidden here and not at its default: " + list.joinIntoString(", ") + ". Click for ADVANCED");
    }
    void paintButton(juce::Graphics& g, bool over, bool) override {
        const auto amber = juce::Colour{0xffffb84d};
        g.setColour(over ? amber.brighter(0.4f) : amber);
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred);
    }
};

// The controls of one card that the simple view hides.
struct SimpleGroup {
    ChangedHint hint;
    std::vector<juce::Component*> hidden;
    std::vector<juce::String> params;
    std::function<bool()> runs; // the effect is heard
};

} // namespace buzzrig
