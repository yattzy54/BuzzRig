// buzzrig_trance_gate_connect_test — v3 card 23-trance-gate: the TranceGate core and the delayed host transport inside
// the real BuzzRigProcessor and editor, headless.
//
// Method: every other stage is switched off, so the output with the gate off is the delayed input and the output with it
// on must be that times the gain of the pattern. The reference gain is computed here from the song position of the
// INPUT sample that is heard (output n = input n - reported latency), without the plugin's TransportDelay.
//
// Acceptance bounds, fixed before the first run:
//   * off, mix 0, all steps 1 and section off: bit-identical to the instance with the gate off;
//   * gate output = reference within 2e-6 on noise (a shift by one sample is >= 100 times larger): 0 samples;
//   * tremolo in Host sync against the same reference of its own law: within 2e-6, 10 ms after a transport jump not judged;
//   * loop passes with a whole number of samples repeat bit for bit;
//   * switching: see the bound at the K block;
//   * latency unchanged; no operator new in processBlock with the gate on.
// Arguments: [dir] PNG snapshots; --cpu measures the cost instead. Exit code 0 = all PASS.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::HostTransport;
using buzzrig::TranceGate;
using buzzrig::Tremolo;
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
constexpr double kPi = 3.141592653589793;
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
juce::String sci(double v) { return juce::String::formatted("%.3g", v); }
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
float noise(long long i, int c);
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

// The host: `ppq` is the position of the next sample; a block is reported with the position and tempo of its first one.
struct PlayHead : juce::AudioPlayHead {
    bool playing = true, looping = false, straight = false; // straight: offline render, reports the loop and plays through
    double ppq = 0.0, bpm = 120.0, loopStart = 0.0, loopEnd = 0.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo i;
        i.setIsPlaying(playing);
        i.setIsLooping(looping);
        i.setBpm(bpm);
        i.setPpqPosition(ppq);
        if (loopEnd > loopStart) i.setLoopPoints(LoopPoints{loopStart, loopEnd});
        return i;
    }
    void advanceOne(double sr) {
        ppq += bpm / (60.0 * sr);
        if (looping && !straight && ppq >= loopEnd - 1.0e-9) ppq = loopStart + std::max(0.0, ppq - loopEnd);
    }
};

struct At { double ppq, bpm; bool jump; }; // one input sample on the song timeline; jump: first sample after a seek

struct Rig {
    double sr;
    int prepared;
    bool mono;
    BuzzRigProcessor p;
    PlayHead head;
    bool useHead = true;
    long long pos = 0;
    std::vector<float> out[2];
    std::vector<int> sizes;
    std::vector<HostTransport> seen;
    std::vector<At> song;
    bool seekNext = false;
    int changeAt = -1;       // the tempo changes to changeTo at this sample inside the next block
    double changeTo = 120.0;
    std::function<float(long long, int)> in;

    Rig(double sampleRate = 48000.0, int block = 512, bool monoBus = false) : sr(sampleRate), prepared(block), mono(monoBus) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        for (auto* id : {P::kPreFxSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kDoublerOn, P::kWowOn, P::kOctOn,
                         P::kCompOn, P::kTgOn, P::kTremOn, P::kDlyOn, P::kRevOn, P::kShimmerOn})
            set(p, id, 0.0f);
        set(p, P::kPitchSecOn, 1.0f);
        set(p, P::kPostFxSecOn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        prepare();
    }
    ~Rig() { p.setPlayHead(nullptr); }
    void prepare() {
        p.setRateAndBufferSizeDetails(sr, prepared);
        p.prepareToPlay(sr, prepared);
    }
    int latency() const { return p.getLatencySamples(); }
    void run(int n, juce::MidiBuffer midi = {}) {
        const int chans = mono ? p.getTotalNumOutputChannels() : 2;
        juce::AudioBuffer<float> buf(chans, n);
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i)
                buf.setSample(c, i, in ? in(pos + i, c) : noise(pos + i, c));
        p.setPlayHead(useHead ? &head : nullptr);
        sizes.push_back(n);
        HostTransport t;
        if (useHead) {
            t.playing = head.playing; t.hasPpq = true; t.ppq = head.ppq; t.hasBpm = true; t.bpm = head.bpm;
            t.looping = head.looping && !p.isNonRealtime(); t.loopStart = head.loopStart; t.loopEnd = head.loopEnd;
        }
        seen.push_back(t);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c)
            out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        PlayHead running = head;
        for (int i = 0; i < n; ++i) {
            if (i == changeAt) running.bpm = changeTo;
            song.push_back({running.ppq, running.bpm, i == 0 && seekNext});
            running.advanceOne(sr);
        }
        head.ppq = running.ppq;
        head.bpm = running.bpm;
        changeAt = -1;
        seekNext = false;
        pos += n;
    }
    void render(int total, int block) {
        for (int done = 0; done < total; done += block) run(std::min(block, total - done));
    }
    void seek(double to) { head.ppq = to; seekNext = true; }
};

bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }

float noise(long long i, int c) {
    auto x = static_cast<unsigned long long>(i * 2 + c) * 0x9E3779B97F4A7C15ull;
    x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 32;
    return 0.25f * (static_cast<float>(x & 0xffffu) / 32768.0f - 1.0f);
}

double maxStep(const std::vector<float>& v, size_t from = 4000) {
    double worst = 0.0;
    for (size_t i = from + 1; i < v.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* d = byId(*child, id)) return d;
    }
    return nullptr;
}
bool shown(juce::Component* c, juce::Component* root) {
    for (; c != nullptr && c != root; c = c->getParentComponent())
        if (!c->isVisible()) return false;
    return c == root;
}
std::vector<juce::String> ids() {
    std::vector<juce::String> v{P::kTgOn, P::kTgSteps, P::kTgRate, P::kTgAttack, P::kTgRelease, P::kTgSwing, P::kTgMix,
                                P::kTgTrigger, P::kTgThresh};
    for (auto* id : P::kTgStep) v.push_back(id);
    return v;
}
void apply(BuzzRigProcessor& p, const TranceGate::Params& g) {
    set(p, P::kTgOn, g.on ? 1.0f : 0.0f);
    set(p, P::kTgSteps, g.steps == 32 ? 1.0f : 0.0f);
    set(p, P::kTgRate, static_cast<float>(g.rate));
    set(p, P::kTgAttack, g.attackMs);
    set(p, P::kTgRelease, g.releaseMs);
    set(p, P::kTgSwing, g.swing);
    set(p, P::kTgMix, g.mix);
    set(p, P::kTgTrigger, static_cast<float>(g.trigger));
    set(p, P::kTgThresh, g.thresholdDb);
    for (int i = 0; i < 32; ++i) set(p, P::kTgStep[i], g.level[i]);
}
// The values the processor really reads (skewed ranges: a float round trip need not be exact).
TranceGate::Params asRead(BuzzRigProcessor& p) {
    TranceGate::Params g;
    g.on = get(p, P::kTgOn) >= 0.5f;
    g.steps = get(p, P::kTgSteps) >= 0.5f ? 32 : 16;
    g.rate = juce::roundToInt(get(p, P::kTgRate));
    g.attackMs = get(p, P::kTgAttack);
    g.releaseMs = get(p, P::kTgRelease);
    g.swing = get(p, P::kTgSwing);
    g.mix = get(p, P::kTgMix);
    g.trigger = juce::roundToInt(get(p, P::kTgTrigger));
    g.thresholdDb = get(p, P::kTgThresh);
    for (int i = 0; i < 32; ++i) g.level[i] = get(p, P::kTgStep[i]);
    return g;
}
// Alternating 1 / 0 steps with 1 ms ramps: every onset is visible.
TranceGate::Params chop(int rate = TranceGate::Sixteenth) {
    TranceGate::Params g;
    g.on = true;
    g.rate = rate;
    g.attackMs = g.releaseMs = 1.0f;
    for (int i = 0; i < 32; ++i) g.level[i] = i % 2 == 0 ? 1.0f : 0.0f;
    return g;
}

// Song position heard at output sample n: that of input sample n - L; after the start and after a seek, the first L
// samples take the plain shifted position.
std::vector<At> heard(const Rig& r, int latency) {
    std::vector<At> h(r.song.size());
    size_t anchor = 0;
    for (size_t n = 0; n < r.song.size(); ++n) {
        if (r.song[n].jump) anchor = n;
        const long long m = static_cast<long long>(n) - latency;
        if (m >= static_cast<long long>(anchor)) h[n] = r.song[static_cast<size_t>(m)];
        else h[n] = {r.song[anchor].ppq - static_cast<double>(static_cast<long long>(anchor) - m) * r.song[anchor].bpm / (60.0 * r.sr),
                     r.song[anchor].bpm, false};
        h[n].jump = r.song[n].jump;
    }
    return h;
}
std::vector<float> patternGain(const std::vector<At>& h, double sr, const TranceGate::Params& g) {
    const double step = TranceGate::stepBeats(g.rate);
    const int ramp = juce::roundToInt(g.attackMs * 0.001 * sr); // chop(): attack = release
    std::vector<float> gain(h.size());
    float now = 1.0f, from = 1.0f, to = 1.0f;
    int k = ramp;
    for (size_t n = 0; n < h.size(); ++n) {
        const auto index = static_cast<long long>(std::floor((h[n].ppq + 1.0e-9) / step));
        const float target = g.level[static_cast<size_t>(((index % g.steps) + g.steps) % g.steps)];
        if (target != to) { from = now; to = target; k = 0; }
        if (k < ramp) { ++k; now = k >= ramp ? to : from + (to - from) * (static_cast<float>(k) / static_cast<float>(ramp)); }
        gain[n] = now;
    }
    return gain;
}
// skip > 0: that many samples from each seek are not judged.
double error(const Rig& on, const Rig& off, const std::vector<float>& gain, int shift = 0, size_t from = 0, size_t skip = 0) {
    double worst = 0.0;
    size_t until = 0;
    for (size_t n = from + 8; n + 8 < on.out[0].size(); ++n) {
        if (skip > 0 && on.song[n].jump) until = n + skip;
        if (n < until) continue;
        worst = std::max(worst, static_cast<double>(std::abs(on.out[0][n] - off.out[0][n] * gain[n + static_cast<size_t>(8 + shift) - 8])));
    }
    return worst;
}

// One onset case: the same transport script for the instance with the gate on and the one with it off.
struct Result { double at0, early, late; int latency; };
Result onsets(double sr, int block, int prepared, const std::function<void(Rig&)>& config,
              const std::function<void(Rig&, long long)>& script, int total, const TranceGate::Params& g = chop(),
              bool wowAfterGate = false) {
    Rig off(sr, prepared), on(sr, prepared);
    for (Rig* r : {&off, &on}) { config(*r); r->prepare(); }
    apply(on.p, g);
    const auto read = asRead(on.p);
    for (Rig* r : {&off, &on}) {
        r->head.ppq = 1.3; // off the beat
        for (long long done = 0; done < total; done += block) {
            script(*r, done);
            r->run(static_cast<int>(std::min<long long>(block, total - done)));
        }
    }
    const auto gain = patternGain(heard(on, on.latency()), sr, read);
    // With a delay after the gate (the DRIVE chain always, the WOW too), the samples after a seek still hold the gate's output from before it.
    const size_t skip = static_cast<size_t>(wowAfterGate ? on.latency() : BuzzRigProcessor::kDriveLatency) + 96;
    return {error(on, off, gain, 0, 0, skip), error(on, off, gain, -1, 0, skip), error(on, off, gain, 1, 0, skip), on.latency()};
}

void live(Rig&) {}
void hq(Rig& r) { set(r.p, P::kPitchHq, 1.0f); }
void chugAdv(Rig& r) { set(r.p, P::kChugAdvEngine, 1.0f); }
void hqChugWow(Rig& r) {
    hq(r); chugAdv(r);
    set(r.p, P::kWowOn, 1.0f); // latency after the gate: compensated by the host only
    set(r.p, P::kWowMix, 0.0f); // the WOW is then a pure delay
}

double squareGain(const At& a, double sr, double beats) {
    const double edge = std::min(0.5, 0.002 * a.bpm / (60.0 * beats));
    juce::ignoreUnused(sr);
    double phase = a.ppq / beats;
    phase -= std::floor(phase);
    const double m = phase < 0.5 ? (phase < edge ? 1.0 - phase / edge : 0.0) : (phase < 0.5 + edge ? (phase - 0.5) / edge : 1.0);
    return 1.0 - m;
}
// Tremolo, Host sync, square 1/8 dotted, depth 100: the same reference method.
double tremoloError(int block, const std::function<void(Rig&)>& config, const std::function<void(Rig&, long long)>& script,
                    int total, double bpm, int* latency = nullptr, int shift = 0) {
    Rig off(48000.0, block), on(48000.0, block);
    for (Rig* r : {&off, &on}) { config(*r); r->prepare(); }
    set(on.p, P::kTremOn, 1.0f); set(on.p, P::kTremShape, 1.0f); set(on.p, P::kTremSync, 1.0f);
    set(on.p, P::kTremNote, 4.0f); set(on.p, P::kTremDepth, 100.0f);
    for (Rig* r : {&off, &on}) {
        r->head.ppq = 1.3; r->head.bpm = bpm;
        for (long long done = 0; done < total; done += block) {
            script(*r, done);
            r->run(static_cast<int>(std::min<long long>(block, total - done)));
        }
    }
    const auto h = heard(on, on.latency());
    if (latency != nullptr) *latency = on.latency();
    double worst = 0.0;
    size_t skipUntil = 0;
    for (size_t n = 8; n + 8 < h.size(); ++n) {
        if (h[n].jump || (std::abs(h[n].ppq - h[n - 1].ppq) > 0.5)) skipUntil = n + 482; // the 10 ms fade of a jump
        if (n < skipUntil) continue;
        const double g = squareGain(h[n + static_cast<size_t>(8 + shift) - 8], on.sr, 0.75);
        worst = std::max(worst, std::abs(on.out[0][n] - off.out[0][n] * g));
    }
    return worst;
}

// Onsets (samples where the gain leaves a plateau) of a gate run on a constant input.
std::vector<size_t> edges(const std::vector<float>& gain) {
    std::vector<size_t> at;
    for (size_t n = 1; n < gain.size(); ++n)
        if (std::abs(gain[n] - gain[n - 1]) > 0.004f && (n < 2 || std::abs(gain[n - 1] - gain[n - 2]) < 0.004f)) at.push_back(n);
    return at;
}
int cpu() {
    // Core alone: ns per stereo sample, 512 sample blocks, median of 7 runs.
    constexpr int kN = 512;
    std::vector<float> l(kN), r(kN);
    for (int i = 0; i < kN; ++i) l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = noise(i, 0);
    auto median = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    for (bool on : {false, true}) {
        TranceGate g;
        g.prepare(48000.0);
        TranceGate::Params prm = chop();
        prm.on = on;
        HostTransport t;
        t.playing = t.hasPpq = t.hasBpm = true;
        std::vector<double> ns;
        for (int rep = 0; rep < 7; ++rep) {
            auto a = l, b = r;
            const auto start = std::chrono::steady_clock::now();
            for (int k = 0; k < 4000; ++k) {
                t.ppq = k * kN * 120.0 / (60.0 * 48000.0);
                a = l; b = r;
                g.process(a.data(), b.data(), nullptr, kN, prm, t);
            }
            ns.push_back(std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / (4000.0 * kN));
        }
        std::cout << "core " << (on ? "on " : "off") << ": " << juce::String(median(ns), 2) << " ns/sample = "
                  << juce::String(median(ns) * 48000.0 * 1.0e-7, 3) << " % of one core at 48 kHz\n";
    }
    // Whole processor with every other stage off (block 64 and 512).
    for (int block : {64, 512})
        for (bool on : {false, true}) {
            std::vector<double> ns;
            for (int rep = 0; rep < 7; ++rep) {
                Rig x(48000.0, block);
                if (on) apply(x.p, chop());
                juce::AudioBuffer<float> buf(2, block);
                juce::MidiBuffer midi;
                x.p.setPlayHead(&x.head);
                const int blocks = 960000 / block;
                const auto start = std::chrono::steady_clock::now();
                for (int k = 0; k < blocks; ++k) {
                    for (int i = 0; i < block; ++i) { buf.setSample(0, i, l[static_cast<size_t>(i % kN)]); buf.setSample(1, i, l[static_cast<size_t>(i % kN)]); }
                    x.head.ppq = k * block * 120.0 / (60.0 * 48000.0);
                    x.p.processBlock(buf, midi);
                }
                ns.push_back(std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / (static_cast<double>(blocks) * block));
            }
            std::cout << "processor, block " << block << ", gate " << (on ? "on " : "off") << ": " << juce::String(median(ns), 2) << " ns/sample\n";
        }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1 && juce::String(argv[1]) == "--cpu") return cpu();

    // ---------------- parameters ----------------
    {
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        const auto want = ids();
        const int n = all.size(), count = static_cast<int>(want.size());
        int first = -1;
        for (int i = 0; i < n && first < 0; ++i)
            if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); w && w->paramID == want[0]) first = i;
        bool block = first > 0 && first + count <= n, hint = block;
        for (int i = 0; block && i < count; ++i) {
            auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[first + i]);
            block = w && w->paramID == want[static_cast<size_t>(i)];
            hint = hint && w && w->getVersionHint() == 6;
        }
        auto* before = block ? dynamic_cast<juce::AudioProcessorParameterWithID*>(all[first - 1]) : nullptr;
        check(count == 41 && before != nullptr && before->paramID == P::kCompMakeup,
              "P1 the 41 tg ids are contiguous, in card order, right after the comp ids");
        check(hint, "P2 version hint 6");
        auto choices = [&](const char* id) {
            auto* c = dynamic_cast<juce::AudioParameterChoice*>(p.getAPVTS().getParameter(id));
            return c != nullptr ? c->choices.joinIntoString(",") : juce::String();
        };
        check(choices(P::kTgSteps) == "16,32" && choices(P::kTgRate) == "1/8,1/16,1/16T,1/32" && choices(P::kTgTrigger) == "Host,Input",
              "P3 choices");
        auto def = [&](const char* id) { auto* q = p.getAPVTS().getParameter(id); return q->convertFrom0to1(q->getDefaultValue()); };
        auto near = [](float a, float b) { return std::abs(a - b) < 1.0e-4f; };
        bool defaults = near(def(P::kTgOn), 0) && near(def(P::kTgSteps), 0) && near(def(P::kTgRate), 1) && near(def(P::kTgAttack), 2)
                        && near(def(P::kTgRelease), 10) && near(def(P::kTgSwing), 0) && near(def(P::kTgMix), 100)
                        && near(def(P::kTgTrigger), 0) && near(def(P::kTgThresh), -30);
        const TranceGate::Params core;
        for (int i = 0; i < 32; ++i) defaults = defaults && near(def(P::kTgStep[i]), core.level[i]);
        check(defaults, "P4 defaults, the 32 steps as in TranceGate::Params");
        auto range = [&](const char* id, float lo, float hi) { const auto r = p.getAPVTS().getParameterRange(id); return r.start == lo && r.end == hi; };
        check(range(P::kTgAttack, 1, 200) && range(P::kTgRelease, 1, 200) && range(P::kTgSwing, 0, 75) && range(P::kTgMix, 0, 100)
                  && range(P::kTgThresh, -60, 0) && range(P::kTgStep[0], 0, 1) && range(P::kTgStep[31], 0, 1), "P5 ranges");
    }

    // ---------------- transparency and the core in the chain: rates, blocks, buses ----------------
    {
        int cases = 0, offOk = 0, mixOk = 0, onesOk = 0, sectionOk = 0, coreOk = 0, latOk = 0;
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (bool mono : {false, true})
                for (int block : {1, 64, 512, 4096, 1500}) {
                    const int prepared = block == 1500 ? 64 : block; // 1500: longer than prepared
                    const int total = block == 1 ? 24000 : 48000;
                    ++cases;
                    Rig off(sr, prepared, mono), quiet(sr, prepared, mono), mix0(sr, prepared, mono), ones(sr, prepared, mono),
                        section(sr, prepared, mono), on(sr, prepared, mono), plain(sr, prepared, mono); // plain: no compressor either
                    auto g = chop(TranceGate::ThirtySecond);
                    g.swing = 50.0f; g.mix = 80.0f; g.releaseMs = 7.0f; g.steps = 32; g.level[5] = 0.4f;
                    auto x = g; x.on = false; apply(quiet.p, x);
                    x = g; x.mix = 0.0f; apply(mix0.p, x);
                    x = g; for (float& v : x.level) v = 1.0f; apply(ones.p, x);
                    apply(section.p, g); set(section.p, P::kPitchSecOn, 0.0f);
                    apply(on.p, g);
                    for (Rig* r : {&off, &quiet, &mix0, &ones, &section, &on}) {
                        set(r->p, P::kCompOn, 1.0f); set(r->p, P::kCompThresh, -36.0f);
                        r->head.ppq = 2.7;
                    }
                    const auto read = asRead(on.p);
                    plain.head.ppq = 2.7;
                    for (Rig* r : {&off, &quiet, &mix0, &ones, &section, &on, &plain}) r->render(total, block);
                    offOk += same(off, quiet);
                    mixOk += same(off, mix0);
                    onesOk += same(off, ones);
                    sectionOk += same(plain, section);
                    latOk += on.latency() == off.latency();
                    TranceGate core;
                    core.prepare(sr);
                    // The DRIVE chain delays the output of the gate by a constant: the core stands before it.
                    constexpr int late = BuzzRigProcessor::kDriveLatency;
                    auto l = off.out[0], r = off.out[1];
                    for (auto* v : {&l, &r})
                        if (!v->empty()) { v->erase(v->begin(), v->begin() + late); v->resize(off.out[0].size(), 0.0f); }
                    size_t at = 0;
                    for (size_t b = 0; b < on.sizes.size(); ++b) {
                        auto t = on.seen[b];
                        t.ppq -= (on.latency() - late) * t.bpm / (60.0 * sr); // steady tempo, no loop
                        core.process(l.data() + at, r.empty() ? nullptr : r.data() + at, nullptr, on.sizes[b], read, t);
                        at += static_cast<size_t>(on.sizes[b]);
                    }
                    const auto behind = [](const std::vector<float>& core_, const std::vector<float>& out) {
                        return core_.size() == out.size() && (out.empty() || std::equal(out.begin() + late, out.end(), core_.begin()));
                    };
                    coreOk += behind(l, on.out[0]) && behind(r, on.out[1]) && !same(off, on);
                }
        const auto n = " of " + juce::String(cases);
        check(offOk == cases, "C1 off (other tg values set) is bit-identical (44.1/48/96, mono/stereo, blocks 1/64/512/4096/1500>64)",
              juce::String(offOk) + n);
        check(mixOk == cases, "C2 mix 0 is bit-identical", juce::String(mixOk) + n);
        check(onesOk == cases, "C3 all steps 1 is bit-identical", juce::String(onesOk) + n);
        check(sectionOk == cases, "C4 section off is bit-identical", juce::String(sectionOk) + n);
        check(coreOk == cases, "C5 on: chain = core(compressor output) with the delayed transport, bit for bit", juce::String(coreOk) + n);
        check(latOk == cases, "C6 reported latency unchanged", juce::String(latOk) + n);
    }

    // ---------------- onsets on the grid ----------------
    {
        auto none = [](Rig&, long long) {};
        auto text = [](const Result& r) {
            return "L " + juce::String(r.latency) + ", err " + sci(r.at0) + " (shift -1: " + sci(r.early) + ", +1: " + sci(r.late) + ")";
        };
        auto ok = [](const Result& r) { return r.at0 < 2.0e-6 && r.early > 2.0e-4 && r.late > 2.0e-4; };
        const std::vector<std::pair<juce::String, std::function<void(Rig&)>>> paths = {
            {"Live", live}, {"HQ", hq}, {"Chug Advanced", chugAdv}, {"HQ + Chug Adv + WOW", hqChugWow}};
        for (const auto& [name, config] : paths)
            for (double bpm : {60.0, 120.0, 137.3, 180.0}) {
                Result worst{0.0, 1.0, 1.0, 0};
                for (int block : {1, 64, 512, 4096}) {
                    const auto r = onsets(48000.0, block, block, config, [bpm](Rig& x, long long done) { if (done == 0) x.head.bpm = bpm; },
                                          block == 1 ? 40000 : 96000); // block 1 is slow: three steps at 60 BPM
                    worst = {std::max(worst.at0, r.at0), std::min(worst.early, r.early), std::min(worst.late, r.late), r.latency};
                }
                check(ok(worst), "O1 " + name + ", " + juce::String(bpm, 1) + " BPM, blocks 1/64/512/4096", text(worst));
            }
        for (double sr : {44100.0, 96000.0})
            for (int rate = 0; rate < 4; ++rate) {
                const auto r = onsets(sr, 512, 512, hq, none, 96000, chop(rate));
                check(ok(r), "O2 " + juce::String(sr / 1000.0, 1) + " kHz, rate " + juce::String(rate) + ", HQ", text(r));
            }
        {
            const auto r = onsets(48000.0, 1500, 64, chugAdv, none, 96000);
            check(ok(r), "O3 host blocks longer than prepared (1500 > 64)", text(r));
        }
        for (const auto& [name, config] : paths)
            for (int block : {64, 512, 4096}) {
                // loop 4..5.3 (not a whole number of steps), seek, tempo changes at block edges
                const auto loop = onsets(48000.0, block, block, config, [](Rig& x, long long done) {
                    if (done == 0) { x.head.looping = true; x.head.loopStart = 4.0; x.head.loopEnd = 5.3; x.head.ppq = 4.1; } }, 131072);
                check(ok(loop), "O4 loop, " + name + ", block " + juce::String(block), text(loop));
                const auto jump = onsets(48000.0, block, block, config, [](Rig& x, long long done) {
                    if (done == 32768) x.seek(17.37);
                    if (done == 65536) x.seek(2.05); }, 98304, chop(), name.contains("WOW"));
                check(ok(jump), "O5 seek, " + name + ", block " + juce::String(block), text(jump));
                const auto tempo = onsets(48000.0, block, block, config, [](Rig& x, long long done) {
                    if (done == 24576) x.head.bpm = 180.0;
                    if (done == 49152) x.head.bpm = 60.0;
                    if (done == 73728) x.head.bpm = 137.3; }, 98304);
                check(ok(tempo), "O6 tempo 120/180/60/137.3 at block edges, " + name + ", block " + juce::String(block), text(tempo));
            }
        {
            const auto r = onsets(48000.0, 512, 512, hq, [](Rig& x, long long done) {
                if (done == 0) { x.p.setNonRealtime(true); x.head.straight = true; x.head.looping = true;
                                 x.head.loopStart = 4.0; x.head.loopEnd = 5.3; x.head.ppq = 4.0; } }, 96000);
            check(ok(r), "O7 offline render with Repeat on plays straight through the loop", text(r));
        }
        { // no transport: internal clock from zero, no shift
            Rig off, on;
            off.useHead = on.useHead = false;
            apply(on.p, chop());
            const auto g = asRead(on.p);
            off.render(96000, 512); on.render(96000, 512);
            std::vector<At> h;
            for (int n = 0; n < 96000; ++n) h.push_back({n * 120.0 / (60.0 * 48000.0), 120.0, false});
            // the clock starts with the block, the DRIVE chain behind the gate delays guitar and pattern alike
            const double e = error(on, off, patternGain(h, 48000.0, g), -BuzzRigProcessor::kDriveLatency, BuzzRigProcessor::kDriveLatency);
            check(e < 2.0e-6, "O8 no play head: internal clock from zero at 120 BPM", sci(e));
        }
    }

    // ---------------- loop passes ----------------
    for (const auto& [name, config] : std::vector<std::pair<juce::String, std::function<void(Rig&)>>>{{"Live", live}, {"HQ", hq}})
        for (int block : {64, 500, 4096}) {
            Rig r(48000.0, block);
            config(r); r.prepare();
            apply(r.p, chop());
            r.head.looping = true; r.head.loopStart = 4.0; r.head.loopEnd = 6.0; r.head.ppq = 4.0; // 48000 samples
            r.in = [](long long i, int c) { return noise(i % 48000, c); };
            r.render(48000 * 4, block);
            bool equal = true;
            for (size_t i = 48000; i < 96000; ++i) equal = equal && r.out[0][i] == r.out[0][i + 48000] && r.out[0][i] == r.out[0][i + 96000];
            check(equal, "R1 loop passes 2, 3, 4 are bit-identical, " + name + ", block " + juce::String(block));
        }

    // ---------------- tremolo in Host sync ----------------
    {
        auto none = [](Rig&, long long) {};
        auto wowOct = [](Rig& r) { hq(r); chugAdv(r); set(r.p, P::kWowOn, 1.0f); set(r.p, P::kOctOn, 1.0f); };
        const std::vector<std::pair<juce::String, std::function<void(Rig&)>>> paths = {
            {"Live", live}, {"HQ", hq}, {"HQ + Chug Adv + WOW + OCT", wowOct}};
        for (const auto& [name, config] : paths)
            for (double bpm : {60.0, 120.0, 137.3, 180.0}) {
                double worst = 0.0, early = 1.0;
                int latency = 0;
                for (int block : {1, 64, 512, 4096}) {
                    worst = std::max(worst, tremoloError(block, config, none, block == 1 ? 40000 : 96000, bpm, &latency));
                }
                early = tremoloError(512, config, none, 96000, bpm, &latency, -1);
                check(worst < 2.0e-6 && early > 2.0e-4, "T1 " + name + ", " + juce::String(bpm, 1) + " BPM, blocks 1/64/512/4096",
                      "L " + juce::String(latency) + ", err " + sci(worst) + " (shift -1: " + sci(early) + ")");
            }
        for (int block : {64, 512, 4096}) {
            const double loop = tremoloError(block, hq, [](Rig& x, long long done) {
                if (done == 0) { x.head.looping = true; x.head.loopStart = 4.0; x.head.loopEnd = 5.3; x.head.ppq = 4.1; } }, 131072, 120.0);
            const double jump = tremoloError(block, hq, [](Rig& x, long long done) { if (done == 32768) x.seek(17.37); }, 65536, 120.0);
            const double tempo = tremoloError(block, hq, [](Rig& x, long long done) {
                if (done == 24576) x.head.bpm = 180.0;
                if (done == 49152) x.head.bpm = 90.0; }, 73728, 120.0);
            check(loop < 2.0e-6 && jump < 2.0e-6 && tempo < 2.0e-6, "T2 HQ, loop / seek / tempo at block edges, block " + juce::String(block),
                  sci(loop) + " / " + sci(jump) + " / " + sci(tempo));
        }
    }

    // ---------------- measured limit: the tempo changes inside a block (the host reports the tempo of its first sample) ----
    for (int block : {64, 512, 4096})
        for (auto [a, b] : {std::pair<double, double>{120.0, 121.0}, {120.0, 180.0}, {180.0, 60.0}}) {
            long long worst = 0;
            bool matched = true, after = true;
            // The change is put 1..block samples (of song time) before an onset of the old grid, in 24 positions.
            const long long onset = std::llround(8.0 * 0.125 * 60.0 * 48000.0 / a); // input sample of step 8
            for (int k = 0; k < 24; ++k) {
                const long long change = onset - 1 - static_cast<long long>(k) * (block - 1) / 23;
                Rig r(48000.0, block);
                apply(r.p, chop(TranceGate::ThirtySecond));
                const auto g = asRead(r.p);
                r.in = [](long long, int) { return 0.25f; };
                r.head.bpm = a;
                const int changeBlock = static_cast<int>(change / block), offset = static_cast<int>(change % block);
                for (int i = 0; i * block < 49152; ++i) {
                    if (i == changeBlock) { r.changeAt = offset; r.changeTo = b; }
                    r.run(block);
                }
                std::vector<float> got(r.out[0].size());
                for (size_t n = 0; n < got.size(); ++n) got[n] = r.out[0][n] * 4.0f;
                const auto want = edges(patternGain(heard(r, r.latency()), 48000.0, g));
                const auto have = edges(got);
                for (size_t w : want) {
                    if (w < 200 || w + 4500 > got.size()) continue; // the start of the input delay line, the end
                    long long best = 1 << 30;
                    for (size_t h : have) best = std::min<long long>(best, std::llabs(static_cast<long long>(h) - static_cast<long long>(w)));
                    matched = matched && best < 6000;
                    worst = std::max(worst, best);
                    const size_t settled = static_cast<size_t>(changeBlock * block + offset + 2 * block + 100);
                    after = after && (w < settled || best == 0);
                }
            }
            const double bound = block * std::max(a / b, b / a) - block + 2.0;
            check(matched && after && worst <= static_cast<long long>(bound),
                  "B tempo " + juce::String(a, 0) + " -> " + juce::String(b, 0) + " inside a block of " + juce::String(block)
                      + ": bounded, exact again two blocks later", "worst onset error " + juce::String(worst) + " samples");
        }

    // ---------------- Input trigger ----------------
    {
        auto burst = [](long long i, int c) { return (i >= 20000 && i < 30000) || i >= 50000 ? noise(i, c) : 0.0f; };
        Rig off, on;
        auto g = chop();
        g.trigger = TranceGate::Input;
        g.thresholdDb = -30.0f;
        apply(on.p, g);
        const auto read = asRead(on.p);
        off.in = on.in = burst;
        off.render(72000, 512); on.render(72000, 512);
        TranceGate core;
        core.prepare(48000.0);
        auto l = off.out[0], r = off.out[1];
        size_t at = 0;
        for (size_t b = 0; b < on.sizes.size(); ++b) {
            core.process(l.data() + at, r.data() + at, nullptr, on.sizes[b], read, on.seen[b]);
            at += static_cast<size_t>(on.sizes[b]);
        }
        check(l == on.out[0] && r == on.out[1], "I1 Input: chain = core on the audio at the gate (key = that audio)");
        // step 2 (level 0) starts 6000 samples after the attack; the attack arrives at the gate L samples late
        const size_t start = 20000 + static_cast<size_t>(on.latency());
        size_t firstChange = 0;
        for (size_t n = start; n < l.size() && firstChange == 0; ++n)
            if (on.out[0][n] != off.out[0][n]) firstChange = n;
        check(firstChange >= start + 6000 && firstChange <= start + 6002, "I2 Input: the pattern starts on the attack",
              "first change " + juce::String(static_cast<int>(firstChange - start)) + " samples after it, step = 6000");
    }

    // ---------------- switching and editing without clicks ----------------
    // Bound, written before the first run: slope of the input sine + one sample of a 2 ms ramp of the gain (attack,
    // release) + one sample of the 5 ms on / off ramp, times 1.02. A hard switch would step by up to 0.25.
    {
        const double bound = 1.02 * (0.25 * 2.0 * kPi * 197.0 / 48000.0 + 0.25 / 96.0 + 0.25 / 240.0);
        TranceGate::Params base;
        base.on = true; base.attackMs = base.releaseMs = 2.0f; base.rate = TranceGate::ThirtySecond;
        auto with = [&](auto change) { auto s = base; change(s); return s; };
        const std::vector<std::pair<juce::String, TranceGate::Params>> others = {
            {"on / off", with([](TranceGate::Params& s) { s.on = false; })},
            {"16 / 32 steps", with([](TranceGate::Params& s) { s.steps = 32; for (int i = 16; i < 32; ++i) s.level[i] = 0.0f; })},
            {"rate", with([](TranceGate::Params& s) { s.rate = TranceGate::Eighth; })},
            {"trigger", with([](TranceGate::Params& s) { s.trigger = TranceGate::Input; })},
            {"swing 0 / 75", with([](TranceGate::Params& s) { s.swing = 75.0f; })},
            {"mix 100 / 0", with([](TranceGate::Params& s) { s.mix = 0.0f; })},
            {"step edits", with([](TranceGate::Params& s) { for (float& v : s.level) v = 1.0f - v; })},
        };
        for (const auto& [name, other] : others)
            for (int every : {23, 2}) {
                Rig r;
                r.in = [](long long i, int) { return static_cast<float>(0.25 * std::sin(2.0 * kPi * 197.0 * static_cast<double>(i) / 48000.0)); };
                for (int b = 0; b < 700; ++b) {
                    if (b % every == 0) apply(r.p, (b / every) % 2 == 0 ? base : other);
                    r.run(256);
                }
                check(maxStep(r.out[0]) <= bound, "K " + name + " every " + juce::String(every) + " blocks",
                      "step " + sci(maxStep(r.out[0])) + ", bound " + sci(bound));
            }
        Rig r;
        r.in = [](long long i, int) { return static_cast<float>(0.25 * std::sin(2.0 * kPi * 197.0 * static_cast<double>(i) / 48000.0)); };
        apply(r.p, base);
        for (int b = 0; b < 700; ++b) {
            if (b % 23 == 0) set(r.p, P::kPitchSecOn, (b / 23) % 2 == 0 ? 1.0f : 0.0f);
            r.run(256);
        }
        check(maxStep(r.out[0]) <= bound, "K section on / off", "step " + sci(maxStep(r.out[0])) + ", bound " + sci(bound));
    }

    // ---------------- interruptions ----------------
    {
        auto g = chop();
        auto compare = [&](const juce::String& name, const std::function<void(Rig&)>& stop, const std::function<void(Rig&)>& resume) {
            Rig used, ref;
            apply(used.p, g); apply(ref.p, g);
            used.render(24000, 512); ref.render(24000, 512);
            stop(used);
            used.render(24064, 512); ref.render(24064, 512);
            resume(used);
            const size_t from = used.out[0].size() + 512;
            used.render(48128, 512); ref.render(48128, 512);
            bool equal = true;
            for (size_t i = from; i < used.out[0].size(); ++i) equal = equal && used.out[0][i] == ref.out[0][i];
            check(equal, name);
        };
        compare("S1 off and on again: the pattern is where the song is", [](Rig& r) { set(r.p, P::kTgOn, 0.0f); },
                [](Rig& r) { set(r.p, P::kTgOn, 1.0f); });
        compare("S2 section off and on again", [](Rig& r) { set(r.p, P::kPitchSecOn, 0.0f); },
                [](Rig& r) { set(r.p, P::kPitchSecOn, 1.0f); });
        { // tempo change while the tuner mutes: the tempo history has no hole
            Rig off, on;
            apply(on.p, g);
            const auto read = asRead(on.p);
            for (Rig* r : {&off, &on}) {
                hq(*r); r->prepare();
                for (int b = 0; b < 200; ++b) {
                    if (b == 40) set(r->p, P::kTunerMute, 1.0f);
                    if (b == 99) r->head.bpm = 180.0;
                    if (b == 100) set(r->p, P::kTunerMute, 0.0f);
                    r->run(512);
                }
            }
            const double e = error(on, off, patternGain(heard(on, on.latency()), 48000.0, read), 0, 100 * 512 + 64); // the 1 ms ramp from the level frozen by the mute
            check(e < 2.0e-6, "S3 after TUNER MUTE with a tempo change just before unmuting: on the grid", sci(e));
        }
        Rig used, fresh;
        apply(used.p, g); apply(fresh.p, g);
        used.head.ppq = 0.77;
        used.render(30000, 480);
        used.p.releaseResources();
        const bool cleared = used.p.getTranceGateStep() == -1;
        used.prepare();
        used.out[0].clear(); used.out[1].clear(); used.pos = 0; used.head.ppq = 0.0;
        used.render(48000, 512); fresh.render(48000, 512);
        check(cleared && same(used, fresh), "S4 releaseResources + prepareToPlay: like a new instance");
    }

    // ---------------- playhead, status, MIDI, allocation ----------------
    {
        Rig r;
        check(r.p.getTranceGateStep() == -1 && r.p.describeOversampling(BuzzRigProcessor::Area::PreFx) == "-", "U1 off: no step, no status");
        apply(r.p, chop());
        r.render(12800, 512);
        const int expected = static_cast<int>(std::floor((r.song[r.song.size() - 1 - static_cast<size_t>(r.latency())].ppq + 1.0e-9) / 0.25)) % 16;
        check(r.p.getTranceGateStep() == expected, "U2 step shown = step heard", juce::String(r.p.getTranceGateStep()));
        check(r.p.describeOversampling(BuzzRigProcessor::Area::PreFx) == "GATE 1x", "U3 status names the gate");
        set(r.p, P::kCompOn, 1.0f);
        check(r.p.describeOversampling(BuzzRigProcessor::Area::PreFx) == "COMP 1x + GATE 1x", "U4 status names both");

        Rig cc, plain;
        auto all = chop();
        for (float& v : all.level) v = 1.0f;
        apply(cc.p, all);
        cc.p.getMidiLearn().set(20, P::kTgStep[0]);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 0), 0);
        cc.run(512, midi); plain.run(512);
        cc.run(512); plain.run(512);
        check(!same(cc, plain), "U5 a learned CC moves a step level before it is published");

        Rig x(48000.0, 64);
        apply(x.p, chop());
        x.run(64);
        for (auto& ch : x.out) ch.reserve(1u << 20);
        x.sizes.reserve(1024); x.seen.reserve(1024); x.song.reserve(1u << 20);
        x.head.looping = true; x.head.loopStart = 0.0; x.head.loopEnd = 1.3;
        g_allocs = 0;
        for (int i = 0; i < 120; ++i) {
            auto g = chop(i % 4);
            g.steps = i % 2 == 0 ? 16 : 32; g.trigger = i % 7 == 0 ? 1 : 0; g.swing = static_cast<float>(i % 75);
            g.on = i % 11 != 0;
            apply(x.p, g);
            set(x.p, P::kPitchSecOn, i % 13 == 0 ? 0.0f : 1.0f);
            set(x.p, P::kTunerMute, i % 17 == 0 ? 1.0f : 0.0f);
            x.head.bpm = 60.0 + i;
            x.run(i % 2 == 0 ? 64 : 4096);
        }
        check(g_allocs.load() == 0, "A1 no operator new in processBlock with the gate on", juce::String(g_allocs.load()));
        bool finite = true;
        for (const auto& ch : x.out)
            for (float v : ch) finite = finite && std::isfinite(v);
        check(finite, "A2 finite output");
    }

    // ---------------- state and presets ----------------
    {
        BuzzRigProcessor a, b;
        auto g = chop(TranceGate::SixteenthTriplet);
        g.steps = 32; g.attackMs = 33.3f; g.releaseMs = 120.0f; g.swing = 41.0f; g.mix = 63.0f; g.trigger = 1; g.thresholdDb = -44.5f;
        for (int i = 0; i < 32; ++i) g.level[i] = static_cast<float>(i) / 31.0f;
        apply(a, g);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        bool values = true;
        for (const auto& id : ids()) values = values && get(a, id.toRawUTF8()) == get(b, id.toRawUTF8());
        check(values && stateOf(b) == saved, "V1 save -> load -> save is identical");

        Rig used, fresh;
        const auto current = stateOf(fresh.p);
        auto xml = juce::AudioProcessor::getXmlFromBinary(current.getData(), static_cast<int>(current.getSize()));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->hasTagName("PARAM") && e->getStringAttribute("id").startsWith("tg")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        apply(used.p, g);
        used.p.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        bool defaults = true;
        for (const auto& id : ids()) {
            auto* q = used.p.getAPVTS().getParameter(id);
            defaults = defaults && std::abs(q->getValue() - q->getDefaultValue()) < 1.0e-6f;
        }
        check(removed == 41 && defaults, "V2 old session: all 41 back to defaults, gate off", juce::String(removed));
        used.prepare(); fresh.prepare();
        used.render(24000, 512); fresh.render(24000, 512);
        check(same(used, fresh), "V3 after the old session the sound equals a fresh instance");

        BuzzRigProcessor c;
        bool presets = true, pattern = true;
        for (int i = 0; i < c.getNumPrograms(); ++i) {
            apply(c, g);
            c.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            presets = presets && get(c, P::kTgOn) == get(fresh, P::kTgOn) && (i >= 9 || get(c, P::kTgOn) < 0.5f);
            for (const char* id : P::kTgStep) pattern = pattern && get(c, id) == get(fresh, id);
        }
        check(presets && pattern, "V4 every factory preset sets the gate and the pattern itself, the first nine turn it off");
    }

    // ---------------- editor ----------------
    {
        Rig rig;
        auto& p = rig.p;
        const auto before = stateOf(p);
        auto editor = std::make_unique<BuzzRigEditor>(p);
        auto tick = [&] { ((juce::Timer*) editor.get())->timerCallback(); };
        const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
        if (argc > 1) shots.createDirectory();
        auto png = [&](const juce::String& name) {
            if (argc <= 1) return;
            tick();
            const auto f = shots.getChildFile(name + ".png");
            f.deleteFile();
            juce::FileOutputStream out(f);
            juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f), out);
        };
        buzzrig::SignalChainNavBar* nav = nullptr;
        buzzrig::MidiLearnLayer* layer = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* n = dynamic_cast<buzzrig::SignalChainNavBar*>(child)) nav = n;
                if (auto* l = dynamic_cast<buzzrig::MidiLearnLayer*>(child)) layer = l;
                find(*child);
            }
        };
        find(*editor);
        nav->onSelectTab(buzzrig::SignalChainNavBar::PreFx);
        // 16-ui-gate: the card is shown in place of the pedals on request
        if (auto* show = dynamic_cast<juce::Button*>(byId(*editor, "toTrance")); show != nullptr && show->onClick) show->onClick();
        bool found = true;
        for (const auto& id : ids())
            if (!id.startsWith("tgStep") || id == P::kTgSteps)
                found = found && byId(*editor, id) != nullptr && shown(byId(*editor, id), editor.get());
        auto* steps = dynamic_cast<buzzrig::TranceGateSteps*>(byId(*editor, "tgStepEditor"));
        check(found && steps != nullptr && shown(steps, editor.get()), "E1 one visible control per tg parameter and the step editor on PRE-FX");
        tick();
        check(stateOf(p) == before, "E2 opening the page leaves the state byte-identical");
        if (found && steps != nullptr) {
            auto* thresh = byId(*editor, P::kTgThresh);
            check(!thresh->isEnabled() && !steps->isActive(), "E3 off + Host: THRESHOLD disabled, steps greyed");
            png("tg-off");

            struct Gestures : juce::AudioProcessorParameter::Listener {
                int begun = 0, ended = 0;
                void parameterValueChanged(int, float) override {}
                void parameterGestureChanged(int, bool starting) override { starting ? ++begun : ++ended; }
            } gestures;
            for (auto* id : P::kTgStep) p.getAPVTS().getParameter(id)->addListener(&gestures);
            auto event = [&](int step, float level, int clicks = 1) {
                const auto t = steps->trackBounds(step);
                const juce::Point<float> at{t.getCentreX(), t.getBottom() - level * t.getHeight()};
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                                        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                        steps, steps, now, at, now, clicks, false);
            };
            steps->mouseDown(event(2, 0.5f));
            steps->mouseDrag(event(6, 0.5f));
            steps->mouseUp(event(6, 0.5f));
            bool painted = true;
            for (int i = 2; i <= 6; ++i) painted = painted && std::abs(get(p, P::kTgStep[i]) - 0.5f) < 0.05f;
            check(painted && gestures.begun == 5 && gestures.ended == 5, "E4 a sideways drag writes every step, one gesture each",
                  juce::String(gestures.begun) + " / " + juce::String(gestures.ended));
            steps->mouseDown(event(9, 0.8f));
            nav->onSelectTab(buzzrig::SignalChainNavBar::Amp);
            check(gestures.begun == 6 && gestures.ended == 6, "E5 leaving the page during a drag ends the gesture");
            set(p, P::kTgStep[0], 0.3f);
            nav->onSelectTab(buzzrig::SignalChainNavBar::PreFx);
            check(std::abs(steps->getLevel(0) - 0.3f) < 1.0e-4f, "E6 the editor shows the parameter as soon as the page is shown");

            apply(p, TranceGate::Params{});
            set(p, P::kTgOn, 1.0f);
            set(p, P::kCompOn, 1.0f);
            rig.render(16384, 512);
            tick();
            check(steps->isActive() && steps->getPlayhead() == p.getTranceGateStep() && steps->getPlayhead() >= 0,
                  "E7 on: playhead from the processor", juce::String(steps->getPlayhead()));
            png("tg-on-playhead");
            auto* box = dynamic_cast<juce::ComboBox*>(byId(*editor, P::kTgSteps));
            box->setSelectedId(2, juce::sendNotificationSync);
            tick();
            check(get(p, P::kTgSteps) >= 0.5f && steps->getSteps() == 32, "E8 STEPS writes the parameter and shows 32");
            png("tg-32-steps");
            set(p, P::kTgTrigger, 1.0f);
            tick();
            check(thresh->isEnabled(), "E9 Input: THRESHOLD enabled");
            rig.in = [](long long i, int c) { return i % 24000 < 12000 ? noise(i, c) : 0.0f; };
            rig.render(48000, 512);
            png("tg-input-trigger");

            auto* learn = dynamic_cast<juce::Button*>(byId(*editor, "midiLearn"));
            learn->setToggleState(true, juce::dontSendNotification);
            learn->onClick();
            int stepTargets = 0;
            for (const auto& t : layer->targets()) stepTargets += t.paramId.startsWith("tgStep") && t.paramId != P::kTgSteps;
            check(stepTargets == 32, "E10 MIDI Learn frames every shown step", juce::String(stepTargets));
            png("tg-midi-learn");
            learn->setToggleState(false, juce::dontSendNotification);
            learn->onClick();

            set(p, P::kPitchSecOn, 0.0f);
            tick();
            check(!steps->isActive() && steps->getPlayhead() == -1, "E11 section off: greyed, no playhead");
            png("tg-section-off");
            set(p, P::kPitchSecOn, 1.0f);
            set(p, P::kTgTrigger, 0.0f);
            editor->setSize(BuzzRigEditor::kBaseWidth * 3 / 2, BuzzRigEditor::kBaseHeight * 3 / 2);
            p.setUiScalePercent(150);
            editor->setUiScale(150);
            png("tg-150");
            editor->setUiScale(100);
            nav->onSelectTab(buzzrig::SignalChainNavBar::Pitch);
            png("pitch-label");
            nav->onSelectTab(buzzrig::SignalChainNavBar::PreFx);
            gestures.begun = gestures.ended = 0;
            steps->mouseDown(event(1, 0.6f));
            for (auto* id : P::kTgStep) p.getAPVTS().getParameter(id)->removeListener(&gestures);
            for (auto* id : P::kTgStep) p.getAPVTS().getParameter(id)->addListener(&gestures);
            editor.reset();
            check(gestures.ended == 1, "E12 closing the window during a drag ends the gesture", juce::String(gestures.ended));
            for (auto* id : P::kTgStep) p.getAPVTS().getParameter(id)->removeListener(&gestures);
        }
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
