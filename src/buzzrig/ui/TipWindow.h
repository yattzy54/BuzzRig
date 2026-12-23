// TipWindow — the tooltips of an editor (16-tooltips): one component inside the window, so it scales with it and cannot
// leave it. JUCE shows no tooltip at all without such a component. The tip stands below or above the control it belongs
// to, never on it, and keeps off the title and the value of a knob.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "DesignTokens.h"

#include <cmath>

namespace buzzrig {

// A control painted as one component with several places: getTooltip() is the text of the place under the pointer, tipArea()
// is that place inside the component.
struct SpotTips : juce::TooltipClient {
    virtual juce::Rectangle<int> tipArea() const = 0;
};

class TipWindow : public juce::TooltipWindow {
public:
    static constexpr int kDelayMs = 700, kMaxTextWidth = 300;
    static constexpr int kPadX = 9, kPadY = 6, kGap = 6, kKnobText = 20; // kKnobText: title above and value below a knob

    explicit TipWindow(juce::Component& parent) : juce::TooltipWindow(&parent, kDelayMs) {
        setComponentID("tip");
        setOpaque(false); // round corners
        setInterceptsMouseClicks(false, false);
        setLookAndFeel(&look_);
    }
    ~TipWindow() override {
        hideTip();
        setLookAndFeel(nullptr);
    }

    // The control whose tip is shown over `c`: itself or the nearest parent that has one (the text box of a slider, a
    // segment of a switch). nullptr: no tip.
    static juce::Component* ownerOf(juce::Component* c, const juce::Component* top) {
        for (; c != nullptr && c != top; c = c->getParentComponent())
            if (auto* client = dynamic_cast<juce::TooltipClient*>(c); client != nullptr && client->getTooltip().isNotEmpty())
                return c;
        return nullptr;
    }

    juce::String getTipFor(juce::Component& c) override {
        auto* owner = ownerOf(&c, getParentComponent());
        if (owner == nullptr) return {};
        over_ = &c;
        if (ignoreForeground)
            return juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown() ? juce::String() : dynamic_cast<juce::TooltipClient&>(*owner).getTooltip();
        return juce::TooltipWindow::getTipFor(*owner); // nothing while a button is down, a menu is open or the host is in the back
    }

    // From the editor's timer. JUCE looks only at what the pointer enters: a tip would stay when a page, a panel, the
    // MIDI Learn layer or a menu appears under a resting pointer.
    void hideIfStale() {
        if (!isVisible()) return;
        auto* parent = getParentComponent();
        if (hit_ == nullptr || parent == nullptr || parent->getComponentAt(anchor_) != hit_
            || hit_->isCurrentlyBlockedByAnotherModalComponent())
            hideTip();
    }

    // Where a tip of this size goes: under `avoid`, else over it, else beside it; centred on `x`, inside `area`.
    static juce::Rectangle<int> place(juce::Point<int> size, juce::Rectangle<int> avoid, int x, juce::Rectangle<int> area) {
        area = area.reduced(4);
        const auto free = avoid.expanded(kGap);
        const auto centred = juce::Rectangle<int>(x - size.x / 2, 0, size.x, size.y).constrainedWithin(area);
        const int y = juce::jlimit(area.getY(), juce::jmax(area.getY(), area.getBottom() - size.y), avoid.getCentreY() - size.y / 2);
        for (const auto& r : {centred.withY(free.getBottom()), centred.withY(free.getY() - size.y),
                              juce::Rectangle<int>(free.getRight(), y, size.x, size.y),
                              juce::Rectangle<int>(free.getX() - size.x, y, size.x, size.y)})
            if (area.contains(r)) return r;
        return centred.withY(free.getBottom()).constrainedWithin(area);
    }

    // What the tip keeps clear of, in the coordinates of the parent.
    static juce::Rectangle<int> areaOf(juce::Component& owner, juce::Component& parent) {
        const auto* spots = dynamic_cast<SpotTips*>(&owner);
        const auto area = parent.getLocalArea(&owner, spots != nullptr ? spots->tipArea() : owner.getLocalBounds());
        return dynamic_cast<juce::Slider*>(&owner) != nullptr ? area.expanded(0, kKnobText) : area;
    }

    static juce::TextLayout layout(const juce::String& text) {
        const juce::Font font = tokens::typography::displayFont(13.0f, false);
        const auto wide = [&font](const juce::String& t) {
            return juce::GlyphArrangement::getStringWidth(font, t) > static_cast<float>(kMaxTextWidth);
        };
        // JUCE drops the end of a word that is wider than the line (a file name): cut it into pieces that fit.
        juce::StringArray words;
        bool cut = false;
        for (auto word : juce::StringArray::fromTokens(text, " ", "")) {
            while (wide(word)) {
                int n = word.length() - 1;
                while (n > 1 && wide(word.substring(0, n))) --n;
                words.add(word.substring(0, n));
                word = word.substring(n);
                cut = true;
            }
            words.add(word);
        }
        juce::AttributedString s;
        s.setJustification(juce::Justification::centredLeft);
        s.setWordWrap(juce::AttributedString::byWord);
        s.append(words.joinIntoString(" "), font, tokens::text::primary);
        juce::TextLayout tl;
        if (cut) tl.createLayout(s, static_cast<float>(kMaxTextWidth)); // the balanced one tries narrower lines
        else tl.createLayoutWithBalancedLineLengths(s, static_cast<float>(kMaxTextWidth));
        return tl;
    }
    static juce::Point<int> sizeOf(const juce::String& text) {
        const auto tl = layout(text);
        return {static_cast<int>(std::ceil(tl.getWidth())) + 2 * kPadX, static_cast<int>(std::ceil(tl.getHeight())) + 2 * kPadY};
    }

    inline static bool ignoreForeground = false; // tests only: their process is never in front

private:
    void mouseDown(const juce::MouseEvent&) override { hideTip(); } // at once: the click may open a menu over the window

    struct Look : juce::LookAndFeel_V4 {
        explicit Look(TipWindow& t) : tip(t) {}
        juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int> at, juce::Rectangle<int> area) override {
            auto& parent = *tip.getParentComponent();
            const auto shows = [&](juce::Component* c) {
                auto* owner = ownerOf(c, &parent);
                return owner != nullptr && dynamic_cast<juce::TooltipClient&>(*owner).getTooltip() == text;
            };
            tip.anchor_ = at;
            tip.hit_ = parent.getComponentAt(at);
            if (!shows(tip.hit_) && shows(tip.over_)) { // the pointer has just left the control it rested on
                tip.hit_ = tip.over_;
                tip.anchor_ = at = parent.getLocalPoint(tip.hit_, tip.hit_->getLocalBounds().getCentre());
            }
            const auto size = sizeOf(text);
            auto* owner = ownerOf(tip.hit_, &parent);
            if (owner == nullptr) return place(size, juce::Rectangle<int>(at, at), at.x, area);
            const auto avoid = areaOf(*owner, parent);
            return place(size, avoid, avoid.getWidth() > size.x ? at.x : avoid.getCentreX(), area);
        }
        void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override {
            const auto r = juce::Rectangle<int>(width, height).toFloat().reduced(0.5f);
            g.setColour(tokens::surface::bgPanelElevated);
            g.fillRoundedRectangle(r, tokens::radii::md);
            g.setColour(tokens::accent::neonCyan.withAlpha(0.6f));
            g.drawRoundedRectangle(r, tokens::radii::md, 1.0f);
            layout(text).draw(g, juce::Rectangle<int>(width, height).reduced(kPadX, kPadY).toFloat());
        }
        TipWindow& tip;
    };

    Look look_{*this};
    juce::Component::SafePointer<juce::Component> over_, hit_; // asked for a tip last; the tip on screen belongs to
    juce::Point<int> anchor_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TipWindow)
};

} // namespace buzzrig
