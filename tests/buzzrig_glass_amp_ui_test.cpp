// buzzrig_glass_amp_ui_test — v3 card 16-amp-glass: the Glass Core amp page alone, without the processor, headless.
// Four amps on and off at 100 / 150 / 200 % (1x and Retina), text that must not be cut, the area a turning knob repaints,
// hover / drag / focus, clicks on the selector, pictures in memory, embedded fonts, numbers against geometry.json.
// Optional argv[1]: folder for the PNGs. Exit code 0 = all PASS.
#include "buzzrig/ui/GlassAmp.h"
#include "buzzrig/ui/GlassAmpSelector.h"

#include <iostream>
#include <memory>
#include <vector>

using namespace buzzrig;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
bool near(double a, double b, double tolerance = 0.011) { return std::abs(a - b) <= tolerance; }

struct TestKnob : GlassKnob {
    using GlassKnob::GlassKnob;
    PointerState state;
    PointerState pointerState() const override { return state; }
};
struct TestBright : GlassBrightSwitch {
    bool focus = false;
    bool showsFocus() const override { return focus; }
};

// Records what the children ask to repaint.
struct RepaintLog : juce::CachedComponentImage {
    explicit RepaintLog(juce::RectangleList<int>& l) : list(l) {}
    void paint(juce::Graphics&) override {}
    bool invalidateAll() override { list.add({0, 0, 1140, 780}); return true; }
    bool invalidate(const juce::Rectangle<int>& r) override { list.add(r); return true; }
    void releaseResources() override {}
    juce::RectangleList<int>& list;
};

// The part of the window the components cover, as step B will place them.
struct Bench : juce::Component {
    GlassAmpPage page;
    juce::Component controls; // stands for the page of the editor
    std::vector<std::unique_ptr<TestKnob>> knobs;
    TestBright bright;
    GlassAmpSelector selector;

    Bench() {
        setSize(1140, 780);
        setVisible(true); // an invisible component does not pass on repaints
        addAndMakeVisible(page);
        page.setBounds(GlassAmpPage::bounds());
        addAndMakeVisible(controls);
        controls.setBounds(0, glass::kStageY, 1140, 524);
        static constexpr double values[] = {6.2, 5.2, 5.5, 6.2, 5.5, 5.8, 5.5, 0.0}; // those of the mock-up
        for (int i = 0; i < glass::kKnobs; ++i) {
            auto k = std::make_unique<TestKnob>(i);
            const bool out = i == glass::kKnobs - 1;
            k->setRange(out ? -60.0 : 0.0, out ? 12.0 : 10.0, 0.0);
            if (out) k->setSkewFactor(3.8018);
            k->formatValue = [out](double v) { return juce::String(v, 1) + (out ? " dB" : ""); };
            k->setValue(values[i], juce::dontSendNotification);
            controls.addAndMakeVisible(*k);
            k->setBounds(GlassKnob::boundsInPage(i));
            knobs.push_back(std::move(k));
        }
        controls.addAndMakeVisible(bright);
        bright.setBounds(GlassBrightSwitch::boundsInPage());
        bright.setToggleState(true, juce::dontSendNotification);
        addAndMakeVisible(selector);
        selector.setBounds(GlassAmpSelector::bounds());
        page.onLook = [this](int amp, float on) {
            for (auto& k : knobs) k->setLook(amp, on);
            bright.setLook(amp, on);
            bright.setVisible(amp == 0);
        };
    }
    void show(int amp, bool on) {
        page.setAmp(amp);
        page.setOn(on, false);
        selector.setState(amp, amp, true);
    }
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff0d0f12)); }
    juce::Image shot(float scale) { return createComponentSnapshot(getLocalBounds(), true, scale); }
};

struct Diff { int pixels = 0, largest = 0; juce::Rectangle<int> area; };
Diff compare(const juce::Image& a, const juce::Image& b) {
    Diff d;
    const juce::Image::BitmapData x(a, juce::Image::BitmapData::readOnly), y(b, juce::Image::BitmapData::readOnly);
    for (int j = 0; j < a.getHeight(); ++j)
        for (int i = 0; i < a.getWidth(); ++i) {
            const auto p = x.getPixelColour(i, j), q = y.getPixelColour(i, j);
            const int m = std::max({std::abs(p.getRed() - q.getRed()), std::abs(p.getGreen() - q.getGreen()), std::abs(p.getBlue() - q.getBlue()),
                                    std::abs(p.getAlpha() - q.getAlpha())});
            if (m == 0) continue;
            d.largest = std::max(d.largest, m);
            d.area = d.pixels++ == 0 ? juce::Rectangle<int>(i, j, 1, 1) : d.area.getUnion({i, j, 1, 1});
        }
    return d;
}
void save(const juce::File& dir, const juce::String& name, const juce::Image& img) {
    if (dir == juce::File()) return;
    const auto f = dir.getChildFile(name + ".png");
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}
// Ink of a component outside its own bounds, painted without a clip: such ink would be cut on the screen.
Diff inkOutside(juce::Component& c) {
    const int margin = 30, s = 2;
    juce::Image img(juce::Image::ARGB, (c.getWidth() + 2 * margin) * s, (c.getHeight() + 2 * margin) * s, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(static_cast<float>(s)));
        g.setOrigin(margin, margin);
        c.paint(g);
    }
    img.clear({margin * s, margin * s, c.getWidth() * s, c.getHeight() * s});
    return compare(img, juce::Image(juce::Image::ARGB, img.getWidth(), img.getHeight(), true));
}
juce::MouseEvent mouseAt(juce::Component& c, juce::Point<int> p) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &c, &c, now, p.toFloat(), now, 1, false};
}

void checkGeometry() {
    const auto geo = juce::JSON::parse(juce::File(GLASS_GEOMETRY));
    const auto at = [&](const juce::String& path) {
        juce::var v = geo;
        for (const auto& key : juce::StringArray::fromTokens(path, ".", "")) v = key.containsOnly("0123456789") ? v[key.getIntValue()] : v[juce::Identifier(key)];
        return v;
    };
    int count = 0;
    juce::StringArray bad;
    const auto same = [&](const juce::String& path, double value) {
        ++count;
        if (at(path).isVoid() || ! near(static_cast<double>(at(path)), value)) bad.add(path + " " + at(path).toString() + " / " + juce::String(value, 3));
    };
    const auto colour = [&](const juce::String& path, juce::uint32 value) {
        ++count;
        if (at(path).toString() != "#" + juce::Colour(value).toDisplayString(false).toLowerCase()) bad.add(path);
    };
    using namespace glass;
    same("stage.y", kStageY); same("stage.w", kStageW); same("stage.h", kStageH);
    same("knobs.angleFromDeg", juce::radiansToDegrees(kAngleFrom) - 360.0); same("knobs.angleToDeg", juce::radiansToDegrees(kAngleTo) - 360.0);
    same("knobs.hit.dx", kHitX); same("knobs.hit.y", kHitY); same("knobs.hit.w", kHitW); same("knobs.hit.h", kHitH);
    for (int i = 0; i < kKnobs; ++i) {
        const juce::String n(i);
        same("knobs.centres." + n + ".0", kKnobX + kKnobStep * static_cast<float>(i));
        same("knobs.arcCentres." + n + ".0", GlassAmpPage::arcCentre(i).x); same("knobs.arcCentres." + n + ".1", GlassAmpPage::arcCentre(i).y);
        same("knobs.pointerCentres." + n + ".0", kPointerX + kPointerStep * static_cast<float>(i)); same("knobs.pointerCentres." + n + ".1", kPointerY);
        if (at("knobs.order." + n).toString() != kKnobName[static_cast<size_t>(i)]) bad.add("knobs.order." + n);
    }
    const auto rect = [&](const juce::String& path, juce::Rectangle<int> r) {
        same(path + ".x", r.getX()); same(path + ".y", r.getY()); same(path + ".w", r.getWidth()); same(path + ".h", r.getHeight());
    };
    rect("knobs.strip", kKnobStrip); rect("power.layer", kLampLayer); rect("namBar.rect", kNamBar);
    rect("bright.hit", GlassBrightSwitch::boundsInPage().translated(0, kStageY));
    same("scale.marks", kMarks); same("scale.majorEvery", kMajorEvery); same("scale.r0", kMarkR0); same("scale.r1", kMarkR1);
    same("scale.r1Major", kMarkR1Major); same("scale.width", kMarkW); colour("scale.offColour", kMarkOff);
    for (int i = 0; i < 5; ++i) for (int j = 0; j < 2; ++j) same("scale.glow." + juce::String(i) + "." + juce::String(j), kMarkGlow[i][j]);
    for (int i = 0; i < 6; ++i) for (int j = 0; j < 2; ++j) same("badge.glow." + juce::String(i) + "." + juce::String(j), kBadgeGlow[i][j]);
    same("arc.r", kArcR); same("arc.width", kArcW); same("arc.glowWidth", kArcGlowW); same("arc.glowAlpha", kArcGlowAlpha); same("arc.offAlpha", kArcOffAlpha);
    same("pointer.r0", kPointerR0); same("pointer.r1", kPointerR1); same("pointer.width", kPointerW); same("pointer.glowWidth", kPointerGlowW);
    same("pointer.glowAlpha", kPointerGlowAlpha); colour("pointer.colour", kPointerOn); colour("pointer.offColour", kPointerOff);
    same("hover.r", kHoverR); same("hover.fillAlpha", kHoverFill); same("hover.width", kHoverW);
    same("label.y", kLabelY); same("label.size", kLabelSize); same("label.tracking", kLabelTracking); same("label.offAlpha", kTextOffAlpha);
    colour("label.colour", kLabelColour); colour("value.colour", kLabelColour);
    same("value.y", kValueY); same("value.size", kValueSize); same("value.chip.y", kChipY); same("value.chip.h", kChipH); same("value.chip.w", kChipW);
    same("value.chip.wOutput", kChipWOutput); same("value.chip.r", kChipR);
    same("input.label.x", kInputX); same("input.label.size", kSmallLabelSize); same("power.label.x", kPowerX);
    same("badge.text.x", kBadgeX); same("badge.text.y", kBadgeY); same("badge.text.size", kBadgeSize); same("badge.text.tracking", kBadgeTracking);
    colour("badge.offColour", kBadgeOff); colour("badge.offEdge", kBadgeOffEdge);
    same("cabinetText.x", kCabinetX); same("cabinetText.y", kCabinetY); same("cabinetText.size", kCabinetSize);
    for (int i = 0; i < kAmps; ++i) {
        const auto p = "amps." + juce::String(i) + ".";
        const auto& amp = kAmp[static_cast<size_t>(i)];
        colour(p + "neon", amp.neon); colour(p + "text", amp.text); colour(p + "scale", amp.scale);
        if (at(p + "id").toString() != amp.id || at(p + "name").toString() != amp.name) bad.add(p + "name");
        if (at(p + "glyph").toString().removeCharacters(" ") != juce::String(amp.glyph).removeCharacters(" ")) bad.add(p + "glyph");
        same("selector.slotX", GlassAmpSelector::bounds().getX() + 112 + GlassAmpSelector::slotArea(0).getX()); // R63: seven types, the row moved left
        same("selector.slotStep", GlassAmpSelector::slotArea(1).getX() - GlassAmpSelector::slotArea(0).getX());
    }
    same("amps.3.gradient.x0", kGradX0); same("amps.3.gradient.x1", kGradX1);
    same("selector.panel.y", GlassAmpSelector::bounds().getY()); same("selector.panel.h", GlassAmpSelector::bounds().getHeight());
    check(bad.isEmpty(), "the numbers are those of geometry.json", juce::String(count) + " numbers" + (bad.isEmpty() ? "" : ", wrong: " + bad.joinIntoString("; ")));
}

void checkFonts() {
    using namespace tokens::typography;
    juce::StringArray names;
    for (auto f : {Face::displayPlain, Face::displayBold, Face::monoPlain, Face::monoBold}) names.add(typeface(f)->getName() + " " + typeface(f)->getStyle());
    check(names[0].startsWith("Barlow Condensed") && names[1].startsWith("Barlow Condensed") && names[2].startsWith("JetBrains Mono")
              && names[3].startsWith("JetBrains Mono"), "the four faces are the embedded ones", names.joinIntoString(", "));
    check(names[0].contains("Medium") && names[1].containsIgnoreCase("Semi") && names[2].endsWith("Regular") && names[3].endsWith("Bold"), "with the wanted weights");
    const auto w = [](const juce::Font& f, const char* s) { return static_cast<double>(juce::GlyphArrangement::getStringWidth(f, s)); };
    check(near(w(monoFont(13.2f), "0"), 6.0) && near(w(monoFont(13.2f, true), "iiiii"), 30.0), "mono: 0.6 em per character in both weights");
    // Ink of the same text: Thin (the lowest weight of the variable file) would be far below Regular.
    const auto ink = [](const juce::Font& f) {
        juce::Image img(juce::Image::ARGB, 400, 60, true);
        { juce::Graphics g(img); g.setColour(juce::Colours::white); g.setFont(f); g.drawText("HHHHHHHH", img.getBounds(), juce::Justification::centred); }
        const juce::Image::BitmapData d(img, juce::Image::BitmapData::readOnly);
        double sum = 0;
        for (int y = 0; y < 60; ++y) for (int x = 0; x < 400; ++x) sum += d.getPixelColour(x, y).getFloatAlpha();
        return sum;
    };
    const double ratio = ink(monoFont(50.0f)) / ink(monoFont(50.0f, true));
    check(ratio > 0.55 && ratio < 0.85, "the plain mono face is Regular, lighter than Bold and not Thin", "ink " + juce::String(ratio, 2) + " of Bold");
}
} // namespace

int main(int argc, char** argv) {
    // A host closes the last window of the plug-in and opens another: the fonts end with JUCE and are loaded again.
    {
        juce::Array<juce::Image> pictures;
        for (int i = 0; i < 3; ++i) {
            juce::ScopedJuceInitialiser_GUI gui; // its end is the shutdown of JUCE
            juce::Image img(juce::Image::ARGB, 200, 40, true, juce::SoftwareImageType());
            {
                juce::Graphics g(img);
                glass::Text{100.0f, 30.0f, 20.0f, 1.0f}.draw(g, "RHYTHM", juce::Colours::white);
            }
            pictures.add(img);
        }
        check(compare(pictures[0], pictures[1]).pixels == 0 && compare(pictures[0], pictures[2]).pixels == 0
                  && compare(pictures[0], juce::Image(juce::Image::ARGB, 200, 40, true, juce::SoftwareImageType())).pixels > 100,
              "fonts work again after JUCE was shut down and started");
    }

    juce::ScopedJuceInitialiser_GUI init;
    juce::File out;
    if (argc > 1) { out = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])); out.createDirectory(); }

    checkGeometry();
    checkFonts();

    Bench bench;
    // ---- pictures ----
    const size_t pair = 2u * 2280u * 1176u * 4u;
    std::vector<juce::Image> normal;
    for (int amp = 0; amp < glass::kAmps; ++amp)
        for (bool on : {true, false}) {
            const auto name = juce::String(glass::kAmp[static_cast<size_t>(amp)].id) + (on ? "-on" : "-off");
            for (float scale : {1.0f, 1.5f, 2.0f, 3.0f, 4.0f}) { // 100, 150, 200 % on a 1x screen; 100, 150, 200 % on Retina are 2, 3, 4
                bench.show(amp, on);
                const auto img = bench.shot(scale);
                save(out, name + "-" + juce::String(scale, 1) + "x", img);
                if (scale == 2.0f) normal.push_back(img);
                const auto lamp = img.getPixelAt(juce::roundToInt(1012.0f * scale), juce::roundToInt(500.0f * scale));
                if (! (img.getWidth() == juce::roundToInt(1140.0f * scale) && (lamp.getBrightness() > 0.8f) == on))
                    check(false, name + " at " + juce::String(scale, 1), "lamp " + lamp.toString());
            }
        }
    bool distinct = true;
    for (size_t i = 0; i < normal.size(); ++i)
        for (size_t j = i + 1; j < normal.size(); ++j) distinct = distinct && compare(normal[i], normal[j]).pixels > 100000;
    check(normal.size() == 8 && distinct, "four amps, on and off, 5 scales: all pictures there and different");
    bench.show(0, true); bench.shot(2.0f); bench.show(0, false); bench.shot(2.0f);
    check(bench.page.pictureBytes() == pair, "in memory: two pictures of the shown amp", juce::String(static_cast<double>(bench.page.pictureBytes()) / 1.0e6, 1) + " MB");
    bench.show(1, true); bench.shot(2.0f);
    check(bench.page.pictureBytes() == pair / 2, "another amp releases them", juce::String(static_cast<double>(bench.page.pictureBytes()) / 1.0e6, 1) + " MB");
    bench.shot(4.0f);
    check(bench.page.pictureBytes() == pair / 2, "200 % on Retina needs no larger picture");

    // ---- text ----
    juce::StringArray cut;
    const auto fits = [&](const juce::String& s, glass::Text t, float room) {
        if (t.width(s) > room) cut.add(s + " " + juce::String(t.width(s), 1) + " > " + juce::String(room, 1));
    };
    for (const auto* n : glass::kKnobName) fits(n, {0, 0, glass::kLabelSize, glass::kLabelTracking}, 84.0f);
    fits("BRIGHT", {0, 0, glass::kLabelSize, glass::kLabelTracking}, 42.0f);
    for (const auto& a : glass::kAmp) {
        fits(a.name, {0, 0, 12.5f, 0.6f}, 68.0f);
        fits(a.name, {0, 0, glass::kBadgeSize, glass::kBadgeTracking}, 98.0f); // between the rivets of the plate
    }
    fits("10.0", {0, 0, glass::kValueSize, 0, true}, glass::kChipW - 2.0f);
    fits("-60.0 dB", {0, 0, glass::kValueSize, 0, true}, glass::kChipWOutput);
    check(cut.isEmpty(), "every text fits its place", cut.joinIntoString("; "));
    cut.clear();
    for (auto& k : bench.knobs) {
        k->state = {true, true, true};
        for (double v : {k->getMinimum(), k->getMaximum()}) {
            k->setValue(v, juce::dontSendNotification);
            if (const auto d = inkOutside(*k); d.pixels > 0) cut.add(k->getTitle() + " " + d.area.toString());
        }
        k->state = {};
    }
    bench.bright.focus = true;
    for (bool up : {true, false}) {
        bench.bright.setToggleState(up, juce::dontSendNotification);
        if (const auto d = inkOutside(bench.bright); d.pixels > 0) cut.add("BRIGHT " + d.area.toString());
    }
    bench.bright.focus = false;
    check(cut.isEmpty(), "knobs and BRIGHT draw nothing outside their bounds, in any state", cut.joinIntoString("; "));

    // ---- repaint ----
    juce::RectangleList<int> log;
    bench.show(3, true);
    bench.setCachedComponentImage(new RepaintLog(log)); // owned by the component
    juce::StringArray wrong;
    for (int i = 0; i < glass::kKnobs; ++i) {
        log.clear();
        bench.knobs[static_cast<size_t>(i)]->setValue(i == 7 ? -3.0 : 2.5, juce::sendNotificationSync);
        const auto expected = GlassKnob::boundsInPage(i).translated(0, glass::kStageY);
        if (log.getBounds() != expected) wrong.add(juce::String(i) + ": " + log.getBounds().toString());
    }
    check(wrong.isEmpty(), "a turning knob repaints 88 x 124 px, its own area only", wrong.joinIntoString("; "));
    log.clear();
    bench.knobs[0]->setValue(2.5, juce::sendNotificationSync);
    bench.page.setAmp(3); bench.page.setOn(true); bench.selector.setState(3, 3, true);
    check(log.isEmpty(), "the same values repaint nothing");
    bench.selector.setState(3, 1, true);
    check(log.getBounds() == GlassAmpSelector::bounds(), "the selector repaints itself only", log.getBounds().toString());
    bench.setCachedComponentImage(nullptr);

    // Old frame + the area of the knob = a full new frame: nothing outside that area depends on the value.
    for (float scale : {1.0f, 1.5f, 2.0f}) {
        const auto before = bench.shot(scale);
        bench.knobs[2]->setValue(9.0, juce::sendNotificationSync);
        const auto after = bench.shot(scale);
        const auto d = compare(before, after);
        const auto area = (GlassKnob::boundsInPage(2).translated(0, glass::kStageY).toFloat() * scale).getSmallestIntegerContainer();
        check(d.pixels > 0 && area.contains(d.area), "only the area of the knob differs at " + juce::String(scale, 1), d.area.toString() + " in " + area.toString());
        bench.knobs[2]->setValue(2.5, juce::sendNotificationSync);
    }

    // ---- hover, drag, focus ----
    bench.show(0, true);
    const auto plain = bench.shot(2.0f);
    for (const juce::String n : {"hover", "drag", "focus"}) {
        auto& k = *bench.knobs[1];
        k.state = {n == "hover", n == "drag", n == "focus"};
        const auto img = bench.shot(2.0f);
        const auto d = compare(plain, img);
        check(d.pixels > 1000 && (GlassKnob::boundsInPage(1).translated(0, glass::kStageY) * 2).contains(d.area), n + " marks the knob", d.area.toString());
        save(out, "state-" + n, img);
        k.state = {};
    }
    bench.bright.focus = true;
    check(compare(plain, bench.shot(2.0f)).pixels > 100, "focus marks BRIGHT");
    bench.bright.focus = false;
    bench.bright.setState(juce::Button::buttonOver);
    check(compare(plain, bench.shot(2.0f)).pixels > 100, "hover marks BRIGHT");
    bench.bright.setState(juce::Button::buttonNormal);
    bench.bright.setToggleState(true, juce::dontSendNotification);
    const auto up = bench.shot(2.0f);
    bench.bright.setToggleState(false, juce::dontSendNotification);
    check(compare(up, bench.shot(2.0f)).pixels > 100, "BRIGHT shows its two positions");

    // ---- selector ----
    juce::String calls;
    bench.selector.onSelectAmp = [&](int i) { calls << "a" << i; };
    bench.selector.onSelectCab = [&](int i) { calls << "c" << i; };
    bench.selector.onToggleLink = [&] { calls << "L"; };
    for (int i = 0; i < glass::kAmps; ++i) {
        bench.selector.mouseDown(mouseAt(bench.selector, GlassAmpSelector::ampArea(i).getCentre()));
        bench.selector.mouseDown(mouseAt(bench.selector, GlassAmpSelector::cabArea(i).getCentre()));
    }
    bench.selector.mouseDown(mouseAt(bench.selector, {20, 30}));
    check(calls == "a0c0a1c1a2c2a3c3L", "clicks: head = amp, cabinet = cab, chain = link", calls);
    juce::StringArray order;
    for (int x = 0; x < GlassAmpSelector::bounds().getWidth(); ++x)
        for (int i = 0; i < glass::kAmps; ++i)
            if (GlassAmpSelector::slotArea(i).getX() == x) order.add(glass::kAmp[static_cast<size_t>(i)].name);
    check(order.joinIntoString(" ") == "CLEAN RHYTHM BUZZ LEAD", "the amps from left to right (R39)", order.joinIntoString(" "));
    juce::String low; // 16-ui-verify: the dashed cell of a planned type ran into the name written under it
    for (int i = 0; i < GlassAmpSelector::kPlanned; ++i)
        if (GlassAmpSelector::plannedArea(i).getBottom() > 49) // the drawn box of a cabinet is 29..49, the name stands under it
            low << i << ":" << GlassAmpSelector::plannedArea(i).getBottom() << " ";
    check(low.isEmpty(), "a planned cell ends where the cabinets end, clear of the names", low);
    bench.selector.mouseMove(mouseAt(bench.selector, GlassAmpSelector::ampArea(2).getCentre()));
    check(bench.selector.tipArea().contains(GlassAmpSelector::slotArea(0)) && bench.selector.tipArea().contains(GlassAmpSelector::slotArea(2))
          && bench.selector.tipArea().contains(GlassAmpSelector::slotArea(3)), "the tip keeps clear of all four places");
    bench.selector.mouseExit(mouseAt(bench.selector, {-1, -1}));
    const auto rest = bench.shot(2.0f);
    bench.selector.mouseMove(mouseAt(bench.selector, GlassAmpSelector::ampArea(2).getCentre()));
    check(compare(rest, bench.shot(2.0f)).pixels > 50 && bench.selector.getTooltip() == tips::forParam("ampChannel"), "hover marks a head and has the tip of the amp");
    bench.selector.mouseMove(mouseAt(bench.selector, GlassAmpSelector::cabArea(2).getCentre()));
    check(bench.selector.getTooltip() == tips::forControl("rigCab"), "the cabinet has its own tip");
    bench.selector.mouseExit(mouseAt(bench.selector, {-1, -1}));
    check(compare(rest, bench.shot(2.0f)).pixels == 0, "leaving clears the mark");
    bench.selector.setState(1, 3, false);
    save(out, "selector-amp1-cab3-unlinked", bench.shot(2.0f));

    // ---- the small head for CAB ----
    {
        const juce::Rectangle<float> area(12.0f, 4.0f, 526.0f, 150.6f);
        const auto place = GlassAmpHead::placeIn(area);
        const auto from = GlassAmpHead::outlineBounds();
        check(area.expanded(0.01f).contains(place) && near(place.getWidth() / place.getHeight(), from.getWidth() / from.getHeight()),
              "the small head fits its place without distortion", place.toString());
        juce::String wrong;
        std::vector<juce::Image> pictures;
        for (float scale : {1.0f, 1.5f, 2.0f, 4.0f}) {
            GlassAmpHead head;
            for (int amp = 0; amp < glass::kAmps; ++amp)
                for (bool on : {true, false}) {
                    juce::Image img(juce::Image::ARGB, juce::roundToInt(550 * scale), juce::roundToInt(160 * scale), true);
                    {
                        juce::Graphics g(img);
                        g.addTransform(juce::AffineTransform::scale(scale));
                        head.draw(g, area, amp, on);
                    }
                    const auto alpha = [&](juce::Point<float> p) { return img.getPixelAt(juce::roundToInt(p.x * scale), juce::roundToInt(p.y * scale)).getAlpha(); };
                    for (auto p : {place.getTopLeft(), place.getTopRight().translated(-1.0f, 0.0f), place.getBottomLeft().translated(0.0f, -1.0f),
                                   place.getBottomRight().translated(-1.0f, -1.0f), place.getBottomLeft().translated(place.getWidth() * 0.5f, -1.0f)})
                        if (alpha(p) != 0) wrong << " page behind the head at " << scale;
                    if (alpha(place.getCentre()) != 255) wrong << " empty";
                    if (head.pictureBytes() > static_cast<size_t>((place.getWidth() * scale + 1) * (place.getHeight() * scale + 1) * 4)) wrong << " too large";
                    save(out, "cab-head-" + juce::String(glass::kAmp[static_cast<size_t>(amp)].id) + (on ? "-on-" : "-off-") + juce::String(scale, 1) + "x", img);
                    if (scale == 2.0f) pictures.push_back(img);
                }
            if (scale == 2.0f) std::cout << "INFO  head on CAB at 200 %: " << head.pictureBytes() / 1024 << " KB\n";
        }
        for (size_t i = 0; i < pictures.size(); ++i)
            for (size_t j = 0; j < i; ++j)
                if (compare(pictures[i], pictures[j]).pixels < 500) wrong << " " << static_cast<int>(i) << "=" << static_cast<int>(j);
        check(wrong.isEmpty(), "the head alone: clear around the outline, four amps, on and off differ, only the small picture is kept", wrong);
    }

    // ---- times, for the report only ----
    const auto ms = [](auto&& f, int n) {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < n; ++i) f();
        return (juce::Time::getMillisecondCounterHiRes() - t0) / n;
    };
    for (float scale : {1.0f, 2.0f, 4.0f}) {
        juce::Image screen(juce::Image::ARGB, juce::roundToInt(1140 * scale), juce::roundToInt(780 * scale), true);
        const auto draw = [&](juce::Rectangle<int> clip) {
            juce::Graphics g(screen);
            g.addTransform(juce::AffineTransform::scale(scale));
            g.reduceClipRegion(clip);
            bench.paintEntireComponent(g, true);
        };
        bench.show(2, true); bench.show(3, true);
        const double first = ms([&] { draw(bench.getLocalBounds()); }, 1);
        const double full = ms([&] { draw(bench.getLocalBounds()); }, 20);
        const double knob = ms([&] { draw(GlassKnob::boundsInPage(3).translated(0, glass::kStageY)); }, 100);
        std::cout << "TIME  scale " << scale << ": first frame of an amp " << juce::String(first, 1) << " ms, whole window " << juce::String(full, 2)
                  << " ms, area of a knob " << juce::String(knob, 3) << " ms\n";
    }

    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
