// buzzrig_tremolo_connect_test — v3 card 23-tremolo: the Tremolo core inside the real BuzzRigProcessor and editor, headless.
//
// Method: every other stage is switched off, so what follows the Tremolo in the chain is an identity. The output with the
// Tremolo on must then be the core applied to the output with it off, and y_on / y_off is the LFO gain.
//
// Acceptance bounds, fixed before the first run:
//   * off, depth 0 and section off: bit-identical to the instance with the Tremolo off;
//   * chain = core(off output) bit for bit at block start transport values;
//   * host sync (23-trance-gate): output sample n is modulated at the position of input sample n - L, where L is the
//     reported latency (the host compensates it), so the LFO is on the grid of the song;
//   * free rate within 0.1 %; sine depth within 0.2 dB; gain against the formula within 1e-4 (10 ms after a
//     transport jump or a change of clock are not judged);
//   * switching: largest step between neighbouring output samples <= 1.25 x the largest step of the two steady
//     settings it connects (197 Hz sine; a preset / state load is a hard reset of the whole POST-FX and is not judged);
//   * latency and tail unchanged; no operator new in processBlock with the Tremolo on.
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
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::HostTransport;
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
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

struct PlayHead : juce::AudioPlayHead {
    bool playing = true, looping = false, hasPpq = true;
    bool straight = false; // offline render: reports the loop, plays through it
    double ppq = 0.0, bpm = 120.0, loopStart = 0.0, loopEnd = 0.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo i;
        i.setIsPlaying(playing);
        i.setIsLooping(looping);
        i.setBpm(bpm);
        if (hasPpq) i.setPpqPosition(ppq);
        if (loopEnd > loopStart) i.setLoopPoints(LoopPoints{loopStart, loopEnd});
        return i;
    }
    void advance(int n, double sr) {
        if (!playing) return;
        ppq += n * bpm / (60.0 * sr);
        if (looping && !straight && ppq >= loopEnd - 1.0e-9) ppq = loopStart + std::fmod(ppq - loopEnd, loopEnd - loopStart);
    }
    HostTransport core(bool offline) const {
        HostTransport t;
        t.playing = playing; t.hasPpq = hasPpq; t.ppq = ppq; t.hasBpm = true; t.bpm = bpm;
        t.looping = looping && !offline; t.loopStart = loopStart; t.loopEnd = loopEnd;
        return t;
    }
};

struct Rig {
    double sr;
    int prepared;
    bool mono;
    BuzzRigProcessor p;
    PlayHead head;
    bool useHead = true;
    bool split = false; // different L / R at the input (Stereo In)
    long long pos = 0;
    std::vector<float> out[2];
    std::vector<HostTransport> seen; // transport of every processed block
    std::vector<int> sizes;

    Rig(double sampleRate = 48000.0, int block = 512, bool monoBus = false) : sr(sampleRate), prepared(block), mono(monoBus) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        for (auto* id : {P::kPreFxSecOn, P::kPitchSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kDlyOn, P::kRevOn,
                         P::kShimmerOn, P::kDoublerOn, P::kTremOn})
            set(p, id, 0.0f);
        set(p, P::kPostFxSecOn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        p.setRateAndBufferSizeDetails(sr, prepared);
        p.prepareToPlay(sr, prepared);
        p.setPlayHead(&head);
    }
    ~Rig() { p.setPlayHead(nullptr); }
    void run(int n, double hz = 197.0) {
        const int chans = mono ? p.getTotalNumOutputChannels() : 2;
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i)
                buf.setSample(c, i, 0.25f * static_cast<float>(std::sin(2.0 * kPi * hz * (c == 0 || !split ? 1.0 : 1.5) * static_cast<double>(pos + i) / sr)));
        p.setPlayHead(useHead ? &head : nullptr);
        seen.push_back(useHead ? head.core(p.isNonRealtime()) : HostTransport{});
        sizes.push_back(n);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c)
            out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        head.advance(n, sr);
        pos += n;
    }
    void render(int total, int block) {
        for (int done = 0; done < total; done += block) run(std::min(block, total - done));
    }
};

bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }

// The core run on the output of the "off" rig with the same block sizes and transport.
bool equalsCore(const Rig& on, const Rig& off, const Tremolo::Params& prm) {
    Tremolo core;
    core.prepare(on.sr);
    auto l = off.out[0], r = off.out[1];
    size_t at = 0;
    for (size_t b = 0; b < on.sizes.size(); ++b) {
        core.process(l.data() + at, r.empty() ? nullptr : r.data() + at, on.sizes[b], prm, on.seen[b]);
        at += static_cast<size_t>(on.sizes[b]);
    }
    return l == on.out[0] && r == on.out[1];
}

double lfoAt(int shape, double phase, double edge) {
    phase -= std::floor(phase);
    if (shape == Tremolo::Square) {
        if (phase < 0.5) return phase < edge ? 1.0 - phase / edge : 0.0;
        return phase < 0.5 + edge ? (phase - 0.5) / edge : 1.0;
    }
    if (shape == Tremolo::Saw) return phase < edge ? 1.0 - phase / edge : (phase - edge) / (1.0 - edge);
    return 0.5 - 0.5 * std::cos(2.0 * kPi * phase);
}
// max |y_on / y_off - expected(n)| over samples loud enough to judge and not excluded
double gainError(const Rig& on, const Rig& off, int channel, const std::function<double(size_t)>& expected,
                 const std::vector<size_t>& jumps = {}) {
    double worst = 0.0;
    size_t judged = 0;
    const size_t skip = static_cast<size_t>(0.010 * on.sr) + 2;
    for (size_t i = 0; i < on.out[static_cast<size_t>(channel)].size(); ++i) {
        const double x = off.out[channel][i];
        if (std::abs(x) < 0.08) continue;
        bool excluded = false;
        for (size_t j : jumps) excluded = excluded || (i >= j && i < j + skip);
        if (excluded) continue;
        worst = std::max(worst, std::abs(on.out[channel][i] / x - expected(i)));
        ++judged;
    }
    return judged > on.out[0].size() / 4 ? worst : 1.0e9;
}
double maxStep(const std::vector<float>& v, size_t from = 4000) {
    double worst = 0.0;
    for (size_t i = from + 1; i < v.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
void apply(BuzzRigProcessor& p, const Tremolo::Params& t, int note = 4) {
    set(p, P::kTremOn, t.on ? 1.0f : 0.0f);
    set(p, P::kTremMode, static_cast<float>(t.mode));
    set(p, P::kTremShape, static_cast<float>(t.shape));
    set(p, P::kTremSync, t.hostSync ? 1.0f : 0.0f);
    set(p, P::kTremRate, t.rateHz);
    set(p, P::kTremNote, static_cast<float>(note));
    set(p, P::kTremDepth, t.depth);
    set(p, P::kTremPhase, t.phaseDeg);
}
// The values the processor will really read (the rate range is skewed, so a float round trip is not exact).
Tremolo::Params asRead(BuzzRigProcessor& p, Tremolo::Params t) {
    t.rateHz = get(p, P::kTremRate);
    t.depth = get(p, P::kTremDepth);
    t.phaseDeg = get(p, P::kTremPhase);
    return t;
}
Tremolo::Params trem(int mode = 0, int shape = 0, float depth = 75.0f, float rate = 4.0f, float phase = 180.0f) {
    Tremolo::Params t;
    t.on = true;
    t.mode = static_cast<Tremolo::Mode>(mode);
    t.shape = static_cast<Tremolo::Shape>(shape);
    t.depth = depth; t.rateHz = rate; t.phaseDeg = phase;
    return t;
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
const char* kIds[] = {P::kTremOn, P::kTremMode, P::kTremShape, P::kTremSync, P::kTremRate, P::kTremNote, P::kTremDepth, P::kTremPhase};
constexpr double kBeats[8] = {2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25};
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    // ---------------- parameters ----------------
    {
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        const int n = all.size();
        // Contiguous, in card order, after every older parameter; later cards may append after them.
        int first = -1;
        for (int i = 0; i < n && first < 0; ++i)
            if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); w && w->paramID == kIds[0]) first = i;
        bool block = first >= 0 && first + 8 <= n, hint = block, older = block;
        for (int i = 0; block && i < 8; ++i) {
            auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[first + i]);
            block = w && w->paramID == kIds[i];
            hint = hint && w && w->getVersionHint() == 6;
        }
        for (int i = 0; older && i < n; ++i) {
            auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]);
            older = w && (i < first ? w->getVersionHint() < 6 : w->getVersionHint() >= 6);
        }
        check(block && older, "P1 the eight trem ids are contiguous, in card order, after every older id");
        check(hint, "P2 version hint 6");
        auto choices = [&](const char* id) {
            auto* c = dynamic_cast<juce::AudioParameterChoice*>(p.getAPVTS().getParameter(id));
            return c ? c->choices : juce::StringArray();
        };
        check(choices(P::kTremMode) == juce::StringArray{"Standard", "Harmonic", "Stereo"}
                  && choices(P::kTremShape) == juce::StringArray{"Sine", "Square", "Saw"}
                  && choices(P::kTremSync) == juce::StringArray{"Free", "Host"}
                  && choices(P::kTremNote) == choices(P::kDlyNote), "P3 choice lists; tremNote = dlyNote");
        auto def = [&](const char* id) { auto* q = p.getAPVTS().getParameter(id); return q->convertFrom0to1(q->getDefaultValue()); };
        check(def(P::kTremOn) == 0 && def(P::kTremMode) == 0 && def(P::kTremShape) == 0 && def(P::kTremSync) == 0
                  && std::abs(def(P::kTremRate) - 4.0f) < 0.005f && def(P::kTremNote) == def(P::kDlyNote)
                  && def(P::kTremDepth) == 50 && def(P::kTremPhase) == 180, "P4 defaults");
        const auto range = p.getAPVTS().getParameterRange(P::kTremRate);
        check(range.start == 0.1f && range.end == 20.0f && std::abs(range.convertFrom0to1(0.5f) - 4.0f) < 0.02f,
              "P5 rate 0.1..20 Hz, 4 Hz at the middle of the knob");
    }

    // ---------------- transparency and placement: rates, blocks, buses ----------------
    {
        int cases = 0, offOk = 0, depth0Ok = 0, sectionOk = 0, coreOk = 0, identityOk = 0, latOk = 0;
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (bool mono : {false, true})
                for (int block : {1, 64, 512, 4096, 1500}) {
                    const int prepared = block == 1500 ? 64 : block; // 1500: longer than prepared
                    const int total = block == 1 ? 6000 : 24000;
                    ++cases;
                    Rig off(sr, prepared, mono), quiet(sr, prepared, mono), zero(sr, prepared, mono),
                        section(sr, prepared, mono), on(sr, prepared, mono);
                    set(quiet.p, P::kTremDepth, 100.0f); set(quiet.p, P::kTremMode, 1.0f); set(quiet.p, P::kTremShape, 1.0f);
                    apply(zero.p, trem(1, 1, 0.0f));
                    apply(section.p, trem(2, 2, 100.0f));
                    set(section.p, P::kPostFxSecOn, 0.0f);
                    apply(on.p, trem(cases % 3, cases % 3, 90.0f, 7.3f, 90.0f));
                    const auto prm = asRead(on.p, trem(cases % 3, cases % 3, 90.0f, 7.3f, 90.0f));
                    for (Rig* r : {&off, &quiet, &zero, &section, &on}) r->render(total, block);
                    offOk += same(off, quiet);
                    depth0Ok += same(off, zero);
                    sectionOk += same(off, section);
                    coreOk += equalsCore(on, off, prm) && !same(off, on);
                    latOk += on.p.getLatencySamples() == off.p.getLatencySamples()
                             && on.p.getTailLengthSeconds() == off.p.getTailLengthSeconds();
                    bool identity = true; // the neutral chain is a pure delay
                    const int lat = off.p.getLatencySamples();
                    for (int i = lat; i < total; ++i)
                        identity = identity && std::abs(off.out[0][static_cast<size_t>(i)]
                                       - 0.25 * std::sin(2.0 * kPi * 197.0 * (i - lat) / sr)) < 1.0e-6;
                    identityOk += identity;
                }
        const auto n = " of " + juce::String(cases);
        check(identityOk == cases, "C0 neutral chain = delayed input (44.1/48/96 kHz, mono/stereo, blocks 1/64/512/4096/1500>64)",
              juce::String(identityOk) + n);
        check(offOk == cases, "C1 off (other trem values set) is bit-identical", juce::String(offOk) + n);
        check(depth0Ok == cases, "C2 depth 0 is bit-identical", juce::String(depth0Ok) + n);
        check(sectionOk == cases, "C3 section off is bit-identical", juce::String(sectionOk) + n);
        check(coreOk == cases, "C4 on: chain = core(off output), all modes / shapes, and it is audible", juce::String(coreOk) + n);
        check(latOk == cases, "C5 latency and tail unchanged by the tremolo", juce::String(latOk) + n);
    }
    { // Stereo In: both channels reach the core
        Rig off, on;
        set(off.p, P::kStereoIn, 1.0f); set(on.p, P::kStereoIn, 1.0f);
        off.split = on.split = true;
        apply(on.p, trem(2, 0, 80.0f));
        const auto prm = asRead(on.p, trem(2, 0, 80.0f));
        off.render(24000, 512); on.render(24000, 512);
        check(off.out[0] != off.out[1] && equalsCore(on, off, prm), "C6 Stereo In: different L / R, chain = core");
    }
    { // order: Doubler -> Tremolo -> Delay
        Rig dbl, dblOn, dry, dly;
        set(dbl.p, P::kDoublerOn, 1.0f); set(dblOn.p, P::kDoublerOn, 1.0f);
        apply(dblOn.p, trem(2, 1, 100.0f));
        const auto prm = asRead(dblOn.p, trem(2, 1, 100.0f));
        dbl.render(24000, 512); dblOn.render(24000, 512);
        check(dbl.out[0] != dbl.out[1] && equalsCore(dblOn, dbl, prm), "C7 the tremolo runs after the Doubler");

        apply(dly.p, trem(0, 1, 100.0f));
        set(dly.p, P::kDlyOn, 1.0f); set(dly.p, P::kDlyMix, 50.0f); set(dly.p, P::kDlyTime, 100.0f);
        const auto dp = asRead(dly.p, trem(0, 1, 100.0f));
        dry.render(48000, 512); dly.render(48000, 512);
        Tremolo core;
        core.prepare(48000.0);
        buzzrig::TapeDelayPedal delay;
        delay.prepare(48000.0);
        auto l = dry.out[0], r = dry.out[1];
        for (size_t at = 0; at < l.size(); at += 512) {
            const int n = static_cast<int>(std::min<size_t>(512, l.size() - at));
            core.process(l.data() + at, r.data() + at, n, dp, HostTransport{});
            float* io[2] = {l.data() + at, r.data() + at};
            juce::AudioBuffer<float> b(io, 2, n);
            delay.process(b, true, get(dly.p, P::kDlyTime), get(dly.p, P::kDlyFb) * 0.01f, get(dly.p, P::kDlyTone) * 0.1f,
                          get(dly.p, P::kDlyDrive) * 0.1f, get(dly.p, P::kDlyMix) * 0.01f, get(dly.p, P::kDlyPingPong) >= 0.5f, get(dly.p, P::kDlyDuck) * 0.01f);
        }
        check(l == dly.out[0] && r == dly.out[1], "C8 the tremolo runs before the Delay (echoes are of the modulated signal)");
    }

    // ---------------- free rate and depth ----------------
    for (float rate : {0.5f, 4.0f, 7.3f, 20.0f}) {
        Rig off, on;
        apply(on.p, trem(0, 0, 75.0f, rate));
        const float read = get(on.p, P::kTremRate);
        const int total = 48000 * 8;
        off.render(total, 512); on.render(total, 512);
        const double err = gainError(on, off, 0, [&](size_t i) { return 1.0 - 0.75 * lfoAt(0, i * static_cast<double>(read) / 48000.0, 0.0); });
        double minGain = 10.0, first = -1.0, last = -1.0, prev = 1.0;
        size_t prevAt = 0;
        int periods = -1;
        for (size_t i = 100; i < on.out[0].size(); ++i) {
            if (std::abs(off.out[0][i]) < 0.08) continue;
            const double g = on.out[0][i] / off.out[0][i];
            minGain = std::min(minGain, g);
            const double mid = 1.0 - 0.75 * 0.5;
            if (prevAt != 0 && prev < mid && g >= mid) { // rising crossing of the middle gain
                const double at = prevAt + (mid - prev) / (g - prev) * static_cast<double>(i - prevAt);
                if (first < 0.0) first = at;
                last = at;
                ++periods;
            }
            prev = g; prevAt = i;
        }
        const double measured = periods > 0 ? periods * 48000.0 / (last - first) : 0.0;
        const double depthDb = 20.0 * std::log10(minGain) - 20.0 * std::log10(0.25);
        check(err < 1.0e-4 && std::abs(measured / rate - 1.0) < 0.001 && std::abs(depthDb) < 0.2,
              "F free " + juce::String(rate, 1) + " Hz, depth 75 % sine: gain, rate, depth",
              "gain err " + sci(err) + ", rate " + juce::String(measured, 5) + " Hz, depth err " + sci(depthDb) + " dB");
    }
    { // free ignores the transport
        Rig a, b;
        b.useHead = false;
        a.head.bpm = 193.0; a.head.ppq = 5.2;
        apply(a.p, trem(0, 0)); apply(b.p, trem(0, 0));
        a.render(48000, 512); b.render(48000, 512);
        check(same(a, b), "F free: same with and without a play head");
    }

    // ---------------- host sync ----------------
    {
        double worst = 0.0;
        for (int note = 0; note < 8; ++note) {
            Rig off, on;
            on.head.bpm = off.head.bpm = 137.3; on.head.ppq = off.head.ppq = 1.3;
            auto t = trem(0, 0, 80.0f);
            t.hostSync = true;
            apply(on.p, t, note);
            off.render(96000, 512); on.render(96000, 512);
            const double lat = on.p.getLatencySamples(); // the audio at the tremolo is this late
            worst = std::max(worst, gainError(on, off, 0, [&](size_t i) {
                return 1.0 - 0.8 * lfoAt(0, (1.3 + (static_cast<double>(i) - lat) * 137.3 / (60.0 * 48000.0)) / kBeats[note], 0.0); }));
        }
        check(worst < 1.0e-4, "H1 host: phase = ppq / note for all eight notes, 137.3 BPM, start off the bar", "gain err " + sci(worst));
    }
    for (bool offline : {false, true}) {
        Rig off, on;
        for (Rig* r : {&off, &on}) { r->head.looping = true; r->head.loopStart = 4.0; r->head.loopEnd = 5.3; r->head.ppq = 4.0; r->p.setNonRealtime(offline); r->head.straight = offline; }
        auto t = trem(0, 0, 80.0f);
        t.hostSync = true;
        apply(on.p, t, 4);
        off.render(96000, 512); on.render(96000, 512);
        const double bps = 120.0 / (60.0 * 48000.0);
        const double lat = on.p.getLatencySamples();
        std::vector<size_t> jumps;
        auto ppqAt = [&](size_t i) {
            const double at = (static_cast<double>(i) - lat) * bps; // song position of the input sample heard now
            return offline || at < 0.0 ? 4.0 + at : 4.0 + std::fmod(at, 1.3);
        };
        if (!offline)
            for (int k = 1; k * 1.3 / bps < 96000.0; ++k) jumps.push_back(static_cast<size_t>(k * 1.3 / bps + lat) - 1);
        const double err = gainError(on, off, 0, [&](size_t i) { return 1.0 - 0.8 * lfoAt(0, ppqAt(i) / 0.75, 0.0); }, jumps);
        check(err < 1.0e-4, offline ? "H3 offline render with Repeat on plays straight through the loop" : "H2 transport loop is followed inside a block",
              "gain err " + sci(err));
    }
    { // seek, tempo change, stop
        Rig off, on;
        auto t = trem(0, 0, 80.0f);
        t.hostSync = true;
        apply(on.p, t, 4);
        struct Block { double phase, inc, before; }; // phase of sample 0; `before`: increment of the first `lat` samples
        std::vector<Block> clock;
        const double lat = on.p.getLatencySamples();
        double free = 0.0, lastInc = 0.0;
        for (int b = 0; b < 300; ++b) {
            for (Rig* r : {&off, &on}) {
                if (b == 60) r->head.ppq = 17.37;           // seek
                if (b == 120) r->head.bpm = 90.0;           // tempo
                if (b == 180) r->head.playing = false;      // stop: the LFO goes on from where it was
                if (b == 240) { r->head.playing = true; r->head.ppq = 2.0; }
            }
            const double inc = on.head.bpm / (60.0 * 48000.0 * 0.75);
            // Playing: the song position of the input heard now (the old tempo for the first `lat` samples after a
            // tempo change). Stopped: the LFO goes on from where it was.
            const double before = b == 120 ? lastInc : inc;
            const double phase = on.head.playing ? on.head.ppq / 0.75 - lat * before : free;
            clock.push_back({phase, inc, before});
            free = on.head.playing ? on.head.ppq / 0.75 + (512 - lat) * inc : free + 512 * inc;
            lastInc = inc;
            off.run(512); on.run(512);
        }
        const double err = gainError(on, off, 0, [&](size_t i) {
            const auto& c = clock[i / 512];
            const double j = static_cast<double>(i % 512);
            const double phase = j < lat ? c.phase + j * c.before : c.phase + lat * c.before + (j - lat) * c.inc;
            return 1.0 - 0.8 * lfoAt(0, phase, 0.0); },
            {60 * 512, 240 * 512});
        check(err < 1.0e-4, "H4 seek, tempo change, stop and restart", "gain err " + sci(err));
    }
    { // no play head: 120 BPM from phase 0; Delay still reads the host tempo through the shared helper
        Rig off, on;
        off.useHead = on.useHead = false;
        auto t = trem(0, 0, 80.0f);
        t.hostSync = true;
        apply(on.p, t, 2);
        off.render(96000, 512); on.render(96000, 512);
        const double err = gainError(on, off, 0, [&](size_t i) { return 1.0 - 0.8 * lfoAt(0, i * 2.0 / 48000.0, 0.0); });
        check(err < 1.0e-4, "H5 host sync without a play head runs at 120 BPM", "gain err " + sci(err));
        Rig d;
        d.head.bpm = 150.0;
        set(d.p, P::kDlySync, 1.0f); set(d.p, P::kDlyNote, 2.0f);
        d.run(512);
        const float with = d.p.getDelayEffectiveMs();
        d.head.bpm = 0.5; d.run(512);
        const float low = d.p.getDelayEffectiveMs();
        d.useHead = false; d.run(512);
        check(std::abs(with - 400.0f) < 0.01f && std::abs(low - 500.0f) < 0.01f && std::abs(d.p.getDelayEffectiveMs() - 500.0f) < 0.01f,
              "H6 Delay tempo: host BPM, else 120 (also for BPM <= 1)");
    }

    // ---------------- modes through the chain ----------------
    for (float phase : {0.0f, 90.0f, 180.0f}) {
        Rig off, on;
        apply(on.p, trem(2, 0, 75.0f, 4.0f, phase));
        off.render(96000, 512); on.render(96000, 512);
        const double l = gainError(on, off, 0, [&](size_t i) { return 1.0 - 0.75 * lfoAt(0, i * 4.0 / 48000.0, 0.0); });
        const double r = gainError(on, off, 1, [&](size_t i) { return 1.0 - 0.75 * lfoAt(0, i * 4.0 / 48000.0 + phase / 360.0, 0.0); });
        check(std::max(l, r) < 1.0e-4, "M1 Stereo: R leads L by " + juce::String(static_cast<int>(phase)) + " deg", "gain err " + sci(std::max(l, r)));
    }
    for (int shape : {1, 2}) {
        Rig off, on;
        apply(on.p, trem(0, shape, 100.0f, 4.0f));
        off.render(96000, 512); on.render(96000, 512);
        const double err = gainError(on, off, 0, [&](size_t i) { return 1.0 - lfoAt(shape, i * 4.0 / 48000.0, 0.008); });
        check(err < 1.0e-4 && on.out[0] == on.out[1], shape == 1 ? "M2 Square with 2 ms edges, Standard L = R" : "M3 Saw with 2 ms edge, Standard L = R",
              "gain err " + sci(err));
    }
    { // Harmonic: a low and a high tone are modulated in opposite directions
        double g[2][2] = {};
        int k = 0;
        for (double hz : {60.0, 8000.0}) {
            Rig off, on;
            apply(on.p, trem(1, 0, 100.0f, 2.0f));
            for (int b = 0; b < 100; ++b) { off.run(480, hz); on.run(480, hz); }
            for (int w = 0; w < 2; ++w) { // RMS around LFO phase 0 and 0.5 of the second period
                const size_t centre = static_cast<size_t>(24000 + w * 12000);
                double a = 0.0, b = 0.0;
                for (size_t i = centre - 800; i < centre + 800; ++i) { a += double(on.out[0][i]) * on.out[0][i]; b += double(off.out[0][i]) * off.out[0][i]; }
                g[k][w] = std::sqrt(a / b);
            }
            ++k;
        }
        check(g[0][0] > 0.9 && g[0][1] < 0.2 && g[1][0] < 0.2 && g[1][1] > 0.9, "M4 Harmonic: lows and highs take turns",
              "60 Hz " + juce::String(g[0][0], 3) + " / " + juce::String(g[0][1], 3) + ", 8 kHz " + juce::String(g[1][0], 3) + " / " + juce::String(g[1][1], 3));
    }

    // ---------------- switching without clicks ----------------
    {
        struct Setting { Tremolo::Params t; bool section; };
        auto steady = [](const Setting& s) {
            Rig r;
            apply(r.p, s.t);
            set(r.p, P::kPostFxSecOn, s.section ? 1.0f : 0.0f);
            r.render(48000, 256);
            return std::max(maxStep(r.out[0]), maxStep(r.out[1]));
        };
        auto off = trem(); off.on = false;
        auto host = trem(); host.hostSync = true;
        const std::vector<std::pair<juce::String, std::pair<Setting, Setting>>> pairs = {
            {"on / off", {{off, true}, {trem(), true}}},
            {"Standard / Harmonic", {{trem(0), true}, {trem(1), true}}},
            {"Standard / Stereo", {{trem(0), true}, {trem(2), true}}},
            {"Sine / Square", {{trem(0, 0), true}, {trem(0, 1), true}}},
            {"Sine / Saw", {{trem(0, 0), true}, {trem(0, 2), true}}},
            {"depth 0 / 100", {{trem(0, 0, 0.0f), true}, {trem(0, 0, 100.0f), true}}},
            {"rate 0.5 / 20 Hz", {{trem(0, 0, 100.0f, 0.5f), true}, {trem(0, 0, 100.0f, 20.0f), true}}},
            {"stereo phase 0 / 180", {{trem(2, 0, 100.0f, 4.0f, 0.0f), true}, {trem(2, 0, 100.0f, 4.0f, 180.0f), true}}},
            {"Free / Host", {{trem(), true}, {host, true}}},
            {"section on / off", {{trem(2, 1, 100.0f), true}, {trem(2, 1, 100.0f), false}}},
        };
        for (const auto& [name, pair] : pairs) {
            const double bound = 1.25 * std::max(steady(pair.first), steady(pair.second));
            Rig r;
            for (int b = 0; b < 600; ++b) {
                if (b % 23 == 0) { // 26 switches, spread over the LFO period
                    const auto& s = (b / 23) % 2 == 0 ? pair.first : pair.second;
                    apply(r.p, s.t);
                    set(r.p, P::kPostFxSecOn, s.section ? 1.0f : 0.0f);
                }
                r.run(256);
            }
            const double step = std::max(maxStep(r.out[0]), maxStep(r.out[1]));
            check(step <= bound, "K switching " + name, "step " + sci(step) + ", bound " + sci(bound));
        }
    }

    // ---------------- no allocation with the effect on ----------------
    {
        Rig r(48000.0, 64);
        r.head.looping = true; r.head.loopEnd = 1.0;
        r.run(64);
        g_allocs = 0;
        for (int i = 0; i < 90; ++i) {
            auto t = trem(i % 3, (i / 3) % 3, i % 7 == 0 ? 0.0f : 90.0f);
            t.hostSync = (i / 9) % 2 == 1;
            t.on = i % 11 != 0;
            apply(r.p, t, i % 8);
            r.run(i % 2 == 0 ? 64 : 4096);
        }
        check(g_allocs.load() == 0, "A1 no operator new in processBlock with the tremolo on", juce::String(g_allocs.load()));
    }

    // ---------------- state and presets ----------------
    {
        BuzzRigProcessor a, b;
        auto t = trem(2, 1, 83.0f, 6.5f, 45.0f);
        t.hostSync = true;
        apply(a, t, 6);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        bool values = true;
        for (auto* id : kIds) values = values && get(a, id) == get(b, id);
        check(values && stateOf(b) == saved, "S1 save -> load -> save is identical");

        // an old session: the same state without any trem PARAM, loaded over an instance with the tremolo on
        Rig live, fresh;
        const auto current = stateOf(fresh.p);
        auto xml = juce::AudioProcessor::getXmlFromBinary(current.getData(), static_cast<int>(current.getSize()));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->hasTagName("PARAM") && e->getStringAttribute("id").startsWith("trem")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        apply(live.p, t, 6);
        live.render(24000, 512); fresh.render(24000, 512);
        const bool audibleBefore = !same(live, fresh);
        live.p.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        bool defaults = true;
        for (auto* id : kIds) {
            auto* q = live.p.getAPVTS().getParameter(id);
            defaults = defaults && std::abs(q->getValue() - q->getDefaultValue()) < 1.0e-6f;
        }
        check(removed == 8 && audibleBefore && defaults, "S2 old session: all eight back to defaults, tremolo off", juce::String(removed));
        live.p.prepareToPlay(48000.0, 512); fresh.p.prepareToPlay(48000.0, 512);
        for (Rig* r : {&live, &fresh}) { r->out[0].clear(); r->out[1].clear(); r->pos = 0; r->head.ppq = 0.0; }
        live.render(24000, 512); fresh.render(24000, 512);
        check(same(live, fresh), "S3 after the old session the sound equals a fresh instance");

        BuzzRigProcessor c;
        bool presets = true;
        for (int i = 0; i < c.getNumPrograms(); ++i) {
            set(c, P::kTremOn, 1.0f);
            c.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            presets = presets && get(c, P::kTremOn) == get(fresh, P::kTremOn) && (i >= 9 || get(c, P::kTremOn) == 0.0f);
        }
        check(presets, "S4 every factory preset decides about the tremolo itself, the first nine turn it off");

        // a state load is a POST-FX reset: the LFO restarts at phase 0
        Rig off, on;
        apply(on.p, trem(0, 0, 80.0f));
        const auto keep = stateOf(on.p);
        on.render(5120, 512); off.render(5120, 512);
        on.p.setStateInformation(keep.getData(), static_cast<int>(keep.getSize()));
        on.render(48000, 512); off.render(48000, 512);
        const double err = gainError(on, off, 0, [](size_t i) {
            return 1.0 - 0.8 * lfoAt(0, (i < 5120 ? i : i - 5120) * 4.0 / 48000.0, 0.0); }, {});
        check(err < 1.0e-4, "S5 state load resets the tremolo", "gain err " + sci(err));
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
        nav->onSelectTab(buzzrig::SignalChainNavBar::PostFx);
        auto* time = dynamic_cast<juce::Button*>(byId(*editor, "postFxPageTime"));
        auto* mod = dynamic_cast<juce::Button*>(byId(*editor, "postFxPageMod"));
        bool found = time && mod;
        for (auto* id : kIds) found = found && byId(*editor, id) != nullptr;
        check(found, "E1 page buttons and one control per trem parameter");
        if (found) {
            bool hidden = true;
            for (auto* id : kIds) hidden = hidden && !shown(byId(*editor, id), editor.get());
            check(hidden && time->getToggleState() && shown(byId(*editor, P::kShimmerPitch), editor.get()),
                  "E2 page 1 is the default; tremolo controls hidden");
            png("postfx-1");
            mod->setToggleState(true, juce::sendNotificationSync);
            mod->onClick();
            bool visible = true;
            for (auto* id : kIds) visible = visible && shown(byId(*editor, id), editor.get());
            check(visible && !time->getToggleState() && !shown(byId(*editor, P::kShimmerPitch), editor.get()),
                  "E3 page 2 shows all eight, hides page 1");
            check(stateOf(p) == before, "E4 opening and paging leave the state byte-identical");
            auto on = [&](const char* id) { return byId(*editor, id)->isEnabled(); };
            check(on(P::kTremRate) && !on(P::kTremNote) && !on(P::kTremPhase), "E5 Free + Standard: RATE on, NOTE and PHASE off");
            png("postfx-2-default");
            set(p, P::kTremSync, 1.0f); set(p, P::kTremMode, 2.0f); set(p, P::kTremOn, 1.0f);
            timer->timerCallback();
            check(!on(P::kTremRate) && on(P::kTremNote) && on(P::kTremPhase), "E6 Host + Stereo: NOTE and PHASE on, RATE off");
            png("postfx-2-host-stereo");
            dynamic_cast<juce::Button*>(byId(*editor, P::kTremOn))->setToggleState(false, juce::sendNotificationSync);
            dynamic_cast<juce::ComboBox*>(byId(*editor, P::kTremShape))->setSelectedId(3, juce::sendNotificationSync);
            check(get(p, P::kTremOn) < 0.5f && juce::roundToInt(get(p, P::kTremShape)) == 2, "E7 controls write the parameters");
            nav->onSelectTab(buzzrig::SignalChainNavBar::Amp);
            nav->onSelectTab(buzzrig::SignalChainNavBar::PostFx);
            check(shown(byId(*editor, P::kTremRate), editor.get()), "E8 the page is remembered while the window is open");
            editor.reset();
            editor = std::make_unique<BuzzRigEditor>(p);
            find(*editor);
            nav->onSelectTab(buzzrig::SignalChainNavBar::PostFx);
            check(!shown(byId(*editor, P::kTremRate), editor.get()), "E9 a new window starts on page 1");
        }
        set(p, P::kTremOn, 1.0f);
        check(p.describeOversampling(BuzzRigProcessor::Area::PostFx) == "TREM 1x", "E10 status readout names the tremolo",
              p.describeOversampling(BuzzRigProcessor::Area::PostFx));
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
