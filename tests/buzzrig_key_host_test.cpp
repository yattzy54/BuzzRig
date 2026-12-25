// buzzrig_key_host_test — Studio Gate / External Key integration in BuzzRigProcessor (08-key-host).
//
// Offline, full processor, no GUI/host. Checks: bus layout negotiation; Legacy path untouched (Key never leaks,
// kgOn=0 is bit-exact with and without an enabled Key bus); the gate gain follows the reported PDC for several
// delay configurations (live, WOW+OCT, HQ); connected silence vs missing bus; mono/stereo/swapped/inverted Key;
// bus drop and re-attach; mono Main sharing a channel index with the Key; automation; state round trip and
// old-state defaults; allocation-free processBlock; mutation (an unaligned gain must fail the alignment check).
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/KeyGate.h"
#include "buzzrig/KeyStatus.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iomanip>
#include <iostream>
#include <memory>
#include <new>
#include <random>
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

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;
using CS = juce::AudioChannelSet;

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

double kSr = 48000.0;   // overridden by argv[1] (44100 / 48000 / 96000)
constexpr int kBlock = 512;

void setParam(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    if (prm == nullptr) { std::cout << "FAIL  missing parameter " << id << "\n"; ++g_fail; return; }
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

void allOff(BuzzRigProcessor& p) {
    const char* ids[] = {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn,
                         P::kWowOn, P::kOctOn, P::kOdOn, P::kDrtOn, P::kPhsrOn, P::kChrOn, P::kDlyOn, P::kRevOn,
                         P::kDoublerOn, P::kTunerMute};
    for (const char* id : ids) setParam(p, id, 0.0f);
    setParam(p, P::kChug, 0.0f);
    setParam(p, P::kTranspose, 0.0f);
    setParam(p, P::kGateThresh, -96.0f);   // Legacy gate off (<= -95.5)
}

// Host-like layout: Main in/out + optional Key. keyCh 0 = Key bus disabled.
bool configure(BuzzRigProcessor& p, int mainIn, int mainOut, int keyCh) {
    auto layout = p.getBusesLayout();
    layout.inputBuses.getReference(0) = mainIn == 1 ? CS::mono() : CS::stereo();
    layout.outputBuses.getReference(0) = mainOut == 1 ? CS::mono() : CS::stereo();
    layout.inputBuses.getReference(1) = keyCh == 0 ? CS::disabled() : keyCh == 1 ? CS::mono() : CS::stereo();
    if (!p.setBusesLayout(layout)) return false;
    p.setRateAndBufferSizeDetails(kSr, kBlock);   // as the plugin wrappers do (setPlayConfigDetails would rebuild the layout)
    p.setNonRealtime(true);
    p.prepareToPlay(kSr, kBlock);
    p.performHousekeeping();
    return true;
}

struct Signals {
    std::vector<float> mainL, mainR, keyL, keyR;
};

// Renders `n` samples through processBlock in blocks of `block` (variable via `sizes` when non-empty).
// Host buffer layout is the one JUCE hands to plugins: Main input channels first, then Key; outputs reuse from 0.
struct Rendered { std::vector<float> l, r; bool finite = true; };

Rendered render(BuzzRigProcessor& p, const Signals& s, int mainIn, int keyCh, int block = kBlock,
                const std::function<void(int)>& perBlock = {}, bool alloc = false, long long* allocBlocks = nullptr) {
    const int n = static_cast<int>(s.mainL.size());
    const int mainOut = p.getMainBusNumOutputChannels();
    const int hostCh = std::max(mainIn + keyCh, mainOut);
    juce::AudioBuffer<float> host(hostCh, block);
    juce::MidiBuffer midi;
    Rendered out;
    out.l.assign(static_cast<std::size_t>(n), 0.0f);
    out.r.assign(static_cast<std::size_t>(n), 0.0f);
    for (int pos = 0, b = 0; pos < n; pos += block, ++b) {
        const int len = std::min(block, n - pos);
        host.clear();
        for (int i = 0; i < len; ++i) {
            host.setSample(0, i, s.mainL[static_cast<std::size_t>(pos + i)]);
            if (mainIn == 2) host.setSample(1, i, s.mainR[static_cast<std::size_t>(pos + i)]);
            for (int c = 0; c < keyCh; ++c)
                host.setSample(mainIn + c, i, (c == 0 ? s.keyL : s.keyR)[static_cast<std::size_t>(pos + i)]);
        }
        juce::AudioBuffer<float> view(host.getArrayOfWritePointers(), hostCh, len);
        if (perBlock) perBlock(b);
        const auto before = allocprobe::count.load();
        allocprobe::armed = alloc;
        p.processBlock(view, midi);
        allocprobe::armed = false;
        if (allocBlocks && allocprobe::count.load() != before) ++*allocBlocks;
        for (int i = 0; i < len; ++i) {
            const float l = view.getSample(0, i);
            const float r = mainOut > 1 ? view.getSample(1, i) : l;
            out.l[static_cast<std::size_t>(pos + i)] = l;
            out.r[static_cast<std::size_t>(pos + i)] = r;
            if (!std::isfinite(l) || !std::isfinite(r)) out.finite = false;
        }
    }
    return out;
}

constexpr double kTwoPi = 6.283185307179586;

Signals makeSignals(int n, bool keyBursts, bool mainBursts, unsigned seed = 1) {
    Signals s;
    s.mainL.resize(static_cast<std::size_t>(n)); s.mainR = s.mainL; s.keyL = s.mainL; s.keyR = s.mainL;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> nz(-1.0f, 1.0f);
    auto burst = [&](int i) {   // 5 ms @0.10 s, 20 ms @0.30 s, 100 ms @0.50 s, 12 ms @0.75 s
        const double t = i / kSr;
        return (t >= 0.10 && t < 0.105) || (t >= 0.30 && t < 0.32) || (t >= 0.50 && t < 0.60) || (t >= 0.75 && t < 0.762);
    };
    for (int i = 0; i < n; ++i) {
        const float tone = static_cast<float>(0.1 * std::sin(kTwoPi * 1000.0 * i / kSr));
        const float body = static_cast<float>(0.08 * std::sin(kTwoPi * 220.0 * i / kSr)) + 0.004f * nz(rng);
        s.mainL[static_cast<std::size_t>(i)] = mainBursts ? (burst(i) ? tone : 0.0f) + 0.0005f * nz(rng) : body;
        s.mainR[static_cast<std::size_t>(i)] = s.mainL[static_cast<std::size_t>(i)];
        const float k = keyBursts ? (burst(i) ? tone : 0.0f) : 0.0f;
        s.keyL[static_cast<std::size_t>(i)] = k;
        s.keyR[static_cast<std::size_t>(i)] = k;
    }
    return s;
}

double rmsDb(const std::vector<float>& v, int a, int b) {
    double acc = 0;
    for (int i = a; i < b; ++i) acc += static_cast<double>(v[static_cast<std::size_t>(i)]) * v[static_cast<std::size_t>(i)];
    return 10.0 * std::log10(std::max(1e-30, acc / std::max(1, b - a)));
}

buzzrig::KeyGate::Parameters gateParams(BuzzRigProcessor& p) {
    auto raw = [&](const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); };
    buzzrig::KeyGate::Parameters kp;
    kp.thresholdDb = raw(P::kKgThresh); kp.releaseMs = raw(P::kKgRelease); kp.holdMs = raw(P::kKgHold);
    kp.rangeDb = raw(P::kKgRange); kp.hpfHz = raw(P::kKgHpf); kp.bypass = raw(P::kKgBypass) > 0.5f;
    kp.expander = raw(P::kKgMode) > 0.5f;
    return kp;
}

std::vector<float> referenceGain(const buzzrig::KeyGate::Parameters& kp, const std::vector<float>& l, const std::vector<float>& r) {
    buzzrig::KeyGate g; g.prepare(kSr); g.setParameters(kp);
    std::vector<float> out(l.size());
    for (std::size_t i = 0; i < l.size(); ++i) out[i] = g.detect(l[i], r[i]);
    return out;
}

// y_on(t) must equal y_off(t) * g_ref(t - shift): the gate only multiplies the post-Amp signal, so the error is
// exact to float precision when aligned. Also reports the swing of the reference gain over the compared span.
struct GainFit { double maxErr = 0; double minGain = 1, maxGain = 0; };
GainFit fitGain(const Rendered& on, const Rendered& off, const std::vector<float>& gref, int shift) {
    GainFit f;
    for (std::size_t i = static_cast<std::size_t>(std::max(shift, 0)); i < on.l.size(); ++i) {
        const double g = gref[i - static_cast<std::size_t>(shift)];
        f.maxErr = std::max(f.maxErr, std::abs(static_cast<double>(on.l[i]) - static_cast<double>(off.l[i]) * g));
        f.minGain = std::min(f.minGain, g); f.maxGain = std::max(f.maxGain, g);
    }
    return f;
}

std::unique_ptr<BuzzRigProcessor> makeProc() {
    auto p = std::make_unique<BuzzRigProcessor>();
    allOff(*p);
    return p;
}

std::unique_ptr<BuzzRigProcessor> makeKeyProc() {   // Studio Gate listening to the Key bus (explicit, not the default)
    auto p = makeProc();
    setParam(*p, P::kKgOn, 1.0f);
    setParam(*p, P::kKgDetector, 1.0f);
    return p;
}

void testLayouts() {
    std::cout << "-- bus layouts\n";
    BuzzRigProcessor p;
    struct Case { int mi, mo, k; bool ok; };
    const Case cases[] = {{2,2,0,true},{2,2,1,true},{2,2,2,true},{1,1,0,true},{1,1,1,true},{1,1,2,true},
                          {1,2,0,true},{1,2,2,true},{2,1,0,false},{2,1,2,false}};
    for (const auto& c : cases) {
        auto layout = p.getBusesLayout();
        layout.inputBuses.getReference(0) = c.mi == 1 ? CS::mono() : CS::stereo();
        layout.outputBuses.getReference(0) = c.mo == 1 ? CS::mono() : CS::stereo();
        layout.inputBuses.getReference(1) = c.k == 0 ? CS::disabled() : c.k == 1 ? CS::mono() : CS::stereo();
        check(p.checkBusesLayoutSupported(layout) == c.ok,
              "layout main " + std::to_string(c.mi) + "->" + std::to_string(c.mo) + " key " + std::to_string(c.k));
    }
    auto bad = p.getBusesLayout();
    bad.inputBuses.getReference(1) = CS::create5point1();
    check(!p.checkBusesLayoutSupported(bad), "layout rejects a 5.1 Key bus");
    check(!p.getBus(true, 1)->isEnabled(), "Key bus is disabled by default (Standalone / old hosts)");
}

void testLegacyUntouched() {
    std::cout << "-- Legacy path untouched\n";
    const auto sig = makeSignals(48000, true, false);
    for (int mainCh : {2, 1}) {
        auto a = makeProc(); setParam(*a, P::kGateThresh, -42.0f);
        auto b = makeProc(); setParam(*b, P::kGateThresh, -42.0f);
        const bool ok = configure(*a, mainCh, 2, 0) && configure(*b, mainCh, 2, 2);
        check(ok, "configure main " + std::to_string(mainCh) + " without / with Key bus");
        const auto ra = render(*a, sig, mainCh, 0);
        const auto rb = render(*b, sig, mainCh, 2);
        check(ra.l == rb.l && ra.r == rb.r, "kgOn=0: output identical with and without an enabled loud Key bus (main " + std::to_string(mainCh) + ")");
        check(a->getLatencySamples() == b->getLatencySamples(), "kgOn=0: PDC unchanged by the Key bus");
    }
}

void testAlignment(const char* name, const std::function<void(BuzzRigProcessor&)>& setup, bool keyDriven, double maxMinGain = 0.01) {
    const auto sig = makeSignals(48000, keyDriven, !keyDriven);
    auto off = makeProc(); setup(*off);
    auto on = makeProc(); setup(*on);
    setParam(*on, P::kKgOn, 1.0f);
    setParam(*on, P::kKgDetector, keyDriven ? 1.0f : 0.0f);
    configure(*off, 2, 2, 2); configure(*on, 2, 2, 2);
    const int lat = on->getLatencySamples();
    const auto roff = render(*off, sig, 2, 2);
    const auto ron = render(*on, sig, 2, 2);
    const auto gref = referenceGain(gateParams(*on), keyDriven ? sig.keyL : sig.mainL, keyDriven ? sig.keyR : sig.mainR);
    const auto good = fitGain(ron, roff, gref, lat);
    const auto bad = fitGain(ron, roff, gref, 0);
    const bool swings = good.minGain < maxMinGain && good.maxGain > 0.99;
    check(good.maxErr < 1e-6 && swings && ron.finite,
          std::string(name) + ": gain follows PDC (" + std::to_string(lat) + " smp)",
          "max abs err " + std::to_string(good.maxErr) + ", gain " + std::to_string(good.minGain) + ".." + std::to_string(good.maxGain));
    check(bad.maxErr > 1e-3, std::string(name) + ": mutation (gain without PDC delay) fails the same check",
          "max err " + std::to_string(bad.maxErr));
}

void testSilenceAndFallback() {
    std::cout << "-- connected silence / missing bus / bus drop\n";
    const int n = 48000;
    auto sig = makeSignals(n, false, false);   // steady Main, silent Key
    {
        auto p = makeKeyProc(); configure(*p, 2, 2, 2);
        const auto r = render(*p, sig, 2, 2);
        const double inDb = rmsDb(sig.mainL, 24000, 48000), outDb = rmsDb(r.l, 24000, 48000);
        check(outDb - inDb < -59.0 && outDb - inDb > -61.0, "connected silent Key keeps Main closed (Range -60 dB)",
              "delta " + std::to_string(outDb - inDb) + " dB");
        check(p->isKeyDetectorExternal(), "telemetry: detector reports External Key");
    }
    {
        auto p = makeKeyProc(); configure(*p, 2, 2, 0);   // Key-Input selected, no Key bus (Standalone / VST3 unrouted)
        const auto r = render(*p, sig, 2, 0);
        const double d = rmsDb(r.l, 24000, 48000) - rmsDb(sig.mainL, 24000, 48000);
        check(std::abs(d) < 0.1, "Key-Input without a Key bus: Main DI drives the detector, steady Main passes", "delta " + std::to_string(d) + " dB");
        check(!p->isKeyDetectorExternal(), "telemetry: detector reports DI fallback");
    }
    {
        auto p = makeProc(); setParam(*p, P::kKgOn, 1.0f); configure(*p, 2, 2, 2);   // default detector (Internal)
        const auto r = render(*p, sig, 2, 2);
        const double d = rmsDb(r.l, 24000, 48000) - rmsDb(sig.mainL, 24000, 48000);
        check(std::abs(d) < 0.1 && !p->isKeyDetectorExternal(), "default detector (Internal) ignores a connected silent Key (AU unrouted sidechain stays harmless)", "delta " + std::to_string(d) + " dB");
    }
    {
        // Key bus present then removed (host reconfiguration -> new prepareToPlay), then attached again.
        auto p = makeKeyProc();
        configure(*p, 2, 2, 2);
        auto r = render(*p, sig, 2, 2);
        const double closed = rmsDb(r.l, 24000, 48000);
        configure(*p, 2, 2, 0);
        r = render(*p, sig, 2, 0);
        const double open = rmsDb(r.l, 24000, 48000);
        configure(*p, 2, 2, 2);
        r = render(*p, sig, 2, 2);
        const double closedAgain = rmsDb(r.l, 24000, 48000);
        check(r.finite && closed < open - 50.0 && closedAgain < open - 50.0,
              "Key bus drop and re-attach: DI fallback, then silent Key closes again",
              "closed " + std::to_string(closed) + " / open " + std::to_string(open) + " / again " + std::to_string(closedAgain));
    }
}

void testKeyShapes() {
    std::cout << "-- Key channel shapes\n";
    const int n = 48000;
    auto sig = makeSignals(n, true, false);
    auto run = [&](int keyCh, const Signals& s) {
        auto p = makeKeyProc(); configure(*p, 2, 2, keyCh);
        return render(*p, s, 2, keyCh);
    };
    const auto stereo = run(2, sig);
    auto monoSig = sig;
    const auto mono = run(1, monoSig);
    check(stereo.l == mono.l, "mono Key == stereo Key with identical channels (bit-exact)");
    auto swapped = sig; swapped.keyL = sig.keyR; swapped.keyR = sig.keyL;
    auto asym = sig; for (auto& v : asym.keyR) v *= 0.5f;                       // unequal channels
    auto asymSwap = asym; asymSwap.keyL = asym.keyR; asymSwap.keyR = asym.keyL;
    check(run(2, asym).l == run(2, asymSwap).l, "swapping Key channels does not change the result");
    auto inv = sig; for (auto& v : inv.keyR) v = -v;
    check(run(2, inv).l == stereo.l, "opposite-polarity Key channels do not cancel");
    auto oneSided = sig; std::fill(oneSided.keyR.begin(), oneSided.keyR.end(), 0.0f);
    check(run(2, oneSided).l == stereo.l, "Key present only on one channel still opens (max-abs link)");
}

void testMonoMainSharesChannel() {
    std::cout << "-- mono Main + Key (host buffer index 1 shared by Key input and Main output)\n";
    const int n = 48000;
    auto sig = makeSignals(n, true, false);
    auto p = makeKeyProc(); configure(*p, 1, 2, 2);
    const auto r = render(*p, sig, 1, 2);
    check(r.l == r.r, "mono Main duplicates to both outputs; Key audio never reaches the output");
    auto q = makeKeyProc(); configure(*q, 1, 2, 2);
    auto sig2 = sig; for (auto& v : sig2.keyL) v *= 3.0f;
    // A different Key must change only the gain (open/closed pattern), never add Key signal to Main:
    const auto r2 = render(*q, sig2, 1, 2);
    // The Main path delays by the PDC and the gate only attenuates: |out(t)| <= |main(t - PDC)| at every sample.
    const auto lat = static_cast<std::size_t>(q->getLatencySamples());
    double excess = 0;
    for (std::size_t i = lat; i < r.l.size(); ++i)
        excess = std::max(excess, static_cast<double>(std::abs(r2.l[i])) - std::abs(sig.mainL[i - lat]) * 1.0001);
    check(excess < 1e-6, "output never exceeds the delayed Main level (no Key leakage)", "max excess " + std::to_string(excess));
}

void testAutomationAndToggle() {
    std::cout << "-- automation, toggling, block sizes\n";
    const int n = 96000;
    auto sig = makeSignals(n, true, false);
    {
        auto p = makeKeyProc(); configure(*p, 2, 2, 2);
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        auto r = render(*p, sig, 2, 2, 64, [&](int) {
            setParam(*p, P::kKgThresh, -80.0f + 80.0f * u(rng));
            setParam(*p, P::kKgRelease, 5.0f + 495.0f * u(rng));
            setParam(*p, P::kKgHold, 100.0f * u(rng));
            setParam(*p, P::kKgRange, -90.0f + 80.0f * u(rng));
            setParam(*p, P::kKgHpf, 20.0f + 380.0f * u(rng));
            setParam(*p, P::kKgBypass, u(rng) > 0.8f ? 1.0f : 0.0f);
            setParam(*p, P::kKgDetector, u(rng) > 0.5f ? 1.0f : 0.0f);
            setParam(*p, P::kKgMode, u(rng) > 0.5f ? 1.0f : 0.0f);
        });
        float peak = 0; for (float v : r.l) peak = std::max(peak, std::abs(v));
        check(r.finite && peak < 1.0f, "random per-block automation of every gate parameter: finite and bounded", "peak " + std::to_string(peak));
    }
    {
        auto p = makeProc(); configure(*p, 2, 2, 2);
        const auto r = render(*p, sig, 2, 2, 96, [&](int b) { setParam(*p, P::kKgOn, (b & 1) ? 1.0f : 0.0f); });
        float peak = 0; for (float v : r.l) peak = std::max(peak, std::abs(v));
        check(r.finite && peak < 1.0f, "kgOn toggled every block (Legacy <-> Studio): finite and bounded");
    }
    {
        // Studio Gate gain does not depend on how the host chops the stream.
        const std::vector<int> sizes = {1, 7, 64, 100, 511, 512, 1024, 4096};
        std::vector<Rendered> outs;
        for (int bs : sizes) {
            auto pp = makeKeyProc();
            auto& proc = *pp;
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference(1) = CS::stereo();
            proc.setBusesLayout(layout);
            proc.setRateAndBufferSizeDetails(kSr, std::max(bs, 64));
            proc.setNonRealtime(true);
            proc.prepareToPlay(kSr, std::max(bs, 64));
            proc.performHousekeeping();
            outs.push_back(render(proc, sig, 2, 2, bs));
        }
        bool same = true; std::string worst;
        for (std::size_t i = 1; i < outs.size(); ++i) {
            double e = 0;
            for (std::size_t k = 0; k < outs[0].l.size(); ++k) e = std::max(e, static_cast<double>(std::abs(outs[i].l[k] - outs[0].l[k])));
            if (e > 1e-6) { same = false; worst += " bs" + std::to_string(sizes[i]) + ":" + std::to_string(e); }
        }
        check(same, "output independent of block size (1..4096)", worst);
    }
}

void testBypassAndReset() {
    std::cout << "-- bypass, re-enable, reset\n";
    const int n = 96000;
    auto sig = makeSignals(n, false, false);                 // steady Main, silent Key -> gate closed
    {
        auto p = makeKeyProc(); configure(*p, 2, 2, 2);
        // bypass for blocks 40..119 (after the 15 ms ramp the gain is exactly unity), then back to gating
        const auto r = render(*p, sig, 2, 2, kBlock, [&](int b) { setParam(*p, P::kKgBypass, (b >= 40 && b < 120) ? 1.0f : 0.0f); });
        const int a0 = 40 * kBlock + 2 * 720, a1 = 120 * kBlock;                 // inside the bypassed span, ramp done
        const int c0 = n - 2 * kBlock;                                            // gating again at the end
        const double during = rmsDb(r.l, a0, std::min(a1, n)) - rmsDb(sig.mainL, a0, std::min(a1, n));
        const double before = rmsDb(r.l, 20 * kBlock, 38 * kBlock) - rmsDb(sig.mainL, 20 * kBlock, 38 * kBlock);
        const double after = rmsDb(r.l, c0, n) - rmsDb(sig.mainL, c0, n);
        check(std::abs(during) < 0.01 && before < -59.0 && after < -59.0 && r.finite,
              "Gate Bypass: unity while bypassed, gating restored after re-enable",
              "before " + std::to_string(before) + " / bypassed " + std::to_string(during) + " / after " + std::to_string(after) + " dB");
    }
    {
        auto p = makeKeyProc(); configure(*p, 2, 2, 2);
        const auto first = render(*p, sig, 2, 2);
        p->releaseResources(); p->prepareToPlay(kSr, kBlock); p->performHousekeeping();
        const auto second = render(*p, sig, 2, 2);
        check(first.l == second.l && first.r == second.r, "reset (releaseResources + prepareToPlay) reproduces the first render bit-exactly");
        auto q = makeKeyProc(); configure(*q, 2, 2, 2);
        const auto fresh = render(*q, sig, 2, 2);
        check(fresh.l == first.l, "fresh instance == first render (no hidden state)");
    }
}

void testAlloc() {
    std::cout << "-- real-time safety\n";
    const auto sig = makeSignals(96000, true, false);
    auto p = makeKeyProc(); configure(*p, 2, 2, 2);
    allocprobe::isRenderThread = true;
    long long blocks = 0;
    render(*p, sig, 2, 2, kBlock, {}, true, &blocks);
    allocprobe::isRenderThread = false;
    check(blocks == 0, "processBlock with Studio Gate + Key bus: 0 blocks with operator new", std::to_string(blocks));
}

// 08-gate-ui: editor telemetry (connected flag + accumulated Key peak) and the status classifier.
void testKeyTelemetry() {
    std::cout << "-- Key telemetry for the editor (08-gate-ui)\n";
    using buzzrig::KeyStatus;
    using buzzrig::classifyKeyStatus;
    const int n = 48000;
    const auto silent = makeSignals(n, false, false);
    const auto loud = makeSignals(n, true, false);   // Key bursts of 0.1 peak
    for (int keyCh : {1, 2}) {
        for (bool studio : {false, true}) {
            auto p = makeProc();
            setParam(*p, P::kKgOn, studio ? 1.0f : 0.0f);
            setParam(*p, P::kKgDetector, 1.0f);
            configure(*p, 2, 2, keyCh);
            const std::string tag = std::string(" (Key ") + (keyCh == 1 ? "mono" : "stereo") + ", kgOn=" + (studio ? "1" : "0") + ")";
            render(*p, silent, 2, keyCh);
            check(p->isKeyBusConnected() && p->takeKeyPeak() == 0.0f, "silent Key: connected, peak 0" + tag);
            render(*p, loud, 2, keyCh);
            const float peak = p->takeKeyPeak();
            check(peak > 0.09f && peak < 0.11f, "Key bursts: peak accumulated across the whole render (a 5 ms burst is not lost)" + tag,
                  "peak " + std::to_string(peak));
            check(p->takeKeyPeak() == 0.0f, "peak is consumed by the reader" + tag);
        }
    }
    {
        auto p = makeKeyProc(); configure(*p, 2, 2, 0);
        render(*p, loud, 2, 0);
        check(!p->isKeyBusConnected() && p->takeKeyPeak() == 0.0f, "no Key bus: not connected, no peak");
        configure(*p, 2, 2, 2); render(*p, loud, 2, 2);
        check(p->isKeyBusConnected(), "bus re-attached: connected again");
        configure(*p, 2, 2, 0); render(*p, loud, 2, 0);
        check(!p->isKeyBusConnected(), "bus dropped again: not connected");
    }
    // Classifier: every combination of (studio, detector, bus, signal).
    for (int m = 0; m < 16; ++m) {
        const bool studio = m & 1, det = m & 2, bus = m & 4, sig = m & 8;
        const auto got = classifyKeyStatus(studio, det, bus, sig ? 0.05f : 0.0f);
        const auto want = !studio ? KeyStatus::StudioOff : !det ? KeyStatus::DetectorInternal
                        : !bus ? KeyStatus::NoKeyBus : sig ? KeyStatus::KeyActive : KeyStatus::KeySilent;
        check(got == want, "classifyKeyStatus mask " + std::to_string(m));
    }
    check(classifyKeyStatus(true, true, true, 0.9e-4f) == KeyStatus::KeySilent
       && classifyKeyStatus(true, true, true, 1.1e-4f) == KeyStatus::KeyActive, "silence threshold -80 dBFS");
}

void testState() {
    std::cout << "-- state\n";
    auto a = makeProc();
    setParam(*a, P::kKgOn, 1.0f); setParam(*a, P::kKgThresh, -50.0f); setParam(*a, P::kKgRelease, 80.0f);
    setParam(*a, P::kKgHold, 30.0f); setParam(*a, P::kKgRange, -40.0f); setParam(*a, P::kKgHpf, 200.0f);
    setParam(*a, P::kKgDetector, 0.0f); setParam(*a, P::kKgBypass, 1.0f); setParam(*a, P::kKgMode, 1.0f);
    juce::MemoryBlock mb; a->getStateInformation(mb);
    auto b = makeProc(); b->setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
    bool same = true;
    for (const char* id : {P::kKgOn, P::kKgThresh, P::kKgRelease, P::kKgHold, P::kKgRange, P::kKgHpf, P::kKgDetector, P::kKgBypass, P::kKgMode})
        same &= std::abs(a->getAPVTS().getRawParameterValue(id)->load() - b->getAPVTS().getRawParameterValue(id)->load()) < 1e-4f;
    check(same, "save -> restore keeps all 9 gate parameters (incl. kgMode)");
    juce::MemoryBlock mb2; b->getStateInformation(mb2);
    check(mb.getSize() == mb2.getSize() && std::memcmp(mb.getData(), mb2.getData(), mb.getSize()) == 0, "re-save is byte-identical");

    // A session written before this change has no gate parameters at all: they must load as Legacy defaults.
    auto xml = juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize()));
    bool stripped = xml != nullptr;
    if (xml) {
        for (auto* child = xml->getFirstChildElement(); child != nullptr;) {
            auto* next = child->getNextElement();
            const auto id = child->getStringAttribute("id");
            if (id.startsWith("kg")) xml->removeChildElement(child, true);
            child = next;
        }
        juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*xml, old);
        auto c = makeProc(); setParam(*c, P::kKgOn, 1.0f);   // a live instance with the gate on, then load an old session
        c->setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        const bool legacy = c->getAPVTS().getRawParameterValue(P::kKgOn)->load() < 0.5f
                         && std::abs(c->getAPVTS().getRawParameterValue(P::kKgThresh)->load() + 50.0f) < 1e-4f;
        // parameters absent from the old state keep what the instance had (JUCE replaceState): the host creates a
        // fresh instance for a project load, whose defaults are the Legacy ones.
        auto d = makeProc();
        d->setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        const bool fresh = d->getAPVTS().getRawParameterValue(P::kKgOn)->load() < 0.5f
                        && std::abs(d->getAPVTS().getRawParameterValue(P::kKgDetector)->load() - 0.0f) < 1e-4f;
        check(fresh, "old session without gate parameters loads on a fresh instance with Legacy defaults (kgOn=0)");
        check(d->getAPVTS().getRawParameterValue(P::kKgMode)->load() < 0.5f, "old session loads in Gate mode (kgMode = 0)");
        (void)legacy;
    }
    check(stripped, "state XML parsed");
    auto fresh = std::make_unique<BuzzRigProcessor>();
    check(fresh->getAPVTS().getRawParameterValue(P::kKgOn)->load() < 0.5f, "new instance defaults to the Legacy gate");
    check(fresh->getAPVTS().getRawParameterValue(P::kKgMode)->load() < 0.5f, "new instance defaults to Gate mode (kgMode = 0)");
}

void testLatencyUnchanged() {
    std::cout << "-- PDC\n";
    auto a = makeProc(); configure(*a, 2, 2, 0);
    auto b = makeProc(); setParam(*b, P::kKgOn, 1.0f); configure(*b, 2, 2, 2);
    check(a->getLatencySamples() == b->getLatencySamples(), "Studio Gate adds no PDC", std::to_string(b->getLatencySamples()));
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1) kSr = std::atof(argv[1]);
    std::cout << "sample rate " << kSr << " Hz\n";
    testLayouts();
    testLegacyUntouched();
    std::cout << "-- gate gain follows the reported PDC\n";
    testAlignment("live", [](BuzzRigProcessor&) {}, true);
    testAlignment("live, DI detector (default)", [](BuzzRigProcessor&) {}, false);
    testAlignment("WOW+OCT in path", [](BuzzRigProcessor& p) {
        setParam(p, P::kSecPitchOn, 1.0f); setParam(p, P::kWowOn, 1.0f); setParam(p, P::kWowMix, 0.0f);
        setParam(p, P::kOctOn, 1.0f); setParam(p, P::kOctDry, 100.0f); setParam(p, P::kOct1, 0.0f); setParam(p, P::kOct2, 0.0f);
    }, true);
    testAlignment("HQ Transpose", [](BuzzRigProcessor& p) { setParam(p, P::kPitchHq, 1.0f); }, true);
    // 08-gate-expander: Expander mode through the same PDC alignment / mutation check.
    for (const float place : {0.0f, 1.0f}) // 20-multi-int, Mix 0: the gain follows the guitar at both places
        testAlignment(place > 0.5f ? "Multivoicer POST" : "Multivoicer PRE", [place](BuzzRigProcessor& p) {
            setParam(p, P::kMvBypass, 0.0f); setParam(p, P::kMvMix, 0.0f); setParam(p, P::kMvPosition, place); }, true);
    testAlignment("Expander, Key-Input", [](BuzzRigProcessor& p) { setParam(p, P::kKgMode, 1.0f); }, true);
    testAlignment("Expander, DI detector", [](BuzzRigProcessor& p) { setParam(p, P::kKgMode, 1.0f); }, false,
                125.0 / 1000.0);   // the 2:1 law only reaches ~-30 dB on the DI test signal (pauses are not silent): swing precondition -18 dB
    testAlignment("Expander + HQ Transpose", [](BuzzRigProcessor& p) { setParam(p, P::kKgMode, 1.0f); setParam(p, P::kPitchHq, 1.0f); }, true);
    testAlignment("Expander + WOW+OCT", [](BuzzRigProcessor& p) {
        setParam(p, P::kKgMode, 1.0f);
        setParam(p, P::kSecPitchOn, 1.0f); setParam(p, P::kWowOn, 1.0f); setParam(p, P::kWowMix, 0.0f);
        setParam(p, P::kOctOn, 1.0f); setParam(p, P::kOctDry, 100.0f); setParam(p, P::kOct1, 0.0f); setParam(p, P::kOct2, 0.0f);
    }, true);
    testSilenceAndFallback();
    testKeyShapes();
    testMonoMainSharesChannel();
    testAutomationAndToggle();
    testBypassAndReset();
    testKeyTelemetry();
    testAlloc();
    testState();
    testLatencyUnchanged();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
