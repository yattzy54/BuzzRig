// buzzrig_flanger_stage_test — v3 card 25-flanger: FlangerDesc, FlangerStage and FlangerCard without the processor.
//   buzzrig_flanger_stage_test             checks, exit code 1 on failure
//   buzzrig_flanger_stage_test FILE.wav    adds the level guard on a recording
//
// Acceptance bounds, fixed before the first run:
//   * off, and off again after the fade: the buffer is untouched, bit for bit; while the guard rests: the core, bit for bit;
//   * 44.1 / 48 / 96 kHz, blocks 1 / 64 / 512 / 4096 / uneven: the same output, bit for bit; mono = the left channel;
//   * guard: at most +3.5 dB over the input in any 100 ms window (steady notes on a resonance; recordings: windows within 40 dB
//     of the loudest one);
//   * the guard distorts little: third harmonic of a held note on a resonance <= -50 dB;
//   * switching and jumps of every knob on held notes: largest step <= 1.25 x the larger steady one;
//   * reset(), forget(): silence in, exact zeros out; latency 0; no operator new in process(), reset(), forget().
#include <juce_audio_formats/juce_audio_formats.h>

#include "buzzrig/dsp/FlangerStage.h"
#include "buzzrig/ui/FlangerCard.h"

#include <atomic>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <numbers>
#include <vector>

using buzzrig::Flanger;
using buzzrig::FlangerStage;
using Params = FlangerStage::Params;
using Buf = std::vector<float>;

namespace {
std::atomic<long long> g_allocs{0};
thread_local bool g_armed = false;
}
void* operator new(std::size_t n) {
    if (g_armed) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}

Buf sine(int n, double sr, double hz, double amp = 0.3) {
    Buf v(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        v[static_cast<size_t>(i)] = static_cast<float>(amp * std::min(1.0, i / (0.02 * sr)) * std::sin(2 * std::numbers::pi * hz * i / sr));
    return v;
}
Buf notes(int n, double sr) { // plucks on 82 / 110 / 147 Hz with harmonics
    Buf v(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t0 = i / sr, t = std::fmod(t0, 0.3), hz = std::array{82.41, 110.0, 146.83}[static_cast<size_t>(t0 / 0.3) % 3];
        double x = 0;
        for (int k = 1; k <= 12; ++k) x += std::sin(2 * std::numbers::pi * hz * k * t) / k;
        v[static_cast<size_t>(i)] = static_cast<float>(0.2 * std::min(1.0, t * 500) * std::exp(-t * 6) * x);
    }
    return v;
}

using Automation = std::function<Params(int)>;
template <class Effect>
void run(Effect& e, const Automation& a, Buf& l, Buf* r, int block, int event = -1) { // block 0: uneven; also split at `event`
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    const int total = static_cast<int>(l.size());
    for (int s = 0, k = 0; s < total; ++k) {
        int n = std::min(total - s, block > 0 ? block : kUneven[k % 7]);
        if (event > s && event < s + n) n = event - s;
        const Params p = a(s);
        g_armed = true;
        e.process(l.data() + s, r != nullptr ? r->data() + s : nullptr, n, p);
        g_armed = false;
        s += n;
    }
}
double maxStep(const Buf& v, int from, int to) {
    double m = 0;
    for (int i = std::max(1, from); i < std::min(to, static_cast<int>(v.size())); ++i)
        m = std::max(m, std::abs(static_cast<double>(v[static_cast<size_t>(i)]) - v[static_cast<size_t>(i - 1)]));
    return m;
}
// Loudest 100 ms window of y against the same window of x, dB; windows more than 40 dB below the loudest are left out.
double windowGain(const Buf& x, const Buf& y, double sr, int from = 0) {
    const int w = static_cast<int>(0.1 * sr);
    std::vector<double> ex, ey;
    double loud = 0;
    for (int s = from; s + w <= static_cast<int>(x.size()); s += w / 2) {
        double a = 0, b = 0;
        for (int i = s; i < s + w; ++i) {
            a += static_cast<double>(x[static_cast<size_t>(i)]) * x[static_cast<size_t>(i)];
            b += static_cast<double>(y[static_cast<size_t>(i)]) * y[static_cast<size_t>(i)];
        }
        ex.push_back(a);
        ey.push_back(b);
        loud = std::max(loud, a);
    }
    double worst = -200;
    for (size_t i = 0; i < ex.size(); ++i)
        if (ex[i] > loud * 1e-4) worst = std::max(worst, 10 * std::log10(ey[i] / ex[i] + 1e-30));
    return worst;
}

const double kRates[] = {44100.0, 48000.0, 96000.0};
Params make(float rate, float depth, float fb, float mix) { return {true, rate, depth, fb, mix}; }

void parameters() {
    buzzrig::card::ParamList list;
    std::string error;
    check(FlangerStage::append(list, 16, error) && error.empty() && list.size() == 5, "D1 five parameters are registered", error);
    struct Want { const char *id, *name, *unit; float lo, hi, def, mid; };
    const Want want[] = {{"flanger_on", "FLANGER On", "", 0, 1, 0, 0}, {"flanger_rate", "FLANGER Rate", "Hz", 0.05f, 5, 0.3f, 0.5f},
                         {"flanger_depth", "FLANGER Depth", "%", 0, 100, 60, 50}, {"flanger_feedback", "FLANGER Feedback", "%", 0, 100, 40, 50},
                         {"flanger_mix", "FLANGER Mix", "%", 0, 100, 70, 50}};
    juce::StringArray wrong;
    for (size_t i = 0; i < std::min<size_t>(5, list.size()); ++i) {
        auto& p = *list[i];
        const auto& w = want[i];
        const auto r = p.getNormalisableRange();
        const bool ok = p.paramID == w.id && p.getName(99) == w.name && p.getLabel() == w.unit && p.getVersionHint() == 16
            && std::abs(r.start - w.lo) < 1e-6f && std::abs(r.end - w.hi) < 1e-6f && std::abs(p.convertFrom0to1(p.getDefaultValue()) - w.def) < 1e-4f
            && (i == 0 || std::abs(p.convertFrom0to1(0.5f) - w.mid) < 0.006f);
        if (!ok) wrong.add(p.paramID + " mid " + juce::String(p.convertFrom0to1(0.5f)));
    }
    check(wrong.isEmpty(), "D2 ids, names, units, ranges, defaults, off by default", wrong.joinIntoString(" "));

    const Params d, p = FlangerStage::snapshot([&](const char* id) {
        for (auto& x : list) if (x->paramID == id) return x->convertFrom0to1(x->getDefaultValue());
        return -1.0f;
    });
    check(p.on == d.on && std::abs(p.rateHz - d.rateHz) < 1e-5f && p.depth == d.depth && p.feedback == d.feedback && p.mix == d.mix,
          "D3 the defaults read by the stage are those of the core");

    const auto spec = buzzrig::flangerCardSpec();
    juce::StringArray ids;
    bool inside = true;
    for (const auto& c : spec.controls) {
        ids.add(c.id);
        inside = inside && juce::Rectangle<int>(0, 0, 319, 396).contains(c.bounds.withTrimmedTop(c.kind == buzzrig::EffectCard::Kind::Knob ? -16 : 0));
    }
    ids.sort(false);
    check(ids.joinIntoString(" ") == "depth feedback mix on rate" && inside, "D4 the card has one control for each parameter, inside its box");
}

void offAndCore() {
    juce::StringArray touched, fades, differs;
    for (double sr : kRates)
        for (int block : {1, 64, 512, 4096, 0})
            for (int channels : {1, 2}) {
                const int n = static_cast<int>(sr);
                const Buf x = notes(n, sr), x2 = sine(n, sr, 659.26);
                const auto tag = juce::String(sr) + "/" + juce::String(block) + "/" + juce::String(channels);
                Buf l = x, r = x2;
                FlangerStage off;
                off.prepare(sr);
                run(off, [](int) { Params p = make(5, 100, 100, 100); p.on = false; return p; }, l, channels > 1 ? &r : nullptr, block);
                if (l != x || r != x2) touched.add(tag);

                l = x; r = x2;
                FlangerStage sw;
                sw.prepare(sr);
                const int at = n / 2;
                run(sw, [&](int s) { Params p = make(0.3f, 60, 100, 100); p.on = s < at; return p; }, l, channels > 1 ? &r : nullptr, block, at);
                const auto from = static_cast<size_t>(at + static_cast<int>(0.4 * sr));
                if (!std::equal(l.begin() + static_cast<long>(from), l.end(), x.begin() + static_cast<long>(from))
                    || !std::equal(r.begin() + static_cast<long>(from), r.end(), x2.begin() + static_cast<long>(from))) fades.add(tag);

                // Mix 10 cannot lift anything by 1.5 dB: the guard has nothing to do
                Buf a(static_cast<size_t>(n)), b;
                juce::Random rnd(3);
                for (auto& v : a) v = rnd.nextFloat() * 0.6f - 0.3f;
                b = a;
                Buf a2 = a, b2 = a;
                Flanger core;
                core.prepare(sr);
                FlangerStage st;
                st.prepare(sr);
                const Params p = make(0.3f, 60, 40, 10);
                run(core, [&](int) { return p; }, a, channels > 1 ? &a2 : nullptr, block);
                run(st, [&](int) { return p; }, b, channels > 1 ? &b2 : nullptr, block);
                if (a != b || a2 != b2) differs.add(tag);
            }
    check(touched.isEmpty(), "O1 off: the buffer is untouched, bit for bit", touched.joinIntoString(" "));
    check(fades.isEmpty(), "O2 switched off: the buffer is untouched again 0.4 s later, bit for bit", fades.joinIntoString(" "));
    check(differs.isEmpty(), "O3 where the guard rests the stage is the core, bit for bit", differs.joinIntoString(" "));
}

void blocks() {
    juce::StringArray wrong, mono, broken;
    for (double sr : kRates) {
        const int n = static_cast<int>(1.5 * sr);
        const Buf x = notes(n, sr);
        const Automation a = [&](int s) { // off and on again, with the guard at work
            Params p = make(0.3f, 100, 100, 100);
            p.on = s < n / 3 || s >= n / 2;
            return p;
        };
        auto render = [&](int block, bool stereo, Buf& l, Buf& r) {
            l = r = x;
            FlangerStage st;
            st.prepare(sr);
            // the same events for every block size
            const int cut[] = {0, n / 3, n / 2, n};
            for (int k = 0; k < 3; ++k) {
                Buf pl(l.begin() + cut[k], l.begin() + cut[k + 1]), pr(r.begin() + cut[k], r.begin() + cut[k + 1]);
                run(st, [&](int s) { return a(s + cut[k]); }, pl, stereo ? &pr : nullptr, block);
                std::copy(pl.begin(), pl.end(), l.begin() + cut[k]);
                std::copy(pr.begin(), pr.end(), r.begin() + cut[k]);
            }
        };
        Buf l, r;
        render(512, true, l, r);
        for (float v : l) if (!std::isfinite(v)) { broken.add(juce::String(sr)); break; }
        for (int block : {1, 64, 4096, 0}) {
            Buf l2, r2;
            render(block, true, l2, r2);
            if (l2 != l || r2 != r) wrong.add(juce::String(sr) + "/" + juce::String(block));
        }
        Buf lm, rm;
        render(512, false, lm, rm);
        if (lm != l || rm != x) mono.add(juce::String(sr));
    }
    check(wrong.isEmpty() && broken.isEmpty(), "B1 blocks 1, 64, 512, 4096 and uneven give the same output, bit for bit", wrong.joinIntoString(" "));
    check(mono.isEmpty(), "B2 mono is the left channel of stereo", mono.joinIntoString(" "));
}

void guard() {
    double worst = -99, core = -99;
    juce::String at;
    for (double sr : kRates)
        for (float fb : {0.0f, 40.0f, 100.0f})
            for (float depth : {0.0f, 100.0f})
                for (double hz : {82.41, 164.81, 333.33, 666.67, 1333.33}) {
                    const Buf x = sine(static_cast<int>(3 * sr), sr, hz);
                    Buf a = x, a2 = x, b = x, b2 = x;
                    const Params p = make(depth > 0 ? 0.3f : 0.05f, depth, fb, 100);
                    Flanger c;
                    c.prepare(sr);
                    run(c, [&](int) { return p; }, a, &a2, 512);
                    FlangerStage st;
                    st.prepare(sr);
                    run(st, [&](int) { return p; }, b, &b2, 512);
                    const int from = static_cast<int>(0.3 * sr);
                    core = std::max({core, windowGain(x, a, sr, from), windowGain(x, a2, sr, from)});
                    const double g = std::max(windowGain(x, b, sr, from), windowGain(x, b2, sr, from));
                    if (g > worst) { worst = g; at = juce::String(sr) + " Hz, note " + juce::String(hz) + ", Feedback " + juce::String(fb) + ", Depth " + juce::String(depth); }
                }
    check(worst <= 3.5, "G1 a held note is at most 3.5 dB louder", juce::String(worst, 2) + " dB (" + at + "), core alone " + juce::String(core, 2));

    double third = -200;
    for (double sr : kRates)
        for (double hz : {600.0, 660.0, 700.0, 1330.0}) { // Depth 0: resonances at 666.7 and 1333.3 Hz
            Buf y = sine(static_cast<int>(2 * sr), sr, hz);
            FlangerStage st;
            st.prepare(sr);
            run(st, [](int) { return make(0.3f, 0, 100, 100); }, y, nullptr, 512);
            auto level = [&](double f) { // one second is a whole number of periods
                double a = 0, b = 0;
                for (int i = 0; i < static_cast<int>(sr); ++i) {
                    const double w = 2 * std::numbers::pi * f * i / sr;
                    a += y[static_cast<size_t>(i + static_cast<int>(sr))] * std::cos(w);
                    b += y[static_cast<size_t>(i + static_cast<int>(sr))] * std::sin(w);
                }
                return std::hypot(a, b);
            };
            third = std::max(third, 20 * std::log10(level(3 * hz) / level(hz)));
        }
    check(third <= -50, "G2 third harmonic of a note the guard holds", juce::String(third, 1) + " dB");
}

void recording(const juce::File& file) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    check(reader != nullptr, "R0 recording read", file.getFileName());
    if (reader == nullptr) return;
    juce::AudioBuffer<float> in(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
    reader->read(&in, 0, in.getNumSamples(), 0, true, true);
    const Buf x(in.getReadPointer(0), in.getReadPointer(0) + in.getNumSamples());
    for (const auto& p : {make(0.3f, 60, 40, 70), make(0.3f, 0, 100, 100), make(0.05f, 60, 100, 100), make(0.05f, 100, 100, 100)}) {
        Buf a = x, a2 = x, b = x, b2 = x;
        Flanger c;
        c.prepare(reader->sampleRate);
        run(c, [&](int) { return p; }, a, &a2, 512);
        FlangerStage st;
        st.prepare(reader->sampleRate);
        run(st, [&](int) { return p; }, b, &b2, 512);
        const double core = std::max(windowGain(x, a, reader->sampleRate), windowGain(x, a2, reader->sampleRate));
        const double g = std::max(windowGain(x, b, reader->sampleRate), windowGain(x, b2, reader->sampleRate));
        check(g <= 3.5, "R1 loudest 100 ms window, Rate " + juce::String(p.rateHz) + " Depth " + juce::String(p.depth) + " Feedback " + juce::String(p.feedback),
              juce::String(g, 2) + " dB, core alone " + juce::String(core, 2));
    }
}

void clicks() {
    struct Case { const char* name; Params a, b; };
    Params on = make(0.3f, 60, 100, 100), off = on;
    off.on = false;
    auto with = [&](auto change) { Params p = on; change(p); return p; };
    const Case cases[] = {{"on and off", on, off}, {"Feedback 0 and 100", with([](Params& p) { p.feedback = 0; }), on},
                          {"Mix 0 and 100", with([](Params& p) { p.mix = 0; }), on}, {"Depth 0 and 100", with([](Params& p) { p.depth = 0; }), with([](Params& p) { p.depth = 100; })},
                          {"Rate 0.05 and 5", with([](Params& p) { p.rateHz = 0.05f; }), with([](Params& p) { p.rateHz = 5; })}};
    const double sr = 48000;
    for (const auto& c : cases) {
        double worst = 0;
        for (double hz : {82.41, 196.0, 659.26})
            for (int phase = 0; phase < 6; ++phase) {
                const int n = 48000 * 6, a = 96000 + 1777 * phase, b = a + 96000;
                const Buf x = sine(n, sr, hz);
                auto render = [&](const Automation& f) {
                    Buf l = x, r = x;
                    FlangerStage st;
                    st.prepare(sr);
                    for (int s = 0; s < n;) {
                        int m = std::min(64, n - s);
                        for (int e : {a, b}) if (e > s && e < s + m) m = e - s;
                        st.process(l.data() + s, r.data() + s, m, f(s));
                        s += m;
                    }
                    return l;
                };
                const Buf y = render([&](int s) { return s >= a && s < b ? c.b : c.a; });
                // the steady state over a full turn of the LFO at 0.3 Hz
                const double steady = std::max(maxStep(render([&](int) { return c.a; }), 48000, n), maxStep(render([&](int) { return c.b; }), 48000, n));
                worst = std::max(worst, maxStep(y, a, n) / steady);
            }
        check(worst <= 1.25, juce::String("S1 no click: ") + c.name, juce::String(worst, 3) + " x steady");
    }
}

void lifecycle() {
    const double sr = 48000;
    juce::StringArray left;
    for (const bool hard : {true, false}) {
        FlangerStage st;
        st.prepare(sr);
        Buf l = notes(48000, sr), r = l;
        const Params p = make(0.3f, 60, 100, 100);
        run(st, [&](int) { return p; }, l, &r, 512);
        g_armed = true;
        hard ? st.reset() : st.forget();
        g_armed = false;
        Buf z(48000, 0.0f), z2 = z;
        run(st, [&](int) { return p; }, z, &z2, 512);
        if (z != Buf(48000, 0.0f) || z2 != z) left.add(hard ? "reset" : "forget");
    }
    check(left.isEmpty(), "L1 nothing old after reset() and forget()", left.joinIntoString(" "));

    { // forget(): the next sound fades in from the dry one; reset(): full level at once
        const Params p = make(0.3f, 60, 40, 100);
        Buf x = sine(4800, sr, 659.26), a = x, b = x;
        FlangerStage f, g;
        f.prepare(sr);
        g.prepare(sr);
        f.forget();
        run(f, [&](int) { return p; }, a, nullptr, 64);
        run(g, [&](int) { return p; }, b, nullptr, 64);
        check(std::equal(a.begin(), a.begin() + 700, x.begin()) && a != x && !std::equal(b.begin(), b.begin() + 700, x.begin()),
              "L2 forget() fades in from the dry sound, reset() starts at full level");
    }
    Buf impulse(48000, 0.0f);
    impulse[1000] = 1.0f;
    FlangerStage st;
    st.prepare(sr);
    run(st, [](int) { return make(0.3f, 60, 0, 50); }, impulse, nullptr, 512);
    int first = 0;
    while (first < 48000 && impulse[static_cast<size_t>(first)] == 0.0f) ++first;
    check(first == 1000 && FlangerStage::latencySamples() == 0, "L3 latency 0, measured with an impulse", juce::String(first - 1000));

    Buf bad = sine(48000, sr, 110);
    bad[5000] = std::numeric_limits<float>::quiet_NaN();
    bad[6000] = std::numeric_limits<float>::infinity();
    FlangerStage s2;
    s2.prepare(sr);
    run(s2, [](int) { return make(0.3f, 60, 100, 100); }, bad, nullptr, 512);
    check(std::all_of(bad.begin(), bad.end(), [](float v) { return std::isfinite(v); }), "L4 NaN and Inf do not get through");
    check(g_allocs.load() == 0, "L5 no operator new in process(), reset(), forget()", juce::String(g_allocs.load()));
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    parameters();
    offAndCore();
    blocks();
    guard();
    clicks();
    lifecycle();
    if (argc > 1) recording(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    std::cout << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
