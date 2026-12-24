// ModTab — the MOD tab (16-ui-mod-eq, R86): Phaser, Flanger and Chorus as three different pedals, each with a screen of what it
// does: the notches of the Phaser, the comb of the Flanger, the delay of the Chorus voice. A view: it holds no parameter and calls
// no processor. The editor makes the controls with a pedal as their parent, attaches them and tells each screen the settings of
// now and where the LFO stands. The curves are those of the code of the effects at small signal (PhaserPedal and ChorusPedal in
// dsp/BuzzRigEffects.*, dsp/Flanger.h).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cmath>
#include <complex>
#include <functional>
#include <numbers>

#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/Flanger.h"
#include "buzzrig/ui/Pedal.h"

namespace buzzrig {

namespace modlaw { // the numbers on the screens, in the units of the parameters

using Complex = std::complex<double>;
inline constexpr double kTwoPiD = 2.0 * std::numbers::pi;

// Phaser: centre of the sweep in Hz at the LFO angle p. rate in Hz, depth 0..10.
inline double phaserCentre(double rate, double depth, double p) {
    using P = PhaserPedal;
    const double r = rate / P::kTaperHz, taper = 1.0 / (1.0 + r * r);
    const double lfo = P::kLfoAmpLn * std::sin(p) + P::kLfoH2Ln * std::sin(2.0 * p);
    return std::exp(P::kCenterLn + depth * 0.1 * (P::kTaperShiftLn * (1.0 - taper) + taper * lfo));
}
inline double phaserDb(double f, double centre, double feedback, double mix, double sr) {
    using P = PhaserPedal;
    const Complex z = std::polar(1.0, -kTwoPiD * f / sr), z2 = z * z;
    Complex a = 1.0;
    for (const double s : {centre / P::kStageSpread, std::min(centre * P::kStageSpread, sr * 0.45)}) {
        const double w = kTwoPiD * s / sr, alpha = std::sin(w) * 0.5 / P::kStageQ, inv = 1.0 / (1.0 + alpha);
        const double a1 = -2.0 * std::cos(w) * inv, a2 = (1.0 - alpha) * inv;
        a *= (a2 + a1 * z + z2) / (1.0 + a1 * z + a2 * z2);
    }
    const double hp = std::exp(-kTwoPiD * P::kLoopHpHz / sr), lp = std::exp(-kTwoPiD * P::kLoopLpHz / sr);
    a *= hp * (1.0 - z) / (1.0 - hp * z);
    a *= (1.0 - lp) / (1.0 - lp * z);
    const double fb = std::min(0.85, feedback * 0.085) * P::kFbScale, m = mix * 0.1;
    const Complex wet = a / (1.0 - fb * a * z);
    return 20.0 * std::log10(std::max(1.0e-4, std::abs((1.0 - (1.0 - P::kDryAtFullMix) * m) + P::kWetAtFullMix * m * wet)));
}
// Flanger: delay in ms at the LFO angle p. rate in Hz, depth 0..100.
inline double flangerDelayMs(double rate, double depth, double p) {
    const double taper = rate / Flanger::kRateTaperHz;
    const double octaves = Flanger::kMaxOctaves * depth * 0.01 / std::sqrt(1.0 + taper * taper);
    return Flanger::kCentreSeconds * 1000.0 * std::exp2(octaves * std::sin(p));
}
inline double flangerDb(double f, double delayMs, double feedback, double mix) {
    const Complex z = std::polar(1.0, -kTwoPiD * f * delayMs * 0.001);
    const double loop = feedback * 0.01 * Flanger::kMaxLoopGain, gain = std::sqrt(0.5) * std::pow(1.0 - loop, 0.45);
    const Complex hp = Complex(0.0, f / Flanger::kLoopHighPassHz) / Complex(1.0, f / Flanger::kLoopHighPassHz);
    const double m = mix * 0.01;
    return 20.0 * std::log10(std::max(1.0e-4, std::abs((1.0 - m) + m * gain * (1.0 + z) / (1.0 - loop * hp * z))));
}
// Chorus: delay of the voice = base + range * sin(p), ms. rate in Hz, depth 0..10.
struct ChorusDelay { double base, range; };
inline ChorusDelay chorusDelay(double rate, double depth) {
    const double d = depth * 0.1, r = rate / ChorusPedal::kRateTaperHz;
    return {1.5 + 3.5 * d, 3.0 * d / (0.35 + 0.65 * d) / (1.0 + r * r)};
}

} // namespace modlaw

class ModTab : public juce::Component {
public:
    enum Effect { Phaser = 0, Flanger_ = 1, Chorus = 2 };
    static constexpr int kPedalY = 52, kPedalW = 356, kPitch = 368, kFirstX = 24;

    struct Knob { juce::Slider* slider = nullptr; juce::Label* title = nullptr; juce::Label* value = nullptr; };
    static void place(const Knob& k, int cx, int y, int d, int width) {
        if (k.slider == nullptr) return;
        k.title->setBounds(cx - width / 2, y, width, 16);
        k.slider->setBounds(cx - d / 2, y + 17, d, d);
        k.value->setBounds(cx - width / 2, y + 18 + d, width, 16);
    }

    struct State {
        std::array<float, 4> v{};  // rate, depth, feedback, mix in the units of the parameters
        float phase = 0.0f;        // cycles
        double sampleRate = 48000.0;
        bool on = false, runs = true, signal = false, stereo = false;
        bool operator==(const State& o) const {
            return v == o.v && phase == o.phase && sampleRate == o.sampleRate && on == o.on && runs == o.runs && signal == o.signal
                   && stereo == o.stereo;
        }
    };

    class Screen : public juce::Component {
    public:
        explicit Screen(Effect e) : effect(e) { setInterceptsMouseClicks(false, false); }
        void show(const State& s) {
            if (laid && s == state) return;
            laid = true;
            state = s;
            setDescription(info()); // the numbers of the screen, for a screen reader
            repaint();
        }
        const State& shown() const noexcept { return state; }
        bool live() const noexcept { return state.runs && state.on && state.signal; }
        juce::String stateText() const {
            if (!state.runs || !state.on) return pedal::stateText(state.runs, state.on);
            if (!state.signal) return "NO SIGNAL";
            return effect != Phaser && state.stereo ? juce::String::fromUTF8("ON \xc2\xb7 L AND R") : juce::String("ON");
        }
        // The line under the plot.
        juce::String info() const {
            const double rate = state.v[0], depth = state.v[1], mix = state.v[3];
            if (mix <= 0.0) return "MIX 0: DRY SIGNAL";
            const auto hz = [](double f) { return f >= 1000.0 ? juce::String(f / 1000.0, 1) + "k" : juce::String(juce::roundToInt(f)); };
            const auto dash = juce::String::fromUTF8("\xe2\x80\x93");
            if (effect == Phaser) {
                const auto bands = phaserBands();
                juce::StringArray parts;
                for (const auto& b : bands)
                    if (b.second > 0.0) parts.add(b.second > b.first * 1.02 ? hz(b.first) + dash + hz(b.second) : hz(b.first));
                return juce::String(parts.size()) + (parts.size() == 1 ? " NOTCH: " : " NOTCHES: ") + parts.joinIntoString(" AND ") + " Hz";
            }
            if (effect == Flanger_) {
                const double lo = modlaw::flangerDelayMs(rate, depth, -std::numbers::pi / 2), hi = modlaw::flangerDelayMs(rate, depth, std::numbers::pi / 2);
                const bool moves = hi - lo > 0.02;
                return "1ST NOTCH: " + (moves ? hz(500.0 / hi) + dash + hz(500.0 / lo) : hz(500.0 / hi))
                       + juce::String::fromUTF8(" Hz \xc2\xb7 DELAY ") + (moves ? juce::String(lo, 1) + dash + juce::String(hi, 1) : juce::String(lo, 1)) + " ms";
            }
            const auto d = modlaw::chorusDelay(rate, depth);
            if (d.range < 0.05) return "DELAY " + juce::String(d.base, 1) + juce::String::fromUTF8(" ms \xc2\xb7 NO PITCH MOVEMENT");
            const double cents = 1200.0 * std::log2(1.0 + d.range * 0.001 * modlaw::kTwoPiD * rate);
            return "DELAY " + juce::String(d.base - d.range, 1) + dash + juce::String(d.base + d.range, 1)
                   + juce::String::fromUTF8(" ms \xc2\xb7 PITCH \xc2\xb1") + juce::String(juce::roundToInt(cents)) + " ct";
        }

        static juce::Colour inkOf(Effect e) {
            return e == Phaser ? juce::Colour{0xff7FE0B0} : e == Flanger_ ? juce::Colour{0xff8FB8FF} : juce::Colour{0xffD3A9FF};
        }

        void paint(juce::Graphics& g) override {
            const auto box = getLocalBounds().toFloat();
            const bool on = state.runs && state.on;
            const auto ink = on ? inkOf(effect) : tokens::text::secondary;
            drawInsetPanel(g, box, 6.0f, tokens::surface::bgBase, on ? ink : tokens::border::strong, false);
            const float top = effect == Chorus ? 38.0f : 30.0f, height = box.getHeight() - top - 38.0f;
            const juce::Rectangle<float> plot{8.0f, top, box.getWidth() - 16.0f, height};
            if (effect == Chorus) paintDelay(g, plot, ink);
            else paintResponse(g, plot, ink);
            g.setColour(ink);
            g.setFont(tokens::typography::displayFont(24.0f, true, 0.05f));
            g.drawText(effect == Phaser ? "PHASER" : effect == Flanger_ ? "FLANGER" : "CHORUS", 10, 4, 150, 24, juce::Justification::centredLeft);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            g.drawText(stateText(), getWidth() - 142, 8, 130, 16, juce::Justification::centredRight);
            g.setColour(tokens::text::primary);
            g.setFont(tokens::typography::displayFont(14.0f, true, 0.03f));
            g.drawText(info(), 8, getHeight() - 20, getWidth() - 16, 16, juce::Justification::centred);
        }

    private:
        static constexpr double kLow = 50.0, kHigh = 12000.0;

        static double dipSearchFrequency(int i, int n) { return kLow * std::pow(kHigh / kLow, static_cast<double>(i) / n); }
        // The notches of the Phaser at the centre fc: local minima below -1 dB.
        std::array<double, 2> notches(double fc) const {
            std::array<double, 2> out{};
            int found = 0;
            constexpr int n = 300;
            double before = 0.0, at = 0.0;
            for (int i = 0; i <= n && found < 2; ++i) {
                const double next = modlaw::phaserDb(dipSearchFrequency(i, n), fc, state.v[2], state.v[3], state.sampleRate);
                if (i >= 2 && at < before && at <= next && at < -1.0) out[static_cast<size_t>(found++)] = dipSearchFrequency(i - 1, n);
                before = at;
                at = next;
            }
            return out;
        }
        // Where the two notches travel over a cycle; {0, 0}: there is no such notch. Cached: it depends on the knobs only.
        std::array<std::pair<double, double>, 2> phaserBands() const {
            const std::array<float, 5> key{state.v[0], state.v[1], state.v[2], state.v[3], static_cast<float>(state.sampleRate)};
            if (key == bandsKey) return bands;
            double lo = 1.0e9, hi = 0.0;
            for (int i = 0; i < 48; ++i) {
                const double c = modlaw::phaserCentre(state.v[0], state.v[1], modlaw::kTwoPiD * i / 48);
                lo = std::min(lo, c);
                hi = std::max(hi, c);
            }
            const auto a = notches(lo), b = notches(hi);
            for (size_t i = 0; i < 2; ++i) bands[i] = a[i] > 0.0 && b[i] > 0.0 ? std::pair{a[i], b[i]} : std::pair{0.0, 0.0};
            bandsKey = key;
            return bands;
        }

        void paintResponse(juce::Graphics& g, juce::Rectangle<float> plot, juce::Colour ink) {
            const auto x = [&](double f) { return plot.getX() + plot.getWidth() * static_cast<float>(std::log(f / kLow) / std::log(kHigh / kLow)); };
            const auto y = [&](double db) { return plot.getY() + plot.getHeight() * static_cast<float>((9.0 - juce::jlimit(-20.0, 9.0, db)) / 29.0); };
            const double angle = modlaw::kTwoPiD * state.phase;
            const bool moving = live();
            g.setColour(juce::Colour{0xff2b2f38});
            for (const double f : {100.0, 1000.0, 10000.0}) g.fillRect(x(f), plot.getY(), 1.0f, plot.getHeight());
            g.setColour(juce::Colour{0xff4a4f59});
            const float dashes[] = {2.0f, 3.0f};
            g.drawDashedLine({plot.getX(), y(0.0), plot.getRight(), y(0.0)}, dashes, 2);

            const auto band = [&](double from, double to) {
                if (to <= from * 1.02) return;
                g.setColour(ink.withAlpha(0.13f));
                g.fillRect(x(from), plot.getY(), x(to) - x(from), plot.getHeight());
                g.setColour(ink);
                const float b = plot.getBottom();
                g.fillRect(x(from), b - 4.0f, 1.4f, 4.0f);
                g.fillRect(x(to) - 1.4f, b - 4.0f, 1.4f, 4.0f);
                g.fillRect(x(from), b - 1.4f, x(to) - x(from), 1.4f);
            };
            const double centre = modlaw::phaserCentre(state.v[0], state.v[1], moving ? angle : 0.0);
            const double delay = moving ? modlaw::flangerDelayMs(state.v[0], state.v[1], angle) : Flanger::kCentreSeconds * 1000.0;
            if (state.v[3] > 0.0f) {
                if (effect == Phaser) {
                    for (const auto& b : phaserBands()) band(b.first, b.second);
                } else {
                    const double lo = modlaw::flangerDelayMs(state.v[0], state.v[1], -std::numbers::pi / 2),
                                 hi = modlaw::flangerDelayMs(state.v[0], state.v[1], std::numbers::pi / 2);
                    band(500.0 / hi, 500.0 / lo);
                }
            }
            const int points = juce::roundToInt(plot.getWidth() * (effect == Flanger_ ? 4.0f : 1.0f));
            const auto curve = [&](double d, double c) {
                juce::Path p;
                for (int i = 0; i <= points; ++i) {
                    const double f = dipSearchFrequency(i, points);
                    const double db = effect == Phaser ? modlaw::phaserDb(f, c, state.v[2], state.v[3], state.sampleRate)
                                                       : modlaw::flangerDb(f, d, state.v[2], state.v[3]);
                    const juce::Point<float> at{plot.getX() + plot.getWidth() * static_cast<float>(i) / static_cast<float>(points), y(db)};
                    i == 0 ? p.startNewSubPath(at) : p.lineTo(at);
                }
                return p;
            };
            const auto path = curve(delay, centre);
            auto area = path;
            area.lineTo(plot.getRight(), plot.getBottom());
            area.lineTo(plot.getX(), plot.getBottom());
            area.closeSubPath();
            g.setGradientFill(juce::ColourGradient(ink.withAlpha(moving ? 0.42f : 0.16f), 0.0f, plot.getY(), ink.withAlpha(0.0f), 0.0f,
                                                   plot.getBottom(), false));
            g.fillPath(area);
            g.setColour(ink);
            if (moving) {
                g.strokePath(path, juce::PathStrokeType(2.0f));
            } else {
                juce::Path dashed;
                const float line[] = {5.0f, 3.0f};
                juce::PathStrokeType(1.5f).createDashedStroke(dashed, path, line, 2);
                g.fillPath(dashed);
            }
            if (effect == Flanger_ && state.stereo && moving) { // the right channel, a quarter of a cycle ahead
                juce::Path dashed;
                const float line[] = {4.0f, 2.0f};
                juce::PathStrokeType(1.2f).createDashedStroke(dashed, curve(modlaw::flangerDelayMs(state.v[0], state.v[1], angle + std::numbers::pi / 2), centre), line, 2);
                g.setColour(juce::Colours::white.withAlpha(0.6f));
                g.fillPath(dashed);
            }
            const auto dot = [&](float px, float py) {
                g.setColour(juce::Colours::white);
                g.fillEllipse(px - 4.0f, py - 4.0f, 8.0f, 8.0f);
                g.setColour(ink);
                g.drawEllipse(px - 4.0f, py - 4.0f, 8.0f, 8.0f, 2.0f);
            };
            if (moving && state.v[3] > 0.0f) {
                if (effect == Phaser) {
                    for (const double f : notches(centre))
                        if (f > 0.0) dot(x(f), y(modlaw::phaserDb(f, centre, state.v[2], state.v[3], state.sampleRate)));
                } else {
                    dot(x(juce::jlimit(kLow, kHigh, 500.0 / delay)), plot.getBottom() - 6.0f);
                }
            }
            g.setColour(tokens::text::secondary);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            for (const auto& [f, text] : {std::pair{100.0, "100"}, std::pair{1000.0, "1k"}, std::pair{10000.0, "10k"}})
                g.drawText(text, juce::Rectangle<float>(x(f) - 20.0f, plot.getBottom() + 1.0f, 40.0f, 15.0f), juce::Justification::centred);
        }

        void paintDelay(juce::Graphics& g, juce::Rectangle<float> plot, juce::Colour ink) {
            const auto d = modlaw::chorusDelay(state.v[0], state.v[1]);
            const auto area = plot.withTrimmedLeft(34.0f);
            const auto x = [&](double q) { return area.getX() + area.getWidth() * static_cast<float>(q); };
            const auto y = [&](double ms) { return area.getY() + 4.0f + (area.getHeight() - 8.0f) * static_cast<float>(ms / 8.0); };
            const bool moving = live();
            g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            for (const int ms : {0, 4, 8}) {
                g.setColour(ms == 0 ? tokens::text::primary : juce::Colour{0xff2b2f38});
                g.fillRect(area.getX(), y(ms), area.getWidth(), ms == 0 ? 2.0f : 1.0f);
                g.setColour(ms == 0 ? tokens::text::primary : tokens::text::secondary);
                g.drawText(ms == 0 ? juce::String("DRY") : juce::String(ms) + " ms",
                           juce::Rectangle<float>(4.0f, y(ms) - 8.0f, area.getX() - 8.0f, 16.0f), juce::Justification::centredRight);
            }
            const auto trace = [&](double offset) {
                juce::Path p;
                for (int i = 0; i <= 80; ++i) {
                    const juce::Point<float> at{x(i / 80.0), y(d.base + d.range * std::sin(modlaw::kTwoPiD * i / 80.0 + offset))};
                    i == 0 ? p.startNewSubPath(at) : p.lineTo(at);
                }
                return p;
            };
            const auto path = trace(0.0);
            g.setColour(ink.withAlpha(0.25f));
            g.strokePath(path, juce::PathStrokeType(3.0f + 0.5f * state.v[3]));
            g.setColour(ink);
            if (moving) {
                g.strokePath(path, juce::PathStrokeType(2.4f));
            } else {
                juce::Path dashed;
                const float line[] = {5.0f, 3.0f};
                juce::PathStrokeType(1.5f).createDashedStroke(dashed, path, line, 2);
                g.fillPath(dashed);
            }
            if (state.stereo) {
                juce::Path dashed;
                const float line[] = {4.0f, 2.0f};
                juce::PathStrokeType(1.4f).createDashedStroke(dashed, trace(std::numbers::pi / 2), line, 2);
                g.setColour(juce::Colours::white.withAlpha(0.65f));
                g.fillPath(dashed);
            }
            if (moving) {
                const double q = state.phase - std::floor(state.phase);
                g.setColour(juce::Colours::white.withAlpha(0.4f));
                g.fillRect(x(q), plot.getY(), 1.0f, plot.getHeight());
                const auto dot = [&](double offset, juce::Colour fill, juce::Colour edge, float r) {
                    const float py = y(d.base + d.range * std::sin(modlaw::kTwoPiD * q + offset));
                    g.setColour(fill);
                    g.fillEllipse(x(q) - r, py - r, 2.0f * r, 2.0f * r);
                    g.setColour(edge);
                    g.drawEllipse(x(q) - r, py - r, 2.0f * r, 2.0f * r, 1.8f);
                };
                dot(0.0, juce::Colours::white, ink, 5.0f);
                if (state.stereo) dot(std::numbers::pi / 2, ink, juce::Colours::white, 4.0f);
            }
            g.setColour(tokens::text::secondary);
            g.setFont(tokens::typography::displayFont(14.0f, true, 0.02f));
            g.drawText("ONE LFO CYCLE, " + juce::String(1.0 / std::max(0.01f, state.v[0]), 2) + " s",
                       juce::Rectangle<float>(area.getX(), plot.getBottom() + 1.0f, area.getWidth(), 15.0f), juce::Justification::centred);
        }

        const Effect effect;
        State state;
        bool laid = false;
        mutable std::array<float, 5> bandsKey{-1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
        mutable std::array<std::pair<double, double>, 2> bands{};
    };

    // One pedal: its colour, its screen, its four knobs and its footswitch.
    class Body : public juce::Component {
    public:
        explicit Body(Effect e) : screen(e), effect(e) {
            setTitle(e == Phaser ? "Phaser" : e == Flanger_ ? "Flanger" : "Chorus");
            addAndMakeVisible(screen);
        }
        std::array<Knob, 4> knobs{}; // rate, depth, feedback, mix
        juce::Button* foot = nullptr;
        Screen screen;

        void show(const State& s) {
            screen.show(s);
            if (s.runs != runs || s.on != savedOn) {
                runs = s.runs;
                savedOn = s.on;
                repaint();
            }
        }
        void resized() override {
            const int w = getWidth();
            if (effect == Phaser) {
                screen.setBounds(17, 20, w - 34, 196);
                place(knobs[0], 84, 226, 96, 124);
                for (int i = 1; i < 4; ++i) place(knobs[static_cast<size_t>(i)], 146 + (w - 162) * (2 * i - 1) / 6, 244, 54, (w - 162) / 3);
            } else if (effect == Flanger_) {
                screen.setBounds(17, 130, w - 34, 222);
                for (int i = 0; i < 4; ++i) place(knobs[static_cast<size_t>(i)], 12 + (w - 24) * (2 * i + 1) / 8, 20, 62, (w - 24) / 4);
            } else {
                screen.setBounds(17, 148, w - 34, 180);
                for (int i = 0; i < 2; ++i) place(knobs[static_cast<size_t>(i)], 26 + (w - 52) * (2 * i + 1) / 4, 18, 88, (w - 52) / 2);
                place(knobs[2], 64, 338, 52, 100);
                place(knobs[3], w - 64, 338, 52, 100);
            }
            if (foot != nullptr) foot->setBounds(pedal::footswitch(getLocalBounds()).translated(0, effect == Chorus ? 2 : 14));
        }
        void paint(juce::Graphics& g) override {
            static const tokens::chassis::Paint paints[3] = {
                {juce::Colour{0xff234a3e}, juce::Colour{0xff0e211b}, juce::Colour{0xff7FE0B0}},
                {juce::Colour{0xff22375e}, juce::Colour{0xff0e182c}, juce::Colour{0xff8FB8FF}},
                {juce::Colour{0xff4a3566}, juce::Colour{0xff1e1530}, juce::Colour{0xffD3A9FF}}};
            pedal::body(g, getLocalBounds().toFloat(), paints[effect]);
            if (!runs) {
                g.setColour(tokens::text::primary);
                g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
                const auto where = effect == Chorus ? juce::Rectangle<int>(getWidth() / 2 - 55, 414, 110, 16) : juce::Rectangle<int>(14, 386, 110, 16);
                g.drawText(savedOn ? "SAVED ON" : "SAVED OFF", where, juce::Justification::centred);
            }
        }

    private:
        const Effect effect;
        bool runs = true, savedOn = false;
    };

    Body phaser{Phaser}, flanger{Flanger_}, chorus{Chorus};
    juce::TextButton preEq{juce::String::fromUTF8("PRE-EQ \xe2\x80\xba")};
    std::function<void()> onPreEq;

    ModTab() {
        setInterceptsMouseClicks(false, true); // the section button of the editor lies beneath
        int i = 0;
        for (auto* b : {&phaser, &flanger, &chorus}) {
            addAndMakeVisible(*b);
            b->setBounds(kFirstX + i++ * kPitch, kPedalY, kPedalW, pedal::kHeight);
        }
        preEq.setComponentID("toPreEq");
        preEq.setTitle("Open the Pre-EQ on the EQ tab");
        preEq.setHasFocusOutline(true);
        preEq.onClick = [this] { if (onPreEq) onPreEq(); };
        addAndMakeVisible(preEq);
    }

    void showSection(bool runs) {
        if (laid && runs == sectionRuns) return;
        laid = true;
        sectionRuns = runs;
        repaint(228, 10, 760, 26);
    }

    void resized() override { preEq.setBounds(1006, 14, 110, 26); }

    void paint(juce::Graphics& g) override {
        g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
        g.setColour(sectionRuns ? tokens::text::secondary : tokens::text::primary);
        g.drawText(sectionRuns ? juce::String::fromUTF8("PHASER \xe2\x86\x92 FLANGER \xe2\x86\x92 CHORUS \xe2\x86\x92 PRE-EQ ON THE EQ TAB")
                               : juce::String("MOD IS OFF: SIGNAL PASSES, SETTINGS ARE KEPT"),
                   228, 14, 760, 16, juce::Justification::centredLeft);
    }

private:
    bool sectionRuns = true, laid = false;
};

} // namespace buzzrig
