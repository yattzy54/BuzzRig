// buzzrig_nam_start_test — v3 card 05-nam-start: a NAM model picked by the session state is in place from sample 0.
//
// Full BuzzRigProcessor, offline, no warm-up: what a host renders right after prepareToPlay(). The amp case uses an
// ordinary WaveNet capture (a tiny Linear model loads too fast to show the defect). Criteria:
//   * six fresh instances are bit-identical from sample 0 (44.1 / 48 / 96 kHz x 64 / 512, orders "state -> prepare"
//     and "prepare -> state -> prepare", amp slot and pedal slot), equal to a setup whose model was completely loaded
//     before prepareToPlay(), different from the same setup without the model, with the same reported latency;
//   * missing and corrupt files; the newest pick or clear wins over older loads still on the pool;
//   * a state saved right after a restore keeps the model paths;
//   * destroying the processor with loads unfinished or their completions undelivered is safe.
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <CoreFoundation/CoreFoundation.h>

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
namespace P = buzzrig::param;

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << std::endl;
}

constexpr int kInstances = 6;
constexpr double kRenderSec = 0.1;

using Out = std::vector<float>; // L then R

enum class Kind { amp, pedal };
const char* name(Kind k) { return k == Kind::amp ? "amp" : "pedal"; }

struct Files { juce::File heavy, tiny, missing, corrupt, ir; };

std::unique_ptr<BuzzRigProcessor> makeProc() {
    auto p = std::make_unique<BuzzRigProcessor>();
    p->setNonRealtime(true);
    return p;
}

juce::File writeIr(const juce::File& file) {
    juce::AudioBuffer<float> b(1, 512);
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample(0, i, std::exp(-0.05f * static_cast<float>(i)) * (i % 2 ? -0.5f : 0.5f));
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(file.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()); }
    return file;
}

void prepare(BuzzRigProcessor& p, double sr, int block) {
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);
}

Out render(BuzzRigProcessor& p, double sr, int block) {
    const int n = static_cast<int>(sr * kRenderSec);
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

double maxDiff(const Out& a, const Out& b) {
    if (a.size() != b.size()) return 1.0e9;
    double m = 0;
    for (size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(double(a[i]) - double(b[i])));
    return m;
}

std::string fmt(double v) { return juce::String(v, 9).toStdString(); }

// Loader completions arrive through the message loop (callAsync), so waiting has to dispatch it.
void dispatch(double seconds) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, true); }
bool pump(const std::function<bool()>& done, int timeoutMs = 20000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        dispatch(0.002);
    }
    return true;
}
void pumpFor(int ms) {
    const auto t0 = juce::Time::getMillisecondCounter();
    pump([&] { return juce::Time::getMillisecondCounter() - t0 >= static_cast<juce::uint32>(ms); });
}

buzzrig::NamSlotInfo info(const BuzzRigProcessor& p, Kind k) {
    return k == Kind::amp ? p.getNamSlotInfo(0) : p.getPedalNamInfo();
}

bool loadPending(const BuzzRigProcessor& p, Kind k) {
    return k == Kind::amp ? p.isNamLoadPending(0) : p.isPedalNamLoadPending();
}

bool isIn(const BuzzRigProcessor& p, Kind k, const juce::File& f) {
    const auto i = info(p, k);
    return i.hasModel && i.filePath == f.getFullPathName() && !loadPending(p, k);
}

using Flag = std::shared_ptr<std::atomic<int>>;
Flag flag() { return std::make_shared<std::atomic<int>>(0); }

// The editor's call; `done` counts delivered completions.
void load(BuzzRigProcessor& p, Kind k, const juce::File& f, const Flag& done = {}) {
    auto onDone = [done](const juce::String&) { if (done) ++*done; };
    if (k == Kind::amp) p.loadNamFileAsync(0, f, {}, 0, 0, "amp", onDone);
    else p.loadPedalNamFileAsync(f, {}, 0, 0, onDone);
}

void clear(BuzzRigProcessor& p, Kind k) {
    if (k == Kind::amp) p.clearNamSlot(0);
    else p.clearPedalNam();
}

void select(BuzzRigProcessor& p, Kind k) {
    auto* ch = p.getAPVTS().getParameter(P::kAmpChannel);
    ch->setValueNotifyingHost(ch->convertTo0to1(0.0f));
    if (k == Kind::pedal) p.getAPVTS().getParameter(P::kPedalNamOn)->setValueNotifyingHost(1.0f);
}

juce::MemoryBlock save(BuzzRigProcessor& p) {
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    return mb;
}
void restore(BuzzRigProcessor& p, const juce::MemoryBlock& s) { p.setStateInformation(s.getData(), static_cast<int>(s.getSize())); }

juce::MemoryBlock stateOf(Kind k, const juce::File& f) {
    auto p = makeProc();
    select(*p, k);
    auto done = flag();
    load(*p, k, f, done);
    check(pump([&] { return done->load() == 1; }) && isIn(*p, k, f), std::string("fixture state with a ") + name(k) + " model");
    p->performHousekeeping();
    return save(*p);
}

juce::MemoryBlock withModelPath(const juce::MemoryBlock& state, Kind k, const juce::File& file) {
    auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    if (k == Kind::pedal)
        xml->getChildByName("PEDAL_NAM")->setAttribute("filePath", file.getFullPathName());
    else
        for (auto* e : xml->getChildByName("NAM_SLOTS")->getChildIterator())
            if (e->getBoolAttribute("hasModel"))
                e->setAttribute("filePath", file.getFullPathName());
    juce::MemoryBlock out;
    juce::AudioProcessor::copyXmlToBinary(*xml, out);
    return out;
}

enum class Order { statePrepare, prepareStatePrepare };
const char* name(Order o) { return o == Order::statePrepare ? "state->prepare" : "prepare->state->prepare"; }

std::unique_ptr<BuzzRigProcessor> setUp(Order order, const juce::MemoryBlock& state, double sr, int block) {
    auto p = makeProc();
    if (order == Order::prepareStatePrepare) prepare(*p, sr, block);
    restore(*p, state);
    prepare(*p, sr, block);
    return p;
}

struct Result { Out out; int latency = 0; };

// The model is completely loaded before prepareToPlay(): what the cold starts must be equal to.
Result reference(Kind k, const juce::File& model, const juce::MemoryBlock& state, double sr, int block) {
    auto p = makeProc();
    restore(*p, state);
    check(pump([&] { return isIn(*p, k, model); }), std::string("reference ") + name(k) + " model loaded");
    prepare(*p, sr, block);
    const int latency = p->getLatencySamples();
    return { render(*p, sr, block), latency };
}

// The same state with the model file gone: nothing but the built-in chain.
Result withoutModel(Kind k, const juce::MemoryBlock& state, const Files& f, double sr, int block) {
    auto p = setUp(Order::statePrepare, withModelPath(state, k, f.missing), sr, block);
    const int latency = p->getLatencySamples();
    return { render(*p, sr, block), latency };
}

// Six cold starts: identical to each other and to `want`, output and latency.
void coldStarts(const std::string& label, Order order, const juce::MemoryBlock& state, const Result& want, double sr, int block) {
    double spread = 0, toWant = 0;
    Out first;
    bool latencyOk = true;
    int latency = 0;
    for (int i = 0; i < kInstances; ++i) {
        auto p = setUp(order, state, sr, block);
        latency = p->getLatencySamples();
        latencyOk &= latency == want.latency;
        const auto out = render(*p, sr, block);
        if (i == 0) first = out;
        else spread = std::max(spread, maxDiff(first, out));
        toWant = std::max(toWant, maxDiff(want.out, out));
    }
    check(spread == 0.0, label + " six instances bit-identical from sample 0", "max diff " + fmt(spread));
    check(toWant == 0.0, label + " equals the fully loaded reference", "max diff " + fmt(toWant));
    check(latencyOk, label + " reports the reference latency after prepareToPlay",
          std::to_string(latency) + " vs " + std::to_string(want.latency));
}

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto started = juce::Time::getMillisecondCounter();

    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("buzzrig-nam-start-test-" + juce::Uuid().toString());
    dir.createDirectory();
    const juce::ScopeGuard removeDir { [&dir] { dir.deleteRecursively(); } };
    Files f;
    f.heavy = dir.getChildFile("wavenet.nam");
    juce::File(BUZZRIG_NAM_EXAMPLE_MODEL).copyFileTo(f.heavy);
    {
        juce::String w;
        for (int i = 0; i < 64; ++i)
            w += (i ? "," : "") + juce::String(0.3 * std::exp(-0.1 * i) * (i % 3 == 0 ? -1.0 : 1.0), 8);
        f.tiny = dir.getChildFile("tiny.nam");
        f.tiny.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":64,"
                               "\"bias\":false},\"weights\":[" + w + "],\"sample_rate\":48000}");
    }
    f.missing = dir.getChildFile("missing.nam");
    f.corrupt = dir.getChildFile("corrupt.nam");
    f.corrupt.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"WaveNet\",\"config\":");
    f.ir = writeIr(dir.getChildFile("cab.wav"));
    check(f.heavy.getSize() > 0, "example WaveNet model is present");

    const juce::MemoryBlock ampState = stateOf(Kind::amp, f.heavy);
    const juce::MemoryBlock pedalState = stateOf(Kind::pedal, f.heavy);
    auto stateFor = [&](Kind k) -> const juce::MemoryBlock& { return k == Kind::amp ? ampState : pedalState; };

    std::cout << "== A. Cold start matrix\n";
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {64, 512})
            for (Kind k : {Kind::amp, Kind::pedal}) {
                const auto at = juce::String(sr / 1000.0, 1).toStdString() + "k/" + std::to_string(block) + " " + name(k);
                const auto want = reference(k, f.heavy, stateFor(k), sr, block);
                const auto none = withoutModel(k, stateFor(k), f, sr, block);
                check(maxDiff(want.out, none.out) > 0.01, at + " model is audibly in the sound", fmt(maxDiff(want.out, none.out)));
                if (sr != 48000.0)
                    check(want.latency > none.latency, at + " rate converter adds latency",
                          std::to_string(want.latency) + " vs " + std::to_string(none.latency));
                for (Order order : {Order::statePrepare, Order::prepareStatePrepare})
                    coldStarts(at + " " + name(order), order, stateFor(k), want, sr, block);
            }

    std::cout << "== A2. No amp fade-in at the start (05-amp-start)\n";
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {64, 512}) {
            const auto at = juce::String(sr / 1000.0, 1).toStdString() + "k/" + std::to_string(block) + " amp";
            auto p = setUp(Order::statePrepare, ampState, sr, block);
            const auto fresh = render(*p, sr, block);
            prepare(*p, sr, block);
            const double again = maxDiff(fresh, render(*p, sr, block));
            check(again == 0.0, at + " fresh == re-prepared after playing", "max diff " + fmt(again));

            auto warm = setUp(Order::statePrepare, ampState, sr, block); // silence, then releaseResources()
            juce::AudioBuffer<float> silent(2, block);
            juce::MidiBuffer midi;
            for (int i = 0; i < 64; ++i) {
                silent.clear();
                warm->processBlock(silent, midi);
            }
            warm->releaseResources();
            const auto want = render(*warm, sr, block);
            auto energy = [sr](const Out& a) { // first 5 ms, left
                double e = 0;
                for (size_t i = 0, n = static_cast<size_t>(sr * 0.005); i < n; ++i) e += double(a[i]) * a[i];
                return e;
            };
            const double ratio = energy(fresh) / energy(want);
            check(ratio > 0.8 && ratio < 1.25, at + " first 5 ms are not attenuated", "energy vs warm " + fmt(ratio));
        }

    std::cout << "== B. Missing and corrupt files\n";
    for (Kind k : {Kind::amp, Kind::pedal})
        for (const auto& bad : {f.missing, f.corrupt}) {
            const auto label = std::string(name(k)) + " " + bad.getFileName().toStdString();
            const auto state = withModelPath(stateFor(k), k, bad);
            const auto want = withoutModel(k, stateFor(k), f, 48000.0, 512);
            for (Order order : {Order::statePrepare, Order::prepareStatePrepare})
                coldStarts(label + " " + name(order), order, state, want, 48000.0, 512);
            auto p = setUp(Order::statePrepare, state, 48000.0, 512);
            check(!info(*p, k).hasModel && !loadPending(*p, k), label + " is not reported as loaded");
        }

    std::cout << "== C. The newest pick wins\n";
    for (Kind k : {Kind::amp, Kind::pedal}) {
        const std::string what = name(k);
        for (const bool heavyLast : {false, true}) {
            const auto& last = heavyLast ? f.heavy : f.tiny;
            const auto want = reference(k, last, stateOf(k, last), 48000.0, 512);
            const auto label = what + " quick picks ending with " + last.getFileName().toStdString();
            for (const bool prepareAtOnce : {false, true}) {
                bool infoOk = true;
                double worst = 0;
                for (int i = 0; i < 5; ++i) {
                    auto p = makeProc();
                    select(*p, k);
                    auto done = flag();
                    for (int n = 0; n < 4; ++n)
                        load(*p, k, (n % 2 == 1) == heavyLast ? f.heavy : f.tiny, done);
                    if (prepareAtOnce) prepare(*p, 48000.0, 512);
                    infoOk &= pump([&] { return done->load() == 4; }) && isIn(*p, k, last);
                    p->performHousekeeping();
                    if (!prepareAtOnce) prepare(*p, 48000.0, 512);
                    worst = std::max(worst, maxDiff(want.out, render(*p, 48000.0, 512)));
                }
                const auto how = label + (prepareAtOnce ? ", prepared at once" : ", loaded by the pool");
                check(infoOk, how + ": info");
                check(worst == 0.0, how + ": sound", "max diff " + fmt(worst));
            }
        }
        {
            // The same without the pool's timing: the older pick finishes after the newer one.
            buzzrig::NamAmpEngine e;
            e.prepare(48000.0, 512);
            auto pick = [&](const juce::File& file) {
                return k == Kind::amp ? e.requestNam(0, file, {}, 0, 0, "amp", false) : e.requestPedal(file, {}, 0, 0, false);
            };
            const auto older = pick(f.heavy), newer = pick(f.tiny);
            bool newerDropped = true, olderDropped = false;
            const bool ok = e.completeRequest(newer, &newerDropped).isEmpty() && e.completeRequest(older, &olderDropped).isEmpty();
            const auto got = k == Kind::amp ? e.getSlotInfo(0) : e.getPedalInfo();
            check(ok && !newerDropped && olderDropped && got.filePath == f.tiny.getFullPathName(),
                  what + " older pick finishing last is dropped");
        }
        {
            // Engine only, to aim inside prepare(): the slot holds the heavy model, and a second thread picks the tiny
            // one while prepare() re-reads it. Whatever the timing, the pick must end up in the slot.
            int lost = 0;
            for (int i = 0; i < 16; ++i) {
                buzzrig::NamAmpEngine e;
                e.prepare(48000.0, 512);
                if (k == Kind::amp) e.loadNamModel(0, f.heavy);
                else e.loadPedalModel(f.heavy);
                std::thread picker([&] {
                    std::this_thread::sleep_for(std::chrono::milliseconds(i)); // sweep the moment of the pick
                    if (k == Kind::amp) e.loadNamModel(0, f.tiny);
                    else e.loadPedalModel(f.tiny);
                });
                e.prepare(96000.0, 512);
                picker.join();
                const auto i2 = k == Kind::amp ? e.getSlotInfo(0) : e.getPedalInfo();
                lost += i2.filePath == f.tiny.getFullPathName() ? 0 : 1;
            }
            check(lost == 0, what + " pick during a re-prepare wins", "lost " + std::to_string(lost) + "/16");
        }
        {
            const auto want = withoutModel(k, stateFor(k), f, 48000.0, 512);
            bool infoOk = true;
            double worst = 0;
            for (int i = 0; i < 3; ++i) {
                auto p = makeProc();
                select(*p, k);
                auto done = flag();
                load(*p, k, f.heavy, done);
                clear(*p, k);
                pump([&] { return done->load() == 1; });
                infoOk &= !info(*p, k).hasModel;
                p->performHousekeeping();
                prepare(*p, 48000.0, 512);
                infoOk &= !info(*p, k).hasModel;
                worst = std::max(worst, maxDiff(want.out, render(*p, 48000.0, 512)));
            }
            check(infoOk, what + " clear after a queued load: slot stays empty");
            check(worst == 0.0, what + " clear after a queued load: sound", "max diff " + fmt(worst));
        }
        {
            const auto want = reference(k, f.heavy, stateFor(k), 96000.0, 512);
            auto p = makeProc();
            prepare(*p, 48000.0, 512);
            restore(*p, stateFor(k));           // queued on the pool
            prepare(*p, 96000.0, 512);          // the host changes the rate before the pool is done
            const double d = maxDiff(want.out, render(*p, 96000.0, 512));
            check(d == 0.0 && p->getLatencySamples() == want.latency, what + " queued load, re-prepared at 96k",
                  "max diff " + fmt(d));
            pumpFor(300);                       // whatever the pool does afterwards must not replace it
            prepare(*p, 96000.0, 512);
            check(p->getLatencySamples() == want.latency && isIn(*p, k, f.heavy), what + " model kept after the pool is done");
        }
        {
            auto p = makeProc();
            restore(*p, stateFor(k));
            const auto saved = save(*p);        // before the pool had any time
            const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
            bool kept = false;
            if (k == Kind::pedal) {
                if (auto* e = xml->getChildByName("PEDAL_NAM"))
                    kept = e->getStringAttribute("filePath") == f.heavy.getFullPathName();
            } else if (auto* slots = xml->getChildByName("NAM_SLOTS")) {
                for (auto* e : slots->getChildIterator())
                    kept |= e->getBoolAttribute("hasModel") && e->getStringAttribute("filePath") == f.heavy.getFullPathName();
            }
            check(kept, what + " state saved right after restore keeps the model path");
        }
    }

    std::cout << "== D. Threads and destruction\n";
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        for (int round = 0; round < 3; ++round) {
            auto p = makeProc();
            std::atomic<bool> stop{false};
            std::thread other([&] {
                for (int n = 0; !stop.load() && n < 12; ++n) {
                    restore(*p, n % 2 ? ampState : pedalState);
                    load(*p, Kind::amp, f.tiny);
                    clear(*p, Kind::pedal);
                    save(*p);
                }
            });
            for (int n = 0; n < 6; ++n) prepare(*p, n % 2 ? 48000.0 : 96000.0, 512);
            stop = true;
            other.join();
            load(*p, Kind::amp, f.heavy);
            load(*p, Kind::pedal, f.heavy);
        } // destroyed with loads queued and running
        const auto ms = juce::Time::getMillisecondCounter() - t0;
        check(ms < 60000, "concurrent restore / prepare / destroy does not hang", std::to_string(ms) + " ms");
        pumpFor(200);
    }
    {
        // The loads are in (their completions are posted, at the latest when the destructor has waited for the jobs),
        // nothing has dispatched them yet. None may run on the destroyed processor.
        auto delivered = flag();
        auto p = makeProc();
        p->loadNamFileAsync(0, f.tiny, {}, 0, 0, "amp", [delivered](const juce::String&) { ++*delivered; });
        p->loadPedalNamFileAsync(f.tiny, {}, 0, 0, [delivered](const juce::String&) { ++*delivered; });
        p->loadCabIrFileAsync(0, f.ir, {}, 0, 0, [delivered](const juce::String&) { ++*delivered; });
        const auto t0 = juce::Time::getMillisecondCounter();
        auto allIn = [&] {
            return isIn(*p, Kind::amp, f.tiny) && isIn(*p, Kind::pedal, f.tiny)
                && p->getCabSlotInfo(0).isCustomIr && !p->isCabIrLoadPending(0);
        };
        while (!allIn() && juce::Time::getMillisecondCounter() - t0 < 10000) // no dispatching here
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(allIn(), "three loads finished without the message loop");
        p.reset();
        pumpFor(300);
        check(delivered->load() == 0, "no loader completion runs after the processor is destroyed",
              std::to_string(delivered->load()) + " ran");
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL  ("
              << (juce::Time::getMillisecondCounter() - started) / 1000.0 << " s)\n";
    return g_fail == 0 ? 0 : 1;
}
