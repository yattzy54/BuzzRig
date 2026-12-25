// polyshift_quality_switch_test (v3 09-poly-rt): the quality mode of PolyShift changes while audio runs.
//   * processBlock allocates and frees nothing, creates and destroys no FFT setup and does not notify the host;
//   * the published latency follows the mode (511 / 767 / 1023 samples at 48 kHz);
//   * after a switch the output is bit-identical to an engine started in that mode on the same sample;
//   * a restored state is in effect from the first block.
// The block times at the end are printed, not checked. Exit code 0 = all PASS.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "plugin/PluginProcessor.h"

#if JUCE_MAC
 #include <Accelerate/Accelerate.h>
 #include <CoreFoundation/CoreFoundation.h>
 #include <dlfcn.h>
#endif
#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <new>
#include <thread>
#include <vector>

namespace {
// Only the armed thread counts. No thread_local: its first use on a thread allocates, i.e. calls the hook again.
std::atomic<pthread_t> gArmedThread{};
struct Counts { long alloc = 0, free = 0, fftCreate = 0, fftDestroy = 0, hostNotify = 0; } gCounts;
bool armed() noexcept { return pthread_equal(gArmedThread.load(std::memory_order_relaxed), pthread_self()) != 0; }
struct Counting {
    Counting() { gArmedThread = pthread_self(); }
    ~Counting() { gArmedThread = pthread_t{}; }
};
void* volatile gSink = nullptr;
}

#if JUCE_MAC
// libmalloc calls this for every malloc / calloc / realloc / free, operator new and vDSP included.
using MallocLogger = void(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
extern "C" MallocLogger* malloc_logger;
static void onHeapCall(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) {
    if (!armed()) return;
    if (type & 2u) ++gCounts.alloc;
    if (type & 4u) ++gCounts.free;
}
// The executable's definitions take the place of the Accelerate ones for the statically linked DSP.
extern "C" FFTSetup vDSP_create_fftsetup(vDSP_Length log2n, FFTRadix radix) {
    static auto real = reinterpret_cast<FFTSetup (*)(vDSP_Length, FFTRadix)>(dlsym(RTLD_NEXT, "vDSP_create_fftsetup"));
    if (armed()) ++gCounts.fftCreate;
    return real(log2n, radix);
}
extern "C" void vDSP_destroy_fftsetup(FFTSetup setup) {
    static auto real = reinterpret_cast<void (*)(FFTSetup)>(dlsym(RTLD_NEXT, "vDSP_destroy_fftsetup"));
    if (armed()) ++gCounts.fftDestroy;
    real(setup);
}
#else // operator new / delete only
void* operator new(std::size_t n) { if (armed()) ++gCounts.alloc; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { if (armed() && p) ++gCounts.free; std::free(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
#endif

namespace {
using Proc = PolyShiftAudioProcessor;
using polypitch::PolyPitchEngine;
using polypitch::QualityMode;

int gFail = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    if (!ok) ++gFail;
}
juce::String text(const Counts& c) {
    return juce::String("alloc ") + juce::String(c.alloc) + ", free " + juce::String(c.free) + ", fft create "
         + juce::String(c.fftCreate) + ", fft destroy " + juce::String(c.fftDestroy) + ", host notify " + juce::String(c.hostNotify);
}
bool isZero(const Counts& c) { return c.alloc + c.free + c.fftCreate + c.fftDestroy + c.hostNotify == 0; }

struct Listener : juce::AudioProcessorListener {
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override { if (armed()) ++gCounts.hostNotify; }
};

// The message thread's part. A build without publishLatency() reported the latency from processBlock.
template <class P> void publish(P& p) { if constexpr (requires { p.publishLatency(); }) p.publishLatency(); }

// Waits for the processor's own 30 Hz timer to publish `expected` without calling publishLatency() manually.
bool waitForTimerLatency(Proc& proc, int expected, double timeoutSec = 0.5) {
   #if JUCE_MAC
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(timeoutSec);
    while (proc.getLatencySamples() != expected && std::chrono::steady_clock::now() < deadline)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false);
   #else
    publish(proc);
   #endif
    return proc.getLatencySamples() == expected;
}

void setParam(Proc& p, const char* id, float value) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(value));
}

constexpr int kBlock = 128;
constexpr QualityMode kModes[] = { QualityMode::Tight, QualityMode::Balanced, QualityMode::Ultra };
const char* const kNames[] = { "Tight", "Balanced", "Ultra" };
int expectedLatency(double sr, int mode) { return (sr > 60000.0 ? 2 : 1) * (512 + 256 * mode) - 1; }

float input(int channel, long long n, double sr) {
    const double t = static_cast<double>(n) / sr;
    const double pi2 = 6.283185307179586;
    const double env = std::fmod(t, 0.4) < 0.3 ? 1.0 : 0.02; // stops and new attacks
    const double f = channel == 0 ? 82.41 : 110.0;
    return static_cast<float>(env * (0.2 * std::sin(pi2 * f * t) + 0.1 * std::sin(pi2 * 3.01 * f * t + 0.3)));
}

polypitch::EngineParams engineParams(Proc& p, QualityMode mode) {
    auto raw = [&](const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); };
    polypitch::EngineParams e;
    e.semitones = std::round(raw(Proc::kParamTranspose));
    e.fineCents = raw(Proc::kParamFine);
    e.mix = raw(Proc::kParamMix) * 0.01f;
    e.formantPreserve = raw(Proc::kParamFormant) * 0.01f;
    e.transientPreserve = raw(Proc::kParamAttack) * 0.01f;
    e.inputGainDb = raw(Proc::kParamInGain);
    e.outputGainDb = raw(Proc::kParamOutGain);
    e.stereoLink = raw(Proc::kParamStereoLnk) >= 0.5f;
    e.chugMode = raw(Proc::kParamChug) >= 0.5f;
    e.mode = mode;
    return e;
}

// An engine that has been in `mode` from the start.
std::unique_ptr<PolyPitchEngine> reference(Proc& p, double sr, QualityMode mode) {
    auto e = std::make_unique<PolyPitchEngine>();
    e->prepare(sr, 2, mode);
    e->setParams(engineParams(p, mode));
    e->reset();
    return e;
}

struct Rig {
    std::unique_ptr<Proc> proc = std::make_unique<Proc>();
    Listener listener;
    double sr;
    long long pos = 0;
    juce::AudioBuffer<float> buf{2, kBlock}, ref{2, kBlock};
    juce::MidiBuffer midi;

    explicit Rig(double rate) : sr(rate) {
        proc->setPlayConfigDetails(2, 2, sr, kBlock);
        proc->addListener(&listener);
    }
    ~Rig() { proc->removeListener(&listener); }
    void prepare() { proc->prepareToPlay(sr, kBlock); }
    void fill() {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < kBlock; ++i)
                buf.setSample(ch, i, input(ch, pos + i, sr));
        pos += kBlock;
    }
    // One block; returns false when the output differs from the reference engine's (if given).
    bool block(PolyPitchEngine* engine) {
        fill();
        ref.makeCopyOf(buf, true);
        { const Counting c; proc->processBlock(buf, midi); }
        if (engine == nullptr) return true;
        const float* in[2] = { ref.getReadPointer(0), ref.getReadPointer(1) };
        float* out[2] = { ref.getWritePointer(0), ref.getWritePointer(1) };
        engine->process(in, out, 2, kBlock);
        for (int ch = 0; ch < 2; ++ch)
            if (std::memcmp(buf.getReadPointer(ch), ref.getReadPointer(ch), sizeof(float) * kBlock) != 0)
                return false;
        return true;
    }
};

void switching(double sr) {
    const juce::String at = juce::String(sr / 1000.0, 1) + " kHz ";
    Rig rig(sr);
    setParam(*rig.proc, Proc::kParamTranspose, -5.0f);
    setParam(*rig.proc, Proc::kParamMode, 0.0f);
    rig.prepare();
    int activeMode = 0;
    check(rig.proc->getLatencySamples() == expectedLatency(sr, activeMode), at + "latency after prepare");
    auto activeEngine = reference(*rig.proc, sr, kModes[activeMode]);
    for (int b = 0; b < 100; ++b) rig.block(activeEngine.get());

    // Every ordered pair of modes; the first growth from Tight is the case that used to allocate.
    for (const int mode : { 1, 2, 0, 2, 1, 0 }) {
        const juce::String to = at + "to " + kNames[mode] + ": ";
        setParam(*rig.proc, Proc::kParamMode, static_cast<float>(mode));

        // Before the timer runs (no message loop): PDC and active engine must stay on activeMode.
        gCounts = {};
        const bool stayedAligned = rig.block(activeEngine.get());
        check(isZero(gCounts), to + "pending switch is clean", text(gCounts));
        check(rig.proc->getLatencySamples() == expectedLatency(sr, activeMode), to + "PDC stays on previous mode until commit",
              juce::String(rig.proc->getLatencySamples()) + " / " + juce::String(expectedLatency(sr, activeMode)));
        check(stayedAligned, to + "output stays on previous mode until commit");

        // Now let the processor's own timer commit the mode and publish PDC (no manual publishLatency()).
        check(waitForTimerLatency(*rig.proc, expectedLatency(sr, mode)), to + "timer publishes new latency",
              juce::String(rig.proc->getLatencySamples()) + " / " + juce::String(expectedLatency(sr, mode)));

        auto engine = reference(*rig.proc, sr, kModes[mode]);
        gCounts = {};
        int differing = 0;
        const int blocks = static_cast<int>(sr / kBlock); // 1 s
        for (int b = 0; b < blocks; ++b)
            differing += rig.block(engine.get()) ? 0 : 1;
        check(isZero(gCounts), to + "no heap, FFT or host calls in processBlock", text(gCounts));
        check(rig.proc->getLatencySamples() == expectedLatency(sr, mode), to + "latency",
              juce::String(rig.proc->getLatencySamples()) + " / " + juce::String(expectedLatency(sr, mode)));
        check(differing == 0, to + "output equals an engine started in this mode", juce::String(differing) + " blocks differ");

        activeMode = mode;
        activeEngine = std::move(engine);
    }
}

void switchingNoMessageLoop(double sr, bool nonRealtime) {
    const juce::String label = juce::String(sr / 1000.0, 1) + " kHz" + (nonRealtime ? " non-realtime " : " no-loop ");
    Rig rig(sr);
    rig.proc->setNonRealtime(nonRealtime);
    setParam(*rig.proc, Proc::kParamTranspose, -5.0f);
    setParam(*rig.proc, Proc::kParamMode, 0.0f);
    rig.prepare();
    auto activeEngine = reference(*rig.proc, sr, QualityMode::Tight);
    for (int b = 0; b < 16; ++b) rig.block(activeEngine.get());

    // Without running the message loop or calling publishLatency(), automated mode changes stay
    // uncommitted so actual latency and reported PDC never disagree.
    int differing = 0;
    bool pdcMismatch = false;
    gCounts = {};
    for (const int mode : { 1, 2, 0, 2, 1, 0 }) {
        setParam(*rig.proc, Proc::kParamMode, static_cast<float>(mode));
        for (int b = 0; b < 8; ++b) {
            differing += rig.block(activeEngine.get()) ? 0 : 1;
            if (rig.proc->getLatencySamples() != expectedLatency(sr, 0))
                pdcMismatch = true;
        }
    }
    check(isZero(gCounts), label + "all 6 transitions clean without message loop", text(gCounts));
    check(!pdcMismatch, label + "PDC matches actual latency without message loop");
    check(differing == 0, label + "output matches committed mode without message loop", juce::String(differing) + " blocks differ");
}

void concurrentPrepareAndTimer() {
    Rig rig(48000.0);
    setParam(*rig.proc, Proc::kParamTranspose, -5.0f);
    setParam(*rig.proc, Proc::kParamMode, 0.0f);
    rig.prepare();

    std::atomic<bool> done{false};
    double lastRate = 48000.0;
    int lastMode = 0;
    std::thread preparer([&] {
        for (int i = 0; i < 40; ++i) {
            lastRate = (i % 2 == 0) ? 48000.0 : 96000.0;
            lastMode = i % 3;
            setParam(*rig.proc, Proc::kParamMode, static_cast<float>(lastMode));
            rig.proc->setPlayConfigDetails(2, 2, lastRate, kBlock);
            rig.proc->prepareToPlay(lastRate, kBlock);
        }
        done.store(true, std::memory_order_release);
    });

   #if JUCE_MAC
    while (!done.load(std::memory_order_acquire))
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, false);
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
   #else
    preparer.join();
    publish(*rig.proc);
   #endif
    if (preparer.joinable())
        preparer.join();

    check(rig.proc->getLatencySamples() == expectedLatency(lastRate, lastMode),
          "concurrent timer + prepare 48/96: final latency matches",
          juce::String(rig.proc->getLatencySamples()) + " / " + juce::String(expectedLatency(lastRate, lastMode)));
}

void restoring(double sr) {
    juce::MemoryBlock state;
    {
        Proc source;
        setParam(source, Proc::kParamTranspose, -5.0f);
        setParam(source, Proc::kParamMode, 2.0f);
        source.getStateInformation(state);
    }
    {
        Rig rig(sr);
        rig.proc->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        rig.prepare();
        auto engine = reference(*rig.proc, sr, QualityMode::Ultra);
        check(rig.proc->getLatencySamples() == expectedLatency(sr, 2), "restore, then prepare: latency");
        gCounts = {};
        const bool first = rig.block(engine.get());
        check(isZero(gCounts), "restore, then prepare: first block is clean", text(gCounts));
        check(first, "restore, then prepare: first block equals the Ultra engine");
        int differing = 0;
        for (int b = 0; b < 400; ++b) differing += rig.block(engine.get()) ? 0 : 1;
        check(differing == 0, "restore, then prepare: later blocks equal it too", juce::String(differing) + " blocks differ");
    }
    {
        Rig rig(sr);
        rig.prepare(); // Balanced, 0 st
        for (int b = 0; b < 100; ++b) rig.block(nullptr);
        rig.proc->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        // setStateInformation publishes synchronously when already prepared: no timer wait needed.
        check(rig.proc->getLatencySamples() == expectedLatency(sr, 2), "restore while running: latency updated before first block",
              juce::String(rig.proc->getLatencySamples()));
        auto engine = reference(*rig.proc, sr, QualityMode::Ultra);
        gCounts = {};
        const bool first = rig.block(engine.get());
        check(isZero(gCounts), "restore while running: first block is clean", text(gCounts));
        check(first, "restore while running: first block equals the Ultra engine");
        check(rig.proc->getLatencySamples() == expectedLatency(sr, 2), "restore while running: latency reaches the host",
              juce::String(rig.proc->getLatencySamples()));
    }
}

void timing(double sr) {
    Rig rig(sr);
    setParam(*rig.proc, Proc::kParamTranspose, -5.0f);
    rig.prepare();
    std::vector<double> steady[3], switched;
    int mode = 1;
    for (int round = 0; round < 150; ++round) {
        mode = (mode + 1) % 3;
        setParam(*rig.proc, Proc::kParamMode, static_cast<float>(mode));
        publish(*rig.proc); // timing only: measure the actual mode switch cost
        for (int b = 0; b < 40; ++b) {
            rig.fill();
            const auto t0 = std::chrono::steady_clock::now();
            rig.proc->processBlock(rig.buf, rig.midi);
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            (b == 0 ? switched : steady[mode]).push_back(us);
        }
    }
    auto line = [&](const char* name, std::vector<double>& v) {
        std::sort(v.begin(), v.end());
        std::cout << "TIME  " << sr / 1000.0 << " kHz, block " << kBlock << " (" << kBlock * 1.0e6 / sr << " us), " << name
                  << ": p50 " << v[v.size() / 2] << ", p99 " << v[v.size() * 99 / 100] << ", max " << v.back() << " us\n";
    };
    for (int m = 0; m < 3; ++m) line(kNames[m], steady[m]);
    line("first block after a switch", switched);
}
}

int main() {
    const juce::ScopedJuceInitialiser_GUI juceRuntime;
   #if JUCE_MAC
    malloc_logger = onHeapCall;
    gCounts = {};
    { const Counting c; void* p = std::malloc(64); gSink = p; std::free(p); vDSP_destroy_fftsetup(vDSP_create_fftsetup(4, kFFTRadix2)); }
   #if defined(__has_feature)
   #if __has_feature(thread_sanitizer)
    check(gCounts.fftCreate == 1 && gCounts.fftDestroy == 1, "the counters count (TSan replaces malloc)", text(gCounts));
   #else
    check(gCounts.alloc > 0 && gCounts.free > 0 && gCounts.fftCreate == 1 && gCounts.fftDestroy == 1, "the counters count", text(gCounts));
   #endif
   #else
    check(gCounts.alloc > 0 && gCounts.free > 0 && gCounts.fftCreate == 1 && gCounts.fftDestroy == 1, "the counters count", text(gCounts));
   #endif
   #endif
    for (const double sr : { 44100.0, 48000.0, 96000.0 })
        switching(sr);
    for (const double sr : { 48000.0, 96000.0 }) {
        switchingNoMessageLoop(sr, false);
        switchingNoMessageLoop(sr, true);
    }
    restoring(48000.0);
    restoring(96000.0);
   #if JUCE_MAC
    malloc_logger = nullptr;
   #endif
    concurrentPrepareAndTimer();
    for (const double sr : { 44100.0, 48000.0, 96000.0 })
        timing(sr);
    std::cout << (gFail == 0 ? "ALL PASS\n" : "FAILED\n");
    return gFail == 0 ? 0 : 1;
}
