// buzzrig_grind_satellite_test — BOOST // GRIND satellite: parameters, preset JSON, atomic rejection, state, latency,
// bypass, editor, allocations, bit-exact output against GrindPedal and against BuzzRig's built-in pedal. Exit 0 = all PASS.
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/GrindSatelliteProcessor.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <string>

using buzzrig::BuzzRigProcessor;
using buzzrig::GrindPedal;
using buzzrig::satellite::GrindSatelliteEditor;
using buzzrig::satellite::GrindSatelliteProcessor;
namespace P = buzzrig::param;
using Buf = juce::AudioBuffer<float>;

static std::atomic<long> g_allocs{0};
static thread_local bool g_count = false;
void* operator new(std::size_t n) { if (g_count) g_allocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { if (g_count) g_allocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n" << std::flush;
}
static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { check(false, std::string("missing parameter ") + id); return; }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static float getPlain(juce::AudioProcessorValueTreeState& a, const char* id) { return a.getRawParameterValue(id)->load(); }
static const char* kIds[] = {"grind", "low_cut", "mid_boost", "out_trim", "mode", "clip", "bypass"};
static std::string snapshot(juce::AudioProcessorValueTreeState& a) {
    std::string s;
    for (auto* id : kIds) s += std::string(id) + "=" + std::to_string(getPlain(a, id)) + ";";
    return s;
}
static void setCustom(juce::AudioProcessorValueTreeState& a) {
    const double v[] = {33, 200, -2.5, 3.5, 1, 0, 1};
    for (int i = 0; i < 7; ++i) setPlain(a, kIds[i], v[i]);
}
static Buf signal(int n, double sr) {
    Buf b(2, n);
    for (int i = 0; i < n; ++i) {
        const float v = 0.04f * static_cast<float>(std::sin(2.0 * M_PI * 110.0 * i / sr) + 0.4 * std::sin(2.0 * M_PI * 1500.0 * i / sr));
        b.setSample(0, i, v); b.setSample(1, i, v);
    }
    return b;
}
static Buf render(juce::AudioProcessor& p, const Buf& in, double sr, int block) {
    p.setPlayConfigDetails(2, 2, sr, block);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block);
    Buf out(2, in.getNumSamples());
    juce::MidiBuffer midi;
    for (int pos = 0; pos < in.getNumSamples(); pos += block) {
        const int n = std::min(block, in.getNumSamples() - pos);
        Buf w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, n);
        p.processBlock(w, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, w, c, 0, n);
    }
    return out;
}
static bool identical(const Buf& a, const Buf& b, int from = 0) {
    bool ok = a.getNumSamples() == b.getNumSamples();
    for (int c = 0; ok && c < 2; ++c)
        ok = std::memcmp(a.getReadPointer(c) + from, b.getReadPointer(c) + from, sizeof(float) * static_cast<size_t>(a.getNumSamples() - from)) == 0;
    return ok;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    {   // Parameters, defaults (spec table), latency, bypass parameter, editor
        GrindSatelliteProcessor p; auto& a = p.getValueTreeState();
        juce::String ids;
        for (auto* q : p.getParameters()) ids << dynamic_cast<juce::AudioProcessorParameterWithID*>(q)->paramID << ",";
        check(ids == "grind,low_cut,mid_boost,out_trim,mode,clip,bypass,", "ids and order", ids.toStdString());
        check(getPlain(a, "grind") == 72 && getPlain(a, "low_cut") == 110 && std::abs(getPlain(a, "mid_boost") - 4.5f) < 1e-6f
                  && std::abs(getPlain(a, "out_trim") + 1.5f) < 1e-6f && getPlain(a, "mode") == 0 && getPlain(a, "clip") == 1
                  && getPlain(a, "bypass") == 0, "defaults of the spec table", snapshot(a));
        auto* mode = dynamic_cast<juce::AudioParameterChoice*>(a.getParameter("mode"));
        check(mode != nullptr && mode->choices == juce::StringArray{"Grit", "Tight Mid", "Pre-EQ"}, "mode choice order");
        check(p.getBypassParameter() == a.getParameter("bypass"), "host bypass parameter is 'bypass'");
        check(p.getLatencySamples() == 0, "latency 0 before prepare");

        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        auto* e = dynamic_cast<GrindSatelliteEditor*>(ed.get());
        check(e != nullptr && e->getWidth() > 0 && e->getHeight() > 0, "editor constructs");
        if (e != nullptr) {
            check(e->modeButton(0).getToggleState() && e->slider(1).isEnabled() && e->slider(2).isEnabled(), "editor shows Grind");
            e->modeButton(2).setToggleState(true, juce::sendNotificationSync);
            check(getPlain(a, "mode") == 2 && ! e->slider(1).isEnabled() && ! e->slider(2).isEnabled() && ! e->clipButton().isEnabled(),
                  "Pre-EQ click sets the parameter and greys out the unused controls", snapshot(a));
            e->slider(0).setValue(40, juce::sendNotificationSync);
            check(getPlain(a, "grind") == 40, "Grind knob drives the parameter");
        }
    }

    {   // Preset JSON
        GrindSatelliteProcessor src; setCustom(src.getValueTreeState());
        const auto json = src.exportPresetJson();
        const auto parsed = buzzrig::card::parseCard(json, buzzrig::card::grindModuleDesc());
        check(parsed.ok && parsed.card.assets.empty() && json.contains("\"schemaVersion\""), "export parses", parsed.error);
        GrindSatelliteProcessor dst; std::string err;
        check(dst.importPresetJson(json, err) && err.empty() && snapshot(dst.getValueTreeState()) == snapshot(src.getValueTreeState())
                  && dst.exportPresetJson() == json, "export -> import -> export identical", err);
        check(dst.importPresetJson(R"({"schemaVersion":1,"module":"grind","params":{"grind":50},"assets":[]})", err)
                  && getPlain(dst.getValueTreeState(), "grind") == 50 && getPlain(dst.getValueTreeState(), "low_cut") == 110
                  && getPlain(dst.getValueTreeState(), "bypass") == 0, "missing params take defaults", snapshot(dst.getValueTreeState()));
        const auto before = snapshot(src.getValueTreeState());
        const char* bad[] = {
            R"({"schemaVersion":1,"module":"chug","params":{"grind":10},"assets":[]})",
            R"({"schemaVersion":1,"module":"grind","params":{"grind":10,"low_cut":500},"assets":[]})",
            R"({"schemaVersion":1,"module":"grind","params":{"grind":"10"},"assets":[]})",
            R"({"schemaVersion":1,"module":"grind","params":{"mode":"Fuzz"},"assets":[]})",
            R"({"schemaVersion":2,"module":"grind","params":{},"assets":[]})",
            R"({"schemaVersion":1,"module":"grind","params":{"grind":NaN},"assets":[]})",
            "not json", ""};
        for (const char* b : bad) {
            err.clear();
            check(! src.importPresetJson(b, err) && ! err.empty() && snapshot(src.getValueTreeState()) == before,
                  std::string("rejected, nothing applied: ") + b, err);
        }
    }

    {   // State
        GrindSatelliteProcessor a; setCustom(a.getValueTreeState());
        juce::MemoryBlock m1, m2;
        a.getStateInformation(m1);
        GrindSatelliteProcessor b;
        b.setStateInformation(m1.getData(), static_cast<int>(m1.getSize()));
        b.getStateInformation(m2);
        check(snapshot(a.getValueTreeState()) == snapshot(b.getValueTreeState()) && m1 == m2, "state save -> open -> save",
              snapshot(b.getValueTreeState()));
        const char junk[] = "junk";
        b.setStateInformation(junk, sizeof(junk));
        check(snapshot(b.getValueTreeState()) == snapshot(a.getValueTreeState()), "garbage state ignored");
    }

    // Output: satellite == GrindPedal for every mode / clip, several rates and block sizes.
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        const Buf in = signal(static_cast<int>(sr / 2), sr);
        for (int mode = 0; mode < 3; ++mode)
            for (int clip = 0; clip < 2; ++clip) {
                bool same = true;
                for (int block : {1, 64, 512, 1024}) {
                    GrindSatelliteProcessor p; auto& a = p.getValueTreeState();
                    setPlain(a, "mode", mode); setPlain(a, "clip", clip);
                    GrindPedal pedal; pedal.prepare(sr);
                    GrindPedal::Parameters gp;
                    gp.on = true; gp.mode = GrindSatelliteProcessor::dspMode(mode); gp.boostPct = 72; gp.saturation = clip == 1;
                    gp.trimDb = getPlain(a, "out_trim"); gp.lowCutHz = 110; gp.midBoostDb = 4.5f;
                    Buf ref; ref.makeCopyOf(in);
                    for (int pos = 0; pos < ref.getNumSamples(); pos += block) {
                        float* ch[2] = {ref.getWritePointer(0) + pos, ref.getWritePointer(1) + pos};
                        pedal.process(ch, 2, std::min(block, ref.getNumSamples() - pos), gp);
                    }
                    same = same && identical(render(p, in, sr, block), ref);
                }
                check(same, "satellite == GrindPedal, blocks 1/64/512/1024, sr " + std::to_string(static_cast<int>(sr))
                                + " mode " + std::to_string(mode) + " clip " + std::to_string(clip));
            }
    }

    // Output: satellite == BuzzRig built-in Grind (all other blocks off). BuzzRig has no Low Cut / Mid
    // Boost: its voicing is 120 Hz / +6 dB in both saturating modes.
    for (double sr : {48000.0, 96000.0}) {
        const Buf in = signal(static_cast<int>(sr / 2), sr);
        for (int mode = 0; mode < 3; ++mode)
            for (int block : {64, 512}) {
                BuzzRigProcessor rig; auto& r = rig.getAPVTS();
                for (const char* id : {P::kSecPreFxOn, P::kSecPitchOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kWowOn, P::kOctOn,
                                       P::kOdOn, P::kDrtOn, P::kPhsrOn, P::kChrOn, P::kDoublerOn, P::kTunerMute, P::kInputGain,
                                       P::kOutputGain, P::kTranspose, P::kChug}) setPlain(r, id, 0);
                setPlain(r, P::kGateThresh, -96); setPlain(r, P::kSecDriveOn, 1); setPlain(r, P::kGrindOn, 1);
                setPlain(r, P::kGrindMode, GrindSatelliteProcessor::dspMode(mode)); setPlain(r, P::kGrindBoost, 60);
                setPlain(r, P::kGrindTrim, -3);
                GrindSatelliteProcessor sat; auto& a = sat.getValueTreeState();
                setPlain(a, "mode", mode); setPlain(a, "grind", 60); setPlain(a, "out_trim", -3);
                setPlain(a, "low_cut", 120); setPlain(a, "mid_boost", 6);
                const Buf x = render(rig, in, sr, block);
                // BuzzRig reports a latency-matched dry path (transpose 0) ahead of the Pre-FX: the pedal there sees the input
                // delayed by that latency, so the satellite gets the same delayed signal. The DRIVE chain is reported too, but
                // stands around and behind the pedal: its delay is found in the output, less what the oversampler of GRIT takes.
                const int lat = rig.getLatencySamples() - BuzzRigProcessor::kDriveLatency;
                const int behind = BuzzRigProcessor::kDriveLatency - (GrindSatelliteProcessor::dspMode(mode) == GrindPedal::PreEq ? 0 : BuzzRigProcessor::kDriveDelay[0]);
                Buf late(2, in.getNumSamples()); late.clear();
                for (int c = 0; c < 2; ++c) late.copyFrom(c, lat, in, c, 0, in.getNumSamples() - lat);
                const Buf z = render(sat, late, sr, block);
                Buf y(2, z.getNumSamples()); y.clear();
                for (int c = 0; c < 2; ++c) y.copyFrom(c, behind, z, c, 0, z.getNumSamples() - behind);
                // From 20 ms on: during the 15 ms fade-in of the start the dry signal of BuzzRig waits for the oversampler, the satellite's does not.
                check(identical(x, y, juce::roundToInt(sr * 0.02) + behind) && y.getMagnitude(0, y.getNumSamples()) > 0.001f && ! identical(y, late),
                      "satellite == BuzzRig Grind, sr " + std::to_string(static_cast<int>(sr)) + " mode " + std::to_string(mode)
                          + " block " + std::to_string(block));
            }
    }

    {   // Bypass, latency, allocations, voicing changes while playing, mono
        const double sr = 48000.0;
        const Buf in = signal(24000, sr);
        GrindSatelliteProcessor p; setPlain(p.getValueTreeState(), "bypass", 1);
        check(identical(render(p, in, sr, 256), in) && p.getLatencySamples() == 0, "bypass = exact input, latency 0");

        GrindSatelliteProcessor q; auto& a = q.getValueTreeState();
        q.setPlayConfigDetails(2, 2, sr, 64); q.prepareToPlay(sr, 64);
        juce::MidiBuffer midi; Buf w(2, 64);
        long allocs = 0; bool finite = true; float prev = 0, step = 0, held = 0;
        for (int blk = 0; blk < 1500; ++blk) {
            if (blk == 300) setPlain(a, "low_cut", 280);
            if (blk == 500) setPlain(a, "mid_boost", -6);
            if (blk == 700) setPlain(a, "mode", 1);
            if (blk == 900) setPlain(a, "bypass", 1);
            if (blk == 1100) setPlain(a, "bypass", 0);
            for (int i = 0; i < 64; ++i) {
                const float v = 0.04f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * (blk * 64 + i) / sr));
                w.setSample(0, i, v); w.setSample(1, i, v);
            }
            g_allocs = 0; g_count = true;
            q.processBlock(w, midi);
            g_count = false; allocs += g_allocs.load();
            for (int i = 0; i < 64; ++i) {
                const float v = w.getSample(0, i), d = std::abs(v - prev);
                finite = finite && std::isfinite(v);
                if (blk > 100 && blk < 300) held = std::max(held, d);
                if (blk >= 300) step = std::max(step, d);
                prev = v;
            }
        }
        check(allocs == 0, "no allocations in processBlock", std::to_string(allocs));
        check(finite && step <= held * 1.2f, "low_cut / mid_boost / mode / bypass changes: no step above the steady signal",
              std::to_string(step) + " vs " + std::to_string(held));

        GrindSatelliteProcessor m;
        check(m.checkBusesLayoutSupported({{juce::AudioChannelSet::mono()}, {juce::AudioChannelSet::mono()}}), "mono layout");
    }

    {   // Voicing change while playing: output does not depend on the block size
        auto run = [](int block) {
            const Buf in = signal(16384, 48000.0);
            GrindSatelliteProcessor p; auto& a = p.getValueTreeState();
            p.setPlayConfigDetails(2, 2, 48000.0, block); p.prepareToPlay(48000.0, block);
            Buf out(2, in.getNumSamples()); juce::MidiBuffer midi;
            for (int pos = 0; pos < in.getNumSamples(); pos += block) {
                if (pos == 4096) { setPlain(a, "low_cut", 250); setPlain(a, "mid_boost", 11); }
                Buf w(2, block);
                for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, block);
                p.processBlock(w, midi);
                for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, w, c, 0, block);
            }
            return out;
        };
        const Buf ref = run(16);
        check(identical(run(64), ref) && identical(run(512), ref), "low_cut / mid_boost glide is block size independent");
    }

    // Optional: write an editor snapshot for visual inspection.
    // Only a *.png path is accepted: the snapshot replaces the file, so a WAV passed by mistake must survive.
    if (argc > 1 && juce::String::fromUTF8(argv[1]).endsWithIgnoreCase(".png")) {
        GrindSatelliteProcessor p;
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        juce::File file(juce::String::fromUTF8(argv[1]));
        file.deleteFile();
        juce::FileOutputStream os(file);
        juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds(), true, 2.0f), os);
    }

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
