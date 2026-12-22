// SynthCard — the Guitar Synth // Overlord card of the SYNTH tab as data (16-ui-synth). Every parameter of
// card/modules/SynthDesc.h, the description the satellite registers, has exactly one control whose id is that
// parameter id. "envelope", "voices" and "status" are read-outs, not parameters: the envelope graph, the notes of the
// gated voices and the source / sub octave lines of the satellite editor. 19-synth-int attaches and feeds them.
//
// Not taken from the satellite: preset export/import and factory presets (BuzzRig has its own presets), the standalone
// title and footer. The satellite shows no PDC line (latency 0) and no MIDI activity lamp.
#pragma once

#include <array>
#include <cmath>

#include "buzzrig/dsp/GuitarSynth.h"
#include "buzzrig/ui/CardBuilder.h"
#include "card/modules/SynthDesc.h"

namespace buzzrig {

// ADSR shape, drawn as in the satellite editor: square-root time so short attacks stay visible, fixed sustain plateau.
class EnvelopeReadout : public juce::Component {
public:
    EnvelopeReadout() { setInterceptsMouseClicks(false, false); }

    void setEnvelope(float attackMs, float decayMs, float sustainPercent, float releaseMs) {
        a_ = attackMs; d_ = decayMs; s_ = sustainPercent; r_ = releaseMs;
        repaint();
    }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat();
        drawInsetPanel(g, box, 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        const auto r = box.reduced(8.0f, 6.0f);
        const float wa = std::sqrt(a_), wd = std::sqrt(d_), wr = std::sqrt(r_), hold = 18.0f;
        const float scale = r.getWidth() / juce::jmax(1.0f, wa + wd + hold + wr + 6.0f);
        const float bottom = r.getBottom(), ys = bottom - juce::jlimit(0.0f, 1.0f, s_ / 100.0f) * r.getHeight();
        const float x1 = r.getX() + wa * scale, x2 = x1 + wd * scale, x3 = x2 + hold * scale, x4 = x3 + wr * scale;
        juce::Path path;
        path.startNewSubPath(r.getX(), bottom);
        path.lineTo(x1, r.getY());
        path.quadraticTo(x1 + (x2 - x1) * 0.3f, ys, x2, ys);
        path.lineTo(x3, ys);
        path.quadraticTo(x3 + (x4 - x3) * 0.3f, bottom, x4, bottom);
        g.setColour(tokens::accent::neonCyan);
        g.strokePath(path, juce::PathStrokeType(2.0f));
    }

private:
    float a_ = 0.0f, d_ = 0.0f, s_ = 0.0f, r_ = 0.0f;
};

// Notes of the gated voices: one slot per voice of the DSP, MIDI numbers, 0 = free.
class VoiceNotes : public juce::Component {
public:
    static constexpr int kVoices = GuitarSynth::kVoices;

    VoiceNotes() { setInterceptsMouseClicks(false, false); }
    void setNotes(std::array<int, kVoices> notes) { notes_ = notes; repaint(); }
    juce::String text(int voice) const {
        const int n = notes_[static_cast<size_t>(voice)];
        return n > 0 ? juce::MidiMessage::getMidiNoteName(n, true, true, 4) : juce::String("--");
    }

    void paint(juce::Graphics& g) override {
        drawInsetPanel(g, getLocalBounds().toFloat(), 4.0f, tokens::surface::bgBase, tokens::border::strong, false);
        const auto inner = getLocalBounds().reduced(6, 4);
        const int w = inner.getWidth() / 2, h = inner.getHeight() / (kVoices / 2);
        g.setFont(tokens::typography::monoFont(12.0f, true));
        for (int i = 0; i < kVoices; ++i) {
            g.setColour(notes_[static_cast<size_t>(i)] > 0 ? tokens::text::primary : tokens::text::muted);
            g.drawText(text(i), inner.getX() + (i % 2) * w, inner.getY() + (i / 2) * h, w, h, juce::Justification::centred);
        }
    }

private:
    std::array<int, kVoices> notes_{};
};

// What the voices follow (mode and source) and whether the wave adds the sub octave. Indices of the parameters.
class SynthStatus : public juce::Component {
public:
    SynthStatus() { setInterceptsMouseClicks(false, false); }

    void setStatus(int mode, int source, int wave) {
        const bool midi = source == 1;
        source_ = mode == 2 ? "ARP: held MIDI notes, 1/8 on host grid"
                  : mode == 1 ? (midi ? "MIDI POLY: up to 8 keys" : "AUDIO POLY: chords from input, max 3 notes")
                              : (midi ? "MIDI MONO: last key" : "AUDIO MONO: note tracking of input");
        sub_ = wave == 4 ? "SUB OCTAVE: -12st (ON)" : "SUB OCTAVE: OFF";
        repaint();
    }
    const juce::String& sourceText() const noexcept { return source_; }
    const juce::String& subText() const noexcept { return sub_; }

    void paint(juce::Graphics& g) override {
        auto box = getLocalBounds();
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.setColour(tokens::text::secondary);
        g.drawText(source_, box.removeFromTop(box.getHeight() / 2), juce::Justification::centred);
        g.drawText(sub_, box, juce::Justification::centred);
    }

private:
    juce::String source_, sub_;
};

inline EffectCard::Spec synthCardSpec() {
    using K = EffectCard::Kind;
    const ModuleBuilder m{card::synthModuleDesc(), card::synthRegisterOptions()};
    const auto def = [&m](const char* id) { return static_cast<float>(m.desc.params[m.index(id)].def); };

    // a row of switches, then three groups side by side: filter, envelope, output
    constexpr int kSwitchRow = 128, kCaptionRow = 180, kKnobRow = 214, kLowerRow = 330, kBypassRow = 412;
    const auto knob = [&m](const char* id, const char* label, int centre) {
        return m.make(id, K::Knob, label, {centre - 40, kKnobRow, 80, 86});
    };
    const auto caption = [](const char* id, const char* text, int x, int w) {
        return EffectCard::Control{id, K::Label, text, {x, kCaptionRow, w, 14}};
    };

    auto slope = m.make("slope", K::Switch, "FILTER SLOPE", {68, kLowerRow, 200, 26});
    slope.options = {"12 dB", "24 dB"}; // a unit, not to be set in capitals

    const float a = def("attack"), d = def("decay"), s = def("sustain"), r = def("release");
    const int mode = juce::roundToInt(def("mode")), source = juce::roundToInt(def("source")), wave = juce::roundToInt(def("osc_wave"));
    return {"card.synth", "GUITAR SYNTH", "SYNTH",
            {m.make("mode", K::Switch, "MODE", {18, kSwitchRow, 300, 26}),
             m.make("source", K::Switch, "VOICE SOURCE", {342, kSwitchRow, 180, 26}),
             m.make("osc_wave", K::Switch, "OSCILLATOR", {546, kSwitchRow, 528, 26}),

             caption("group.filter", "FILTER", 18, 300),
             knob("cutoff", "CUTOFF", 68), knob("resonance", "RESONANCE", 168), knob("env_mod", "ENV MOD", 268),
             slope,
             readout<SynthStatus>("status", "", {18, 370, 300, 34},
                                  [mode, source, wave](SynthStatus& v) { v.setStatus(mode, source, wave); }),

             caption("group.envelope", "ENVELOPE (ADSR)", 342, 528),
             knob("attack", "ATTACK", 408), knob("decay", "DECAY", 540), knob("sustain", "SUSTAIN", 672),
             knob("release", "RELEASE", 804),
             readout<EnvelopeReadout>("envelope", "SHAPE", {342, kLowerRow, 528, 68},
                                      [a, d, s, r](EnvelopeReadout& v) { v.setEnvelope(a, d, s, r); }),

             caption("group.output", "OUTPUT", 894, 180),
             knob("mix", "MIX", 984),
             readout<VoiceNotes>("voices", "NOTES NOW", {894, kLowerRow, 180, 68}, [](VoiceNotes&) {}),

             m.make("bypass", K::Button, "BYPASS", {486, kBypassRow, 120, 26})}};
}

} // namespace buzzrig
