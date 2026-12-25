// buzzrig_ir_start_test — the render is right from the very first sample: the cabinet IR (v3 card 11-ir-start) and
// the amp (05-amp-start).
//
// Full BuzzRigProcessor, offline, no warm-up: what a host renders right after prepareToPlay(). Criteria:
//   * six fresh instances are bit-identical from sample 0 (44.1 / 48 / 96 kHz x 64 / 512, orders "setup -> prepare",
//     "state -> prepare", "prepare -> state -> prepare", built-in and temporary WAV IR, missing IR file);
//   * that start is the right cabinet: within kRefTol of the same setup rendered after a long silent warm-up.
//     This needs the chain reduced to the cabinet ("cab only"): after silence the gate and the amp of the full
//     chain are in another state than at a cold start, whatever the cabinet does;
//   * a repeated prepareToPlay() / a sample-rate change: cab only, the same samples as a fresh instance; full
//     chain, no dependence on what was played before;
//   * a newer choice is never overwritten by an older load from the pool; a load during playback still crossfades;
//   * cab IR picks under sound (11-conv-race): a linear 50 ms crossfade without a step, the last pick wins, no
//     new/delete inside process(), replaced convolutions are freed;
//   * the amp has no fade-in on the first block after creation / prepareToPlay() (nor after reset() on the same
//     channel), and keeps its 15 ms fade for a channel change or a model swap during playback.
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

// Heap traffic of this thread while a Count is alive: what process() and collectGarbage() do.
thread_local bool g_count = false;
thread_local int g_news = 0, g_deletes = 0;

void* operator new(std::size_t n) {
    if (g_count) ++g_news;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept {
    if (g_count && p != nullptr) ++g_deletes;
    std::free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace {

struct Count {
    Count() { g_news = g_deletes = 0; g_count = true; }
    ~Count() { g_count = false; }
};

using buzzrig::BuzzRigProcessor;
using buzzrig::NamAmpEngine;

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

constexpr int kInstances = 6;
constexpr double kRenderSec = 0.2;
constexpr double kRefTol = 1.0e-4; // -80 dBFS: cold start vs the same setup after a warm-up

using Out = std::vector<float>; // L then R

void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

juce::File writeIr(const juce::File& dir, const juce::String& name, float decay, uint32_t seed) {
    constexpr int n = 2048;
    juce::AudioBuffer<float> b(1, n);
    uint32_t s = seed;
    for (int i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        const float r = (static_cast<float>(s >> 8) / 16777216.0f - 0.5f) * 2.0f;
        b.setSample(0, i, (i == 0 ? 1.0f : 0.3f * r) * std::exp(-decay * static_cast<float>(i) / n));
    }
    const auto f = dir.getChildFile(name);
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, n); }
    return f;
}

std::unique_ptr<BuzzRigProcessor> makeProc() {
    auto p = std::make_unique<BuzzRigProcessor>();
    p->setNonRealtime(true);
    return p;
}

void prepare(BuzzRigProcessor& p, double sr, int block) {
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);
}

// Deterministic signal that is non-zero from sample 0.
Out render(BuzzRigProcessor& p, double sr, int block, int numSamples = 0) {
    const int n = numSamples > 0 ? numSamples : static_cast<int>(sr * kRenderSec);
    Out out(static_cast<size_t>(2 * n));
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    uint32_t s = 12345u;
    for (int pos = 0; pos < n; pos += block) {
        const int len = std::min(block, n - pos);
        juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, len);
        for (int i = 0; i < len; ++i) {
            s = s * 1664525u + 1013904223u;
            const float noise = (static_cast<float>(s >> 8) / 16777216.0f - 0.5f) * 0.1f;
            const float v = static_cast<float>(0.2 * std::cos(6.283185307 * 110.0 * (pos + i) / sr)) + noise;
            view.setSample(0, i, v);
            view.setSample(1, i, v);
        }
        p.processBlock(view, midi);
        for (int i = 0; i < len; ++i) {
            out[static_cast<size_t>(pos + i)] = view.getSample(0, i);
            out[static_cast<size_t>(n + pos + i)] = view.getSample(1, i);
        }
    }
    return out;
}

void warmUp(BuzzRigProcessor& p, double sr, int block) {
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    const int blocks = static_cast<int>(std::ceil(1.0 * sr / block));
    for (int i = 0; i < blocks; ++i) {
        buf.clear();
        p.processBlock(buf, midi);
        if (i < 200) sleepMs(2); // give the Convolution's background loader wall-clock time
    }
}

double maxDiff(const Out& a, const Out& b) {
    if (a.size() != b.size()) return 1.0e9;
    double m = 0;
    for (size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(double(a[i]) - double(b[i])));
    return m;
}

std::string fmt(double v) { return juce::String(v, 9).toStdString(); }

bool waitFor(const std::function<bool()>& pred, int timeoutMs = 8000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!pred()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        sleepMs(2);
    }
    return true;
}

bool waitForIr(BuzzRigProcessor& p, int slot, const juce::File& f) {
    return waitFor([&] { const auto i = p.getCabSlotInfo(slot); return i.isCustomIr && i.filePath == f.getFullPathName(); });
}

struct Files { juce::File irA, irB, missing, corrupt; };

enum class Ir { builtin, custom };

// Non-default choice on both cabs, made with the calls the editor uses. waitLoaded = false: no time for the pool.
void choose(BuzzRigProcessor& p, Ir ir, const Files& f, bool waitLoaded) {
    if (ir == Ir::builtin) {
        p.loadBuiltinCab(0, 0);
        p.loadBuiltinCab(1, 3);
    } else {
        p.loadCabIrFileAsync(0, f.irA);
        p.loadCabIrFileAsync(1, f.irB);
        if (waitLoaded) { waitForIr(p, 0, f.irA); waitForIr(p, 1, f.irB); }
    }
}

juce::MemoryBlock stateOf(Ir ir, const Files& f) {
    auto p = makeProc();
    choose(*p, ir, f, true);
    juce::MemoryBlock mb;
    p->getStateInformation(mb);
    return mb;
}

juce::MemoryBlock withCabPath(const juce::MemoryBlock& state, const juce::File& file) {
    auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    if (auto* cabs = xml->getChildByName("CAB_SLOTS"))
        for (auto* e : cabs->getChildIterator())
            e->setAttribute("filePath", file.getFullPathName());
    juce::MemoryBlock out;
    juce::AudioProcessor::copyXmlToBinary(*xml, out);
    return out;
}

void restore(BuzzRigProcessor& p, const juce::MemoryBlock& s) { p.setStateInformation(s.getData(), static_cast<int>(s.getSize())); }

// Silence through the chain without waiting for anything.
void warmUpSilent(BuzzRigProcessor& p, int block, int blocks) {
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    for (int i = 0; i < blocks; ++i) {
        buf.clear();
        p.processBlock(buf, midi);
    }
}

// Everything but the cabinet out of the way (the gate threshold at its minimum).
void isolateCab(BuzzRigProcessor& p) {
    for (const char* id : {"ampSecOn", "secPreFxOn", "secPitchOn", "secDriveOn", "secModOn", "eqSecOn", "postFxSecOn", "gateThresh"})
        p.getAPVTS().getParameter(id)->setValueNotifyingHost(0.0f);
}

enum class Order { prepareOnly, statePrepare, prepareStatePrepare };
const char* name(Order o) {
    return o == Order::prepareOnly ? "prepare" : o == Order::statePrepare ? "state->prepare" : "prepare->state->prepare";
}

std::unique_ptr<BuzzRigProcessor> setUp(Order order, Ir ir, const Files& f, const juce::MemoryBlock* state,
                                        double sr, int block, bool cabOnly = false) {
    auto p = makeProc();
    if (order == Order::prepareOnly) {
        if (cabOnly) isolateCab(*p);
        if (state == nullptr) choose(*p, ir, f, false);
        prepare(*p, sr, block);
    } else {
        if (order == Order::prepareStatePrepare) prepare(*p, sr, block);
        restore(*p, *state);
        if (cabOnly) isolateCab(*p); // after the restore: the state carries its own parameter values
        prepare(*p, sr, block);
    }
    return p;
}

// Six cold starts, full chain and cab only, plus the warmed-up reference. Returns the first cab-only render.
Out matrixCase(const std::string& label, const std::function<std::unique_ptr<BuzzRigProcessor>(bool cabOnly)>& make,
               double sr, int block) {
    Out first;
    for (bool cabOnly : {false, true}) {
        double spread = 0;
        for (int i = 0; i < kInstances; ++i) {
            auto p = make(cabOnly);
            const auto out = render(*p, sr, block);
            if (i == 0) first = out;
            else spread = std::max(spread, maxDiff(first, out));
        }
        check(spread == 0.0, label + (cabOnly ? " [cab only]" : " [full chain]") + " six instances bit-identical from sample 0",
              "max diff " + fmt(spread));
    }
    auto ref = make(true);
    sleepMs(100);
    warmUp(*ref, sr, block);
    const double toRef = maxDiff(first, render(*ref, sr, block));
    check(toRef <= kRefTol, label + " starts with the chosen cabinet", "vs warmed-up " + fmt(toRef));
    return first;
}

// ---------------------------------------------------------------------------------------------------------------------
// 05-amp-start
// ---------------------------------------------------------------------------------------------------------------------

// Nothing but the amp section.
void isolateAmp(BuzzRigProcessor& p) {
    for (const char* id : {"cabSecOn", "secPreFxOn", "secPitchOn", "secDriveOn", "secModOn", "eqSecOn", "postFxSecOn", "gateThresh"})
        p.getAPVTS().getParameter(id)->setValueNotifyingHost(0.0f);
}

double energy(const Out& a, double sr, double ms) { // left channel, from sample 0
    double e = 0;
    for (size_t i = 0, n = static_cast<size_t>(sr * ms / 1000.0); i < n; ++i) e += double(a[i]) * a[i];
    return e;
}

void ampColdStarts(double sr, int block) {
    const auto at = juce::String(sr / 1000.0, 1).toStdString() + "k/" + std::to_string(block) + " built-in amp";
    for (bool ampOnly : {false, true}) {
        const std::string chain = ampOnly ? " [amp only]" : " [full chain]";
        auto make = [&] {
            auto p = makeProc();
            if (ampOnly) isolateAmp(*p);
            prepare(*p, sr, block);
            return p;
        };
        const auto fresh = render(*make(), sr, block);
        auto p = make();
        prepare(*p, sr, block);
        const double untouched = maxDiff(fresh, render(*p, sr, block));
        check(untouched == 0.0, at + chain + " fresh == prepared twice, from sample 0", fmt(untouched));
        prepare(*p, sr, block);
        const double played = maxDiff(fresh, render(*p, sr, block));
        check(played == 0.0, at + chain + " fresh == re-prepared after playing", fmt(played));

        if (!ampOnly) continue; // the energy of the amp itself, without the gate and what follows

        auto warm = make(); // as the offline renderer warms up: silence, then releaseResources()
        warmUpSilent(*warm, block, 64);
        warm->releaseResources();
        const double ratio = energy(fresh, sr, 5.0) / energy(render(*warm, sr, block), sr, 5.0);
        check(ratio > 0.8 && ratio < 1.25, at + chain + " first 5 ms are not attenuated", "energy vs warm " + fmt(ratio));

        auto late = make(), always = make(); // the section is switched on for the first time while the host plays
        auto* on = late->getAPVTS().getParameter("ampSecOn");
        on->setValueNotifyingHost(0.0f);
        render(*late, sr, block);
        render(*always, sr, block);
        on->setValueNotifyingHost(1.0f);
        const double in = energy(render(*late, sr, block), sr, 5.0) / energy(render(*always, sr, block), sr, 5.0);
        check(in < 0.2, at + chain + " first switch-on during playback fades in", "energy vs always on " + fmt(in));
    }
}

// Memoryless one-tap capture (y = 0.5 x) at the host rate: whatever a channel change or a swap brings in has no state
// of its own, so the output of an engine that did neither is the exact reference for the fade.
juce::File writeTap(const juce::File& dir, double sr) {
    const auto f = dir.getChildFile("tap" + juce::String(int(sr)) + ".nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":1,\"bias\":false},"
                      "\"weights\":[0.5],\"sample_rate\":" + juce::String(int(sr)) + "}");
    return f;
}

struct Eng {
    NamAmpEngine e;
    double sr;
    int block;
    juce::int64 pos = 0;
    Eng(double s, int b) : sr(s), block(b) { e.prepare(sr, block); }
    void load(int ch, const juce::File& f) { check(e.loadNamModel(ch, f).isEmpty(), "engine fixture loads"); }
    // n samples of a 110 Hz sine through the amp, in blocks of at most `block`; `allocs` adds up operator new.
    std::vector<float> run(int n, int ch, int* allocs = nullptr) {
        std::vector<float> out(static_cast<size_t>(n));
        juce::AudioBuffer<float> buf(2, block);
        for (int off = 0; off < n; off += block) {
            const int m = std::min(block, n - off);
            juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, m);
            for (int i = 0; i < m; ++i) {
                const float v = static_cast<float>(0.2 * std::sin(6.283185307179586 * 110.0 * double(pos++) / sr));
                view.setSample(0, i, v);
                view.setSample(1, i, v);
            }
            {
                const Count count;
                e.process(view, ch, buzzrig::AmpChannelParams{}, false);
                if (allocs != nullptr) *allocs += g_news;
            }
            std::copy(view.getReadPointer(0), view.getReadPointer(0) + m, out.begin() + off);
        }
        return out;
    }
    std::vector<float> pedal(int n) {
        std::vector<float> out(static_cast<size_t>(n));
        juce::AudioBuffer<float> buf(2, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                buf.setSample(c, i, static_cast<float>(0.2 * std::cos(6.283185307179586 * 110.0 * i / sr)));
        e.processPedal(buf, 0.0f, 0.0f, false, false);
        std::copy(buf.getReadPointer(0), buf.getReadPointer(0) + n, out.begin());
        return out;
    }
};

double maxStep(const std::vector<float>& a, size_t from, size_t to) {
    double m = 0;
    for (size_t i = from + 1; i < to; ++i) m = std::max(m, std::abs(double(a[i]) - double(a[i - 1])));
    return m;
}

void ampEngineCases(const juce::File& dir, double sr, int block) {
    const auto at = juce::String(sr / 1000.0, 1).toStdString() + "k/" + std::to_string(block) + " engine ";
    const auto tap = writeTap(dir, sr);
    const int fade = static_cast<int>(sr * 0.015), n = 3 * fade, settle = static_cast<int>(sr * 0.2);

    // The reference start: an engine that has already played and was reset().
    auto warm = [&](bool nam) {
        auto w = std::make_unique<Eng>(sr, block);
        if (nam) w->load(0, tap);
        w->run(block, 0);
        w->e.reset();
        w->pos = 0;
        return w->run(n, 0);
    };
    for (bool nam : {false, true}) {
        const std::string what = at + (nam ? "NAM" : "built-in");
        const auto want = warm(nam);
        Eng fresh(sr, block);
        if (nam) fresh.load(0, tap); // published after prepare(): the model arrives between prepare and the first block
        int allocs = 0;
        const auto got = fresh.run(n, 0, &allocs);
        check(got == want, what + " first block after prepare has no fade", "sample " + std::to_string(fade / 3) + ": "
                                                                               + fmt(got[size_t(fade / 3)]) + " vs " + fmt(want[size_t(fade / 3)]));
        check(allocs == 0, what + " first block allocates nothing", std::to_string(allocs));

        Eng again(sr, block);
        if (nam) again.load(0, tap);
        again.run(settle, 0);
        again.e.prepare(sr, block);
        again.pos = 0;
        check(again.run(n, 0) == want, what + " re-prepared after playing starts the same way");

        Eng other(sr, block); // the channel is changed while the host is stopped
        if (nam) { other.load(0, tap); other.load(1, tap); }
        other.run(settle, 1);
        other.e.prepare(sr, block);
        other.pos = 0;
        const auto switched = other.run(n, 0);
        double d = 0;
        for (size_t i = 0; i < switched.size(); ++i) d = std::max(d, std::abs(double(switched[i]) - double(want[i])));
        check(d <= 1.0e-4, what + " channel changed before the re-prepare: no fade either", "max diff " + fmt(d));

        Eng reset(sr, block); // releaseResources() / the renderer's warm-up, then playback without a prepare()
        if (nam) reset.load(0, tap);
        reset.run(settle, 0);
        reset.e.reset();
        reset.pos = 0;
        check(reset.run(n, 0) == want, what + " after reset() on the same channel there is no fade");

        Eng late(sr, block); // playback began with the section off
        if (nam) late.load(0, tap);
        late.e.skipped();
        const auto faded = late.run(n, 0);
        double err = 0;
        for (int i = 0; i < n; ++i) {
            const float alpha = i < fade ? 1.0f - static_cast<float>(fade - i) / static_cast<float>(fade) : 1.0f;
            err = std::max(err, std::abs(double(faded[size_t(i)]) - double(want[size_t(i)] * alpha)));
        }
        check(err <= 1.0e-6, what + " switched on after skipped blocks: the 15 ms fade-in", "max error " + fmt(err));
    }

    // During playback: exactly the linear fade-in over 15 ms, at a zero crossing so that its own start is no step.
    // A swap has no fade-in (05-amp-swap): the old model plays on for 30 ms and crossfades into the new one in 15. Here both are
    // the same capture, so the sound must go on unchanged all the way through.
    for (bool swap : {false, true}) {
        const std::string what = at + (swap ? "model swap" : "channel change");
        Eng ref(sr, block), live(sr, block);
        for (Eng* x : {&ref, &live}) { x->load(0, tap); x->load(1, tap); x->run(settle, 0); }
        const auto probe = ref.run(2 * static_cast<int>(sr / 110.0), 0);
        int cut = 1;
        while (cut < int(probe.size()) && !(probe[size_t(cut - 1)] < 0.0f && probe[size_t(cut)] >= 0.0f)) ++cut;
        const auto before = live.run(cut, 0);
        if (swap) live.load(0, tap);
        int allocs = 0;
        const int len = swap ? std::max(n, 5 * fade) : n;
        const auto got = live.run(len, swap ? 0 : 1, &allocs);
        // Same history again, without the change.
        Eng same(sr, block);
        same.load(0, tap);
        same.run(settle, 0);
        same.run(cut, 0);
        const auto want = same.run(len, 0);
        double err = 0, after = 0; // after: what differs once the fade is over
        for (int i = 0; i < len; ++i) {
            const float alpha = i < fade && !swap ? 1.0f - static_cast<float>(fade - i) / static_cast<float>(fade) : 1.0f;
            const double d = std::abs(double(got[size_t(i)]) - double(want[size_t(i)] * alpha));
            err = std::max(err, d);
            if (i >= fade) after = std::max(after, d);
        }
        // A swap is exact. The other channel's tone filters are flat too, but round differently in float.
        check(err <= (swap ? 1.0e-6 : 1.0e-4), what + (swap ? " for the same model during playback is not heard" : " during playback is a linear 15 ms fade-in"),
              "max error " + fmt(err) + ", after the fade " + fmt(after));
        auto joined = before;
        joined.insert(joined.end(), got.begin(), got.end());
        const double step = maxStep(joined, 0, joined.size()), still = maxStep(want, 0, want.size());
        check(still > 0.0 && step <= 1.2 * still, what + " makes no step", fmt(step) + " vs stationary " + fmt(still));
        check(allocs == 0, what + " allocates nothing on the audio thread", std::to_string(allocs));
    }

    // Pedal NAM: the model installed by prepare() and the one that arrives after it sound the same, from the dry signal.
    Eng early(sr, block), late(sr, block);
    check(early.e.loadPedalModel(tap).isEmpty(), "engine fixture loads");
    early.e.prepare(sr, block);
    check(late.e.loadPedalModel(tap).isEmpty(), "engine fixture loads");
    const auto a = early.pedal(block), b = late.pedal(block);
    const double mix = 1.0 / fade, dry = 0.2;
    check(a == b && std::abs(a[0] - dry * (1.0 - 0.5 * mix)) < 1.0e-6, at + "pedal still blends in from the dry signal",
          fmt(a[0]));

    // prepare() leaves nothing for the first block to swap: the replaced model is already with the housekeeping.
    Eng held(sr, block);
    held.load(0, tap);
    held.run(block, 0);
    held.e.collectGarbage();
    held.e.prepare(sr, block);
    int released = 0;
    {
        const Count count;
        held.e.collectGarbage();
        released = g_deletes;
    }
    check(released > 0, at + "re-prepare installs the model itself", std::to_string(released) + " blocks released");
}

// ---------------------------------------------------------------------------------------------------------------------
// 11-conv-race: cabinet IR picks while the audio runs
// ---------------------------------------------------------------------------------------------------------------------

using buzzrig::DualCabIR;
constexpr double kCabSr = 48000.0;
constexpr int kCabFade = 2400; // 50 ms, the length and linear shape of juce::dsp::Convolution's own crossfade
constexpr double kStepMargin = 1.2; // largest sample step across a swap vs the settled signals, as for the amp

juce::File writeTapIr(const juce::File& dir, const juce::String& name, float gain) {
    juce::AudioBuffer<float> b(1, 16);
    b.clear();
    b.setSample(0, 0, gain); // memoryless once loaded: a new engine is settled from its first sample
    const auto f = dir.getChildFile(name);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), kCabSr, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()); }
    return f;
}

// Cab A alone on a 110 Hz sine; `heap` adds up operator new / delete inside process().
struct CabRig {
    DualCabIR cab;
    buzzrig::CabChannelParams a, b;
    int block, heap = 0;
    juce::int64 pos = 0;
    explicit CabRig(int blockSize, const juce::File& ir = {}) : block(blockSize) {
        b.enabled = false;
        if (ir != juce::File()) cab.loadCustomIR(0, ir); // before the first prepare()
        cab.prepare(kCabSr, block);
    }
    std::vector<float> run(int n, const std::function<float(int)>& weight = {}) {
        std::vector<float> out(static_cast<size_t>(n));
        juce::AudioBuffer<float> buf(2, block);
        for (int off = 0; off < n; off += block) {
            const int m = std::min(block, n - off);
            juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, m);
            for (int i = 0; i < m; ++i) {
                float v = static_cast<float>(0.2 * std::sin(6.283185307179586 * 110.0 * double(pos++) / kCabSr));
                if (weight) v *= weight(off + i);
                view.setSample(0, i, v);
                view.setSample(1, i, v);
            }
            {
                const Count count;
                cab.process(view, a, b, true);
                heap += g_news + g_deletes;
            }
            std::copy(view.getReadPointer(0), view.getReadPointer(0) + m, out.begin() + off);
        }
        return out;
    }
};

double maxDiffFrom(const std::vector<float>& a, const std::vector<float>& b, size_t from = 0) {
    double m = 0;
    for (size_t i = from; i < a.size(); ++i) m = std::max(m, std::abs(double(a[i]) - double(b[i])));
    return m;
}

void cabSwapCases(const juce::File& dir, const Files& f) {
    const auto plus = writeTapIr(dir, "plus.wav", 1.0f), minus = writeTapIr(dir, "minus.wav", -1.0f);
    constexpr int settle = 24000, n = 12000;

    for (int block : {64, 512}) {
        const auto at = "cab " + std::to_string(block) + " ";
        {
            // Exact shape: with one-sample IRs +g and -g the expected mix g*x*s - g*x*(1-s) is what the +g cab
            // makes of x*(2s-1), filters included.
            CabRig live(block, plus), ref(block, plus);
            live.run(settle);
            ref.run(settle);
            live.cab.loadCustomIR(0, minus);
            sleepMs(200); // (the previous path delivered the IR from JUCE's own thread)
            const auto got = live.run(n);
            const auto want = ref.run(n, [](int i) {
                return i < kCabFade ? 1.0f - 2.0f * float(i + 1) / float(kCabFade) : -1.0f;
            });
            const double err = maxDiffFrom(got, want);
            check(err <= 1.0e-5, at + "swap during playback is a linear 50 ms crossfade", "max error " + fmt(err));
            check(live.heap == 0, at + "swap: no new/delete on the audio thread", std::to_string(live.heap));
        }
        {
            CabRig live(block, f.irA), a(block, f.irA), b(block, f.irB);
            live.run(settle);
            const auto stillA = a.run(settle + n), stillB = b.run(settle + n);
            const double still = std::max(maxStep(stillA, settle, settle + n), maxStep(stillB, settle, settle + n));
            auto joined = live.run(block);
            live.cab.loadCustomIR(0, f.irB);
            sleepMs(200);
            const auto got = live.run(n);
            joined.insert(joined.end(), got.begin(), got.end());
            const double step = maxStep(joined, 0, joined.size());
            check(still > 0.0 && step <= kStepMargin * still, at + "swap on a sine makes no step",
                  fmt(step) + " vs stationary " + fmt(still));
        }
        {
            // Picks faster than the fade, and nobody collects in between: the last one still arrives.
            CabRig live(block, f.irA), last(block);
            live.run(settle);
            auto joined = live.run(block);
            const auto pick = [&](int k) {
                if (k % 2 == 0) live.cab.loadCustomIR(0, k % 4 == 0 ? f.irB : f.irA);
                else            live.cab.loadBuiltinIR(0, k % 4);
                const auto part = live.run(480);
                joined.insert(joined.end(), part.begin(), part.end());
            };
            for (int k = 0; k < 9; ++k) pick(k);
            live.cab.loadBuiltinIR(0, 0);
            const auto tail = live.run(settle);
            joined.insert(joined.end(), tail.begin(), tail.end());
            last.cab.loadBuiltinIR(0, 0);
            last.run(settle);
            last.pos = live.pos - n;
            last.run(n / 2);
            const auto want = last.run(n / 2);
            const std::vector<float> end(tail.end() - n / 2, tail.end());
            const double d = maxDiffFrom(end, want);
            check(d <= 1.0e-4, at + "quick picks during a fade: the last one wins", fmt(d));
            double still = 0;
            for (int k = 0; k < 6; ++k) {
                CabRig s(block, k == 0 ? f.irA : k == 1 ? f.irB : juce::File());
                if (k >= 2) s.cab.loadBuiltinIR(0, k - 2);
                s.run(settle);
                const auto o = s.run(n);
                still = std::max(still, maxStep(o, 0, o.size()));
            }
            const double step = maxStep(joined, 0, joined.size());
            check(step <= kStepMargin * still, at + "quick picks make no step", fmt(step) + " vs stationary " + fmt(still));
            check(live.heap == 0, at + "quick picks: no new/delete on the audio thread", std::to_string(live.heap));
            live.cab.collectGarbage();
            check(live.cab.liveConvolutions() == 2, at + "replaced convolutions are freed",
                  std::to_string(live.cab.liveConvolutions()) + " alive");
        }
        {
            CabRig live(block, f.irA), ref(block, f.irB);
            live.run(settle);
            live.cab.loadCustomIR(0, f.irB);
            sleepMs(200);
            live.run(480); // in the middle of the fade
            ref.run(settle + 480);
            live.cab.reset();
            ref.cab.reset();
            const double d = maxDiffFrom(live.run(n), ref.run(n));
            check(d <= 1.0e-6, at + "reset() ends a running fade on the new IR", fmt(d));
        }
        {
            // 1000 picks under sound from another thread, file and built-in, on both cabs.
            CabRig live(block);
            live.b.enabled = true;
            std::atomic<bool> stop{false}, finite{true};
            int most = 0;
            std::thread audio([&] {
                while (!stop.load()) {
                    for (float v : live.run(4 * block))
                        if (!std::isfinite(v)) finite = false;
                }
            });
            for (int k = 0; k < 1000; ++k) {
                const int slot = k & 1;
                if (k % 4 < 2) live.cab.loadCustomIR(slot, (k & 4) != 0 ? f.irA : f.irB);
                else           live.cab.loadBuiltinIR(slot, (k / 4) % 4);
                most = std::max(most, live.cab.liveConvolutions());
            }
            live.cab.loadCustomIR(0, f.irA);
            live.cab.loadBuiltinIR(1, 0);
            sleepMs(200);
            stop = true;
            audio.join();
            for (int k = 0; k < 3; ++k) { // the last pick may wait for room to retire the old one: the housekeeping makes it
                live.cab.collectGarbage();
                live.run(settle);
            }
            CabRig want(block, f.irA);
            want.b.enabled = true;
            want.cab.loadBuiltinIR(1, 0);
            want.run(settle);
            want.pos = live.pos - n;
            want.run(n / 2);
            const auto x = want.run(n / 2);
            const auto y = live.run(n);
            want.pos = live.pos - n;
            const double d = maxDiffFrom(want.run(n), y);
            check(finite.load() && live.heap == 0, at + "1000 picks under sound: finite, no new/delete on the audio thread",
                  std::to_string(live.heap));
            check(d <= 1.0e-4, at + "1000 picks under sound: the last pick wins", fmt(d));
            // Two slots, each: the one in play, one fading, one waiting, and what waits for collection.
            check(most <= 8, at + "1000 picks under sound: replaced convolutions do not pile up", std::to_string(most));
        }
    }
    {
        // The plugin's housekeeping frees what the audio thread retired.
        auto p = makeProc();
        prepare(*p, kCabSr, 512);
        p->loadCabIrFileAsync(0, f.irA);
        waitForIr(*p, 0, f.irA);
        sleepMs(100);
        render(*p, kCabSr, 512, settle);
        const int before = p->getNumCabConvolutions();
        p->performHousekeeping();
        const int after = p->getNumCabConvolutions();
        check(before == 3 && after == 2, "housekeeping frees the replaced cab convolution",
              std::to_string(before) + " -> " + std::to_string(after));
    }
}

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;

    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("buzzrig-ir-start-test-" + juce::Uuid().toString());
    dir.createDirectory();
    const juce::ScopeGuard removeDir { [&dir] { dir.deleteRecursively(); } };
    Files f;
    f.irA = writeIr(dir, "irA.wav", 6.0f, 5u);
    f.irB = writeIr(dir, "irB.wav", 9.0f, 77u);
    f.missing = dir.getChildFile("missing.wav");
    f.corrupt = dir.getChildFile("corrupt.wav");
    f.corrupt.replaceWithText("RIFFxxxxWAVEnope");

    const auto builtinState = stateOf(Ir::builtin, f);
    const auto customState = stateOf(Ir::custom, f);

    std::cout << "== A. Cold start matrix\n";
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {64, 512}) {
            const auto at = juce::String(sr / 1000.0, 1).toStdString() + "k/" + std::to_string(block) + " ";
            Out builtinOut, customOut;
            for (Ir ir : {Ir::builtin, Ir::custom})
                for (Order order : {Order::prepareOnly, Order::statePrepare, Order::prepareStatePrepare}) {
                    const juce::MemoryBlock* st = order == Order::prepareOnly ? nullptr
                                                  : ir == Ir::builtin ? &builtinState : &customState;
                    const auto label = at + (ir == Ir::builtin ? "built-in " : "WAV ") + name(order);
                    auto out = matrixCase(label, [&](bool cabOnly) { return setUp(order, ir, f, st, sr, block, cabOnly); }, sr, block);
                    (ir == Ir::builtin ? builtinOut : customOut) = out;
                }
            check(maxDiff(builtinOut, customOut) > 0.01, at + "WAV IR is audibly not the built-in cab",
                  fmt(maxDiff(builtinOut, customOut)));
            const auto missingState = withCabPath(customState, f.missing);
            matrixCase(at + "missing IR file state->prepare",
                       [&](bool cabOnly) { return setUp(Order::statePrepare, Ir::custom, f, &missingState, sr, block, cabOnly); }, sr, block);
        }
    {
        const auto corruptState = withCabPath(customState, f.corrupt);
        matrixCase("48.0k/512 corrupt IR file state->prepare",
                   [&](bool cabOnly) { return setUp(Order::statePrepare, Ir::custom, f, &corruptState, 48000.0, 512, cabOnly); }, 48000.0, 512);
        auto p = setUp(Order::statePrepare, Ir::custom, f, &corruptState, 48000.0, 512);
        check(!p->getCabSlotInfo(0).isCustomIr, "corrupt IR is not reported as loaded");
    }

    std::cout << "== B. Repeated prepareToPlay and sample-rate change\n";
    for (Ir ir : {Ir::builtin, Ir::custom}) {
        const std::string what = ir == Ir::builtin ? "built-in " : "WAV ";
        const auto& st = ir == Ir::builtin ? builtinState : customState;
        for (double sr2 : {48000.0, 96000.0, 44100.0}) {
            const auto to = "48k -> re-prepare " + std::to_string(int(sr2));
            auto fresh = setUp(Order::statePrepare, ir, f, &st, sr2, 512, true);
            const auto want = render(*fresh, sr2, 512);
            auto p = setUp(Order::statePrepare, ir, f, &st, 48000.0, 512, true);
            render(*p, 48000.0, 512);
            prepare(*p, sr2, 512);
            const double d = maxDiff(want, render(*p, sr2, 512));
            check(d == 0.0, what + "[cab only] " + to + " equals a fresh instance", fmt(d));

            Out after[2];
            for (int h = 0; h < 2; ++h) {
                auto q = setUp(Order::statePrepare, ir, f, &st, 48000.0, 512);
                render(*q, 48000.0, 512, h == 0 ? 4800 : 24000);
                prepare(*q, sr2, 512);
                after[h] = render(*q, sr2, 512);
            }
            const double e = maxDiff(after[0], after[1]);
            check(e == 0.0, what + "[full chain] " + to + " does not depend on the history", fmt(e));
        }
    }

    std::cout << "== C. Races: the newest choice wins\n";
    {
        auto want = makeProc();
        choose(*want, Ir::builtin, f, true);
        prepare(*want, 48000.0, 512);
        const auto ref = render(*want, 48000.0, 512);

        double worst = 0;
        bool infoOk = true;
        for (int i = 0; i < 20; ++i) {
            auto p = makeProc();
            restore(*p, customState);            // queued on the pool
            choose(*p, Ir::builtin, f, true);    // newer: must not be overwritten
            sleepMs(i % 5);
            prepare(*p, 48000.0, 512);
            sleepMs(20);
            infoOk &= !p->getCabSlotInfo(0).isCustomIr && !p->getCabSlotInfo(1).isCustomIr;
            worst = std::max(worst, maxDiff(ref, render(*p, 48000.0, 512)));
        }
        check(infoOk, "state with WAV IR, then built-in pick: slot stays built-in");
        check(worst <= kRefTol, "state with WAV IR, then built-in pick: sound stays built-in", fmt(worst));
    }
    {
        bool ok = true;
        for (int i = 0; i < 20; ++i) {
            auto p = makeProc();
            for (int k = 0; k < 6; ++k)
                p->loadCabIrFileAsync(0, k % 2 == 0 ? f.irA : f.irB);
            prepare(*p, 48000.0, 512);
            sleepMs(30);
            ok &= p->getCabSlotInfo(0).filePath == f.irB.getFullPathName();
        }
        check(ok, "six quick WAV picks: the last one wins");
    }
    {
        auto p = makeProc();
        restore(*p, customState);
        juce::MemoryBlock saved; // saved before the pool had any time
        p->getStateInformation(saved);
        const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        int kept = 0;
        if (auto* cabs = xml->getChildByName("CAB_SLOTS"))
            for (auto* e : cabs->getChildIterator())
                if (e->getBoolAttribute("isCustomIr") && e->getStringAttribute("filePath").endsWith(".wav"))
                    ++kept;
        check(kept == 2, "state saved right after restore keeps both WAV IRs", std::to_string(kept));
    }
    {
        // Stress: restore / pick from a second thread while the host re-prepares, then destroy with jobs queued.
        const auto t0 = juce::Time::getMillisecondCounter();
        for (int round = 0; round < 10; ++round) {
            auto p = makeProc();
            std::atomic<bool> stop{false};
            std::thread other([&] {
                for (int k = 0; !stop.load() && k < 40; ++k) {
                    restore(*p, k % 2 ? customState : builtinState);
                    p->loadCabIrFileAsync(0, f.irA);
                    juce::MemoryBlock mb;
                    p->getStateInformation(mb);
                }
            });
            for (int k = 0; k < 10; ++k) prepare(*p, k % 2 ? 48000.0 : 96000.0, 512);
            stop = true;
            other.join();
            restore(*p, customState);
        }
        const auto ms = juce::Time::getMillisecondCounter() - t0;
        check(ms < 60000, "concurrent restore / prepare / destroy does not hang", std::to_string(ms) + " ms");
    }

    std::cout << "== D. Load during playback still crossfades\n";
    {
        constexpr double sr = 48000.0;
        constexpr int block = 64, part = 9600;
        auto a = makeProc();
        auto b = makeProc();
        prepare(*a, sr, block);
        prepare(*b, sr, block);
        render(*a, sr, block, part);
        render(*b, sr, block, part);
        b->loadCabIrFileAsync(0, f.irA);
        waitForIr(*b, 0, f.irA);
        sleepMs(200);
        const auto x = render(*a, sr, block, part);
        const auto y = render(*b, sr, block, part);
        double early = 0, late = 0;
        for (int i = 0; i < part; ++i) {
            const double d = std::abs(double(x[size_t(i)]) - double(y[size_t(i)]));
            if (i < 48) early = std::max(early, d);          // first 1 ms after the engine is installed
            if (i >= part / 2) late = std::max(late, d);     // after the 50 ms crossfade
        }
        check(late > 0.01 && early < 0.2 * late, "new IR fades in", "first 1 ms " + fmt(early) + ", settled " + fmt(late));
    }

    std::cout << "== E. Amp: cold start of the built-in amp\n";
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {64, 512})
            ampColdStarts(sr, block);

    std::cout << "== F. Amp: no fade on the first block, the same fade during playback\n";
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {64, 512})
            ampEngineCases(dir, sr, block);

    std::cout << "== G. Cab: IR picks while the audio runs\n";
    cabSwapCases(dir, f);

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
