// 23-tremolo-core: isolated checks of the Tremolo core, measured on its output.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_tremolo_test.cpp -o buzzrig_tremolo_test
#include "buzzrig/dsp/Tremolo.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <new>
#include <numbers>
#include <random>
#include <vector>

using buzzrig::HostTransport;
using buzzrig::Tremolo;
using P = Tremolo::Params;

static std::atomic<long> gAllocs{0};
static std::atomic<bool> gCount{false};
void* operator new(std::size_t n) {
    if (gCount) ++gAllocs;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

// Acceptance limits, fixed before the first run.
constexpr double kRateTol = 0.001;    // relative
constexpr double kPhaseTolDeg = 1.0;
constexpr double kDepthTolDb = 0.2;
constexpr double kHostGainTol = 1.0e-4;  // outside the 10 ms after a transport jump
constexpr double kBlockTol = 1.0e-6;     // float rounding of a ppq that the host restarts per block
constexpr double kClickMargin = 1.25;    // times the stationary maximum adjacent-sample jump
constexpr double kEdgeTolMs = 0.1;

const double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr double kPi = std::numbers::pi;

int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.8g)\n", what, v); }
}

using Buf = std::vector<float>;

Buf sine(int n, double sr, double f, double amp = 0.5) {
    Buf v(n);
    for (int i = 0; i < n; ++i) v[i] = static_cast<float>(amp * std::sin(2 * kPi * f * i / sr + 0.3));
    return v;
}
Buf noise(int n, unsigned seed) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-0.8f, 0.8f);
    Buf v(n);
    for (auto& x : v) x = d(r);
    return v;
}

P make(Tremolo::Mode mode, Tremolo::Shape shape, float depth, float rate = 4.0f) {
    P p;
    p.on = true; p.mode = mode; p.shape = shape; p.depth = depth; p.rateHz = rate;
    return p;
}

// Simulated host: piecewise tempo, seeks and a loop, addressed by absolute sample position.
struct Host {
    double sr = 48000.0, ppq0 = 0.0, bpm = 120.0;
    bool playing = true, looping = false;
    double loopStart = 0.0, loopEnd = 0.0;
    int seekAt = -1; double seekTo = 0.0;
    int tempoAt = -1; double bpm2 = 120.0;

    double bpmAt(int s) const { return tempoAt >= 0 && s >= tempoAt ? bpm2 : bpm; }
    double ppqAt(int s) const {
        double base = ppq0; int from = 0;
        if (seekAt >= 0 && s >= seekAt) { base = seekTo; from = seekAt; }
        double q;
        if (tempoAt >= 0 && s >= tempoAt && tempoAt >= from)
            q = base + (tempoAt - from) * bpm / (60 * sr) + (s - tempoAt) * bpm2 / (60 * sr);
        else
            q = base + (s - from) * bpmAt(s) / (60 * sr);
        if (looping && q >= loopEnd) q = loopStart + std::fmod(q - loopEnd, loopEnd - loopStart);
        return q;
    }
    HostTransport at(int s) const {
        HostTransport t;
        t.playing = playing; t.hasPpq = true; t.ppq = ppqAt(s); t.hasBpm = true; t.bpm = bpmAt(s);
        t.looping = looping; t.loopStart = loopStart; t.loopEnd = loopEnd;
        return t;
    }
};

// Renders with a block schedule. block == 0: random lengths. Blocks are split at `events`.
struct Job {
    P p;
    Host host;
    std::vector<int> events;
    std::function<P(int)> automate;   // parameters for a block starting at sample s
    bool split(int s, int& n) const {
        for (int e : events) if (e > s && e < s + n) n = e - s;
        if (host.seekAt > s && host.seekAt < s + n) n = host.seekAt - s;
        if (host.tempoAt > s && host.tempoAt < s + n) n = host.tempoAt - s;
        return true;
    }
};

void run(Tremolo& t, const Job& j, Buf& l, Buf* r, int block) {
    std::mt19937 rng(77);
    const int total = static_cast<int>(l.size());
    for (int s = 0; s < total;) {
        int n = block > 0 ? block : 1 + static_cast<int>(rng() % 3000);
        n = std::min(n, total - s);
        j.split(s, n);
        const P p = j.automate ? j.automate(s) : j.p;
        t.process(l.data() + s, r ? r->data() + s : nullptr, n, p, j.host.at(s));
        s += n;
    }
}

void render(double sr, const Job& j, Buf& l, Buf* r, int block = 256) {
    Tremolo t;
    t.prepare(sr);
    run(t, j, l, r, block);
}

bool sameBits(const Buf& a, const Buf& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}
double maxDiff(const Buf& a, const Buf& b) {
    double d = 0;
    for (size_t i = 0; i < a.size(); ++i) d = std::max(d, std::abs(static_cast<double>(a[i]) - b[i]));
    return d;
}

void testTransparent() {
    for (double sr : kRates) {
        Buf in = noise(30000, 1), inR = noise(30000, 2);
        in[5] = -0.0f; in[6] = 0.0f; in[7] = 1.0e-42f;
        bool offOk = true, zeroOk = true;
        for (int mode = 0; mode < 3; ++mode)
            for (int shape = 0; shape < 3; ++shape)
                for (bool sync : {false, true})
                    for (bool stereo : {false, true}) {
                        Job j;
                        j.p = make(static_cast<Tremolo::Mode>(mode), static_cast<Tremolo::Shape>(shape), 100.0f);
                        j.p.hostSync = sync; j.host.sr = sr;
                        for (bool on : {false, true}) {
                            j.p.on = on;
                            j.p.depth = on ? 0.0f : 100.0f;
                            Buf l = in, r = inR;
                            render(sr, j, l, stereo ? &r : nullptr);
                            const bool ok = sameBits(l, in) && sameBits(r, inR);
                            (on ? zeroOk : offOk) &= ok;
                        }
                    }
        check(offOk, "off is bit-exact in all modes/shapes", sr);
        check(zeroOk, "depth 0 is bit-exact in all modes/shapes", sr);

        // switched off at run time: exact after the fade, then enabled again
        Tremolo t;
        t.prepare(sr);
        P p = make(Tremolo::Harmonic, Tremolo::Square, 100.0f);
        Buf l = in;
        t.process(l.data(), nullptr, 5000, p, {});
        p.on = false;
        const int fade = static_cast<int>(0.010 * sr) + 2;
        t.process(l.data() + 5000, nullptr, fade, p, {});
        t.process(l.data() + 5000 + fade, nullptr, 30000 - 5000 - fade, p, {});
        check(std::memcmp(l.data() + 5000 + fade, in.data() + 5000 + fade, (25000 - fade) * sizeof(float)) == 0,
              "exact input once the off fade is over", sr);
    }
}

// Gain trace of one channel: DC input, Standard or Stereo mode.
void gains(double sr, const Job& j, int n, Buf& l, Buf* r = nullptr) {
    l.assign(n, 0.5f);
    if (r) r->assign(n, 0.5f);
    render(sr, j, l, r);
    for (auto& x : l) x *= 2.0f;
    if (r) for (auto& x : *r) x *= 2.0f;
}

// Mean frequency from interpolated upward crossings of the half-gain level.
double measureRate(const Buf& g, double sr) {
    double first = -1, last = -1; int cycles = -1;
    for (size_t i = 1; i < g.size(); ++i)
        if (g[i - 1] < 0.5f && g[i] >= 0.5f) {
            const double t = (i - 1) + (0.5 - g[i - 1]) / (g[i] - g[i - 1]);
            if (first < 0) first = t;
            last = t; ++cycles;
        }
    return cycles > 0 ? cycles * sr / (last - first) : 0.0;
}

void testRate() {
    double worst = 0;
    for (double sr : kRates)
        for (int shape = 0; shape < 3; ++shape)
            for (double rate : {0.1, 4.0, 7.3, 20.0}) {
                Job j;
                j.p = make(Tremolo::Standard, static_cast<Tremolo::Shape>(shape), 100.0f, static_cast<float>(rate));
                Buf g;
                gains(sr, j, static_cast<int>(sr * (rate < 1 ? 120 : 60)), g);
                const double err = std::abs(measureRate(g, sr) / static_cast<float>(rate) - 1.0);
                worst = std::max(worst, err);
                check(err <= kRateTol, "free rate error", err);
            }
    std::printf("rate: worst relative error %.3g\n", worst);

    // host sync without a transport position: internal phase at host bpm (120 without bpm)
    double worstInt = 0;
    for (double sr : kRates) {
        struct C { bool hasBpm; double bpm, expectBpm; };
        const C cases[] = {{true, 137.3, 137.3}, {false, 77.0, 120.0}, {true, 1000.0, 300.0}, {true, 5.0, 30.0},
                           {true, std::numeric_limits<double>::quiet_NaN(), 120.0}};
        for (const C& c : cases) {
            Tremolo t;
            t.prepare(sr);
            P p = make(Tremolo::Standard, Tremolo::Sine, 100.0f);
            p.hostSync = true; p.noteBeats = 0.75f;
            HostTransport h;
            h.hasBpm = c.hasBpm; h.bpm = c.bpm; h.playing = false;
            Buf g(static_cast<size_t>(sr * 30), 0.5f);
            t.process(g.data(), nullptr, static_cast<int>(g.size()), p, h);
            for (auto& x : g) x *= 2.0f;
            const double err = std::abs(measureRate(g, sr) / (c.expectBpm / 60.0 / 0.75) - 1.0);
            worstInt = std::max(worstInt, err);
            check(err <= kRateTol, "internal tempo rate error", err);
        }
    }
    std::printf("internal tempo: worst relative error %.3g\n", worstInt);
}

double phaseOf(const Buf& g, double sr, double f) {
    double re = 0, im = 0;
    for (size_t n = 0; n < g.size(); ++n) {
        re += g[n] * std::cos(2 * kPi * f * n / sr);
        im -= g[n] * std::sin(2 * kPi * f * n / sr);
    }
    return std::atan2(im, re);
}

void testStereoPhase() {
    double worst = 0;
    for (double sr : kRates)
        for (int shape = 0; shape < 3; ++shape)
            for (double deg : {0.0, 90.0, 180.0}) {
                Job j;
                j.p = make(Tremolo::Stereo, static_cast<Tremolo::Shape>(shape), 80.0f, 4.0f);
                j.p.phaseDeg = static_cast<float>(deg);
                Buf l, r;
                gains(sr, j, static_cast<int>(sr * 10), l, &r);
                double d = (phaseOf(r, sr, 4.0) - phaseOf(l, sr, 4.0)) * 180 / kPi - deg;
                d -= 360 * std::round(d / 360);
                worst = std::max(worst, std::abs(d));
                check(std::abs(d) <= kPhaseTolDeg, "L/R phase", d);
            }
    std::printf("phase: worst error %.3g deg\n", worst);
}

void testDepth() {
    double worst = 0, worstFull = -400;
    for (double sr : kRates) {
        const Buf in = sine(static_cast<int>(sr * 2), sr, 997.0);
        for (double depth : {25.0, 50.0, 75.0, 90.0, 100.0})
            for (double rate : {0.7, 4.0, 20.0}) {
                Job j;
                j.p = make(Tremolo::Standard, Tremolo::Sine, static_cast<float>(depth), static_cast<float>(rate));
                Buf out = in;
                render(sr, j, out, nullptr);
                double lo = 10, hi = -10;
                for (size_t i = 0; i < in.size(); ++i)
                    if (std::abs(in[i]) > 0.25f) {
                        const double g = static_cast<double>(out[i]) / in[i];
                        lo = std::min(lo, g); hi = std::max(hi, g);
                    }
                if (depth < 100) {
                    const double want = -20 * std::log10(1 - depth / 100);
                    const double err = std::abs(20 * std::log10(hi / lo) - want);
                    worst = std::max(worst, err);
                    check(err <= kDepthTolDb && std::abs(20 * std::log10(hi)) <= kDepthTolDb, "sine depth dB", err);
                } else {
                    const double db = 20 * std::log10(std::abs(lo) + 1e-30);
                    worstFull = std::max(worstFull, db);
                    check(db < -60 && std::abs(20 * std::log10(hi)) <= kDepthTolDb, "depth 100 reaches silence", db);
                }
            }
    }
    std::printf("depth: worst error %.3g dB; depth 100 minimum %.3g dB or lower\n", worst, worstFull);
}

void testShapes() {
    double lo2 = 1e9, hi2 = 0, worstDuty = 0;
    for (double sr : kRates) {
        for (double rate : {0.5, 4.0, 20.0}) {
            Job j;
            j.p = make(Tremolo::Standard, Tremolo::Square, 100.0f, static_cast<float>(rate));
            const int period = static_cast<int>(std::lround(sr / rate));
            Buf g;
            gains(sr, j, period * 4, g);
            // second period: count samples strictly between the rails (two edges) and above half gain
            int moving = 0, high = 0;
            for (int i = period; i < 2 * period; ++i) {
                moving += g[i] > 0.001f && g[i] < 0.999f;
                high += g[i] >= 0.5f;
            }
            const double edgeMs = moving / 2.0 * 1000 / sr / 0.998;
            lo2 = std::min(lo2, edgeMs); hi2 = std::max(hi2, edgeMs);
            const double duty = std::abs(static_cast<double>(high) / period - 0.5);
            worstDuty = std::max(worstDuty, duty);
            check(std::abs(edgeMs - 2.0) <= kEdgeTolMs, "square edge 2 ms", edgeMs);
            check(duty <= 0.001, "square duty 50 %", duty);

            j.p.shape = Tremolo::Saw;
            gains(sr, j, period * 4, g);
            int rising = 0, falling = 0;
            for (int i = period; i < 2 * period; ++i) {
                rising += g[i] > g[i - 1];
                falling += g[i] < g[i - 1];
            }
            const double sawMs = rising * 1000 / sr;
            lo2 = std::min(lo2, sawMs); hi2 = std::max(hi2, sawMs);
            check(std::abs(sawMs - 2.0) <= kEdgeTolMs, "saw return 2 ms", sawMs);
            check(falling > rising * 5, "saw gain ramps down", falling);
        }
        // period shorter than two edges (1/64 beat at 300 BPM = 320 Hz): right frequency, full swing
        for (auto shape : {Tremolo::Square, Tremolo::Saw}) {
            Job j;
            j.p = make(Tremolo::Standard, shape, 100.0f);
            j.p.hostSync = true; j.p.noteBeats = 1.0f / 64.0f;
            j.host.sr = sr; j.host.bpm = 300.0; j.host.playing = false;
            Buf g;
            gains(sr, j, static_cast<int>(sr * 2), g);
            const double err = std::abs(measureRate(g, sr) / 320.0 - 1.0);
            const auto mm = std::minmax_element(g.begin() + 4096, g.end());
            check(err <= kRateTol && *mm.first < 0.02f && *mm.second > 0.98f, "very short period keeps rate and depth", err);
        }
    }
    std::printf("edges: %.4g .. %.4g ms; square duty error %.3g\n", lo2, hi2, worstDuty);
}

// Envelope of a band: |out/in| per sample where the input is large enough.
void testHarmonic() {
    double worst = 0;
    for (double sr : kRates) {
        Job j;
        j.p = make(Tremolo::Harmonic, Tremolo::Sine, 100.0f, 2.0f);
        const int n = static_cast<int>(sr * 4), win = static_cast<int>(sr / 40); // 25 ms = whole cycles of 80 Hz and 8 kHz
        double ph[2];
        int k = 0;
        for (double f : {80.0, 8000.0}) {
            Buf out = sine(n, sr, f);
            render(sr, j, out, nullptr);
            Buf env(n / win);
            for (int w = 0; w < n / win; ++w) {
                double e = 0;
                for (int i = 0; i < win; ++i) e += static_cast<double>(out[w * win + i]) * out[w * win + i];
                env[w] = static_cast<float>(std::sqrt(e / win));
            }
            ph[k++] = phaseOf(env, sr / win, 2.0);
        }
        double d = (ph[1] - ph[0]) * 180 / kPi - 180;
        d -= 360 * std::round(d / 360);
        worst = std::max(worst, std::abs(d));
        // one-pole bands leak into each other, so only near-antiphase is required
        check(std::abs(d) <= 15.0, "harmonic bands in antiphase", d);

        // DC sits entirely in the low band, so it must swing over the full depth
        Buf dc(static_cast<size_t>(sr), 0.5f);
        render(sr, j, dc, nullptr);
        const auto mm = std::minmax_element(dc.begin() + 4096, dc.end());
        check(*mm.first < 0.001f && *mm.second > 0.499f, "DC follows the low band over the full depth", *mm.first);
    }
    std::printf("harmonic: worst deviation from 180 deg (80 Hz vs 8 kHz envelopes) %.3g deg\n", worst);
}

void testHostPhase() {
    double worst = 0;
    for (double sr : kRates) {
        struct C { const char* name; double bpm, ppq0; bool loop; double ls, le; int seekAt; double seekTo; int tempoAt; double bpm2; };
        const int a = static_cast<int>(sr * 1.3);
        const C cases[] = {
            {"60", 60, 0, false, 0, 0, -1, 0, -1, 0},
            {"120", 120, 0, false, 0, 0, -1, 0, -1, 0},
            {"180", 180, 0, false, 0, 0, -1, 0, -1, 0},
            {"137.3 off-bar", 137.3, 1.37, false, 0, 0, -1, 0, -1, 0},
            {"loop inside block", 137.3, 4.2, true, 4.0, 6.0, -1, 0, -1, 0},
            {"seek", 120, 0.5, false, 0, 0, a, 33.33, -1, 0},
            {"tempo change", 90, 0.25, false, 0, 0, -1, 0, a, 171.0},
        };
        for (const C& c : cases)
            for (double beats : {0.75, 0.5, 2.0 / 3.0}) {
                Job j;
                j.p = make(Tremolo::Standard, Tremolo::Sine, 70.0f);
                j.p.hostSync = true; j.p.noteBeats = static_cast<float>(beats); j.p.rateHz = 13.0f;
                j.host = {sr, c.ppq0, c.bpm, true, c.loop, c.ls, c.le, c.seekAt, c.seekTo, c.tempoAt, c.bpm2 > 0 ? c.bpm2 : 120.0};
                const int n = static_cast<int>(sr * 4);
                for (int block : {512, 4096}) {
                    Buf g(n, 0.5f);
                    render(sr, j, g, nullptr, block);
                    double err = 0;
                    int since = 1 << 30;
                    double prev = j.host.ppqAt(0);
                    int jumps = 0;
                    for (int i = 0; i < n; ++i) {
                        const double q = j.host.ppqAt(i);
                        if (std::abs(q - prev) > 0.01) { since = 0; ++jumps; }
                        prev = q;
                        const double want = 1 - 0.7 * (0.5 - 0.5 * std::cos(2 * kPi * q / static_cast<float>(beats)));
                        if (since++ > static_cast<int>(0.010 * sr) + 1) err = std::max(err, std::abs(2.0 * g[i] - want));
                    }
                    if (c.loop || c.seekAt >= 0) check(jumps > 0, "the scenario really jumps", jumps);
                    worst = std::max(worst, err);
                    check(err <= kHostGainTol, c.name, err);
                }
            }
    }
    std::printf("host phase: worst gain error %.3g\n", worst);
}

void testBlocks() {
    double worstFree = 0, worstHost = 0;
    for (double sr : kRates) {
        const int n = static_cast<int>(sr * 2);
        const Buf inL = noise(n, 3), inR = noise(n, 4);
        for (int mode = 0; mode < 3; ++mode)
            for (int shape = 0; shape < 3; ++shape)
                for (bool sync : {false, true}) {
                    Job j;
                    j.p = make(static_cast<Tremolo::Mode>(mode), static_cast<Tremolo::Shape>(shape), 90.0f, 6.3f);
                    j.p.hostSync = sync; j.p.phaseDeg = 90;
                    j.host.sr = sr; j.host.bpm = 143.0; j.host.ppq0 = 3.1;
                    j.host.looping = sync; j.host.loopStart = 3.0; j.host.loopEnd = 4.7;
                    j.events = {n / 7, n / 3, n / 2, 2 * n / 3};
                    const P base = j.p;
                    const auto ev = j.events;
                    j.automate = [base, ev](int s) {
                        P p = base;
                        if (s >= ev[0]) p.depth = 40;
                        if (s >= ev[1]) p.on = false;
                        if (s >= ev[2]) { p.on = true; p.phaseDeg = 30; }
                        if (s >= ev[3]) p.mode = static_cast<Tremolo::Mode>((base.mode + 1) % 3);
                        return p;
                    };
                    Buf refL = inL, refR = inR;
                    render(sr, j, refL, &refR, 1);
                    for (int block : {64, 512, 4096, 0}) {
                        Buf l = inL, r = inR;
                        render(sr, j, l, &r, block);
                        const double d = std::max(maxDiff(l, refL), maxDiff(r, refR));
                        double& w = sync ? worstHost : worstFree;
                        w = std::max(w, d);
                        check(d <= (sync ? kBlockTol : 0.0), sync ? "block size independence, host" : "block size independence, free", d);
                    }
                }
    }
    std::printf("blocks 1 vs 64/512/4096/random: max diff free %.3g, host %.3g\n", worstFree, worstHost);
}

void testChannelsAndReset() {
    for (double sr : kRates) {
        const Buf in = noise(40000, 5);
        for (int mode = 0; mode < 3; ++mode) {
            Job j;
            j.p = make(static_cast<Tremolo::Mode>(mode), Tremolo::Saw, 85.0f, 5.0f);
            j.p.phaseDeg = 90;
            Buf mono = in, l = in, r = in;
            render(sr, j, mono, nullptr);
            render(sr, j, l, &r);
            check(sameBits(mono, l), "mono equals the left channel of stereo", mode);
            check(sameBits(l, r) == (mode != Tremolo::Stereo), "only Stereo mode separates L and R", mode);

            Tremolo t;
            t.prepare(sr);
            Buf a = in, b = in;
            run(t, j, a, nullptr, 333);
            t.reset();
            run(t, j, b, nullptr, 333);
            check(sameBits(a, b), "identical after reset", mode);
        }
    }
}

double maxJump(const Buf& x, int from, int to) {
    double m = 0;
    for (int i = std::max(1, from); i < std::min<int>(to, x.size()); ++i)
        m = std::max(m, std::abs(static_cast<double>(x[i]) - x[i - 1]));
    return m;
}

struct Transition {
    const char* name;
    std::function<void(P&)> setup, change;
    int repeatBlocks = 1;   // >1: the change is re-applied with a growing fraction (automation)
};

void testClicks() {
    double worst = 0; const char* worstName = "";
    for (double sr : kRates) {
        const int n = static_cast<int>(sr * 1.2);
        const Buf in = sine(n, sr, 197.0);
        std::vector<Transition> list;
        auto add = [&](const char* name, std::function<void(P&)> a, std::function<void(P&)> b) { list.push_back({name, a, b}); };
        for (int m = 0; m < 3; ++m) {
            const auto mode = static_cast<Tremolo::Mode>(m);
            const auto next = static_cast<Tremolo::Mode>((m + 1) % 3);
            for (int s = 0; s < 3; ++s) {
                const auto shape = static_cast<Tremolo::Shape>(s);
                auto base = [mode, shape](P& p) { p = make(mode, shape, 100.0f, 3.1f); p.phaseDeg = 90; };
                add("on", [base](P& p) { base(p); p.on = false; }, [](P& p) { p.on = true; });
                add("off", base, [](P& p) { p.on = false; });
                add("mode", base, [next](P& p) { p.mode = next; });
                add("shape", base, [s](P& p) { p.shape = static_cast<Tremolo::Shape>((s + 1) % 3); });
                add("depth 100->0", base, [](P& p) { p.depth = 0; });
                add("depth 0->100", [base](P& p) { base(p); p.depth = 0; }, [](P& p) { p.depth = 100; });
                add("rate", base, [](P& p) { p.rateHz = 17.0f; });
                add("phase", base, [](P& p) { p.phaseDeg = 180; });
                add("sync", base, [](P& p) { p.hostSync = true; });
                add("note", [base](P& p) { base(p); p.hostSync = true; }, [](P& p) { p.noteBeats = 0.25f; });
            }
        }
        for (const auto& tr : list) {
            P a; tr.setup(a);
            P b = a; tr.change(b);
            Job ja, jb;
            ja.p = a; jb.p = b; ja.host.sr = jb.host.sr = sr; ja.host.playing = jb.host.playing = false;
            Buf sa = in, sb = in;
            render(sr, ja, sa, nullptr); Buf sar = in; { Buf tmp = in; render(sr, ja, tmp, &sar); }
            render(sr, jb, sb, nullptr); Buf sbr = in; { Buf tmp = in; render(sr, jb, tmp, &sbr); }
            const double stat = std::max({maxJump(sa, 1, n), maxJump(sb, 1, n), maxJump(sar, 1, n), maxJump(sbr, 1, n)});
            for (int k = 0; k < 24; ++k) {
                const int at = static_cast<int>(sr * 0.4) + static_cast<int>(k * sr / 3.1 / 24);
                Job j = ja;
                j.events = {at};
                j.automate = [a, b, at](int s) { return s >= at ? b : a; };
                Buf l = in, r = in;
                render(sr, j, l, &r);
                const double ratio = std::max(maxJump(l, at, n), maxJump(r, at, n)) / stat;
                if (ratio > worst) { worst = ratio; worstName = tr.name; }
                check(ratio <= kClickMargin, tr.name, ratio);
            }
        }
        // continuous automation in 64-sample steps: depth, rate, stereo phase
        {
            Job j;
            j.p = make(Tremolo::Stereo, Tremolo::Sine, 100.0f, 4.0f);
            j.host.sr = sr;
            const P base = j.p;
            j.automate = [base, sr](int s) {
                P p = base;
                const double x = s / sr;
                p.depth = static_cast<float>(50 + 50 * std::sin(2 * kPi * 1.7 * x));
                p.rateHz = static_cast<float>(10 + 9.9 * std::sin(2 * kPi * 0.9 * x));
                p.phaseDeg = static_cast<float>(90 + 90 * std::sin(2 * kPi * 2.3 * x));
                return p;
            };
            Buf l = in, r = in;
            render(sr, j, l, &r, 64);
            const double ratio = std::max(maxJump(l, 1, n), maxJump(r, 1, n)) / maxJump(in, 1, n);
            if (ratio > worst) { worst = ratio; worstName = "automation"; }
            check(ratio <= kClickMargin, "continuous automation", ratio);
        }
        // loop and seek phase jumps
        for (int m = 0; m < 3; ++m)
            for (int s = 0; s < 3; ++s) {
                Job j;
                j.p = make(static_cast<Tremolo::Mode>(m), static_cast<Tremolo::Shape>(s), 100.0f);
                j.p.hostSync = true;
                j.host.sr = sr;
                Buf st = in, str = in;
                render(sr, j, st, &str);
                const double stat = std::max(maxJump(st, 1, n), maxJump(str, 1, n));
                j.host.looping = true; j.host.loopStart = 0.0; j.host.loopEnd = 0.95;
                j.host.seekAt = static_cast<int>(sr * 0.71); j.host.seekTo = 0.31;
                Buf l = in, r = in;
                render(sr, j, l, &r);
                const double ratio = std::max(maxJump(l, 1, n), maxJump(r, 1, n)) / stat;
                if (ratio > worst) { worst = ratio; worstName = "loop/seek"; }
                check(ratio <= kClickMargin, "loop/seek jump", ratio);
            }
    }
    std::printf("clicks: worst jump / stationary = %.4g (%s), limit %.3g\n", worst, worstName, kClickMargin);
}

// The gain never leaves [0, 1] while a change is being crossfaded over a moving waveform.
void testNoOvershoot() {
    double lo = 1, hi = 0;
    for (double sr : kRates)
        for (int shape = 0; shape < 3; ++shape) {
            Job j;
            j.p = make(Tremolo::Standard, static_cast<Tremolo::Shape>(shape), 100.0f, 20.0f);
            const P base = j.p;
            j.automate = [base](int s) {
                P p = base;
                p.on = (s / 700) % 2 == 1;
                p.shape = static_cast<Tremolo::Shape>((base.shape + s / 1900) % 3);
                return p;
            };
            Buf g;
            gains(sr, j, static_cast<int>(sr), g);
            const auto mm = std::minmax_element(g.begin(), g.end());
            lo = std::min<double>(lo, *mm.first);
            hi = std::max<double>(hi, *mm.second);
        }
    check(lo >= -1e-6 && hi <= 1 + 1e-6, "gain stays within [0, 1] through transitions", hi);
    std::printf("transition gain range: %.4g .. %.4g\n", lo, hi);
}

void testExtremes() {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const float vals[] = {nan, inf, -inf, -1.0e30f, 1.0e30f, 0.0f, -1.0f, 1.0e-30f};
    bool finite = true;
    double peak = 0;
    for (double sr : {22050.0, 44100.0, 96000.0, 192000.0}) {
        Tremolo t;
        t.prepare(sr);
        std::mt19937 r(9);
        Buf l = noise(512, 6), rr = noise(512, 7);
        for (int it = 0; it < 3000; ++it) {
            P p;
            auto pick = [&] { return vals[r() % 8]; };
            p.on = r() % 4 != 0;
            p.mode = static_cast<Tremolo::Mode>(static_cast<int>(r() % 5));
            p.shape = static_cast<Tremolo::Shape>(static_cast<int>(r() % 5));
            p.hostSync = r() % 2;
            p.rateHz = pick(); p.noteBeats = pick(); p.depth = r() % 2 ? pick() : 100.0f; p.phaseDeg = pick();
            HostTransport h;
            h.playing = r() % 2; h.hasPpq = r() % 2; h.ppq = pick(); h.hasBpm = r() % 2; h.bpm = pick();
            h.looping = r() % 2; h.loopStart = pick(); h.loopEnd = pick();
            Buf a = l, b = rr;
            t.process(a.data(), b.data(), 512, p, h);
            for (size_t i = 0; i < a.size(); ++i) {
                finite &= std::isfinite(a[i]) && std::isfinite(b[i]);
                peak = std::max<double>(peak, std::max(std::abs(a[i]), std::abs(b[i])));
            }
        }
        // a NaN in the audio must not stick in the crossover
        P p = make(Tremolo::Harmonic, Tremolo::Sine, 100.0f);
        Buf a(64, nan), b = noise(4096, 8);
        t.process(a.data(), nullptr, 64, p, {});
        t.process(b.data(), nullptr, 4096, p, {});
        for (float x : b) finite &= std::isfinite(x);
    }
    check(finite, "finite output with extreme and NaN parameters and input");
    check(peak <= 2.0, "bounded output (input peak 0.8)", peak);
    std::printf("extremes: peak %.3g for input peak 0.8\n", peak);

    Tremolo t;
    t.prepare(48000);
    float x = 0.5f;
    t.process(&x, nullptr, 0, make(Tremolo::Standard, Tremolo::Square, 100.0f), {});
    t.process(nullptr, nullptr, 8, make(Tremolo::Standard, Tremolo::Square, 100.0f), {});
    check(x == 0.5f && t.latencySamples() == 0, "empty block untouched; latency 0");
}

void testAllocations() {
    Tremolo t;
    t.prepare(48000);
    Buf a = noise(512, 1), b = noise(512, 2);
    Host host;
    gAllocs = 0;
    gCount = true;
    for (int i = 0; i < 600; ++i) {
        P p = make(static_cast<Tremolo::Mode>(i / 50 % 3), static_cast<Tremolo::Shape>(i / 30 % 3), 100.0f);
        p.hostSync = i % 100 > 50;
        p.on = i % 90 < 80;
        t.process(a.data(), b.data(), 512, p, host.at(i * 512));
    }
    gCount = false;
    check(gAllocs == 0, "0 allocations in process", static_cast<double>(gAllocs.load()));
    std::printf("allocations: %ld\n", gAllocs.load());
}

} // namespace

int main() {
    testTransparent();
    testRate();
    testStereoPhase();
    testDepth();
    testShapes();
    testHarmonic();
    testHostPhase();
    testBlocks();
    testChannelsAndReset();
    testClicks();
    testNoOvershoot();
    testExtremes();
    testAllocations();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
