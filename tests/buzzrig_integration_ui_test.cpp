// buzzrig_integration_ui_test — v3 card 16-tabs: editor tabs (16-tabs-order), status strip, typed/keyboard entry, window scale,
// MIDI Learn and user presets. Real editor + real processor, headless. Optional argv[1]: directory for PNG snapshots.
// Exit code 0 = all PASS.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"

#include <atomic>
#include <CoreFoundation/CoreFoundation.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::MidiLearnLayer;
using Nav = buzzrig::SignalChainNavBar;
namespace P = buzzrig::param;

// operator new probe for the audio callback
namespace {
std::atomic<long long> g_allocs{0};
thread_local bool g_armed = false;
}
void* operator new(std::size_t n) {
    if (g_armed) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
template <class T> T* firstOf(juce::Component& c) {
    for (auto* child : c.getChildren()) {
        if (auto* t = dynamic_cast<T*>(child)) return t;
        if (auto* d = firstOf<T>(*child)) return d;
    }
    return nullptr;
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* d = byId(*child, id)) return d;
    }
    return nullptr;
}
bool shownUnder(juce::Component* c, juce::Component* root) {
    for (; c != nullptr && c != root; c = c->getParentComponent())
        if (!c->isVisible()) return false;
    return true;
}
void collectControls(juce::Component& c, juce::Component& root, std::vector<juce::Component*>& out) {
    for (auto* child : c.getChildren()) {
        if (!child->isVisible()) continue;
        if (dynamic_cast<juce::Slider*>(child) || dynamic_cast<juce::Button*>(child) || dynamic_cast<juce::ComboBox*>(child))
            out.push_back(child);
        else
            collectControls(*child, root, out);
    }
}
void writePng(juce::Component& c, const juce::File& f) {
    const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}

constexpr int kBlock = 256;
void prepare(BuzzRigProcessor& p) {
    p.setRateAndBufferSizeDetails(48000.0, kBlock);
    p.prepareToPlay(48000.0, kBlock);
    // juce::dsp::Convolution installs the cabinet IR from a background thread; without a warm-up two identical
    // instances differ (same on the build before this card). Same idea as buzzrig_render --warmup-sec.
    juce::Thread::sleep(500);
    juce::AudioBuffer<float> silence(2, kBlock);
    juce::MidiBuffer none;
    for (int i = 0; i < 200; ++i) {
        silence.clear();
        p.processBlock(silence, none);
    }
}
// Deterministic decaying saw plucks; returns the processed left+right samples.
std::vector<float> render(BuzzRigProcessor& p, int blocks, const std::function<void(int, juce::MidiBuffer&)>& onBlock = {}) {
    std::vector<float> out;
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    midi.ensureSize(512);
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < kBlock; ++i) {
            const int n = b * kBlock + i;
            const float phase = static_cast<float>(n % 873) / 873.0f;
            const float s = (2.0f * phase - 1.0f) * 0.25f * std::exp(-static_cast<float>(n % 12000) / 4000.0f);
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        midi.clear();
        if (onBlock) onBlock(b, midi);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < 2; ++c)
            out.insert(out.end(), buf.getReadPointer(c), buf.getReadPointer(c) + kBlock);
    }
    return out;
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
juce::String textOf(const juce::MemoryBlock& m) { // AudioProcessor binary = 8-byte header + XML text
    return m.getSize() > 9 ? juce::String::fromUTF8(static_cast<const char*>(m.getData()) + 8, static_cast<int>(m.getSize()) - 9)
                           : juce::String();
}
juce::MidiMessage cc(int number, int value) { return juce::MidiMessage::controllerEvent(1, number, value); }
// Component IDs of everything that is on screen: a control carries the ID of its parameter.
void shownIds(juce::Component& c, juce::StringArray& out) {
    for (auto* child : c.getChildren()) {
        if (!child->isVisible()) continue;
        if (child->getComponentID().isNotEmpty()) out.addIfNotAlreadyThere(child->getComponentID());
        shownIds(*child, out);
    }
}
void tick(BuzzRigEditor& e) { ((juce::Timer*) &e)->timerCallback(); } // the 30 Hz refresh, driven by hand (private base)
void click(juce::Component& c, juce::Point<float> at, bool right = false) {
    const auto now = juce::Time::getCurrentTime();
    c.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                                 juce::ModifierKeys(right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier),
                                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, 1, false));
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    if (argc > 1) shots.createDirectory();
    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                    .getChildFile("buzzrig16tabs-" + juce::Uuid().toString());
    temp.createDirectory();
    const juce::ScopeGuard removeTemp { [&temp] { temp.deleteRecursively(); } };

    // ---------------- tabs ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        const auto before = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* nav = firstOf<Nav>(*editor);
        check(nav != nullptr, "T1 navigation bar present");
        if (nav == nullptr) return 1;
        check(nav->getActiveTab() == Nav::Amp, "T1a a new window opens on AMP");

        // R12: the order and the names of the buttons, read from the bar itself
        juce::StringArray labels;
        for (int i = 0; i < Nav::kTabs; ++i) labels.add(Nav::tabLabel(i));
        check(labels.joinIntoString(" ") == "SYNTH PRE-FX PITCH DRIVE MOD AMP EQ CAB POST-FX CREATIVE TONE3000",
              "T1b order and labels of the buttons (R12)", labels.joinIntoString(" "));
        const float wordmarkRight = Nav::kWordmarkX + juce::GlyphArrangement::getStringWidth(Nav::wordmarkFont(), Nav::kWordmark);
        const float brandLeft = static_cast<float>(nav->getWidth() - Nav::kBrandRightMargin)
                                - juce::GlyphArrangement::getStringWidth(Nav::brandFont(), Nav::kBrand);
        juce::StringArray cut, unclickable;
        float previousRight = wordmarkRight;
        bool ordered = true;
        for (int i = 0; i < Nav::kTabs; ++i) {
            const auto slot = nav->getSlotBounds(i);
            ordered = ordered && slot.getX() >= previousRight;
            previousRight = slot.getRight();
            const float text = juce::GlyphArrangement::getStringWidth(Nav::labelFont(), Nav::tabLabel(i));
            if (text > slot.getWidth() - 4.0f) cut.add(juce::String(Nav::tabLabel(i)) + " " + juce::String(text, 1));
            click(*nav, slot.getCentre());
            if (nav->getActiveTab() != i) unclickable.add(Nav::tabLabel(i));
        }
        check(ordered && previousRight <= brandLeft, "T1c buttons go left to right between the wordmark and the brand lettering",
              juce::String(wordmarkRight, 1) + " < " + juce::String(nav->getSlotBounds(0).getX(), 1) + " .. "
                  + juce::String(previousRight, 1) + " < " + juce::String(brandLeft, 1));
        check(nav->getSlotBounds(Nav::Tone3000).getX() - nav->getSlotBounds(Nav::Creative).getRight()
                  > nav->getSlotBounds(Nav::PreFx).getX() - nav->getSlotBounds(Nav::Synth).getRight() + 5.0f,
              "T1d TONE3000 stands apart behind the divider");
        check(cut.isEmpty(), "T1e every label fits its button", cut.joinIntoString("; "));
        check(unclickable.isEmpty(), "T1f a click on a button opens its tab", unclickable.joinIntoString("; "));

        static const char* kNames[Nav::kTabs] = {"synth", "prefx", "pitch", "drive", "mod", "amp", "eq", "cab", "postfx", "creative", "t3k"};
        juce::StringArray overlaps, outside;
        std::vector<int> controls;
        std::vector<juce::StringArray> ids;
        int learnShown = 0; // 23-autogain: LEARN and its target are top-bar controls, on every tab
        auto inspect = [&](int tab, const juce::String& name, const std::vector<juce::Component*>& list) {
            if (tab != Nav::Tone3000) // TONE3000 page is the unchanged browser panel
                for (size_t i = 0; i < list.size(); ++i) {
                    const auto a = editor->getLocalArea(list[i], list[i]->getLocalBounds());
                    if (!editor->getLocalBounds().contains(a)) outside.add(name + " " + a.toString());
                    for (size_t j = i + 1; j < list.size(); ++j) {
                        const auto b = editor->getLocalArea(list[j], list[j]->getLocalBounds());
                        const auto x = a.getIntersection(b);
                        // EQ: the three "IN" switches of a console share the section parameter but never the pane
                        if (x.getWidth() > 3 && x.getHeight() > 3)
                            overlaps.addIfNotAlreadyThere(name + " " + a.toString() + " / " + b.toString());
                    }
                }
            if (argc > 1) { tick(*editor); writePng(*editor, shots.getChildFile(juce::String(tab).paddedLeft('0', 2) + "-" + name + ".png")); }
        };
        juce::StringArray everywhere; // every control seen on any tab, EQ pane, page or overlay
        for (int tab = 0; tab < Nav::kTabs; ++tab) {
            nav->onSelectTab(tab);
            std::vector<juce::Component*> list;
            collectControls(*editor, *editor, list);
            controls.push_back(static_cast<int>(list.size()));
            ids.emplace_back();
            shownIds(*editor, ids.back());
            everywhere.addArray(ids.back());
            for (auto* id : {"inputLearn", "inputLearnTarget"})
                for (auto* c : list)
                    if (c->getComponentID() == id) ++learnShown;
            inspect(tab, kNames[tab], list);
            if (tab == Nav::PostFx) { // 23-tremolo: second page inside POST-FX
                auto* second = dynamic_cast<juce::Button*>(byId(*editor, "postFxPageMod"));
                auto* first = dynamic_cast<juce::Button*>(byId(*editor, "postFxPageTime"));
                check(first != nullptr && second != nullptr, "T1g POST-FX page buttons");
                if (first == nullptr || second == nullptr) continue;
                second->onClick();
                std::vector<juce::Component*> page2;
                collectControls(*editor, *editor, page2);
                shownIds(*editor, everywhere);
                inspect(tab, "postfx2", page2);
                first->onClick();
            }
        }
        // the two new tabs: knob titles and readouts clear of each other (geometry of labels, not only of controls)
        juce::StringArray clash;
        for (int tab : {(int) Nav::Pitch, (int) Nav::Mod}) {
            nav->onSelectTab(tab);
            tick(*editor);
            std::vector<juce::Label*> text;
            std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
                for (auto* child : c.getChildren()) {
                    if (!child->isVisible() || child == nav) continue;
                    if (auto* l = dynamic_cast<juce::Label*>(child)) {
                        if (editor->getLocalArea(l, l->getLocalBounds()).getY() > 154) text.push_back(l); // below the top bar
                    } else walk(*child);
                }
            };
            walk(*editor);
            for (size_t i = 0; i < text.size(); ++i)
                for (size_t j = i + 1; j < text.size(); ++j)
                    if (editor->getLocalArea(text[i], text[i]->getLocalBounds())
                            .intersects(editor->getLocalArea(text[j], text[j]->getLocalBounds())))
                        clash.add(juce::String(Nav::tabLabel(tab)) + " " + text[i]->getText() + " / " + text[j]->getText());
        }
        check(clash.isEmpty(), "T3c PITCH and MOD: knob titles and readouts do not overlap", clash.joinIntoString("; "));
        check(outside.isEmpty(), "T2 every visible control is inside the window", outside.joinIntoString("; "));
        check(overlaps.isEmpty(), "T3 visible controls do not overlap", overlaps.joinIntoString("; "));
        auto* learnPanel = byId(*editor, "inputLearnPanel");
        check(learnShown == 2 * Nav::kTabs && learnPanel != nullptr && !learnPanel->isVisible(),
              "T3b LEARN and its target are on all eleven tabs; the LEARN panel is hidden when idle", juce::String(learnShown));
        const int bare = controls[Nav::Synth];
        check(controls[Nav::Creative] == bare && controls[Nav::PreFx] == bare + 18 && controls[Nav::Drive] > bare + 15,
              "T4 SYNTH and CREATIVE add no controls; PRE-FX adds its section switch, the compressor and the Trance Gate; DRIVE has its pedals",
              juce::String(bare) + " / " + juce::String(controls[Nav::PreFx]) + " / " + juce::String(controls[Nav::Creative])
                  + " / " + juce::String(controls[Nav::Drive]));

        // every effect's controls are on its own tab and on no other
        const std::vector<std::pair<int, std::vector<const char*>>> home = {
            {Nav::PreFx, {"secPreFx", P::kCompOn, P::kCompMode, P::kCompThresh, P::kCompRatio, P::kCompAttack,
                          P::kCompRelease, P::kCompMix, P::kCompMakeup, "tgStepEditor", P::kTgOn, P::kTgSteps, P::kTgRate,
                          P::kTgTrigger, P::kTgAttack, P::kTgRelease, P::kTgSwing, P::kTgMix, P::kTgThresh}},
            {Nav::Pitch, {"secPitch", P::kWowPedal, P::kWowMode, P::kWowMix, P::kWowOn, P::kOct1, P::kOct2, P::kOctDry, P::kOctOn}},
            {Nav::Drive, {"secDrive", P::kOdOn, P::kOdDrive, P::kDrtOn, P::kDrtDist, P::kGrindOn, P::kFuzzOn, "pedalNamOn", "pedalNamIn"}},
            {Nav::Mod, {"secMod", P::kPhsrOn, P::kPhsrRate, P::kPhsrDepth, P::kPhsrFb, P::kPhsrMix,
                        P::kChrOn, P::kChrRate, P::kChrDepth, P::kChrFb, P::kChrMix}},
            {Nav::Amp, {P::kAmpGain, P::kAmpOutput, "ampLoadFile"}},
            {Nav::Eq, {P::kEqMode, P::kDoublerLayout}},
            {Nav::Cab, {P::kCabAOn, P::kCabBOn, P::kCabALevel}},
            {Nav::PostFx, {P::kDlyOn, P::kRevOn, P::kShimmerOn, "postFxPageTime"}},
        };
        juce::StringArray misplaced;
        for (const auto& [tab, list] : home)
            for (auto* id : list)
                for (int other = 0; other < Nav::kTabs; ++other)
                    if (ids[static_cast<size_t>(other)].contains(id) != (other == tab))
                        misplaced.add(juce::String(id) + " @ " + Nav::tabLabel(other));
        check(misplaced.isEmpty(), "T4b the controls of each effect are on its tab only", misplaced.joinIntoString("; "));

        // status strip: the readout follows the tab
        auto* strip = firstOf<buzzrig::StatusStrip>(*editor);
        auto readout = [&](int tab) { nav->onSelectTab(tab); return strip != nullptr ? strip->cell(2) : juce::String(); };
        set(proc, P::kWowOn, 1.0f);
        set(proc, P::kPhsrOn, 1.0f);
        check(readout(Nav::Pitch) == "PITCH 1x" && readout(Nav::Mod) == "MOD 1x" && readout(Nav::PreFx) == "-",
              "T4c oversampling readout of PITCH, MOD and PRE-FX", readout(Nav::Pitch) + " / " + readout(Nav::Mod) + " / " + readout(Nav::PreFx));
        set(proc, P::kWowOn, 0.0f);
        set(proc, P::kPhsrOn, 0.0f);
        proc.performHousekeeping();
        check(stateOf(proc) == before, "T5 opening the editor and visiting all tabs leaves the state byte-identical");
        check(!textOf(before).contains("uiScale") && !textOf(before).contains("MIDI_LEARN"),
              "T6 a state without MIDI Learn or scaling carries no new data");

        for (auto* id : {"gateAdv", "chugAdv"}) { // overlay panels (one at a time)
            auto* open = dynamic_cast<juce::Button*>(byId(*editor, id));
            check(open != nullptr, juce::String("T ") + id + " button");
            if (open == nullptr) continue;
            open->setToggleState(true, juce::dontSendNotification);
            open->onClick();
            shownIds(*editor, everywhere);
            if (argc > 1) writePng(*editor, shots.getChildFile(juce::String(id) + ".png"));
            open->setToggleState(false, juce::dontSendNotification);
            open->onClick();
        }

        // every automatable parameter has a control somewhere
        nav->onSelectTab(Nav::Eq);
        for (int mode = 0; mode < 4; ++mode) {
            set(proc, P::kEqMode, static_cast<float>(mode));
            tick(*editor);
            shownIds(*editor, everywhere);
            if (argc > 1) writePng(*editor, shots.getChildFile("eq-mode" + juce::String(mode) + ".png"));
        }
        set(proc, P::kAmpChannel, 0.0f); // BRIGHT exists on the first channel only
        nav->onSelectTab(Nav::Amp);
        tick(*editor);
        shownIds(*editor, everywhere);
        // The 32 step levels are drawn by one component. A step counts as having a control only if painting that step
        // on PRE-FX changes exactly its own parameter.
        {
            nav->onSelectTab(Nav::PreFx);
            auto* steps = dynamic_cast<buzzrig::TranceGateSteps*>(byId(*editor, "tgStepEditor"));
            const auto untouched = stateOf(proc);
            juce::StringArray wrong;
            auto values = [&] {
                std::vector<float> v;
                for (auto* prm : proc.getParameters()) v.push_back(prm->getValue());
                return v;
            };
            const float length = proc.getAPVTS().getParameter(P::kTgSteps)->getValue();
            for (int pattern : {16, 32}) {
                set(proc, P::kTgSteps, pattern == 32 ? 1.0f : 0.0f);
                tick(*editor);
                for (int i = 0; steps != nullptr && i < pattern; ++i) {
                    auto* own = proc.getAPVTS().getParameter(P::kTgStep[i]);
                    const float was = own->getValue();
                    const auto track = steps->trackBounds(i);
                    const float to = was > 0.5f ? 0.1f : 0.9f;
                    const auto before2 = values();
                    click(*steps, {track.getCentreX(), track.getBottom() - to * track.getHeight()});
                    steps->mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), track.getCentre(), {},
                                                    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, steps, steps, juce::Time::getCurrentTime(),
                                                    track.getCentre(), juce::Time::getCurrentTime(), 1, false));
                    const auto after = values();
                    int changed = 0;
                    bool onlyOwn = true;
                    for (int k = 0; k < static_cast<int>(after.size()); ++k)
                        if (after[static_cast<size_t>(k)] != before2[static_cast<size_t>(k)]) {
                            ++changed;
                            onlyOwn = onlyOwn && proc.getParameters()[k] == own;
                        }
                    if (changed == 1 && onlyOwn && std::abs(own->getValue() - to) < 0.1f) everywhere.addIfNotAlreadyThere(P::kTgStep[i]);
                    else wrong.add(juce::String(pattern) + "/" + juce::String(i + 1));
                    own->setValueNotifyingHost(was);
                }
            }
            proc.getAPVTS().getParameter(P::kTgSteps)->setValueNotifyingHost(length);
            tick(*editor);
            check(steps != nullptr && wrong.isEmpty() && stateOf(proc) == untouched,
                  "T6c painting step N of the Trance Gate changes exactly tgStepNN (16 and 32 steps)", wrong.joinIntoString(" "));
        }
        // switched without a control of their own ID: sections by the bar (B1), Amp/Cab link by the bottom rig switcher
        everywhere.addArray(juce::StringArray{P::kPitchSecOn, P::kPreFxSecOn, P::kAmpSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kAmpCabLink});
        juce::StringArray orphan;
        for (auto* prm : proc.getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(prm))
                if (!everywhere.contains(withId->paramID)) orphan.add(withId->paramID);
        // Sub Mix has no knob at 0 % on purpose (R10, 04-sub-remove); SV3 and SV4 check that it appears when used.
        check(orphan == juce::StringArray{P::kChugAdvSubMix}, "T6b every parameter but the unused Sub Mix has a control",
              orphan.joinIntoString(" "));

        set(proc, P::kKgOn, 1.0f);
        nav->onSelectTab(Nav::Drive);
        auto* layout = dynamic_cast<juce::ComboBox*>(byId(*editor, P::kDriveLayout));
        auto* select = dynamic_cast<juce::ComboBox*>(byId(*editor, P::kDriveSel));
        check(layout != nullptr && select != nullptr, "T7 Drive layout and Studio selector exist");
        if (layout && select) {
            layout->setSelectedId(2, juce::sendNotificationSync);
            select->setSelectedId(4, juce::sendNotificationSync);
            check(get(proc, P::kDriveLayout) > 0.5f && juce::roundToInt(get(proc, P::kDriveSel)) == 3,
                  "T8 selectors write driveLayout / driveSel");
        }
        for (auto* id : {P::kGrindMode, P::kFuzzMode, P::kShimmerPitch, P::kDoublerLayout})
            check(byId(*editor, id) != nullptr, juce::String("T9 selector for ") + id);
    }

    // ---------------- section switches from every tab that they cover ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* nav = firstOf<Nav>(*editor);
        const std::vector<std::pair<int, const char*>> section = {
            {Nav::PreFx, P::kPitchSecOn}, {Nav::Pitch, P::kPitchSecOn}, {Nav::Drive, P::kPreFxSecOn}, {Nav::Mod, P::kPreFxSecOn},
            {Nav::Amp, P::kAmpSecOn}, {Nav::Eq, P::kEqSecOn}, {Nav::Cab, P::kCabSecOn}, {Nav::PostFx, P::kPostFxSecOn}};
        const char* all[] = {P::kPitchSecOn, P::kPreFxSecOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn};
        juce::StringArray wrong;
        for (const auto& [tab, id] : section) {
            for (const bool right : {true, false}) { // right click on the button, or a click on its bypass dot
                std::vector<float> was;
                for (auto* a : all) was.push_back(get(proc, a));
                const auto slot = nav->getSlotBounds(tab);
                click(*nav, right ? slot.getCentre() : juce::Point<float>(slot.getRight() - 8.0f, slot.getY() + 10.0f), right);
                for (size_t k = 0; k < std::size(all); ++k)
                    if ((get(proc, all[k]) != was[k]) != (juce::String(all[k]) == id))
                        wrong.add(juce::String(Nav::tabLabel(tab)) + " changes " + all[k]);
                tick(*editor);
                for (const auto& [other, otherId] : section)
                    if (nav->isSectionEnabled(other) != (get(proc, otherId) >= 0.5f))
                        wrong.add(juce::String("dot of ") + Nav::tabLabel(other));
            }
        }
        for (int tab : {(int) Nav::Synth, (int) Nav::Creative, (int) Nav::Tone3000}) {
            const auto was = stateOf(proc);
            click(*nav, nav->getSlotBounds(tab).getCentre(), true);
            if (stateOf(proc) != was || nav->getActiveTab() != tab) wrong.add(juce::String(Nav::tabLabel(tab)) + " has a switch");
        }
        if (argc > 1) { // both shared flags off: slash and dot on PRE-FX, PITCH, DRIVE, MOD
            set(proc, P::kPitchSecOn, 0.0f);
            set(proc, P::kPreFxSecOn, 0.0f);
            nav->onSelectTab(Nav::Mod);
            tick(*editor);
            writePng(*editor, shots.getChildFile("sections-off.png"));
            set(proc, P::kPitchSecOn, 1.0f);
            set(proc, P::kPreFxSecOn, 1.0f);
            tick(*editor);
        }
        check(wrong.isEmpty(), "B1 every button of the bar switches exactly its section and shows it", wrong.joinIntoString("; "));

        const struct { int tabA; const char* a; int tabB; const char* b; const char* id; const char* label; } pairs[] = {
            {Nav::PreFx, "secPreFx", Nav::Pitch, "secPitch", P::kPitchSecOn, "PRE-FX + PITCH"},
            {Nav::Drive, "secDrive", Nav::Mod, "secMod", P::kPreFxSecOn, "DRIVE + MOD"}};
        for (const auto& pair : pairs) {
            auto* a = dynamic_cast<juce::Button*>(byId(*editor, pair.a));
            auto* b = dynamic_cast<juce::Button*>(byId(*editor, pair.b));
            const juce::String name = juce::String("B2 ") + pair.a + " / " + pair.b;
            check(a != nullptr && b != nullptr, name + " exist");
            if (a == nullptr || b == nullptr) continue;
            nav->onSelectTab(pair.tabA);
            const bool shownA = shownUnder(a, editor.get());
            a->setToggleState(false, juce::sendNotificationSync);
            nav->onSelectTab(pair.tabB);
            const bool offOnB = get(proc, pair.id) < 0.5f && !b->getToggleState() && shownUnder(b, editor.get());
            b->setToggleState(true, juce::sendNotificationSync);
            check(shownA && offOnB && get(proc, pair.id) >= 0.5f && a->getToggleState(), name + " switch one flag, each follows the other");
            check(a->getButtonText().startsWith(pair.label) && b->getButtonText() == pair.label, name + " name what is switched",
                  a->getButtonText() + " | " + b->getButtonText());
        }
    }

    // ---------------- EQ tab: first frame, texts ----------------
    for (int mode : {0, 2}) {
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kEqMode, static_cast<float>(mode));
        set(proc, P::kDoublerLayout, mode == 0 ? 0.0f : 1.0f);
        auto editor = std::make_unique<BuzzRigEditor>(proc); // no timer tick on purpose
        const juce::String m = " (eqMode " + juce::String(mode) + ")";
        auto* selector = firstOf<buzzrig::EqModeSelector>(*editor);
        check(selector != nullptr && selector->getMode() == mode, "Q1 model highlight matches the shown pane at once" + m,
              selector != nullptr ? juce::String(selector->getMode()) : juce::String());
        auto* doubler = dynamic_cast<juce::ComboBox*>(byId(*editor, P::kDoublerLayout));
        const juce::String expected = mode == 0 ? "Doubler: after Cab (Legacy)" : "Doubler: end of chain (Studio)";
        check(doubler != nullptr && doubler->getText() == expected && doubler->getSelectedId() == (mode == 0 ? 1 : 2),
              "Q2 Doubler position shows the choice" + m, doubler != nullptr ? doubler->getText() : juce::String());
        const auto dot = juce::String::charToString(0x00b7), stray = juce::String::charToString(0x00c2);
        const auto status = BuzzRigEditor::eqCurveStatus(mode, false);
        juce::Button* type = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* button = dynamic_cast<juce::Button*>(child))
                    if (button->getButtonText().endsWith("242")) type = button;
                find(*child);
            }
        };
        find(*editor);
        check(status.contains(dot) && !status.contains(stray) && type != nullptr && type->getButtonText().contains(dot)
                  && !type->getButtonText().contains(stray),
              "Q3 middle dot without a stray letter: curve label and SSL type switch" + m, status);
    }

    // ---------------- tab switching and the editor do not change the sound ----------------
    {
        BuzzRigProcessor a, b;
        for (auto* p : {&a, &b}) {
            set(*p, P::kDlyOn, 1.0f);
            set(*p, P::kRevOn, 1.0f);
            set(*p, P::kChug, 60.0f);
            prepare(*p);
        }
        auto editor = std::make_unique<BuzzRigEditor>(b);
        auto* nav = firstOf<buzzrig::SignalChainNavBar>(*editor);
        g_allocs = 0;
        const auto ref = render(a, 60);
        const auto got = render(b, 60, [&](int block, juce::MidiBuffer&) { nav->onSelectTab(block % Nav::kTabs); });
        check(ref == got, "S1 output is bit-identical while tabs are switched");
    }

    // ---------------- MIDI Learn ----------------
    {
        BuzzRigProcessor proc, ref;
        prepare(proc);
        prepare(ref);
        auto& learn = proc.getMidiLearn();
        check(learn.arm(P::kOutputGain), "M1 arm a parameter");
        for (int protectedCc : {1, 11, 0, 32, 120, 123})
            render(proc, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(protectedCc, 100), 0); });
        check(learn.ccFor(P::kOutputGain) == -1 && learn.armedParam() == P::kOutputGain,
              "M2 CC1 / CC11 / bank / channel-mode messages never take an assignment");
        check(!learn.set(1, P::kOutputGain) && !learn.set(11, P::kAmpGain), "M3 a restored map cannot claim CC1 / CC11");
        render(proc, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(1, 0), 0); });
        render(ref, 8);
        learn.disarm();
        proc.performHousekeeping();
        check(get(proc, P::kWowPedal) < 0.5f, "M4 CC1 still drives the WOW pedal");

        // the learned value is heard in the very block that carries the CC, before any message-thread step
        BuzzRigProcessor x, y;
        prepare(x);
        prepare(y);
        x.getMidiLearn().arm(P::kOutputGain);
        const float target = y.getAPVTS().getParameter(P::kOutputGain)->convertFrom0to1(96.0f / 127.0f);
        g_allocs = 0;
        const auto viaCc = render(x, 20, [&](int block, juce::MidiBuffer& m) { if (block == 5) m.addEvent(cc(20, 96), 3); });
        const auto allocs = g_allocs.load();
        const auto viaParam = render(y, 20, [&](int block, juce::MidiBuffer&) { if (block == 5) set(y, P::kOutputGain, target); });
        check(viaCc == viaParam, "M5 learned CC = same audio as setting the parameter in that block");
        check(allocs == 0, "M6 no operator new in processBlock with MIDI Learn", juce::String(allocs));
        check(x.getMidiLearn().ccFor(P::kOutputGain) == 20 && std::abs(get(x, P::kOutputGain)) < 0.01f,
              "M7 assigned; parameter not yet published from the audio thread");
        x.performHousekeeping();
        check(std::abs(get(x, P::kOutputGain) - target) < 0.01f, "M8 housekeeping publishes the value to the parameter",
              juce::String(get(x, P::kOutputGain), 2));
        set(x, P::kOutputGain, -3.0f);
        const auto after = render(x, 2);
        check(std::abs(get(x, P::kOutputGain) + 3.0f) < 0.01f, "M9 after publishing, the parameter owns the value again");

        x.getMidiLearn().set(21, P::kOutputGain);
        check(x.getMidiLearn().ccFor(P::kOutputGain) == 21 && x.getMidiLearn().mappings().size() == 1, "M10 one CC per parameter");
        x.getMidiLearn().set(21, P::kPreFxSecOn);
        check(x.getMidiLearn().ccFor(P::kOutputGain) == -1 && x.getMidiLearn().ccFor(P::kPreFxSecOn) == 21, "M11 one parameter per CC");
        render(x, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(21, 0), 0); });
        x.performHousekeeping();
        check(get(x, P::kPreFxSecOn) < 0.5f, "M12 bool parameter: value < 64 = off");
        render(x, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(21, 127), 0); });
        x.performHousekeeping();
        check(get(x, P::kPreFxSecOn) > 0.5f, "M13 bool parameter: value >= 64 = on");

        // closed window: the map comes back with the project and works without any editor
        x.getMidiLearn().set(22, P::kPitchHq);
        const auto saved = stateOf(x);
        BuzzRigProcessor z;
        z.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        prepare(z);
        check(z.getMidiLearn().ccFor(P::kPreFxSecOn) == 21 && z.getMidiLearn().ccFor(P::kPitchHq) == 22, "M14 map restored with the state");
        const int liveLatency = z.getLatencySamples();
        render(z, 2, [&](int block, juce::MidiBuffer& m) { if (block == 0) m.addEvent(cc(22, 127), 0); });
        z.performHousekeeping();
        check(get(z, P::kPitchHq) > 0.5f && z.getLatencySamples() > liveLatency, "M15 closed window: CC switches HQ and PDC follows",
              juce::String(liveLatency) + " -> " + juce::String(z.getLatencySamples()));
        BuzzRigProcessor fresh;
        const auto plain = stateOf(fresh);
        z.setStateInformation(plain.getData(), static_cast<int>(plain.getSize()));
        check(z.getMidiLearn().mappings().empty(), "M16 a state without a map clears the previous one");

        // learn layer in the editor
        BuzzRigProcessor u;
        prepare(u);
        auto editor = std::make_unique<BuzzRigEditor>(u);
        auto* nav = firstOf<buzzrig::SignalChainNavBar>(*editor);
        auto* button = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
        auto* layer = firstOf<MidiLearnLayer>(*editor);
        check(button && layer && !layer->isVisible(), "M17 MIDI button; layer hidden by default");
        nav->onSelectTab(Nav::Amp);
        button->setToggleState(true, juce::sendNotificationSync);
        auto has = [&](const juce::String& id) {
            for (const auto& t : layer->targets()) if (t.paramId == id) return true;
            return false;
        };
        check(layer->isVisible() && has(P::kAmpGain) && has(P::kInputGain) && !has(P::kOdDrive),
              "M18 targets = controls of the open tab and the top bar", juce::String(static_cast<int>(layer->targets().size())));
        layer->onPick(P::kAmpGain, false);
        render(u, 1, [&](int, juce::MidiBuffer& m) { m.addEvent(cc(30, 64), 0); });
        u.performHousekeeping();
        nav->onSelectTab(Nav::Amp);
        bool tagged = false;
        for (const auto& t : layer->targets()) tagged = tagged || (t.paramId == P::kAmpGain && t.cc == 30);
        check(tagged, "M19 the assigned CC is shown on the control");
        if (argc > 1) writePng(*editor, shots.getChildFile("midi-learn.png"));
        check(has(P::kAmpChannel) && has(P::kStereoIn), "M19b amp channel switcher and input mode are targets");
        nav->onSelectTab(Nav::Pitch);
        check(has(P::kWowPedal) && has(P::kWowMode) && has(P::kWowMix) && has(P::kOctOn) && has(P::kOct1) && has(P::kPitchSecOn)
                  && !has(P::kPhsrRate), "M19c PITCH: WOW, OCT and the section switch are targets");
        nav->onSelectTab(Nav::Mod);
        check(has(P::kPhsrRate) && has(P::kPhsrOn) && has(P::kChrMix) && has(P::kPreFxSecOn) && !has(P::kWowPedal),
              "M19d MOD: Phaser, Chorus and the section switch are targets");
        if (argc > 1) writePng(*editor, shots.getChildFile("midi-learn-mod.png"));
        nav->onSelectTab(Nav::PreFx);
        check(has(P::kPitchSecOn) && !has(P::kWowPedal) && !has(P::kPhsrRate), "M19e PRE-FX: only its section switch");
        nav->onSelectTab(Nav::Amp);
        layer->onPick(P::kAmpGain, true);
        check(u.getMidiLearn().ccFor(P::kAmpGain) == -1, "M20 right-click forgets");
        layer->onPick(P::kAmpBass, false);
        button->setToggleState(false, juce::sendNotificationSync);
        check(!layer->isVisible() && u.getMidiLearn().armedParam().isEmpty(), "M21 closing learn mode disarms");
    }

    // ---------------- typed values and keyboard ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto typed = [&](const char* id, const juce::String& text, float expected, float tolerance) {
            const bool ok = editor->typeKnobValue(id, text);
            check(ok && std::abs(get(proc, id) - expected) <= tolerance, "N " + juce::String(id) + " <- \"" + text + "\"",
                  juce::String(get(proc, id), 3));
        };
        typed(P::kInputGain, "-3,5 dB", -3.5f, 0.01f);
        typed(P::kInputGain, "+12", 12.0f, 0.01f);
        typed(P::kInputGain, "999", 24.0f, 0.01f);
        typed(P::kRevHighCut, "4.5k", 4500.0f, 1.0f);
        typed(P::kDlyTime, "333 ms", 333.0f, 1.0f);
        typed(P::kApiHmfFreq, "3 kHz", 2.0f, 0.01f);
        typed(P::kNeveMidFreq, "1.6 kHz", 2.0f, 0.01f);
        typed(P::kSslLpf, "8 kHz", 8000.0f, 60.0f);
        typed(P::kSslHpf, "OUT", 16.0f, 4.0f);
        typed(P::kShimmerDecay, "7", 7.0f, 0.1f);
        set(proc, P::kInputGain, 2.0f);
        check(!editor->typeKnobValue(P::kInputGain, "loud") && std::abs(get(proc, P::kInputGain) - 2.0f) < 0.01f,
              "N11 text without a number changes nothing");

        juce::Slider* input = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* s = dynamic_cast<juce::Slider*>(child))
                    if (std::abs(s->getMaximum() - 24.0) < 0.01 && std::abs(s->getValue() - 2.0) < 0.01) input = s;
                find(*child);
            }
        };
        find(*editor);
        check(input != nullptr && input->getWantsKeyboardFocus(), "K1 knobs take keyboard focus");
        if (input) {
            input->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
            check(get(proc, P::kInputGain) > 2.0f, "K2 arrow key steps the value", juce::String(get(proc, P::kInputGain), 2));
            input->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            juce::Label* editing = nullptr;
            for (auto* child : input->getParentComponent()->getChildren())
                if (auto* l = dynamic_cast<juce::Label*>(child))
                    if (l->isBeingEdited()) editing = l;
            check(editing != nullptr, "K3 Return opens numeric entry");
            if (editing) {
                editing->getCurrentTextEditor()->setText("-6", false);
                editing->hideEditor(false);
                check(std::abs(get(proc, P::kInputGain) + 6.0f) < 0.01f, "K4 typed text is applied on commit");
            }
        }
    }

    // ---------------- Chug Sub Mix stops at 50 % (04-sub-limit, R8) ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kChugAdvSubMix, 70.0f);
        const auto before = stateOf(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* open = dynamic_cast<juce::Button*>(byId(*editor, "chugAdv"));
        if (open) { open->setToggleState(true, juce::dontSendNotification); open->onClick(); }
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.4, false); // timers and async updates (macOS)
        juce::Slider* s = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* k = dynamic_cast<juce::Slider*>(child))
                    if (k->getTooltip().startsWith("SUB MIX")) s = k;
                find(*child);
            }
        };
        find(*editor);
        check(open != nullptr && s != nullptr, "SM1 Sub Mix knob found");
        check(get(proc, P::kChugAdvSubMix) == 70.0f && stateOf(proc) == before,
              "SM2 opening the editor does not rewrite Sub Mix 70 %", juce::String(get(proc, P::kChugAdvSubMix)));
        if (s) {
            check(s->getMinimum() == 0.0 && s->getMaximum() == 50.0 && s->getValue() == 50.0, "SM3 knob is 0..50 and shows 50",
                  juce::String(s->getMaximum()) + " / " + juce::String(s->getValue()));
            auto readout = [&](const juce::String& text) {
                for (auto* child : s->getParentComponent()->getChildren())
                    if (auto* l = dynamic_cast<juce::Label*>(child))
                        if (l->getText() == text) return true;
                return false;
            };
            check(readout("50%") && !readout("70%"), "SM4 readout shows 50%, not 70%");
            const auto now = juce::Time::getCurrentTime();
            auto event = [&](int seconds) {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {10.0f, 10.0f}, juce::ModifierKeys(), 0.0f,
                                        0.0f, 0.0f, 0.0f, 0.0f, s, s, now + juce::RelativeTime::seconds(seconds), {10.0f, 10.0f},
                                        now, 1, false);
            };
            s->mouseWheelMove(event(0), {0.0f, 0.5f, false, false, false});
            s->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
            check(get(proc, P::kChugAdvSubMix) == 70.0f, "SM5 wheel / arrow up at the top keep the stored 70 %",
                  juce::String(get(proc, P::kChugAdvSubMix)));
            s->mouseWheelMove(event(1), {0.0f, -0.5f, false, false, false});
            check(get(proc, P::kChugAdvSubMix) < 50.0f, "SM6 wheel down writes a value below 50");
            editor->typeKnobValue(P::kChugAdvSubMix, "80");
            check(get(proc, P::kChugAdvSubMix) == 50.0f, "SM7 typed 80 is limited to 50", juce::String(get(proc, P::kChugAdvSubMix)));
            editor->typeKnobValue(P::kChugAdvSubMix, "30 %");
            check(get(proc, P::kChugAdvSubMix) == 30.0f && readout("30%"), "SM8 typed 30 is applied",
                  juce::String(get(proc, P::kChugAdvSubMix)));
            set(proc, P::kChugAdvSubMix, 70.0f);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.1, false);
            check(s->getValue() == 50.0 && get(proc, P::kChugAdvSubMix) == 70.0f, "SM9 automation above 50 parks the knob at 50 only");
            s->mouseDoubleClick(event(2));
            check(get(proc, P::kChugAdvSubMix) == 0.0f, "SM10 double click resets to 0 %", juce::String(get(proc, P::kChugAdvSubMix)));
        }
    }

    // ---------------- Chug Sub Mix knob only for projects that use it (04-sub-remove, R10) ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        std::unique_ptr<BuzzRigEditor> editor;
        juce::Slider* sub = nullptr;
        auto pump = [] { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.4, false); };
        auto open = [&] {
            editor.reset();
            editor = std::make_unique<BuzzRigEditor>(proc);
            auto* adv = dynamic_cast<juce::Button*>(byId(*editor, "chugAdv"));
            if (adv) { adv->setToggleState(true, juce::dontSendNotification); adv->onClick(); }
            sub = nullptr;
            std::function<void(juce::Component&)> find = [&](juce::Component& c) {
                for (auto* child : c.getChildren()) {
                    if (auto* k = dynamic_cast<juce::Slider*>(child))
                        if (k->getTooltip().startsWith("SUB MIX")) sub = k;
                    find(*child);
                }
            };
            find(*editor);
            pump();
        };
        // Knobs of the overlay: `n` shown, evenly spread over the panel, nothing overlapping, titles follow the knobs.
        auto layout = [&](int n) {
            auto* panel = sub->getParentComponent();
            std::vector<juce::Slider*> knobs;
            std::vector<juce::Component*> parts;
            int subTitles = 0;
            for (auto* child : panel->getChildren()) {
                if (!child->isVisible()) continue;
                parts.push_back(child);
                if (auto* k = dynamic_cast<juce::Slider*>(child)) knobs.push_back(k);
                if (auto* l = dynamic_cast<juce::Label*>(child))
                    if (l->getText() == "SUB MIX") ++subTitles;
            }
            bool ok = static_cast<int>(knobs.size()) == n && subTitles == (n == 5 ? 1 : 0);
            for (size_t i = 0; ok && i < knobs.size(); ++i)
                ok = std::abs(knobs[i]->getBounds().getCentreX() - (2 * static_cast<int>(i) + 1) * panel->getWidth() / (2 * n)) <= 1;
            for (size_t i = 0; ok && i < parts.size(); ++i)
                for (size_t j = i + 1; ok && j < parts.size(); ++j)
                    ok = !parts[i]->getBounds().intersects(parts[j]->getBounds());
            return ok;
        };
        auto load = [&](float subValue) {
            BuzzRigProcessor other;
            set(other, P::kChugAdvSubMix, subValue);
            juce::MemoryBlock block;
            other.getStateInformation(block);
            proc.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
            pump();
        };
        auto shot = [&](const char* name) {
            if (shots != juce::File()) writePng(*editor, shots.getChildFile(name));
        };

        auto before = stateOf(proc);
        open();
        check(sub != nullptr && !sub->isVisible() && layout(4), "SV1 Sub 0 %: no knob, four knobs spread evenly");
        check(stateOf(proc) == before, "SV2 opening the editor at 0 % changes nothing");
        shot("chugadv-buzzrig-sub0.png");
        if (sub) {
            set(proc, P::kChugAdvSubMix, 30.0f);
            pump();
            check(sub->isVisible() && layout(5), "SV3 automation above 0 shows the knob");
            before = stateOf(proc);
            open();
            check(sub->isVisible() && layout(5) && stateOf(proc) == before, "SV4 Sub 30 %: knob shown at open, nothing changes");
            shot("chugadv-buzzrig-sub30.png");
            set(proc, P::kChugAdvSubMix, 0.0f);
            pump();
            check(sub->isVisible() && layout(5), "SV5 turned down to 0 % the knob stays until the window closes");
            open();
            check(!sub->isVisible() && layout(4), "SV6 reopened at 0 % the knob is gone");
            load(30.0f);
            check(sub->isVisible() && layout(5), "SV7 state with 30 % loaded into the open window shows the knob");
            load(0.0f);
            check(!sub->isVisible() && layout(4), "SV8 state with 0 % loaded into the open window hides it");
            set(proc, P::kChugAdvSubMix, 30.0f);
            pump();
            proc.setCurrentProgram((proc.getCurrentProgram() + 1) % proc.getNumPrograms());
            pump();
            check(!sub->isVisible() && layout(4), "SV9 factory preset (Sub 0 %) hides the knob");
        }
    }

    // ---------------- window scale ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        editor->setVisible(true); // hit testing needs a visible root
        for (int pct : {150, 200, 100}) {
            editor->setUiScale(pct);
            check(editor->getWidth() == 1140 * pct / 100 && editor->getHeight() == 780 * pct / 100,
                  "Z window size at " + juce::String(pct) + " %", editor->getBounds().toString());
            // the control under a scaled point is the same control
            auto* scaleButton = byId(*editor, "uiScale");
            const auto centre = editor->getLocalArea(scaleButton, scaleButton->getLocalBounds()).getCentre();
            check(editor->getComponentAt(centre) == scaleButton, "Z hit test at " + juce::String(pct) + " %", centre.toString());
            auto* nav = firstOf<Nav>(*editor);
            bool onBar = true;
            for (int i = 0; i < Nav::kTabs; ++i) {
                const auto at = nav->getSlotBounds(i).getCentre().toInt();
                onBar = onBar && editor->getComponentAt(editor->getLocalPoint(nav, at)) == nav;
            }
            check(onBar, "Z all eleven buttons are hit at " + juce::String(pct) + " %");
            if (argc > 1) writePng(*editor, shots.getChildFile("scale-" + juce::String(pct) + ".png"));
        }
        editor->setUiScale(150);
        const auto saved = stateOf(proc);
        editor.reset();
        BuzzRigProcessor other;
        other.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        auto reopened = std::make_unique<BuzzRigEditor>(other);
        check(reopened->getWidth() == 1710, "Z4 scale restored with the project", juce::String(reopened->getWidth()));
    }

    // ---------------- user presets ----------------
    {
        BuzzRigProcessor proc;
        prepare(proc);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        set(proc, P::kDriveLayout, 1.0f);
        set(proc, P::kDriveSel, 3.0f);
        set(proc, P::kFuzzOn, 1.0f);
        set(proc, P::kAmpGain, 8.5f);
        set(proc, P::kShimmerMix, 61.0f);
        const auto file = temp.getChildFile("rig.buzzpreset");
        editor->saveUserPresetFile(file);
        check(file.existsAsFile(), "P1 preset saved");
        set(proc, P::kDriveLayout, 0.0f);
        set(proc, P::kAmpGain, 2.0f);
        set(proc, P::kShimmerMix, 5.0f);
        proc.getMidiLearn().set(40, P::kAmpBass);
        editor->setUiScale(150);
        editor->loadUserPresetFile(file);
        check(get(proc, P::kDriveLayout) > 0.5f && std::abs(get(proc, P::kAmpGain) - 8.5f) < 0.01f
                  && std::abs(get(proc, P::kShimmerMix) - 61.0f) < 0.5f, "P2 preset restores the rig");
        check(proc.getMidiLearn().ccFor(P::kAmpBass) == 40 && proc.getUiScalePercent() == 150, "P3 MIDI map and scale are kept");

        const auto good = file.loadFileAsString();
        auto rejected = [&](const juce::String& name, const juce::String& content) {
            const auto bad = temp.getChildFile(name + ".buzzpreset");
            bad.replaceWithText(content);
            set(proc, P::kAmpGain, 3.0f);
            const auto before = stateOf(proc);
            const auto error = proc.loadUserPreset(bad);
            check(error.isNotEmpty() && stateOf(proc) == before, "P rejected without any change: " + name, error);
        };
        rejected("garbage", "not xml at all");
        rejected("foreign", "<OTHER/>");
        rejected("newer", good.replace("t3kStateVersion=\"7\"", "t3kStateVersion=\"8\""));
        rejected("nan", good.replaceFirstOccurrenceOf("value=\"", "value=\"nan"));
        rejected("missing-model", good.replace("<CAB_SLOTS>",
                 "<PEDAL_NAM filePath=\"/no/such/model.nam\" displayName=\"gone\"/><CAB_SLOTS>"));

        // a factory preset must not inherit Studio drive / Fuzz / Studio gate from the previous rig
        set(proc, P::kKgOn, 1.0f);
        set(proc, P::kDoublerLayout, 1.0f);
        proc.setCurrentProgram(0);
        check(get(proc, P::kDriveLayout) < 0.5f && get(proc, P::kFuzzOn) < 0.5f && get(proc, P::kKgOn) < 0.5f
                  && get(proc, P::kDoublerLayout) < 0.5f, "P9 factory preset resets the new switches");
    }

    // ---------------- readouts ----------------
    {
        using Area = BuzzRigProcessor::Area;
        BuzzRigProcessor proc;
        prepare(proc);
        set(proc, P::kOdOn, 1.0f);
        set(proc, P::kDrtOn, 1.0f);
        check(proc.describeOversampling(Area::Drive) == "OD 4x + DRT 4x", "R1 Legacy drive", proc.describeOversampling(Area::Drive));
        set(proc, P::kDriveLayout, 1.0f);
        set(proc, P::kDriveSel, 2.0f);
        set(proc, P::kGrindOn, 1.0f);
        set(proc, P::kGrindMode, 0.0f);
        check(proc.describeOversampling(Area::Drive) == "GRIND 1x", "R2 Studio: only the selected pedal; Pre-EQ has no OS",
              proc.describeOversampling(Area::Drive));
        set(proc, P::kGrindMode, 1.0f);
        check(proc.describeOversampling(Area::Drive) == "GRIND 4x", "R3 saturating Grind", proc.describeOversampling(Area::Drive));
        set(proc, P::kEqMode, 2.0f);
        check(proc.describeOversampling(Area::Eq) == "SSL 2x", "R4 console EQ");
        check(proc.describeOversampling(Area::Amp) == "AMP 1x", "R5 built-in amp");

        set(proc, P::kPitchHq, 1.0f);
        proc.performHousekeeping();
        render(proc, 40);
        auto editor = std::make_unique<BuzzRigEditor>(proc);
        auto* strip = firstOf<buzzrig::StatusStrip>(*editor);
        check(strip != nullptr && strip->cell(1).startsWith(juce::String(proc.getLatencySamples()) + " smp"),
              "R6 PDC readout = reported latency", strip ? strip->cell(1) : juce::String());
        check(proc.getCpuLoad() > 0.0f && proc.getCpuLoad() < 1.0f, "R7 CPU load measured", juce::String(proc.getCpuLoad() * 100.0f, 2) + " %");
        check(strip != nullptr && strip->cell(3).startsWith("DI -") && strip->cell(3).endsWith("KEY --"), "R8 DI / Key readout",
              strip ? strip->cell(3) : juce::String());
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
