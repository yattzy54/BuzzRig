// TC-08 · Transpose/Chug rounding in AU and VST3.
//
// Loads the built BuzzRig AU and VST3 through JUCE's plugin-hosting layer and drives the
// parameters through each format's own API (AudioUnitSetParameter / IEditController +
// IParameterChanges), between process blocks, like a host does. Measures the output pitch of a
// 110 Hz sine (upward zero crossings), compares formats sample by sample and checks state restore.
//
// Usage: tc08_format_check --au PATH --vst3 PATH --out DIR [--sr 48000] [--block 512]
//                          [--tests grid,seq,flip,chug,state]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <vector>

using namespace juce;

namespace {

double g_sr = 48000.0;
int g_block = 512;
const double kInHz = 110.0;   // A2 test tone
const float kInAmp = 0.25f;   // −12 dBFS

// ---------------------------------------------------------------- plugin wrapper
struct Plug {
    String format;
    std::unique_ptr<AudioPluginInstance> inst;
    std::map<String, AudioProcessorParameter*> byName;
    int nCh = 2;

    AudioProcessorParameter* p(const String& name) const {
        auto it = byName.find(name);
        if (it == byName.end()) { std::fprintf(stderr, "param not found: %s (%s)\n", name.toRawUTF8(), format.toRawUTF8()); std::exit(3); }
        return it->second;
    }
    void set(const String& name, float norm) { p(name)->setValue(norm); }
    float get(const String& name) const { return p(name)->getValue(); }
    String text(const String& name) const { return p(name)->getCurrentValueAsText(); }

    // Same list as applyAllOff() in tests/buzzrig_render.cpp (normalised values).
    void allOff() {
        for (auto* n : { "Pitch Section", "Pre-FX Section", "Amp Section", "EQ Section", "Cab Section",
                         "Post-FX Section", "WOW On", "OCT On", "OD On", "DRT On", "PHSR On", "CHR On",
                         "DLY On", "REV On", "Doubler", "Tuner Mute" })
            set(n, 0.0f);
        set("Noise Gate", 0.0f);   // −96 dB = off
        set("Transpose", 0.5f);    // 0 st
        set("Chug", 0.0f);
        set("Input Gain", 0.5f);   // 0 dB
        set("Output Gain", 0.5f);  // 0 dB
    }

    // Process n samples of mono input (duplicated to all inputs); returns channel 0 of the output.
    void process(const float* in, int n, std::vector<float>& out) {
        AudioBuffer<float> buf(nCh, g_block);
        MidiBuffer midi;
        for (int pos = 0; pos < n; pos += g_block) {
            const int m = std::min(g_block, n - pos);
            buf.setSize(nCh, m, false, false, true);
            for (int c = 0; c < nCh; ++c) buf.copyFrom(c, 0, in + pos, m);
            inst->processBlock(buf, midi);
            midi.clear();
            out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + m);
            if (buf.getNumChannels() > 1) {
                // stereo consistency guard: identical L/R input → identical output expected
                const float* l = buf.getReadPointer(0); const float* r = buf.getReadPointer(1);
                for (int i = 0; i < m; ++i) maxLR = std::max(maxLR, std::abs(l[i] - r[i]));
            }
        }
    }
    float maxLR = 0.0f;
};

AudioPluginFormatManager g_fm;

std::unique_ptr<Plug> load(const String& format, const String& path) {
    OwnedArray<PluginDescription> types;
    for (auto* f : g_fm.getFormats())
        if (f->getName() == format) {
            // AU is resolved by component description (aufx/BzRg/BzOt from the bundle's Info.plist),
            // i.e. the component registered with the system; the caller checks its hash.
            const String id = format == "AudioUnit" ? String("AudioUnit:Effects/aufx,BzRg,BzOt") : path;
            f->findAllTypesForFile(types, id);
        }
    if (types.isEmpty()) { std::fprintf(stderr, "no %s types in %s\n", format.toRawUTF8(), path.toRawUTF8()); std::exit(2); }
    const PluginDescription* d = types[0];
    for (auto* t : types) if (t->name.containsIgnoreCase("BuzzRig")) d = t;

    String err;
    auto pl = std::make_unique<Plug>();
    pl->format = format == "AudioUnit" ? "AU" : "VST3";
    pl->inst = g_fm.createPluginInstance(*d, g_sr, g_block, err);
    if (!pl->inst) { std::fprintf(stderr, "load failed: %s\n", err.toRawUTF8()); std::exit(2); }
    auto layout = pl->inst->getBusesLayout();
    if (layout.inputBuses.size() > 0)  layout.inputBuses.getReference(0)  = AudioChannelSet::stereo();
    if (layout.outputBuses.size() > 0) layout.outputBuses.getReference(0) = AudioChannelSet::stereo();
    pl->inst->setBusesLayout(layout);
    pl->inst->prepareToPlay(g_sr, g_block);
    pl->nCh = std::max(pl->inst->getTotalNumInputChannels(), pl->inst->getTotalNumOutputChannels());
    for (auto* prm : pl->inst->getParameters())
        pl->byName.emplace(prm->getName(128), prm);
    return pl;
}

// ---------------------------------------------------------------- signals & measurement
struct Sine {
    double ph = 0.0;
    void fill(std::vector<float>& x, int n, double hz = kInHz, float a = kInAmp) {
        x.resize((size_t) n);
        const double w = MathConstants<double>::twoPi * hz / g_sr;
        for (int i = 0; i < n; ++i) { x[(size_t) i] = a * (float) std::sin(ph); ph += w; }
        ph = std::fmod(ph, MathConstants<double>::twoPi);
    }
};

// Frequency of the dominant tone in x[a, b) from upward zero crossings (linear interpolation).
double measureHz(const std::vector<float>& x, size_t a, size_t b) {
    double first = -1, last = -1; int cnt = 0;
    for (size_t i = a + 1; i < b; ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
            const double t = (double) (i - 1) + (double) (-x[i - 1]) / (double) (x[i] - x[i - 1]);
            if (first < 0) first = t;
            last = t; ++cnt;
        }
    if (cnt < 3) return 0.0;
    return (cnt - 1) * g_sr / (last - first);
}
double semis(double hz) { return hz > 0 ? 12.0 * std::log2(hz / kInHz) : NAN; }
double rmsDb(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return 10.0 * std::log10(s / (double) std::max<size_t>(1, b - a) + 1e-30);
}

// JUCE NormalisableRange(lo, hi, step).snapToLegalValue(convertFrom0to1(v)), in float as JUCE does.
float snapPlain(float v, float lo, float hi, float step) {
    v = jlimit(0.0f, 1.0f, v);
    float x = lo + (hi - lo) * v;
    x = lo + step * std::floor((x - lo) / step + 0.5f);
    return jlimit(lo, hi, x);
}

FILE* openTsv(const File& dir, const char* name, const char* header) {
    FILE* f = std::fopen(dir.getChildFile(name).getFullPathName().toRawUTF8(), "w");
    std::fputs(header, f);
    return f;
}

void writeWav(const File& f, const std::vector<float>& x) {
    f.deleteFile();
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w(wav.createWriterFor(new FileOutputStream(f), g_sr, 1, 32, {}, 0));
    const float* ch[] = { x.data() };
    w->writeFromFloatArrays(ch, 1, (int) x.size());
}

// ---------------------------------------------------------------- tests
// A. Static grid: all 25 steps, both sides of every semitone boundary (±0.002, REAPER's display
//    precision), the exact boundary and the 0.510 case from the backlog.
void testGrid(Plug& pl, FILE* f) {
    std::vector<float> vals;
    for (int k = -12; k <= 12; ++k) vals.push_back((float) (k + 12) / 24.0f);
    for (int k = -12; k < 12; ++k) {
        const float b = (float) (k + 12.5) / 24.0f;
        vals.push_back(b - 0.002f); vals.push_back(b); vals.push_back(b + 0.002f);
    }
    vals.push_back(0.510f);
    Sine s; std::vector<float> in, out;
    const int settle = (int) (0.6 * g_sr), meas = (int) (0.4 * g_sr);
    for (float v : vals) {
        pl.set("Transpose", v);
        const float hostVal = pl.get("Transpose");
        const String txt = pl.text("Transpose");
        out.clear();
        s.fill(in, settle + meas); pl.process(in.data(), (int) in.size(), out);
        const double hz = measureHz(out, (size_t) settle, out.size());
        const float expSt = snapPlain(v, -12.0f, 12.0f, 1.0f);
        const double st = semis(hz);
        std::fprintf(f, "%s\t%d\t%.6f\t%.6f\t%s\t%.0f\t%.4f\t%.4f\t%.2f\t%s\n", pl.format.toRawUTF8(), g_block, v, hostVal,
                     txt.toRawUTF8(), expSt, hz, st, (st - expSt) * 100.0, std::abs(st - expSt) < 0.02 ? "PASS" : "FAIL");
    }
}

// B. Step up −12…+12 then down +12…−12 (normalised k/24), 0.35 s per step, measure last 0.15 s.
void testSeq(Plug& pl, FILE* f) {
    std::vector<int> ks;
    for (int k = -12; k <= 12; ++k) ks.push_back(k);
    for (int k = 11; k >= -12; --k) ks.push_back(k);
    Sine s; std::vector<float> in, out;
    const int dwell = (int) (0.35 * g_sr), meas = (int) (0.15 * g_sr);
    for (size_t i = 0; i < ks.size(); ++i) {
        pl.set("Transpose", (float) (ks[i] + 12) / 24.0f);
        out.clear(); s.fill(in, dwell); pl.process(in.data(), dwell, out);
        const double st = semis(measureHz(out, (size_t) (dwell - meas), out.size()));
        std::fprintf(f, "%s\t%d\t%s\t%zu\t%d\t%.4f\t%.2f\t%s\n", pl.format.toRawUTF8(), g_block, i <= 24 ? "up" : "down", i,
                     ks[i], st, (st - ks[i]) * 100.0, std::abs(st - ks[i]) < 0.02 ? "PASS" : "FAIL");
    }
}

// C. Fast flips through 0: one value per host block (~10.7 ms at 512) for 40 blocks, then hold the
//    final value 0.8 s and check that the output follows the final value (no stuck previous value).
void testFlip(Plug& pl, FILE* f) {
    struct Case { const char* name; std::vector<float> pattern; float final; };
    const std::vector<Case> cases = {
        { "m1_0_p1_end0",      { 0.479f, 0.500f, 0.521f, 0.500f }, 0.500f },
        { "m1_p1_end_p1",      { 0.479f, 0.521f },                 0.521f },
        { "m1_p1_end_m1",      { 0.521f, 0.479f },                 0.479f },
        { "p1_end_0p510",      { 0.521f, 0.479f, 0.521f },         0.510f },
        { "near_0p5_end_m1",   { 0.481f, 0.519f, 0.500f, 0.510f }, 0.479f },
        { "m12_p12_end_p7",    { 0.0f, 1.0f },                     0.791667f },
    };
    Sine s; std::vector<float> in, out;
    for (const auto& c : cases) {
        for (int b = 0; b < 40; ++b) {
            pl.set("Transpose", c.pattern[(size_t) b % c.pattern.size()]);
            out.clear(); s.fill(in, g_block); pl.process(in.data(), g_block, out);
        }
        pl.set("Transpose", c.final);
        const int hold = (int) (0.8 * g_sr), meas = (int) (0.3 * g_sr);
        out.clear(); s.fill(in, hold); pl.process(in.data(), hold, out);
        const float expSt = snapPlain(c.final, -12.0f, 12.0f, 1.0f);
        const double st = semis(measureHz(out, (size_t) (hold - meas), out.size()));
        std::fprintf(f, "%s\t%d\t%s\t%.6f\t%.6f\t%.0f\t%.4f\t%.2f\t%s\n", pl.format.toRawUTF8(), g_block, c.name, c.final,
                     pl.get("Transpose"), expSt, st, (st - expSt) * 100.0, std::abs(st - expSt) < 0.02 ? "PASS" : "FAIL");
    }
}

// D. Chug: fresh instance per value; 0.5 s silence for the 10 ms smoothing, then palm-mute-like
//    bursts (E2/A1, sharp attack, 80 ms decay) and one sustained open E2.
std::vector<float> chugInput() {
    std::vector<float> x((size_t) (0.5 * g_sr), 0.0f);
    auto note = [&](double hz, double len, double tau, float a) {
        const int n = (int) (len * g_sr);
        for (int i = 0; i < n; ++i) {
            const double t = i / g_sr;
            x.push_back(a * (float) (std::exp(-t / tau) * std::sin(MathConstants<double>::twoPi * hz * t)));
        }
    };
    for (int r = 0; r < 8; ++r) note(r % 2 ? 55.0 : 82.41, 0.125, 0.08, 0.5f);  // 16ths at 120 BPM
    note(82.41, 1.0, 1.5, 0.5f);                                                  // open note
    x.resize(x.size() + (size_t) (0.25 * g_sr), 0.0f);
    return x;
}

struct ChugResult { float v; float hostVal; String text; std::vector<float> out; };

void testChug(const String& auPath, const String& vstPath, const File& dir, FILE* f) {
    const std::vector<float> vals = { 0.0f, 0.004f, 0.005f, 0.01f, 0.29f, 0.291667f, 0.5f, 0.99f, 0.994f, 0.996f, 1.0f };
    const auto in = chugInput();
    std::map<String, std::vector<ChugResult>> res;
    for (const char* fmt : { "AudioUnit", "VST3" }) {
        for (float v : vals) {
            auto pl = load(fmt, String(fmt) == "AudioUnit" ? auPath : vstPath);
            pl->allOff();
            pl->set("Chug", v);
            ChugResult r { v, pl->get("Chug"), pl->text("Chug"), {} };
            pl->process(in.data(), (int) in.size(), r.out);
            res[pl->format].push_back(std::move(r));
        }
    }
    // Reference per integer percentage: the case whose value is exactly that integer.
    auto& au = res["AU"]; auto& vs = res["VST3"];
    auto maxDiff = [](const std::vector<float>& a, const std::vector<float>& b) {
        float m = 0; for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) m = std::max(m, std::abs(a[i] - b[i]));
        return m;
    };
    const size_t a0 = (size_t) (0.5 * g_sr);
    for (size_t i = 0; i < vals.size(); ++i) {
        const float pct = snapPlain(vals[i], 0.0f, 100.0f, 1.0f);
        // the canonical case with the same integer percentage (first exact match in the list)
        size_t canon = i;
        for (size_t j = 0; j < vals.size(); ++j)
            if (std::abs(vals[j] * 100.0f - pct) < 1e-4f) { canon = j; break; }
        std::fprintf(f, "%d\t%.6f\t%.0f\t%.6f\t%s\t%.6f\t%s\t%.3f\t%.3f\t%.3e\t%.3e\t%.3e\n", g_block, vals[i], pct,
                     au[i].hostVal, au[i].text.toRawUTF8(), vs[i].hostVal, vs[i].text.toRawUTF8(),
                     rmsDb(au[i].out, a0, au[i].out.size()) - rmsDb(au[0].out, a0, au[0].out.size()),
                     rmsDb(vs[i].out, a0, vs[i].out.size()) - rmsDb(vs[0].out, a0, vs[0].out.size()),
                     maxDiff(au[i].out, vs[i].out), maxDiff(au[i].out, au[canon].out), maxDiff(vs[i].out, vs[canon].out));
        if (g_block == 512 && (std::abs(pct - 29) < 0.5f || std::abs(pct - 100) < 0.5f || pct == 0) && canon == i) {
            writeWav(dir.getChildFile(String::formatted("chug_au_%03d.wav", (int) pct)), au[i].out);
            writeWav(dir.getChildFile(String::formatted("chug_vst3_%03d.wav", (int) pct)), vs[i].out);
        }
    }
    if (g_block == 512) writeWav(dir.getChildFile("chug_input.wav"), in);
}

// E. State restore: set Transpose/Chug through the host API, save state, restore into a fresh
//    instance, read back and measure pitch.
void testState(const String& fmt, const String& path, FILE* f) {
    struct Case { float tr, ch; };
    for (const Case c : { Case { 0.510f, 0.291667f }, Case { 0.791667f, 0.996f }, Case { 0.479f, 0.005f }, Case { 0.0f, 1.0f } }) {
        auto a = load(fmt, path);
        a->allOff();
        a->set("Transpose", c.tr); a->set("Chug", c.ch);
        Sine s; std::vector<float> in, out;
        s.fill(in, (int) (0.2 * g_sr)); a->process(in.data(), (int) in.size(), out); // let the processor see the values
        const float trBefore = a->get("Transpose"), chBefore = a->get("Chug");
        MemoryBlock mb; a->inst->getStateInformation(mb);
        auto b = load(fmt, path);
        b->inst->setStateInformation(mb.getData(), (int) mb.getSize());
        const float trAfter = b->get("Transpose"), chAfter = b->get("Chug");
        out.clear(); Sine s2; s2.fill(in, (int) (1.0 * g_sr)); b->process(in.data(), (int) in.size(), out);
        const double st = semis(measureHz(out, (size_t) (0.6 * g_sr), out.size()));
        const float expSt = snapPlain(c.tr, -12.0f, 12.0f, 1.0f), expCh = snapPlain(c.ch, 0.0f, 100.0f, 1.0f);
        const bool ok = std::abs(st - expSt) < 0.02 && std::abs(trAfter - (expSt + 12.0f) / 24.0f) < 1e-5f
                        && std::abs(chAfter - expCh / 100.0f) < 1e-5f;
        std::fprintf(f, "%s\t%d\t%.6f\t%.6f\t%.6f\t%.6f\t%.6f\t%.6f\t%s\t%s\t%.0f\t%.0f\t%.4f\t%s\n", a->format.toRawUTF8(), g_block,
                     c.tr, c.ch, trBefore, chBefore, trAfter, chAfter, b->text("Transpose").toRawUTF8(), b->text("Chug").toRawUTF8(),
                     expSt, expCh, st, ok ? "PASS" : "FAIL");
    }
}

} // namespace

int main(int argc, char** argv) {
    ScopedJuceInitialiser_GUI juceInit;
    String au, vst, outDir, tests = "grid,seq,flip,chug,state";
    for (int i = 1; i + 1 < argc; i += 2) {
        const String k(argv[i]), v(argv[i + 1]);
        if (k == "--au") au = v; else if (k == "--vst3") vst = v; else if (k == "--out") outDir = v;
        else if (k == "--sr") g_sr = v.getDoubleValue(); else if (k == "--block") g_block = v.getIntValue();
        else if (k == "--tests") tests = v;
    }
    g_fm.addFormat(new AudioUnitPluginFormat());
    g_fm.addFormat(new VST3PluginFormat());
    File dir(outDir); dir.createDirectory();
    const String tag = String::formatted("sr%d_b%d", (int) g_sr, g_block);
    auto has = [&](const char* t) { return tests.contains(t); };

    for (const char* fmt : { "AudioUnit", "VST3" }) {
        auto pl = load(fmt, String(fmt) == "AudioUnit" ? au : vst);
        std::printf("%s: %d params, latency %d smp, %d ch, sr %.0f, block %d\n", pl->format.toRawUTF8(),
                    (int) pl->inst->getParameters().size(), pl->inst->getLatencySamples(), pl->nCh, g_sr, g_block);
    }
    if (has("grid")) {
        FILE* f = openTsv(dir, ("grid_" + tag + ".tsv").toRawUTF8(), "format\tblock\tnorm_set\thost_readback\thost_text\texpected_st\tout_hz\tout_st\terr_cents\tstatus\n");
        for (const char* fmt : { "AudioUnit", "VST3" }) { auto pl = load(fmt, String(fmt) == "AudioUnit" ? au : vst); pl->allOff(); testGrid(*pl, f);
            std::printf("grid %s maxLR %.3g\n", pl->format.toRawUTF8(), pl->maxLR); }
        std::fclose(f);
    }
    if (has("seq")) {
        FILE* f = openTsv(dir, ("seq_" + tag + ".tsv").toRawUTF8(), "format\tblock\tdir\tstep\texpected_st\tout_st\terr_cents\tstatus\n");
        for (const char* fmt : { "AudioUnit", "VST3" }) { auto pl = load(fmt, String(fmt) == "AudioUnit" ? au : vst); pl->allOff(); testSeq(*pl, f); }
        std::fclose(f);
    }
    if (has("flip")) {
        FILE* f = openTsv(dir, ("flip_" + tag + ".tsv").toRawUTF8(), "format\tblock\tcase\tfinal_norm\thost_readback\texpected_st\tout_st\terr_cents\tstatus\n");
        for (const char* fmt : { "AudioUnit", "VST3" }) { auto pl = load(fmt, String(fmt) == "AudioUnit" ? au : vst); pl->allOff(); testFlip(*pl, f); }
        std::fclose(f);
    }
    if (has("chug")) {
        FILE* f = openTsv(dir, ("chug_" + tag + ".tsv").toRawUTF8(),
                          "block\tnorm_set\texpected_pct\tau_readback\tau_text\tvst3_readback\tvst3_text\tau_drms_vs0_db\tvst3_drms_vs0_db\tmax_au_minus_vst3\tmax_au_minus_canon\tmax_vst3_minus_canon\n");
        testChug(au, vst, dir, f);
        std::fclose(f);
    }
    if (has("state")) {
        FILE* f = openTsv(dir, ("state_" + tag + ".tsv").toRawUTF8(),
                          "format\tblock\ttr_set\tchug_set\ttr_readback_before\tchug_readback_before\ttr_after_restore\tchug_after_restore\ttr_text\tchug_text\texpected_st\texpected_pct\tout_st\tstatus\n");
        testState("AudioUnit", au, f); testState("VST3", vst, f);
        std::fclose(f);
    }
    std::printf("done\n");
    return 0;
}
