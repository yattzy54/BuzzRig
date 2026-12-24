// buzzrig_postfx_test — offline processor regression suite for Post-FX (02b).
//
// Tests live state reload, factory program switching, dynamic sample-rate switches,
// Reverb Shimmer/Dark bypass, Delay/Reverb bypass click levels, variable block sizes,
// and strict allocation-free processBlock().
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <iomanip>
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
    if (isRenderThread && armed.load(std::memory_order_relaxed))
        count.fetch_add(1, std::memory_order_relaxed);
}
} // namespace allocprobe

void* operator new(std::size_t n) {
    allocprobe::note();
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    allocprobe::note();
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t n, std::align_val_t al) {
    allocprobe::note();
    const auto a = std::max<std::size_t>(static_cast<std::size_t>(al), sizeof(void*));
    void* p = nullptr;
    if (posix_memalign(&p, a, n == 0 ? 1 : n) != 0) throw std::bad_alloc();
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

constexpr double kFloorDb = -100.0;
constexpr float kMaxClickDelta = 0.025f;

double toDb(float x) {
    return (x > 1e-12f) ? 20.0 * std::log10(static_cast<double>(x)) : -240.0;
}

void setParam(buzzrig::BuzzRigProcessor& proc, const char* id, float plainValue) {
    if (auto* p = proc.getAPVTS().getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(plainValue));
}

void setAllOff(buzzrig::BuzzRigProcessor& proc) {
    using namespace buzzrig::param;
    const char* offIds[] = {
        kPitchSecOn, kPreFxSecOn, kAmpSecOn, kEqSecOn, kCabSecOn, kPostFxSecOn,
        kWowOn, kOctOn, kOdOn, kDrtOn, kPhsrOn, kChrOn, kDlyOn, kRevOn, kShimmerOn, kDoublerOn, kTunerMute
    };
    for (const char* id : offIds) setParam(proc, id, 0.0f);
    setParam(proc, kGateThresh, -96.0f);
    setParam(proc, kInputGain, 0.0f);
    setParam(proc, kOutputGain, 0.0f);
    setParam(proc, kTranspose, 0.0f);
    setParam(proc, kPitchHq, 0.0f);
    setParam(proc, kChug, 0.0f);
    setParam(proc, kStereoIn, 0.0f);
}

struct Stats {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float maxStep = 0.0f;
    bool finite = true;
    int peakAtL = -1;
};

struct Rendered {
    std::vector<float> L;
    std::vector<float> R;
};

void runBlock(buzzrig::BuzzRigProcessor& proc, juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
    allocprobe::isRenderThread = true;
    allocprobe::armed.store(true, std::memory_order_relaxed);
    proc.processBlock(buf, midi);
    allocprobe::armed.store(false, std::memory_order_relaxed);
    midi.clear();
}

void appendSamples(buzzrig::BuzzRigProcessor& proc,
                   Rendered& out,
                   int numSamples,
                   int blockSize,
                   double sr,
                   int impulseOffset = -1,
                   float impulseAmp = 1.0f,
                   bool sine = false,
                   double sineFreq = 110.0,
                   float sineAmp = 0.25f) {
    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    const int basePos = static_cast<int>(out.L.size());
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(blockSize, numSamples - pos);
        buf.clear();
        if (sine) {
            const double w = 2.0 * 3.14159265358979323846 * sineFreq / sr;
            for (int i = 0; i < n; ++i) {
                const float v = sineAmp * static_cast<float>(std::sin(w * static_cast<double>(basePos + pos + i)));
                buf.setSample(0, i, v);
                buf.setSample(1, i, v);
            }
        }
        if (impulseOffset >= pos && impulseOffset < pos + n) {
            buf.setSample(0, impulseOffset - pos, impulseAmp);
            buf.setSample(1, impulseOffset - pos, impulseAmp);
        }
        juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, n);
        runBlock(proc, view, midi);
        const float* pL = view.getReadPointer(0);
        const float* pR = view.getReadPointer(1);
        out.L.insert(out.L.end(), pL, pL + n);
        out.R.insert(out.R.end(), pR, pR + n);
        pos += n;
    }
}

Stats measureRange(const Rendered& r, int start, int end) {
    Stats s;
    const int n = static_cast<int>(r.L.size());
    start = std::clamp(start, 0, n);
    end = std::clamp(end, start, n);
    for (int i = start; i < end; ++i) {
        const float l = r.L[static_cast<size_t>(i)];
        const float rr = r.R[static_cast<size_t>(i)];
        if (!std::isfinite(l) || !std::isfinite(rr)) {
            s.finite = false;
            continue;
        }
        if (std::abs(l) > s.peakL) {
            s.peakL = std::abs(l);
            s.peakAtL = i;
        }
        if (std::abs(rr) > s.peakR)
            s.peakR = std::abs(rr);
        if (i > start) {
            const float dl = std::abs(l - r.L[static_cast<size_t>(i - 1)]);
            const float dr = std::abs(rr - r.R[static_cast<size_t>(i - 1)]);
            s.maxStep = std::max(s.maxStep, std::max(dl, dr));
        }
    }
    return s;
}

float maxDiff(const Rendered& a, const Rendered& b) {
    const size_t n = std::min(a.L.size(), b.L.size());
    float d = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        d = std::max(d, std::abs(a.L[i] - b.L[i]));
        d = std::max(d, std::abs(a.R[i] - b.R[i]));
    }
    return d;
}

std::unique_ptr<buzzrig::BuzzRigProcessor> makeProc(double sr, int blockSize) {
    auto p = std::make_unique<buzzrig::BuzzRigProcessor>();
    p->setPlayConfigDetails(2, 2, sr, blockSize);
    p->setNonRealtime(true);
    p->prepareToPlay(sr, blockSize);
    return p;
}

struct Reporter {
    int passed = 0;
    int failed = 0;
    void check(const std::string& name, bool ok, const std::string& detail) {
        if (ok) ++passed; else ++failed;
        std::cout << (ok ? "PASS\t" : "FAIL\t") << name << "\t" << detail << "\n";
    }
};

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    Reporter rep;

    // Verify allocation probe is active
    allocprobe::isRenderThread = true;
    allocprobe::armed.store(true);
    { auto probe = std::make_unique<std::vector<float>>(16); (void)probe; }
    allocprobe::armed.store(false);
    const bool probeActive = allocprobe::count.exchange(0) > 0;
    rep.check("alloc-probe-active", probeActive, probeActive ? "active=1" : "active=0");

    constexpr double SR = 48000.0;
    constexpr int BS = 512;

    using namespace buzzrig::param;

    // 1. state-load-dly-same
    {
        auto p = makeProc(SR, BS);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kDlyOn, 1.0f);
        setParam(*p, kDlyTime, 400.0f);
        setParam(*p, kDlyFb, 50.0f);
        setParam(*p, kDlyMix, 100.0f);
        setParam(*p, kDlyPingPong, 0.0f);
        setParam(*p, kDlySync, 0.0f);
        juce::MemoryBlock state;
        p->getStateInformation(state);

        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.1 * SR), BS, SR, static_cast<int>(1.0 * SR));
        p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        appendSamples(*p, r, static_cast<int>(1.2 * SR), BS, SR);
        const auto sil = measureRange(r, static_cast<int>(1.1 * SR), static_cast<int>(2.3 * SR));
        appendSamples(*p, r, static_cast<int>(0.6 * SR), BS, SR, 0);
        const auto echo = measureRange(r, static_cast<int>(2.65 * SR), static_cast<int>(2.75 * SR));
        const bool ok = sil.finite && toDb(sil.peakL) < kFloorDb && toDb(sil.peakR) < kFloorDb
                        && echo.finite && toDb(echo.peakL) >= -40.0;
        rep.check("state-load-dly-same", ok,
                  "sil=" + std::to_string(toDb(sil.peakL)) + "/" + std::to_string(toDb(sil.peakR))
                  + " dBFS echo=" + std::to_string(toDb(echo.peakL)) + " dBFS");
        p->releaseResources();
    }

    // 2. state-load-dly-retime (400 ms -> 180 ms)
    {
        auto p = makeProc(SR, BS);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kDlyOn, 1.0f);
        setParam(*p, kDlyTime, 180.0f);
        setParam(*p, kDlyFb, 50.0f);
        setParam(*p, kDlyMix, 100.0f);
        setParam(*p, kDlyPingPong, 0.0f);
        setParam(*p, kDlySync, 0.0f);
        juce::MemoryBlock state180;
        p->getStateInformation(state180);

        setParam(*p, kDlyTime, 400.0f);
        p->releaseResources();
        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.1 * SR), BS, SR, static_cast<int>(1.0 * SR));
        p->setStateInformation(state180.getData(), static_cast<int>(state180.getSize()));
        appendSamples(*p, r, static_cast<int>(1.0 * SR), BS, SR);
        const auto sil = measureRange(r, static_cast<int>(1.1 * SR), static_cast<int>(2.1 * SR));
        appendSamples(*p, r, static_cast<int>(0.4 * SR), BS, SR, 0);
        const auto echo = measureRange(r, static_cast<int>(2.275 * SR), static_cast<int>(2.285 * SR));
        const bool ok = sil.finite && toDb(sil.peakL) < kFloorDb && toDb(sil.peakR) < kFloorDb
                        && echo.finite && toDb(echo.peakL) >= -40.0;
        rep.check("state-load-dly-retime", ok,
                  "sil=" + std::to_string(toDb(sil.peakL)) + "/" + std::to_string(toDb(sil.peakR))
                  + " dBFS echo@180=" + std::to_string(toDb(echo.peakL)) + " dBFS");
        p->releaseResources();
    }

    // 3. state-load-dly-off
    {
        auto p = makeProc(SR, BS);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kDlyOn, 0.0f);
        juce::MemoryBlock stateOff;
        p->getStateInformation(stateOff);

        setParam(*p, kDlyOn, 1.0f);
        setParam(*p, kDlyTime, 400.0f);
        setParam(*p, kDlyFb, 50.0f);
        setParam(*p, kDlyMix, 100.0f);
        p->releaseResources();
        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.1 * SR), BS, SR, static_cast<int>(1.0 * SR));
        p->setStateInformation(stateOff.getData(), static_cast<int>(stateOff.getSize()));
        appendSamples(*p, r, static_cast<int>(1.0 * SR), BS, SR);
        const auto sil = measureRange(r, static_cast<int>(1.1 * SR), static_cast<int>(2.1 * SR));
        const bool ok = sil.finite && toDb(sil.peakL) < kFloorDb && toDb(sil.peakR) < kFloorDb;
        rep.check("state-load-dly-off", ok,
                  "sil=" + std::to_string(toDb(sil.peakL)) + "/" + std::to_string(toDb(sil.peakR)) + " dBFS");
        p->releaseResources();
    }

    // 4. state-load-rev-on
    {
        auto p = makeProc(SR, BS);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kRevOn, 1.0f);
        setParam(*p, kRevDecay, 8.0f);
        setParam(*p, kRevMix, 60.0f);
        setParam(*p, kRevShimmer, 50.0f);
        setParam(*p, kRevDark, 1.0f);
        juce::MemoryBlock stateRev;
        p->getStateInformation(stateRev);

        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.1 * SR), BS, SR, static_cast<int>(1.0 * SR));
        const auto ctl = measureRange(r, static_cast<int>(1.05 * SR), static_cast<int>(1.10 * SR));
        p->setStateInformation(stateRev.getData(), static_cast<int>(stateRev.getSize()));
        appendSamples(*p, r, static_cast<int>(1.0 * SR), BS, SR);
        const auto sil = measureRange(r, static_cast<int>(1.1 * SR), static_cast<int>(2.1 * SR));
        appendSamples(*p, r, static_cast<int>(0.2 * SR), BS, SR, 0);
        const auto ret = measureRange(r, static_cast<int>(2.15 * SR), static_cast<int>(2.20 * SR));
        const bool ok = toDb(ctl.peakL) >= -55.0 && sil.finite
                        && toDb(sil.peakL) < kFloorDb && toDb(sil.peakR) < kFloorDb
                        && toDb(ret.peakL) >= -55.0;
        rep.check("state-load-rev-on", ok,
                  "ctl=" + std::to_string(toDb(ctl.peakL)) + " sil=" + std::to_string(toDb(sil.peakL))
                  + "/" + std::to_string(toDb(sil.peakR)) + " ret=" + std::to_string(toDb(ret.peakL)) + " dBFS");
        p->releaseResources();
    }

    // 5. state-load-rev-off
    {
        auto p = makeProc(SR, BS);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kRevOn, 0.0f);
        juce::MemoryBlock stateOff;
        p->getStateInformation(stateOff);

        setParam(*p, kRevOn, 1.0f);
        setParam(*p, kRevDecay, 8.0f);
        setParam(*p, kRevMix, 60.0f);
        setParam(*p, kRevShimmer, 50.0f);
        setParam(*p, kRevDark, 1.0f);
        p->releaseResources();
        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.1 * SR), BS, SR, static_cast<int>(1.0 * SR));
        p->setStateInformation(stateOff.getData(), static_cast<int>(stateOff.getSize()));
        appendSamples(*p, r, static_cast<int>(1.0 * SR), BS, SR);
        const auto sil = measureRange(r, static_cast<int>(1.1 * SR), static_cast<int>(2.1 * SR));
        const bool ok = sil.finite && toDb(sil.peakL) < kFloorDb && toDb(sil.peakR) < kFloorDb;
        rep.check("state-load-rev-off", ok,
                  "sil=" + std::to_string(toDb(sil.peakL)) + "/" + std::to_string(toDb(sil.peakR)) + " dBFS");
        p->releaseResources();
    }

    // 6. program-switch-shimmer-to-lead & program-switch-shimmer-to-dry
    for (int targetProg : {6, 0}) {
        auto p = makeProc(SR, BS);
        p->setCurrentProgram(2); // Frozen Shimmer
        setParam(*p, kGateThresh, -96.0f);
        setParam(*p, kAmpSecOn, 0.0f);
        setParam(*p, kCabSecOn, 0.0f);
        setParam(*p, kEqSecOn, 0.0f);
        setParam(*p, kPreFxSecOn, 0.0f);
        p->releaseResources();
        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.1 * SR), BS, SR, static_cast<int>(1.0 * SR));
        p->setCurrentProgram(targetProg);
        setParam(*p, kGateThresh, -96.0f);
        setParam(*p, kAmpSecOn, 0.0f);
        setParam(*p, kCabSecOn, 0.0f);
        setParam(*p, kEqSecOn, 0.0f);
        setParam(*p, kPreFxSecOn, 0.0f);
        appendSamples(*p, r, static_cast<int>(1.0 * SR), BS, SR);
        // 24-presets: the output lets go of its last sample over 10 ms, so that the change does not click
        const auto sil = measureRange(r, static_cast<int>(1.111 * SR), static_cast<int>(2.1 * SR));
        const bool ok = sil.finite && toDb(sil.peakL) < kFloorDb && toDb(sil.peakR) < kFloorDb;
        rep.check(targetProg == 6 ? "program-switch-shimmer-to-lead" : "program-switch-shimmer-to-dry", ok,
                  "sil=" + std::to_string(toDb(sil.peakL)) + "/" + std::to_string(toDb(sil.peakR)) + " dBFS");
        p->releaseResources();
    }

    // 7. sr-switch-live (48 -> 96 -> 44.1 -> 48)
    {
        auto p = makeProc(48000.0, 512);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kDlyOn, 1.0f);
        setParam(*p, kDlyTime, 400.0f);
        setParam(*p, kDlyFb, 50.0f);
        setParam(*p, kDlyMix, 100.0f);
        setParam(*p, kRevOn, 1.0f);
        setParam(*p, kRevDecay, 8.0f);
        setParam(*p, kRevMix, 50.0f);
        setParam(*p, kRevShimmer, 50.0f);
        setParam(*p, kRevDark, 1.0f);

        Rendered r48;
        appendSamples(*p, r48, static_cast<int>(0.6 * 48000), 512, 48000.0, 0);
        const auto t48 = measureRange(r48, static_cast<int>(0.35 * 48000), static_cast<int>(0.45 * 48000));
        bool ok = t48.finite && toDb(t48.peakL) >= -45.0;

        for (auto [nsr, nbs] : std::vector<std::pair<double, int>>{{96000.0, 512}, {44100.0, 64}, {48000.0, 512}}) {
            p->prepareToPlay(nsr, nbs);
            Rendered rn;
            appendSamples(*p, rn, static_cast<int>(1.0 * nsr), nbs, nsr);
            const auto sil = measureRange(rn, 0, static_cast<int>(1.0 * nsr));
            ok &= sil.finite && toDb(sil.peakL) < kFloorDb && toDb(sil.peakR) < kFloorDb;
            if (nsr != 48000.0) {
                Rendered ri;
                appendSamples(*p, ri, static_cast<int>(0.6 * nsr), nbs, nsr, 0);
                const auto echo = measureRange(ri, static_cast<int>(0.395 * nsr), static_cast<int>(0.405 * nsr));
                const auto rev = measureRange(ri, static_cast<int>(0.45 * nsr), static_cast<int>(0.55 * nsr));
                ok &= echo.finite && rev.finite && toDb(echo.peakL) >= -40.0 && toDb(rev.peakL) >= -55.0;
                rep.check("sr-switch-" + std::to_string(static_cast<int>(nsr)), ok,
                          "sil=" + std::to_string(toDb(sil.peakL)) + " echo=" + std::to_string(toDb(echo.peakL))
                          + " rev=" + std::to_string(toDb(rev.peakL)) + " dBFS");
            } else {
                rep.check("sr-switch-48000-return", ok,
                          "sil=" + std::to_string(toDb(sil.peakL)) + "/" + std::to_string(toDb(sil.peakR)) + " dBFS");
            }
        }
        p->releaseResources();
    }

    // 8. rev-shimmer-dark-bypass (44.1, 48, 96 kHz)
    for (double tsr : {44100.0, 48000.0, 96000.0}) {
        // 13-fx-tails: an old rig (no fxTailLaw) cuts the tail, a new one lets it ring
        auto runRevBypass = [&](const char* id, double backSec, bool old = true) {
            auto p = makeProc(tsr, 512);
            if (old) {
                juce::MemoryBlock state;
                p->getStateInformation(state);
                auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
                xml->removeAttribute("fxTailLaw");
                juce::AudioProcessor::copyXmlToBinary(*xml, state);
                p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
            }
            setAllOff(*p);
            setParam(*p, kPostFxSecOn, 1.0f);
            setParam(*p, kRevOn, 1.0f);
            setParam(*p, kRevDecay, 8.0f);
            setParam(*p, kRevMix, 60.0f);
            setParam(*p, kRevShimmer, 50.0f);
            setParam(*p, kRevDark, 1.0f);
            Rendered r;
            appendSamples(*p, r, static_cast<int>(1.1 * tsr), 512, tsr, static_cast<int>(1.0 * tsr));
            const auto ctl = measureRange(r, static_cast<int>(1.05 * tsr), static_cast<int>(1.10 * tsr));
            if (id != nullptr) setParam(*p, id, 0.0f);
            appendSamples(*p, r, static_cast<int>((backSec - 1.1) * tsr), 64, tsr);
            if (id != nullptr) setParam(*p, id, 1.0f);
            appendSamples(*p, r, static_cast<int>(0.7 * tsr), 512, tsr);
            const auto tail = measureRange(r, static_cast<int>(backSec * tsr), static_cast<int>((backSec + 0.7) * tsr));
            p->releaseResources();
            return std::pair<Stats, Stats>{ctl, tail};
        };
        auto [cSec, tSec] = runRevBypass(kPostFxSecOn, 2.1);
        auto [cPed, tPed] = runRevBypass(kRevOn, 1.2);
        const bool ok = toDb(cSec.peakL) >= -55.0 && tSec.finite
                        && toDb(tSec.peakL) < kFloorDb && toDb(tSec.peakR) < kFloorDb
                        && toDb(cPed.peakL) >= -55.0 && tPed.finite
                        && toDb(tPed.peakL) < kFloorDb && toDb(tPed.peakR) < kFloorDb;
        rep.check("rev-shimmer-dark-bypass-" + std::to_string(static_cast<int>(tsr)), ok,
                  "sec=" + std::to_string(toDb(tSec.peakL)) + " ped=" + std::to_string(toDb(tPed.peakL)) + " dBFS");
        const auto rSec = runRevBypass(kPostFxSecOn, 2.1, false).second, rPed = runRevBypass(kRevOn, 1.2, false).second;
        const auto onSec = runRevBypass(nullptr, 2.1, false).second, onPed = runRevBypass(nullptr, 1.2, false).second; // never switched off
        rep.check("rev-shimmer-dark-rings-" + std::to_string(static_cast<int>(tsr)),
                  rSec.finite && rPed.finite && toDb(onSec.peakL) > kFloorDb + 10.0 && toDb(onPed.peakL) > kFloorDb + 10.0
                      && std::abs(rSec.peakL - onSec.peakL) < 1.0e-6f && std::abs(rPed.peakL - onPed.peakL) < 1.0e-6f,
                  "sec=" + std::to_string(toDb(rSec.peakL)) + " ped=" + std::to_string(toDb(rPed.peakL)) + " dBFS");
    }

    // 8b. mid-ramp bounce on revOn (4 ms gap)
    {
        auto p = makeProc(SR, 64);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kRevOn, 1.0f);
        setParam(*p, kRevDecay, 8.0f);
        setParam(*p, kRevMix, 60.0f);
        setParam(*p, kRevShimmer, 50.0f);
        setParam(*p, kRevDark, 1.0f);
        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.1 * SR), 64, SR, static_cast<int>(1.0 * SR));
        setParam(*p, kRevOn, 0.0f);
        appendSamples(*p, r, static_cast<int>(0.004 * SR), 64, SR);
        setParam(*p, kRevOn, 1.0f);
        appendSamples(*p, r, static_cast<int>(0.1 * SR), 64, SR);
        const auto s = measureRange(r, static_cast<int>(1.085 * SR), static_cast<int>(1.120 * SR));
        rep.check("rev-mid-ramp-bounce", s.finite && s.maxStep <= 0.05f,
                  "maxStep=" + std::to_string(s.maxStep) + " finite=" + std::to_string(s.finite));
        p->releaseResources();
    }

    // 9. bypass-click-dly & bypass-click-rev (110 Hz sine, -12 dBFS, block 64)
    auto checkClick = [&](const std::string& name, const char* toggleId, bool isDly) {
        auto p = makeProc(SR, 64);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        if (isDly) {
            setParam(*p, kDlyOn, 1.0f);
            setParam(*p, kDlyMix, 100.0f);
            setParam(*p, kDlyTime, 200.0f);
            setParam(*p, kDlyFb, 50.0f);
        } else {
            setParam(*p, kRevOn, 1.0f);
            setParam(*p, kRevMix, 100.0f);
            setParam(*p, kRevDecay, 6.0f);
            setParam(*p, kRevShimmer, 30.0f);
        }
        Rendered r;
        appendSamples(*p, r, static_cast<int>(1.0 * SR), 64, SR, -1, 0.0f, true, 110.0, 0.25f);
        setParam(*p, toggleId, 0.0f);
        appendSamples(*p, r, static_cast<int>(0.2 * SR), 64, SR, -1, 0.0f, true, 110.0, 0.25f);
        setParam(*p, toggleId, 1.0f);
        appendSamples(*p, r, static_cast<int>(0.2 * SR), 64, SR, -1, 0.0f, true, 110.0, 0.25f);
        const auto offEdge = measureRange(r, static_cast<int>(0.998 * SR), static_cast<int>(1.015 * SR));
        const auto onEdge = measureRange(r, static_cast<int>(1.198 * SR), static_cast<int>(1.215 * SR));
        const bool ok = offEdge.finite && onEdge.finite
                        && offEdge.maxStep <= kMaxClickDelta && onEdge.maxStep <= kMaxClickDelta;
        rep.check(name, ok,
                  "offMaxStep=" + std::to_string(offEdge.maxStep)
                  + " onMaxStep=" + std::to_string(onEdge.maxStep));
        p->releaseResources();
    };
    checkClick("bypass-click-dly-ped", kDlyOn, true);
    checkClick("bypass-click-dly-sec", kPostFxSecOn, true);
    checkClick("bypass-click-rev-ped", kRevOn, false);
    checkClick("bypass-click-rev-sec", kPostFxSecOn, false);

    // 10. variable-blocks ({1,13,37,64,127,333,512} vs fixed 512)
    {
        auto runVar = [&](bool variable) {
            auto p = makeProc(SR, 512);
            setAllOff(*p);
            setParam(*p, kPostFxSecOn, 1.0f);
            setParam(*p, kDlyOn, 1.0f);
            setParam(*p, kDlyTime, 300.0f);
            setParam(*p, kDlyFb, 50.0f);
            setParam(*p, kDlyMix, 50.0f);
            setParam(*p, kRevOn, 1.0f);
            setParam(*p, kRevDecay, 6.0f);
            setParam(*p, kRevMix, 40.0f);
            setParam(*p, kRevShimmer, 30.0f);
            Rendered r;
            const int sizes[] = {1, 13, 37, 64, 127, 333, 512};
            const int total = static_cast<int>(1.5 * SR);
            int pos = 0, idx = 0;
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            while (pos < total) {
                const int n = std::min(variable ? sizes[idx % 7] : 512, total - pos);
                buf.clear();
                if (pos == 0) {
                    buf.setSample(0, 0, 1.0f);
                    buf.setSample(1, 0, 1.0f);
                }
                juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, n);
                runBlock(*p, view, midi);
                const float* pL = view.getReadPointer(0);
                const float* pR = view.getReadPointer(1);
                r.L.insert(r.L.end(), pL, pL + n);
                r.R.insert(r.R.end(), pR, pR + n);
                pos += n;
                ++idx;
            }
            p->releaseResources();
            return r;
        };
        const auto rf = runVar(false);
        const auto rv = runVar(true);
        const float d = maxDiff(rf, rv);
        rep.check("variable-blocks", d <= 1e-5f, "maxDiff=" + std::to_string(d) + " FS");
    }

    // Independent Shimmer: restore clears the tail and missing legacy parameters
    // use their defaults even after a live Shimmer instance has been excited.
    {
        auto p = makeProc(SR, BS);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        juce::MemoryBlock oldState;
        p->getStateInformation(oldState);
        auto oldXml = juce::AudioProcessor::getXmlFromBinary(oldState.getData(), static_cast<int>(oldState.getSize()));
        for (int i = oldXml->getNumChildElements() - 1; i >= 0; --i) {
            auto* child = oldXml->getChildElement(i);
            if (child->getStringAttribute("id").startsWith("shimmer"))
                oldXml->removeChildElement(child, true);
        }
        juce::AudioProcessor::copyXmlToBinary(*oldXml, oldState);
        setParam(*p, kShimmerOn, 1.0f);
        setParam(*p, kShimmerMix, 100.0f);
        setParam(*p, kShimmerPitch, 5.0f);
        setParam(*p, kShimmerDecay, 15.0f);
        setParam(*p, kShimmerDuck, 0.0f);
        juce::MemoryBlock currentState;
        p->getStateInformation(currentState);
        Rendered r;
        appendSamples(*p, r, static_cast<int>(0.6 * SR), BS, SR, 0);
        const auto excited = measureRange(r, 0, static_cast<int>(0.6 * SR));
        p->setStateInformation(currentState.getData(), static_cast<int>(currentState.getSize()));
        appendSamples(*p, r, static_cast<int>(0.6 * SR), BS, SR);
        const auto reset = measureRange(r, static_cast<int>(0.6 * SR), static_cast<int>(1.2 * SR));
        const bool restored = p->getAPVTS().getRawParameterValue(kShimmerPitch)->load() == 5.0f;
        p->setStateInformation(oldState.getData(), static_cast<int>(oldState.getSize()));
        const bool legacyOff = p->getAPVTS().getRawParameterValue(kShimmerOn)->load() == 0.0f
            && p->getAPVTS().getRawParameterValue(kShimmerPitch)->load() == 4.0f;
        rep.check("independent-shimmer-restore", excited.peakL > 0.001f && reset.finite
                    && toDb(reset.peakL) < kFloorDb && toDb(reset.peakR) < kFloorDb && restored && legacyOff,
                  "excited=" + std::to_string(toDb(excited.peakL)) + " reset=" + std::to_string(toDb(reset.peakL))
                  + " restored=" + std::to_string(restored) + " legacyOff=" + std::to_string(legacyOff));
        p->releaseResources();
    }

    // Freeze parameter restore, reset, host tail policy, and missing-parameter migration.
    {
        auto p = makeProc(SR, BS);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kShimmerOn, 1.0f);
        setParam(*p, kShimmerMix, 100.0f);
        setParam(*p, kShimmerDuck, 0.0f);
        juce::MemoryBlock oldState;
        p->getStateInformation(oldState);
        auto xml = juce::AudioProcessor::getXmlFromBinary(oldState.getData(), static_cast<int>(oldState.getSize()));
        for (auto* child : xml->getChildIterator()) {
            if (child->getStringAttribute("id") == kShimmerFreeze) {
                xml->removeChildElement(child, true);
                break;
            }
        }
        juce::AudioProcessor::copyXmlToBinary(*xml, oldState);
        Rendered audio;
        appendSamples(*p, audio, static_cast<int>(SR), BS, SR, -1, 1.0f, true, 55.0);
        setParam(*p, kShimmerFreeze, 1.0f);
        const bool infiniteTail = std::isinf(p->getTailLengthSeconds());
        juce::MemoryBlock holdState;
        p->getStateInformation(holdState);
        appendSamples(*p, audio, static_cast<int>(SR), BS, SR);
        const auto held = measureRange(audio, static_cast<int>(SR), static_cast<int>(2 * SR));
        setParam(*p, kShimmerOn, 0.0f);
        const bool bypassTail = p->getTailLengthSeconds() == 30.0;
        p->setStateInformation(holdState.getData(), static_cast<int>(holdState.getSize()));
        const bool restored = std::isinf(p->getTailLengthSeconds());
        appendSamples(*p, audio, static_cast<int>(SR), BS, SR); // a pause: nothing of the held sound may come back
        const auto reset = measureRange(audio, static_cast<int>(2 * SR), static_cast<int>(3 * SR));
        appendSamples(*p, audio, static_cast<int>(2 * SR), BS, SR, -1, 1.0f, true, 55.0); // 14-shimmer-freeze: FREEZE takes the next note
        const auto next = measureRange(audio, static_cast<int>(4 * SR), static_cast<int>(5 * SR));
        p->setStateInformation(oldState.getData(), static_cast<int>(oldState.getSize()));
        const bool oldOff = p->getAPVTS().getRawParameterValue(kShimmerFreeze)->load() == 0.0f
            && p->getTailLengthSeconds() == 30.0;
        rep.check("freeze-state-tail", infiniteTail && bypassTail && restored && oldOff
                    && held.peakL > 0.001f && reset.finite && toDb(reset.peakL) < kFloorDb
                    && toDb(reset.peakR) < kFloorDb && next.finite && next.peakL > 0.001f,
                  "held=" + std::to_string(toDb(held.peakL)) + " reset=" + std::to_string(toDb(reset.peakL))
                  + " infinite=" + std::to_string(infiniteTail) + " bypass=" + std::to_string(bypassTail)
                  + " restored=" + std::to_string(restored) + " oldOff=" + std::to_string(oldOff));
        p->releaseResources();
    }

    // Damping moved during a hold must act on the tail: the level correction of
    // Freeze must not give back what the output low-pass removed.
    {
        double drop[2] = {};
        for (int freeze = 0; freeze < 2; ++freeze) {
            auto p = makeProc(SR, BS);
            setAllOff(*p);
            setParam(*p, kPostFxSecOn, 1.0f);
            setParam(*p, kShimmerOn, 1.0f);
            setParam(*p, kShimmerMix, 100.0f);
            setParam(*p, kShimmerDuck, 0.0f);
            setParam(*p, kShimmerDecay, 15.0f);
            setParam(*p, kShimmerDamping, 14000.0f);
            Rendered audio;
            appendSamples(*p, audio, static_cast<int>(SR), BS, SR, -1, 1.0f, true, 880.0);
            setParam(*p, kShimmerFreeze, static_cast<float>(freeze));
            appendSamples(*p, audio, static_cast<int>(2 * SR), BS, SR);
            setParam(*p, kShimmerDamping, 200.0f);
            appendSamples(*p, audio, static_cast<int>(2 * SR), BS, SR);
            auto rmsDb = [&audio](int start, int end) {
                double sum = 0.0;
                for (int i = start; i < end; ++i)
                    sum += static_cast<double>(audio.L[static_cast<size_t>(i)]) * audio.L[static_cast<size_t>(i)];
                return 10.0 * std::log10(sum / (end - start) + 1.0e-24);
            };
            drop[freeze] = rmsDb(static_cast<int>(2 * SR), static_cast<int>(3 * SR))
                         - rmsDb(static_cast<int>(4 * SR), static_cast<int>(5 * SR));
            p->releaseResources();
        }
        // The live tail also decays between the windows, so it only bounds the held one from above.
        // 24 dB separates the measured 26.0 from 22.0 with the correction placed after the filters.
        rep.check("freeze-damping-audible", drop[1] > 24.0 && drop[1] <= drop[0] + 1.0,
                  "heldDrop=" + std::to_string(drop[1]) + " liveDrop=" + std::to_string(drop[0]));
    }

    // In-process callback timing diagnostic at 48 kHz / 64 samples.
    // Freeze runs for ten minutes of audio, after filling the network.
    for (int mode = 0; mode < 4; ++mode) {
        constexpr int block = 64;
        auto p = makeProc(SR, block);
        setAllOff(*p);
        setParam(*p, kPostFxSecOn, 1.0f);
        setParam(*p, kShimmerOn, mode > 0 ? 1.0f : 0.0f);
        setParam(*p, kShimmerPitch, 5.0f);
        setParam(*p, kShimmerDecay, 15.0f);
        setParam(*p, kRevOn, mode == 2 ? 1.0f : 0.0f);
        if (mode == 3) {
            setParam(*p, kShimmerMix, 100.0f);
            setParam(*p, kShimmerDuck, 0.0f);
        }
        setParam(*p, kRevMode, 2.0f);
        juce::AudioBuffer<float> buffer(2, block);
        juce::MidiBuffer midi;
        std::vector<double> times;
        const int blocks = mode == 3 ? 450000 : 2250;
        times.reserve(static_cast<size_t>(blocks));
        for (int i = 0; i < blocks; ++i) {
            if (mode == 3 && i == 750)
                setParam(*p, kShimmerFreeze, 1.0f);
            for (int n = 0; n < block; ++n) {
                const float v = 0.2f * std::sin(6.283185307f * 55.0f * static_cast<float>(i * block + n) / static_cast<float>(SR));
                buffer.setSample(0, n, v);
                buffer.setSample(1, n, v);
            }
            const auto start = std::chrono::steady_clock::now();
            runBlock(*p, buffer, midi);
            const auto end = std::chrono::steady_clock::now();
            times.push_back(std::chrono::duration<double, std::micro>(end - start).count());
        }
        std::sort(times.begin(), times.end());
        const double p99 = times[static_cast<size_t>(blocks * 0.99)];
        const auto overBudget = std::count_if(times.begin(), times.end(), [](double micros) {
            return micros > 1e6 * block / SR;
        });
        rep.check("shimmer-callback-mode-" + std::to_string(mode), p99 < 0.7 * 1e6 * block / SR,
                  "p50=" + std::to_string(times[times.size() / 2])
                  + " p95=" + std::to_string(times[static_cast<size_t>(blocks * 0.95)])
                  + " p99=" + std::to_string(p99) + " max=" + std::to_string(times.back())
                  + " us blocks=" + std::to_string(blocks) + " overBudget=" + std::to_string(overBudget));
        p->releaseResources();
    }

    // 11. Global allocation check
    const long long allocs = allocprobe::count.load();
    rep.check("alloc-check-zero", allocs == 0, "new_calls=" + std::to_string(allocs));

    std::cout << "SUMMARY\tpassed=" << rep.passed << "\tfailed=" << rep.failed << "\n";
    return rep.failed == 0 ? 0 : 1;
}
