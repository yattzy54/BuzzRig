// TranceGateSteps — step level editor of the Trance Gate (23-trance-gate). A view: it holds no parameters.
//
// 32 level bars 0..1, 16 or 32 shown (32 as two rows of 16), beats of 4 separated. Made for about 640 x 190.
// Mouse: click or drag sets the level under the cursor; a sideways drag paints across steps (no step is skipped
// on a fast move; a drag stays in the row it started in). Double click: default of TranceGate::Params.
// Right click: onContextMenu(step), nothing changes (the editor uses right click for MIDI Learn).
// Wheel: fine adjust. Keys: left / right / home / end select, up / down change (shift: fine), delete resets.
//
// Edits are reported as onGestureStart(i), onLevel(i, v)..., onGestureEnd(i): exactly one start / end pair per
// step touched by one mouse gesture, wheel event or key press. The owner must call endGestures() before it
// destroys what the callbacks use, if a drag can still be running.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>

#include "buzzrig/dsp/TranceGate.h"
#include "buzzrig/ui/BuzzRigLookAndFeel.h"

namespace buzzrig {

class TranceGateSteps : public juce::Component, public juce::TooltipClient {
public:
    static constexpr int kSteps = TranceGate::kMaxSteps;
    static constexpr int kPerRow = 16;

    std::function<void(int)> onGestureStart;
    std::function<void(int, float)> onLevel;
    std::function<void(int)> onGestureEnd;
    std::function<void(int)> onContextMenu;

    TranceGateSteps() {
        const TranceGate::Params defaults;
        for (int i = 0; i < kSteps; ++i) levels_[idx(i)] = defaults.level[i];
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(true);
        setTitle("Trance Gate steps");
    }

    static float defaultLevel(int step) {
        return TranceGate::Params{}.level[std::clamp(step, 0, kSteps - 1)];
    }

    int getSteps() const noexcept { return steps_; }
    void setSteps(int steps) {
        const int s = steps > 16 ? 32 : 16;
        if (s == steps_) return;
        endGestures();
        steps_ = s;
        selected_ = std::min(selected_, steps_ - 1);
        hover_ = -1;
        repaint();
    }

    float getLevel(int i) const noexcept { return valid(i) ? levels_[idx(i)] : 0.0f; }
    // From the parameter; no callbacks.
    void setLevel(int i, float v) {
        if (i < 0 || i >= kSteps || ! std::isfinite(v)) return;
        v = juce::jlimit(0.0f, 1.0f, v);
        if (v == levels_[idx(i)]) return;
        levels_[idx(i)] = v;
        repaintCell(i);
    }

    int getPlayhead() const noexcept { return playhead_; }
    void setPlayhead(int step) {
        if (step < 0 || step >= steps_) step = -1;
        if (step == playhead_) return;
        const int old = playhead_;
        playhead_ = step;
        if (active_) { repaintCell(old); repaintCell(step); }
    }

    bool isActive() const noexcept { return active_; }
    // Inactive: greyed and without playhead, still editable.
    void setActive(bool active) {
        if (active == active_) return;
        active_ = active;
        repaint();
    }

    int getSelectedStep() const noexcept { return selected_; }

    // The column of one step: bar track and number.
    juce::Rectangle<float> cellBounds(int i) const {
        const auto area = getLocalBounds().toFloat().reduced(kPad);
        const int rows = steps_ / kPerRow;
        const float rowH = (area.getHeight() - static_cast<float>(rows - 1) * kRowGap) / static_cast<float>(rows);
        const float w = (area.getWidth() - 3 * kBeatGap - 12 * kStepGap) / kPerRow;
        const int col = i % kPerRow, beats = col / 4;
        const float x = area.getX() + static_cast<float>(col) * w + static_cast<float>(beats) * kBeatGap
                        + static_cast<float>(col - beats) * kStepGap;
        const int row = i / kPerRow;
        return {x, area.getY() + static_cast<float>(row) * (rowH + kRowGap), w, rowH};
    }
    juce::Rectangle<float> trackBounds(int i) const { return cellBounds(i).withTrimmedBottom(kLabelH); }

    void endGestures() {
        dragging_ = false;
        const auto open = open_;
        open_ = 0;
        for (int i = 0; i < kSteps; ++i)
            if ((open >> i & 1u) != 0 && onGestureEnd) onGestureEnd(i);
    }

    static void paintPanel(juce::Graphics& g, juce::Rectangle<float> bounds) {
        drawInsetPanel(g, bounds, tokens::radii::md, tokens::surface::bgBase, tokens::border::subtle);
    }

    void paint(juce::Graphics& g) override {
        paintPanel(g, getLocalBounds().toFloat());
        for (int i = 0; i < steps_; ++i)
            if (g.clipRegionIntersects(cellBounds(i).expanded(2.0f).getSmallestIntegerContainer()))
                paintCell(g, i);
    }

    juce::String getTooltip() override {
        const int i = hover_ >= 0 ? hover_ : selected_;
        return "Step " + juce::String(i + 1) + ": " + juce::String(juce::roundToInt(levels_[idx(i)] * 100.0f)) + " %";
    }

    void mouseDown(const juce::MouseEvent& e) override {
        endGestures();
        const int i = stepAt(e.position, -1);
        if (i < 0) return;
        select(i);
        if (e.mods.isPopupMenu()) {
            if (onContextMenu) onContextMenu(i);
            return;
        }
        if (! e.mods.isLeftButtonDown() || e.getNumberOfClicks() > 1) return; // double click: mouseDoubleClick
        dragging_ = true;
        row_ = i / kPerRow;
        last_ = e.position;
        lastStep_ = i;
        edit(i, levelAt(i, e.position.y));
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (! dragging_) return;
        const auto p = e.position;
        const int to = stepAt(p, row_);
        // Columns passed since the previous event, levels interpolated along the straight line.
        const int dir = to > lastStep_ ? 1 : -1;
        for (int i = lastStep_ + dir; lastStep_ != to && i != to; i += dir) {
            const float x = cellBounds(i).getCentreX();
            const float t = p.x != last_.x ? juce::jlimit(0.0f, 1.0f, (x - last_.x) / (p.x - last_.x)) : 1.0f;
            edit(i, levelAt(i, last_.y + t * (p.y - last_.y)));
        }
        edit(to, levelAt(to, p.y));
        select(to);
        hover_ = to;
        last_ = p;
        lastStep_ = to;
    }

    void mouseUp(const juce::MouseEvent&) override { endGestures(); }

    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const int i = stepAt(e.position, -1);
        if (i < 0 || e.mods.isPopupMenu()) return;
        single(i, defaultLevel(i));
    }

    void mouseMove(const juce::MouseEvent& e) override { hover_ = stepAt(e.position, -1); }
    void mouseExit(const juce::MouseEvent&) override { hover_ = -1; }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        const int i = stepAt(e.position, -1);
        if (i < 0 || dragging_) return;
        const float d = (std::abs(wheel.deltaY) >= std::abs(wheel.deltaX) ? wheel.deltaY : -wheel.deltaX)
                        * (wheel.isReversed ? -1.0f : 1.0f);
        if (wheel.isInertial || d == 0.0f) return;
        select(i);
        single(i, levels_[idx(i)] + d * 0.15f);
    }

    bool keyPressed(const juce::KeyPress& key) override {
        const int code = key.getKeyCode();
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return false;
        const float delta = mods.isShiftDown() ? 0.01f : 0.05f;
        if (code == juce::KeyPress::leftKey) select((selected_ + steps_ - 1) % steps_);
        else if (code == juce::KeyPress::rightKey) select((selected_ + 1) % steps_);
        else if (code == juce::KeyPress::homeKey) select(0);
        else if (code == juce::KeyPress::endKey) select(steps_ - 1);
        else if (dragging_) return false;
        else if (code == juce::KeyPress::upKey) single(selected_, levels_[idx(selected_)] + delta);
        else if (code == juce::KeyPress::downKey) single(selected_, levels_[idx(selected_)] - delta);
        else if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
            single(selected_, defaultLevel(selected_));
        else return false;
        return true;
    }

    void focusGained(FocusChangeType) override { repaintCell(selected_); }
    void focusLost(FocusChangeType) override { repaintCell(selected_); }
    void visibilityChanged() override { if (! isVisible()) endGestures(); }

private:
    static constexpr float kPad = 8.0f, kBeatGap = 10.0f, kStepGap = 3.0f, kRowGap = 6.0f, kLabelH = 13.0f;

    static std::size_t idx(int i) noexcept { return static_cast<std::size_t>(i); }
    bool valid(int i) const noexcept { return i >= 0 && i < kSteps; }

    // Nearest column; row < 0: nearest row too.
    int stepAt(juce::Point<float> p, int row) const {
        if (row < 0)
            row = steps_ > kPerRow && p.y >= cellBounds(kPerRow).getY() - kRowGap * 0.5f ? 1 : 0;
        int best = 0;
        float distance = 1.0e9f;
        for (int c = 0; c < kPerRow; ++c) {
            const float d = std::abs(cellBounds(c).getCentreX() - p.x);
            if (d < distance) { distance = d; best = c; }
        }
        return row * kPerRow + best;
    }

    float levelAt(int i, float y) const {
        const auto t = trackBounds(i).reduced(0.0f, 2.0f);
        return juce::jlimit(0.0f, 1.0f, (t.getBottom() - y) / t.getHeight());
    }

    void edit(int i, float v) {
        v = juce::jlimit(0.0f, 1.0f, v);
        const std::uint32_t bit = 1u << i;
        if ((open_ & bit) == 0) {
            open_ |= bit;
            if (onGestureStart) onGestureStart(i);
        }
        if (v == levels_[idx(i)]) return;
        setLevel(i, v);
        if (onLevel) onLevel(i, v);
    }

    void single(int i, float v) {
        edit(i, v);
        endGestures();
    }

    void select(int i) {
        if (i == selected_) return;
        const int old = selected_;
        selected_ = i;
        repaintCell(old);
        repaintCell(i);
    }

    void repaintCell(int i) {
        if (i >= 0 && i < steps_) repaint(cellBounds(i).expanded(2.0f).getSmallestIntegerContainer());
    }

    void paintCell(juce::Graphics& g, int i) const {
        namespace tk = tokens;
        const auto cell = cellBounds(i);
        const auto track = trackBounds(i);
        const bool head = active_ && i == playhead_;
        const bool focused = i == selected_ && hasKeyboardFocus(false);
        const auto accent = active_ ? tk::accent::neonCyan : tk::text::muted;
        const float level = levels_[idx(i)];

        g.setColour(tk::surface::metalDark);
        g.fillRoundedRectangle(track, tk::radii::sm);
        finish::inner(g, track, tk::radii::sm);

        auto inside = track.reduced(2.0f);
        const auto bar = inside.removeFromBottom(std::max(1.0f, inside.getHeight() * level));
        g.setGradientFill({accent.withAlpha(head ? 0.95f : active_ ? 0.55f : 0.28f), bar.getX(), inside.getY(),
                           accent.withAlpha(head ? 0.55f : active_ ? 0.18f : 0.12f), bar.getX(), track.getBottom(), false});
        g.fillRect(bar);
        g.setColour(head ? tk::accent::neonCyanBright : accent.withAlpha(active_ ? 0.95f : 0.6f));
        g.fillRect(bar.withHeight(std::min(2.0f, bar.getHeight())));

        g.setColour(head ? tk::border::active : focused ? tk::text::primary : tk::border::subtle);
        g.drawRoundedRectangle(track.reduced(0.5f), tk::radii::sm, head || focused ? 1.4f : 1.0f);

        g.setColour(head ? tk::accent::neonCyanBright : i % 4 == 0 ? tk::text::secondary : tk::text::muted.withAlpha(0.7f));
        g.setFont(tk::typography::monoFont(9.0f, head || i % 4 == 0));
        g.drawText(juce::String(i + 1), cell.withTop(track.getBottom() + 1.0f), juce::Justification::centred, false);
    }

    std::array<float, kSteps> levels_{};
    int steps_ = 16, playhead_ = -1, selected_ = 0, hover_ = -1;
    bool active_ = true, dragging_ = false;
    int row_ = 0, lastStep_ = 0;
    juce::Point<float> last_;
    std::uint32_t open_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TranceGateSteps)
};

} // namespace buzzrig
