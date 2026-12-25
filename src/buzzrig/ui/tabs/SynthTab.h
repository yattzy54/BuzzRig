// SynthTab — the SYNTH tab (16-ui-synth-controls, R87): one instrument with four windows in the order of the synthesis, the note,
// the wave, the filter and the envelope, and the controls of each below its window. A view: it holds no parameter and calls no
// processor. The editor makes the controls with the tab as their parent, attaches them and tells it the settings of now, the
// notes the voices hold and the level of the envelope. The curves are those of dsp/GuitarSynth.h (the filter at 48 kHz).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cmath>
#include <numbers>

#include "buzzrig/dsp/GuitarSynth.h"
#include "buzzrig/ui/BuzzRigLookAndFeel.h"
#include "buzzrig/ui/ModeSwitch.h"

namespace buzzrig {

class SynthTab : public juce::Component {
public:
    static constexpr int kVoices = GuitarSynth::kVoices;
    static constexpr int kPanelX = 56, kPanelY = 16, kPanelW = 1028, kPanelH = 496;
    static constexpr float kSilent = 0.001f; // below this level of the envelope the voice has faded: WAITING

    struct Knob { juce::Slider* slider = nullptr; juce::Label* title = nullptr; juce::Label* value = nullptr; };

    struct State {
        std::array<int, kVoices> notes{}; // of the voices a key or the guitar holds, 0 = free
        float level = 0.0f;               // of the loudest envelope, 0..1
        float cutoff = 1400.0f, resonance = 45.0f, envMod = 60.0f, attack = 5.0f, decay = 120.0f, sustain = 70.0f, release = 200.0f,
              mix = 35.0f;
        int wave = 4, mode = 0, source = 0, slope = 0, transpose = 0;
        bool on = false;
        bool operator==(const State& o) const = default;
    };

    ModeSwitch mode{"MODE", {"MONO", "POLY", "ARP"}}, source{"LISTEN TO", {"AUDIO", "MIDI"}},
        wave{"OSCILLATOR", {"SINE", "TRI", "SAW", "SQUARE", "SAW + SUB"}}, slope{"SLOPE", {"12 dB", "24 dB"}};
    juce::TextButton power{"SYNTH ON"};
    std::array<Knob, 8> knobs{}; // cutoff, resonance, env mod, attack, decay, sustain, release, mix

    SynthTab() {
        setTitle("Guitar Synth");
        for (juce::Component* c : std::initializer_list<juce::Component*>{&mode, &source, &wave, &slope, &power}) addAndMakeVisible(c);
        power.setHasFocusOutline(true);
    }

    void show(const State& s) {
        // What the voices held last stays readable while the release fades.
        bool any = false;
        for (const int n : s.notes) any = any || n > 0;
        if (any) last_ = s.notes;
        else if (s.level <= kSilent) last_ = {};
        if (laid_ && s == state_) return;
        const bool onChanged = !laid_ || s.on != state_.on;
        laid_ = true;
        state_ = s;
        if (onChanged) power.setButtonText(s.on ? "SYNTH ON" : "SYNTH OFF");
        setDescription(noteText() + ". " + noteHint());
        repaint();
    }
    const State& shown() const noexcept { return state_; }
    bool fading() const noexcept { return state_.on && heldNotes().isEmpty() && state_.level > kSilent; }
    // The big word of the note window: the notes, what still fades, WAITING, or nothing.
    juce::String noteText() const {
        if (!state_.on) return juce::String::fromUTF8("\xe2\x80\x94");
        const auto held = heldNotes();
        if (!held.isEmpty()) return held.joinIntoString("  ");
        if (fading()) {
            const auto was = names(last_);
            if (!was.isEmpty()) return was.joinIntoString("  ");
        }
        return "WAITING";
    }
    juce::String noteHint() const {
        if (!state_.on) return "SYNTH IS OFF";
        const auto held = heldNotes();
        if (!held.isEmpty()) {
            if (state_.transpose != 0)
                return juce::String("AS PLAYED, SYNTH ") + (state_.transpose > 0 ? "+" : "-") + juce::String(std::abs(state_.transpose)) + " st";
            return held.size() > 1 ? juce::String(held.size()) + " VOICES PLAY" : juce::String("SYNTH PLAYS THIS NOTE");
        }
        return fading() ? "FADING BY RELEASE" : "NO NOTE, NO SYNTH";
    }
    juce::String hearsText() const {
        const bool midi = state_.source == 1 || state_.mode == 2;
        return midi ? "LISTENS TO MIDI FROM THE HOST" : "LISTENS BEFORE THE GATES";
    }
    juce::String howText() const {
        if (state_.mode == 2) return "PLAYS WHILE THE HOST PLAYS";
        if (state_.source == 1) return state_.mode == 1 ? "UP TO 8 AT ONCE" : "THE LAST KEY PLAYS";
        return state_.mode == 1 ? "UP TO 3 NOTES AT ONCE" : "ONE STRING AT A TIME";
    }
    juce::String subText() const { return state_.wave == 4 ? "-12 st, ON" : "OFF"; }
    juce::String synthShare() const {
        if (!state_.on) return "SYNTH OFF";
        const bool note = !heldNotes().isEmpty() || fading();
        if (note) return "SYNTH " + juce::String(juce::roundToInt(state_.mix)) + "%";
        return state_.mix >= 99.5f ? "NO NOTE: SILENCE" : "SYNTH: NO NOTE";
    }

    void resized() override {
        const auto at = [](int x, int y, int w, int h) { return juce::Rectangle<int>(kPanelX + x, kPanelY + y, w, h); };
        power.setBounds(at(891, 20, 120, 26));
        const auto centred = [&](ModeSwitch& s, int x, int w, int y) {
            s.setBounds(at(x + (w - s.idealSize().x) / 2, y, s.idealSize().x, s.idealSize().y));
        };
        centred(mode, 17, 125, 328);
        centred(source, 142, 125, 328);
        centred(wave, 279, 190, 332);
        slope.setBounds(at(541, 415, slope.idealSize().x, slope.idealSize().y));
        const auto place = [&](const Knob& k, int cx, int y, int d, int width) {
            if (k.slider == nullptr) return;
            k.title->setBounds(at(cx - width / 2, y, width, 16));
            k.slider->setBounds(at(cx - d / 2, y + 17, d, d));
            k.value->setBounds(at(cx - width / 2, y + 18 + d, width, 16));
        };
        for (int i = 0; i < 3; ++i) place(knobs[static_cast<size_t>(i)], 481 + 272 * (2 * i + 1) / 6, 304, 62, 90);
        for (int i = 0; i < 4; ++i) place(knobs[static_cast<size_t>(3 + i)], 765 + 246 * (2 * i + 1) / 8, 308, 52, 61);
        place(knobs[7], 815, 408, 48, 90);
    }

    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> panel{kPanelX, kPanelY, kPanelW, kPanelH};
        for (const float x : {panel.getX() - 28.0f, panel.getRight() - 6.0f}) { // the ears of the rack
            const juce::Rectangle<float> ear{x, panel.getY() + 8.0f, 34.0f, panel.getHeight() - 16.0f};
            g.setGradientFill(finish::light(ear, juce::Colour{0xff33363d}, juce::Colour{0xff1a1c21}));
            g.fillRoundedRectangle(ear, 3.0f);
            g.setColour(juce::Colour{0xff050608});
            for (const float y : {24.0f, 150.0f, panel.getHeight() - 192.0f, panel.getHeight() - 66.0f})
                g.fillRoundedRectangle(x + 9.0f, panel.getY() + 8.0f + y, 14.0f, 26.0f, 7.0f);
        }
        drawStompboxChassis(g, panel, juce::Colour{0xff2e3238}, juce::Colour{0xff14161a}, tokens::radii::chassis, false, false);

        juce::Graphics::ScopedSaveState saved(g);
        g.addTransform(juce::AffineTransform::translation(kPanelX, kPanelY));
        const bool on = state_.on;
        const auto ink = on ? tokens::accent::neonCyan : tokens::text::secondary;
        drawInsetPanel(g, {17.0f, 14.0f, 330.0f, 38.0f}, tokens::radii::md, tokens::surface::bgBase,
                       on ? tokens::accent::neonCyan : tokens::border::strong, false);
        g.setColour(on ? tokens::accent::neonCyanBright : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(25.0f, true, 0.05f));
        g.drawText("GUITAR SYNTH", 31, 14, 220, 38, juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
        g.drawText(on ? "ON" : "OFF", 251, 14, 84, 38, juce::Justification::centredRight);
        heading(g, "IN THE SIGNAL PATH", 363, 16, 470);
        mono(g, juce::String::fromUTF8("TIGHT \xe2\x80\xba GUITAR SYNTH \xe2\x80\xba COMPRESSOR"), 363, 35, 500, tokens::text::secondary);

        noteWindow(g, {17.0f, 66.0f, 250.0f, 226.0f}, ink);
        waveWindow(g, {279.0f, 66.0f, 190.0f, 226.0f}, ink);
        filterWindow(g, {481.0f, 66.0f, 272.0f, 226.0f}, ink);
        envelopeWindow(g, {765.0f, 66.0f, 246.0f, 226.0f}, ink);

        heading(g, "MODE", 17, 304, 125, juce::Justification::centred);
        heading(g, "LISTEN TO", 142, 304, 125, juce::Justification::centred);
        if (state_.mode == 2) mono(g, "ARP: MIDI ONLY", 142, 366, 125, tokens::text::secondary, juce::Justification::centred);
        heading(g, "OSCILLATOR", 279, 304, 190, juce::Justification::centred);
        g.setColour(tokens::border::strong);
        g.fillRect(17, 402, 994, 1);
        heading(g, hearsText(), 17, 416, 250);
        mono(g, howText(), 17, 438, 250, tokens::text::secondary);
        heading(g, "SUB OCTAVE", 279, 416, 190, juce::Justification::centred);
        mono(g, subText(), 279, 438, 190, tokens::text::secondary, juce::Justification::centred);
        heading(g, "SLOPE", 481, 423, 48, juce::Justification::centredRight);
        g.setColour(ink);
        g.fillRect(627, 423, 24, 2);
        const float dashes[] = {6.0f, 4.0f};
        g.setColour(kCream);
        g.drawDashedLine({627.0f, 445.0f, 651.0f, 445.0f}, dashes, 2, 1.8f);
        heading(g, "NOTE HELD", 658, 415, 95);
        heading(g, "AT ATTACK PEAK", 658, 437, 95);

        // What is heard: the dry signal (1 - MIX) and the synth (MIX); with no note the share of the synth is silent.
        const float mix = state_.mix * 0.01f, guitar = on ? 1.0f - mix : 1.0f;
        const bool note = !heldNotes().isEmpty() || fading();
        heading(g, "WHAT YOU HEAR", 868, 410, 143);
        drawInsetPanel(g, {868.0f, 429.0f, 143.0f, 14.0f}, 3.0f, tokens::surface::bgBase, tokens::border::strong, false);
        g.setColour(juce::Colour{0xffa6afbc});
        const float gw = 139.0f * guitar;
        g.fillRoundedRectangle(870.0f, 431.0f, juce::jmax(0.0f, gw - 1.0f), 10.0f, 2.0f);
        if (on && mix > 0.0f) {
            const juce::Rectangle<float> share{870.0f + gw + 1.0f, 431.0f, juce::jmax(1.0f, 138.0f - gw), 10.0f};
            if (note) {
                g.setColour(tokens::accent::neonCyan);
                g.fillRoundedRectangle(share, 2.0f);
            } else {
                g.setColour(tokens::border::control);
                g.drawRoundedRectangle(share, 2.0f, 1.0f);
            }
        }
        mono(g, "GUITAR " + juce::String(juce::roundToInt(guitar * 100.0f)) + "%", 868, 447, 143, tokens::text::primary);
        const bool silent = on && !note && mix >= 0.995f;
        mono(g, synthShare(), 868, 465, 143, silent ? tokens::status::warning : note && on ? tokens::accent::neonCyanBright : tokens::text::secondary);
    }

private:
    static inline const juce::Colour kCream{0xffFFEFCF};

    static juce::StringArray names(const std::array<int, kVoices>& notes) {
        juce::StringArray out;
        for (const int n : notes)
            if (n > 0) out.add(juce::MidiMessage::getMidiNoteName(n, true, true, 4));
        return out;
    }
    juce::StringArray heldNotes() const { return state_.on ? names(state_.notes) : juce::StringArray(); }

    static void heading(juce::Graphics& g, const juce::String& text, int x, int y, int w,
                        juce::Justification j = juce::Justification::centredLeft) {
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::displayFont(14.0f, true, 0.05f));
        g.drawText(text, x, y, w, 16, j);
    }
    static void mono(juce::Graphics& g, const juce::String& text, int x, int y, int w, juce::Colour c,
                     juce::Justification j = juce::Justification::centredLeft) {
        g.setColour(c);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
        g.drawText(text, x, y, w, 16, j);
    }
    static void window(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& name, const juce::String& right) {
        drawInsetPanel(g, r, 5.0f, tokens::surface::bgBase, tokens::border::strong, false);
        heading(g, name, static_cast<int>(r.getX()) + 12, static_cast<int>(r.getY()) + 8, 120);
        mono(g, right, static_cast<int>(r.getRight()) - 190, static_cast<int>(r.getY()) + 8, 178, tokens::text::secondary,
             juce::Justification::centredRight);
    }

    void noteWindow(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour ink) {
        window(g, r, "NOTE", state_.mode == 2 || state_.source == 1 ? "FROM MIDI" : "FROM THE GUITAR");
        const int x = static_cast<int>(r.getX()), y = static_cast<int>(r.getY());
        const auto text = noteText();
        const bool named = state_.on && text != "WAITING";
        const float faded = fading() ? 0.35f + 0.65f * juce::jlimit(0.0f, 1.0f, std::sqrt(state_.level)) : 1.0f;
        g.setColour(named ? tokens::accent::neonCyanBright.withAlpha(faded) : state_.on ? tokens::text::primary : tokens::text::secondary);
        const int count = juce::StringArray::fromTokens(text, " ", "").size();
        g.setFont(tokens::typography::displayFont(!named ? 36.0f : count > 8 ? 22.0f : count > 2 ? 40.0f : 62.0f, true, 0.02f));
        g.drawText(text, x + 8, y + 30, 234, 58, juce::Justification::centred);
        mono(g, noteHint(), x + 8, y + 94, 234,
             state_.on && !named ? tokens::status::warning : tokens::text::primary, juce::Justification::centred);
        if (fading()) { // how much of the voice is left
            g.setColour(tokens::border::strong);
            g.fillRect(r.getX() + 60.0f, r.getY() + 116.0f, 130.0f, 4.0f);
            g.setColour(tokens::accent::neonCyan);
            g.fillRect(r.getX() + 60.0f, r.getY() + 116.0f, 130.0f * juce::jlimit(0.0f, 1.0f, state_.level), 4.0f);
        } else if (state_.on && !named) {
            mono(g, state_.mode == 2 || (state_.source == 1 && state_.mode == 1) ? "HOLD MIDI KEYS" : state_.source == 1 ? "HOLD A MIDI KEY"
                    : state_.mode == 1 ? "PLAY A CHORD" : "PLAY ONE NOTE", x + 8, y + 114, 234, tokens::text::secondary, juce::Justification::centred);
        }
        // the keyboard C1 .. C6
        const float ky = r.getY() + 150.0f, kw = (r.getWidth() - 24.0f) / 36.0f;
        const auto lit = [&](int n) { return state_.on && std::find(state_.notes.begin(), state_.notes.end(), n) != state_.notes.end(); };
        int key = 0;
        for (int o = 0; o < 5; ++o)
            for (const int s : {0, 2, 4, 5, 7, 9, 11}) {
                g.setColour(lit(24 + 12 * o + s) ? ink : juce::Colour{0xff8b939f});
                g.fillRect(r.getX() + 12.0f + static_cast<float>(key++) * kw, ky, kw - 0.8f, 44.0f);
            }
        g.setColour(lit(84) ? ink : juce::Colour{0xff8b939f});
        g.fillRect(r.getX() + 12.0f + static_cast<float>(key) * kw, ky, kw - 0.8f, 44.0f);
        for (int o = 0; o < 5; ++o)
            for (const auto& [s, i] : {std::pair{1, 1}, {3, 2}, {6, 4}, {8, 5}, {10, 6}}) {
                g.setColour(lit(24 + 12 * o + s) ? ink : juce::Colour{0xff0c0d10});
                g.fillRect(r.getX() + 12.0f + static_cast<float>(o * 7 + i) * kw - 2.1f, ky, 4.2f, 27.0f);
            }
        mono(g, "C1", x + 12, y + 201, 60, tokens::text::secondary);
        mono(g, "C6", x + 178, y + 201, 60, tokens::text::secondary, juce::Justification::centredRight);
    }

    void waveWindow(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour ink) {
        window(g, r, "WAVE", wave.items()[state_.wave]);
        const float middle = r.getY() + 122.0f;
        g.setColour(juce::Colours::white.withAlpha(0.12f));
        g.fillRect(r.getX() + 14.0f, middle, r.getWidth() - 28.0f, 1.0f);
        g.fillRect(r.getCentreX(), r.getY() + 50.0f, 1.0f, 144.0f);
        const auto frac = [](double v) { return v - std::floor(v); };
        const auto osc = [&](double p) {
            const double a = frac(p), square = a < 0.5 ? 1.0 : -1.0;
            switch (state_.wave) {
                case 0: return std::sin(2.0 * std::numbers::pi * a);
                case 1: return 1.0 - 4.0 * std::abs(a - 0.5);
                case 2: return 2.0 * a - 1.0;
                case 3: return square;
                default: return 0.65 * (2.0 * a - 1.0) + 0.45 * (frac(p * 0.5) < 0.5 ? 1.0 : -1.0);
            }
        };
        juce::Path path;
        for (int i = 0; i <= 400; ++i) {
            const juce::Point<float> at{r.getX() + 14.0f + (r.getWidth() - 28.0f) * static_cast<float>(i) / 400.0f,
                                        middle - 56.0f * static_cast<float>(juce::jlimit(-1.1, 1.1, osc(i * 0.009999)))};
            i == 0 ? path.startNewSubPath(at) : path.lineTo(at);
        }
        g.setColour(ink);
        g.strokePath(path, juce::PathStrokeType(2.2f));
        mono(g, "4 PERIODS", static_cast<int>(r.getX()) + 12, static_cast<int>(r.getY()) + 201, 166, tokens::text::secondary);
    }

    void filterWindow(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour ink) {
        const float cutoff = state_.cutoff;
        window(g, r, "FILTER", cutoff >= 1000.0f ? "CUTOFF " + juce::String(cutoff / 1000.0f, 2) + " kHz"
                                                 : "CUTOFF " + juce::String(juce::roundToInt(cutoff)) + " Hz");
        const auto x = [&](double f) { return r.getX() + 10.0f + (r.getWidth() - 20.0f) * static_cast<float>(std::log(f / 40.0) / std::log(500.0)); };
        const auto y = [&](double db) { return r.getY() + juce::jlimit(38.0f, 192.0f, 82.0f - static_cast<float>(db) * 2.3f); };
        g.setColour(juce::Colours::white.withAlpha(0.12f));
        g.fillRect(r.getX() + 10.0f, y(0.0), r.getWidth() - 20.0f, 1.0f);
        for (const double f : {100.0, 1000.0, 10000.0}) g.fillRect(x(f), r.getY() + 34.0f, 1.0f, 158.0f);
        const auto response = [&](double envelope) {
            const double fc = juce::jlimit(20.0, 21600.0, static_cast<double>(cutoff) * std::pow(2.0, 4.0 * state_.envMod * 0.01 * envelope));
            const double res = state_.resonance * 0.01, q = (state_.slope != 0 ? 1.3066 : 0.7071) * std::pow(state_.slope != 0 ? 9.0 : 17.0, res);
            juce::Path p;
            for (int i = 0; i <= 160; ++i) {
                const double f = 40.0 * std::pow(500.0, i / 160.0), w = std::tan(std::numbers::pi * f / 48000.0) / std::tan(std::numbers::pi * fc / 48000.0);
                const auto section = [w](double k) { return 1.0 / std::hypot(1.0 - w * w, w * k); };
                const double gain = section(state_.slope != 0 ? 1.8478 : 1.0 / q) * (state_.slope != 0 ? section(1.0 / q) : 1.0) / (1.0 + 1.5 * res);
                const juce::Point<float> at{x(f), y(20.0 * std::log10(std::max(1.0e-6, gain)))};
                i == 0 ? p.startNewSubPath(at) : p.lineTo(at);
            }
            return p;
        };
        const auto held = response(state_.sustain * 0.01);
        auto area = held;
        area.lineTo(r.getRight() - 10.0f, r.getY() + 192.0f);
        area.lineTo(r.getX() + 10.0f, r.getY() + 192.0f);
        area.closeSubPath();
        g.setColour(ink.withAlpha(0.16f));
        g.fillPath(area);
        juce::Path dashed;
        const float dashes[] = {6.0f, 4.0f};
        juce::PathStrokeType(1.6f).createDashedStroke(dashed, response(1.0), dashes, 2);
        g.setColour(kCream.withAlpha(state_.on ? 1.0f : 0.55f));
        g.fillPath(dashed);
        g.setColour(ink);
        g.strokePath(held, juce::PathStrokeType(2.2f));
        const float cx = x(cutoff);
        g.setColour(state_.on ? tokens::text::primary : tokens::text::secondary);
        g.fillRect(cx - 0.8f, r.getY() + 42.0f, 1.6f, 150.0f);
        juce::Path mark;
        mark.addTriangle(cx - 6.0f, r.getY() + 34.0f, cx + 6.0f, r.getY() + 34.0f, cx, r.getY() + 42.0f);
        g.fillPath(mark);
        for (const auto& [f, text] : {std::pair{100.0, "100"}, std::pair{1000.0, "1k"}, std::pair{10000.0, "10k"}})
            mono(g, text, juce::roundToInt(x(f)) - 20, static_cast<int>(r.getY()) + 201, 40, tokens::text::secondary, juce::Justification::centred);
    }

    void envelopeWindow(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour ink) {
        window(g, r, "ENVELOPE", {});
        const float s = state_.sustain * 0.01f, width = r.getWidth() - 24.0f;
        const float qa = std::sqrt(state_.attack), qd = std::sqrt(state_.decay), qr = std::sqrt(state_.release), hold = 9.0f;
        const float k = width / (qa + qd + hold + qr), bottom = r.getY() + 192.0f, top = r.getY() + 44.0f;
        const auto y = [&](float v) { return bottom - (bottom - top) * v; };
        const float x0 = r.getX() + 12.0f, x1 = x0 + qa * k, x2 = x1 + qd * k, x3 = x2 + hold * k, x4 = x3 + qr * k;
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        for (const float x : {x1, x2, x3}) g.fillRect(x, r.getY() + 38.0f, 1.0f, bottom - r.getY() - 38.0f);
        g.fillRect(x0, bottom, width, 1.0f);
        juce::Path p;
        p.startNewSubPath(x0, bottom);
        p.lineTo(x1, top);
        for (int i = 1; i <= 30; ++i) p.lineTo(x1 + (x2 - x1) * static_cast<float>(i) / 30.0f, y(s + (1.0f - s) * std::exp(-6.9078f * static_cast<float>(i) / 30.0f)));
        p.lineTo(x3, y(s));
        for (int i = 1; i <= 30; ++i) p.lineTo(x3 + (x4 - x3) * static_cast<float>(i) / 30.0f, y(s * std::exp(-6.9078f * static_cast<float>(i) / 30.0f)));
        auto area = p;
        area.lineTo(x0, bottom);
        area.closeSubPath();
        g.setColour(ink.withAlpha(0.16f));
        g.fillPath(area);
        g.setColour(ink);
        g.strokePath(p, juce::PathStrokeType(2.2f));
        const float dashes[] = {4.0f, 3.0f};
        g.setColour(kCream.withAlpha(state_.on ? 0.9f : 0.5f));
        g.drawDashedLine({x3, r.getY() + 38.0f, x3, bottom}, dashes, 2, 1.4f);
        if (fading() && s > 0.0f) { // the voice on its way down the release
            const float t = juce::jlimit(0.0f, 1.0f, -std::log(juce::jmin(1.0f, state_.level / s)) / 6.9078f);
            g.setColour(juce::Colours::white);
            g.fillEllipse(x3 + (x4 - x3) * t - 4.0f, y(juce::jmin(s, state_.level)) - 4.0f, 8.0f, 8.0f);
        }
        mono(g, "DASHED LINE: NOTE ENDS", static_cast<int>(r.getX()) + 12, static_cast<int>(r.getY()) + 201, 222, tokens::text::secondary,
             juce::Justification::centred);
    }

    State state_;
    std::array<int, kVoices> last_{};
    bool laid_ = false;
};

} // namespace buzzrig
