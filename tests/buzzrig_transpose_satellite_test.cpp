// buzzrig_transpose_satellite_test — stage 09 shell: parameters, state, preset JSON, PDC per quality, Mix/bypass
// against the delayed dry, Smooth/Step, buses, editor, no allocations in processBlock. `--m4` additionally prints the
// M4 pitch table (measurement only, not pass/fail). Exit 0 = all PASS.
#include "satellite/TransposeSatelliteProcessor.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <vector>

using buzzrig::satellite::TransposeSatelliteProcessor;
using buzzrig::satellite::TransposeSatelliteEditor;

// Allocation counter (armed around processBlock only).
static thread_local bool g_armed = false;  // the processBlock thread only: JUCE timer / loader threads may allocate meanwhile
static std::atomic<int> g_allocs{0};
void* operator new(std::size_t n) {
    if (g_armed) ++g_allocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

// What a plug-in wrapper (AU/VST3) sees: latency-change notifications from the processor.
struct LatencyCounter : juce::AudioProcessorListener {
    int latencyChanges = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { latencyChanges += d.latencyChanged ? 1 : 0; }
};

static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static float getPlain(juce::AudioProcessorValueTreeState& a, const char* id) { return a.getRawParameterValue(id)->load(); }

static const char* kIds[] = {"semitones", "cents", "mix", "mode", "bypass", "quality"};
static std::string snapshot(juce::AudioProcessorValueTreeState& a) {
    std::string s;
    for (auto* id : kIds) s += std::string(id) + "=" + std::to_string(getPlain(a, id)) + ";";
    return s;
}
static void setCustom(juce::AudioProcessorValueTreeState& a) {
    setPlain(a, "semitones", -3.37);
    setPlain(a, "cents", 12.5);
    setPlain(a, "mix", 62.5);
    setPlain(a, "mode", 1);
    setPlain(a, "bypass", 1);
    setPlain(a, "quality", 1);
}
static void prepare(TransposeSatelliteProcessor& p, double sr, int block, int in = 2, int out = 2) {
    p.setPlayConfigDetails(in, out, sr, block);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block);
}
using Vec = std::vector<float>;
// Stereo identical input, returns channel `ch` of the output.
static Vec run(TransposeSatelliteProcessor& p, const Vec& in, int block, int ch = 0, bool hostBypass = false) {
    Vec out(in.size());
    juce::MidiBuffer midi;
    for (size_t pos = 0; pos < in.size(); pos += static_cast<size_t>(block)) {
        const int n = static_cast<int>(std::min(in.size() - pos, static_cast<size_t>(block)));
        juce::AudioBuffer<float> b(2, n);
        for (int c = 0; c < 2; ++c) b.copyFrom(c, 0, in.data() + pos, n);
        g_armed = true;
        if (hostBypass) p.processBlockBypassed(b, midi); else p.processBlock(b, midi);
        g_armed = false;
        for (int i = 0; i < n; ++i) out[pos + static_cast<size_t>(i)] = b.getSample(ch, i);
    }
    return out;
}
static Vec sine(double f, double sr, double sec, double amp = 0.3) {
    Vec v(static_cast<size_t>(sr * sec));
    for (size_t i = 0; i < v.size(); ++i)
        v[i] = static_cast<float>(amp * std::sin(2.0 * juce::MathConstants<double>::pi * f * static_cast<double>(i) / sr));
    return v;
}
// Max |out[i] - in[i - lat]| from `from` on.
static double dryError(const Vec& in, const Vec& out, int lat, size_t from) {
    double m = 0;
    for (size_t i = std::max(from, static_cast<size_t>(lat)); i < out.size(); ++i)
        m = std::max(m, std::abs(static_cast<double>(out[i]) - in[i - static_cast<size_t>(lat)]));
    return m;
}
// Hann-windowed DFT amplitude at f over x[from, from+len).
static double amp(const Vec& x, size_t from, size_t len, double f, double sr) {
    std::complex<double> acc = 0, ph = 1.0;
    const auto rot = std::polar(1.0, -2.0 * juce::MathConstants<double>::pi * f / sr);
    for (size_t i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * static_cast<double>(i) / static_cast<double>(len));
        acc += ph * (w * static_cast<double>(x[from + i]));
        ph *= rot;
    }
    return 4.0 * std::abs(acc) / static_cast<double>(len);
}
// Strongest spectral line within +-60 cents of `expect`.
static double peakHz(const Vec& x, size_t from, size_t len, double expect, double sr) {
    double best = expect, bestA = 0;
    for (double c = -60; c <= 60; c += 0.5) {
        const double f = expect * std::pow(2.0, c / 1200.0), a = amp(x, from, len, f, sr);
        if (a > bestA) { bestA = a; best = f; }
    }
    double lo = best * std::pow(2.0, -0.6 / 1200.0), hi = best * std::pow(2.0, 0.6 / 1200.0);
    for (int it = 0; it < 30; ++it) {
        const double m1 = lo + (hi - lo) / 3, m2 = hi - (hi - lo) / 3;
        if (amp(x, from, len, m1, sr) < amp(x, from, len, m2, sr)) lo = m1; else hi = m2;
    }
    return 0.5 * (lo + hi);
}
// Median period between rising zero crossings (ignores isolated splice jumps).
static double medianHz(const Vec& x, size_t from, size_t len, double sr) {
    std::vector<double> t, d;
    for (size_t i = from + 1; i < from + len; ++i)
        if (x[i - 1] < 0 && x[i] >= 0) t.push_back(static_cast<double>(i - 1) + x[i - 1] / (x[i - 1] - x[i]));
    for (size_t i = 1; i < t.size(); ++i) d.push_back(t[i] - t[i - 1]);
    if (d.empty()) return 0;
    std::nth_element(d.begin(), d.begin() + static_cast<long>(d.size() / 2), d.end());
    return sr / d[d.size() / 2];
}
static double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }
static double toDb(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

struct Tone { double peakCt, medCt, residDb, spurDb, rippleDb; };
static Tone measure(float st, float ct, bool hq, double f0, double sr) {
    TransposeSatelliteProcessor p;
    auto& a = p.getValueTreeState();
    setPlain(a, "semitones", st);
    setPlain(a, "cents", ct);
    setPlain(a, "quality", hq);
    prepare(p, sr, 512);
    const auto out = run(p, sine(f0, sr, 3.5), 512);
    const double target = f0 * std::pow(2.0, (static_cast<double>(st) + ct / 100.0) / 12.0);
    const size_t from = static_cast<size_t>(sr * 1.0), len = static_cast<size_t>(sr * 2.0);
    const double f = peakHz(out, from, len, target, sr);
    const double main = amp(out, from, len, f, sr);
    // Hann-weighted power left after removing the main line (sine fit at f) = sidebands + residue + noise.
    const auto at = [&](size_t i) { return 2.0 * juce::MathConstants<double>::pi * f * static_cast<double>(i) / sr; };
    const auto hann = [&](size_t i) {
        return 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * static_cast<double>(i) / static_cast<double>(len));
    };
    std::complex<double> fit = 0;
    double wsum = 0;
    for (size_t i = 0; i < len; ++i) {
        fit += hann(i) * static_cast<double>(out[from + i]) * std::polar(1.0, -at(i));
        wsum += hann(i);
    }
    fit *= 2.0 / wsum;
    double rest = 0, rmin = 1e9, rmax = 0;
    for (size_t i = 0; i < len; ++i) {
        const double r = out[from + i] - (fit * std::polar(1.0, at(i))).real();
        rest += hann(i) * r * r;
    }
    rest /= wsum;
    const size_t win = static_cast<size_t>(sr * 0.05);
    for (size_t s = from; s + win <= from + len; s += win) {
        double e = 0;
        for (size_t i = s; i < s + win; ++i) e += static_cast<double>(out[i]) * out[i];
        e = std::sqrt(e / static_cast<double>(win));
        rmin = std::min(rmin, e);
        rmax = std::max(rmax, e);
    }
    Tone t;
    t.peakCt = cents(f, target);
    t.medCt = cents(medianHz(out, from, len, sr), target);
    t.residDb = std::abs(st) < 0.5f ? 0.0 : toDb(amp(out, from, len, f0, sr) / std::max(main, 1e-12));
    t.spurDb = 10.0 * std::log10(std::max(rest / std::max(0.5 * main * main, 1e-20), 1e-12));
    t.rippleDb = toDb(rmax / std::max(rmin, 1e-12));
    return t;
}
static void m4Table() {
    const double sr = 48000.0;
    std::printf("\nM4: 48 kHz, block 512, sine 0.3 FS, analysis 1.0..3.0 s. peak = strongest line, med = median period (cents vs target);\n");
    std::printf("resid = input pitch re main line; spur = everything except the main line (sine fit residual); ripple = 50 ms RMS max/min.\n");
    std::printf("quality  f0     st     ct    peak_ct   med_ct   resid_dB  spur_dB  ripple_dB\n");
    for (const bool hq : {false, true}) {
        double worstPeak = 0, worstMed = 0;
        for (const double f0 : {82.41, 220.0, 997.0})
            for (const float st : {-12.f, -7.f, -5.f, -4.f, -3.f, -2.f, -1.f, 1.f, 2.f, 4.f, 5.f, 7.f, 12.f}) {
                const auto t = measure(st, 0, hq, f0, sr);
                worstPeak = std::max(worstPeak, std::abs(t.peakCt));
                worstMed = std::max(worstMed, std::abs(t.medCt));
                std::printf("%-6s %6.1f %5.1f %6.1f %9.2f %8.2f %10.1f %8.1f %9.2f\n", hq ? "HQ" : "Live", f0, st, 0.0,
                            t.peakCt, t.medCt, t.residDb, t.spurDb, t.rippleDb);
            }
        for (const float st : {0.f, -2.f})
            for (const float ct : {-50.f, 50.f}) {
                const auto t = measure(st, ct, hq, 220.0, sr);
                std::printf("%-6s %6.1f %5.1f %6.1f %9.2f %8.2f %10.1f %8.1f %9.2f\n", hq ? "HQ" : "Live", 220.0, st, ct,
                            t.peakCt, t.medCt, t.residDb, t.spurDb, t.rippleDb);
            }
        std::printf("%s worst |cents| at Fine 0: peak %.2f, median %.2f\n", hq ? "HQ" : "Live", worstPeak, worstMed);
    }
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 48000.0;

    // ---- 1. Parameters and plugin shape ---------------------------------------------------------------------------
    {
        TransposeSatelliteProcessor p;
        const auto& ps = p.getParameters();
        bool order = ps.size() == 6;
        for (int i = 0; i < 6 && order; ++i)
            order = dynamic_cast<juce::AudioProcessorParameterWithID*>(ps[i])->getParameterID() == kIds[i];
        check(order, "6 parameters: semitones, cents, mix, mode, bypass, quality");
        auto& a = p.getValueTreeState();
        const auto v = p.values();
        check(v.semitones == 0 && v.cents == 0 && v.mixPct == 100 && getPlain(a, "mode") == 0
                  && getPlain(a, "bypass") == 0 && getPlain(a, "quality") == 0, "defaults 0 st / 0 ct / 100 % / Smooth / off / Live");
        check(p.getBypassParameter() == a.getParameter("bypass"), "host bypass parameter = bypass");
        using Set = juce::AudioChannelSet;
        auto layout = [&](Set i, Set o) { juce::AudioProcessor::BusesLayout l; l.inputBuses.add(i); l.outputBuses.add(o); return p.checkBusesLayoutSupported(l); };
        check(layout(Set::mono(), Set::mono()) && layout(Set::mono(), Set::stereo()) && layout(Set::stereo(), Set::stereo())
                  && !layout(Set::stereo(), Set::mono()), "buses: 1>1, 1>2, 2>2; 2>1 rejected");
    }

    // ---- 2. PDC per quality ---------------------------------------------------------------------------------------
    int latLive = 0, latHq = 0;
    {
        TransposeSatelliteProcessor p;
        auto& a = p.getValueTreeState();
        latLive = p.getLatencySamples();
        setPlain(a, "quality", 1);
        p.updateReportedLatency();
        latHq = p.getLatencySamples();
        check(latLive == 58 && latHq > 500, "PDC before prepare: Live 58, HQ Ultra", std::to_string(latLive) + " / " + std::to_string(latHq));
        prepare(p, 96000.0, 512);
        check(p.getLatencySamples() > latHq, "HQ PDC follows sample rate", std::to_string(p.getLatencySamples()));
        for (const char* id : {"bypass", "mode", "mix", "semitones"}) {
            const int before = p.getLatencySamples();
            setPlain(a, id, id == std::string("mix") ? 30.0 : 1.0);
            p.updateReportedLatency();
            check(p.getLatencySamples() == before, std::string("PDC unchanged by ") + id);
        }
    }

    // ---- 3. Mix / bypass / 0 st against the delayed dry -----------------------------------------------------------
    {
        const auto in = sine(220.0, sr, 1.0);
        for (const bool hq : {false, true})
            for (const int block : {32, 512, 3000}) {
                const int lat = hq ? latHq : latLive;
                const std::string tag = std::string(hq ? "HQ" : "Live") + " block " + std::to_string(block) + ": ";
                auto render = [&](float st, float mix, bool bypass, bool hostBypass = false) {
                    TransposeSatelliteProcessor p;
                    auto& a = p.getValueTreeState();
                    setPlain(a, "quality", hq);
                    setPlain(a, "semitones", st);
                    setPlain(a, "mix", mix);
                    setPlain(a, "bypass", bypass);
                    prepare(p, sr, block);
                    return run(p, in, block, 0, hostBypass);
                };
                check(dryError(in, render(0, 100, false), lat, 0) == 0.0, tag + "0 st = dry delayed by PDC, exact");
                check(dryError(in, render(-4, 0, false), lat, 0) == 0.0, tag + "Mix 0 % = delayed dry, exact");
                check(dryError(in, render(-4, 100, true), lat, 0) == 0.0, tag + "Bypass = delayed dry, exact");
                check(dryError(in, render(-4, 100, false, true), lat, 0) == 0.0, tag + "host bypass = delayed dry, exact");
                const auto wet = render(-4, 100, false), half = render(-4, 50, false), dry = render(-4, 0, false);
                double err = 0;
                for (size_t i = 0; i < in.size(); ++i)
                    err = std::max(err, std::abs(static_cast<double>(half[i]) - 0.5 * (static_cast<double>(wet[i]) + dry[i])));
                check(err < 1e-6, tag + "Mix 50 % is linear (dry+wet)/2", std::to_string(err));
            }
    }

    // ---- 4. Smooth / Step, block sizes, mono ----------------------------------------------------------------------
    for (const bool hq : {false, true}) {
        const auto in = sine(220.0, sr, 1.0);
        auto render = [&](float st, float ct, bool step, int block, int inCh = 2, int outCh = 2, int ch = 0) {
            TransposeSatelliteProcessor p;
            auto& a = p.getValueTreeState();
            setPlain(a, "quality", hq);
            setPlain(a, "semitones", st);
            setPlain(a, "cents", ct);
            setPlain(a, "mode", step);
            prepare(p, sr, block, inCh, outCh);
            return run(p, in, block, ch);
        };
        const std::string tag = hq ? "HQ: " : "Live: ";
        check(render(-2.4f, 0, true, 256) == render(-2, 0, false, 256), tag + "Step -2.40 == Smooth -2.00, exact");
        check(render(-2.6f, 0, true, 256) == render(-3, 0, false, 256), tag + "Step -2.60 == -3.00, exact");
        check(render(-2.4f, 0, false, 256) != render(-2, 0, false, 256), tag + "Smooth keeps the fraction");
        check(render(0.3f, 20, true, 256) == render(0, 20, false, 256), tag + "cents are added after the Step rounding");
        check(render(0, 0.1f, false, 256) != render(0, 0, false, 256), tag + "0.1 ct already engages the engine");
        check(render(-4, 0, false, 256) == render(-4, 0, false, 256, 2, 2, 1), tag + "identical L/R in = identical L/R out");
        check(render(-4, 0, false, 256, 1, 2, 0) == render(-4, 0, false, 256, 1, 2, 1), tag + "mono in -> both outputs");
        const auto mono = render(-4, 0, false, 256, 1, 1), st2 = render(-4, 0, false, 256);
        double m = 0;
        for (size_t i = 0; i < mono.size(); ++i) m = std::max(m, std::abs(static_cast<double>(mono[i]) - st2[i]));
        check(m < 1e-4, tag + "mono bus matches stereo bus", std::to_string(m));
    }

    // ---- 5. Automation while running: finite, bounded, no allocations ---------------------------------------------
    {
        TransposeSatelliteProcessor p;
        auto& a = p.getValueTreeState();
        prepare(p, sr, 128);
        const auto in = sine(110.0, sr, 0.05);
        bool finite = true;
        float peak = 0;
        for (int k = 0; k < 120; ++k) {
            setPlain(a, "semitones", -12.0 + (k % 25));
            setPlain(a, "cents", (k % 5) * 20 - 40);
            setPlain(a, "mix", (k % 3) * 50);
            setPlain(a, "mode", k % 2);
            setPlain(a, "bypass", (k / 7) % 2);
            setPlain(a, "quality", (k / 3) % 2);
            for (const float v : run(p, in, k % 2 ? 128 : 1000)) { finite = finite && std::isfinite(v); peak = std::max(peak, std::abs(v)); }
        }
        check(finite && peak < 1.5f, "automation of all 6 parameters: output finite and bounded", std::to_string(peak));
    }
    check(g_allocs == 0, "no allocations inside processBlock in all runs above", std::to_string(g_allocs.load()));

    // ---- 6. Preset JSON -------------------------------------------------------------------------------------------
    {
        TransposeSatelliteProcessor src;
        setCustom(src.getValueTreeState());
        const auto json = src.exportPresetJson();
        const auto parsed = buzzrig::card::parseCard(json, buzzrig::card::transposeModuleDesc());
        check(parsed.ok && json.contains("transpose") && json.contains("schemaVersion"), "export parses with the card adapter", parsed.error);
        TransposeSatelliteProcessor dst;
        std::string err;
        check(dst.importPresetJson(json, err), "import of own export accepted", err);
        check(snapshot(dst.getValueTreeState()) == snapshot(src.getValueTreeState()) && dst.exportPresetJson() == json,
              "export -> import -> export identical", json.toStdString());
        const auto before = snapshot(dst.getValueTreeState());
        const char* bad[] = {
            R"({"schemaVersion":1,"module":"chug","params":{"mix":10}})",
            R"({"schemaVersion":1,"module":"transpose","params":{"mix":10,"semitones":13}})",
            R"({"schemaVersion":1,"module":"transpose","params":{"cents":51}})",
            R"({"schemaVersion":1,"module":"transpose","params":{"mode":"Glide"}})",
            R"({"schemaVersion":1,"module":"transpose","params":{"bypass":1}})",
            R"({"schemaVersion":2,"module":"transpose","params":{"mix":10}})",
            R"({"schemaVersion":1,"module":"transpose","params":{"mix":NaN}})",
            "not json"};
        for (const char* b : bad) {
            err.clear();
            check(!dst.importPresetJson(b, err) && !err.empty() && snapshot(dst.getValueTreeState()) == before,
                  std::string("rejected, nothing applied: ") + b, err);
        }
    }

    // ---- 7. State and editor --------------------------------------------------------------------------------------
    {
        TransposeSatelliteProcessor a;
        setCustom(a.getValueTreeState());
        juce::MemoryBlock b1, b2;
        a.getStateInformation(b1);
        TransposeSatelliteProcessor b;
        b.setStateInformation(b1.getData(), static_cast<int>(b1.getSize()));
        b.getStateInformation(b2);
        check(snapshot(b.getValueTreeState()) == snapshot(a.getValueTreeState()) && b1 == b2, "save -> open -> save identical");
        check(b.getLatencySamples() == latHq, "restored HQ state reports HQ PDC without prepareToPlay", std::to_string(b.getLatencySamples()));
        const auto before = snapshot(b.getValueTreeState());
        b.setStateInformation("junk", 4);
        check(snapshot(b.getValueTreeState()) == before, "garbage state ignored");

        std::unique_ptr<juce::AudioProcessorEditor> ed(b.createEditor());
        auto* e = dynamic_cast<TransposeSatelliteEditor*>(ed.get());
        check(e != nullptr && e->getWidth() > 0, "editor constructs");
        check(e->choiceOn(1) && e->choiceOn(3) && !e->choiceOn(0) && !e->choiceOn(2), "editor shows Step + HQ");
        check(e->pdcText().contains(juce::String(latHq)), "editor shows PDC", e->pdcText().toStdString());
        check(e->shiftText().contains("-2.88"), "editor shows the effective (stepped + cents) shift", e->shiftText().toStdString());
    }

    // ---- 8. Latency notifications on state restore (listener attached after construction, as AU/VST3 do) --------
    {
        juce::MemoryBlock blobLive, blobHq;
        {
            TransposeSatelliteProcessor s;
            s.getStateInformation(blobLive);
            setPlain(s.getValueTreeState(), "quality", 1);
            s.getStateInformation(blobHq);
        }
        const juce::String junk = "not a state blob";
        const juce::String foreign = "<OTHER_STATE quality=\"1\"/>";
        const juce::MemoryBlock noise(junk.toRawUTF8(), junk.getNumBytesAsUTF8());
        const juce::MemoryBlock other(foreign.toRawUTF8(), foreign.getNumBytesAsUTF8());

        struct Case { const char* name; bool startHq; bool restoreHq; };
        for (const Case c : {Case{"Live -> Live", false, false}, Case{"Live -> HQ", false, true},
                             Case{"HQ -> Live", true, false}, Case{"HQ -> HQ", true, true}}) {
            TransposeSatelliteProcessor d;
            if (c.startHq)
                d.setStateInformation(blobHq.getData(), static_cast<int>(blobHq.getSize()));
            LatencyCounter l;
            d.addListener(&l);
            const auto& blob = c.restoreHq ? blobHq : blobLive;
            d.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
            const std::string name = c.name;
            check(l.latencyChanges == 1, name + ": one latency notification per restore", std::to_string(l.latencyChanges));
            check(d.getLatencySamples() == (c.restoreHq ? latHq : latLive), name + ": restored PDC",
                  std::to_string(d.getLatencySamples()));
            d.updateReportedLatency();   // 20 Hz timer tick after the restore
            check(l.latencyChanges == 1, name + ": timer tick after restore adds nothing", std::to_string(l.latencyChanges));
            d.removeListener(&l);
        }

        {
            TransposeSatelliteProcessor d;
            LatencyCounter l;
            d.addListener(&l);
            d.setStateInformation(blobLive.getData(), static_cast<int>(blobLive.getSize()));
            d.setStateInformation(blobLive.getData(), static_cast<int>(blobLive.getSize()));
            check(l.latencyChanges == 2, "same state restored twice: two notifications", std::to_string(l.latencyChanges));
            setPlain(d.getValueTreeState(), "quality", 1);
            d.updateReportedLatency();   // timer picks up the parameter change
            check(l.latencyChanges == 3 && d.getLatencySamples() == latHq, "quality change: one notification from the timer",
                  std::to_string(l.latencyChanges));
            d.updateReportedLatency();
            check(l.latencyChanges == 3, "second timer tick adds nothing", std::to_string(l.latencyChanges));
            d.prepareToPlay(96000.0, 512);   // host prepare at a new rate: PDC changes, one notification
            const int changes = l.latencyChanges;
            check(changes == 4, "prepareToPlay at 96 kHz: one notification", std::to_string(changes));
            d.setStateInformation(blobHq.getData(), static_cast<int>(blobHq.getSize()));
            check(l.latencyChanges == changes + 1, "restore after prepare: one notification", std::to_string(l.latencyChanges));
            d.removeListener(&l);
        }

        {
            TransposeSatelliteProcessor d;
            LatencyCounter l;
            d.addListener(&l);
            const auto before = snapshot(d.getValueTreeState());
            const int pdc = d.getLatencySamples();
            d.setStateInformation(noise.getData(), static_cast<int>(noise.getSize()));
            d.setStateInformation(other.getData(), static_cast<int>(other.getSize()));
            d.setStateInformation(nullptr, 0);
            check(l.latencyChanges == 0, "garbage, foreign and empty state: no notification", std::to_string(l.latencyChanges));
            check(snapshot(d.getValueTreeState()) == before && d.getLatencySamples() == pdc, "garbage, foreign and empty state: nothing changed");
            d.removeListener(&l);
        }
    }

    if (argc > 1 && std::string(argv[1]) == "--m4") m4Table();
    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
