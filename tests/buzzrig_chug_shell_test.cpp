// buzzrig_chug_shell_test — 04-sub-c: Chug Advanced + Sub Mix in both shells (BuzzRig chugAdv_*, satellite header).
// Offline processor tests, no host. Exit 0 = all PASS. Optional argv[1] = DI WAV for the equivalence run.
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/ChugSatelliteProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::satellite::ChugSatelliteProcessor;
namespace P = buzzrig::param;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { std::cout << "missing parameter " << id << "\n"; ++g_fail; return; }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static float getPlain(juce::AudioProcessorValueTreeState& a, const char* id) {
    return a.getRawParameterValue(id)->load();
}
static bool is(juce::AudioProcessorValueTreeState& a, const char* id, double want) {
    return std::abs(static_cast<double>(getPlain(a, id)) - want) < 1e-3;   // host float32 grid (skew/step round trip)
}

// Same set as buzzrig_render --all-off: every section and pedal off, unity trims, gate off.
static void allOff(juce::AudioProcessorValueTreeState& a) {
    const std::pair<const char*, double> offs[] = {
        {P::kPitchSecOn, 0}, {P::kPreFxSecOn, 0}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0},
        {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
        {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
    };
    for (const auto& [id, v] : offs) setPlain(a, id, v);
}

struct Card {
    float chug = 50, lowCut = 85, focus = 145, trim = 0, mode = 0, bypass = 0, sub = 0;
};
static void applyCardBuzz(juce::AudioProcessorValueTreeState& a, const Card& c) {
    setPlain(a, P::kChugAdvEngine, 1);
    setPlain(a, P::kChugAdvChug, c.chug);
    setPlain(a, P::kChugAdvLowCut, c.lowCut);
    setPlain(a, P::kChugAdvFocus, c.focus);
    setPlain(a, P::kChugAdvTrim, c.trim);
    setPlain(a, P::kChugAdvMode, c.mode);
    setPlain(a, P::kChugAdvBypass, c.bypass);
    setPlain(a, P::kChugAdvSubMix, c.sub);
}
static void applyCardSat(juce::AudioProcessorValueTreeState& a, const Card& c) {
    setPlain(a, "chug", c.chug);
    setPlain(a, "low_cut", c.lowCut);
    setPlain(a, "focus_freq", c.focus);
    setPlain(a, "out_trim", c.trim);
    setPlain(a, "mode", c.mode);
    setPlain(a, "bypass", c.bypass);
    setPlain(a, "sub_mix", c.sub);
}

static void prepare(juce::AudioProcessor& p, double sr, int block) {
    p.setPlayConfigDetails(2, 2, sr, block);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block);
}

static juce::AudioBuffer<float> run(juce::AudioProcessor& p, const juce::AudioBuffer<float>& in, int block) {
    juce::AudioBuffer<float> out(2, in.getNumSamples());
    juce::MidiBuffer midi;
    for (int pos = 0; pos < in.getNumSamples(); pos += block) {
        const int n = std::min(block, in.getNumSamples() - pos);
        juce::AudioBuffer<float> work(2, n);
        for (int c = 0; c < 2; ++c) work.copyFrom(c, 0, in, c, pos, n);
        p.processBlock(work, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, work, c, 0, n);
    }
    return out;
}

// Plucked low notes (B1 61.7 Hz, A1 55 Hz, G#1 51.9 Hz) with harmonics + a chord burst, stereo identical.
static juce::AudioBuffer<float> makeInput(double sr, double seconds) {
    const int n = static_cast<int>(sr * seconds);
    juce::AudioBuffer<float> b(2, n);
    b.clear();
    const double notes[] = {61.74, 55.0, 51.91, 82.41, 110.0};
    for (int k = 0; k < 5; ++k) {
        const int start = static_cast<int>(sr * (0.1 + 0.55 * k));
        const int len = static_cast<int>(sr * 0.5);
        for (int i = 0; i < len && start + i < n; ++i) {
            const double t = i / sr;
            const double env = std::exp(-t * 7.0) * std::min(1.0, i / (0.002 * sr));
            double v = 0;
            for (int h = 1; h <= 6; ++h) v += std::sin(2.0 * juce::MathConstants<double>::pi * notes[k] * h * t) / h;
            for (int c = 0; c < 2; ++c) b.setSample(c, start + i, static_cast<float>(0.25 * env * v));
        }
    }
    return b;
}

static double maxAbsDiff(const juce::AudioBuffer<float>& a, int offA, const juce::AudioBuffer<float>& b, int offB, int count) {
    double m = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < count; ++i)
            m = std::max(m, std::abs(static_cast<double>(a.getSample(c, offA + i)) - b.getSample(c, offB + i)));
    return m;
}
// The state-variable filters stop decaying around 1e-36: smaller changes are flushed to zero. Both engines leave that on their
// output after every note, so an engine that keeps running (04-chug-switch) is silent below this level, not at exactly 0.
static constexpr float kRoundingTail = 1e-30f;
static double toDb(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }


// --bench in.wav [block] : per-callback wall time of the full BuzzRig processor, Legacy vs Advanced engine (04-sub-c CPU).
static int bench(const std::string& path, int block, bool fullChain) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(juce::File(path)));
    if (!r) { std::cout << "cannot read " << path << "\n"; return 2; }
    const int n = static_cast<int>(r->lengthInSamples);
    juce::AudioBuffer<float> raw(static_cast<int>(r->numChannels), n), in(2, n);
    r->read(&raw, 0, n, 0, true, true);
    in.copyFrom(0, 0, raw, 0, 0, n);
    in.copyFrom(1, 0, raw, raw.getNumChannels() > 1 ? 1 : 0, 0, n);
    const double sr = r->sampleRate;
    struct Cfg { const char* name; int engine; float sub; };
    const Cfg cfgs[] = {{"Legacy Chug 50 %", 0, 0}, {"Legacy, Sub 100 %", 0, 100}, {"Advanced Sub 0 %", 1, 0}, {"Advanced Sub 100 %", 1, 100}};
    std::cout << "bench " << path << " sr=" << sr << " block=" << block << " chain=" << (fullChain ? "default presets (program 0)" : "all-off") << "\n";
    for (int rep = 0; rep < 2; ++rep)
    for (const auto& cfg : cfgs) {
        BuzzRigProcessor bz;
        prepare(bz, sr, block);
        if (fullChain) bz.setCurrentProgram(0); else allOff(bz.getAPVTS());
        setPlain(bz.getAPVTS(), P::kChug, 50);
        Card c; c.sub = cfg.sub; applyCardBuzz(bz.getAPVTS(), c);
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, cfg.engine);
        bz.performHousekeeping();
        std::vector<double> us;
        us.reserve(static_cast<size_t>(n / block + 1));
        juce::MidiBuffer midi;
        for (int pos = 0; pos < n; pos += block) {
            const int len = std::min(block, n - pos);
            juce::AudioBuffer<float> w(2, len);
            for (int ch = 0; ch < 2; ++ch) w.copyFrom(ch, 0, in, ch, pos, len);
            const auto t0 = std::chrono::steady_clock::now();
            bz.processBlock(w, midi);
            us.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
        }
        double total = 0; for (double v : us) total += v;
        std::sort(us.begin(), us.end());
        const double blockUs = 1e6 * block / sr;
        std::cout << std::fixed << std::setprecision(1) << (rep ? "rep2 " : "rep1 ") << std::left << std::setw(20) << cfg.name << std::right
                  << " mean " << total / us.size() << " us  p50 " << us[us.size() / 2] << "  p99 " << us[static_cast<size_t>(0.99 * (us.size() - 1))]
                  << "  max " << us.back() << " us  | block " << blockUs << " us  p99 " << 100.0 * us[static_cast<size_t>(0.99 * (us.size() - 1))] / blockUs
                  << " %  mean " << 100.0 * total / us.size() / blockUs << " %  over " << (us.end() - std::upper_bound(us.begin(), us.end(), blockUs)) << "/" << us.size() << "\n";
    }
    return 0;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (argc > 2 && std::string(argv[1]) == "--bench")
        return bench(argv[2], argc > 3 ? std::atoi(argv[3]) : 64, argc > 4);
    const std::string diPath = argc > 1 ? argv[1] : "";

    // ---- 1. Parameter layout ------------------------------------------------------------------------------------
    {
        BuzzRigProcessor bz;
        auto& a = bz.getAPVTS();
        const auto& ps = bz.getParameters();
        const int n = ps.size();
        const char* block[] = {"chugAdv_chug", "chugAdv_low_cut", "chugAdv_focus_freq", "chugAdv_out_trim", "chugAdv_mode",
                               "chugAdv_bypass", "chugAdv_sub_mix", "chugAdv_engine",
                               "kgMode"};   // 08-gate-expander appended kgMode after the Chug Advanced block
        auto param = [&](int i) { return dynamic_cast<juce::AudioProcessorParameterWithID*>(ps[i]); };
        int first = -1;
        for (int i = 0; i < n; ++i)
            if (param(i)->getParameterID() == block[0]) first = i;
        // Later cards append after kgMode, so the block is located by ID, not counted from the end of the list.
        bool order = first > 0 && first + 9 <= n && param(first - 1)->getParameterID() == P::kKgBypass;
        for (int i = 0; i < 9 && order; ++i)
            order = param(first + i)->getParameterID() == block[i];
        check(order, "BuzzRig: chugAdv_* + engine, then kgMode, are 9 consecutive parameters in descriptor order right after kgBypass, "
                     "Sub Mix last of the module", "first idx " + std::to_string(first) + " of " + std::to_string(n));
        std::string badHint;
        for (const char* id : block) {
            auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(a.getParameter(id));
            if (w == nullptr || w->getVersionHint() != 2) badHint += std::string(id) + " ";
        }
        check(badHint.empty(), "BuzzRig: chugAdv_*, engine and kgMode carry version hint 2", badHint);
        check(getPlain(a, P::kChugAdvSubMix) == 0.0f, "BuzzRig: Sub Mix default 0 %");
        check(getPlain(a, P::kChugAdvEngine) == 0.0f, "BuzzRig: engine default Legacy");
        check(is(a, P::kChugAdvChug, 50) && is(a, P::kChugAdvLowCut, 85) && is(a, P::kChugAdvFocus, 145) && is(a, P::kChugAdvTrim, 0),
              "BuzzRig: Advanced defaults 50 % / 85 Hz / 145 Hz / 0 dB",
              std::to_string(getPlain(a, P::kChugAdvChug)) + "/" + std::to_string(getPlain(a, P::kChugAdvLowCut)) + "/"
                  + std::to_string(getPlain(a, P::kChugAdvFocus)) + "/" + std::to_string(getPlain(a, P::kChugAdvTrim)));
        auto* sub = dynamic_cast<juce::AudioParameterFloat*>(a.getParameter(P::kChugAdvSubMix));
        check(sub && sub->range.start == 0.0f && sub->range.end == 100.0f && sub->range.interval == 1.0f && sub->getLabel() == "%",
              "BuzzRig: Sub Mix 0..100 %, step 1 %");
        ChugSatelliteProcessor sat;
        auto& sa = sat.getValueTreeState();
        check(sa.getParameter("sub_mix") != nullptr && getPlain(sa, "sub_mix") == 0.0f && getPlain(sa, "chug") == 50.0f,
              "satellite: card ids without prefix, Chug 50 %, Sub Mix 0 %");
    }

    // ---- 2. State: old sessions, round trip, re-save -----------------------------------------------------------------
    {
        // A session written before 04-sub-c has no chugAdv_* nodes. Restore it into an instance that has values set.
        BuzzRigProcessor fresh;
        juce::MemoryBlock freshBlob;
        fresh.getStateInformation(freshBlob);
        auto xml = BuzzRigProcessor::getXmlFromBinary(freshBlob.getData(), static_cast<int>(freshBlob.getSize()));
        bool xmlOk = xml != nullptr;
        int removed = 0;
        if (xmlOk) {
            for (int i = xml->getNumChildElements() - 1; i >= 0; --i) {
                auto* c = xml->getChildElement(i);
                if (c->getStringAttribute("id").startsWith("chugAdv_")) { xml->removeChildElement(c, true); ++removed; }
            }
        }
        check(xmlOk && removed == 8, "state: default save contains the 8 new parameters", std::to_string(removed));
        juce::MemoryBlock oldBlob;
        if (xmlOk) juce::AudioProcessor::copyXmlToBinary(*xml, oldBlob);

        BuzzRigProcessor used;
        Card c; c.sub = 77; c.mode = 1; c.lowCut = 140; c.focus = 220; c.trim = -4; c.bypass = 1; c.chug = 90;
        applyCardBuzz(used.getAPVTS(), c);
        used.performHousekeeping();
        const int advLatency = used.getLatencySamples();
        used.setStateInformation(oldBlob.getData(), static_cast<int>(oldBlob.getSize()));
        auto& ua = used.getAPVTS();
        check(getPlain(ua, P::kChugAdvSubMix) == 0.0f && getPlain(ua, P::kChugAdvEngine) == 0.0f
                  && getPlain(ua, P::kChugAdvChug) == 50.0f && getPlain(ua, P::kChugAdvBypass) == 0.0f
                  && getPlain(ua, P::kChugAdvMode) == 0.0f,
              "state: pre-04-sub-c session restores Sub Mix 0 %, Legacy engine, default Advanced card");
        check(used.getLatencySamples() < advLatency, "state: PDC returns to the Legacy value after restoring an old session",
              std::to_string(advLatency) + " -> " + std::to_string(used.getLatencySamples()));

        BuzzRigProcessor src;
        Card s; s.sub = 63; s.mode = 1; s.lowCut = 120; s.focus = 200; s.trim = -3; s.bypass = 1; s.chug = 37;
        applyCardBuzz(src.getAPVTS(), s);
        src.performHousekeeping();
        juce::MemoryBlock b1;
        src.getStateInformation(b1);
        BuzzRigProcessor dst;
        dst.setStateInformation(b1.getData(), static_cast<int>(b1.getSize()));
        auto& da = dst.getAPVTS();
        const bool same = is(da, P::kChugAdvSubMix, 63) && is(da, P::kChugAdvMode, 1) && is(da, P::kChugAdvLowCut, 120)
            && is(da, P::kChugAdvFocus, 200) && is(da, P::kChugAdvTrim, -3) && is(da, P::kChugAdvBypass, 1)
            && is(da, P::kChugAdvChug, 37) && is(da, P::kChugAdvEngine, 1);
        check(same, "state: Advanced card + Sub Mix 63 % + engine survive save/restore",
              std::to_string(getPlain(da, P::kChugAdvSubMix)) + " " + std::to_string(getPlain(da, P::kChugAdvMode)) + " "
                  + std::to_string(getPlain(da, P::kChugAdvLowCut)) + " " + std::to_string(getPlain(da, P::kChugAdvFocus)) + " "
                  + std::to_string(getPlain(da, P::kChugAdvTrim)) + " " + std::to_string(getPlain(da, P::kChugAdvBypass)) + " "
                  + std::to_string(getPlain(da, P::kChugAdvChug)) + " " + std::to_string(getPlain(da, P::kChugAdvEngine)));
        check(dst.getLatencySamples() == src.getLatencySamples(), "state: restored PDC equals saved PDC without prepareToPlay",
              std::to_string(dst.getLatencySamples()));
        juce::MemoryBlock b2;
        dst.getStateInformation(b2);
        check(b1.getSize() == b2.getSize() && std::memcmp(b1.getData(), b2.getData(), b1.getSize()) == 0,
              "state: re-save after restore is byte-identical");
    }

    // ---- 3. PDC per sample rate, reported once, constant under automation -----------------------------------------
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        BuzzRigProcessor bz;
        prepare(bz, sr, 512);
        allOff(bz.getAPVTS());
        bz.performHousekeeping();
        const int legacy = bz.getLatencySamples();
        Card c; c.sub = 0;
        applyCardBuzz(bz.getAPVTS(), c);
        bz.performHousekeeping();
        const int adv0 = bz.getLatencySamples();
        c.sub = 100; applyCardBuzz(bz.getAPVTS(), c);
        bz.performHousekeeping();
        const int adv100 = bz.getLatencySamples();
        setPlain(bz.getAPVTS(), P::kChugAdvBypass, 1);
        bz.performHousekeeping();
        const int advBypass = bz.getLatencySamples();
        // Reference: the shared DSP's own latency at this rate.
        buzzrig::ChugShaper ref;
        ref.prepare(sr, buzzrig::ChugShaper::Topology::Advanced);
        const int chugL = ref.latencySamples();
        check(adv0 - legacy == chugL && adv100 == adv0 && advBypass == adv0,
              "PDC " + std::to_string(static_cast<int>(sr)) + " Hz: Advanced adds " + std::to_string(chugL)
                  + " once, same at Sub 0/100 % and bypass",
              "legacy=" + std::to_string(legacy) + " adv=" + std::to_string(adv0));
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 0);
        bz.performHousekeeping();
        check(bz.getLatencySamples() == legacy, "PDC " + std::to_string(static_cast<int>(sr)) + " Hz: back to Legacy value");
    }

    // ---- 4. Both shells give the same output (BuzzRig all-off vs satellite) ----------------------------------------------
    {
        const double sr = 48000.0;
        juce::AudioBuffer<float> in = makeInput(sr, 3.4);
        if (!diPath.empty()) {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            if (auto r = std::unique_ptr<juce::AudioFormatReader>(fm.createReaderFor(juce::File(diPath)))) {
                if (std::abs(r->sampleRate - sr) < 1.0) {
                    const int n = static_cast<int>(std::min<juce::int64>(r->lengthInSamples, static_cast<juce::int64>(sr * 20)));
                    juce::AudioBuffer<float> raw(static_cast<int>(r->numChannels), n);
                    r->read(&raw, 0, n, 0, true, true);
                    in.setSize(2, n);
                    in.copyFrom(0, 0, raw, 0, 0, n);
                    in.copyFrom(1, 0, raw, raw.getNumChannels() > 1 ? 1 : 0, 0, n);
                    std::cout << "(equivalence input: " << diPath << ", " << n << " samples)\n";
                }
            }
        }
        struct Case { const char* name; Card card; };
        std::vector<Case> cases;
        { Card c; c.sub = 0; cases.push_back({"Sub 0 %", c}); }
        { Card c; c.sub = 50; cases.push_back({"Sub 50 %", c}); }
        { Card c; c.sub = 100; c.chug = 100; c.mode = 1; c.trim = 3; c.lowCut = 60; c.focus = 110; cases.push_back({"Sub 100 %, Wide, Chug 100", c}); }
        { Card c; c.sub = 100; c.bypass = 1; c.trim = 6; cases.push_back({"bypass, Sub 100 %, Trim +6", c}); }
        for (const int block : {64, 512}) {
            for (const auto& cs : cases) {
                BuzzRigProcessor bz;
                prepare(bz, sr, block);
                allOff(bz.getAPVTS());
                applyCardBuzz(bz.getAPVTS(), cs.card);
                bz.performHousekeeping();
                ChugSatelliteProcessor sat;
                prepare(sat, sr, block);
                applyCardSat(sat.getValueTreeState(), cs.card);
                const auto outB = run(bz, in, block);
                const int delta = bz.getLatencySamples() - sat.getLatencySamples();   // upstream Transpose dry delay
                // (a) Same module input: the satellite gets the signal BuzzRig's Chug receives (delayed by `delta`).
                juce::AudioBuffer<float> shifted(2, in.getNumSamples());
                shifted.clear();
                for (int ch = 0; ch < 2; ++ch) shifted.copyFrom(ch, delta, in, ch, 0, in.getNumSamples() - delta);
                const auto outA = run(sat, shifted, block);
                const double diff = maxAbsDiff(outB, 0, outA, 0, in.getNumSamples());
                // (b) Same host input, as two tracks in a session (04-sub-c-host H4): after PDC compensation the outputs
                // must null. BuzzRig feeds Chug a copy delayed by `delta`, so the sub voice has to be shift invariant.
                ChugSatelliteProcessor sat2;
                prepare(sat2, sr, block);
                applyCardSat(sat2.getValueTreeState(), cs.card);
                const auto outS = run(sat2, in, block);
                const double diffS = maxAbsDiff(outB, delta, outS, 0, in.getNumSamples() - delta);
                double peak = 0;
                for (int c = 0; c < 2; ++c) peak = std::max<double>(peak, outA.getMagnitude(c, 0, outA.getNumSamples()));
                check(diff <= 1e-7 && peak > 0.01 && delta == bz.getLatencySamples() - 58,
                      "shells match on identical module input, block " + std::to_string(block) + ", " + cs.name,
                      "null " + std::to_string(toDb(diff)) + " dBFS, peak " + std::to_string(toDb(peak)) + " dBFS, shift " + std::to_string(delta));
                check(diffS <= 1e-7,
                      "shells match on the same host input (PDC compensated), block " + std::to_string(block) + ", " + cs.name,
                      "max|diff| " + std::to_string(diffS) + ", null " + std::to_string(toDb(diffS)) + " dBFS");
            }
        }
    }

    // ---- 5. Engine switch: entered engine starts clean (no stale tail), no NaN, stays bounded ------------------------
    {
        const double sr = 48000.0;
        const int block = 128;
        BuzzRigProcessor bz;
        prepare(bz, sr, block);
        allOff(bz.getAPVTS());
        Card c; c.sub = 100; c.chug = 100; applyCardBuzz(bz.getAPVTS(), c);
        bz.performHousekeeping();
        auto loud = makeInput(sr, 1.0);
        loud.applyGain(2.0f);
        run(bz, loud, block);                                   // load Advanced state, sub voice warm
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 0);          // leave Advanced; its delay lines still hold audio
        juce::AudioBuffer<float> silence(2, static_cast<int>(sr * 0.3));
        silence.clear();
        run(bz, silence, block);
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 1);          // re-enter: the engine ran on, it must not replay old audio
        const auto out = run(bz, silence, block);
        double peak = 0;
        for (int ch = 0; ch < 2; ++ch) peak = std::max<double>(peak, out.getMagnitude(ch, 0, out.getNumSamples()));
        check(peak < kRoundingTail, "engine re-enable: silence in -> silence out (no old audio)", juce::String(peak, 40).toStdString());
        BuzzRigProcessor sw;
        prepare(sw, sr, block);
        allOff(sw.getAPVTS());
        Card sc; sc.sub = 100; applyCardBuzz(sw.getAPVTS(), sc);
        bool finite = true; double mx = 0;
        const auto sig = makeInput(sr, 3.0);
        for (int pos = 0; pos < sig.getNumSamples(); pos += block) {
            setPlain(sw.getAPVTS(), P::kChugAdvEngine, ((pos / block) / 40) % 2);
            const int n = std::min(block, sig.getNumSamples() - pos);
            juce::AudioBuffer<float> w(2, n); juce::MidiBuffer m;
            for (int ch = 0; ch < 2; ++ch) w.copyFrom(ch, 0, sig, ch, pos, n);
            sw.processBlock(w, m);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i) { const float v = w.getSample(ch, i); finite = finite && std::isfinite(v); mx = std::max<double>(mx, std::abs(v)); }
        }
        check(finite && mx < 1.0, "engine toggled every 40 blocks: finite and bounded", "peak " + std::to_string(toDb(mx)) + " dBFS");
    }

    // ---- 5b. Engine switch during a note (04-chug-switch): no dropout, no step, settled after 10 ms, PDC afterwards --------
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        for (const auto& blocks : std::vector<std::vector<int>>{{64}, {512}, {4096}, {37, 1, 700, 64, 333}}) {
            for (const float sub : {0.0f, 50.0f}) {
                const auto in = makeInput(sr, 2.6);
                const int total = in.getNumSamples();
                // engineAt: engine wanted at this position; marks: where it changes (block starts)
                auto play = [&](auto engineAt, std::vector<int>* marks) {
                    BuzzRigProcessor bz;
                    prepare(bz, sr, 512); // 4096 and 700 are longer than prepared
                    allOff(bz.getAPVTS());
                    Card c; c.sub = sub; applyCardBuzz(bz.getAPVTS(), c);
                    setPlain(bz.getAPVTS(), P::kChug, 50);
                    juce::AudioBuffer<float> out(2, total);
                    juce::MidiBuffer midi;
                    int last = -1;
                    size_t k = 0;
                    for (int pos = 0; pos < total;) {
                        const int n = std::min(blocks[k++ % blocks.size()], total - pos);
                        const int engine = engineAt(pos);
                        if (engine != last) {
                            setPlain(bz.getAPVTS(), P::kChugAdvEngine, engine);
                            if (last >= 0 && marks != nullptr) marks->push_back(pos);
                            last = engine;
                        }
                        juce::AudioBuffer<float> w(2, n);
                        for (int ch = 0; ch < 2; ++ch) w.copyFrom(ch, 0, in, ch, pos, n);
                        bz.processBlock(w, midi);
                        for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, pos, w, ch, 0, n);
                        pos += n;
                    }
                    return out;
                };
                const juce::AudioBuffer<float> steady[2] = {play([](int) { return 0; }, nullptr), play([](int) { return 1; }, nullptr)};
                std::vector<int> marks;
                const auto sw = play([sr](int pos) { return static_cast<int>(pos / (0.17 * sr)) % 2; }, &marks);
                const int w5 = static_cast<int>(0.005 * sr), fade = static_cast<int>(std::lround(0.010 * sr));
                double ratio = 0; int zeros = 0, unsettled = 0;
                for (size_t k = 0; k < marks.size(); ++k) {
                    const int b = marks[k], to = k % 2 == 0 ? 1 : 0, end = k + 1 < marks.size() ? marks[k + 1] : total;
                    double natural = 1e-6, step = 0;
                    int run0 = 0;
                    for (int i = b - w5; i < std::min(end, b + fade + w5); ++i) {
                        for (const auto& r : steady) natural = std::max<double>(natural, std::abs(r.getSample(0, i) - r.getSample(0, i - 1)));
                        if (i < b) continue;
                        step = std::max<double>(step, std::abs(sw.getSample(0, i) - sw.getSample(0, i - 1)));
                        const bool hole = sw.getSample(0, i) == 0.0f && std::abs(steady[to].getSample(0, i)) > 1e-4f;
                        zeros = std::max(zeros, run0 = hole ? run0 + 1 : 0);
                    }
                    ratio = std::max(ratio, step / natural);
                    // Behind the Chug stands the DRIVE chain with its constant delay: the 10 ms arrive that much later.
                    for (int i = b + fade + BuzzRigProcessor::kDriveLatency; i < end; ++i) unsettled += sw.getSample(0, i) != steady[to].getSample(0, i);
                }
                check(marks.size() >= 8 && ratio <= 2.0 && zeros <= 8 && unsettled == 0,
                      "engine switch " + std::to_string(static_cast<int>(sr)) + " Hz, block " + std::to_string(blocks[0]) + (blocks.size() > 1 ? " (variable)" : "")
                          + ", Sub " + std::to_string(static_cast<int>(sub)) + ": no step, no hole, equal to the steady engine after 10 ms",
                      std::to_string(marks.size()) + " switches, step/natural " + std::to_string(ratio) + ", zeros " + std::to_string(zeros)
                          + ", differing samples " + std::to_string(unsettled));
            }
        }
    }
    {
        const double sr = 48000.0;
        BuzzRigProcessor bz;
        prepare(bz, sr, 64);
        allOff(bz.getAPVTS());
        bz.performHousekeeping();
        const int legacy = bz.getLatencySamples();
        const auto sig = makeInput(sr, 0.3);
        juce::AudioBuffer<float> block64(2, 64);
        auto feed = [&](int blocks) {
            for (int k = 0; k < blocks; ++k) {
                for (int ch = 0; ch < 2; ++ch) block64.copyFrom(ch, 0, sig, ch, 6000 + 64 * k, 64);
                juce::MidiBuffer m;
                bz.processBlock(block64, m);
            }
            bz.performHousekeeping();
            return bz.getLatencySamples();
        };
        feed(20);
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 1);
        const int during = feed(7), after = feed(1); // 448 and 512 of 480 samples
        check(during == legacy && after > legacy, "engine switch: PDC is published after the crossfade",
              std::to_string(legacy) + " / " + std::to_string(during) + " -> " + std::to_string(after));
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 0);
        const int back = feed(3);
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 1);
        check(back == after && feed(3) == after, "engine switch: PDC stays when the switch is taken back halfway");
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 0);
        juce::Thread::sleep(1100);
        bz.performHousekeeping();
        check(bz.getLatencySamples() == legacy, "engine switch: without running audio the PDC follows the parameter");
        // The octave voice is off while Legacy plays at Sub Mix 0: switched on later it must not replay what it held.
        BuzzRigProcessor sub;
        prepare(sub, sr, 64);
        allOff(sub.getAPVTS());
        Card c; c.sub = 50; applyCardBuzz(sub.getAPVTS(), c);
        run(sub, makeInput(sr, 0.4), 64);
        c.sub = 0; applyCardBuzz(sub.getAPVTS(), c);
        setPlain(sub.getAPVTS(), P::kChugAdvEngine, 0);
        juce::AudioBuffer<float> silence(2, static_cast<int>(0.5 * sr));
        silence.clear();
        run(sub, silence, 64);
        c.sub = 50; applyCardBuzz(sub.getAPVTS(), c);
        const auto out = run(sub, silence, 64);
        check(out.getMagnitude(0, out.getNumSamples()) < kRoundingTail, "engine switch: a paused octave voice starts empty");
    }

    // ---- 6. Sub Mix automation 0->100->0 through the host parameter, block 64/511 ----------------------------------------
    for (const int block : {64, 511}) {
        const double sr = 48000.0;
        BuzzRigProcessor bz;
        prepare(bz, sr, block);
        allOff(bz.getAPVTS());
        Card c; c.sub = 0; c.chug = 0; applyCardBuzz(bz.getAPVTS(), c);
        const int n = static_cast<int>(sr * 4);
        juce::AudioBuffer<float> in(2, n);
        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch) in.setSample(ch, i, 0.12f * std::sin(2.0f * juce::MathConstants<float>::pi * 200.0f * static_cast<float>(i) / static_cast<float>(sr)));
        juce::AudioBuffer<float> out(2, n);
        juce::MidiBuffer midi;
        for (int pos = 0; pos < n; pos += block) {
            const float t = static_cast<float>(pos) / static_cast<float>(n);
            setPlain(bz.getAPVTS(), P::kChugAdvSubMix, std::round(100.0f * (t < 0.5f ? t * 2.0f : 2.0f - t * 2.0f)));
            const int len = std::min(block, n - pos);
            juce::AudioBuffer<float> w(2, len);
            for (int ch = 0; ch < 2; ++ch) w.copyFrom(ch, 0, in, ch, pos, len);
            bz.processBlock(w, midi);
            for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, pos, w, ch, 0, len);
        }
        double maxStep = 0, mx = 0; bool finite = true;
        const int skip = static_cast<int>(sr * 0.2);
        for (int i = skip + 1; i < n; ++i) {
            const double d = std::abs(static_cast<double>(out.getSample(0, i)) - out.getSample(0, i - 1));
            maxStep = std::max(maxStep, d);
            mx = std::max<double>(mx, std::abs(out.getSample(0, i)));
            finite = finite && std::isfinite(out.getSample(0, i));
        }
        // 200 Hz sine 0.12 FS has a natural step <= 2*pi*200/48000*0.12 = 0.0031; sub adds 100 Hz at <= ~0.1 FS.
        check(finite && maxStep < 0.03, "Sub Mix automation 0->100->0, block " + std::to_string(block) + ": no steps",
              "max step " + std::to_string(maxStep) + " FS, peak " + std::to_string(mx) + " FS");
    }

    // ---- 7. Sub Mix ceiling 50 % (04-sub-limit, R8): the parameter keeps 0..100, the sound stops at 50 --------------
    {
        const double sr = 48000.0;
        const auto in = makeInput(sr, 3.4);
        // Constant value (sweep == false) or 0 -> 100 -> 0 automation, optionally clipped to `ceil` by the host side.
        auto render = [&](bool satellite, int block, float value, bool sweep, float ceil) {
            BuzzRigProcessor bz;
            ChugSatelliteProcessor sat;
            juce::AudioProcessor& p = satellite ? static_cast<juce::AudioProcessor&>(sat) : static_cast<juce::AudioProcessor&>(bz);
            auto& a = satellite ? sat.getValueTreeState() : bz.getAPVTS();
            const char* id = satellite ? "sub_mix" : P::kChugAdvSubMix;
            prepare(p, sr, block);
            Card c; c.sub = 0;
            if (satellite) applyCardSat(a, c); else { allOff(a); applyCardBuzz(a, c); }
            setPlain(a, id, sweep ? 0.0f : value);
            if (!satellite) bz.performHousekeeping();
            juce::AudioBuffer<float> out(2, in.getNumSamples());
            juce::MidiBuffer midi;
            for (int pos = 0; pos < in.getNumSamples(); pos += block) {
                const int n = std::min(block, in.getNumSamples() - pos);
                if (sweep) {
                    const float t = static_cast<float>(pos) / static_cast<float>(in.getNumSamples());
                    setPlain(a, id, std::min(ceil, std::round(100.0f * (t < 0.5f ? t * 2.0f : 2.0f - t * 2.0f))));
                }
                juce::AudioBuffer<float> w(2, n);
                for (int ch = 0; ch < 2; ++ch) w.copyFrom(ch, 0, in, ch, pos, n);
                p.processBlock(w, midi);
                for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, pos, w, ch, 0, n);
            }
            return out;
        };
        const int len = in.getNumSamples();
        for (const bool satellite : {false, true}) {
            const std::string who = satellite ? "satellite" : "BuzzRig";
            for (const int block : {64, 512}) {
                const auto o0 = render(satellite, block, 0, false, 100), o25 = render(satellite, block, 25, false, 100),
                           o50 = render(satellite, block, 50, false, 100), o70 = render(satellite, block, 70, false, 100),
                           o100 = render(satellite, block, 100, false, 100);
                const std::string tag = who + ", block " + std::to_string(block);
                check(maxAbsDiff(o50, 0, o0, 0, len) > 1e-3 && maxAbsDiff(o50, 0, o25, 0, len) > 1e-3,
                      "sub ceiling, " + tag + ": 0 / 25 / 50 % still differ");
                check(maxAbsDiff(o70, 0, o50, 0, len) == 0.0 && maxAbsDiff(o100, 0, o50, 0, len) == 0.0,
                      "sub ceiling, " + tag + ": 70 and 100 % are bit-identical to 50 %",
                      "max|diff| " + std::to_string(maxAbsDiff(o70, 0, o50, 0, len)) + " / " + std::to_string(maxAbsDiff(o100, 0, o50, 0, len)));
                const auto swept = render(satellite, block, 0, true, 100), clipped = render(satellite, block, 0, true, 50);
                check(maxAbsDiff(swept, 0, clipped, 0, len) == 0.0 && maxAbsDiff(swept, 0, o0, 0, len) > 1e-3,
                      "sub ceiling, " + tag + ": automation 0->100->0 sounds as min(x, 50)",
                      "max|diff| " + std::to_string(maxAbsDiff(swept, 0, clipped, 0, len)));
            }
        }
        // An old session with 70 % stays 70 % through load -> save, in both shells.
        for (const bool satellite : {false, true}) {
            auto make = [&] {
                std::unique_ptr<juce::AudioProcessor> p;
                if (satellite) p = std::make_unique<ChugSatelliteProcessor>(); else p = std::make_unique<BuzzRigProcessor>();
                return p;
            };
            auto apvts = [&](juce::AudioProcessor& p) -> juce::AudioProcessorValueTreeState& {
                return satellite ? static_cast<ChugSatelliteProcessor&>(p).getValueTreeState()
                                 : static_cast<BuzzRigProcessor&>(p).getAPVTS();
            };
            const char* id = satellite ? "sub_mix" : P::kChugAdvSubMix;
            auto a = make(), b = make(), c = make();
            setPlain(apvts(*a), id, 70);
            juce::MemoryBlock s1, s2, s3;
            a->getStateInformation(s1);
            b->setStateInformation(s1.getData(), static_cast<int>(s1.getSize()));
            b->getStateInformation(s2);
            c->setStateInformation(s2.getData(), static_cast<int>(s2.getSize()));
            c->getStateInformation(s3);
            check(getPlain(apvts(*b), id) == 70.0f && getPlain(apvts(*c), id) == 70.0f && s1 == s2 && s2 == s3,
                  std::string(satellite ? "satellite" : "BuzzRig") + ": save -> load -> save keeps Sub Mix 70 %",
                  std::to_string(getPlain(apvts(*c), id)));
            auto* prm = apvts(*c).getParameter(id);
            check(prm->getText(prm->getValue(), 0) == "50",
                  std::string(satellite ? "satellite" : "BuzzRig") + ": host shows 70 % as 50",
                  prm->getText(prm->getValue(), 0).toStdString());
        }
    }

    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
