#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "buzzrig/ui/TipWindow.h"

#include <array>

class PolyShiftLookAndFeel : public buzzrig::EmbeddedFontLook {
public:
    PolyShiftLookAndFeel();

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override;

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;

    void setAccentColour(juce::Colour c) noexcept { accent_ = c; }
    juce::Colour getAccentColour() const noexcept { return accent_; }

private:
    juce::Colour accent_{0xff38d9f5};
};

class PolyShiftAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer {
public:
    explicit PolyShiftAudioProcessorEditor(PolyShiftAudioProcessor& processor);
    ~PolyShiftAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void stepTranspose(int deltaSemitones);
    void updateModeButtons(int activeMode);
    juce::String getTuningHint(float semitones) const;
    juce::Colour getCurrentAccent(float semitones) const;

    void configureKnob(juce::Slider& slider, juce::Label& nameLabel, juce::Label& valLabel,
                       const juce::String& title, double doubleClickDefault);
    void drawMeter(juce::Graphics& g, juce::Rectangle<float> bounds, float levelDb, const juce::String& label);
    void drawSpectrumDisplay(juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour accent);

    PolyShiftAudioProcessor& processor_;
    PolyShiftLookAndFeel lnf_;

    // Top bar controls
    juce::ComboBox presetBox_;
    juce::TextButton modeTightBtn_{"TIGHT"};
    juce::TextButton modeBalancedBtn_{"BALANCED"};
    juce::TextButton modeUltraBtn_{"ULTRA"};

    // Hero Transpose controls
    juce::Slider transposeKnob_;
    juce::TextButton stepDownBtn_{"-1"};
    juce::TextButton resetZeroBtn_{"0"};
    juce::TextButton stepUpBtn_{"+1"};
    juce::TextButton snapBtn_{"SNAP"};

    // Lower deck knobs
    juce::Slider fineKnob_;
    juce::Slider formantKnob_;
    juce::Slider attackKnob_;
    juce::Slider mixKnob_;
    juce::Slider inGainKnob_;
    juce::Slider outGainKnob_;
    juce::TextButton chugBtn_{"CHUG"};
    juce::TextButton stereoLinkBtn_{"STEREO LINK"};

    // Labels
    juce::Label fineName_, fineVal_;
    juce::Label formantName_, formantVal_;
    juce::Label attackName_, attackVal_;
    juce::Label mixName_, mixVal_;
    juce::Label inGainName_, inGainVal_;
    juce::Label outGainName_, outGainVal_;

    // APVTS attachments
    using SliderAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttach> transposeAttach_;
    std::unique_ptr<SliderAttach> fineAttach_;
    std::unique_ptr<SliderAttach> formantAttach_;
    std::unique_ptr<SliderAttach> attackAttach_;
    std::unique_ptr<SliderAttach> mixAttach_;
    std::unique_ptr<SliderAttach> inGainAttach_;
    std::unique_ptr<SliderAttach> outGainAttach_;
    std::unique_ptr<ButtonAttach> snapAttach_;
    std::unique_ptr<ButtonAttach> chugAttach_;
    std::unique_ptr<ButtonAttach> stereoLinkAttach_;

    // Telemetry cached for smooth 30 Hz paint
    float meterInDb_ = -96.0f;
    float meterOutDb_ = -96.0f;
    float transientGlow_ = 0.0f;
    float chugGlow_ = 0.0f;
    double latencyMs_ = 16.0;
    std::array<float, 64> spectrum_{};

    // Layout rects for custom vector painting
    juce::Rectangle<float> oledRect_;
    juce::Rectangle<float> inMeterRect_;
    juce::Rectangle<float> outMeterRect_;
    juce::Rectangle<float> latencyBadgeRect_;
    juce::Rectangle<float> deckRect_;

    buzzrig::NoticesButton notices_{*this};
    buzzrig::TipWindow tips_{*this}; // 16-tooltips

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PolyShiftAudioProcessorEditor)
};
