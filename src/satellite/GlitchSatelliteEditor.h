// GlitchSatelliteEditor — compact UI of the Glitch satellite (v3 stage 17).
//
// Layout follows docs/gojira-measurements/v3/glitch.jpeg: header (title, factory presets, Stutter/Texture/Laser,
// Bypass), five knobs (Rate, Grain/Length, Pitch Drop, Chaos, Mix), 16 step indicators with the active step,
// DAW Sync + Free BPM, Filter, Smooth, Seed and preset export/import. Colours/fonts come only from
// buzzrig/ui/DesignTokens.h. The steps are indicators, not editable. Header-only.
#pragma once

#include "buzzrig/ui/DesignTokens.h"
#include "buzzrig/ui/EmbeddedFontLook.h"
#include "buzzrig/ui/NoticesPanel.h"
#include "satellite/GlitchSatelliteProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

namespace buzzrig::satellite {

class GlitchSatelliteLookAndFeel : public EmbeddedFontLook {
public:
    GlitchSatelliteLookAndFeel() {
        namespace t = tokens;
        setColour(juce::ComboBox::backgroundColourId, t::surface::metalDark);
        setColour(juce::ComboBox::outlineColourId, t::border::strong);
        setColour(juce::ComboBox::textColourId, t::text::primary);
        setColour(juce::PopupMenu::backgroundColourId, t::surface::bgPanelElevated);
        setColour(juce::Slider::textBoxTextColourId, t::text::primary);
        setColour(juce::Slider::textBoxOutlineColourId, t::border::subtle);
        setColour(juce::Slider::trackColourId, t::accent::cyberPurple);
        setColour(juce::Slider::backgroundColourId, t::surface::metalDark);
        setColour(juce::Slider::thumbColourId, t::text::secondary);
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                          juce::Slider& s) override {
        namespace t = tokens;
        const auto b = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(6.0f);
        const float radius = std::min(b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float angle = start + pos * (end - start);
        g.setColour(t::surface::metalDark);
        g.fillEllipse(c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        const float arcR = radius - 3.0f;
        const float from = s.getMinimum() < 0.0 ? 0.5f * (start + end) : start; // bipolar: arc from the centre
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, start, end, true);
        value.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, std::min(from, angle), std::max(from, angle), true);
        g.setColour(t::status::ledOff);
        g.strokePath(track, juce::PathStrokeType(3.0f));
        g.setColour(s.isEnabled() ? t::accent::cyberPurple : t::text::muted);
        g.strokePath(value, juce::PathStrokeType(3.0f));
        const float capR = radius * 0.66f;
        g.setGradientFill(juce::ColourGradient(t::surface::metalBrushed, c.x, c.y - capR, t::surface::metalGunmetal,
                                               c.x, c.y + capR, false));
        g.fillEllipse(c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f);
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.5f, -capR, 3.0f, capR * 0.5f, 1.0f);
        g.setColour(t::text::primary);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(c.x, c.y));
    }
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool) override {
        namespace t = tokens;
        const auto r = b.getLocalBounds().toFloat().reduced(1.0f);
        const bool on = b.getToggleState();
        g.setColour(on ? t::accent::cyberPurple.withAlpha(0.3f) : t::surface::bgPanelElevated);
        g.fillRoundedRectangle(r, t::radii::md);
        g.setColour(on ? t::accent::cyberPurple : (highlighted ? t::border::active : t::border::strong));
        g.drawRoundedRectangle(r, t::radii::md, 1.2f);
    }
    juce::Font getTextButtonFont(juce::TextButton&, int) override {
        return tokens::typography::displayFont(13.0f, true, 0.08f);
    }
};

// 16 indicators of the current 16-step window: height/colour = what the step does, outline = active step.
class GlitchStepView : public juce::Component {
public:
    void update(int mode, uint32_t seed, float chaos, int64_t step) {
        if (mode == mode_ && seed == seed_ && chaos == chaos_ && step == step_) return;
        mode_ = mode; seed_ = seed; chaos_ = chaos; step_ = step;
        repaint();
    }
    int activeIndex() const noexcept { return step_ < 0 ? -1 : static_cast<int>(step_ % 16); }
    void paint(juce::Graphics& g) override {
        namespace t = tokens;
        auto area = getLocalBounds().toFloat();
        const float cell = area.getWidth() / 16.0f;
        const int64_t first = step_ < 0 ? 0 : step_ - step_ % 16;
        for (int i = 0; i < 16; ++i) {
            const auto box = area.removeFromLeft(cell).reduced(3.0f);
            g.setColour(t::surface::metalDark);
            g.fillRoundedRectangle(box, t::radii::md);
            float level = 0.25f;
            auto colour = t::accent::neonCyan;
            switch (GlitchCore::stepAction(mode_, seed_, chaos_, first + i)) {
            case GlitchCore::Action::Capture: level = 1.0f; break;
            case GlitchCore::Action::Repeat: level = 0.6f; colour = t::accent::cyberPurple; break;
            case GlitchCore::Action::Reverse: level = 0.85f; colour = t::accent::electricBlue; break;
            case GlitchCore::Action::Jump: level = 0.6f; colour = t::accent::cyberPurple; break;
            case GlitchCore::Action::Zap: level = 0.8f; colour = t::accent::cyberPurple; break;
            case GlitchCore::Action::Live: break;
            }
            g.setColour(colour.withAlpha(i == activeIndex() ? 1.0f : 0.45f));
            g.fillRoundedRectangle(box.withTop(box.getBottom() - box.getHeight() * level), t::radii::md);
            g.setColour(i == activeIndex() ? t::text::primary : t::border::strong);
            g.drawRoundedRectangle(box, t::radii::md, i == activeIndex() ? 2.0f : 1.0f);
        }
    }

private:
    int mode_ = -1;
    uint32_t seed_ = 0;
    float chaos_ = -1.0f;
    int64_t step_ = -1;
};

class GlitchSatelliteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit GlitchSatelliteEditor(GlitchSatelliteProcessor& p) : AudioProcessorEditor(p), proc_(p) {
        setLookAndFeel(&laf_);
        auto& apvts = p.getValueTreeState();

        struct K { const char* id; const char* title; const char* suffix; };
        const K knobs[kKnobs] = {{"rate", "RATE", ""}, {"grain_len", "GRAIN / LENGTH", " ms"},
                                 {"pitch_drop", "PITCH DROP", " st"}, {"chaos", "CHAOS", " %"}, {"mix", "MIX", " %"}};
        for (size_t i = 0; i < kKnobs; ++i) {
            auto& s = knobs_[i];
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 84, 20);
            s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            addAndMakeVisible(s);
            knobAttach_[i] = attach(knobs[i].id, s);
            s.setTextValueSuffix(knobs[i].suffix);
            s.updateText();
            title(knobTitles_[i], knobs[i].title);
        }

        const K linears[kLinears] = {{"filter", "FILTER (LP / HP)", " %"}, {"smooth", "SMOOTH", " ms"},
                                     {"free_bpm", "FREE BPM", ""}, {"seed", "SEED", ""}};
        for (size_t i = 0; i < kLinears; ++i) {
            auto& s = linears_[i];
            const bool isSeed = i == 3;
            s.setSliderStyle(isSeed ? juce::Slider::IncDecButtons : juce::Slider::LinearHorizontal);
            s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 58, 20);
            addAndMakeVisible(s);
            linearAttach_[i] = attach(linears[i].id, s);
            s.setTextValueSuffix(linears[i].suffix);
            s.updateText();
            title(linearTitles_[i], linears[i].title);
        }

        const char* modes[] = {"STUTTER", "TEXTURE", "LASER"};
        for (int i = 0; i < 3; ++i) {
            auto& b = modes_[static_cast<size_t>(i)];
            b.setButtonText(modes[i]);
            b.onClick = [this, i] { setParam("mode", static_cast<float>(i)); refresh(); };
            addAndMakeVisible(b);
        }
        bypass_.setButtonText("BYPASS");
        sync_.setButtonText("DAW SYNC");
        for (auto* b : {&bypass_, &sync_}) {
            b->setClickingTogglesState(true);
            addAndMakeVisible(*b);
        }
        bypassAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("bypass"), bypass_);
        syncAttach_ = std::make_unique<juce::ButtonParameterAttachment>(*apvts.getParameter("sync_daw"), sync_);

        presets_.setTextWhenNothingSelected("Factory presets");
        for (int i = 0; i < kNumPresets; ++i)
            presets_.addItem(kPresets[i].name, i + 1);
        presets_.onChange = [this] { loadPreset(presets_.getSelectedId() - 1); };
        addAndMakeVisible(presets_);

        exportBtn_.setButtonText("EXPORT");
        importBtn_.setButtonText("IMPORT");
        exportBtn_.onClick = [this] { doExport(); };
        importBtn_.onClick = [this] { doImport(); };
        for (auto* b : {&exportBtn_, &importBtn_}) addAndMakeVisible(*b);

        status_.setFont(tokens::typography::monoFont(12.0f));
        status_.setColour(juce::Label::textColourId, tokens::text::muted);
        addAndMakeVisible(status_);
        addAndMakeVisible(steps_);
        refresh();
        embedSliderBoxFonts(*this);
        setSize(720, 430);
        startTimerHz(30);
    }
    ~GlitchSatelliteEditor() override {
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
        g.setFont(t::typography::displayFont(20.0f, true, t::typography::labelTracking));
        g.drawText("GLITCH // STUTTER", 20, 20, 220, 28, juce::Justification::centredLeft);
    }

    void resized() override {
        notices_.setBounds(20, 48, 58, 13);
        auto area = getLocalBounds().reduced(18);
        auto head = area.removeFromTop(32);
        head.removeFromLeft(220);
        bypass_.setBounds(head.removeFromRight(80));
        head.removeFromRight(12);
        for (int i = 2; i >= 0; --i)
            modes_[static_cast<size_t>(i)].setBounds(head.removeFromRight(80));
        head.removeFromRight(12);
        presets_.setBounds(head);
        area.removeFromTop(14);

        auto knobRow = area.removeFromTop(150);
        const int cellW = knobRow.getWidth() / static_cast<int>(kKnobs);
        for (size_t i = 0; i < kKnobs; ++i) {
            auto cell = knobRow.removeFromLeft(cellW);
            knobTitles_[i].setBounds(cell.removeFromBottom(20));
            knobs_[i].setBounds(cell);
        }
        area.removeFromTop(10);
        steps_.setBounds(area.removeFromTop(60));
        area.removeFromTop(12);

        auto rowA = area.removeFromTop(26);
        linearTitles_[0].setBounds(rowA.removeFromLeft(130));
        linears_[0].setBounds(rowA.removeFromLeft(220));
        rowA.removeFromLeft(14);
        linearTitles_[1].setBounds(rowA.removeFromLeft(80));
        linears_[1].setBounds(rowA);
        area.removeFromTop(8);
        auto rowB = area.removeFromTop(26);
        sync_.setBounds(rowB.removeFromLeft(110));
        rowB.removeFromLeft(20);
        linearTitles_[2].setBounds(rowB.removeFromLeft(80));
        linears_[2].setBounds(rowB.removeFromLeft(220));
        rowB.removeFromLeft(14);
        linearTitles_[3].setBounds(rowB.removeFromLeft(60));
        linears_[3].setBounds(rowB.removeFromLeft(130));

        auto foot = area.removeFromBottom(28);
        importBtn_.setBounds(foot.removeFromRight(76));
        foot.removeFromRight(6);
        exportBtn_.setBounds(foot.removeFromRight(76));
        status_.setBounds(foot);
    }

    // Test hooks.
    juce::String knobText(size_t i) { return knobs_[i].getTextFromValue(knobs_[i].getValue()); }
    void refreshNow() { refresh(); }
    bool modeOn(size_t i) const { return modes_[i].getToggleState(); }
    bool freeBpmEnabled() const { return linears_[2].isEnabled(); }
    void selectPreset(int i) { loadPreset(i); refresh(); }

private:
    static constexpr size_t kKnobs = 5, kLinears = 4;
    static constexpr int kNumPresets = 3;
    struct Preset { const char* name; const char* json; };
    static constexpr Preset kPresets[kNumPresets] = {
        {"Breakdown Stutter 1/16", R"({"schemaVersion":1,"module":"glitch","params":{"mode":"Stutter","rate":"1/16","grain_len":500,"chaos":0,"mix":100}})"},
        {"Scattered Texture", R"({"schemaVersion":1,"module":"glitch","params":{"mode":"Texture","rate":"1/8","grain_len":60,"chaos":65,"mix":60}})"},
        {"Laser Drop", R"({"schemaVersion":1,"module":"glitch","params":{"mode":"Laser","rate":"1/8","grain_len":180,"pitch_drop":-24,"chaos":0,"mix":100}})"},
    };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach(const char* id, juce::Slider& s) {
        return std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc_.getValueTreeState(), id, s);
    }
    void title(juce::Label& l, const char* text) {
        l.setText(text, juce::dontSendNotification);
        l.setJustificationType(juce::Justification::centred);
        l.setFont(tokens::typography::displayFont(12.0f, true, tokens::typography::labelTracking));
        l.setColour(juce::Label::textColourId, tokens::text::secondary);
        addAndMakeVisible(l);
    }
    void setParam(const char* id, float value) {
        auto* p = proc_.getValueTreeState().getParameter(id);
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(value));
        p->endChangeGesture();
    }
    // A preset is a partial card: everything it does not name (bypass, seed, ...) returns to the factory default.
    void loadPreset(int i) {
        if (i < 0 || i >= kNumPresets) return;
        std::string error;
        setStatus(proc_.importPresetJson(kPresets[i].json, error) ? juce::String(kPresets[i].name)
                                                                  : juce::String(error), false);
    }
    void refresh() {
        const auto p = proc_.currentParams();
        for (int i = 0; i < 3; ++i)
            modes_[static_cast<size_t>(i)].setToggleState(p.mode == i, juce::dontSendNotification);
        linears_[2].setEnabled(! p.syncDaw);
        knobs_[2].setEnabled(p.mode == GlitchCore::Laser); // Pitch Drop acts in Laser only
        steps_.update(p.mode, p.seed, p.chaos, p.bypass ? -1 : proc_.core().uiStep());
    }
    void timerCallback() override { refresh(); }

    void doExport() {
        chooser_ = std::make_unique<juce::FileChooser>(
            "Export Glitch preset",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("glitch-preset.json"), "*.json");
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
        chooser_ = std::make_unique<juce::FileChooser>("Import Glitch preset", juce::File(), "*.json");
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
    void setStatus(const juce::String& text, bool error) {
        status_.setColour(juce::Label::textColourId, error ? tokens::status::clipRed : tokens::text::muted);
        status_.setText(text, juce::dontSendNotification);
    }

    GlitchSatelliteProcessor& proc_;
    GlitchSatelliteLookAndFeel laf_;
    std::array<juce::Slider, kKnobs> knobs_;
    std::array<juce::Label, kKnobs> knobTitles_;
    std::array<juce::Slider, kLinears> linears_;
    std::array<juce::Label, kLinears> linearTitles_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> knobAttach_;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kLinears> linearAttach_;
    std::array<juce::TextButton, 3> modes_;
    juce::TextButton bypass_, sync_, exportBtn_, importBtn_;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach_, syncAttach_;
    juce::ComboBox presets_;
    juce::Label status_;
    GlitchStepView steps_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NoticesButton notices_{*this};
};

inline juce::AudioProcessorEditor* GlitchSatelliteProcessor::createEditor() { return new GlitchSatelliteEditor(*this); }

} // namespace buzzrig::satellite
