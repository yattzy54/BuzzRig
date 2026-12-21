// buzzrig_radio_satellite_test — Radio / Lo-Fi satellite (v3 stage 15): parameters, preset JSON, state, PDC, bypass,
// editor with the high-cut limit indication, bit-exact match with the shared RadioLoFi core, M7 Radio measurements
// through the plugin processor, no allocation in processBlock. Exit 0 = all PASS.
//   buzzrig_radio_satellite_test [editor-snapshot.png]
#include "satellite/RadioSatelliteProcessor.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <vector>

using buzzrig::RadioLoFi;
using buzzrig::satellite::RadioSatelliteEditor;
using buzzrig::satellite::RadioSatelliteProcessor;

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
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
static std::string num(double v) { return juce::String(v, 3).toStdString(); }

using Buf = juce::AudioBuffer<float>;
static constexpr double kPi = 3.14159265358979323846;
static const char* kIds[] = {"low_cut", "high_cut", "drive", "mode", "mono", "noise", "mix", "bypass"};

static void setPlain(RadioSatelliteProcessor& p, const char* id, double v) {
    auto* q = p.getValueTreeState().getParameter(id);
    q->setValueNotifyingHost(q->convertTo0to1(static_cast<float>(v)));
}
static float getPlain(RadioSatelliteProcessor& p, const char* id) {
    return p.getValueTreeState().getRawParameterValue(id)->load();
}
static std::string snapshot(RadioSatelliteProcessor& p) {
    std::string s;
    for (auto* id : kIds) s += std::string(id) + "=" + std::to_string(getPlain(p, id)) + ";";
    return s;
}
static void apply(RadioSatelliteProcessor& p, const RadioLoFi::Parameters& v) {
    setPlain(p, "low_cut", v.lowCutHz);
    setPlain(p, "high_cut", v.highCutHz);
    setPlain(p, "drive", v.drivePercent);
    setPlain(p, "mode", static_cast<int>(v.mode));
    setPlain(p, "mono", v.mono);
    setPlain(p, "noise", static_cast<int>(v.noise));
    setPlain(p, "mix", v.mixPercent);
    setPlain(p, "bypass", v.bypass);
}
static RadioLoFi::Parameters params(float low, float high, float drive, int mode, bool mono, int noise, float mix = 100,
                                    bool bypass = false) {
    return {low, high, drive, static_cast<RadioLoFi::Mode>(mode), mono, static_cast<RadioLoFi::Noise>(noise), mix, bypass};
}

static void prepare(RadioSatelliteProcessor& p, int channels, double sr, int block) {
    const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add(set);
    l.outputBuses.add(set);
    p.setBusesLayout(l);
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);
}
static void process(RadioSatelliteProcessor& p, Buf& b, int block) {
    juce::MidiBuffer midi;
    for (int i = 0; i < b.getNumSamples(); i += block) {
        const int m = std::min(block, b.getNumSamples() - i);
        Buf view(b.getArrayOfWritePointers(), b.getNumChannels(), i, m);
        g_count = true;
        p.processBlock(view, midi);
        g_count = false;
    }
}
static Buf render(const RadioLoFi::Parameters& v, Buf in, double sr = 48000.0, int block = 512) {
    RadioSatelliteProcessor p;
    apply(p, v);
    prepare(p, in.getNumChannels(), sr, block);
    process(p, in, block);
    return in;
}
static bool identical(const Buf& a, const Buf& b) {
    for (int c = 0; c < a.getNumChannels(); ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            if (a.getSample(c, i) != b.getSample(c, i)) return false;
    return true;
}
// Two-channel programme with different content per channel.
static Buf programme(int channels, int n) {
    Buf b(channels, n);
    juce::Random r(1234);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < channels; ++c)
            b.setSample(c, i, static_cast<float>(0.25 * std::sin(0.031 * (c + 1) * i) + 0.1 * (r.nextFloat() * 2 - 1)));
    return b;
}
static Buf sine(double sr, double f, double amp, double seconds, bool antiphase = false) {
    Buf b(2, static_cast<int>(seconds * sr));
    for (int i = 0; i < b.getNumSamples(); ++i) {
        const auto x = static_cast<float>(amp * std::sin(2 * kPi * f * i / sr));
        b.setSample(0, i, x);
        b.setSample(1, i, antiphase ? -x : x);
    }
    return b;
}
// Hann-windowed Goertzel amplitude of channel 0, window = [from, from + n).
static double tone(const Buf& b, int from, int n, double f, double sr) {
    const double w = 2 * kPi * f / sr, c = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2 * kPi * i / n);
        const double s0 = b.getSample(0, from + i) * h + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return 2 * std::hypot(s1 - s2 * std::cos(w), s2 * std::sin(w)) / (0.5 * n);
}
static double db(double x) { return 20.0 * std::log10(std::max(std::abs(x), 1e-12)); }
static double rms(const Buf& b, int c, int from) {
    double e = 0;
    for (int i = from; i < b.getNumSamples(); ++i) e += static_cast<double>(b.getSample(c, i)) * b.getSample(c, i);
    return std::sqrt(e / (b.getNumSamples() - from));
}
static double peak(const Buf& b) { return b.getMagnitude(0, b.getNumSamples()); }
static bool finite(const Buf& b) {
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite(b.getSample(c, i))) return false;
    return true;
}
static double correlation(const Buf& b, int from) {
    double lr = 0, ll = 0, rr = 0;
    for (int i = from; i < b.getNumSamples(); ++i) {
        const double l = b.getSample(0, i), r = b.getSample(1, i);
        lr += l * r; ll += l * l; rr += r * r;
    }
    return lr / std::sqrt(std::max(ll * rr, 1e-30));
}

static void testParameters() {
    RadioSatelliteProcessor p;
    const auto desc = buzzrig::card::radioModuleDesc();
    check(p.getParameters().size() == 8, "8 host parameters");
    bool order = true;
    for (int i = 0; i < 8; ++i) {
        auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(p.getParameters()[i]);
        order = order && w != nullptr && w->paramID == kIds[i] && desc.params[static_cast<size_t>(i)].id == kIds[i];
    }
    check(order, "parameter ids and order == suite table");
    const RadioLoFi::Parameters def;
    const auto near = [&p](const char* id, float want) { return std::abs(getPlain(p, id) - want) < 0.01f; };
    check(p.effectiveBand().lowCutHz == def.lowCutHz && p.effectiveBand().requestedHighHz == def.highCutHz
              && near("low_cut", def.lowCutHz) && near("high_cut", def.highCutHz)
              && getPlain(p, "drive") == def.drivePercent && getPlain(p, "mode") == 2 && getPlain(p, "mono") == 1
              && getPlain(p, "noise") == 0 && getPlain(p, "mix") == 100 && getPlain(p, "bypass") == 0,
          "defaults == suite table and DSP core", snapshot(p));
    // Every integer Hz survives the skewed host mapping.
    int wrong = 0;
    for (const char* id : {"low_cut", "high_cut"}) {
        auto* q = p.getValueTreeState().getParameter(id);
        const auto& r = q->getNormalisableRange();
        for (int hz = static_cast<int>(r.start); hz <= static_cast<int>(r.end); ++hz) {
            setPlain(p, id, hz);
            wrong += getPlain(p, id) != static_cast<float>(hz);
        }
    }
    check(wrong == 0, "skewed cutoffs round-trip every integer Hz", std::to_string(wrong));
    check(p.getBypassParameter() == p.getValueTreeState().getParameter("bypass"), "host bypass parameter is 'bypass'");
    check(p.getLatencySamples() == 0, "PDC 0 after constructor");
    prepare(p, 2, 96000.0, 64);
    setPlain(p, "bypass", 1);
    check(p.getLatencySamples() == 0, "PDC 0 at 96 kHz and with bypass");
    juce::AudioProcessor::BusesLayout mixed;
    mixed.inputBuses.add(juce::AudioChannelSet::mono());
    mixed.outputBuses.add(juce::AudioChannelSet::stereo());
    check(! p.isBusesLayoutSupported(mixed), "mono-in/stereo-out rejected");
}

static void testPresetAndState() {
    const auto custom = params(311, 4321, 73, 1, false, 2, 64, true);
    RadioSatelliteProcessor src;
    apply(src, custom);
    const auto json = src.exportPresetJson();
    check(json.contains("radio") && json.contains("transistor") && json.contains("high"), "export uses stable keys",
          json.toStdString());
    RadioSatelliteProcessor dst;
    std::string err;
    check(dst.importPresetJson(json, err) && err.empty(), "import of own export accepted", err);
    check(snapshot(dst) == snapshot(src), "import reproduces all 8 parameters", snapshot(dst));
    check(dst.exportPresetJson() == json, "export -> import -> export byte-identical");
    check(dst.importPresetJson(R"({"schemaVersion":1,"module":"radio","params":{"drive":10},"assets":[]})", err)
              && getPlain(dst, "drive") == 10 && getPlain(dst, "low_cut") == 420 && getPlain(dst, "mono") == 1,
          "missing params take defaults", err);

    const auto before = snapshot(src);
    const char* bad[] = {
        R"({"schemaVersion":1,"module":"chug","params":{"drive":10}})",
        R"({"schemaVersion":2,"module":"radio","params":{"drive":10}})",
        R"({"schemaVersion":1,"module":"radio","params":{"drive":10,"mix":101}})",
        R"({"schemaVersion":1,"module":"radio","params":{"drive":10,"mode":"Telephone"}})",
        R"({"schemaVersion":1,"module":"radio","params":{"drive":10,"mono":1}})",
        R"({"schemaVersion":1,"module":"radio","params":{"low_cut":NaN}})",
        R"({"schemaVersion":1,"module":"radio","params":{"low_cut":79}})",
        "junk",
    };
    for (const char* b : bad) {
        err.clear();
        const bool ok = src.importPresetJson(b, err);
        check(! ok && ! err.empty() && snapshot(src) == before, "rejected, nothing applied", std::string(b) + " -> " + err);
    }

    juce::MemoryBlock a, b;
    src.getStateInformation(a);
    RadioSatelliteProcessor restored;
    restored.setStateInformation(a.getData(), static_cast<int>(a.getSize()));
    restored.getStateInformation(b);
    check(snapshot(restored) == before && a == b, "state save -> open -> save byte-identical");
    const char junk[] = "not a state";
    restored.setStateInformation(junk, sizeof(junk));
    check(snapshot(restored) == before, "garbage state ignored");

    // Restored instance renders like the original.
    RadioSatelliteProcessor o;
    apply(o, params(311, 4321, 73, 1, false, 2, 64));
    juce::MemoryBlock s;
    o.getStateInformation(s);
    RadioSatelliteProcessor r;
    r.setStateInformation(s.getData(), static_cast<int>(s.getSize()));
    prepare(o, 2, 48000, 128);
    prepare(r, 2, 48000, 128);
    Buf x = programme(2, 8192), y = programme(2, 8192);
    process(o, x, 128);
    process(r, y, 128);
    check(identical(x, y), "restored state renders bit-identically");
}

static void testMatchesCore() {
    const RadioLoFi::Parameters cases[] = {
        {},
        params(420, 2800, 38, 0, true, 0),
        params(80, 8000, 0, 1, false, 0),
        params(1500, 1000, 100, 2, false, 2),
        params(200, 5000, 70, 0, false, 1, 50),
        params(420, 2800, 38, 2, true, 2, 100, true),
    };
    const int n = 20000;
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int channels : {1, 2}) {
            int bad = 0, total = 0;
            for (const auto& v : cases) {
                RadioLoFi core;
                core.setParameters(v);
                core.prepare(sr);
                Buf ref = programme(channels, n);
                core.process(ref.getWritePointer(0), channels == 2 ? ref.getWritePointer(1) : nullptr, n);
                for (int block : {1, 17, 64, 512, 4096}) {
                    ++total;
                    bad += ! identical(ref, render(v, programme(channels, n), sr, block));
                }
            }
            check(bad == 0, "bit-exact with shared RadioLoFi core, " + num(sr) + " Hz, " + std::to_string(channels) + " ch",
                  std::to_string(total - bad) + "/" + std::to_string(total));
        }

    // Automation: the same parameter changes at the same block boundaries.
    RadioSatelliteProcessor p;
    prepare(p, 2, 48000.0, 64);
    RadioLoFi core;
    core.setParameters({});
    core.prepare(48000.0);
    juce::Random r(7);
    Buf a = programme(2, 64 * 2000), b = programme(2, 64 * 2000);
    juce::MidiBuffer midi;
    for (int blk = 0; blk < 2000; ++blk) {
        const auto v = params(static_cast<float>(80 + r.nextInt(1421)), static_cast<float>(1000 + r.nextInt(7001)),
                              static_cast<float>(r.nextInt(101)), r.nextInt(3), r.nextBool(), r.nextInt(3),
                              static_cast<float>(r.nextInt(101)), r.nextInt(10) == 0);
        apply(p, v);
        core.setParameters(v);
        Buf view(a.getArrayOfWritePointers(), 2, blk * 64, 64);
        g_count = true;
        p.processBlock(view, midi);
        g_count = false;
        core.process(b.getWritePointer(0, blk * 64), b.getWritePointer(1, blk * 64), 64);
    }
    check(identical(a, b) && finite(a) && peak(a) < 2.0, "random automation: bit-exact with core, finite, bounded",
          "peak " + num(peak(a)));
}

static void testM7() {
    const double sr = 48000.0;
    const int from = 16800, n = 9600;
    const auto gain = [&](const RadioLoFi::Parameters& v, double f) {
        const Buf out = render(v, sine(sr, f, 0.063, 0.6), sr);
        return db(tone(out, from, n, f, sr) / 0.063);
    };
    const auto corner = [&](const RadioLoFi::Parameters& v, double lo, double hi, bool rising) {
        for (int i = 0; i < 20; ++i) {
            const double mid = std::sqrt(lo * hi);
            if ((gain(v, mid) > -3.0103) == rising) hi = mid; else lo = mid;
        }
        return std::sqrt(lo * hi);
    };
    // Linear mode: cut-offs, slope.
    for (auto c : {std::pair<float, float>{420, 2800}, {80, 8000}, {1500, 1000}}) {
        const auto v = params(c.first, c.second, 0, 2, false, 0);
        const double eff = std::max<double>(c.second, 1.1 * c.first);
        const double fl = corner(v, c.first * 0.4, c.first * 1.6, true);
        const double fh = corner(v, eff * 0.6, eff * 1.8, false);
        // With the cut-offs 1.1x apart both filters act at both corners, so only the separated cases are -3 dB points.
        if (c.first * 4 < c.second)
            check(std::abs(fl / c.first - 1) <= 0.03 && std::abs(fh / eff - 1) <= 0.03, "-3 dB corners within 3 %",
                  num(fl) + " / " + num(fh));
    }
    const auto lin = params(300, 6000, 0, 2, false, 0);
    const double slope = gain(lin, 75) - gain(lin, 37.5);
    check(std::abs(slope - 18.0) <= 1.5, "high-pass slope 18 dB/oct", num(slope));
    const double slopeHi = gain(params(80, 1000, 0, 2, false, 0), 4000) - gain(params(80, 1000, 0, 2, false, 0), 8000);
    check(slopeHi >= 16.5, "low-pass slope at least 18 dB/oct (bilinear steepening above)", num(slopeHi));
    check(std::abs(gain(lin, 1200)) <= 0.5, "passband gain 0 dB", num(gain(lin, 1200)));

    // Harmonics of the three colours: 500 Hz at -18 dBFS, wide band.
    const char* names[3] = {"tube", "transistor", "telephone"};
    for (int mode = 0; mode < 3; ++mode) {
        double thd[2], h2 = 0, h3 = 0;
        for (int k = 0; k < 2; ++k) {
            const Buf out = render(params(80, 8000, k == 0 ? 0.0f : 100.0f, mode, false, 0), sine(sr, 500, 0.125, 0.6), sr);
            const double h1 = tone(out, from, n, 500, sr);
            double e = 0;
            for (int h = 2; h <= 8; ++h) e += std::pow(tone(out, from, n, 500.0 * h, sr), 2);
            thd[k] = db(std::sqrt(e) / h1);
            if (k == 1) { h2 = db(tone(out, from, n, 1000, sr) / h1); h3 = db(tone(out, from, n, 1500, sr) / h1); }
        }
        check(thd[0] < -90 && thd[1] > -25, std::string("harmonics ") + names[mode] + ": linear at Drive 0, distorts at 100",
              "THD " + num(thd[0]) + " -> " + num(thd[1]) + " dB, H2 " + num(h2) + ", H3 " + num(h3));
        check(mode == 1 ? h2 < -60 : h2 > -40, std::string("even harmonics ") + names[mode], "H2 " + num(h2));
    }

    // Noise: Off adds nothing, Low < High, silent on bypass.
    const auto silence = [] { Buf b(2, 96000); b.clear(); return b; };
    double level[3];
    for (int k = 0; k < 3; ++k) level[k] = rms(render(params(420, 2800, 38, 2, false, k), silence(), sr), 0, 4800);
    check(level[0] == 0.0, "noise Off: exact silence");
    check(db(level[1]) > -80 && db(level[2]) > db(level[1]) + 10, "noise Low audible, High louder",
          num(db(level[1])) + " / " + num(db(level[2])) + " dBFS rms");
    check(peak(render(params(420, 2800, 38, 2, false, 2, 100, true), silence(), sr)) == 0.0, "noise off on bypass");
    const Buf st = render(params(420, 2800, 38, 2, false, 2), silence(), sr);
    const Buf mn = render(params(420, 2800, 38, 2, true, 2), silence(), sr);
    check(std::abs(correlation(st, 4800)) < 0.2 && correlation(mn, 4800) > 0.999999, "noise correlation: stereo vs Mono",
          num(correlation(st, 4800)) + " / " + num(correlation(mn, 4800)));
    // Switching bypass in while noise runs: noise fades out completely.
    {
        RadioSatelliteProcessor p;
        apply(p, params(420, 2800, 38, 2, true, 2));
        prepare(p, 2, sr, 512);
        Buf a = silence(), b = silence();
        process(p, a, 512);
        setPlain(p, "bypass", 1);
        process(p, b, 512);
        check(peak(a) > 0.0 && b.getMagnitude(48000, 48000) == 0.0, "bypass engaged: noise fades to exact silence");
    }

    // Mono: L == R at Mix 100, correlation of decorrelated input, antiphase input.
    for (int mode = 0; mode < 3; ++mode) {
        const Buf out = render(params(420, 2800, 38, mode, true, 2), programme(2, 48000), sr);
        bool same = true;
        for (int i = 0; i < out.getNumSamples(); ++i) same = same && out.getSample(0, i) == out.getSample(1, i);
        const double before = correlation(programme(2, 48000), 4800);
        check(same, std::string("Mono, Mix 100: L == R bit-exact, ") + names[mode],
              "correlation in " + num(before) + " -> out " + num(correlation(out, 4800)));
        const Buf anti = render(params(420, 2800, 38, mode, true, 0), sine(sr, 1000, 0.2, 0.5, true), sr);
        const double residual = db(anti.getMagnitude(12000, 12000));
        check(mode == 1 ? residual < -120 : residual <= -20, std::string("antiphase input in Mono, ") + names[mode],
              num(residual) + " dBFS, input -14");
    }

    // Bypass / Mix 0 are bit-exact dry.
    check(identical(programme(2, 9600), render(params(420, 2800, 38, 0, true, 2, 100, true), programme(2, 9600))), "bypass == input");
    check(identical(programme(2, 9600), render(params(420, 2800, 38, 0, true, 2, 0), programme(2, 9600))), "Mix 0 == input");

    // Synthetic drum bus (kick + snare-like noise bursts) and vowel-like vocal with sibilant bursts.
    Buf drums(2, 192000), vocal(2, 192000);
    juce::Random r(99);
    for (int i = 0; i < 192000; ++i) {
        const double t = i / sr, beat = std::fmod(t, 0.5), off = std::fmod(t + 0.25, 0.5);
        const auto kick = 0.8 * std::exp(-beat * 18) * std::sin(2 * kPi * 55 * beat);
        const auto snare = 0.6 * std::exp(-off * 30) * (r.nextFloat() * 2 - 1);
        drums.setSample(0, i, static_cast<float>(kick + snare));
        drums.setSample(1, i, static_cast<float>(kick + 0.7 * snare));
        double v = 0;
        for (int h = 1; h <= 30; ++h) v += std::sin(2 * kPi * 180 * h * t) / h;
        const double sib = std::fmod(t, 0.7) < 0.08 ? 0.25 * (r.nextFloat() * 2 - 1) : 0.0;
        vocal.setSample(0, i, static_cast<float>(0.2 * v + sib));
        vocal.setSample(1, i, static_cast<float>(0.2 * v + sib));
    }
    for (auto* src : {&drums, &vocal}) {
        double worst = 0;
        bool ok = true;
        for (int mode = 0; mode < 3; ++mode)
            for (float drive : {38.0f, 100.0f}) {
                const Buf out = render(params(420, 2800, drive, mode, true, 1), *src, sr);
                ok = ok && finite(out);
                worst = std::max(worst, peak(out));
            }
        check(ok && worst <= 1.0, src == &drums ? "synthetic drum bus: finite, no clipping" : "synthetic vocal: finite, no clipping",
              "input peak " + num(db(peak(*src))) + ", max out " + num(db(worst)) + " dBFS");
    }
}

static void testEditor(const char* snapshotPath) {
    RadioSatelliteProcessor p;
    prepare(p, 2, 48000.0, 256);
    std::unique_ptr<juce::AudioProcessorEditor> base(p.createEditor());
    auto* ed = dynamic_cast<RadioSatelliteEditor*>(base.get());
    check(ed != nullptr && ed->getWidth() == 820, "editor constructs");
    if (ed == nullptr) return;
    check(ed->limitText().isEmpty() && ed->bandText() == "420 Hz - 2.80 kHz", "no limit at defaults",
          ed->bandText().toStdString());
    setPlain(p, "low_cut", 1500);
    setPlain(p, "high_cut", 1000);
    ed->refreshNow();
    const auto band = p.effectiveBand();
    check(band.limited && std::abs(band.effectiveHighHz - 1650.0f) < 0.5f && ed->limitText().contains("LIMITED")
              && ed->bandText() == "1.50 kHz - 1.65 kHz",
          "high-cut limit is visible", (ed->bandText() + " | " + ed->limitText()).toStdString());
    check(ed->slider(0).getTextFromValue(1500) == "1500 Hz", "knob text", ed->slider(0).getTextFromValue(1500).toStdString());
    check(ed->modeButton(2).getToggleState() && ed->noiseButton(0).getToggleState(), "selectors show defaults");
    ed->modeButton(0).setToggleState(true, juce::sendNotificationSync);
    ed->noiseButton(2).setToggleState(true, juce::sendNotificationSync);
    check(getPlain(p, "mode") == 0 && getPlain(p, "noise") == 2, "selector clicks write parameters", snapshot(p));
    // Only a *.png path is accepted: the snapshot replaces the file, so a WAV passed by mistake must survive.
    if (snapshotPath != nullptr && juce::String::fromUTF8(snapshotPath).endsWithIgnoreCase(".png")) {
        juce::File f(snapshotPath);
        f.deleteFile();
        juce::FileOutputStream os(f);
        juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds()), os);
    }
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    testParameters();
    testPresetAndState();
    testMatchesCore();
    testM7();
    testEditor(argc > 1 ? argv[1] : nullptr);
    check(g_allocs.load() == 0, "no operator new in processBlock", std::to_string(g_allocs.load()));
    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
