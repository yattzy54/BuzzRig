// buzzrig_chug_shell_test — 04-sub-c: Chug Advanced in both shells (BuzzRig chugAdv_*, satellite header).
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
        {P::kSecPreFxOn, 0}, {P::kSecPitchOn, 0}, {P::kSecDriveOn, 0}, {P::kSecModOn, 0}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0},
        {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
        {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
    };
    for (const auto& [id, v] : offs) setPlain(a, id, v);
}

struct Card {
    float chug = 50, lowCut = 85, focus = 145, trim = 0, mode = 0, bypass = 0;
};
static void applyCardBuzz(juce::AudioProcessorValueTreeState& a, const Card& c) {
    setPlain(a, P::kChugAdvEngine, 1);
    setPlain(a, P::kChugAdvChug, c.chug);
    setPlain(a, P::kChugAdvLowCut, c.lowCut);
    setPlain(a, P::kChugAdvFocus, c.focus);
    setPlain(a, P::kChugAdvTrim, c.trim);
    setPlain(a, P::kChugAdvMode, c.mode);
    setPlain(a, P::kChugAdvBypass, c.bypass);
}
static void applyCardSat(juce::AudioProcessorValueTreeState& a, const Card& c) {
    setPlain(a, "chug", c.chug);
    setPlain(a, "low_cut", c.lowCut);
    setPlain(a, "focus_freq", c.focus);
    setPlain(a, "out_trim", c.trim);
    setPlain(a, "mode", c.mode);
    setPlain(a, "bypass", c.bypass);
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
    struct Cfg { const char* name; int engine; };
    const Cfg cfgs[] = {{"Legacy Chug 50 %", 0}, {"Advanced", 1}};
    std::cout << "bench " << path << " sr=" << sr << " block=" << block << " chain=" << (fullChain ? "default presets (program 0)" : "all-off") << "\n";
    for (int rep = 0; rep < 2; ++rep)
    for (const auto& cfg : cfgs) {
        BuzzRigProcessor bz;
        prepare(bz, sr, block);
        if (fullChain) bz.setCurrentProgram(0); else allOff(bz.getAPVTS());
        setPlain(bz.getAPVTS(), P::kChug, 50);
        applyCardBuzz(bz.getAPVTS(), Card{});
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
                               "chugAdv_bypass", "chugAdv_engine",
                               "kgMode"};   // 08-gate-expander appended kgMode after the Chug Advanced block
        auto param = [&](int i) { return dynamic_cast<juce::AudioProcessorParameterWithID*>(ps[i]); };
        int first = -1;
        for (int i = 0; i < n; ++i)
            if (param(i)->getParameterID() == block[0]) first = i;
        // Later cards append after kgMode, so the block is located by ID, not counted from the end of the list.
        bool order = first > 0 && first + 8 <= n && param(first - 1)->getParameterID() == P::kKgBypass;
        for (int i = 0; i < 8 && order; ++i)
            order = param(first + i)->getParameterID() == block[i];
        check(order, "BuzzRig: chugAdv_* + engine, then kgMode, are 8 consecutive parameters in descriptor order right after kgBypass", "first idx " + std::to_string(first) + " of " + std::to_string(n));
        std::string badHint;
        for (const char* id : block) {
            auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(a.getParameter(id));
            if (w == nullptr || w->getVersionHint() != 2) badHint += std::string(id) + " ";
        }
        check(badHint.empty(), "BuzzRig: chugAdv_*, engine and kgMode carry version hint 2", badHint);
        check(getPlain(a, P::kChugAdvEngine) == 0.0f, "BuzzRig: engine default Legacy");
        check(is(a, P::kChugAdvChug, 50) && is(a, P::kChugAdvLowCut, 85) && is(a, P::kChugAdvFocus, 145) && is(a, P::kChugAdvTrim, 0),
              "BuzzRig: Advanced defaults 50 % / 85 Hz / 145 Hz / 0 dB",
              std::to_string(getPlain(a, P::kChugAdvChug)) + "/" + std::to_string(getPlain(a, P::kChugAdvLowCut)) + "/"
                  + std::to_string(getPlain(a, P::kChugAdvFocus)) + "/" + std::to_string(getPlain(a, P::kChugAdvTrim)));
        ChugSatelliteProcessor sat;
        auto& sa = sat.getValueTreeState();
        check(sa.getParameter("sub_mix") == nullptr && a.getParameter("chugAdv_sub_mix") == nullptr && getPlain(sa, "chug") == 50.0f,
              "no Sub Mix in either shell; satellite: card ids without prefix, Chug 50 %");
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
        check(xmlOk && removed == 7, "state: default save contains the 7 Chug Advanced parameters", std::to_string(removed));
        juce::MemoryBlock oldBlob;
        if (xmlOk) juce::AudioProcessor::copyXmlToBinary(*xml, oldBlob);

        BuzzRigProcessor used;
        Card c; c.mode = 1; c.lowCut = 140; c.focus = 220; c.trim = -4; c.bypass = 1; c.chug = 90;
        applyCardBuzz(used.getAPVTS(), c);
        used.performHousekeeping();
        used.setStateInformation(oldBlob.getData(), static_cast<int>(oldBlob.getSize()));
        auto& ua = used.getAPVTS();
        check(getPlain(ua, P::kChugAdvEngine) == 0.0f
                  && getPlain(ua, P::kChugAdvChug) == 50.0f && getPlain(ua, P::kChugAdvBypass) == 0.0f
                  && getPlain(ua, P::kChugAdvMode) == 0.0f,
              "state: pre-04-sub-c session restores Legacy engine, default Advanced card");
        BuzzRigProcessor src;
        Card s; s.mode = 1; s.lowCut = 120; s.focus = 200; s.trim = -3; s.bypass = 1; s.chug = 37;
        applyCardBuzz(src.getAPVTS(), s);
        src.performHousekeeping();
        juce::MemoryBlock b1;
        src.getStateInformation(b1);
        BuzzRigProcessor dst;
        dst.setStateInformation(b1.getData(), static_cast<int>(b1.getSize()));
        auto& da = dst.getAPVTS();
        const bool same = is(da, P::kChugAdvMode, 1) && is(da, P::kChugAdvLowCut, 120)
            && is(da, P::kChugAdvFocus, 200) && is(da, P::kChugAdvTrim, -3) && is(da, P::kChugAdvBypass, 1)
            && is(da, P::kChugAdvChug, 37) && is(da, P::kChugAdvEngine, 1);
        check(same, "state: Advanced card + engine survive save/restore",
              std::to_string(getPlain(da, P::kChugAdvMode)) + " "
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
        applyCardBuzz(bz.getAPVTS(), Card{});
        bz.performHousekeeping();
        const int adv = bz.getLatencySamples();
        setPlain(bz.getAPVTS(), P::kChugAdvBypass, 1);
        bz.performHousekeeping();
        const int advBypass = bz.getLatencySamples();
        check(adv == legacy && advBypass == legacy,
              "PDC " + std::to_string(static_cast<int>(sr)) + " Hz: Advanced adds nothing, also in bypass",
              "legacy=" + std::to_string(legacy) + " adv=" + std::to_string(adv));
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 0);
        bz.performHousekeeping();
        check(bz.getLatencySamples() == legacy, "PDC " + std::to_string(static_cast<int>(sr)) + " Hz: the same back on Legacy");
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
        { Card c; cases.push_back({"defaults", c}); }
        { Card c; c.chug = 100; c.mode = 1; c.trim = 3; c.lowCut = 60; c.focus = 110; cases.push_back({"Wide, Chug 100", c}); }
        { Card c; c.bypass = 1; c.trim = 6; cases.push_back({"bypass, Trim +6", c}); }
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
                // must null. BuzzRig feeds Chug a copy delayed by `delta`, so Chug has to be shift invariant.
                ChugSatelliteProcessor sat2;
                prepare(sat2, sr, block);
                applyCardSat(sat2.getValueTreeState(), cs.card);
                const auto outS = run(sat2, in, block);
                const double diffS = maxAbsDiff(outB, delta, outS, 0, in.getNumSamples() - delta);
                double peak = 0;
                for (int c = 0; c < 2; ++c) peak = std::max<double>(peak, outA.getMagnitude(c, 0, outA.getNumSamples()));
                check(diff <= 1e-7 && peak > 0.01 && sat.getLatencySamples() == 0,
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
        Card c; c.chug = 100; applyCardBuzz(bz.getAPVTS(), c);
        bz.performHousekeeping();
        auto loud = makeInput(sr, 1.0);
        loud.applyGain(2.0f);
        run(bz, loud, block);                                   // load Advanced state
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 0);          // leave Advanced; its filters still hold audio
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
        applyCardBuzz(sw.getAPVTS(), Card{});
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
            {
                const auto in = makeInput(sr, 2.6);
                const int total = in.getNumSamples();
                // engineAt: engine wanted at this position; marks: where it changes (block starts)
                auto play = [&](auto engineAt, std::vector<int>* marks) {
                    BuzzRigProcessor bz;
                    prepare(bz, sr, 512); // 4096 and 700 are longer than prepared
                    allOff(bz.getAPVTS());
                    applyCardBuzz(bz.getAPVTS(), Card{});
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
                          + ": no step, no hole, equal to the steady engine after 10 ms",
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
        check(during == legacy && after == legacy, "engine switch: the PDC does not change",
              std::to_string(legacy) + " / " + std::to_string(during) + " / " + std::to_string(after));
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 0);
        const int back = feed(3);                       // turned around half way
        setPlain(bz.getAPVTS(), P::kChugAdvEngine, 1);
        check(back == legacy && feed(3) == legacy, "engine switch: the PDC stays when the switch is taken back half way");
    }

    // ---- 6. No level hole during the switch (04-chug-fade) -------------------------------------------------------------
    // Legacy inverts the band above 226 Hz, so a plain mix of the two engines cancels half way through.
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const double hz : {1000.0, 2000.0, 4000.0, 8000.0})
            for (const double legacyKnob : {50.0, 0.0}) {
                const int total = static_cast<int>(1.2 * sr), block = 64;
                juce::AudioBuffer<float> in(2, total);
                for (int i = 0; i < total; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        in.setSample(ch, i, static_cast<float>(0.2 * std::sin(2.0 * juce::MathConstants<double>::pi * hz * i / sr)));
                auto play = [&](auto engineAt) {
                    BuzzRigProcessor bz;
                    prepare(bz, sr, block);
                    allOff(bz.getAPVTS());
                    applyCardBuzz(bz.getAPVTS(), Card{});
                    setPlain(bz.getAPVTS(), P::kChug, legacyKnob);
                    juce::AudioBuffer<float> out(2, total);
                    juce::MidiBuffer midi;
                    for (int pos = 0; pos < total; pos += block) {
                        const int n = std::min(block, total - pos);
                        setPlain(bz.getAPVTS(), P::kChugAdvEngine, engineAt(pos));
                        juce::AudioBuffer<float> w(2, n);
                        for (int ch = 0; ch < 2; ++ch) w.copyFrom(ch, 0, in, ch, pos, n);
                        bz.processBlock(w, midi);
                        for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, pos, w, ch, 0, n);
                    }
                    return out;
                };
                const auto legacy = play([](int) { return 0; }), advanced = play([](int) { return 1; });
                const int t0 = static_cast<int>(0.3 * sr) / block * block, t1 = static_cast<int>(0.45 * sr) / block * block;
                const int t2 = static_cast<int>(0.6 * sr) / block * block;
                // there and back; then turned around half way (4 blocks of 64 are 5 ms at 48 kHz), and toggled around the middle
                const int half = (static_cast<int>(0.005 * sr) + block - 1) / block * block;
                const auto sw = play([&](int pos) {
                    if (pos < t0) return 0;
                    if (pos < t1) return 1;
                    if (pos < t2) return 0;
                    if (pos < t2 + half) return 1;
                    if (pos < t2 + half + block) return 0;
                    if (pos < static_cast<int>(0.9 * sr)) return (pos / block) % 2;
                    return 1;
                });
                double worst = 100.0;
                for (const int window : {static_cast<int>(0.001 * sr), static_cast<int>(0.005 * sr)})
                    for (int i = t0 - window; i + window < total; i += std::max(1, window / 4)) {
                        double a = 0, b = 0, c = 0;
                        for (int k = 0; k < window; ++k) {
                            a += juce::square<double>(legacy.getSample(0, i + k));
                            b += juce::square<double>(advanced.getSample(0, i + k));
                            c += juce::square<double>(sw.getSample(0, i + k));
                        }
                        worst = std::min(worst, 10.0 * std::log10((c + 1e-20) / (std::min(a, b) + 1e-20)));
                    }
                double step = 0, natural = 0;
                for (int i = t0; i < total; ++i) {
                    step = std::max<double>(step, std::abs(sw.getSample(0, i) - sw.getSample(0, i - 1)));
                    natural = std::max<double>({natural, std::abs(legacy.getSample(0, i) - legacy.getSample(0, i - 1)),
                                                std::abs(advanced.getSample(0, i) - advanced.getSample(0, i - 1))});
                }
                check(worst >= -3.0 && step <= 2.0 * natural,
                      "switch keeps the level, " + std::to_string(static_cast<int>(sr)) + " Hz, tone " + std::to_string(static_cast<int>(hz))
                          + ", Legacy " + std::to_string(static_cast<int>(legacyKnob)) + " %",
                      "worst " + std::to_string(worst) + " dB, step/natural " + std::to_string(step / natural));
            }

    // ---- 7. Host reset and Tuner Mute in the middle of a switch (04-chug-reset) -----------------------------------------
    // The first attack afterwards must be that of a fresh instance in the selected engine.
    {
        const double sr = 48000.0;
        const auto note = makeInput(sr, 0.6);
        juce::AudioBuffer<float> attack(2, 9600);                        // the first note of `note` starts at 0.1 s
        for (int ch = 0; ch < 2; ++ch) attack.copyFrom(ch, 0, note, ch, 4800, attack.getNumSamples());
        for (const bool mute : {false, true})
            for (const int from : {0, 1})
                for (const int then : {0, 1}) {
                    auto make = [&](int engine) {
                        auto bz = std::make_unique<BuzzRigProcessor>();
                        prepare(*bz, sr, 64);
                        allOff(bz->getAPVTS());
                        applyCardBuzz(bz->getAPVTS(), Card{});
                        setPlain(bz->getAPVTS(), P::kChug, 100);
                        setPlain(bz->getAPVTS(), P::kChugAdvEngine, engine);
                        return bz;
                    };
                    auto bz = make(from);
                    run(*bz, note, 64);
                    setPlain(bz->getAPVTS(), P::kChugAdvEngine, 1 - from);
                    juce::AudioBuffer<float> part(2, 192);              // 192 of 480 samples of the transition
                    for (int ch = 0; ch < 2; ++ch) part.copyFrom(ch, 0, note, ch, 4900, part.getNumSamples());
                    run(*bz, part, 64);
                    if (mute) {
                        setPlain(bz->getAPVTS(), P::kTunerMute, 1);
                        run(*bz, part, 64);
                        setPlain(bz->getAPVTS(), P::kChugAdvEngine, then);
                        run(*bz, part, 64);
                        setPlain(bz->getAPVTS(), P::kTunerMute, 0);
                    } else {
                        setPlain(bz->getAPVTS(), P::kChugAdvEngine, then);
                        bz->reset();
                    }
                    const auto got = run(*bz, attack, 64);
                    // Tuner Mute forgets the whole chain, so compare with a new instance. A host reset leaves the rest of
                    // the chain as it was: compare with the same history and reset, but without a switch.
                    auto fresh = make(then);
                    if (!mute) {
                        run(*fresh, note, 64);
                        run(*fresh, part, 64);
                        fresh->reset();
                    }
                    const auto want = run(*fresh, attack, 64);
                    // A host reset keeps the delay lines of the DRIVE section: skip that much.
                    const int skip = BuzzRigProcessor::kDriveLatency + 1;
                    const double diff = maxAbsDiff(got, skip, want, skip, attack.getNumSamples() - skip);
                    check(diff <= 1e-6 && want.getMagnitude(0, attack.getNumSamples()) > 0.01f,
                          std::string(mute ? "Tuner Mute" : "host reset") + " in a switch " + std::to_string(from) + " -> " + std::to_string(1 - from)
                              + ", then engine " + std::to_string(then) + ": the next attack is a fresh one",
                          "max|diff| " + std::to_string(diff));
                }
    }

    // 04-chug-meter: active-engine reductionDb snapshot (Advanced independent of Legacy Amount, bypass, reset, block sizes)
    {
        auto makeMeterProc = [](int engine, float legacyPct, float advPct) {
            auto bz = std::make_unique<BuzzRigProcessor>();
            prepare(*bz, 48000.0, 512);
            allOff(bz->getAPVTS());
            setPlain(bz->getAPVTS(), P::kSecPreFxOn, 1);
            setPlain(bz->getAPVTS(), P::kChug, legacyPct);
            setPlain(bz->getAPVTS(), P::kChugAdvEngine, engine);
            setPlain(bz->getAPVTS(), P::kChugAdvChug, advPct);
            return bz;
        };
        const auto burst = makeInput(48000.0, 0.35);

        // 1) Advanced 100%, Legacy 0% -> snapshot shows advanced=true and GR > 0.5 dB
        auto advOnly = makeMeterProc(1, 0.0f, 100.0f);
        float advMaxDb = 0.0f;
        bool advFlag = false;
        for (int pos = 0; pos < burst.getNumSamples(); pos += 256) {
            const int n = std::min(256, burst.getNumSamples() - pos);
            juce::AudioBuffer<float> b(2, n);
            for (int c = 0; c < 2; ++c) b.copyFrom(c, 0, burst, c, pos, n);
            juce::MidiBuffer m;
            advOnly->processBlock(b, m);
            const auto s = advOnly->getChugMeterSnapshot();
            advFlag = s.advanced;
            advMaxDb = std::max(advMaxDb, s.reductionDb);
        }
        check(advFlag && advMaxDb > 0.5f,
              "04-chug-meter: Advanced 100% / Legacy 0% reports active Advanced Focus GR",
              "adv=" + std::to_string(advFlag) + " peakDb=" + std::to_string(advMaxDb));

        // 2) Legacy 100%, Advanced 0% -> snapshot shows advanced=false and GR > 0.5 dB
        auto legOnly = makeMeterProc(0, 100.0f, 0.0f);
        float legMaxDb = 0.0f;
        bool legAdvFlag = true;
        for (int pos = 0; pos < burst.getNumSamples(); pos += 256) {
            const int n = std::min(256, burst.getNumSamples() - pos);
            juce::AudioBuffer<float> b(2, n);
            for (int c = 0; c < 2; ++c) b.copyFrom(c, 0, burst, c, pos, n);
            juce::MidiBuffer m;
            legOnly->processBlock(b, m);
            const auto s = legOnly->getChugMeterSnapshot();
            legAdvFlag = s.advanced;
            legMaxDb = std::max(legMaxDb, s.reductionDb);
        }
        check(!legAdvFlag && legMaxDb > 0.5f,
              "04-chug-meter: Legacy 100% / Advanced 0% reports active Legacy Low GR",
              "adv=" + std::to_string(legAdvFlag) + " peakDb=" + std::to_string(legMaxDb));

        // 3) Bypass clears meter
        setPlain(advOnly->getAPVTS(), P::kChugAdvBypass, 1);
        juce::AudioBuffer<float> sil(2, 512); sil.clear();
        run(*advOnly, sil, 512);
        check(advOnly->getChugMeterSnapshot().reductionDb == 0.0f, "04-chug-meter: Advanced Bypass clears GR to 0 dB");

        // 4) Transport reset clears meter
        legOnly->reset();
        check(legOnly->getChugMeterSnapshot().reductionDb == 0.0f, "04-chug-meter: transport reset clears GR to 0 dB");

        // 5) Block-size invariance vs 1-sample reference (44.1 / 48 / 96 kHz x 64 / 256 / 511 / 1024)
        double maxErrDb = 0.0;
        int maxDecayLag = 0;
        bool blockOk = true;
        for (double sr : {44100.0, 48000.0, 96000.0}) {
            const int total = static_cast<int>(sr * 0.25);
            juce::AudioBuffer<float> sig(2, total); sig.clear();
            sig.setSample(0, 0, 0.8f); sig.setSample(1, 0, 0.8f);
            for (bool adv : {false, true}) {
                const auto topo = adv ? buzzrig::ChugShaper::Topology::Advanced : buzzrig::ChugShaper::Topology::Legacy;
                buzzrig::ChugShaper::ModuleValues ap;
                ap.chugPct = 100.0f; ap.mode = 0; ap.bypass = false;
                buzzrig::ChugShaper ref; ref.prepare(sr, topo);
                std::vector<float> refDb(static_cast<size_t>(total), 0.0f);
                int refDecay = total;
                for (int i = 0; i < total; ++i) {
                    juce::AudioBuffer<float> one(2, 1);
                    one.setSample(0, 0, sig.getSample(0, i));
                    one.setSample(1, 0, sig.getSample(1, i));
                    if (adv) ref.processModule(one, ap, true);
                    else     ref.process(one, 1.0f, true);
                    refDb[static_cast<size_t>(i)] = ref.reductionDb(2);
                    if (i > 16 && refDb[static_cast<size_t>(i)] < 0.05f && refDecay == total)
                        refDecay = i;
                }
                for (int blk : {64, 256, 511, 1024}) {
                    buzzrig::ChugShaper dut; dut.prepare(sr, topo);
                    int dutDecay = total;
                    for (int pos = 0; pos < total; pos += blk) {
                        const int n = std::min(blk, total - pos);
                        juce::AudioBuffer<float> b(2, n);
                        for (int c = 0; c < 2; ++c) b.copyFrom(c, 0, sig, c, pos, n);
                        if (adv) dut.processModule(b, ap, true);
                        else     dut.process(b, 1.0f, true);
                        const float d = dut.reductionDb(2);
                        const int last = pos + n - 1;
                        maxErrDb = std::max(maxErrDb, static_cast<double>(std::abs(d - refDb[static_cast<size_t>(last)])));
                        if (last > 16 && d < 0.05f && dutDecay == total)
                            dutDecay = last;
                    }
                    const int lag = std::max(0, dutDecay - refDecay);
                    maxDecayLag = std::max(maxDecayLag, lag);
                    if (lag > blk) blockOk = false;
                }
            }
        }
        check(blockOk && maxErrDb <= 0.1,
              "04-chug-meter: 44.1/48/96 kHz x 64/256/511/1024 matches 1-sample reference",
              "maxErrDb=" + std::to_string(maxErrDb) + " maxDecayLag=" + std::to_string(maxDecayLag));
    }

    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
