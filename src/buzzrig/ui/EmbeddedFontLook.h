// EmbeddedFontLook — LookAndFeel_V4 whose own texts (buttons, lists, menus, dialogs, value boxes) use the embedded fonts instead of the
// font of the system, at the sizes of JUCE (16-amp-glass). Base of the looks of BuzzRig, PolyShift and the satellites.
// Barlow Condensed has no Cyrillic: such letters (a file or preset name) come from a font of the system.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "DesignTokens.h"

namespace buzzrig {

class EmbeddedFontLook : public juce::LookAndFeel_V4 {
public:
    juce::Font getTextButtonFont(juce::TextButton&, int height) override {
        return tokens::typography::displayFont(juce::jmin(16.0f, static_cast<float>(height) * 0.6f), false);
    }
    juce::Font getComboBoxFont(juce::ComboBox& box) override {
        return tokens::typography::displayFont(juce::jmin(16.0f, static_cast<float>(box.getHeight()) * 0.85f), false);
    }
    juce::Font getPopupMenuFont() override { return tokens::typography::displayFont(17.0f, false); }
    juce::Font getAlertWindowTitleFont() override { return tokens::typography::displayFont(18.0f); }
    juce::Font getAlertWindowMessageFont() override { return tokens::typography::displayFont(16.0f, false); }
    juce::Font getAlertWindowFont() override { return tokens::typography::displayFont(14.0f, false); }
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        auto* box = juce::LookAndFeel_V4::createSliderTextBox(slider);
        box->setFont(tokens::typography::monoFont(15.0f));
        return box;
    }
    juce::Font getSliderPopupFont(juce::Slider&) override { return tokens::typography::monoFont(15.0f, true); }
};

// JUCE creates the value box of a slider before the slider joins the window, so it takes the look and the font of the default
// LookAndFeel. An editor calls this at the end of its constructor.
inline void embedSliderBoxFonts(juce::Component& parent, const juce::Font& font = tokens::typography::monoFont(15.0f)) {
    for (auto* child : parent.getChildren()) {
        if (dynamic_cast<juce::Slider*>(child) != nullptr) {
            for (auto* part : child->getChildren())
                if (auto* box = dynamic_cast<juce::Label*>(part)) box->setFont(font);
        } else {
            embedSliderBoxFonts(*child, font);
        }
    }
}

} // namespace buzzrig
