// ModeSwitch — the mode selector of a pedal (R68, 16-ui-switches): 2 or 3 options are a toggle lever with the names beside it,
// 4 to 6 a button with a lamp per name, more a small window with arrows. LampButton is the on / off of a mode. A view: it holds
// no parameter; connect it with a ParameterAttachment (setSelectedIndex / onChange), like EffectCard::Segments.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

#include "buzzrig/ui/BuzzRigLookAndFeel.h"

namespace buzzrig {

// The square cap of a lamp button, pressed in when `down`.
inline void drawModeCap(juce::Graphics& g, juce::Rectangle<float> r, bool down) {
    g.setColour(juce::Colour{0xff07080a});
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(tokens::border::control);
    g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
    const auto top = r.reduced(3.0f).translated(0.0f, down ? 0.8f : -0.4f);
    g.setColour(down ? juce::Colour{0xff23262d} : juce::Colour{0xff31353e});
    g.fillRoundedRectangle(top, 2.6f);
    g.setColour(juce::Colours::white.withAlpha(down ? 0.10f : 0.25f));
    g.fillRect(top.getX() + 2.0f, top.getY() + 1.5f, top.getWidth() - 4.0f, 1.0f);
}
inline void drawModeLamp(juce::Graphics& g, juce::Point<float> c, bool on, bool live) {
    const auto colour = on ? (live ? tokens::accent::neonCyan : tokens::text::secondary) : tokens::border::control;
    g.setColour(on ? colour : juce::Colour{0xff0a0b0d});
    g.fillEllipse(c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f);
    g.setColour(colour);
    g.drawEllipse(c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f, 1.2f);
}

class ModeSwitch : public juce::Component, public juce::SettableTooltipClient {
public:
    enum class Style { Lever, Lamps, Window };
    static constexpr int kRow = 16, kArrow = 24;

    std::function<void(int)> onChange; // user input only

    ModeSwitch(const juce::String& name, const juce::StringArray& items) : ModeSwitch(name, items, styleFor(items.size())) {}
    // `style` against the rule of R68 only where the owner asked for it.
    ModeSwitch(const juce::String& name, const juce::StringArray& items, Style style) : items_(items), style_(style) {
        setTitle(name);
        setComponentID(name);
        setWantsKeyboardFocus(true);
        setHasFocusOutline(true);
    }

    static Style styleFor(int count) { return count <= 3 ? Style::Lever : count <= 6 ? Style::Lamps : Style::Window; }
    Style style() const { return style_; }
    const juce::StringArray& items() const noexcept { return items_; }
    int getSelectedIndex() const noexcept { return selected_; }
    juce::String currentText() const { return items_[selected_]; }
    void setSelectedIndex(int i) {
        const int to = juce::jlimit(0, juce::jmax(0, items_.size() - 1), i);
        if (to == selected_) return;
        selected_ = to;
        repaint();
        if (auto* handler = getAccessibilityHandler()) handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    }
    // A change by the user: nothing when the index does not change.
    void choose(int i) {
        const int was = selected_;
        setSelectedIndex(i);
        if (selected_ != was && onChange) onChange(selected_);
    }
    void step(int by) { choose((selected_ + by + items_.size()) % items_.size()); } // round, as a press does

    // The rows of names: five or more lamps stand in two columns.
    int columns() const { return style() == Style::Lamps && items_.size() > 4 ? 2 : 1; }
    int rows() const { return (items_.size() + columns() - 1) / columns(); }
    juce::Point<int> idealSize() const {
        if (style() == Style::Window) return {104, 26};
        const auto font = tokens::typography::displayFont(tokens::typography::size::caption);
        float widest = 0.0f;
        for (const auto& s : items_) widest = juce::jmax(widest, juce::GlyphArrangement::getStringWidth(font, s));
        const int cell = juce::roundToInt(widest) + (style() == Style::Lever ? 4 : 17);
        return {(style() == Style::Lever ? 26 : 28) + columns() * cell, juce::jmax(24, rows() * kRow)};
    }
    juce::Rectangle<int> itemBounds(int i) const { // of a name of a lever or a lamp button
        const int x = style() == Style::Lever ? 26 : 28, w = (getWidth() - x) / columns();
        return {x + (i % columns()) * w, i / columns() * kRow, w, kRow};
    }

    void paint(juce::Graphics& g) override {
        const bool live = isEnabled();
        g.setFont(tokens::typography::displayFont(tokens::typography::size::caption));
        if (style() == Style::Window) {
            const auto r = getLocalBounds().toFloat();
            drawInsetPanel(g, r, tokens::radii::md, tokens::surface::bgBase, tokens::border::control, false);
            g.setColour(tokens::text::secondary);
            g.drawText(juce::String::fromUTF8("\xe2\x80\xb9"), r.withWidth(kArrow), juce::Justification::centred);
            g.drawText(juce::String::fromUTF8("\xe2\x80\xba"), r.withLeft(r.getRight() - kArrow), juce::Justification::centred);
            g.setColour(live ? tokens::text::primary : tokens::text::muted);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            g.drawText(currentText(), r.reduced(kArrow, 0.0f), juce::Justification::centred);
            return;
        }
        if (style() == Style::Lever) {
            const float middle = static_cast<float>(rows() * kRow) * 0.5f;
            const float tip = items_.size() == 2 ? (selected_ == 0 ? middle - 11.0f : middle + 11.0f)
                                                 : static_cast<float>(selected_ * kRow + kRow / 2);
            drawLever(g, {11.0f, middle}, tip);
        } else {
            drawModeCap(g, {0.0f, static_cast<float>(rows() * kRow - 22) * 0.5f, 22.0f, 22.0f}, false);
        }
        for (int i = 0; i < items_.size(); ++i) {
            auto cell = itemBounds(i);
            if (style() == Style::Lamps) {
                drawModeLamp(g, {static_cast<float>(cell.getX()) + 3.0f, static_cast<float>(cell.getCentreY())}, i == selected_, live);
                cell.removeFromLeft(11);
            }
            g.setColour(i == selected_ && live ? tokens::text::primary : tokens::text::onMetal);
            g.setFont(tokens::typography::displayFont(tokens::typography::size::caption, i == selected_));
            g.drawText(items_[i], cell, juce::Justification::centredLeft);
        }
    }

    void mouseUp(const juce::MouseEvent& e) override {
        if (!isEnabled() || e.mods.isPopupMenu() || !getLocalBounds().contains(e.getPosition())) return;
        if (style() == Style::Window) {
            step(e.x < kArrow ? -1 : 1);
            return;
        }
        for (int i = 0; i < items_.size(); ++i)
            if (itemBounds(i).contains(e.getPosition())) { choose(i); return; }
        step(1); // the lever or the cap
    }
    bool keyPressed(const juce::KeyPress& k) override {
        if (!isEnabled()) return false;
        if (k.isKeyCode(juce::KeyPress::rightKey) || k.isKeyCode(juce::KeyPress::downKey)) choose(selected_ + 1);
        else if (k.isKeyCode(juce::KeyPress::leftKey) || k.isKeyCode(juce::KeyPress::upKey)) choose(selected_ - 1);
        else if (k.isKeyCode(juce::KeyPress::spaceKey) || k.isKeyCode(juce::KeyPress::returnKey)) step(1);
        else return false;
        return true;
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        struct Value : juce::AccessibilityTextValueInterface {
            explicit Value(ModeSwitch& s) : owner(s) {}
            bool isReadOnly() const override { return false; }
            juce::String getCurrentValueAsString() const override { return owner.currentText(); }
            void setValueAsString(const juce::String& s) override {
                const int i = owner.items_.indexOf(s, true);
                if (i >= 0) owner.choose(i);
            }
            ModeSwitch& owner;
        };
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::comboBox,
            juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press, [this] { step(1); }),
            juce::AccessibilityHandler::Interfaces{std::make_unique<Value>(*this)});
    }

private:
    static void drawLever(juce::Graphics& g, juce::Point<float> c, float tipY) {
        juce::Path nut;
        nut.addPolygon(c, 6, 9.5f, juce::MathConstants<float>::pi / 6.0f);
        g.setColour(juce::Colour{0xff3a3f49});
        g.fillPath(nut);
        g.setColour(tokens::border::control);
        g.strokePath(nut, juce::PathStrokeType(0.8f));
        g.setColour(juce::Colour{0xff14161a});
        g.fillEllipse(c.x - 5.6f, c.y - 5.6f, 11.2f, 11.2f);
        const bool middle = std::abs(tipY - c.y) < 1.0f;
        if (!middle) {
            juce::Path bat;
            bat.addQuadrilateral(c.x - 2.2f, c.y, c.x - 3.8f, tipY, c.x + 3.8f, tipY, c.x + 2.2f, c.y);
            g.setGradientFill(finish::light(bat.getBounds(), juce::Colour{0xffdce1ea}, juce::Colour{0xff5a606b}));
            g.fillPath(bat);
        }
        finish::lens(g, {c.x, tipY}, middle ? 5.4f : 4.4f, juce::Colour{0xffaab2be});
    }

    const juce::StringArray items_;
    const Style style_;
    int selected_ = 0;
};

// On / off of a mode: a sunk button with a lamp and its name. Attach a ButtonAttachment.
class LampButton : public juce::Button {
public:
    explicit LampButton(const juce::String& name) : juce::Button(name) {
        setButtonText(name);
        setComponentID(name);
        setClickingTogglesState(true);
        setWantsKeyboardFocus(true);
        setHasFocusOutline(true);
    }
    void paintButton(juce::Graphics& g, bool, bool) override {
        const bool on = getToggleState(), live = isEnabled();
        const float middle = static_cast<float>(getHeight()) * 0.5f;
        drawModeCap(g, {0.0f, middle - 11.0f, 22.0f, 22.0f}, on);
        drawModeLamp(g, {31.0f, middle}, on, live);
        g.setColour(on && live ? tokens::text::primary : tokens::text::onMetal);
        g.setFont(tokens::typography::displayFont(tokens::typography::size::caption, on));
        g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(39), juce::Justification::centredLeft);
    }
};

} // namespace buzzrig
