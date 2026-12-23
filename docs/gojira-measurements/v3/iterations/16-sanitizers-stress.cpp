// Additional stress driver, linked exactly like buzzrig_render. See 16-sanitizers.py.
#include "buzzrig/BuzzRigProcessor.h"
#include <CoreFoundation/CoreFoundation.h>
#include <chrono>
#include <iostream>
#include <thread>

namespace {
thread_local bool capture = false;
thread_local void* tracked[100]{};
thread_local int allocated = 0;
thread_local int released = 0;
void release(void* p) noexcept {
    if (p)
        for (int i = 0; i < allocated; ++i)
            if (tracked[i] == p) {
                ++released;
                tracked[i] = nullptr;
            }
    std::free(p);
}
}

// The first allocation in clearSlot after prepare is the empty LoadedNam marker.
// Track only during the single-threaded lifetime test, before JUCE initialisation.
void* operator new(std::size_t n) {
    auto* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    if (capture) {
        tracked[allocated++] = p;
        capture = false;
    }
    return p;
}
void operator delete(void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }

void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }

static bool lifetime(bool pedal, int count) {
    allocated = released = 0;
    {
        buzzrig::NamAmpEngine engine;
        engine.prepare(48000, 64);
        juce::AudioBuffer<float> block(2, 64);
        for (int i = 0; i < count; ++i) {
            block.clear();
            capture = true;
            if (pedal) {
                engine.clearPedalModel();
                capture = false;
                engine.processPedal(block, 0, 0, false, false);
            } else {
                engine.clearNamModel(0);
                capture = false;
                engine.process(block, 0, {}, false);
            }
            if (pedal) engine.skipped(64);
        }
        engine.collectGarbage();
    }
    std::cout << (pedal ? "Pedal" : "Amp") << " markers " << allocated
              << " released " << released << std::endl;
    return allocated == count && released == count;
}

int main(int argc, char**) {
    if (argc > 1) {
        bool ok = true;
        for (bool pedal : {false, true})
            for (int count : {65, 66, 100})
                ok &= lifetime(pedal, count);
        return ok ? 0 : 1;
    }
    juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<buzzrig::BuzzRigProcessor>();
    p->prepareToPlay(48000, 64);
    p->setCurrentProgram(0);
    p->copyAbSide(0);
    std::atomic<int> blocks{0};
    std::atomic<bool> stop{false};
    bool finite = true;
    std::thread audio([&] {
        juce::AudioBuffer<float> b(2, 64);
        juce::MidiBuffer midi;
        auto* gain = p->getAPVTS().getParameter("inputGain");
        while (!stop.load()) {
            int k = blocks.load();
            gain->setValueNotifyingHost(float(k % 100) / 100);
            for (int i = 0; i < 64; ++i)
                for (int c = 0; c < 2; ++c)
                    b.setSample(c, i, 0.1f * std::sin(0.02f * float(64*k+i)));
            p->processBlock(b, midi);
            for (int i = 0; i < 64; ++i)
                for (int c = 0; c < 2; ++c)
                    finite &= std::isfinite(b.getSample(c, i));
            ++blocks;
        }
    });
    int switched = 0;
    for (int i = 0; i < 12; ++i) {
        p->setCurrentProgram((i+1) % p->getNumPrograms());
        juce::MemoryBlock state;
        p->getStateInformation(state);
        p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        const int side = 1 - i%2;
        p->selectAbSide(side);
        const auto start = blocks.load();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        do {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
            p->performHousekeeping();
        } while ((p->getAbStatus().busy || blocks.load() < start + 200)
                 && std::chrono::steady_clock::now() < deadline);
        auto s = p->getAbStatus();
        if (s.busy || s.active != side || s.error.isNotEmpty()) break;
        ++switched;
    }
    stop = true;
    audio.join();
    p->releaseResources();
    std::cout << "switches " << switched << " blocks " << blocks << " finite " << finite << std::endl;
    return switched == 12 && finite ? 0 : 1;
}
