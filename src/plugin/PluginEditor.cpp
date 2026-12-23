#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace {
const juce::Colour kBgDark{0xff0d0f14};
const juce::Colour kBgPanel{0xff141820};
const juce::Colour kBgCard{0xff1a1f2a};
const juce::Colour kBorderSubtle{0xff272e3d};
const juce::Colour kTextPrimary{0xffeef2f8};
const juce::Colour kTextMuted{0xff7d889c};
const juce::Colour kCyanAccent{0xff38d9f5};
const juce::Colour kAmberAccent{0xfff5a623};
const juce::Colour kChugAccent{0xffff6b2b};
const juce::Colour kNeutralAccent{0xffa4b0c3};
} // namespace

// ============================================================================
// PolyShiftLookAndFeel
// ============================================================================

PolyShiftLookAndFeel::PolyShiftLookAndFeel() {
    setColour(juce::ComboBox::backgroundColourId, kBgCard);
    setColour(juce::ComboBox::outlineColourId, kBorderSubtle);
    setColour(juce::ComboBox::textColourId, kTextPrimary);
    setColour(juce::ComboBox::arrowColourId, kTextMuted);
    setColour(juce::PopupMenu::backgroundColourId, kBgPanel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour{0xff253042});
    setColour(juce::PopupMenu::textColourId, kTextPrimary);
    setColour(juce::PopupMenu::highlightedTextColourId, kCyanAccent);
}

void PolyShiftLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                            float sliderPosProportional, float rotaryStartAngle,
                                            float rotaryEndAngle, juce::Slider& slider) {
    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                               static_cast<float>(width), static_cast<float>(height)).reduced(4.0f);
    const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float arcRadius = radius - 3.5f;
    const float lineThick = radius > 45.0f ? 4.5f : 3.0f;

    const bool isBipolar = slider.getProperties().getWithDefault("bipolar", false);
    const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    const float midAngle = 0.5f * (rotaryStartAngle + rotaryEndAngle);

    // Outer track arc
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(juce::Colour{0xff232936});
    g.strokePath(track, juce::PathStrokeType(lineThick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Active illuminated value arc
    juce::Path valueArc;
    if (isBipolar) {
        const float a0 = std::min(midAngle, angle);
        const float a1 = std::max(midAngle, angle);
        if (a1 - a0 > 0.005f) {
            valueArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, a0, a1, true);
        }
    } else {
        if (angle - rotaryStartAngle > 0.005f) {
            valueArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, angle, true);
        }
    }

    const auto knobAccent = slider.getProperties().contains("accent")
                                ? juce::Colour::fromString(slider.getProperties()["accent"].toString())
                                : accent_;

    if (!valueArc.isEmpty()) {
        // Subtle glow halo
        g.setColour(knobAccent.withAlpha(0.22f));
        g.strokePath(valueArc, juce::PathStrokeType(lineThick + 4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(knobAccent);
        g.strokePath(valueArc, juce::PathStrokeType(lineThick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Machined dark aluminum knob body
    const float bodyR = arcRadius - (radius > 45.0f ? 9.0f : 6.5f);
    const auto bodyRect = juce::Rectangle<float>(centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);

    // Drop shadow
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(bodyRect.translated(0.0f, 3.0f));

    // Metallic gradient cap
    juce::ColourGradient grad(juce::Colour{0xff2d3444}, centre.x - bodyR * 0.4f, centre.y - bodyR * 0.7f,
                              juce::Colour{0xff14171f}, centre.x + bodyR * 0.4f, centre.y + bodyR * 0.8f, false);
    g.setGradientFill(grad);
    g.fillEllipse(bodyRect);

    // Inner chamfer ring
    g.setColour(juce::Colour{0xff3d465a}.withAlpha(0.6f));
    g.drawEllipse(bodyRect.reduced(0.75f), 1.1f);

    const float innerR = bodyR * 0.80f;
    g.setColour(juce::Colour{0xff1a1f29});
    g.fillEllipse(centre.x - innerR, centre.y - innerR, innerR * 2.0f, innerR * 2.0f);
    g.setColour(juce::Colour{0xff2a3140});
    g.drawEllipse(centre.x - innerR, centre.y - innerR, innerR * 2.0f, innerR * 2.0f, 0.8f);

    // Crisp pointer indicator
    juce::Path pointer;
    const float ptrLen = bodyR * 0.42f;
    const float ptrThick = radius > 45.0f ? 3.2f : 2.2f;
    pointer.addRoundedRectangle(-ptrThick * 0.5f, -bodyR * 0.82f, ptrThick, ptrLen, ptrThick * 0.5f);
    pointer.applyTransform(juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
    g.setColour(knobAccent.brighter(0.25f));
    g.fillPath(pointer);
}

void PolyShiftLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool /*isButtonDown*/,
                                        int buttonX, int /*buttonY*/, int buttonW, int /*buttonH*/,
                                        juce::ComboBox& box) {
    const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    g.setColour(kBgCard);
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(box.hasKeyboardFocus(true) ? accent_ : kBorderSubtle);
    g.drawRoundedRectangle(r, 6.0f, 1.0f);

    // Subtle chevron
    juce::Path arrow;
    const float cx = static_cast<float>(buttonX) + static_cast<float>(buttonW) * 0.5f;
    const float cy = static_cast<float>(height) * 0.5f;
    arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
    arrow.lineTo(cx, cy + 2.5f);
    arrow.lineTo(cx + 4.0f, cy - 2.0f);
    g.setColour(kTextMuted);
    g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void PolyShiftLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                                const juce::Colour& /*backgroundColour*/,
                                                bool shouldDrawButtonAsHighlighted,
                                                bool shouldDrawButtonAsDown) {
    const auto r = button.getLocalBounds().toFloat().reduced(0.5f);
    const bool toggled = button.getToggleState();

    const auto btnAccent = button.getProperties().contains("accent")
                               ? juce::Colour::fromString(button.getProperties()["accent"].toString())
                               : accent_;
    const float glow = toggled
                           ? std::clamp(static_cast<float>(button.getProperties().getWithDefault("glow", 0.0f)), 0.0f, 1.0f)
                           : 0.0f;

    juce::Colour fill = toggled ? btnAccent.withAlpha(0.20f + 0.18f * glow) : kBgCard;
    if (shouldDrawButtonAsDown)
        fill = fill.brighter(0.15f);
    else if (shouldDrawButtonAsHighlighted)
        fill = fill.brighter(0.08f);

    g.setColour(fill);
    g.fillRoundedRectangle(r, 5.0f);

    g.setColour(toggled ? btnAccent.withAlpha(0.88f + 0.12f * glow) : kBorderSubtle);
    g.drawRoundedRectangle(r, 5.0f, toggled ? 1.35f : 1.0f);
}

// ============================================================================
// PolyShiftAudioProcessorEditor
// ============================================================================

PolyShiftAudioProcessorEditor::PolyShiftAudioProcessorEditor(PolyShiftAudioProcessor& p)
    : AudioProcessorEditor(&p), processor_(p) {
    setLookAndFeel(&lnf_);
    setSize(740, 456);

    // Preset ComboBox
    const auto& presets = PolyShiftAudioProcessor::getFactoryPresets();
    for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
        presetBox_.addItem(presets[static_cast<size_t>(i)].name, i + 1);
    }
    presetBox_.setSelectedId(processor_.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox_.onChange = [this] {
        const int idx = presetBox_.getSelectedId() - 1;
        if (idx >= 0) {
            processor_.setCurrentProgram(idx);
        }
    };
    addAndMakeVisible(presetBox_);

    // Mode segmented buttons
    auto setupModeBtn = [&](juce::TextButton& btn, int modeIndex) {
        btn.setClickingTogglesState(false);
        btn.setColour(juce::TextButton::textColourOffId, kTextMuted);
        btn.setColour(juce::TextButton::textColourOnId, kTextPrimary);
        btn.onClick = [this, modeIndex] {
            if (auto* param = processor_.getAPVTS().getParameter(PolyShiftAudioProcessor::kParamMode)) {
                param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(modeIndex)));
            }
            updateModeButtons(modeIndex);
        };
        addAndMakeVisible(btn);
    };
    setupModeBtn(modeTightBtn_, 0);
    setupModeBtn(modeBalancedBtn_, 1);
    setupModeBtn(modeUltraBtn_, 2);

    // Hero Transpose Knob
    transposeKnob_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    transposeKnob_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    transposeKnob_.setDoubleClickReturnValue(true, 0.0);
    transposeKnob_.setRotaryParameters(juce::MathConstants<float>::pi * 1.22f,
                                       juce::MathConstants<float>::pi * 2.78f, true);
    transposeKnob_.getProperties().set("bipolar", true);
    addAndMakeVisible(transposeKnob_);
    transposeAttach_ = std::make_unique<SliderAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamTranspose, transposeKnob_);

    // Step buttons (-1, 0, +1) + Snap toggle
    auto setupActionBtn = [&](juce::TextButton& btn) {
        btn.setColour(juce::TextButton::textColourOffId, kTextPrimary);
        btn.setColour(juce::TextButton::textColourOnId, kTextPrimary);
        addAndMakeVisible(btn);
    };
    setupActionBtn(stepDownBtn_);
    setupActionBtn(resetZeroBtn_);
    setupActionBtn(stepUpBtn_);
    stepDownBtn_.onClick = [this] { stepTranspose(-1); };
    stepUpBtn_.onClick   = [this] { stepTranspose(+1); };
    resetZeroBtn_.onClick = [this] {
        if (auto* param = processor_.getAPVTS().getParameter(PolyShiftAudioProcessor::kParamTranspose)) {
            param->setValueNotifyingHost(param->convertTo0to1(0.0f));
        }
    };

    snapBtn_.setClickingTogglesState(true);
    snapBtn_.setColour(juce::TextButton::textColourOffId, kTextMuted);
    snapBtn_.setColour(juce::TextButton::textColourOnId, kTextPrimary);
    addAndMakeVisible(snapBtn_);
    snapAttach_ = std::make_unique<ButtonAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamSnap, snapBtn_);

    // Lower deck knobs & side gain knobs
    configureKnob(fineKnob_, fineName_, fineVal_, "FINE", 0.0);
    fineKnob_.getProperties().set("bipolar", true);
    fineAttach_ = std::make_unique<SliderAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamFine, fineKnob_);

    configureKnob(formantKnob_, formantName_, formantVal_, "FORMANT", 65.0);
    formantAttach_ = std::make_unique<SliderAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamFormant, formantKnob_);

    configureKnob(attackKnob_, attackName_, attackVal_, "ATTACK", 85.0);
    attackAttach_ = std::make_unique<SliderAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamAttack, attackKnob_);

    configureKnob(mixKnob_, mixName_, mixVal_, "MIX", 100.0);
    mixAttach_ = std::make_unique<SliderAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamMix, mixKnob_);

    configureKnob(inGainKnob_, inGainName_, inGainVal_, "INPUT", 0.0);
    inGainKnob_.getProperties().set("bipolar", true);
    inGainAttach_ = std::make_unique<SliderAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamInGain, inGainKnob_);

    configureKnob(outGainKnob_, outGainName_, outGainVal_, "OUTPUT", 0.0);
    outGainKnob_.getProperties().set("bipolar", true);
    outGainAttach_ = std::make_unique<SliderAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamOutGain, outGainKnob_);

    chugBtn_.setClickingTogglesState(true);
    chugBtn_.setColour(juce::TextButton::textColourOffId, kTextMuted);
    chugBtn_.setColour(juce::TextButton::textColourOnId, kTextPrimary);
    chugBtn_.getProperties().set("accent", kChugAccent.toString());
    chugBtn_.setTooltip("CHUG: tightens palm mutes. Cuts the lowest bass, tames the boom and sharpens the pick attack");
    addAndMakeVisible(chugBtn_);
    chugAttach_ = std::make_unique<ButtonAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamChug, chugBtn_);

    stereoLinkBtn_.setClickingTogglesState(true);
    stereoLinkBtn_.setColour(juce::TextButton::textColourOffId, kTextMuted);
    stereoLinkBtn_.setColour(juce::TextButton::textColourOnId, kTextPrimary);
    addAndMakeVisible(stereoLinkBtn_);
    stereoLinkAttach_ = std::make_unique<ButtonAttach>(processor_.getAPVTS(), PolyShiftAudioProcessor::kParamStereoLnk, stereoLinkBtn_);

    const int initMode = static_cast<int>(std::lround(*processor_.getAPVTS().getRawParameterValue(PolyShiftAudioProcessor::kParamMode)));
    updateModeButtons(initMode);

    startTimerHz(30);
}

PolyShiftAudioProcessorEditor::~PolyShiftAudioProcessorEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void PolyShiftAudioProcessorEditor::configureKnob(juce::Slider& slider, juce::Label& nameLabel, juce::Label& valLabel,
                                                  const juce::String& title, double doubleClickDefault) {
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setDoubleClickReturnValue(true, doubleClickDefault);
    slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.22f,
                               juce::MathConstants<float>::pi * 2.78f, true);
    addAndMakeVisible(slider);

    nameLabel.setText(title, juce::dontSendNotification);
    nameLabel.setJustificationType(juce::Justification::centred);
    nameLabel.setColour(juce::Label::textColourId, kTextMuted);
    nameLabel.setFont(buzzrig::tokens::typography::displayFont(11.0f));
    addAndMakeVisible(nameLabel);

    valLabel.setJustificationType(juce::Justification::centred);
    valLabel.setColour(juce::Label::textColourId, kTextPrimary);
    valLabel.setFont(buzzrig::tokens::typography::monoFont(12.0f));
    addAndMakeVisible(valLabel);
}

void PolyShiftAudioProcessorEditor::stepTranspose(int deltaSemitones) {
    auto* param = processor_.getAPVTS().getParameter(PolyShiftAudioProcessor::kParamTranspose);
    if (!param)
        return;
    const float current = *processor_.getAPVTS().getRawParameterValue(PolyShiftAudioProcessor::kParamTranspose);
    const float stepped = std::clamp(std::round(current) + static_cast<float>(deltaSemitones), -12.0f, 12.0f);
    param->setValueNotifyingHost(param->convertTo0to1(stepped));
}

void PolyShiftAudioProcessorEditor::updateModeButtons(int activeMode) {
    modeTightBtn_.setToggleState(activeMode == 0, juce::dontSendNotification);
    modeBalancedBtn_.setToggleState(activeMode == 1, juce::dontSendNotification);
    modeUltraBtn_.setToggleState(activeMode == 2, juce::dontSendNotification);
}

juce::Colour PolyShiftAudioProcessorEditor::getCurrentAccent(float semitones) const {
    if (semitones < -0.05f)
        return kAmberAccent;
    if (semitones > 0.05f)
        return kCyanAccent;
    return kNeutralAccent;
}

juce::String PolyShiftAudioProcessorEditor::getTuningHint(float semitones) const {
    const int st = static_cast<int>(std::lround(semitones));
    if (std::abs(semitones - static_cast<float>(st)) > 0.05f) {
        return "CONTINUOUS GLIDE";
    }
    switch (st) {
        case -12: return "E STD  ->  SUB OCTAVE (-1 OCT)";
        case -11: return "E STD  ->  F BARITONE";
        case -10: return "E STD  ->  F# 8-STRING";
        case -9:  return "E STD  ->  G BARITONE";
        case -8:  return "E STD  ->  G# / Ab";
        case -7:  return "E STD  ->  A 7-STRING / DROP A";
        case -6:  return "E STD  ->  Bb STANDARD";
        case -5:  return "E STD  ->  B BARITONE / 7-STR";
        case -4:  return "E STD  ->  C STANDARD";
        case -3:  return "E STD  ->  C# / Db STANDARD";
        case -2:  return "E STD  ->  D STANDARD";
        case -1:  return "E STD  ->  Eb HALF-STEP DOWN";
        case 0:   return "BYPASS TRANSPARENT  (0 ST)";
        case 1:   return "E STD  ->  F STANDARD (+1)";
        case 2:   return "E STD  ->  F# CAPO 2";
        case 3:   return "E STD  ->  G CAPO 3";
        case 4:   return "E STD  ->  G# MAJOR 3RD";
        case 5:   return "E STD  ->  A FOURTH (+5)";
        case 6:   return "E STD  ->  Bb TRITONE";
        case 7:   return "E STD  ->  B FIFTH (+7)";
        case 12:  return "E STD  ->  OCTAVE UP (+1 OCT)";
        default:  return "TRANSPOSE " + juce::String(st > 0 ? "+" : "") + juce::String(st) + " SEMITONES";
    }
}

void PolyShiftAudioProcessorEditor::timerCallback() {
    tips_.hideIfStale();
    meterInDb_ = processor_.getInputLevelDb();
    meterOutDb_ = processor_.getOutputLevelDb();
    transientGlow_ = processor_.getTransientActivity();
    chugGlow_ = processor_.getChugActivity();
    latencyMs_ = processor_.getCurrentLatencyMs();
    processor_.copySpectrum(spectrum_.data(), static_cast<int>(spectrum_.size()));

    chugBtn_.getProperties().set("glow", chugGlow_);

    const auto& apvts = processor_.getAPVTS();
    const float rawTrans = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamTranspose);
    const bool snap = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamSnap) >= 0.5f;
    const float dispTrans = snap ? std::round(rawTrans) : rawTrans;
    const int modeIdx = static_cast<int>(std::lround(*apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamMode)));
    updateModeButtons(modeIdx);

    const auto accent = getCurrentAccent(dispTrans);
    lnf_.setAccentColour(accent);

    // Update live numeric readouts
    const float fine = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamFine);
    const float form = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamFormant);
    const float atk  = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamAttack);
    const float mix  = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamMix);
    const float inG  = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamInGain);
    const float outG = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamOutGain);

    fineVal_.setText((fine >= 0.0f ? "+" : "") + juce::String(fine, 0) + " c", juce::dontSendNotification);
    formantVal_.setText(juce::String(form, 0) + "%", juce::dontSendNotification);
    attackVal_.setText(juce::String(atk, 0) + "%", juce::dontSendNotification);
    mixVal_.setText(juce::String(mix, 0) + "%", juce::dontSendNotification);
    inGainVal_.setText((inG >= 0.0f ? "+" : "") + juce::String(inG, 1) + " dB", juce::dontSendNotification);
    outGainVal_.setText((outG >= 0.0f ? "+" : "") + juce::String(outG, 1) + " dB", juce::dontSendNotification);

    repaint();
}

void PolyShiftAudioProcessorEditor::drawMeter(juce::Graphics& g, juce::Rectangle<float> bounds,
                                              float levelDb, const juce::String& label) {
    // Meter slot background
    g.setColour(juce::Colour{0xff0b0d11});
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

    const float norm = std::clamp((levelDb + 60.0f) / 60.0f, 0.0f, 1.0f);
    if (norm > 0.01f) {
        const auto inner = bounds.reduced(2.5f);
        const float fillH = inner.getHeight() * norm;
        const auto fillRect = juce::Rectangle<float>(inner.getX(), inner.getBottom() - fillH, inner.getWidth(), fillH);

        juce::ColourGradient grad(juce::Colour{0xfff04d4d}, inner.getX(), inner.getY(),
                                  juce::Colour{0xff2ad48e}, inner.getX(), inner.getBottom(), false);
        grad.addColour(0.22, kAmberAccent);
        grad.addColour(0.60, kCyanAccent);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(fillRect, 2.0f);
    }

    g.setColour(kTextMuted);
    g.setFont(buzzrig::tokens::typography::displayFont(10.0f));
    g.drawText(label, juce::Rectangle<float>(bounds.getX() - 8.0f, bounds.getBottom() + 4.0f,
                                             bounds.getWidth() + 16.0f, 14.0f),
               juce::Justification::centred);
}

void PolyShiftAudioProcessorEditor::drawSpectrumDisplay(juce::Graphics& g, juce::Rectangle<float> bounds,
                                                        juce::Colour accent) {
    // Dark OLED screen housing
    g.setColour(juce::Colour{0xff090b0f});
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(bounds, 8.0f, 1.2f);

    const auto inner = bounds.reduced(8.0f, 6.0f);

    // Subtle frequency grid lines
    g.setColour(juce::Colour{0xff181e29});
    for (int i = 1; i < 4; ++i) {
        const float y = inner.getY() + inner.getHeight() * (static_cast<float>(i) / 4.0f);
        g.drawHorizontalLine(static_cast<int>(y), inner.getX(), inner.getRight());
    }

    // Live 64-band spectrum curve at bottom 52% of OLED
    const auto specRect = inner.withTrimmedTop(inner.getHeight() * 0.42f);
    juce::Path strokePath;
    juce::Path fillPath;
    const int n = static_cast<int>(spectrum_.size());
    for (int i = 0; i < n; ++i) {
        const float x = specRect.getX() + specRect.getWidth() * (static_cast<float>(i) / static_cast<float>(n - 1));
        const float y = specRect.getBottom() - specRect.getHeight() * std::clamp(spectrum_[static_cast<size_t>(i)], 0.0f, 1.0f);
        if (i == 0) {
            strokePath.startNewSubPath(x, y);
            fillPath.startNewSubPath(x, specRect.getBottom());
            fillPath.lineTo(x, y);
        } else {
            strokePath.lineTo(x, y);
            fillPath.lineTo(x, y);
        }
    }
    fillPath.lineTo(specRect.getRight(), specRect.getBottom());
    fillPath.closeSubPath();

    juce::ColourGradient fillGrad(accent.withAlpha(0.28f), specRect.getX(), specRect.getY(),
                                  accent.withAlpha(0.01f), specRect.getX(), specRect.getBottom(), false);
    g.setGradientFill(fillGrad);
    g.fillPath(fillPath);

    g.setColour(accent.withAlpha(0.75f));
    g.strokePath(strokePath, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Digital Semitone Readout
    const auto& apvts = processor_.getAPVTS();
    const float rawTrans = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamTranspose);
    const bool snap = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamSnap) >= 0.5f;
    const float dispTrans = snap ? std::round(rawTrans) : rawTrans;

    juce::String transText;
    if (std::abs(dispTrans) < 0.005f) {
        transText = "0 ST";
    } else if (snap) {
        const int st = static_cast<int>(std::lround(dispTrans));
        transText = (st > 0 ? "+" : "") + juce::String(st) + " ST";
    } else {
        transText = (dispTrans > 0.0f ? "+" : "") + juce::String(dispTrans, 2) + " ST";
    }

    g.setColour(accent.brighter(0.25f));
    g.setFont(buzzrig::tokens::typography::displayFont(44.0f));
    g.drawText(transText, inner.withHeight(52.0f), juce::Justification::centred);

    // Tuning guide subtitle
    g.setColour(kTextPrimary.withAlpha(0.82f));
    g.setFont(buzzrig::tokens::typography::displayFont(11.5f));
    g.drawText(getTuningHint(dispTrans), inner.withTrimmedTop(50.0f).withHeight(18.0f), juce::Justification::centred);

    // Active CHUG status pill in top-right of OLED
    const bool chugOn = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamChug) >= 0.5f;
    if (chugOn) {
        const float act = std::clamp(chugGlow_, 0.0f, 1.0f);
        const auto pill = juce::Rectangle<float>(inner.getRight() - 56.0f, inner.getY() + 2.0f, 54.0f, 18.0f);
        g.setColour(kChugAccent.withAlpha(0.18f + 0.22f * act));
        g.fillRoundedRectangle(pill, 4.0f);
        g.setColour(kChugAccent.withAlpha(0.85f));
        g.drawRoundedRectangle(pill, 4.0f, 1.0f);

        const auto dotC = juce::Point<float>(pill.getX() + 8.5f, pill.getCentreY());
        if (act > 0.05f) {
            g.setColour(kChugAccent.withAlpha(0.45f * act));
            g.fillEllipse(dotC.x - 5.0f, dotC.y - 5.0f, 10.0f, 10.0f);
        }
        g.setColour(kChugAccent.brighter(0.25f * act));
        g.fillEllipse(dotC.x - 2.5f, dotC.y - 2.5f, 5.0f, 5.0f);

        g.setColour(kTextPrimary);
        g.setFont(buzzrig::tokens::typography::displayFont(9.5f));
        g.drawText("CHUG", pill.withTrimmedLeft(13.0f).withTrimmedRight(3.0f), juce::Justification::centred);
    }
}

void PolyShiftAudioProcessorEditor::paint(juce::Graphics& g) {
    // Brushed obsidian-carbon chassis background
    juce::ColourGradient bgGrad(juce::Colour{0xff141820}, 0.0f, 0.0f,
                                kBgDark, 0.0f, static_cast<float>(getHeight()), false);
    g.setGradientFill(bgGrad);
    g.fillAll();

    // Top header bar
    const auto headerRect = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(getWidth()), 56.0f);
    g.setColour(juce::Colour{0xff0c0e13});
    g.fillRect(headerRect);
    g.setColour(kBorderSubtle);
    g.drawHorizontalLine(56, 0.0f, static_cast<float>(getWidth()));

    const auto& apvts = processor_.getAPVTS();
    const float rawTrans = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamTranspose);
    const bool snap = *apvts.getRawParameterValue(PolyShiftAudioProcessor::kParamSnap) >= 0.5f;
    const float dispTrans = snap ? std::round(rawTrans) : rawTrans;
    const auto accent = getCurrentAccent(dispTrans);

    // Brand Logo
    g.setColour(kTextPrimary);
    g.setFont(buzzrig::tokens::typography::displayFont(20.0f));
    g.drawText("POLYSHIFT", 18, 8, 150, 24, juce::Justification::centredLeft);

    g.setColour(accent.withAlpha(0.9f));
    g.setFont(buzzrig::tokens::typography::displayFont(9.5f));
    g.drawText("POLYPHONIC PITCH ENGINE", 19, 31, 165, 14, juce::Justification::centredLeft);

    // Latency & Transient LED badge in top-right
    g.setColour(kBgCard);
    g.fillRoundedRectangle(latencyBadgeRect_, 6.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(latencyBadgeRect_, 6.0f, 1.0f);

    // Transient LED dot
    const auto ledCentre = juce::Point<float>(latencyBadgeRect_.getX() + 13.0f, latencyBadgeRect_.getCentreY());
    const float glow = std::clamp(transientGlow_, 0.0f, 1.0f);
    if (glow > 0.05f) {
        g.setColour(kAmberAccent.withAlpha(0.45f * glow));
        g.fillEllipse(ledCentre.x - 7.0f, ledCentre.y - 7.0f, 14.0f, 14.0f);
    }
    g.setColour(juce::Colour{0xff2b3242}.interpolatedWith(kAmberAccent.brighter(0.3f), glow));
    g.fillEllipse(ledCentre.x - 3.5f, ledCentre.y - 3.5f, 7.0f, 7.0f);

    g.setColour(kTextPrimary);
    g.setFont(buzzrig::tokens::typography::monoFont(11.0f, true));
    g.drawText(juce::String(latencyMs_, 1) + " ms",
               latencyBadgeRect_.withTrimmedLeft(22.0f).withTrimmedRight(6.0f),
               juce::Justification::centredRight);

    // Main center stage card
    const auto stageRect = juce::Rectangle<float>(104.0f, 72.0f, static_cast<float>(getWidth()) - 208.0f, 212.0f);
    g.setColour(kBgPanel);
    g.fillRoundedRectangle(stageRect, 12.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(stageRect, 12.0f, 1.2f);

    // Label under hero Transpose knob
    g.setColour(kTextMuted);
    g.setFont(buzzrig::tokens::typography::displayFont(11.0f));
    g.drawText("TRANSPOSE", transposeKnob_.getX(), transposeKnob_.getBottom() - 2,
               transposeKnob_.getWidth(), 16, juce::Justification::centred);

    // OLED Spectrum + Digital Readout
    drawSpectrumDisplay(g, oledRect_, accent);

    // Side Input / Output peak meters
    drawMeter(g, inMeterRect_, meterInDb_, "IN");
    drawMeter(g, outMeterRect_, meterOutDb_, "OUT");

    // Lower recessed control deck
    g.setColour(kBgPanel);
    g.fillRoundedRectangle(deckRect_, 12.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(deckRect_, 12.0f, 1.2f);

    // Subtle bottom footer line
    g.setColour(kTextMuted.withAlpha(0.55f));
    g.setFont(buzzrig::tokens::typography::displayFont(10.0f, false));
    g.drawText("Asymmetric Exact-COLA STFT  |  Rigid Phase-Locked Vocoder  |  Bark Formant Lock  |  Dynamic Chug",
               22, getHeight() - 22, getWidth() - 44, 16, juce::Justification::centredLeft);
}

void PolyShiftAudioProcessorEditor::resized() {
    const int W = getWidth();
    notices_.setBounds(W - 84, getHeight() - 23, 62, 14);

    // Top bar layout
    presetBox_.setBounds(185, 13, 210, 30);

    const int modeX = 412;
    modeTightBtn_.setBounds(modeX, 14, 62, 28);
    modeBalancedBtn_.setBounds(modeX + 66, 14, 82, 28);
    modeUltraBtn_.setBounds(modeX + 152, 14, 60, 28);

    latencyBadgeRect_ = juce::Rectangle<float>(static_cast<float>(W - 102), 14.0f, 84.0f, 28.0f);

    // Side Flanks: Input & Output Meters + Gain Knobs
    inMeterRect_  = juce::Rectangle<float>(22.0f, 76.0f, 16.0f, 188.0f);
    outMeterRect_ = juce::Rectangle<float>(static_cast<float>(W - 38), 76.0f, 16.0f, 188.0f);

    inGainKnob_.setBounds(44, 128, 52, 52);
    inGainName_.setBounds(40, 112, 60, 15);
    inGainVal_.setBounds(40, 180, 60, 16);

    outGainKnob_.setBounds(W - 96, 128, 52, 52);
    outGainName_.setBounds(W - 100, 112, 60, 15);
    outGainVal_.setBounds(W - 100, 180, 60, 16);

    // Main Hero Stage: Transpose Knob + OLED + Quick Step Buttons
    transposeKnob_.setBounds(126, 92, 156, 156);

    oledRect_ = juce::Rectangle<float>(304.0f, 92.0f, 312.0f, 128.0f);

    const int btnY = 232;
    stepDownBtn_.setBounds(304, btnY, 64, 32);
    resetZeroBtn_.setBounds(376, btnY, 64, 32);
    stepUpBtn_.setBounds(448, btnY, 64, 32);
    snapBtn_.setBounds(528, btnY, 88, 32);

    // Bottom Control Deck
    deckRect_ = juce::Rectangle<float>(22.0f, 300.0f, static_cast<float>(W - 44), 126.0f);

    const int knobW = 74;
    const int knobH = 74;
    const int startX = 64;
    const int spacing = 136;
    const int knobY = 324;

    auto placeDeckKnob = [&](int idx, juce::Slider& s, juce::Label& n, juce::Label& v) {
        const int x = startX + idx * spacing;
        n.setBounds(x - 10, knobY - 18, knobW + 20, 16);
        s.setBounds(x, knobY, knobW, knobH);
        v.setBounds(x - 10, knobY + knobH + 1, knobW + 20, 16);
    };

    placeDeckKnob(0, fineKnob_, fineName_, fineVal_);
    placeDeckKnob(1, formantKnob_, formantName_, formantVal_);
    placeDeckKnob(2, attackKnob_, attackName_, attackVal_);
    placeDeckKnob(3, mixKnob_, mixName_, mixVal_);

    chugBtn_.setBounds(W - 138, 322, 102, 36);
    stereoLinkBtn_.setBounds(W - 138, 368, 102, 32);
}
