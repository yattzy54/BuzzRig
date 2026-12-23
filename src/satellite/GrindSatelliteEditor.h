// GrindSatelliteEditor — compact UI of the BOOST // GRIND satellite (v3 stage 07).
//
// Layout follows docs/gojira-measurements/v3/boost.jpeg: mode selector and Bypass on top, four knobs (Grind, Low Cut,
// Mid Boost, Out Trim), the Clip switch and preset Export/Import below. The preset drop-down, meters and response
// thumbnail of the mock-up are not implemented. Colours/fonts come only from buzzrig/ui/DesignTokens.h.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/GrindSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

namespace buzzrig::satellite {

class GrindSatelliteLookAndFeel : public EmbeddedFontLook {
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float startAngle, float endAngle,
                          juce::Slider& s) override {
        namespace t = tokens;
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(w), static_cast<float>(h)).reduced(6.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const bool enabled = s.isEnabled();

        g.setColour(t::surface::metalDark);
        g.fillEllipse(c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour(t::border::strong);
        g.drawEllipse(c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);

        const float arcR = radius - 3.0f;
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        value.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);
        g.setColour(t::status::ledOff);
        g.strokePath(track, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(enabled ? t::accent::neonCyan : t::text::muted);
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
        const auto r = b.getLocalBounds().toFloat().reduced(1.0f);
        const bool on = b.getToggleState();
        g.setColour(on ? t::accent::neonCyan.withAlpha(0.18f) : t::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, t::radii::md);
        g.setColour(on ? t::border::active : (highlighted ? t::border::strong : t::border::subtle));
        g.drawRoundedRectangle(r, t::radii::md, 1.2f);
        g.setColour(on ? t::text::accent : t::text::secondary);
        g.setFont(t::typography::displayFont(14.0f, true, t::typography::labelTracking));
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

class GrindSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit GrindSatelliteEditor(GrindSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        struct K { const char* id; const char* title; const char* suffix; };
        const K knobs[kKnobs] = {{"grind", "GRIT", " %"}, {"low_cut", "LOW CUT", " Hz"},
                                 {"mid_boost", "MID BOOST", " dB"}, {"out_trim", "OUT TRIM", " dB"}};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = sliders_[i];
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 20);
            s.setColour(juce::Slider::textBoxTextColourId, tokens::text::primary);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            addAndMakeVisible(s);
            attach_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, knobs[i].id, s);
            auto* param = apvts.getParameter(knobs[i].id);
            s.setDoubleClickReturnValue(true, static_cast<double>(param->convertFrom0to1(param->getDefaultValue())));
            s.setTextValueSuffix(knobs[i].suffix);
            s.updateText();
            labels_[i].setText(knobs[i].title, juce::dontSendNotification);
            labels_[i].setJustificationType(juce::Justification::centred);
            labels_[i].setFont(tokens::typography::displayFont(13.0f, true, tokens::typography::labelTracking));
            labels_[i].setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(labels_[i]);
        }
        // Grind | Tight Mid | Pre-EQ: radio buttons over the 'mode' choice parameter, card order.
        const char* modeNames[kModes] = {"GRIT", "TIGHT MID", "PRE-EQ"};
        modeAttach_ = std::make_unique<juce::ParameterAttachment>(*apvts.getParameter("mode"),
                                                                  [this](float v) { showMode(juce::roundToInt(v)); });
        for (int i = 0; i < kModes; ++i) {
            auto& b = modes_[static_cast<size_t>(i)];
            b.setButtonText(modeNames[i]);
            b.setRadioGroupId(1);
            b.setClickingTogglesState(true);
            b.onClick = [this, i] {
                if (modes_[static_cast<size_t>(i)].getToggleState())
                    modeAttach_->setValueAsCompleteGesture(static_cast<float>(i));
                showMode(i);
            };
            addAndMakeVisible(b);
        }
        clip_.setButtonText("CLIP");
        bypass_.setButtonText("BYPASS");
        addAndMakeVisible(clip_);
        addAndMakeVisible(bypass_);
        clipAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("clip"), clip_);
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);

        for (auto* b : {&exportBtn_, &importBtn_}) addAndMakeVisible(*b);
        exportBtn_.setButtonText("EXPORT");
        importBtn_.setButtonText("IMPORT");
        exportBtn_.onClick = [this] { doExport(); };
        importBtn_.onClick = [this] { doImport(); };

        for (auto* l : {&pdcLabel_, &statusLabel_}) {
            l->setFont(tokens::typography::monoFont(12.0f));
            l->setColour(juce::Label::textColourId, tokens::text::muted);
            addAndMakeVisible(*l);
        }
        pdcLabel_.setJustificationType(juce::Justification::centredRight);
        modeAttach_->sendInitialUpdate();
        refreshPdc();
        embedSliderBoxFonts(*this);
        setSize(560, 320);
        startTimerHz(4);
    }
    ~GrindSatelliteEditor() override {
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
        g.drawText("BOOST // GRIT", 24, 14, 240, 28, juce::Justification::centredLeft);
        g.setColour(t::text::muted);
        g.setFont(t::typography::displayFont(12.0f, false, t::typography::labelTracking));
        g.drawText("BUZZOUTER  /  SATELLITE", 24, 40, 240, 16, juce::Justification::centredLeft);
    }

    void resized() override {
        notices_.setBounds(482, 50, 58, 13);
        auto area = getLocalBounds().reduced(20);
        auto head = area.removeFromTop(44);
        auto top = head.removeFromTop(28);
        bypass_.setBounds(top.removeFromRight(90));
        top.removeFromRight(10);
        modes_[2].setBounds(top.removeFromRight(70));
        modes_[1].setBounds(top.removeFromRight(90));
        modes_[0].setBounds(top.removeFromRight(70));
        auto foot = area.removeFromBottom(30);
        importBtn_.setBounds(foot.removeFromRight(72));
        foot.removeFromRight(6);
        exportBtn_.setBounds(foot.removeFromRight(72));
        statusLabel_.setBounds(foot);
        auto sw = area.removeFromBottom(34).reduced(0, 2);
        area.removeFromBottom(8);
        clip_.setBounds(sw.removeFromLeft(90));
        pdcLabel_.setBounds(sw.removeFromRight(240));
        area.removeFromTop(8);
        const int cellW = area.getWidth() / static_cast<int>(kKnobs);
        for (size_t i = 0; i < kKnobs; ++i) {
            auto cell = area.removeFromLeft(cellW);
            labels_[i].setBounds(cell.removeFromTop(20));
            sliders_[i].setBounds(cell);
        }
    }

    // Test hooks.
    juce::Slider& slider(size_t i) { return sliders_[i]; }
    juce::ToggleButton& modeButton(size_t i) { return modes_[i]; }
    juce::ToggleButton& clipButton() { return clip_; }

private:
    static constexpr size_t kKnobs = 4;
    static constexpr int kModes = 3;

    // Also greys out the controls Pre-EQ ignores (its shape is fixed and linear).
    void showMode(int index) {
        for (int i = 0; i < kModes; ++i)
            modes_[static_cast<size_t>(i)].setToggleState(i == index, juce::dontSendNotification);
        const bool voiced = index != 2;
        for (size_t k : {size_t{1}, size_t{2}}) sliders_[k].setEnabled(voiced);
        clip_.setEnabled(voiced);
    }
    void refreshPdc() {
        pdcLabel_.setText("PDC " + juce::String(proc_.getLatencySamples()) + " smp", juce::dontSendNotification);
    }
    void timerCallback() override { refreshPdc(); }

    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>("Export Grit preset",
                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                           .getChildFile("grit-preset.json"),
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
        chooser_ = std::make_unique<juce::FileChooser>("Import Grit preset", juce::File(), "*.json");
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

    GrindSatelliteProcessor& proc_;
    GrindSatelliteLookAndFeel laf_;
    std::array<juce::Slider, kKnobs> sliders_;
    std::array<juce::Label, kKnobs> labels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attach_;
    std::array<juce::ToggleButton, kModes> modes_;
    juce::ToggleButton clip_, bypass_;
    juce::TextButton exportBtn_, importBtn_;
    juce::Label pdcLabel_, statusLabel_;
    std::unique_ptr<juce::ParameterAttachment> modeAttach_;
    std::unique_ptr<juce::ButtonParameterAttachment> clipAttach_, bypassAttach_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
};

inline juce::AudioProcessorEditor* GrindSatelliteProcessor::createEditor() { return new GrindSatelliteEditor(*this); }

} // namespace buzzrig::satellite
