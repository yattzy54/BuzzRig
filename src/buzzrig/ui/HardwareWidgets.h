#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "BuzzRigLookAndFeel.h"
#include "BuzzOuterBranding.h"
#include "GlassAmp.h"
#include "TipTexts.h"
#include "TipWindow.h"
#include "../dsp/BuzzRigEffects.h"
#include "../KeyStatus.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace buzzrig {

// ============================================================================
// 1. SignalChainNavBar — Minimalist Icon Signal-Chain Strip (Zone 1)
//    Order (R45, R51, R67): PRE-FX | PITCH | SYNTH | NAM | DRIVE | MOD | AMP | EQ | CAB | IR | POST-FX | CREATIVE.
//    Navigation only: the signal chain does not follow the buttons. A tab opens a page, its dot switches its section.
// ============================================================================
class SignalChainNavBar : public juce::Component, public SpotTips {
public:
    enum Tab : int { PreFx = 0, Pitch, Synth, Nam, Drive, Mod, Amp, Eq, Cab, Ir, PostFx, Creative };
    static constexpr int kTabs = Creative + 1;

    static const char* tabLabel(int i) {
        static constexpr const char* labels[kTabs] = {"PRE-FX", "PITCH", "SYNTH", "NAM", "DRIVE", "MOD", "AMP",
                                                      "EQ", "CAB", "IR", "POST-FX", "CREATIVE"};
        return i >= 0 && i < kTabs ? labels[i] : "";
    }
    static juce::Font labelFont() { return tokens::typography::displayFont(12.5f, true, 0.02f); }
    // Screen-printed lettering on the left; on the right the bar is free for the keys of BOOST (24-lead), which every tab shows.
    static juce::Font wordmarkFont() { return tokens::typography::displayFont(26.f, true, 0.045f); }
    static constexpr const char* kWordmark = "BUZZRIG";
    static constexpr int kWordmarkX = 59;

    // Keyboard and screen reader targets of a tab and of its section dot; the mouse is handled as one by the bar.
    struct Key : juce::Component {
        Key(SignalChainNavBar& b, int t, bool p) : bar(b), tab(t), power(p) {
            setInterceptsMouseClicks(false, false);
            setWantsKeyboardFocus(true);
            setHasFocusOutline(true);
        }
        void press() {
            auto& action = power ? bar.onToggleSectionBypass : bar.onSelectTab;
            if (action) action(tab);
        }
        bool keyPressed(const juce::KeyPress& k) override {
            if (!k.isKeyCode(juce::KeyPress::returnKey) && !k.isKeyCode(juce::KeyPress::spaceKey)) return false;
            press();
            return true;
        }
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
            return std::make_unique<juce::AccessibilityHandler>(
                *this, power ? juce::AccessibilityRole::toggleButton : juce::AccessibilityRole::button,
                juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press, [this] { press(); }));
        }
        SignalChainNavBar& bar;
        const int tab;
        const bool power;
    };

    SignalChainNavBar() {
        setRepaintsOnMouseActivity(true);
        for (int i = 0; i < kTabs; ++i) {
            const auto add = [this, i](bool power) {
                auto k = std::make_unique<Key>(*this, i, power);
                k->setComponentID((power ? "navPower." : "navTab.") + juce::String(i));
                k->setTitle(juce::String(tabLabel(i)) + (power ? " section on or off" : " tab"));
                addAndMakeVisible(*k);
                keys_.push_back(std::move(k));
            };
            add(false);
            if (hasSection(i)) add(true);
        }
    }
    void resized() override {
        for (auto& k : keys_) k->setBounds(k->power ? powerArea(k->tab) : getSlotBounds(k->tab).toNearestInt());
    }

    void setActiveTab(int tabIdx) {
        if (activeTab_ != tabIdx) {
            activeTab_ = tabIdx;
            repaint();
        }
    }

    // Tabs with a section switch behind the dot: all but SYNTH, NAM (it goes off with DRIVE) and CREATIVE. CAB and IR share one.
    static bool hasSection(int i) { return i >= 0 && i < Creative && i != Synth && i != Nam; }
    juce::Rectangle<int> powerArea(int i) const { // 24 x 24 in the top right corner of the tab
        const auto s = getSlotBounds(i).toNearestInt();
        return {s.getRight() - 24, s.getY() + 1, 24, 24};
    }
    bool isSectionEnabled(int tab) const { return !hasSection(tab) || secEnabled_[static_cast<size_t>(tab)]; }
    int getActiveTab() const noexcept { return activeTab_; }

    juce::Rectangle<float> getSlotBounds(int i) const {
        constexpr float slotW = 62.0f;
        constexpr float gap = 2.0f;
        constexpr float startX = 192.0f; // clear of the wordmark; ends before the keys of BOOST at 1140 px
        const float x = startX + static_cast<float>(i) * (slotW + gap);
        return juce::Rectangle<float>(x, 2.0f, slotW, static_cast<float>(getHeight()) - 4.0f);
    }

    void setSectionEnabled(int secIdx, bool enabled) {
        if (secIdx >= 0 && secIdx < kTabs && secEnabled_[static_cast<size_t>(secIdx)] != enabled) {
            secEnabled_[static_cast<size_t>(secIdx)] = enabled;
            repaint();
        }
    }

    void setPreEqInMod(bool linked) { preEqInMod_ = linked; } // 10-eq-bypass: only the tip of MOD depends on it

    juce::String getTooltip() override { return tipOf(hoveredSlot_); }
    juce::String tipOf(int tab) const {
        switch (tab) {
            case Synth:    return tips::forControl("tabSynth");
            case PreFx:    return tips::forControl("tabPreFx");
            case Pitch:    return tips::forControl("tabPitch");
            case Drive:    return tips::forControl("tabDrive");
            case Mod:      return tips::forControl(preEqInMod_ ? "tabModLinked" : "tabMod");
            case Amp:      return tips::forParam("ampSecOn");
            case Eq:       return tips::forParam("eqSecOn");
            case Cab:      return tips::forParam("cabSecOn");
            case PostFx:   return tips::forParam("postFxSecOn");
            case Creative: return tips::forControl("tabCreative");
            case Nam:      return tips::forControl("tabNam");
            case Ir:       return tips::forControl("tabIr");
            default:       return {};
        }
    }
    juce::Rectangle<int> tipArea() const override { return getSlotBounds(juce::jmax(0, hoveredSlot_)).toNearestInt(); }

    std::function<void(int tabIdx)> onSelectTab;
    std::function<void(int secIdx)> onToggleSectionBypass;

    void paint(juce::Graphics& g) override {
        const float W = static_cast<float>(getWidth());
        const float H = static_cast<float>(getHeight());

        finish::face(g, getLocalBounds().toFloat(), 1.f, tokens::surface::bgBase);

        g.setColour(tokens::accent::neonCyan);
        for (int i = 0; i < 3; ++i) // the name stands above UI and LICENSES, which are 24 high (16-ui-nav)
            g.drawLine(23.f + static_cast<float>(i) * 8.f, 26.f, 33.f + static_cast<float>(i) * 8.f, 4.f, 5.f);
        g.setColour(tokens::text::primary);
        g.setFont(wordmarkFont());
        g.drawText(kWordmark, kWordmarkX, 0, 130, 30, juce::Justification::centredLeft);

        for (int i = 0; i < kTabs; ++i) {
            const auto slot = getSlotBounds(i);
            const bool active = (i == activeTab_);
            const bool hovered = (i == hoveredSlot_);
            const bool enabled = hasSection(i) ? secEnabled_[static_cast<size_t>(i)] : true;

            const auto key = slot.reduced(1.f, 4.f);
            finish::face(g, key, 3.f, active ? tokens::accent::neonCyan : hovered ? tokens::surface::metalBrushed : tokens::surface::bgPanel);
            const auto col = active ? tokens::surface::bgBase : enabled ? tokens::text::primary : tokens::text::muted;
            g.setColour(col);
            g.setFont(labelFont());
            g.drawText(tabLabel(i), key.withTrimmedTop(27.f), juce::Justification::centred);
            const auto iconBox = slot.withSizeKeepingCentre(22.f,22.f).translated(0.f,-6.f);
            drawSectionIcon(g, i, iconBox, col);

            // Diagonal slash if section is bypassed
            if (hasSection(i) && !enabled) {
                g.setColour(tokens::text::muted.withAlpha(0.8f));
                g.drawLine(iconBox.getX() - 2.0f, iconBox.getBottom() + 2.0f,
                           iconBox.getRight() + 2.0f, iconBox.getY() - 2.0f, 1.3f);
            }

            // The section dot, always there: lit when the section runs, hollow when it does not (the slash says it too)
            if (hasSection(i)) {
                const auto dot = getBypassDotCenter(i);
                const auto ink = active ? tokens::surface::bgBase : enabled ? tokens::accent::neonCyan : tokens::text::muted;
                g.setColour(ink);
                if (enabled) g.fillEllipse(dot.x - 3.5f, dot.y - 3.5f, 7.0f, 7.0f);
                else g.drawEllipse(dot.x - 3.5f, dot.y - 3.5f, 7.0f, 7.0f, 1.3f);
            }

        }

        // Bottom hairline
        g.setColour(tokens::border::subtle);
        g.drawHorizontalLine(static_cast<int>(H - 1.0f), 0.0f, W);
    }

    void mouseMove(const juce::MouseEvent& e) override {
        int found = -1;
        for (int i = 0; i < kTabs; ++i) {
            if (getSlotBounds(i).contains(e.position)) {
                found = i;
                break;
            }
        }
        if (found != hoveredSlot_) {
            hoveredSlot_ = found;
            setMouseCursor(found >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override {
        if (hoveredSlot_ != -1) {
            hoveredSlot_ = -1;
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        for (int i = 0; i < kTabs; ++i) {
            if (getSlotBounds(i).contains(e.position)) {
                if (hasSection(i) && (e.mods.isRightButtonDown() || powerArea(i).toFloat().contains(e.position))) {
                    if (onToggleSectionBypass)
                        onToggleSectionBypass(i);
                    return;
                }
                if (onSelectTab)
                    onSelectTab(i);
                return;
            }
        }
    }

private:
    juce::Point<float> getBypassDotCenter(int i) const {
        const auto s = getSlotBounds(i);
        return {s.getRight() - 9.0f, s.getY() + 10.0f};
    }

    void drawSectionIcon(juce::Graphics& g, int i, juce::Rectangle<float> b, juce::Colour col) const {
        g.setColour(col);
        const float stroke = 1.5f;
        const auto c = b.getCentre();

        // Icon ids: 0 pedal, 1 stompbox, 2 amp head, 3 speaker, 4 sliders, 5 time, 7 keys (synth), 8 grid (creative),
        // 9 note with up / down arrow (pitch), 10 two waves (modulation). Order below = enum Tab.
        static constexpr int kIconOfTab[kTabs] = {0, 9, 7, 11, 1, 10, 2, 4, 3, 12, 5, 8};
        switch (kIconOfTab[i]) {
            case 0: { // Expression Pedal (PRE-FX)
                const auto r = juce::Rectangle<float>(c.x - 9.0f, b.getY() + 1.0f, 18.0f, b.getHeight() - 2.0f);
                g.drawRoundedRectangle(r, 2.5f, stroke);
                g.drawRoundedRectangle(r.reduced(3.5f, 3.5f).withHeight(r.getHeight() * 0.48f), 1.5f, 1.1f);
                g.fillEllipse(c.x - 1.8f, r.getBottom() - 6.0f, 3.6f, 3.6f);
                break;
            }
            case 1: { // Drive Stompbox with Waveform
                const auto r = juce::Rectangle<float>(c.x - 9.0f, b.getY() + 1.0f, 18.0f, b.getHeight() - 2.0f);
                g.drawRoundedRectangle(r, 2.5f, stroke);
                juce::Path wave;
                wave.startNewSubPath(r.getX() + 3.0f, c.y - 2.0f);
                wave.lineTo(r.getX() + 6.0f, c.y - 2.0f);
                wave.lineTo(r.getX() + 8.0f, c.y - 7.0f);
                wave.lineTo(r.getX() + 10.5f, c.y + 3.0f);
                wave.lineTo(r.getX() + 12.5f, c.y - 2.0f);
                wave.lineTo(r.getRight() - 3.0f, c.y - 2.0f);
                g.strokePath(wave, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.drawHorizontalLine(static_cast<int>(r.getBottom() - 5.0f), r.getX() + 4.0f, r.getRight() - 4.0f);
                break;
            }
            case 2: { // Amp Head
                const auto r = juce::Rectangle<float>(b.getX() - 1.0f, c.y - 7.5f, b.getWidth() + 2.0f, 15.0f);
                g.drawRoundedRectangle(r, 2.0f, stroke);
                g.drawHorizontalLine(static_cast<int>(c.y - 1.5f), r.getX() + 2.0f, r.getRight() - 2.0f);
                for (int k = 0; k < 4; ++k)
                    g.fillEllipse(r.getX() + 4.5f + static_cast<float>(k) * 5.2f, c.y + 1.5f, 2.6f, 2.6f);
                break;
            }
            case 3: { // Cab Speaker Circle
                const float rad = std::min(b.getWidth(), b.getHeight()) * 0.48f;
                g.drawEllipse(c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f, stroke);
                g.drawEllipse(c.x - rad * 0.45f, c.y - rad * 0.45f, rad * 0.9f, rad * 0.9f, 1.3f);
                g.fillEllipse(c.x - 1.6f, c.y - 1.6f, 3.2f, 3.2f);
                break;
            }
            case 4: { // 9-Band EQ (3 Vertical Sliders)
                const float xs[3] = {c.x - 8.5f, c.x, c.x + 8.5f};
                const float ys[3] = {c.y - 4.0f, c.y + 4.0f, c.y - 2.0f};
                for (int k = 0; k < 3; ++k) {
                    g.drawLine(xs[k], b.getY() + 2.0f, xs[k], b.getBottom() - 2.0f, 1.3f);
                    g.setColour(juce::Colour{0xff0e0f13});
                    g.fillEllipse(xs[k] - 3.2f, ys[k] - 3.2f, 6.4f, 6.4f);
                    g.setColour(col);
                    g.drawEllipse(xs[k] - 3.2f, ys[k] - 3.2f, 6.4f, 6.4f, 1.4f);
                }
                break;
            }
            case 5: { // Post-FX Time / Hourglass Pedal
                const auto r = juce::Rectangle<float>(c.x - 9.0f, b.getY() + 1.0f, 18.0f, b.getHeight() - 2.0f);
                g.drawRoundedRectangle(r, 2.5f, stroke);
                juce::Path hg;
                hg.startNewSubPath(c.x - 4.5f, c.y - 6.0f);
                hg.lineTo(c.x + 4.5f, c.y - 6.0f);
                hg.lineTo(c.x - 4.5f, c.y + 4.5f);
                hg.lineTo(c.x + 4.5f, c.y + 4.5f);
                hg.closeSubPath();
                g.strokePath(hg, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case 7: { // Synth keys
                const auto r = juce::Rectangle<float>(c.x - 10.0f, c.y - 7.5f, 20.0f, 15.0f);
                g.drawRoundedRectangle(r, 2.0f, stroke);
                for (int k = 1; k < 4; ++k) {
                    const float x = r.getX() + 5.0f * static_cast<float>(k);
                    g.drawVerticalLine(static_cast<int>(x), c.y, r.getBottom() - 1.0f);
                    g.fillRect(x - 1.5f, r.getY() + 1.0f, 3.0f, 7.0f);
                }
                break;
            }
            case 8: { // Creative step grid
                for (int row = 0; row < 3; ++row)
                    for (int col2 = 0; col2 < 3; ++col2) {
                        const juce::Rectangle<float> cell(c.x - 9.0f + 6.5f * static_cast<float>(col2), c.y - 9.0f + 6.5f * static_cast<float>(row), 5.0f, 5.0f);
                        if ((row + 2 * col2) % 3 == 0) g.fillRect(cell); else g.drawRect(cell, 1.0f);
                    }
                break;
            }
            case 9: { // Pitch: a note and a two-way arrow
                const float nx = c.x - 5.0f;
                g.fillEllipse(nx - 4.5f, c.y + 3.0f, 7.0f, 5.5f);
                g.drawLine(nx + 2.0f, c.y + 5.5f, nx + 2.0f, c.y - 8.0f, stroke);
                g.drawLine(nx + 2.0f, c.y - 8.0f, nx + 6.0f, c.y - 4.0f, stroke);
                const float ax = c.x + 7.0f;
                g.drawLine(ax, c.y - 7.0f, ax, c.y + 7.0f, stroke);
                juce::Path heads;
                heads.addTriangle(ax - 3.2f, c.y - 4.5f, ax + 3.2f, c.y - 4.5f, ax, c.y - 9.0f);
                heads.addTriangle(ax - 3.2f, c.y + 4.5f, ax + 3.2f, c.y + 4.5f, ax, c.y + 9.0f);
                g.fillPath(heads);
                break;
            }
            case 10: { // Modulation: two sine waves, a quarter period apart
                for (int k = 0; k < 2; ++k) {
                    juce::Path wave;
                    const float mid = c.y - 4.0f + 8.0f * static_cast<float>(k);
                    for (int n = 0; n <= 20; ++n) {
                        const float x = c.x - 10.0f + static_cast<float>(n);
                        const float y = mid - 3.5f * std::sin(juce::MathConstants<float>::twoPi * (static_cast<float>(n) / 14.0f + 0.25f * static_cast<float>(k)));
                        if (n == 0) wave.startNewSubPath(x, y); else wave.lineTo(x, y);
                    }
                    g.strokePath(wave, juce::PathStrokeType(k == 0 ? stroke : 1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                break;
            }
            case 11: { // NAM: one captured wave on a baseline
                juce::Path wave;
                wave.startNewSubPath(c.x - 10.0f, c.y + 3.0f);
                wave.quadraticTo(c.x - 7.0f, c.y + 3.0f, c.x - 4.0f, c.y - 8.0f);
                wave.quadraticTo(c.x, c.y + 10.0f, c.x + 4.0f, c.y - 3.0f);
                wave.quadraticTo(c.x + 7.0f, c.y + 3.0f, c.x + 10.0f, c.y + 3.0f);
                g.strokePath(wave, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.fillRect(c.x - 10.0f, c.y + 7.0f, 20.0f, 1.2f);
                break;
            }
            case 12: { // IR: an impulse and its tail
                juce::Path ir;
                ir.startNewSubPath(c.x - 10.0f, c.y);
                ir.lineTo(c.x - 6.0f, c.y);
                ir.lineTo(c.x - 4.0f, c.y - 9.0f);
                ir.lineTo(c.x - 1.5f, c.y + 8.0f);
                ir.lineTo(c.x + 1.0f, c.y - 5.0f);
                ir.lineTo(c.x + 3.5f, c.y + 3.0f);
                ir.lineTo(c.x + 6.0f, c.y);
                ir.lineTo(c.x + 10.0f, c.y);
                g.strokePath(ir, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                break;
            }
            default: break;
        }
    }

    std::vector<std::unique_ptr<Key>> keys_;
    int activeTab_ = Amp;
    int hoveredSlot_ = -1;
    std::array<bool, kTabs> secEnabled_{{true, true, true, true, true, true, true, true, true, true, true, true}};
    bool preEqInMod_ = false;
};

// ============================================================================
// 2. InputModeSwitch — Vertical Stereo / Mono Toggle (Global Bar)
// ============================================================================
class InputModeSwitch : public juce::Component, public juce::SettableTooltipClient {
public:
    void setStereo(bool stereo) {
        if (stereo_ != stereo) {
            stereo_ = stereo;
            repaint();
        }
    }

    std::function<void(bool isStereo)> onToggle;

    void paint(juce::Graphics& g) override {
        g.setColour(tokens::text::muted);
        g.setFont(tokens::typography::displayFont(9.5f, true, tokens::typography::labelTracking));
        g.drawText("INPUT MODE", 0, 0, getWidth(), 14, juce::Justification::centredLeft);

        drawLedJewel(g, {11.0f, 29.0f}, 3.6f, stereo_, tokens::status::ledOn);
        g.setFont(tokens::typography::displayFont(11.0f, stereo_, 0.05f));
        g.setColour(stereo_ ? tokens::text::primary : tokens::text::muted);
        g.drawText("Stereo", 24, 21, getWidth() - 26, 16, juce::Justification::centredLeft);

        drawLedJewel(g, {11.0f, 49.0f}, 3.6f, !stereo_, tokens::status::ledOn);
        g.setFont(tokens::typography::displayFont(11.0f, !stereo_, 0.05f));
        g.setColour(!stereo_ ? tokens::text::primary : tokens::text::muted);
        g.drawText("Mono", 24, 41, getWidth() - 26, 16, juce::Justification::centredLeft);
    }

    void mouseDown(const juce::MouseEvent&) override {
        stereo_ = !stereo_;
        repaint();
        if (onToggle)
            onToggle(stereo_);
    }

private:
    bool stereo_ = false;
};

// ============================================================================
// 2b. KeyStatusIndicator — Studio Gate detector source (08-gate-ui)
//     LED + short label; a click asks the owner to switch Internal <-> Key-Input.
// ============================================================================
class KeyStatusIndicator : public juce::Component, public juce::SettableTooltipClient {
public:
    void setStatus(KeyStatus s) {
        if (status_ != s) {
            status_ = s;
            repaint();
        }
    }
    KeyStatus getStatus() const noexcept { return status_; }

    static juce::String labelFor(KeyStatus s) {
        switch (s) {
            case KeyStatus::StudioOff:        return "STUDIO OFF";
            case KeyStatus::DetectorInternal: return "DETECTOR DI";
            case KeyStatus::NoKeyBus:         return "NO KEY - DI";
            case KeyStatus::KeySilent:        return "KEY SILENT";
            case KeyStatus::KeyActive:        return "KEY IN";
        }
        return {};
    }

    std::function<void()> onClick;

    void paint(juce::Graphics& g) override {
        const bool dim = status_ == KeyStatus::StudioOff;
        juce::Colour led = tokens::status::ledOn;           // detector on DI
        bool lit = !dim;
        if (status_ == KeyStatus::KeyActive)      led = tokens::status::inTune;
        else if (status_ == KeyStatus::KeySilent) led = juce::Colour(0xffffb000);
        else if (status_ == KeyStatus::NoKeyBus)  led = juce::Colour(0xffffb000);

        drawLedJewel(g, {9.0f, getHeight() * 0.5f}, 3.2f, lit, led);
        g.setFont(tokens::typography::displayFont(10.0f, lit, 0.05f));
        g.setColour(lit ? tokens::text::primary : tokens::text::muted);
        g.drawText(labelFor(status_), 20, 0, getWidth() - 20, getHeight(), juce::Justification::centredLeft);
    }

    void mouseDown(const juce::MouseEvent&) override {
        if (onClick)
            onClick();
    }

private:
    KeyStatus status_ = KeyStatus::StudioOff;
};

// ============================================================================
// 3. WowTreadleControl — Expression Pedal Rocker with Diamond-Plate Texture
// ============================================================================
class WowTreadleControl : public juce::Component, public juce::SettableTooltipClient {
public:
    WowTreadleControl() { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); }

    void setValue(float v01) {
        const float clamped = std::clamp(v01, 0.0f, 1.0f);
        if (std::abs(clamped - value_) > 0.002f) {
            value_ = clamped;
            repaint();
        }
    }

    std::function<void(float v01)> onValueChanged;
    std::function<void()> onDragStart, onDragEnd; // press and release; the wheel and a double click come without them

    void paint(juce::Graphics& g) override {
        const auto bounds = getLocalBounds().toFloat().reduced(2.0f);
        drawInsetPanel(g, bounds, tokens::radii::lg, tokens::surface::bgPanel, tokens::border::strong, false);

        // Right-side 14-segment glowing orange LED bar meter
        const auto meterRect = juce::Rectangle<float>(bounds.getRight() - 16.0f, bounds.getY() + 18.0f,
                                                      8.0f, bounds.getHeight() - 36.0f);
        finish::face(g, meterRect, 2.0f, tokens::surface::bgBase, true);
        constexpr int kSegs = 14;
        const float segH = (meterRect.getHeight() - 2.0f * static_cast<float>(kSegs - 1)) / static_cast<float>(kSegs);
        const int litSegs = static_cast<int>(std::round(value_ * static_cast<float>(kSegs)));
        for (int i = 0; i < kSegs; ++i) {
            const float sy = meterRect.getBottom() - static_cast<float>(i + 1) * segH - static_cast<float>(i) * 2.0f;
            const auto seg = juce::Rectangle<float>(meterRect.getX() + 1.0f, sy, meterRect.getWidth() - 2.0f, segH);
            const bool lit = (i < litSegs);
            if (lit) {
                g.setColour(i >= 11 ? tokens::accent::neonCyanBright : tokens::accent::neonCyan);
                g.fillRoundedRectangle(seg, 1.0f);
            } else {
                g.setColour(tokens::status::ledOff);
                g.fillRoundedRectangle(seg, 1.0f);
            }
        }

        // Inner photorealistic hex-grip rocker pad from Image 3
        const auto plate = bounds.reduced(10.0f, 12.0f).withTrimmedRight(16.0f);
        finish::shadow(g,plate,tokens::radii::md);
        const auto& treadleImg = getPedalWowTreadle();
        if (treadleImg.isValid()) {
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(treadleImg, plate, juce::RectanglePlacement::stretchToFit);
            g.setGradientFill(finish::light(plate, juce::Colours::white.withAlpha(0.12f*value_),
                                             juce::Colours::black.withAlpha(0.28f*(1.f-value_))));
            g.fillRoundedRectangle(plate,tokens::radii::md);
            finish::bevel(g,plate,tokens::radii::md);
        } else {
            drawHexMeshFill(g, plate, tokens::radii::md, 78.0f, 0.85f, 0.08f + value_ * 0.14f, tokens::accent::neonCyan);
        }
        g.setColour(tokens::border::strong);
        g.drawRoundedRectangle(plate, tokens::radii::md, 1.4f);

        // Monospace % readout pill at bottom center
        const auto pill = juce::Rectangle<float>(plate.getCentreX() - 28.0f, plate.getBottom() - 26.0f, 56.0f, 18.0f);
        drawInsetPanel(g, pill, tokens::radii::sm, tokens::surface::bgBase.withAlpha(0.88f), tokens::border::active.withAlpha(0.6f), false);
        g.setColour(tokens::accent::neonCyanBright);
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.drawText(juce::String(static_cast<int>(std::round(value_ * 100.0f))) + "%", pill, juce::Justification::centred);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        dragStartY_ = e.y;
        dragStartVal_ = value_;
        if (onDragStart) onDragStart();
    }
    void mouseUp(const juce::MouseEvent&) override { if (onDragEnd) onDragEnd(); }

    void mouseDrag(const juce::MouseEvent& e) override {
        const float dy = static_cast<float>(dragStartY_ - e.y);
        const float next = std::clamp(dragStartVal_ + dy / std::max(80.0f, static_cast<float>(getHeight()) * 0.72f), 0.0f, 1.0f);
        setValue(next);
        if (onValueChanged) onValueChanged(value_);
    }

    void mouseDoubleClick(const juce::MouseEvent&) override {
        setValue(1.0f);
        if (onValueChanged) onValueChanged(value_);
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override {
        const float next = std::clamp(value_ + wheel.deltaY * 0.12f, 0.0f, 1.0f);
        setValue(next);
        if (onValueChanged) onValueChanged(value_);
    }

private:
    float value_ = 1.0f;
    int dragStartY_ = 0;
    float dragStartVal_ = 1.0f;
};

// ============================================================================
// 4. WowModeSelector — 5-Position Mini Toggle + Mode Rows (WOW Pedal)
// ============================================================================
class WowModeSelector : public juce::Component, public juce::SettableTooltipClient {
public:
    void setMode(int modeIdx) {
        const int clamped = std::clamp(modeIdx, 0, 4);
        if (mode_ != clamped) {
            mode_ = clamped;
            repaint();
        }
    }

    std::function<void(int modeIdx)> onModeSelected;

    void paint(juce::Graphics& g) override {
        static constexpr const char* kLabels[5] = {
            "+2 OCT", "+1 OCT", "-1 OCT", "-2 OCT", "FIFTH +7"
        };

        // Machined industrial mini toggle switch on left
        const float swX = 18.0f;
        const float swY = static_cast<float>(getHeight()) * 0.5f;
        const auto nut = makeHexagonPath({swX, swY}, 11.5f, juce::MathConstants<float>::pi / 6.0f);
        finish::shadow(g,nut);
        juce::ColourGradient nutGrad(juce::Colour{0xff8a919e}, swX - 9.0f, swY - 9.0f,
                                     juce::Colour{0xff282c34}, swX + 9.0f, swY + 9.0f, false);
        g.setGradientFill(nutGrad);
        g.fillPath(nut);
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.strokePath(nut, juce::PathStrokeType(0.8f));
        g.setColour(juce::Colour{0xff08090c});
        g.fillEllipse(swX - 6.8f, swY - 6.8f, 13.6f, 13.6f);
        finish::inner(g,finish::disc({swX,swY},6.8f),6.8f);
        const float norm = static_cast<float>(mode_) / 4.0f;
        const float tipY = swY - 13.5f + norm * 27.0f;
        const float tipX = swX + 2.5f;
        juce::Path bat;
        bat.startNewSubPath(swX - 2.0f, swY);
        bat.lineTo(tipX - 3.6f, tipY);
        bat.lineTo(tipX + 3.6f, tipY);
        bat.lineTo(swX + 2.0f, swY);
        bat.closeSubPath();
        if (mode_ != 2) {
            finish::shadow(g,bat);
            g.setGradientFill(finish::light(bat.getBounds(),juce::Colour(0xffdce1ea),juce::Colour(0xff383c46)));
            g.fillPath(bat);
        }
        finish::lens(g,{tipX,tipY},3.6f,juce::Colour(0xffaab2be));
        g.setColour(juce::Colours::white.withAlpha(0.60f));
        g.fillEllipse(tipX - 1.8f, tipY - 2.2f, 2.4f, 2.4f);

        // 5 vertical mode rows with Industrial Hive LED jewels
        const float rowH = static_cast<float>(getHeight()) / 5.0f;
        for (int i = 0; i < 5; ++i) {
            const float y = static_cast<float>(i) * rowH;
            const bool active = (i == mode_);
            const float dotX = 44.0f;
            const float dotY = y + rowH * 0.5f;

            drawLedJewel(g, {dotX, dotY}, 3.0f, active, tokens::status::ledOn);

            g.setColour(active ? tokens::text::primary : tokens::text::secondary.withAlpha(0.72f));
            g.setFont(tokens::typography::displayFont(11.0f, active, 0.08f));
            g.drawText(kLabels[i], 56, static_cast<int>(y), getWidth() - 58, static_cast<int>(rowH),
                       juce::Justification::centredLeft);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        int next = mode_;
        if (e.x < 36) {
            next = (mode_ + 1) % 5;
        } else {
            const float rowH = static_cast<float>(getHeight()) / 5.0f;
            next = std::clamp(static_cast<int>(static_cast<float>(e.y) / rowH), 0, 4);
        }
        if (next != mode_) {
            mode_ = next;
            repaint();
            if (onModeSelected) onModeSelected(mode_);
        }
    }

private:
    int mode_ = 1;
};

// ============================================================================
// 4b. EqModeSelector — 4-Way Segmented Switch (CLASSIC / API / SSL / NEVE)
// ============================================================================
class EqModeSelector : public juce::Component, public juce::SettableTooltipClient {
public:
    EqModeSelector() { setMouseCursor(juce::MouseCursor::PointingHandCursor); }

    void setMode(int modeIdx) {
        const int clamped = std::clamp(modeIdx, 0, 3);
        if (mode_ != clamped) {
            mode_ = clamped;
            repaint();
        }
    }

    int getMode() const noexcept { return mode_; }

    std::function<void(int modeIdx)> onModeSelected;
    std::function<void()> onPicked; // a press on any model, the chosen one too (16-ui-mod-eq: back from the Pre-EQ)
    // Aside: another rack is shown. No model is marked as shown; a dot says which one plays.
    void setAside(bool aside) {
        if (aside != aside_) {
            aside_ = aside;
            repaint();
        }
    }

    static juce::Colour accentForMode(int modeIdx) noexcept {
        switch (std::clamp(modeIdx, 0, 3)) {
            case 0:  return juce::Colour{0xff54dfed}; // Classic: studio cyan
            case 2:  return juce::Colour{0xfff2c94c}; // SSL 4000: console gold
            case 3:  return juce::Colour{0xffe8654f}; // Neve 1073: warm Neve red
            default: return juce::Colour{0xff5ba4f5}; // API 550B: cobalt-steel blue
        }
    }

    void paint(juce::Graphics& g) override {
        static constexpr const char* kLabels[4] = {"CLASSIC", "AMERICAN EQ", "BRITISH CONSOLE", "BRITISH VINTAGE"};
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        drawInsetPanel(g, bounds, tokens::radii::md, tokens::surface::bgBase, tokens::border::strong, false);

        for (int i = 0; i < 4; ++i) {
            const float left = bounds.getWidth() * kEdges[i], right = bounds.getWidth() * kEdges[i + 1];
            const auto seg = juce::Rectangle<float>(bounds.getX() + left, bounds.getY(), right - left, bounds.getHeight()).reduced(1.5f);
            const bool active = (i == mode_) && !aside_;
            if (aside_ && i == mode_) {
                g.setColour(accentForMode(i));
                g.fillEllipse(seg.getX() + 3.0f, seg.getCentreY() - 2.5f, 5.0f, 5.0f);
            }
            const bool hovered = (i == hovered_);
            const auto accent = accentForMode(i);

            if (active) {
                g.setColour(accent.withAlpha(0.20f));
                g.fillRoundedRectangle(seg, 2.5f);
                g.setColour(accent.withAlpha(0.75f));
                g.drawRoundedRectangle(seg, 2.5f, 1.0f);
                g.setColour(accent);
                g.fillRect(seg.getX() + 6.0f, seg.getBottom() - 2.0f, seg.getWidth() - 12.0f, 1.6f);
            } else if (hovered) {
                g.setColour(juce::Colours::white.withAlpha(0.06f));
                g.fillRoundedRectangle(seg, 2.5f);
            }

            if (i > 0) {
                g.setColour(tokens::border::subtle.withAlpha(0.65f));
                g.drawVerticalLine(static_cast<int>(std::round(bounds.getX() + left)),
                                   bounds.getY() + 4.0f, bounds.getBottom() - 4.0f);
            }

            g.setColour(active ? tokens::text::primary : (hovered ? tokens::text::secondary : tokens::text::muted));
            g.setFont(tokens::typography::displayFont(9.5f, active, 0.03f));
            g.drawText(kLabels[i], seg.toNearestInt(), juce::Justification::centred);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        const int next = segmentAt(e.x);
        if (onPicked) onPicked();
        if (next != mode_) {
            mode_ = next;
            repaint();
            if (onModeSelected) onModeSelected(mode_);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override {
        const int next = segmentAt(e.x);
        if (next != hovered_) {
            hovered_ = next;
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override {
        if (hovered_ != -1) {
            hovered_ = -1;
            repaint();
        }
    }

private:
    bool aside_ = false;
    static constexpr float kEdges[5] = {0.0f, 0.165f, 0.405f, 0.71f, 1.0f}; // as wide as the names need
    int segmentAt(int x) const noexcept {
        int i = 3;
        while (i > 0 && static_cast<float>(x) < static_cast<float>(getWidth()) * kEdges[i]) --i;
        return i;
    }
    int mode_ = 1;
    int hovered_ = -1;
};

// ============================================================================
// 5. DualSpeakerStack — Amp Head + 2x12 Dual Speaker Cabinet w/ Draggable Mics
// ============================================================================
class DualSpeakerStack : public juce::Component, public SpotTips {
public:
    DualSpeakerStack() = default;

    void setAmp(int ch, bool on) {
        ch = std::clamp(ch, 0, glass::kAmps - 1);
        if (ampChannel_ == ch && ampOn_ == on) return;
        ampChannel_ = ch;
        ampOn_ = on;
        repaint(getAmpHeadRect().getSmallestIntegerContainer());
    }
    size_t headPictureBytes() const { return head_.pictureBytes(); }

    void setCabA(bool enabled, float pos01, float dist01, const juce::String& name,
                 int presetIdx = 2, bool isCustomIr = false) {
        const bool dirty = (cabAOn_ != enabled || std::abs(posA_ - pos01) > 0.002f ||
                            std::abs(distA_ - dist01) > 0.002f || cabAName_ != name ||
                            presetA_ != presetIdx || customA_ != isCustomIr);
        cabAOn_ = enabled;
        posA_ = std::clamp(pos01, 0.0f, 1.0f);
        distA_ = std::clamp(dist01, 0.0f, 1.0f);
        cabAName_ = name;
        presetA_ = presetIdx;
        customA_ = isCustomIr;
        if (dirty) repaint();
    }

    void setCabB(bool enabled, float pos01, float dist01, const juce::String& name,
                 int presetIdx = 1, bool isCustomIr = false) {
        const bool dirty = (cabBOn_ != enabled || std::abs(posB_ - pos01) > 0.002f ||
                            std::abs(distB_ - dist01) > 0.002f || cabBName_ != name ||
                            presetB_ != presetIdx || customB_ != isCustomIr);
        cabBOn_ = enabled;
        posB_ = std::clamp(pos01, 0.0f, 1.0f);
        distB_ = std::clamp(dist01, 0.0f, 1.0f);
        cabBName_ = name;
        presetB_ = presetIdx;
        customB_ = isCustomIr;
        if (dirty) repaint();
    }

    std::function<void(float pos, float dist)> onMicAChanged;
    std::function<void(float pos, float dist)> onMicBChanged;
    std::function<void(int mic)> onMicGrabbed; // before the first change
    std::function<void()> onMicReleased;
    std::function<void()> onAmpHeadClicked;

    void paint(juce::Graphics& g) override {
        const auto headRect = getAmpHeadRect();
        const auto cabRect  = getCabinetRect();

        // ---- Amp head: the picture of the AMP page. A click opens that tab ----
        head_.draw(g, headRect, ampChannel_, ampOn_);

        // Riveted steel corner armor bumpers
        auto drawCorners = [&](juce::Rectangle<float> r) {
            constexpr float cs = 14.0f;
            for (auto corner : {juce::Point<float>(r.getX(), r.getY()),
                                juce::Point<float>(r.getRight() - cs, r.getY()),
                                juce::Point<float>(r.getX(), r.getBottom() - cs),
                                juce::Point<float>(r.getRight() - cs, r.getBottom() - cs)}) {
                finish::face(g, {corner.x,corner.y,cs,cs}, 2.5f, juce::Colour{0xff2c3038});
                g.setColour(juce::Colours::black.withAlpha(0.45f));
                g.drawRoundedRectangle(corner.x, corner.y, cs, cs, 2.5f, 0.8f);
                drawSocketScrew(g, {corner.x + cs * 0.5f, corner.y + cs * 0.5f}, 2.4f);
            }
        };
        const bool isBuzzCab = (presetA_ == 3 || presetB_ == 3 || customA_ || customB_);

        // ---- Lower 2x12 Dual Speaker Cabinet ----
        drawBrushedMetalPanel(g, cabRect,
                              isBuzzCab ? juce::Colour{0xff14161b} : juce::Colour{0xff181a20},
                              isBuzzCab ? juce::Colour{0xff08090c} : juce::Colour{0xff0c0d11},
                              8.0f, 0.05f);
        drawCorners(cabRect);

        // Inner speaker baffle
        const auto baffle = cabRect.reduced(18.0f, 18.0f);
        finish::face(g, baffle, 4.0f, tokens::surface::bgBase, true);
        if (isBuzzCab) {
            g.setColour(tokens::accent::neonCyan.withAlpha(0.55f));
            g.drawRoundedRectangle(baffle, 4.0f, 1.4f);
        } else {
            g.setColour(tokens::border::subtle);
            g.drawRoundedRectangle(baffle, 4.0f, 1.0f);
        }

        // Draw Speaker A (left) and Speaker B (right)
        const auto spkA = getSpeakerCenter(0);
        const auto spkB = getSpeakerCenter(1);
        const float coneR = getSpeakerRadius();

        drawSpeakerCone(g, spkA, coneR, cabAOn_, customA_);
        drawSpeakerCone(g, spkB, coneR, cabBOn_, customB_);

        // Draw Draggable 3D Microphones on Speaker A (Dynamic 57) and Speaker B (Condenser 414)
        drawDynamicMic(g, spkA, coneR, posA_, distA_, cabAOn_);
        drawCondenserMic(g, spkB, coneR, posB_, distB_, cabBOn_);

        // Loaded cab captions + Custom IR pill badges at bottom of baffle
        auto drawCabCaption = [&](juce::Point<float> spk, bool enabled, int presetIdx, bool isCustom, const juce::String& name) {
            const float cy = baffle.getBottom() - 22.0f;
            if (isCustom) {
                const auto pill = juce::Rectangle<float>(spk.x - 36.0f, cy - 16.0f, 72.0f, 13.0f);
                finish::face(g, pill, 3.0f, palette::kBuzzYellow.withAlpha(0.20f));
                g.setColour(palette::kBuzzYellow);
                g.setFont(tokens::typography::displayFont(8.0f));
                g.drawText("CUSTOM IR", pill, juce::Justification::centred);
            }
            const juce::String cap = (!isCustom && presetIdx == 3)
                                         ? "BUZZ 4x12 • LOAD .WAV"
                                         : name;
            g.setFont(tokens::typography::monoFont(9.5f, true));
            g.setColour(enabled ? (isCustom ? palette::kCyan : palette::kTextSecondary)
                                : palette::kTextMuted.withAlpha(0.5f));
            g.drawText(cap, static_cast<int>(spk.x - coneR), static_cast<int>(cy),
                       static_cast<int>(coneR * 2.0f), 16, juce::Justification::centred, true);
        };
        drawCabCaption(spkA, cabAOn_, presetA_, customA_, cabAName_);
        drawCabCaption(spkB, cabBOn_, presetB_, customB_, cabBName_);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (getAmpHeadRect().contains(e.position)) {
            if (onAmpHeadClicked) onAmpHeadClicked();
            return;
        }
        const float dA = getSpeakerCenter(0).getDistanceFrom(e.position);
        const float dB = getSpeakerCenter(1).getDistanceFrom(e.position);
        const float r = getSpeakerRadius() * 1.15f;
        draggingMic_ = dA <= r && dA <= dB ? 0 : dB <= r ? 1 : -1;
        if (draggingMic_ < 0) return;
        if (onMicGrabbed) onMicGrabbed(draggingMic_);
        updateMicFromPoint(draggingMic_, e.position);
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (draggingMic_ == 0 || draggingMic_ == 1)
            updateMicFromPoint(draggingMic_, e.position);
    }

    void mouseUp(const juce::MouseEvent&) override {
        if (draggingMic_ >= 0 && onMicReleased) onMicReleased();
        draggingMic_ = -1;
    }

    void mouseMove(const juce::MouseEvent& e) override { hovered_ = spotAt(e.position); }
    void mouseExit(const juce::MouseEvent&) override { hovered_ = Spot::None; }
    juce::String getTooltip() override {
        return hovered_ == Spot::None ? juce::String()
             : tips::forControl(hovered_ == Spot::Head ? "stackHead" : hovered_ == Spot::MicA ? "stackMicA" : "stackMicB");
    }
    juce::Rectangle<int> tipArea() const override {
        if (hovered_ == Spot::Head) return getAmpHeadRect().toNearestInt();
        const float r = getSpeakerRadius();
        return juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre(getSpeakerCenter(hovered_ == Spot::MicB ? 1 : 0)).toNearestInt();
    }

private:
    enum class Spot { None, Head, MicA, MicB };
    Spot hovered_ = Spot::None;
    Spot spotAt(juce::Point<float> at) const { // as mouseDown()
        if (getAmpHeadRect().contains(at)) return Spot::Head;
        const float dA = getSpeakerCenter(0).getDistanceFrom(at), dB = getSpeakerCenter(1).getDistanceFrom(at);
        const float r = getSpeakerRadius() * 1.15f;
        return dA <= r && dA <= dB ? Spot::MicA : dB <= r ? Spot::MicB : Spot::None;
    }

    juce::Rectangle<float> getAmpHeadRect() const {
        const float W = static_cast<float>(getWidth());
        const float H = static_cast<float>(getHeight());
        return juce::Rectangle<float>(12.0f, 4.0f, W - 24.0f, H * 0.30f);
    }

    juce::Rectangle<float> getCabinetRect() const {
        const auto head = getAmpHeadRect();
        const float W = static_cast<float>(getWidth());
        const float H = static_cast<float>(getHeight());
        return juce::Rectangle<float>(6.0f, head.getBottom() + 8.0f, W - 12.0f, H - head.getBottom() - 14.0f);
    }

    float getSpeakerRadius() const {
        const auto cab = getCabinetRect().reduced(22.0f);
        return std::min(cab.getWidth() * 0.23f, cab.getHeight() * 0.41f);
    }

    juce::Point<float> getSpeakerCenter(int idx) const {
        const auto cab = getCabinetRect().reduced(18.0f);
        const float cx = cab.getX() + cab.getWidth() * (idx == 0 ? 0.265f : 0.735f);
        const float cy = cab.getCentreY() - 8.0f;
        return {cx, cy};
    }

    void updateMicFromPoint(int idx, juce::Point<float> pt) {
        const auto c = getSpeakerCenter(idx);
        const float r = getSpeakerRadius();
        const float pos = std::clamp((pt.x - c.x) / (r * 0.88f), 0.0f, 1.0f);
        const float dist = std::clamp((pt.y - (c.y - r * 0.55f)) / (r * 1.10f), 0.0f, 1.0f);
        if (idx == 0) {
            posA_ = pos;
            distA_ = dist;
            if (onMicAChanged) onMicAChanged(posA_, distA_);
        } else {
            posB_ = pos;
            distB_ = dist;
            if (onMicBChanged) onMicBChanged(posB_, distB_);
        }
        repaint();
    }

    void drawSpeakerCone(juce::Graphics& g, juce::Point<float> c, float r, bool enabled, bool isCustomIr = false) const {
        const float a = enabled ? 1.0f : 0.35f;

        // Outer gasket frame
        g.setColour(juce::Colour{0xff181a20}.withAlpha(a));
        g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        g.setColour(juce::Colour{0xff2e323c}.withAlpha(a));
        g.drawEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f, 2.0f);

        // 8 socket-head mounting screws
        for (int i = 0; i < 8; ++i) {
            const float ang = static_cast<float>(i) * (juce::MathConstants<float>::twoPi / 8.0f) + 0.39f;
            const float sx = c.x + std::cos(ang) * (r * 0.94f);
            const float sy = c.y + std::sin(ang) * (r * 0.94f);
            drawSocketScrew(g, {sx, sy}, 2.6f);
        }

        // Ribbed paper cone gradient
        const float coneR = r * 0.87f;
        juce::ColourGradient coneGrad(juce::Colour{0xff2a2d35}.withAlpha(a), c.x - coneR * 0.25f, c.y - coneR * 0.25f,
                                      juce::Colour{0xff0e1014}.withAlpha(a), c.x + coneR, c.y + coneR, true);
        g.setGradientFill(coneGrad);
        g.fillEllipse(c.x - coneR, c.y - coneR, coneR * 2.0f, coneR * 2.0f);

        for (float f : {0.86f, 0.77f, 0.68f, 0.59f, 0.50f, 0.41f}) {
            const float rr = r * f;
            g.setColour(juce::Colours::white.withAlpha(0.055f * a));
            g.drawEllipse(c.x - rr, c.y - rr, rr * 2.0f, rr * 2.0f, 1.0f);
        }

        // Dust cap
        const float capR = r * 0.28f;
        juce::ColourGradient capGrad(juce::Colour{0xff20232a}.withAlpha(a), c.x - capR * 0.3f, c.y - capR * 0.3f,
                                     juce::Colour{0xff090a0d}.withAlpha(a), c.x + capR, c.y + capR, true);
        g.setGradientFill(capGrad);
        g.fillEllipse(c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.08f * a));
        g.drawEllipse(c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f, 1.0f);

        // Glowing BuzzÖuter gold/cyan collar ring around dust cap when a Custom IR is loaded
        if (isCustomIr) {
            g.setColour(palette::kBuzzYellow.withAlpha(0.26f * a));
            g.drawEllipse(c.x - capR - 2.5f, c.y - capR - 2.5f, (capR + 2.5f) * 2.0f, (capR + 2.5f) * 2.0f, 3.0f);
            g.setColour(palette::kBuzzYellow.withAlpha(0.85f * a));
            g.drawEllipse(c.x - capR - 1.5f, c.y - capR - 1.5f, (capR + 1.5f) * 2.0f, (capR + 1.5f) * 2.0f, 1.2f);
        }
    }

    void drawDynamicMic(juce::Graphics& g, juce::Point<float> c, float r, float pos, float dist, bool enabled) const {
        const float mx = c.x + pos * r * 0.80f;
        const float my = c.y - r * 0.42f + dist * r * 0.88f;
        const float scale = 1.0f - dist * 0.16f;
        const float a = enabled ? 1.0f : 0.32f;

        juce::Graphics::ScopedSaveState ss(g);
        g.addTransform(juce::AffineTransform::scale(scale).rotated(-0.55f).translated(mx, my));

        // Cast shadow
        g.setColour(juce::Colours::black.withAlpha(0.5f * a));
        g.fillRoundedRectangle(-7.0f, -18.0f, 18.0f, 44.0f, 4.0f);

        // Body
        juce::ColourGradient bGrad(juce::Colour{0xff5c6270}.withAlpha(a), -8.0f, 0.0f,
                                   juce::Colour{0xff1a1d24}.withAlpha(a), 8.0f, 0.0f, false);
        g.setGradientFill(bGrad);
        g.fillRoundedRectangle(-7.5f, -14.0f, 15.0f, 38.0f, 3.0f);

        // Grille capsule
        g.setColour(juce::Colour{0xff262a32}.withAlpha(a));
        g.fillRoundedRectangle(-8.5f, -22.0f, 17.0f, 12.0f, 3.0f);
        g.setColour(palette::kCyan.withAlpha(0.65f * a));
        g.drawHorizontalLine(-11, -7.5f, 7.5f);
    }

    void drawCondenserMic(juce::Graphics& g, juce::Point<float> c, float r, float pos, float dist, bool enabled) const {
        const float mx = c.x + pos * r * 0.80f;
        const float my = c.y - r * 0.42f + dist * r * 0.88f;
        const float scale = 1.0f - dist * 0.16f;
        const float a = enabled ? 1.0f : 0.32f;

        juce::Graphics::ScopedSaveState ss(g);
        g.addTransform(juce::AffineTransform::scale(scale).translated(mx, my));

        // Cast shadow
        g.setColour(juce::Colours::black.withAlpha(0.5f * a));
        g.fillRoundedRectangle(-10.0f, -22.0f, 26.0f, 52.0f, 5.0f);

        // Lower body
        juce::ColourGradient bGrad(juce::Colour{0xff4e535e}.withAlpha(a), -11.0f, 0.0f,
                                   juce::Colour{0xff191c22}.withAlpha(a), 11.0f, 0.0f, false);
        g.setGradientFill(bGrad);
        g.fillRoundedRectangle(-11.0f, -2.0f, 22.0f, 28.0f, 3.0f);

        // Golden-bronze condenser mesh head
        juce::ColourGradient mGrad(juce::Colour{0xff9f8454}.withAlpha(a), -10.0f, -24.0f,
                                   juce::Colour{0xff4e4129}.withAlpha(a), 10.0f, 0.0f, false);
        g.setGradientFill(mGrad);
        g.fillRoundedRectangle(-11.0f, -25.0f, 22.0f, 24.0f, 4.0f);
        g.setColour(juce::Colours::black.withAlpha(0.35f * a));
        for (float y = -21.0f; y < -2.0f; y += 4.0f)
            g.drawHorizontalLine(static_cast<int>(y), -10.0f, 10.0f);
    }

    GlassAmpHead head_;
    int ampChannel_ = 2;
    bool ampOn_ = true;
    bool cabAOn_ = true, cabBOn_ = true;
    int presetA_ = 2, presetB_ = 1;
    bool customA_ = false, customB_ = false;
    float posA_ = 0.22f, distA_ = 0.15f;
    float posB_ = 0.45f, distB_ = 0.25f;
    juce::String cabAName_{"CAB A"}, cabBName_{"CAB B"};
    int draggingMic_ = -1;
};

// ============================================================================
// 7. TunerOverlay — Floating Chromatic Tuner Modal (Toggled from Footer)
// ============================================================================
class TunerOverlay : public juce::Component {
public:
    TunerOverlay() {
        closeBtn_.setButtonText("X");
        closeBtn_.getProperties().set("btnStyle", "ghost");
        closeBtn_.setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
        closeBtn_.onClick = [this] {
            setVisible(false);
            if (onClose) onClose();
        };
        tips::fill(closeBtn_, tips::forControl("tunerClose"));
        addAndMakeVisible(closeBtn_);
    }

    void setReading(const ChromaticTuner::Reading& r) {
        reading_ = r;
        if (isVisible()) repaint();
    }

    std::function<void()> onClose;

    void paint(juce::Graphics& g) override {
        const auto bounds = getLocalBounds().toFloat().reduced(2.0f);
        finish::shadow(g, bounds, 8.f);
        finish::face(g, bounds, 8.0f, juce::Colour{0xff12141a}.withAlpha(0.96f));
        g.setColour(juce::Colour{0xff343946});
        g.drawRoundedRectangle(bounds, 8.0f, 1.2f);

        static constexpr const char* kNotes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        const bool valid = reading_.valid;
        const bool inTune = valid && std::abs(reading_.cents) <= 4.0f;
        const juce::Colour col = !valid ? palette::kTextMuted
                                        : (inTune ? palette::kEmerald : palette::kAmber);

        juce::String noteStr = "--";
        if (valid && reading_.midiNote > 0) {
            const int pc = ((reading_.midiNote % 12) + 12) % 12;
            const int oct = (reading_.midiNote / 12) - 1;
            noteStr = juce::String(kNotes[pc]) + juce::String(oct);
        }

        // Title
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(10.5f, true, tokens::typography::labelTracking));
        g.drawText("CHROMATIC TUNER", bounds.withHeight(24.0f).reduced(14.0f, 0.0f), juce::Justification::centredLeft);

        // Big Note Readout
        g.setColour(col);
        g.setFont(tokens::typography::displayFont(36.0f, true, 0.06f));
        g.drawText(noteStr, bounds.withTrimmedTop(24.0f).withHeight(44.0f), juce::Justification::centred);

        // Cent Scale
        const auto scale = juce::Rectangle<float>(bounds.getX() + 26.0f, bounds.getY() + 74.0f, bounds.getWidth() - 52.0f, 22.0f);
        const float midX = scale.getCentreX();
        finish::face(g, scale, 4.0f, juce::Colour{0xff090a0d}, true);
        g.setColour(palette::kBorder);
        g.drawRoundedRectangle(scale, 4.0f, 0.8f);

        for (int c = -50; c <= 50; c += 10) {
            const float x = midX + (static_cast<float>(c) / 50.0f) * (scale.getWidth() * 0.46f);
            g.setColour(c == 0 ? palette::kEmerald : palette::kTextMuted.withAlpha(0.45f));
            g.drawVerticalLine(static_cast<int>(x), scale.getY() + (c == 0 ? 2.0f : 6.0f), scale.getBottom() - (c == 0 ? 2.0f : 6.0f));
        }

        if (valid) {
            const float norm = std::clamp(reading_.cents / 50.0f, -1.0f, 1.0f);
            const float nx = midX + norm * (scale.getWidth() * 0.46f);
            g.setColour(col.withAlpha(0.30f));
            g.fillRoundedRectangle(std::min(midX, nx), scale.getY() + 2.0f,
                                   std::max(2.0f, std::abs(nx - midX)), scale.getHeight() - 4.0f, 2.0f);
            g.setColour(col);
            g.fillRoundedRectangle(nx - 2.0f, scale.getY() + 1.0f, 4.0f, scale.getHeight() - 2.0f, 2.0f);
        }

        // Hz & Cents footer
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::monoFont(11.0f, true));
        const juce::String info = valid
            ? (juce::String(reading_.freqHz, 1) + " Hz    "
               + (reading_.cents >= 0.0f ? "+" : "") + juce::String(reading_.cents, 1) + " ct")
            : "PLAY A STRING...";
        g.drawText(info, bounds.withTrimmedTop(102.0f).withHeight(22.0f), juce::Justification::centred);
    }

    void resized() override {
        closeBtn_.setBounds(getWidth() - 30, 6, 22, 20);
    }

private:
    juce::TextButton closeBtn_;
    ChromaticTuner::Reading reading_;
};

} // namespace buzzrig
