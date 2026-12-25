// buzzrig_chug_satellite_test — satellite as a plugin (04-sub-c): preset JSON round trip, atomic rejection,
// state save -> open -> save, zero PDC, editor construction. BuzzRig<->satellite output
// equality is covered by buzzrig_chug_shell_test (not duplicated here). Exit 0 = all PASS.
#include "satellite/ChugSatelliteEditor.h"

#include <juce_events/juce_events.h>

#include <CoreFoundation/CoreFoundation.h>

#include <cmath>
#include <iostream>
#include <string>

using buzzrig::satellite::ChugSatelliteProcessor;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static float getPlain(juce::AudioProcessorValueTreeState& a, const char* id) { return a.getRawParameterValue(id)->load(); }

static const char* kIds[] = {"chug", "low_cut", "focus_freq", "out_trim", "mode", "bypass"};
static std::string snapshot(juce::AudioProcessorValueTreeState& a) {
    std::string s;
    for (auto* id : kIds) s += std::string(id) + "=" + std::to_string(getPlain(a, id)) + ";";
    return s;
}
static void setCustom(juce::AudioProcessorValueTreeState& a) {
    setPlain(a, "chug", 73);
    setPlain(a, "low_cut", 120);
    setPlain(a, "focus_freq", 200);
    setPlain(a, "out_trim", -3.5);
    setPlain(a, "mode", 1);
    setPlain(a, "bypass", 1);
}

// Processes `in` (both channels) in 64-sample blocks and returns the left output.
static std::vector<float> render(ChugSatelliteProcessor& p, const std::vector<float>& in) {
    std::vector<float> out;
    juce::MidiBuffer midi;
    for (size_t pos = 0; pos < in.size(); pos += 64) {
        const int n = static_cast<int>(std::min<size_t>(64, in.size() - pos));
        juce::AudioBuffer<float> buf(2, n);
        for (int ch = 0; ch < 2; ++ch) buf.copyFrom(ch, 0, in.data() + pos, n);
        p.processBlock(buf, midi);
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + n);
    }
    return out;
}

int main(int argc, char** argv) { // optional argv[1]: directory for PNG snapshots of the editor
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    if (argc > 1) shots.createDirectory();

    // ---- 1. Plugin shape -----------------------------------------------------------------------------------------
    {
        ChugSatelliteProcessor p;
        check(p.getLatencySamples() == 0, "no added latency before prepareToPlay");
        p.setPlayConfigDetails(2, 2, 96000.0, 512);
        p.prepareToPlay(96000.0, 512);
        check(p.getLatencySamples() == 0, "no added latency at 96 kHz");
        check(p.hasEditor(), "hasEditor");
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        check(ed != nullptr && ed->getWidth() > 0 && ed->getHeight() > 0, "editor constructs with non-empty size");
        ed.reset();
        check(p.getTotalNumInputChannels() == 2, "default stereo bus");
    }

    // ---- 2. Preset export -> import ------------------------------------------------------------------------------
    {
        ChugSatelliteProcessor src;
        setCustom(src.getValueTreeState());
        const auto json = src.exportPresetJson();
        check(json.contains("\"module\"") && json.contains("chug") && json.contains("\"schemaVersion\""),
              "export carries schemaVersion + module");
        const auto parsed = buzzrig::card::parseCard(json, buzzrig::card::chugModuleDesc());
        check(parsed.ok && parsed.card.assets.empty(), "export parses with the shared card adapter, assets empty", parsed.error);

        ChugSatelliteProcessor dst;
        std::string err;
        check(dst.importPresetJson(json, err) && err.empty(), "import of own export accepted", err);
        check(snapshot(dst.getValueTreeState()) == snapshot(src.getValueTreeState()), "import reproduces all 6 parameters",
              snapshot(dst.getValueTreeState()));
        check(dst.exportPresetJson() == json, "export -> import -> export is idempotent (byte-identical JSON)");
        check(std::abs(getPlain(dst.getValueTreeState(), "out_trim") + 3.5f) < 1e-4f, "Out Trim -3.5 survives without float noise");

        // Documented example from IMPLEMENTATION: missing params take defaults.
        ChugSatelliteProcessor d2;
        setCustom(d2.getValueTreeState());
        check(d2.importPresetJson(R"({"schemaVersion":1,"module":"chug","params":{"chug":50,"bypass":false},"assets":[]})", err),
              "contract example accepted", err);
        auto& a2 = d2.getValueTreeState();
        check(getPlain(a2, "chug") == 50 && getPlain(a2, "bypass") == 0 && getPlain(a2, "low_cut") == 85
                  && getPlain(a2, "mode") == 0,
              "missing params fall back to factory defaults", snapshot(a2));
    }

    // ---- 3. Atomic rejection -------------------------------------------------------------------------------------
    {
        ChugSatelliteProcessor p;
        setCustom(p.getValueTreeState());
        const auto before = snapshot(p.getValueTreeState());
        const auto beforeJson = p.exportPresetJson();
        const char* bad[][2] = {
            {"foreign module", R"({"schemaVersion":1,"module":"grind","params":{"chug":10},"assets":[]})"},
            {"wrong type (string for float)", R"({"schemaVersion":1,"module":"chug","params":{"chug":"10"},"assets":[]})"},
            {"wrong type (number for bool)", R"({"schemaVersion":1,"module":"chug","params":{"bypass":1},"assets":[]})"},
            {"valid chug then bad later field (no partial apply)",
             R"({"schemaVersion":1,"module":"chug","params":{"chug":10,"low_cut":5000},"assets":[]})"},
            {"out of range", R"({"schemaVersion":1,"module":"chug","params":{"chug":101},"assets":[]})"},
            {"unknown enum key", R"({"schemaVersion":1,"module":"chug","params":{"chug":10,"mode":"Narrow"},"assets":[]})"},
            {"newer schemaVersion", R"({"schemaVersion":2,"module":"chug","params":{"chug":10},"assets":[]})"},
            {"NaN literal", R"({"schemaVersion":1,"module":"chug","params":{"chug":NaN},"assets":[]})"},
            {"Infinity literal", R"({"schemaVersion":1,"module":"chug","params":{"chug":Infinity},"assets":[]})"},
            {"1e999 overflow", R"({"schemaVersion":1,"module":"chug","params":{"chug":1e999},"assets":[]})"},
            {"not JSON", "chug=10"},
            {"empty", ""},
            {"array root", "[]"},
            {"bad asset path", R"({"schemaVersion":1,"module":"chug","params":{"chug":10},"assets":[{"id":"x","path":"../x","sha256":"00"}]})"},
        };
        for (const auto& b : bad) {
            std::string err;
            const bool ok = p.importPresetJson(b[1], err);
            check(! ok && ! err.empty() && snapshot(p.getValueTreeState()) == before && p.exportPresetJson() == beforeJson,
                  std::string("rejected, nothing applied: ") + b[0], err);
        }
    }

    // ---- 4. State: save -> open -> save; PDC after restore -------------------------------------------------------
    {
        ChugSatelliteProcessor a;
        setCustom(a.getValueTreeState());
        juce::MemoryBlock blob1;
        a.getStateInformation(blob1);
        ChugSatelliteProcessor b;
        b.setStateInformation(blob1.getData(), static_cast<int>(blob1.getSize()));
        check(snapshot(b.getValueTreeState()) == snapshot(a.getValueTreeState()), "state restore reproduces parameters",
              snapshot(b.getValueTreeState()));
        juce::MemoryBlock blob2;
        b.getStateInformation(blob2);
        check(blob1 == blob2, "save -> open -> save is byte-identical", std::to_string(blob1.getSize()) + "/" + std::to_string(blob2.getSize()));
        check(b.getLatencySamples() == 0, "no added latency after restore",
              std::to_string(b.getLatencySamples()));

        // Garbage state must not change anything.
        const auto before = snapshot(b.getValueTreeState());
        const char junk[] = "not a state blob";
        b.setStateInformation(junk, static_cast<int>(sizeof(junk)));
        check(snapshot(b.getValueTreeState()) == before, "garbage state ignored");

        // A preset exported from a state-restored instance equals that of the original.
        check(a.exportPresetJson() == b.exportPresetJson(), "preset JSON equal after state round trip");
    }

    // ---- 5. Audio smoke: finite output, bypass keeps zero PDC ---------------------------------------------------------
    {
        ChugSatelliteProcessor p;
        p.setPlayConfigDetails(2, 2, 48000.0, 64);
        p.prepareToPlay(48000.0, 64);
        setPlain(p.getValueTreeState(), "chug", 100);
        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer midi;
        bool finite = true;
        for (int blk = 0; blk < 200; ++blk) {
            for (int i = 0; i < 64; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    buf.setSample(ch, i, 0.3f * std::sin(0.05f * static_cast<float>(blk * 64 + i)));
            p.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 64; ++i) finite = finite && std::isfinite(buf.getSample(ch, i));
        }
        check(finite, "output finite with Chug 100 %");
        setPlain(p.getValueTreeState(), "bypass", 1);
        check(p.getLatencySamples() == 0, "PDC unchanged by Bypass");
    }

    // ---- 6. Output does not depend on how long the instance processed digital silence before the signal (04-chug-coverage)
    {
        std::vector<float> sig(48000);
        for (size_t i = 0; i < sig.size(); ++i)
            sig[i] = 0.3f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 61.74 * static_cast<double>(i + 1) / 48000.0));
        auto make = [] {
            auto p = std::make_unique<ChugSatelliteProcessor>();
            p->setPlayConfigDetails(2, 2, 48000.0, 64);
            p->prepareToPlay(48000.0, 64);
            setPlain(p->getValueTreeState(), "chug", 100);
            return p;
        };
        auto fresh = make();
        const auto ref = render(*fresh, sig);
        for (const int preroll : {0, 1, 58, 64, 1000, 24000, 48007}) {
            auto p = make();
            render(*p, std::vector<float>(static_cast<size_t>(preroll), 0.0f));
            const auto out = render(*p, sig);
            float d = 0.0f;
            for (size_t i = 0; i < sig.size(); ++i) d = std::max(d, std::abs(out[i] - ref[i]));
            check(d <= 1e-6f, "same output after " + std::to_string(preroll) + " samples of silent pre-roll", std::to_string(d));
        }
    }

    // ---- 7. Editor: four knobs evenly spread; opening, reopening and loading a state write nothing (04-chug-coverage) --------
    {
        ChugSatelliteProcessor p;
        setCustom(p.getValueTreeState());
        std::unique_ptr<juce::AudioProcessorEditor> ed;
        buzzrig::satellite::ChugSatelliteEditor* editor = nullptr;
        auto pump = [] { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.4, false); };
        auto state = [&] { juce::MemoryBlock b; p.getStateInformation(b); return b; };
        auto open = [&] {
            ed.reset();
            ed.reset(p.createEditor());
            editor = dynamic_cast<buzzrig::satellite::ChugSatelliteEditor*>(ed.get());
            pump();
        };
        auto layout = [&] {
            std::vector<juce::Slider*> knobs;
            for (auto* child : editor->getChildren())
                if (auto* k = dynamic_cast<juce::Slider*>(child); k != nullptr && k->isVisible()) knobs.push_back(k);
            bool ok = knobs.size() == 4;
            const int cell = (editor->getWidth() - 40) / 4;
            for (size_t i = 0; ok && i < knobs.size(); ++i)
                ok = knobs[i]->getX() == 20 + static_cast<int>(i) * cell && knobs[i]->getWidth() == cell;
            return ok;
        };
        auto before = state();
        open();
        check(layout() && state() == before, "open: four knobs evenly spread, the state is unchanged");
        open();
        check(layout() && state() == before, "reopen: the same");
        ChugSatelliteProcessor other;
        setPlain(other.getValueTreeState(), "chug", 21);
        setPlain(other.getValueTreeState(), "low_cut", 190);
        juce::MemoryBlock loaded;
        other.getStateInformation(loaded);
        p.setStateInformation(loaded.getData(), static_cast<int>(loaded.getSize()));
        pump();
        check(layout() && state() == loaded && std::abs(editor->slider(0).getValue() - 21.0) < 1e-6
                  && std::abs(editor->slider(1).getValue() - 190.0) < 1e-6,
              "state loaded into the open window: knobs show it, nothing is rewritten");
        // An incomplete state: the missing parameters keep their values, the window stays whole.
        auto xml = ChugSatelliteProcessor::getXmlFromBinary(loaded.getData(), static_cast<int>(loaded.getSize()));
        if (xml != nullptr) xml->deleteAllChildElements();
        juce::MemoryBlock empty;
        if (xml != nullptr) juce::AudioProcessor::copyXmlToBinary(*xml, empty);
        p.setStateInformation(empty.getData(), static_cast<int>(empty.getSize()));
        pump();
        check(xml != nullptr && layout(), "incomplete state loaded into the open window");
        ed.reset();
    }

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
