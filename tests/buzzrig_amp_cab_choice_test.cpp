// buzzrig_amp_cab_choice_test — v3 card 05-amp-cab-choice: the remembered Amp+Cab behaviour (Ask / Switch Cab off / Keep Cab)
// as a control on the Amp page of the BuzzRig editor, headless. Real editor + real processor, synthetic models, no modal file
// chooser (loadLocalModelFile is the chooser's callback). Optional argv[1]: PNG snapshot of the Amp page.
//
// Code inside #ifndef ACC_BASELINE uses the API added by this card; the rest compiles against the pre-card code and was
// run on it as the baseline (see iterations/05-amp-cab-choice.md). Exit code 0 = all PASS.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/ui/HardwareWidgets.h"

#include <CoreFoundation/CoreFoundation.h>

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

struct HostSpy : juce::AudioProcessorListener {
    int nonParam = 0, params = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++params; }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { if (d.nonParameterStateChanged) ++nonParam; }
};
juce::Component* findById(juce::Component& c, const juce::String& id) {
    for (int i = 0; i < c.getNumChildComponents(); ++i) {
        auto* ch = c.getChildComponent(i);
        if (ch->getComponentID() == id) return ch;
        if (auto* d = findById(*ch, id)) return d;
    }
    return nullptr;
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
        if (p == &ed) return true;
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
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    using buzzrig::ModelKind;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig_amp_cab_choice_test");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto namA = writeLinearModel(dir, "Amp One.nam", 400, 0.5f, 22);
    const auto namC = writeLinearModel(dir, "Amp Cab One.nam", 500, 0.5f, 33);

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
    nav->onSelectTab(2); // Amp
    settle(120);

    auto* mcm = juce::ModalComponentManager::getInstance();
    auto closeDialogs = [&] { while (mcm->getNumModalComponents() > 0) mcm->getModalComponent(0)->exitModalState(2); settle(60); };
    auto ampCab = [&] { editor->loadLocalModelFile(ModelKind::AmpCab, 0, namC); pump([&] { return proc.getNamSlotInfo(0).hasModel; }); settle(150); };

    std::cout << "== U. Control on the Amp page\n";
    auto* btn = dynamic_cast<juce::Button*>(findById(*editor, "ampCabChoice"));
    check(btn != nullptr, "U1 Amp page has the Amp+Cab behaviour control");
    if (!btn) { std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n"; return 1; }
    check(visibleInEditor(*btn, *editor) && editor->getLocalBounds().contains(btn->getScreenBounds() - editor->getScreenPosition()),
          "U2 visible and inside the editor");
    bool overlap = false;
    for (auto* id : {"ampLoadFile"})
        if (auto* o = findById(*editor, id)) overlap |= o->getScreenBounds().intersects(btn->getScreenBounds());
    auto* amp = btn->getParentComponent();
    for (int i = 0; i < amp->getNumChildComponents(); ++i) {
        auto* o = amp->getChildComponent(i);
        if (o != btn && o->isVisible() && o->getBoundsInParent().intersects(btn->getBoundsInParent())) overlap = true;
    }
    check(!overlap, "U3 control does not overlap any sibling on the Amp page");
    check(btn->getButtonText() == "CAB: ASK", "U4 new instance shows the default (Ask)", btn->getButtonText());
    check(btn->getTooltip().isNotEmpty(), "U5 control explains itself (tooltip)");

#ifndef ACC_BASELINE
    using buzzrig::AmpCabChoice;
    HostSpy spy;
    proc.addListener(&spy);

    std::cout << "== C. Behaviour\n";
    editor->applyAmpCabChoice(AmpCabChoice::DisableCab);
    check(proc.getAmpCabChoice() == AmpCabChoice::DisableCab && btn->getButtonText() == "CAB: OFF", "C1 'always off' stored, label follows", btn->getButtonText());
    check(spy.nonParam == 1, "C2 host told the (non-parameter) session state changed", juce::String(spy.nonParam));
    editor->applyAmpCabChoice(AmpCabChoice::DisableCab);
    check(spy.nonParam == 1, "C3 re-selecting the same choice does not dirty the session");
    ampCab();
    check(!proc.isAmpCabOfferPending() && mcm->getNumModalComponents() == 0 && getParam(proc, P::kCabSecOn) < 0.5f && proc.isCabAutoDisabled(),
          "C4 Amp+Cab load with 'always off': Cab off, no dialog");
    // changing the policy touches neither the Cab nor its auto-off ownership
    editor->applyAmpCabChoice(AmpCabChoice::KeepCab);
    check(btn->getButtonText() == "CAB: KEEP" && getParam(proc, P::kCabSecOn) < 0.5f && proc.isCabAutoDisabled(),
          "C5 changing the policy does not touch the Cab section");
    setParam(proc, P::kCabSecOn, 1.0f);
    ampCab();
    check(!proc.isAmpCabOfferPending() && mcm->getNumModalComponents() == 0 && getParam(proc, P::kCabSecOn) > 0.5f && !proc.isCabAutoDisabled(),
          "C6 Amp+Cab load with 'always keep': Cab stays on, no dialog");
    editor->applyAmpCabChoice(AmpCabChoice::Ask);
    check(btn->getButtonText() == "CAB: ASK", "C7 back to Ask");
    ampCab();
    pump([&] { return mcm->getNumModalComponents() > 0; }, 3000);
    check(proc.isAmpCabOfferPending() && mcm->getNumModalComponents() == 1, "C8 with Ask the offer dialog appears again");
    editor->applyAmpCabChoice(AmpCabChoice::KeepCab);   // policy change while a dialog is open
    check(proc.isAmpCabOfferPending() && mcm->getNumModalComponents() == 1, "C9 policy change does not answer or dismiss an open offer");
    mcm->getModalComponent(0)->exitModalState(3);        // "Always switch off" inside the dialog
    pump([&] { return !proc.isAmpCabOfferPending(); }, 3000);
    settle(150);                                          // timer refresh
    check(proc.getAmpCabChoice() == AmpCabChoice::DisableCab && btn->getButtonText() == "CAB: OFF", "C10 'Always' in the dialog is reflected on the control", btn->getButtonText());
    proc.setAmpCabChoice(AmpCabChoice::KeepCab);          // e.g. restored state, not via the editor
    settle(150);
    check(btn->getButtonText() == "CAB: KEEP", "C11 control follows a processor-side change", btn->getButtonText());
    closeDialogs();

    std::cout << "== E. State\n";
    {
        auto xmlOf = [](const juce::MemoryBlock& mb) { return juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())); };
        editor->applyAmpCabChoice(AmpCabChoice::DisableCab);
        setParam(proc, P::kCabSecOn, 1.0f);
        juce::MemoryBlock st; proc.getStateInformation(st);
        auto x = xmlOf(st);
        check(x && x->getChildByName("ROUTING") && x->getChildByName("ROUTING")->getStringAttribute("ampCabChoice") == "disable", "E1 choice is saved in ROUTING");
        BuzzRigProcessor q;
        q.setRateAndBufferSizeDetails(48000.0, 512); q.setNonRealtime(true); q.prepareToPlay(48000.0, 512);
        q.setStateInformation(st.getData(), static_cast<int>(st.getSize()));
        auto ed2 = std::make_unique<buzzrig::BuzzRigEditor>(q);
        ed2->setSize(1140, 780);
        settle(150);
        auto* b2 = dynamic_cast<juce::Button*>(findById(*ed2, "ampCabChoice"));
        check(b2 && b2->getButtonText() == "CAB: OFF", "E2 reopened session shows the stored choice", b2 ? b2->getButtonText() : "none");
        juce::MemoryBlock st2; q.getStateInformation(st2);
        auto x2 = xmlOf(st2);
        check(x2 && x2->getChildByName("ROUTING") && x->getChildByName("ROUTING")->isEquivalentTo(x2->getChildByName("ROUTING"), false), "E3 re-save keeps ROUTING identical");
        ed2.reset();
        editor->applyAmpCabChoice(AmpCabChoice::Ask);
        juce::MemoryBlock st3; proc.getStateInformation(st3);
        auto x3 = xmlOf(st3);
        check(x3 && (x3->getChildByName("ROUTING") == nullptr || x3->getChildByName("ROUTING")->getStringAttribute("ampCabChoice") == "ask"),
              "E4 Ask is written as default/absent");
    }
    proc.removeListener(&spy);
#endif
    {
        BuzzRigProcessor fresh;
        fresh.setRateAndBufferSizeDetails(48000.0, 512); fresh.setNonRealtime(true); fresh.prepareToPlay(48000.0, 512);
        juce::MemoryBlock a, b;
        fresh.getStateInformation(a);
        { auto ed3 = std::make_unique<buzzrig::BuzzRigEditor>(fresh); ed3->setSize(1140, 780); settle(250); }
        fresh.getStateInformation(b);
        check(a == b, "S1 opening and closing the editor does not change the saved state");
    }
    (void) stateNoEditor; (void) namA;
    if (argc > 1) { nav->onSelectTab(2); settle(150); writePng(*editor, argv[1]); }
    closeDialogs();
    editor.reset();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
