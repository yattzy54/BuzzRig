// CabStage — the picture of the CAB tab (16-ui-amp-cab, look of 16-ui-cab-art, R66, R78, R83): the head on its cabinets, a
// speaker for A and one for B with their microphones, rendered by scripts/cab-art. A view: it holds no parameter. An own IR
// stands as a neutral box. A drag anywhere on a speaker moves its microphone from where it is: POSITION sideways, DISTANCE down.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <BuzzRigAssets.h>

#include <array>
#include <cmath>
#include <functional>

#include "buzzrig/ui/GlassAmp.h"
#include "buzzrig/ui/TipTexts.h"
#include "buzzrig/ui/TipWindow.h"

namespace buzzrig {

class DualSpeakerStack : public juce::Component, public SpotTips {
public:
    // The place in the page. The numbers below are those of the mock-up, in window coordinates.
    static juce::Rectangle<int> place() { return {6, 2, 576, 522}; }
    static constexpr int kStageTop = 154;

    void setAmp(int ch, bool on) {
        ch = std::clamp(ch, 0, glass::kAmps - 1);
        if (amp_ == ch && ampOn_ == on) return;
        amp_ = ch;
        ampOn_ = on;
        repaint();
    }
    size_t headPictureBytes() const { return head_.pictureBytes(); }

    void setCabA(bool enabled, float pos01, float dist01, const juce::String& name, int presetIdx = 2, bool isCustomIr = false) {
        setSlot(0, {enabled, pos01, dist01, name, presetIdx, isCustomIr});
    }
    void setCabB(bool enabled, float pos01, float dist01, const juce::String& name, int presetIdx = 1, bool isCustomIr = false) {
        setSlot(1, {enabled, pos01, dist01, name, presetIdx, isCustomIr});
    }
    // The microphone whose knobs stand beside the picture: it has the scale and the filled letter.
    int selected() const noexcept { return selected_; }
    void select(int mic) {
        if (mic == selected_ || mic < 0 || mic > 1) return;
        selected_ = mic;
        repaint();
        if (onSelected) onSelected(mic);
    }

    std::function<void(float pos, float dist)> onMicAChanged;
    std::function<void(float pos, float dist)> onMicBChanged;
    std::function<void(int mic)> onMicGrabbed; // before the first change
    std::function<void()> onMicReleased;
    std::function<void()> onAmpHeadClicked;
    std::function<void(int mic)> onSelected;

    void paint(juce::Graphics& g) override {
        g.addTransform(juce::AffineTransform::translation(static_cast<float>(-place().getX()), static_cast<float>(-(place().getY() + kStageTop))));
        const int a = boxOf(slots_[0]), b = boxOf(slots_[1]);
        const juce::Rectangle<float> art{20.0f, 296.0f, 556.0f, 368.0f};
        g.setGradientFill({juce::Colours::black.withAlpha(0.95f), 298.0f, 659.0f, juce::Colours::transparentBlack, 298.0f, 674.0f, false});
        g.fillEllipse(20.0f, 646.0f, 556.0f, 26.0f);
        if (a == b) {
            draw(g, "cab" + boxName(a) + "_jpg", art, outline(a));
        } else {
            for (int side = 0; side < 2; ++side) {
                juce::Graphics::ScopedSaveState state(g);
                g.reduceClipRegion(side == 0 ? juce::Rectangle<int>(20, 296, 278, 368) : juce::Rectangle<int>(298, 296, 278, 368));
                draw(g, "cab" + boxName(side == 0 ? a : b) + "pair_jpg", art, outline(side == 0 ? a : b));
            }
        }
        // The light of the head on the lid (R83)
        const auto neon = juce::Colour(glass::kAmp[static_cast<size_t>(amp_)].neon);
        if (ampOn_) {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(outline(a));
            juce::ColourGradient glow(neon.withAlpha(0.26f), 298.2f, 312.0f, neon.withAlpha(0.0f), 298.2f + 230.0f, 312.0f, true);
            g.setGradientFill(glow);
            g.fillRect(70.0f, 296.0f, 460.0f, 42.0f);
        }
        head_.draw(g, headArea(), amp_, ampOn_);
        for (int i = 0; i < 2; ++i)
            if (!slots_[static_cast<size_t>(i)].on) {
                const auto c = speaker(i);
                g.setColour(juce::Colour{0xff060709}.withAlpha(0.72f));
                g.fillEllipse(juce::Rectangle<float>(216.0f, 216.0f).withCentre(c));
            }
        for (const int i : {1 - selected_, selected_}) microphone(g, i);
        for (const int i : {1 - selected_, selected_}) marks(g, i, i == selected_);
        for (int i = 0; i < 2; ++i) captions(g, i);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        const auto at = window(e.position);
        if (headArea().contains(at)) {
            if (onAmpHeadClicked) onAmpHeadClicked();
            return;
        }
        drag_ = speakerAt(at);
        if (drag_ < 0) return;
        select(drag_);
        start_ = at;
        startPos_ = slots_[static_cast<size_t>(drag_)].pos;
        startDist_ = slots_[static_cast<size_t>(drag_)].dist;
        if (onMicGrabbed) onMicGrabbed(drag_);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (drag_ < 0) return;
        const auto by = window(e.position) - start_;
        const float fine = e.mods.isShiftDown() ? 0.25f : 1.0f;
        const float travel = aim(drag_, 1.0f).x - aim(drag_, 0.0f).x;
        move(drag_, startPos_ + by.x / travel * fine, startDist_ + by.y / 110.0f * fine);
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (drag_ >= 0 && onMicReleased) onMicReleased();
        drag_ = -1;
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override { // back to where a new rig has the microphone
        const int i = speakerAt(window(e.position));
        if (i < 0) return;
        if (onMicGrabbed) onMicGrabbed(i);
        move(i, i == 0 ? 0.22f : 0.45f, i == 0 ? 0.15f : 0.25f);
        if (onMicReleased) onMicReleased();
    }

    void mouseMove(const juce::MouseEvent& e) override { hovered_ = spotAt(window(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { hovered_ = Spot::None; }
    juce::String getTooltip() override {
        return hovered_ == Spot::None ? juce::String()
             : tips::forControl(hovered_ == Spot::Head ? "stackHead" : hovered_ == Spot::MicA ? "stackMicA" : "stackMicB");
    }
    juce::Rectangle<int> tipArea() const override {
        const auto box = hovered_ == Spot::Head ? headArea() : juce::Rectangle<float>(216.0f, 216.0f).withCentre(speaker(hovered_ == Spot::MicB ? 1 : 0));
        return box.translated(static_cast<float>(-place().getX()), static_cast<float>(-(place().getY() + kStageTop))).toNearestInt();
    }

private:
    struct Slot {
        bool on = true;
        float pos = 0.22f, dist = 0.15f;
        juce::String name;
        int preset = 2;
        bool own = false;
    };
    enum class Spot { None, Head, MicA, MicB };

    void setSlot(int i, Slot s) {
        s.pos = std::clamp(s.pos, 0.0f, 1.0f);
        s.dist = std::clamp(s.dist, 0.0f, 1.0f);
        auto& h = slots_[static_cast<size_t>(i)];
        if (h.on == s.on && std::abs(h.pos - s.pos) <= 0.002f && std::abs(h.dist - s.dist) <= 0.002f && h.name == s.name && h.preset == s.preset
            && h.own == s.own)
            return;
        h = s;
        repaint();
    }
    void move(int i, float pos, float dist) {
        auto& s = slots_[static_cast<size_t>(i)];
        s.pos = std::clamp(pos, 0.0f, 1.0f);
        s.dist = std::clamp(dist, 0.0f, 1.0f);
        if (i == 0 && onMicAChanged) onMicAChanged(s.pos, s.dist);
        if (i == 1 && onMicBChanged) onMicBChanged(s.pos, s.dist);
        repaint();
    }

    static juce::Point<float> window(juce::Point<float> local) {
        return local + juce::Point<float>(static_cast<float>(place().getX()), static_cast<float>(place().getY() + kStageTop));
    }
    static juce::Rectangle<float> headArea() { return {92.0f, 162.0f, 413.0f, 148.0f}; }
    // The camera of scripts/cab-art/scene.metal.
    static juce::Point<float> project(float x, float y, float z) {
        const float k = 30.0f / (30.0f - z);
        return {298.2f + 41.0f * x * k, 481.9f - 41.0f * (7.5f - (7.5f - y) * k)};
    }
    static juce::Point<float> speaker(int i) { return project(i == 0 ? -2.906f : 2.906f, -0.091f, -0.36f); }
    // The point of the cone the microphone looks at: 0 the middle of the cap, 1 the edge of the cone.
    static juce::Point<float> aim(int i, float pos) { return project((i == 0 ? -2.906f : 2.906f) + 2.2f * pos, -0.091f, -1.02f + 0.52f * pos); }
    int speakerAt(juce::Point<float> at) const {
        const float a = speaker(0).getDistanceFrom(at), b = speaker(1).getDistanceFrom(at);
        return a <= 117.0f && a <= b ? 0 : b <= 117.0f ? 1 : -1;
    }
    Spot spotAt(juce::Point<float> at) const {
        if (headArea().contains(at)) return Spot::Head;
        const int i = speakerAt(at);
        return i == 0 ? Spot::MicA : i == 1 ? Spot::MicB : Spot::None;
    }

    // 0 clean, 1 modern, 2 oversized, 3 BuzzOuter; 4 the neutral box of an own IR and of the recorded microphone cabinets.
    static int boxOf(const Slot& s) { return !s.own && s.preset >= 0 && s.preset < 4 ? s.preset : 4; }
    static juce::String boxName(int box) {
        constexpr const char* names[] = {"clean", "modern", "oversized", "buzz", "neutral"};
        return names[box];
    }
    // A recorded cabinet is named by its microphone (DualCabIR: SM57, e906, MD421, RE20, U87, RIBB); else A dynamic, B condenser.
    juce::String micName(int i) const {
        constexpr const char* names[] = {"dynamic", "supercardioid", "large", "broadcast", "condenser", "ribbon"};
        const auto& s = slots_[static_cast<size_t>(i)];
        if (!s.own && s.preset >= 4 && s.preset < 10) return names[s.preset - 4];
        return i == 0 ? "dynamic" : "condenser";
    }
    // The outline of a box with its lid, half a pixel inside so that the ground of the render does not show.
    static juce::Path outline(int box) {
        constexpr float hw = 6.654f, t = 3.705f, b = -4.33f;
        juce::Path p;
        bool begun = false;
        const auto add = [&](float x, float y, float z) {
            auto at = project(x, y, z);
            at.x += x > 0.0f ? -0.6f : 0.6f;
            at.y += y > 0.0f ? 0.6f : -0.6f;
            if (std::exchange(begun, true)) p.lineTo(at);
            else p.startNewSubPath(at);
        };
        if (box == 3) {
            constexpr float e = 0.30f;
            for (const auto& q : {std::array{-hw, b + e, -0.05f}, std::array{-hw, t - e, -0.05f}, std::array{-hw, t - e, -7.0f}, std::array{-hw + e, t, -7.0f},
                                  std::array{hw - e, t, -7.0f}, std::array{hw, t - e, -7.0f}, std::array{hw, t - e, -0.05f}, std::array{hw, b + e, -0.05f},
                                  std::array{hw - e, b, -0.05f}, std::array{-hw + e, b, -0.05f}})
                add(q[0], q[1], q[2]);
        } else {
            const float r = box == 0 ? 0.20f : 0.13f;
            const auto arc = [&](float cx, float cy, float a0, float z) {
                for (int i = 0; i <= 5; ++i) {
                    const float a = juce::degreesToRadians(a0 - 90.0f * static_cast<float>(i) / 5.0f);
                    add(cx + r * std::cos(a), cy + r * std::sin(a), z);
                }
            };
            arc(-hw + r, b + r, 270.0f, -r);
            add(-hw, t - r, -r);
            arc(-hw + r, t - r, 180.0f, -7.0f + r);
            arc(hw - r, t - r, 90.0f, -7.0f + r);
            add(hw, t - r, -r);
            arc(hw - r, b + r, 0.0f, -r);
        }
        p.closeSubPath();
        return p;
    }

    static juce::Image picture(const juce::String& resource) {
        int size = 0;
        const char* data = buzzrig_assets::getNamedResource(resource.toRawUTF8(), size);
        jassert(data != nullptr);
        return data != nullptr ? juce::ImageCache::getFromMemory(data, size) : juce::Image();
    }
    static void draw(juce::Graphics& g, const juce::String& resource, juce::Rectangle<float> area, const juce::Path& clip) {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(clip);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(picture(resource), area);
    }
    static constexpr float kDrop = 45.0f, kGrow = 0.12f; // how far a microphone travels down and how much it grows, DISTANCE 1

    void microphone(juce::Graphics& g, int i) const {
        const auto& s = slots_[static_cast<size_t>(i)];
        const auto at = aim(i, s.pos);
        const float k = 1.0f + kGrow * s.dist;
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        if (s.on) { // the shadow, between the two rendered distances nearest to this one
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(34, 340, 528, 310);
            const float q = s.dist * 2.0f;
            const int low = juce::jmin(1, static_cast<int>(q));
            const float share = q - static_cast<float>(low);
            for (const auto& [step, weight] : {std::pair{low, 1.0f - share}, std::pair{low + 1, share}})
                if (weight > 0.01f) {
                    g.setOpacity(weight);
                    g.drawImage(picture("shadow" + micName(i) + juce::String(step) + "_png"), {at.x - 60.0f, at.y - 30.0f, 180.0f, 240.0f});
                }
        }
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(18, 440, 570, 228);
        g.setOpacity(s.on ? 1.0f : 0.38f);
        g.drawImage(picture("mic" + micName(i) + "_png"), {at.x - 40.0f * k, at.y + kDrop * s.dist, 120.0f * k, 200.0f * k});
    }
    static juce::Colour inkOf(int i) { return juce::Colour{i == 0 ? 0xff8FB8FFu : 0xffFF9D8Au}; }
    void marks(juce::Graphics& g, int i, bool chosen) const {
        const auto& s = slots_[static_cast<size_t>(i)];
        const auto at = aim(i, s.pos);
        const auto ink = s.on ? inkOf(i) : juce::Colour{0xffA6AFBC};
        const auto stroke = [&](const juce::Path& p, float width) {
            g.setColour(juce::Colour{0xff08080b}.withAlpha(0.7f));
            g.strokePath(p, juce::PathStrokeType(width + 1.8f));
            g.setColour(ink);
            g.strokePath(p, juce::PathStrokeType(width));
        };
        if (chosen) { // the scale of POSITION, centre to edge
            juce::Path scale;
            scale.startNewSubPath(aim(i, 0.0f));
            scale.lineTo(aim(i, 1.0f));
            for (int k = 0; k <= 4; ++k) {
                const auto p = aim(i, 0.25f * static_cast<float>(k));
                const float h = k % 4 ? 3.0f : 6.0f;
                scale.startNewSubPath(p.x, p.y - h);
                scale.lineTo(p.x, p.y + h);
            }
            stroke(scale, 1.2f);
        }
        const float tip = at.y + kDrop * s.dist + 9.0f * (1.0f + kGrow * s.dist);
        if (tip - at.y > 13.0f) { // DISTANCE, a dashed line down to the microphone
            juce::Path line, dashed;
            line.startNewSubPath(at.x, at.y + 7.0f);
            line.lineTo(at.x, tip - 1.0f);
            const float dashes[] = {3.0f, 3.0f};
            juce::PathStrokeType(1.6f).createDashedStroke(dashed, line, dashes, 2);
            g.setColour(ink);
            g.fillPath(dashed);
        }
        const float r = chosen ? 5.6f : 4.8f;
        g.setColour(juce::Colour{0xff08080b});
        g.fillEllipse(at.x - r, at.y - r, 2.0f * r, 2.0f * r);
        g.setColour(ink);
        g.drawEllipse(at.x - r, at.y - r, 2.0f * r, 2.0f * r, chosen ? 2.2f : 1.6f);
        if (s.on) g.fillEllipse(at.x - 1.8f, at.y - 1.8f, 3.6f, 3.6f);
        else {
            g.drawLine(at.x - 2.6f, at.y - 2.6f, at.x + 2.6f, at.y + 2.6f, 1.6f);
            g.drawLine(at.x - 2.6f, at.y + 2.6f, at.x + 2.6f, at.y - 2.6f, 1.6f);
        }
    }
    void captions(juce::Graphics& g, int i) const {
        const auto& s = slots_[static_cast<size_t>(i)];
        const auto c = speaker(i);
        const auto box = juce::Rectangle<float>(c.x - 107.0f, c.y + 109.0f, 214.0f, 38.0f);
        g.setColour(juce::Colour{0xff0b0c0f}.withAlpha(0.95f));
        g.fillRoundedRectangle(box, 4.0f);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawRoundedRectangle(box, 4.0f, 1.0f);
        g.setFont(tokens::typography::monoFont(13.0f, true));
        g.setColour(s.on ? tokens::text::primary : tokens::text::secondary);
        const auto name = s.name.startsWith("Built-in: ") ? s.name.fromFirstOccurrenceOf("Built-in: ", false, false) : s.name;
        g.drawText((s.own ? juce::String::fromUTF8("Custom IR \xc2\xb7 ") : juce::String()) + name, box.reduced(6.0f, 2.0f).withHeight(17.0f),
                   juce::Justification::centred, true);
        g.setColour(tokens::text::secondary);
        g.drawText(s.on ? "POSITION " + juce::String(s.pos, 2) + "  DISTANCE " + juce::String(s.dist, 2) : juce::String("OFF"),
                   box.reduced(6.0f, 2.0f).withTrimmedTop(17.0f), juce::Justification::centred);
        const auto letter = juce::Rectangle<float>(24.0f, 24.0f).withPosition(i == 0 ? c.x - 104.0f : c.x + 80.0f, c.y - 106.0f);
        const bool filled = i == selected_ && s.on;
        g.setColour(filled ? inkOf(i) : juce::Colour{0xe6101115});
        g.fillEllipse(letter);
        g.setColour(s.on ? inkOf(i) : juce::Colour{0xffA6AFBC});
        g.drawEllipse(letter, 1.6f);
        g.setColour(filled ? juce::Colour{0xff101115} : s.on ? inkOf(i) : juce::Colour{0xffA6AFBC});
        g.setFont(tokens::typography::displayFont(15.0f, true));
        g.drawText(i == 0 ? "A" : "B", letter, juce::Justification::centred);
        if (!s.on) g.drawLine(letter.getX() + 4.0f, letter.getBottom() - 4.0f, letter.getRight() - 4.0f, letter.getY() + 4.0f, 2.0f);
    }

    GlassAmpHead head_;
    std::array<Slot, 2> slots_{Slot{true, 0.22f, 0.15f, "CAB A", 2, false}, Slot{true, 0.45f, 0.25f, "CAB B", 1, false}};
    int amp_ = 2, selected_ = 0, drag_ = -1;
    bool ampOn_ = true;
    juce::Point<float> start_;
    float startPos_ = 0.0f, startDist_ = 0.0f;
    Spot hovered_ = Spot::None;
};

} // namespace buzzrig
