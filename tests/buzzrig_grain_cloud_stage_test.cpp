// buzzrig_grain_cloud_stage_test - 25-cloud: the granular cloud as BuzzRig will run it (GrainCloudStage), its parameters and its
// card, without the processor. The core has its own test, buzzrig_grain_cloud_test.
//   buzzrig_grain_cloud_stage_test                 checks, exit code 1 on failure
//   buzzrig_grain_cloud_stage_test --card FILE.png also writes a picture of the card (off and on)
//   buzzrig_grain_cloud_stage_test --wav IN OUT DENSITY SIZE SPREAD MIX level|linear   renders a file
//   buzzrig_grain_cloud_stage_test --bench         CPU load
//
// Acceptance limits, fixed before the first run:
//   * off, Mix 0 and the time after the off fade: the input bit for bit; Mix 100: the core bit for bit;
//   * blocks 1 / 64 / 512 / 4096 / uneven at 44.1 / 48 / 96 kHz, mono and stereo: bit-identical;
//   * latency 0; exact zeros after tailSeconds(); nothing old after reset() and after off and on;
//   * switching and turning on a held note: largest step <= 1.25 x the larger steady one; on a constant 0.5: <= 0.02;
//   * loudness: at the defaults noise, a riff of plucked notes and chords change by <= 0.5 dB, at any Mix by <= 1.5 dB (the core
//     itself is up to 1 dB below its input); no setting is more than 3.5 dB above the input (+3 dB is what two equal signals give);
//   * no allocation in process() and reset().

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "buzzrig/dsp/GrainCloudStage.h"
#include "buzzrig/ui/GrainCloudCard.h"
#include "card/modules/GrainCloudDesc.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <new>
#include <random>
#include <vector>

using buzzrig::EffectCard;
using buzzrig::GrainCloud;
using buzzrig::GrainCloudStage;
namespace param = buzzrig::param;
using P = GrainCloudStage::Params;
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
constexpr double kTwoPi = 6.283185307179586;
constexpr double kRates[] = {44100.0, 48000.0, 96000.0};
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}

P knobs(float density = 20, float size = 120, float spread = 50, float mix = 35) { return {true, density, size, spread, mix, 1}; }
P off(P p) { p.on = false; return p; }

Buf noise(int n, unsigned seed) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-0.3f, 0.3f);
    Buf v(static_cast<size_t>(n));
    for (auto& x : v) x = d(r);
    return v;
}
Buf held(int n, double sr, double hz = 659.26) {
    Buf v(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) v[static_cast<size_t>(i)] = static_cast<float>(0.2 * std::sin(kTwoPi * hz * i / sr));
    return v;
}
// Plucked notes, or chords of three, four a second, another pitch each time.
Buf riff(int n, double sr, bool chords) {
    static constexpr double roots[] = {82.41, 98.0, 110.0, 73.42, 123.47, 87.31, 65.41, 146.83};
    Buf v(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t0 = i / sr, t = std::fmod(t0, 0.25);
        const double f = roots[static_cast<int>(t0 * 4.0) % 8];
        double s = 0.0;
        for (double ratio : {1.0, 1.498, 2.0}) {
            for (int k = 1; k <= 6; ++k) s += std::sin(kTwoPi * f * ratio * k * t + k) / k;
            if (!chords) break;
        }
        v[static_cast<size_t>(i)] = static_cast<float>(0.1 * std::min(1.0, t * 500.0) * std::exp(-t * 6.0) * s);
    }
    return v;
}
template <class Stage>
void run(Stage& s, Buf& l, Buf* r, int block, const std::function<P(int)>& at, const std::vector<int>& events = {}) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    const int total = static_cast<int>(l.size());
    for (int pos = 0, k = 0; pos < total; ++k) {
        int n = std::min(total - pos, block > 0 ? block : kUneven[k % 7]);
        for (int e : events) if (e > pos && e < pos + n) n = e - pos;
        s.process(l.data() + pos, r != nullptr ? r->data() + pos : nullptr, n, at(pos));
        pos += n;
    }
}
template <class Stage = GrainCloudStage>
void render(double sr, const P& p, Buf& l, Buf* r = nullptr, int block = 512) {
    Stage s;
    s.prepare(sr);
    run(s, l, r, block, [&](int) { return p; });
}
double peak(const Buf& v, size_t from = 0) {
    double m = 0;
    for (size_t i = from; i < v.size(); ++i) m = std::max(m, std::abs(static_cast<double>(v[i])));
    return m;
}
double maxStep(const Buf& v, size_t from, size_t to) {
    double m = 0;
    for (size_t i = std::max<size_t>(1, from); i < std::min(to, v.size()); ++i) m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 1]));
    return m;
}
double energy(const Buf& v, size_t from) {
    double e = 0;
    for (size_t i = from; i < v.size(); ++i) e += static_cast<double>(v[i]) * v[i];
    return e;
}
double db(double power) { return 10.0 * std::log10(power + 1e-30); }

int renderFile(char** a) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    std::unique_ptr<juce::AudioFormatReader> in(formats.createReaderFor(cwd.getChildFile(a[0])));
    if (in == nullptr) { std::cerr << "cannot read " << a[0] << "\n"; return 1; }
    juce::AudioBuffer<float> b(static_cast<int>(in->numChannels), static_cast<int>(in->lengthInSamples));
    in->read(&b, 0, b.getNumSamples(), 0, true, true);
    const P p = knobs(juce::String(a[2]).getFloatValue(), juce::String(a[3]).getFloatValue(), juce::String(a[4]).getFloatValue(), juce::String(a[5]).getFloatValue());
    auto go = [&](auto& stage) {
        stage.prepare(in->sampleRate);
        for (int pos = 0; pos < b.getNumSamples(); pos += 512)
            stage.process(b.getWritePointer(0, pos), b.getNumChannels() > 1 ? b.getWritePointer(1, pos) : nullptr, std::min(512, b.getNumSamples() - pos), p);
    };
    GrainCloudStage level;
    GrainCloud linear;
    if (juce::String(a[6]) == "linear") go(linear); else go(level);
    const auto file = cwd.getChildFile(a[1]);
    file.deleteFile();
    juce::WavAudioFormat wav;
    auto stream = file.createOutputStream();
    if (stream == nullptr) { std::cerr << "cannot write " << a[1] << "\n"; return 1; }
    std::unique_ptr<juce::AudioFormatWriter> out(wav.createWriterFor(stream.get(), in->sampleRate, in->numChannels, 32, {}, 0));
    if (out == nullptr) return 1;
    stream.release();
    return out->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()) ? 0 : 1;
}

void bench() {
    const Buf in = noise(48000 * 20, 3);
    for (const auto& [name, p] : {std::pair{"off", off(knobs())}, std::pair{"default 20/120/50/35", knobs()}, std::pair{"densest 80/300/100/100", knobs(80, 300, 100, 100)}}) {
        double best = 1e9;
        for (int pass = 0; pass < 5; ++pass) {
            Buf l = in, r = in;
            GrainCloudStage s;
            s.prepare(48000.0);
            const auto start = std::chrono::steady_clock::now();
            run(s, l, &r, 64, [&, q = p](int) { return q; });
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        }
        std::cout << name << ": " << juce::String(100.0 * best / 20.0, 3) << " % of one core (48 kHz stereo, block 64, best of 5)\n";
    }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc == 9 && juce::String(argv[1]) == "--wav") return renderFile(argv + 2);
    if (argc == 2 && juce::String(argv[1]) == "--bench") { bench(); return 0; }

    { // ---------------- parameters
        const auto desc = buzzrig::card::grainCloudModuleDesc();
        const auto options = buzzrig::card::grainCloudRegisterOptions(param::kCloudPrefix, 16);
        buzzrig::card::ParamList list;
        std::string error;
        const bool ok = buzzrig::card::appendModuleParams(list, desc, options, error);
        const char* ids[] = {param::kCloudOn, param::kCloudDensity, param::kCloudSize, param::kCloudSpread, param::kCloudMix};
        const float lo[] = {0, 1, 20, 0, 0}, hi[] = {1, 80, 300, 100, 100}, def[] = {0, 20, 120, 50, 35};
        juce::StringArray wrong;
        for (size_t i = 0; i < 5 && i < list.size(); ++i) {
            const auto& q = *list[i];
            const auto range = q.getNormalisableRange();
            if (q.paramID != ids[i] || range.start != lo[i] || range.end != hi[i] || !q.getName(99).startsWith("CLOUD ")
                || std::abs(q.convertFrom0to1(q.getDefaultValue()) - def[i]) > 1e-3f)
                wrong.add(q.paramID);
        }
        check(ok && list.size() == 5 && wrong.isEmpty(), "P1 five parameters cloud_*, off by default, ranges and defaults", wrong.joinIntoString(" ") + juce::String(error));
        const auto raw = [&](const char* id) {
            for (auto& q : list) if (q->paramID == id) return q->convertFrom0to1(q->getDefaultValue());
            return -1.0f;
        };
        const P p = GrainCloudStage::read(raw), core;
        check(!p.on && p.density == core.density && p.sizeMs == core.sizeMs && p.spread == core.spread && p.mix == core.mix && p.seed == 1,
              "P2 the default knobs reach the core as its own defaults, seed 1", juce::String(p.density, 6));
        auto* density = dynamic_cast<juce::RangedAudioParameter*>(list[1].get());
        check(std::abs(density->convertFrom0to1(0.5f) - 8.9f) < 0.2f, "P3 DENSITY: the centre of the knob is about 9 per second", juce::String(density->convertFrom0to1(0.5f), 2));
    }

    { // ---------------- what must stay the input or the core
        juce::StringArray wrong;
        for (double sr : kRates)
            for (bool stereo : {false, true}) {
                const int n = static_cast<int>(sr);
                Buf in = noise(n, 1), inR = noise(n, 2);
                in[5] = -0.0f; in[7] = 1.0e-42f;
                auto test = [&](const char* name, const P& p, const P& reference, bool bare) {
                    Buf l = in, r = inR, a = in, b = inR;
                    render(sr, p, l, stereo ? &r : nullptr);
                    if (!bare) render<GrainCloud>(sr, reference, a, stereo ? &b : nullptr);
                    if (std::memcmp(l.data(), a.data(), l.size() * 4) != 0 || r != b) wrong.add(juce::String(name) + " " + juce::String(sr));
                };
                test("off", off(knobs(80, 300, 100, 100)), {}, true);
                test("Mix 0", knobs(80, 300, 100, 0), {}, true);
                test("Mix 100", knobs(20, 120, 50, 100), knobs(20, 120, 50, 100), false);
                GrainCloudStage s;
                s.prepare(sr);
                Buf l = in, r = inR;
                s.process(l.data(), stereo ? r.data() : nullptr, n / 2, knobs());
                s.process(l.data() + n / 2, stereo ? r.data() + n / 2 : nullptr, n - n / 2, off(knobs()));
                const size_t done = static_cast<size_t>(n / 2 + 0.015 * sr + 2);
                if (std::memcmp(l.data() + done, in.data() + done, (l.size() - done) * 4) != 0 || s.running()) wrong.add("after the fade " + juce::String(sr));
            }
        check(wrong.isEmpty(), "T1 off, Mix 0, after the off fade = the input; Mix 100 = the core, bit for bit", wrong.joinIntoString("; "));

        Buf in = noise(96000, 4), l = in, core = in;
        render(48000.0, knobs(), l);
        render<GrainCloud>(48000.0, knobs(), core);
        double worst = 0;
        for (size_t i = 0; i < l.size(); ++i) worst = std::max(worst, std::abs(l[i] - core[i] * GrainCloudStage::levelGain(0.35)));
        check(worst < 1e-7, "T2 Mix 35 = the core times one constant: the balance of dry and cloud is not changed", juce::String(worst, 10));
    }

    { // ---------------- blocks, rates, channels
        juce::StringArray wrong;
        for (double sr : kRates)
            for (bool stereo : {false, true}) {
                const int n = static_cast<int>(sr * 2.0);
                const std::vector<int> ev{n / 6, n / 3, n / 2, n * 2 / 3, n * 5 / 6};
                const auto at = [&](int s) {
                    return s < ev[0] ? knobs() : s < ev[1] ? knobs(80, 300, 100, 90) : s < ev[2] ? off(knobs())
                         : s < ev[3] ? knobs(3, 40, 0, 50) : s < ev[4] ? knobs(40, 60, 3, 0) : knobs(10, 200, 100, 65);
                };
                Buf refL, refR;
                for (int block : {1, 64, 512, 4096, 0}) {
                    Buf l = noise(n, 11), r = noise(n, 12);
                    GrainCloudStage s;
                    s.prepare(sr);
                    run(s, l, stereo ? &r : nullptr, block, at, ev);
                    if (block == 1) { refL = l; refR = r; }
                    else if (l != refL || r != refR) wrong.add(juce::String(sr) + "/" + juce::String(block));
                }
            }
        check(wrong.isEmpty(), "T3 blocks 1 / 64 / 512 / 4096 / uneven at three rates, mono and stereo: the same samples", wrong.joinIntoString("; "));
    }

    { // ---------------- latency, tail, old sound
        juce::StringArray wrong;
        for (double sr : kRates) {
            const int n = static_cast<int>(4 * sr), at = static_cast<int>(sr);
            Buf l(static_cast<size_t>(n), 0.0f);
            l[static_cast<size_t>(at)] = 0.5f;
            render(sr, knobs(80, 300, 100, 50), l);
            size_t first = 0, last = 0;
            for (size_t i = 0; i < l.size(); ++i) if (l[i] != 0.0f) { if (first == 0) first = i; last = i; }
            if (first != static_cast<size_t>(at) || (static_cast<double>(last) - at) / sr > GrainCloudStage::tailSeconds()) wrong.add("impulse " + juce::String(sr));

            GrainCloudStage used, fresh;
            used.prepare(sr);
            fresh.prepare(sr);
            Buf loud = noise(n, 5), quiet(static_cast<size_t>(n), 0.0f);
            run(used, loud, nullptr, 512, [](int) { return knobs(80, 300, 100, 100); });
            used.reset();
            run(used, quiet, nullptr, 512, [](int) { return knobs(80, 300, 100, 100); });
            if (peak(quiet) != 0.0) wrong.add("old sound after reset " + juce::String(sr));
            used.reset();
            Buf a = noise(n, 6), b = a;
            run(used, a, nullptr, 512, [](int) { return knobs(); });
            run(fresh, b, nullptr, 512, [](int) { return knobs(); });
            if (a != b) wrong.add("reset is not a new instance " + juce::String(sr));
            Buf stop(4096, 0.0f), again(static_cast<size_t>(n), 0.0f);
            run(used, stop, nullptr, 512, [](int) { return off(knobs()); });
            run(used, again, nullptr, 512, [](int) { return knobs(80, 300, 100, 100); });
            if (peak(again) != 0.0) wrong.add("old sound after off and on " + juce::String(sr));
        }
        check(wrong.isEmpty() && GrainCloudStage::latencySamples() == 0, "T4 latency 0, silent after tailSeconds(), nothing old after reset() and off / on", wrong.joinIntoString("; "));
    }

    { // ---------------- no clicks
        const struct { const char* name; P a, b; } moves[] = {
            {"on / off", knobs(), off(knobs())}, {"on / off at Mix 100", knobs(20, 120, 50, 100), off(knobs(20, 120, 50, 100))},
            {"Mix 0 / 100", knobs(20, 120, 50, 0), knobs(20, 120, 50, 100)}, {"Mix 50 / 100", knobs(20, 120, 50, 50), knobs(20, 120, 50, 100)},
            {"Density", knobs(1), knobs(80)}, {"Size", knobs(20, 20), knobs(20, 300)}, {"Spread", knobs(20, 120, 0), knobs(20, 120, 100)}};
        for (const auto& m : moves) {
            double tone = 0, constant = 0;
            for (int phase = 0; phase < 12; ++phase)
                for (bool dc : {false, true}) {
                    const int t1 = 96000 + 53 * phase, t2 = t1 + 96000, t3 = t2 + 24000, t4 = t3 + 320, n = t4 + 48000; // the last: back in the middle of a fade
                    Buf l = dc ? Buf(static_cast<size_t>(n), 0.5f) : held(n, 48000.0);
                    GrainCloudStage s;
                    s.prepare(48000.0);
                    run(s, l, nullptr, 64, [&](int i) { return i < t1 || (i >= t2 && i < t3) || i >= t4 ? m.a : m.b; }, {t1, t2, t3, t4});
                    const auto u = [](int i) { return static_cast<size_t>(i); };
                    const double worst = maxStep(l, u(t1), l.size());
                    if (dc) constant = std::max(constant, worst);
                    else tone = std::max(tone, worst / std::max(maxStep(l, u(t1 - 72000), u(t1)), maxStep(l, u(t2 - 72000), u(t2))));
                }
            check(tone <= 1.25 && constant <= 0.02, juce::String("T5 no click: ") + m.name, juce::String(tone, 3) + " x steady, " + juce::String(constant, 4) + " on a constant");
        }
    }

    { // ---------------- loudness
        const int n = 48000 * 30;
        const struct { const char* name; Buf in; } signals[] = {{"noise", noise(n, 21)}, {"notes", riff(n, 48000.0, false)}, {"chords", riff(n, 48000.0, true)}};
        juce::StringArray atDefault, linear, anyMix;
        double worstDefault = 0, worstMix = 0, highest = -100;
        for (const auto& s : signals) {
            for (float mix : {10.0f, 20.0f, 35.0f, 50.0f, 65.0f, 80.0f, 100.0f}) {
                Buf l = s.in, r = s.in;
                render(48000.0, knobs(20, 120, 50, mix), l, &r);
                const double d = db((energy(l, 96000) + energy(r, 96000)) / (2.0 * energy(s.in, 96000)));
                worstMix = std::max(worstMix, std::abs(d));
                anyMix.add(juce::String(mix, 0) + "%: " + juce::String(d, 2));
                if (mix == 35.0f) {
                    worstDefault = std::max(worstDefault, std::abs(d));
                    atDefault.add(juce::String(s.name) + " " + juce::String(d, 2));
                    Buf cl = s.in, cr = s.in;
                    render<GrainCloud>(48000.0, knobs(), cl, &cr);
                    linear.add(juce::String(s.name) + " " + juce::String(db((energy(cl, 96000) + energy(cr, 96000)) / (2.0 * energy(s.in, 96000))), 2));
                }
            }
            for (float density : {1.0f, 20.0f, 80.0f})
                for (float size : {20.0f, 120.0f, 300.0f})
                    for (float spread : {0.0f, 1.0f, 50.0f, 100.0f})
                        for (float mix : {35.0f, 50.0f, 100.0f}) {
                            Buf l(s.in.begin(), s.in.begin() + 480000);
                            const double before = energy(l, 48000);
                            render(48000.0, knobs(density, size, spread, mix), l);
                            highest = std::max(highest, db(energy(l, 48000) / before));
                        }
        }
        Buf l = held(480000, 48000.0, 100.0); // every copy of Spread 0 at 20 ms is in phase with it: the worst case
        const double before = energy(l, 48000);
        render(48000.0, knobs(20, 120, 0, 50), l);
        const double inPhase = db(energy(l, 48000) / before);
        check(worstDefault <= 0.5, "L1 switching on at the defaults does not change the level", "dB: " + atDefault.joinIntoString(", ") + "; linear Mix of the core: " + linear.joinIntoString(", "));
        check(worstMix <= 1.5, "L2 nor does any Mix", "noise, notes, chords: " + anyMix.joinIntoString(" "));
        check(std::max(highest, inPhase) <= 3.5, "L3 the loudest setting", juce::String(highest, 2) + " dB, a tone in phase with its copies " + juce::String(inPhase, 2));
    }

    { // ---------------- memory, absurd input
        GrainCloudStage s;
        s.prepare(48000.0);
        Buf l = noise(96000, 9), r = l;
        for (size_t i = 0; i < l.size(); i += 997) l[i] = i % 2 ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
        std::mt19937 random(5);
        g_allocs = 0;
        g_armed = true;
        for (int pos = 0; pos + 700 < 96000; pos += 333) {
            P p = knobs(static_cast<float>(random() % 100), static_cast<float>(random() % 400), static_cast<float>(random() % 120), static_cast<float>(random() % 120));
            if (random() % 9 == 0) p.on = false;
            if (random() % 9 == 0) p.mix = std::numeric_limits<float>::quiet_NaN();
            if (random() % 40 == 0) s.reset();
            s.process(l.data() + pos, r.data() + pos, 333, p);
        }
        g_armed = false;
        check(g_allocs.load() == 0, "R1 no allocation in process() and reset()", juce::String(g_allocs.load()));
        Buf clean = noise(96000, 9);
        run(s, clean, nullptr, 512, [](int) { return knobs(80, 300, 100, 50); });
        bool finite = true;
        for (float x : clean) finite = finite && std::isfinite(x);
        check(finite, "R2 finite after NaN and infinity in the signal and the knobs");
    }

    { // ---------------- card
        EffectCard card(buzzrig::grainCloudCardSpec());
        card.setBox({12, 12, 352, 480});
        const auto desc = buzzrig::card::grainCloudModuleDesc();
        juce::StringArray wrong;
        if (card.spec().controls.size() != desc.params.size() + 1) wrong.add("number of controls");
        for (const auto& p : desc.params) {
            auto* c = card.control(p.id);
            if (c == nullptr) { wrong.add(p.id); continue; }
            if (auto* k = dynamic_cast<juce::Slider*>(c)) {
                if (k->getMinimum() != p.min || k->getMaximum() != p.max || std::abs(k->getValue() - p.def) > 1e-9) wrong.add(juce::String(p.id) + " range");
                if (std::min(k->getWidth(), k->getHeight() - k->getTextBoxHeight()) < 44) wrong.add(juce::String(p.id) + " under 44 px");
            } else if (dynamic_cast<juce::Button*>(c) == nullptr) wrong.add(juce::String(p.id) + " kind");
        }
        const auto& all = card.spec().controls;
        for (size_t i = 0; i < all.size(); ++i) {
            if (!juce::Rectangle<int>(0, 0, 352, 480 - EffectCard::kPlateZone + 2).contains(all[i].bounds)) wrong.add(all[i].id + " outside");
            for (size_t k = 0; k < i; ++k)
                if (all[i].bounds.withTrimmedTop(all[i].kind == EffectCard::Kind::Button ? 0 : -16).intersects(all[k].bounds)) wrong.add(all[i].id + " on " + all[k].id);
        }
        auto* view = dynamic_cast<buzzrig::GrainCloudView*>(card.control("view"));
        if (view == nullptr || view->overlapText() != "2.4 GRAINS AT ONCE" || view->reachText() != "UP TO 510 ms BACK") wrong.add("view");
        check(wrong.isEmpty(), "C1 the card: a control for each parameter, knobs of 44 px, nothing overlaps", wrong.joinIntoString("; "));

        if (argc == 3 && juce::String(argv[1]) == "--card" && view != nullptr) {
            buzzrig::BuzzRigLookAndFeel look;
            card.setLookAndFeel(&look);
            card.setSize(376, 504);
            juce::Image picture(juce::Image::ARGB, 376 * 4, 504 * 2, true);
            {
                juce::Graphics g(picture);
                g.fillAll(buzzrig::tokens::surface::bgBase);
                card.setState(EffectCard::State::Off);
                g.drawImageAt(card.createComponentSnapshot(card.getLocalBounds(), true, 2.0f), 0, 0);
                card.setState(EffectCard::State::Working);
                dynamic_cast<juce::Button*>(card.control("on"))->setToggleState(true, juce::dontSendNotification);
                view->setCloud(20, 120, 50, true);
                g.drawImageAt(card.createComponentSnapshot(card.getLocalBounds(), true, 2.0f), 376 * 2, 0);
            }
            const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
            file.deleteFile();
            juce::FileOutputStream out(file);
            juce::PNGImageFormat().writeImageToStream(picture, out);
            card.setLookAndFeel(nullptr);
        }
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
