// TransposeSatelliteEditor — compact UI of the Transpose satellite (v3 stage 09).
// Semitones / Cents / Mix knobs, Smooth|Step, Live|HQ, Bypass, effective shift and PDC read-outs, preset JSON.
// Colours/fonts from buzzrig/ui/DesignTokens.h. Header-only, included at the end of TransposeSatelliteProcessor.h.
// The LookAndFeel repeats the Chug satellite's one (including that editor would pull in the Chug processor).
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/TransposeSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

namespace buzzrig::satellite {

class TransposeSatelliteLookAndFeel : public EmbeddedFontLook {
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

class TransposeSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit TransposeSatelliteEditor(TransposeSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        struct K { const char* id; const char* title; const char* suffix; };
        const K knobs[kKnobs] = {{"semitones", "SEMITONES", " st"}, {"cents", "CENTS", " ct"}, {"mix", "MIX", " %"}};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = sliders_[i];
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 90, 20);
            s.setTextValueSuffix(knobs[i].suffix);
            s.setColour(juce::Slider::textBoxTextColourId, tokens::text::primary);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            auto* hp = apvts.getParameter(knobs[i].id);
            s.setDoubleClickReturnValue(true, static_cast<double>(hp->convertFrom0to1(hp->getDefaultValue())));
            addAndMakeVisible(s);
            attach_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, knobs[i].id, s);
            labels_[i].setText(knobs[i].title, juce::dontSendNotification);
            labels_[i].setJustificationType(juce::Justification::centred);
            labels_[i].setFont(tokens::typography::displayFont(13.0f, true, tokens::typography::labelTracking));
            labels_[i].setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(labels_[i]);
        }
        // Two radio pairs over the 'mode' and 'quality' choice parameters.
        const char* names[4] = {"SMOOTH", "STEP", "LIVE", "HQ"};
        for (size_t i = 0; i < 4; ++i) {
            auto& b = choice_[i];
            b.setButtonText(names[i]);
            b.setRadioGroupId(i < 2 ? 1 : 2);
            b.setClickingTogglesState(true);
            addAndMakeVisible(b);
        }
        auto bind = [&](size_t first, const char* id, std::unique_ptr<juce::ParameterAttachment>& att) {
            att = std::make_unique<juce::ParameterAttachment>(*apvts.getParameter(id), [this, first](float v) {
                choice_[first].setToggleState(v < 0.5f, juce::dontSendNotification);
                choice_[first + 1].setToggleState(v >= 0.5f, juce::dontSendNotification);
            });
            auto* a = att.get();
            for (size_t k = 0; k < 2; ++k)
                choice_[first + k].onClick = [this, a, first, k] {
                    if (choice_[first + k].getToggleState()) a->setValueAsCompleteGesture(static_cast<float>(k));
                };
            att->sendInitialUpdate();
        };
        bind(0, "mode", modeAttach_);
        bind(2, "quality", qualityAttach_);
        bypass_.setButtonText("BYPASS");
        addAndMakeVisible(bypass_);
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);

        for (auto* b : {&exportBtn_, &importBtn_}) addAndMakeVisible(*b);
        exportBtn_.setButtonText("EXPORT");
        importBtn_.setButtonText("IMPORT");
        exportBtn_.onClick = [this] { doExport(); };
        importBtn_.onClick = [this] { doImport(); };

        for (auto* l : {&pdcLabel_, &statusLabel_, &shiftLabel_}) {
            l->setFont(tokens::typography::monoFont(12.0f));
            l->setColour(juce::Label::textColourId, tokens::text::muted);
            addAndMakeVisible(*l);
        }
        pdcLabel_.setJustificationType(juce::Justification::centredRight);
        shiftLabel_.setJustificationType(juce::Justification::centredRight);
        refresh();
        embedSliderBoxFonts(*this);
        setSize(460, 340);
        startTimerHz(10);
    }
    ~TransposeSatelliteEditor() override {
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
        g.drawText("TRANSPOSE", 24, 14, 200, 28, juce::Justification::centredLeft);
        g.setColour(t::text::muted);
        g.setFont(t::typography::displayFont(12.0f, false, t::typography::labelTracking));
        g.drawText("BUZZOUTER  /  SATELLITE", 24, 40, 200, 16, juce::Justification::centredLeft);
    }

    void resized() override {
        notices_.setBounds(180, 42, 58, 13);
        auto area = getLocalBounds().reduced(20);
        auto head = area.removeFromTop(44).removeFromRight(220);
        pdcLabel_.setBounds(head.removeFromTop(22));
        shiftLabel_.setBounds(head.withTrimmedLeft(20)); // clear of LICENSES
        auto foot = area.removeFromBottom(30);
        statusLabel_.setBounds(foot.removeFromLeft(foot.getWidth() - 150));
        importBtn_.setBounds(foot.removeFromRight(72));
        foot.removeFromRight(6);
        exportBtn_.setBounds(foot.removeFromRight(72));
        auto sw = area.removeFromBottom(34).reduced(0, 2);
        area.removeFromBottom(8);
        for (size_t i = 0; i < 4; ++i) {
            choice_[i].setBounds(sw.removeFromLeft(i < 2 ? 76 : 56));
            sw.removeFromLeft(i == 1 ? 16 : 4);
        }
        bypass_.setBounds(sw.removeFromRight(90));
        const int cellW = area.getWidth() / static_cast<int>(kKnobs);
        for (size_t i = 0; i < kKnobs; ++i) {
            auto cell = area.removeFromLeft(cellW);
            labels_[i].setBounds(cell.removeFromTop(20));
            sliders_[i].setBounds(cell);
        }
    }

    // Test hooks.
    juce::Slider& slider(size_t i) { return sliders_[i]; }
    bool choiceOn(size_t i) const { return choice_[i].getToggleState(); }
    juce::String pdcText() const { return pdcLabel_.getText(); }
    juce::String shiftText() const { return shiftLabel_.getText(); }

private:
    static constexpr size_t kKnobs = 3;

    void refresh() {
        const int n = proc_.getLatencySamples();
        const double sr = proc_.getSampleRate() > 0.0 ? proc_.getSampleRate() : 48000.0;
        pdcLabel_.setText("PDC " + juce::String(n) + " smp  (" + juce::String(1000.0 * n / sr, 2) + " ms)",
                          juce::dontSendNotification);
        shiftLabel_.setText("SHIFT " + juce::String(TransposeModule::shiftSemitones(proc_.values()), 2) + " st",
                            juce::dontSendNotification);
    }
    void timerCallback() override { refresh(); }

    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>("Export Transpose preset",
                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                           .getChildFile("transpose-preset.json"),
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
        chooser_ = std::make_unique<juce::FileChooser>("Import Transpose preset", juce::File(), "*.json");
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

    TransposeSatelliteProcessor& proc_;
    TransposeSatelliteLookAndFeel laf_;
    std::array<juce::Slider, kKnobs> sliders_;
    std::array<juce::Label, kKnobs> labels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attach_;
    std::array<juce::ToggleButton, 4> choice_;
    juce::ToggleButton bypass_;
    juce::TextButton exportBtn_, importBtn_;
    juce::Label pdcLabel_, statusLabel_, shiftLabel_;
    std::unique_ptr<juce::ParameterAttachment> modeAttach_, qualityAttach_;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
};

inline juce::AudioProcessorEditor* TransposeSatelliteProcessor::createEditor() { return new TransposeSatelliteEditor(*this); }

} // namespace buzzrig::satellite
