// buzzrig_shimmer_satellite_test — Shimmer & Freeze satellite (v3 stage 14): parameters, preset JSON, state,
// editor, bit equality with BuzzRig, AUX Mix 100 %, bypass, tail, Freeze, M6 per interval, callback allocations.
// Offline processor tests, no host. Exit 0 = all PASS. argv[1] = DI WAV (optional) for the equivalence run,
// argv[2] = directory for an editor snapshot (optional).
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/ShimmerSatelliteProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <new>
#include <string>
#include <vector>

static thread_local bool g_countNew = false; // the calling (audio) thread only
static std::atomic<int> g_newCalls{0};
void* operator new(std::size_t n) {
    if (g_countNew) g_newCalls.fetch_add(1, std::memory_order_relaxed);
    if (auto* p = std::malloc(n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using buzzrig::BuzzRigProcessor;
using buzzrig::satellite::ShimmerSatelliteEditor;
using buzzrig::satellite::ShimmerSatelliteProcessor;
namespace P = buzzrig::param;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
static std::string num(double v, int d = 3) {
    std::ostringstream s;
    s << std::fixed << std::setprecision(d) << v;
    return s.str();
}
static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { std::cout << "missing parameter " << id << "\n"; ++g_fail; return; }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static float getPlain(juce::AudioProcessorValueTreeState& a, const char* id) { return a.getRawParameterValue(id)->load(); }

struct Card { double pitch = 4, decay = 4.5, damping = 6500, duck = 35, mix = 30, freeze = 0, bypass = 0; };
static const char* kIds[] = {"pitch", "decay", "damping", "duck", "mix", "freeze", "bypass"};
static void apply(ShimmerSatelliteProcessor& p, const Card& c) {
    const double v[] = {c.pitch, c.decay, c.damping, c.duck, c.mix, c.freeze, c.bypass};
    for (size_t i = 0; i < 7; ++i) setPlain(p.getValueTreeState(), kIds[i], v[i]);
}
static std::string snapshot(juce::AudioProcessorValueTreeState& a) {
    std::string s;
    for (auto* id : kIds) s += std::string(id) + "=" + std::to_string(getPlain(a, id)) + ";";
    return s;
}
static void allOff(juce::AudioProcessorValueTreeState& a) {
    for (const char* id : {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kWowOn, P::kOctOn,
                           P::kOdOn, P::kDrtOn, P::kPhsrOn, P::kChrOn, P::kDlyOn, P::kRevOn, P::kDoublerOn, P::kTunerMute,
                           P::kPitchHq, P::kChug})
        setPlain(a, id, 0);
    setPlain(a, P::kGateThresh, -96);
    setPlain(a, P::kTranspose, 0);
    setPlain(a, P::kInputGain, 0);
    setPlain(a, P::kOutputGain, 0);
    setPlain(a, P::kStereoIn, 1);
}
static void applyBuzz(BuzzRigProcessor& p, const Card& c) {
    auto& a = p.getAPVTS();
    setPlain(a, P::kPostFxSecOn, 1);
    setPlain(a, P::kShimmerOn, 1.0 - c.bypass);
    setPlain(a, P::kShimmerPitch, c.pitch);
    setPlain(a, P::kShimmerDecay, c.decay);
    setPlain(a, P::kShimmerDamping, c.damping);
    setPlain(a, P::kShimmerDuck, c.duck);
    setPlain(a, P::kShimmerMix, c.mix);
    setPlain(a, P::kShimmerFreeze, c.freeze);
}
static void prepare(juce::AudioProcessor& p, double sr, int block) {
    p.setPlayConfigDetails(2, 2, sr, block);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block);
}

using Buf = juce::AudioBuffer<float>;
// Processes `in` in blocks; `before(sampleOffset)` may change parameters. Counts operator new inside processBlock.
template <class F>
static Buf run(juce::AudioProcessor& p, const Buf& in, int block, F&& before) {
    Buf out(2, in.getNumSamples()), chunk(2, block);
    juce::MidiBuffer midi;
    const bool counted = dynamic_cast<ShimmerSatelliteProcessor*>(&p) != nullptr; // the satellite's callback only
    for (int pos = 0; pos < in.getNumSamples(); pos += block) {
        const int n = std::min(block, in.getNumSamples() - pos);
        before(pos);
        chunk.setSize(2, n, false, false, true);
        for (int ch = 0; ch < 2; ++ch) chunk.copyFrom(ch, 0, in, ch, pos, n);
        g_countNew = counted;
        p.processBlock(chunk, midi);
        g_countNew = false;
        for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, pos, chunk, ch, 0, n);
    }
    return out;
}
static Buf run(juce::AudioProcessor& p, const Buf& in, int block) { return run(p, in, block, [](int) {}); }

static Buf signal(double sr, double seconds, double burst, double freq = 220.0, double amp = 0.25, bool anti = false) {
    Buf b(2, static_cast<int>(sr * seconds));
    b.clear();
    const int n = std::min(b.getNumSamples(), static_cast<int>(sr * burst));
    for (int i = 0; i < n; ++i) {
        const auto v = static_cast<float>(amp * std::sin(2.0 * juce::MathConstants<double>::pi * freq * i / sr));
        b.setSample(0, i, v);
        b.setSample(1, i, anti ? -v : v);
    }
    return b;
}
// Short decorrelated stereo noise burst (fixed seed), the M6 "impulse".
static Buf impulse(double sr, double seconds) {
    Buf b(2, static_cast<int>(sr * seconds));
    b.clear();
    juce::Random r(14);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < static_cast<int>(sr * 0.01); ++i)
            b.setSample(ch, i, 0.5f * (r.nextFloat() * 2.0f - 1.0f));
    return b;
}
static double rmsDb(const Buf& b, int from, int len) {
    double acc = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = from; i < from + len; ++i) acc += static_cast<double>(b.getSample(ch, i)) * b.getSample(ch, i);
    return 10.0 * std::log10(std::max(1e-24, acc / (2.0 * len)));
}
static double peak(const Buf& b, int from, int len) { return b.getMagnitude(from, len); }
static bool finite(const Buf& b) {
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite(b.getSample(ch, i))) return false;
    return true;
}
static int firstDifference(const Buf& a, const Buf& b) {
    for (int i = 0; i < a.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            if (a.getSample(ch, i) != b.getSample(ch, i)) return i;
    return -1;
}
// T20 (-5..-25 dB of the Schroeder integral) extrapolated to RT60; band 0 = broadband, else two octave band-pass biquads.
static double rt60(const Buf& b, double sr, double band) {
    std::vector<double> e(static_cast<size_t>(b.getNumSamples()), 0.0);
    for (int ch = 0; ch < 2; ++ch) {
        juce::IIRFilter f1, f2;
        if (band > 0.0) {
            const auto c = juce::IIRCoefficients::makeBandPass(sr, band, 1.41);
            f1.setCoefficients(c);
            f2.setCoefficients(c);
        }
        for (int i = 0; i < b.getNumSamples(); ++i) {
            float v = b.getSample(ch, i);
            if (band > 0.0) v = f2.processSingleSampleRaw(f1.processSingleSampleRaw(v));
            e[static_cast<size_t>(i)] += static_cast<double>(v) * v;
        }
    }
    for (size_t i = e.size() - 1; i > 0; --i) e[i - 1] += e[i];
    int t5 = -1, t25 = -1;
    for (size_t i = 0; i < e.size() && t25 < 0; ++i) {
        const double db = 10.0 * std::log10(std::max(1e-30, e[i] / e[0]));
        if (t5 < 0 && db <= -5.0) t5 = static_cast<int>(i);
        if (db <= -25.0) t25 = static_cast<int>(i);
    }
    return t25 < 0 ? -1.0 : 3.0 * (t25 - t5) / sr;
}
static double correlation(const Buf& b, int from, int len) {
    double lr = 0, ll = 0, rr = 0;
    for (int i = from; i < from + len; ++i) {
        const double l = b.getSample(0, i), r = b.getSample(1, i);
        lr += l * r; ll += l * l; rr += r * r;
    }
    return lr / std::sqrt(std::max(1e-30, ll * rr));
}
static double lineAt(const Buf& b, int ch, int from, int len, double f, double sr) {
    double re = 0, im = 0;
    for (int i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * i / len);
        const double ph = 2.0 * juce::MathConstants<double>::pi * f * i / sr;
        const double v = w * b.getSample(ch, from + i);
        re += v * std::cos(ph);
        im += v * std::sin(ph);
    }
    return std::hypot(re, im) / len;
}
// Seconds after `end` from which every 100 ms window stays below -60 dB of the loudest one.
static double measuredTail(const Buf& b, double sr, double end) {
    const int w = static_cast<int>(sr * 0.1);
    double loud = -300.0;
    for (int i = 0; i + w <= b.getNumSamples(); i += w) loud = std::max(loud, rmsDb(b, i, w));
    for (int i = (b.getNumSamples() / w - 1) * w; i >= 0; i -= w)
        if (rmsDb(b, i, w) > loud - 60.0) return (i + w) / sr - end;
    return 0.0;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    constexpr double sr = 48000.0;
    const int s1 = 48000;
    const char* names[] = {"-12", "0", "+5", "+7", "+12", "+24"};
    const int semis[] = {-12, 0, 5, 7, 12, 24};

    std::cout << "== shape, parameters, editor\n";
    {
        ShimmerSatelliteProcessor p;
        auto& a = p.getValueTreeState();
        const Card d;
        check(getPlain(a, "pitch") == 4 && std::abs(getPlain(a, "decay") - 4.5f) < 1e-5f && getPlain(a, "damping") == 6500
                  && getPlain(a, "duck") == 35 && std::abs(getPlain(a, "mix") - 30.0f) < 1e-4f && getPlain(a, "freeze") == 0
                  && getPlain(a, "bypass") == 0 && p.getParameters().size() == 7, "§4 defaults, 7 parameters", snapshot(a));
        BuzzRigProcessor buzz;
        const char* bid[] = {P::kShimmerPitch, P::kShimmerDecay, P::kShimmerDamping, P::kShimmerDuck, P::kShimmerMix};
        bool same = true;
        for (size_t i = 0; i < 5; ++i) {
            auto* x = a.getParameter(kIds[i]);
            auto* y = buzz.getAPVTS().getParameter(bid[i]);
            for (float n : {0.0f, 0.17f, 0.5f, 0.83f, 1.0f}) same = same && x->convertFrom0to1(n) == y->convertFrom0to1(n);
        }
        check(same, "value mapping equals BuzzRig's shimmer* parameters");
        check(p.getLatencySamples() == 0 && p.getBypassParameter() == a.getParameter("bypass"), "zero latency, host bypass = 'bypass'");
        std::unique_ptr<juce::AudioProcessorEditor> base(p.createEditor());
        auto* ed = dynamic_cast<ShimmerSatelliteEditor*>(base.get());
        check(ed != nullptr && ed->getWidth() > 0 && ed->getHeight() > 0, "editor constructs");
        if (ed != nullptr) {
            check(ed->slider(0).getTextFromValue(4) == "+12 st" && ed->slider(1).getTextFromValue(4.5) == "4.5 s"
                      && ed->slider(2).getTextFromValue(6500) == "6500 Hz", "knob read-outs carry units",
                  (ed->slider(0).getTextFromValue(4) + " | " + ed->slider(1).getTextFromValue(4.5)).toStdString());
            ed->freezeButton().setToggleState(true, juce::sendNotificationSync);
            ed->refreshTail();
            check(getPlain(a, "freeze") == 1 && ed->tailText().startsWith("FROZEN"), "Freeze button drives the parameter");
            if (argc > 2) {
                const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 2.0f);
                juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]).getChildFile("shimmer-editor.png"));
                f.deleteFile();
                juce::FileOutputStream os(f);
                juce::PNGImageFormat().writeImageToStream(img, os);
            }
            ed->freezeButton().setToggleState(false, juce::sendNotificationSync);
            ed->bypassButton().setToggleState(true, juce::sendNotificationSync);
            check(getPlain(a, "freeze") == 0 && getPlain(a, "bypass") == 1, "Freeze off and Bypass buttons drive parameters");
        }
    }

    std::cout << "== preset JSON and state\n";
    const Card custom{1, 9.1, 3200, 80, 100, 1, 0};
    {
        ShimmerSatelliteProcessor a, b;
        apply(a, custom);
        const auto json = a.exportPresetJson();
        std::string err;
        check(b.importPresetJson(json, err) && snapshot(a.getValueTreeState()) == snapshot(b.getValueTreeState())
                  && b.exportPresetJson() == json, "export -> import -> export identical", err);
        check(b.importPresetJson(R"({"schemaVersion":1,"module":"shimmer","params":{"pitch":"+7"},"assets":[]})", err)
                  && getPlain(b.getValueTreeState(), "pitch") == 3 && std::abs(getPlain(b.getValueTreeState(), "mix") - 30.0f) < 1e-4f
                  && getPlain(b.getValueTreeState(), "freeze") == 0, "missing params take defaults", err);
        const auto before = snapshot(a.getValueTreeState());
        const char* bad[] = {R"({"schemaVersion":1,"module":"chug","params":{},"assets":[]})",
                             R"({"schemaVersion":1,"module":"shimmer","params":{"mix":10,"decay":16},"assets":[]})",
                             R"({"schemaVersion":1,"module":"shimmer","params":{"mix":10,"pitch":"+3"},"assets":[]})",
                             R"({"schemaVersion":1,"module":"shimmer","params":{"freeze":1},"assets":[]})",
                             R"({"schemaVersion":2,"module":"shimmer","params":{},"assets":[]})",
                             R"({"schemaVersion":1,"module":"shimmer","params":{"mix":NaN},"assets":[]})", "junk"};
        for (const char* j : bad)
            check(! a.importPresetJson(j, err) && ! err.empty() && snapshot(a.getValueTreeState()) == before,
                  "rejected, nothing applied", err);
        juce::MemoryBlock one, two;
        a.getStateInformation(one);
        ShimmerSatelliteProcessor c;
        c.setStateInformation(one.getData(), static_cast<int>(one.getSize()));
        c.getStateInformation(two);
        check(one == two && snapshot(c.getValueTreeState()) == before, "state save -> open -> save byte-identical");
        const char junk[] = "nope";
        c.setStateInformation(junk, sizeof(junk));
        check(snapshot(c.getValueTreeState()) == before, "garbage state ignored");
    }
    {   // A state load drops the running tail.
        ShimmerSatelliteProcessor p;
        apply(p, Card{4, 8, 6500, 0, 100, 0, 0});
        prepare(p, sr, 512);
        run(p, signal(sr, 1.0, 1.0), 512);
        juce::MemoryBlock state;
        p.getStateInformation(state);
        p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        const auto out = run(p, signal(sr, 1.0, 0.0), 512);
        check(peak(out, 0, s1) == 0.0, "no old tail after state load", num(peak(out, 0, s1), 9));
    }

    std::cout << "== bit equality with BuzzRig (same settings, same input)\n";
    {
        std::vector<std::pair<std::string, Buf>> inputs;
        {
            auto in = impulse(sr, 4.0);
            auto tone = signal(sr, 4.0, 0.7, 330.0, 0.2);
            for (int ch = 0; ch < 2; ++ch) in.addFrom(ch, s1, tone, ch, 0, 3 * s1);
            inputs.emplace_back("synthetic", std::move(in));
        }
        if (argc > 1 && juce::String(argv[1]).isNotEmpty()) {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r(
                fm.createReaderFor(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])));
            check(r != nullptr && r->sampleRate == sr, "DI file readable at 48 kHz", argv[1]);
            if (r != nullptr) {
                Buf di(2, static_cast<int>(std::min<juce::int64>(r->lengthInSamples, 12 * s1)));
                r->read(&di, 0, di.getNumSamples(), 0, true, true);
                inputs.emplace_back("DI", std::move(di));
            }
        }
        std::vector<Card> cards;
        for (int i = 0; i < 6; ++i) cards.push_back(Card{double(i), 4.5, 6500, 35, 30, 0, 0});
        cards.push_back(Card{4, 15, 14000, 0, 100, 0, 0});
        cards.push_back(Card{2, 0.2, 200, 100, 75, 0, 0});
        cards.push_back(Card{4, 6, 6500, 0, 100, 0, 1});
        for (const auto& [tag, in] : inputs)
            for (int block : {1, 64, 512, 1024}) {
                if (block == 1 && tag != "synthetic") continue;
                int cases = 0, bad = 0, lastPdc = 0;
                std::string detail;
                for (size_t c = 0; c < cards.size(); ++c) {
                    if (block == 1 && c != 4) continue;
                    ShimmerSatelliteProcessor sat;
                    BuzzRigProcessor buzz;
                    allOff(buzz.getAPVTS());
                    apply(sat, cards[c]);
                    applyBuzz(buzz, cards[c]);
                    prepare(sat, sr, block);
                    prepare(buzz, sr, block);
                    // BuzzRig delays the signal by its reported PDC ahead of the Post-FX section, so the satellite is fed
                    // the same delayed input: both engines then see identical samples on identical block boundaries.
                    const int pdc = buzz.getLatencySamples();
                    Buf delayed(2, in.getNumSamples());
                    delayed.clear();
                    for (int ch = 0; ch < 2; ++ch) delayed.copyFrom(ch, pdc, in, ch, 0, in.getNumSamples() - pdc);
                    lastPdc = pdc;
                    // Freeze is captured in the middle of the run and released near its end.
                    const int on = in.getNumSamples() / 2, off = in.getNumSamples() * 3 / 4;
                    const auto x = run(sat, delayed, block, [&](int pos) {
                        setPlain(sat.getValueTreeState(), "freeze", pos >= on && pos < off ? 1 : 0); });
                    const auto y = run(buzz, in, block, [&](int pos) {
                        setPlain(buzz.getAPVTS(), P::kShimmerFreeze, pos >= on && pos < off ? 1 : 0); });
                    ++cases;
                    const int at = firstDifference(x, y);
                    if (at >= 0 || rmsDb(x, 0, x.getNumSamples()) < -90) {
                        ++bad;
                        detail += "card " + std::to_string(c) + " @" + std::to_string(at) + " ";
                    }
                }
                check(bad == 0, "bit-identical to BuzzRig, " + tag + ", block " + std::to_string(block)
                                    + ", " + std::to_string(cases) + " cases (BuzzRig PDC " + std::to_string(lastPdc) + ")", detail);
            }
    }

    std::cout << "== AUX Mix 100 %, Mix 0, bypass, mono, anti-phase\n";
    {
        auto in = signal(sr, 3.0, 2.0);
        ShimmerSatelliteProcessor wet;
        apply(wet, Card{4, 4.5, 6500, 0, 100, 0, 0});
        prepare(wet, sr, 64);
        const auto w = run(wet, in, 64);
        // Nothing may reach the output before the 51 ms onset of the network: no direct path at all.
        check(peak(w, 0, static_cast<int>(sr * 0.02)) == 0.0 && rmsDb(w, s1, s1) > -60,
              "Mix 100 %: no dry signal", "first 20 ms peak " + num(peak(w, 0, static_cast<int>(sr * 0.02)), 9));
        ShimmerSatelliteProcessor dry;
        apply(dry, Card{4, 4.5, 6500, 35, 0, 0, 0});
        prepare(dry, sr, 64);
        check(firstDifference(run(dry, in, 64), in) < 0, "Mix 0 % is bit-transparent");
        ShimmerSatelliteProcessor byp;
        apply(byp, Card{4, 4.5, 6500, 35, 100, 0, 1});
        prepare(byp, sr, 64);
        check(firstDifference(run(byp, in, 64), in) < 0, "Bypass from start is bit-transparent");
        apply(wet, Card{4, 4.5, 6500, 0, 100, 0, 1});
        const auto after = run(wet, in, 64);
        bool exact = true;
        for (int i = s1 / 50; i < s1; ++i) exact = exact && after.getSample(0, i) == in.getSample(0, i);
        double step = 0;
        for (int i = 1; i < s1 / 10; ++i) step = std::max(step, std::abs(double(after.getSample(0, i)) - after.getSample(0, i - 1)));
        check(exact && step < 0.05, "live Bypass reaches dry within 20 ms without a jump", "max step " + num(step, 4));
        apply(wet, Card{4, 4.5, 6500, 0, 100, 0, 0});
        const auto re = run(wet, signal(sr, 1.0, 0.0), 64);
        check(peak(re, 0, s1) == 0.0, "no stale tail after Bypass off");

        ShimmerSatelliteProcessor mono;
        apply(mono, Card{4, 4.5, 6500, 0, 100, 0, 0});
        mono.setPlayConfigDetails(1, 1, sr, 256);
        mono.prepareToPlay(sr, 256);
        Buf m(1, s1);
        m.copyFrom(0, 0, in, 0, 0, s1);
        juce::MidiBuffer midi;
        mono.processBlock(m, midi);
        check(finite(m) && m.getMagnitude(s1 / 2, s1 / 2) > 0.001f, "mono in/out works");
        ShimmerSatelliteProcessor anti;
        apply(anti, Card{4, 4.5, 6500, 0, 100, 0, 0});
        prepare(anti, sr, 256);
        check(rmsDb(run(anti, signal(sr, 2.0, 1.0, 220, 0.25, true), 256), s1 / 2, s1 / 2) > -60, "L = -R excites the network");
    }

    std::cout << "== Duck (wet only)\n";
    {
        auto in = signal(sr, 6.0, 2.0);
        Buf out[2];
        for (int k = 0; k < 2; ++k) {
            ShimmerSatelliteProcessor p;
            apply(p, Card{4, 4.5, 6500, k * 100.0, 100, 0, 0});
            prepare(p, sr, 512);
            out[k] = run(p, in, 512);
        }
        const double active = rmsDb(out[1], s1, s1) - rmsDb(out[0], s1, s1);
        const double tail = rmsDb(out[1], 4 * s1, 2 * s1) - rmsDb(out[0], 4 * s1, 2 * s1);
        check(active < -15 && std::abs(tail) < 0.1, "Duck 100 %: wet down while playing, tail unchanged",
              "active " + num(active, 2) + " dB, tail " + num(tail, 2) + " dB");
    }

    std::cout << "== tail\n";
    {
        ShimmerSatelliteProcessor p;
        apply(p, Card{4, 4.5, 6500, 0, 100, 0, 0});
        const double plain = p.getTailLengthSeconds();
        apply(p, Card{4, 4.5, 6500, 0, 100, 1, 0});
        const double frozen = p.getTailLengthSeconds();
        apply(p, Card{4, 4.5, 6500, 0, 100, 1, 1});
        const double bypassed = p.getTailLengthSeconds();
        apply(p, Card{4, 15, 6500, 0, 100, 0, 0});
        check(std::abs(plain - 7.75) < 1e-6 && std::isinf(frozen) && bypassed < 0.02 && std::abs(p.getTailLengthSeconds() - 23.5) < 1e-6,
              "reported tail: 1 + 1.5*Decay, infinite when frozen, 10 ms in bypass",
              num(plain, 2) + " / " + num(frozen, 0) + " / " + num(bypassed, 2) + " s");
        for (double decay : {0.2, 1.0, 4.5, 15.0}) {
            const double reported = ShimmerSatelliteProcessor::finiteTailSeconds(decay);
            double worst = 0;
            std::string where;
            for (int pitch = 0; pitch < 6; ++pitch)
                for (double damping : {200.0, 6500.0, 14000.0}) {
                    ShimmerSatelliteProcessor q;
                    apply(q, Card{double(pitch), decay, damping, 0, 100, 0, 0});
                    prepare(q, sr, 512);
                    const auto out = run(q, signal(sr, 0.5 + 2.0 * reported, 0.5), 512);
                    const double t = measuredTail(out, sr, 0.5);
                    if (t > worst) { worst = t; where = std::string(names[pitch]) + " st, " + num(damping, 0) + " Hz"; }
                }
            check(worst <= reported, "-60 dB tail within report, Decay " + num(decay, 1) + " s (18 cases)",
                  "worst " + num(worst, 2) + " s of " + num(reported, 2) + " (" + where + ")");
        }
    }

    std::cout << "== M6 per interval (Mix 100 %, Duck 0, Decay 4.5 s, 6500 Hz)\n";
    for (int pitch = 0; pitch < 6; ++pitch) {
        const std::string tag = std::string(names[pitch]) + " st";
        const Card c{double(pitch), 4.5, 6500, 0, 100, 0, 0};
        ShimmerSatelliteProcessor p;
        apply(p, c);
        prepare(p, sr, 512);
        const auto ir = run(p, impulse(sr, 12.0), 512);
        int onset = 0;
        while (onset < ir.getNumSamples() && std::abs(ir.getSample(0, onset)) < 1e-4f && std::abs(ir.getSample(1, onset)) < 1e-4f)
            ++onset;
        const double broad = rt60(ir, sr, 0);
        std::string bands;
        for (double f : {125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0})
            bands += num(f, 0) + ":" + num(rt60(ir, sr, f), 2) + " ";
        const double corr = correlation(ir, s1 / 2, 3 * s1);
        const double onsetMs = 1000.0 * onset / sr;
        check(finite(ir) && std::abs(broad / 4.5 - 1) <= 0.20 && onsetMs > 30 && onsetMs < 70 && std::abs(corr) < 0.5,
              "M6 impulse " + tag, "onset " + num(onsetMs, 1) + " ms, RT60 " + num(broad, 2) + " s, L/R corr " + num(corr, 2));
        std::cout << "      RT60 by octave, s: " << bands << "\n";

        ShimmerSatelliteProcessor q;
        apply(q, c);
        prepare(q, sr, 512);
        const auto tone = run(q, signal(sr, 3.0, 1.0), 512);
        const double expected = 220.0 * std::pow(2.0, semis[pitch] / 12.0);
        double cents[2];
        for (int ch = 0; ch < 2; ++ch) {
            double best = -1;
            for (int ct = -100; ct <= 100; ct += 10) {
                const double v = lineAt(tone, ch, s1, s1, expected * std::pow(2.0, ct / 1200.0), sr);
                if (v > best) { best = v; cents[ch] = ct; }
            }
        }
        check(std::abs(cents[0]) <= 50 && std::abs(cents[1]) <= 50, "interval frequency " + tag,
              num(expected, 1) + " Hz, L " + num(cents[0], 0) + " / R " + num(cents[1], 0) + " cents");
    }

    std::cout << "== Freeze\n";
    for (int pitch = 0; pitch < 6; ++pitch) {
        // fill 2 s, silence to 3 s, freeze 3..65 s, release 65..75 s; new burst 75 s, recapture 76.5 s.
        const std::string tag = std::string(names[pitch]) + " st";
        ShimmerSatelliteProcessor p;
        apply(p, Card{double(pitch), 4.5, 6500, 0, 100, 0, 0});
        prepare(p, sr, 512);
        auto in = signal(sr, 83.0, 2.0);
        auto again = signal(sr, 1.0, 1.0, 330.0);
        for (int ch = 0; ch < 2; ++ch) {
            in.addFrom(ch, 75 * s1, again, ch, 0, s1);
            in.addFrom(ch, 20 * s1, again, ch, 0, s1); // played into a frozen network: must not get in
        }
        const auto freeze = [&](int pos) {
            const double t = pos / sr;
            setPlain(p.getValueTreeState(), "freeze", (t >= 3 && t < 65) || t >= 76.5 ? 1 : 0);
        };
        const auto out = run(p, in, 512, freeze);
        std::vector<double> levels;
        double earlyPeak = 0, latePeak = 0;
        for (int t = 4; t < 65; ++t) {
            levels.push_back(rmsDb(out, t * s1, s1));
            (t < 14 ? earlyPeak : latePeak) = std::max(t < 14 ? earlyPeak : latePeak, peak(out, t * s1, s1));
        }
        const auto [lo, hi] = std::minmax_element(levels.begin(), levels.end());
        const double drift = levels.back() - levels.front();
        check(levels.front() > -90 && std::abs(drift) <= 1.0 && latePeak <= earlyPeak * 1.122,
              "Freeze 60 s " + tag, "RMS " + num(levels.front(), 2) + " -> " + num(levels.back(), 2) + " dB, drift "
              + num(drift, 2) + ", span " + num(*hi - *lo, 2) + ", peak " + num(earlyPeak) + " -> " + num(latePeak));
        check(rmsDb(out, 74 * s1, s1) < levels.back() - 25, "release decays " + tag, num(rmsDb(out, 74 * s1, s1), 1) + " dB");
        const double re1 = rmsDb(out, 78 * s1, s1), re2 = rmsDb(out, 82 * s1, s1);
        double step = 0;
        for (int i = 1; i < out.getNumSamples(); ++i)
            step = std::max(step, std::abs(double(out.getSample(0, i)) - out.getSample(0, i - 1)));
        check(re1 > -90 && std::abs(re2 - re1) <= 1.0 && finite(out) && step < 0.25, "recapture " + tag,
              num(re1, 2) + " / " + num(re2, 2) + " dB, max step " + num(step, 3));
    }
    {
        ShimmerSatelliteProcessor p;
        apply(p, Card{4, 4.5, 6500, 0, 100, 1, 0});
        prepare(p, sr, 512);
        const auto out = run(p, signal(sr, 10.0, 10.0), 512);
        // Was silent for ever (14-shimmer-freeze): it now waits for the note, builds up for 1 s and holds that.
        const double early = rmsDb(out, 2 * s1, s1), late = rmsDb(out, 9 * s1, s1);
        check(early > -60 && std::abs(late - early) <= 1.0, "Freeze pressed before the first note holds it", num(early, 2) + " -> " + num(late, 2) + " dB");
    }
    {   // Offline render: non-realtime flag and odd block size give the same samples as 512.
        Buf out[2];
        for (int k = 0; k < 2; ++k) {
            ShimmerSatelliteProcessor p;
            apply(p, Card{4, 4.5, 6500, 35, 100, 0, 0});
            prepare(p, sr, k == 0 ? 512 : 4096);
            p.setNonRealtime(k == 1);
            out[k] = run(p, signal(sr, 8.0, 1.0), k == 0 ? 512 : 4096);
        }
        check(firstDifference(out[0], out[1]) < 0, "non-realtime, block 4096 == realtime, block 512");
    }
    for (double rate : {44100.0, 96000.0}) {
        ShimmerSatelliteProcessor p;
        apply(p, Card{5, 15, 14000, 0, 100, 0, 0});
        prepare(p, rate, 128);
        const int r = static_cast<int>(rate);
        const auto out = run(p, signal(rate, 12.0, 2.0), 128, [&](int pos) {
            setPlain(p.getValueTreeState(), "freeze", pos >= 3 * r ? 1 : 0); });
        const double drift = rmsDb(out, 11 * r, r) - rmsDb(out, 4 * r, r);
        check(finite(out) && std::abs(drift) <= 1.0 && rmsDb(out, 4 * r, r) > -90, "Freeze at " + num(rate, 0) + " Hz, +24 st",
              "drift " + num(drift, 2) + " dB");
    }
    check(g_newCalls.load() == 0, "no operator new inside processBlock", std::to_string(g_newCalls.load()));

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
