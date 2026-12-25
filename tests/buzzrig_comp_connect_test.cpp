// buzzrig_comp_connect_test — v3 card 10-comp-connect: the InputComp core inside the real BuzzRigProcessor and editor,
// headless.
//
// Method: every other stage is switched off, so the output with the compressor off is the delayed (and Chug processed)
// input, and the output with it on must be the core applied to that.
//
// Acceptance bounds, fixed before the first run:
//   * off, mix 0 and section off: bit-identical to the instance with the compressor off;
//   * chain = core(off output) bit for bit, also with Chug working in front; with WOW on: WOW(core(x));
//   * after an interruption the output is bit-identical to an instance that had never compressed;
//   * switching: see the bound at the K block;
//   * meter within 0.5 dB of the static curve on a steady sine, 0 when off;
//   * latency unchanged; no operator new in processBlock with the compressor on.
// Optional argv[1]: directory for PNG snapshots. Exit code 0 = all PASS.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::InputComp;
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
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

struct PlayHead : juce::AudioPlayHead {
    double bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo i;
        i.setIsPlaying(true);
        i.setBpm(bpm);
        return i;
    }
};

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
    std::function<float(long long, int)> in; // input by sample and channel; empty = 197 Hz sine

    Rig(double sampleRate = 48000.0, int block = 512, bool monoBus = false) : sr(sampleRate), prepared(block), mono(monoBus) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        for (auto* id : {P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kDoublerOn,
                         P::kWowOn, P::kOctOn, P::kCompOn})
            set(p, id, 0.0f);
        set(p, P::kSecPreFxOn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        p.setRateAndBufferSizeDetails(sr, prepared);
        p.prepareToPlay(sr, prepared);
        p.setPlayHead(&head);
    }
    ~Rig() { p.setPlayHead(nullptr); }
    void run(int n) {
        const int chans = mono ? p.getTotalNumOutputChannels() : 2;
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i)
                buf.setSample(c, i, in ? in(pos + i, c)
                                       : 0.25f * static_cast<float>(std::sin(2.0 * kPi * 197.0 * static_cast<double>(pos + i) / sr)));
        p.setPlayHead(useHead ? &head : nullptr);
        sizes.push_back(n);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c)
            out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
    }
    void render(int total, int block) {
        for (int done = 0; done < total; done += block) run(std::min(block, total - done));
    }
};

bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }

float noise(long long i, int c) {
    auto x = static_cast<unsigned long long>(i * 2 + c) * 0x9E3779B97F4A7C15ull;
    x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 32;
    return 0.25f * (static_cast<float>(x & 0xffffu) / 32768.0f - 1.0f);
}
double db(double v) { return v > 0.0 ? 20.0 * std::log10(v) : -240.0; }

double maxStep(const std::vector<float>& v, size_t from = 0) {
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
const char* kIds[] = {P::kCompOn, P::kCompMode, P::kCompThresh, P::kCompRatio, P::kCompAttack, P::kCompRelease,
                      P::kCompMix, P::kCompMakeup};

void apply(BuzzRigProcessor& p, const InputComp::Parameters& c) {
    set(p, P::kCompOn, c.bypass ? 0.0f : 1.0f);
    set(p, P::kCompMode, c.mode == InputComp::Mode::Opt ? 1.0f : 0.0f);
    set(p, P::kCompThresh, c.thresholdDb);
    set(p, P::kCompRatio, c.ratio);
    set(p, P::kCompAttack, c.attackMs);
    set(p, P::kCompRelease, c.releaseMs);
    set(p, P::kCompMix, c.mixPercent);
    set(p, P::kCompMakeup, c.makeupDb);
}
// The values the processor really reads (skewed ranges: a float round trip need not be exact).
InputComp::Parameters asRead(BuzzRigProcessor& p) {
    InputComp::Parameters c;
    c.mode = get(p, P::kCompMode) >= 0.5f ? InputComp::Mode::Opt : InputComp::Mode::VCA;
    c.thresholdDb = get(p, P::kCompThresh);
    c.ratio = get(p, P::kCompRatio);
    c.attackMs = get(p, P::kCompAttack);
    c.releaseMs = get(p, P::kCompRelease);
    c.mixPercent = get(p, P::kCompMix);
    c.makeupDb = get(p, P::kCompMakeup);
    return c;
}
InputComp::Parameters comp(float thresh = -30.0f, float ratio = 8.0f, float mix = 100.0f, float attack = 5.0f,
                           float release = 100.0f, float makeup = 0.0f, InputComp::Mode mode = InputComp::Mode::VCA) {
    InputComp::Parameters c;
    c.mode = mode; c.thresholdDb = thresh; c.ratio = ratio; c.mixPercent = mix;
    c.attackMs = attack; c.releaseMs = release; c.makeupDb = makeup;
    return c;
}

// The core run offline over a recorded output, in the host's blocks.
void applyCore(std::vector<float>& l, std::vector<float>& r, const std::vector<int>& sizes, double sr,
               const InputComp::Parameters& prm) {
    InputComp core;
    core.prepare(sr);
    core.setParameters(prm);
    core.reset();
    size_t at = 0;
    for (int n : sizes) {
        float* io[2] = {l.data() + at, r.empty() ? nullptr : r.data() + at};
        core.process(io, r.empty() ? 1 : 2, n);
        at += static_cast<size_t>(n);
    }
}
bool equalsCore(const Rig& on, const Rig& off, const InputComp::Parameters& prm) {
    auto l = off.out[0], r = off.out[1];
    applyCore(l, r, on.sizes, on.sr, prm);
    return l == on.out[0] && r == on.out[1];
}
// Loud / quiet bursts every 100 ms: the compressor attacks and releases all the time.
float bursts(long long i, int c) {
    const float level = (i / 4800) % 2 == 0 ? 0.6f : 0.04f;
    return level * static_cast<float>(std::sin(2.0 * kPi * (c == 0 ? 110.0 : 146.0) * static_cast<double>(i) / 48000.0));
}
float sine(long long i, double sr, double amp) {
    return static_cast<float>(amp * std::sin(2.0 * kPi * 197.0 * static_cast<double>(i) / sr));
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    // ---------------- parameters ----------------
    {
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        const int n = all.size();
        int first = -1;
        for (int i = 0; i < n && first < 0; ++i)
            if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); w && w->paramID == kIds[0]) first = i;
        bool block = first > 0 && first + 8 <= n, hint = block;
        for (int i = 0; block && i < 8; ++i) {
            auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[first + i]);
            block = w && w->paramID == kIds[i];
            hint = hint && w && w->getVersionHint() == 6;
        }
        auto* before = block ? dynamic_cast<juce::AudioProcessorParameterWithID*>(all[first - 1]) : nullptr;
        check(block && before != nullptr && before->paramID == P::kRdlHighCut,
              "P1 the eight comp ids are contiguous, in card order, right after the rdl ids");
        check(hint, "P2 version hint 6");
        auto* mode = dynamic_cast<juce::AudioParameterChoice*>(p.getAPVTS().getParameter(P::kCompMode));
        check(mode && mode->choices == juce::StringArray{"VCA", "Opt"}, "P3 mode choices");
        auto def = [&](const char* id) { auto* q = p.getAPVTS().getParameter(id); return q->convertFrom0to1(q->getDefaultValue()); };
        auto near = [](float a, float b) { return std::abs(a - b) < 1.0e-4f; };
        check(near(def(P::kCompOn), 0) && near(def(P::kCompMode), 0) && near(def(P::kCompThresh), -24) && near(def(P::kCompRatio), 4)
                  && near(def(P::kCompAttack), 10) && near(def(P::kCompRelease), 100) && near(def(P::kCompMix), 50)
                  && near(def(P::kCompMakeup), 0), "P4 defaults");
        auto range = [&](const char* id, float lo, float hi) { const auto r = p.getAPVTS().getParameterRange(id); return r.start == lo && r.end == hi; };
        check(range(P::kCompThresh, -60, 0) && range(P::kCompRatio, 1, 20) && range(P::kCompAttack, 0.1f, 100)
                  && range(P::kCompRelease, 10, 1000) && range(P::kCompMix, 0, 100) && range(P::kCompMakeup, -12, 12), "P5 ranges");
    }

    // ---------------- transparency and placement: rates, blocks, buses ----------------
    {
        int cases = 0, offOk = 0, mixOk = 0, sectionOk = 0, coreOk = 0, latOk = 0;
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (bool mono : {false, true})
                for (int block : {1, 64, 512, 4096, 1500}) {
                    const int prepared = block == 1500 ? 64 : block; // 1500: longer than prepared
                    const int total = block == 1 ? 8000 : 24000;
                    ++cases;
                    Rig off(sr, prepared, mono), quiet(sr, prepared, mono), mix0(sr, prepared, mono),
                        section(sr, prepared, mono), on(sr, prepared, mono);
                    apply(quiet.p, comp(-50.0f, 20.0f, 100.0f, 0.1f, 10.0f, 12.0f));
                    set(quiet.p, P::kCompOn, 0.0f);
                    apply(mix0.p, comp(-50.0f, 20.0f, 0.0f, 0.1f, 10.0f, 12.0f));
                    apply(section.p, comp(-50.0f, 20.0f, 100.0f, 0.1f, 10.0f, 12.0f));
                    set(section.p, P::kSecPreFxOn, 0.0f);
                    apply(on.p, comp(-30.0f, 8.0f, 70.0f, 2.0f, 50.0f, 3.0f, block == 64 ? InputComp::Mode::Opt : InputComp::Mode::VCA));
                    const auto prm = asRead(on.p);
                    for (Rig* r : {&off, &quiet, &mix0, &section, &on}) r->render(total, block);
                    offOk += same(off, quiet);
                    mixOk += same(off, mix0);
                    sectionOk += same(off, section);
                    coreOk += equalsCore(on, off, prm) && !same(off, on);
                    latOk += on.p.getLatencySamples() == off.p.getLatencySamples();
                }
        const auto n = " of " + juce::String(cases);
        check(offOk == cases, "C1 off (other comp values set) is bit-identical (44.1/48/96, mono/stereo, blocks 1/64/512/4096/1500>64)",
              juce::String(offOk) + n);
        check(mixOk == cases, "C2 mix 0 is bit-identical", juce::String(mixOk) + n);
        check(sectionOk == cases, "C3 section off is bit-identical", juce::String(sectionOk) + n);
        check(coreOk == cases, "C4 on: chain = core(off output), and it is audible", juce::String(coreOk) + n);
        check(latOk == cases, "C5 reported latency unchanged", juce::String(latOk) + n);
    }
    { // after Chug: the core runs on what Chug made
        Rig plain, off, on;
        for (Rig* r : {&plain, &off, &on}) r->in = bursts;
        set(off.p, P::kChug, 100.0f);
        set(on.p, P::kChug, 100.0f);
        apply(on.p, comp());
        const auto prm = asRead(on.p);
        for (Rig* r : {&plain, &off, &on}) r->render(48000, 512);
        check(!same(plain, off) && equalsCore(on, off, prm), "C6 with Chug working: output = core(Chug output)");
    }
    { // before WOW: compressing then pitching = pitching the offline compressed input
        Rig on, pre, post;
        std::vector<float> l(48000), r(48000);
        for (int i = 0; i < 48000; ++i) { l[static_cast<size_t>(i)] = bursts(i, 0); r[static_cast<size_t>(i)] = l[static_cast<size_t>(i)]; }
        apply(on.p, comp());
        const auto prm = asRead(on.p);
        applyCore(l, r, std::vector<int>(48000 / 480, 480), 48000.0, prm);
        on.in = [](long long i, int) { return bursts(i, 0); };
        pre.in = [&l](long long i, int) { return l[static_cast<size_t>(i)]; };
        post.in = on.in;
        for (Rig* x : {&on, &pre, &post}) {
            set(x->p, P::kWowOn, 1.0f);
            set(x->p, P::kWowMode, 1.0f);
            set(x->p, P::kWowPedal, 100.0f);
            set(x->p, P::kWowMix, 100.0f);
            x->render(48000, 480);
        }
        auto after = post.out[0], afterR = post.out[1];
        applyCore(after, afterR, post.sizes, 48000.0, prm);
        check(on.out[0] == pre.out[0] && on.out[1] == pre.out[1], "C7 with WOW on: output = WOW(core(input))");
        check(on.out[0] != after, "C7b and not core(WOW(input))");
    }

    // ---------------- stereo link ----------------
    {
        auto uneven = [](long long i, int c) { return sine(i, 48000.0, c == 0 ? 0.6 : 0.02); };
        Rig off, on;
        for (Rig* r : {&off, &on}) { set(r->p, P::kStereoIn, 1.0f); r->in = uneven; }
        apply(on.p, comp());
        const auto prm = asRead(on.p);
        off.render(48000, 512); on.render(48000, 512);
        double quietPeakOff = 0.0, quietPeakOn = 0.0;
        for (size_t i = 24000; i < 48000; ++i) {
            quietPeakOff = std::max(quietPeakOff, static_cast<double>(std::abs(off.out[1][i])));
            quietPeakOn = std::max(quietPeakOn, static_cast<double>(std::abs(on.out[1][i])));
        }
        check(equalsCore(on, off, prm), "M1 Stereo In: output = two-channel core");
        check(db(quietPeakOff / quietPeakOn) > 10.0, "M2 Stereo In: the quiet right channel follows the loud left one",
              juce::String(db(quietPeakOff / quietPeakOn), 1) + " dB");
        Rig folded, mono(48000.0, 512, true);
        apply(folded.p, comp()); apply(mono.p, comp());
        folded.in = bursts;
        mono.in = [](long long i, int) { return 0.5f * (bursts(i, 0) + bursts(i, 1)); };
        folded.render(48000, 512); mono.render(48000, 512);
        check(folded.out[0] == folded.out[1], "M3 mono mode on a stereo bus: both outputs identical");
        check(mono.out[0] == folded.out[0], "M4 mono bus = mono mode");
    }

    // ---------------- nothing old is heard after an interruption ----------------
    {
        // 1 s loud into Opt with a long release, then a gap without the compressor, then on again. The reference
        // gets the same input but the compressor is first switched on at the same moment.
        auto in = [](long long i, int) { return sine(i, 48000.0, i < 48000 ? 0.8 : 0.1); };
        const auto heavy = comp(-40.0f, 20.0f, 100.0f, 1.0f, 1000.0f, 0.0f, InputComp::Mode::Opt);
        auto run = [&](const std::function<void(Rig&)>& stop, const std::function<void(Rig&)>& resume, int gap) {
            Rig used, fresh;
            used.in = in; fresh.in = in;
            apply(used.p, heavy);
            apply(fresh.p, heavy);
            set(fresh.p, P::kCompOn, 0.0f);
            used.render(48000, 480); fresh.render(48000, 480);
            stop(used);
            used.render(gap, 480); fresh.render(gap, 480);
            resume(used);
            set(fresh.p, P::kCompOn, 1.0f);
            set(fresh.p, P::kSecPreFxOn, 1.0f);
            const auto from = used.out[0].size();
            used.render(48000, 480); fresh.render(48000, 480);
            double worst = 0.0;
            for (size_t i = from; i < used.out[0].size(); ++i)
                worst = std::max(worst, static_cast<double>(std::abs(used.out[0][i] - fresh.out[0][i])));
            return worst;
        };
        auto none = [](Rig&) {};
        check(run(none, none, 4800) > 0.001, "R0 control: without an interruption the old reduction is still heard");
        auto same0 = [&](const juce::String& name, double d) { check(d == 0.0, name, "max difference " + sci(d)); };
        same0("R1 compOn off for 100 ms, on again", run([](Rig& r) { set(r.p, P::kCompOn, 0.0f); },
                                                        [](Rig& r) { set(r.p, P::kCompOn, 1.0f); }, 4800));
        same0("R2 section off for 100 ms, on again", run([](Rig& r) { set(r.p, P::kSecPreFxOn, 0.0f); },
                                                         [](Rig& r) { set(r.p, P::kSecPreFxOn, 1.0f); }, 4800));
        { // releaseResources + prepareToPlay: like a new instance
            Rig used, fresh;
            apply(used.p, heavy); apply(fresh.p, heavy);
            used.in = [](long long i, int) { return sine(i, 48000.0, 0.8); };
            used.render(48000, 480);
            used.p.releaseResources();
            const bool cleared = used.p.getCompReductionDb() == 0.0f;
            used.p.prepareToPlay(48000.0, 512);
            used.out[0].clear(); used.out[1].clear(); used.pos = 0;
            used.in = {}; used.render(24000, 512); fresh.render(24000, 512);
            check(cleared && same(used, fresh), "R3 releaseResources + prepareToPlay: meter 0, sound of a new instance");
        }
    }

    // ---------------- switching without clicks ----------------
    // Bound, written before the first run: 1.25 x slope of the input sine x the larger makeup gain of the two settings
    // (the compressor only attenuates otherwise); a hard switch of the reduction would step by more than 0.1.
    {
        struct Setting { InputComp::Parameters c; bool section; };
        const double slope = 0.25 * 2.0 * kPi * 197.0 / 48000.0;
        auto limit = [slope](const Setting& s) { return 1.25 * slope * std::max(1.0, std::pow(10.0, s.c.makeupDb / 20.0)); };
        const Setting base{comp(-36.0f, 8.0f, 100.0f, 10.0f, 100.0f), true};
        auto with = [&](auto change) { Setting s = base; change(s); return s; };
        const std::vector<std::pair<juce::String, Setting>> others = {
            {"on / off", with([](Setting& s) { s.c.bypass = true; })},
            {"section on / off", with([](Setting& s) { s.section = false; })},
            {"VCA / Opt", with([](Setting& s) { s.c.mode = InputComp::Mode::Opt; })},
            {"threshold -36 / 0 dB", with([](Setting& s) { s.c.thresholdDb = 0.0f; })},
            {"ratio 8 / 1", with([](Setting& s) { s.c.ratio = 1.0f; })},
            {"attack 10 / 100 ms", with([](Setting& s) { s.c.attackMs = 100.0f; })},
            {"release 100 / 1000 ms", with([](Setting& s) { s.c.releaseMs = 1000.0f; })},
            {"mix 100 / 0 %", with([](Setting& s) { s.c.mixPercent = 0.0f; })},
            {"makeup 0 / +12 dB", with([](Setting& s) { s.c.makeupDb = 12.0f; })},
        };
        for (const auto& [name, other] : others)
            for (int every : {23, 2}) { // 2 blocks of 256 = 10.7 ms: shorter than the 15 ms fade
                Rig r;
                for (int b = 0; b < 700; ++b) {
                    if (b % every == 0) {
                        const auto& s = (b / every) % 2 == 0 ? base : other;
                        apply(r.p, s.c);
                        set(r.p, P::kSecPreFxOn, s.section ? 1.0f : 0.0f);
                    }
                    r.run(256);
                }
                const double bound = std::max(limit(base), limit(other));
                const double step = std::max(maxStep(r.out[0]), maxStep(r.out[1]));
                check(step <= bound, "K switching " + name + " every " + juce::String(every) + " blocks",
                      "step " + sci(step) + ", bound " + sci(bound));
            }
    }

    // ---------------- meter, overload, status, latency ----------------
    {
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (int block : {1, 64, 512, 4096}) {
                Rig r(sr, block);
                apply(r.p, comp(-30.0f, 4.0f, 100.0f, 0.1f, 1000.0f));
                r.in = [sr](long long i, int) { return sine(i, sr, 0.5); };
                r.render(static_cast<int>(sr / 2), block);
                const float want = InputComp::staticReductionDb(20.0f * std::log10(0.5f), -30.0f, 4.0f);
                const float got = r.p.getCompReductionDb();
                check(std::abs(got - want) < 0.5f, "G1 meter on a -6 dBFS sine, " + juce::String(sr / 1000.0, 1) + " kHz, block "
                          + juce::String(block), juce::String(got, 2) + " dB, curve " + juce::String(want, 2));
            }
        Rig r(48000.0, 4096);
        apply(r.p, comp(-40.0f, 20.0f, 100.0f, 0.1f, 10.0f));
        r.in = [](long long i, int) { return i < 1024 ? sine(i, 48000.0, 0.8) : 0.0f; };
        r.run(4096);
        check(r.p.getCompReductionDb() > 25.0f, "G2 the meter holds the largest reduction of the block",
              juce::String(r.p.getCompReductionDb(), 1) + " dB");
        r.run(4096);
        r.run(4096);
        check(r.p.getCompReductionDb() < 0.1f, "G3 and returns to 0 in silence", sci(r.p.getCompReductionDb()));
        r.in = [](long long i, int) { return sine(i, 48000.0, 0.8); };
        r.render(16384, 4096);
        set(r.p, P::kCompOn, 0.0f);
        r.run(64);
        check(r.p.getCompReductionDb() == 0.0f, "G4 meter 0 as soon as it is off (also during the fade)");
        r.render(16384, 4096);
        set(r.p, P::kCompOn, 1.0f);
        r.render(16384, 4096);
        set(r.p, P::kSecPreFxOn, 0.0f);
        r.render(16384, 4096);
        check(r.p.getCompReductionDb() == 0.0f, "G5 meter 0 with the section off");

        auto over = [](float amp, bool on, bool section) {
            Rig x;
            apply(x.p, comp());
            set(x.p, P::kCompOn, on ? 1.0f : 0.0f);
            set(x.p, P::kSecPreFxOn, section ? 1.0f : 0.0f);
            x.in = [amp](long long i, int) { return sine(i, 48000.0, amp); };
            x.render(9600, 512);
            const bool first = x.p.takeCompOverload();
            return std::make_pair(first, x.p.takeCompOverload());
        };
        check(over(1.2f, true, true) == std::make_pair(true, false), "G6 input above 0 dBFS: overload, cleared by reading");
        check(!over(0.99f, true, true).first, "G7 0.99 peak: no overload (although above the threshold)");
        check(!over(1.2f, false, true).first && !over(1.2f, true, false).first, "G8 off or section off: no overload");

        Rig s;
        const int lat = s.p.getLatencySamples();
        check(s.p.describeOversampling(BuzzRigProcessor::Area::PreFx) == "-", "S0 status: nothing while off");
        apply(s.p, comp());
        s.run(512);
        s.p.performHousekeeping();
        check(s.p.describeOversampling(BuzzRigProcessor::Area::PreFx) == "COMP 1x", "S0b status names the compressor");
        set(s.p, P::kSecPreFxOn, 0.0f);
        check(s.p.describeOversampling(BuzzRigProcessor::Area::PreFx) == "SECTION OFF", "S0c status: section off");
        check(s.p.getLatencySamples() == lat, "L1 latency unchanged", juce::String(lat));
    }

    // ---------------- no allocation, finite output ----------------
    {
        Rig r(48000.0, 64);
        apply(r.p, comp());
        r.run(64);
        for (auto& ch : r.out) ch.reserve(1u << 20);
        r.sizes.reserve(1024);
        r.in = [](long long i, int c) { return 6.0f * noise(i, c); };
        g_allocs = 0;
        for (int i = 0; i < 90; ++i) {
            auto s = comp(i % 3 == 0 ? -60.0f : -12.0f, i % 5 == 0 ? 1.0f : 20.0f, i % 7 == 0 ? 0.0f : 100.0f,
                          i % 2 == 0 ? 0.1f : 100.0f, i % 4 == 0 ? 10.0f : 1000.0f, i % 3 == 0 ? 12.0f : -12.0f,
                          i % 2 == 0 ? InputComp::Mode::Opt : InputComp::Mode::VCA);
            s.bypass = i % 11 == 0;
            apply(r.p, s);
            set(r.p, P::kSecPreFxOn, i % 13 == 0 ? 0.0f : 1.0f);
            r.run(i % 2 == 0 ? 64 : 4096);
        }
        check(g_allocs.load() == 0, "A1 no operator new in processBlock with the compressor on", juce::String(g_allocs.load()));
        bool finite = true;
        for (const auto& ch : r.out)
            for (float v : ch) finite = finite && std::isfinite(v);
        check(finite, "A2 finite output at extreme settings");
    }

    // ---------------- state and presets ----------------
    {
        BuzzRigProcessor a, b;
        apply(a, comp(-42.0f, 12.5f, 64.0f, 33.3f, 420.0f, -4.5f, InputComp::Mode::Opt));
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        bool values = true;
        for (auto* id : kIds) values = values && get(a, id) == get(b, id);
        check(values && stateOf(b) == saved, "S1 save -> load -> save is identical");

        Rig live, fresh;
        const auto current = stateOf(fresh.p);
        auto xml = juce::AudioProcessor::getXmlFromBinary(current.getData(), static_cast<int>(current.getSize()));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->hasTagName("PARAM") && e->getStringAttribute("id").startsWith("comp")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        apply(live.p, comp());
        live.render(24000, 512); fresh.render(24000, 512);
        const bool audibleBefore = !same(live, fresh);
        live.p.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        bool defaults = true;
        for (auto* id : kIds) {
            auto* q = live.p.getAPVTS().getParameter(id);
            defaults = defaults && std::abs(q->getValue() - q->getDefaultValue()) < 1.0e-6f;
        }
        check(removed == 8 && audibleBefore && defaults, "S2 old session: all eight back to defaults, compressor off", juce::String(removed));
        live.p.prepareToPlay(48000.0, 512); fresh.p.prepareToPlay(48000.0, 512);
        for (Rig* r : {&live, &fresh}) { r->out[0].clear(); r->out[1].clear(); r->pos = 0; }
        live.render(24000, 512); fresh.render(24000, 512);
        check(same(live, fresh), "S3 after the old session the sound equals a fresh instance");

        BuzzRigProcessor c;
        bool presets = true;
        for (int i = 0; i < c.getNumPrograms(); ++i) {
            set(c, P::kCompOn, 1.0f);
            c.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            presets = presets && get(c, P::kCompOn) == get(fresh, P::kCompOn) && (i >= 9 || (get(c, P::kCompOn) > 0.5f) == (i == 2)); // 2: its peaks, 24-amp-levels
        }
        check(presets, "S4 every factory preset decides about the compressor itself, of the first nine only Frozen Shimmer has it on");
    }

    // ---------------- editor ----------------
    {
        Rig rig;
        auto& p = rig.p;
        const auto before = stateOf(p);
        auto editor = std::make_unique<BuzzRigEditor>(p);
        auto* timer = (juce::Timer*) editor.get(); // the 30 Hz refresh, driven by hand (private base)
        const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
        if (argc > 1) shots.createDirectory();
        auto png = [&](const juce::String& name) {
            if (argc <= 1) return;
            timer->timerCallback();
            const auto f = shots.getChildFile(name + ".png");
            f.deleteFile();
            juce::FileOutputStream out(f);
            juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f), out);
        };
        buzzrig::SignalChainNavBar* nav = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c) {
            for (auto* child : c.getChildren()) {
                if (auto* n = dynamic_cast<buzzrig::SignalChainNavBar*>(child)) nav = n;
                find(*child);
            }
        };
        find(*editor);
        nav->onSelectTab(buzzrig::SignalChainNavBar::PreFx);
        bool found = true;
        for (auto* id : kIds) found = found && byId(*editor, id) != nullptr && shown(byId(*editor, id), editor.get());
        check(found, "E1 one visible control per comp parameter on PRE-FX");
        check(stateOf(p) == before, "E2 opening the page leaves the state byte-identical");
        if (found) {
            png("comp-off");
            apply(p, comp(-30.0f, 4.0f, 100.0f, 1.0f, 300.0f));
            rig.in = [](long long i, int) { return sine(i, 48000.0, 1.2); };
            rig.render(9600, 512);
            png("comp-on-signal");
            set(p, P::kCompMode, 1.0f);
            rig.in = [](long long i, int) { return sine(i, 48000.0, 0.25); };
            rig.render(48000, 512);
            for (int tick = 0; tick < 40; ++tick) timer->timerCallback(); // the 1 s overload hold runs out
            png("comp-opt");
            set(p, P::kSecPreFxOn, 0.0f); rig.render(4800, 512);
            png("comp-section-off");
            set(p, P::kSecPreFxOn, 1.0f); rig.render(48000, 512);
            p.setUiScalePercent(150);
            timer->timerCallback();
            png("comp-150");
            p.setUiScalePercent(100);
            timer->timerCallback();
            dynamic_cast<juce::Button*>(byId(*editor, P::kCompOn))->setToggleState(false, juce::sendNotificationSync);
            dynamic_cast<buzzrig::ModeSwitch*>(byId(*editor, P::kCompMode))->choose(0); // 16-ui-gate: a lever
            check(get(p, P::kCompOn) < 0.5f && get(p, P::kCompMode) < 0.5f, "E3 controls write the parameters");
        }
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
