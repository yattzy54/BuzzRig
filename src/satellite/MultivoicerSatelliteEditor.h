// MultivoicerSatelliteEditor — compact UI following docs/gojira-measurements/v3/multivoice.jpeg: mode and
// PRE/POST switches, Bypass; Key, Scale, Voices, Detune/Spread, Mix knobs; four voice lanes with the interval
// and the note now sung, under each its switch, interval, LEVEL and PAN (an old state shows VOICES and EDIT VOICES
// instead); Humanize; preset EXPORT/IMPORT and the PDC read-out. Colours and fonts come only from
// buzzrig/ui/DesignTokens.h. Header-only, included by MultivoicerSatelliteProcessor.h.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/MultivoicerSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

namespace buzzrig::satellite {

class MultivoicerLookAndFeel : public EmbeddedFontLook {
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
        g.setColour(t::border::subtle);
        g.strokePath(track, juce::PathStrokeType(3.0f));
        g.setColour(t::accent::neonCyan);
        g.strokePath(value, juce::PathStrokeType(3.0f));
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.5f, -radius * 0.7f, 3.0f, radius * 0.35f, 1.0f);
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
    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        namespace t = tokens;
        g.setColour(b.getToggleState() ? t::text::accent : t::text::secondary);
        g.setFont(t::typography::displayFont(13.0f, true, 0.08f));
        g.drawText(b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }
};

class MultivoicerSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MultivoicerSatelliteEditor(MultivoicerSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        struct K { const char* id; const char* title; };
        const K knobs[kKnobs] = {{"key", "KEY"}, {"scale", "SCALE"}, {"voices", "VOICES"},
                                 {"detune", "DETUNE / SPREAD"}, {"mix", "MIX"}};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = sliders_[i];
            auto* param = apvts.getParameter(knobs[i].id);
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 100, 20);
            s.setColour(juce::Slider::textBoxTextColourId, tokens::text::accent);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            addAndMakeVisible(s);
            attach_[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, knobs[i].id, s);
            // The attachment installs the parameter's text functions; add the units afterwards.
            if (i == 2)
                s.textFromValueFunction = [](double v) {
                    return juce::String(juce::roundToInt(v)) + (v < 1.5 ? " VOICE" : " VOICES"); };
            if (i == 3)
                s.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " cents"; };
            if (i == 4)
                s.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " %"; };
            s.updateText();
            s.setDoubleClickReturnValue(true, static_cast<double>(param->convertFrom0to1(param->getDefaultValue())));
            labels_[i].setText(knobs[i].title, juce::dontSendNotification);
            labels_[i].setJustificationType(juce::Justification::centred);
            labels_[i].setFont(tokens::typography::displayFont(13.0f, true, tokens::typography::labelTracking));
            labels_[i].setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(labels_[i]);
        }
        addSwitch(modeButtons_[0], "DIATONIC", "mode", 0);
        addSwitch(modeButtons_[1], "CHORDAL", "mode", 1);
        addSwitch(modeButtons_[2], "MIDI", "mode", 2);
        addSwitch(position_[0], "PRE", "position", 0);
        addSwitch(position_[1], "POST", "position", 1);
        addSwitch(human_[0], "OFF", "humanize", 0);
        addSwitch(human_[1], "LOW 5 ms", "humanize", 1);
        addSwitch(human_[2], "HIGH 15 ms", "humanize", 2);

        // The voices: ON, interval of the mode (degree or semitones), LEVEL, PAN, DETUNE, DELAY.
        const auto voices = card::multivoicerVoicesDesc();
        for (size_t k = 0; k < voiceUi_.size(); ++k) {
            auto& ui = voiceUi_[k];
            const auto id = [&](size_t field) { return juce::String(voices.params[k * card::kVoiceFields + field].id); };
            ui.on.setButtonText("VOICE " + juce::String(k + 1));
            ui.on.setClickingTogglesState(true);
            addChildComponent(ui.on);
            ui.onAttach = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter(id(card::kVoiceOn)), ui.on);
            const char* prefix[] = {"", "", "LEVEL ", "PAN ", "DETUNE ", "DELAY "};
            const char* suffix[] = {"", " st", " dB", "", " ct", " ms"};
            for (size_t i = 0; i < ui.bars.size(); ++i) {
                auto& s = ui.bars[i];
                auto* param = apvts.getParameter(id(i + 1));
                s.setSliderStyle(juce::Slider::LinearBar);
                s.setColour(juce::Slider::trackColourId, tokens::accent::neonCyan.withAlpha(0.18f));
                s.setColour(juce::Slider::textBoxTextColourId, tokens::text::accent);
                s.setColour(juce::Slider::textBoxOutlineColourId, tokens::border::subtle);
                addChildComponent(s);
                ui.barAttach[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, id(i + 1), s);
                // The attachment installs the parameter's text functions; the name goes in front of its text.
                s.textFromValueFunction = [name = juce::String(prefix[i]), text = s.textFromValueFunction](double v) { return name + text(v); };
                s.valueFromTextFunction = [name = juce::String(prefix[i]).trim(), value = s.valueFromTextFunction](const juce::String& t) {
                    return value(t.trim().startsWithIgnoreCase(name) ? t.trim().substring(name.length()).trim() : t);
                };
                s.setTextValueSuffix(suffix[i]);
                s.updateText();
                s.setDoubleClickReturnValue(true, static_cast<double>(param->convertFrom0to1(param->getDefaultValue())));
            }
        }
        editVoices_.setButtonText("EDIT VOICES");
        editVoices_.setTooltip("Edit each voice including detune and delay. VOICES automation stops acting.");
        editVoices_.onClick = [this] { proc_.editVoices(); refresh(); };
        addChildComponent(editVoices_);

        bypass_.setButtonText("BYPASS");
        bypass_.setClickingTogglesState(true);
        addAndMakeVisible(bypass_);
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);
        exportBtn_.setButtonText("EXPORT");
        importBtn_.setButtonText("IMPORT");
        exportBtn_.onClick = [this] { doExport(); };
        importBtn_.onClick = [this] { doImport(); };
        addAndMakeVisible(exportBtn_);
        addAndMakeVisible(importBtn_);
        for (auto* l : {&pdcLabel_, &statusLabel_}) {
            l->setFont(tokens::typography::monoFont(12.0f));
            l->setColour(juce::Label::textColourId, tokens::text::muted);
            addAndMakeVisible(*l);
        }
        pdcLabel_.setJustificationType(juce::Justification::centredRight);
        embedSliderBoxFonts(*this);
        setSize(720, 636);
        refresh();
        startTimerHz(15);
    }
    ~MultivoicerSatelliteEditor() override {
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
        g.setFont(t::typography::displayFont(22.0f, true, t::typography::labelTracking));
        g.drawText("MULTIVOICER", 24, 16, 220, 26, juce::Justification::centredLeft);
        g.setColour(t::accent::neonCyan);
        g.setFont(t::typography::displayFont(13.0f, false, t::typography::labelTracking));
        g.drawText("// HARMONIZER", 24, 42, 220, 16, juce::Justification::centredLeft);
        g.setColour(t::text::muted);
        g.drawText("HUMANIZE", humanArea_.getX() - 90, humanArea_.getY(), 84, humanArea_.getHeight(),
                   juce::Justification::centredRight);

        // Voice lanes: interval of each voice and the note it sings now.
        g.setColour(t::surface::metalDark);
        g.fillRoundedRectangle(laneArea_.toFloat(), t::radii::md);
        g.setColour(t::border::subtle);
        g.drawRoundedRectangle(laneArea_.toFloat(), t::radii::md, 1.0f);
        auto lanes = laneArea_.reduced(8);
        const int width = lanes.getWidth() / multivoice::kVoices;
        const juce::Colour colours[] = {t::accent::electricBlue.brighter(0.6f), t::accent::cyberPurple,
                                        t::accent::neonCyan, t::accent::neonCyanBright};
        for (int k = 0; k < multivoice::kVoices; ++k) {
            auto lane = lanes.removeFromLeft(width).reduced(4, 0);
            const bool active = multivoice::isVoiceOn(shown_, k);
            const auto colour = active ? colours[k] : t::border::strong;
            // -12..12 st from the bottom to the top; MIDI notes have no fixed place
            const int up = shown_.mode == multivoice::Mode::Midi ? 0 : multivoice::targetNote(60, shown_, shown_.mode, k) - 60;
            const int y = lane.getY() + 40 - up * 26 / 12;
            g.setColour(colour);
            g.fillRect(lane.getX(), y, lane.getWidth(), 2);
            g.fillEllipse(static_cast<float>(lane.getCentreX()) - 5.0f, static_cast<float>(y) - 4.0f, 10.0f, 10.0f);
            g.setColour(active ? t::text::primary : t::text::muted);
            g.setFont(t::typography::displayFont(13.0f, true, 0.04f));
            g.drawText(intervalText(k) + (active ? "" : " (off)"), lane.getX(), lane.getBottom() - 34,
                       lane.getWidth(), 16, juce::Justification::centred);
            g.setColour(active ? t::text::accent : t::text::muted);
            g.setFont(t::typography::monoFont(13.0f));
            g.drawText(active && sung_[static_cast<size_t>(k)] >= 0 ? noteName(sung_[static_cast<size_t>(k)])
                                                                    : juce::String("--"),
                       lane.getX(), lane.getBottom() - 16, lane.getWidth(), 14, juce::Justification::centred);
        }
    }

    void resized() override {
        notices_.setBounds(140, 44, 58, 13);
        auto area = getLocalBounds().reduced(20);
        auto head = area.removeFromTop(44);
        head.removeFromLeft(230);
        bypass_.setBounds(head.removeFromRight(90).reduced(0, 8));
        head.removeFromRight(16);
        position_[1].setBounds(head.removeFromRight(56).reduced(0, 8));
        position_[0].setBounds(head.removeFromRight(56).reduced(0, 8));
        for (auto& b : modeButtons_)
            b.setBounds(head.removeFromLeft(86).reduced(1, 8));

        auto foot = area.removeFromBottom(28);
        exportBtn_.setBounds(foot.removeFromRight(72));
        foot.removeFromRight(6);
        importBtn_.setBounds(foot.removeFromRight(72));
        pdcLabel_.setBounds(foot.removeFromRight(230));
        statusLabel_.setBounds(foot);
        area.removeFromBottom(8);
        auto human = area.removeFromBottom(26);
        humanArea_ = human.removeFromRight(276);
        auto h = humanArea_;
        for (auto& b : human_)
            b.setBounds(h.removeFromLeft(92).reduced(1, 0));
        area.removeFromBottom(8);
        const auto edit = area.removeFromBottom(168);
        editVoices_.setBounds(edit.withSizeKeepingCentre(160, 30));
        for (size_t k = 0; k < voiceUi_.size(); ++k) {
            const int w = (edit.getWidth() - 16) / static_cast<int>(voiceUi_.size());
            auto c = juce::Rectangle<int>(edit.getX() + 8 + static_cast<int>(k) * w, edit.getY(), w, edit.getHeight()).reduced(4, 0);
            auto& ui = voiceUi_[k];
            ui.on.setBounds(c.removeFromTop(28).reduced(0, 2));
            const auto interval = c.removeFromTop(28).reduced(0, 2);
            ui.bars[0].setBounds(interval);
            ui.bars[1].setBounds(interval);
            for (size_t i = 2; i < ui.bars.size(); ++i)
                ui.bars[i].setBounds(c.removeFromTop(28).reduced(0, 2));
        }
        area.removeFromBottom(4);
        laneArea_ = area.removeFromBottom(144);
        area.removeFromBottom(6);
        area.removeFromTop(8);
        const int cell = area.getWidth() / static_cast<int>(kKnobs);
        for (size_t i = 0; i < kKnobs; ++i) {
            auto c = area.removeFromLeft(cell);
            labels_[i].setBounds(c.removeFromBottom(18));
            sliders_[i].setBounds(c);
        }
    }

    // Test hooks. Call refresh() to pull the current parameter values.
    void refresh() { timerCallback(); }
    juce::String knobText(size_t i) { return sliders_[i].getTextFromValue(sliders_[i].getValue()); }
    juce::String laneText(int k) const { return intervalText(k); }
    int activeVoices() const { return multivoice::countVoices(shown_); }
    juce::String voiceText(size_t k, size_t bar) { return voiceUi_[k].bars[bar].getTextFromValue(voiceUi_[k].bars[bar].getValue()); }
    bool voiceControlsShown() const { return voiceUi_[0].on.isVisible() && ! editVoices_.isVisible() && ! sliders_[2].isVisible(); }
    bool preShown() const { return position_[0].getToggleState() && ! position_[1].getToggleState(); }
    bool postShown() const { return position_[1].getToggleState() && ! position_[0].getToggleState(); }
    juce::String pdcText() const { return pdcLabel_.getText(); }

    static juce::String noteName(int midi) {
        return juce::MidiMessage::getMidiNoteName(midi, true, true, 4);
    }

private:
    static constexpr size_t kKnobs = 5;

    struct Switch : juce::TextButton {
        juce::RangedAudioParameter* param = nullptr;
        int index = 0;
    };

    void addSwitch(Switch& b, const char* text, const char* id, int index) {
        b.setButtonText(text);
        b.param = proc_.getValueTreeState().getParameter(id);
        b.index = index;
        b.onClick = [this, &b] {
            b.param->beginChangeGesture();
            b.param->setValueNotifyingHost(b.param->convertTo0to1(static_cast<float>(b.index)));
            b.param->endChangeGesture();
            refresh();
        };
        addAndMakeVisible(b);
    }

    int value(const char* id) const {
        auto* p = proc_.getValueTreeState().getParameter(id);
        return juce::roundToInt(p->convertFrom0to1(p->getValue()));
    }

    juce::String intervalText(int k) const {
        if (mode_ == 2)
            return "MIDI note " + juce::String(k + 1);
        if (shown_.ownVoices) {
            const auto& v = shown_.voice[static_cast<size_t>(k)];
            if (mode_ == 1)
                return (v.semitones > 0 ? "+" : "") + juce::String(v.semitones) + " st";
            return card::multivoicerVoicesDesc().params[static_cast<size_t>(k) * card::kVoiceFields + card::kVoiceDegree]
                .enumKeys[static_cast<size_t>(v.degree + multivoice::kMaxDegree)];
        }
        if (k >= 2)
            return k == 2 ? "+12 st (Oct up)" : "-12 st (Oct down)";
        if (mode_ == 1) { // fixed intervals of the tonic chord
            const int st = multivoice::scaleSemitones(static_cast<multivoice::Scale>(scale_))[k == 0 ? 2 : 4];
            return k == 0 ? juce::String(st == 4 ? "+3rd (Major)" : "+3rd (Minor)")
                          : juce::String(st == 7 ? "+5th (Perfect)" : "+5th");
        }
        return k == 0 ? "+3rd (in scale)" : "+5th (in scale)";
    }

    void timerCallback() override {
        // Polling covers automation and state restore without cross-thread listeners.
        mode_ = value("mode");
        scale_ = value("scale");
        shown_ = proc_.currentParams();
        const bool own = shown_.ownVoices;
        sliders_[2].setVisible(! own);
        labels_[2].setVisible(! own);
        labels_[3].setText(own ? "DETUNE" : "DETUNE / SPREAD", juce::dontSendNotification);
        editVoices_.setVisible(! own);
        for (auto& ui : voiceUi_) {
            ui.on.setVisible(own);
            ui.bars[0].setVisible(own && mode_ == 0);
            ui.bars[1].setVisible(own && mode_ == 1);
            for (size_t i = 2; i < ui.bars.size(); ++i)
                ui.bars[i].setVisible(own);
        }
        for (auto* b : {&modeButtons_[0], &modeButtons_[1], &modeButtons_[2], &position_[0], &position_[1],
                        &human_[0], &human_[1], &human_[2]})
            b->setToggleState(juce::roundToInt(b->param->convertFrom0to1(b->param->getValue())) == b->index,
                              juce::dontSendNotification);
        for (int k = 0; k < multivoice::kVoices; ++k)
            sung_[static_cast<size_t>(k)] = proc_.core().voiceNote(k);
        const int n = proc_.getLatencySamples();
        const double sr = proc_.getSampleRate() > 0.0 ? proc_.getSampleRate() : 48000.0;
        pdcLabel_.setText("PDC " + juce::String(n) + " smp (" + juce::String(1000.0 * n / sr, 2) + " ms)",
                          juce::dontSendNotification);
        repaint(laneArea_);
    }

    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>("Export Multivoicer preset",
                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                           .getChildFile("multivoicer-preset.json"),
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
        chooser_ = std::make_unique<juce::FileChooser>("Import Multivoicer preset", juce::File(), "*.json");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  std::string err;
                                  if (proc_.importPresetJson(f.loadFileAsString(), err))
                                      setStatus("Imported " + f.getFileName(), false);
                                  else
                                      setStatus("Rejected: " + juce::String(err), true);
                                  refresh();
                              });
    }
    void setStatus(const juce::String& t, bool error) {
        statusLabel_.setColour(juce::Label::textColourId, error ? tokens::status::clipRed : tokens::text::muted);
        statusLabel_.setText(t, juce::dontSendNotification);
    }

    MultivoicerSatelliteProcessor& proc_;
    MultivoicerLookAndFeel laf_;
    std::array<juce::Slider, kKnobs> sliders_;
    std::array<juce::Label, kKnobs> labels_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attach_;
    std::array<Switch, 3> modeButtons_, human_;
    std::array<Switch, 2> position_;
    struct VoiceUi {
        juce::TextButton on;
        std::unique_ptr<juce::ButtonParameterAttachment> onAttach;
        std::array<juce::Slider, card::kVoiceFields - 1> bars;
        std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, card::kVoiceFields - 1> barAttach;
    };
    std::array<VoiceUi, multivoice::kVoices> voiceUi_;
    juce::TextButton editVoices_;
    juce::TextButton bypass_, exportBtn_, importBtn_;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach_;
    juce::Label pdcLabel_, statusLabel_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
    juce::Rectangle<int> laneArea_, humanArea_;
    std::array<int, multivoice::kVoices> sung_{-1, -1, -1, -1};
    int mode_ = 0, scale_ = 1;
    multivoice::Params shown_;
};

inline juce::AudioProcessorEditor* MultivoicerSatelliteProcessor::createEditor() {
    return new MultivoicerSatelliteEditor(*this);
}

} // namespace buzzrig::satellite
