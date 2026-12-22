// EffectCard — one module card described by data (16-ui-shell): title window with a state text, chassis, controls and an
// optional footswitch plate. A view: it holds no parameters. A connecting task takes the same controls with control(id)
// and attaches them.
//
// NotConnected: every control is disabled and greyed, the card takes no mouse, wheel or keyboard input and says so.
// Nothing here registers for MIDI Learn; the editor does that when it attaches a parameter.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <memory>
#include <vector>

#include "buzzrig/ui/BuzzRigLookAndFeel.h"
#include "buzzrig/ui/IntegrationWidgets.h"

namespace buzzrig {

class EffectCard : public juce::Component {
public:
    enum class State { Working, Off, NotConnected };
    // Knob: rotary with a title. Choice: combo with a title (options). Button: text button with the label as its text.
    // Footswitch: stomp switch. Steps: a row of `steps` indicators with a title. Label: caption of a control group.
    enum class Kind { Knob, Choice, Button, Footswitch, Steps, Label };

    struct Control {
        juce::String id;                 // unique inside the card
        Kind kind = Kind::Knob;
        juce::String label;
        juce::Rectangle<int> bounds;     // of the control itself, relative to the card box; a title goes 16 px above
        juce::StringArray options {};    // Choice
        int steps = 0;                   // Steps
    };
    struct Spec {
        juce::String id;                 // component ID of the card
        juce::String title;
        juce::String plate;              // small text of the footswitch plate; empty: no plate
        std::vector<Control> controls {};
    };

    static constexpr int kMargin = 12;      // room for the shadow around the box
    static constexpr int kContentTop = 112; // first free line for control titles, below the title window and the caption
    static constexpr int kPlateZone = 44;   // kept free at the bottom of the box
    static constexpr const char* kCaption = "NOT CONNECTED YET";

    explicit EffectCard(Spec spec) : spec_(std::move(spec)) {
        setComponentID(spec_.id);
        setTitle(spec_.title);
        for (const auto& c : spec_.controls) add(c);
        setState(State::NotConnected);
    }

    const Spec& spec() const noexcept { return spec_; }
    State getState() const noexcept { return state_; }
    juce::String stateText() const {
        return state_ == State::Working ? "ON" : state_ == State::Off ? "OFF" : "NOT CONNECTED";
    }
    // The card without its shadow margin, in the parent's coordinates.
    void setBox(juce::Rectangle<int> box) { setBounds(box.expanded(kMargin)); }
    juce::Rectangle<int> getBox() const { return getBounds().reduced(kMargin); }

    // The component made for one entry of the spec (nullptr: unknown id). RigSlider, ComboBox, TextButton or Label;
    // for Steps a plain component.
    juce::Component* control(const juce::String& id) const {
        for (const auto& p : parts_)
            if (p.id == id) return p.main.get();
        return nullptr;
    }

    void setState(State s) {
        state_ = s;
        const bool live = s != State::NotConnected;
        setEnabled(live);
        setInterceptsMouseClicks(false, live);
        for (auto& p : parts_) {
            p.main->setWantsKeyboardFocus(live && p.takesKeys);
            p.main->setAlpha(live ? 1.0f : kGhost);
            if (p.title) p.title->setAlpha(live ? 1.0f : kGhost);
        }
        repaint();
    }

    void resized() override {
        for (size_t i = 0; i < parts_.size(); ++i) {
            const auto b = spec_.controls[i].bounds.translated(kMargin, kMargin);
            parts_[i].main->setBounds(b);
            if (parts_[i].title) parts_[i].title->setBounds(b.getX() - 14, b.getY() - 16, b.getWidth() + 28, 14);
        }
    }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat().reduced(static_cast<float>(kMargin));
        const bool live = state_ != State::NotConnected;
        const bool on = state_ == State::Working;
        drawStompboxChassis(g, box, juce::Colour{live ? 0xff2b2f35u : 0xff1d2025u},
                            juce::Colour{live ? 0xff14161au : 0xff101114u}, 10.0f, false, live);

        const auto win = box.reduced(17.0f, 0.0f).withHeight(52.0f).translated(0.0f, 16.0f);
        drawInsetPanel(g, win, 4.0f, tokens::surface::bgBase,
                       on ? tokens::accent::neonCyan : tokens::border::strong, false);
        g.setColour(on ? tokens::accent::neonCyanBright : live ? tokens::text::secondary : tokens::text::muted);
        g.setFont(tokens::typography::displayFont(24.0f, true, 0.05f));
        g.drawText(spec_.title, win.reduced(12.0f, 0.0f), juce::Justification::centredLeft);
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.drawText(stateText(), win.reduced(12.0f, 0.0f), juce::Justification::centredRight);

        if (!live) {
            // dashed inner frame and the caption: must not read as a switched-off but working pedal
            juce::Path frame, dashed;
            frame.addRoundedRectangle(box.reduced(9.0f), 6.0f);
            const float dashes[] = {6.0f, 5.0f};
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, frame, dashes, 2);
            g.setColour(kWarning().withAlpha(0.55f));
            g.fillPath(dashed);

            const bool bare = spec_.controls.empty();
            const auto caption = bare ? box.withSizeKeepingCentre(box.getWidth() - 48.0f, 56.0f)
                                      : box.reduced(24.0f, 0.0f).withHeight(20.0f).translated(0.0f, 74.0f);
            g.setColour(kWarning());
            g.setFont(tokens::typography::displayFont(bare ? 20.0f : 14.0f, true, tokens::typography::labelTracking));
            g.drawText(kCaption, bare ? caption.withHeight(28.0f) : caption, juce::Justification::centred);
            if (bare) {
                g.setColour(tokens::text::muted);
                g.setFont(tokens::typography::monoFont(10.0f, true));
                g.drawText("It does not process audio.", caption.withTrimmedTop(34.0f), juce::Justification::centred);
            }
        }

        if (spec_.plate.isNotEmpty())
            drawIndustrialNameplate(g, {box.getX() + 28.0f, box.getBottom() - 34.0f, box.getWidth() - 56.0f, 22.0f},
                                    spec_.title, on, spec_.plate);
    }

private:
    static constexpr float kGhost = 0.55f; // greyed but readable: the control groups of the module
    static juce::Colour kWarning() { return juce::Colour{0xffffb84d}; }

    // Disabled JUCE sliders and combos still follow key presses; a card that is not connected must not move.
    struct Knob : RigSlider {
        bool keyPressed(const juce::KeyPress& k) override { return isEnabled() && RigSlider::keyPressed(k); }
    };
    struct Choice : juce::ComboBox {
        bool keyPressed(const juce::KeyPress& k) override { return isEnabled() && juce::ComboBox::keyPressed(k); }
    };
    struct Steps : juce::Component {
        explicit Steps(int n) : count(n) { setInterceptsMouseClicks(false, false); }
        void paint(juce::Graphics& g) override {
            const float w = static_cast<float>(getWidth()) / static_cast<float>(juce::jmax(1, count));
            for (int i = 0; i < count; ++i)
                drawInsetPanel(g, {w * static_cast<float>(i) + 1.0f, 0.0f, w - 2.0f, static_cast<float>(getHeight())}, 2.0f);
        }
        const int count;
    };
    struct Part {
        juce::String id;
        std::unique_ptr<juce::Component> main;
        std::unique_ptr<juce::Label> title;
        bool takesKeys = false;
    };

    std::unique_ptr<juce::Label> makeText(const juce::String& text) {
        auto l = std::make_unique<juce::Label>();
        l->setText(text, juce::dontSendNotification);
        l->setJustificationType(juce::Justification::centred);
        l->setFont(tokens::typography::displayFont(10.0f, true, tokens::typography::labelTracking));
        l->setColour(juce::Label::textColourId, tokens::text::secondary);
        l->setInterceptsMouseClicks(false, false);
        return l;
    }

    void add(const Control& c) {
        Part p;
        p.id = c.id;
        bool titled = false;
        switch (c.kind) {
            case Kind::Knob: {
                auto s = std::make_unique<Knob>();
                s->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                s->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                s->getProperties().set("knobStyle", "apiStepped");
                s->setValue(5.0, juce::dontSendNotification); // pointer at noon until an attachment sets the range
                p.main = std::move(s);
                p.takesKeys = titled = true;
                break;
            }
            case Kind::Choice: {
                auto box = std::make_unique<Choice>();
                box->addItemList(c.options, 1);
                box->setSelectedId(1, juce::dontSendNotification);
                p.main = std::move(box);
                p.takesKeys = titled = true;
                break;
            }
            case Kind::Button:
            case Kind::Footswitch: {
                auto b = std::make_unique<juce::TextButton>(c.kind == Kind::Button ? c.label : juce::String());
                b->setClickingTogglesState(true);
                if (c.kind == Kind::Footswitch) b->getProperties().set("btnStyle", "footswitch");
                p.main = std::move(b);
                p.takesKeys = true;
                break;
            }
            case Kind::Steps:
                p.main = std::make_unique<Steps>(c.steps);
                titled = true;
                break;
            case Kind::Label:
                p.main = makeText(c.label);
                break;
        }
        p.main->setComponentID(spec_.id + "." + c.id);
        p.main->setTitle(spec_.title + " " + c.label);
        p.main->setHasFocusOutline(p.takesKeys);
        addAndMakeVisible(*p.main);
        if (titled && c.label.isNotEmpty()) {
            p.title = makeText(c.label);
            addAndMakeVisible(*p.title);
        }
        parts_.push_back(std::move(p));
    }

    const Spec spec_;
    State state_ = State::NotConnected;
    std::vector<Part> parts_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectCard)
};

} // namespace buzzrig
