// CreativeTab — the screens of the CREATIVE tab (16-ui-post, look of 16-ui-creative variant 1, R76 and R80): Trance Gate,
// Glitch, Bitcrusher, Radio, Grain Cloud. Filled shapes are measured sound (16-creative-live), lines are calculated from
// the knobs. Without sound only the lines stay and nothing moves.
#pragma once

#include <array>

#include "buzzrig/dsp/Bitcrusher.h"
#include "buzzrig/dsp/GlitchCore.h"
#include "buzzrig/dsp/RadioLoFi.h"
#include "buzzrig/ui/TranceGateSteps.h"
#include "buzzrig/ui/tabs/StageTab.h"

namespace buzzrig::stage {

// The steps are the settings themselves, edited where they are seen: the editor of the pattern lies under the sound of each.
class TranceGateScreen : public Screen {
public:
    static constexpr int kWaveH = 66;
    TranceGateScreen() {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(steps);
        steps.setBounds(0, kWaveH, kScreenW, kScreenH - kWaveH);
    }
    TranceGateSteps steps;
    std::function<int()> step; // the step under way, -1: off or waiting
    std::function<float()> stepMs; // length of one step at the host tempo
    std::vector<const char*> params() const override { return {"tgSteps", "tgRate", "tgTrigger", "tgAttack", "tgRelease", "tgSwing", "tgMix"}; }
    double extra() const override {
        double levels = 0.0;
        for (int i = 0; i < steps.getSteps(); ++i) levels += steps.getLevel(i) * (i + 1.0);
        return levels * 1000.0 + (step ? step() : -1) + (stepMs ? stepMs() * 1.0e6 : 0.0);
    }
    // How the gate opens and closes, over the steps: from the knobs, a step begins at the level of the one before.
    void paintOverChildren(juce::Graphics& g) override {
        const int count = steps.getSteps();
        const float mix = value("tgMix") / 100.0f, ms = stepMs ? juce::jmax(1.0f, stepMs()) : 125.0f, swing = value("tgSwing") / 100.0f;
        const auto level = [&](int i) { return 1.0f - mix * (1.0f - steps.getLevel(i)); };
        juce::Path shape;
        float before = level(count - 1);
        for (int i = 0; i < count; ++i) {
            const auto track = steps.trackBounds(i).translated(0.0f, static_cast<float>(kWaveH));
            const float now = level(i), late = i % 2 == 1 ? swing * 0.5f * track.getWidth() : 0.0f;
            const float next = i % 2 == 0 && i + 1 < count ? swing * 0.5f * track.getWidth() : 0.0f;
            const auto y = [&track](float v) { return track.getBottom() - v * track.getHeight(); };
            const float from = track.getX() + late, to = track.getRight() + next;
            const float ramp = juce::jmin(1.0f, value(now > before ? "tgAttack" : "tgRelease") / ms) * (to - from);
            if (i % TranceGateSteps::kPerRow == 0) shape.startNewSubPath(from, y(before));
            else shape.lineTo(from, y(before));
            shape.lineTo(from + ramp, y(now));
            shape.lineTo(to, y(now));
            before = now;
        }
        g.setColour(on ? juce::Colour{0xffFFE9C2} : ghost);
        g.strokePath(shape, juce::PathStrokeType(1.4f));
    }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> top(0.0f, 0.0f, kScreenW, kWaveH - 4.0f);
        frame(g, top);
        const int count = steps.getSteps(), now = step ? step() : -1;
        text(g, on && now >= 0 ? "STEP " + juce::String(now + 1) + " / " + juce::String(count) : status(), top.reduced(10.0f, 4.0f).withHeight(16.0f),
             tokens::text::primary);
        text(g, "GREY IN, CYAN OUT: THE LAST PASS", top.reduced(10.0f, 4.0f).withHeight(16.0f), tokens::text::secondary, juce::Justification::centredRight);
        if (!shows()) return;
        // Each point goes into the column of the step it was played on.
        const auto wave = top.reduced(8.0f, 0.0f).withTrimmedTop(20.0f).withTrimmedBottom(4.0f);
        std::vector<std::pair<float, float>> peaks(static_cast<std::size_t>(wave.getWidth()) + 1);
        for (const auto& p : live->points) { // older passes first: the last one wins
            if (p.stepPos < 0.0f) continue;
            const auto x = static_cast<std::size_t>(juce::jlimit(0.0f, wave.getWidth() - 1.0f, p.stepPos / static_cast<float>(count) * wave.getWidth()));
            peaks[x] = {p.inPeak, p.outPeak};
        }
        for (std::size_t x = 0; x < peaks.size(); ++x)
            for (const auto& [peak, colour] : {std::pair{peaks[x].first, ghost}, std::pair{peaks[x].second, cyan()}}) {
                const float h = juce::jmin(1.0f, std::sqrt(peak)) * wave.getHeight() * 0.5f;
                g.setColour(colour);
                if (h >= 0.5f) g.fillRect(wave.getX() + static_cast<float>(x), wave.getCentreY() - h, 1.0f, 2.0f * h);
            }
    }
};

class GlitchScreen : public Screen {
public:
    static constexpr int kCells = 16;
    std::function<std::int64_t()> step; // the grid step under way, -1: none
    std::vector<const char*> params() const override {
        return {"glitch_mode", "glitch_rate", "glitch_grain_len", "glitch_pitch_drop", "glitch_chaos", "glitch_seed", "glitch_sync_daw", "glitch_free_bpm"};
    }
    double extra() const override { return step ? static_cast<double>(step()) : -1.0; }
    static juce::Colour colourOf(GlitchCore::Action a) {
        using A = GlitchCore::Action;
        return a == A::Capture ? cyan() : a == A::Reverse ? juce::Colour{0xff5b8cff} : a == A::Live ? ghost : juce::Colour{0xffc46bff};
    }
    static const char* nameOf(GlitchCore::Action a) {
        using A = GlitchCore::Action;
        return a == A::Capture ? "CAPTURE" : a == A::Repeat ? "REPEAT" : a == A::Reverse ? "REVERSE" : a == A::Jump ? "JUMP" : a == A::Zap ? "ZAP" : "LIVE";
    }
    GlitchCore::Action actionAt(std::int64_t s) const {
        return GlitchCore::stepAction(juce::roundToInt(value("glitch_mode")), static_cast<std::uint32_t>(juce::roundToInt(value("glitch_seed"))),
                                      value("glitch_chaos"), s);
    }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kScreenW, kScreenH);
        frame(g, main);
        const std::int64_t now = step ? step() : -1;
        const std::int64_t first = now < 0 ? 0 : now - now % kCells;
        text(g, on && now >= 0 ? "STEP " + juce::String(static_cast<int>(now % kCells) + 1) + " / 16  " + nameOf(actionAt(now)) : status(),
             main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        text(g, juce::String::fromUTF8("GUITAR ABOVE \xc2\xb7 WHAT YOU HEAR BELOW"), main.reduced(10.0f, 6.0f).withHeight(18.0f),
             tokens::text::secondary, juce::Justification::centredRight);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(8.0f);
        const float w = plot.getWidth() / kCells;
        for (int i = 0; i < kCells; ++i) {
            const auto cell = juce::Rectangle<float>(plot.getX() + w * i, plot.getY(), w, plot.getHeight()).reduced(2.0f, 0.0f);
            const auto in = cell.withHeight(62.0f), out = cell.withTrimmedTop(72.0f).withTrimmedBottom(20.0f);
            const auto action = actionAt(first + i);
            const auto colour = sectionRuns && on ? colourOf(action) : ghost;
            g.setColour(juce::Colour{0xff0d0f13});
            g.fillRect(in);
            g.setColour(colour.withAlpha(0.12f));
            g.fillRect(out);
            g.setColour(colour.withAlpha(0.7f));
            g.drawRect(out, 1.0f);
            if (now >= 0 && on && first + i == now) {
                g.setColour(tokens::text::primary);
                g.drawRect(out.expanded(1.0f), 2.0f);
            }
            if (shows()) { // the sound of this step, in the order it came
                std::vector<const LiveScreen::Point*> of;
                for (const auto& p : live->points)
                    if (p.step == first + i) of.push_back(&p);
                const double whole = live->sampleRate * 60.0 / juce::jmax(40.0f, value("glitch_free_bpm")) / live->samplesPerPoint;
                constexpr double kBeats[] = {1.0, 0.5, 0.25, 1.0 / 6.0, 0.125};
                const auto length = std::max<double>(static_cast<double>(of.size()), whole * kBeats[juce::jlimit(0, 4, juce::roundToInt(value("glitch_rate")))]);
                for (std::size_t k = 0; k < of.size(); ++k) {
                    const float x = cell.getX() + static_cast<float>(k / length) * cell.getWidth();
                    for (const auto& [box, peak, c] : {std::tuple{in, of[k]->inPeak, ghost}, std::tuple{out, of[k]->outPeak, colourOf(action)}}) {
                        const float h = juce::jmin(1.0f, std::sqrt(peak)) * box.getHeight() * 0.5f;
                        g.setColour(c);
                        if (h >= 0.5f) g.fillRect(x, box.getCentreY() - h, 1.0f, 2.0f * h);
                    }
                }
            }
            text(g, nameOf(action), cell.withTrimmedTop(cell.getHeight() - 16.0f), colour, juce::Justification::centred, 9.0f);
        }
    }
};

class BitcrusherScreen : public Screen {
public:
    static constexpr int kMain = 810, kSide = 820;
    std::vector<const char*> params() const override { return {"crush_on", "crush_bits", "crush_rate", "crush_mix"}; }
    float silentBelowDb() const { return static_cast<float>(-6.0 - 20.0 * std::log10(juce::jmax(1.0, Bitcrusher::stepsPerSide(value("crush_bits"))))); }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kMain, kScreenH), side(kSide, 0.0f, kScreenW - kSide, kScreenH);
        frame(g, main);
        frame(g, side);
        const float steps = static_cast<float>(juce::jmax(1.0, Bitcrusher::stepsPerSide(value("crush_bits"))));
        const float rate = value("crush_rate"), ms = 10.0f;
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        text(g, juce::String(juce::roundToInt(2.0f * steps + 1.0f)) + " LEVELS  |  WINDOW " + juce::String(ms, 0) + " ms",
             main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::secondary, juce::Justification::centredRight);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(10.0f);
        const float mid = plot.getCentreY(), half = plot.getHeight() * 0.5f;
        g.setColour(tokens::border::subtle);
        if (steps <= 32.0f)
            for (float k = -steps; k <= steps; k += 1.0f) g.fillRect(plot.getX(), mid - k / steps * half, plot.getWidth(), 1.0f);
        const int count = juce::jmax(2, juce::roundToInt((live != nullptr ? live->sampleRate : 48000.0f) * ms * 0.001f));
        juce::Path in, out;
        if (shows() && static_cast<int>(live->in.size()) >= count) {
            const auto first = live->in.size() - static_cast<std::size_t>(count);
            float scale = 0.05f; // the window is drawn as tall as the sound in it
            for (auto i = first; i < live->in.size(); ++i) scale = juce::jmax(scale, std::abs(live->in[i]));
            for (int i = 0; i < count; ++i) {
                const float x = plot.getX() + static_cast<float>(i) / (count - 1) * plot.getWidth();
                const float a = mid - live->in[first + i] / scale * half, b = mid - live->out[first + i] / scale * half;
                if (i == 0) { in.startNewSubPath(x, a); out.startNewSubPath(x, b); }
                else { in.lineTo(x, a); out.lineTo(x, b); }
            }
            g.setColour(ghost);
            g.strokePath(in, juce::PathStrokeType(1.0f));
            g.setColour(cyan());
            g.strokePath(out, juce::PathStrokeType(1.6f));
        } else { // the steps and the hold on a sine, from the knobs
            float held = 0.0f;
            double next = 0.0;
            for (int x = 0; x <= static_cast<int>(plot.getWidth()); ++x) {
                const double t = x / plot.getWidth() * ms * 0.001;
                if (t >= next) {
                    held = std::round(static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 220.0 * t)) * 0.9f * steps) / steps;
                    next += 1.0 / juce::jmax(100.0f, rate);
                }
                if (x == 0) out.startNewSubPath(plot.getX(), mid - held * half);
                else out.lineTo(plot.getX() + x, mid - held * half);
            }
            g.setColour(ghost);
            g.strokePath(out, juce::PathStrokeType(1.2f));
        }

        auto area = side.reduced(10.0f, 8.0f);
        text(g, "INPUT LEVEL", area.removeFromTop(18.0f), tokens::text::secondary, juce::Justification::centredLeft, 13.0f, false);
        const auto bar = area.withWidth(18.0f).reduced(0.0f, 6.0f);
        drawInsetPanel(g, bar, 2.0f, juce::Colour{0xff08090c}, tokens::border::strong, false);
        const auto yAt = [&](float db) { return bar.getBottom() - juce::jlimit(0.0f, 1.0f, 1.0f + db / 72.0f) * bar.getHeight(); };
        if (shows()) {
            g.setColour(cyan());
            g.fillRect(bar.reduced(3.0f).withTop(juce::jmin(bar.getBottom() - 3.0f, yAt(toDb(live->last().inPeak)))));
        }
        const float y = yAt(silentBelowDb());
        g.setColour(tokens::text::primary);
        g.fillRect(bar.getX() - 4.0f, y, bar.getWidth() + 8.0f, 2.0f);
        text(g, juce::String(juce::roundToInt(silentBelowDb())) + " dB", {bar.getRight() + 8.0f, y - 16.0f, 100.0f, 16.0f}, tokens::text::primary);
        text(g, "SILENT BELOW", {bar.getRight() + 8.0f, y + 2.0f, 110.0f, 14.0f}, tokens::text::secondary, juce::Justification::centredLeft, 11.0f);
    }
};

class RadioScreen : public Screen {
public:
    static constexpr int kMain = 810, kSide = 820, kBandsShown = 96;
    double sampleRate = 48000.0;
    std::vector<const char*> params() const override {
        return {"radio_low_cut", "radio_high_cut", "radio_drive", "radio_mode", "radio_mono", "radio_noise", "radio_mix", "radio_bypass"};
    }
    double extra() const override { return sampleRate; }
    void newSound() override {
        if (live == nullptr) return;
        ready_ = spectrumIn_.read(live->in, live->sampleRate, 50.0, 12000.0, in_) && spectrumOut_.read(live->out, live->sampleRate, 50.0, 12000.0, out_);
    }
    // The band the filters really use: the 1.1 x Low Cut rule stays in the core, and the one of the audio thread is not read.
    struct Band { float low, high, asked; bool limited; };
    Band band() const {
        RadioLoFi probe;
        probe.prepare(sampleRate > 0.0 ? sampleRate : 48000.0);
        RadioLoFi::Parameters p;
        p.lowCutHz = value("radio_low_cut");
        p.highCutHz = value("radio_high_cut");
        probe.setParameters(p);
        return {p.lowCutHz, probe.effectiveHighCutHz(), p.highCutHz, probe.highCutLimited()};
    }
    static juce::String hz(float v) { return v < 1000.0f ? juce::String(juce::roundToInt(v)) + " Hz" : juce::String(v / 1000.0f, 2) + " kHz"; }
    juce::String bandText() const {
        const auto b = band();
        return hz(b.low) + " - " + hz(b.high);
    }
    juce::String limitText() const { return band().limited ? "HIGH CUT LIMITED (set " + hz(band().asked) + ")" : juce::String(); }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kMain, kScreenH), side(kSide, 0.0f, kScreenW - kSide, kScreenH);
        frame(g, main);
        frame(g, side);
        const auto b = band();
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        text(g, b.limited ? bandText() + "  " + limitText() : bandText(), main.reduced(10.0f, 6.0f).withHeight(18.0f),
             b.limited ? tokens::status::warning : tokens::text::primary, juce::Justification::centredRight);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(22.0f);
        const auto xAt = [&](double f) { return plot.getX() + static_cast<float>(std::log(f / 50.0) / std::log(240.0)) * plot.getWidth(); };
        const auto yAt = [&](float db) { return plot.getY() + juce::jlimit(0.0f, 1.0f, -db / 72.0f) * plot.getHeight(); };
        for (const auto& [f, name] : {std::pair{100.0, "100"}, std::pair{500.0, "500"}, std::pair{1000.0, "1k"}, std::pair{5000.0, "5k"}}) {
            g.setColour(tokens::border::subtle);
            g.fillRect(xAt(f), plot.getY(), 1.0f, plot.getHeight());
            text(g, name, {xAt(f) - 20.0f, main.getBottom() - 20.0f, 40.0f, 14.0f}, tokens::text::secondary, juce::Justification::centred, 11.0f);
        }
        if (shows() && ready_)
            for (const auto& [bands, colour] : {std::pair{&in_, ghost.withAlpha(0.35f)}, std::pair{&out_, cyan(0.5f)}}) {
                juce::Path p;
                p.startNewSubPath(plot.getX(), plot.getBottom());
                for (int i = 0; i < kBandsShown; ++i) p.lineTo(plot.getX() + (i + 0.5f) / kBandsShown * plot.getWidth(), yAt((*bands)[static_cast<std::size_t>(i)]));
                p.lineTo(plot.getRight(), plot.getBottom());
                p.closeSubPath();
                g.setColour(colour);
                g.fillPath(p);
            }
        juce::Path response, dashed;
        for (int x = 0; x <= static_cast<int>(plot.getWidth()); x += 3) {
            const double f = 50.0 * std::pow(240.0, x / static_cast<double>(plot.getWidth()));
            const float db = juce::Decibels::gainToDecibels(static_cast<float>(RadioLoFi::bandMagnitude(f, b.low, value("radio_high_cut"), sampleRate)), -100.0f);
            if (x == 0) response.startNewSubPath(plot.getX(), yAt(db - 6.0f));
            else response.lineTo(plot.getX() + x, yAt(db - 6.0f));
        }
        const float dashes[] = {6.0f, 4.0f};
        juce::PathStrokeType(1.4f).createDashedStroke(dashed, response, dashes, 2);
        g.setColour(on ? tokens::text::primary : ghost);
        g.fillPath(dashed);
        for (const float f : {b.low, b.high}) {
            g.setColour(b.limited && f == b.high ? tokens::status::warning : on ? juce::Colour{0xffFFE9C2} : ghost);
            g.fillRect(xAt(f), plot.getY(), 1.5f, plot.getHeight());
        }

        auto area = side.reduced(10.0f, 8.0f);
        const char* modes[] = {"TUBE", "TRANSISTOR", "TELEPHONE"};
        const int mode = juce::jlimit(0, 2, juce::roundToInt(value("radio_mode")));
        text(g, modes[mode], area.removeFromTop(20.0f), tokens::text::primary, juce::Justification::centredLeft, 15.0f, false);
        text(g, "HOW IT CLIPS", area.removeFromBottom(16.0f), tokens::text::secondary, juce::Justification::centredLeft, 11.0f);
        const auto box = area.reduced(4.0f, 8.0f);
        g.setColour(tokens::border::strong);
        g.fillRect(box.getX(), box.getCentreY(), box.getWidth(), 1.0f);
        g.fillRect(box.getCentreX(), box.getY(), 1.0f, box.getHeight());
        juce::Path curve;
        for (int i = 0; i <= 60; ++i) {
            const double x = i / 30.0 - 1.0;
            const double y = juce::jlimit(-1.2, 1.2, RadioLoFi::saturationCurve(static_cast<RadioLoFi::Mode>(mode), value("radio_drive"), x));
            const juce::Point<float> at{box.getX() + i / 60.0f * box.getWidth(), box.getCentreY() - static_cast<float>(y / 1.2) * box.getHeight() * 0.5f};
            if (i == 0) curve.startNewSubPath(at);
            else curve.lineTo(at);
        }
        g.setColour(on ? tokens::text::primary : ghost);
        g.strokePath(curve, juce::PathStrokeType(1.5f));
    }

private:
    Spectrum spectrumIn_, spectrumOut_;
    std::vector<float> in_ = std::vector<float>(kBandsShown, -100.0f), out_ = std::vector<float>(kBandsShown, -100.0f);
    bool ready_ = false;
};

class CloudScreen : public Screen {
public:
    std::vector<const char*> params() const override { return {"cloud_on", "cloud_density", "cloud_size", "cloud_spread", "cloud_mix"}; }
    float atOnce() const { return value("cloud_density") * value("cloud_size") / 1000.0f; }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kScreenW, kScreenH);
        frame(g, main);
        const float size = value("cloud_size"), spread = value("cloud_spread") / 100.0f;
        text(g, shows() ? juce::String(static_cast<int>(live->grains.size())) + " GRAINS NOW" : status(), main.reduced(10.0f, 6.0f).withHeight(18.0f),
             tokens::text::primary);
        text(g, juce::String(atOnce(), 1) + " AT ONCE ON AVERAGE", main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::secondary,
             juce::Justification::centredRight);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(24.0f);
        g.setColour(tokens::border::strong);
        g.fillRect(plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);
        const auto xAt = [&](float msAgo) { return plot.getRight() - juce::jlimit(0.0f, 1.0f, msAgo / 1000.0f) * plot.getWidth(); };
        if (shows()) {
            envelope(g, plot.reduced(0.0f, plot.getHeight() * 0.2f), static_cast<std::size_t>(live->pointsPerSecond()), ghost.withAlpha(0.5f),
                     [](const LiveScreen::Point& p) { return p.inPeak; });
            for (const auto& grain : live->grains) {
                if (grain.length <= 0) continue;
                const float w = std::sin(juce::MathConstants<float>::pi * juce::jlimit(0.0f, 1.0f, static_cast<float>(grain.elapsed) / grain.length));
                const float pan = (grain.panR - grain.panL) / juce::jmax(0.001f, grain.panR + grain.panL);
                const float perMs = live->sampleRate * 0.001f;
                const float x = xAt(static_cast<float>(grain.delay) / perMs), len = static_cast<float>(grain.length) / perMs / 1000.0f * plot.getWidth();
                const float y = plot.getCentreY() + pan * plot.getHeight() * 0.42f;
                g.setColour(cyan(0.2f + 0.6f * w * w));
                g.fillRoundedRectangle(x - len * 0.5f, y - 4.0f, len, 8.0f, 4.0f);
                g.setColour(tokens::text::primary.withAlpha(w * w));
                g.fillEllipse(x - 3.0f, y - 3.0f, 6.0f, 6.0f);
            }
        } else { // where grains may lie, from the knobs
            g.setColour(ghost);
            const float dashes[] = {4.0f, 4.0f};
            const int shown = juce::jlimit(1, 24, juce::roundToInt(atOnce() * 3.0f));
            for (int i = 0; i < shown; ++i) {
                const float u = std::fmod(0.21f + i * 0.618f, 1.0f), v = std::fmod(0.37f + i * 0.383f, 1.0f);
                const float len = size / 1000.0f * plot.getWidth();
                const float x = plot.getRight() - len - u * plot.getWidth() * 0.6f, y = plot.getCentreY() + (v - 0.5f) * 2.0f * spread * plot.getHeight() * 0.42f;
                juce::Path box, outline;
                box.addRoundedRectangle(x, y - 4.0f, len, 8.0f, 4.0f);
                juce::PathStrokeType(1.0f).createDashedStroke(outline, box, dashes, 2);
                g.fillPath(outline);
            }
        }
        text(g, "L", plot.withWidth(20.0f).withHeight(16.0f), tokens::text::secondary);
        text(g, "R", plot.withWidth(20.0f).withTrimmedTop(plot.getHeight() - 16.0f), tokens::text::secondary);
        const auto axis = main.reduced(10.0f, 6.0f).withTrimmedTop(main.getHeight() - 28.0f);
        text(g, "1 s AGO", axis, tokens::text::secondary);
        text(g, "NOW", axis, tokens::text::secondary, juce::Justification::centredRight);
    }
};

} // namespace buzzrig::stage
