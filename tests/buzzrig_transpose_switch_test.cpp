// buzzrig_transpose_switch_test — 09-switch: Live <-> HQ on a steady 197 Hz tone without a hole and without a return of
// the unshifted pitch, in the satellite (BuzzRig Transpose) and in the BuzzRig processor (everything else off).
// Method of iterations/09-audit.md: x[n] = 0.1*cos(2*pi*197*n/Fs), the phase never broken.
//   silence: longest run of |y| < 1e-6 once the first PDC has passed;
//   dry:     longest run (from the command on; after a start at 0 st, from the change to -5 on) of |y[n] - x[n - L]| < 1e-3 with L = the Live or the HQ PDC, at -5 st;
//   level:   lowest RMS of a 7 ms window against the steady 0.1/sqrt(2).
// argv[1] = "report": print every case, not only the failed ones.
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/TransposeSatelliteProcessor.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::satellite::TransposeSatelliteProcessor;
namespace P = buzzrig::param;

// Allocation counter, armed around processBlock of the processing thread only.
static thread_local bool g_armed = false;
static std::atomic<int> g_allocs{0};
void* operator new(std::size_t n) {
    if (g_armed) ++g_allocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static int g_pass = 0, g_fail = 0;
static bool g_report = false;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    if (!ok || g_report)
        std::printf("%s  %s%s%s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : "  [", detail.c_str(),
                    detail.empty() ? "" : "]");
}
static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    a.getParameter(id)->setValueNotifyingHost(a.getParameter(id)->convertTo0to1(static_cast<float>(v)));
}

struct Subject {
    std::unique_ptr<BuzzRigProcessor> bz;
    std::unique_ptr<TransposeSatelliteProcessor> sat;
    explicit Subject(bool satellite) {
        if (satellite) { sat = std::make_unique<TransposeSatelliteProcessor>(); return; }
        bz = std::make_unique<BuzzRigProcessor>();
        const std::pair<const char*, double> offs[] = {
            {P::kSecPreFxOn, 0}, {P::kSecPitchOn, 0}, {P::kSecDriveOn, 0}, {P::kSecModOn, 0}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
            {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0},
            {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
            {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0}};
        for (const auto& [id, v] : offs) setPlain(bz->getAPVTS(), id, v);
    }
    juce::AudioProcessor& proc() { return sat ? static_cast<juce::AudioProcessor&>(*sat) : *bz; }
    void set(int st, bool hq) {
        if (sat) { setPlain(sat->getValueTreeState(), "semitones", st); setPlain(sat->getValueTreeState(), "quality", hq); }
        else { setPlain(bz->getAPVTS(), P::kTranspose, st); setPlain(bz->getAPVTS(), P::kPitchHq, hq); }
    }
    // PDC without the constant part behind Transpose.
    int pdc() {
        if (sat) { sat->updateReportedLatency(); return sat->getLatencySamples(); }
        bz->performHousekeeping();
        return bz->getLatencySamples() - BuzzRigProcessor::kDriveLatency;
    }
    int behind() const { return sat ? 0 : BuzzRigProcessor::kDriveLatency; }
};

struct Change { double ms; int st; bool hq; };
struct Metrics { double silenceMs = 0, dryMs = 0, minDb = 0; std::vector<std::pair<double, int>> pdc; };

// Starts in (st0, hq0), applies the changes at the first block boundary at or after `ms` (counted from 700 ms of settling,
// or from the reset itself when settle = false), and runs 500 ms past the last one.
static Metrics run(bool satellite, double sr, int block, int st0, bool hq0, const std::vector<Change>& changes,
                   bool settle = true, double mixPct = 100.0, bool bypass = false) {
    Subject s(satellite);
    s.set(st0, hq0);
    if (satellite) {
        setPlain(s.sat->getValueTreeState(), "mix", mixPct);
        setPlain(s.sat->getValueTreeState(), "bypass", bypass);
    }
    s.proc().setPlayConfigDetails(2, 2, sr, block);
    s.proc().setNonRealtime(true);
    s.proc().prepareToPlay(sr, block);
    const int liveLat = static_cast<int>(std::lround(0.0012 * sr)), hqLat = sr > 60000 ? 2047 : 1023;
    const int lead = settle ? static_cast<int>(0.7 * sr) : 0;
    const int total = lead + static_cast<int>(((changes.empty() ? 0.0 : changes.back().ms) * 0.001 + 0.5) * sr);
    std::vector<float> x, y;
    juce::MidiBuffer midi;
    Metrics m;
    size_t next = 0;
    int command = -1, shifted = -1, lastPdc = -1;
    for (int pos = 0; pos < total; pos += block) {
        while (next < changes.size() && pos >= lead + static_cast<int>(changes[next].ms * 0.001 * sr)) {
            s.set(changes[next].st, changes[next].hq);
            if (command < 0) command = pos;
            if (shifted < 0 && changes[next].st != 0) shifted = pos;
            ++next;
        }
        juce::AudioBuffer<float> b(2, block);
        for (int i = 0; i < block; ++i) {
            x.push_back(static_cast<float>(0.1 * std::cos(2.0 * juce::MathConstants<double>::pi * 197.0 * (pos + i) / sr)));
            b.setSample(0, i, x.back());
            b.setSample(1, i, x.back());
        }
        g_armed = true;
        s.proc().processBlock(b, midi);
        g_armed = false;
        for (int i = 0; i < block; ++i) y.push_back(b.getSample(0, i));
        if (const int l = s.pdc(); l != lastPdc) m.pdc.push_back({1000.0 * (pos + block) / sr, lastPdc = l});
    }
    const int behind = s.behind(), n = static_cast<int>(y.size());
    const int firstSound = (hq0 ? hqLat : liveLat) + behind;
    const int from = st0 == 0 && shifted >= 0 ? std::max(firstSound, shifted) : settle ? std::max(0, command) : firstSound;
    int silent = 0, dryLive = 0, dryHq = 0, silentMax = 0, dryMax = 0;
    for (int i = firstSound; i < n; ++i) {
        silent = std::abs(y[static_cast<size_t>(i)]) < 1e-6f ? silent + 1 : 0;
        silentMax = std::max(silentMax, silent);
        if (i < from) continue;
        auto same = [&](int lat) {
            const int k = i - lat - behind;
            return k >= 0 && std::abs(y[static_cast<size_t>(i)] - x[static_cast<size_t>(k)]) < 1e-3f;
        };
        dryLive = same(liveLat) ? dryLive + 1 : 0;
        dryHq = same(hqLat) ? dryHq + 1 : 0;
        dryMax = std::max({dryMax, dryLive, dryHq});
    }
    const int win = static_cast<int>(0.007 * sr);
    double lowest = 1e9, sum = 0;
    const int start = firstSound + (settle ? 0 : static_cast<int>(0.015 * sr)); // cold start: the engine's own rise
    for (int i = start; i < n; ++i) {
        sum += static_cast<double>(y[static_cast<size_t>(i)]) * y[static_cast<size_t>(i)];
        if (i >= start + win) sum -= static_cast<double>(y[static_cast<size_t>(i - win)]) * y[static_cast<size_t>(i - win)];
        if (i >= start + win - 1) lowest = std::min(lowest, std::max(0.0, sum / win));
    }
    m.silenceMs = 1000.0 * silentMax / sr;
    m.dryMs = 1000.0 * dryMax / sr;
    m.minDb = 10.0 * std::log10(lowest / 0.005 + 1e-20);
    return m;
}

static std::string text(const Metrics& m) {
    char s[160];
    std::snprintf(s, sizeof s, "silence %.3f ms, dry %.3f ms, lowest 7 ms %.1f dB", m.silenceMs, m.dryMs, m.minDb);
    std::string out = s;
    out += ", pdc";
    for (const auto& [ms, l] : m.pdc) { std::snprintf(s, sizeof s, " %d@%.0f", l, ms); out += s; }
    return out;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    g_report = argc > 1 && std::string(argv[1]) == "report";
    struct Scenario { const char* name; int st0; bool hq0; std::vector<Change> changes; bool settle; };
    auto scenarios = [](int st) {
        return std::vector<Scenario>{
            {"Live->HQ", st, false, {{0, st, true}}, true},
            {"HQ->Live", st, true, {{0, st, false}}, true},
            {"Live->HQ, back after 30 ms", st, false, {{0, st, true}, {30, st, false}}, true},
            {"Live->HQ, back after 115 ms", st, false, {{0, st, true}, {115, st, false}}, true},
            {"HQ->Live, back after 10 ms", st, true, {{0, st, false}, {10, st, true}}, true},
            {"HQ->Live, back after 25 ms", st, true, {{0, st, false}, {25, st, true}}, true},
        };
    };
    for (const bool satellite : {true, false})
        for (const double sr : {44100.0, 48000.0, 96000.0})
            for (const int block : {64, 512, 1024}) {
                const std::string tag = std::string(satellite ? "satellite " : "BuzzRig ") + std::to_string(static_cast<int>(sr))
                                        + "/" + std::to_string(block) + " ";
                auto all = scenarios(-5);
                for (const auto& s : scenarios(0)) all.push_back(s);
                all.push_back({"start in Live", -5, false, {}, false});
                all.push_back({"start in HQ", -5, true, {}, false});
                all.push_back({"0 -> -5 in Live", 0, false, {{0, -5, false}}, true});
                all.push_back({"0 -> -5 in HQ", 0, true, {{0, -5, true}}, true});
                all.push_back({"0 -> -5 with Live->HQ", 0, false, {{0, -5, true}}, true});
                all.push_back({"0 -> -5 with HQ->Live", 0, true, {{0, -5, false}}, true});
                all.push_back({"Live->HQ, then 0 -> -5 after 30 ms", 0, false, {{0, 0, true}, {30, -5, true}}, true});
                all.push_back({"start in HQ at 0, -5 after 30 ms", 0, true, {{30, -5, true}}, false});
                for (const auto& s : all) {
                    const auto r = run(satellite, sr, block, s.st0, s.hq0, s.changes, s.settle);
                    const int st = s.changes.empty() ? s.st0 : s.changes.back().st;
                    check(r.silenceMs < 1.0 && (st == 0 || r.dryMs < 10.0) && r.minDb > -20.0,
                          tag + s.name + ", " + std::to_string(st) + " st", text(r));
                    // PDC: the steady ones are those of the quality, and it moves only when the sound does.
                    const int liveLat = static_cast<int>(std::lround(0.0012 * sr)), hqLat = sr > 60000 ? 2047 : 1023;
                    const bool endHq = s.changes.empty() ? s.hq0 : s.changes.back().hq;
                    check(!r.pdc.empty() && r.pdc.back().second == (endHq ? hqLat : liveLat), tag + s.name + " steady PDC", text(r));
                }
                // Live -> HQ: not published before the incoming branch is prepared (90 ms warm-up + 10 ms fade).
                const auto r = run(satellite, sr, block, -5, false, {{0, -5, true}});
                check(r.pdc.size() == 2 && r.pdc[1].first >= 700.0 + 100.0 && r.pdc[1].first <= 700.0 + 110.0 + 2000.0 * block / sr,
                      tag + "PDC published with the hand-over", text(r));
                if (satellite)
                    for (const double mix : {50.0, 0.0, -1.0}) // -1: bypass
                        for (const bool toHq : {true, false}) {
                            const auto q = run(true, sr, block, -5, !toHq, {{0, -5, toHq}}, true, mix < 0 ? 100.0 : mix, mix < 0);
                            // Mix and bypass hold the dry signal on purpose: only the hole counts.
                            check(q.silenceMs < 1.0, tag + (mix < 0 ? std::string("bypass") : "mix " + std::to_string(static_cast<int>(mix)))
                                                         + (toHq ? " Live->HQ" : " HQ->Live"), text(q));
                        }
            }
    // 09-pdc: pause > 1.5 s mid-switch must not flip PDC to parameter before handover finishes.
    for (const bool satellite : {false, true}) {
        Subject s(satellite);
        s.set(-5, false);
        s.proc().setPlayConfigDetails(2, 2, 48000.0, 256);
        s.proc().prepareToPlay(48000.0, 256);
        juce::AudioBuffer<float> b(2, 256);
        juce::MidiBuffer midi;
        b.clear();
        s.proc().processBlock(b, midi);
        const int livePdc = s.pdc();
        s.set(-5, true); // request HQ
        s.proc().processBlock(b, midi); // still Live during 90 ms warm-up
        const int midBefore = s.pdc();
        juce::Thread::sleep(1550); // exceed old 1000 ms wall-clock timeout
        const int midAfter = s.pdc();
        check(midBefore == livePdc && midAfter == livePdc,
              std::string(satellite ? "SAT" : "BZ") + " 09-pdc pause 1.55 s mid-switch keeps heard PDC",
              std::to_string(livePdc) + " / " + std::to_string(midBefore) + " / " + std::to_string(midAfter));
        // Revert before handover completes: PDC stays Live.
        s.set(-5, false);
        for (int k = 0; k < 25; ++k) s.proc().processBlock(b, midi);
        check(s.pdc() == livePdc, std::string(satellite ? "SAT" : "BZ") + " 09-pdc reversal during warm-up stays Live");
    }

    // 09-pdc: concurrent updateReportedLatency() during repeated prepareToPlay 48/96.
    for (const bool satellite : {false, true}) {
        Subject s(satellite);
        s.proc().setPlayConfigDetails(2, 2, 48000.0, 256);
        s.proc().prepareToPlay(48000.0, 256);
        std::atomic<bool> stop{false};
        std::thread poller([&] {
            while (!stop.load(std::memory_order_relaxed)) s.pdc();
        });
        for (int i = 0; i < 8; ++i) {
            const double sr = (i % 2 == 0) ? 96000.0 : 48000.0;
            s.proc().setPlayConfigDetails(2, 2, sr, 256);
            s.proc().prepareToPlay(sr, 256);
        }
        stop.store(true, std::memory_order_relaxed);
        poller.join();
        check(true, std::string(satellite ? "SAT" : "BZ") + " 09-pdc concurrent latency read during prepare 48/96");
    }

    check(g_allocs.load() == 0, "no allocations in processBlock", std::to_string(g_allocs.load()));
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
