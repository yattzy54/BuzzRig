// buzzrig_air_connect_test — v3 card 25-air: the AirBlock core inside the real BuzzRigProcessor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * NoiseGate: the optional gain output does not change a bit of the sound, and input * gain = output exactly;
//   * AIR up but PITCH off (either switch): bit-identical to a rig without AIR; latency never changes;
//   * on: output = the core mixed into the output of the same rig without AIR, bit for bit, fed with the signal after Transpose and
//     the gains of the running gate (Studio or regular), aligned to the PDC: WOW, OCT, HQ, the drive pedals, mono, stereo, any block;
//   * behind the whole default rig (Amp, EQ, Cab): the same within 1e-6, so nothing after Transpose touches it;
//   * AIR 0 <-> 100, section switch, tuner mute on a held note: largest step <= 1.5 x the larger steady one; nothing old after a pause;
//   * no operator new in processBlock.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/KeyGate.h"
#include "buzzrig/dsp/AirBlock.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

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
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}




double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
float peak(const std::vector<float>& v, size_t from = 0) {
    float p = 0.0f;
    for (size_t i = from; i < v.size(); ++i) p = std::max(p, std::abs(v[i]));
    return p;
}

using Setup = std::function<void(BuzzRigProcessor&)>;
struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> in[2], out[2];
    std::vector<int> sizes;
    bool held = false, silent = false;

    Rig(const Setup& setup, double rate = 48000.0, int block = 512, bool mono = false, bool bare = true) : sr(rate) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        set(p, P::kDoublerOn, 0.0f);
        if (bare)
            for (auto* id : {P::kPreFxSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn}) set(p, id, 0.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        if (setup) setup(p);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    float sample(long long i, int c) const {
        if (silent) return 0.0f;
        if (held) return static_cast<float>(0.2 * std::sin(2.0 * 3.141592653589793 * 82.41 * static_cast<double>(i) / sr));
        const long long at = i % static_cast<long long>(0.5 * sr); // two notes a second, each closes the gates used here
        const double t = static_cast<double>(at) / sr, w = 2.0 * 3.141592653589793 * (c ? 110.0 : 82.41);
        return static_cast<float>(0.2 * std::min(1.0, t * 500.0) * std::exp(-t * 16.0) * (std::sin(w * t) + 0.4 * std::sin(2.0 * w * t) + 0.3 * std::sin(5.0 * w * t)));
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i) {
                buf.setSample(c, i, sample(pos + i, c));
                in[c].push_back(buf.getSample(c, i));
            }
        sizes.push_back(n);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
    }
    void render(int total, int block) { // block 0: uneven lengths, some longer than prepared
        static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
        for (int done = 0, k = 0; done < total; ++k) {
            const int n = std::min(block > 0 ? block : kUneven[k % 7], total - done);
            run(n);
            done += n;
        }
    }
};
bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }

// Gains of the running gate for the input of `r`, from the gate class itself.
std::vector<float> gateGains(Rig& r, bool studio) {
    const size_t n = r.in[0].size();
    std::vector<float> g(n, 1.0f);
    const auto& l = r.in[0];
    const auto& rr = r.in[1].empty() ? l : r.in[1];
    if (studio) {
        buzzrig::KeyGate gate;
        gate.prepare(r.sr);
        buzzrig::KeyGate::Parameters kp;
        kp.thresholdDb = get(r.p, P::kKgThresh); kp.releaseMs = get(r.p, P::kKgRelease); kp.holdMs = get(r.p, P::kKgHold);
        kp.rangeDb = get(r.p, P::kKgRange); kp.hpfHz = get(r.p, P::kKgHpf); kp.bypass = false; kp.expander = false;
        gate.reset();
        gate.setParameters(kp);
        for (size_t i = 0; i < n; ++i) g[i] = gate.detect(l[i], rr[i]);
        return g;
    }
    buzzrig::NoiseGate gate;
    gate.prepare(r.sr);
    auto a = l, b = rr;
    size_t at = 0;
    for (int m : r.sizes) {
        float* ch[2] = {a.data() + at, b.data() + at};
        juce::AudioBuffer<float> view(ch, 2, m);
        gate.process(view, get(r.p, P::kGateThresh), g.data() + at);
        at += static_cast<size_t>(m);
    }
    return g;
}
// The core fed with the output of `tap` (the rig up to Transpose) and mixed into the output of `off`.
// The DRIVE chain delays `tap` by its constant latency even when it is off, the block captures before it: take that back.
double coreError(const Rig& on, const Rig& off, const Rig& tap, const std::vector<float>& gains, int pdc, int tapLatency, float level) {
    constexpr int lead = BuzzRigProcessor::kDriveLatency;
    const int transpose = tapLatency - lead;
    std::vector<float> before[2];
    for (int c = 0; c < 2; ++c)
        if (! tap.out[c].empty()) {
            before[c].assign(tap.out[c].begin() + lead, tap.out[c].end());
            before[c].resize(tap.out[c].size(), 0.0f); // the last `lead` samples are unknown, they are not compared
        }
    buzzrig::AirBlock core;
    core.prepare(on.sr, 512);
    core.setParameters({true, level});
    core.reset();
    core.setAlignment(pdc - transpose, transpose);
    const int chans = off.out[1].empty() ? 1 : 2;
    std::vector<float> y[2] = {off.out[0], off.out[1]};
    size_t at = 0;
    for (int m : on.sizes) {
        const float* in[2] = {before[0].data() + at, chans > 1 ? before[1].data() + at : nullptr};
        float* io[2] = {y[0].data() + at, chans > 1 ? y[1].data() + at : nullptr};
        core.capture(in, chans, m, gains.data() + at);
        core.mix(io, chans, m);
        at += static_cast<size_t>(m);
    }
    double worst = 0.0;
    for (int c = 0; c < chans; ++c)
        for (size_t i = 0; i + lead < y[c].size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(y[c][i] - on.out[c][i])));
    return worst;
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameter
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        auto idAt = [&](int i) { auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); return w ? w->paramID : juce::String(); };
        int at = 0;
        while (at < all.size() && idAt(at) != P::kAirMix) ++at;
        const auto r = p.getAPVTS().getParameterRange(P::kAirMix);
        check(at < all.size() && idAt(at - 1) == P::kFlangerMix && all[at]->getVersionHint() == 16, "P1 airMix stands right behind flanger_mix, version hint 16");
        check(get(p, P::kAirMix) == 0.0f && r.start == 0.0f && r.end == 100.0f && r.interval == 1.0f, "P2 0..100 %, step 1, 0 by default");
    }

    { // ---------------- the regular gate: gain output
        for (const float threshold : {-58.0f, -30.0f, -96.0f}) {
            Rig src({});
            src.render(96000, 0);
            buzzrig::NoiseGate a, b;
            a.prepare(48000.0);
            b.prepare(48000.0);
            auto x = src.in[0], y = src.in[0], xr = src.in[1], yr = src.in[1];
            std::vector<float> g(x.size(), -1.0f);
            size_t at = 0;
            bool product = true;
            int block = 0;
            for (int m : src.sizes) {
                float* p1[2] = {x.data() + at, xr.data() + at};
                float* p2[2] = {y.data() + at, yr.data() + at};
                juce::AudioBuffer<float> v1(p1, 2, m), v2(p2, 2, m);
                const float now = ++block % 40 < 30 ? threshold : -96.0f; // switched off and on again
                a.process(v1, now);
                b.process(v2, now, g.data() + at);
                at += static_cast<size_t>(m);
            }
            for (size_t i = 0; i < x.size(); ++i) product = product && y[i] == src.in[0][i] * g[i] && yr[i] == src.in[1][i] * g[i];
            check(x == y && xr == yr && product, "G1 gain output of the regular gate: sound bit-identical, input x gain = output, threshold " + juce::String(threshold));
        }
    }

    // ---------------- place, gates, alignment, formats
    struct Case { const char* name; double sr; int prepared, block; bool mono, studioGate, regularGate; Setup before, after; };
    const Setup none;
    const Setup down = [](BuzzRigProcessor& p) { set(p, P::kTranspose, -4.0f); };
    const Setup hq = [](BuzzRigProcessor& p) { set(p, P::kPitchHq, 1.0f); set(p, P::kTranspose, -3.0f); };
    const Setup pedals = [](BuzzRigProcessor& p) { set(p, P::kWowOn, 1.0f); set(p, P::kWowPedal, 60.0f); set(p, P::kOctOn, 1.0f); };
    const Setup many = [](BuzzRigProcessor& p) {
        for (auto* id : {P::kWowOn, P::kOctOn, P::kPreFxSecOn, P::kFuzzOn, P::kChugAdvEngine, P::kCompOn}) set(p, id, 1.0f);
        set(p, P::kHm2On, 1.0f);
    };
    const Case cases[] = {
        {"48 kHz block 512", 48000, 512, 512, false, false, false, none, none},
        {"48 kHz block 64, regular gate", 48000, 64, 64, false, false, true, none, none},
        {"44.1 kHz uneven, Studio Gate", 44100, 512, 0, false, true, false, none, none},
        {"96 kHz block 4096, regular gate", 96000, 4096, 4096, false, false, true, none, none},
        {"48 kHz uneven mono, Studio Gate", 48000, 256, 0, true, true, false, none, none},
        {"48 kHz block 1, regular gate", 48000, 1, 1, false, false, true, none, none},
        {"-4 st, Studio Gate", 48000, 512, 512, false, true, false, down, none},
        {"-4 st, WOW + OCT, regular gate", 48000, 512, 512, false, false, true, down, pedals},
        {"HQ -3 st, Studio Gate", 48000, 512, 512, false, true, false, hq, none},
        {"HQ -3 st, WOW + OCT, regular gate", 44100, 512, 0, false, false, true, hq, pedals},
        {"WOW + OCT + Comp + Chug Advanced + HM-2, Studio Gate", 48000, 512, 512, false, true, false, down, many},
        {"SUB on too, regular gate", 48000, 512, 512, false, false, true, down, [](BuzzRigProcessor& p) { set(p, P::kSubLevel, 60.0f); }},
        {"SUB on too, Studio Gate, uneven", 44100, 512, 0, false, true, false, none, [](BuzzRigProcessor& p) { set(p, P::kSubLevel, 60.0f); }},
        {"block of 12000 prepared for 512, Studio Gate", 48000, 512, 12000, false, true, false, none, pedals},
    };
    for (const auto& cs : cases) {
        const juce::String name(cs.name);
        const int total = cs.block == 1 ? 24000 : static_cast<int>(cs.sr);
        auto rig = [&](bool full, float level, bool studioGate, float gateThresh) {
            return std::make_unique<Rig>([&, full, level, studioGate, gateThresh](BuzzRigProcessor& p) {
                if (cs.before) cs.before(p);
                if (full && cs.after) cs.after(p);
                set(p, P::kGateThresh, gateThresh);
                set(p, P::kKgOn, studioGate ? 1.0f : 0.0f);
                set(p, P::kKgThresh, -30.0f);
                set(p, P::kKgHold, 12.0f);
                set(p, P::kKgRelease, 25.0f);
                set(p, P::kAirMix, level);
            }, cs.sr, cs.prepared, cs.mono);
        };
        const float gateThresh = cs.regularGate ? -40.0f : -96.0f;
        // The tap: only what stands before AIR. The Studio Gate acts after the Amp, so it is off there.
        auto on = rig(true, 80.0f, cs.studioGate, gateThresh), off = rig(true, 0.0f, cs.studioGate, gateThresh), tap = rig(false, 0.0f, false, gateThresh);
        for (auto* r : {on.get(), off.get(), tap.get()}) r->render(total, cs.block);
        const auto gains = cs.studioGate || cs.regularGate ? gateGains(*on, cs.studioGate) : std::vector<float>(on->in[0].size(), 1.0f);
        const bool closes = !(cs.studioGate || cs.regularGate) || *std::min_element(gains.begin(), gains.end()) < 0.1f;
        const double error = coreError(*on, *off, *tap, gains, on->p.getLatencySamples(), tap->p.getLatencySamples(), 80.0f);
        check(error == 0.0 && closes && !same(*on, *off), "C1 on: the core over the same rig, bit for bit, " + name, juce::String(error));
        check(on->p.getLatencySamples() == off->p.getLatencySamples(), "C2 latency unchanged, " + name, juce::String(on->p.getLatencySamples()));
        for (auto* id : {P::kSecPitchOn, P::kPitchSecOn}) {
            auto a = rig(true, 80.0f, cs.studioGate, gateThresh), b = rig(true, 0.0f, cs.studioGate, gateThresh);
            for (auto* r : {a.get(), b.get()}) { set(r->p, id, 0.0f); r->p.performHousekeeping(); r->render(total / 2, cs.block); }
            check(same(*a, *b), juce::String("C3 PITCH off by ") + id + ": bit-identical without AIR, " + name);
        }
    }
    {
        auto full = [](float level) { return std::make_unique<Rig>([level](BuzzRigProcessor& p) { set(p, P::kGateThresh, -40.0f); set(p, P::kAirMix, level); }, 48000.0, 512, false, false); };
        auto on = full(100.0f), off = full(0.0f);
        Rig tap([](BuzzRigProcessor& p) { set(p, P::kGateThresh, -40.0f); });
        for (Rig* r : {on.get(), off.get(), &tap}) r->render(48000, 512);
        const double error = coreError(*on, *off, tap, gateGains(*on, false), on->p.getLatencySamples(), tap.p.getLatencySamples(), 100.0f);
        check(error <= 1.0e-6 && peak(on->out[0]) < 0.85f, "C4 behind Amp, EQ and Cab of the default rig: the same octave", juce::String(error));

        auto doubled = [](float level) { return std::make_unique<Rig>([level](BuzzRigProcessor& p) {
            set(p, P::kStereoIn, 0.0f); set(p, P::kDoublerOn, 1.0f); set(p, P::kDoublerSprd, 10.0f); set(p, P::kAirMix, level); }); };
        auto dOn = doubled(100.0f), dOff = doubled(0.0f);
        for (Rig* r : {dOn.get(), dOff.get()}) r->render(48000, 512);
        double worst = 0.0;
        for (size_t i = 24000; i < 48000; ++i)
            worst = std::max(worst, static_cast<double>(std::abs((dOn->out[1][i] - dOff->out[1][i]) - buzzrig::StereoDoubler::kWetGain * (dOn->out[0][i - 480] - dOff->out[0][i - 480]))));
        check(worst <= 1.0e-5, "C5 Doubler Mono delays the octave on the right with the guitar (10 ms)", juce::String(worst));
    }

    { // ---------------- switching and pauses
        const struct { const char* id; float a, b; const char* name; } switches[] = {
            {P::kAirMix, 100.0f, 0.0f, "AIR 100 to 0"}, {P::kAirMix, 100.0f, 20.0f, "AIR 100 to 20"}, {P::kSecPitchOn, 1.0f, 0.0f, "the PITCH switch"}, {P::kPitchSecOn, 1.0f, 0.0f, "the shared switch"}};
        for (const auto& s : switches) {
            double worst = 0.0;
            for (int phase = 0; phase < 12; ++phase) {
                Rig r([](BuzzRigProcessor& p) { set(p, P::kAirMix, 100.0f); }, 48000.0, 64);
                r.held = true;
                r.render(24000 + 64 * phase, 64);
                const size_t a = r.out[0].size();
                set(r.p, s.id, s.b);
                r.render(24000, 64);
                const size_t b = r.out[0].size();
                set(r.p, s.id, s.a);
                r.render(24000, 64);
                const auto& y = r.out[0];
                const double steady = std::max(maxStep(y, a - 9600, a), maxStep(y, b - 9600, b));
                worst = std::max({worst, maxStep(y, a, b) / steady, maxStep(y, b, y.size()) / steady});
            }
            check(worst <= 1.5, juce::String("S1 no click: ") + s.name, juce::String(worst, 3) + " x steady");
        }
        for (auto* id : {P::kAirMix, P::kSecPitchOn, P::kPitchSecOn, P::kTunerMute}) {
            Rig r([](BuzzRigProcessor& p) { set(p, P::kAirMix, 100.0f); });
            r.held = true;
            r.render(24000 - 64, 512);
            const float back = get(r.p, id);
            set(r.p, id, id == P::kTunerMute ? 1.0f : 0.0f);
            r.silent = true;
            r.render(4800, 512); // the pause; the input is silent from here on
            if (id == P::kTunerMute) check(peak(r.out[0], r.out[0].size() - 4096) == 0.0f, "S2 tuner mute: silence");
            const size_t from = r.out[0].size();
            set(r.p, id, back);
            r.render(24000, 512);
            std::vector<float> sub(r.out[0].begin() + static_cast<long>(from), r.out[0].end());
            if (id == P::kTunerMute) {
                // The guitar path itself keeps a little old audio in Transpose over the mute, as before this card, and AIR
                // follows it. Its own buffers must be empty: the same as a new core that fades in on that signal.
                Rig plain(none);
                plain.held = true;
                plain.render(24000 - 64, 512);
                set(plain.p, id, 1.0f);
                plain.silent = true;
                plain.render(4800, 512);
                set(plain.p, id, back);
                plain.render(24000, 512);
                buzzrig::AirBlock core;
                core.prepare(48000.0, 512);
                core.setAlignment(0, plain.p.getLatencySamples());
                core.setParameters({true, 100.0f});
                std::vector<float> y[2] = {plain.out[0], plain.out[1]};
                for (size_t at = from; at < y[0].size(); at += 512) {
                    const int m = static_cast<int>(std::min<size_t>(512, y[0].size() - at));
                    const float* tap[2] = {plain.out[0].data() + at, plain.out[1].data() + at};
                    float* io[2] = {y[0].data() + at, y[1].data() + at};
                    core.capture(tap, 2, m);
                    core.mix(io, 2, m);
                }
                for (size_t i = 0; i < sub.size(); ++i) sub[i] -= y[0][from + i];
            }
            check(peak(sub) < 1.0e-4f, juce::String("S3 nothing old after a pause by ") + id, juce::String(peak(sub)));
        }
        { // the sub part of a rig unmuted on a held note fades in
            Rig on([](BuzzRigProcessor& p) { set(p, P::kAirMix, 100.0f); }, 48000.0, 64), off(none, 48000.0, 64);
            for (Rig* r : {&on, &off}) {
                r->held = true;
                r->render(24000, 64);
                set(r->p, P::kTunerMute, 1.0f);
                r->render(9600, 64);
                set(r->p, P::kTunerMute, 0.0f);
                r->render(48000, 64);
            }
            std::vector<float> sub(on.out[0].size());
            for (size_t i = 0; i < sub.size(); ++i) sub[i] = on.out[0][i] - off.out[0][i];
            const double steady = maxStep(sub, sub.size() - 24000, sub.size()), start = maxStep(sub, 33600, 33600 + 9600);
            check(start <= 1.5 * steady && steady > 0.0, "S4 the octave returns after the tuner mute without a click", juce::String(start / steady, 3) + " x steady");
        }
        Rig used([](BuzzRigProcessor& p) { set(p, P::kAirMix, 100.0f); }), fresh([](BuzzRigProcessor& p) { set(p, P::kAirMix, 100.0f); });
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* r : {&used, &fresh}) r->render(24000, 512);
        check(same(used, fresh), "S5 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- state and presets
        BuzzRigProcessor a, b;
        set(a, P::kAirMix, 37.0f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(get(b, P::kAirMix) == get(a, P::kAirMix) && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id") == P::kAirMix) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        check(removed == 1 && get(b, P::kAirMix) == 0.0f, "Z2 an old project over an instance with AIR up: 0 %");
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kAirMix, 50.0f);
            a.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            off = off && get(a, P::kAirMix) == get(fresh, P::kAirMix) && get(a, P::kAirMix) == 0.0f;
        }
        check(off, "Z3 every factory preset sets AIR to 0 %");

        BuzzRigProcessor sides;
        set(sides, P::kAirMix, 30.0f);
        sides.selectAbSide(1); // an empty side starts as a copy
        const bool copied = get(sides, P::kAirMix) == 30.0f;
        set(sides, P::kAirMix, 70.0f);
        sides.selectAbSide(0);
        const float first = get(sides, P::kAirMix);
        sides.selectAbSide(1);
        check(copied && first == 30.0f && get(sides, P::kAirMix) == 70.0f, "Z4 the sides A and B keep their own AIR");

        Rig midi(none);
        midi.p.getMidiLearn().arm(P::kAirMix);
        for (const int value : {10, 127}) {
            juce::AudioBuffer<float> buf(2, 512);
            buf.clear();
            juce::MidiBuffer m;
            m.addEvent(juce::MidiMessage::controllerEvent(1, 21, value), 0);
            midi.p.processBlock(buf, m);
            midi.p.performHousekeeping();
        }
        check(get(midi.p, P::kAirMix) == 100.0f, "Z5 MIDI Learn: CC 127 = 100 %", juce::String(get(midi.p, P::kAirMix)));
    }

    { // ---------------- real time
        Rig r(none, 48000.0, 512, false, false);
        r.render(4800, 512);
        g_allocs = 0;
        for (int b = 0; b < 500; ++b) {
            set(r.p, P::kAirMix, b % 60 < 40 ? static_cast<float>(b % 101) : 0.0f);
            set(r.p, P::kKgOn, b % 130 < 70 ? 1.0f : 0.0f);
            set(r.p, P::kSecPitchOn, b % 90 < 70 ? 1.0f : 0.0f);
            set(r.p, P::kPitchHq, b % 170 < 90 ? 1.0f : 0.0f);
            set(r.p, P::kTunerMute, b % 110 > 100 ? 1.0f : 0.0f);
            if (b % 50 == 0) { g_armed = false; r.p.performHousekeeping(); }
            r.run(b == 250 ? 30000 : b % 5 ? 64 : 900); // 30000: longer than every buffer of the gates and of the core
        }
        bool finite = true;
        for (float v : r.out[0]) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
