// Pedal — the common body of a compact pedal (16-ui-pedal): the finish the pedals of the plug-in already have (R73), a name
// window with the state in words, a window of eight steps that shows a setting, one lower line for the footswitch and the name
// plate. Sizes are those of the accepted mock-up (16-ui-card-look): 440 high, any width. Painting and placement only.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <vector>

#include "buzzrig/ui/BuzzRigLookAndFeel.h"

namespace buzzrig::pedal {

inline constexpr int kHeight = 440;
inline constexpr int kFootY = 345;  // top of the footswitch button: every pedal has it on this line
inline constexpr int kFootW = 74, kFootH = 62;
inline constexpr int kSteps = 8;

// What a module says about itself: a section that holds it comes before its own switch.
inline const char* stateText(bool sectionRuns, bool on) { return !sectionRuns ? "SECTION OFF" : on ? "ON" : "OFF"; }

// Where the footswitch button of a pedal in `box` goes (its lamp stands to the right of the switch).
inline juce::Rectangle<int> footswitch(juce::Rectangle<int> box) {
    return {box.getCentreX() - kFootW / 2, box.getY() + kFootY, kFootW, kFootH};
}

inline void body(juce::Graphics& g, juce::Rectangle<float> box, const tokens::chassis::Paint& paint) {
    drawStompboxChassis(g, box, paint.top, paint.bottom, tokens::radii::chassis, false, true);
}

// Name and state of the module. `lit`: it processes now; the ink and the edge are then those of the pedal.
inline void nameWindow(juce::Graphics& g, juce::Rectangle<float> window, const juce::String& name, const juce::String& state,
                       juce::Colour ink, bool lit) {
    drawInsetPanel(g, window, tokens::radii::md, tokens::surface::bgBase, lit ? ink : tokens::border::strong, false);
    const auto text = window.reduced(10.0f, 4.0f);
    g.setColour(lit ? ink : tokens::text::secondary);
    g.setFont(tokens::typography::displayFont(29.0f, true, 0.03f));
    g.drawText(name, text.withTrimmedBottom(16.0f), juce::Justification::centredLeft);
    g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
    g.drawText(state, text.withTrimmedTop(text.getHeight() - 16.0f), juce::Justification::centredLeft);
}

// Eight steps per setting, in the order of the knobs: they follow the parameter, they measure nothing. A step stays dark below
// half of one eighth, the number at the knob stays. Bypassed: the same steps in grey, a preview of the saved values.
inline int stepsFor(float value01) { return juce::jlimit(0, kSteps, juce::roundToInt(value01 * static_cast<float>(kSteps))); }

inline void settingSteps(juce::Graphics& g, juce::Rectangle<float> bar, float value01, juce::Colour ink, bool lit) {
    drawInsetPanel(g, bar, 2.5f, juce::Colour{0xff08090c}, tokens::border::subtle, false);
    const int on = stepsFor(value01);
    const float step = (bar.getHeight() - 4.0f) / static_cast<float>(kSteps);
    for (int i = 0; i < kSteps; ++i) {
        g.setColour(i >= on ? tokens::status::ledOff : lit ? ink : tokens::border::control);
        g.fillRoundedRectangle(bar.getX() + 2.0f, bar.getBottom() - 2.0f - static_cast<float>(i + 1) * step + 0.65f,
                               bar.getWidth() - 4.0f, step - 1.3f, 1.0f);
    }
}

// The window with one bar per value between two honeycomb grilles.
inline void settingWindow(juce::Graphics& g, juce::Rectangle<float> window, const std::vector<float>& values01, juce::Colour ink,
                          bool lit) {
    drawInsetPanel(g, window, 5.0f, tokens::surface::bgBase, tokens::border::strong, false);
    for (const float x : {window.getX() + 6.0f, window.getRight() - 40.0f})
        drawHexMeshFill(g, {x, window.getY() + 6.0f, 34.0f, window.getHeight() - 12.0f}, 3.0f, 40.0f, 0.85f, lit ? 0.22f : 0.02f, ink);
    constexpr float width = 18.0f, pitch = 32.0f;
    float x = window.getCentreX() - (static_cast<float>(values01.size() - 1) * pitch + width) * 0.5f;
    for (const float v : values01) {
        settingSteps(g, {x, window.getY() + 8.0f, width, window.getHeight() - 16.0f}, v, ink, lit);
        x += pitch;
    }
}

// What a pedal that a section switch holds remembers, beside its footswitch.
inline void savedState(juce::Graphics& g, juce::Rectangle<int> box, bool on) {
    g.setColour(tokens::text::secondary);
    g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
    g.drawText("SAVED", box.getX() + 14, box.getY() + 360, 48, 16, juce::Justification::centredLeft);
    g.drawText(on ? "ON" : "OFF", box.getX() + 14, box.getY() + 378, 48, 16, juce::Justification::centredLeft);
}

inline void plate(juce::Graphics& g, juce::Rectangle<float> box, const juce::String& name, const juce::String& family, bool lit) {
    drawIndustrialNameplate(g, {box.getX() + 20.0f, box.getBottom() - 34.0f, box.getWidth() - 40.0f, 22.0f}, name, lit, family);
}

} // namespace buzzrig::pedal
