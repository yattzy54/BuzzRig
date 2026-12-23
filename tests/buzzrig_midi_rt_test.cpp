// buzzrig_midi_rt_test — v3 card 24-midi-rt: MIDI in the real BuzzRigProcessor::processBlock, headless.
//   * SysEx, controllers, notes and empty blocks cost no allocation and no free on the audio thread;
//   * CC1 / CC11 (WOW pedal) and MIDI Learn give the same values with and without SysEx around them;
//   * truncated or damaged controller messages change nothing.
// juce::MidiMessage keeps messages above 8 bytes in std::malloc, which operator new hooks do not see. On macOS the
// malloc_logger hook of libmalloc counts every malloc / realloc / free of the armed thread, operator new included.
// Exit code 0 = all PASS.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <pthread.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <utility>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
// Only the armed thread counts. No thread_local here: its first use on a thread allocates, i.e. calls the hook again.
std::atomic<pthread_t> gArmedThread{};
long gHeapCalls = 0;
void note() noexcept { if (pthread_equal(gArmedThread.load(std::memory_order_relaxed), pthread_self())) ++gHeapCalls; }
struct Counting {
    Counting() { gHeapCalls = 0; gArmedThread = pthread_self(); }
    ~Counting() { gArmedThread = pthread_t{}; }
};
void* volatile gSink = nullptr;
}

#if JUCE_MAC
using MallocLogger = void(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
extern "C" MallocLogger* malloc_logger;
static void onHeapCall(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) { note(); }
#else // operator new / delete only
void* operator new(std::size_t n) { note(); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { note(); std::free(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
#endif

namespace {
int gFail = 0, gPass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++gPass : ++gFail;
}

constexpr int kLearnCc = 20;
using Fill = std::function<void(int block, juce::MidiBuffer&)>;

struct Rig {
    std::unique_ptr<BuzzRigProcessor> proc;
    int block;
    juce::AudioBuffer<float> buf;
    juce::MidiBuffer midi;
    long long pos = 0;
    long heap = 0; // heap calls inside processBlock

    explicit Rig(int blockSize) : proc(std::make_unique<BuzzRigProcessor>()), block(blockSize), buf(2, blockSize) {
        proc->setPlayConfigDetails(2, 2, 48000.0, block);
        proc->prepareToPlay(48000.0, block);
        set(P::kWowOn, 1.0f);
        midi.ensureSize(16384);
        run(20);
        heap = 0;
    }
    void set(const char* id, float v) {
        auto* p = proc->getAPVTS().getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
    }
    float get(const char* id) { return proc->getAPVTS().getRawParameterValue(id)->load(); }

    std::vector<float> run(int blocks, const Fill& fill = {}) {
        std::vector<float> out;
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < block; ++i, ++pos) {
                const float x = 0.2f * static_cast<float>(std::sin(0.0144 * static_cast<double>(pos)));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
            }
            midi.clear();
            if (fill) fill(b, midi);
            { const Counting counting; proc->processBlock(buf, midi); }
            heap += gHeapCalls;
            out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + block);
        }
        return out;
    }
};

void sysEx(juce::MidiBuffer& m, int bytes, int at) {
    std::vector<juce::uint8> d(static_cast<std::size_t>(bytes), 0x31);
    d.front() = 0xf0;
    d[1] = 0xb0 & 0x7f; // looks nothing like a controller once framed
    d.back() = 0xf7;
    m.addEvent(d.data(), bytes, at);
}
void cc(juce::MidiBuffer& m, int number, int value, int at) {
    m.addEvent(juce::MidiMessage::controllerEvent(1, number, value), at);
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
#if JUCE_MAC
    malloc_logger = onHeapCall;
#endif

    // The counter itself: it must see what a copied SysEx costs, otherwise the zeros below mean nothing.
    {
        juce::MidiBuffer m;
        sysEx(m, 1024, 0);
        {
            const Counting counting;
            for (const auto e : m) { const auto copy = e.getMessage(); gSink = const_cast<juce::uint8*>(copy.getRawData()); }
        }
       #if JUCE_MAC
        check(gHeapCalls >= 2, "M0 the counter sees a copied SysEx", juce::String(gHeapCalls));
       #endif
        {
            const Counting counting;
            auto* p = new int[100];
            gSink = p;
            delete[] p;
        }
        check(gHeapCalls >= 2, "M0 the counter sees new and delete", juce::String(gHeapCalls));
    }

    for (const int block : {64, 512}) {
        const juce::String tag = " block " + juce::String(block);
        const auto wow = [](int b) { return (b * 7) % 128; };
        const auto learned = [](int b) { return (b * 11 + 5) % 128; };
        // controllers every 4th block, an empty block after each
        const Fill plain = [&](int b, juce::MidiBuffer& m) {
            if (b % 4 == 1) cc(m, b % 8 == 1 ? 1 : 11, wow(b), 3);
            if (b % 4 == 2) cc(m, kLearnCc, learned(b), 5);
        };
        const Fill withSysEx = [&](int b, juce::MidiBuffer& m) {
            if (b % 4 == 0) sysEx(m, 1024, 0);
            if (b % 4 == 1) { sysEx(m, 1024, 2); m.addEvent(juce::MidiMessage::noteOn(1, 60, 0.5f), 2); }
            plain(b, m);
            if (b % 4 == 2) sysEx(m, 1024, 9);
        };

        Rig a(block), b(block);
        a.run(50);
        b.run(50);
        check(a.heap == 0, "M1 empty blocks: no heap calls" + tag, juce::String(a.heap));
        a.heap = b.heap = 0;

        // Learn: armed, then the first unprotected controller is taken, also behind a SysEx.
        for (auto* r : {&a, &b}) r->proc->getMidiLearn().arm(P::kOutputGain);
        const auto ya = a.run(400, plain), yb = b.run(400, withSysEx);
        check(a.heap == 0, "M2 controllers: no heap calls" + tag, juce::String(a.heap));
        check(b.heap == 0, "M3 SysEx, controllers, notes, empty blocks: no heap calls" + tag, juce::String(b.heap));
        check(ya == yb, "M4 SysEx does not change the sound" + tag);
        for (auto* r : {&a, &b}) {
            const juce::String who = (r == &a ? " (plain)" : " (with SysEx)") + tag;
            check(r->proc->getMidiLearn().ccFor(P::kOutputGain) == kLearnCc, "M5 Learn took the controller" + who);
            r->proc->performHousekeeping();
            auto* wp = r->proc->getAPVTS().getParameter(P::kWowPedal);
            auto* op = r->proc->getAPVTS().getParameter(P::kOutputGain);
            check(std::abs(r->get(P::kWowPedal) - wp->convertFrom0to1(wow(397) / 127.0f)) < 1.0e-4f, "M5 WOW pedal = last CC1 / CC11" + who,
                  juce::String(r->get(P::kWowPedal)));
            check(std::abs(r->get(P::kOutputGain) - op->convertFrom0to1(learned(398) / 127.0f)) < 1.0e-4f, "M5 learned value = last CC" + who,
                  juce::String(r->get(P::kOutputGain)));
        }

        // Damaged controllers: cut short, or with a status bit inside the data.
        b.heap = 0;
        const float wow0 = b.get(P::kWowPedal), out0 = b.get(P::kOutputGain);
        b.proc->getMidiLearn().arm(P::kInputGain);
        const std::vector<std::vector<juce::uint8>> damaged{
            {0xb0}, {0xb0, 1}, {0xb0, 11}, {0xb0, kLearnCc}, {0xb0, 1, 0xff}, {0xb0, 11, 0x80}, {0xb0, 0x94, 64},
            {0xb0, kLearnCc, 0xf0}, {0xc0, 1}, {0xf0}, {0xf0, 0xb0, 1}, {0xff}};
        b.run(static_cast<int>(damaged.size()) * 2, [&](int i, juce::MidiBuffer& m) {
            const auto& d = damaged[static_cast<std::size_t>(i) % damaged.size()];
            m.addEvent(d.data(), static_cast<int>(d.size()), 0);
        });
        b.proc->performHousekeeping();
        check(b.get(P::kWowPedal) == wow0 && b.get(P::kOutputGain) == out0, "M6 damaged controllers change no value" + tag,
              juce::String(b.get(P::kWowPedal)) + " / " + juce::String(wow0));
        check(b.proc->getMidiLearn().armedParam() == P::kInputGain, "M6 and are not learned" + tag);
        check(b.heap == 0, "M6 no heap calls" + tag, juce::String(b.heap));
    }

    // 16-race-fix. A pedal position that arrives while the previous one is being written to the parameter, and a latency
    // left wrong by two threads that crossed (a project restored during prepareToPlay): the next housekeeping settles both.
    {
        Rig r(64);
        struct Listener final : juce::AudioProcessorParameter::Listener {
            std::function<void()> once;
            void parameterValueChanged(int, float) override { if (auto f = std::exchange(once, {})) f(); }
            void parameterGestureChanged(int, bool) override {}
        } during;
        auto* wow = r.proc->getAPVTS().getParameter(P::kWowPedal);
        wow->addListener(&during);
        r.run(1, [](int, juce::MidiBuffer& m) { cc(m, 11, 40, 0); });
        during.once = [&r] { r.run(1, [](int, juce::MidiBuffer& m) { cc(m, 11, 100, 0); }); };
        r.proc->performHousekeeping();
        r.proc->performHousekeeping();
        wow->removeListener(&during);
        check(std::abs(wow->getValue() - 100.0f / 127.0f) < 0.006f, "M7 a pedal position that came during the write is not lost",
              juce::String(wow->getValue() * 127.0f, 1));

        const int latency = r.proc->getLatencySamples();
        r.proc->setLatencySamples(latency + 500);
        r.proc->performHousekeeping();
        check(r.proc->getLatencySamples() == latency, "M8 a wrong latency at the host is put right", juce::String(r.proc->getLatencySamples()));
    }

    std::cout << "\n" << gPass << " PASS, " << gFail << " FAIL\n";
    return gFail == 0 ? 0 : 1;
}
