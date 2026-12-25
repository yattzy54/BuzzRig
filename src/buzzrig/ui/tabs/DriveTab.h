// DriveTab — the DRIVE tab (16-ui-drive, R49 and R99): the five pedals in the order they play, any of them together. A view:
// the editor makes the knobs, footswitches and mode switches, attaches them, puts them on a body with adopt() and tells the
// tab which pedals run.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

#include "buzzrig/ui/Pedal.h"

namespace buzzrig {

class DriveTab : public juce::Component {
public:
    enum Which : int { Grit = 0, Od, Dirt, Fuzz, Saw, kPedals };
    static constexpr int kTop = 52;

    static juce::Rectangle<int> box(int pedal) {
        static constexpr int kX[kPedals] = {24, 220, 392, 564, 756}, kW[kPedals] = {186, 162, 162, 182, 182};
        return {kX[pedal], kTop, kW[pedal], pedal::kHeight};
    }

    class Body : public juce::Component {
    public:
        struct Knob { juce::Slider* slider; juce::Label* title; juce::Label* value; juce::Point<int> at; int size; };

        void set(const char* n, const char* f, tokens::chassis::Paint p, bool patina) {
            name_ = n;
            family_ = f;
            paint_ = p;
            lit_ = p.ink;
            patina_ = patina;
            setTitle(name_);
        }
        // `at`: the middle of the knob's top edge, from the top left corner of the pedal.
        void adopt(juce::Slider& s, juce::Label& title, juce::Label& value, juce::Point<int> at, int size) {
            knobs_.push_back({&s, &title, &value, at, size});
        }
        // A mode switch or a saturation button, centred at this height.
        void adopt(juce::Component& c, int y, juce::Point<int> size) { rows_.push_back({&c, y, size}); }
        void adopt(juce::Button& footswitch) { foot_ = &footswitch; }

        void show(bool on, bool sectionRuns) {
            if (on == on_ && sectionRuns == runs_) return;
            on_ = on;
            runs_ = sectionRuns;
            repaint();
        }
        bool isLit() const { return on_ && runs_; }
        void lightWindow(juce::Colour ink) { lit_ = ink; } // a name window lit in another ink than the stripe
        // BOOST: words of its own in the name window, and two lines above it that say what it comes to.
        void say(const juce::String& state, const juce::String& first, const juce::String& second) {
            if (state == state_ && first == lines_[0] && second == lines_[1]) return;
            state_ = state;
            lines_ = {first, second};
            repaint();
        }
        const juce::String& line(int i) const { return lines_[static_cast<size_t>(i)]; }

        void resized() override {
            for (const auto& k : knobs_) {
                k.title->setBounds(k.at.x - 42, k.at.y - 17, 84, 16);
                k.slider->setBounds(k.at.x - k.size / 2, k.at.y, k.size, k.size);
                k.value->setBounds(k.at.x - 42, k.at.y + k.size + 1, 84, 17);
            }
            for (const auto& r : rows_) r.c->setBounds((getWidth() - r.size.x) / 2, r.y, r.size.x, r.size.y);
            if (foot_ != nullptr) foot_->setBounds(pedal::footswitch(getLocalBounds()));
        }

        void paint(juce::Graphics& g) override {
            const auto b = getLocalBounds().toFloat();
            pedal::body(g, b, paint_);
            if (patina_) {
                juce::Graphics::ScopedSaveState state(g);
                juce::Path clip;
                clip.addRoundedRectangle(b.reduced(4.0f), tokens::radii::chassis - 3.0f);
                g.reduceClipRegion(clip);
                drawRustPatina(g, b.reduced(4.0f).withTrimmedTop(10.0f), 0x7A2F11u);
            }
            g.setColour(paint_.ink.withAlpha(isLit() ? 1.0f : 0.6f));
            g.fillRect(b.reduced(30.0f, 0.0f).withHeight(3.0f).translated(0.0f, 9.0f));
            g.setColour(tokens::text::primary);
            g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
            for (int i = 0; i < 2; ++i)
                g.drawText(lines_[static_cast<size_t>(i)], juce::Rectangle<float>(6.0f, 209.0f + 18.0f * static_cast<float>(i), b.getWidth() - 12.0f, 16.0f),
                           juce::Justification::centred, false);
            pedal::nameWindow(g, {17.0f, 252.0f, b.getWidth() - 34.0f, 62.0f}, name_,
                              state_.isNotEmpty() ? state_ : juce::String(pedal::stateText(runs_, on_)), lit_, isLit());
            if (!runs_) pedal::savedState(g, getLocalBounds(), on_);
            pedal::plate(g, b, name_, family_, isLit());
        }

    private:
        struct Row { juce::Component* c; int y; juce::Point<int> size; };
        juce::String name_, family_, state_;
        std::array<juce::String, 2> lines_;
        tokens::chassis::Paint paint_;
        juce::Colour lit_;
        std::vector<Knob> knobs_;
        std::vector<Row> rows_;
        juce::Button* foot_ = nullptr;
        bool patina_ = false, on_ = false, runs_ = true;
    };

    DriveTab() {
        namespace c = tokens::chassis;
        bodies_[Grit].set("GRIT", "BOOST", c::grit, false);
        bodies_[Od].set("OD", "DRIVE", c::od, false);
        bodies_[Dirt].set("DIRT", "DIST", c::dirt, true);
        bodies_[Fuzz].set("FUZZ", "FUZZ", c::fuzz, false);
        bodies_[Saw].set("SAW", "SAW", c::saw, false);
        for (int p = 0; p < kPedals; ++p) {
            addAndMakeVisible(bodies_[static_cast<size_t>(p)]);
            bodies_[static_cast<size_t>(p)].setBounds(box(p));
        }
        boost_.set("BOOST", "SOLO", c::boost, false);
        boost_.lightWindow(tokens::accent::neonCyan);
        addAndMakeVisible(boost_);
        boost_.setBounds(948, kTop, 168, pedal::kHeight);
    }

    Body& body(int pedal) { return bodies_[static_cast<size_t>(pedal)]; }
    // BOOST stands after the five: it is global, DRIVE does not switch it (R69).
    Body& boost() { return boost_; }

    void paint(juce::Graphics& g) override {
        g.setColour(tokens::text::primary);
        g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
        g.drawText(juce::String::fromUTF8("GRIT \xe2\x86\x92 OD \xe2\x86\x92 DIRT \xe2\x86\x92 FUZZ \xe2\x86\x92 SAW. ANY PEDALS PLAY TOGETHER"),
                   24, 14, 860, 26, juce::Justification::centredLeft);
    }

private:
    std::array<Body, kPedals> bodies_;
    Body boost_;
};

} // namespace buzzrig
