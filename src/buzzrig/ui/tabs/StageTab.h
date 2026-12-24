// StageTab — a tab with one large instrument and a row of buttons that picks it (16-ui-post: POST-FX, R90, and CREATIVE, R80).
// A button shows its instrument and writes nothing; its lamp switches the effect without opening it. A view: the editor makes
// the knobs and switches, hands them to an instrument, attaches them and says every tick what is on.
#pragma once

#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

#include "buzzrig/dsp/LiveScreen.h"
#include "buzzrig/ui/BuzzRigLookAndFeel.h"
#include "buzzrig/ui/ModeSwitch.h"
#include "buzzrig/ui/Pedal.h"

namespace buzzrig::stage {

// Places of the page, in its own coordinates (the page starts under the header of the window).
inline constexpr int kRowY = 6, kRowH = 38;
inline constexpr int kBoxX = 56, kBoxY = 52, kBoxW = 1028, kBoxH = 462;
inline constexpr int kScreenX = 17, kScreenY = 58, kScreenW = kBoxW - 2 * kScreenX, kScreenH = 262;

inline const juce::Colour ghost{0xff8a93a3}; // the calculated lines of a screen at rest
inline const juce::Colour violet{0xffBC9CFF};

inline juce::Colour cyan(float alpha = 1.0f) { return tokens::accent::neonCyan.withAlpha(alpha); }

// What the audio thread showed of the open device, kept for as long as a screen looks back. Message thread.
struct LiveHistory {
    static constexpr std::size_t kMaxPoints = 2100, kMaxSamples = 8192; // 4 s of points, a spectrum of samples

    std::deque<LiveScreen::Point> points;
    std::deque<float> in, out;
    std::vector<GrainCloud::View> grains;
    float sampleRate = 48000.0f;
    int samplesPerPoint = 96;
    std::int64_t end = 0, grainsAt = 0;
    std::uint32_t flags = 0, frames = 0;

    void add(const LiveScreen::Frame& f) {
        if (f.sampleEnd < end) clear(); // select() or invalidate(): the count began again
        end = f.sampleEnd;
        sampleRate = f.sampleRate > 0.0f ? f.sampleRate : sampleRate;
        samplesPerPoint = juce::jmax(1, f.samplesPerPoint);
        flags = f.flags;
        ++frames;
        points.insert(points.end(), f.points.begin(), f.points.begin() + juce::jlimit(0, LiveScreen::kMaxPoints, f.numPoints));
        while (points.size() > kMaxPoints) points.pop_front();
        const int n = juce::jlimit(0, LiveScreen::kMaxSamples, f.numSamples);
        in.insert(in.end(), f.in.begin(), f.in.begin() + n);
        out.insert(out.end(), f.out.begin(), f.out.begin() + n);
        while (in.size() > kMaxSamples) in.pop_front();
        while (out.size() > kMaxSamples) out.pop_front();
        grains.assign(f.grains.begin(), f.grains.begin() + juce::jlimit(0, static_cast<int>(GrainCloud::kMaxGrains), f.numGrains));
        grainsAt = f.grainsAt;
    }
    void clear() {
        points.clear();
        in.clear();
        out.clear();
        grains.clear();
        end = grainsAt = 0;
    }
    LiveScreen::Point last() const { return points.empty() ? LiveScreen::Point{} : points.back(); }
    double pointsPerSecond() const { return static_cast<double>(sampleRate) / samplesPerPoint; }
};

inline float toDb(float peak) { return juce::Decibels::gainToDecibels(peak, -100.0f); }
inline juce::String dbText(float peak) { return peak < 1.0e-4f ? juce::String("--") : juce::String(juce::roundToInt(toDb(peak))) + " dB"; }

// The screen of an instrument. `read` gives a parameter in its own units; `live` holds what was measured, and `moving` says
// whether that is still true. A screen without sound, or of an effect that is off, shows only what the knobs say.
class Screen : public juce::Component {
public:
    std::function<float(const char*)> read;
    const LiveHistory* live = nullptr;
    bool moving = false, on = false, sectionRuns = true;

    Screen() { setInterceptsMouseClicks(false, false); }
    virtual std::vector<const char*> params() const = 0; // what paint() reads
    virtual double extra() const { return 0.0; }         // anything else it reads
    virtual void newSound() {}                           // frames arrived

    bool shows() const { return moving && on && live != nullptr && !live->points.empty(); }
    float value(const char* id) const { return read ? read(id) : 0.0f; }

    // The words at the top left of a screen: what the effect does now.
    juce::String status() const {
        if (!sectionRuns) return "SECTION OFF";
        if (!on) return live != nullptr && moving && live->last().ringing ? juce::String("OFF, TAIL RINGING") : juce::String("OFF");
        if (!moving || live == nullptr) return "NO SIGNAL";
        const auto p = live->last();
        return "IN " + dbText(p.inPeak) + juce::String::fromUTF8("  \xc2\xb7  OUT ") + dbText(p.outPeak);
    }

protected:
    static void frame(juce::Graphics& g, juce::Rectangle<float> r) {
        drawInsetPanel(g, r, tokens::radii::md, tokens::surface::bgBase, tokens::border::strong, false);
    }
    static void text(juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, juce::Colour c,
                     juce::Justification j = juce::Justification::centredLeft, float size = tokens::typography::size::status,
                     bool mono = true) {
        g.setColour(c);
        g.setFont(mono ? tokens::typography::monoFont(size, true) : tokens::typography::displayFont(size, true, 0.04f));
        g.drawText(s, r, j);
    }
    // The points of the last `count` as columns over `area`, mirrored about its middle. `pick` chooses the peak.
    template <class Pick>
    void envelope(juce::Graphics& g, juce::Rectangle<float> area, std::size_t count, juce::Colour colour, Pick&& pick) const {
        if (live == nullptr || count == 0) return;
        const auto& p = live->points;
        const int columns = juce::jmax(1, static_cast<int>(area.getWidth()));
        const double first = static_cast<double>(p.size()) - static_cast<double>(count);
        g.setColour(colour);
        for (int x = 0; x < columns; ++x) {
            const auto from = static_cast<std::ptrdiff_t>(first + static_cast<double>(x) * static_cast<double>(count) / columns);
            const auto to = static_cast<std::ptrdiff_t>(first + static_cast<double>(x + 1) * static_cast<double>(count) / columns);
            float peak = 0.0f;
            for (auto i = std::max<std::ptrdiff_t>(0, from); i <= to && i < static_cast<std::ptrdiff_t>(p.size()); ++i)
                peak = juce::jmax(peak, pick(p[static_cast<std::size_t>(i)]));
            const float h = juce::jmin(1.0f, std::sqrt(peak)) * area.getHeight() * 0.5f;
            if (h >= 0.5f) g.fillRect(area.getX() + static_cast<float>(x), area.getCentreY() - h, 1.0f, h * 2.0f);
        }
    }
};

// Magnitudes of the last samples, for the screens that show a spectrum. Message thread.
class Spectrum {
public:
    static constexpr int kOrder = 12, kSize = 1 << kOrder;
    // Peaks in dB of `bands` log-spaced bands between lowHz and highHz; false: not enough samples yet.
    bool read(const std::deque<float>& samples, double sampleRate, double lowHz, double highHz, std::vector<float>& bands) {
        if (samples.size() < kSize) return false;
        std::fill(data_.begin(), data_.end(), 0.0f);
        const auto first = samples.size() - kSize;
        for (int i = 0; i < kSize; ++i) {
            const float w = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) / kSize);
            data_[static_cast<std::size_t>(i)] = w * samples[first + static_cast<std::size_t>(i)];
        }
        fft_.performFrequencyOnlyForwardTransform(data_.data());
        const int n = static_cast<int>(bands.size());
        for (int b = 0; b < n; ++b) {
            const double lo = lowHz * std::pow(highHz / lowHz, static_cast<double>(b) / n);
            const double hi = lowHz * std::pow(highHz / lowHz, static_cast<double>(b + 1) / n);
            const int from = juce::jlimit(1, kSize / 2 - 1, static_cast<int>(lo * kSize / sampleRate));
            const int to = juce::jlimit(from, kSize / 2 - 1, static_cast<int>(hi * kSize / sampleRate));
            float peak = 0.0f;
            for (int k = from; k <= to; ++k) peak = juce::jmax(peak, data_[static_cast<std::size_t>(k)]);
            bands[static_cast<std::size_t>(b)] = toDb(peak * 4.0f / kSize); // a full-scale sine reads 0 dB
        }
        return true;
    }

private:
    juce::dsp::FFT fft_{kOrder};
    std::vector<float> data_ = std::vector<float>(2 * kSize, 0.0f);
};

// The lamp in a button of the row: the switch of the effect. Lit: it sounds; crossed: its section is off.
class LampToggle : public juce::Button {
public:
    LampToggle() : juce::Button({}) {
        setClickingTogglesState(true);
        setWantsKeyboardFocus(true);
        setHasFocusOutline(true);
    }
    void setSectionRuns(bool runs) {
        if (std::exchange(runs_, runs) != runs) repaint();
    }
    void paintButton(juce::Graphics& g, bool, bool) override {
        const auto c = getLocalBounds().toFloat().getCentre();
        const auto ring = juce::Rectangle<float>(12.0f, 12.0f).withCentre(c);
        if (runs_ && getToggleState()) {
            drawLedJewel(g, c, 5.5f, true, tokens::accent::neonCyan);
        } else {
            g.setColour(tokens::border::control);
            g.drawEllipse(ring, 1.5f);
            if (!runs_) g.drawLine(c.x - 6.0f, c.y + 6.0f, c.x + 6.0f, c.y - 6.0f, 1.5f);
        }
    }

private:
    bool runs_ = true;
};

// A button of the row: the name of an instrument. It writes nothing.
class DeviceButton : public juce::Button {
public:
    explicit DeviceButton(const juce::String& name) : juce::Button(name) {
        setButtonText(name);
        setWantsKeyboardFocus(true);
        setHasFocusOutline(true);
        addAndMakeVisible(lamp);
    }
    void show(bool open, bool on, bool runs) {
        lamp.setSectionRuns(runs);
        const auto state = juce::String(!runs ? "SEC OFF" : on ? "ON" : "OFF");
        if (open == open_ && state == state_) return;
        open_ = open;
        state_ = state;
        setDescription(state + (open ? ", shown" : ""));
        repaint();
    }
    juce::String stateText() const { return state_; }
    bool isOpen() const noexcept { return open_; }
    void resized() override { lamp.setBounds(2, (getHeight() - 28) / 2, 28, 28); }
    void paintButton(juce::Graphics& g, bool over, bool) override {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(open_ ? cyan(0.14f) : tokens::surface::bgPanelElevated.brighter(over ? 0.08f : 0.0f));
        g.fillRoundedRectangle(r, tokens::radii::md);
        g.setColour(open_ ? tokens::accent::neonCyan : tokens::border::control);
        g.drawRoundedRectangle(r, tokens::radii::md, 1.0f);
        if (open_) {
            g.setColour(tokens::accent::neonCyan);
            g.fillRect(r.withTrimmedTop(r.getHeight() - 3.0f).reduced(2.0f, 0.0f));
        }
        g.setColour(tokens::border::strong);
        g.fillRect(31.0f, 6.0f, 1.0f, r.getHeight() - 12.0f);
        g.setFont(tokens::typography::displayFont(15.0f, true, 0.03f));
        g.setColour(open_ ? tokens::text::primary : tokens::text::secondary);
        g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(37).withTrimmedRight(4), juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(state_.length() > 3 ? 9.0f : 11.0f, true));
        g.setColour(state_ == "ON" ? tokens::accent::neonCyan : tokens::text::secondary);
        g.drawText(state_, getLocalBounds().withTrimmedRight(5), juce::Justification::centredRight);
    }

    LampToggle lamp;

private:
    bool open_ = false;
    juce::String state_;
};

// HOLD, TAP, FREEZE: always in reach, round caps so that they are not taken for the buttons that pick an instrument.
class PlayButton : public juce::Button {
public:
    explicit PlayButton(const juce::String& name) : juce::Button(name) {
        setButtonText(name);
        setWantsKeyboardFocus(true);
        setHasFocusOutline(true);
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        const bool pressed = getToggleState();
        g.setColour(pressed ? cyan(0.14f) : tokens::surface::bgPanelElevated.brighter(over ? 0.08f : 0.0f));
        g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
        g.setColour(pressed ? tokens::accent::neonCyan : tokens::border::control);
        g.drawRoundedRectangle(r, r.getHeight() * 0.5f, 1.0f);
        const auto cap = juce::Rectangle<float>(18.0f, 18.0f).withCentre({r.getX() + 16.0f, r.getCentreY()});
        g.setColour(juce::Colour{0xff07080a});
        g.fillEllipse(cap);
        g.setColour(juce::Colour{down || pressed ? 0xff6b7280 : 0xff9aa2b0});
        g.fillEllipse(cap.reduced(3.5f));
        g.setColour(!isEnabled() ? tokens::text::muted : pressed ? tokens::accent::neonCyanBright : tokens::text::primary);
        g.setFont(tokens::typography::displayFont(15.0f, true, 0.03f));
        g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(29).withTrimmedRight(6), juce::Justification::centredLeft);
    }
};

// One instrument: the rack body, its name and place in the signal path, its switch, the screen and one row of controls.
class Instrument : public juce::Component {
public:
    Instrument(juce::String name, juce::String path, juce::String section) : name_(std::move(name)), path_(std::move(path)), section_(std::move(section)) {
        power.setClickingTogglesState(true);
        power.setWantsKeyboardFocus(true);
        power.setHasFocusOutline(true);
        addAndMakeVisible(power);
        if (section_.isNotEmpty()) { // an effect without a section switch has no such button
            sectionButton.setButtonText("TURN " + section_ + " ON");
            sectionButton.setWantsKeyboardFocus(true);
            sectionButton.setHasFocusOutline(true);
            addChildComponent(sectionButton);
        }
        setBounds(kBoxX, kBoxY, kBoxW, kBoxH);
    }

    juce::TextButton power;         // the editor attaches the parameter
    juce::TextButton sectionButton; // shown while the section is off

    const juce::String& name() const noexcept { return name_; }

    void setScreen(std::unique_ptr<Screen> s) {
        screen_ = std::move(s);
        screen_->setBounds(kScreenX, kScreenY, kScreenW, kScreenH);
        addAndMakeVisible(*screen_);
    }
    Screen* screen() const noexcept { return screen_.get(); }

    // A knob of the editor: caption, knob of `size`, value. `width` is its share of the row.
    void addKnob(juce::Slider& slider, juce::Label& title, juce::Label& value, int width, int size = 64) {
        items_.push_back({&slider, &title, &value, {}, width, size, false});
    }
    // Any other control of `size`, with a caption above it (may be empty).
    void addControl(juce::Component& control, const juce::String& caption, int width, juce::Point<int> size) {
        std::unique_ptr<juce::Label> label;
        if (caption.isNotEmpty()) {
            label = std::make_unique<juce::Label>();
            label->setText(caption, juce::dontSendNotification);
            label->setJustificationType(juce::Justification::centred);
            label->setFont(tokens::typography::displayFont(tokens::typography::size::caption, true, 0.05f));
            label->setColour(juce::Label::textColourId, tokens::text::secondary);
            addAndMakeVisible(*label);
        }
        addAndMakeVisible(control);
        items_.push_back({&control, label.get(), nullptr, std::move(label), width, size.y, true, size.x});
    }

    void layout() {
        int used = 0;
        for (const auto& it : items_) used += it.width;
        const float gap = static_cast<float>(kScreenW - used) / static_cast<float>(items_.size() + 1);
        float x = static_cast<float>(kScreenX) + gap;
        for (auto& it : items_) {
            const int cx = juce::roundToInt(x + static_cast<float>(it.width) * 0.5f);
            if (it.title != nullptr) it.title->setBounds(cx - it.width / 2, 336, it.width, 16);
            if (it.plain) {
                it.control->setBounds(cx - it.controlW / 2, 358 + juce::jmax(0, (80 - it.size) / 2), it.controlW, it.size);
            } else {
                it.control->setBounds(cx - it.size / 2, 356 + (72 - it.size) / 2, it.size, it.size);
                it.value->setBounds(cx - it.width / 2, 430, it.width, 18);
            }
            x += static_cast<float>(it.width) + gap;
        }
        power.setBounds(kBoxW - 17 - 130, 16, 130, 28);
        sectionButton.setBounds(kBoxW - 17 - 130 - 10 - 170, 16, 170, 28);
    }

    void show(bool on, bool runs) {
        if (screen_ != nullptr) {
            screen_->on = on && runs;
            screen_->sectionRuns = runs;
        }
        power.setButtonText(runs ? name_powerText(on) : juce::String(on ? "SAVED ON" : "SAVED OFF"));
        if (on == on_ && runs == runs_ && laid_) return;
        on_ = on;
        runs_ = runs;
        laid_ = true;
        sectionButton.setVisible(!runs);
        repaint();
    }
    juce::String stateText() const { return pedal::stateText(runs_, on_); }
    void setPowerName(const juce::String& s) { powerName_ = s; }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat();
        drawStompboxChassis(g, box, juce::Colour{0xff2e3238}, juce::Colour{0xff14161a}, tokens::radii::chassis, false, true);
        const bool lit = on_ && runs_;
        const auto window = juce::Rectangle<float>(16.0f, 12.0f, 250.0f, 36.0f);
        drawInsetPanel(g, window, tokens::radii::md, tokens::surface::bgBase, lit ? tokens::accent::neonCyan : tokens::border::strong, lit);
        g.setColour(lit ? tokens::accent::neonCyanBright : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(24.0f, true, 0.04f));
        g.drawText(name_, window.reduced(10.0f, 0.0f), juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(12.0f, true));
        g.drawText(stateText(), window.reduced(10.0f, 0.0f), juce::Justification::centredRight);
        const float x = 284.0f;
        g.setColour(tokens::text::onMetal);
        g.setFont(tokens::typography::displayFont(13.0f, true, 0.06f));
        g.drawText(runs_ ? "IN THE SIGNAL PATH" : section_ + " IS OFF, SO " + name_ + " IS OFF TOO", juce::Rectangle<float>(x, 13.0f, 420.0f, 16.0f),
                   juce::Justification::centredLeft);
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(12.0f, true));
        g.drawText(runs_ ? path_ : juce::String("SETTINGS ARE KEPT"), juce::Rectangle<float>(x, 31.0f, 500.0f, 16.0f), juce::Justification::centredLeft);
    }

private:
    juce::String name_powerText(bool on) const { return (powerName_.isEmpty() ? name_ : powerName_) + (on ? " ON" : " OFF"); }
    struct Item {
        juce::Component* control;
        juce::Label* title;
        juce::Label* value;
        std::unique_ptr<juce::Label> own;
        int width, size;
        bool plain;
        int controlW = 0;
    };
    const juce::String name_, path_, section_;
    juce::String powerName_;
    std::unique_ptr<Screen> screen_;
    std::vector<Item> items_;
    bool on_ = false, runs_ = true, laid_ = false;
};

// The page: framed groups of buttons on top, the open instrument below. `open` is state of the window and is not saved.
class StageTab : public juce::Component {
public:
    struct Slot {
        LiveScreen::Device live = LiveScreen::Device::none;
        std::unique_ptr<DeviceButton> button;
        juce::Component* view = nullptr; // an Instrument, or a card that stands in for one
        Instrument* instrument = nullptr;
        std::unique_ptr<Instrument> owned;
    };
    struct Frame { juce::Rectangle<int> box; juce::String caption; };

    std::function<void()> onPick;

    // `prefix` names the buttons of the row: "postFx.delay".
    explicit StageTab(juce::String prefix) : prefix_(std::move(prefix)) {}

    Instrument& add(const juce::String& id, const juce::String& buttonName, const juce::String& title, const juce::String& path,
                    const juce::String& section, LiveScreen::Device live, juce::Rectangle<int> buttonBounds) {
        auto inst = std::make_unique<Instrument>(title, path, section);
        inst->setComponentID(prefix_ + "." + id + ".instrument");
        auto& ref = *inst;
        addSlot(id, buttonName, live, buttonBounds, ref);
        slots_.back().instrument = &ref;
        slots_.back().owned = std::move(inst);
        return ref;
    }
    // A button whose page is a card made elsewhere.
    DeviceButton& addCard(const juce::String& id, const juce::String& buttonName, juce::Component& card, juce::Rectangle<int> buttonBounds) {
        addSlot(id, buttonName, LiveScreen::Device::none, buttonBounds, card);
        return *slots_.back().button;
    }
    void addFrame(juce::Rectangle<int> box, const juce::String& caption) { frames_.push_back({box, caption}); }
    void addArrow(int x) { arrows_.push_back(x); }

    int size() const noexcept { return static_cast<int>(slots_.size()); }
    int open() const noexcept { return open_; }
    Slot& slot(int i) { return slots_[static_cast<std::size_t>(i)]; }
    Instrument& instrument(int i) { return *slot(i).instrument; }

    void pick(int i) {
        if (i < 0 || i >= size() || i == open_) return;
        open_ = i;
        for (int k = 0; k < size(); ++k) slot(k).view->setVisible(k == i);
        history.clear();
        if (onPick) onPick();
        repaint();
    }
    // What the window should capture while this tab is shown.
    LiveScreen::Device liveDevice() const { return slots_.empty() ? LiveScreen::Device::none : slots_[static_cast<std::size_t>(open_)].live; }

    // Frames of the open device; call on every tick while the tab is shown.
    void listen(LiveScreen& screen, std::uint32_t nowMs) {
        const auto device = liveDevice();
        if (device == LiveScreen::Device::none) return;
        const auto before = history.frames;
        screen.read(nowMs, [&](const LiveScreen::Frame& f) {
            if (f.device == device) history.add(f);
        });
        fresh_ = screen.fresh(nowMs);
        if (auto* s = slot(open_).instrument != nullptr ? slot(open_).instrument->screen() : nullptr)
            if (history.frames != before) s->newSound();
    }

    // The buttons and, for the open instrument, the screen; it is painted again only when what it shows changed.
    void refresh(int i, bool on, bool runs) {
        auto& s = slot(i);
        s.button->show(i == open_, on, runs);
        if (s.instrument == nullptr) return;
        s.instrument->show(on, runs);
        auto* screen = s.instrument->screen();
        if (i != open_ || screen == nullptr) return;
        screen->moving = fresh_;
        std::vector<double> key{static_cast<double>(i), screen->on ? 1.0 : 0.0, screen->sectionRuns ? 1.0 : 0.0, fresh_ ? 1.0 : 0.0,
                                fresh_ ? static_cast<double>(history.frames) : 0.0, screen->extra()};
        for (const char* id : screen->params()) key.push_back(static_cast<double>(screen->value(id)));
        if (key == key_) return;
        key_ = std::move(key);
        screen->repaint();
    }

    void paint(juce::Graphics& g) override {
        for (const auto& f : frames_) {
            drawInsetPanel(g, f.box.toFloat(), tokens::radii::md, tokens::surface::bgPanel, tokens::border::strong, false);
            if (f.caption.isNotEmpty()) {
                g.setColour(tokens::text::secondary);
                g.setFont(tokens::typography::displayFont(13.0f, true, 0.05f));
                g.drawText(f.caption, f.box.withTrimmedLeft(8), juce::Justification::centredLeft);
            }
        }
        g.setColour(tokens::text::secondary);
        for (const int x : arrows_) { // the way of the signal
            juce::Path arrow;
            const float fx = static_cast<float>(x), y = static_cast<float>(kRowY + kRowH / 2);
            arrow.startNewSubPath(fx - 2.5f, y - 6.0f);
            arrow.lineTo(fx + 2.5f, y);
            arrow.lineTo(fx - 2.5f, y + 6.0f);
            g.strokePath(arrow, juce::PathStrokeType(1.6f));
        }
        if (slots_.empty() || slot(open_).instrument == nullptr) return;
        for (const int x : {kBoxX - 21, kBoxX + kBoxW}) { // rack ears
            const auto ear = juce::Rectangle<int>(x, kBoxY + 12, 21, kBoxH - 24).toFloat();
            g.setGradientFill({juce::Colour{0xff30343c}, ear.getTopLeft(), juce::Colour{0xff15171b}, ear.getBottomLeft(), false});
            g.fillRoundedRectangle(ear, 3.0f);
            g.setColour(juce::Colour{0xff07080a});
            for (const float y : {0.08f, 0.36f, 0.64f, 0.92f})
                g.fillRoundedRectangle(ear.getCentreX() - 5.0f, ear.getY() + y * ear.getHeight() - 12.0f, 10.0f, 24.0f, 5.0f);
        }
    }

    LiveHistory history;

private:
    void addSlot(const juce::String& id, const juce::String& buttonName, LiveScreen::Device live, juce::Rectangle<int> bounds, juce::Component& view) {
        Slot s;
        s.live = live;
        s.button = std::make_unique<DeviceButton>(buttonName);
        s.button->setComponentID(prefix_ + "." + id);
        s.button->setBounds(bounds);
        const int index = size();
        s.button->onClick = [this, index] { pick(index); };
        s.view = &view;
        addAndMakeVisible(*s.button);
        addChildComponent(view);
        view.setVisible(index == open_);
        slots_.push_back(std::move(s));
    }

    const juce::String prefix_;
    std::vector<Slot> slots_;
    std::vector<Frame> frames_;
    std::vector<int> arrows_;
    std::vector<double> key_;
    int open_ = 0;
    bool fresh_ = false;
};

} // namespace buzzrig::stage
