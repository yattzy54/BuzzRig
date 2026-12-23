// GateSatelliteEditor — compact UI of the Gate / Key-Input satellite (v3 stage 08-gate-satellite).
// Five knobs, Detector (Internal / Key-Input) and Mode (Gate / Expander) switches, Bypass, Key status line,
// gain-reduction read-out, preset export/import. Colours and fonts come from buzzrig/ui/DesignTokens.h.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/GateSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

namespace buzzrig::satellite {

class GateSatelliteLookAndFeel : public EmbeddedFontLook {
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float startAngle, float endAngle,
                          juce::Slider&) override {
        namespace t = tokens;
        const auto bounds = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(6.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        g.setColour(t::surface::metalDark);
        g.fillEllipse(c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, radius - 3.0f, radius - 3.0f, 0.0f, startAngle, endAngle, true);
        value.addCentredArc(c.x, c.y, radius - 3.0f, radius - 3.0f, 0.0f, startAngle, angle, true);
        g.setColour(t::status::ledOff);
        g.strokePath(track, juce::PathStrokeType(3.0f));
        g.setColour(t::accent::neonCyan);
        g.strokePath(value, juce::PathStrokeType(3.0f));
        const float cap = radius * 0.66f;
        g.setGradientFill(juce::ColourGradient(t::surface::metalBrushed, c.x, c.y - cap, t::surface::metalGunmetal,
                                               c.x, c.y + cap, false));
        g.fillEllipse(c.x - cap, c.y - cap, cap * 2.0f, cap * 2.0f);
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.5f, -cap, 3.0f, cap * 0.5f, 1.0f);
        g.setColour(t::text::primary);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(c.x, c.y));
    }
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool) override {
        namespace t = tokens;
        const auto r = b.getLocalBounds().toFloat().reduced(1.0f);
        const bool on = b.getToggleState();
        g.setColour(on ? t::accent::neonCyan.withAlpha(0.18f) : t::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, t::radii::md);
        g.setColour(on ? t::border::active : (highlighted ? t::border::strong : t::border::subtle));
        g.drawRoundedRectangle(r, t::radii::md, 1.2f);
    }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return tokens::typography::displayFont(13.0f, true, 0.08f); }
};

class GateSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit GateSatelliteEditor(GateSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        struct K { const char* id; const char* title; const char* suffix; };
        const K knobs[kKnobs] = {{"threshold", "THRESHOLD", " dB"}, {"release", "RELEASE", " ms"}, {"hold", "HOLD", " ms"},
                                 {"range", "RANGE", " dB"}, {"hpf_sc", "HPF SC", " Hz"}};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = sliders_[i];
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 20);
            s.setColour(juce::Slider::textBoxTextColourId, tokens::text::primary);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setTitle(knobs[i].title);
            addAndMakeVisible(s);
            attach_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, knobs[i].id, s);
            auto* param = apvts.getParameter(knobs[i].id);
            s.setDoubleClickReturnValue(true, param->convertFrom0to1(param->getDefaultValue()));
            // The attachment installs the parameter's text conversion; append the unit to it.
            s.textFromValueFunction = [suffix = juce::String(knobs[i].suffix), decimals = i == 0 ? 1 : 0](double v) {
                return (decimals > 0 ? juce::String(v, decimals) : juce::String(juce::roundToInt(v))) + suffix;
            };
            s.updateText();
            labels_[i].setText(knobs[i].title, juce::dontSendNotification);
            labels_[i].setJustificationType(juce::Justification::centred);
            labels_[i].setFont(tokens::typography::displayFont(13.0f, true, tokens::typography::labelTracking));
            labels_[i].setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(labels_[i]);
        }

        setupSwitch(internal_, "INTERNAL", "detector", 0);
        setupSwitch(key_, "KEY-INPUT", "detector", 1);
        setupSwitch(gate_, "GATE", "mode", 0);
        setupSwitch(expander_, "EXPANDER", "mode", 1);
        bypass_.setButtonText("BYPASS");
        bypass_.setClickingTogglesState(true);
        addAndMakeVisible(bypass_);
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);

        for (auto* b : {&exportBtn_, &importBtn_}) addAndMakeVisible(*b);
        exportBtn_.setButtonText("EXPORT");
        importBtn_.setButtonText("IMPORT");
        exportBtn_.onClick = [this] { doExport(); };
        importBtn_.onClick = [this] { doImport(); };

        for (auto* l : {&keyLabel_, &grLabel_, &statusLabel_}) {
            l->setFont(tokens::typography::monoFont(12.0f));
            l->setColour(juce::Label::textColourId, tokens::text::muted);
            addAndMakeVisible(*l);
        }
        grLabel_.setJustificationType(juce::Justification::centredRight);
        refresh();
        embedSliderBoxFonts(*this);
        setSize(560, 340);
        startTimerHz(10);
    }
    ~GateSatelliteEditor() override {
        stopTimer();
        setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override {
        namespace t = tokens;
        g.fillAll(t::surface::bgBase);
        const auto panel = getLocalBounds().toFloat().reduced(t::spacing::sm);
        g.setColour(t::surface::bgPanel);
        g.fillRoundedRectangle(panel, t::radii::lg);
        g.setColour(t::border::strong);
        g.drawRoundedRectangle(panel, t::radii::lg, 1.2f);
        g.setColour(t::text::primary);
        g.setFont(t::typography::displayFont(22.0f, true, t::typography::labelTracking));
        g.drawText("GATE // KEY-INPUT", 24, 14, 320, 28, juce::Justification::centredLeft);
        g.setColour(t::text::muted);
        g.setFont(t::typography::displayFont(12.0f, false, t::typography::labelTracking));
        g.drawText("BUZZOUTER  /  SATELLITE", 24, 40, 260, 16, juce::Justification::centredLeft);
    }

    void resized() override {
        notices_.setBounds(180, 42, 58, 13);
        auto area = getLocalBounds().reduced(20);
        auto head = area.removeFromTop(44);
        grLabel_.setBounds(head.removeFromRight(150).removeFromTop(24));
        auto foot = area.removeFromBottom(30);
        importBtn_.setBounds(foot.removeFromRight(72));
        foot.removeFromRight(6);
        exportBtn_.setBounds(foot.removeFromRight(72));
        statusLabel_.setBounds(foot);
        keyLabel_.setBounds(area.removeFromBottom(24));
        auto sw = area.removeFromBottom(34).reduced(0, 2);
        area.removeFromBottom(8);
        internal_.setBounds(sw.removeFromLeft(90));
        sw.removeFromLeft(4);
        key_.setBounds(sw.removeFromLeft(100));
        sw.removeFromLeft(20);
        gate_.setBounds(sw.removeFromLeft(70));
        sw.removeFromLeft(4);
        expander_.setBounds(sw.removeFromLeft(100));
        bypass_.setBounds(sw.removeFromRight(90));
        const int cellW = area.getWidth() / static_cast<int>(kKnobs);
        for (size_t i = 0; i < kKnobs; ++i) {
            auto cell = area.removeFromLeft(cellW);
            labels_[i].setBounds(cell.removeFromTop(20));
            sliders_[i].setBounds(cell);
        }
    }

    // Reads parameters and processor telemetry into the switches and labels (timer; also a test hook).
    void refresh() {
        const bool keyOn = choice("detector") == 1, expander = choice("mode") == 1;
        internal_.setToggleState(!keyOn, juce::dontSendNotification);
        key_.setToggleState(keyOn, juce::dontSendNotification);
        gate_.setToggleState(!expander, juce::dontSendNotification);
        expander_.setToggleState(expander, juce::dontSendNotification);

        // A poll with no new block keeps the last peak, so large host buffers do not flicker "silent".
        const auto blocks = proc_.processedBlocks();
        const float peak = proc_.takeKeyPeak();
        if (blocks != lastBlocks_ || peak > 0.0f) {
            lastBlocks_ = blocks;
            keyPeak_ = peak;
        }
        keyLabel_.setText(statusText(proc_.keyStatus(keyPeak_)), juce::dontSendNotification);
        const float db = juce::Decibels::gainToDecibels(proc_.lastGain(), -90.0f);
        grLabel_.setText("GR " + juce::String(std::min(0.0f, db), 1) + " dB", juce::dontSendNotification);
    }

    static juce::String statusText(KeyStatus s) {
        switch (s) {
        case KeyStatus::StudioOff: break; // the satellite has no Legacy gate
        case KeyStatus::DetectorInternal: return "Detector: Internal (main input)";
        case KeyStatus::NoKeyBus:         return "No Key bus routed - using Internal";
        case KeyStatus::KeySilent:        return "Key connected, silent - gate stays closed";
        case KeyStatus::KeyActive:        return "Key connected, signal present";
        }
        return {};
    }

    // Test hooks.
    juce::Slider& slider(size_t i) { return sliders_[i]; }
    juce::Button& keyButton() { return key_; }
    juce::Button& expanderButton() { return expander_; }
    juce::String keyText() const { return keyLabel_.getText(); }

private:
    static constexpr size_t kKnobs = 5;

    int choice(const char* id) const {
        return juce::roundToInt(proc_.getValueTreeState().getRawParameterValue(id)->load());
    }
    void setupSwitch(juce::TextButton& b, const char* text, const char* id, int index) {
        b.setButtonText(text);
        addAndMakeVisible(b);
        b.onClick = [this, id, index] {
            auto* p = proc_.getValueTreeState().getParameter(id);
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(index)));
            p->endChangeGesture();
            refresh();
        };
    }
    void timerCallback() override { refresh(); }

    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>("Export Gate preset",
                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                           .getChildFile("gate-preset.json"),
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
        chooser_ = std::make_unique<juce::FileChooser>("Import Gate preset", juce::File(), "*.json");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  const auto f = fc.getResult();
                                  if (!f.existsAsFile()) return;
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

    GateSatelliteProcessor& proc_;
    GateSatelliteLookAndFeel laf_;
    std::array<juce::Slider, kKnobs> sliders_;
    std::array<juce::Label, kKnobs> labels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attach_;
    juce::TextButton internal_, key_, gate_, expander_, bypass_, exportBtn_, importBtn_;
    juce::Label keyLabel_, grLabel_, statusLabel_;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
    std::uint32_t lastBlocks_ = 0;
    float keyPeak_ = 0.0f;
};

inline juce::AudioProcessorEditor* GateSatelliteProcessor::createEditor() { return new GateSatelliteEditor(*this); }

} // namespace buzzrig::satellite
