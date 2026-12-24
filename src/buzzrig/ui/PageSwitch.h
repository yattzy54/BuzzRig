// PageSwitch — pages inside one tab whose modules do not fit at 1140 x 780 (16-ui-shell). The pages lie on the tab; the
// page buttons sit in one place for all tabs, the free strip beside the amp selector (16-ui-tract), so they are children
// of the window's canvas and are shown with their tab. Page 0 is shown first. The shown page is window state only: it is
// not saved with the project.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

#include "buzzrig/ui/BuzzRigLookAndFeel.h"

namespace buzzrig {

class PageSwitch {
public:
    // Of the buttons, in the coordinates of the bar: right of the amp selector (x 392..748, y 675..742) on every tab.
    static constexpr int kRight = 1122, kTop = 697, kHeight = 26, kGap = 6, kWidth = 180;

    struct Entry {
        juce::String buttonId, label, tooltip;
        int width = 0; // 0: an even share; pages with labels of different length set it, together as wide as two buttons
    };

    std::function<void(int)> onChange; // after every show(), also of the page that is already shown

    PageSwitch(juce::Component& tab, juce::Component& bar, const std::vector<Entry>& entries, int radioGroup) {
        for (size_t i = 0; i < entries.size(); ++i) {
            pages_.push_back(std::make_unique<juce::Component>());
            pages_.back()->setInterceptsMouseClicks(false, true);
            tab.addChildComponent(*pages_.back());
        }
        for (size_t i = 0; i < entries.size(); ++i) {
            widths_.push_back(entries[i].width);
            auto b = std::make_unique<juce::TextButton>(entries[i].label);
            b->setComponentID(entries[i].buttonId);
            b->setTooltip(entries[i].tooltip);
            b->setClickingTogglesState(true);
            b->setRadioGroupId(radioGroup);
            b->setColour(juce::TextButton::textColourOffId, tokens::text::muted);
            b->setColour(juce::TextButton::textColourOnId, tokens::text::primary);
            b->setHasFocusOutline(true);
            b->onClick = [this, i] { show(static_cast<int>(i)); };
            bar.addChildComponent(*b);
            buttons_.push_back(std::move(b));
        }
        apply();
    }

    int getNumPages() const noexcept { return static_cast<int>(pages_.size()); }
    int getShownPage() const noexcept { return shown_; }
    juce::Component& page(int i) { return *pages_[static_cast<size_t>(i)]; }

    void layout(juce::Rectangle<int> tabArea) {
        for (auto& p : pages_) p->setBounds(tabArea);
        const int n = getNumPages(), even = n <= 2 ? kWidth : (2 * kWidth + kGap - (n - 1) * kGap) / n; // three share the place of two
        int x = kRight + kGap;
        for (int i = n - 1; i >= 0; --i) {
            const int own = widths_[static_cast<size_t>(i)], width = own > 0 ? own : even;
            x -= width + kGap;
            buttons_[static_cast<size_t>(i)]->setBounds(x, kTop, width, kHeight);
        }
    }

    // The buttons belong to one tab: shown while it is. `from`: the first page that tab offers.
    void setButtonsVisible(bool visible, int from = 0) {
        for (int i = 0; i < getNumPages(); ++i) buttons_[static_cast<size_t>(i)]->setVisible(visible && i >= from);
    }

    void show(int page) {
        shown_ = std::clamp(page, 0, std::max(0, getNumPages() - 1));
        apply();
        if (onChange) onChange(shown_);
    }

private:
    void apply() {
        for (int i = 0; i < getNumPages(); ++i) {
            pages_[static_cast<size_t>(i)]->setVisible(i == shown_);
            buttons_[static_cast<size_t>(i)]->setToggleState(i == shown_, juce::dontSendNotification);
        }
    }

    std::vector<std::unique_ptr<juce::Component>> pages_;
    std::vector<std::unique_ptr<juce::TextButton>> buttons_;
    std::vector<int> widths_;
    int shown_ = 0;
};

} // namespace buzzrig
