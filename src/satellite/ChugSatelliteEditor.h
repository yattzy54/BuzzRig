// ChugSatelliteEditor — compact UI of the Chug satellite (v3 stage 04-sub-c, item "satellite as plugin").
//
// Layout follows docs/gojira-measurements/v3/chug.jpeg: four rotary knobs (Chug, Low Cut, Focus Freq, Out Trim),
// a fifth one (Sub Mix) only for projects that use it (R10, 04-sub-remove), a Tight/Wide switch, Bypass and a PDC read-out. Colours/fonts come only from
// buzzrig/ui/DesignTokens.h; BuzzRig's LookAndFeel and its embedded assets are deliberately NOT pulled in, so the
// satellite does not depend on the full BuzzRig editor. Header-only, included by ChugSatelliteProcessor users.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/ChugSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

namespace buzzrig::satellite {

class ChugSatelliteLookAndFeel : public EmbeddedFontLook {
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

class ChugSatelliteEditor : public juce::AudioProcessorEditor,
                            private juce::Timer,
                            private juce::ValueTree::Listener {
public:
    explicit ChugSatelliteEditor(ChugSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        struct K { const char* id; const char* title; const char* suffix; };
        const K knobs[kKnobs] = {{"chug", "CHUG", " %"}, {"low_cut", "LOW CUT", " Hz"}, {"focus_freq", "FOCUS FREQ", " Hz"},
                                 {"out_trim", "OUT TRIM", " dB"}, {"sub_mix", "SUB MIX", " %"}};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = sliders_[i];
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 20);
            s.setTextValueSuffix(knobs[i].suffix);
            s.setColour(juce::Slider::textBoxTextColourId, tokens::text::primary);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            s.setDoubleClickReturnValue(true, static_cast<double>(apvts.getParameter(knobs[i].id)->convertFrom0to1(
                                                  apvts.getParameter(knobs[i].id)->getDefaultValue())));
            addAndMakeVisible(s);
            attach_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, knobs[i].id, s);
            // R8: Sub Mix knob covers 0..50 %. Narrowed after the attachment and without notification, so a stored
            // value above 50 % stays untouched until the user moves the knob.
            if (juce::String(knobs[i].id) == "sub_mix")
                s.setNormalisableRange({0.0, kChugSubMixMaxPct, 1.0});
            labels_[i].setText(knobs[i].title, juce::dontSendNotification);
            labels_[i].setJustificationType(juce::Justification::centred);
            labels_[i].setFont(tokens::typography::displayFont(13.0f, true, tokens::typography::labelTracking));
            labels_[i].setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(labels_[i]);
        }
        // Tight / Wide: two radio buttons over the 'mode' choice parameter (0 = Tight, 1 = Wide).
        for (auto* b : {&tight_, &wide_}) {
            b->setRadioGroupId(1);
            b->setClickingTogglesState(true);
            addAndMakeVisible(*b);
        }
        tight_.setButtonText("TIGHT");
        wide_.setButtonText("WIDE");
        modeParam_ = apvts.getParameter("mode");
        tight_.onClick = [this] { if (tight_.getToggleState()) setMode(0); };
        wide_.onClick = [this] { if (wide_.getToggleState()) setMode(1); };
        bypass_.setButtonText("BYPASS");
        addAndMakeVisible(bypass_);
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
        modeParam_->addListener(&modeListener_);
        modeListener_.owner = this;
        apvts.state.addListener(this);
        refreshSubKnob();
        refreshMode();
        refreshPdc();
        embedSliderBoxFonts(*this);
        setSize(560, 320);
        startTimerHz(4);
    }
    ~ChugSatelliteEditor() override {
        stopTimer();
        proc_.getValueTreeState().state.removeListener(this);
        modeParam_->removeListener(&modeListener_);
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
        g.drawText("CHUG", 24, 14, 200, 28, juce::Justification::centredLeft);
        g.setColour(t::text::muted);
        g.setFont(t::typography::displayFont(12.0f, false, t::typography::labelTracking));
        g.drawText("BUZZOUTER  /  SATELLITE", 24, 40, 260, 16, juce::Justification::centredLeft);
    }

    void resized() override {
        notices_.setBounds(180, 42, 58, 13);
        auto area = getLocalBounds().reduced(20);
        auto head = area.removeFromTop(44);
        pdcLabel_.setBounds(head.removeFromRight(240).removeFromTop(24));
        auto foot = area.removeFromBottom(30);
        statusLabel_.setBounds(foot.removeFromLeft(foot.getWidth() - 150));
        importBtn_.setBounds(foot.removeFromRight(72));
        foot.removeFromRight(6);
        exportBtn_.setBounds(foot.removeFromRight(72));
        // Switch row: Tight | Wide | Bypass.
        auto sw = area.removeFromBottom(34).reduced(0, 2);
        area.removeFromBottom(8);
        tight_.setBounds(sw.removeFromLeft(90));
        sw.removeFromLeft(4);
        wide_.setBounds(sw.removeFromLeft(90));
        bypass_.setBounds(sw.removeFromRight(100));
        // Knob row: Chug, Low Cut, Focus Freq, Out Trim and, when the project uses it, Sub Mix next to Out Trim.
        const size_t shown = subShown_ ? kKnobs : kKnobs - 1; // Sub Mix is the last knob
        const int cellW = area.getWidth() / static_cast<int>(shown);
        for (size_t i = 0; i < shown; ++i) {
            auto cell = area.removeFromLeft(cellW);
            labels_[i].setBounds(cell.removeFromTop(20));
            sliders_[i].setBounds(cell);
        }
    }

    // Test hooks.
    juce::Slider& slider(size_t i) { return sliders_[i]; }
    juce::String pdcText() const { return pdcLabel_.getText(); }
    bool tightOn() const { return tight_.getToggleState(); }
    bool wideOn() const { return wide_.getToggleState(); }

private:
    static constexpr size_t kKnobs = 5;

    struct ModeListener : juce::AudioProcessorParameter::Listener {
        void parameterValueChanged(int, float) override {
            if (owner) juce::MessageManager::callAsync([w = juce::Component::SafePointer<ChugSatelliteEditor>(owner)] {
                if (w) w->refreshMode();
            });
        }
        void parameterGestureChanged(int, bool) override {}
        ChugSatelliteEditor* owner = nullptr;
    };

    void setMode(int index) {
        modeParam_->beginChangeGesture();
        modeParam_->setValueNotifyingHost(modeParam_->convertTo0to1(static_cast<float>(index)));
        modeParam_->endChangeGesture();
    }
    void refreshMode() {
        const bool wide = modeParam_->convertFrom0to1(modeParam_->getValue()) >= 0.5f;
        tight_.setToggleState(! wide, juce::dontSendNotification);
        wide_.setToggleState(wide, juce::dontSendNotification);
    }
    void refreshPdc() {
        const int n = proc_.getLatencySamples();
        const double sr = proc_.getSampleRate() > 0.0 ? proc_.getSampleRate() : 48000.0;
        pdcLabel_.setText("PDC " + juce::String(n) + " smp  (" + juce::String(1000.0 * n / sr, 2) + " ms)",
                          juce::dontSendNotification);
    }
    // R10: once shown the Sub Mix knob stays until the window closes or another state / preset is loaded, so it
    // does not vanish while being turned to 0.
    void refreshSubKnob() {
        const bool otherState = stateReplaced_.exchange(false);
        const bool inUse = proc_.getValueTreeState().getRawParameterValue("sub_mix")->load() > 0.0f;
        const bool shown = inUse || (subShown_ && ! otherState);
        subShown_ = shown;
        sliders_[kKnobs - 1].setVisible(shown);
        labels_[kKnobs - 1].setVisible(shown);
    }
    void valueTreeRedirected(juce::ValueTree&) override { stateReplaced_.store(true); } // setStateInformation
    void timerCallback() override {
        refreshPdc();
        const bool before = subShown_;
        refreshSubKnob();
        if (subShown_ != before) resized();
    }

    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>("Export Chug preset",
                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                           .getChildFile("chug-preset.json"),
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
        chooser_ = std::make_unique<juce::FileChooser>("Import Chug preset", juce::File(), "*.json");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  std::string err;
                                  if (proc_.importPresetJson(f.loadFileAsString(), err)) {
                                      stateReplaced_.store(true);
                                      setStatus("Imported " + f.getFileName(), false);
                                  } else {
                                      setStatus("Rejected: " + juce::String(err), true);
                                  }
                              });
    }
    void setStatus(const juce::String& t, bool error) {
        statusLabel_.setColour(juce::Label::textColourId, error ? tokens::status::clipRed : tokens::text::muted);
        statusLabel_.setText(t, juce::dontSendNotification);
    }

    bool subShown_ = false;
    std::atomic<bool> stateReplaced_{false};
    ChugSatelliteProcessor& proc_;
    ChugSatelliteLookAndFeel laf_;
    std::array<juce::Slider, kKnobs> sliders_;
    std::array<juce::Label, kKnobs> labels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attach_;
    juce::ToggleButton tight_, wide_, bypass_;
    juce::TextButton exportBtn_, importBtn_;
    juce::Label pdcLabel_, statusLabel_;
    juce::RangedAudioParameter* modeParam_ = nullptr;
    ModeListener modeListener_;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
};

inline juce::AudioProcessorEditor* ChugSatelliteProcessor::createEditor() { return new ChugSatelliteEditor(*this); }

} // namespace buzzrig::satellite
