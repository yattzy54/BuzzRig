// buzzrig_notices_ui_test / polyshift_notices_ui_test - v3 card 24-notices: LICENSES button and panel in every editor, headless.
// Embedded text against THIRD_PARTY_NOTICES.md, reachable button, opening, scale, scrolling, Escape and CLOSE, unchanged state.
// Optional argv[1]: directory for PNG snapshots. Exit code 0 = all PASS.
#ifdef NOTICES_TEST_POLYSHIFT
 #include "plugin/PluginEditor.h"
 #include "plugin/PluginProcessor.h"
#else
 #include "buzzrig/BuzzRigEditor.h"
 #include "buzzrig/BuzzRigProcessor.h"
 #include "satellite/ChugSatelliteEditor.h"
 #include "satellite/ChugSatelliteProcessor.h"
 #include "satellite/GateSatelliteProcessor.h"
 #include "satellite/GlitchSatelliteProcessor.h"
 #include "satellite/GrindSatelliteProcessor.h"
 #include "satellite/MultivoicerSatelliteProcessor.h"
 #include "satellite/RadioSatelliteProcessor.h"
 #include "satellite/ShimmerSatelliteProcessor.h"
 #include "satellite/SynthSatelliteProcessor.h"
 #include "satellite/TransposeSatelliteProcessor.h"
#endif
#include "buzzrig/ui/NoticesPanel.h"

#include <CoreFoundation/CoreFoundation.h>

#include <iostream>
#include <memory>

namespace {
int g_fail = 0, g_pass = 0;
juce::File g_shots;

void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* d = byId(*child, id)) return d;
    }
    return nullptr;
}
juce::Rectangle<int> areaIn(juce::Component& root, juce::Component& c) { return root.getLocalArea(&c, c.getLocalBounds()); }
juce::Component* lastShown(juce::Component& parent) { // the tooltip window (16-tooltips) comes after everything, hidden
    for (int i = parent.getNumChildComponents(); --i >= 0;)
        if (parent.getChildComponent(i)->isVisible()) return parent.getChildComponent(i);
    return nullptr;
}
// 16-amp-glass: value boxes of the sliders that do not use the embedded font
void countBoxes(juce::Component& c, int& boxes, int& foreign) {
    for (auto* child : c.getChildren()) {
        if (dynamic_cast<juce::Slider*>(&c) != nullptr)
            if (auto* box = dynamic_cast<juce::Label*>(child)) {
                ++boxes;
                foreign += box->getFont().getTypefacePtr() != buzzrig::tokens::typography::monoFont(15.0f).getTypefacePtr() ? 1 : 0;
            }
        countBoxes(*child, boxes, foreign);
    }
}
juce::MemoryBlock stateOf(juce::AudioProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
void shot(juce::Component& c, const juce::String& name) {
    if (g_shots == juce::File()) return;
    g_shots.createDirectory();
    const auto f = g_shots.getChildFile(name + ".png");
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f), out);
}
// No visible sibling control shares a pixel with the button. Labels count when they hold text.
juce::String overlaps(juce::Component& button) {
    juce::StringArray hit;
    for (auto* s : button.getParentComponent()->getChildren()) {
        if (s == &button || !s->isVisible() || !s->getBounds().intersects(button.getBounds())) continue;
        if (dynamic_cast<juce::Button*>(s) || dynamic_cast<juce::Slider*>(s) || dynamic_cast<juce::ComboBox*>(s) || dynamic_cast<juce::Label*>(s))
            hit.add(s->getName() + " " + s->getBounds().toString());
    }
    return hit.joinIntoString("; ");
}

void checkEditor(const juce::String& name, juce::AudioProcessor& proc, juce::AudioProcessorEditor& ed, float scale = 1.0f) {
    const auto before = stateOf(proc);
    int boxes = 0, foreign = 0;
    countBoxes(ed, boxes, foreign);
    check(foreign == 0, name + ": the value boxes of the sliders use the embedded font", juce::String(boxes) + " boxes, " + juce::String(foreign) + " foreign");
    auto* button = dynamic_cast<juce::Button*>(byId(ed, "noticesOpen"));
    check(button != nullptr && button->isVisible(), name + ": LICENSES button exists");
    if (button == nullptr) return;
    const auto area = areaIn(ed, *button);
    check(!area.isEmpty() && ed.getLocalBounds().contains(area) && ed.getComponentAt(area.getCentre()) == button,
          name + ": the button is inside the window and takes the click", area.toString());
    const auto clash = overlaps(*button);
    check(clash.isEmpty(), name + ": the button covers no control", clash);
    check(byId(ed, "noticesPanel") == nullptr, name + ": nothing is created before the first click");
    shot(ed, name + "-closed");

    // Creation, layout and the first paint together (a TextEditor needed 10 s: the host would hang).
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    button->onClick();
    auto* panel = byId(ed, "noticesPanel");
    check(panel != nullptr && panel->isVisible(), name + ": the click opens the panel");
    if (panel == nullptr) return;
    auto* text = dynamic_cast<buzzrig::NoticesText*>(byId(*panel, "noticesLines"));
    auto* close = dynamic_cast<juce::Button*>(byId(*panel, "noticesClose"));
    check(text != nullptr && close != nullptr, name + ": text and CLOSE exist");
    if (text == nullptr || close == nullptr) return;
    ed.createComponentSnapshot(ed.getLocalBounds(), true, 1.0f);
    const double openMs = juce::Time::getMillisecondCounterHiRes() - t0;

    check(openMs < 2000.0, name + ": opening and the first paint take less than 2 s", juce::String(openMs, 1) + " ms");
    shot(ed, name + "-open");
    int widest = 0;
    for (const auto& line : text->lines()) widest = juce::jmax(widest, line.length());
    check(text->lines().joinIntoString("").removeCharacters(" \r\n") == buzzrig::noticesText().removeCharacters(" \r\n"),
          name + ": the lines hold the whole embedded text", juce::String(text->lines().size()) + " lines");
    check(widest <= text->columns()
              && juce::GlyphArrangement::getStringWidth(buzzrig::tokens::typography::monoFont(12.0f), juce::String::repeatedString("0", text->columns()))
                     <= static_cast<float>(text->getWidth() - 16),
          name + ": no line is cut on the right", juce::String(widest) + " of " + juce::String(text->columns()) + " columns");
    check(areaIn(ed, *panel) == ed.getLocalBounds(), name + ": the panel covers the window", areaIn(ed, *panel).toString());
    check(ed.getLocalBounds().contains(areaIn(ed, *close)) && ed.getComponentAt(areaIn(ed, *close).getCentre()) == close,
          name + ": CLOSE takes the click");
    bool blocked = true;
    for (int y = 1; y < ed.getHeight(); y += 7)
        for (int x = 1; x < ed.getWidth(); x += 7) {
            auto* hit = ed.getComponentAt(x, y);
            blocked = blocked && hit != nullptr && (hit == panel || panel->isParentOf(hit));
        }
    check(blocked, name + ": clicks do not reach the controls underneath");
    check(std::abs(static_cast<float>(areaIn(ed, *close).getWidth()) - 64.0f * scale) <= 1.0f, name + ": the panel has the window scale",
          areaIn(ed, *close).toString());

    auto* view = dynamic_cast<juce::Viewport*>(byId(*panel, "noticesView"));
    const auto key = [&](int code) {
        const bool used = panel->keyPressed(juce::KeyPress(code));
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.03, false); // the scroll bar reports its move asynchronously
        return used;
    };
    if (view != nullptr) {
        key(juce::KeyPress::pageDownKey);
        const int page = view->getViewPositionY();
        key(juce::KeyPress::endKey);
        const int bottom = view->getViewPositionY(), last = view->getViewedComponent()->getHeight() - view->getMaximumVisibleHeight();
        shot(ed, name + "-end");
        check(page > 0 && bottom > page && std::abs(bottom - last) <= 1, name + ": page and end keys scroll to the last line",
              juce::String(page) + " / " + juce::String(bottom) + " / " + juce::String(last));
    } else check(false, name + ": viewport of the text");

    check(key(juce::KeyPress::escapeKey) && !panel->isVisible(), name + ": Escape closes the panel");
    check(ed.getComponentAt(area.getCentre()) == button, name + ": the button is free again");
    button->onClick();
    check(panel->isVisible() && byId(ed, "noticesPanel") == panel, name + ": second opening uses the same panel");
    button->onClick();
    close->onClick();
    check(!panel->isVisible(), name + ": CLOSE closes the panel");
    button->onClick(); // left open: the editor is also destroyed with an open panel
    check(stateOf(proc) == before, name + ": the state of the plugin is byte-identical");
}

template <class P> void checkPlugin(const juce::String& name) {
    P proc;
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    ed->setVisible(true); // hit tests skip an invisible component
    checkEditor(name, proc, *ed);
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1) g_shots = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);

    juce::MemoryBlock file;
    const bool read = juce::File(NOTICES_FILE).loadFileAsData(file);
    check(read && file == juce::MemoryBlock(buzzrig_notices::THIRD_PARTY_NOTICES_md, (size_t) buzzrig_notices::THIRD_PARTY_NOTICES_mdSize),
          "embedded text equals THIRD_PARTY_NOTICES.md byte by byte", juce::String(file.getSize()) + " bytes");
    check(buzzrig::noticesText().getNumBytesAsUTF8() == file.getSize(), "the text survives the UTF-8 conversion");

#ifdef NOTICES_TEST_POLYSHIFT
    checkPlugin<PolyShiftAudioProcessor>("PolyShift");
    {   // 16-tooltips: its only tooltip needs a tooltip window too
        PolyShiftAudioProcessor proc;
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        ed->setVisible(true);
        buzzrig::TipWindow* tips = nullptr;
        juce::Component* chug = nullptr;
        for (auto* c : ed->getChildren()) {
            if (auto* t = dynamic_cast<buzzrig::TipWindow*>(c)) tips = t;
            if (auto* b = dynamic_cast<juce::TextButton*>(c); b != nullptr && b->getButtonText() == "CHUG") chug = b;
        }
        check(tips != nullptr && chug != nullptr && !tips->isVisible(), "PolyShift: a tooltip window exists");
        if (tips != nullptr && chug != nullptr) {
            const auto text = dynamic_cast<juce::TooltipClient&>(*chug).getTooltip();
            tips->displayTip(chug->localPointToGlobal(chug->getLocalBounds().getCentre()), text);
            check(text.startsWith("CHUG") && tips->isVisible() && ed->getLocalBounds().contains(tips->getBounds())
                      && !tips->getBounds().intersects(chug->getBounds()), "PolyShift: the CHUG tip is inside the window and off the button",
                  tips->getBounds().toString());
            shot(*ed, "PolyShift-tip");
        }
    }
#else
    for (int pct : {100, 150, 200}) {
        buzzrig::BuzzRigProcessor proc;
        proc.setUiScalePercent(pct);
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        ed->setVisible(true);
        checkEditor("BuzzRig " + juce::String(pct) + "%", proc, *ed, static_cast<float>(pct) / 100.0f);
        if (pct != 200) continue;
        // The scale changes while the panel is open (the host restores a project): it still covers the window.
        dynamic_cast<buzzrig::BuzzRigEditor&>(*ed).setUiScale(100);
        auto* panel = byId(*ed, "noticesPanel");
        check(panel != nullptr && panel->isVisible() && areaIn(*ed, *panel) == ed->getLocalBounds()
                  && lastShown(*panel->getParentComponent()) == panel,
              "BuzzRig: an open panel follows a change of the scale and stays on top");
    }
    using namespace buzzrig::satellite;
    checkPlugin<ChugSatelliteProcessor>("Chug");
    checkPlugin<GateSatelliteProcessor>("Gate");
    checkPlugin<GlitchSatelliteProcessor>("Glitch");
    checkPlugin<GrindSatelliteProcessor>("Grind");
    checkPlugin<MultivoicerSatelliteProcessor>("Multivoicer");
    checkPlugin<RadioSatelliteProcessor>("Radio");
    checkPlugin<ShimmerSatelliteProcessor>("Shimmer");
    checkPlugin<SynthSatelliteProcessor>("Synth");
    checkPlugin<TransposeSatelliteProcessor>("Transpose");
#endif
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
