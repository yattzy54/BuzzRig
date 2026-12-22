// buzzrig_chug_satellite_test — satellite as a plugin (04-sub-c): preset JSON round trip, atomic rejection,
// state save -> open -> save, PDC after construction/restore, editor construction. BuzzRig<->satellite output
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

static const char* kIds[] = {"chug", "low_cut", "focus_freq", "out_trim", "mode", "bypass", "sub_mix"};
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
    setPlain(a, "sub_mix", 64);
}

// What a plug-in wrapper (AU/VST3) sees: latency-change notifications from the processor.
struct LatencyListener : juce::AudioProcessorListener {
    int latencyChanges = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { latencyChanges += d.latencyChanged ? 1 : 0; }
};

// Sub voice alone audible: processes `in` (both channels) in 64-sample blocks and returns the left output.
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
        check(p.getLatencySamples() > 0, "PDC after constructor (before prepareToPlay)", std::to_string(p.getLatencySamples()));
        const int pdc48 = p.getLatencySamples();
        p.setPlayConfigDetails(2, 2, 96000.0, 512);
        p.prepareToPlay(96000.0, 512);
        check(p.getLatencySamples() > pdc48, "PDC follows sample rate (96 kHz > 48 kHz)",
              std::to_string(p.getLatencySamples()) + " vs " + std::to_string(pdc48));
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
        check(snapshot(dst.getValueTreeState()) == snapshot(src.getValueTreeState()), "import reproduces all 7 parameters",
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
                  && getPlain(a2, "sub_mix") == 0 && getPlain(a2, "mode") == 0,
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
             R"({"schemaVersion":1,"module":"chug","params":{"chug":10,"sub_mix":500},"assets":[]})"},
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
        check(b.getLatencySamples() == a.getLatencySamples() && b.getLatencySamples() > 0, "PDC after restore (no prepareToPlay)",
              std::to_string(b.getLatencySamples()));

        // Garbage state must not change anything.
        const auto before = snapshot(b.getValueTreeState());
        const char junk[] = "not a state blob";
        b.setStateInformation(junk, static_cast<int>(sizeof(junk)));
        check(snapshot(b.getValueTreeState()) == before, "garbage state ignored");

        // A preset exported from a state-restored instance equals that of the original.
        check(a.exportPresetJson() == b.exportPresetJson(), "preset JSON equal after state round trip");
    }

    // ---- 5. Audio smoke: finite output, bypass keeps PDC ---------------------------------------------------------
    {
        ChugSatelliteProcessor p;
        p.setPlayConfigDetails(2, 2, 48000.0, 64);
        p.prepareToPlay(48000.0, 64);
        const int pdc = p.getLatencySamples();
        setPlain(p.getValueTreeState(), "sub_mix", 100);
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
        check(finite, "output finite with Sub Mix 100 %");
        setPlain(p.getValueTreeState(), "bypass", 1);
        check(p.getLatencySamples() == pdc, "PDC unchanged by Bypass");
    }

    // ---- 6. PDC is announced after a state restore (AU showed PDC 0 after reopening a project, 04-sub-c-host) ------
    {
        ChugSatelliteProcessor saved;
        juce::MemoryBlock blob;
        saved.getStateInformation(blob);
        ChugSatelliteProcessor p;
        LatencyListener l;
        p.addListener(&l);                       // wrappers register after construction
        p.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        check(l.latencyChanges >= 1, "latency change announced after state restore (same latency as the constructor's)",
              std::to_string(l.latencyChanges));
        const int before = l.latencyChanges;
        const char junk[] = "not a state blob";
        p.setStateInformation(junk, static_cast<int>(sizeof(junk)));
        check(l.latencyChanges == before, "garbage state announces nothing");
        p.removeListener(&l);
    }

    // ---- 7. Output does not depend on how long the instance processed digital silence before the signal ------------
    {
        std::vector<float> sig(48000);
        for (size_t i = 0; i < sig.size(); ++i)
            sig[i] = 0.3f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 61.74 * static_cast<double>(i + 1) / 48000.0));
        auto make = [] {
            auto p = std::make_unique<ChugSatelliteProcessor>();
            p->setPlayConfigDetails(2, 2, 48000.0, 64);
            p->prepareToPlay(48000.0, 64);
            setPlain(p->getValueTreeState(), "sub_mix", 100);
            return p;
        };
        auto fresh = make();
        const auto ref = render(*fresh, sig);
        for (const int preroll : {1, 58, 64, 1000, 24000, 48007}) {
            auto p = make();
            render(*p, std::vector<float>(static_cast<size_t>(preroll), 0.0f));
            const auto out = render(*p, sig);
            float d = 0.0f;
            for (size_t i = 0; i < sig.size(); ++i) d = std::max(d, std::abs(out[i] - ref[i]));
            check(d <= 1e-6f, "same output after " + std::to_string(preroll) + " samples of silent pre-roll", std::to_string(d));
        }
    }

    // ---- 8. Sub Mix knob stops at 50 %, opening the window keeps a stored 70 % (04-sub-limit, R8) -------------------
    {
        ChugSatelliteProcessor p;
        auto& a = p.getValueTreeState();
        setPlain(a, "sub_mix", 70);
        struct Writes : juce::AudioProcessorListener {
            int values = 0;
            void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++values; }
            void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
        } writes;
        p.addListener(&writes);
        juce::MemoryBlock before, after;
        p.getStateInformation(before);
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.4, false); // timers and async updates (macOS)
        auto* editor = dynamic_cast<buzzrig::satellite::ChugSatelliteEditor*>(ed.get());
        auto& s = editor->slider(4);
        p.getStateInformation(after);
        check(getPlain(a, "sub_mix") == 70.0f && writes.values == 0 && before == after,
              "opening the editor does not rewrite Sub Mix 70 %", std::to_string(getPlain(a, "sub_mix")));
        check(s.getMinimum() == 0.0 && s.getMaximum() == 50.0 && s.getValue() == 50.0, "Sub Mix knob is 0..50 and shows 50",
              std::to_string(s.getMaximum()) + " " + std::to_string(s.getValue()));

        juce::Label* box = nullptr;
        for (auto* child : s.getChildren())
            if (auto* l = dynamic_cast<juce::Label*>(child)) box = l;
        check(box != nullptr && box->getText() == "50 %", "Sub Mix text box reads 50 %", box ? box->getText().toStdString() : "none");

        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent ev(juce::Desktop::getInstance().getMainMouseSource(), {10.0f, 10.0f}, juce::ModifierKeys(), 0.0f,
                                  0.0f, 0.0f, 0.0f, 0.0f, &s, &s, now, {10.0f, 10.0f}, now, 1, false);
        juce::MouseWheelDetails up{0.0f, 0.5f, false, false, false}, down{0.0f, -0.5f, false, false, false};
        s.mouseWheelMove(ev, up);
        s.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
        check(getPlain(a, "sub_mix") == 70.0f, "wheel / arrow up at the top keep the stored 70 %", std::to_string(getPlain(a, "sub_mix")));
        const juce::MouseEvent later(juce::Desktop::getInstance().getMainMouseSource(), {10.0f, 10.0f}, juce::ModifierKeys(), 0.0f,
                                     0.0f, 0.0f, 0.0f, 0.0f, &s, &s, now + juce::RelativeTime::seconds(1), {10.0f, 10.0f}, now, 1, false);
        s.mouseWheelMove(later, down);
        check(getPlain(a, "sub_mix") < 50.0f, "wheel down writes a value below 50", std::to_string(getPlain(a, "sub_mix")));
        if (box) box->setText("80", juce::sendNotificationSync);
        check(getPlain(a, "sub_mix") == 50.0f, "typed 80 is limited to 50", std::to_string(getPlain(a, "sub_mix")));
        if (box) box->setText("30", juce::sendNotificationSync);
        check(getPlain(a, "sub_mix") == 30.0f, "typed 30 is applied", std::to_string(getPlain(a, "sub_mix")));
        setPlain(a, "sub_mix", 70);
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.1, false);
        check(s.getValue() == 50.0 && getPlain(a, "sub_mix") == 70.0f, "host automation above 50 parks the knob at 50 only");
        s.mouseDoubleClick(ev);
        check(getPlain(a, "sub_mix") == 0.0f, "double click resets Sub Mix to 0 %", std::to_string(getPlain(a, "sub_mix")));
        ed.reset();
        p.removeListener(&writes);
    }

    // ---- 9. Sub Mix knob only for projects that use it (04-sub-remove, R10) -----------------------------------------
    {
        ChugSatelliteProcessor p;
        auto& a = p.getValueTreeState();
        std::unique_ptr<juce::AudioProcessorEditor> ed;
        buzzrig::satellite::ChugSatelliteEditor* editor = nullptr;
        auto pump = [] { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.6, false); };
        auto open = [&] {
            ed.reset();
            ed.reset(p.createEditor());
            editor = dynamic_cast<buzzrig::satellite::ChugSatelliteEditor*>(ed.get());
            pump();
        };
        // `n` knobs shown, evenly spread over the knob row, no overlaps, the SUB MIX title follows its knob.
        auto layout = [&](int n) {
            std::vector<juce::Component*> parts;
            std::vector<juce::Slider*> knobs;
            int subTitles = 0;
            for (auto* child : editor->getChildren()) {
                if (!child->isVisible()) continue;
                parts.push_back(child);
                if (auto* k = dynamic_cast<juce::Slider*>(child)) knobs.push_back(k);
                if (auto* l = dynamic_cast<juce::Label*>(child))
                    if (l->getText() == "SUB MIX") ++subTitles;
            }
            bool ok = static_cast<int>(knobs.size()) == n && subTitles == (n == 5 ? 1 : 0);
            const int cell = (editor->getWidth() - 40) / n;
            for (size_t i = 0; ok && i < knobs.size(); ++i)
                ok = knobs[i]->getX() == 20 + static_cast<int>(i) * cell && knobs[i]->getWidth() == cell;
            for (size_t i = 0; ok && i < parts.size(); ++i)
                for (size_t j = i + 1; ok && j < parts.size(); ++j)
                    ok = !parts[i]->getBounds().intersects(parts[j]->getBounds());
            return ok;
        };
        auto state = [&] { juce::MemoryBlock b; p.getStateInformation(b); return b; };
        auto load = [&](float subValue) {
            ChugSatelliteProcessor other;
            setPlain(other.getValueTreeState(), "sub_mix", subValue);
            juce::MemoryBlock b;
            other.getStateInformation(b);
            p.setStateInformation(b.getData(), static_cast<int>(b.getSize()));
            pump();
        };
        auto shot = [&](const char* name) {
            if (shots == juce::File()) return;
            const auto f = shots.getChildFile(name);
            f.deleteFile();
            juce::FileOutputStream out(f);
            juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f), out);
        };

        auto before = state();
        open();
        auto& s = editor->slider(4);
        check(!s.isVisible() && layout(4), "Sub 0 %: no knob, four knobs spread evenly");
        check(state() == before, "opening the editor at 0 % changes nothing");
        shot("chug-satellite-sub0.png");
        setPlain(a, "sub_mix", 30);
        pump();
        check(editor->slider(4).isVisible() && layout(5), "automation above 0 shows the knob");
        before = state();
        open();
        check(editor->slider(4).isVisible() && layout(5) && state() == before, "Sub 30 %: knob shown at open, nothing changes");
        shot("chug-satellite-sub30.png");
        setPlain(a, "sub_mix", 0);
        pump();
        check(editor->slider(4).isVisible() && layout(5), "turned down to 0 % the knob stays until the window closes");
        open();
        check(!editor->slider(4).isVisible() && layout(4), "reopened at 0 % the knob is gone");
        load(30);
        check(editor->slider(4).isVisible() && layout(5), "state with 30 % loaded into the open window shows the knob");
        load(0);
        check(!editor->slider(4).isVisible() && layout(4), "state with 0 % loaded into the open window hides it");
    }

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
