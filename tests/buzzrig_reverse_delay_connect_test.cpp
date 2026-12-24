// buzzrig_reverse_delay_connect_test — v3 card 23-reverse-delay: the Reverse Delay core inside the real BuzzRigProcessor
// and editor, headless.
//
// Method: every other stage is switched off, so the output with the effect off is the delayed input and the output with it
// on must be the core applied to that.
//
// Acceptance bounds, fixed before the first run:
//   * off, mix 0 and section off: bit-identical to the instance with the effect off;
//   * chain = core(off output) bit for bit;
//   * reversed echo on the expected sample (+-0);
//   * nothing recorded before an interruption comes back above -100 dBFS;
//   * switching: see the bound at the K block;
//   * latency unchanged; no operator new in processBlock with the effect on. CPU is printed, not judged.
// Optional argv[1]: directory for PNG snapshots. Exit code 0 = all PASS.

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
#include <limits>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::ReverseDelay;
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
        for (auto* id : {P::kPreFxSecOn, P::kPitchSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kDlyOn, P::kRevOn,
                         P::kShimmerOn, P::kDoublerOn, P::kTremOn, P::kRdlOn})
            set(p, id, 0.0f);
        set(p, P::kPostFxSecOn, 1.0f);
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

void apply(BuzzRigProcessor& p, const ReverseDelay::Params& r, bool hostSync = false, int note = 4) {
    set(p, P::kRdlOn, r.on ? 1.0f : 0.0f);
    set(p, P::kRdlTime, r.timeMs);
    set(p, P::kRdlSync, hostSync ? 1.0f : 0.0f);
    set(p, P::kRdlNote, static_cast<float>(note));
    set(p, P::kRdlFb, r.feedback);
    set(p, P::kRdlMix, r.mix);
    set(p, P::kRdlLowCut, r.lowCutHz);
    set(p, P::kRdlHighCut, r.highCutHz);
}
// The values the processor really reads (the ranges are skewed, so a float round trip need not be exact).
ReverseDelay::Params asRead(BuzzRigProcessor& p) {
    ReverseDelay::Params r;
    r.on = true;
    r.timeMs = get(p, P::kRdlTime); r.feedback = get(p, P::kRdlFb); r.mix = get(p, P::kRdlMix);
    r.lowCutHz = get(p, P::kRdlLowCut); r.highCutHz = get(p, P::kRdlHighCut);
    return r;
}
ReverseDelay::Params rdl(float time = 500.0f, float fb = 30.0f, float mix = 35.0f, float low = 100.0f, float high = 6000.0f) {
    ReverseDelay::Params r;
    r.on = true;
    r.timeMs = time; r.feedback = fb; r.mix = mix; r.lowCutHz = low; r.highCutHz = high;
    return r;
}
// Wet only, no feedback, filters as open as they go.
ReverseDelay::Params neutral(float time) { return rdl(time, 0.0f, 100.0f, 20.0f, 16000.0f); }

bool equalsCore(const Rig& on, const Rig& off, const ReverseDelay::Params& prm) {
    ReverseDelay core;
    core.prepare(on.sr);
    auto l = off.out[0], r = off.out[1];
    size_t at = 0;
    for (int n : on.sizes) {
        core.process(l.data() + at, r.empty() ? nullptr : r.data() + at, n, prm);
        at += static_cast<size_t>(n);
    }
    return l == on.out[0] && r == on.out[1];
}

// Reversed echo of a two-pulse figure. The core's sample 0 is the first sample after prepare; heads start every
// h = round(time * sr / 2000) samples, and the sample m = 3h - 1 - h comes out alone, at full weight, at 4h.
// The second, smaller pulse is d samples later at the input and must come out d samples EARLIER.
struct Echo { long long at, atSecond; double first, second; };
Echo echo(Rig& r, double timeMs) {
    const long long h = std::llround(timeMs * r.sr / 2000.0);
    const long long d = h / 4;
    const long long lat = r.p.getLatencySamples();
    const long long m = 2 * h - 1; // core position of the first pulse (head start T = 3h, t = T + h)
    const long long i0 = m - lat;
    r.in = [i0, d](long long i, int) { return i == i0 ? 0.4f : (i == i0 + d ? 0.2f : 0.0f); };
    const long long total = 4 * h + h / 2;
    for (long long done = 0; done < total; done += 512) r.run(static_cast<int>(std::min<long long>(512, total - done)));
    auto peak = [&](long long from, long long to) {
        long long best = from;
        for (long long i = from; i < to; ++i)
            if (std::abs(r.out[0][static_cast<size_t>(i)]) > std::abs(r.out[0][static_cast<size_t>(best)])) best = i;
        return best;
    };
    const long long a = peak(4 * h - d / 2, 4 * h + d / 2), b = peak(4 * h - d - d / 2, 4 * h - d / 2);
    return {a - 4 * h, b - (4 * h - d), r.out[0][static_cast<size_t>(a)], r.out[0][static_cast<size_t>(b)]};
}
bool onTime(const Echo& e) { return e.at == 0 && e.atSecond == 0 && e.first > 0.2 && e.second > 0.05 && e.second < e.first; }
juce::String text(const Echo& e) {
    return "offset " + juce::String(e.at) + " / " + juce::String(e.atSecond) + " smp, level " + juce::String(e.first, 3) + " / " + juce::String(e.second, 3);
}

float noise(long long i, int c) {
    auto x = static_cast<unsigned long long>(i * 2 + c) * 0x9E3779B97F4A7C15ull;
    x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 32;
    return 0.25f * (static_cast<float>(x & 0xffffu) / 32768.0f - 1.0f);
}
double peakOf(const Rig& r, size_t from) {
    double worst = 0.0;
    for (const auto& ch : r.out)
        for (size_t i = from; i < ch.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(ch[i])));
    return worst;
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
const char* kIds[] = {P::kRdlOn, P::kRdlTime, P::kRdlSync, P::kRdlNote, P::kRdlFb, P::kRdlMix, P::kRdlLowCut, P::kRdlHighCut};
constexpr double kBeats[8] = {2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25};
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    // ---------------- parameters ----------------
    {
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        const int n = all.size();
        // Contiguous, in card order, right after the last trem id; later cards may append after them.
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
        check(block && before != nullptr && before->paramID == P::kTremPhase,
              "P1 the eight rdl ids are contiguous, in card order, right after the trem ids");
        check(hint, "P2 version hint 6");
        auto* sync = dynamic_cast<juce::AudioParameterChoice*>(p.getAPVTS().getParameter(P::kRdlSync));
        auto* note = dynamic_cast<juce::AudioParameterChoice*>(p.getAPVTS().getParameter(P::kRdlNote));
        auto* dly = dynamic_cast<juce::AudioParameterChoice*>(p.getAPVTS().getParameter(P::kDlyNote));
        check(sync && note && dly && sync->choices == juce::StringArray{"Free", "Host"} && note->choices == dly->choices,
              "P3 choice lists; rdlNote = dlyNote");
        auto def = [&](const char* id) { auto* q = p.getAPVTS().getParameter(id); return q->convertFrom0to1(q->getDefaultValue()); };
        check(def(P::kRdlOn) == 0 && def(P::kRdlTime) == 500 && def(P::kRdlSync) == 0 && def(P::kRdlNote) == def(P::kDlyNote)
                  && def(P::kRdlFb) == 30 && def(P::kRdlMix) == 35 && def(P::kRdlLowCut) == 100 && def(P::kRdlHighCut) == 6000, "P4 defaults");
        auto range = [&](const char* id, float lo, float hi) { const auto r = p.getAPVTS().getParameterRange(id); return r.start == lo && r.end == hi; };
        check(range(P::kRdlTime, 100, 2000) && range(P::kRdlFb, 0, 95) && range(P::kRdlMix, 0, 100)
                  && range(P::kRdlLowCut, 20, 1000) && range(P::kRdlHighCut, 1000, 16000), "P5 ranges");
    }

    // ---------------- transparency and placement: rates, blocks, buses ----------------
    {
        int cases = 0, offOk = 0, mixOk = 0, sectionOk = 0, coreOk = 0, identityOk = 0, latOk = 0;
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (bool mono : {false, true})
                for (int block : {1, 64, 512, 4096, 1500}) {
                    const int prepared = block == 1500 ? 64 : block; // 1500: longer than prepared
                    const int total = block == 1 ? 8000 : 24000;
                    ++cases;
                    Rig off(sr, prepared, mono), quiet(sr, prepared, mono), mix0(sr, prepared, mono),
                        section(sr, prepared, mono), on(sr, prepared, mono);
                    apply(quiet.p, rdl(100.0f, 95.0f, 100.0f));
                    set(quiet.p, P::kRdlOn, 0.0f);
                    apply(mix0.p, rdl(100.0f, 95.0f, 0.0f));
                    apply(section.p, rdl(100.0f, 95.0f, 100.0f));
                    set(section.p, P::kPostFxSecOn, 0.0f);
                    apply(on.p, rdl(100.0f, 60.0f, 60.0f, 200.0f, 4000.0f));
                    const auto prm = asRead(on.p);
                    for (Rig* r : {&off, &quiet, &mix0, &section, &on}) r->render(total, block);
                    offOk += same(off, quiet);
                    mixOk += same(off, mix0);
                    sectionOk += same(off, section);
                    coreOk += equalsCore(on, off, prm) && !same(off, on);
                    latOk += on.p.getLatencySamples() == off.p.getLatencySamples();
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
        check(offOk == cases, "C1 off (other rdl values set) is bit-identical", juce::String(offOk) + n);
        check(mixOk == cases, "C2 mix 0 is bit-identical", juce::String(mixOk) + n);
        check(sectionOk == cases, "C3 section off is bit-identical", juce::String(sectionOk) + n);
        check(coreOk == cases, "C4 on: chain = core(off output), and it is audible", juce::String(coreOk) + n);
        check(latOk == cases, "C5 reported latency unchanged", juce::String(latOk) + n);
    }
    { // order: Delay -> Reverse -> Reverb
        Rig dly, both, rev;
        for (Rig* r : {&dly, &both, &rev}) { set(r->p, P::kDlyOn, 1.0f); set(r->p, P::kDlyTime, 100.0f); set(r->p, P::kDlyMix, 50.0f); }
        apply(both.p, rdl(100.0f, 40.0f, 60.0f));
        apply(rev.p, rdl(100.0f, 40.0f, 60.0f));
        set(rev.p, P::kRevOn, 1.0f);
        const auto prm = asRead(both.p);
        dly.render(48000, 512); both.render(48000, 512); rev.render(48000, 512);
        check(!same(dly, both) && equalsCore(both, dly, prm), "C6 the reverse runs on the Delay output");
        buzzrig::FdnShimmerReverb reverb;
        reverb.prepare(48000.0, 512);
        auto l = both.out[0], r = both.out[1];
        for (size_t at = 0; at < l.size(); at += 512) {
            const int n = static_cast<int>(std::min<size_t>(512, l.size() - at));
            float* io[2] = {l.data() + at, r.data() + at};
            juce::AudioBuffer<float> b(io, 2, n);
            reverb.process(b, true, get(rev.p, P::kRevDecay) * 0.1f, get(rev.p, P::kRevMix) * 0.01f, get(rev.p, P::kRevShimmer) * 0.01f,
                           get(rev.p, P::kRevDark) >= 0.5f, get(rev.p, P::kRevLowCut), get(rev.p, P::kRevHighCut),
                           static_cast<buzzrig::FdnShimmerReverb::Mode>(static_cast<int>(get(rev.p, P::kRevMode))),
                           get(rev.p, P::kRevDuck) * 0.01f);
        }
        check(l == rev.out[0] && r == rev.out[1], "C7 the reverb runs after the reverse");
    }

    // ---------------- reversed echo at the expected time ----------------
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (float time : {100.0f, 500.0f, 2000.0f}) {
            Rig r(sr);
            apply(r.p, neutral(time));
            const auto e = echo(r, time);
            check(onTime(e), "T free " + juce::String(static_cast<int>(time)) + " ms at " + juce::String(sr / 1000.0, 1) + " kHz: echo reversed, on time", text(e));
        }
    for (int note = 0; note < 8; ++note) {
        Rig r;
        r.head.bpm = 137.3;
        apply(r.p, neutral(500.0f), true, note);
        const double ms = static_cast<double>(static_cast<float>(60000.0 / 137.3) * static_cast<float>(kBeats[note]));
        const auto e = echo(r, ms);
        check(onTime(e) && std::abs(r.p.getReverseNoteMs() - ms) < 0.01, "T host note " + juce::String(note) + " at 137.3 BPM",
              juce::String(ms, 2) + " ms, " + text(e));
    }
    {
        struct Case { const char* name; double bpm; int note; double noteMs, usedMs; bool head; };
        for (const Case c : {Case{"T host clamp high: 1/2 at 30 BPM", 30.0, 0, 4000.0, 2000.0, true},
                             Case{"T host clamp low: 1/16 at 300 BPM", 300.0, 7, 50.0, 100.0, true},
                             Case{"T host without a play head: 120 BPM, 1/4", 90.0, 2, 500.0, 500.0, false}}) {
            Rig r;
            r.head.bpm = c.bpm;
            r.useHead = c.head;
            apply(r.p, neutral(700.0f), true, c.note);
            const auto e = echo(r, c.usedMs);
            check(onTime(e) && std::abs(r.p.getReverseNoteMs() - c.noteMs) < 0.01, c.name,
                  "note " + juce::String(r.p.getReverseNoteMs(), 1) + " ms, " + text(e));
        }
    }

    // ---------------- nothing old comes back ----------------
    {
        // 1.5 s of noise at feedback 95 %, then silent input; "kick" interrupts, what follows must be silent.
        auto after = [](const std::function<void(Rig&)>& kick, const std::function<void(Rig&)>& before = {}) {
            Rig r;
            apply(r.p, rdl(300.0f, 95.0f, 100.0f));
            if (before) before(r);
            const long long stop = 72000;
            r.in = [stop](long long i, int c) { return i < stop ? noise(i, c) : 0.0f; };
            r.render(static_cast<int>(stop), 512);
            r.render(4800, 512); // the neutral chain's latency has drained
            kick(r);
            const auto resumed = r.out[0].size();
            r.render(96000, 512);
            return peakOf(r, resumed);
        };
        auto neutralChain = [](Rig& r) {
            for (auto* id : {P::kPreFxSecOn, P::kPitchSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kDlyOn, P::kRevOn,
                             P::kShimmerOn, P::kDoublerOn, P::kTremOn})
                set(r.p, id, 0.0f);
            set(r.p, P::kPostFxSecOn, 1.0f);
            set(r.p, P::kGateThresh, -96.0f);
            set(r.p, P::kInputGain, 0.0f);
            set(r.p, P::kOutputGain, 0.0f);
        };
        const double control = after([](Rig&) {});
        check(control > 0.01, "R0 control: without an interruption the repeats are there", juce::String(db(control), 1) + " dBFS");
        auto gone = [&](const juce::String& name, const std::function<void(Rig&)>& kick) {
            const double peak = after(kick);
            check(peak < 1.0e-5, name, juce::String(db(peak), 1) + " dBFS");
        };
        // 13-fx-tails: a new rig rings on, an old one (no fxTailLaw) has cut the repeats
        auto makeOld = [](Rig& r) {
            const auto s = stateOf(r.p);
            auto xml = juce::AudioProcessor::getXmlFromBinary(s.getData(), static_cast<int>(s.getSize()));
            xml->removeAttribute("fxTailLaw");
            juce::MemoryBlock m;
            juce::AudioProcessor::copyXmlToBinary(*xml, m);
            r.p.setStateInformation(m.getData(), static_cast<int>(m.getSize()));
        };
        const double untouched = after([](Rig& r) { r.render(4800, 512); });
        for (const auto& [name, id] : {std::pair<const char*, const char*>{"R1 section off, 100 ms, on again", P::kPostFxSecOn},
                                       std::pair<const char*, const char*>{"R2 rdlOn off, 100 ms, on again", P::kRdlOn}}) {
            const auto offOn = [id = id](Rig& r) { set(r.p, id, 0.0f); r.render(4800, 512); set(r.p, id, 1.0f); };
            const double rings = after(offOn);
            check(rings > 0.01 && std::abs(rings - untouched) < 1.0e-6, juce::String(name) + ": as if left on", juce::String(db(rings), 1) + " dBFS");
            const double cut = after(offOn, makeOld);
            check(cut < 1.0e-5, juce::String(name) + ", old project: gone", juce::String(db(cut), 1) + " dBFS");
        }
        gone("R3 state restore with the effect on", [](Rig& r) {
            const auto s = stateOf(r.p);
            r.p.setStateInformation(s.getData(), static_cast<int>(s.getSize())); });
        gone("R4 preset change, effect switched on again before the next block", [&](Rig& r) {
            r.p.setCurrentProgram(1);
            neutralChain(r);
            apply(r.p, rdl(300.0f, 95.0f, 100.0f));
            r.render(512, 512); }); // 24-presets: the 10 ms in which the output lets go of its last sample
        gone("R5 releaseResources + prepareToPlay", [](Rig& r) {
            r.p.releaseResources(); r.p.prepareToPlay(48000.0, 512); });
    }

    // ---------------- switching without clicks ----------------
    // Bound, written before the first run: 1.25 x slope of the input sine x (dry + wet / (1 - feedback)),
    // the larger of the two settings; a hard switch of the wet would step by about 0.1.
    {
        struct Setting { ReverseDelay::Params r; bool host; int note; bool section; };
        const double slope = 0.25 * 2.0 * kPi * 197.0 / 48000.0;
        auto limit = [slope](const Setting& s) {
            const double mix = s.r.mix * 0.01;
            return 1.25 * slope * (std::min(1.0, (1.0 - mix) / 0.25) + std::min(1.0, mix / 0.75) / (1.0 - s.r.feedback * 0.01));
        };
        const Setting base{rdl(100.0f), false, 4, true};
        auto with = [&](auto change) { Setting s = base; change(s); return s; };
        const std::vector<std::pair<juce::String, Setting>> others = {
            {"on / off", with([](Setting& s) { s.r.on = false; })},
            {"section on / off", with([](Setting& s) { s.section = false; })},
            {"time 100 / 250 ms", with([](Setting& s) { s.r.timeMs = 250.0f; })},
            {"Free / Host", with([](Setting& s) { s.host = true; s.note = 7; })},
            {"feedback 30 / 60 %", with([](Setting& s) { s.r.feedback = 60.0f; })},
            {"mix 35 / 100 %", with([](Setting& s) { s.r.mix = 100.0f; })},
            {"mix 35 / 0 %", with([](Setting& s) { s.r.mix = 0.0f; })},
            {"low cut 100 / 1000 Hz", with([](Setting& s) { s.r.lowCutHz = 1000.0f; })},
            {"high cut 6000 / 1000 Hz", with([](Setting& s) { s.r.highCutHz = 1000.0f; })},
        };
        for (const auto& [name, other] : others) {
            Rig r;
            for (int b = 0; b < 700; ++b) {
                if (b % 23 == 0) { // 31 switches
                    const auto& s = (b / 23) % 2 == 0 ? base : other;
                    apply(r.p, s.r, s.host, s.note);
                    set(r.p, P::kPostFxSecOn, s.section ? 1.0f : 0.0f);
                }
                r.run(256);
            }
            const double bound = std::max(limit(base), limit(other));
            const double step = std::max(maxStep(r.out[0]), maxStep(r.out[1]));
            check(step <= bound, "K switching " + name, "step " + sci(step) + ", bound " + sci(bound));
        }
    }

    // ---------------- latency and tail ----------------
    {
        Rig r;
        auto& p = r.p;
        const int lat = p.getLatencySamples();
        auto tail = [&] { return p.getTailLengthSeconds(); };
        auto core = [](float time, float fb) { return ReverseDelay::tailSeconds(rdl(time, fb)); };
        check(tail() == 30.0, "L1 tail 30 s with the effect off");
        apply(p, rdl(500.0f, 30.0f));
        check(tail() == 30.0, "L2 short repeats: still 30 s", juce::String(tail(), 2));
        apply(p, rdl(2000.0f, 95.0f));
        check(tail() == core(2000.0f, 95.0f) && tail() > 300.0, "L3 2000 ms, 95 %: the core's tail", juce::String(tail(), 2) + " s");
        set(p, P::kRevOn, 1.0f);
        check(tail() == core(2000.0f, 95.0f) + 30.0, "L4 with the reverb behind: tails add", juce::String(tail(), 2) + " s");
        apply(p, rdl(500.0f, 30.0f));
        check(tail() == core(500.0f, 30.0f) + 30.0, "L4b short repeats into the reverb: tails add", juce::String(tail(), 2) + " s");
        set(p, P::kRevOn, 0.0f);
        set(p, P::kShimmerOn, 1.0f);
        set(p, P::kShimmerFreeze, 1.0f);
        check(std::isinf(tail()), "L5 Shimmer Freeze stays infinite");
        set(p, P::kShimmerOn, 0.0f); set(p, P::kShimmerFreeze, 0.0f);
        apply(p, rdl(100.0f, 95.0f), true, 2); // 1/4: 2000 ms at 30 BPM
        check(tail() == core(2000.0f, 95.0f), "L6 Host 1/4: upper bound (30 BPM), whatever TIME says", juce::String(tail(), 2) + " s");
        apply(p, rdl(2000.0f, 95.0f), true, 7); // 1/16: 500 ms at 30 BPM
        r.head.bpm = 30.0;
        r.run(512);
        check(tail() == core(500.0f, 95.0f) && p.getReverseNoteMs() == 500.0f, "L7 Host 1/16: bound = the longest it can be",
              juce::String(tail(), 2) + " s");
        set(p, P::kPostFxSecOn, 0.0f);
        check(tail() == 30.0, "L8 section off: 30 s");
        set(p, P::kPostFxSecOn, 1.0f);
        r.run(512);
        p.performHousekeeping();
        check(p.getLatencySamples() == lat, "L9 latency unchanged", juce::String(lat));
    }

    // ---------------- no allocation with the effect on ----------------
    {
        Rig r(48000.0, 64);
        apply(r.p, rdl(100.0f, 95.0f, 60.0f));
        r.run(64);
        for (auto& ch : r.out) ch.reserve(1u << 20);
        r.sizes.reserve(1024);
        g_allocs = 0;
        for (int i = 0; i < 90; ++i) {
            auto s = rdl(i % 3 == 0 ? 100.0f : 700.0f, i % 5 == 0 ? 0.0f : 95.0f, i % 7 == 0 ? 0.0f : 80.0f);
            s.on = i % 11 != 0;
            apply(r.p, s, (i / 9) % 2 == 1, i % 8);
            set(r.p, P::kPostFxSecOn, i % 13 == 0 ? 0.0f : 1.0f);
            r.run(i % 2 == 0 ? 64 : 4096);
        }
        check(g_allocs.load() == 0, "A1 no operator new in processBlock with the reverse on", juce::String(g_allocs.load()));
    }

    // ---------------- state and presets ----------------
    {
        BuzzRigProcessor a, b;
        const auto t = rdl(1234.0f, 77.0f, 64.0f, 250.0f, 3500.0f);
        apply(a, t, true, 6);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        bool values = true;
        for (auto* id : kIds) values = values && get(a, id) == get(b, id);
        check(values && stateOf(b) == saved, "S1 save -> load -> save is identical");

        // an old session: the same state without any rdl PARAM, loaded over an instance with the effect on
        Rig live, fresh;
        const auto current = stateOf(fresh.p);
        auto xml = juce::AudioProcessor::getXmlFromBinary(current.getData(), static_cast<int>(current.getSize()));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->hasTagName("PARAM") && e->getStringAttribute("id").startsWith("rdl")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        apply(live.p, rdl(100.0f, 80.0f, 80.0f), true, 6);
        live.render(24000, 512); fresh.render(24000, 512);
        const bool audibleBefore = !same(live, fresh);
        live.p.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        bool defaults = true;
        for (auto* id : kIds) {
            auto* q = live.p.getAPVTS().getParameter(id);
            defaults = defaults && std::abs(q->getValue() - q->getDefaultValue()) < 1.0e-6f;
        }
        check(removed == 8 && audibleBefore && defaults, "S2 old session: all eight back to defaults, effect off", juce::String(removed));
        live.p.prepareToPlay(48000.0, 512); fresh.p.prepareToPlay(48000.0, 512);
        for (Rig* r : {&live, &fresh}) { r->out[0].clear(); r->out[1].clear(); r->pos = 0; }
        live.render(24000, 512); fresh.render(24000, 512);
        check(same(live, fresh), "S3 after the old session the sound equals a fresh instance");

        BuzzRigProcessor c;
        bool presets = true;
        for (int i = 0; i < c.getNumPrograms(); ++i) {
            set(c, P::kRdlOn, 1.0f);
            c.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            presets = presets && get(c, P::kRdlOn) == get(fresh, P::kRdlOn) && (i >= 9 || get(c, P::kRdlOn) == 0.0f);
        }
        check(presets, "S4 every factory preset decides about the effect itself, the first nine turn it off");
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
        auto* mod = dynamic_cast<juce::Button*>(byId(*editor, "postFx.reverseDelay")); // 16-ui-post
        bool found = mod != nullptr;
        for (auto* id : kIds) found = found && byId(*editor, id) != nullptr;
        check(found, "E1 one control per rdl parameter");
        if (found) {
            bool hidden = true;
            for (auto* id : kIds) hidden = hidden && (juce::String(id) == P::kRdlOn || !shown(byId(*editor, id), editor.get()));
            check(hidden, "E2 hidden while another effect is open");
            mod->onClick();
            bool visible = true;
            for (auto* id : kIds) visible = visible && shown(byId(*editor, id), editor.get());
            check(visible, "E3 Reverse Delay shows all eight");
            check(stateOf(p) == before, "E4 opening and picking leave the state byte-identical");
            auto on = [&](const char* id) { return byId(*editor, id)->isEnabled(); };
            check(on(P::kRdlTime) && !on(P::kRdlNote), "E5 Free: TIME on, NOTE off");
            png("rdl-default");
            set(p, P::kRdlSync, 1.0f); set(p, P::kRdlOn, 1.0f); set(p, P::kRdlNote, 0.0f);
            set(p, P::kTremOn, 1.0f);
            rig.head.bpm = 30.0;
            rig.run(512);
            timer->timerCallback();
            check(!on(P::kRdlTime) && on(P::kRdlNote), "E6 Host: NOTE on, TIME off");
            png("rdl-host-clamped");
            set(p, P::kRdlNote, 7.0f); rig.head.bpm = 300.0; rig.run(512);
            png("rdl-host-min");
            set(p, P::kRdlNote, 4.0f); rig.head.bpm = 137.3; rig.run(512);
            png("rdl-host");
            dynamic_cast<juce::Button*>(byId(*editor, P::kRdlOn))->setToggleState(false, juce::sendNotificationSync);
            dynamic_cast<buzzrig::ModeSwitch*>(byId(*editor, P::kRdlNote))->choose(2);
            check(get(p, P::kRdlOn) < 0.5f && juce::roundToInt(get(p, P::kRdlNote)) == 2, "E7 controls write the parameters");
        }
        set(p, P::kTremOn, 0.0f);
        set(p, P::kRdlOn, 1.0f);
        check(p.describeOversampling(BuzzRigProcessor::Area::PostFx) == "REVERSE 1x", "E8 status readout names the effect",
              p.describeOversampling(BuzzRigProcessor::Area::PostFx));
    }

    // ---------------- CPU, reported only ----------------
    {
        // 20 s at 48 kHz, neutral chain, best of 5 alternating runs.
        for (int block : {64, 512}) {
            Rig off(48000.0, block), on(48000.0, block);
            apply(on.p, rdl());
            double best[2] = {1.0e9, 1.0e9};
            for (int it = 0; it < 5; ++it)
                for (int k = 0; k < 2; ++k) {
                    Rig& r = k == 0 ? off : on;
                    juce::AudioBuffer<float> source(2, block), buf(2, block);
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < block; ++i) source.setSample(c, i, noise(i, c));
                    juce::MidiBuffer midi;
                    const auto start = std::chrono::steady_clock::now();
                    for (int done = 0; done < 960000; done += block) {
                        buf.makeCopyOf(source, true);
                        r.p.processBlock(buf, midi);
                    }
                    best[k] = std::min(best[k], std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
                }
            std::cout << "INFO  CPU block " << block << ": off " << sci(best[0] / 20.0 * 100.0) << " %, on "
                      << sci(best[1] / 20.0 * 100.0) << " % of real time, difference " << sci((best[1] - best[0]) / 20.0 * 100.0) << " %\n";
        }
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
