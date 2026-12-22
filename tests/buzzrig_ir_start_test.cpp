// buzzrig_ir_start_test — v3 card 11-ir-start: the cabinet IR is in place from the very first sample.
//
// Full BuzzRigProcessor, offline, no warm-up: what a host renders right after prepareToPlay(). Criteria:
//   * six fresh instances are bit-identical from sample 0 (44.1 / 48 / 96 kHz x 64 / 512, orders "setup -> prepare",
//     "state -> prepare", "prepare -> state -> prepare", built-in and temporary WAV IR, missing IR file);
//   * that start is the right cabinet: within kRefTol of the same setup rendered after a long silent warm-up.
//     This needs the chain reduced to the cabinet ("cab only"): after silence the gate and the amp of the full
//     chain are in another state than at a cold start, whatever the cabinet does;
//   * a repeated prepareToPlay() / a sample-rate change: cab only, the same samples as a fresh instance; full
//     chain, no dependence on what was played before;
//   * a newer choice is never overwritten by an older load from the pool; a load during playback still crossfades.
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

using buzzrig::BuzzRigProcessor;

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

// Everything but the cabinet out of the way (the gate threshold at its minimum).
void isolateCab(BuzzRigProcessor& p) {
    for (const char* id : {"ampSecOn", "preFxSecOn", "pitchSecOn", "eqSecOn", "postFxSecOn", "gateThresh"})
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

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
