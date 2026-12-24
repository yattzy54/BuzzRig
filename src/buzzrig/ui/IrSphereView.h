// IrSphereView — the glass ball that mixes the IR slots A..F (11-ir-sphere). The view alone: values come in through the setters,
// what the user does goes out through the callbacks. The percentages are those of the core, dsp/IrSphere.h.
//
// Drag turns the ball (Shift: finer), the wheel or a drag on the FOCUS bar changes FOCUS, a double click brings the first
// position back. Keys: arrows turn (Shift: finer), + and - change FOCUS, Home goes back.
//
// Any size of at least kMinWidth x kMinHeight; the ball stands on the left, the list with the percentages on the right.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "buzzrig/dsp/IrSphere.h"
#include "buzzrig/ui/DesignTokens.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace buzzrig {

class IrSphereView : public juce::Component, public juce::SettableTooltipClient {
public:
    static constexpr int kMinWidth = 420, kMinHeight = 250;
    struct Slot {
        juce::String name; // of the file, empty if there is none
        bool plays = false; // loaded, on, not muted, not silenced by the Solo of another one
        bool operator==(const Slot& o) const { return name == o.name && plays == o.plays; }
    };
    using Slots = std::array<Slot, IrSphere::kSlots>;
    struct Position {
        double rotation = 0.0, tilt = 0.0; // degrees, -180..180
        double focus = 0.5;                // 0..1
        bool operator==(const Position& o) const { return juce::exactlyEqual(rotation, o.rotation) && juce::exactlyEqual(tilt, o.tilt) && juce::exactlyEqual(focus, o.focus); }
    };

    // Every change by the user lies between onGesture(true) and onGesture(false).
    std::function<void(const Position&)> onChange;
    std::function<void(bool)> onGesture;

    IrSphereView() {
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        setTitle("IR ball");
        refresh();
    }
    ~IrSphereView() override { endGesture(); }

    const Position& position() const noexcept { return position_; }
    const IrSphere::Weights& weights() const noexcept { return weights_; }

    // From the parameters. No callback; nothing is painted if nothing changed.
    void setPosition(Position p) {
        p = legal(p);
        if (p == position_) return;
        position_ = p;
        refresh();
    }
    void setSlots(const Slots& s) {
        if (s == slots_) return;
        slots_ = s;
        refresh();
    }
    void setOn(bool on) {
        if (on == on_) return;
        on_ = on;
        refresh();
    }
    bool isBeingChanged() const noexcept { return gesture_ || drag_ != Drag::None; }
    // A plain ground of its own: nothing behind the ball has to be painted again while it turns.
    void setBackdrop(juce::Colour c) {
        backdrop_ = c;
        setOpaque(c.isOpaque());
    }
    void setHome(const Position& p) { home_ = legal(p); } // where a double click goes: the defaults of the parameters
    // 16-ui-amp-cab: the ball alone, without the list and the FOCUS bar: the tab shows the slots and the knob beside it.
    void setPlain(bool plain) {
        plain_ = plain;
        resized();
        repaint();
    }
    // The colours of the slots, as the rows beside the ball have them. Without them: from purple to cyan by depth.
    void setInks(const std::array<juce::Colour, IrSphere::kSlots>& inks) {
        inks_ = inks;
        repaint();
    }
    void reset() { // the same as a double click: one gesture
        if (!isEnabled()) return;
        goHome();
        endGesture();
    }

    // Middle of a slot's point, in pixels of this component; z is its depth. Meaningful for a playing slot only.
    juce::Point<float> pointOf(int slot, double* z = nullptr) const {
        const auto v = seen(slot);
        if (z != nullptr) *z = v.z;
        const float r = radius_ * perspective(v.z);
        return {centre_.x + r * static_cast<float>(v.x), centre_.y - r * static_cast<float>(v.y)};
    }
    juce::Rectangle<float> focusBar() const noexcept { return bar_; }
    juce::Point<float> ballCentre() const noexcept { return centre_; }
    float ballRadius() const noexcept { return radius_; }

    void resized() override {
        back_ = front_ = {};
        auto area = getLocalBounds().toFloat().reduced(tokens::spacing::md);
        if (plain_) {
            radius_ = std::max(10.0f, std::min(area.getWidth(), area.getHeight()) * 0.5f - 18.0f);
            centre_ = area.getCentre();
            list_ = {static_cast<float>(getWidth()), 0.0f, 0.0f, 0.0f};
            bar_ = focusText_ = {-1000.0f, -1000.0f, 0.0f, 0.0f};
            return;
        }
        list_ = area.removeFromRight(juce::jlimit(150.0f, 230.0f, area.getWidth() * 0.38f));
        area.removeFromRight(tokens::spacing::md);
        radius_ = std::max(10.0f, std::min(area.getWidth(), area.getHeight()) * 0.5f - 18.0f); // the glow and a point at the edge
        centre_ = area.getCentre();
        bar_ = list_.removeFromBottom(12.0f);
        focusText_ = list_.removeFromBottom(20.0f);
        list_.removeFromBottom(tokens::spacing::sm);
    }

    void paint(juce::Graphics& g) override {
        if (backdrop_.isOpaque()) g.fillAll(backdrop_);
        still(g, back_, [this](juce::Graphics& to) { paintGlassBack(to); });
        paintLines(g, false);
        paintPoints(g, false);
        still(g, front_, [this](juce::Graphics& to) { paintGlassFront(to); });
        paintLines(g, true);
        paintPoints(g, true);
        paintLabels(g);
        if (!plain_) paintList(g);
        if (hasKeyboardFocus(false)) {
            g.setColour(tokens::border::active.withAlpha(0.8f));
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), tokens::radii::lg, 1.4f);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (!usable(e)) return;
        last_ = e.position;
        drag_ = bar_.expanded(4.0f, 9.0f).contains(e.position) ? Drag::Focus
              : e.position.getDistanceFrom(centre_) <= radius_ + 18.0f ? Drag::Ball : Drag::None;
        if (drag_ == Drag::Focus) focusFrom(e.position.x);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (drag_ == Drag::Focus) return focusFrom(e.position.x);
        if (drag_ != Drag::Ball) return;
        const auto d = e.position - last_;
        last_ = e.position;
        // The glass follows the pointer: the length of the way over the ball is the way of the mouse.
        const double step = 180.0 / juce::MathConstants<double>::pi / radius_ * (e.mods.isShiftDown() ? 0.25 : 1.0);
        turn(d.x * step, d.y * step);
    }
    void mouseUp(const juce::MouseEvent&) override {
        drag_ = Drag::None;
        endGesture();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (!usable(e)) return;
        goHome();
        endGesture();
        drag_ = Drag::None;
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override {
        const float way = std::abs(w.deltaY) >= std::abs(w.deltaX) ? w.deltaY : -w.deltaX;
        if (!isEnabled() || juce::exactlyEqual(way, 0.0f)) return;
        setFocusBy((w.isReversed ? -way : way) * 0.4);
        if (drag_ == Drag::None) endGesture();
    }
    bool keyPressed(const juce::KeyPress& k) override {
        if (!isEnabled() || k.getModifiers().isCommandDown() || k.getModifiers().isAltDown() || k.getModifiers().isCtrlDown()) return false;
        const double step = k.getModifiers().isShiftDown() ? 1.0 : 5.0;
        const int code = k.getKeyCode();
        const auto sign = k.getTextCharacter();
        if (code == juce::KeyPress::leftKey) turn(-step, 0);
        else if (code == juce::KeyPress::rightKey) turn(step, 0);
        else if (code == juce::KeyPress::upKey) turn(0, -step);
        else if (code == juce::KeyPress::downKey) turn(0, step);
        else if (code == juce::KeyPress::homeKey) goHome();
        else if (sign == '+' || sign == '=') setFocusBy(0.05);
        else if (sign == '-' || sign == '_') setFocusBy(-0.05);
        else return false;
        if (drag_ == Drag::None) endGesture();
        return true;
    }
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    void enablementChanged() override {
        drag_ = Drag::None;
        endGesture();
        repaint();
    }

    static juce::String percent(float weight) { return juce::String(juce::roundToInt(weight * 100.0f)) + " %"; }

private:
    enum class Drag { None, Ball, Focus };
    static constexpr float kBack = 0.86f; // size of the far side against the near one

    static float perspective(double z) noexcept { return 1.0f - (1.0f - kBack) * 0.5f * static_cast<float>(1.0 - z); }
    static float nearness(double z) noexcept { return static_cast<float>(z * 0.5 + 0.5); } // 0 far .. 1 near
    static Position legal(Position p) noexcept {
        const auto wrap = [](double v) { return std::isfinite(v) ? std::remainder(v, 360.0) : 0.0; };
        return {wrap(p.rotation), wrap(p.tilt), std::isfinite(p.focus) ? juce::jlimit(0.0, 1.0, p.focus) : 0.0};
    }
    bool usable(const juce::MouseEvent& e) const { return isEnabled() && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu(); }
    static juce::String letter(int slot) { return juce::String::charToString(static_cast<juce::juce_wchar>('A' + slot)); }

    // ---- State ----
    void refresh() {
        std::array<bool, IrSphere::kSlots> plays{};
        int n = 0;
        for (size_t i = 0; i < plays.size(); ++i) {
            plays[i] = slots_[i].plays;
            order_[i] = plays[i] ? n++ : -1;
        }
        places_ = IrSphere::places(n);
        weights_ = IrSphere::weights(plays, position_.rotation, position_.tilt, position_.focus);
        juce::String said = on_ ? "On." : "Off.";
        for (int i = 0; i < IrSphere::kSlots; ++i)
            if (plays[static_cast<size_t>(i)]) said << " " << letter(i) << " " << percent(weights_[static_cast<size_t>(i)]) << ".";
        setDescription(said);
        repaint();
    }
    void change(Position p) {
        p = legal(p);
        if (p == position_) return;
        if (!gesture_) {
            gesture_ = true;
            if (onGesture) onGesture(true);
        }
        position_ = p;
        refresh();
        if (onChange) onChange(position_);
    }
    void endGesture() {
        if (std::exchange(gesture_, false) && onGesture) onGesture(false);
    }
    void turn(double right, double down) {
        auto p = position_;
        // Upside down the rotation axis points the other way: the glass still follows the hand.
        p.rotation += std::cos(juce::degreesToRadians(p.tilt)) >= 0.0 ? right : -right;
        p.tilt += down;
        change(p);
    }
    void setFocusBy(double d) {
        auto p = position_;
        p.focus += d;
        change(p);
    }
    void focusFrom(float x) {
        auto p = position_;
        p.focus = (x - bar_.getX()) / bar_.getWidth();
        change(p);
    }
    void goHome() { change(home_); }

    IrSphere::Vec seen(int slot) const {
        const int n = order_[static_cast<size_t>(slot)];
        return n < 0 ? IrSphere::Vec{} : IrSphere::turned(places_.at[static_cast<size_t>(n)], position_.rotation, position_.tilt);
    }

    // ---- Paint ----
    juce::Colour neon(float near01) const {
        if (!on_) return tokens::text::muted;
        return tokens::accent::cyberPurple.interpolatedWith(tokens::accent::neonCyan, juce::jlimit(0.0f, 1.0f, near01 * 1.5f - 0.35f));
    }
    juce::Rectangle<float> ball() const { return juce::Rectangle<float>(radius_ * 2, radius_ * 2).withCentre(centre_); }

    // The glass does not move while the ball turns, and its large gradients are most of the paint time: it is kept as a picture at
    // the pixels of the screen, painted again only for another size, scale or On / Off.
    struct Still {
        juce::Image image;
        float scale = 0.0f;
        bool on = false;
    };
    template <class Paint>
    void still(juce::Graphics& g, Still& s, Paint&& paintIt) const {
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const auto area = ball().expanded(18.0f).getSmallestIntegerContainer(); // the halo and the shadow under the ball
        const int size = juce::jmax(1, static_cast<int>(std::ceil(static_cast<float>(area.getWidth()) * scale)));
        if (s.image.getWidth() != size || !juce::exactlyEqual(s.scale, scale) || s.on != on_) {
            s = {juce::Image(juce::Image::ARGB, size, size, true), scale, on_};
            juce::Graphics to(s.image);
            to.addTransform(juce::AffineTransform::translation(-area.getPosition().toFloat()).scaled(scale));
            paintIt(to);
        }
        g.drawImageTransformed(s.image, juce::AffineTransform::scale(1.0f / scale).translated(area.getPosition().toFloat()));
    }

    void paintGlassBack(juce::Graphics& g) const {
        g.setGradientFill({juce::Colours::black.withAlpha(0.55f), centre_.x, centre_.y + radius_ + 8.0f, juce::Colours::transparentBlack,
                           centre_.x + radius_ * 0.8f, centre_.y + radius_ + 8.0f, true});
        g.fillEllipse(juce::Rectangle<float>(radius_ * 1.6f, 16.0f).withCentre({centre_.x, centre_.y + radius_ + 8.0f}));
        if (on_) {
            const float out = radius_ + 16.0f;
            juce::ColourGradient halo(juce::Colours::transparentBlack, centre_, juce::Colours::transparentBlack, centre_.translated(out, 0), true);
            halo.addColour(radius_ * 0.97f / out, tokens::accent::neonCyan.withAlpha(0.20f));
            g.setGradientFill(halo);
            g.fillEllipse(juce::Rectangle<float>(out * 2, out * 2).withCentre(centre_));
        }
        juce::ColourGradient body(on_ ? juce::Colour(0xff1b2433) : juce::Colour(0xff1a1c21), centre_.translated(-radius_ * 0.3f, -radius_ * 0.4f),
                                  tokens::surface::bgBase, centre_.translated(radius_ * 0.75f, radius_ * 0.85f), true);
        body.addColour(0.55, on_ ? juce::Colour(0xff10141f) : juce::Colour(0xff121317));
        g.setGradientFill(body);
        g.fillEllipse(ball());
    }

    void paintGlassFront(juce::Graphics& g) const {
        // Light gathers at the rim of a glass ball and leaves the middle clear.
        const auto edge = on_ ? tokens::accent::neonCyan : tokens::text::muted;
        juce::ColourGradient rim(edge.withAlpha(0.0f), centre_, edge.withAlpha(on_ ? 0.34f : 0.14f), centre_.translated(radius_, 0), true);
        rim.addColour(0.72, edge.withAlpha(0.02f));
        g.setGradientFill(rim);
        g.fillEllipse(ball());
        g.setGradientFill({edge.withAlpha(on_ ? 0.95f : 0.40f), centre_.translated(-radius_ * 0.6f, -radius_ * 0.8f),
                           (on_ ? tokens::accent::cyberPurple : edge).withAlpha(on_ ? 0.75f : 0.20f), centre_.translated(radius_ * 0.6f, radius_ * 0.8f), false});
        g.drawEllipse(ball().reduced(0.7f), 1.4f);
        // The reflection of a lamp, upper left.
        juce::Graphics::ScopedSaveState keep(g);
        g.addTransform(juce::AffineTransform::rotation(-0.62f, centre_.x, centre_.y));
        g.addTransform(juce::AffineTransform::scale(1.0f, 0.36f, centre_.x, centre_.y - radius_ * 0.78f));
        const auto lamp = centre_.translated(0, -radius_ * 0.78f);
        const float size = radius_ * 0.46f;
        juce::ColourGradient shine(juce::Colours::white.withAlpha(on_ ? 0.30f : 0.11f), lamp, juce::Colours::white.withAlpha(0.0f), lamp.translated(size, 0), true);
        shine.addColour(0.55, juce::Colours::white.withAlpha(on_ ? 0.13f : 0.05f));
        g.setGradientFill(shine);
        g.fillEllipse(juce::Rectangle<float>(size * 2, size * 2).withCentre(lamp));
    }

    // Three circles that belong to the ball and turn with it. `front`: the half nearer to the viewer. They stand askew on the ball:
    // seen straight on, in the first position, they would be a flat cross.
    void paintLines(juce::Graphics& g, bool front) const {
        juce::Path p;
        constexpr int kSteps = 72;
        for (int axis = 0; axis < 3; ++axis) {
            bool down = false;
            for (int i = 0; i <= kSteps; ++i) {
                const double a = juce::MathConstants<double>::twoPi * i / kSteps, c = std::cos(a), s = std::sin(a);
                const auto on = IrSphere::turned(axis == 0 ? IrSphere::Vec{0, c, s} : axis == 1 ? IrSphere::Vec{c, 0, s} : IrSphere::Vec{c, s, 0}, -28.0, 22.0);
                const auto v = IrSphere::turned(on, position_.rotation, position_.tilt);
                if ((v.z >= 0.0) != front) { down = false; continue; }
                const float r = radius_ * perspective(v.z);
                const juce::Point<float> at(centre_.x + r * static_cast<float>(v.x), centre_.y - r * static_cast<float>(v.y));
                if (down) p.lineTo(at); else p.startNewSubPath(at);
                down = true;
            }
        }
        g.setColour((on_ ? tokens::accent::neonCyan : tokens::text::muted).withAlpha((front ? 0.24f : 0.09f) * (on_ ? 1.0f : 0.6f)));
        g.strokePath(p, juce::PathStrokeType(front ? 1.1f : 0.8f));
    }

    float pointRadius(double z) const { return radius_ * juce::jmap(nearness(z), 0.062f, 0.135f); }

    // Slots of one half of the ball, the farthest first.
    int byDepth(std::array<int, IrSphere::kSlots>& out, bool front) const {
        int n = 0;
        for (int i = 0; i < IrSphere::kSlots; ++i)
            if (order_[static_cast<size_t>(i)] >= 0 && (seen(i).z >= 0.0) == front) out[static_cast<size_t>(n++)] = i;
        std::sort(out.begin(), out.begin() + n, [this](int a, int b) { return seen(a).z < seen(b).z; });
        return n;
    }

    void paintPoints(juce::Graphics& g, bool front) const {
        std::array<int, IrSphere::kSlots> order{};
        const int count = byDepth(order, front);
        for (int n = 0; n < count; ++n) {
            const int slot = order[static_cast<size_t>(n)];
            double z = 0;
            const auto c = pointOf(slot, &z);
            const float near01 = nearness(z), r = pointRadius(z), share = weights_[static_cast<size_t>(slot)];
            const auto col = on_ && !inks_[static_cast<size_t>(slot)].isTransparent() ? inks_[static_cast<size_t>(slot)] : neon(near01);
            const auto disc = juce::Rectangle<float>(r * 2, r * 2).withCentre(c);
            if (on_) { // the glow is the sound: it grows with the percentage
                const float glow = r * (1.5f + 1.3f * std::sqrt(share));
                g.setGradientFill({col.withAlpha(0.18f + 0.50f * share), c, col.withAlpha(0.0f), c.translated(glow, 0), true});
                g.fillEllipse(juce::Rectangle<float>(glow * 2, glow * 2).withCentre(c));
            }
            const float light = on_ ? juce::jmap(near01, 0.30f, 1.0f) : juce::jmap(near01, 0.16f, 0.42f);
            const auto base = tokens::surface::bgBase.interpolatedWith(col, light);
            g.setGradientFill({base.interpolatedWith(juce::Colours::white, 0.45f * light), c.translated(-r * 0.35f, -r * 0.4f), base.darker(0.55f),
                               c.translated(r * 0.8f, r * 0.9f), true});
            g.fillEllipse(disc);
            g.setColour(col.withAlpha(0.25f + 0.65f * light));
            g.drawEllipse(disc, 1.0f);
            g.setColour(near01 > 0.5f && on_ ? tokens::surface::bgBase : tokens::text::primary.withAlpha(on_ ? 0.80f : 0.65f));
            g.setFont(tokens::typography::displayFont(std::max(11.0f, r * 1.45f), true));
            g.drawText(letter(slot), disc.expanded(4.0f), juce::Justification::centred, false);
        }
    }

    // The names stand under their points, nearer ones first; a farther one that would cover something is left out: the list has it.
    void paintLabels(juce::Graphics& g) const {
        std::array<juce::Rectangle<float>, IrSphere::kSlots * 2> taken;
        size_t used = 0;
        std::array<int, IrSphere::kSlots> order{};
        for (const bool front : {true, false})
            for (int n = byDepth(order, front); --n >= 0;) {
                double z = 0;
                const auto c = pointOf(order[static_cast<size_t>(n)], &z);
                const float r = pointRadius(z);
                taken[used++] = juce::Rectangle<float>(r * 2, r * 2).withCentre(c).reduced(r * 0.15f);
            }
        for (const bool front : {true, false})
            for (int n = byDepth(order, front); --n >= 0;) {
                const int slot = order[static_cast<size_t>(n)];
                double z = 0;
                const auto c = pointOf(slot, &z);
                const float near01 = nearness(z), r = pointRadius(z), size = juce::jmap(near01, 10.0f, 13.0f);
                const auto& name = slots_[static_cast<size_t>(slot)].name;
                const auto font = nameFont(name, size, near01 > 0.5f);
                const auto text = cut(name, font, radius_ * 0.95f);
                if (text.isEmpty()) continue;
                const float w = juce::GlyphArrangement::getStringWidth(font, text) + 8.0f, h = size + 2.0f;
                auto box = juce::Rectangle<float>(w, h).withCentre({c.x, c.y + r + 3.0f + h * 0.5f});
                if (box.getBottom() > static_cast<float>(getHeight()) - 2.0f) box.setY(c.y - r - 3.0f - h);
                box.setX(juce::jlimit(2.0f, std::max(2.0f, list_.getX() - 6.0f - w), box.getX()));
                if (std::any_of(taken.begin(), taken.begin() + static_cast<std::ptrdiff_t>(used), [&box](const auto& t) { return t.intersects(box); })) continue;
                taken[used++] = box;
                g.setColour(tokens::surface::bgBase.withAlpha(0.60f));
                g.fillRoundedRectangle(box, 3.0f);
                g.setColour(tokens::text::primary.withAlpha(on_ ? juce::jmap(near01, 0.62f, 1.0f) : 0.50f));
                g.setFont(font);
                g.drawText(text, box, juce::Justification::centred, false);
            }
    }

    void paintList(juce::Graphics& g) const {
        auto area = list_;
        const float dim = on_ ? 1.0f : 0.55f;
        auto head = area.removeFromTop(20.0f);
        g.setFont(tokens::typography::displayFont(15.0f, true, 0.10f));
        g.setColour(tokens::text::primary.withAlpha(dim));
        g.drawText("IR BALL", head, juce::Justification::centredLeft, false);
        g.setFont(tokens::typography::monoFont(12.0f, true));
        g.setColour(on_ ? tokens::accent::neonCyanBright : tokens::text::muted);
        g.drawText(on_ ? "ON" : "OFF", head, juce::Justification::centredRight, false);
        area.removeFromTop(6.0f);

        const float row = std::min(34.0f, area.getHeight() / static_cast<float>(IrSphere::kSlots));
        for (int i = 0; i < IrSphere::kSlots; ++i) {
            const auto& s = slots_[static_cast<size_t>(i)];
            const float share = weights_[static_cast<size_t>(i)];
            auto line = area.removeFromTop(row);
            const auto track = line.removeFromBottom(3.0f);
            line.removeFromBottom(2.0f);
            const float ink = dim * (s.plays ? 1.0f : 0.50f);
            g.setFont(tokens::typography::displayFont(16.0f, true));
            g.setColour((s.plays && on_ ? tokens::accent::neonCyan : tokens::text::secondary).withAlpha(ink));
            g.drawText(letter(i), line.removeFromLeft(17.0f), juce::Justification::centredLeft, false);
            g.setFont(tokens::typography::monoFont(13.0f, true));
            g.setColour(tokens::text::primary.withAlpha(ink));
            g.drawText(s.plays ? percent(share) : juce::String::fromUTF8("\xe2\x80\x94"), line.removeFromRight(48.0f), juce::Justification::centredRight, false);
            const auto font = nameFont(s.name, 14.0f, false);
            g.setFont(font);
            g.setColour(tokens::text::secondary.withAlpha(ink));
            g.drawText(s.name.isEmpty() ? juce::String("empty") : cut(s.name, font, line.getWidth() - 4.0f), line, juce::Justification::centredLeft, false);
            g.setColour(tokens::surface::metalBrushed.withAlpha(0.9f));
            g.fillRoundedRectangle(track, 1.5f);
            if (s.plays && share > 0.002f) {
                g.setColour(neon(1.0f).withAlpha(on_ ? 0.90f : 0.35f));
                g.fillRoundedRectangle(track.withWidth(std::max(3.0f, track.getWidth() * share)), 1.5f);
            }
        }

        g.setFont(tokens::typography::displayFont(14.0f, true, 0.08f));
        g.setColour(tokens::text::secondary.withAlpha(dim));
        g.drawText("FOCUS", focusText_, juce::Justification::centredLeft, false);
        g.setFont(tokens::typography::monoFont(13.0f, true));
        g.setColour(tokens::text::primary.withAlpha(dim));
        const auto focus = static_cast<float>(position_.focus);
        g.drawText(percent(focus), focusText_, juce::Justification::centredRight, false);
        const auto groove = bar_.withSizeKeepingCentre(bar_.getWidth(), 5.0f);
        g.setColour(tokens::surface::metalBrushed);
        g.fillRoundedRectangle(groove, 2.5f);
        const auto ink = on_ ? tokens::accent::neonCyan : tokens::text::muted;
        g.setColour(ink.withAlpha(on_ ? 0.85f : 0.35f));
        g.fillRoundedRectangle(groove.withWidth(std::max(5.0f, groove.getWidth() * focus)), 2.5f);
        const auto knob = juce::Rectangle<float>(11.0f, 11.0f).withCentre({juce::jmap(focus, bar_.getX() + 5.5f, bar_.getRight() - 5.5f), bar_.getCentreY()});
        g.setColour(on_ ? tokens::text::primary : tokens::text::muted);
        g.fillEllipse(knob);
        g.setColour(ink.withAlpha(0.8f));
        g.drawEllipse(knob, 1.2f);
    }

    // Barlow Condensed has no Cyrillic: such a name is set in the mono face, which has it.
    static juce::Font nameFont(const juce::String& name, float size, bool bold) {
        for (auto c = name.getCharPointer(); !c.isEmpty(); ++c)
            if (*c >= 0x370 && *c < 0x2000) return tokens::typography::monoFont(size * 0.88f, bold);
        return tokens::typography::displayFont(size, bold, 0.02f);
    }
    // A long name loses its middle: the end tells the takes apart.
    static juce::String cut(const juce::String& text, const juce::Font& font, float width) {
        const auto fits = [&](const juce::String& t) { return juce::GlyphArrangement::getStringWidth(font, t) <= width; };
        if (fits(text)) return text;
        for (int n = text.length() - 1; n > 2; --n)
            if (const auto t = text.substring(0, n / 2).trimEnd() + juce::String::fromUTF8("\xe2\x80\xa6") + text.substring(text.length() - (n - n / 2)).trimStart(); fits(t)) return t;
        return {};
    }

    juce::Colour backdrop_;
    Still back_, front_;
    Slots slots_;
    Position position_, home_;
    bool on_ = true, plain_ = false;
    std::array<juce::Colour, IrSphere::kSlots> inks_{};
    IrSphere::Places places_;
    IrSphere::Weights weights_{};
    std::array<int, IrSphere::kSlots> order_{}; // place of a slot among the playing ones, -1: does not play

    juce::Rectangle<float> list_, bar_, focusText_;
    juce::Point<float> centre_, last_;
    float radius_ = 100.0f;
    Drag drag_ = Drag::None;
    bool gesture_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(IrSphereView)
};

} // namespace buzzrig
