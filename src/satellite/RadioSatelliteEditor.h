// RadioSatelliteEditor — compact UI of the Radio / Lo-Fi satellite (v3 stage 15).
//
// Layout follows docs/gojira-measurements/v3/lofi.jpeg: colour-mode selector and Bypass in the header; Low Cut,
// High Cut, a band display, Drive and Mix; Noise Crackle and Mono under the display. The display shows the cut-offs
// the DSP really uses and says so when the high cut is limited to 1.1 x low cut. Colours/fonts only from
// buzzrig/ui/DesignTokens.h. Header-only, included by RadioSatelliteProcessor.h users.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/RadioSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <cmath>
#include <memory>

namespace buzzrig::satellite {

class RadioSatelliteLookAndFeel : public EmbeddedFontLook {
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
        g.setColour(t::border::strong);
        g.drawEllipse(c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);
        const float arcR = radius - 3.0f;
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        value.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);
        const juce::PathStrokeType stroke(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour(t::status::ledOff);
        g.strokePath(track, stroke);
        g.setColour(t::accent::neonCyan);
        g.strokePath(value, stroke);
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
        const auto lit = b.getComponentID() == "bypass" ? t::status::clipRed : t::accent::neonCyan;
        g.setColour(on ? lit.withAlpha(0.18f) : t::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, t::radii::md);
        g.setColour(on ? lit : (highlighted ? t::border::strong : t::border::subtle));
        g.drawRoundedRectangle(r, t::radii::md, 1.2f);
        g.setColour(on ? lit : t::text::secondary);
        g.setFont(t::typography::displayFont(13.0f, true, t::typography::labelTracking));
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

class RadioSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit RadioSatelliteEditor(RadioSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        const char* ids[kKnobs] = {"low_cut", "high_cut", "drive", "mix"};
        const char* titles[kKnobs] = {"LOW CUT", "HIGH CUT", "DRIVE / GRIT", "MIX"};
        const char* suffixes[kKnobs] = {" Hz", " Hz", " %", " %"};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = sliders_[i];
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 84, 20);
            s.setColour(juce::Slider::textBoxTextColourId, tokens::text::primary);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            addAndMakeVisible(s);
            attach_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, ids[i], s);
            // After the attachment: it installs the parameter's own text conversion.
            const juce::String suffix(suffixes[i]);
            s.textFromValueFunction = [suffix](double v) { return juce::String(juce::roundToInt(v)) + suffix; };
            s.updateText();
            auto* param = apvts.getParameter(ids[i]);
            s.setDoubleClickReturnValue(true, static_cast<double>(param->convertFrom0to1(param->getDefaultValue())));
            labels_[i].setText(titles[i], juce::dontSendNotification);
            labels_[i].setJustificationType(juce::Justification::centred);
            labels_[i].setFont(tokens::typography::displayFont(14.0f, true, tokens::typography::labelTracking));
            labels_[i].setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(labels_[i]);
        }
        const char* modeNames[3] = {"TUBE", "TRANSISTOR", "TELEPHONE"};
        const char* noiseNames[3] = {"OFF", "LOW", "HIGH"};
        setupChoice(modeButtons_, modeNames, "mode", 1, modeAttach_);
        setupChoice(noiseButtons_, noiseNames, "noise", 2, noiseAttach_);

        mono_.setButtonText("MONO");
        bypass_.setButtonText("BYPASS");
        bypass_.setComponentID("bypass");
        addAndMakeVisible(mono_);
        addAndMakeVisible(bypass_);
        monoAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("mono"), mono_);
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);

        exportBtn_.setButtonText("EXPORT");
        importBtn_.setButtonText("IMPORT");
        exportBtn_.onClick = [this] { doExport(); };
        importBtn_.onClick = [this] { doImport(); };
        addAndMakeVisible(exportBtn_);
        addAndMakeVisible(importBtn_);

        for (auto* l : {&noiseLabel_, &pdcLabel_, &statusLabel_, &bandLabel_, &limitLabel_}) {
            l->setFont(tokens::typography::monoFont(12.0f));
            l->setColour(juce::Label::textColourId, tokens::text::muted);
            addAndMakeVisible(*l);
        }
        noiseLabel_.setText("NOISE CRACKLE", juce::dontSendNotification);
        noiseLabel_.setJustificationType(juce::Justification::centred);
        pdcLabel_.setJustificationType(juce::Justification::centredRight);
        bandLabel_.setJustificationType(juce::Justification::centred);
        bandLabel_.setFont(tokens::typography::monoFont(15.0f, true));
        bandLabel_.setColour(juce::Label::textColourId, tokens::text::accent);
        limitLabel_.setJustificationType(juce::Justification::centred);
        limitLabel_.setColour(juce::Label::textColourId, tokens::status::clipRed);
        limitLabel_.setFont(tokens::typography::monoFont(12.0f, true));

        embedSliderBoxFonts(*this);
        setSize(820, 340);
        refresh();
        startTimerHz(15);   // follows host automation and state restore
    }
    ~RadioSatelliteEditor() override {
        stopTimer();
        setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override {
        namespace t = tokens;
        g.fillAll(t::surface::bgBase);
        const auto panel = getLocalBounds().toFloat().reduced(t::spacing::sm);
        g.setGradientFill(juce::ColourGradient(t::surface::bgPanelElevated, 0, panel.getY(), t::surface::bgPanel, 0,
                                               panel.getBottom(), false));
        g.fillRoundedRectangle(panel, t::radii::lg);
        g.setColour(t::border::strong);
        g.drawRoundedRectangle(panel, t::radii::lg, 1.2f);
        g.setColour(t::text::primary);
        g.setFont(t::typography::displayFont(24.0f, true, t::typography::labelTracking));
        g.drawText("RADIO // LO-FI", 24, 18, 260, 28, juce::Justification::centredLeft);

        // Band display: logarithmic 50 Hz .. 12 kHz, shaded between the effective cut-offs.
        const auto d = display_.toFloat();
        g.setColour(t::surface::metalDark);
        g.fillRoundedRectangle(d, t::radii::md);
        g.setColour(band_.limited ? t::status::clipRed : t::border::strong);
        g.drawRoundedRectangle(d, t::radii::md, 1.2f);
        const auto scale = d.reduced(10.0f, 8.0f).withHeight(48.0f);
        const auto xOf = [&scale](float hz) {
            const float n = std::log(hz / 50.0f) / std::log(12000.0f / 50.0f);
            return scale.getX() + juce::jlimit(0.0f, 1.0f, n) * scale.getWidth();
        };
        g.setColour(t::accent::neonCyan.withAlpha(0.18f));
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(xOf(band_.lowCutHz), scale.getY(),
                                                              xOf(band_.effectiveHighHz), scale.getBottom()));
        g.setColour(t::text::muted);
        for (float hz : {100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f})
            g.drawVerticalLine(juce::roundToInt(xOf(hz)), scale.getCentreY() - 8.0f, scale.getCentreY() + 8.0f);
        g.drawHorizontalLine(juce::roundToInt(scale.getCentreY()), scale.getX(), scale.getRight());
        g.setColour(t::accent::neonCyan);
        for (float hz : {band_.lowCutHz, band_.effectiveHighHz})
            g.fillRect(xOf(hz) - 1.0f, scale.getY(), 2.0f, scale.getHeight());
    }

    void resized() override {
        notices_.setBounds(24, 48, 58, 13);
        auto area = getLocalBounds().reduced(20);
        auto head = area.removeFromTop(34);
        bypass_.setBounds(head.removeFromRight(100).reduced(0, 2));
        head.removeFromLeft(280);
        const int widths[3] = {80, 120, 120};
        for (size_t i = 0; i < 3; ++i) {
            modeButtons_[i].setBounds(head.removeFromLeft(widths[i]).reduced(0, 2));
            head.removeFromLeft(4);
        }
        auto foot = area.removeFromBottom(30);
        importBtn_.setBounds(foot.removeFromRight(72));
        foot.removeFromRight(6);
        exportBtn_.setBounds(foot.removeFromRight(72));
        pdcLabel_.setBounds(foot.removeFromRight(180));
        statusLabel_.setBounds(foot);
        area.removeFromTop(16);
        area.removeFromBottom(8);

        constexpr int knobW = 130, knobH = 170;
        auto placeKnob = [this](juce::Rectangle<int> cell, size_t i) {
            labels_[i].setBounds(cell.removeFromTop(22));
            sliders_[i].setBounds(cell.removeFromTop(knobH - 22));
        };
        placeKnob(area.removeFromLeft(knobW), 0);
        placeKnob(area.removeFromLeft(knobW), 1);
        placeKnob(area.removeFromRight(knobW), 3);
        placeKnob(area.removeFromRight(knobW), 2);

        auto mid = area.reduced(8, 0);
        display_ = mid.removeFromTop(112);
        auto text = display_.reduced(6, 0);
        text.removeFromTop(60);
        bandLabel_.setBounds(text.removeFromTop(24));
        limitLabel_.setBounds(text.removeFromTop(22));
        mid.removeFromTop(8);
        noiseLabel_.setBounds(mid.removeFromTop(18));
        auto row = mid.removeFromTop(30);
        const int w = (row.getWidth() - 12) / 4;
        for (auto& b : noiseButtons_) {
            b.setBounds(row.removeFromLeft(w));
            row.removeFromLeft(2);
        }
        mono_.setBounds(row.removeFromRight(w));
    }

    // Test hooks.
    juce::Slider& slider(size_t i) { return sliders_[i]; }
    juce::ToggleButton& modeButton(size_t i) { return modeButtons_[i]; }
    juce::ToggleButton& noiseButton(size_t i) { return noiseButtons_[i]; }
    juce::String bandText() const { return bandLabel_.getText(); }
    juce::String limitText() const { return limitLabel_.getText(); }
    juce::String pdcText() const { return pdcLabel_.getText(); }
    void refreshNow() { refresh(); }

private:
    static constexpr size_t kKnobs = 4;
    using Choice = std::array<juce::ToggleButton, 3>;

    void setupChoice(Choice& buttons, const char* const (&names)[3], const char* id, int group,
                     std::unique_ptr<juce::ParameterAttachment>& attach) {
        auto& param = *proc_.getValueTreeState().getParameter(id);
        attach = std::make_unique<juce::ParameterAttachment>(param, [&buttons](float v) {
            const int index = juce::jlimit(0, 2, juce::roundToInt(v));
            for (int i = 0; i < 3; ++i)
                buttons[static_cast<size_t>(i)].setToggleState(i == index, juce::dontSendNotification);
        });
        for (size_t i = 0; i < 3; ++i) {
            auto& b = buttons[i];
            b.setButtonText(names[i]);
            b.setRadioGroupId(group);
            b.setClickingTogglesState(true);
            b.onClick = [&b, a = attach.get(), i] {
                if (b.getToggleState()) a->setValueAsCompleteGesture(static_cast<float>(i));
            };
            addAndMakeVisible(b);
        }
        attach->sendInitialUpdate();
    }

    static juce::String hzText(float hz) {
        return hz < 1000.0f ? juce::String(juce::roundToInt(hz)) + " Hz" : juce::String(hz / 1000.0f, 2) + " kHz";
    }
    void refresh() {
        band_ = proc_.effectiveBand();
        bandLabel_.setText(hzText(band_.lowCutHz) + " - " + hzText(band_.effectiveHighHz), juce::dontSendNotification);
        limitLabel_.setText(band_.limited ? "HIGH CUT LIMITED (set " + hzText(band_.requestedHighHz) + ")"
                                          : juce::String(),
                            juce::dontSendNotification);
        labels_[1].setColour(juce::Label::textColourId,
                             band_.limited ? tokens::status::clipRed : tokens::text::secondary);
        pdcLabel_.setText("PDC " + juce::String(proc_.getLatencySamples()) + " smp", juce::dontSendNotification);
        repaint(display_);
    }
    void timerCallback() override { refresh(); }

    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>("Export Radio preset",
                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                           .getChildFile("radio-preset.json"),
                                                       "*.json");
        chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this](const juce::FileChooser& fc) {
                                  const auto f = fc.getResult();
                                  if (f == juce::File()) return;
                                  const bool ok = f.replaceWithText(proc_.exportPresetJson());
                                  setStatus(ok ? "Exported " + f.getFileName() : "Export failed", ! ok);
                              });
    }
    void doImport() {
        chooser_ = std::make_unique<juce::FileChooser>("Import Radio preset", juce::File(), "*.json");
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

    RadioSatelliteProcessor& proc_;
    RadioSatelliteLookAndFeel laf_;
    RadioSatelliteProcessor::Band band_;
    juce::Rectangle<int> display_;
    std::array<juce::Slider, kKnobs> sliders_;
    std::array<juce::Label, kKnobs> labels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attach_;
    Choice modeButtons_, noiseButtons_;
    std::unique_ptr<juce::ParameterAttachment> modeAttach_, noiseAttach_;
    juce::ToggleButton mono_, bypass_;
    std::unique_ptr<juce::ButtonParameterAttachment> monoAttach_, bypassAttach_;
    juce::TextButton exportBtn_, importBtn_;
    juce::Label noiseLabel_, pdcLabel_, statusLabel_, bandLabel_, limitLabel_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
};

inline juce::AudioProcessorEditor* RadioSatelliteProcessor::createEditor() { return new RadioSatelliteEditor(*this); }

} // namespace buzzrig::satellite
