// buzzrig_routing_test — v3 card 05-routing-ux: routing of loaded models by type (pedal / amp / amp+cab / IR),
// remembered Amp+Cab choice, safe replacement. Offline, full BuzzRigProcessor, synthetic models (no network).
//
// Code inside #ifndef ROUTING_BASELINE uses the API added by this card; everything else compiles against the pre-card
// code and was run on it as the baseline (see iterations/05-routing-ux.md).
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace allocprobe {
std::atomic<bool> armed{false};
std::atomic<long long> count{0};
thread_local bool isRenderThread = false;
inline void note() noexcept {
    if (isRenderThread && armed.load(std::memory_order_relaxed)) count.fetch_add(1, std::memory_order_relaxed);
}
} // namespace allocprobe
void* operator new(std::size_t n) { allocprobe::note(); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { allocprobe::note(); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new(std::size_t n, std::align_val_t al) {
    allocprobe::note();
    void* p = nullptr;
    if (posix_memalign(&p, std::max<std::size_t>(static_cast<std::size_t>(al), sizeof(void*)), n ? n : 1) != 0) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n, std::align_val_t al) { return operator new(n, al); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }

namespace {

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

double kSr = 48000.0;
constexpr int kBlock = 256;

float getParam(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void setParam(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

juce::File writeLinearModel(const juce::File& dir, const juce::String& name, int taps, float scale, uint32_t seed) {
    juce::String w;
    uint32_t s = seed;
    for (int i = 0; i < taps; ++i) {
        s = s * 1664525u + 1013904223u;
        const double r = (static_cast<double>(s >> 8) / 16777216.0 - 0.5) * 2.0;
        w += (i ? "," : "") + juce::String(r * scale * std::exp(-4.0 * i / taps), 8);
    }
    const auto f = dir.getChildFile(name);
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":" + juce::String(taps) +
                      ",\"bias\":false},\"weights\":[" + w + "],\"sample_rate\":48000.0}");
    return f;
}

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

// Part F puts real AlertWindows on screen. AppKit animates their appearance / closing on a background thread, and one such
// animation still running when main() returns crashed the exiting process (SIGSEGV in _NSWindowTransformAnimation).
// Switch the animations off for this process only (registration domain: in memory, nothing is written to disk).
void disableWindowAnimations() {
    const id defaults = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(objc_getClass("NSUserDefaults"), sel_registerName("standardUserDefaults"));
    const void* keys[] = {CFSTR("NSAutomaticWindowAnimationsEnabled")};
    const void* values[] = {kCFBooleanFalse};
    const auto dict = CFDictionaryCreate(nullptr, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    reinterpret_cast<void (*)(id, SEL, CFDictionaryRef)>(objc_msgSend)(defaults, sel_registerName("registerDefaults:"), dict);
    CFRelease(dict);
}

// Loader jobs run on the pool; their completion is posted to the message loop.
bool pump(const std::function<bool()>& done, int timeoutMs = 8000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true); // JUCE posts callAsync() to the main run loop (macOS)
    }
    return true;
}

struct LoadResult { std::atomic<bool> done{false}; juce::String err; };

template <class Fn>
juce::String loadAndWait(BuzzRigProcessor& p, Fn&& start) {
    auto r = std::make_shared<LoadResult>();
    start([r](const juce::String& e) { r->err = e; r->done = true; });
    const bool finished = pump([r] { return r->done.load(); });
    if (!finished) { std::cout << "WARN  loader callback timed out\n"; r->err = "TIMEOUT"; }
    p.performHousekeeping();
    return r->err;
}

std::unique_ptr<BuzzRigProcessor> makeProc() {
    auto p = std::make_unique<BuzzRigProcessor>();
    p->setRateAndBufferSizeDetails(kSr, kBlock);
    p->setNonRealtime(true);
    p->prepareToPlay(kSr, kBlock);
    p->performHousekeeping();
    return p;
}

std::vector<float> render(BuzzRigProcessor& p, int n, long long* allocBlocks = nullptr) {
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    std::vector<float> out(static_cast<size_t>(n));
    for (int pos = 0; pos < n; pos += kBlock) {
        const int len = std::min(kBlock, n - pos);
        juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, len);
        for (int i = 0; i < len; ++i) {
            const double t = (pos + i) / kSr;
            const float v = static_cast<float>(0.2 * std::sin(6.283185307 * 110.0 * t) + 0.05 * std::sin(6.283185307 * 1730.0 * t));
            view.setSample(0, i, v); view.setSample(1, i, v);
        }
        const auto before = allocprobe::count.load();
        allocprobe::isRenderThread = true; allocprobe::armed = allocBlocks != nullptr;
        p.processBlock(view, midi);
        allocprobe::armed = false; allocprobe::isRenderThread = false;
        if (allocBlocks && allocprobe::count.load() != before) ++*allocBlocks;
        for (int i = 0; i < len; ++i) out[static_cast<size_t>(pos + i)] = view.getSample(0, i);
    }
    return out;
}

double maxDiff(const std::vector<float>& a, const std::vector<float>& b) {
    double m = 0;
    for (size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(double(a[i]) - double(b[i])));
    return m;
}
double peak(const std::vector<float>& a) { double m = 0; for (float v : a) m = std::max(m, std::abs(double(v))); return m; }

void resetAudio(BuzzRigProcessor& p) { p.prepareToPlay(kSr, kBlock); p.performHousekeeping(); }

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) kSr = std::atof(argv[1]);
    juce::ScopedJuceInitialiser_GUI juceInit;
    disableWindowAnimations();
    const int displayCount = juce::Desktop::getInstance().getDisplays().displays.size();
    std::cout << "INFO  displays=" << displayCount << "\n";

    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("buzzrig-routing-test-" + juce::Uuid().toString());
    dir.createDirectory();
    const juce::ScopeGuard removeDir { [&dir] { dir.deleteRecursively(); } };
    const auto namA = writeLinearModel(dir, "ampA.nam", 400, 0.20f, 11u);
    const auto namB = writeLinearModel(dir, "ampB.nam", 700, 0.12f, 22u);
    const auto irA = writeIr(dir, "irA.wav", 6.0f, 5u);
    const auto bad = dir.getChildFile("bad.nam");
    bad.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":4},\"weights\":[1e30,1e30,1e30,1e30],\"sample_rate\":48000.0}");
    const auto garbage = dir.getChildFile("garbage.nam");
    garbage.replaceWithText("not json at all");
    const auto badIr = dir.getChildFile("bad.wav");
    badIr.replaceWithText("RIFFxxxxWAVEnope");

    std::cout << "== A. Cab section under user control (SR " << kSr << ")\n";
    {   // A1: the user switched the Cab off on purpose; an Amp load must not switch it on behind their back
        auto p = makeProc();
        setParam(*p, P::kCabSecOn, 0.0f);
        const auto e = loadAndWait(*p, [&](auto done) { p->loadNamFileAsync(0, namA, "A", 0, 0, "amp", done); });
        check(e.isEmpty(), "A1 amp load ok", e.toStdString());
        check(getParam(*p, P::kAmpUseNam) > 0.5f, "A1 ampUseNam=1 after load");
        check(getParam(*p, P::kCabSecOn) < 0.5f, "A1 Cab section stays off after Amp load");
    }
    {   // A2: Amp+Cab capture while the Cab is on: the Cab is kept until the user decides (offer)
        auto p = makeProc();
        const auto e = loadAndWait(*p, [&](auto done) { p->loadNamFileAsync(0, namA, "AC", 0, 0, "amp-cab", done); });
        check(e.isEmpty(), "A2 amp-cab load ok", e.toStdString());
        check(getParam(*p, P::kCabSecOn) > 0.5f, "A2 Cab stays on until the user answers the offer");
#ifndef ROUTING_BASELINE // API of this card (the baseline build of the pre-card tree defines it)
        check(p->isAmpCabOfferPending(), "A2 offer is pending");
#endif
    }

    std::cout << "== B. Failed replacement keeps the previous sound (live: a reference rig runs in lock-step)\n";
    {
        // The Cab convolution is not reset-repeatable (existing D6 limitation), so instead of render-after-prepare the
        // reference and the tested rig play the same stream; only the tested one gets rejected loads between segments.
        auto ref = makeProc();
        auto tst = makeProc();
        for (auto* p : {ref.get(), tst.get()}) {
            loadAndWait(*p, [&](auto done) { p->loadNamFileAsync(0, namA, "A", 0, 0, "amp", done); });
            loadAndWait(*p, [&](auto done) { p->loadCabIrFileAsync(0, irA, "IR", 0, 0, done); });
        }
        render(*ref, 96000); render(*tst, 96000); // warm-up: the two instances settle (load crossfades, Cab convolver) within ~1 s
        auto segment = [&](const std::string& what) {
            const auto a = render(*ref, 12000);
            const auto b = render(*tst, 12000);
            check(peak(a) > 0.01, what + ": reference audible");
            check(maxDiff(a, b) <= 1e-5, what + ": sound unchanged (<= -100 dBFS)", std::to_string(maxDiff(a, b)));
        };
        segment("B0 no load (lock-step control)");
        for (const auto& f : {bad, garbage, dir.getChildFile("missing.nam"), irA /* IR file given to the NAM loader */}) {
            const auto e = loadAndWait(*tst, [&](auto done) { tst->loadNamFileAsync(0, f, "X", 0, 0, "amp", done); });
            check(e.isNotEmpty(), "B1 NAM load of " + f.getFileName().toStdString() + " rejected",
                  e.isEmpty() ? ("accepted, file size " + std::to_string(f.getSize())) : e.substring(0, 60).toStdString());
            if (e.isEmpty()) { const auto i = tst->getNamSlotInfo(0); std::cout << "DBG accepted: has " << i.hasModel << " path " << i.filePath << " name " << i.displayName << "\n"; }
            segment("B1 after " + f.getFileName().toStdString());
        }
        for (const auto& f : {badIr, dir.getChildFile("missing.wav"), namA /* NAM file given to the IR loader */}) {
            const auto e = loadAndWait(*tst, [&](auto done) { tst->loadCabIrFileAsync(0, f, "X", 0, 0, done); });
            check(e.isNotEmpty(), "B2 IR load of " + f.getFileName().toStdString() + " rejected",
                  e.isEmpty() ? "accepted" : e.substring(0, 60).toStdString());
            segment("B2 after " + f.getFileName().toStdString());
        }
        check(tst->getNamSlotInfo(0).filePath == namA.getFullPathName(), "B3 NAM slot info still names the first model");
        check(tst->getCabSlotInfo(0).filePath == irA.getFullPathName(), "B3 Cab slot info still names the first IR");
    }

#ifndef ROUTING_BASELINE
    std::cout << "== C. Routing by type\n";
    {
        using buzzrig::ModelKind;
        using buzzrig::modelKindFromGear;
        check(modelKindFromGear("pedal") == ModelKind::Pedal, "C0 pedal -> Pedal");
        check(modelKindFromGear("amp") == ModelKind::Amp, "C0 amp -> Amp");
        check(modelKindFromGear("amp-cab") == ModelKind::AmpCab, "C0 amp-cab -> AmpCab");
        check(modelKindFromGear("cab") == ModelKind::IR, "C0 cab -> IR");
        check(modelKindFromGear("outboard") == ModelKind::Amp && modelKindFromGear({}) == ModelKind::Amp, "C0 other/empty -> Amp (as before)");
    }
    {   // C1: all four types in one rig; each lands in its own slot and leaves the others alone
        auto p = makeProc();
        using buzzrig::ModelKind;
        auto go = [&](ModelKind k, int slot, const juce::File& f, const char* gear, bool sel) {
            return loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(k, slot, f, "m", 1, 2, gear, sel, done); });
        };
        check(go(ModelKind::Amp, 2, namA, "amp", true).isEmpty(), "C1 amp -> channel 2");
        check(p->getNamSlotInfo(2).hasModel && !p->getNamSlotInfo(0).hasModel, "C1 only amp channel 2 holds a model");
        check(static_cast<int>(getParam(*p, P::kAmpChannel)) == 2, "C1 channel 2 selected after a successful load");
        check(go(ModelKind::Pedal, 0, namB, "pedal", true).isEmpty(), "C1 pedal -> Pedal slot");
        check(p->getPedalNamInfo().hasModel && p->getPedalNamInfo().filePath == namB.getFullPathName(), "C1 pedal slot holds the pedal model");
        check(p->getNamSlotInfo(2).filePath == namA.getFullPathName(), "C1 pedal load left the amp slot alone");
        check(getParam(*p, P::kPedalNamOn) > 0.5f, "C1 pedalNamOn=1 after pedal load");
        check(static_cast<int>(getParam(*p, P::kAmpChannel)) == 2, "C1 pedal load does not move the amp channel");
        setParam(*p, P::kCabSecOn, 0.0f);
        check(go(ModelKind::IR, 1, irA, "cab", true).isEmpty(), "C1 IR -> Cab B");
        check(p->getCabSlotInfo(1).isCustomIr && !p->getCabSlotInfo(0).isCustomIr, "C1 only Cab B holds the custom IR");
        check(getParam(*p, P::kCabSecOn) > 0.5f, "C1 IR load switches the Cab section on");
        check(go(ModelKind::Amp, 1, namB, "amp", true).isEmpty(), "C1 amp -> channel 1");
        check(p->getNamSlotInfo(2).filePath == namA.getFullPathName() && p->getPedalNamInfo().filePath == namB.getFullPathName(),
              "C1 second amp load left channel 2 and the pedal alone");
        long long allocBlocks = 0;
        render(*p, 24000, &allocBlocks);
        check(allocBlocks == 0, "C1 processBlock allocates nothing with pedal + amp + IR loaded", std::to_string(allocBlocks));
    }
    {   // C2: failed load never moves the active amp channel nor touches the Cab
        auto p = makeProc();
        using buzzrig::ModelKind;
        loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::Amp, 0, namA, "m", 0, 0, "amp", true, done); });
        for (const auto& f : {bad, garbage, irA}) {
            for (auto k : {ModelKind::Amp, ModelKind::AmpCab}) {
                const auto e = loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(k, 3, f, "x", 0, 0, "amp", true, done); });
                const auto n = f.getFileName().toStdString();
                check(e.isNotEmpty(), "C2 rejected " + n);
                check(static_cast<int>(getParam(*p, P::kAmpChannel)) == 0, "C2 channel stays 0 after rejected " + n);
                check(!p->getNamSlotInfo(3).hasModel, "C2 target channel stays empty after rejected " + n);
                check(getParam(*p, P::kCabSecOn) > 0.5f && !p->isAmpCabOfferPending(), "C2 Cab untouched, no offer after rejected " + n);
            }
        }
        const auto e = loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::Pedal, 0, irA, "x", 0, 0, "pedal", true, done); });
        check(e.isNotEmpty() && !p->getPedalNamInfo().hasModel, "C2 IR file refused by the Pedal slot");
        const auto e2 = loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::IR, 0, namA, "x", 0, 0, "cab", true, done); });
        check(e2.isNotEmpty() && !p->getCabSlotInfo(0).isCustomIr, "C2 NAM file refused by the IR slot");
    }
    std::cout << "== D. Amp+Cab offer and remembered choice\n";
    {
        using buzzrig::ModelKind;
        using buzzrig::AmpCabChoice;
        auto p = makeProc();
        auto ac = [&](int slot = 0) { return loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::AmpCab, slot, namA, "ac", 0, 0, "amp-cab", false, done); }); };
        auto amp = [&]() { return loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::Amp, 1, namB, "a", 0, 0, "amp", false, done); }); };
        check(p->getAmpCabChoice() == AmpCabChoice::Ask, "D0 new instance asks");
        check(ac().isEmpty() && p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) > 0.5f, "D1 Amp+Cab: offer pending, Cab untouched");
        p->resolveAmpCabOffer(false, false);
        check(!p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) > 0.5f && p->getAmpCabChoice() == AmpCabChoice::Ask,
              "D2 'keep' without remember: Cab on, still asks next time");
        check(ac().isEmpty() && p->isAmpCabOfferPending(), "D2 next Amp+Cab asks again");
        p->resolveAmpCabOffer(true, false);
        check(getParam(*p, P::kCabSecOn) < 0.5f && p->isCabAutoDisabled() && p->getAmpCabChoice() == AmpCabChoice::Ask,
              "D3 'disable' without remember: Cab off (auto), still asks next time");
        check(amp().isEmpty() && getParam(*p, P::kCabSecOn) > 0.5f && !p->isCabAutoDisabled(), "D3 a following Amp load puts our own Cab-off back");
        check(ac().isEmpty() && p->isAmpCabOfferPending(), "D4 asks again");
        p->resolveAmpCabOffer(true, true);
        check(p->getAmpCabChoice() == AmpCabChoice::DisableCab && getParam(*p, P::kCabSecOn) < 0.5f, "D4 'disable + remember' stored");
        setParam(*p, P::kCabSecOn, 1.0f);
        check(ac().isEmpty() && !p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) < 0.5f && p->isCabAutoDisabled(),
              "D5 remembered 'disable': next Amp+Cab switches the Cab off, no offer");
        // user takes over: toggles the Cab on and off again by hand -> the Cab-off is theirs, an Amp load must not undo it
        setParam(*p, P::kCabSecOn, 1.0f); setParam(*p, P::kCabSecOn, 0.0f);
        check(!p->isCabAutoDisabled(), "D6 user toggle takes ownership of the Cab state");
        check(amp().isEmpty() && getParam(*p, P::kCabSecOn) < 0.5f, "D6 Amp load keeps the user's Cab-off");
        p->setAmpCabChoice(AmpCabChoice::KeepCab);
        setParam(*p, P::kCabSecOn, 1.0f);
        check(ac().isEmpty() && !p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) > 0.5f && !p->isCabAutoDisabled(),
              "D7 remembered 'keep': Cab stays on, no offer");
        p->setAmpCabChoice(AmpCabChoice::Ask);
        setParam(*p, P::kCabSecOn, 0.0f);
        check(ac().isEmpty() && !p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) < 0.5f, "D8 Cab already off: nothing to offer");
        setParam(*p, P::kCabSecOn, 1.0f);
        check(ac().isEmpty() && p->isAmpCabOfferPending(), "D9 offer raised");
        check(loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::IR, 0, irA, "i", 0, 0, "cab", false, done); }).isEmpty()
              && !p->isAmpCabOfferPending(), "D9 explicit IR load voids an open offer");
    }
    std::cout << "== E. State\n";
    {
        using buzzrig::AmpCabChoice;
        auto saved = [](BuzzRigProcessor& p) { juce::MemoryBlock mb; p.getStateInformation(mb); return mb; };
        auto xmlOf = [](const juce::MemoryBlock& mb) { return juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())); };
        auto fresh = makeProc();
        const auto st0 = saved(*fresh);
        check(xmlOf(st0) != nullptr && xmlOf(st0)->getChildByName("ROUTING") == nullptr, "E1 default instance writes no ROUTING element (old-session layout kept)");
        auto p = makeProc();
        p->setAmpCabChoice(AmpCabChoice::DisableCab);
        loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(buzzrig::ModelKind::AmpCab, 0, namA, "ac", 0, 0, "amp-cab", false, done); });
        const bool wasAuto = p->isCabAutoDisabled();
        check(wasAuto && getParam(*p, P::kCabSecOn) < 0.5f, "E2 precondition: Cab auto-disabled");
        const auto st = saved(*p);
        auto q = makeProc();
        q->setStateInformation(st.getData(), static_cast<int>(st.getSize()));
        pump([&] { return q->getNamSlotInfo(0).hasModel && !q->isNamLoadPending(0); });
        q->performHousekeeping();
        check(q->getAmpCabChoice() == AmpCabChoice::DisableCab, "E2 remembered choice restored");
        check(q->isCabAutoDisabled(), "E2 'Cab off by Amp+Cab' flag restored");
        check(getParam(*q, P::kCabSecOn) < 0.5f, "E2 Cab state restored");
        const auto st2 = saved(*q);
        const auto x1 = xmlOf(st), x2 = xmlOf(st2);
        check(x1 && x2 && x1->getChildByName("ROUTING") && x2->getChildByName("ROUTING")
              && x1->getChildByName("ROUTING")->isEquivalentTo(x2->getChildByName("ROUTING"), false), "E3 re-save keeps ROUTING identical");
        q->setStateInformation(st0.getData(), static_cast<int>(st0.getSize()));
        check(q->getAmpCabChoice() == AmpCabChoice::Ask && !q->isCabAutoDisabled() && !q->isAmpCabOfferPending(), "E4 state without ROUTING restores 'ask'");
        auto r = makeProc();
        r->setStateInformation(st.getData(), static_cast<int>(st.getSize()));
        pump([&] { return r->getNamSlotInfo(0).hasModel && !r->isNamLoadPending(0); });
        loadAndWait(*r, [&](auto done) { r->loadModelRoutedAsync(buzzrig::ModelKind::Amp, 1, namB, "a", 0, 0, "amp", false, done); });
        check(getParam(*r, P::kCabSecOn) > 0.5f, "E5 after restore an Amp load still brings back the auto-disabled Cab");
    }
    std::cout << "== F. Editor offer dialog (headless)\n";
    bool skippedDisplay = false;
    if (displayCount == 0) {
        std::cout << "SKIP  F1-F4 offer dialog requires an available display (displays=0)\n";
        skippedDisplay = true;
    } else {
        using buzzrig::ModelKind;
        auto p = makeProc();
        std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditor());
        ed->setSize(600, 400);
        loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::AmpCab, 0, namA, "ac", 0, 0, "amp-cab", false, done); });
        check(p->isAmpCabOfferPending(), "F0 offer pending before the editor reacts");
        auto* mcm = juce::ModalComponentManager::getInstance();
        pump([&] { return mcm->getNumModalComponents() > 0; }, 3000);
        check(mcm->getNumModalComponents() == 1, "F1 editor raises exactly one offer dialog", std::to_string(mcm->getNumModalComponents()));
        pump([] { return false; }, 400);
        check(mcm->getNumModalComponents() == 1, "F2 no second dialog while the first is open", std::to_string(mcm->getNumModalComponents()));
        mcm->getModalComponent(0)->exitModalState(3); // "Always switch off"
        pump([&] { return !p->isAmpCabOfferPending(); }, 3000);
        check(!p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) < 0.5f
              && p->getAmpCabChoice() == buzzrig::AmpCabChoice::DisableCab, "F3 'Always switch off' answered: Cab off, choice remembered");
        // editor closed with the dialog open: nothing is answered, nothing dangles
        p->setAmpCabChoice(buzzrig::AmpCabChoice::Ask);
        setParam(*p, P::kCabSecOn, 1.0f);
        loadAndWait(*p, [&](auto done) { p->loadModelRoutedAsync(ModelKind::AmpCab, 0, namA, "ac", 0, 0, "amp-cab", false, done); });
        pump([&] { return mcm->getNumModalComponents() > 0; }, 3000);
        ed.reset();
        pump([] { return false; }, 200);
        check(mcm->getNumModalComponents() == 0 && p->isAmpCabOfferPending() && getParam(*p, P::kCabSecOn) > 0.5f,
              "F4 closing the editor dismisses the dialog without answering");
    }
#endif

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    if (g_fail != 0) return 1;
    return skippedDisplay ? 77 : 0;
}
