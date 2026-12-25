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
#include <cstdlib>
#include <objc/message.h>
#include <objc/runtime.h>
#include <pwd.h>
#include <unistd.h>

#include <cmath>
#include <functional>
#include <iostream>
#include <memory>

using buzzrig::BuzzRigProcessor;
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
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
#ifndef ACC_BASELINE
// ---- 05-amp-cab-global: value for new projects, kept in a per-user settings file -----------------------------------------
using Choice = buzzrig::AmpCabChoice;
const char* name(Choice c) { return c == Choice::DisableCab ? "off" : c == Choice::KeepCab ? "keep" : "ask"; }

std::unique_ptr<BuzzRigProcessor> makeWith(const juce::File& f) {
    auto p = std::make_unique<BuzzRigProcessor>(f);
    p->setRateAndBufferSizeDetails(48000.0, 512);
    p->setNonRealtime(true);
    p->prepareToPlay(48000.0, 512);
    p->performHousekeeping();
    return p;
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) { juce::MemoryBlock mb; p.getStateInformation(mb); return mb; }
void restore(BuzzRigProcessor& p, const juce::MemoryBlock& mb) { p.setStateInformation(mb.getData(), static_cast<int>(mb.getSize())); }
juce::String savedChoiceAttr(const juce::MemoryBlock& mb) {
    auto x = juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize()));
    auto* r = x ? x->getChildByName("ROUTING") : nullptr;
    return r ? r->getStringAttribute("ampCabChoice") : juce::String("(absent)");
}
// Stores `c` in `f` the way the menu does.
bool store(const juce::File& f, Choice c) {
    BuzzRigProcessor p(f);
    p.setAmpCabChoice(c);
    return p.saveAmpCabChoiceForNewProjects();
}

// Child process: rewrite one value many times (two of these run at once against the same file).
int runWriter(const juce::File& f, Choice c) {
    BuzzRigProcessor p(f);
    p.setAmpCabChoice(c);
    int failed = 0;
    for (int i = 0; i < 400; ++i) failed += p.saveAmpCabChoiceForNewProjects() ? 0 : 1;
    return failed == 0 ? 0 : 1;
}

// ---- R1: the user's real settings file. The test only reads it. -------------------------------------------------------------
// CTest redirects HOME and CFFIXED_USER_HOME and JUCE follows them, so the home directory comes from the password database.
constexpr const char* kSettingsInHome = "Library/BuzzOuter/BuzzRig/settings.json"; // F1b keeps it equal to the product path

// BUZZRIG_R1_FILE points R1 at another file (a temporary copy), to show that R1 fails when the watched file changes.
juce::File watchedSettingsFile() {
    if (const char* other = std::getenv("BUZZRIG_R1_FILE"); other != nullptr && *other != 0)
        return juce::File(juce::String::fromUTF8(other));
    const auto* pw = getpwuid(getuid());
    if (pw == nullptr || pw->pw_dir == nullptr) return {};
    return juce::File(juce::String::fromUTF8(pw->pw_dir)).getChildFile(kSettingsInHome);
}

struct FileSnapshot {
    bool exists = false, readable = false;
    juce::int64 size = 0, mtime = 0;
    uint64_t hash = 0; // FNV-1a of the contents
    bool operator==(const FileSnapshot& o) const {
        return exists == o.exists && readable == o.readable && size == o.size && mtime == o.mtime && hash == o.hash;
    }
    juce::String text() const {
        if (!exists) return "absent";
        return juce::String(size) + " bytes, mtime " + juce::String(mtime) + ", hash "
             + (readable ? juce::String::toHexString(static_cast<juce::int64>(hash)) : juce::String("unreadable"));
    }
};
FileSnapshot snapshot(const juce::File& f) {
    FileSnapshot s;
    s.exists = f.exists();
    if (!s.exists) return s;
    s.size = f.getSize();
    s.mtime = f.getLastModificationTime().toMilliseconds();
    juce::MemoryBlock data;
    s.readable = f.loadFileAsData(data);
    s.hash = 14695981039346656037ull;
    for (size_t i = 0; i < data.getSize(); ++i) s.hash = (s.hash ^ static_cast<uint8_t>(data[i])) * 1099511628211ull;
    return s;
}

// R0: R1 is only as good as the snapshot. Checked on a file of our own in the test's temporary directory.
void watchCheck(const juce::File& dir) {
    const auto f = dir.getChildFile("watched.json");
    const auto absent = snapshot(f);
    f.replaceWithText("{\"ampCabChoice\": \"keep\"}");
    const auto first = snapshot(f);
    const bool stable = snapshot(f) == first;
    f.replaceWithText("{\"ampCabChoice\": \"kee_\"}"); // same size, time put back: only the hash differs
    f.setLastModificationTime(juce::Time(first.mtime));
    const auto edited = snapshot(f);
    f.setLastModificationTime(juce::Time(first.mtime - 60000));
    const auto retimed = snapshot(f);
    f.deleteFile();
    check(!(absent == first) && stable && first.size == edited.size && !(edited == first) && !(retimed == edited) && snapshot(f) == absent,
          "R0 the watch sees creation, an edit, a new time and deletion (temporary file)");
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

// Child process with a redirected home (CFFIXED_USER_HOME): the only place that runs createPluginFilter, so that the
// owner's real settings file is never read or written. Exit code 0 = all checks of this mode passed.
int runFactoryProbe(const juce::File& home) {
    const auto f = BuzzRigProcessor::defaultUserSettingsFile();
    if (!f.isAChildOf(home)) { std::cout << "FAIL  F0 settings path is not inside the redirected home\n"; return 1; }
    check(f.getFileName() == "settings.json",
          "F1 the settings are a file of their own", f.getFullPathName());
    check(f == home.getChildFile(kSettingsInHome), "F1b R1 watches the path the product uses, relative to the home directory",
          f.getRelativePathFrom(home));
    f.create(); // asking for the path does not make its folder
    f.replaceWithText("{\"ampCabChoice\": \"keep\"}");
    {
        std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
        auto* rig = dynamic_cast<BuzzRigProcessor*>(p.get());
        check(rig && rig->hasUserSettings() && rig->getAmpCabChoice() == Choice::KeepCab, "F2 createPluginFilter reads the user file");
    }
    {
        BuzzRigProcessor direct;
        direct.setAmpCabChoice(Choice::DisableCab);
        check(!direct.hasUserSettings() && !direct.saveAmpCabChoiceForNewProjects() && direct.getAmpCabChoiceForNewProjects() == Choice::Ask,
              "F3 a processor built without a path neither reads nor writes it");
        BuzzRigProcessor other;
        check(other.getAmpCabChoice() == Choice::Ask && f.loadFileAsString().contains("keep"), "F4 ... and starts with Ask");
    }
    return g_fail == 0 ? 0 : 1;
}

void globalChoiceChecks(const juce::File& dir, const juce::File& ampCabModel) {
    std::cout << "== G. Value for new projects\n";
    const auto file = dir.getChildFile("cfg").getChildFile("settings.json"); // parent does not exist yet

    { auto p = makeWith(file);
      check(p->getAmpCabChoice() == Choice::Ask && !file.exists(), "G1 no file: Ask, and nothing is created"); }

    for (auto c : {Choice::DisableCab, Choice::KeepCab, Choice::Ask}) {
        const bool saved = store(file, c);
        auto p = makeWith(file);
        check(saved && p->getAmpCabChoice() == c && p->getAmpCabChoiceForNewProjects() == c,
              juce::String("G2 new instance starts with the stored value: ") + name(c), name(p->getAmpCabChoice()));
    }
    check(file.getParentDirectory().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1, "G3 no temporary files left behind");

    const std::pair<const char*, juce::String> bad[] = {
        {"empty", ""}, {"truncated", "{\"ampCabChoice\": \"ke"}, {"binary", juce::String::repeatedString("\x01\x02}{", 40)},
        {"array", "[\"keep\"]"}, {"unknown value", "{\"ampCabChoice\": \"loud\"}"}, {"number", "{\"ampCabChoice\": 2}"},
        {"too large", "{\"ampCabChoice\": \"keep\", \"x\": \"" + juce::String::repeatedString("a", 100000) + "\"}"}};
    for (const auto& [what, text] : bad) {
        file.replaceWithText(text);
        auto p = makeWith(file);
        check(p->getAmpCabChoice() == Choice::Ask, juce::String("G4 damaged file gives Ask: ") + what, name(p->getAmpCabChoice()));
    }
    check(store(file, Choice::KeepCab) && makeWith(file)->getAmpCabChoice() == Choice::KeepCab, "G5 a damaged file is overwritten by the next save");

    file.replaceWithText("{\"other\": 7, \"ampCabChoice\": \"keep\"}");
    store(file, Choice::DisableCab);
    check(static_cast<int>(juce::JSON::parse(file)["other"]) == 7, "G6 unknown keys survive a save");

    {   // the path cannot be written: a non-empty directory in its place, and a file as its parent
        const auto asDir = dir.getChildFile("isdir"); asDir.getChildFile("x").createDirectory();
        const auto underFile = dir.getChildFile("plain"); underFile.replaceWithText("x");
        const bool a = store(asDir, Choice::KeepCab), b = store(underFile.getChildFile("settings.json"), Choice::KeepCab);
        check(!a && !b && makeWith(asDir)->getAmpCabChoice() == Choice::Ask && underFile.loadFileAsString() == "x",
              "G7 unwritable path: save reports failure, instance stays usable");
    }

    std::cout << "== P. Projects against the value for new projects\n";
    BuzzRigProcessor noPath;
    const auto oldState = stateOf(noPath);                     // no ROUTING: what every project saved before has
    noPath.setAmpCabChoice(Choice::DisableCab); const auto offState  = stateOf(noPath);
    noPath.setAmpCabChoice(Choice::KeepCab);    const auto keepState = stateOf(noPath);
    check(savedChoiceAttr(oldState) == "(absent)", "P0 Ask is stored as no attribute (old states stay byte-identical)", savedChoiceAttr(oldState));
    for (auto global : {Choice::Ask, Choice::DisableCab, Choice::KeepCab}) {
        store(file, global);
        const juce::String g = juce::String(" [for new projects: ") + name(global) + "]";
        auto p = makeWith(file);
        restore(*p, oldState);
        check(p->getAmpCabChoice() == Choice::Ask, "P1 project without a recorded choice opens as Ask" + g, name(p->getAmpCabChoice()));
        check(stateOf(*p) == oldState, "P2 ... and saves back byte-identical" + g);
        restore(*p, offState);
        check(p->getAmpCabChoice() == Choice::DisableCab && stateOf(*p) == offState, "P3 project with 'off' keeps it" + g);
        restore(*p, keepState);
        check(p->getAmpCabChoice() == Choice::KeepCab && stateOf(*p) == keepState, "P4 project with 'keep' keeps it" + g);

        // A project saved by this version with Ask (user chose Ask while the value for new projects differs).
        auto q = makeWith(file);
        q->setAmpCabChoice(Choice::Ask);
        const auto askState = stateOf(*q);
        store(file, Choice::KeepCab);
        auto r = makeWith(file);
        restore(*r, askState);
        check(r->getAmpCabChoice() == Choice::Ask, "P5 project saved with Ask reopens as Ask" + g, name(r->getAmpCabChoice()));
    }
    {
        store(file, Choice::KeepCab);
        auto p = makeWith(file);
        p->setStateInformation(nullptr, 0);
        const char junk[] = "definitely not a state";
        p->setStateInformation(junk, static_cast<int>(sizeof(junk)));
        juce::XmlElement foreign("OTHER");
        juce::MemoryBlock mb; juce::AudioProcessor::copyXmlToBinary(foreign, mb);
        restore(*p, mb);
        check(p->getAmpCabChoice() == Choice::KeepCab, "P6 empty, junk or foreign state changes nothing", name(p->getAmpCabChoice()));
        bool same = true;
        for (int i = 0; i < p->getNumPrograms(); ++i) { p->setCurrentProgram(i); same &= p->getAmpCabChoice() == Choice::KeepCab; }
        check(same && p->getNumPrograms() > 1, "P7 factory presets do not change the choice", juce::String(p->getNumPrograms()));
    }

    std::cout << "== T. Two instances, two processes\n";
    {
        store(file, Choice::Ask);
        auto a = makeWith(file), b = makeWith(file);
        a->setAmpCabChoice(Choice::DisableCab);
        a->saveAmpCabChoiceForNewProjects();
        check(b->getAmpCabChoice() == Choice::Ask, "T1 a running instance keeps its own choice");
        check(b->getAmpCabChoiceForNewProjects() == Choice::DisableCab && makeWith(file)->getAmpCabChoice() == Choice::DisableCab,
              "T2 the other instance and a new one see the stored value");
    }
    {
        const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        store(file, Choice::KeepCab);
        juce::ChildProcess w1, w2;
        const bool started = w1.start(juce::StringArray{self, "--writer", file.getFullPathName(), "keep"})
                          && w2.start(juce::StringArray{self, "--writer", file.getFullPathName(), "off"});
        BuzzRigProcessor reader(file); // the plugin's own reader; Ask here would mean a half-read file
        int reads = 0, torn = 0;
        while (started && (w1.isRunning() || w2.isRunning())) {
            ++reads;
            torn += reader.getAmpCabChoiceForNewProjects() == Choice::Ask ? 1 : 0;
        }
        check(started && w1.getExitCode() == 0 && w2.getExitCode() == 0 && reads > 0 && torn == 0,
              "T3 two writing processes: every read sees a whole value", juce::String(reads) + " reads, " + juce::String(torn) + " torn");
        check(file.getParentDirectory().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 1, "T4 no temporary files left behind");
    }

    std::cout << "== M. Menu\n";
    auto itemOf = [](const juce::PopupMenu& m) {
        for (juce::PopupMenu::MenuItemIterator it(m); it.next();)
            if (it.getItem().itemID == 4) return it.getItem();
        return juce::PopupMenu::Item();
    };
    {
        store(file, Choice::Ask);
        auto p = makeWith(file);
        buzzrig::BuzzRigEditor ed(*p);
        HostSpy spy; p->addListener(&spy);
        auto item = itemOf(ed.buildAmpCabChoiceMenu());
        check(item.itemID == 4 && item.isEnabled && item.text == "Use this choice for new projects (now: Ask)", "M1 menu item shows the value for new projects", item.text);
        ed.applyAmpCabChoice(Choice::DisableCab);
        const int dirtied = spy.nonParam;
        ed.handleAmpCabChoiceMenu(4);
        item = itemOf(ed.buildAmpCabChoiceMenu());
        check(makeWith(file)->getAmpCabChoice() == Choice::DisableCab && item.text == "Use this choice for new projects (now: Cab off)",
              "M2 choosing it stores the current choice", item.text);
        check(spy.nonParam == dirtied && p->getAmpCabChoice() == Choice::DisableCab, "M3 ... without touching the project");
        p->removeListener(&spy);
    }
    {
        BuzzRigProcessor p;
        buzzrig::BuzzRigEditor ed(p);
        const auto item = itemOf(ed.buildAmpCabChoiceMenu());
        check(item.itemID == 4 && !item.isEnabled, "M4 without a settings path the item is inactive", item.text);
    }
    {
        store(file, Choice::DisableCab);
        auto p = makeWith(file);
        buzzrig::BuzzRigEditor ed(*p);
        ed.loadLocalModelFile(buzzrig::ModelKind::AmpCab, 0, ampCabModel);
        pump([&] { return p->getNamSlotInfo(0).hasModel; });
        settle(150);
        check(!p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) < 0.5f, "M5 new instance with 'off' switches Cab off without asking");
    }
}
#endif
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    std::cout << "INFO  displays=" << juce::Desktop::getInstance().getDisplays().displays.size() << "\n";
    using buzzrig::ModelKind;
#ifndef ACC_BASELINE
    if (argc == 4 && juce::String(argv[1]) == "--writer")
        return runWriter(juce::File(argv[2]), juce::String(argv[3]) == "off" ? Choice::DisableCab : Choice::KeepCab);
    if (argc == 3 && juce::String(argv[1]) == "--factory") return runFactoryProbe(juce::File(argv[2]));
    // Not defaultUserSettingsFile(): it follows a redirected home and creates the directory.
    const auto realFile = watchedSettingsFile();
    const auto realBefore = snapshot(realFile);
    disableWindowAnimations();
#endif
    // Unique per run: copies of this test may run in parallel.
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("buzzrig_amp_cab_choice_test_" + juce::Uuid().toString());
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
    nav->onSelectTab(buzzrig::SignalChainNavBar::Amp);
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
#ifndef ACC_BASELINE
    globalChoiceChecks(dir, namC);
    closeDialogs();
    {
        std::cout << "== F. Plugin factory (child process, redirected home)\n";
        const auto home = dir.getChildFile("home");
        home.getChildFile("Library").createDirectory();
        setenv("CFFIXED_USER_HOME", home.getFullPathName().toRawUTF8(), 1);
        juce::ChildProcess child;
        const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        const bool started = child.start(juce::StringArray{self, "--factory", home.getFullPathName()});
        const auto out = started ? child.readAllProcessOutput() : juce::String();
        std::cout << out;
        check(started && child.waitForProcessToFinish(20000) && child.getExitCode() == 0, "F createPluginFilter wiring");
        unsetenv("CFFIXED_USER_HOME");
    }
    watchCheck(dir);
    // A plug-in running in a host may save this file during the run. That cannot be told apart from a leak of this test, so it
    // fails too: compare the two snapshots and run again with the host closed.
    const auto realAfter = snapshot(realFile);
    check(realFile != juce::File() && realAfter == realBefore, "R1 the user's real settings file was not created or touched",
          realFile.getFullPathName() + " | before: " + realBefore.text() + " | after: " + realAfter.text());
#endif
    if (argc > 1) { nav->onSelectTab(buzzrig::SignalChainNavBar::Amp); settle(150); writePng(*editor, argv[1]); }
    closeDialogs();
    editor.reset();
    dir.deleteRecursively();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
