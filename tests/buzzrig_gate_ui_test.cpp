// buzzrig_gate_ui_test — Studio Gate strip of the BuzzRig editor (08-gate-ui), headless.
// Creates the real editor, drives kgOn / kgMode / kgDetector through APVTS (as host automation does) and feeds
// Key blocks through processBlock; checks that the widgets follow, that editor edits reach the parameters and
// optionally writes a PNG snapshot (argv[1]).
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/HardwareWidgets.h"

#include <CoreFoundation/CoreFoundation.h>

#include <functional>
#include <iostream>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << "\n";
    ok ? ++g_pass : ++g_fail;
}
void setParam(BuzzRigProcessor& p, const char* id, float v) {
    if (auto* prm = p.getAPVTS().getParameter(id))
        prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
template <typename T> T* findChild(juce::Component& c) {
    for (int i = 0; i < c.getNumChildComponents(); ++i) { // controls live on the editor's canvas (16-tabs)
        if (auto* t = dynamic_cast<T*>(c.getChildComponent(i))) return t;
        if (auto* d = findChild<T>(*c.getChildComponent(i))) return d;
    }
    return nullptr;
}
juce::ComboBox* findModeBox(juce::Component& c) {
    for (int i = 0; i < c.getNumChildComponents(); ++i) {
        if (auto* cb = dynamic_cast<juce::ComboBox*>(c.getChildComponent(i)))
            if (cb->getNumItems() == 2 && cb->getItemText(0) == "Gate" && cb->getItemText(1) == "Expander") return cb;
        if (auto* d = findModeBox(*c.getChildComponent(i))) return d;
    }
    return nullptr;
}
// Lets the main run loop (JUCE timers / async updates) run for ~ms. macOS only: [NSApp run] returns at once in a
// process that never finished launching, so the run loop is pumped directly.
void pump(int ms) {
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, ms * 0.001, false);
}

void runKeyBlocks(BuzzRigProcessor& p, float keyAmp, int blocks) {
    juce::AudioBuffer<float> host(4, 512);   // Main L/R + Key L/R
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b) {
        host.clear();
        for (int i = 0; i < 512; ++i) {
            const float s = 0.05f * std::sin(0.05f * static_cast<float>(i));
            host.setSample(0, i, s); host.setSample(1, i, s);
            host.setSample(2, i, keyAmp * std::sin(0.3f * static_cast<float>(i))); host.setSample(3, i, host.getSample(2, i));
        }
        p.processBlock(host, midi);
    }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    BuzzRigProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.inputBuses.getReference(1) = juce::AudioChannelSet::stereo();
    proc.setBusesLayout(layout);
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.setNonRealtime(true);
    proc.prepareToPlay(48000.0, 512);
    setParam(proc, P::kGateThresh, -96.0f);

    auto editor = std::make_unique<buzzrig::BuzzRigEditor>(proc);
    auto* mode = findModeBox(*editor);
    auto* status = findChild<buzzrig::KeyStatusIndicator>(*editor);
    check(mode != nullptr && status != nullptr, "editor has the mode selector and the Key indicator");
    if (!mode || !status) return 1;
    check(mode->getSelectedId() == 1, "default: selector shows Gate (kgMode = 0)");
    check(status->getStatus() == buzzrig::KeyStatus::StudioOff, "default: Studio Gate off");

    auto step = [&](const std::function<void()>& f) { f(); pump(150); };
    step([&] { setParam(proc, P::kKgMode, 1.0f); });
    step([&] {
        check(mode->getSelectedId() == 2, "automation kgMode=Expander moves the selector");
        mode->setSelectedId(1, juce::sendNotificationSync);
        check(proc.getAPVTS().getRawParameterValue(P::kKgMode)->load() < 0.5f, "selector edit sets kgMode back to Gate");
        mode->setSelectedId(2, juce::sendNotificationSync);
        check(proc.getAPVTS().getRawParameterValue(P::kKgMode)->load() > 0.5f, "selector edit sets kgMode = Expander");
        setParam(proc, P::kKgOn, 1.0f);
        runKeyBlocks(proc, 0.0f, 4);
    });
    step([&] {
        check(status->getStatus() == buzzrig::KeyStatus::DetectorInternal, "Studio on, Internal detector: DETECTOR DI");
        status->onClick();                       // click -> Key-Input
        check(proc.getAPVTS().getRawParameterValue(P::kKgDetector)->load() > 0.5f, "indicator click selects Key-Input");
        runKeyBlocks(proc, 0.0f, 4);
    });
    step([&] {
        check(status->getStatus() == buzzrig::KeyStatus::KeySilent, "Key bus connected, silent: KEY SILENT");
        runKeyBlocks(proc, 0.2f, 4);
    });
    step([&] {
        check(status->getStatus() == buzzrig::KeyStatus::KeyActive, "Key signal: KEY IN");
        runKeyBlocks(proc, 0.0f, 4);
    });
    // ~300 ms of quiet before the indicator falls back to KEY SILENT (no flicker between notes)
    step([&] { check(status->getStatus() == buzzrig::KeyStatus::KeyActive, "short pause keeps KEY IN (debounce)"); runKeyBlocks(proc, 0.0f, 4); });
    for (int i = 0; i < 3; ++i) step([&] { runKeyBlocks(proc, 0.0f, 4); });
    step([&] { check(status->getStatus() == buzzrig::KeyStatus::KeySilent, "long silence returns to KEY SILENT"); });
    if (argc > 1) {
        editor->setSize(1140, 780);
        const auto img = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        juce::File f(argv[1]);
        juce::FileOutputStream out(f);
        out.setPosition(0); out.truncate();
        juce::PNGImageFormat().writeImageToStream(img, out);
        std::cout << "snapshot " << f.getFullPathName() << "\n";
    }
    editor.reset();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
