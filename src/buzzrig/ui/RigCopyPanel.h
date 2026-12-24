// RigCopyPanel - the question before A > B or B > A replaces a rig that is in use (v3 card 16-ui-rig-safe).
// It only shows and asks: what would be copied, and whether that is still true, is up to the processor.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/TipTexts.h"

#include <array>
#include <functional>

namespace buzzrig {

class RigCopyPanel : public juce::Component {
public:
    static constexpr int kWidth = 472, kHeight = 156;
    struct Side { juce::String rig, amp, program; }; // "RIG A", "BUZZ", "Saw Rhythm" (empty: none)
    std::function<void()> onCopy, onCancel;

    RigCopyPanel() {
        setComponentID("rigCopyPanel");
        setTitle("Replace a rig");
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        cancel_.setComponentID("rigCopyCancel");
        copy_.setComponentID("rigCopyConfirm");
        for (auto* b : {&cancel_, &copy_}) {
            b->setTooltip(tips::forControl(b->getComponentID()));
            b->setHasFocusOutline(true);
            addAndMakeVisible(b);
        }
        cancel_.onClick = [this] { if (onCancel) onCancel(); };
        copy_.onClick = [this] { if (onCopy) onCopy(); };
    }

    void ask(const Side& from, const Side& to) {
        sides_ = {from, to};
        copy_.setButtonText("REPLACE " + to.rig);
        repaint();
    }
    // The safe answer has the focus: Space and Enter cancel, as Escape does.
    void takeFocus() { if (isShowing()) cancel_.grabKeyboardFocus(); }

    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(tokens::surface::bgPanel);
        g.fillRoundedRectangle(r, tokens::radii::lg);
        g.setColour(kWarning);
        g.drawRoundedRectangle(r, tokens::radii::lg, 1.5f);
        g.setFont(tokens::typography::displayFont(19.0f, true, 0.06f));
        g.drawText("REPLACE " + sides_[1].rig + " WITH " + sides_[0].rig + "?", 18, 10, kWidth - 36, 24, juce::Justification::centredLeft);
        for (int i = 0; i < 2; ++i) {
            const auto& side = sides_[static_cast<size_t>(i)];
            auto line = juce::Rectangle<int>(18, 42 + 22 * i, kWidth - 36, 18);
            g.setFont(tokens::typography::monoFont(11.0f, true));
            g.setColour(tokens::text::secondary);
            g.drawText(i == 0 ? "COPY" : "OVER", line.removeFromLeft(42), juce::Justification::centredLeft);
            g.setColour(i == 0 ? tokens::text::primary : kWarning);
            g.drawText(side.rig, line.removeFromLeft(50), juce::Justification::centredLeft);
            g.setColour(tokens::text::primary);
            g.drawText("AMP " + side.amp, line.removeFromLeft(78), juce::Justification::centredLeft);
            g.setFont(tokens::typography::monoFont(11.0f, false));
            g.drawText(side.program.isNotEmpty() ? side.program : juce::String("no program"), line, juce::Justification::centredLeft, true);
        }
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(10.0f, false));
        g.drawText(sides_[1].rig + " loses its knobs, NAM and IR. " + sides_[0].rig + " stays as it is.", 18, 90, kWidth - 36, 14, juce::Justification::centredLeft);
    }
    void resized() override {
        copy_.setBounds(kWidth - 18 - 140, kHeight - 42, 140, 28);
        cancel_.setBounds(kWidth - 18 - 140 - 10 - 96, kHeight - 42, 96, 28);
    }
    void mouseDown(const juce::MouseEvent&) override {} // clicks do not reach the controls underneath

private:
    static inline const juce::Colour kWarning{0xffffb84d}; // as on the cards
    std::array<Side, 2> sides_;
    juce::TextButton cancel_{"CANCEL"}, copy_;
};

} // namespace buzzrig
