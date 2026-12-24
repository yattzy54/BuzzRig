// PostFxTab — the six screens of the POST-FX tab (16-ui-post, look of 16-ui-postfx-look, R90). Filled shapes are measured
// sound (16-post-live), lines are calculated from the knobs. Without sound only the lines stay and nothing moves.
#pragma once

#include <array>

#include "buzzrig/dsp/ReverbEngine.h"
#include "buzzrig/ui/SpectralFreezeCard.h"
#include "buzzrig/ui/tabs/StageTab.h"

namespace buzzrig::stage {

inline constexpr int kMainW = 810, kSideX = 820; // a screen and the small window beside it

class ChordHoldScreen : public Screen {
public:
    std::function<bool()> held;
    std::vector<const char*> params() const override { return {"sfreeze_on", "sfreeze_hold", "sfreeze_level", "sfreeze_attack", "sfreeze_release"}; }
    double extra() const override { return held && held() ? 1.0 : 0.0; }
    void newSound() override {
        if (live != nullptr && live->last().hold == LiveScreen::Hold::held) spectrumReady_ = spectrum_.read(live->out, live->sampleRate, 60.0, 4000.0, bands_);
    }
    HoldStatus::State holdState() const {
        return HoldStatus::stateOf(value("sfreeze_on") >= 0.5f && sectionRuns, value("sfreeze_hold") >= 0.5f, held && held());
    }
    juce::String stateWords() const {
        if (shows() && live->last().hold == LiveScreen::Hold::lettingGo) return "LETTING GO";
        HoldStatus words;
        words.setState(holdState());
        return words.text();
    }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kMainW, kScreenH), side(kSideX, 0.0f, kScreenW - kSideX, kScreenH);
        frame(g, main);
        frame(g, side);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(24.0f);
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        HoldStatus words;
        words.setState(holdState());
        text(g, words.hint(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::secondary, juce::Justification::centredRight);
        const std::size_t count = live != nullptr ? static_cast<std::size_t>(4.0 * live->pointsPerSecond()) : 0;
        const auto top = plot.withHeight(plot.getHeight() * 0.5f), bottom = plot.withTrimmedTop(plot.getHeight() * 0.5f);
        g.setColour(tokens::border::strong);
        g.fillRect(plot.getX(), top.getCentreY(), plot.getWidth(), 1.0f);
        g.fillRect(plot.getX(), bottom.getCentreY(), plot.getWidth(), 1.0f);
        if (shows()) {
            envelope(g, top, count, ghost, [](const LiveScreen::Point& p) { return p.inPeak; });
            envelope(g, bottom, count, cyan(), [](const LiveScreen::Point& p) { return p.ownPeak[0]; });
            const auto last = live->last();
            if (last.captureBack >= 0 && last.captureLength > 0) { // what was caught, on the guitar
                const double total = static_cast<double>(count) * live->samplesPerPoint;
                const float x = plot.getRight() - static_cast<float>(last.captureBack / total) * plot.getWidth();
                const float w = static_cast<float>(last.captureLength / total) * plot.getWidth();
                if (x + w > plot.getX()) {
                    g.setColour(cyan(0.2f));
                    g.fillRect(juce::Rectangle<float>(x, top.getY(), w, top.getHeight()).getIntersection(top));
                    g.setColour(cyan());
                    g.drawRect(juce::Rectangle<float>(x, top.getY(), w, top.getHeight()).getIntersection(top), 1.0f);
                }
            }
        }
        // Attack, Release and Level as the shape the held chord will have
        const float level = value("sfreeze_level") / 100.0f, a = value("sfreeze_attack"), r = value("sfreeze_release");
        const float h = bottom.getHeight() * 0.45f * level, mid = bottom.getCentreY();
        const float from = plot.getX() + plot.getWidth() * 0.45f, up = from + juce::jmax(2.0f, a / 4000.0f * plot.getWidth()),
                    down = plot.getRight() - juce::jmax(2.0f, r / 4000.0f * plot.getWidth());
        juce::Path shape;
        shape.startNewSubPath(from, mid);
        shape.lineTo(up, mid - h);
        shape.lineTo(juce::jmax(up, down), mid - h);
        shape.lineTo(plot.getRight(), mid);
        g.setColour(shows() ? tokens::text::primary : ghost);
        g.strokePath(shape, juce::PathStrokeType(1.4f));
        const auto axis = main.reduced(10.0f, 6.0f).withTrimmedTop(main.getHeight() - 28.0f);
        text(g, "4 s", axis, tokens::text::secondary);
        text(g, "GUITAR ABOVE, HELD BELOW", axis, tokens::text::secondary, juce::Justification::centred);
        text(g, "NOW", axis, tokens::text::secondary, juce::Justification::centredRight);

        auto area = side.reduced(10.0f, 8.0f);
        text(g, "CAUGHT CHORD", area.removeFromTop(16.0f), tokens::text::secondary, juce::Justification::centredLeft, 13.0f, false);
        text(g, stateWords(), area.removeFromTop(26.0f), tokens::text::primary, juce::Justification::centredLeft, 20.0f, false);
        const auto spec = area.withTrimmedTop(6.0f);
        if (shows() && spectrumReady_ && live->last().hold != LiveScreen::Hold::none) {
            const float w = spec.getWidth() / static_cast<float>(bands_.size());
            g.setColour(cyan());
            for (std::size_t i = 0; i < bands_.size(); ++i) {
                const float v = juce::jlimit(0.0f, 1.0f, (bands_[i] + 72.0f) / 72.0f);
                g.fillRect(spec.getX() + static_cast<float>(i) * w, spec.getBottom() - v * spec.getHeight(), w - 1.0f, v * spec.getHeight());
            }
        }
        g.setColour(tokens::border::control);
        g.fillRect(spec.getX(), spec.getBottom(), spec.getWidth(), 1.0f);
    }

private:
    Spectrum spectrum_;
    std::vector<float> bands_ = std::vector<float>(40, -100.0f);
    bool spectrumReady_ = false;
};

class TremoloScreen : public Screen {
public:
    std::function<float()> periodMs; // RATE, or the note at the host tempo
    std::vector<const char*> params() const override { return {"tremMode", "tremShape", "tremRate", "tremDepth", "tremPhase", "tremSync", "tremNote"}; }
    double extra() const override { return periodMs ? periodMs() : 0.0; }

    // The reduction of the level over one period, as Tremolo::lfo shapes it (without its 2 ms edges).
    static float lfo(int shape, float phase) {
        phase -= std::floor(phase);
        return shape == 1 ? (phase < 0.5f ? 0.0f : 1.0f) : shape == 2 ? phase : 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * phase);
    }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kMainW, kScreenH), side(kSideX, 0.0f, kScreenW - kSideX, kScreenH);
        frame(g, main);
        frame(g, side);
        const int mode = juce::roundToInt(value("tremMode")), shape = juce::roundToInt(value("tremShape"));
        const float depth = value("tremDepth") / 100.0f, offset = mode == 2 ? value("tremPhase") / 360.0f : mode == 1 ? 0.5f : 0.0f;
        const float ms = periodMs ? periodMs() : 250.0f;
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        text(g, "2 CYCLES  |  " + juce::String(juce::roundToInt(ms)) + " ms EACH", main.reduced(10.0f, 6.0f).withHeight(18.0f),
             tokens::text::secondary, juce::Justification::centredRight);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(10.0f);
        const int lanes = mode == 0 ? 1 : 2;
        const char* names[3][2] = {{"L + R", ""}, {"LOW", "HIGH"}, {"L", "R"}};
        const std::size_t count = live != nullptr ? static_cast<std::size_t>(2.0 * ms * 0.001 * live->pointsPerSecond()) : 0;
        for (int lane = 0; lane < lanes; ++lane) {
            const auto box = plot.withHeight(plot.getHeight() / lanes).translated(0.0f, plot.getHeight() / lanes * lane).reduced(0.0f, 2.0f);
            const auto colour = lane == 0 ? cyan() : violet;
            if (shows()) { // as tall as its loudest point, so that the sound fills the shape the knobs give
                float loudest = 1.0e-3f;
                for (std::size_t i = live->points.size() - juce::jmin(count, live->points.size()); i < live->points.size(); ++i)
                    loudest = juce::jmax(loudest, live->points[i].ownPeak[lane]);
                envelope(g, box, count, colour.withAlpha(0.6f), [lane, loudest](const LiveScreen::Point& p) { return juce::square(p.ownPeak[lane] / loudest); });
            }
            juce::Path up, down;
            for (int x = 0; x <= static_cast<int>(box.getWidth()); x += 2) {
                // Now is at the right: the phase there is that of the last point, or 0 at rest.
                const float live0 = shows() && live->last().phase >= 0.0f ? live->last().phase : 0.0f;
                const float ph = live0 + 2.0f * (static_cast<float>(x) / box.getWidth() - 1.0f) + (lane == 1 && mode == 2 ? offset : 0.0f);
                const float m = lane == 1 && mode == 1 ? 1.0f - lfo(shape, ph) : lfo(shape, ph);
                const float h = (1.0f - depth * m) * box.getHeight() * 0.5f;
                if (x == 0) {
                    up.startNewSubPath(box.getX(), box.getCentreY() - h);
                    down.startNewSubPath(box.getX(), box.getCentreY() + h);
                } else {
                    up.lineTo(box.getX() + x, box.getCentreY() - h);
                    down.lineTo(box.getX() + x, box.getCentreY() + h);
                }
            }
            g.setColour(shows() ? tokens::text::primary : ghost);
            g.strokePath(up, juce::PathStrokeType(1.3f));
            g.strokePath(down, juce::PathStrokeType(1.3f));
            text(g, names[juce::jlimit(0, 2, mode)][lane], box.withWidth(60.0f).withHeight(16.0f), tokens::text::secondary);
        }

        auto area = side.reduced(10.0f, 8.0f);
        text(g, "GAIN NOW", area.removeFromTop(18.0f), tokens::text::secondary, juce::Justification::centredLeft, 13.0f, false);
        const auto foot = area.removeFromBottom(18.0f);
        text(g, "DIPS TO " + (depth >= 0.999f ? juce::String("SILENCE") : juce::String(juce::Decibels::gainToDecibels(1.0f - depth), 1) + " dB"),
             foot, tokens::text::secondary, juce::Justification::centred, 11.0f);
        const auto meters = area.reduced(30.0f, 8.0f);
        for (int lane = 0; lane < lanes; ++lane) {
            const auto bar = juce::Rectangle<float>(16.0f, meters.getHeight()).withCentre({meters.getCentreX() + (lanes == 1 ? 0.0f : lane == 0 ? -20.0f : 20.0f), meters.getCentreY()});
            drawInsetPanel(g, bar, 2.0f, juce::Colour{0xff08090c}, tokens::border::strong, false);
            if (!shows()) continue;
            const float gain = lane == 0 ? live->last().gain : live->last().gain2;
            g.setColour(lane == 0 ? cyan() : violet);
            g.fillRect(bar.reduced(3.0f).withTrimmedTop((bar.getHeight() - 6.0f) * (1.0f - juce::jlimit(0.0f, 1.0f, gain))));
        }
    }
};

class DelayScreen : public Screen {
public:
    static constexpr int kEchoes = 8;
    std::function<float()> timeMs; // TIME, or the note at the host tempo
    std::vector<const char*> params() const override {
        return {"dlyTime", "dlyFb", "dlyMix", "dlyTone", "dlyDrive", "dlyDuck", "dlyPingPong", "dlySync", "dlyNote"};
    }
    double extra() const override { return timeMs ? timeMs() : 0.0; }
    // The input is kept for eight echoes, longer than the four seconds of the common history.
    void newSound() override {
        if (live == nullptr || live->end < seen_) { inputs_.clear(); seen_ = 0; }
        if (live == nullptr) return;
        const auto fresh = juce::jlimit<std::int64_t>(0, static_cast<std::int64_t>(live->points.size()), (live->end - seen_) / live->samplesPerPoint);
        for (auto i = live->points.size() - static_cast<std::size_t>(fresh); i < live->points.size(); ++i) inputs_.push_back(live->points[i].inPeak);
        seen_ = live->end;
        while (inputs_.size() > 16000) inputs_.pop_front(); // 32 s
    }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kMainW, kScreenH), side(kSideX, 0.0f, kScreenW - kSideX, kScreenH);
        frame(g, main);
        frame(g, side);
        const float ms = timeMs ? timeMs() : value("dlyTime");
        const float fb = juce::jlimit(0.0f, 1.0f, value("dlyFb") / 100.0f), mix = value("dlyMix") / 100.0f;
        const bool pingPong = value("dlyPingPong") >= 0.5f;
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        text(g, juce::String(juce::roundToInt(ms)) + " ms" + (value("dlySync") >= 0.5f ? "  HOST" : ""), main.reduced(10.0f, 6.0f).withHeight(18.0f),
             tokens::text::secondary, juce::Justification::centredRight);
        const auto plot = main.reduced(14.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(24.0f);
        const float mid = plot.getCentreY(), half = plot.getHeight() * 0.5f - 2.0f, column = plot.getWidth() / (kEchoes + 1);
        g.setColour(tokens::border::strong);
        g.fillRect(plot.getX(), mid, plot.getWidth(), 1.0f);
        const auto tall = [half](float gain) { return half * juce::jlimit(0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels(gain, -48.0f) / 48.0f); };
        const double pointsPerEcho = live != nullptr ? ms * 0.001 * live->pointsPerSecond() : 0.0;
        juce::Path order;
        float level = mix;
        for (int n = 0; n <= kEchoes; ++n) {
            const bool right = pingPong && n > 0 && n % 2 == 0;
            const float h = n == 0 ? half : tall(level);
            const float x = plot.getX() + column * n + column * 0.3f, w = column * 0.4f;
            const auto tower = !pingPong && n > 0 ? juce::Rectangle<float>(x, mid - h * 0.7f, w, h * 1.4f)
                                                  : right ? juce::Rectangle<float>(x, mid + 1.0f, w, h) : juce::Rectangle<float>(x, mid - h, w, h);
            const auto colour = n == 0 ? ghost : right ? violet : cyan();
            if (shows() && pointsPerEcho > 0.0) { // what was played n echoes ago, as loud as it comes back
                const auto back = static_cast<std::size_t>(n * pointsPerEcho);
                if (back < inputs_.size()) {
                    float peak = 0.0f;
                    for (std::size_t i = back; i < juce::jmin(inputs_.size(), back + 40); ++i) peak = juce::jmax(peak, inputs_[inputs_.size() - 1 - i]);
                    const float share = juce::jlimit(0.0f, 1.0f, 1.0f + toDb(peak) / 48.0f);
                    g.setColour(colour.withAlpha(0.55f));
                    g.fillRect(tower.withSizeKeepingCentre(tower.getWidth(), tower.getHeight() * share));
                }
            }
            g.setColour(on ? colour : ghost);
            g.drawRect(tower, 1.0f);
            if (n == 0) order.startNewSubPath(tower.getCentreX(), mid - h);
            else order.lineTo(tower.getCentreX(), right ? mid + h : mid - (pingPong ? h : h * 0.7f));
            text(g, n == 0 ? juce::String("PICK") : juce::String(juce::roundToInt(ms * n)), {x - column * 0.3f, main.getBottom() - 22.0f, column, 16.0f},
                 tokens::text::secondary, juce::Justification::centred, 11.0f);
            if (n > 0) level *= fb;
        }
        g.setColour(ghost);
        juce::Path dashed;
        const float dashes[] = {3.0f, 4.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, order, dashes, 2);
        g.fillPath(dashed);
        if (pingPong) {
            text(g, "L", {plot.getX() - 8.0f, mid - 24.0f, 12.0f, 16.0f}, tokens::text::secondary);
            text(g, "R", {plot.getX() - 8.0f, mid + 8.0f, 12.0f, 16.0f}, tokens::text::secondary);
        }

        auto area = side.reduced(10.0f, 8.0f);
        text(g, "DUCK", area.removeFromTop(18.0f), tokens::text::secondary, juce::Justification::centredLeft, 13.0f, false);
        const float duck = shows() ? std::abs(live->last().duckDb) : 0.0f;
        text(g, shows() ? "-" + juce::String(duck, 1) + " dB" : juce::String("--"), area.removeFromTop(24.0f), tokens::text::primary,
             juce::Justification::centredLeft, 18.0f);
        const auto bar = area.removeFromTop(120.0f).withWidth(16.0f).reduced(0.0f, 6.0f);
        drawInsetPanel(g, bar, 2.0f, juce::Colour{0xff08090c}, tokens::border::strong, false);
        g.setColour(tokens::status::warning);
        g.fillRect(bar.reduced(3.0f).withHeight((bar.getHeight() - 6.0f) * juce::jlimit(0.0f, 1.0f, duck / 24.0f)));
        const int repeats = fb <= 0.0f ? 1 : juce::jlimit(1, 99, 1 + static_cast<int>(std::log(juce::Decibels::decibelsToGain(-48.0f)) / std::log(juce::jmin(0.99f, fb))));
        text(g, juce::String(repeats) + (repeats == 1 ? " REPEAT" : " REPEATS"), area.removeFromTop(18.0f), tokens::text::primary);
        text(g, "TO -48 dB", area.removeFromTop(16.0f), tokens::text::secondary);
    }

private:
    std::deque<float> inputs_;
    std::int64_t seen_ = 0;
};

class ReverseScreen : public Screen {
public:
    std::function<float()> timeMs;
    std::vector<const char*> params() const override { return {"rdlTime", "rdlFb", "rdlMix", "rdlLowCut", "rdlHighCut", "rdlSync", "rdlNote"}; }
    double extra() const override { return timeMs ? timeMs() : 0.0; }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kScreenW, kScreenH);
        frame(g, main);
        const float ms = juce::jmax(1.0f, timeMs ? timeMs() : 500.0f);
        const float shown = juce::jlimit(1000.0f, 4000.0f, ms * 2.4f); // the piece and the one before it
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        text(g, "PIECE " + juce::String(juce::roundToInt(ms)) + " ms  |  NEW EVERY " + juce::String(juce::roundToInt(ms * 0.5f)) + " ms",
             main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::secondary, juce::Justification::centredRight);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(24.0f);
        const auto tape = plot.withHeight(plot.getHeight() * 0.56f), sound = plot.withTrimmedTop(plot.getHeight() * 0.6f);
        g.setColour(tokens::border::strong);
        g.fillRect(plot.getX(), tape.getCentreY(), plot.getWidth(), 1.0f);
        g.fillRect(plot.getX(), sound.getCentreY(), plot.getWidth(), 1.0f);
        const auto xAt = [&](float msAgo) { return plot.getRight() - msAgo / shown * plot.getWidth(); };
        const std::size_t count = live != nullptr ? static_cast<std::size_t>(shown * 0.001 * live->pointsPerSecond()) : 0;
        if (shows()) {
            envelope(g, tape, count, ghost, [](const LiveScreen::Point& p) { return p.tapePeak; });
            envelope(g, sound, count, cyan(), [](const LiveScreen::Point& p) { return p.ownPeak[0]; });
        }
        // The piece that is read backwards now: a head of age q reads 2q + 1 samples before now.
        const float perMs = live != nullptr ? live->sampleRate * 0.001f : 48.0f;
        for (int head = 0; head < 2; ++head) {
            const int age = shows() ? live->last().headAge[head] : -1;
            if (shows() && age < 0) continue;
            const float start = age >= 0 ? static_cast<float>(age) / perMs : (head == 0 ? 0.0f : ms * 0.5f); // age of the head
            const auto piece = juce::Rectangle<float>(xAt(start + ms), tape.getY(), ms / shown * plot.getWidth(), tape.getHeight()).getIntersection(tape);
            g.setColour(head == 0 ? cyan(0.14f) : cyan(0.06f));
            if (shows()) g.fillRect(piece);
            g.setColour(shows() ? cyan(head == 0 ? 1.0f : 0.5f) : ghost);
            g.drawRect(piece, 1.0f);
            const float read = xAt(juce::jmin(shown, age >= 0 ? 2.0f * start : start + ms * 0.5f));
            g.fillRect(read, tape.getY(), head == 0 ? 2.0f : 1.0f, tape.getHeight());
        }
        text(g, "TAPE", tape.withWidth(60.0f).withHeight(16.0f), tokens::text::secondary);
        text(g, "PLAYS BACKWARDS", sound.withWidth(160.0f).withHeight(16.0f), tokens::text::secondary);
        const auto axis = main.reduced(10.0f, 6.0f).withTrimmedTop(main.getHeight() - 28.0f);
        text(g, juce::String(shown / 1000.0f, 1) + " s AGO", axis, tokens::text::secondary);
        text(g, "NOW", axis, tokens::text::secondary, juce::Justification::centredRight);
    }
};

class ReverbScreen : public Screen {
public:
    double sampleRate = 48000.0;
    std::vector<const char*> params() const override { return {"revMode", "revDecay", "revDark", "revShimmer", "revMix", "revLowCut", "revHighCut", "revDuck"}; }
    double extra() const override { return sampleRate; }
    double seconds(double hz) const {
        const int mode = juce::roundToInt(value("revMode"));
        return FdnShimmerReverb::decayTime(hz, static_cast<FdnShimmerReverb::Mode>(juce::jlimit(0, 3, mode)), value("revDecay") / 10.0f,
                                           mode == 0 ? value("revShimmer") / 100.0f : 0.0f, value("revDark") >= 0.5f, sampleRate);
    }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kMainW, kScreenH), side(kSideX, 0.0f, kScreenW - kSideX, kScreenH);
        frame(g, main);
        frame(g, side);
        const double low = seconds(125.0), mid = seconds(1000.0), high = seconds(5000.0);
        const float span = static_cast<float>(juce::jlimit(1.0, 30.0, std::ceil(juce::jmax(low, mid, high) * 1.15)));
        const auto s = [](double v) { return juce::String(v, 1) + " s"; };
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        auto legend = main.reduced(10.0f, 6.0f).withHeight(18.0f).withTrimmedLeft(520.0f);
        const struct { const char* name; double value; juce::Colour colour; } lines[] = {
            {"LOW ", low, juce::Colour{0xff8FB8FF}}, {"MID ", mid, cyan()}, {"HIGH ", high, juce::Colour{0xffFFE9C2}}};
        for (const auto& l : lines) text(g, l.name + s(l.value), legend.removeFromLeft(legend.getWidth() / (&lines[2] - &l + 1)), l.colour);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(32.0f).withTrimmedBottom(24.0f).withTrimmedLeft(30.0f);
        for (int db = 0; db >= -60; db -= 20) {
            const float y = plot.getY() - static_cast<float>(db) / 60.0f * plot.getHeight();
            g.setColour(tokens::border::subtle);
            g.fillRect(plot.getX(), y, plot.getWidth(), 1.0f);
            text(g, juce::String(db), {main.getX() + 6.0f, y - 8.0f, 30.0f, 16.0f}, tokens::text::secondary, juce::Justification::centredLeft, 11.0f);
        }
        for (const auto& l : lines) {
            const float x = plot.getX() + static_cast<float>(l.value) / span * plot.getWidth();
            g.setColour(on ? l.colour : ghost);
            g.drawLine(plot.getX(), plot.getY(), x, plot.getBottom(), 1.8f);
            const float tail = shows() ? juce::jmax(live->last().ownPeak[0], live->last().ownPeak[1]) : 0.0f;
            if (tail < 0.001f) continue;
            const float down = juce::jlimit(0.0f, 1.0f, -toDb(tail) / 60.0f); // how far the tail has come down
            g.fillEllipse(plot.getX() + down * (x - plot.getX()) - 4.0f, plot.getY() + down * plot.getHeight() - 4.0f, 8.0f, 8.0f);
        }
        const auto axis = main.reduced(10.0f, 6.0f).withTrimmedTop(main.getHeight() - 28.0f);
        text(g, "0 s", axis.withTrimmedLeft(30.0f), tokens::text::secondary);
        text(g, "TIME TO FALL BY 60 dB", axis, tokens::text::secondary, juce::Justification::centred);
        text(g, juce::String(juce::roundToInt(span)) + " s", axis, tokens::text::secondary, juce::Justification::centredRight);

        auto area = side.reduced(10.0f, 8.0f);
        const char* modes[] = {"LEGACY", "ROOM", "HALL", "PLATE"};
        text(g, "TAIL NOW", area.removeFromTop(18.0f), tokens::text::secondary, juce::Justification::centredLeft, 13.0f, false);
        text(g, modes[juce::jlimit(0, 3, juce::roundToInt(value("revMode")))], area.removeFromTop(26.0f), tokens::text::primary,
             juce::Justification::centredLeft, 20.0f, false);
        const float tail = shows() ? juce::jmax(live->last().ownPeak[0], live->last().ownPeak[1]) : 0.0f;
        text(g, dbText(tail), area.removeFromTop(20.0f), tokens::text::primary);
        const auto bar = area.withWidth(16.0f).reduced(0.0f, 8.0f);
        drawInsetPanel(g, bar, 2.0f, juce::Colour{0xff08090c}, tokens::border::strong, false);
        g.setColour(cyan());
        g.fillRect(bar.reduced(3.0f).withTrimmedTop((bar.getHeight() - 6.0f) * (1.0f - juce::jlimit(0.0f, 1.0f, 1.0f + toDb(tail) / 60.0f))));
    }
};

class ShimmerScreen : public Screen {
public:
    static constexpr int kColumns = 188, kBands = 48; // 4 s
    std::vector<const char*> params() const override {
        return {"shimmerPitch", "shimmerDecay", "shimmerDamping", "shimmerDuck", "shimmerMix", "shimmerFreeze"};
    }
    void newSound() override {
        if (live == nullptr || live->end < seen_) { columns_.clear(); seen_ = 0; }
        if (live == nullptr || (live->end - seen_) < static_cast<std::int64_t>(live->sampleRate * 4.0f / kColumns)) return;
        seen_ = live->end;
        std::vector<float> bands(kBands, -100.0f);
        if (!spectrum_.read(live->out, live->sampleRate, 80.0, 8000.0, bands)) return;
        columns_.push_back(std::move(bands));
        while (columns_.size() > kColumns) columns_.pop_front();
    }
    static int semitones(int choice) {
        constexpr int st[] = {-12, 0, 5, 7, 12, 24};
        return st[juce::jlimit(0, 5, choice)];
    }
    void paint(juce::Graphics& g) override {
        const juce::Rectangle<float> main(0.0f, 0.0f, kMainW, kScreenH), side(kSideX, 0.0f, kScreenW - kSideX, kScreenH);
        frame(g, main);
        frame(g, side);
        const bool frozen = value("shimmerFreeze") >= 0.5f;
        text(g, status(), main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::text::primary);
        juce::String freeze;
        if (frozen && on)
            freeze = shows() && live->last().hold == LiveScreen::Hold::waiting ? "WAITING FOR A NOTE"
                     : shows() && live->last().hold == LiveScreen::Hold::catching ? "CATCHING THE TAIL" : "FROZEN: NEW NOTES DO NOT ENTER";
        text(g, freeze, main.reduced(10.0f, 6.0f).withHeight(18.0f), tokens::accent::neonCyanBright, juce::Justification::centredRight);
        const auto plot = main.reduced(10.0f, 0.0f).withTrimmedTop(30.0f).withTrimmedBottom(24.0f).withTrimmedLeft(34.0f);
        const auto yAt = [&](double hz) { return plot.getBottom() - static_cast<float>(std::log(hz / 80.0) / std::log(100.0)) * plot.getHeight(); };
        for (const auto& [hz, name] : {std::pair{200.0, "200"}, std::pair{1000.0, "1k"}, std::pair{5000.0, "5k"}}) {
            g.setColour(tokens::border::subtle);
            g.fillRect(plot.getX(), yAt(hz), plot.getWidth(), 1.0f);
            text(g, name, {main.getX() + 8.0f, yAt(hz) - 8.0f, 30.0f, 16.0f}, tokens::text::secondary, juce::Justification::centredLeft, 11.0f);
        }
        if (shows()) {
            const float w = plot.getWidth() / kColumns, h = plot.getHeight() / kBands;
            for (std::size_t c = 0; c < columns_.size(); ++c)
                for (int b = 0; b < kBands; ++b) {
                    const float v = juce::jlimit(0.0f, 1.0f, (columns_[c][static_cast<std::size_t>(b)] + 66.0f) / 54.0f);
                    if (v <= 0.02f) continue;
                    g.setColour(juce::Colour{0xff1d4bd8}.interpolatedWith(juce::Colour{0xffbfffff}, v).withAlpha(0.25f + 0.75f * v));
                    g.fillRect(plot.getRight() - static_cast<float>(columns_.size() - c) * w, plot.getBottom() - static_cast<float>(b + 1) * h, w + 0.5f, h);
                }
        }
        const float damping = juce::jlimit(80.0f, 8000.0f, value("shimmerDamping"));
        g.setColour(ghost);
        const float dashes[] = {5.0f, 4.0f};
        g.drawDashedLine({plot.getX(), yAt(damping), plot.getRight(), yAt(damping)}, dashes, 2, 1.2f);
        text(g, "DAMPING", {plot.getRight() - 96.0f, yAt(damping) + 3.0f, 90.0f, 14.0f}, ghost, juce::Justification::centredRight, 11.0f);
        if (frozen && on) {
            g.setColour(cyan());
            g.drawRect(plot, 2.0f);
        }
        const auto axis = main.reduced(10.0f, 6.0f).withTrimmedTop(main.getHeight() - 28.0f);
        text(g, "4 s", axis.withTrimmedLeft(34.0f), tokens::text::secondary);
        text(g, "THE TAIL ALONE", axis, tokens::text::secondary, juce::Justification::centred);
        text(g, "NOW", axis, tokens::text::secondary, juce::Justification::centredRight);

        auto area = side.reduced(10.0f, 8.0f);
        text(g, "EACH PASS OF THE LOOP", area.removeFromTop(16.0f), tokens::text::secondary, juce::Justification::centredLeft, 11.0f, false);
        const int st = semitones(juce::roundToInt(value("shimmerPitch")));
        const auto foot = area.removeFromBottom(34.0f);
        for (int step = 0; step < 4; ++step) {
            const int at = st * step;
            const float y = st >= 0 ? area.getBottom() - 24.0f - step * 46.0f : area.getY() + 20.0f + step * 46.0f;
            g.setColour(step == 0 ? ghost : on ? cyan(1.0f - 0.2f * static_cast<float>(step - 1)) : ghost);
            g.fillRoundedRectangle(area.getX() + 10.0f, y, 66.0f, 7.0f, 3.5f);
            text(g, step == 0 ? juce::String("NOTE") : (at > 0 ? "+" : "") + juce::String(at) + " st", {area.getX() + 84.0f, y - 5.0f, 70.0f, 16.0f},
                 tokens::text::primary);
        }
        text(g, st == 0 ? juce::String("STAYS AT THE NOTE") : juce::String(st > 0 ? "CLIMBS " : "FALLS ") + juce::String(std::abs(st)) + " st EACH TIME",
             foot.withHeight(16.0f), tokens::text::secondary, juce::Justification::centredLeft, 11.0f);
        text(g, "DECAY " + juce::String(value("shimmerDecay"), 1) + " s", foot.withTrimmedTop(16.0f), tokens::text::secondary,
             juce::Justification::centredLeft, 11.0f);
    }

private:
    Spectrum spectrum_;
    std::deque<std::vector<float>> columns_;
    std::int64_t seen_ = 0;
};

} // namespace buzzrig::stage
