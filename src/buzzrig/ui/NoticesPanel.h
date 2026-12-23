// NoticesButton / NoticesPanel - third-party notices in the interface of every plugin (v3 card 24-notices).
// The text is THIRD_PARTY_NOTICES.md embedded as BuzzRigNotices (CMakeLists.txt): it does not depend on the copy in the bundle.
//
// Use: a member `NoticesButton notices_{*this};` (or another parent component) and one setBounds call in resized().
// The button opens the panel over its whole parent, so the panel follows the scale of the parent.
// Shared by BuzzRig, PolyShift and the satellites: depends on DesignTokens.h only.
#pragma once

#include "buzzrig/ui/DesignTokens.h"

#include <BuzzRigNotices.h>

#include <algorithm>
#include <functional>
#include <memory>

namespace buzzrig {

inline juce::String noticesText() {
    return juce::String::fromUTF8(buzzrig_notices::THIRD_PARTY_NOTICES_md, buzzrig_notices::THIRD_PARTY_NOTICES_mdSize);
}

// Small text button with its own drawing: it looks the same in every plugin.
class NoticesTextButton : public juce::Button {
public:
    explicit NoticesTextButton(const juce::String& text) : juce::Button(text) {
        setButtonText(text);
        setHasFocusOutline(true);
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(tokens::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, tokens::radii::sm);
        g.setColour(highlighted || down ? tokens::border::active : tokens::border::strong);
        g.drawRoundedRectangle(r, tokens::radii::sm, 1.0f);
        g.setColour(highlighted || down ? tokens::text::primary : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(juce::jlimit(9.0f, 13.0f, r.getHeight() - 1.0f), true, 0.06f));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred);
    }
};

// The text in a monospaced font, wrapped by columns; only the visible lines are drawn. juce::TextEditor is not used: it
// shapes the whole text word by word, 10 s for these 60 kB in a Release build.
class NoticesText : public juce::Component {
public:
    NoticesText() {
        setComponentID("noticesLines");
        setInterceptsMouseClicks(false, false);
    }
    // Lines of at most `columns` characters, broken at a space when there is one. Only the spaces at the breaks are dropped.
    static juce::StringArray wrap(const juce::String& text, int columns) {
        juce::StringArray out;
        for (auto line : juce::StringArray::fromLines(text)) {
            while (line.length() > columns) {
                const int space = line.substring(0, columns + 1).lastIndexOfChar(' ');
                const bool atSpace = space > 0 && line.substring(0, space).trim().isNotEmpty();
                const int cut = atSpace ? space : columns;
                out.add(line.substring(0, cut));
                line = line.substring(atSpace ? cut + 1 : cut);
            }
            out.add(line);
        }
        return out;
    }
    void layoutFor(int width) {
        const int columns = std::max(20, static_cast<int>(static_cast<float>(width - 2 * kPad)
                                                          / juce::GlyphArrangement::getStringWidth(font_, "0")));
        if (columns != columns_) {
            columns_ = columns;
            lines_ = wrap(noticesText(), columns);
        }
        setSize(width, lines_.size() * kLine + 2 * kPad);
    }
    const juce::StringArray& lines() const noexcept { return lines_; }
    int columns() const noexcept { return columns_; }

    void paint(juce::Graphics& g) override {
        const auto clip = g.getClipBounds();
        g.setColour(tokens::text::primary);
        g.setFont(font_);
        const int last = std::min(lines_.size() - 1, (clip.getBottom() - kPad) / kLine);
        for (int i = std::max(0, (clip.getY() - kPad) / kLine); i <= last; ++i)
            g.drawSingleLineText(lines_[i], kPad, kPad + i * kLine + kLine - 4);
    }

private:
    static constexpr int kPad = 8, kLine = 15;
    juce::Font font_{tokens::typography::monoFont(12.0f)};
    juce::StringArray lines_;
    int columns_ = 0;
};

class NoticesPanel : public juce::Component {
public:
    NoticesPanel() : close_("CLOSE") {
        setComponentID("noticesPanel");
        setTitle("Third-party notices");
        setAlwaysOnTop(true); // editors call toFront() on their own controls in resized()
        setWantsKeyboardFocus(true);
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);

        view_.setComponentID("noticesView");
        view_.setViewedComponent(&text_, false);
        view_.setScrollBarsShown(true, false);
        view_.setWantsKeyboardFocus(false); // the panel has the focus and passes the scroll keys on
        addAndMakeVisible(view_);

        close_.setComponentID("noticesClose");
        close_.onClick = [this] { close(); };
        addAndMakeVisible(close_);
    }

    void open() {
        fillParent();
        setVisible(true);
        toFront(false);
        if (isShowing()) grabKeyboardFocus();
    }
    void close() {
        // Give the keys back to the host: the space bar must drive its transport again.
        if (hasKeyboardFocus(true)) giveAwayKeyboardFocus();
        setVisible(false);
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (key.isKeyCode(juce::KeyPress::escapeKey)) {
            close();
            return true;
        }
        return view_.keyPressed(key); // arrows, page up / down, home, end; other keys go to the host
    }
    void parentSizeChanged() override { fillParent(); }

    void paint(juce::Graphics& g) override {
        g.fillAll(tokens::surface::bgBase.withAlpha(0.8f));
        const auto r = frame().toFloat();
        g.setColour(tokens::surface::bgPanel);
        g.fillRoundedRectangle(r, tokens::radii::lg);
        g.setColour(tokens::border::strong);
        g.drawRoundedRectangle(r, tokens::radii::lg, 1.2f);
        g.setColour(tokens::surface::bgBase);
        g.fillRect(view_.getBounds());
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::displayFont(16.0f, true, tokens::typography::labelTracking));
        g.drawText("THIRD-PARTY NOTICES", frame().reduced(12, 8).removeFromTop(kHeader), juce::Justification::centredLeft);
    }
    void resized() override {
        auto area = frame().reduced(12, 8);
        close_.setBounds(area.removeFromTop(kHeader).removeFromRight(64));
        area.removeFromTop(6);
        view_.setBounds(area.withTrimmedBottom(4));
        text_.layoutFor(view_.getWidth() - view_.getScrollBarThickness());
    }
    void mouseDown(const juce::MouseEvent&) override {} // clicks do not reach the controls underneath

private:
    static constexpr int kHeader = 22, kMaxWidth = 820;
    juce::Rectangle<int> frame() const {
        const auto r = getLocalBounds().reduced(10);
        return r.withSizeKeepingCentre(juce::jmin(r.getWidth(), kMaxWidth), r.getHeight());
    }
    void fillParent() {
        if (auto* parent = getParentComponent()) setBounds(parent->getLocalBounds());
    }

    NoticesText text_; // before the viewport that shows it
    juce::Viewport view_;
    NoticesTextButton close_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoticesPanel)
};

class NoticesButton : public NoticesTextButton {
public:
    explicit NoticesButton(juce::Component& parent) : NoticesTextButton("LICENSES") {
        setComponentID("noticesOpen");
        setTitle("Third-party notices");
        setTooltip("Third-party components and their licenses");
        onClick = [this] {
            auto* target = getParentComponent();
            if (target == nullptr) return;
            if (onOpen) onOpen();
            if (panel_ == nullptr) panel_ = std::make_unique<NoticesPanel>(); // nothing is laid out before the first opening
            if (panel_->getParentComponent() != target) target->addChildComponent(*panel_);
            panel_->open();
        };
        parent.addAndMakeVisible(this);
    }
    std::function<void()> onOpen; // before the panel opens: an owner with other panels closes them
    bool closePanel() {           // false: it was not open
        if (panel_ == nullptr || !panel_->isVisible()) return false;
        panel_->close();
        return true;
    }

private:
    std::unique_ptr<NoticesPanel> panel_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoticesButton)
};

} // namespace buzzrig
