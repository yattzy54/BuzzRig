// ShimmerSatelliteEditor — compact UI of the Shimmer & Freeze satellite (v3 stage 14).
//
// Layout follows docs/gojira-measurements/v3/shimmer_freeze.jpeg: title, Freeze and Bypass in the header, five
// knobs (Pitch, Decay, Damping, Duck, Mix) and a footer with preset export/import. The mock-up's spectrum, A/B,
// preset list, Sync/Free and Dual switches have no §4 parameter and are not drawn. Colours/fonts come only from
// buzzrig/ui/DesignTokens.h. Header-only, included by ShimmerSatelliteProcessor users.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/ShimmerSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

namespace buzzrig::satellite {

class ShimmerSatelliteLookAndFeel : public EmbeddedFontLook {
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float startAngle, float endAngle,
                          juce::Slider&) override {
        namespace t = tokens;
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(w), static_cast<float>(h)).reduced(6.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        g.setColour(t::surface::metalDark);
        g.fillEllipse(c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        const float arcR = radius - 3.0f;
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        value.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);
        g.setColour(t::status::ledOff);
        g.strokePath(track, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(t::accent::neonCyan);
        g.strokePath(value, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float capR = radius * 0.66f;
        g.setGradientFill(juce::ColourGradient(t::surface::metalBrushed, c.x, c.y - capR, t::surface::metalGunmetal,
                                               c.x, c.y + capR, false));
        g.fillEllipse(c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f);
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.5f, -capR, 3.0f, capR * 0.5f, 1.0f);
        g.setColour(t::text::primary);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(c.x, c.y));
    }
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override {
        namespace t = tokens;
        const auto r = b.getLocalBounds().toFloat().reduced(1.5f);
        const bool on = b.getToggleState();
        g.setColour(on ? t::accent::neonCyan.withAlpha(0.28f) : t::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
        g.setColour(on ? t::border::active : (highlighted ? t::border::strong : t::border::subtle));
        g.drawRoundedRectangle(r, r.getHeight() * 0.5f, on ? 2.5f : 1.2f);
        g.setColour(on ? t::text::accent : t::text::secondary);
        g.setFont(t::typography::displayFont(15.0f, true, t::typography::labelTracking));
        g.drawText(b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down) override {
        namespace t = tokens;
        const auto r = b.getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(down ? t::surface::metalBrushed : t::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, t::radii::md);
        g.setColour(highlighted ? t::border::active : t::border::strong);
        g.drawRoundedRectangle(r, t::radii::md, 1.0f);
    }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return tokens::typography::displayFont(13.0f, true, 0.08f); }
};

class ShimmerSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ShimmerSatelliteEditor(ShimmerSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        static constexpr const char* ids[kKnobs] = {"pitch", "decay", "damping", "duck", "mix"};
        static constexpr const char* titles[kKnobs] = {"PITCH", "DECAY", "DAMPING", "DUCK", "MIX"};
        static constexpr const char* suffixes[kKnobs] = {" st", " s", " Hz", " %", " %"};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = sliders_[i];
            auto* param = apvts.getParameter(ids[i]);
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 92, 20);
            s.setColour(juce::Slider::textBoxTextColourId, tokens::text::primary);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            addAndMakeVisible(s);
            attach_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, ids[i], s);
            // The attachment installs its own text functions; replace them to get units and short numbers.
            const juce::String suffix = suffixes[i];
            if (i == 0) {
                s.textFromValueFunction = [param, suffix](double v) {
                    return param->getText(param->convertTo0to1(static_cast<float>(v)), 16) + suffix;
                };
                s.valueFromTextFunction = [param](const juce::String& t) {
                    return static_cast<double>(param->convertFrom0to1(param->getValueForText(t.upToFirstOccurrenceOf(" ", false, false))));
                };
            } else {
                const int decimals = i == 1 ? 1 : 0;
                s.textFromValueFunction = [decimals, suffix](double v) {
                    return (decimals > 0 ? juce::String(v, decimals) : juce::String(juce::roundToInt(v))) + suffix;
                };
                s.valueFromTextFunction = [](const juce::String& t) { return t.getDoubleValue(); };
            }
            s.setDoubleClickReturnValue(true, static_cast<double>(param->convertFrom0to1(param->getDefaultValue())));
            s.updateText();
            labels_[i].setText(titles[i], juce::dontSendNotification);
            labels_[i].setJustificationType(juce::Justification::centred);
            labels_[i].setFont(tokens::typography::displayFont(13.0f, true, tokens::typography::labelTracking));
            labels_[i].setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(labels_[i]);
        }
        freeze_.setButtonText("FREEZE");
        bypass_.setButtonText("BYPASS");
        addAndMakeVisible(freeze_);
        addAndMakeVisible(bypass_);
        freezeAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("freeze"), freeze_);
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);

        for (auto* b : {&exportBtn_, &importBtn_}) addAndMakeVisible(*b);
        exportBtn_.setButtonText("EXPORT");
        importBtn_.setButtonText("IMPORT");
        exportBtn_.onClick = [this] { doExport(); };
        importBtn_.onClick = [this] { doImport(); };
        for (auto* l : {&tailLabel_, &statusLabel_}) {
            l->setFont(tokens::typography::monoFont(12.0f));
            l->setColour(juce::Label::textColourId, tokens::text::muted);
            addAndMakeVisible(*l);
        }
        tailLabel_.setJustificationType(juce::Justification::centredRight);
        refreshTail();
        embedSliderBoxFonts(*this);
        setSize(620, 320);
        startTimerHz(8);
    }
    ~ShimmerSatelliteEditor() override {
        stopTimer();
        setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override {
        namespace t = tokens;
        g.fillAll(t::surface::bgBase);
        auto panel = getLocalBounds().toFloat().reduced(t::spacing::sm);
        g.setGradientFill(juce::ColourGradient(t::surface::bgPanelElevated, 0, panel.getY(), t::surface::bgPanel, 0,
                                               panel.getBottom(), false));
        g.fillRoundedRectangle(panel, t::radii::lg);
        g.setColour(t::border::strong);
        g.drawRoundedRectangle(panel, t::radii::lg, 1.2f);
        g.setColour(t::text::primary);
        g.setFont(t::typography::displayFont(22.0f, true, t::typography::labelTracking));
        g.drawText("SHIMMER & FREEZE", 24, 16, 300, 28, juce::Justification::centredLeft);
        g.setColour(t::text::muted);
        g.setFont(t::typography::displayFont(12.0f, false, t::typography::labelTracking));
        g.drawText("BUZZOUTER  /  SATELLITE", 24, 44, 260, 16, juce::Justification::centredLeft);
    }

    void resized() override {
        notices_.setBounds(180, 46, 58, 13);
        auto area = getLocalBounds().reduced(20);
        auto head = area.removeFromTop(48);
        bypass_.setBounds(head.removeFromRight(100).reduced(0, 7));
        head.removeFromRight(10);
        freeze_.setBounds(head.removeFromRight(120).reduced(0, 3));
        auto foot = area.removeFromBottom(30);
        importBtn_.setBounds(foot.removeFromRight(72));
        foot.removeFromRight(6);
        exportBtn_.setBounds(foot.removeFromRight(72));
        statusLabel_.setBounds(foot);
        tailLabel_.setBounds(area.removeFromBottom(24));
        area.removeFromTop(18);
        const int cellW = area.getWidth() / static_cast<int>(kKnobs);
        for (size_t i = 0; i < kKnobs; ++i) {
            auto cell = area.removeFromLeft(cellW);
            labels_[i].setBounds(cell.removeFromTop(20));
            sliders_[i].setBounds(cell);
        }
    }

    // Test hooks.
    juce::Slider& slider(size_t i) { return sliders_[i]; }
    juce::ToggleButton& freezeButton() { return freeze_; }
    juce::ToggleButton& bypassButton() { return bypass_; }
    juce::String tailText() const { return tailLabel_.getText(); }
    void refreshTail() {
        const double s = proc_.getTailLengthSeconds();
        const bool frozen = std::isinf(s);
        tailLabel_.setText(frozen ? juce::String("FROZEN  -  input closed, tail held")
                                  : "TAIL " + juce::String(s, 1) + " s", juce::dontSendNotification);
        tailLabel_.setColour(juce::Label::textColourId, frozen ? tokens::text::accent : tokens::text::muted);
    }

private:
    static constexpr size_t kKnobs = 5;

    void timerCallback() override { refreshTail(); }
    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>("Export Shimmer preset",
                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                           .getChildFile("shimmer-preset.json"),
                                                       "*.json");
        chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this](const juce::FileChooser& fc) {
                                  const auto f = fc.getResult();
                                  if (f == juce::File()) return;
                                  setStatus(f.replaceWithText(proc_.exportPresetJson()) ? "Exported " + f.getFileName()
                                                                                        : "Export failed", false);
                              });
    }
    void doImport() {
        chooser_ = std::make_unique<juce::FileChooser>("Import Shimmer preset", juce::File(), "*.json");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  std::string err;
                                  if (proc_.importPresetJson(f.loadFileAsString(), err))
                                      setStatus("Imported " + f.getFileName(), false);
                                  else
                                      setStatus("Rejected: " + juce::String(err), true);
                              });
    }
    void setStatus(const juce::String& t, bool error) {
        statusLabel_.setColour(juce::Label::textColourId, error ? tokens::status::clipRed : tokens::text::muted);
        statusLabel_.setText(t, juce::dontSendNotification);
    }

    ShimmerSatelliteProcessor& proc_;
    ShimmerSatelliteLookAndFeel laf_;
    std::array<juce::Slider, kKnobs> sliders_;
    std::array<juce::Label, kKnobs> labels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attach_;
    juce::ToggleButton freeze_, bypass_;
    juce::TextButton exportBtn_, importBtn_;
    juce::Label tailLabel_, statusLabel_;
    std::unique_ptr<juce::ButtonParameterAttachment> freezeAttach_, bypassAttach_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
};

inline juce::AudioProcessorEditor* ShimmerSatelliteProcessor::createEditor() { return new ShimmerSatelliteEditor(*this); }

} // namespace buzzrig::satellite
