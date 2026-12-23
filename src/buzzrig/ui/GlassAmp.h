// The AMP page in the Glass Core look (16-amp-glass): the amp head behind glass, its knobs and the BRIGHT switch. Nothing
// here knows the processor: values, texts and actions come from outside.
//
//   GlassAmpPage       pictures (chassis, tubes, knob caps, pilot lamp) and all vector parts that do not move
//   GlassKnob          one knob: arc, pointer, title, value, hover and focus. A RigSlider, so attachments and menus fit
//   GlassBrightSwitch  the BRIGHT toggle. A TextButton, so a ButtonAttachment fits
//   GlassAmpHead       the head alone, small, for CAB: a picture, not a control
//   GlassAmpSelector   (GlassAmpSelector.h) the amp / cabinet selector at the bottom of the window
//
// Use: GlassAmpPage at GlassAmpPage::bounds() of the 1140 x 780 canvas, below the controls. Knobs and the switch at
// boundsInPage() of a parent that starts at the same point. Call setLook() of the controls from GlassAmpPage::onLook.
//
// The numbers are those of scripts/amp-glass/geometry.json (the renderer reads that file); buzzrig_glass_amp_ui_test compares
// them. Sizes are canvas pixels; for text, y is the base line and the size is the em size.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "BuzzRigAssets.h"
#include "BuzzRigLookAndFeel.h" // IntegrationWidgets.h needs its palette
#include "DesignTokens.h"
#include "IntegrationWidgets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <utility>

namespace buzzrig {
namespace glass {

inline constexpr int kAmps = 4, kKnobs = 8;
inline constexpr int kStageY = 154, kStageW = 1140, kStageH = 588;

struct Amp {
    const char* id;
    const char* name;
    juce::uint32 neon, text, scale;
    const char* glyph; // tubes of the selector button, SVG path
};
inline constexpr std::array<Amp, kAmps> kAmp {{
    {"clean", "CLEAN", 0xff19e3ff, 0xffcbfbff, 0xff8df1ff,
     "M13 16V13.5c-1.8 -1 -2.5 -2.5 -2.5 -4.5c0 -2.8 1.5 -4.3 4 -4.5V2.5h3V4.500c2.500 .2 4 1.700 4 4.500c0 2 -.7 3.500 -2.500 4.500V16z"
     "M37 16V13.5c-1.8 -1 -2.5 -2.5 -2.5 -4.5c0 -2.8 1.5 -4.3 4 -4.5V2.5h3V4.500c2.500 .2 4 1.700 4 4.500c0 2 -.7 3.500 -2.500 4.500V16z"},
    {"rhythm", "RHYTHM", 0xff3d7dff, 0xffcdd7ff, 0xff8fa9ff,
     "M5 16V6a3 3 0 0 1 6 0V16zM14 16V6a3 3 0 0 1 6 0V16zM23 16V6a3 3 0 0 1 6 0V16zM32 16V6a3 3 0 0 1 6 0V16zM43 7h9v9h-9z"},
    {"solo", "SOLO", 0xffb44dff, 0xffead3ff, 0xffc58dff,
     "M4 16V12.5a2 2 0 0 1 4 0V16zM13 16V10.9a2 2 0 0 1 4 0V16zM22 16V9.3a2 2 0 0 1 4 0V16z"
     "M31 16V7.7a2 2 0 0 1 4 0V16zM40 16V6.1a2 2 0 0 1 4 0V16zM49 16V4.5a2 2 0 0 1 4 0V16z"},
    {"buzz", "BUZZ", 0xff19e3ff, 0xffe6d0ff, 0xff8df1ff,
     "M2 16V5.5a3 3 0 0 1 6 0V16zM17 16V5.5a3 3 0 0 1 6 0V16zM32 16V5.5a3 3 0 0 1 6 0V16zM47 16V5.5a3 3 0 0 1 6 0V16z"
     "M10.5 16V11a2 2 0 0 1 4 0V16zM25.5 16V11a2 2 0 0 1 4 0V16zM40.5 16V11a2 2 0 0 1 4 0V16z"},
}};

// BUZZ runs from cyan to violet over the panel.
inline constexpr float kGradX0 = 430.0f, kGradX1 = 760.0f;
inline juce::Colour neonAt(int amp, float x) {
    const juce::Colour from(kAmp[static_cast<size_t>(amp)].neon);
    return amp == 3 ? from.interpolatedWith(juce::Colour(kAmp[2].neon), juce::jlimit(0.0f, 1.0f, (x - kGradX0) / (kGradX1 - kGradX0))) : from;
}
inline juce::Colour scaleAt(int amp, float x) {
    const juce::Colour from(kAmp[static_cast<size_t>(amp)].scale);
    return amp == 3 ? from.interpolatedWith(juce::Colour(kAmp[2].scale), juce::jlimit(0.0f, 1.0f, (x - kGradX0) / (kGradX1 - kGradX0))) : from;
}

inline constexpr std::array<const char*, kKnobs> kKnobName {"GAIN", "BASS", "MID", "TREBLE", "MASTER", "PRESENCE", "DEPTH", "OUTPUT"};
inline constexpr float kKnobX = 255.0f, kKnobStep = 90.0f;
inline constexpr int kHitX = -44, kHitY = 434, kHitW = 88, kHitH = 124;
// The camera looks slightly down: the scale and the arc stand around one point, the pointer on the cap around another.
inline constexpr float kArcX = 255.63f, kArcStep = 89.82f, kArcY = 498.8f;
inline constexpr float kPointerX = 251.58f, kPointerStep = 90.977f, kPointerY = 506.51f;
// The travel of all rotary knobs of the plug-in (BuzzRigEditor::addKnob): -140.4 to +140.4 degrees.
inline constexpr float kAngleFrom = juce::MathConstants<float>::pi * 1.22f, kAngleTo = juce::MathConstants<float>::pi * 2.78f;

inline constexpr int kMarks = 11, kMajorEvery = 5;
inline constexpr float kMarkR0 = 39.2f, kMarkR1 = 42.5f, kMarkR1Major = 44.7f, kMarkW = 1.1f;
inline constexpr float kMarkGlow[5][2] = {{7.0f, 0.02f}, {5.6f, 0.03f}, {4.4f, 0.05f}, {3.2f, 0.08f}, {2.2f, 0.12f}}; // width, alpha
inline constexpr juce::uint32 kMarkOff = 0xff626466;
inline constexpr float kArcR = 36.0f, kArcW = 2.6f, kArcGlowW = 7.0f, kArcGlowAlpha = 0.28f, kArcOffAlpha = 0.16f;
inline constexpr float kPointerR0 = 4.0f, kPointerR1 = 19.0f, kPointerW = 2.6f, kPointerGlowW = 7.0f, kPointerGlowAlpha = 0.32f;
inline constexpr juce::uint32 kPointerOn = 0xfff4fbff, kPointerOff = 0xff8b939e;
inline constexpr float kHoverR = 28.5f, kHoverFill = 0.07f, kHoverW = 1.4f;

inline constexpr float kLabelY = 448.5f, kLabelSize = 14.0f, kLabelTracking = 0.7f, kSmallLabelSize = 12.5f;
inline constexpr float kValueY = 545.0f, kValueSize = 12.0f, kTextOffAlpha = 0.62f;
inline constexpr float kChipY = 532.0f, kChipH = 17.0f, kChipW = 38.0f, kChipWOutput = 58.0f, kChipR = 3.0f;
inline constexpr juce::uint32 kLabelColour = 0xfff2f4f7;
inline constexpr float kInputX = 138.0f, kPowerX = 1012.0f;

inline constexpr float kBadgeX = 972.0f, kBadgeY = 414.0f, kBadgeSize = 20.0f, kBadgeTracking = 3.4f;
inline constexpr float kBadgeGlow[6][2] = {{10.0f, 0.02f}, {8.4f, 0.03f}, {6.8f, 0.04f}, {5.2f, 0.06f}, {3.6f, 0.08f}, {2.0f, 0.12f}};
inline constexpr juce::uint32 kBadgeOff = 0xff464a52, kBadgeOffEdge = 0xff0a0b0d;

inline constexpr float kCabinetX = 570.0f, kCabinetY = 655.5f, kCabinetSize = 21.0f, kCabinetTracking = kCabinetSize * 0.34f;
inline const juce::Rectangle<int> kNamBar {68, 164, 1004, 34};
inline const juce::Rectangle<int> kKnobStrip {207, 446, 726, 104}, kLampLayer {932, 420, 160, 160};

// Point at a radius and an angle, clockwise from the top.
inline juce::Point<float> polar(juce::Point<float> c, float r, float angle) {
    return {c.x + r * std::sin(angle), c.y - r * std::cos(angle)};
}

// One line of text around x. `x` is the middle of the visible letters: the tracking after the last letter does not count.
struct Text {
    float x = 0, y = 0, size = 12, tracking = 0;
    bool mono = false;

    juce::Font font() const {
        const float height = size * (mono ? 1.32f : 1.2f);
        return mono ? tokens::typography::monoFont(height, true) : tokens::typography::displayFont(height, true, tracking / height);
    }
    float width(const juce::String& s) const { return juce::GlyphArrangement::getStringWidth(font(), s) - tracking; }
    juce::GlyphArrangement arrange(const juce::String& s) const {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font(), s, x - width(s) * 0.5f, y);
        return glyphs;
    }
    void draw(juce::Graphics& g, const juce::String& s, juce::Colour colour) const {
        g.setColour(colour);
        arrange(s).draw(g);
    }
};

inline void strokeRound(juce::Graphics& g, const juce::Path& p, float width) {
    g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
inline void drawLineRound(juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, float width) {
    juce::Path p;
    p.startNewSubPath(a);
    p.lineTo(b);
    strokeRound(g, p, width);
}

inline juce::Image decodePicture(const juce::String& resource) {
    int size = 0;
    const char* data = buzzrig_assets::getNamedResource(resource.toRawUTF8(), size);
    jassert(data != nullptr);
    return data != nullptr ? juce::ImageFileFormat::loadFrom(data, static_cast<size_t>(size)) : juce::Image(); // not the ImageCache
}
// The whole stage at 2x: the chassis, the knob caps and the pilot lamp.
inline juce::Image composePicture(int amp, bool on) {
    const juce::String id = kAmp[static_cast<size_t>(amp)].id;
    auto picture = decodePicture("ampbody" + id + (on ? "on" : "off") + "_jpg").convertedToFormat(juce::Image::ARGB);
    if (picture.isNull()) return {};
    juce::Graphics g(picture);
    const auto layer = [&](const char* name, juce::Rectangle<int> area) {
        g.drawImageAt(decodePicture("amp" + juce::String(name) + (on ? id + "on" : juce::String("off")) + "_png"),
                      area.getX() * 2, (area.getY() - kStageY) * 2);
    };
    layer("knobs", kKnobStrip);
    layer("lamp", kLampLayer);
    return picture;
}

} // namespace glass

// The two pictures (amp on, amp off) of the shown amp, each made of the chassis, the knob caps and the pilot lamp. Only that
// amp is in memory, and a picture is decoded when it is first drawn. Below 200 % of the canvas it is kept at the size of the
// screen; above, the 2x picture is stretched while it is drawn.
class GlassAmpArt {
public:
    static constexpr float kNativeScale = 2.0f;

    void setAmp(int amp) {
        if (amp == amp_) return;
        amp_ = amp;
        for (auto& p : pictures_) p = {};
    }
    const juce::Image& get(bool on, float physicalScale) {
        const float scale = juce::jlimit(0.25f, kNativeScale, physicalScale);
        if (! juce::approximatelyEqual(scale, scale_)) {
            scale_ = scale;
            for (auto& p : pictures_) p = {};
        }
        auto& picture = pictures_[on ? 1 : 0];
        if (picture.isNull()) picture = load(on);
        return picture;
    }
    size_t bytesInMemory() const {
        size_t n = 0;
        for (const auto& p : pictures_) n += static_cast<size_t>(p.getWidth()) * static_cast<size_t>(p.getHeight()) * 4;
        return n;
    }

private:
    juce::Image load(bool on) const {
        const auto picture = glass::composePicture(amp_, on);
        if (picture.isNull() || scale_ >= kNativeScale) return picture;
        return picture.rescaled(juce::roundToInt(glass::kStageW * scale_), juce::roundToInt(glass::kStageH * scale_),
                                juce::Graphics::highResamplingQuality);
    }

    int amp_ = 0;
    float scale_ = kNativeScale;
    std::array<juce::Image, 2> pictures_;
};

class GlassAmpPage : public juce::Component, private juce::Timer {
public:
    static constexpr int kFadeMs = 220;

    // After every change of the amp and during the fade between off and on: pass both to the setLook() of the controls.
    std::function<void(int amp, float on)> onLook;

    GlassAmpPage() {
        setComponentID("glassAmpPage");
        setOpaque(true);
        setInterceptsMouseClicks(false, false);
    }
    static juce::Rectangle<int> bounds() { return {0, glass::kStageY, glass::kStageW, glass::kStageH}; }

    void setAmp(int amp) {
        amp = juce::jlimit(0, glass::kAmps - 1, amp);
        if (amp == amp_) return;
        amp_ = amp;
        art_.setAmp(amp);
        changed();
    }
    void setOn(bool on, bool animate = true) {
        const float target = on ? 1.0f : 0.0f;
        if (! juce::approximatelyEqual(target, target_)) {
            target_ = target;
            from_ = on_;
            start_ = juce::Time::getMillisecondCounter();
            if (animate && isShowing()) { startTimerHz(60); return; }
        } else if (animate) return;
        stopTimer();
        if (! juce::approximatelyEqual(on_, target_)) { on_ = target_; changed(); }
    }
    int getAmp() const noexcept { return amp_; }
    float getOnAmount() const noexcept { return on_; }
    size_t pictureBytes() const { return art_.bytesInMemory(); }

    void paint(juce::Graphics& g) override {
        using namespace glass;
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const auto area = getLocalBounds().toFloat();
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        if (on_ < 1.0f) g.drawImage(art_.get(false, scale), area);
        if (on_ > 0.0f) {
            g.setOpacity(on_);
            g.drawImage(art_.get(true, scale), area);
        }

        g.addTransform(juce::AffineTransform::translation(0.0f, static_cast<float>(-kStageY)));
        if (g.clipRegionIntersects(kNamBar.expanded(2))) paintNamBar(g);
        if (g.clipRegionIntersects({900, 380, 144, 54})) paintBadge(g);
        for (int i = 0; i < kKnobs; ++i) {
            const auto c = arcCentre(i);
            if (g.clipRegionIntersects(juce::Rectangle<float>(c, c).expanded(kMarkR1Major + 4.0f).getSmallestIntegerContainer()))
                paintScale(g, i);
        }
        const auto label = juce::Colour(kLabelColour).withAlpha(kTextOffAlpha + (1.0f - kTextOffAlpha) * on_);
        Text{kInputX, kLabelY, kSmallLabelSize, kLabelTracking}.draw(g, "INPUT", label);
        Text{kPowerX, kLabelY, kSmallLabelSize, kLabelTracking}.draw(g, "POWER", label);
        Text cabinet{kCabinetX, kCabinetY - 1.0f, kCabinetSize, kCabinetTracking};
        cabinet.draw(g, "BUZZOUTER", juce::Colour(0x88000000));
        cabinet.y = kCabinetY;
        cabinet.draw(g, "BUZZOUTER", juce::Colour(0xffaab3c0));
    }

    static juce::Point<float> arcCentre(int knob) { return {glass::kArcX + glass::kArcStep * static_cast<float>(knob), glass::kArcY}; }

private:
    void timerCallback() override {
        const float t = juce::jmin(1.0f, static_cast<float>(juce::Time::getMillisecondCounter() - start_) / kFadeMs);
        on_ = t < 1.0f ? from_ + (target_ - from_) * t * t * (3.0f - 2.0f * t) : target_;
        if (t >= 1.0f) stopTimer();
        changed();
    }
    void changed() {
        repaint();
        if (onLook) onLook(amp_, on_);
    }

    static void paintNamBar(juce::Graphics& g) {
        const auto r = glass::kNamBar.toFloat();
        g.setColour(juce::Colour(0xe60b0d11));
        g.fillRoundedRectangle(r, 5.0f);
        for (int i = 0; i < 5; ++i) { // the inner shadow at the top
            g.setColour(juce::Colours::black.withAlpha(0.42f - 0.08f * static_cast<float>(i)));
            g.fillRect(r.getX() + (i == 0 ? 3.0f : 1.0f), r.getY() + static_cast<float>(i), r.getWidth() - (i == 0 ? 6.0f : 2.0f), 1.0f);
        }
        g.setColour(juce::Colour(0xff2c313b));
        g.drawRoundedRectangle(r.expanded(0.5f), 5.5f, 1.0f);
    }

    void paintBadge(juce::Graphics& g) const {
        using namespace glass;
        const juce::String name = kAmp[static_cast<size_t>(amp_)].name;
        Text text{kBadgeX, kBadgeY, kBadgeSize, kBadgeTracking};
        if (on_ < 1.0f) {
            text.y = kBadgeY - 0.7f;
            text.draw(g, name, juce::Colour(kBadgeOffEdge).withAlpha(1.0f - on_));
            text.y = kBadgeY;
            text.draw(g, name, juce::Colour(kBadgeOff).withAlpha(1.0f - on_));
        }
        if (on_ > 0.0f) {
            juce::Path outline;
            text.arrange(name).createPath(outline);
            for (const auto& [width, alpha] : kBadgeGlow) {
                g.setColour(neonAt(amp_, kBadgeX).withAlpha(alpha * on_));
                strokeRound(g, outline, width);
            }
            text.draw(g, name, juce::Colour(kAmp[static_cast<size_t>(amp_)].text).withAlpha(on_));
        }
    }

    void paintScale(juce::Graphics& g, int knob) const {
        using namespace glass;
        const auto c = arcCentre(knob);
        const float x = kKnobX + kKnobStep * static_cast<float>(knob);
        for (int i = 0; i < kMarks; ++i) {
            const float angle = kAngleFrom + (kAngleTo - kAngleFrom) * static_cast<float>(i) / static_cast<float>(kMarks - 1);
            juce::Path mark;
            mark.startNewSubPath(polar(c, kMarkR0, angle));
            mark.lineTo(polar(c, i % kMajorEvery == 0 ? kMarkR1Major : kMarkR1, angle));
            if (on_ < 1.0f) {
                g.setColour(juce::Colour(kMarkOff).withAlpha(1.0f - on_));
                strokeRound(g, mark, kMarkW);
            }
            if (on_ > 0.0f) {
                for (const auto& [width, alpha] : kMarkGlow) {
                    g.setColour(neonAt(amp_, x).withAlpha(alpha * on_));
                    strokeRound(g, mark, width);
                }
                g.setColour(scaleAt(amp_, x).withAlpha(on_));
                strokeRound(g, mark, kMarkW);
            }
        }
    }

    GlassAmpArt art_;
    int amp_ = 0;
    float on_ = 1.0f, target_ = 1.0f, from_ = 1.0f;
    juce::uint32 start_ = 0;
};

// The amp head without the page around it, for the CAB tab (decision of the owner of 23.12.2026). Cut out of the picture of the
// page along its outline and kept only at the size of the screen; the full picture is gone after that. Scales, pointers and
// small captions would not be readable and are left out; the name on the plate is larger than on the page.
class GlassAmpHead {
public:
    // Of the head on the canvas, with its feet.
    static juce::Rectangle<float> outlineBounds() { return {63.0f, 213.0f, 1014.0f, 374.5f}; }
    // Where the head stands in `area`: proportions kept, in the middle, feet at the bottom.
    static juce::Rectangle<float> placeIn(juce::Rectangle<float> area) {
        return juce::RectanglePlacement(juce::RectanglePlacement::xMid | juce::RectanglePlacement::yBottom).appliedTo(outlineBounds(), area);
    }

    void draw(juce::Graphics& g, juce::Rectangle<float> area, int amp, bool on) {
        const auto place = placeIn(area);
        const float scale = juce::jlimit(0.25f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int w = juce::roundToInt(place.getWidth() * scale);
        if (picture_.isNull() || amp != amp_ || on != on_ || w != picture_.getWidth()) {
            amp_ = amp;
            on_ = on;
            picture_ = make(amp, on, w, juce::roundToInt(place.getHeight() * scale));
        }
        juce::Graphics::ScopedSaveState state(g);
        g.setOpacity(1.0f);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(picture_, place);
    }
    size_t pictureBytes() const { return static_cast<size_t>(picture_.getWidth()) * static_cast<size_t>(picture_.getHeight()) * 4; }

private:
    // Half a pixel inside the edge of the case: nothing of the page behind it comes along.
    static juce::Path outline() {
        juce::Path p;
        p.startNewSubPath(135.5f, 213.5f);
        for (const auto& [x, y] : {std::pair{1004.5f, 213.5f}, {1047.2f, 245.0f}, {1076.5f, 274.0f}, {1076.5f, 546.2f}, {1047.7f, 576.0f},
                                   {92.3f, 576.0f}, {63.5f, 546.2f}, {63.5f, 274.0f}, {92.8f, 245.0f}})
            p.lineTo(x, y);
        p.closeSubPath();
        for (float x : {131.5f, 963.5f}) { // feet
            p.startNewSubPath(x, 575.0f);
            p.lineTo(x + 45.0f, 575.0f);
            p.lineTo(x + 45.0f, 583.0f);
            p.quadraticTo(x + 22.5f, 591.0f, x, 583.0f);
            p.closeSubPath();
        }
        return p;
    }
    static juce::Image make(int amp, bool on, int w, int h) {
        using namespace glass;
        const auto page = composePicture(amp, on);
        if (page.isNull() || w <= 0 || h <= 0) return {};
        const auto from = outlineBounds();
        const auto part = page.getClippedImage((from.translated(0.0f, static_cast<float>(-kStageY)) * 2.0f).toNearestInt())
                              .rescaled(w, h, juce::Graphics::highResamplingQuality);
        juce::Image out(juce::Image::ARGB, w, h, true);
        juce::Graphics g(out);
        const auto toOut = juce::AffineTransform::translation(-from.getX(), -from.getY())
                               .scaled(static_cast<float>(w) / from.getWidth(), static_cast<float>(h) / from.getHeight());
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(outline(), toOut);
            g.drawImageAt(part, 0, 0);
        }
        g.addTransform(toOut);
        const auto& look = kAmp[static_cast<size_t>(amp)];
        const Text name{kBadgeX, 416.0f, 26.0f, 1.6f};
        if (on) {
            juce::Path letters;
            name.arrange(look.name).createPath(letters);
            for (const auto& [width, alpha] : kBadgeGlow) {
                g.setColour(neonAt(amp, kBadgeX).withAlpha(alpha));
                strokeRound(g, letters, width);
            }
        }
        name.draw(g, look.name, juce::Colour(on ? look.text : 0xff8b939e)); // off: brighter than on the page, small letters must stay readable
        return out;
    }

    juce::Image picture_;
    int amp_ = 0;
    bool on_ = false;
};

// The cap is part of the picture and does not turn. The component covers everything that moves or lights up, so a new value
// repaints this component only.
class GlassKnob : public RigSlider {
public:
    std::function<juce::String(double)> formatValue; // the text under the knob; without it the text of the slider

    explicit GlassKnob(int index) : index_(juce::jlimit(0, glass::kKnobs - 1, index)) {
        setTitle(glass::kKnobName[static_cast<size_t>(index_)]);
        setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        setRotaryParameters(glass::kAngleFrom, glass::kAngleTo, true);
        setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        setHasFocusOutline(false); // the ring on the cap shows the focus
    }
    static juce::Rectangle<int> boundsInPage(int index) {
        return {static_cast<int>(glass::kKnobX + glass::kKnobStep * static_cast<float>(index)) + glass::kHitX, glass::kHitY - glass::kStageY,
                glass::kHitW, glass::kHitH};
    }
    // Place of the value under the knob, inside this component: for an editor that is laid over it.
    static juce::Rectangle<int> valueArea() { return {15, 97, 58, 19}; }

    void setLook(int amp, float on) {
        if (amp == amp_ && juce::approximatelyEqual(on, on_)) return;
        amp_ = amp;
        on_ = on;
        repaint();
    }
    juce::String valueText() { return formatValue ? formatValue(getValue()) : getTextFromValue(getValue()); }

    void paint(juce::Graphics& g) override {
        using namespace glass;
        const auto state = pointerState();
        const bool drag = state.drag, hover = drag || state.hover, marked = hover || state.focus;
        const float fi = static_cast<float>(index_), x = kKnobX + kKnobStep * fi;
        g.addTransform(juce::AffineTransform::translation(-(x + static_cast<float>(kHitX)), static_cast<float>(-kHitY)));

        const auto rotary = getRotaryParameters();
        const float angle = rotary.startAngleRadians
                            + (rotary.endAngleRadians - rotary.startAngleRadians) * static_cast<float>(valueToProportionOfLength(getValue()));
        const auto neon = neonAt(amp_, x);
        const auto c = GlassAmpPage::arcCentre(index_);
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, kArcR, kArcR, 0.0f, rotary.startAngleRadians, juce::jmax(angle, rotary.startAngleRadians + 0.001f), true);
        g.setColour(neon.withAlpha(mix(kArcOffAlpha, kArcGlowAlpha)));
        strokeRound(g, arc, kArcGlowW);
        g.setColour(neon.withAlpha(mix(kArcOffAlpha, 1.0f)));
        strokeRound(g, arc, kArcW);

        const juce::Point<float> p{kPointerX + kPointerStep * fi, kPointerY};
        if (marked) {
            const auto ring = juce::Rectangle<float>(p, p).expanded(kHoverR);
            g.setColour(juce::Colours::white.withAlpha(kHoverFill));
            g.fillEllipse(ring);
            g.setColour(neon);
            g.drawEllipse(ring, kHoverW);
        }
        const auto a = polar(p, kPointerR0, angle), b = polar(p, kPointerR1, angle);
        if (on_ > 0.0f) {
            g.setColour(neon.withAlpha(kPointerGlowAlpha * on_));
            drawLineRound(g, a, b, kPointerGlowW);
        }
        g.setColour(juce::Colour(kPointerOff).interpolatedWith(juce::Colour(kPointerOn), on_));
        drawLineRound(g, a, b, kPointerW);

        const float textAlpha = mix(kTextOffAlpha, 1.0f);
        const auto plain = juce::Colour(kLabelColour), bright = juce::Colours::white;
        Text{x, kLabelY, kLabelSize, kLabelTracking}.draw(g, kKnobName[static_cast<size_t>(index_)], (hover ? bright : plain).withAlpha(textAlpha));
        if (marked) {
            const float w = index_ == kKnobs - 1 ? kChipWOutput : kChipW;
            const juce::Rectangle<float> chip{x - w * 0.5f, kChipY, w, kChipH};
            g.setColour(juce::Colour(0xff07090c));
            g.fillRoundedRectangle(chip, kChipR);
            g.setColour(drag ? neon : juce::Colour(0xff59616f));
            g.drawRoundedRectangle(chip, kChipR, 1.0f);
        }
        Text{x, kValueY, kValueSize, 0.0f, true}.draw(g, valueText(), (marked ? bright : plain).withAlpha(textAlpha));
    }

    void mouseEnter(const juce::MouseEvent& e) override { RigSlider::mouseEnter(e); repaint(); }
    void mouseExit(const juce::MouseEvent& e) override { RigSlider::mouseExit(e); repaint(); }
    void mouseDown(const juce::MouseEvent& e) override { byKeyboard_ = false; RigSlider::mouseDown(e); repaint(); }
    void mouseUp(const juce::MouseEvent& e) override { RigSlider::mouseUp(e); repaint(); }
    bool keyPressed(const juce::KeyPress& k) override {
        if (! byKeyboard_) { byKeyboard_ = true; repaint(); }
        return RigSlider::keyPressed(k);
    }
    void focusGained(FocusChangeType cause) override { byKeyboard_ = cause == focusChangedByTabKey; repaint(); }
    void focusLost(FocusChangeType) override { byKeyboard_ = false; repaint(); }

protected:
    struct PointerState { bool hover = false, drag = false, focus = false; };
    // The focus shows only after Tab or a key: a click also gives the focus, and the ring would stay on the knob.
    virtual PointerState pointerState() const { return {isMouseOver(), isMouseButtonDown(), byKeyboard_ && hasKeyboardFocus(false)}; }

private:
    float mix(float off, float on) const { return off + (on - off) * on_; }

    const int index_;
    int amp_ = 0;
    float on_ = 1.0f;
    bool byKeyboard_ = false;
};

// Lever up = on. CLEAN only: the owner hides it for the other amps.
class GlassBrightSwitch : public juce::TextButton {
public:
    GlassBrightSwitch() {
        setTitle("BRIGHT");
        setClickingTogglesState(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    static juce::Rectangle<int> boundsInPage() { return {172, 434 - glass::kStageY, 42, 124}; }

    void setLook(int, float on) {
        if (juce::approximatelyEqual(on, on_)) return;
        on_ = on;
        repaint();
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        using namespace glass;
        constexpr float x = 193.75f, y = 498.8f, textX = 193.0f, nut = 12.0f, travel = 11.0f;
        const bool up = getToggleState(), hover = highlighted || down, marked = hover || showsFocus();
        g.addTransform(juce::AffineTransform::translation(-172.0f, -434.0f));

        const auto disc = [](juce::Point<float> c, float r) { return juce::Rectangle<float>(c, c).expanded(r); };
        const auto chrome = [&](juce::Rectangle<float> r) {
            juce::ColourGradient fill(juce::Colour(0xffe6ebf2), r.getX(), r.getY(), juce::Colour(0xff2b3038), r.getX() + r.getWidth() * 0.5f, r.getBottom(), false);
            fill.addColour(0.5, juce::Colour(0xff767f8c));
            g.setGradientFill(fill);
            g.fillEllipse(r);
        };
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillEllipse(juce::Rectangle<float>(x + 2.0f, y + 4.0f, 0.0f, 0.0f).expanded(13.0f, 12.0f));
        chrome(disc({x, y}, nut));
        g.setColour(juce::Colour(0xff0a0c0f));
        g.drawEllipse(disc({x, y}, nut), 1.0f);
        juce::Path hex;
        for (int i = 0; i < 6; ++i) {
            const auto p = polar({x, y}, nut * 0.8f, static_cast<float>(i) * juce::MathConstants<float>::pi / 3.0f);
            if (i == 0) hex.startNewSubPath(p); else hex.lineTo(p);
        }
        hex.closeSubPath();
        const auto hb = hex.getBounds();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff8d96a3), hb.getX(), hb.getY(), juce::Colour(0xffc8d0db),
                                               hb.getX() + hb.getWidth() * 0.3f, hb.getBottom(), false));
        g.fillPath(hex);
        g.setColour(juce::Colour(0xff23272e));
        g.strokePath(hex, juce::PathStrokeType(0.7f));
        g.setColour(juce::Colour(0xff07080a));
        g.fillEllipse(disc({x, y}, 5.0f));
        const juce::Point<float> tip{x, up ? y - travel : y + travel};
        g.setColour(juce::Colour(0xff1a1d22));
        drawLineRound(g, {x, y}, tip, 8.5f);
        g.setColour(juce::Colour(0xffaeb6c1));
        drawLineRound(g, {x, y}, tip, 6.5f);
        g.setColour(juce::Colour(0xfff3f6fa));
        drawLineRound(g, {x - 1.4f, y}, tip.translated(-1.4f, 0.0f), 1.8f);
        chrome(disc(tip, 4.6f));
        if (marked) {
            g.setColour(juce::Colour(kAmp[0].neon));
            g.drawEllipse(disc({x, y}, 17.0f), kHoverW);
        }
        const float alpha = kTextOffAlpha + (1.0f - kTextOffAlpha) * on_;
        Text{textX, kLabelY, kLabelSize, kLabelTracking}.draw(g, "BRIGHT", (hover ? juce::Colours::white : juce::Colour(kLabelColour)).withAlpha(alpha));
        Text{textX, kValueY, kValueSize, 0.0f, true}.draw(g, up ? "ON" : "OFF", juce::Colour(kLabelColour).withAlpha(alpha));
    }

    void mouseDown(const juce::MouseEvent& e) override { byKeyboard_ = false; juce::TextButton::mouseDown(e); }
    bool keyPressed(const juce::KeyPress& k) override { byKeyboard_ = true; repaint(); return juce::TextButton::keyPressed(k); }
    void focusGained(FocusChangeType cause) override { byKeyboard_ = cause == focusChangedByTabKey; juce::TextButton::focusGained(cause); }
    void focusLost(FocusChangeType cause) override { byKeyboard_ = false; juce::TextButton::focusLost(cause); }

protected:
    virtual bool showsFocus() const { return byKeyboard_ && hasKeyboardFocus(false); }

private:
    float on_ = 1.0f;
    bool byKeyboard_ = false;
};

} // namespace buzzrig
