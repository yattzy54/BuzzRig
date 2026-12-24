// EffectCard — one module card described by data (16-ui-shell): title window with a state text, chassis, controls and an
// optional footswitch plate. A view: it holds no parameters. A connecting task takes the same controls with control(id)
// and attaches them.
//
// NotConnected: every control is disabled and greyed (colourless: the accents of the look and feel are filtered out on
// these components only), the card takes no mouse, wheel or keyboard input and says so.
// Nothing here registers for MIDI Learn; the editor does that when it attaches a parameter.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "buzzrig/ui/BuzzRigLookAndFeel.h"
#include "buzzrig/ui/IntegrationWidgets.h"

namespace buzzrig {

class EffectCard : public juce::Component {
public:
    enum class State { Working, Off, NotConnected };
    // Knob: rotary with a title. Choice: combo with a title (options). Button: text button with the label as its text.
    // Footswitch: stomp switch. Steps: a row of `steps` indicators with a title. Label: caption of a control group.
    // Switch: all options side by side (Segments). Number: a whole number typed or stepped with -/+. Readout: a display
    // made by `make`, filled by whoever connects the module.
    enum class Kind { Knob, Choice, Button, Footswitch, Steps, Label, Switch, Number, Readout };

    // Range and value of a Knob or Number; value alone is the initial item of a Choice or Switch and the state of a Button.
    // max <= min: no range (the pointer stands at noon and a knob has no value box).
    struct Range {
        double min = 0.0, max = 0.0, value = 0.0, interval = 0.0, skew = 1.0;
        juce::String unit {};
    };

    // One control for a parameter with a few options. Attach with a ParameterAttachment: setSelectedIndex / onChange.
    class Segments : public juce::Component, public juce::SettableTooltipClient {
    public:
        std::function<void(int)> onChange; // user input only

        Segments(const juce::String& id, const juce::StringArray& items) : items_(items) {
            for (int i = 0; i < items.size(); ++i) {
                auto b = std::make_unique<juce::TextButton>(items[i]);
                b->setComponentID(id + "." + juce::String(i));
                b->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0)
                                     | (i + 1 < items.size() ? juce::Button::ConnectedOnRight : 0));
                b->setWantsKeyboardFocus(false);
                b->onClick = [this, i] { choose(i); };
                addAndMakeVisible(*b);
                buttons_.push_back(std::move(b));
            }
            setSelectedIndex(0);
        }
        const juce::StringArray& items() const noexcept { return items_; }
        int getSelectedIndex() const noexcept { return selected_; }
        void setSelectedIndex(int i) {
            selected_ = juce::jlimit(0, juce::jmax(0, items_.size() - 1), i);
            for (size_t k = 0; k < buttons_.size(); ++k)
                buttons_[k]->setToggleState(static_cast<int>(k) == selected_, juce::dontSendNotification);
        }
        bool keyPressed(const juce::KeyPress& k) override {
            const int step = k.isKeyCode(juce::KeyPress::rightKey) ? 1 : k.isKeyCode(juce::KeyPress::leftKey) ? -1 : 0;
            if (!isEnabled() || step == 0) return false;
            choose(selected_ + step);
            return true;
        }
        void resized() override {
            const int n = static_cast<int>(buttons_.size());
            for (int i = 0; i < n; ++i)
                buttons_[static_cast<size_t>(i)]->setBounds(i * getWidth() / n, 0, (i + 1) * getWidth() / n - i * getWidth() / n,
                                                            getHeight());
        }

    private:
        void choose(int i) {
            const int was = selected_;
            setSelectedIndex(i);
            if (selected_ != was && onChange) onChange(selected_);
        }
        const juce::StringArray items_;
        std::vector<std::unique_ptr<juce::TextButton>> buttons_;
        int selected_ = 0;
    };

    // Indicators of a step pattern: empty slots until set() gives them a height 0..1 and a colour.
    class StepView : public juce::Component {
    public:
        struct Step { float level = 0.0f; juce::Colour colour; };

        explicit StepView(int n) : steps_(static_cast<size_t>(juce::jmax(1, n))) { setInterceptsMouseClicks(false, false); }
        int size() const noexcept { return static_cast<int>(steps_.size()); }
        int active() const noexcept { return active_; }
        void set(std::vector<Step> steps, int active) {
            steps.resize(steps_.size());
            steps_ = std::move(steps);
            active_ = active;
            repaint();
        }
        void paint(juce::Graphics& g) override {
            const float w = static_cast<float>(getWidth()) / static_cast<float>(size());
            for (int i = 0; i < size(); ++i) {
                const juce::Rectangle<float> slot{w * static_cast<float>(i) + 1.0f, 0.0f, w - 2.0f, static_cast<float>(getHeight())};
                drawInsetPanel(g, slot, 2.0f);
                const auto& step = steps_[static_cast<size_t>(i)];
                if (step.level > 0.0f) {
                    g.setColour(step.colour.withAlpha(i == active_ ? 1.0f : 0.45f));
                    g.fillRect(slot.reduced(1.0f).withTrimmedTop((slot.getHeight() - 2.0f) * (1.0f - juce::jmin(1.0f, step.level))));
                }
                if (i == active_) {
                    g.setColour(tokens::text::primary);
                    g.drawRect(slot, 1.5f);
                }
            }
        }

    private:
        std::vector<Step> steps_;
        int active_ = -1;
    };

    struct Control {
        juce::String id;                 // unique inside the card
        Kind kind = Kind::Knob;
        juce::String label;
        juce::Rectangle<int> bounds;     // of the control itself, relative to the card box; a title goes 16 px above
        juce::StringArray options {};    // Choice, Switch
        int steps = 0;                   // Steps
        Range range {};
        std::function<std::unique_ptr<juce::Component>()> make {}; // Readout
        bool keys = false;               // Readout: takes the keyboard and shows the focus itself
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
        return stateLabel_.isNotEmpty() ? stateLabel_ : state_ == State::Working ? "ON" : state_ == State::Off ? "OFF" : "NOT CONNECTED";
    }
    // The card without its shadow margin, in the parent's coordinates.
    void setBox(juce::Rectangle<int> box) { setBounds(box.expanded(kMargin)); }
    juce::Rectangle<int> getBox() const { return getBounds().reduced(kMargin); }

    // The component made for one entry of the spec (nullptr: unknown id). RigSlider (Knob, Number), ComboBox, TextButton,
    // Label, Segments, StepView, or what `make` returned.
    juce::Component* control(const juce::String& id) const {
        for (const auto& p : parts_)
            if (p.id == id) return p.main.get();
        return nullptr;
    }

    // The title above a control (nullptr: it has none).
    juce::Label* caption(const juce::String& id) const {
        for (const auto& p : parts_)
            if (p.id == id) return p.title.get();
        return nullptr;
    }

    // label: shown instead of ON / OFF, for a card that is a tool and not an effect.
    void setState(State s, const juce::String& label = {}) {
        state_ = s;
        stateLabel_ = label;
        const bool live = s != State::NotConnected;
        setEnabled(live);
        setInterceptsMouseClicks(false, live);
        for (auto& p : parts_) {
            p.main->setWantsKeyboardFocus(live && p.takesKeys);
            p.main->setAlpha(live ? 1.0f : p.caption ? kGhostText : kGhost);
            p.main->setComponentEffect(live ? nullptr : &grey_);
            if (p.title) p.title->setAlpha(live ? 1.0f : kGhostText);
        }
        repaint();
    }

    // 24-simple. The controls that stay in the simple view and their places in the box, all others are hidden; nullopt: the full
    // card. A card that is not connected shows its name and that it does nothing, in a box as low as one likes.
    struct Place { juce::String id; juce::Rectangle<int> bounds; };
    void setSimple(std::optional<std::vector<Place>> places) {
        simple_ = std::move(places);
        for (auto& p : parts_) {
            const bool shown = !simple_ || placeOf(p.id) != nullptr;
            p.main->setVisible(shown);
            if (p.title) p.title->setVisible(shown);
        }
        resized();
        repaint();
    }
    bool shows(const juce::String& id) const { return !simple_ || placeOf(id) != nullptr; }

    void resized() override {
        for (size_t i = 0; i < parts_.size(); ++i) {
            const auto* place = placeOf(parts_[i].id);
            const auto b = (place != nullptr ? place->bounds : spec_.controls[i].bounds).translated(kMargin, kMargin);
            parts_[i].main->setBounds(b);
            if (auto* title = parts_[i].title.get()) { // a long title is wider than a narrow control: keep it whole
                const int w = juce::jmax(b.getWidth() + 28, juce::roundToInt(juce::GlyphArrangement::getStringWidth(
                                                                title->getFont(), title->getText())) + 12);
                title->setBounds(b.getCentreX() - w / 2, b.getY() - 16, w, 14);
            }
        }
    }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat().reduced(static_cast<float>(kMargin));
        const bool live = state_ != State::NotConnected;
        const bool on = state_ == State::Working;
        if (simple_ && !live) return paintStrip(g, box);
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

        // a hairline on both sides of a group caption, over the width of its group
        g.setColour(tokens::border::strong.withAlpha(live ? 1.0f : kGhostText));
        for (const auto& c : spec_.controls) {
            if (c.kind != Kind::Label || !shows(c.id)) continue;
            const auto* place = placeOf(c.id);
            const auto area = (place != nullptr ? place->bounds : c.bounds).translated(kMargin, kMargin).toFloat();
            const float text = juce::GlyphArrangement::getStringWidth(tokens::typography::displayFont(
                                   10.0f, true, tokens::typography::labelTracking), c.label);
            const float side = (area.getWidth() - text) * 0.5f - 10.0f;
            if (side <= 0.0f) continue;
            g.fillRect(area.getX(), area.getCentreY(), side, 1.0f);
            g.fillRect(area.getRight() - side, area.getCentreY(), side, 1.0f);
        }

        if (spec_.plate.isNotEmpty())
            drawIndustrialNameplate(g, {box.getX() + 28.0f, box.getBottom() - 34.0f, box.getWidth() - 56.0f, 22.0f},
                                    spec_.title, on, spec_.plate);
    }

private:
    const Place* placeOf(const juce::String& id) const {
        if (simple_)
            for (const auto& p : *simple_)
                if (p.id == id) return &p;
        return nullptr;
    }
    // A planned module in the simple view: still there, inactive and named (R15), without the controls it will have.
    void paintStrip(juce::Graphics& g, juce::Rectangle<float> box) const {
        drawInsetPanel(g, box, 6.0f, juce::Colour{0xff17191d}, tokens::border::strong, false);
        const auto text = box.reduced(16.0f, 0.0f);
        g.setColour(tokens::text::muted);
        g.setFont(tokens::typography::displayFont(16.0f, true, 0.05f));
        g.drawText(spec_.title, text, juce::Justification::centredLeft);
        g.setColour(kWarning().withAlpha(0.8f));
        g.setFont(tokens::typography::monoFont(10.0f, true));
        g.drawText(kCaption, text, juce::Justification::centredRight);
    }

    static constexpr float kGhost = 0.55f;     // greyed but readable: the control groups of the module
    static constexpr float kGhostText = 0.85f; // their captions stay legible: the text is secondary grey already
    static juce::Colour kWarning() { return juce::Colour{0xffffb84d}; }

    // Disabled JUCE sliders and combos still follow key presses; a card that is not connected must not move.
    struct Knob : RigSlider {
        bool keyPressed(const juce::KeyPress& k) override { return isEnabled() && RigSlider::keyPressed(k); }
    };
    struct Choice : juce::ComboBox {
        bool keyPressed(const juce::KeyPress& k) override { return isEnabled() && juce::ComboBox::keyPressed(k); }
    };
    // Takes the colour out of one component (the arcs, arrows and lit buttons of the shared look and feel are cyan).
    struct Grey : juce::ImageEffectFilter {
        void applyEffect(juce::Image& image, juce::Graphics& g, float, float alpha) override {
            image.desaturate();
            g.setOpacity(alpha);
            g.drawImageAt(image, 0, 0);
        }
    };
    struct Part {
        juce::String id;
        std::unique_ptr<juce::Component> main;
        std::unique_ptr<juce::Label> title;
        bool takesKeys = false, caption = false; // caption: the text of a control group (Label)
    };

    static void setRange(juce::Slider& s, const Range& r) {
        s.setRange(r.min, r.max, r.interval);
        s.setSkewFactor(r.skew);
        s.setValue(r.value, juce::dontSendNotification);
        s.setNumDecimalPlacesToDisplay(r.interval > 0.0 && r.interval < 1.0 ? 1 : 0);
        if (r.unit.isNotEmpty()) s.setTextValueSuffix(" " + r.unit);
        s.setColour(juce::Slider::textBoxTextColourId, tokens::text::primary);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.updateText();
    }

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
        const auto& r = c.range;
        const bool ranged = r.max > r.min;
        switch (c.kind) {
            case Kind::Knob: {
                auto s = std::make_unique<Knob>();
                s->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
                s->getProperties().set("knobStyle", "apiStepped");
                if (ranged) {
                    s->setTextBoxStyle(juce::Slider::TextBoxBelow, false, c.bounds.getWidth(), kValueBox);
                    setRange(*s, r);
                } else {
                    s->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                    s->setValue(5.0, juce::dontSendNotification); // pointer at noon until an attachment sets the range
                }
                p.main = std::move(s);
                p.takesKeys = titled = true;
                break;
            }
            case Kind::Choice: {
                auto box = std::make_unique<Choice>();
                box->addItemList(c.options, 1);
                box->setSelectedId(1 + juce::roundToInt(r.value), juce::dontSendNotification);
                p.main = std::move(box);
                p.takesKeys = titled = true;
                break;
            }
            case Kind::Button:
            case Kind::Footswitch: {
                auto b = std::make_unique<juce::TextButton>(c.kind == Kind::Button ? c.label : juce::String());
                b->setClickingTogglesState(true);
                b->setToggleState(r.value > 0.5, juce::dontSendNotification);
                if (c.kind == Kind::Footswitch) b->getProperties().set("btnStyle", "footswitch");
                p.main = std::move(b);
                p.takesKeys = true;
                break;
            }
            case Kind::Steps:
                p.main = std::make_unique<StepView>(c.steps);
                titled = true;
                break;
            case Kind::Switch: {
                auto sw = std::make_unique<Segments>(spec_.id + "." + c.id, c.options);
                sw->setSelectedIndex(juce::roundToInt(r.value));
                sw->setWantsKeyboardFocus(true);
                p.main = std::move(sw);
                p.takesKeys = titled = true;
                break;
            }
            case Kind::Number: {
                auto s = std::make_unique<Knob>();
                s->setSliderStyle(juce::Slider::IncDecButtons);
                s->setTextBoxStyle(juce::Slider::TextBoxLeft, false, c.bounds.getWidth() / 2, c.bounds.getHeight());
                setRange(*s, r);
                p.main = std::move(s);
                p.takesKeys = titled = true;
                break;
            }
            case Kind::Readout:
                p.main = c.make();
                p.takesKeys = c.keys;
                titled = true;
                break;
            case Kind::Label:
                p.main = makeText(c.label);
                p.caption = true;
                break;
        }
        p.main->setComponentID(spec_.id + "." + c.id);
        p.main->setTitle(spec_.title + " " + c.label);
        p.main->setHasFocusOutline(p.takesKeys && c.kind != Kind::Readout);
        addAndMakeVisible(*p.main);
        if (titled && c.label.isNotEmpty()) {
            p.title = makeText(c.label);
            addAndMakeVisible(*p.title);
        }
        parts_.push_back(std::move(p));
    }

    static constexpr int kValueBox = 16; // height of the value under a ranged knob

    Grey grey_; // declared before the parts that point to it
    const Spec spec_;
    std::optional<std::vector<Place>> simple_;
    State state_ = State::NotConnected;
    juce::String stateLabel_;
    std::vector<Part> parts_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectCard)
};

} // namespace buzzrig
