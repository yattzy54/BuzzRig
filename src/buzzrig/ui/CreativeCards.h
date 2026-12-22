// CreativeCards — the three cards of the CREATIVE tab as data (16-ui-creative): Glitch, Radio, Multivoicer.
// Every parameter of a module description (src/card/) has exactly one control whose id is that parameter id; ranges,
// defaults, units and choices are read from the description. "band", "lanes" and "steps" are read-outs, not parameters.
// The connecting tasks (15-radio-int, 17-glitch-int, 20-multi-int) attach parameters and feed the read-outs.
//
// Not taken from the satellites: preset export/import and factory presets (BuzzRig has its own presets), the PDC line
// (the footer shows the latency), the satellite's standalone title and status line.
#pragma once

#include <array>
#include <cmath>

#include "buzzrig/ui/EffectCard.h"
#include "card/GlitchCard.h"
#include "card/MultivoicerCard.h"
#include "card/modules/RadioDesc.h"

namespace buzzrig {

// Radio: the pass band the DSP really uses, and a warning when the high cut is held above the low cut.
class BandReadout : public juce::Component {
public:
    BandReadout() { setInterceptsMouseClicks(false, false); }

    void setBand(float lowHz, float highHz, float requestedHighHz, bool limited) {
        low_ = lowHz; high_ = highHz; requested_ = requestedHighHz; limited_ = limited;
        repaint();
    }
    juce::String bandText() const { return hz(low_) + " - " + hz(high_); }
    juce::String limitText() const { return limited_ ? "HIGH CUT LIMITED (set " + hz(requested_) + ")" : juce::String(); }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat();
        drawInsetPanel(g, box, 4.0f, tokens::surface::bgBase, limited_ ? tokens::status::clipRed : tokens::border::strong, false);
        const auto scale = box.reduced(10.0f, 0.0f).withTrimmedTop(8.0f).withHeight(18.0f);
        const auto xOf = [&scale](float f) { // logarithmic 50 Hz .. 12 kHz
            const float n = std::log(juce::jmax(50.0f, f) / 50.0f) / std::log(12000.0f / 50.0f);
            return scale.getX() + juce::jlimit(0.0f, 1.0f, n) * scale.getWidth();
        };
        g.setColour(tokens::accent::neonCyan.withAlpha(0.18f));
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(xOf(low_), scale.getY(), xOf(high_), scale.getBottom()));
        g.setColour(tokens::text::muted);
        g.fillRect(scale.getX(), scale.getCentreY(), scale.getWidth(), 1.0f);
        for (const float f : {100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f})
            g.fillRect(xOf(f), scale.getCentreY() - 4.0f, 1.0f, 9.0f);
        g.setColour(tokens::accent::neonCyan);
        for (const float f : {low_, high_}) g.fillRect(xOf(f) - 1.0f, scale.getY(), 2.0f, scale.getHeight());

        auto text = getLocalBounds().withTrimmedTop(28);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(limited_ ? 12.0f : 15.0f, true));
        g.drawText(bandText(), text.removeFromTop(limited_ ? 18 : 30), juce::Justification::centred);
        if (limited_) {
            g.setColour(tokens::status::clipRed);
            g.setFont(tokens::typography::monoFont(10.0f, true));
            g.drawText(limitText(), text.removeFromTop(14), juce::Justification::centred);
        }
    }

    static juce::String hz(float f) {
        return f < 1000.0f ? juce::String(juce::roundToInt(f)) + " Hz" : juce::String(f / 1000.0f, 2) + " kHz";
    }

private:
    float low_ = 0.0f, high_ = 0.0f, requested_ = 0.0f;
    bool limited_ = false;
};

// Multivoicer: one lane per voice with its interval and the note it sings now.
class VoiceLanes : public juce::Component {
public:
    static constexpr int kVoices = 4;
    struct Voice {
        juce::String interval, note {"--"};
        bool active = true;
    };

    VoiceLanes() { setInterceptsMouseClicks(false, false); }
    void setVoices(std::array<Voice, kVoices> voices) { voices_ = std::move(voices); repaint(); }
    const std::array<Voice, kVoices>& voices() const noexcept { return voices_; }

    void paint(juce::Graphics& g) override {
        drawInsetPanel(g, getLocalBounds().toFloat(), 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        const int w = getWidth() / kVoices;
        for (int k = 0; k < kVoices; ++k) {
            const auto& v = voices_[static_cast<size_t>(k)];
            auto lane = juce::Rectangle<int>(k * w, 0, w, getHeight()).reduced(4, 6);
            g.setColour(v.active ? tokens::accent::neonCyan : tokens::border::strong);
            g.fillRect(lane.removeFromTop(2));
            g.setColour(v.active ? tokens::text::primary : tokens::text::muted);
            g.setFont(tokens::typography::displayFont(12.0f, true, 0.04f));
            g.drawText(v.interval, lane.removeFromTop(20), juce::Justification::centred);
            g.setFont(tokens::typography::monoFont(14.0f, true));
            g.drawText(v.active ? v.note : juce::String("OFF"), lane, juce::Justification::centred);
        }
    }

private:
    std::array<Voice, kVoices> voices_;
};

namespace creative {

// The three cards share one grid: a switch row, a knob row, a second row of 66 px, a third of 26 px, BYPASS.
inline constexpr int kRow1 = 128, kRow2 = 184, kRow3 = 278, kRow4 = 372, kRow5 = 412;
inline constexpr int kLeft = 18, kWidth = 316, kKnobW = 64, kKnobH = 66;
inline constexpr int knobX(int column) { return 25 + 79 * column; } // four knobs across the card

struct Builder {
    card::ModuleDesc desc;
    card::RegisterOptions options;

    size_t index(const char* id) const {
        for (size_t i = 0; i < desc.params.size(); ++i)
            if (desc.params[i].id == id) return i;
        jassertfalse; // not a parameter of this module
        return 0;
    }
    EffectCard::Control make(const char* id, EffectCard::Kind kind, const char* label, juce::Rectangle<int> bounds) const {
        const auto i = index(id);
        const auto& p = desc.params[i];
        const auto& info = options.info[i];
        EffectCard::Control c{id, kind, label, bounds};
        for (const auto& key : p.enumKeys)
            c.options.add(kind == EffectCard::Kind::Switch ? juce::String(key).toUpperCase() : juce::String(key));
        c.range.value = p.def;
        if (p.kind == card::ParamKind::Float || p.kind == card::ParamKind::Int) {
            c.range.min = p.min;
            c.range.max = p.max;
            c.range.interval = p.kind == card::ParamKind::Int ? 1.0 : info.step;
            c.range.skew = info.skew;
            c.range.unit = info.unit;
        }
        return c;
    }
    EffectCard::Control knob(const char* id, const char* label, int x, int y, int w = kKnobW) const {
        return make(id, EffectCard::Kind::Knob, label, {x, y, w, kKnobH});
    }
    EffectCard::Control bypass() const { return make("bypass", EffectCard::Kind::Button, "BYPASS", {116, kRow5, 120, 26}); }
};

template <class View>
EffectCard::Control readout(const char* id, const char* label, juce::Rectangle<int> bounds, std::function<void(View&)> init) {
    EffectCard::Control c{id, EffectCard::Kind::Readout, label, bounds};
    c.make = [init] {
        auto view = std::make_unique<View>();
        init(*view);
        return std::unique_ptr<juce::Component>(std::move(view));
    };
    return c;
}

} // namespace creative

inline EffectCard::Spec glitchCardSpec() {
    using namespace creative;
    using K = EffectCard::Kind;
    const Builder m{card::glitchModuleDesc(), card::glitchRegisterOptions("", 1)};
    EffectCard::Control steps{"steps", K::Steps, "STEPS", {kLeft, kRow4, 228, 26}};
    steps.steps = 16;
    return {"card.glitch", "GLITCH", "STUTTER",
            {m.make("mode", K::Switch, "MODE", {kLeft, kRow1, kWidth, 26}),
             // what is heard
             m.knob("grain_len", "GRAIN / LENGTH", knobX(0), kRow2), m.knob("pitch_drop", "PITCH DROP", knobX(1), kRow2),
             m.knob("chaos", "CHAOS", knobX(2), kRow2), m.knob("mix", "MIX", knobX(3), kRow2),
             // timing, then the tone of the slices
             m.make("rate", K::Choice, "RATE", {20, kRow3, 75, 24}), m.make("sync_daw", K::Button, "DAW SYNC", {20, kRow3 + 36, 75, 26}),
             m.knob("free_bpm", "FREE BPM", knobX(1) - 5, kRow3, kKnobW + 10), m.knob("smooth", "SMOOTH", knobX(2), kRow3),
             m.knob("filter", "FILTER LP/HP", knobX(3), kRow3),
             steps, m.make("seed", K::Number, "SEED", {254, kRow4, 80, 26}),
             m.bypass()}};
}

inline EffectCard::Spec radioCardSpec() {
    using namespace creative;
    using K = EffectCard::Kind;
    const Builder m{card::radioModuleDesc(), card::radioRegisterOptions("", 1)};
    const float low = static_cast<float>(m.desc.params[m.index("low_cut")].def);
    const float high = static_cast<float>(m.desc.params[m.index("high_cut")].def);
    return {"card.radio", "RADIO", "LO-FI",
            {m.make("mode", K::Switch, "COLOR MODE", {kLeft, kRow1, kWidth, 26}),
             m.knob("low_cut", "LOW CUT", knobX(0), kRow2), m.knob("high_cut", "HIGH CUT", knobX(1), kRow2),
             m.knob("drive", "DRIVE / GRIT", knobX(2), kRow2), m.knob("mix", "MIX", knobX(3), kRow2),
             readout<BandReadout>("band", "ACTUAL BAND", {kLeft, kRow3, kWidth, kKnobH},
                                  [low, high](BandReadout& r) { r.setBand(low, high, high, false); }),
             m.make("noise", K::Switch, "NOISE CRACKLE", {kLeft, kRow4, 228, 26}),
             m.make("mono", K::Button, "MONO", {254, kRow4, 80, 26}),
             m.bypass()}};
}

inline EffectCard::Spec multivoicerCardSpec() {
    using namespace creative;
    using K = EffectCard::Kind;
    const Builder m{card::multivoicerModuleDesc(), card::multivoicerRegisterOptions("", 1)};
    // the intervals of the default mode (Diatonic) and the default number of voices
    const int count = juce::roundToInt(m.desc.params[m.index("voices")].def);
    return {"card.multivoicer", "MULTIVOICER", "HARMONY",
            {m.make("mode", K::Switch, "MODE", {kLeft, kRow1, 228, 26}),
             m.make("position", K::Switch, "POSITION", {254, kRow1, 80, 26}),
             m.make("key", K::Choice, "KEY", {kLeft, kRow2, 104, 24}), m.make("scale", K::Choice, "SCALE", {kLeft, kRow2 + 44, 104, 24}),
             m.knob("voices", "VOICES", 131, kRow2, 62), m.knob("detune", "DETUNE / SPREAD", 200, kRow2, 62),
             m.knob("mix", "MIX", 269, kRow2, 62),
             readout<VoiceLanes>("lanes", "VOICES NOW", {kLeft, kRow3, kWidth, kKnobH},
                                 [count](VoiceLanes& lanes) {
                                     lanes.setVoices({{{"+3RD", "--", count >= 1}, {"+5TH", "--", count >= 2},
                                                       {"+12 ST", "--", count >= 3}, {"-12 ST", "--", count >= 4}}});
                                 }),
             m.make("humanize", K::Switch, "HUMANIZE  0 / 5 / 15 ms", {kLeft, kRow4, kWidth, 26}),
             m.bypass()}};
}

} // namespace buzzrig
