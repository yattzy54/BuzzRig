// buzzrig_ir_sphere_ui_test — v3 card 11-ir-sphere: the ball alone, without the processor, headless. Mouse, wheel, keys,
// gestures, repaints only on a change, percentages against the core, off look, sizes, paint time.
// Optional argv[1]: folder for the PNGs (1, 2, 3, 4, 6 IRs at 100 / 150 / 200 %, off, FOCUS, frames of a turn).
// Exit code 0 = all PASS.
#include "buzzrig/ui/IrSphereView.h"

#include <iostream>
#include <vector>

using namespace buzzrig;

namespace {
// ---- Tolerances, written down before the first run ----
constexpr float kFollow = 0.15f;   // the point in front follows a 30 px drag: error, part of the way
constexpr int kOffColour = 25;     // off: largest difference of the colour channels of a pixel (grey has 0)

int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}

struct RepaintCount : juce::CachedComponentImage {
    explicit RepaintCount(int& c) : count(c) {}
    void paint(juce::Graphics&) override {}
    bool invalidateAll() override { ++count; return true; }
    bool invalidate(const juce::Rectangle<int>&) override { ++count; return true; }
    void releaseResources() override {}
    int& count;
};

struct Bench : juce::Component {
    IrSphereView view;
    Bench() {
        setSize(560, 340);
        setVisible(true);
        addAndMakeVisible(view);
        view.setBounds(getLocalBounds());
    }
    void paint(juce::Graphics& g) override { g.fillAll(tokens::surface::bgPanel); }
    juce::Image shot(float scale) { return createComponentSnapshot(getLocalBounds(), true, scale); }
};

IrSphereView::Slots slots(int bits) {
    static const char* names[] = {"SM57 cap edge", "e906", "MD421 off axis", "RE20", "U87 room 40 cm", "Ribbon 121 dark take 2"};
    IrSphereView::Slots s;
    for (size_t i = 0; i < s.size(); ++i)
        if ((bits >> i) & 1) s[i] = {names[i], true};
    return s;
}
void save(const juce::File& dir, const juce::String& name, const juce::Image& img) {
    if (dir == juce::File()) return;
    const auto f = dir.getChildFile(name + ".png");
    f.deleteFile();
    juce::FileOutputStream out(f);
    if (!juce::PNGImageFormat().writeImageToStream(img, out)) check(false, "write " + f.getFullPathName());
}
bool same(const juce::Image& a, const juce::Image& b) {
    const juce::Image::BitmapData x(a, juce::Image::BitmapData::readOnly), y(b, juce::Image::BitmapData::readOnly);
    for (int j = 0; j < a.getHeight(); ++j)
        for (int i = 0; i < a.getWidth(); ++i)
            if (x.getPixelColour(i, j) != y.getPixelColour(i, j)) return false;
    return true;
}
juce::MouseEvent mouse(juce::Component& c, juce::Point<float> at, juce::Point<float> down, int mods = juce::ModifierKeys::leftButtonModifier, int clicks = 1) {
    return {juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(mods), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c,
            juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), clicks, at != down};
}
void drag(IrSphereView& v, juce::Point<float> from, juce::Point<float> by, int mods = juce::ModifierKeys::leftButtonModifier) {
    v.mouseDown(mouse(v, from, from, mods));
    for (int i = 1; i <= 10; ++i) v.mouseDrag(mouse(v, from + by * (static_cast<float>(i) / 10.0f), from, mods));
    v.mouseUp(mouse(v, from + by, from, mods));
}
void wheel(IrSphereView& v, float dy, bool reversed = false) {
    juce::MouseWheelDetails w{};
    w.deltaY = dy;
    w.isReversed = reversed;
    v.mouseWheelMove(mouse(v, v.ballCentre(), v.ballCentre(), 0), w);
}
bool near(double a, double b, double tolerance = 1e-6) { return std::abs(a - b) <= tolerance; }
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    juce::File out;
    if (argc > 1) { out = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])); out.createDirectory(); }

    Bench bench;
    auto& v = bench.view;

    // ---- Pictures ----
    v.setPosition({0, 0, 0.5});
    for (const auto& [count, bits] : {std::pair{1, 1}, {2, 3}, {3, 7}, {4, 15}, {5, 31}, {6, 63}, {0, 0}}) {
        v.setSlots(slots(bits));
        for (const int scale : {100, 150, 200}) {
            const auto img = bench.shot(static_cast<float>(scale) / 100.0f);
            save(out, "ir" + juce::String(count) + "-" + juce::String(scale), img);
            if (img.getWidth() != 560 * scale / 100) check(false, "size of the picture");
        }
        // Every playing point lies inside the view, clear of the list.
        bool inside = true;
        for (int i = 0; i < count; ++i) inside = inside && juce::Rectangle<float>(0, 0, v.focusBar().getX(), 340).reduced(8).contains(v.pointOf(i));
        check(inside, "points inside the view, IRs: " + juce::String(count));
    }

    v.setSlots(slots(63));
    v.setPosition({0, 0, 0.5});
    const auto lit = bench.shot(1.0f);
    v.setOn(false);
    const auto dark = bench.shot(1.0f);
    for (const int scale : {100, 150, 200}) save(out, "off-" + juce::String(scale), bench.shot(static_cast<float>(scale) / 100.0f));
    int colour = 0, litColour = 0;
    for (int y = 0; y < dark.getHeight(); ++y)
        for (int x = 0; x < dark.getWidth(); ++x)
            for (const auto& [img, most] : {std::pair<const juce::Image&, int&>{dark, colour}, {lit, litColour}}) {
                const auto p = img.getPixelAt(x, y);
                most = std::max(most, std::max({p.getRed(), p.getGreen(), p.getBlue()}) - std::min({p.getRed(), p.getGreen(), p.getBlue()}));
            }
    check(colour <= kOffColour && litColour > 120, "off: no neon anywhere", "off " + juce::String(colour) + ", on " + juce::String(litColour));
    v.setOn(true);
    for (const int focus : {0, 100}) {
        v.setPosition({20, 25, focus / 100.0});
        save(out, "focus-" + juce::String(focus), bench.shot(2.0f));
    }
    for (int i = 0; i < 12; ++i) {
        v.setPosition({i * 30.0, i * 30.0, 0.7}); // a full turn, over the pole
        save(out, "turn-" + juce::String(i + 1).paddedLeft('0', 2), bench.shot(1.0f));
    }

    // ---- Percentages are those of the core ----
    v.setSlots(slots(0b101101));
    v.setPosition({33, -47, 0.8});
    check(v.weights() == IrSphere::weights({true, false, true, true, false, true}, 33, -47, 0.8), "weights are those of the core");
    check(v.getDescription().contains("A " + IrSphereView::percent(v.weights()[0])) && !v.getDescription().contains(" B "), "screen reader text", v.getDescription());

    // ---- Repaints ----
    int repaints = 0;
    v.setCachedComponentImage(new RepaintCount(repaints));
    repaints = 0; // JUCE itself repaints when the counter is put in
    const auto before = v.position();
    v.setPosition(before);
    v.setPosition({before.rotation + 360, before.tilt, before.focus});
    v.setSlots(slots(0b101101));
    v.setOn(true);
    check(repaints == 0, "no repaint without a change", juce::String(repaints));
    v.setPosition({34, -47, 0.8});
    v.setSlots(slots(63));
    v.setOn(false);
    v.setOn(true);
    check(repaints == 4, "a change repaints", juce::String(repaints));
    v.setCachedComponentImage(nullptr);

    // ---- Mouse ----
    std::vector<bool> gestures;
    int changes = 0, outside = 0;
    v.onGesture = [&](bool on) { gestures.push_back(on); };
    v.onChange = [&](const IrSphereView::Position&) { ++changes; if (gestures.empty() || !gestures.back()) ++outside; };
    const auto reset = [&](IrSphereView::Position p) { v.setPosition(p); gestures.clear(); changes = 0; };
    const std::vector<bool> oneGesture{true, false};

    v.setSlots(slots(1)); // stands exactly in front
    for (const auto by : {juce::Point<float>(30, 0), {-30, 0}, {0, 30}, {0, -30}}) {
        reset({0, 0, 0.5});
        const auto from = v.pointOf(0);
        drag(v, from, by);
        const auto off = (v.pointOf(0) - from - by).getDistanceFromOrigin() / 30.0f;
        check(off <= kFollow && gestures == oneGesture && changes == 10, "the point follows the pointer, " + by.toString(), "error " + juce::String(off, 3));
    }
    // Upside down (tilt 180 shows the back of the ball): a place now in front still follows to the right.
    reset({180, 180, 0.5});
    {
        const auto from = v.pointOf(0);
        drag(v, from, {30, 0});
        check(v.pointOf(0).x - from.x > 25.0f, "upside down the point still follows", juce::String(v.pointOf(0).x - from.x, 1));
    }
    reset({0, 0, 0.5});
    drag(v, v.ballCentre(), {40, 0}, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    const double fine = v.position().rotation;
    reset({0, 0, 0.5});
    drag(v, v.ballCentre(), {40, 0});
    check(near(v.position().rotation, fine * 4, 0.01), "Shift: four times finer", juce::String(fine, 2) + " / " + juce::String(v.position().rotation, 2));
    reset({0, 0, 0.5});
    drag(v, v.ballCentre(), {40, 0}, juce::ModifierKeys::rightButtonModifier);
    check(changes == 0, "the right button does not turn the ball");
    drag(v, {4, 4}, {40, 0});
    check(changes == 0 && gestures.empty(), "a drag beside the ball does nothing");
    v.mouseDown(mouse(v, v.ballCentre(), v.ballCentre()));
    v.mouseUp(mouse(v, v.ballCentre(), v.ballCentre()));
    check(changes == 0 && gestures.empty(), "a click alone changes nothing");
    reset({0, 0, 0.5});
    drag(v, v.ballCentre(), {static_cast<float>(4 * juce::MathConstants<double>::twoPi) * v.ballRadius(), 0});
    check(near(std::remainder(v.position().rotation, 360.0), 0, 0.1) && std::abs(v.position().rotation) <= 180, "four full turns stay in range", juce::String(v.position().rotation, 3));

    reset({50, 60, 0.9});
    v.mouseDoubleClick(mouse(v, v.ballCentre(), v.ballCentre(), juce::ModifierKeys::leftButtonModifier, 2));
    check(v.position() == IrSphereView::Position{0, 0, 0.5} && gestures == oneGesture, "a double click goes back, one gesture");

    reset({0, 0, 0.5});
    wheel(v, 0.1f);
    check(near(v.position().focus, 0.54) && gestures == oneGesture && near(v.position().rotation, 0), "the wheel changes FOCUS alone", juce::String(v.position().focus, 3));
    wheel(v, 0.1f, true);
    check(near(v.position().focus, 0.5), "reversed wheel");
    reset({0, 0, 1.0});
    wheel(v, 5.0f);
    check(changes == 0 && gestures.empty(), "FOCUS stops at 100 %");
    reset({0, 0, 0.5});
    const auto bar = v.focusBar();
    drag(v, {bar.getX() + bar.getWidth() * 0.5f, bar.getCentreY()}, {bar.getWidth() * 0.25f, 0});
    check(near(v.position().focus, 0.75, 0.001) && gestures == oneGesture, "a drag on the FOCUS bar", juce::String(v.position().focus, 3));

    // ---- Keys ----
    const auto key = [&](int code, int mods = 0, juce::juce_wchar text = 0) { return v.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), text)); };
    reset({0, 0, 0.5});
    check(key(juce::KeyPress::rightKey) && key(juce::KeyPress::rightKey) && key(juce::KeyPress::leftKey) && key(juce::KeyPress::downKey)
              && key(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier) && near(v.position().rotation, 5) && near(v.position().tilt, 4),
          "arrows turn, Shift finer", juce::String(v.position().rotation) + " / " + juce::String(v.position().tilt));
    check(key('+', 0, '+') && key('+', 0, '+') && key('-', 0, '-') && near(v.position().focus, 0.55), "+ and - change FOCUS", juce::String(v.position().focus));
    check(key(juce::KeyPress::homeKey) && v.position() == IrSphereView::Position{0, 0, 0.5}, "Home goes back");
    check(!key(juce::KeyPress::spaceKey) && !key('s', juce::ModifierKeys::commandModifier, 's') && !key(juce::KeyPress::leftKey, juce::ModifierKeys::commandModifier),
          "other keys go on to the host");
    check(outside == 0 && gestures.size() % 2 == 0, "every change lies inside a gesture");
    v.setEnabled(false);
    changes = 0;
    drag(v, v.ballCentre(), {40, 0});
    wheel(v, 0.1f);
    key(juce::KeyPress::rightKey);
    check(changes == 0, "disabled: no reaction");
    v.setEnabled(true);

    // ---- Unsound values, sizes, names ----
    v.setSlots(slots(63));
    v.setPosition({std::nan(""), std::numeric_limits<double>::infinity(), std::nan("")});
    check(v.position() == IrSphereView::Position{0, 0, 0}, "NaN and Inf become 0");
    v.setPosition({0, 0, 0.5});
    auto odd = slots(63);
    odd[0].name = juce::String::repeatedString("W", 300);
    odd[1].name = juce::String::fromUTF8("Кабинет 4×12 дубль 3");
    odd[2].name = {};
    odd[3].plays = false;
    v.setSlots(odd);
    save(out, "names", bench.shot(2.0f));
    for (const auto size : {juce::Point<int>(IrSphereView::kMinWidth, IrSphereView::kMinHeight), {900, 500}, {1, 1}, {0, 0}}) {
        bench.setSize(size.x, size.y);
        v.setSize(size.x, size.y);
        if (size.x > 1) save(out, "size-" + juce::String(size.x), bench.shot(2.0f));
        else { juce::Image img(juce::Image::ARGB, 4, 4, true); juce::Graphics g(img); v.paint(g); }
    }
    check(true, "tiny and large sizes paint without a crash");
    bench.setSize(560, 340);
    v.setBounds(bench.getLocalBounds());
    v.setSlots(slots(63));
    check(same(bench.shot(1.0f), lit), "the same values give the same picture");

    // ---- Paint time, for the report only ----
    for (const float scale : {1.0f, 2.0f, 4.0f}) {
        std::vector<double> ms;
        for (int i = 0; i < 40; ++i) {
            v.setPosition({i * 9.0, i * 4.0, 0.5});
            const double t = juce::Time::getMillisecondCounterHiRes();
            bench.shot(scale);
            ms.push_back(juce::Time::getMillisecondCounterHiRes() - t);
        }
        std::sort(ms.begin(), ms.end());
        std::cout << "INFO  whole view at " << scale << "x: median " << ms[20] << " ms, slowest " << ms.back() << " ms\n";
    }
    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
