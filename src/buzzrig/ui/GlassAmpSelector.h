// GlassAmpSelector — the amp / cabinet selector at the bottom of the window, with the tubes of each amp as its sign
// (16-amp-glass). Replaces RigQuickSwitcher with the same calls: a click on the head selects the amp, a click on the cabinet
// or the name selects the cabinet, the chain links both. Behind the four stand the three types that are planned (R63,
// 16-ui-amp-types): they say so and change nothing. 1140 x 780 canvas: bounds().
#pragma once

#include "GlassAmp.h"
#include "TipTexts.h"
#include "TipWindow.h"

namespace buzzrig {

class GlassAmpSelector : public juce::Component, public SpotTips {
public:
    std::function<void(int)> onSelectAmp, onSelectCab;
    std::function<void()> onToggleLink;
    std::function<void(const juce::String&)> onPlanned; // the name of a type that is not there yet

    static constexpr int kPlanned = 3;
    static constexpr std::array<const char*, kPlanned> kPlannedName{"NAM AMP", "PIEZO", "SECOND AMP"};
    static juce::Rectangle<int> plannedArea(int i) { return {48 + 76 * (glass::kAmps + i), 6, 68, 46}; }

    GlassAmpSelector() {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        for (int i = 0; i < glass::kAmps; ++i) tubes_[static_cast<size_t>(i)] = juce::Drawable::parseSVGPath(glass::kAmp[static_cast<size_t>(i)].glyph);
    }
    static juce::Rectangle<int> bounds() { return {280, 675, 580, 67}; }

    void setState(int amp, int cab, bool linked) {
        amp = juce::jlimit(0, glass::kAmps - 1, amp);
        if (cab >= glass::kAmps) cab = -1; // a microphone cabinet belongs to none of the amps
        if (amp == amp_ && cab == cab_ && linked == linked_) return;
        amp_ = amp;
        cab_ = cab;
        linked_ = linked;
        repaint();
    }

    juce::String getTooltip() override {
        if (hover_.link) return tips::forParam("ampCabLink");
        if (hover_.planned >= 0) return juce::String(kPlannedName[static_cast<size_t>(hover_.planned)]) + " is planned: it changes nothing yet";
        if (hover_.slot < 0) return {};
        return hover_.cab ? tips::forControl("rigCab") : tips::forParam("ampChannel");
    }
    juce::Rectangle<int> tipArea() const override {
        if (hover_.planned >= 0) return plannedArea(hover_.planned);
        return hover_.link ? juce::Rectangle<int>(0, 0, kLinkW, getHeight()) : slotArea(0).getUnion(slotArea(2)); // one text for all four: from the first place to the last
    }

    // Places from left to right: CLEAN, RHYTHM, BUZZ, LEAD (R39). The numbers of the amps stay: automation and projects use them.
    static constexpr std::array<int, glass::kAmps> kPlace{0, 1, 3, 2};
    // In this component: the part of a slot that selects the amp, and the part that selects the cabinet.
    static juce::Rectangle<int> slotArea(int i) { return {48 + 76 * kPlace[static_cast<size_t>(i)], 5, 68, 60}; }
    static juce::Rectangle<int> ampArea(int i) { return slotArea(i).withHeight(kSplit); }
    static juce::Rectangle<int> cabArea(int i) { return slotArea(i).withTrimmedTop(kSplit); }

    void paint(juce::Graphics& g) override {
        using namespace glass;
        const float h = static_cast<float>(getHeight());
        juce::Path panel;
        panel.addRoundedRectangle(4.5f, 0.5f, 571.0f, h + 8.0f, 7.0f); // open at the footer
        g.setColour(juce::Colour(0xe8090b0e));
        g.fillPath(panel);
        g.setColour(tokens::border::subtle);
        g.strokePath(panel, juce::PathStrokeType(1.0f));

        g.setColour(linked_ || hover_.link ? tokens::accent::neonCyan : tokens::text::muted);
        for (int i = 0; i < 2; ++i) g.drawRoundedRectangle(14.0f + 9.0f * static_cast<float>(i), 26.0f, 13.0f, 8.0f, 4.0f, 1.7f);

        for (int i = 0; i < kAmps; ++i) {
            const auto& amp = kAmp[static_cast<size_t>(i)];
            const float x = static_cast<float>(slotArea(i).getX());
            const bool ampOn = i == amp_, cabOn = i == cab_;
            const auto box = [&](juce::Rectangle<float> r, bool on, bool hovered) {
                g.setColour(juce::Colour(on ? 0xff0d1216 : 0xff15181d));
                g.fillRoundedRectangle(r, 3.0f);
                g.setColour(on ? juce::Colour(amp.neon) : hovered ? tokens::text::secondary : tokens::border::strong);
                g.drawRoundedRectangle(r, 3.0f, 1.3f);
                g.setColour(on ? juce::Colour(amp.neon) : juce::Colour(0xff8d96a5)); // for the sign inside
            };
            box({x + 3.0f, 6.0f, 62.0f, 20.0f}, ampOn, hover_.slot == i && ! hover_.cab);
            g.strokePath(tubes_[static_cast<size_t>(i)], juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                         juce::AffineTransform::translation(x + 6.0f, 7.0f));
            box({x, 29.0f, 68.0f, 20.0f}, cabOn, hover_.slot == i && hover_.cab);
            for (float dx : {-11.0f, 11.0f}) g.drawEllipse(x + 34.0f + dx - 5.6f, 39.0f - 5.6f, 11.2f, 11.2f, 1.7f);
            Text{x + 34.0f, 62.0f, 12.5f, 0.6f}.draw(g, amp.name, ampOn || cabOn ? tokens::text::primary : tokens::text::muted);
        }
        for (int i = 0; i < kPlanned; ++i) { // one dashed cell: these have no cabinet of their own
            const auto r = plannedArea(i).toFloat();
            juce::Path edge, dashed;
            edge.addRoundedRectangle(r, 3.0f);
            const float dashes[] = {4.0f, 3.0f};
            juce::PathStrokeType(1.2f).createDashedStroke(dashed, edge, dashes, 2);
            g.setColour(hover_.planned == i ? tokens::text::secondary : tokens::border::control);
            g.fillPath(dashed);
            Text{r.getCentreX(), 33.0f, 11.0f, 0.6f}.draw(g, "PLANNED", tokens::text::secondary);
            Text{r.getCentreX(), 62.0f, 12.5f, 0.6f}.draw(g, kPlannedName[static_cast<size_t>(i)], tokens::text::muted);
        }
    }

    void mouseEnter(const juce::MouseEvent& e) override { setHover(at(e.getPosition())); }
    void mouseMove(const juce::MouseEvent& e) override { setHover(at(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setHover({}); }
    void mouseDown(const juce::MouseEvent& e) override {
        const auto spot = at(e.getPosition());
        if (spot.link) { if (onToggleLink) onToggleLink(); }
        else if (spot.planned >= 0) { if (onPlanned) onPlanned(kPlannedName[static_cast<size_t>(spot.planned)]); }
        else if (spot.slot >= 0) { if (const auto& f = spot.cab ? onSelectCab : onSelectAmp) f(spot.slot); }
    }

private:
    static constexpr int kLinkW = 42, kSplit = 23; // the gap between the head and the cabinet is at 21..24 of a slot

    struct Spot {
        int slot = -1;
        bool cab = false, link = false;
        int planned = -1;
        bool operator==(const Spot& o) const { return slot == o.slot && cab == o.cab && link == o.link && planned == o.planned; }
    };
    static Spot at(juce::Point<int> p) {
        if (p.x < kLinkW) return {-1, false, true};
        for (int i = 0; i < glass::kAmps; ++i)
            if (slotArea(i).contains(p)) return {i, cabArea(i).contains(p), false};
        for (int i = 0; i < kPlanned; ++i)
            if (plannedArea(i).contains(p)) return {-1, false, false, i};
        return {};
    }
    void setHover(Spot s) {
        if (s == hover_) return;
        hover_ = s;
        repaint();
    }

    std::array<juce::Path, glass::kAmps> tubes_;
    int amp_ = 0, cab_ = 0;
    bool linked_ = true;
    Spot hover_;
};

} // namespace buzzrig
