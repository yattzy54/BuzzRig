// buzzrig_shimmer_freeze_test — v3 card 14-shimmer-freeze: Shimmer with FREEZE pressed before there is anything to hold.
// Rule: FREEZE on an empty Shimmer waits for the first note, lets the tail build up (0.25 x Decay, 0.1 .. 1 s) and holds it then.
// Until then the Shimmer sounds as without FREEZE. A press on a sounding tail holds it at once, as always.
// Part 1 drives the core, part 2 the real BuzzRigProcessor (project, sides A/B, program, tuner mute). Exit 0 = all PASS.
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/ReverbEngine.h"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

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
using buzzrig::BuzzRigProcessor;
using Core = buzzrig::FdnShimmerReverb;
namespace P = buzzrig::param;
using Buf = juce::AudioBuffer<float>;

int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
juce::String db(double v) { return juce::String(v, 1) + " dB"; }
double rmsDb(const Buf& b, double from, double to, double sr) {
    double sum = 0.0;
    const int a = static_cast<int>(from * sr), e = std::min(b.getNumSamples(), static_cast<int>(to * sr));
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = a; i < e; ++i) sum += static_cast<double>(b.getSample(c, i)) * b.getSample(c, i);
    return 10.0 * std::log10(sum / std::max(1, (e - a) * b.getNumChannels()) + 1.0e-24);
}
double maxStep(const Buf& b, double from, double to, double sr) {
    double worst = 0.0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = std::max(1, static_cast<int>(from * sr)); i < std::min(b.getNumSamples(), static_cast<int>(to * sr)); ++i)
            worst = std::max(worst, std::abs(static_cast<double>(b.getSample(c, i)) - b.getSample(c, i - 1)));
    return worst;
}
void addNote(Buf& b, double sr, double at, double length, float amp, double hz = 220.0, bool antiPhase = false) {
    const int from = static_cast<int>(at * sr), n = static_cast<int>(length * sr);
    for (int i = 0; i < n && from + i < b.getNumSamples(); ++i) {
        const double edge = std::min({1.0, i / (0.002 * sr), (n - i) / (0.002 * sr)});
        const auto v = static_cast<float>(amp * edge * std::sin(6.283185307179586 * hz * i / sr));
        for (int c = 0; c < b.getNumChannels(); ++c) b.addSample(c, from + i, antiPhase && c == 1 ? -v : v);
    }
}
Buf silence(double sr, double seconds, int channels = 2) {
    Buf b(channels, static_cast<int>(sr * seconds));
    b.clear();
    return b;
}

struct Knobs { float decaySeconds = 4.5f, mix = 1.0f, duck = 0.0f, ratio = 2.0f; };
struct Switches { bool on = true, freeze = true; };
// In place; block 0 = uneven lengths.
void run(Core& core, Buf& b, double sr, int block, const Knobs& k, const std::function<Switches(double)>& at) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    for (int pos = 0, i = 0; pos < b.getNumSamples(); ++i) {
        const int n = std::min(block > 0 ? block : kUneven[i % 7], b.getNumSamples() - pos);
        float* io[2] = {b.getWritePointer(0) + pos, b.getWritePointer(b.getNumChannels() - 1) + pos};
        Buf view(io, b.getNumChannels(), n);
        const auto s = at(pos / sr);
        g_armed = true;
        core.process(view, s.on, (k.decaySeconds - 0.2f) / 14.8f, k.mix, 0.0f, false, 40.0f, 6500.0f, Core::Mode::Shimmer, k.duck, k.ratio, s.freeze);
        g_armed = false;
        pos += n;
    }
}
const std::function<Switches(double)> kPressed = [](double) { return Switches{}; };

// A held sound: there, and as loud ten seconds later.
bool held(const Buf& b, double sr, double from, double to, juce::String& detail) {
    const double early = rmsDb(b, from, from + 1.0, sr), late = rmsDb(b, to - 1.0, to, sr);
    detail = db(early) + " -> " + db(late);
    return early > -60.0 && std::abs(late - early) < 1.5;
}

void coreTests() {
    std::cout << "== core: the first note after FREEZE is held" << std::endl;
    juce::String d;
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int channels : {1, 2}) {
            Core core;
            core.prepare(sr, 1024);
            auto b = silence(sr, 14.0, channels);
            addNote(b, sr, 1.0, 0.8, 0.25f);
            run(core, b, sr, 512, {}, kPressed);
            const bool ok = held(b, sr, 3.0, 14.0, d);
            check(ok && rmsDb(b, 0.0, 1.0, sr) < -200.0, "C1 opened with FREEZE pressed, " + juce::String(sr, 0) + " Hz, " + juce::String(channels) + " ch", d);
        }
    const double sr = 48000.0;
    for (float decay : {0.2f, 1.0f, 4.5f, 15.0f})
        for (double length : {0.03, 2.0}) {
            Core core;
            core.prepare(sr, 512);
            auto b = silence(sr, 14.0);
            addNote(b, sr, 1.0, length, 0.25f);
            run(core, b, sr, 64, {decay}, kPressed);
            const bool ok = held(b, sr, 4.0, 14.0, d);
            check(ok, "C2 Decay " + juce::String(decay, 1) + " s, note of " + juce::String(length, 2) + " s", d);
        }
    for (float ratio : {0.5f, 1.0f, 1.33483985f, 1.49830708f, 2.0f, 4.0f}) {
        Core core;
        core.prepare(sr, 512);
        auto b = silence(sr, 14.0);
        addNote(b, sr, 1.0, 1.0, 0.25f, 330.0, true);
        run(core, b, sr, 64, {4.5f, 1.0f, 0.0f, ratio}, kPressed);
        const bool ok = held(b, sr, 4.0, 14.0, d);
        check(ok, "C3 ratio " + juce::String(ratio, 2) + ", L = -R", d);
    }
    std::vector<Buf> blocks;
    for (int block : {1, 64, 512, 0}) {
        Core core;
        core.prepare(sr, 1024);
        auto b = silence(sr, 6.0);
        addNote(b, sr, 0.5, 0.8, 0.25f);
        run(core, b, sr, block, {}, kPressed);
        blocks.push_back(b);
    }
    double worst = 0.0;
    for (size_t k = 1; k < blocks.size(); ++k)
        for (int i = 0; i < blocks[0].getNumSamples(); ++i) worst = std::max(worst, std::abs(static_cast<double>(blocks[k].getSample(0, i)) - blocks[0].getSample(0, i)));
    const bool blocksHeld = held(blocks[0], sr, 2.0, 6.0, d);
    check(blocksHeld && worst < 1.0e-4, "C4 blocks 1, 64, 512 and uneven hold the same sound", d + ", difference " + juce::String(worst, 8));

    std::cout << "== core: every way to an empty Shimmer" << std::endl;
    const auto later = [&](const char* name, const std::function<void(Core&)>& between, const std::function<Switches(double)>& at) {
        Core core;
        core.prepare(sr, 512);
        auto first = silence(sr, 3.0); // held before, with another note
        addNote(first, sr, 0.2, 1.0, 0.25f, 330.0);
        run(core, first, sr, 64, {}, [](double t) { return Switches{true, t > 1.0}; });
        between(core);
        auto b = silence(sr, 14.0);
        addNote(b, sr, 1.0, 0.8, 0.25f);
        run(core, b, sr, 64, {}, at);
        const double before = rmsDb(b, 0.5, 0.99, sr);
        const bool ok = held(b, sr, 3.0, 14.0, d);
        check(ok && before < -200.0, juce::String("C5 ") + name, d + ", before the note " + db(before));
    };
    later("reset()", [](Core& c) { c.reset(); }, kPressed);
    later("prepare()", [&](Core& c) { c.prepare(sr, 512); }, kPressed);
    later("OFF and ON with FREEZE pressed", [](Core&) {}, [](double t) { return Switches{t > 0.2, true}; });
    {
        Core core;
        core.prepare(sr, 512);
        auto b = silence(sr, 14.0);
        addNote(b, sr, 1.0, 0.8, 0.25f);
        run(core, b, sr, 64, {}, [](double t) { return Switches{true, t > 0.5}; });
        const bool ok = held(b, sr, 3.0, 14.0, d);
        check(ok, "C5 FREEZE pressed while the running Shimmer is silent", d);
    }
    {
        Core core;
        core.prepare(sr, 512);
        auto b = silence(sr, 14.0);
        addNote(b, sr, 0.495, 0.015, 0.5f); // on its way through the 21 ms in front of the network when FREEZE is pressed
        run(core, b, sr, 64, {}, [](double t) { return Switches{true, t > 0.512}; });
        const bool ok = held(b, sr, 3.0, 14.0, d);
        check(ok, "C5 FREEZE pressed 2 ms after a short note", d);
    }

    std::cout << "== core: what the wait leaves alone" << std::endl;
    {
        Core a, c;
        a.prepare(sr, 512);
        c.prepare(sr, 512);
        auto x = silence(sr, 14.0), y = silence(sr, 14.0);
        for (auto* b : {&x, &y}) addNote(*b, sr, 1.0, 1.5, 0.25f);
        addNote(y, sr, 5.0, 2.0, 0.25f, 311.0);
        run(a, x, sr, 64, {}, kPressed);
        run(c, y, sr, 64, {}, kPressed);
        // While the second note plays, the smoothed Mix of 100 % leaves a rounding error of the dry sound (6e-8 of it).
        double during = 0.0, after = 0.0;
        for (int i = 0; i < x.getNumSamples(); ++i) {
            double& worstOf = i < static_cast<int>(7.0 * sr) ? during : after;
            worstOf = std::max(worstOf, std::abs(static_cast<double>(x.getSample(0, i)) - y.getSample(0, i)));
        }
        check(rmsDb(x, 8.0, 9.0, sr) > -60.0 && during < 1.0e-7 && after == 0.0, "C6 once held, new notes do not get in",
              "difference " + juce::String(during, 9) + " during the note, " + juce::String(after, 9) + " after it");
    }
    {
        Core a, c;
        a.prepare(sr, 512);
        c.prepare(sr, 512);
        auto x = silence(sr, 6.0), y = silence(sr, 6.0);
        for (auto* b : {&x, &y}) addNote(*b, sr, 0.5, 5.0, 0.005f); // -46 dBFS: no note yet
        run(a, x, sr, 64, {}, kPressed);
        run(c, y, sr, 64, {}, [](double) { return Switches{true, false}; });
        double diff = 0.0;
        for (int i = 0; i < x.getNumSamples(); ++i) diff = std::max(diff, std::abs(static_cast<double>(x.getSample(0, i)) - y.getSample(0, i)));
        check(diff == 0.0 && rmsDb(x, 3.0, 5.0, sr) > -80.0, "C7 noise of -46 dBFS is not held, it sounds as without FREEZE", db(rmsDb(x, 3.0, 5.0, sr)));
    }
    {
        Core core;
        core.prepare(sr, 512);
        auto b = silence(sr, 9.0), live = silence(sr, 9.0);
        for (auto* x : {&b, &live}) addNote(*x, sr, 0.5, 8.0, 0.25f);
        run(core, b, sr, 64, {}, kPressed);
        Core other;
        other.prepare(sr, 512);
        run(other, live, sr, 64, {}, [](double) { return Switches{true, false}; });
        const double step = maxStep(b, 0.0, 9.0, sr), reference = maxStep(live, 0.0, 9.0, sr);
        check(step <= 1.5 * reference, "C8 no click when it is held", juce::String(step, 5) + " against " + juce::String(reference, 5) + " without FREEZE");
    }
    {
        Core core;
        core.prepare(sr, 512);
        auto b = silence(sr, 20.0);
        addNote(b, sr, 0.5, 1.0, 0.25f);
        run(core, b, sr, 64, {}, [](double t) { return Switches{true, t < 8.0}; });
        check(rmsDb(b, 7.0, 8.0, sr) > -60.0 && rmsDb(b, 19.0, 20.0, sr) < -100.0, "C9 released, it fades with its Decay", db(rmsDb(b, 19.0, 20.0, sr)));
    }
}

float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
void pumpFor(BuzzRigProcessor& p, int ms) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (juce::Time::getMillisecondCounter() - t0 < static_cast<juce::uint32>(ms) || p.getAbStatus().busy) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
        if (juce::Time::getMillisecondCounter() - t0 > 20000) return;
    }
}
void shimmerOnly(BuzzRigProcessor& p, float on = 1.0f) {
    for (const char* id : {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kWowOn, P::kOctOn, P::kDlyOn, P::kRevOn,
                           P::kDoublerOn, P::kTunerMute, P::kChug, P::kTranspose, P::kInputGain, P::kOutputGain})
        set(p, id, 0.0f);
    set(p, P::kGateThresh, -96.0f);
    set(p, P::kPostFxSecOn, 1.0f);
    set(p, P::kShimmerOn, on);
    set(p, P::kShimmerMix, 100.0f);
    set(p, P::kShimmerDuck, 0.0f);
    set(p, P::kShimmerFreeze, 1.0f);
}
struct Rig {
    BuzzRigProcessor p;
    double sr = 48000.0;
    void prepare() {
        p.setRateAndBufferSizeDetails(sr, 256);
        p.prepareToPlay(sr, 256);
    }
    Buf play(double seconds, double noteAt = -1.0) {
        auto b = silence(sr, seconds);
        if (noteAt >= 0.0) addNote(b, sr, noteAt, 0.8, 0.25f);
        juce::MidiBuffer midi;
        for (int pos = 0; pos < b.getNumSamples(); pos += 256) {
            float* io[2] = {b.getWritePointer(0) + pos, b.getWritePointer(1) + pos};
            Buf view(io, 2, std::min(256, b.getNumSamples() - pos));
            g_armed = true;
            p.processBlock(view, midi);
            g_armed = false;
        }
        return b;
    }
    void expectHeld(const juce::String& name) {
        const auto b = play(10.0, 1.0);
        juce::String d;
        const bool ok = held(b, sr, 3.0, 10.0, d);
        check(ok && get(p, P::kShimmerFreeze) > 0.5f, name, d);
    }
};

void processorTests() {
    std::cout << "== BuzzRig" << std::endl;
    juce::MemoryBlock project;
    {
        Rig r;
        shimmerOnly(r.p);
        r.p.getStateInformation(project);
        r.prepare();
        r.expectHeld("R1 playback begins with FREEZE pressed");
        r.prepare();
        r.expectHeld("R2 playback begins again");
        set(r.p, P::kShimmerOn, 0.0f);
        r.play(0.5);
        set(r.p, P::kShimmerOn, 1.0f);
        r.expectHeld("R3 SHIMMER off and on");
        set(r.p, P::kPostFxSecOn, 0.0f);
        r.play(0.5);
        set(r.p, P::kPostFxSecOn, 1.0f);
        r.expectHeld("R4 POST-FX off and on");
        set(r.p, P::kTunerMute, 1.0f);
        r.play(0.5);
        set(r.p, P::kTunerMute, 0.0f);
        r.expectHeld("R5 the mute of the tuner on and off");
        r.p.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        pumpFor(r.p, 30);
        r.play(0.5);
        r.expectHeld("R6 a project opened over a held sound");
        r.p.setCurrentProgram(0);
        pumpFor(r.p, 30);
        r.play(0.5);
        shimmerOnly(r.p);
        r.expectHeld("R7 FREEZE after another program");
    }
    {
        Rig r;
        r.p.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        pumpFor(r.p, 30);
        r.prepare();
        r.expectHeld("R8 a project saved with FREEZE pressed");
        for (int side : {1, 0}) {
            r.p.selectAbSide(side);
            for (int i = 0; i < 100; ++i) { r.play(0.0107); pumpFor(r.p, 1); }
            shimmerOnly(r.p); // side B begins as a copy or as a new rig: the same knobs for both
            r.expectHeld("R9 side " + juce::String(side == 0 ? "A" : "B"));
        }
    }
}
} // namespace

int main() {
    const juce::ScopedJuceInitialiser_GUI gui;
    coreTests();
    processorTests();
    check(g_allocs.load() == 0, "no operator new while processing", juce::String(g_allocs.load()));
    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
