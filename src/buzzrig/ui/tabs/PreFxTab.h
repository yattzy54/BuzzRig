// PreFxTab — the PRE-FX tab (16-ui-gate, R47, R54, R77): STUDIO GATE, TIGHT (the Chug of the plug-in) and the Compressor, in the
// order they stand in the path. A view: it holds no parameter and calls no processor. The editor makes the controls with a pedal as
// their parent, attaches them, hands them over and tells the tab what each pedal shows.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

#include "buzzrig/ui/HardwareWidgets.h"
#include "buzzrig/ui/ModeSwitch.h"
#include "buzzrig/ui/Pedal.h"

namespace buzzrig {

class PreFxTab : public juce::Component {
public:
    static constexpr int kPedalY = 52, kStudioX = 24, kStudioW = 340, kTightX = 376, kTightW = 340, kCompX = 728, kCompW = 388;
    static constexpr float kMeterDb = 20.0f;

    struct Knob { juce::Slider* slider = nullptr; juce::Label* title = nullptr; juce::Label* value = nullptr; };

    // The caption in the middle of x = cx, the knob of diameter d below it, the number below the knob.
    static void place(const Knob& k, int cx, int y, int d, int width) {
        if (k.slider == nullptr) return; // the pedal gets its size before the editor hands over the knobs
        k.title->setBounds(cx - width / 2, y, width, 16);
        k.slider->setBounds(cx - d / 2, y + 17, d, d);
        k.value->setBounds(cx - width / 2, y + 18 + d, width, 16);
    }
    static void setShown(const Knob& k, bool on) {
        k.title->setVisible(on);
        k.slider->setVisible(on);
        k.value->setVisible(on);
    }

    // Name window, caption over each mode switch and name plate: what the three pedals have in common.
    class Body : public juce::Component {
    public:
        void showState(const juce::String& text, bool isLit) {
            if (text == state && isLit == lit) return;
            state = text;
            lit = isLit;
            setDescription(text);
            repaint();
        }
        const juce::String& stateShown() const noexcept { return state; }
        bool isLit() const noexcept { return lit; }

    protected:
        void paintFrame(juce::Graphics& g, const juce::String& name, const juce::String& family) {
            const auto box = getLocalBounds().toFloat();
            pedal::body(g, box, {juce::Colour{0xff2e3238}, juce::Colour{0xff14161a}, tokens::accent::neonCyan});
            const juce::Rectangle<float> window{17.0f, 17.0f, box.getWidth() - 34.0f, 44.0f};
            drawInsetPanel(g, window, tokens::radii::md, tokens::surface::bgBase,
                           lit ? tokens::accent::neonCyan : tokens::border::strong, false);
            g.setColour(lit ? tokens::accent::neonCyanBright : tokens::text::secondary);
            g.setFont(tokens::typography::displayFont(24.0f, true, 0.05f));
            g.drawText(name, window.reduced(12.0f, 0.0f), juce::Justification::centredLeft);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            g.drawText(state, window.reduced(12.0f, 0.0f), juce::Justification::centredRight);
            pedal::plate(g, box, name, family, lit);
        }
        static void caption(juce::Graphics& g, const juce::Component& c, const juce::String& text) {
            if (!c.isVisible()) return;
            g.setColour(tokens::text::secondary);
            g.setFont(tokens::typography::displayFont(tokens::typography::size::caption, true, 0.08f));
            g.drawText(text, c.getX(), c.getY() - 17, juce::jmax(c.getWidth(), 80), 14, juce::Justification::centredLeft);
        }
        void placeSwitches(std::initializer_list<ModeSwitch*> switches, int y) {
            int total = -24;
            for (auto* s : switches) total += s->idealSize().x + 24;
            int x = (getWidth() - total) / 2;
            for (auto* s : switches) {
                s->setBounds(x, y, s->idealSize().x, s->idealSize().y);
                x += s->getWidth() + 24;
            }
        }

        juce::String state;
        bool lit = false;
    };

    // STUDIO GATE: mode, what it listens to, five knobs, BYPASS, the gate and the Key in words, footswitch.
    class Studio : public Body {
    public:
        ModeSwitch mode{"MODE", {"GATE", "EXPANDER"}}, listen{"LISTEN", {"DI", "KEY"}};
        LampButton bypass{"BYPASS"};
        KeyStatusIndicator key;
        std::array<Knob, 5> knobs{}; // threshold, release, hold, range, detector filter
        juce::Button* foot = nullptr;

        Studio() {
            setTitle("Studio Gate");
            for (juce::Component* c : std::initializer_list<juce::Component*>{&mode, &listen, &bypass, &key}) addAndMakeVisible(c);
        }
        // gate: what the detector does, "" when the Studio Gate is not the gate that works.
        void showGate(const juce::String& word) {
            if (word == gate_) return;
            gate_ = word;
            repaint(kStrip);
        }
        const juce::String& gateShown() const noexcept { return gate_; }

        void resized() override {
            placeSwitches({&mode, &listen}, 90);
            const int cell = (getWidth() - 28) / 3;
            for (int i = 0; i < 3; ++i) place(knobs[static_cast<size_t>(i)], 14 + cell * i + cell / 2, 128, 58, cell);
            for (int i = 3; i < 5; ++i) place(knobs[static_cast<size_t>(i)], 14 + cell * (i - 3) + cell / 2, 224, 54, cell);
            bypass.setBounds(14 + cell * 2 + (cell - 96) / 2, 248, 96, 28);
            key.setBounds(getWidth() - 147, kStrip.getY() + 2, 124, kStrip.getHeight() - 4);
            if (foot != nullptr) foot->setBounds(pedal::footswitch(getLocalBounds()));
        }
        void paint(juce::Graphics& g) override {
            paintFrame(g, "STUDIO GATE", "GLOBAL");
            caption(g, mode, "MODE");
            caption(g, listen, "LISTEN");
            drawInsetPanel(g, kStrip.withWidth(getWidth() - 34).toFloat(), tokens::radii::md, tokens::surface::bgBase,
                           key.getStatus() == KeyStatus::KeySilent && lit ? tokens::status::warning : tokens::border::strong, false);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            g.setColour(gate_ == "OPEN" ? tokens::accent::neonCyan : tokens::text::primary);
            g.drawText(gate_.isEmpty() ? juce::String::fromUTF8("\xe2\x80\x94") : gate_, kStrip.withTrimmedLeft(10).withWidth(70),
                       juce::Justification::centredLeft);
            g.setColour(tokens::text::secondary);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
            g.drawText("AFTER AMP", 100, kStrip.getY(), 80, kStrip.getHeight(), juce::Justification::centredLeft);
        }

    private:
        inline static const juce::Rectangle<int> kStrip{17, 312, 306, 28};
        juce::String gate_;
    };

    // TIGHT: the Legacy engine has one knob and no switch; the Advanced one its own knobs, the band and a footswitch.
    class Tight : public Body {
    public:
        ModeSwitch engine{"ENGINE", {"LEGACY", "ADVANCED"}}, band{"BAND", {"TIGHT", "WIDE"}};
        Knob amount, advAmount, trim, lowCut, focus;
        juce::Button* foot = nullptr;

        Tight() {
            setTitle("Tight");
            addAndMakeVisible(engine);
            addChildComponent(band);
        }
        void show(bool advanced, bool amountAtZero, int latency) {
            if (laid_ && advanced == advanced_ && amountAtZero == zero_ && latency == latency_) return;
            const bool moved = !laid_ || advanced != advanced_;
            laid_ = true;
            advanced_ = advanced;
            zero_ = amountAtZero;
            latency_ = latency;
            if (moved) resized();
            repaint();
        }
        // The halo of the Legacy knob when it works on a palm mute (kept for compatibility).
        void showActivity(float a) {
            const float shown = a > 0.04f ? juce::jmin(1.0f, a) : 0.0f;
            if (std::abs(shown - activity_) < 0.02f) return;
            activity_ = shown;
            if (amount.slider != nullptr) repaint(amount.slider->getBounds().expanded(40));
        }
        // 04-chug-meter: positive gain reduction (dB >= 0) of the active engine (Legacy Low GR or Advanced Focus GR).
        // Advanced is always shown independently of Legacy Amount.
        void showMeter(float reductionDb, bool advancedEngine) {
            const float cleanDb = (reductionDb >= 0.005f && std::isfinite(reductionDb)) ? reductionDb : 0.0f;
            if (std::abs(cleanDb - meterDb_) < 0.05f && meterAdv_ == advancedEngine) return;
            meterDb_ = cleanDb;
            meterAdv_ = advancedEngine;
            repaint();
        }

        void resized() override {
            if (amount.slider == nullptr || foot == nullptr) return;
            const int w = getWidth();
            setShown(amount, !advanced_);
            for (const auto* k : {&advAmount, &trim, &lowCut, &focus}) setShown(*k, advanced_);
            band.setVisible(advanced_);
            foot->setVisible(advanced_);
            if (advanced_) {
                placeSwitches({&engine, &band}, 90);
                const int top = (w - 60) / 2;
                place(advAmount, 30 + top / 2, 130, 74, top);
                place(trim, 30 + top + top / 2, 130, 74, top);
                const int cell = (w - 60) / 2, x = 30;
                const Knob* low[] = {&lowCut, &focus};
                for (int i = 0; i < 2; ++i) place(*low[i], x + cell * i + cell / 2, 241, 58, cell);
            } else {
                placeSwitches({&engine}, 90);
                place(amount, w / 2, 136, 150, 120);
            }
            foot->setBounds(pedal::footswitch(getLocalBounds()));
        }
        void paint(juce::Graphics& g) override {
            paintFrame(g, "TIGHT", "GLOBAL");
            caption(g, engine, "ENGINE");
            caption(g, band, "BAND");
            if (!advanced_) {
                if ((activity_ > 0.0f || meterDb_ > 0.0f) && !zero_ && amount.slider != nullptr)
                    finish::halo(g, amount.slider->getBounds().toFloat().getCentre(),
                                 80.0f + 24.0f * juce::jmax(activity_, juce::jlimit(0.0f, 1.0f, meterDb_ / 12.0f)),
                                 tokens::accent::neonCyan);
                g.setColour(tokens::text::primary);
                g.setFont(tokens::typography::displayFont(17.0f, true, 0.05f));
                g.drawText(zero_ ? "TURN UP TO ENGAGE" : "0% = OFF", 17, 344, getWidth() - 34, 18, juce::Justification::centred);
                g.setColour(meterDb_ > 0.0f ? tokens::accent::neonCyan : tokens::text::secondary);
                g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
                const juce::String grText = meterDb_ > 0.0f
                    ? ("LEGACY LOW GR: -" + juce::String(meterDb_, 1) + " dB")
                    : "LEGACY LOW GR: 0.0 dB";
                g.drawText(grText, 17, 366, getWidth() - 34, 16, juce::Justification::centred);
                g.setColour(tokens::text::secondary);
                g.drawText("LEGACY HAS NO SWITCH", 17, 384, getWidth() - 34, 16, juce::Justification::centred);
            } else { // what the plug-in reports to the host + Advanced Focus GR (independent of Legacy Amount)
                g.setColour(tokens::text::secondary);
                g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
                g.drawText("PDC", 17, 360, 100, 16, juce::Justification::centredLeft);
                g.drawText(juce::String(latency_) + " SMP", 17, 378, 100, 16, juce::Justification::centredLeft);

                const float db = meterAdv_ ? meterDb_ : 0.0f;
                const juce::String grText = db > 0.0f
                    ? ("ADV FOCUS GR: -" + juce::String(db, 1) + " dB")
                    : "ADV FOCUS GR: 0.0 dB";
                g.setColour(db > 0.0f ? tokens::accent::neonCyan : tokens::text::secondary);
                g.drawText(grText, 17, 318, getWidth() - 34, 16, juce::Justification::centred);
                const auto bar = juce::Rectangle<float>(34.0f, 338.0f, static_cast<float>(getWidth() - 68), 5.0f);
                g.setColour(tokens::text::secondary.withAlpha(0.22f));
                g.fillRoundedRectangle(bar, 2.5f);
                if (db > 0.0f) {
                    const float frac = juce::jlimit(0.0f, 1.0f, db / 18.0f);
                    g.setColour(tokens::accent::neonCyan);
                    g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * frac), 2.5f);
                }
            }
        }

    private:
        bool advanced_ = false, zero_ = false, laid_ = false, meterAdv_ = false;
        int latency_ = 0;
        float activity_ = 0.0f, meterDb_ = 0.0f;
    };

    // COMPRESSOR: the gain reduction and INPUT OVER, six knobs, VCA / Opt, footswitch.
    class Comp : public Body {
    public:
        ModeSwitch mode{"MODE", {"VCA", "OPT"}};
        std::array<Knob, 6> knobs{}; // threshold, ratio, mix, attack, release, makeup
        juce::Button* foot = nullptr;

        Comp() {
            setTitle("Compressor");
            addAndMakeVisible(mode);
        }
        void showMeter(float db, bool over) {
            if (db == db_ && over == over_) return;
            db_ = db;
            over_ = over;
            repaint(kMeter);
        }
        void showSaved(bool sectionRuns, bool on) {
            if (sectionRuns == runs_ && on == savedOn_) return;
            runs_ = sectionRuns;
            savedOn_ = on;
            repaint();
        }
        void resized() override {
            const int cell = (getWidth() - 34) / 3;
            for (int i = 0; i < 6; ++i)
                place(knobs[static_cast<size_t>(i)], 17 + cell * (i % 3) + cell / 2, i < 3 ? 130 : 232, 64, cell);
            mode.setBounds(30, 354, mode.idealSize().x, mode.idealSize().y);
            if (foot != nullptr) foot->setBounds(pedal::footswitch(getLocalBounds()));
        }
        void paint(juce::Graphics& g) override {
            paintFrame(g, "COMPRESSOR", runs_ ? "PRE-FX" : "PRE-FX OFF");
            caption(g, mode, "MODE");
            const float iw = static_cast<float>(getWidth()) - 34.0f;
            const juce::Rectangle<float> bar{17.0f, 89.0f, iw - 60.0f, 12.0f};
            g.setColour(tokens::text::secondary);
            g.setFont(tokens::typography::displayFont(tokens::typography::size::caption, true, 0.08f));
            g.drawText("GAIN REDUCTION", 17, 70, 130, 16, juce::Justification::centredLeft);
            g.setColour(tokens::text::primary);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
            g.drawText(juce::String(db_, 1) + " dB", juce::Rectangle<float>(bar.getRight() - 90.0f, 70.0f, 90.0f, 16.0f),
                       juce::Justification::centredRight);
            drawInsetPanel(g, bar, 2.0f, tokens::surface::bgBase, tokens::border::subtle, false);
            const auto track = bar.reduced(2.0f);
            g.setColour(tokens::accent::neonCyan);
            g.fillRect(track.withWidth(track.getWidth() * juce::jmin(db_, kMeterDb) / kMeterDb));
            g.setColour(tokens::text::muted);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
            for (int mark : {0, 3, 6, 10, 15, 20}) {
                const float x = track.getX() + track.getWidth() * static_cast<float>(mark) / kMeterDb;
                g.drawVerticalLine(juce::roundToInt(juce::jmin(x, track.getRight() - 1.0f)), bar.getBottom() + 1.0f, bar.getBottom() + 4.0f);
                g.drawText(juce::String(mark), juce::Rectangle<float>(x - 12.0f, bar.getBottom() + 4.0f, 24.0f, 14.0f),
                           juce::Justification::centred);
            }
            const float right = static_cast<float>(getWidth());
            drawLedJewel(g, {right - 40.0f, 95.0f}, 5.0f, over_, tokens::status::clipRed);
            g.setColour(tokens::text::muted);
            g.drawText("OVER", juce::Rectangle<float>(right - 65.0f, 105.0f, 50.0f, 16.0f), juce::Justification::centred);
            if (!runs_) {
                g.setColour(tokens::text::secondary);
                g.setFont(tokens::typography::monoFont(tokens::typography::size::value, true));
                g.drawText(savedOn_ ? "SAVED ON" : "SAVED OFF", getWidth() - 110, 362, 88, 16, juce::Justification::centredRight);
            }
        }

    private:
        inline static const juce::Rectangle<int> kMeter{14, 68, 374, 56};
        float db_ = 0.0f;
        bool over_ = false, runs_ = true, savedOn_ = false;
    };

    // The one Trance Gate card goes to CREATIVE with 16-ui-post; until then this button shows it in place of the pedals.
    static constexpr const char* kTranceButton = "toTrance";

    Studio studio;
    Tight tight;
    Comp comp;
    juce::TextButton trance;

    std::function<void()> onTrance;

    PreFxTab() {
        setInterceptsMouseClicks(false, true); // the Trance Gate card of the editor lies beneath
        for (juce::Component* c : std::initializer_list<juce::Component*>{&studio, &tight, &comp, &trance}) addAndMakeVisible(c);
        trance.setComponentID(kTranceButton);
        trance.setHasFocusOutline(true);
        trance.onClick = [this] { if (onTrance) onTrance(); };
        studio.setBounds(kStudioX, kPedalY, kStudioW, pedal::kHeight);
        tight.setBounds(kTightX, kPedalY, kTightW, pedal::kHeight);
        comp.setBounds(kCompX, kPedalY, kCompW, pedal::kHeight);
    }

    void show(bool sectionRuns, bool tranceOn, bool tranceShown) {
        const juce::String words = sectionRuns ? (tranceOn ? "ON" : "OFF") : (tranceOn ? "SAVED ON" : "OFF");
        trance.setButtonText(tranceShown ? juce::String("BACK TO THE PEDALS") : "TRANCE GATE " + words + juce::String::fromUTF8(" \xc2\xb7 OPEN CREATIVE"));
        for (juce::Component* c : std::initializer_list<juce::Component*>{&studio, &tight, &comp}) c->setVisible(!tranceShown);
        if (laid_ && sectionRuns == sectionRuns_) return;
        laid_ = true;
        sectionRuns_ = sectionRuns;
        repaint(kWords);
    }

    void resized() override { trance.setBounds(856, 13, 260, 28); }

    void paint(juce::Graphics& g) override {
        g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
        g.setColour(tokens::text::primary);
        g.drawText(sectionRuns_ ? "PRE-FX SWITCHES TWO: COMPRESSOR HERE" : "PRE-FX OFF: COMPRESSOR AND TRANCE GATE ARE OFF, SETTINGS KEPT",
                   kWords.withHeight(16), juce::Justification::centredLeft);
        g.setColour(tokens::text::secondary);
        g.drawText(sectionRuns_ ? "AND TRANCE GATE. STUDIO GATE AND TIGHT ARE GLOBAL" : "STUDIO GATE AND TIGHT ARE GLOBAL AND KEEP WORKING",
                   kWords.withTrimmedTop(17), juce::Justification::centredLeft);
    }

private:
    inline static const juce::Rectangle<int> kWords{260, 10, 580, 33};
    bool sectionRuns_ = true, laid_ = false;
};

} // namespace buzzrig
