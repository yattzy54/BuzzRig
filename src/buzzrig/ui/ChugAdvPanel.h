#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "DesignTokens.h"

#include <functional>

namespace buzzrig {

// Overlay panel for the Chug Advanced module (04-sub-c UI, layout from v3/chug.jpeg).
// Pure painting + state mirror: knobs and buttons are children created by BuzzRigEditor
// and bound to chugAdv_* through APVTS attachments. State fields are written by the
// editor on the message thread only.
class ChugAdvPanel : public juce::Component {
public:
    ChugAdvPanel() { setOpaque(false); }

    // Mirrors of parameters / processor state (message thread).
    bool advancedActive = false;
    bool wide = false;
    bool bypassed = false;
    int pdcSamples = 0;
    double sampleRate = 0.0;

    static constexpr int kHeaderH = 64;
    static constexpr int kFooterH = 44;

    juce::Rectangle<int> tightLabelArea() const { return { getWidth() - 372, 18, 52, 28 }; }
    juce::Rectangle<int> wideLabelArea()  const { return { getWidth() - 258, 18, 52, 28 }; }

    void paint(juce::Graphics& g) override {
        using namespace tokens;
        const auto r = getLocalBounds().toFloat().reduced(1.f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(r.translated(0.f, 4.f), radii::lg);
        g.setColour(surface::bgPanel);
        g.fillRoundedRectangle(r, radii::lg);
        g.setColour(border::strong);
        g.drawRoundedRectangle(r, radii::lg, 1.5f);

        // Header strip
        auto head = r.withHeight(static_cast<float>(kHeaderH)).reduced(6.f, 6.f);
        g.setColour(surface::bgPanelElevated);
        g.fillRoundedRectangle(head, radii::md);
        g.setColour(border::subtle);
        g.drawRoundedRectangle(head, radii::md, 1.f);

        // Title with glow
        const auto titleFont = typography::displayFont(30.f, true, 0.10f);
        g.setFont(titleFont);
        const auto titleArea = juce::Rectangle<int>(24, 12, 110, 40);
        g.setColour(status::clipRed.withAlpha(0.35f));
        g.drawText("CHUG", titleArea.expanded(1), juce::Justification::centredLeft);
        g.setColour(status::clipRed.brighter(0.15f));
        g.drawText("CHUG", titleArea, juce::Justification::centredLeft);
        g.setColour(border::strong);
        g.drawVerticalLine(150, 16.f, static_cast<float>(kHeaderH - 16));

        // Tight / Wide labels around the pill toggle
        g.setFont(typography::displayFont(13.f, true, 0.08f));
        g.setColour(wide ? text::muted : text::primary);
        g.drawText("TIGHT", tightLabelArea(), juce::Justification::centredRight);
        g.setColour(wide ? text::primary : text::muted);
        g.drawText("WIDE", wideLabelArea(), juce::Justification::centredLeft);

        // Footer: engine + PDC readout
        const auto foot = juce::Rectangle<float>(r.getX() + 6.f, r.getBottom() - kFooterH + 4.f, r.getWidth() - 12.f, kFooterH - 10.f);
        g.setColour(surface::metalDark);
        g.fillRoundedRectangle(foot, radii::md);
        g.setColour(border::subtle);
        g.drawRoundedRectangle(foot, radii::md, 1.f);

        const auto led = juce::Rectangle<float>(foot.getX() + 14.f, foot.getCentreY() - 4.f, 8.f, 8.f);
        g.setColour(advancedActive ? accent::neonCyan : status::ledOff);
        g.fillEllipse(led);
        if (advancedActive) {
            g.setColour(status::ledGlow);
            g.drawEllipse(led.expanded(2.f), 1.f);
        }

        g.setFont(typography::monoFont(11.f, true));
        g.setColour(text::primary);
        g.drawText(advancedActive ? "ENGINE: ADVANCED" : "ENGINE: LEGACY",
                   juce::Rectangle<float>(foot.getX() + 30.f, foot.getY(), 170.f, foot.getHeight()),
                   juce::Justification::centredLeft);

        juce::String pdc = "PDC: " + juce::String(pdcSamples) + " smp";
        if (sampleRate > 1000.0)
            pdc << "  (" << juce::String(1000.0 * pdcSamples / sampleRate, 2) << " ms @ "
                << juce::String(sampleRate / 1000.0, 1) << " kHz)";
        g.setColour(text::secondary);
        g.drawText(pdc, juce::Rectangle<float>(foot.getX() + 210.f, foot.getY(), 300.f, foot.getHeight()),
                   juce::Justification::centredLeft);

        g.setColour(text::muted);
        g.setFont(typography::monoFont(10.f, false));
        g.drawText("Advanced adds 53 / 58 / 115 smp at 44.1 / 48 / 96 kHz",
                   juce::Rectangle<float>(foot.getRight() - 360.f, foot.getY(), 350.f, foot.getHeight()),
                   juce::Justification::centredRight);
    }

    void mouseDown(const juce::MouseEvent&) override {} // swallow clicks on the empty panel area
};

} // namespace buzzrig
