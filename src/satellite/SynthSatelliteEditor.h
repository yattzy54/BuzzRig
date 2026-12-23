// SynthSatelliteEditor - compact UI of the Guitar Synth satellite, grouped as docs/gojira-measurements/v3/synth.jpeg:
// header (title, preset, MONO | POLY | ARPEGGIATOR, BYPASS), five knobs (Oscillator, Cutoff, Resonance, Env Mod,
// Mix), envelope panel with graph and A/D/S/R sliders, footer with the explicit voice source. Colours and fonts
// only from buzzrig/ui/DesignTokens.h.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/SynthSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <memory>

namespace buzzrig::satellite {

class SynthLookAndFeel : public EmbeddedFontLook {
public:
    SynthLookAndFeel() {
        namespace t = tokens;
        setColour(juce::ComboBox::backgroundColourId, t::surface::bgPanelElevated);
        setColour(juce::ComboBox::outlineColourId, t::border::strong);
        setColour(juce::ComboBox::textColourId, t::text::primary);
        setColour(juce::PopupMenu::backgroundColourId, t::surface::bgPanelElevated);
        setColour(juce::Slider::textBoxTextColourId, t::text::accent);
        setColour(juce::Slider::textBoxOutlineColourId, t::border::subtle);
        setColour(juce::Slider::thumbColourId, t::text::primary);
        setColour(juce::Slider::trackColourId, t::accent::neonCyan);
        setColour(juce::Slider::backgroundColourId, t::status::ledOff);
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                          juce::Slider&) override {
        namespace t = tokens;
        const auto b = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(6.0f);
        const float r = std::min(b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float angle = start + pos * (end - start);
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, start, end, true);
        value.addCentredArc(c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, start, angle, true);
        g.setColour(t::status::ledOff);
        g.strokePath(track, juce::PathStrokeType(3.5f));
        g.setColour(t::accent::neonCyan);
        g.strokePath(value, juce::PathStrokeType(3.5f));
        const float cap = r * 0.72f;
        g.setGradientFill(juce::ColourGradient(t::surface::metalBrushed, c.x, c.y - cap, t::surface::metalDark,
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
    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override {
        g.setColour(b.getToggleState() ? tokens::text::accent : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(13.0f, true, 0.08f));
        g.drawText(b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }
};

class SynthSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    static constexpr int kWidth = 760, kHeight = 480;

    explicit SynthSatelliteEditor(SynthSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();
        struct S { const char* id; const char* title; const char* suffix; };
        const S knobs[kKnobs] = {{"osc_wave", "OSCILLATOR", ""}, {"cutoff", "CUTOFF", " Hz"}, {"resonance", "RESONANCE", " %"},
                                 {"env_mod", "ENVELOPE / MOD", " %"}, {"mix", "MIX", " %"}};
        for (int i = 0; i < kKnobs; ++i)
            setUp(knobs_[i], knobLabels_[i], knobAttach_[i], knobs[i].id, knobs[i].title, knobs[i].suffix, true);
        const S env[kEnv] = {{"attack", "ATTACK", " ms"}, {"decay", "DECAY", " ms"}, {"sustain", "SUSTAIN", " %"},
                             {"release", "RELEASE", " ms"}};
        for (int i = 0; i < kEnv; ++i)
            setUp(env_[i], envLabels_[i], envAttach_[i], env[i].id, env[i].title, env[i].suffix, false);

        setUpChoice(modeButtons_, modeAttach_, "mode", {"MONO", "POLY", "ARPEGGIATOR"});
        setUpChoice(sourceButtons_, sourceAttach_, "source", {"AUDIO", "MIDI"});
        setUpChoice(slopeButtons_, slopeAttach_, "slope", {"12 dB", "24 dB"});

        bypass_.setButtonText("BYPASS");
        bypass_.setClickingTogglesState(true);
        addAndMakeVisible(bypass_);
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);

        preset_.setTextWhenNothingSelected("Preset");
        int id = 1;
        for (const auto& f : synthFactoryPresets())
            preset_.addItem(f.name, id++);
        preset_.addSeparator();
        preset_.addItem("Load JSON...", kLoadId);
        preset_.addItem("Save JSON...", kSaveId);
        preset_.onChange = [this] { choosePreset(preset_.getSelectedId()); };
        addAndMakeVisible(preset_);

        for (auto* l : {&source_, &notes_}) {
            l->setFont(tokens::typography::monoFont(12.0f));
            l->setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(*l);
        }
        notes_.setJustificationType(juce::Justification::centredRight);
        embedSliderBoxFonts(*this);
        setSize(kWidth, kHeight);
        timerCallback();
        startTimerHz(20);
    }
    ~SynthSatelliteEditor() override {
        stopTimer();
        setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override {
        namespace t = tokens;
        g.fillAll(t::surface::bgBase);
        auto panel = [&g](juce::Rectangle<int> r) {
            g.setColour(t::surface::bgPanel);
            g.fillRoundedRectangle(r.toFloat(), t::radii::lg);
            g.setColour(t::border::strong);
            g.drawRoundedRectangle(r.toFloat(), t::radii::lg, 1.2f);
        };
        panel({12, 84, kWidth - 24, 176});
        panel({12, 270, kWidth - 24, 170});
        g.setColour(t::text::accent);
        g.setFont(t::typography::displayFont(12.0f, true, t::typography::labelTracking));
        g.drawText("GUITAR SYNTH //", 20, 12, 180, 16, juce::Justification::centredLeft);
        g.setColour(t::text::primary);
        g.setFont(t::typography::displayFont(24.0f, true, t::typography::labelTracking));
        g.drawText("OVERLORD", 20, 30, 180, 30, juce::Justification::centredLeft);
        g.setColour(t::text::muted);
        g.setFont(t::typography::monoFont(11.0f));
        g.drawText("BUZZOUTER  /  SATELLITE", 20, kHeight - 30, 220, 20, juce::Justification::centredLeft);
        g.drawText("SOURCE", 456, 52, 70, 22, juce::Justification::centredRight);
        g.drawText("FILTER SLOPE", 24, 232, 100, 20, juce::Justification::centredLeft);
        const bool sub = knobs_[0].getValue() > 3.5;
        g.setColour(sub ? t::text::accent : t::text::muted);
        g.drawText(sub ? "SUB OCTAVE: -12st (ON)" : "SUB OCTAVE: OFF", kWidth - 224, 276, 200, 18,
                   juce::Justification::centredRight);
        drawEnvelope(g, {24, 298, kWidth - 48, 76});
    }

    void resized() override {
        notices_.setBounds(170, kHeight - 27, 58, 13);
        preset_.setBounds(206, 16, 220, 28);
        int x = 440;
        const int widths[] = {60, 60, 104};
        for (int i = 0; i < 3; ++i) {
            modeButtons_[static_cast<size_t>(i)].setBounds(x, 16, widths[i], 28);
            x += widths[i] + 2;
        }
        bypass_.setBounds(kWidth - 88, 16, 74, 28);
        sourceButtons_[0].setBounds(532, 52, 66, 22);
        sourceButtons_[1].setBounds(600, 52, 66, 22);
        slopeButtons_[0].setBounds(128, 232, 56, 20);
        slopeButtons_[1].setBounds(186, 232, 56, 20);
        const int cell = (kWidth - 48) / kKnobs;
        for (int i = 0; i < kKnobs; ++i) {
            knobs_[i].setBounds(24 + i * cell, 92, cell, 118);
            knobLabels_[i].setBounds(24 + i * cell, 210, cell, 20);
        }
        const int envCell = (kWidth - 48) / kEnv;
        for (int i = 0; i < kEnv; ++i) {
            envLabels_[i].setBounds(24 + i * envCell, 382, envCell - 8, 16);
            env_[i].setBounds(24 + i * envCell, 402, envCell - 8, 28);
        }
        source_.setBounds(232, kHeight - 30, 380, 20);
        notes_.setBounds(kWidth - 190, kHeight - 30, 172, 20);
    }

private:
    static constexpr int kKnobs = 5, kEnv = 4, kLoadId = 100, kSaveId = 101;
    using SliderAttach = std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>;

    void setUp(juce::Slider& s, juce::Label& l, SliderAttach& a, const char* id, const char* title, const char* suffix,
               bool rotary) {
        auto& apvts = proc_.getValueTreeState();
        if (rotary) {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxAbove, false, 92, 22);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        } else {
            s.setSliderStyle(juce::Slider::LinearHorizontal);
            s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
        }
        addAndMakeVisible(s);
        a = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, id, s);
        s.setTextValueSuffix(suffix);
        if (juce::String(id) == "osc_wave")
            s.textFromValueFunction = [](double v) {
                const char* names[] = {"SINE", "TRI", "SAW", "SQUARE", "SAW + SUB"};
                return juce::String(names[juce::jlimit(0, 4, static_cast<int>(v + 0.5))]);
            };
        else
            s.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)); }; // suffix added by Slider
        s.updateText();
        s.onValueChange = [this] { repaint(); };
        l.setText(title, juce::dontSendNotification);
        l.setJustificationType(rotary ? juce::Justification::centred : juce::Justification::centredLeft);
        l.setFont(tokens::typography::displayFont(13.0f, true, tokens::typography::labelTracking));
        l.setColour(juce::Label::textColourId, tokens::text::secondary);
        addAndMakeVisible(l);
    }

    template <size_t N>
    void setUpChoice(std::array<juce::TextButton, N>& buttons, std::unique_ptr<juce::ParameterAttachment>& attach,
                     const char* id, const std::array<const char*, N>& names) {
        auto* param = proc_.getValueTreeState().getParameter(id);
        attach = std::make_unique<juce::ParameterAttachment>(*param, [this, &buttons](float v) {
            for (size_t i = 0; i < N; ++i)
                buttons[i].setToggleState(static_cast<int>(i) == juce::roundToInt(v), juce::dontSendNotification);
            repaint();
        });
        for (size_t i = 0; i < N; ++i) {
            buttons[i].setButtonText(names[i]);
            buttons[i].onClick = [&attach, i] { attach->setValueAsCompleteGesture(static_cast<float>(i)); };
            addAndMakeVisible(buttons[i]);
        }
        attach->sendInitialUpdate();
    }

    void drawEnvelope(juce::Graphics& g, juce::Rectangle<int> area) {
        namespace t = tokens;
        const auto r = area.toFloat();
        g.setColour(t::border::subtle);
        for (int i = 0; i <= 8; ++i)
            g.drawVerticalLine(static_cast<int>(r.getX() + r.getWidth() * static_cast<float>(i) / 8.0f), r.getY(), r.getBottom());
        for (int i = 0; i <= 3; ++i)
            g.drawHorizontalLine(static_cast<int>(r.getY() + r.getHeight() * static_cast<float>(i) / 3.0f), r.getX(), r.getRight());
        const float a = static_cast<float>(env_[0].getValue()), d = static_cast<float>(env_[1].getValue()),
                    s = static_cast<float>(env_[2].getValue()) / 100.0f, rel = static_cast<float>(env_[3].getValue());
        // Square-root time axis so short attacks stay visible; the sustain plateau is fixed.
        const float wa = std::sqrt(a), wd = std::sqrt(d), wr = std::sqrt(rel), hold = 18.0f;
        const float scale = r.getWidth() / std::max(1.0f, wa + wd + hold + wr + 6.0f);
        const float top = r.getY() + 4.0f, bottom = r.getBottom() - 4.0f, ys = bottom - s * (bottom - top);
        const float x1 = r.getX() + wa * scale, x2 = x1 + wd * scale, x3 = x2 + hold * scale, x4 = x3 + wr * scale;
        juce::Path path;
        path.startNewSubPath(r.getX(), bottom);
        path.lineTo(x1, top);
        path.quadraticTo(x1 + (x2 - x1) * 0.3f, ys, x2, ys);
        path.lineTo(x3, ys);
        path.quadraticTo(x3 + (x4 - x3) * 0.3f, bottom, x4, bottom);
        g.setColour(t::accent::neonCyan);
        g.strokePath(path, juce::PathStrokeType(2.0f));
        for (const auto& pt : {juce::Point<float>(x1, top), {x2, ys}, {x3, ys}, {x4, bottom}})
            g.drawEllipse(pt.x - 4.0f, pt.y - 4.0f, 8.0f, 8.0f, 1.5f);
    }

    void timerCallback() override {
        const bool midi = sourceButtons_[1].getToggleState();
        const bool arp = modeButtons_[2].getToggleState(), poly = modeButtons_[1].getToggleState();
        const juce::String text = arp ? "ARP: held MIDI notes, 1/8 on host grid"
                                  : poly ? (midi ? "MIDI POLY: up to 8 keys" : "AUDIO POLY: chords from input, max 3 notes")
                                         : (midi ? "MIDI MONO: last key" : "AUDIO MONO: note tracking of input");
        source_.setText(text, juce::dontSendNotification);
        for (auto& b : sourceButtons_)
            b.setEnabled(! arp);
        juce::String held;
        for (int i = 0; i < GuitarSynth::kVoices; ++i)
            if (const int n = proc_.shownNote(i); n > 0)
                held << juce::MidiMessage::getMidiNoteName(n, true, true, 4) << " ";
        notes_.setText(held.isEmpty() ? "-" : held.trim(), juce::dontSendNotification);
    }

    void choosePreset(int id) {
        std::string error;
        if (id >= 1 && id <= static_cast<int>(synthFactoryPresets().size())) {
            proc_.importPresetJson(synthFactoryPresets()[static_cast<size_t>(id - 1)].json, error);
        } else if (id == kLoadId || id == kSaveId) {
            const bool save = id == kSaveId;
            chooser_ = std::make_unique<juce::FileChooser>(save ? "Save preset" : "Load preset",
                juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("synth-preset.json"), "*.json");
            const int flags = juce::FileBrowserComponent::canSelectFiles
                | (save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                        : juce::FileBrowserComponent::openMode);
            chooser_->launchAsync(flags, [this, save](const juce::FileChooser& fc) {
                const auto f = fc.getResult();
                if (f == juce::File()) return;
                std::string err;
                if (save) {
                    if (! f.replaceWithText(proc_.exportPresetJson())) source_.setText("Save failed", juce::dontSendNotification);
                } else if (! proc_.importPresetJson(f.loadFileAsString(), err)) {
                    source_.setText("Rejected: " + juce::String(err), juce::dontSendNotification);
                }
            });
            preset_.setSelectedId(0, juce::dontSendNotification);
        }
    }

    SynthSatelliteProcessor& proc_;
    SynthLookAndFeel laf_;
    juce::Slider knobs_[kKnobs], env_[kEnv];
    juce::Label knobLabels_[kKnobs], envLabels_[kEnv], source_, notes_;
    SliderAttach knobAttach_[kKnobs], envAttach_[kEnv];
    std::array<juce::TextButton, 3> modeButtons_;
    std::array<juce::TextButton, 2> sourceButtons_, slopeButtons_;
    std::unique_ptr<juce::ParameterAttachment> modeAttach_, sourceAttach_, slopeAttach_;
    juce::TextButton bypass_;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach_;
    juce::ComboBox preset_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
};

inline juce::AudioProcessorEditor* SynthSatelliteProcessor::createEditor() { return new SynthSatelliteEditor(*this); }

} // namespace buzzrig::satellite
