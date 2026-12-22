// buzzrig_pedal_ui_test — v3 card 05-pedal-ui: Pedal NAM controls and typed local-file loading in the BuzzRig editor, headless.
// Real editor + real processor, synthetic models, no network, no modal file chooser (the chooser callback calls
// BuzzRigEditor::loadLocalModelFile, which is what is driven here). Optional argv[1]: PNG snapshot of the Pre-FX page,
// argv[2]: PNG snapshot of the Amp page.
//
// Code inside #ifndef PEDAL_UI_BASELINE uses the API added by this card; the rest compiles against the pre-card code and was
// run on it as the baseline (see iterations/05-pedal-ui.md). Exit code 0 = all PASS.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/HardwareWidgets.h"

#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <cmath>
#include <functional>
#include <iostream>
#include <memory>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
float getParam(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void setParam(BuzzRigProcessor& p, const char* id, float v) {
    if (auto* prm = p.getAPVTS().getParameter(id)) prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
bool pump(const std::function<bool()>& done, int timeoutMs = 6000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
    }
    return true;
}
void settle(int ms) { pump([] { return false; }, ms); }

juce::File writeLinearModel(const juce::File& dir, const juce::String& name, int taps, float scale, uint32_t seed) {
    juce::String w;
    uint32_t s = seed;
    for (int i = 0; i < taps; ++i) {
        s = s * 1664525u + 1013904223u;
        const double r = (static_cast<double>(s >> 8) / 16777216.0 - 0.5) * 2.0;
        w += (i ? "," : "") + juce::String(r * scale * std::exp(-4.0 * i / taps), 8);
    }
    const auto f = dir.getChildFile(name);
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":" + juce::String(taps) +
                      ",\"bias\":false},\"weights\":[" + w + "],\"sample_rate\":48000.0}");
    return f;
}
juce::File writeIr(const juce::File& dir, const juce::String& name) {
    constexpr int n = 2048;
    juce::AudioBuffer<float> b(1, n);
    for (int i = 0; i < n; ++i) b.setSample(0, i, (i == 0 ? 1.0f : 0.1f * std::sin(0.37f * i)) * std::exp(-4.0f * i / n));
    const auto f = dir.getChildFile(name);
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, n); }
    return f;
}

juce::Component* findById(juce::Component& c, const juce::String& id) {
    for (int i = 0; i < c.getNumChildComponents(); ++i) {
        auto* ch = c.getChildComponent(i);
        if (ch->getComponentID() == id) return ch;
        if (auto* d = findById(*ch, id)) return d;
    }
    return nullptr;
}
template <class T> T* byId(juce::Component& root, const juce::String& id) {
    return dynamic_cast<T*>(findById(root, id));
}
template <class T> T* firstOf(juce::Component& c) {
    for (int i = 0; i < c.getNumChildComponents(); ++i) {
        if (auto* t = dynamic_cast<T*>(c.getChildComponent(i))) return t;
        if (auto* d = firstOf<T>(*c.getChildComponent(i))) return d;
    }
    return nullptr;
}
bool visibleInEditor(juce::Component& c, juce::Component& ed) {
    for (auto* p = &c; p != nullptr; p = p->getParentComponent()) {
        if (p == &ed) return true;   // the editor itself is never shown in a headless run
        if (!p->isVisible()) return false;
    }
    return false;
}
void writePng(juce::Component& c, const char* path) {
    const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
    juce::File f(path);
    juce::FileOutputStream out(f);
    out.setPosition(0); out.truncate();
    juce::PNGImageFormat().writeImageToStream(img, out);
    std::cout << "snapshot " << f.getFullPathName() << "\n";
}
// This test puts real windows on screen. AppKit animates their appearance / closing on a background thread, and one such
// animation still running when main() returns crashed the exiting routing test (SIGSEGV in _NSWindowTransformAnimation).
// Switch the animations off for this process only (registration domain: in memory, nothing is written to disk).
void disableWindowAnimations() {
    const id defaults = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(objc_getClass("NSUserDefaults"), sel_registerName("standardUserDefaults"));
    const void* keys[] = {CFSTR("NSAutomaticWindowAnimationsEnabled")};
    const void* values[] = {kCFBooleanFalse};
    const auto dict = CFDictionaryCreate(nullptr, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    reinterpret_cast<void (*)(id, SEL, CFDictionaryRef)>(objc_msgSend)(defaults, sel_registerName("registerDefaults:"), dict);
    CFRelease(dict);
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    disableWindowAnimations();
    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("buzzrig_pedal_ui_test-" + juce::Uuid().toString());
    dir.createDirectory();
    const juce::ScopeGuard removeDir { [&dir] { dir.deleteRecursively(); } };
    const auto namP = writeLinearModel(dir, "Pedal One.nam", 300, 0.6f, 11);
    const auto namA = writeLinearModel(dir, "Amp One.nam", 400, 0.5f, 22);
    const auto namC = writeLinearModel(dir, "Amp Cab One.nam", 500, 0.5f, 33);
    const auto irA  = writeIr(dir, "Cab One.wav");

    BuzzRigProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.setNonRealtime(true);
    proc.prepareToPlay(48000.0, 512);
    proc.performHousekeeping();

    juce::MemoryBlock stateNoEditor;
    proc.getStateInformation(stateNoEditor);

    auto editor = std::make_unique<buzzrig::BuzzRigEditor>(proc);
    editor->setSize(1140, 780);
    auto* nav = firstOf<buzzrig::SignalChainNavBar>(*editor);
    check(nav != nullptr, "editor has the signal chain bar");
    if (!nav) return 1;
    nav->onSelectTab(buzzrig::SignalChainNavBar::Drive); // the Pedal NAM strip is here
    settle(120);

    std::cout << "== U. Pedal NAM strip on the Pre-FX page\n";
    auto* onBtn   = byId<juce::Button>(*editor, "pedalNamOn");
    auto* label   = byId<juce::Label>(*editor, "pedalNamStatus");
    auto* loadBtn = byId<juce::Button>(*editor, "pedalNamLoad");
    auto* t3kBtn  = byId<juce::Button>(*editor, "pedalNamT3k");
    auto* clrBtn  = byId<juce::Button>(*editor, "pedalNamClear");
    auto* inSl    = byId<juce::Slider>(*editor, "pedalNamIn");
    auto* outSl   = byId<juce::Slider>(*editor, "pedalNamOut");
    check(onBtn && label && loadBtn && t3kBtn && clrBtn && inSl && outSl, "U1 strip has On, status, Load, Browse, Clear, In, Out");
    if (onBtn && label && loadBtn && t3kBtn && clrBtn && inSl && outSl) {
        for (auto* c : std::vector<juce::Component*>{onBtn, label, loadBtn, t3kBtn, inSl, outSl}) {
            check(visibleInEditor(*c, *editor) && editor->getLocalBounds().contains(c->getScreenBounds() - editor->getScreenPosition()),
                  "U2 visible and inside the editor: " + c->getComponentID());
        }
        // no overlap between strip controls
        std::vector<juce::Component*> all{onBtn, label, loadBtn, t3kBtn, inSl, outSl};
        bool overlap = false;
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t j = i + 1; j < all.size(); ++j)
                if (all[i]->getScreenBounds().intersects(all[j]->getScreenBounds())) overlap = true;
        check(!overlap, "U3 strip controls do not overlap each other");
        // the strip sits below the four pedal cards (cards end at stage y 460)
        check(label->getScreenY() - editor->getScreenY() >= 154 + 460, "U4 strip is below the pedal cards", juce::String(label->getScreenY() - editor->getScreenY()));
        check(label->getText().containsIgnoreCase("no ") || label->getText().containsIgnoreCase("empty"), "U5 empty slot is stated", label->getText());
        check(!clrBtn->isVisible(), "U6 Clear hidden while the slot is empty");

        // parameter binding both ways
        setParam(proc, P::kPedalNamOn, 1.0f); settle(80);
        check(onBtn->getToggleState(), "U7 automation pedalNamOn=1 moves the button");
        onBtn->setToggleState(false, juce::sendNotificationSync);
        check(getParam(proc, P::kPedalNamOn) < 0.5f, "U8 button edit reaches pedalNamOn");
        inSl->setValue(6.0, juce::sendNotificationSync);
        outSl->setValue(-3.0, juce::sendNotificationSync);
        check(std::abs(getParam(proc, P::kPedalNamIn) - 6.0f) < 0.06f && std::abs(getParam(proc, P::kPedalNamOut) + 3.0f) < 0.06f,
              "U9 In/Out sliders reach pedalNamIn/Out (dB)");
        setParam(proc, P::kPedalNamIn, -9.0f);
        settle(60);
        check(std::abs(inSl->getValue() + 9.0) < 0.06, "U10 automation moves the In slider");
        check(std::abs(inSl->getMinimum() + 24.0) < 1e-6 && std::abs(inSl->getMaximum() - 24.0) < 1e-6, "U11 In range is -24..+24 dB");
        setParam(proc, P::kPedalNamIn, 0.0f); setParam(proc, P::kPedalNamOut, 0.0f);
    }

#ifndef PEDAL_UI_BASELINE
    std::cout << "== L. Typed local load\n";
    using buzzrig::ModelKind;
    auto loadLocal = [&](ModelKind k, int slot, const juce::File& f, const std::function<bool()>& done) {
        editor->loadLocalModelFile(k, slot, f);
        const bool ok = pump(done);
        settle(80);
        return ok;
    };
    if (onBtn && label && clrBtn) {
        setParam(proc, P::kPedalNamOn, 0.0f);
        const bool ok = loadLocal(ModelKind::Pedal, 0, namP, [&] { return proc.getPedalNamInfo().hasModel; });
        check(ok, "L1 local Pedal load lands in the Pedal NAM slot");
        check(getParam(proc, P::kPedalNamOn) > 0.5f && onBtn->getToggleState(), "L2 successful load switches the pedal on and the button follows");
        check(label->getText().contains("Pedal One"), "L3 status shows the model name", label->getText());
        check(clrBtn->isVisible(), "L4 Clear visible with a model");
        for (int c = 0; c < 4; ++c)
            if (proc.getNamSlotInfo(c).hasModel) check(false, "L5 Amp slots untouched by a Pedal load", "slot " + juce::String(c));
        check(true, "L5 Amp slots untouched by a Pedal load (checked)");
        const auto info = proc.getPedalNamInfo();
        check(info.gear == "pedal", "L6 slot metadata gear = pedal", info.gear);

        setParam(proc, P::kPedalNamOn, 0.0f); settle(80);
        check(label->getText().containsIgnoreCase("bypass") || label->getText().containsIgnoreCase("off"), "L7 off state is stated while a model is loaded", label->getText());
        setParam(proc, P::kPedalNamOn, 1.0f); settle(80);

        // rejected: WAV into the pedal slot; previous model and its label stay, error is shown
        editor->loadLocalModelFile(ModelKind::Pedal, 0, irA);
        pump([&] { return label->getText().containsIgnoreCase("fail") || label->getText().containsIgnoreCase("not"); }, 3000);
        settle(100);
        check(proc.getPedalNamInfo().hasModel && proc.getPedalNamInfo().displayName.contains("Pedal One"), "L8 rejected file keeps the previous Pedal model");
        check(label->getText().isNotEmpty() && !label->getText().contains("Pedal One: "), "L9 rejected load shows an error in the strip", label->getText());
        // a following successful load clears the error
        loadLocal(ModelKind::Pedal, 0, namP, [&] { return false; });
        check(label->getText().contains("Pedal One") && !label->getText().containsIgnoreCase("fail"), "L10 next good load clears the error", label->getText());

        // Clear
        clrBtn->onClick();
        settle(120);
        check(!proc.getPedalNamInfo().hasModel && !clrBtn->isVisible(), "L11 Clear empties the slot and hides itself");
        check(label->getText().containsIgnoreCase("no ") || label->getText().containsIgnoreCase("empty"), "L12 label returns to the empty text", label->getText());
    }

    // other kinds route to their own slot only
    {
        const int ch = (int) std::lround(getParam(proc, P::kAmpChannel));
        loadLocal(ModelKind::Amp, ch, namA, [&] { return proc.getNamSlotInfo(ch).hasModel; });
        check(proc.getNamSlotInfo(ch).hasModel && !proc.getNamSlotInfo(ch).isAmpCab && !proc.getPedalNamInfo().hasModel, "L13 local Amp load: Amp slot only");
        loadLocal(ModelKind::AmpCab, ch, namC, [&] { return proc.getNamSlotInfo(ch).isAmpCab; });
        check(proc.getNamSlotInfo(ch).isAmpCab && !proc.getPedalNamInfo().hasModel, "L14 local Amp+Cab load: Amp slot flagged amp-cab");
        check(proc.isAmpCabOfferPending() || getParam(proc, P::kCabSecOn) < 0.5f, "L15 Amp+Cab load raises the Cab offer (or already applied)");
        loadLocal(ModelKind::IR, 1, irA, [&] { return proc.getCabSlotInfo(1).isCustomIr; });
        check(proc.getCabSlotInfo(1).isCustomIr && !proc.getPedalNamInfo().hasModel, "L16 local IR load: Cab B slot only");
        for (auto* m = juce::ModalComponentManager::getInstance(); m->getNumModalComponents() > 0;) { m->getModalComponent(0)->exitModalState(2); settle(50); }
    }
#endif

    // The UI never writes state by itself.
    {
        auto fresh = std::make_unique<BuzzRigProcessor>();
        juce::MemoryBlock a, b;
        fresh->getStateInformation(a);
        {
            auto ed2 = std::make_unique<buzzrig::BuzzRigEditor>(*fresh);
            ed2->setSize(1140, 780);
            settle(200);
        }
        fresh->getStateInformation(b);
        check(a == b, "S1 opening and closing the editor does not change the saved state");
    }

    if (argc > 1) { nav->onSelectTab(buzzrig::SignalChainNavBar::Drive); settle(150); writePng(*editor, argv[1]); }
    if (argc > 2) { nav->onSelectTab(buzzrig::SignalChainNavBar::Amp); settle(150); writePng(*editor, argv[2]); }
    editor.reset();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
