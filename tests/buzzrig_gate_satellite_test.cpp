// buzzrig_gate_satellite_test — Gate / Key-Input satellite (v3 stage 08-gate-satellite). Offline, no host.
// Plugin shape and buses, parameters vs BuzzRig kg*, preset JSON, state, output equality with KeyGate.h and with
// BuzzRig's Studio Gate across block sizes, M3 scenarios through processBlock, Standalone path without a Key,
// bypass, allocations, editor. Exit 0 = all PASS.
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/GateSatelliteProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <random>
#include <string>
#include <vector>

namespace allocprobe {
thread_local bool armed = false;
std::atomic<long long> count{0};
} // namespace allocprobe
void* operator new(std::size_t n) {
    if (allocprobe::armed) ++allocprobe::count;
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using buzzrig::KeyGate;
using buzzrig::KeyStatus;
using Sat = buzzrig::satellite::GateSatelliteProcessor;
using CS = juce::AudioChannelSet;
namespace P = buzzrig::param;

int g_pass = 0, g_fail = 0;
void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
std::string num(double v) { char b[32]; std::snprintf(b, sizeof(b), "%.3f", v); return b; }

constexpr double kPi = 3.14159265358979323846;
double sr = 48000.0;

void set(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { check(false, std::string("missing parameter ") + id); return; }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
void set(Sat& s, const char* id, double v) { set(s.getValueTreeState(), id, v); }
float get(Sat& s, const char* id) { return s.getValueTreeState().getRawParameterValue(id)->load(); }

const char* kIds[] = {"threshold", "release", "hold", "range", "hpf_sc", "detector", "bypass", "mode"};
std::string snapshot(Sat& s) {
    std::string r;
    for (auto* id : kIds) r += std::string(id) + "=" + num(get(s, id)) + ";";
    return r;
}

bool configure(juce::AudioProcessor& p, int mainIn, int mainOut, int keyCh, int block = 512) {
    auto layout = p.getBusesLayout();
    layout.inputBuses.getReference(0) = mainIn == 1 ? CS::mono() : CS::stereo();
    layout.outputBuses.getReference(0) = mainOut == 1 ? CS::mono() : CS::stereo();
    layout.inputBuses.getReference(1) = keyCh == 0 ? CS::disabled() : keyCh == 1 ? CS::mono() : CS::stereo();
    if (!p.setBusesLayout(layout)) return false;
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);
    return true;
}

using Vec = std::vector<float>;
struct Signals { Vec mainL, mainR, keyL, keyR; };
struct Out { Vec l, r; };

Signals make(std::size_t n) { return {Vec(n, 0.0f), Vec(n, 0.0f), Vec(n, 0.0f), Vec(n, 0.0f)}; }

// Feeds processBlock with the host layout (Main inputs, then Key; outputs reuse from channel 0).
// block <= 0: pseudo-random block sizes 1..700.
Out render(juce::AudioProcessor& p, const Signals& s, int keyCh, int block = 512, long long* allocs = nullptr) {
    const int n = static_cast<int>(s.mainL.size());
    const int mainIn = p.getMainBusNumInputChannels(), mainOut = p.getMainBusNumOutputChannels();
    const int chans = std::max(mainIn + keyCh, mainOut);
    juce::AudioBuffer<float> host(chans, 8192);
    juce::MidiBuffer midi;
    std::mt19937 rng(7);
    Out out{Vec(static_cast<std::size_t>(n)), Vec(static_cast<std::size_t>(n))};
    for (int pos = 0; pos < n;) {
        const int len = std::min(block > 0 ? block : 1 + static_cast<int>(rng() % 700), n - pos);
        for (int c = 0; c < chans; ++c)
            juce::FloatVectorOperations::fill(host.getWritePointer(c), 0.123f, len); // garbage in unused channels
        for (int i = 0; i < len; ++i) {
            const auto k = static_cast<std::size_t>(pos + i);
            host.setSample(0, i, s.mainL[k]);
            if (mainIn == 2) host.setSample(1, i, s.mainR[k]);
            if (keyCh > 0) host.setSample(mainIn, i, s.keyL[k]);
            if (keyCh > 1) host.setSample(mainIn + 1, i, s.keyR[k]);
        }
        juce::AudioBuffer<float> view(host.getArrayOfWritePointers(), chans, len);
        allocprobe::armed = allocs != nullptr;
        p.processBlock(view, midi);
        allocprobe::armed = false;
        for (int i = 0; i < len; ++i) {
            const auto k = static_cast<std::size_t>(pos + i);
            out.l[k] = view.getSample(0, i);
            out.r[k] = view.getSample(mainOut > 1 ? 1 : 0, i);
        }
        pos += len;
    }
    if (allocs) *allocs = allocprobe::count.load();
    return out;
}

bool same(const Vec& a, const Vec& b) { return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0; }
double maxDiff(const Vec& a, const Vec& b, std::size_t from = 0) {
    double m = 0.0;
    for (std::size_t i = from; i < a.size(); ++i) m = std::max(m, static_cast<double>(std::abs(a[i] - b[i])));
    return m;
}

// BuzzRig vs satellite: the two builds of KeyGate are inlined into different translation units.
bool withinOneUlp(const Vec& a, const Vec& b) {
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i] && std::nextafter(a[i], b[i]) != b[i]) return false;
    return a.size() == b.size();
}
std::size_t ulpsApart(const Vec& a, const Vec& b) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.size(); ++i) n += a[i] != b[i] ? 1 : 0;
    return n;
}

// Reference: KeyGate driven directly, the way the satellite must drive it.
Out reference(Sat& s, const Signals& in, int mainIn, int keyCh) {
    KeyGate g;
    KeyGate::Parameters p;
    p.thresholdDb = get(s, "threshold"); p.releaseMs = get(s, "release"); p.holdMs = get(s, "hold");
    p.rangeDb = get(s, "range"); p.hpfHz = get(s, "hpf_sc");
    p.bypass = get(s, "bypass") >= 0.5f; p.expander = get(s, "mode") >= 0.5f;
    g.setParameters(p);
    g.prepare(sr);
    const bool useKey = keyCh > 0 && get(s, "detector") >= 0.5f;
    const Vec& mr = mainIn > 1 ? in.mainR : in.mainL;
    const Vec& dl = useKey ? in.keyL : in.mainL;
    const Vec& dr = useKey ? (keyCh > 1 ? in.keyR : in.keyL) : mr;
    Out o{Vec(in.mainL.size()), Vec(in.mainL.size())};
    for (std::size_t i = 0; i < in.mainL.size(); ++i) {
        const float gain = g.detect(dl[i], dr[i]);
        o.l[i] = in.mainL[i] * gain;
        o.r[i] = mr[i] * gain;
    }
    return o;
}

// Guitar-like test material: noise floor, bursts of tones at various levels on both Main and Key.
Signals programme(std::size_t n) {
    auto s = make(n);
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> noise(-0.004f, 0.004f);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double env = std::fmod(t, 0.31) < 0.12 ? 0.4 * std::exp(-std::fmod(t, 0.31) * 20.0) : 0.0;
        const double kenv = std::fmod(t + 0.07, 0.43) < 0.1 ? 0.3 : 0.0;
        s.mainL[i] = static_cast<float>(env * std::sin(2 * kPi * 110 * t)) + noise(rng);
        s.mainR[i] = static_cast<float>(env * std::sin(2 * kPi * 147 * t)) + noise(rng);
        s.keyL[i] = static_cast<float>(kenv * std::sin(2 * kPi * 220 * t)) + 0.3f * noise(rng);
        s.keyR[i] = static_cast<float>(kenv * std::sin(2 * kPi * 330 * t)) + 0.3f * noise(rng);
    }
    return s;
}

// --------------------------------------------------------------------------------------------- M3 helpers
// Gain trajectory for a Key signal: Main is DC 0.5, detector = Key (mono Key duplicated).
Vec gainFor(Sat& p, const Vec& key) {
    auto s = make(key.size());
    std::fill(s.mainL.begin(), s.mainL.end(), 0.5f);
    s.mainR = s.mainL;
    s.keyL = s.keyR = key;
    configure(p, 2, 2, 2);
    auto o = render(p, s, 2);
    for (auto& v : o.l) v *= 2.0f;
    return o.l;
}
Sat& keyed(Sat& p) { set(p, "detector", 1); return p; }
double dB(double g) { return 20.0 * std::log10(std::max(g, 1.0e-12)); }
std::size_t at(double seconds) { return static_cast<std::size_t>(std::llround(seconds * sr)); }
Vec burst(double total, double start, double length, double amp, double hz = 2000.0) {
    Vec v(at(total), 0.0f);
    for (std::size_t i = at(start); i < at(start + length) && i < v.size(); ++i)
        v[i] = static_cast<float>(amp * std::sin(2 * kPi * hz * static_cast<double>(i - at(start)) / sr + 0.5 * kPi));
    return v;
}

void m3() {
    Sat p;
    keyed(p);
    const double floorGain = std::pow(10.0, -60.0 / 20.0);
    for (const double ms : {5.0, 20.0, 100.0}) {
        const auto g = gainFor(p, burst(0.4, 0.05, ms / 1000.0, 0.25));
        const std::size_t on = at(0.05), off = at(0.05 + ms / 1000.0);
        std::size_t t10 = 0, t90 = 0, fall = 0, floorAt = 0;
        for (std::size_t i = on; i < g.size(); ++i) {
            const double open = (g[i] - floorGain) / (1.0 - floorGain);
            if (!t10 && open >= 0.1) t10 = i;
            if (!t90 && open >= 0.9) t90 = i;
            if (!fall && i >= off && g[i] < 0.99999f) fall = i;
            if (fall && !floorAt && g[i] <= floorGain * 1.001) floorAt = i;
        }
        const double attack = (t90 - t10) * 1000.0 / sr, hold = (static_cast<double>(fall) - off) * 1000.0 / sr,
                     rel = (static_cast<double>(floorAt) - fall) * 1000.0 / sr;
        const std::string tag = "burst " + std::to_string(static_cast<int>(ms)) + " ms: ";
        check(std::abs(dB(g[on - 1]) + 60.0) <= 1.0 && std::abs(dB(g.back()) + 60.0) <= 1.0, tag + "Range -60 +-1 dB before and after",
              num(dB(g.back())));
        check(t10 && t90 && attack >= 0.2 && attack <= 0.5, tag + "attack 10-90 % in 0.2-0.5 ms", num(attack));
        check(std::abs(hold - 12.0) <= 1.0, tag + "Hold 12 +-1 ms", num(hold));
        check(std::abs(rel - 25.0) <= 1.0, tag + "Release 25 +-1 ms", num(rel));
    }
    for (const double range : {-10.0, -30.0, -90.0}) {
        set(p, "range", range);
        const auto g = gainFor(p, Vec(at(0.2), 0.0f));
        check(std::abs(dB(g.back()) - range) <= 1.0, "Range " + num(range) + " +-1 dB", num(dB(g.back())));
    }
    set(p, "range", -60);
    for (const double hold : {0.0, 50.0}) {
        set(p, "hold", hold);
        const auto g = gainFor(p, burst(0.4, 0.05, 0.05, 0.25));
        std::size_t fall = at(0.1);
        while (fall < g.size() && g[fall] > 0.99999f) ++fall;
        const double measured = (static_cast<double>(fall) - at(0.1)) * 1000.0 / sr;
        check(std::abs(measured - hold) <= 1.0, "Hold " + num(hold) + " +-1 ms", num(measured));
    }
    set(p, "hold", 12);

    // Decaying Key: one opening, one closing, no chatter.
    {
        Vec k(at(2.0), 0.0f);
        for (std::size_t i = at(0.05); i < k.size(); ++i) {
            const double t = static_cast<double>(i) / sr - 0.05;
            k[i] = static_cast<float>(0.3 * std::exp(-t * 6.0) * std::sin(2 * kPi * 220 * t));
        }
        const auto g = gainFor(p, k);
        int rises = 0, falls = 0, dir = 0;
        for (std::size_t i = 1; i < g.size(); ++i) {
            const int d = g[i] > g[i - 1] ? 1 : g[i] < g[i - 1] ? -1 : 0;
            if (d != 0 && d != dir) (d > 0 ? rises : falls)++;
            if (d != 0) dir = d;
        }
        check(rises == 1 && falls == 1 && std::abs(dB(g.back()) + 60.0) <= 1.0, "decaying Key: opens once, closes once",
              std::to_string(rises) + "/" + std::to_string(falls));
    }

    // Hysteresis: 1 kHz Key, level stepped up then down by 0.25 dB every 50 ms.
    {
        std::vector<double> levels;
        for (double l = -56.0; l <= -30.0; l += 0.25) levels.push_back(l);
        const std::size_t up = levels.size();
        for (std::size_t i = up; i-- > 0;) levels.push_back(levels[i]);
        const std::size_t step = at(0.05);
        Vec k(step * levels.size());
        for (std::size_t i = 0; i < k.size(); ++i)
            k[i] = static_cast<float>(std::pow(10.0, levels[i / step] / 20.0) * std::sin(2 * kPi * 1000.0 * i / sr));
        const auto g = gainFor(p, k);
        double openDb = 0.0, closeDb = 0.0;
        for (std::size_t s = 0; s < up; ++s)
            if (g[(s + 1) * step - 1] > 0.99f) { openDb = levels[s]; break; }
        for (std::size_t s = up; s < levels.size(); ++s)
            if (g[(s + 1) * step - 1] < 0.99f) { closeDb = levels[s]; break; }
        check(std::abs(openDb + 42.0) <= 0.5, "open threshold (up) -42 +-0.5 dB", num(openDb));
        check(openDb - closeDb >= 4.0 && openDb - closeDb <= 5.0, "hysteresis 4-5 dB", num(openDb - closeDb) + " (down " + num(closeDb) + ")");
    }

    // HPF SC: opening level at the cutoff sits 3 dB above the one far above it.
    for (const double hz : {55.0, 120.0, 400.0}) {
        set(p, "hpf_sc", hz);
        const auto openLevel = [&](double f) {
            double lo = -60.0, hi = -20.0;
            for (int i = 0; i < 12; ++i) {
                const double mid = 0.5 * (lo + hi);
                auto k = burst(0.6, 0.0, 0.6, std::pow(10.0, mid / 20.0), f);
                for (std::size_t n = 0; n < at(0.3); ++n) k[n] *= static_cast<float>(n) / static_cast<float>(at(0.3)); // no onset step
                const auto g = gainFor(p, k);
                (g.back() > 0.99f ? hi : lo) = mid;
            }
            return hi;
        };
        const double loss = openLevel(hz) - openLevel(6000.0);
        check(std::abs(loss - 3.0) <= 0.6, "HPF SC " + num(hz) + " Hz: -3 dB at cutoff", num(loss));
    }
    set(p, "hpf_sc", 120);

    // Expander static curve: 2:1 below the 6 dB knee, -3 dB at Threshold.
    {
        set(p, "mode", 1);
        for (const auto& [rel, want] : std::vector<std::pair<double, double>>{{8.0, 0.0}, {0.0, -3.0}, {-10.0, -13.0}, {-20.0, -23.0}}) {
            const auto g = gainFor(p, burst(0.5, 0.0, 0.5, std::pow(10.0, (-42.0 + rel) / 20.0), 1000.0));
            check(std::abs(dB(g.back()) - want) <= 0.4, "Expander: Threshold" + num(rel) + " dB -> " + num(want) + " dB", num(dB(g.back())));
        }
        set(p, "mode", 0);
    }

    // Constant noise + tone on Main, Key bursts: noise is suppressed by Range between bursts, passes inside.
    {
        auto s = make(at(0.5));
        std::mt19937 rng(3);
        std::uniform_real_distribution<float> noise(-0.05f, 0.05f);
        for (std::size_t i = 0; i < s.mainL.size(); ++i)
            s.mainL[i] = s.mainR[i] = noise(rng) + static_cast<float>(0.2 * std::sin(2 * kPi * 500.0 * i / sr));
        s.keyL = s.keyR = burst(0.5, 0.1, 0.1, 0.25);
        configure(p, 2, 2, 2);
        const auto o = render(p, s, 2);
        const auto rms = [](const Vec& v, std::size_t a, std::size_t b) {
            double e = 0.0;
            for (std::size_t i = a; i < b; ++i) e += static_cast<double>(v[i]) * v[i];
            return std::sqrt(e / static_cast<double>(b - a));
        };
        const double gap = dB(rms(o.l, at(0.3), at(0.5)) / rms(s.mainL, at(0.3), at(0.5)));
        check(std::abs(gap + 60.0) <= 1.0, "noise+tone Main: GR in Key pauses = Range", num(gap));
        check(std::memcmp(o.l.data() + at(0.11), s.mainL.data() + at(0.11), at(0.08) * sizeof(float)) == 0,
              "noise+tone Main: untouched while the Key is active");
    }
}

// --------------------------------------------------------------------------------------------- Standalone
struct FakeDevice : juce::AudioIODevice {
    int ins, outs;
    FakeDevice(int i, int o) : juce::AudioIODevice("fake", "fake"), ins(i), outs(o) {}
    static juce::StringArray names(int n) { juce::StringArray a; for (int i = 0; i < n; ++i) a.add(juce::String(i)); return a; }
    static juce::BigInteger bits(int n) { juce::BigInteger b; b.setRange(0, n, true); return b; }
    juce::StringArray getOutputChannelNames() override { return names(outs); }
    juce::StringArray getInputChannelNames() override { return names(ins); }
    juce::Array<double> getAvailableSampleRates() override { return {sr}; }
    juce::Array<int> getAvailableBufferSizes() override { return {256}; }
    int getDefaultBufferSize() override { return 256; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 256; }
    double getCurrentSampleRate() override { return sr; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return bits(outs); }
    juce::BigInteger getActiveInputChannels() const override { return bits(ins); }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

// What the Standalone wrapper does: disableNonMainBuses(), then juce::AudioProcessorPlayer drives the processor.
void standalone() {
    for (const auto& [ins, outs] : std::vector<std::pair<int, int>>{{1, 2}, {2, 2}, {1, 1}}) {
        const std::string tag = "Standalone " + std::to_string(ins) + " in / " + std::to_string(outs) + " out: ";
        Sat p;
        keyed(p);
        p.disableNonMainBuses();
        FakeDevice dev(ins, outs);
        juce::AudioProcessorPlayer player;
        player.setProcessor(&p);
        player.audioDeviceAboutToStart(&dev);
        check(!p.isKeyBusConnected() && p.keyStatus(0.0f) == KeyStatus::NoKeyBus, tag + "no Key bus, reported as such");
        const auto in = programme(at(0.5));
        Vec ol(in.mainL.size()), orr(in.mainL.size());
        for (std::size_t pos = 0; pos + 256 <= in.mainL.size(); pos += 256) {
            const float* ip[2] = {in.mainL.data() + pos, in.mainR.data() + pos};
            float* op[2] = {ol.data() + pos, orr.data() + pos};
            player.audioDeviceIOCallbackWithContext(ip, ins, op, outs, 256, {});
        }
        const auto ref = reference(p, in, p.getMainBusNumInputChannels(), 0);
        const std::size_t n = (in.mainL.size() / 256) * 256;
        check(std::memcmp(ol.data(), ref.l.data(), n * sizeof(float)) == 0, tag + "Key-Input falls back to Internal (bit-exact)");
        player.setProcessor(nullptr);
    }
}

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    // ---- 1. Plugin shape and buses ------------------------------------------------------------------------------
    {
        Sat p;
        check(p.getLatencySamples() == 0 && p.getTailLengthSeconds() == 0.0, "PDC 0, tail 0");
        check(p.getBusCount(true) == 2 && !p.getBus(true, 1)->isEnabled(), "optional Key bus, disabled by default");
        check(get(p, "detector") == 0.0f && get(p, "mode") == 0.0f, "defaults: Internal, Gate");
        const auto ok = [&](CS in, CS key, CS out) {
            juce::AudioProcessor::BusesLayout l;
            l.inputBuses.add(in); l.inputBuses.add(key); l.outputBuses.add(out);
            return p.checkBusesLayoutSupported(l);
        };
        bool all = true;
        for (const auto& k : {CS::disabled(), CS::mono(), CS::stereo()})
            all = all && ok(CS::mono(), k, CS::mono()) && ok(CS::stereo(), k, CS::stereo()) && ok(CS::mono(), k, CS::stereo());
        check(all, "layouts 1>1, 2>2, 1>2 with Key off/mono/stereo");
        check(!ok(CS::stereo(), CS::disabled(), CS::mono()) && !ok(CS::stereo(), CS::quadraphonic(), CS::stereo())
                  && !ok(CS::quadraphonic(), CS::disabled(), CS::quadraphonic()), "2>1 and quad rejected");
        check(p.getBypassParameter() == p.getValueTreeState().getParameter("bypass"), "host bypass = bypass parameter");
    }

    // ---- 2. Parameters match BuzzRig's Studio Gate ---------------------------------------------------------------
    {
        Sat s;
        buzzrig::BuzzRigProcessor b;
        const std::pair<const char*, const char*> map[] = {
            {"threshold", P::kKgThresh}, {"release", P::kKgRelease}, {"hold", P::kKgHold}, {"range", P::kKgRange},
            {"hpf_sc", P::kKgHpf}, {"detector", P::kKgDetector}, {"bypass", P::kKgBypass}, {"mode", P::kKgMode}};
        for (const auto& [mine, theirs] : map) {
            auto* a = s.getValueTreeState().getParameter(mine);
            auto* c = b.getAPVTS().getParameter(theirs);
            bool eq = a != nullptr && c != nullptr && std::abs(a->getDefaultValue() - c->getDefaultValue()) < 1e-6f;
            for (float x = 0.0f; eq && x <= 1.0f; x += 0.05f)
                eq = std::abs(a->convertFrom0to1(x) - c->convertFrom0to1(x)) < 1e-3f;
            check(eq, std::string("range/default/skew of ") + mine + " = " + theirs);
        }
    }

    // ---- 3. Preset JSON and state --------------------------------------------------------------------------------
    {
        Sat a;
        set(a, "threshold", -33.3); set(a, "release", 140); set(a, "hold", 40); set(a, "range", -75);
        set(a, "hpf_sc", 260); set(a, "detector", 1); set(a, "bypass", 1); set(a, "mode", 1);
        const auto json = a.exportPresetJson();
        Sat b;
        std::string err;
        check(b.importPresetJson(json, err) && snapshot(a) == snapshot(b) && b.exportPresetJson() == json,
              "preset export -> import -> export identical", err + " " + snapshot(b));
        const char* bad[][2] = {
            {"foreign module", R"({"schemaVersion":1,"module":"chug","params":{},"assets":[]})"},
            {"valid then out of range", R"({"schemaVersion":1,"module":"gate","params":{"threshold":-10,"range":0},"assets":[]})"},
            {"unknown enum key", R"({"schemaVersion":1,"module":"gate","params":{"detector":"DI"},"assets":[]})"},
            {"newer schema", R"({"schemaVersion":2,"module":"gate","params":{},"assets":[]})"},
            {"NaN", R"({"schemaVersion":1,"module":"gate","params":{"threshold":NaN},"assets":[]})"},
            {"not JSON", "x"}};
        const auto before = snapshot(b);
        for (const auto& c : bad)
            check(!b.importPresetJson(c[1], err) && !err.empty() && snapshot(b) == before, std::string("rejected atomically: ") + c[0], err);

        juce::MemoryBlock m1, m2;
        a.getStateInformation(m1);
        Sat c;
        c.setStateInformation(m1.getData(), static_cast<int>(m1.getSize()));
        c.getStateInformation(m2);
        check(snapshot(c) == snapshot(a) && m1 == m2, "state save -> open -> save identical", snapshot(c));
        const char junk[] = "junk";
        c.setStateInformation(junk, sizeof(junk));
        check(snapshot(c) == snapshot(a), "garbage state ignored");
    }

    // ---- 4. Output equals KeyGate.h: layouts, modes, detector, block sizes, sample rates ---------------------------
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        sr = rate;
        const auto in = programme(at(1.0));
        for (const int mode : {0, 1})
            for (const int det : {0, 1})
                for (const auto& [mi, mo, k] : std::vector<std::array<int, 3>>{{2, 2, 0}, {2, 2, 2}, {2, 2, 1}, {1, 1, 0}, {1, 1, 2}, {1, 2, 2}, {1, 2, 0}}) {
                    Sat p;
                    set(p, "mode", mode); set(p, "detector", det); set(p, "threshold", -36); set(p, "hpf_sc", 200);
                    bool all = true;
                    for (const int block : {1, 64, 512, 4096, -1}) {
                        configure(p, mi, mo, k, 512); // 4096 exceeds the prepared size
                        const auto o = render(p, in, k, block);
                        const auto ref = reference(p, in, mi, k);
                        all = all && same(o.l, ref.l) && (mo == 1 || same(o.r, ref.r));
                    }
                    check(all, "= KeyGate, sr " + std::to_string((int) rate) + " mode " + std::to_string(mode) + " det " + std::to_string(det)
                                   + " layout " + std::to_string(mi) + ">" + std::to_string(mo) + " key " + std::to_string(k));
                }
    }
    sr = 48000.0;

    // ---- 5. Output equals BuzzRig's Studio Gate (everything else off) ---------------------------------------------
    {
        auto in = programme(at(3.0));
        in.mainR = in.mainL; // BuzzRig defaults to mono input summing
        for (const int mode : {0, 1})
            for (const int det : {0, 1})
                for (const bool slewed : {false, true}) {
                    const auto setup = [&](juce::AudioProcessorValueTreeState& a, bool rig) {
                        set(a, rig ? P::kKgThresh : "threshold", -36);
                        set(a, rig ? P::kKgRelease : "release", 80);
                        set(a, rig ? P::kKgHold : "hold", 30);
                        set(a, rig ? P::kKgMode : "mode", mode);
                        set(a, rig ? P::kKgDetector : "detector", det);
                        if (slewed) { set(a, rig ? P::kKgRange : "range", -40); set(a, rig ? P::kKgHpf : "hpf_sc", 250); }
                    };
                    Sat s;
                    setup(s.getValueTreeState(), false);
                    buzzrig::BuzzRigProcessor b;
                    auto& a = b.getAPVTS();
                    for (const char* id : {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn,
                                           P::kWowOn, P::kOctOn, P::kOdOn, P::kDrtOn, P::kPhsrOn, P::kChrOn, P::kDlyOn, P::kRevOn,
                                           P::kDoublerOn, P::kTunerMute, P::kChug, P::kTranspose})
                        set(a, id, 0);
                    set(a, P::kKgOn, 1);
                    setup(a, true);
                    b.setNonRealtime(true);
                    bool all = true;
                    double worst = 0.0;
                    int pdc = 0;
                    std::size_t differing = 0;
                    for (const int block : {64, 512}) {
                        configure(b, 2, 2, 2, block);
                        b.performHousekeeping();
                        configure(s, 2, 2, 2, block);
                        const auto ob = render(b, in, 2, block);
                        const auto os = render(s, in, 2, block);
                        // Range/HPF away from the defaults: BuzzRig slews to them over the first blocks, the satellite starts there.
                        // BuzzRig delays Main (and its gate gain) by its PDC; the satellite has none. Compare aligned.
                        const auto lat = static_cast<std::ptrdiff_t>(b.getLatencySamples());
                        const auto aligned = [lat](const Vec& v) { return Vec(v.begin() + lat, v.end()); };
                        const auto trimmed = [lat](const Vec& v) { return Vec(v.begin(), v.end() - lat); };
                        const Vec bl = aligned(ob.l), br = aligned(ob.r), sl = trimmed(os.l), sr_ = trimmed(os.r);
                        worst = std::max(worst, maxDiff(bl, sl, slewed ? at(1.0) : 0));
                        differing += ulpsApart(bl, sl) + ulpsApart(br, sr_);
                        all = all && (slewed ? worst <= 1.0e-6 : withinOneUlp(bl, sl) && withinOneUlp(br, sr_));
                        pdc = static_cast<int>(lat);
                    }
                    check(all, std::string("= BuzzRig Studio Gate, mode ") + std::to_string(mode) + " det " + std::to_string(det)
                                   + (slewed ? " range/HPF changed (after 1 s, <=1e-6)" : " (<= 1 ulp)"), "BuzzRig PDC " + std::to_string(pdc) + ", max diff " + num(worst * 1.0e6) + "e-6" + (slewed ? std::string() : ", samples not bit-equal " + std::to_string(differing)));
                }
    }

    // ---- 6. M3 --------------------------------------------------------------------------------------------------
    m3();

    // ---- 7. Key bus behaviour -----------------------------------------------------------------------------------
    {
        auto in = make(at(0.3));
        for (std::size_t i = 0; i < in.mainL.size(); ++i)
            in.mainL[i] = in.mainR[i] = static_cast<float>(0.2 * std::sin(2 * kPi * 440.0 * i / sr));
        Sat p;
        keyed(p);
        configure(p, 2, 2, 2);
        auto o = render(p, in, 2);
        check(std::abs(dB(std::abs(o.l[at(0.2) + 27] / in.mainL[at(0.2) + 27])) + 60.0) <= 1.0 && p.keyStatus(p.takeKeyPeak()) == KeyStatus::KeySilent,
              "connected silence stays silence (gate closed, KeySilent)");
        configure(p, 2, 2, 0); // bus drop (hosts reconfigure between blocks)
        o = render(p, in, 0);
        check(maxDiff(o.l, in.mainL, at(0.05)) == 0.0 && p.keyStatus(0.0f) == KeyStatus::NoKeyBus, "bus dropped -> Internal, NoKeyBus");
        configure(p, 2, 2, 2);
        in.keyL = burst(0.3, 0.0, 0.3, 0.25);
        o = render(p, in, 2);
        check(maxDiff(o.l, in.mainL, at(0.05)) == 0.0 && p.keyStatus(p.takeKeyPeak()) == KeyStatus::KeyActive, "bus back -> Key, KeyActive");

        // Channel order and polarity of the stereo Key; Main channel swap.
        const auto prog = programme(at(0.5));
        auto sw = prog;
        std::swap(sw.keyL, sw.keyR);
        const auto a = render(p, prog, 2);
        configure(p, 2, 2, 2);
        const auto a0 = render(p, prog, 2);
        configure(p, 2, 2, 2);
        const auto b = render(p, sw, 2);
        check(same(a0.l, b.l) && same(a0.r, b.r), "swapped Key channels -> identical output");
        std::swap(sw.mainL, sw.mainR);
        configure(p, 2, 2, 2);
        const auto c = render(p, sw, 2);
        check(same(a0.l, c.r) && same(a0.r, c.l), "swapped Main channels -> swapped output");
        auto inv = in;
        for (std::size_t i = 0; i < inv.keyR.size(); ++i) inv.keyR[i] = -inv.keyL[i];
        configure(p, 2, 2, 2);
        o = render(p, inv, 2);
        check(maxDiff(o.l, inv.mainL, at(0.05)) == 0.0, "opposite-polarity stereo Key does not cancel");

        set(p, "detector", 0);
        configure(p, 2, 2, 2);
        in.keyL.assign(in.keyL.size(), 0.0f); in.keyR = in.keyL;
        o = render(p, in, 2);
        check(maxDiff(o.l, in.mainL, at(0.05)) == 0.0 && p.keyStatus(0.0f) == KeyStatus::DetectorInternal, "Internal ignores a silent Key");
    }

    // ---- 8. Bypass, allocations -----------------------------------------------------------------------------------
    {
        const auto in = programme(at(0.5));
        Sat p;
        configure(p, 2, 2, 2);
        set(p, "bypass", 1); // while running
        const auto o = render(p, in, 2);
        check(maxDiff(o.l, in.mainL, at(0.03)) <= 1.0e-7 && maxDiff(o.r, in.mainR, at(0.03)) <= 1.0e-7 && p.getLatencySamples() == 0,
              "bypass = dry after 15 ms, no latency", num(maxDiff(o.l, in.mainL, at(0.03)) * 1.0e9) + "e-9");
        keyed(p);
        long long allocs = -1;
        for (const int mode : {0, 1}) {
            set(p, "bypass", 0); set(p, "mode", mode);
            render(p, in, 2, -1, &allocs);
        }
        check(allocs == 0, "no allocations in processBlock", std::to_string(allocs));
    }

    standalone();

    // ---- 10. Editor ----------------------------------------------------------------------------------------------
    {
        Sat p;
        std::unique_ptr<juce::AudioProcessorEditor> base(p.createEditor());
        auto* ed = dynamic_cast<buzzrig::satellite::GateSatelliteEditor*>(base.get());
        check(ed != nullptr && ed->getWidth() > 0 && ed->getHeight() > 0, "editor constructs");
        if (ed != nullptr) {
            check(ed->keyText() == "Detector: Internal (main input)", "status: Internal", ed->keyText().toStdString());
            ed->keyButton().onClick();
            check(get(p, "detector") == 1.0f && ed->keyText() == "No Key bus routed - using Internal", "Key-Input button, no bus", ed->keyText().toStdString());
            configure(p, 2, 2, 2);
            ed->refresh();
            check(ed->keyText() == "Key connected, silent - gate stays closed", "status: silent Key", ed->keyText().toStdString());
            auto in = make(at(0.1));
            in.keyL = in.keyR = burst(0.1, 0.0, 0.1, 0.25);
            render(p, in, 2);
            ed->refresh();
            check(ed->keyText() == "Key connected, signal present", "status: active Key", ed->keyText().toStdString());
            ed->refresh(); // no new block since the last poll
            check(ed->keyText() == "Key connected, signal present", "status held between blocks");
            ed->expanderButton().onClick();
            check(get(p, "mode") == 1.0f && ed->expanderButton().getToggleState(), "Expander button");
            check(ed->slider(0).getTextFromValue(-42.0) == "-42.0 dB" && ed->slider(1).getTextFromValue(25.0) == "25 ms", "knob units",
                  ed->slider(0).getTextFromValue(-42.0).toStdString());
            const auto png = juce::SystemStats::getEnvironmentVariable("GATE_EDITOR_PNG", {});
            if (png.isNotEmpty()) {
                juce::FileOutputStream os{juce::File(png)};
                os.setPosition(0);
                os.truncate();
                juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds()), os);
            }
        }
    }

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
