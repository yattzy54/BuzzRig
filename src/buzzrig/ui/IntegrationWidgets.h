#pragma once

// 16-tabs: widgets shared by the eight-tab editor (numeric entry, status strip, MIDI Learn layer, gate panel).

#include <juce_gui_extra/juce_gui_extra.h>

#include "DesignTokens.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

namespace buzzrig {

// Number typed by the user or printed in a readout: "-3,5 dB", "4.5k", "4.5 kHz", "+12". nullopt = no number.
inline std::optional<double> parseReadout(const juce::String& raw) {
    const auto text = raw.trim().replaceCharacter(',', '.').replaceCharacter(juce::juce_wchar(0x2212), '-');
    const int start = text.indexOfAnyOf("0123456789.");
    if (start < 0) return std::nullopt;
    int end = start;
    while (end < text.length() && juce::String("0123456789.").containsChar(text[end])) ++end;
    const auto digits = text.substring(start, end);
    if (!digits.containsAnyOf("0123456789")) return std::nullopt;
    double value = digits.getDoubleValue();
    if (start > 0 && text[start - 1] == '-') value = -value;
    if (text.substring(end).trimStart().startsWithIgnoreCase("k")) value *= 1000.0;
    return value;
}

// Slider with a right-click menu and Return = type a value. Left-button behaviour is unchanged.
class RigSlider : public juce::Slider {
public:
    std::function<void()> onContextMenu, onTypeValue;

    RigSlider() {
        setWantsKeyboardFocus(true);
        setHasFocusOutline(true);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { menuClick_ = true; if (onContextMenu) onContextMenu(); return; }
        menuClick_ = false;
        pressed_.emplace(e);
        juce::Slider::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (!menuClick_) juce::Slider::mouseDrag(e); }
    void mouseUp(const juce::MouseEvent& e) override { if (!menuClick_) juce::Slider::mouseUp(e); }
    bool keyPressed(const juce::KeyPress& k) override {
        if (k.isKeyCode(juce::KeyPress::returnKey)) { if (onTypeValue) onTypeValue(); return true; }
        const bool up = k == juce::KeyPress::upKey || k == juce::KeyPress::rightKey, down = k == juce::KeyPress::downKey || k == juce::KeyPress::leftKey;
        if (dragging_ || !((up && getValue() < getMaximum()) || (down && getValue() > getMinimum()))) return juce::Slider::keyPressed(k);
        ScopedDragNotification gesture(*this); // JUCE sets the value of an arrow key without one
        return juce::Slider::keyPressed(k);
    }
    // Lets go of the knob: the window closes in the middle of a drag, and JUCE would leave the gesture open.
    void endDrag() { if (dragging_ && pressed_) juce::Slider::mouseUp(*pressed_); }

protected:
    void startedDragging() override { dragging_ = true; }
    void stoppedDragging() override { dragging_ = false; }

private:
    bool menuClick_ = false, dragging_ = false;
    std::optional<juce::MouseEvent> pressed_;
};

// Footer readouts: CPU, PDC, oversampling of the blocks on the open tab, DI / Key level.
class StatusStrip : public juce::Component, public juce::SettableTooltipClient {
public:
    static constexpr int kCells = 4;

    void setCells(const std::array<juce::String, kCells>& values) {
        if (values != values_) {
            values_ = values;
            setTooltip("CPU: load of this plug-in, average and peak. PDC: latency the host compensates. OS: oversampling of the effects "
                       "that run on this tab (" + values[2] + "). IN: peaks of the guitar (DI) and the Key input, dBFS");
            repaint();
        }
    }
    const juce::String& cell(int i) const { return values_[static_cast<size_t>(i)]; }

    void paint(juce::Graphics& g) override {
        static constexpr const char* kTitles[kCells] = {"CPU", "PDC", "OS", "IN"};
        static constexpr int kWidths[kCells] = {92, 118, 188, 124};
        int x = 0;
        for (int i = 0; i < kCells; ++i) {
            auto cell = juce::Rectangle<int>(x, 0, kWidths[i], getHeight());
            x += kWidths[i];
            g.setColour(tokens::border::subtle);
            g.drawVerticalLine(cell.getX(), 5.0f, static_cast<float>(getHeight() - 5));
            cell.reduce(7, 0);
            g.setFont(tokens::typography::monoFont(9.0f, true));
            g.setColour(tokens::text::muted);
            g.drawText(kTitles[i], cell.removeFromLeft(i == 3 ? 16 : 24), juce::Justification::centredLeft);
            g.setFont(tokens::typography::monoFont(9.5f, true));
            g.setColour(tokens::text::primary);
            g.drawFittedText(values_[static_cast<size_t>(i)], cell, juce::Justification::centredLeft, 2, 0.8f);
        }
    }

private:
    std::array<juce::String, kCells> values_;
};

// 23-autogain: progress, hint and outcome of LEARN. Shown only while it has something to say; a click on a
// finished message dismisses it.
class InputLearnPanel : public juce::Component, public juce::SettableTooltipClient {
public:
    std::function<void()> onDismiss;

    void setContent(const juce::String& title, const juce::String& detail, float progress, bool warning) {
        if (title == title_ && detail == detail_ && juce::exactlyEqual(progress, progress_) && warning == warning_)
            return;
        title_ = title;
        detail_ = detail;
        progress_ = progress;
        warning_ = warning;
        setTitle(title);
        setDescription(detail);
        repaint();
    }
    const juce::String& title() const { return title_; }
    const juce::String& detail() const { return detail_; }
    float progress() const { return progress_; } // < 0: no bar

    void mouseUp(const juce::MouseEvent&) override { if (onDismiss) onDismiss(); }

    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(tokens::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, tokens::radii::md);
        g.setColour(warning_ ? tokens::status::clipRed : tokens::border::active);
        g.drawRoundedRectangle(r, tokens::radii::md, 1.0f);
        auto area = getLocalBounds().reduced(10, 5);
        g.setFont(tokens::typography::displayFont(13.0f, true, 0.04f));
        g.setColour(tokens::text::primary);
        g.drawFittedText(title_, area.removeFromTop(18), juce::Justification::centredLeft, 1);
        g.setFont(tokens::typography::monoFont(10.0f, false));
        g.setColour(warning_ ? tokens::status::clipRed : tokens::text::secondary);
        g.drawFittedText(detail_, area.removeFromTop(16), juce::Justification::centredLeft, 1, 0.8f);
        if (progress_ >= 0.0f) {
            auto bar = area.removeFromBottom(5).toFloat();
            g.setColour(tokens::surface::bgBase);
            g.fillRoundedRectangle(bar, tokens::radii::sm);
            g.setColour(tokens::accent::neonCyan);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, progress_)), tokens::radii::sm);
        }
    }

private:
    juce::String title_, detail_;
    float progress_ = -1.0f;
    bool warning_ = false;
};

// MIDI Learn layer: while visible it takes the clicks over the controls, so nothing changes by accident.
// Click a framed control to arm it, move a controller to assign; right-click removes the assignment.
class MidiLearnLayer : public juce::Component {
public:
    struct Target {
        juce::Rectangle<int> area;
        juce::String paramId;
        int cc = -1;
        bool armed = false;
        bool operator==(const Target& o) const {
            return area == o.area && paramId == o.paramId && cc == o.cc && armed == o.armed;
        }
    };

    std::function<void(const juce::String& paramId, bool forget)> onPick;

    void setTargets(std::vector<Target> t) {
        if (t != targets_) { targets_ = std::move(t); repaint(); }
    }
    const std::vector<Target>& targets() const { return targets_; }

    // The strip above this line keeps its own clicks (the tabs), but for the controls in it that can learn (24-lead: BOOST).
    void setOpenStrip(int height) { openStrip_ = height; }
    bool hitTest(int x, int y) override {
        return juce::Component::hitTest(x, y)
            && (y >= openStrip_ || std::any_of(targets_.begin(), targets_.end(), [&](const Target& t) { return t.area.contains(x, y); }));
    }

    void paint(juce::Graphics& g) override {
        g.setColour(juce::Colours::black.withAlpha(0.28f));
        g.fillRect(getLocalBounds().withTrimmedTop(openStrip_));
        g.setFont(tokens::typography::monoFont(10.0f, true));
        for (const auto& t : targets_) {
            const auto r = t.area.toFloat().expanded(1.0f);
            g.setColour(t.armed ? tokens::status::clipRed : tokens::accent::neonCyan.withAlpha(t.cc >= 0 ? 1.0f : 0.55f));
            g.drawRoundedRectangle(r, 4.0f, t.armed ? 2.5f : 1.2f);
            if (t.cc >= 0 || t.armed) {
                const auto tag = juce::Rectangle<float>(r.getCentreX() - 24.0f, r.getCentreY() - 8.0f, 48.0f, 16.0f);
                g.setColour(tokens::surface::bgBase.withAlpha(0.92f));
                g.fillRoundedRectangle(tag, 3.0f);
                g.setColour(tokens::text::primary);
                g.drawText(t.armed ? juce::String("WAIT CC") : "CC " + juce::String(t.cc), tag, juce::Justification::centred);
            }
        }
    }
    void paintOverChildren(juce::Graphics& g) override {
        const auto hint = juce::Rectangle<float>(static_cast<float>(getWidth()) * 0.5f - 290.0f, static_cast<float>(getHeight()) - 22.0f, 580.0f, 20.0f);
        g.setColour(tokens::surface::bgBase.withAlpha(0.95f));
        g.fillRoundedRectangle(hint, 4.0f);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.drawText("MIDI LEARN: click a frame, move a controller. Right-click removes. CC1/11 = BEND.", hint, juce::Justification::centred);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        for (auto it = targets_.rbegin(); it != targets_.rend(); ++it)
            if (it->area.contains(e.getPosition())) {
                if (onPick) onPick(it->paramId, e.mods.isPopupMenu());
                return;
            }
    }

private:
    std::vector<Target> targets_;
    int openStrip_ = 0;
};

// Frame behind the Studio Gate controls (knobs and buttons are children created by the editor).
class StudioGatePanel : public juce::Component {
public:
    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat().reduced(1.f);
        g.setColour(tokens::surface::bgPanel);
        g.fillRoundedRectangle(r, tokens::radii::lg);
        g.setColour(tokens::border::strong);
        g.drawRoundedRectangle(r, tokens::radii::lg, 1.5f);
        g.setColour(tokens::accent::neonCyan);
        g.setFont(tokens::typography::displayFont(24.f, true, 0.08f));
        g.drawText("STUDIO GATE", 24, 12, 260, 34, juce::Justification::centredLeft);
        g.setColour(tokens::text::muted);
        g.setFont(tokens::typography::monoFont(10.f, false));
        g.drawText("Detector: DI or Key-Input. Gain is applied after the Amp. RANGE applies to Gate mode.",
                   24, getHeight() - 30, getWidth() - 48, 20, juce::Justification::centredLeft);
    }
    void mouseDown(const juce::MouseEvent&) override {}
};

// 24-lead: frame behind the three knobs of BOOST, and below each what it comes to with the settings of now.
class BoostPanel : public juce::Component {
public:
    static constexpr int kWidth = 450, kHeight = 232, kColumn = 134;
    static inline const juce::Colour kInk{0xffffb84d};
    static int columnCentre(int i) { return kWidth / 2 + (i - 1) * kColumn; }

    BoostPanel() { setComponentID("boostPanel"); }
    void show(const std::array<juce::String, 3>& sums, bool on) {
        if (sums == sums_ && on == on_) return;
        sums_ = sums;
        on_ = on;
        repaint();
    }
    const juce::String& sum(int i) const { return sums_[static_cast<size_t>(i)]; }

    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat().reduced(1.f);
        g.setColour(tokens::surface::bgPanel);
        g.fillRoundedRectangle(r, tokens::radii::lg);
        g.setColour(on_ ? kInk : tokens::border::strong);
        g.drawRoundedRectangle(r, tokens::radii::lg, 1.5f);
        g.setColour(kInk);
        g.setFont(tokens::typography::displayFont(24.f, true, 0.08f));
        g.drawText("BOOST", 24, 12, 90, 34, juce::Justification::centredLeft);
        g.setColour(on_ ? tokens::text::primary : tokens::text::muted);
        g.setFont(tokens::typography::monoFont(11.f, true));
        g.drawText(on_ ? "ON" : "OFF", 114, 14, 60, 34, juce::Justification::centredLeft);
        for (int i = 0; i < 3; ++i) {
            g.setColour(tokens::text::secondary);
            g.setFont(tokens::typography::monoFont(10.f, false));
            g.drawFittedText(sums_[static_cast<size_t>(i)], columnCentre(i) - kColumn / 2, 170, kColumn, 14, juce::Justification::centred, 1, 0.8f);
        }
        g.setColour(tokens::text::muted);
        g.setFont(tokens::typography::monoFont(10.f, false));
        g.drawText("Added while BOOST is on. Your own knobs do not move.", 24, getHeight() - 32, getWidth() - 48, 20, juce::Justification::centredLeft);
    }
    void mouseDown(const juce::MouseEvent&) override {}

private:
    std::array<juce::String, 3> sums_;
    bool on_ = false;
};

// 24-limiter: gain reduction of the output limiter, a number over a bar (0..12 dB).
class LimiterMeter : public juce::Component, public juce::SettableTooltipClient {
public:
    LimiterMeter() { setComponentID("limMeter"); }
    void show(float reductionDb, bool on) {
        if (reductionDb < 0.05f) reductionDb = 0.0f;
        if (reductionDb == shown_ && on == on_) return;
        shown_ = reductionDb;
        on_ = on;
        repaint();
    }
    float shownDb() const noexcept { return shown_; }

    void paint(juce::Graphics& g) override {
        auto area = getLocalBounds().toFloat();
        const auto bar = area.removeFromBottom(4.0f);
        g.setColour(shown_ > 0.0f ? palette::kAmber : on_ ? tokens::text::secondary : tokens::text::muted);
        g.setFont(tokens::typography::monoFont(9.5f, true));
        g.drawText("GR " + juce::String(shown_, 1), area, juce::Justification::centred, false);
        g.setColour(tokens::surface::bgBase);
        g.fillRect(bar);
        g.setColour(palette::kAmber);
        g.fillRect(bar.withWidth(bar.getWidth() * std::min(shown_, 12.0f) / 12.0f));
    }

private:
    float shown_ = 0.0f;
    bool on_ = false;
};

} // namespace buzzrig
