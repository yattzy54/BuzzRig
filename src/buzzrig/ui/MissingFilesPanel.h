// MissingFilesPanel - the list of NAM models and IRs that are not where the project says (v3 card 24-relink).
// It only shows and asks: searching, checking and loading are done by the processor through the callbacks.
#pragma once

#include "buzzrig/RelinkSearch.h"
#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/NoticesPanel.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

namespace buzzrig {

class MissingFilesPanel : public juce::Component {
public:
    struct Row {
        MissingFile missing;
        juce::String found; // file waiting for the user's word
        juce::String note;  // why the last search did not help
    };
    std::function<void()> onFolder, onStop, onClose;
    std::function<void(const MissingFile&)> onLocate, onUse;

    MissingFilesPanel() : folder_("FIND IN FOLDER"), stop_("CANCEL"), close_("CLOSE") {
        setComponentID("missingPanel");
        setTitle("Missing files");
        setAlwaysOnTop(true);
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        view_.setViewedComponent(&list_, false);
        view_.setScrollBarsShown(true, false);
        addAndMakeVisible(view_);
        folder_.setComponentID("missingFolder");
        stop_.setComponentID("missingStop");
        close_.setComponentID("missingClose");
        folder_.setTooltip("Choose a folder: it is searched with everything in it, for all files of the list");
        stop_.setTooltip("Leave everything as it is");
        close_.setTooltip("CLOSE: closes the list and stops a search. The MISSING FILES button stays as long as a file is missing");
        folder_.onClick = [this] { if (onFolder) onFolder(); };
        stop_.onClick = [this] { if (onStop) onStop(); };
        close_.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : {&folder_, &stop_, &close_}) addAndMakeVisible(b);
    }

    void show(std::vector<Row> rows, bool searching, const juce::String& message) {
        const bool waiting = std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.found.isNotEmpty(); });
        message_ = message.isNotEmpty() ? message : rows.empty() ? juce::String("All files are in place")
                                                                 : juce::String("The rig plays without them. SAVE keeps the links");
        list_.rows.clear();
        for (auto& r : rows) {
            auto row = std::make_unique<RowView>(std::move(r));
            row->locate.setEnabled(!searching);
            row->locate.onClick = [this, m = row->data.missing] { if (onLocate) onLocate(m); };
            row->use.onClick = [this, m = row->data.missing] { if (onUse) onUse(m); };
            list_.addAndMakeVisible(*row);
            list_.rows.push_back(std::move(row));
        }
        folder_.setEnabled(!searching && !list_.rows.empty());
        stop_.setVisible(searching || waiting);
        resized();
        repaint();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(tokens::surface::bgBase.withAlpha(0.8f));
        const auto r = frame().toFloat();
        g.setColour(tokens::surface::bgPanel);
        g.fillRoundedRectangle(r, tokens::radii::lg);
        g.setColour(tokens::border::strong);
        g.drawRoundedRectangle(r, tokens::radii::lg, 1.2f);
        auto area = frame().reduced(14, 10);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::displayFont(16.0f, true, tokens::typography::labelTracking));
        g.drawText("MISSING FILES", area.removeFromTop(kHeader), juce::Justification::centredLeft);
        g.setColour(tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(13.0f, false, 0.0f));
        g.drawText(message_, area.removeFromBottom(kHeader).withTrimmedRight(230), juce::Justification::centredLeft);
    }
    void resized() override {
        auto area = frame().reduced(14, 10);
        close_.setBounds(area.removeFromTop(kHeader).removeFromRight(64));
        auto bottom = area.removeFromBottom(kHeader);
        folder_.setBounds(bottom.removeFromRight(130));
        bottom.removeFromRight(8);
        stop_.setBounds(bottom.removeFromRight(76));
        area.reduce(0, 8);
        view_.setBounds(area);
        const int w = view_.getWidth() - view_.getScrollBarThickness();
        list_.setSize(w, static_cast<int>(list_.rows.size()) * kRow);
        for (size_t i = 0; i < list_.rows.size(); ++i) list_.rows[i]->setBounds(0, static_cast<int>(i) * kRow, w, kRow - 6);
    }
    void mouseDown(const juce::MouseEvent&) override {} // clicks do not reach the controls underneath

private:
    static constexpr int kHeader = 24, kRow = 66;

    struct RowView : juce::Component, juce::SettableTooltipClient {
        const juce::Colour warn = tokens::status::warning;
        Row data;
        NoticesTextButton locate{"LOCATE"}, use{"USE"};
        explicit RowView(Row r) : data(std::move(r)) {
            locate.setComponentID("missingLocate");
            use.setComponentID("missingUse");
            locate.setTooltip("Choose the file itself");
            use.setTooltip("This project does not know the content of the file, only its name. Use it if it is the right one");
            setTooltip("Was: " + data.missing.path + (data.found.isNotEmpty() ? "\nFound: " + data.found : juce::String()));
            addAndMakeVisible(locate);
            addChildComponent(use);
            use.setVisible(data.found.isNotEmpty());
        }
        void resized() override {
            auto r = getLocalBounds().reduced(8, 0).removeFromRight(76);
            locate.setBounds(r.withSizeKeepingCentre(76, 22).withY(6));
            use.setBounds(r.withSizeKeepingCentre(76, 22).withY(32));
        }
        void paint(juce::Graphics& g) override {
            g.setColour(tokens::surface::bgPanelElevated);
            g.fillRoundedRectangle(getLocalBounds().toFloat(), tokens::radii::sm);
            auto area = getLocalBounds().reduced(10, 4).withTrimmedRight(90);
            auto line = [&](const juce::String& text, juce::Colour colour, float size, bool bold) {
                g.setColour(colour);
                g.setFont(tokens::typography::fontFor(text, tokens::typography::displayFont(size, bold, 0.0f)));
                g.drawText(text, area.removeFromTop(17), juce::Justification::centredLeft, true);
            };
            line((data.missing.ir ? "IR  " : "NAM  ") + data.missing.name + "   -   " + data.missing.places.joinIntoString(", "), tokens::text::primary, 14.0f, true);
            line("Was: " + data.missing.path, tokens::text::secondary, 12.0f, false);
            if (data.found.isNotEmpty()) line("Same name, content not verified: " + data.found, warn, 12.0f, false);
            else line(data.note, warn, 12.0f, false);
        }
    };
    struct List : juce::Component { std::vector<std::unique_ptr<RowView>> rows; };

    juce::Rectangle<int> frame() const {
        const auto r = getLocalBounds().reduced(10);
        return r.withSizeKeepingCentre(juce::jmin(r.getWidth(), 820), juce::jmin(r.getHeight(), 420));
    }

    List list_; // before the viewport that shows it
    juce::Viewport view_;
    NoticesTextButton folder_, stop_, close_;
    juce::String message_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MissingFilesPanel)
};

} // namespace buzzrig
