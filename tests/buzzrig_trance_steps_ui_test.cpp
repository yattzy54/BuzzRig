// 23-trance-gate: the Trance Gate step editor component, headless. argv[1] (a directory): PNG snapshots.
#include <juce_gui_extra/juce_gui_extra.h>

#include "buzzrig/ui/TranceGateSteps.h"

#include <cstdio>
#include <vector>

using buzzrig::TranceGateSteps;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name) {
    ok ? ++g_pass : ++g_fail;
    if (! ok) std::printf("FAIL  %s\n", name.toRawUTF8());
}

struct Log {
    int starts[32] = {}, ends[32] = {}, values[32] = {}, menu = -1;
    bool order = true; // no value outside a gesture, no double start, no end without start
    float last[32] = {};
    bool open[32] = {};
    void attach(TranceGateSteps& c) {
        c.onGestureStart = [this](int i) { order = order && ! open[i]; open[i] = true; ++starts[i]; };
        c.onLevel = [this](int i, float v) { order = order && open[i] && v >= 0.0f && v <= 1.0f; ++values[i]; last[i] = v; };
        c.onGestureEnd = [this](int i) { order = order && open[i]; open[i] = false; ++ends[i]; };
        c.onContextMenu = [this](int i) { menu = i; };
    }
    void clear() { *this = Log{}; }
    bool balanced() const {
        for (int i = 0; i < 32; ++i)
            if (open[i] || starts[i] != ends[i]) return false;
        return order;
    }
    int total() const { int n = 0; for (const int s : starts) n += s; return n; }
};

juce::MouseEvent mouse(juce::Component& c, juce::Point<float> p, juce::ModifierKeys mods, int clicks = 1) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), p, mods, juce::MouseInputSource::defaultPressure,
            juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
            juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &c, &c, now, p, now, clicks, false};
}
const juce::ModifierKeys kLeft{juce::ModifierKeys::leftButtonModifier}, kRight{juce::ModifierKeys::rightButtonModifier};

// Position of a level inside the track of a step.
juce::Point<float> at(const TranceGateSteps& c, int step, float level) {
    const auto t = c.trackBounds(step).reduced(0.0f, 2.0f);
    return {t.getCentreX(), t.getBottom() - level * t.getHeight()};
}
void click(TranceGateSteps& c, juce::Point<float> p, int clicks = 1) {
    c.mouseDown(mouse(c, p, kLeft, clicks));
    c.mouseUp(mouse(c, p, kLeft, clicks));
    if (clicks > 1) c.mouseDoubleClick(mouse(c, p, kLeft, clicks)); // the order JUCE uses
}
void drag(TranceGateSteps& c, std::vector<juce::Point<float>> path) {
    c.mouseDown(mouse(c, path.front(), kLeft));
    for (size_t i = 1; i < path.size(); ++i) c.mouseDrag(mouse(c, path[i], kLeft));
    c.mouseUp(mouse(c, path.back(), kLeft));
}
bool near(float a, float b, float tol = 0.005f) { return std::abs(a - b) <= tol; }

struct Recorder : juce::CachedComponentImage {
    juce::RectangleList<int>& areas;
    bool& all;
    Recorder(juce::RectangleList<int>& a, bool& b) : areas(a), all(b) {}
    void paint(juce::Graphics&) override {}
    bool invalidateAll() override { all = true; return true; }
    bool invalidate(const juce::Rectangle<int>& r) override { areas.add(r); return true; }
    void releaseResources() override {}
};

void snapshot(TranceGateSteps& c, const juce::File& dir, const juce::String& name, float scale) {
    const auto image = c.createComponentSnapshot(c.getLocalBounds(), true, scale);
    const auto file = dir.getChildFile(name);
    file.deleteFile();
    juce::FileOutputStream out(file);
    check(out.openedOk() && juce::PNGImageFormat().writeImageToStream(image, out), "snapshot " + name);
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    TranceGateSteps c;
    c.setSize(640, 190);
    c.setVisible(true);
    Log log;
    log.attach(c);
    const buzzrig::TranceGate::Params defaults;

    // Defaults and layout.
    bool ok = c.getSteps() == 16;
    for (int i = 0; i < 32; ++i) ok = ok && c.getLevel(i) == defaults.level[i];
    check(ok, "defaults of TranceGate::Params, 16 steps");
    for (const int steps : {16, 32}) {
        c.setSteps(steps);
        ok = true;
        for (int i = 0; i < steps; ++i) {
            ok = ok && c.getLocalBounds().toFloat().contains(c.cellBounds(i));
            for (int k = 0; k < i; ++k) ok = ok && ! c.cellBounds(i).intersects(c.cellBounds(k));
        }
        check(ok, "cells inside and not overlapping, " + juce::String(steps));
    }
    check(c.cellBounds(16).getY() > c.cellBounds(0).getBottom(), "32 steps in two rows");
    check(c.cellBounds(4).getX() - c.cellBounds(3).getRight() > c.cellBounds(3).getX() - c.cellBounds(2).getRight() + 3.0f,
          "beats of 4 are separated");
    c.setSteps(16);

    // Click.
    log.clear();
    click(c, at(c, 5, 0.3f));
    check(near(c.getLevel(5), 0.3f) && near(log.last[5], 0.3f) && log.starts[5] == 1 && log.total() == 1 && log.balanced(), "click sets one step");

    // Clamping.
    log.clear();
    click(c, {at(c, 2, 0.5f).x, -50.0f});
    check(c.getLevel(2) == 1.0f && log.balanced(), "clamped to 1");
    click(c, {at(c, 2, 0.5f).x, 500.0f});
    check(c.getLevel(2) == 0.0f && log.balanced(), "clamped to 0");
    c.setLevel(3, 7.0f);
    check(c.getLevel(3) == 1.0f, "setLevel clamps high");
    c.setLevel(3, -1.0f);
    c.setLevel(3, std::numeric_limits<float>::quiet_NaN());
    c.setLevel(99, 0.5f);
    c.setLevel(-1, 0.5f);
    check(c.getLevel(3) == 0.0f, "setLevel clamps low, ignores NaN and bad index");

    // Fast drag from the first to the last step in one event: interpolated, nothing skipped.
    for (int i = 0; i < 32; ++i) c.setLevel(i, 0.5f);
    log.clear();
    drag(c, {at(c, 0, 0.0f), at(c, 15, 1.0f)});
    ok = true;
    float previous = -1.0f;
    for (int i = 0; i < 16; ++i) {
        const float expected = (at(c, i, 0.0f).x - at(c, 0, 0.0f).x) / (at(c, 15, 0.0f).x - at(c, 0, 0.0f).x);
        ok = ok && near(c.getLevel(i), expected) && c.getLevel(i) > previous && log.starts[i] == 1;
        previous = c.getLevel(i);
    }
    check(ok && log.total() == 16 && log.balanced(), "fast drag paints all 16 steps on the line");
    check(c.getLevel(16) == 0.5f, "drag leaves hidden steps alone");

    // Backwards, and revisiting: still one gesture per step.
    log.clear();
    drag(c, {at(c, 9, 0.8f), at(c, 3, 0.8f), at(c, 9, 0.2f), at(c, 3, 0.2f)});
    ok = true;
    for (int i = 3; i <= 9; ++i) ok = ok && log.starts[i] == 1;
    check(ok && log.total() == 7 && log.balanced() && near(c.getLevel(6), 0.2f), "back and forth: one gesture per step");

    // Outside the component sideways.
    log.clear();
    drag(c, {at(c, 14, 0.4f), {2000.0f, at(c, 14, 0.4f).y}});
    check(near(c.getLevel(15), 0.4f) && log.total() == 2 && log.balanced(), "drag past the right edge stops at the last step");

    // Gestures stay open during the drag and end when the component is hidden or the step count changes.
    log.clear();
    c.mouseDown(mouse(c, at(c, 1, 0.6f), kLeft));
    check(log.open[1], "gesture open while the button is down");
    c.setSteps(32);
    check(log.balanced(), "setSteps ends the gesture");
    c.mouseDrag(mouse(c, at(c, 4, 0.9f), kLeft));
    check(log.total() == 1, "no edits after the gesture was ended");
    c.mouseDown(mouse(c, at(c, 1, 0.6f), kLeft));
    c.setVisible(false);
    check(log.balanced(), "hiding ends the gesture");
    c.setVisible(true);

    // 32 steps: second row, and a drag stays in its row.
    log.clear();
    click(c, at(c, 20, 0.7f));
    check(near(c.getLevel(20), 0.7f) && log.starts[20] == 1 && log.total() == 1, "second row");
    log.clear();
    for (int i = 0; i < 32; ++i) c.setLevel(i, 0.5f);
    drag(c, {at(c, 16, 0.9f), {at(c, 31, 0.0f).x, -100.0f}});
    ok = c.getLevel(31) == 1.0f && log.total() == 16 && log.balanced();
    for (int i = 0; i < 16; ++i) ok = ok && c.getLevel(i) == 0.5f && log.starts[16 + i] == 1;
    check(ok, "drag in row 2 stays in row 2");

    // Double click: default.
    c.setSteps(16);
    c.setLevel(10, 0.9f);
    log.clear();
    click(c, at(c, 10, 0.6f));
    click(c, at(c, 10, 0.6f), 2);
    check(c.getLevel(10) == defaults.level[10] && log.last[10] == defaults.level[10] && log.balanced() && log.starts[10] == 2,
          "double click resets (one gesture per click)");

    // Right click.
    c.setLevel(7, 0.33f);
    log.clear();
    c.mouseDown(mouse(c, at(c, 7, 0.9f), kRight));
    c.mouseDrag(mouse(c, at(c, 9, 0.9f), kRight));
    c.mouseUp(mouse(c, at(c, 9, 0.9f), kRight));
    check(log.menu == 7 && log.total() == 0 && c.getLevel(7) == 0.33f, "right click only asks for the menu");

    // Wheel.
    c.setLevel(4, 0.5f);
    log.clear();
    juce::MouseWheelDetails wheel{0.0f, 0.1f, false, false, false};
    c.mouseWheelMove(mouse(c, at(c, 4, 0.1f), {}), wheel);
    check(c.getLevel(4) > 0.5f && c.getLevel(4) < 0.53f && log.starts[4] == 1 && log.balanced(), "wheel up, fine");
    wheel.deltaY = -0.1f;
    c.mouseWheelMove(mouse(c, at(c, 4, 0.1f), {}), wheel);
    check(near(c.getLevel(4), 0.5f, 1.0e-5f) && log.balanced(), "wheel down");
    wheel.isInertial = true;
    c.mouseWheelMove(mouse(c, at(c, 4, 0.1f), {}), wheel);
    check(near(c.getLevel(4), 0.5f, 1.0e-5f), "inertial wheel ignored");

    // Keyboard.
    check(c.getWantsKeyboardFocus(), "focusable");
    click(c, at(c, 0, 0.5f));
    log.clear();
    auto key = [&](int code, int mods = 0) { return c.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); };
    key(juce::KeyPress::leftKey);
    check(c.getSelectedStep() == 15, "left wraps");
    key(juce::KeyPress::rightKey);
    key(juce::KeyPress::rightKey);
    check(c.getSelectedStep() == 1, "right");
    c.setLevel(1, 0.5f);
    key(juce::KeyPress::upKey);
    check(near(c.getLevel(1), 0.55f, 1.0e-5f), "up");
    key(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier);
    check(near(c.getLevel(1), 0.54f, 1.0e-5f) && log.starts[1] == 2 && log.balanced(), "shift down is fine");
    key(juce::KeyPress::deleteKey);
    check(c.getLevel(1) == defaults.level[1] && log.balanced(), "delete resets");
    key(juce::KeyPress::endKey);
    check(c.getSelectedStep() == 15, "end");
    key(juce::KeyPress::homeKey);
    check(c.getSelectedStep() == 0, "home");
    check(! key('a') && ! key(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier), "other keys pass on");

    // Tooltip.
    c.setLevel(2, 0.25f);
    c.mouseMove(mouse(c, at(c, 2, 0.9f), {}));
    check(c.getTooltip() == "Step 3: 25 %", "tooltip: " + c.getTooltip());

    // Switching 16 / 32 keeps levels and selection in range.
    c.setSteps(32);
    key(juce::KeyPress::endKey);
    c.setPlayhead(25);
    c.setSteps(16);
    check(c.getSelectedStep() == 15 && c.getLevel(2) == 0.25f, "32 -> 16");
    c.setPlayhead(20);
    check(c.getPlayhead() == -1, "playhead outside the shown steps");

    // Repaint areas.
    c.setSteps(32);
    c.setPlayhead(-1);
    juce::RectangleList<int> areas;
    bool all = false;
    c.setCachedComponentImage(new Recorder(areas, all));
    auto cellArea = [&](int i) { return c.cellBounds(i).expanded(2.0f).getSmallestIntegerContainer(); };
    auto only = [&](std::initializer_list<int> steps) {
        juce::RectangleList<int> expected;
        for (const int i : steps) expected.add(cellArea(i));
        for (const auto& r : areas) if (! expected.containsRectangle(r)) return false;
        for (const int i : steps) if (! areas.containsRectangle(cellArea(i))) return false;
        return ! all;
    };
    auto forget = [&] { areas.clear(); all = false; };
    forget(); c.setPlayhead(3);
    check(only({3}), "playhead on: its cell only");
    forget(); c.setPlayhead(18);
    check(only({3, 18}), "playhead moved: old and new cell");
    forget(); c.setPlayhead(18);
    check(areas.isEmpty() && ! all, "same playhead: nothing");
    forget(); c.setLevel(6, 0.77f);
    check(only({6}), "level: its cell only");
    forget(); c.setLevel(6, 0.77f);
    check(areas.isEmpty() && ! all, "same level: nothing");
    forget(); c.setActive(false);
    check(all || areas.containsRectangle(c.getLocalBounds()), "setActive repaints all");
    forget(); c.setPlayhead(4);
    check(areas.isEmpty() && ! all, "inactive: playhead does not repaint");
    c.setCachedComponentImage(nullptr);

    if (argc > 1) {
        const juce::File dir = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        dir.createDirectory();
        const float pattern[] = {1, 1, 0.25f, 1, 0, 0.6f, 1, 0.25f, 1, 0.8f, 0.6f, 0.4f, 0.2f, 0.05f, 1, 0.5f};
        for (int i = 0; i < 32; ++i) c.setLevel(i, pattern[i % 16]);
        for (const int steps : {16, 32})
            for (const float scale : {1.0f, 2.0f}) {
                c.setSteps(steps);
                const auto base = "tg-" + juce::String(steps) + "-" + juce::String(juce::roundToInt(scale * 100));
                c.setActive(true);
                c.setPlayhead(steps == 16 ? 5 : 21);
                snapshot(c, dir, base + ".png", scale);
                c.setActive(false);
                snapshot(c, dir, base + "-inactive.png", scale);
            }
    }

    std::printf("%d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
