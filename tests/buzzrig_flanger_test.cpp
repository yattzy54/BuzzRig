// 25-flanger: isolated checks of the Flanger core, measured on its output.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_flanger_test.cpp -o buzzrig_flanger_test
//   buzzrig_flanger_test                 checks, exit code 1 on failure
//   buzzrig_flanger_test --di FILE.wav   level, peak and mono fold-down on a recording (report only)
//   buzzrig_flanger_test --bench         CPU load
#include "buzzrig/dsp/Flanger.h"

#include <atomic>
#include <chrono>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <new>
#include <random>
#include <string>

using buzzrig::Flanger;
using P = Flanger::Params;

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
constexpr double kNotchTol = 0.01;          // relative, Feedback 0 (one pass through the line)
constexpr double kNotchTolFb = 0.03;        // relative, Feedback 50 / 100 (the delay moves while the loop rings)
constexpr double kNotchFloorDb = -30.0;     // first notch, moving, Feedback 0, Mix 100
constexpr double kStaticFloorDb = -40.0;    // Depth 0, any Feedback
constexpr double kPeakGainDb = 12.0;        // any sine, any setting
constexpr double kNoiseLevelDb = 1.0;       // white noise RMS, out / in, whole run
constexpr double kClickMargin = 1.25;       // times the stationary maximum adjacent-sample jump
constexpr double kZeroTailSeconds = 3.0;    // exact zeros after this
constexpr double kFoldLossDb = 3.5;         // white noise, any 100 ms window

const double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr double kPi = std::numbers::pi;

int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.8g)\n", what, v); }
}

using Buf = std::vector<float>;
double db(double g) { return 20.0 * std::log10(g + 1e-30); }

Buf sine(int n, double sr, double f, double amp = 0.5) {
    Buf v(n);
    for (int i = 0; i < n; ++i) v[i] = static_cast<float>(amp * std::sin(2 * kPi * f * i / sr + 0.3));
    return v;
}
Buf noise(int n, unsigned seed) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-0.5f, 0.5f);
    Buf v(n);
    for (auto& x : v) x = d(r);
    return v;
}
P make(float rate, float depth, float fb, float mix = 100.0f) { return {true, rate, depth, fb, mix}; }

using Automation = std::function<P(int)>; // parameters at an absolute sample

// block == 0: random lengths. Blocks are split at `events`, so parameters change at the same sample in every run.
void run(Flanger& f, const Automation& a, Buf& l, Buf* r, int block, const std::vector<int>& events = {}) {
    std::mt19937 rng(77);
    const int total = static_cast<int>(l.size());
    for (int s = 0; s < total;) {
        int n = std::min(total - s, block > 0 ? block : 1 + static_cast<int>(rng() % 3000));
        for (int e : events) if (e > s && e < s + n) n = e - s;
        f.process(l.data() + s, r ? r->data() + s : nullptr, n, a(s));
        s += n;
    }
}
void render(double sr, const P& p, Buf& l, Buf* r = nullptr, int block = 512) {
    Flanger f;
    f.prepare(sr);
    run(f, [&](int) { return p; }, l, r, block);
}
bool same(const Buf& a, const Buf& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}
double maxStep(const Buf& v, int from, int to) {
    double m = 0;
    for (int i = std::max(1, from); i < std::min<int>(to, static_cast<int>(v.size())); ++i)
        m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 1]));
    return m;
}
double rms(const Buf& v, int from, int to) {
    double e = 0;
    for (int i = from; i < to; ++i) e += static_cast<double>(v[i]) * v[i];
    return std::sqrt(e / std::max(1, to - from));
}

// ---- comb -----------------------------------------------------------------------------------------------------

// The documented law, written again here so that the test does not read the delay from the core.
double lawTau(double t, double rate, double depth, double cycles) {
    return 0.0015 * std::exp2(2.0 * depth / 100 / std::sqrt(1 + rate * rate) * std::sin(2 * kPi * (rate * t + cycles)));
}

double magnitude(const Buf& h, double sr, double f) {
    const std::complex<double> step = std::polar(1.0, -2 * kPi * f / sr);
    std::complex<double> z = 1.0, s = 0.0;
    for (float x : h) { s += static_cast<double>(x) * z; z *= step; }
    return std::abs(s);
}
// Deepest point within +-15 % of `around`.
double findNotch(const Buf& h, double sr, double around, double& level) {
    double best = around, lo = around * 0.85, hi = around * 1.15;
    level = 1e9;
    for (int pass = 0; pass < 3; ++pass) {
        const double step = (hi - lo) / 60;
        for (int i = 0; i <= 60; ++i) {
            const double m = magnitude(h, sr, lo + i * step);
            if (m < level) { level = m; best = lo + i * step; }
        }
        lo = best - step; hi = best + step;
    }
    return best;
}

// Impulse response of the running effect for an impulse at sample `at`.
void impulseAt(double sr, const P& p, int at, int len, Buf& l, Buf& r) {
    l.assign(at + len, 0.0f); l[at] = 1.0f; r = l;
    render(sr, p, l, &r);
    l.erase(l.begin(), l.begin() + at);
    r.erase(r.begin(), r.begin() + at);
}

void testComb() {
    std::printf("moving comb, 48 kHz, Rate 0.05 Hz, Depth 100, Feedback 0, Mix 100 (first notch)\n"
                "  LFO    t s   | L tau ms  1/(2tau)  measured   err %%   floor dB | R tau ms  1/(2tau)  measured   err %%\n");
    double worst0 = 0, worstFb = 0, worstFloor = -400;
    for (double sr : kRates)
        for (float rate : {0.05f, 1.0f, 5.0f})
            for (float fb : {0.0f, 50.0f, 100.0f}) {
                if (fb > 0 && rate > 0.05f) continue; // the loop then rings across a moving delay: no single notch
                for (int k = 0; k < 8; ++k) {
                    const double t0 = (k / 8.0 + (rate > 0.5f ? 1 : 0)) / rate;
                    const int at = static_cast<int>(t0 * sr);
                    Buf h[2];
                    impulseAt(sr, make(rate, 100.0f, fb), at, static_cast<int>(sr * (fb > 0 ? 0.25 : 0.02)), h[0], h[1]);
                    double tau[2], got[2], floorDb[2], err[2];
                    for (int c = 0; c < 2; ++c) {
                        // the delay is read when the impulse comes out, i.e. tau later
                        tau[c] = 0.0015;
                        for (int it = 0; it < 30; ++it) tau[c] = lawTau(at / sr + tau[c], rate, 100, c * 0.25);
                        const double want = 1 / (2 * tau[c]);
                        double level;
                        got[c] = findNotch(h[c], sr, want, level);
                        floorDb[c] = db(level);
                        err[c] = got[c] / want - 1;
                        if (fb > 0) {
                            worstFb = std::max(worstFb, std::abs(err[c]));
                            check(std::abs(err[c]) <= kNotchTolFb, "notch at 1/(2 tau), with feedback", err[c]);
                        } else {
                            worst0 = std::max(worst0, std::abs(err[c]));
                            worstFloor = std::max(worstFloor, floorDb[c]);
                            check(std::abs(err[c]) <= kNotchTol, "notch at 1/(2 tau)", err[c]);
                            check(floorDb[c] <= kNotchFloorDb, "moving notch depth", floorDb[c]);
                        }
                    }
                    if (sr == 48000.0 && rate < 0.5f && fb == 0)
                        std::printf("  %3d deg %5.2f | %7.4f  %8.2f  %8.2f  %+6.3f  %8.1f | %7.4f  %8.2f  %8.2f  %+6.3f\n",
                                    k * 45, t0, tau[0] * 1e3, 1 / (2 * tau[0]), got[0], err[0] * 100, floorDb[0],
                                    tau[1] * 1e3, 1 / (2 * tau[1]), got[1], err[1] * 100);
                }
            }
    std::printf("moving notch: worst error %.3g %% (Feedback 0, 0.05/1/5 Hz), %.3g %% (Feedback 50/100, 0.05 Hz);"
                " shallowest %.1f dB\n", worst0 * 100, worstFb * 100, worstFloor);

    double worstStatic = 0, shallow = -400;
    for (double sr : kRates)
        for (float fb : {0.0f, 25.0f, 50.0f, 75.0f, 100.0f}) {
            Buf l, r;
            impulseAt(sr, make(1.0f, 0.0f, fb), 100, static_cast<int>(sr), l, r);
            check(same(l, r), "Depth 0 gives identical channels", sr);
            for (int k = 0; k < 4; ++k) {
                const double want = (2 * k + 1) / 0.003;
                double level;
                const double e = std::abs(findNotch(l, sr, want, level) / want - 1);
                worstStatic = std::max(worstStatic, e);
                shallow = std::max(shallow, db(level));
                check(e <= 0.005, "static notches at (2k+1)/(2 tau)", e);
                check(db(level) <= kStaticFloorDb, "static notch depth at any Feedback", db(level));
            }
        }
    std::printf("static comb: first four notches, worst error %.3g %%, shallowest %.1f dB\n", worstStatic * 100, shallow);
}

// The first output sample of an impulse is the undelayed dry path, for every mix.
void testLatency() {
    for (double sr : kRates)
        for (float mix : {0.0f, 50.0f, 100.0f}) {
            Buf l, r;
            impulseAt(sr, make(0.3f, 60.0f, 40.0f, mix), 1000, 64, l, r);
            const double m = mix / 100, g = std::sqrt(0.5) * std::pow(1 - 0.4 * 0.8, 0.45);
            check(std::abs(l[0] - (1 - m + m * g)) < 1e-6, "dry path has no delay", l[0]);
        }
    check(Flanger().latencySamples() == 0, "reported latency 0");
}

// ---- level and stability --------------------------------------------------------------------------------------

void testStability() {
    double worstSine = -400, atF = 0, atFb = 0, worstNoise = 0, worstNoisePeak = 0;
    for (double sr : kRates) {
        for (float fb : {-1000.0f, -100.0f, 0.0f, 100.0f, 1000.0f})
            for (float depth : {0.0f, 100.0f})
                for (float rate : {0.05f, 1.0f, 5.0f}) {
                    // slow logarithmic sweep 20 Hz .. 20 kHz
                    const int n = static_cast<int>(sr * 12);
                    Buf in(n);
                    double ph = 0;
                    for (int i = 0; i < n; ++i) {
                        in[i] = static_cast<float>(0.5 * std::sin(ph));
                        ph += 2 * kPi * 20 * std::pow(1000.0, static_cast<double>(i) / n) / sr;
                    }
                    Buf l = in, r = in;
                    render(sr, make(rate, depth, fb), l, &r);
                    for (int i = 0; i < n; ++i) {
                        const double g = db(std::max(std::abs(l[i]), std::abs(r[i])) / 0.5);
                        if (g > worstSine) {
                            worstSine = g; atF = 20 * std::pow(1000.0, static_cast<double>(i) / n); atFb = fb;
                        }
                    }
                    Buf a = noise(n, 3);
                    const double ref = rms(a, 0, n);
                    render(sr, make(rate, depth, fb), a);
                    const double lev = db(rms(a, 0, n) / ref);
                    worstNoise = std::max(worstNoise, std::abs(lev));
                    for (float x : a) worstNoisePeak = std::max(worstNoisePeak, std::abs(static_cast<double>(x)) / 0.5);
                    check(std::abs(lev) <= kNoiseLevelDb, "noise level stays within 1 dB", lev);
                }
        // out-of-range feedback, both signs, equals the nearest limit
        Buf x = noise(20000, 4), y = x, z = x, w = x;
        render(sr, make(1, 100, -100), x); render(sr, make(1, 100, 0), y);
        render(sr, make(1, 100, 1e9f), z); render(sr, make(1, 100, 100), w);
        check(same(x, y) && same(z, w), "Feedback is limited on both sides");
    }
    check(worstSine <= kPeakGainDb, "peak gain of a sweep", worstSine);
    check(db(worstNoisePeak) <= kPeakGainDb, "peak gain of noise", db(worstNoisePeak));
    std::printf("sweep: highest peak %+.2f dB at %.0f Hz (Feedback %.0f); noise: level within %.2f dB, peak %+.2f dB\n",
                worstSine, atF, atFb, worstNoise, db(worstNoisePeak));
}

void testTail() {
    double worstZero = 0, worst120 = 0;
    for (double sr : kRates)
        for (float fb : {0.0f, 40.0f, 100.0f})
            for (float depth : {0.0f, 100.0f})
                for (float rate : {0.05f, 0.5f, 5.0f}) {
                    const int burst = static_cast<int>(sr * (rate < 0.1f ? 4.8 : 1.0)), n = burst + static_cast<int>(sr * 4);
                    Buf l = noise(n, 5);
                    std::fill(l.begin() + burst, l.end(), 0.0f);
                    const double ref = rms(l, 0, burst);
                    Buf r = l;
                    render(sr, make(rate, depth, fb), l, &r);
                    int lastLoud = burst, lastAny = burst;
                    bool denormal = false;
                    for (int i = burst; i < n; ++i) {
                        const double a = std::max(std::abs(l[i]), std::abs(r[i]));
                        if (a > ref * 1e-6) lastLoud = i;
                        if (a > 0) lastAny = i;
                        denormal |= std::fpclassify(l[i]) == FP_SUBNORMAL || std::fpclassify(r[i]) == FP_SUBNORMAL;
                    }
                    const double s120 = (lastLoud - burst) / sr, zero = (lastAny - burst) / sr;
                    worst120 = std::max(worst120, s120); worstZero = std::max(worstZero, zero);
                    check(s120 <= Flanger::tailSeconds(fb), "tail is -120 dB within tailSeconds()", s120);
                    check(zero <= kZeroTailSeconds, "tail ends in exact zeros", zero);
                    check(!denormal, "no denormals in the tail");
                }
    std::printf("tail: -120 dB after %.3f s at most (declared %.3f s at Feedback 100), exact zeros after %.3f s\n",
                worst120, Flanger::tailSeconds(100), worstZero);
}

// ---- transparency, blocks, channels ---------------------------------------------------------------------------

void testTransparent() {
    for (double sr : kRates) {
        Buf in = noise(30000, 1), inR = noise(30000, 2);
        in[5] = -0.0f; in[6] = 0.0f; in[7] = 1.0e-42f; in[8] = std::numeric_limits<float>::quiet_NaN();
        for (bool on : {false, true})
            for (bool stereo : {false, true})
                for (float fb : {0.0f, 100.0f}) {
                    P p = make(1, 100, fb, on ? 0.0f : 100.0f);
                    p.on = on;
                    Buf l = in, r = inR;
                    render(sr, p, l, stereo ? &r : nullptr);
                    check(same(l, in) && same(r, inR), on ? "Mix 0 is bit-exact" : "off is bit-exact", sr);
                }
        // exact again after the off fade, and after Mix has glided to 0
        for (bool viaMix : {false, true}) {
            Flanger f;
            f.prepare(sr);
            Buf l = in;
            l[8] = 0.0f;
            const Buf ref = l;
            P p = make(1, 100, 100);
            f.process(l.data(), nullptr, 5000, p);
            if (viaMix) p.mix = 0; else p.on = false;
            f.process(l.data() + 5000, nullptr, 25000, p);
            const int done = 5000 + static_cast<int>(sr * (viaMix ? 0.25 : 0.015)) + 2;
            check(std::memcmp(l.data() + done, ref.data() + done, (30000 - done) * sizeof(float)) == 0,
                  viaMix ? "exact input after Mix reaches 0" : "exact input after the off fade", sr);
        }
    }
}

void testBlocksAndChannels() {
    for (double sr : kRates) {
        const int n = static_cast<int>(sr);
        const std::vector<int> ev = {n / 5, n / 3, n / 2, n * 2 / 3, n * 4 / 5};
        const Automation a = [&](int s) {
            if (s < ev[0]) return make(0.3f, 60, 40, 70);
            if (s < ev[1]) return make(5, 100, 100, 100);
            if (s < ev[2]) return P{};
            if (s < ev[3]) return make(1, 100, 0, 100);
            if (s < ev[4]) return make(1, 0, 80, 0);
            return make(0.05f, 100, 100, 50);
        };
        const Buf inL = noise(n, 11), inR = noise(n, 12);
        Flanger f;
        f.prepare(sr);
        Buf l1 = inL, r1 = inR;
        run(f, a, l1, &r1, 1, ev);
        for (int block : {64, 512, 4096, 0}) {
            f.reset();
            Buf l = inL, r = inR;
            run(f, a, l, &r, block, ev);
            check(same(l, l1) && same(r, r1), "block size (and reset) do not change the output", block);
        }
        f.reset();
        Buf m = inL;
        run(f, a, m, nullptr, 512, ev);
        check(same(m, l1), "mono equals the left channel", sr);
    }
}

// ---- transitions ----------------------------------------------------------------------------------------------

void testClicks() {
    struct Case { const char* name; P a, b; };
    P off = make(1, 100, 100); off.on = false;
    P offTyp = make(0.3f, 60, 40, 70); offTyp.on = false;
    const Case cases[] = {
        {"on/off, extreme", make(1, 100, 100), off},
        {"on/off, typical", make(0.3f, 60, 40, 70), offTyp},
        {"mix 0/100", make(1, 60, 60, 0), make(1, 60, 60, 100)},
        {"feedback 0/100", make(1, 60, 0), make(1, 60, 100)},
        {"depth 0/100", make(1, 0, 60), make(1, 100, 60)},
        {"rate 0.05/5", make(0.05f, 100, 60), make(5, 100, 60)},
    };
    double worst = 0;
    const char* where = "";
    for (double sr : kRates)
        for (double freq : {82.4, 197.0, 1013.0})
            for (const Case& c : cases) {
                const int period = static_cast<int>(sr * 0.21), n = period * 24;
                // The source starts smoothly: its own first step would otherwise pass through the line, hide real
                // clicks in the stationary reference and be mistaken for a transition.
                Buf in = sine(n, sr, freq);
                const int soft = static_cast<int>(sr * 0.05);
                for (int i = 0; i < soft; ++i) in[i] *= static_cast<float>(0.5 - 0.5 * std::cos(kPi * i / soft));
                double still = maxStep(in, 0, n);
                for (const P& p : {c.a, c.b}) {
                    // every delay the LFO can visit: a slow full sweep and the setting itself
                    P slow = p;
                    slow.rateHz = 0.2f; // one full LFO cycle in the 5 s of the run
                    slow.depth = std::max(c.a.depth, c.b.depth);
                    for (const P& q : {p, slow}) {
                        Buf s = in, sR = in;
                        render(sr, q, s, &sR);
                        still = std::max({still, maxStep(s, 1, n), maxStep(sR, 1, n)});
                    }
                }
                std::vector<int> ev;
                for (int k = 1; k < 24; ++k) ev.push_back(k * period + k * 37);
                Buf l = in, r = in;
                Flanger f;
                f.prepare(sr);
                run(f, [&](int s) {
                    int k = 0;
                    for (int e : ev) k += s >= e;
                    return k % 2 ? c.b : c.a;
                }, l, &r, 512, ev);
                const double ratio = std::max(maxStep(l, 1, n), maxStep(r, 1, n)) / still;
                if (ratio > worst) { worst = ratio; where = c.name; }
                check(ratio <= kClickMargin, c.name, ratio);
            }
    std::printf("transitions: worst jump %.3f x stationary (%s)\n", worst, where);
}

// ---- mono fold-down -------------------------------------------------------------------------------------------

struct Fold { double mean, worst, at; };
// Level of (L + R) / 2 against the mean power of L and R; windows below -60 dBFS are skipped.
Fold foldLoss(const Buf& l, const Buf& r, double sr) {
    const int win = static_cast<int>(sr * 0.1);
    double eM = 0, eS = 0;
    Fold f{0, 0, 0};
    for (int s = 0; s + win <= static_cast<int>(l.size()); s += win) {
        double m = 0, st = 0;
        for (int i = s; i < s + win; ++i) {
            const double a = l[i], b = r[i];
            m += 0.25 * (a + b) * (a + b);
            st += 0.5 * (a * a + b * b);
        }
        eM += m; eS += st;
        if (st / win < 1e-6) continue;
        const double loss = 10 * std::log10((m + 1e-30) / st);
        if (loss < f.worst) f = {0, loss, s / sr};
    }
    f.mean = 10 * std::log10((eM + 1e-30) / (eS + 1e-30));
    return f;
}

void testFoldDown() {
    for (float fb : {0.0f, 40.0f, 100.0f}) {
        double worst = 0, mean = 0;
        for (double sr : kRates) {
            Buf l = noise(static_cast<int>(sr * 10), 21), r = l;
            render(sr, make(0.3f, 100, fb), l, &r);
            const Fold f = foldLoss(l, r, sr);
            worst = std::min(worst, f.worst); mean = std::min(mean, f.mean);
            check(-f.worst <= kFoldLossDb, "mono fold-down of noise", f.worst);
        }
        // spectrum at eight LFO positions: how much of 80 Hz .. 8 kHz falls below -20 dB, left alone and folded
        int deepL = 0, deepM = 0, total = 0;
        double lowL = 1e9, lowM = 1e9;
        for (int k = 0; k < 8; ++k) {
            Buf l, r;
            impulseAt(48000, make(0.05f, 100, fb), static_cast<int>(k * 2.5 * 48000), 12000, l, r);
            Buf m = l;
            for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (l[i] + r[i]);
            for (double f = 80; f < 8000; f *= 1.004) {
                const double a = magnitude(l, 48000, f), b = magnitude(m, 48000, f);
                lowL = std::min(lowL, a); lowM = std::min(lowM, b);
                deepL += a < 0.1; deepM += b < 0.1; ++total;
            }
        }
        check(deepM <= deepL, "fold-down has no more deep notches than one channel", deepM);
        std::printf("fold-down, Feedback %3.0f: noise mean %.2f dB, worst 100 ms %.2f dB; below -20 dB: left %.2f %%,"
                    " mono %.2f %%; deepest left %.1f dB, mono %.1f dB\n",
                    fb, mean, worst, 100.0 * deepL / total, 100.0 * deepM / total, db(lowL), db(lowM));
    }
}

// ---- robustness -----------------------------------------------------------------------------------------------

void testExtremes() {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const float vals[] = {nan, inf, -inf, -1.0e30f, 1.0e30f, 0.0f, -1.0f, 1.0e-30f, 100.0f};
    bool finite = true, recovered = true;
    for (double sr : {0.0, 8000.0, 22050.0, 44100.0, 96000.0, 192000.0}) {
        Flanger f;
        f.prepare(sr);
        std::mt19937 r(9);
        const Buf in = noise(512, 6);
        for (int it = 0; it < 2000; ++it) {
            auto pick = [&] { return vals[r() % 9]; };
            const P p{r() % 5 != 0, pick(), pick(), pick(), pick()};
            Buf a = in, b = in;
            f.process(a.data(), b.data(), 512, p);
            for (int i = 0; i < 512; ++i) finite &= std::isfinite(a[i]) && std::isfinite(b[i]);
        }
        // bad samples in the audio must not stay in the loop
        f.reset();
        const P p = make(1, 100, 100);
        for (float bad : {nan, inf, -inf, std::numeric_limits<float>::max()}) {
            Buf a(64, bad), z(static_cast<size_t>(std::max(8000.0, sr) * 3), 0.0f);
            f.process(a.data(), nullptr, 64, p);
            f.process(z.data(), nullptr, static_cast<int>(z.size()), p);
            for (float x : a) finite &= std::isfinite(x);
            for (float x : z) finite &= std::isfinite(x);
            recovered &= std::abs(z.back()) < 1e-6f;
        }
    }
    check(finite, "finite output with extreme and NaN parameters and input");
    check(recovered, "silence again after NaN / Inf / FLT_MAX input");

    Flanger f;
    float x = 0.5f;
    f.process(&x, nullptr, 1, make(1, 100, 100)); // not prepared
    f.prepare(48000);
    f.process(&x, nullptr, 0, make(1, 100, 100));
    f.process(nullptr, nullptr, 8, make(1, 100, 100));
    check(x == 0.5f, "unprepared, empty and null blocks are ignored");
}

void testAllocations() {
    Flanger f;
    f.prepare(48000);
    const Buf in = noise(512, 1);
    Buf a = in, b = in;
    gAllocs = 0;
    gCount = true;
    for (int i = 0; i < 600; ++i) {
        std::copy(in.begin(), in.end(), a.begin());
        P p = make(static_cast<float>(i % 6), static_cast<float>(i % 101), static_cast<float>(i % 90));
        p.on = i % 90 < 80;
        f.process(a.data(), b.data(), 512, p);
        if (i == 300) f.reset();
    }
    gCount = false;
    check(gAllocs == 0, "0 allocations in process and reset", static_cast<double>(gAllocs.load()));
    std::printf("allocations: %ld\n", gAllocs.load());
}

// ---- recordings and CPU ---------------------------------------------------------------------------------------

struct Setting { const char* name; P p; };
const Setting kSettings[] = {
    {"default 0.3/60/40/70", make(0.3f, 60, 40, 70)},
    {"slow 0.1/80/20/50", make(0.1f, 80, 20, 50)},
    {"no fb 0.3/100/0/100", make(0.3f, 100, 0, 100)},
    {"static 0.3/0/100/100", make(0.3f, 0, 100, 100)},
    {"max 0.05/100/100/100", make(0.05f, 100, 100, 100)},
    {"max 5/100/100/100", make(5, 100, 100, 100)},
};

bool readWav(const char* path, Buf& out, double& sr) {
    std::ifstream f(path, std::ios::binary);
    const std::vector<unsigned char> d((std::istreambuf_iterator<char>(f)), {});
    if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) != 0) return false;
    auto u16 = [&](size_t i) { return static_cast<unsigned>(d[i] | d[i + 1] << 8); };
    auto u32 = [&](size_t i) { return u16(i) | static_cast<std::uint32_t>(u16(i + 2)) << 16; };
    unsigned tag = 0, ch = 0, bits = 0;
    for (size_t i = 12; i + 8 <= d.size();) {
        const size_t size = u32(i + 4), body = i + 8;
        if (std::memcmp(&d[i], "fmt ", 4) == 0 && body + 26 <= d.size()) {
            tag = u16(body); ch = u16(body + 2); sr = u32(body + 4); bits = u16(body + 14);
            if (tag == 0xFFFE) tag = u16(body + 24);
        } else if (std::memcmp(&d[i], "data", 4) == 0 && ch > 0 && bits >= 16) {
            const size_t frame = ch * bits / 8, end = std::min(d.size(), body + size);
            for (size_t k = body; k + frame <= end; k += frame) { // first channel
                if (tag == 3 && bits == 32) { float v; std::memcpy(&v, &d[k], 4); out.push_back(v); }
                else {
                    std::uint32_t v = 0;
                    for (unsigned b = 0; b < bits / 8; ++b) v |= static_cast<std::uint32_t>(d[k + b]) << (32 - bits + 8 * b);
                    out.push_back(static_cast<float>(static_cast<std::int32_t>(v) / 2147483648.0));
                }
            }
            return !out.empty();
        }
        i = body + size + (size & 1);
    }
    return false;
}

int reportDi(const char* path) {
    Buf in;
    double sr = 0;
    if (!readWav(path, in, sr)) { std::printf("cannot read %s\n", path); return 2; }
    const int n = static_cast<int>(in.size()), win = static_cast<int>(sr * 0.1);
    double peak = 0;
    for (float x : in) peak = std::max(peak, std::abs(static_cast<double>(x)));
    std::printf("%s: %.0f Hz, %.1f s, RMS %.2f dBFS, peak %.2f dBFS\n", path, sr, n / sr, db(rms(in, 0, n)), db(peak));
    std::printf("  rate/depth/fb/mix        level L   level R   peak    max 100 ms   fold mean  fold worst\n");
    for (const Setting& s : kSettings) {
        Buf l = in, r = in;
        render(sr, s.p, l, &r);
        double pk = 0, hot = -400;
        for (int i = 0; i < n; ++i) pk = std::max<double>(pk, std::max(std::abs(l[i]), std::abs(r[i])));
        for (int i = 0; i + win <= n; i += win) {
            const double ref = rms(in, i, i + win);
            if (ref > 1e-3) hot = std::max(hot, db(std::max(rms(l, i, i + win), rms(r, i, i + win)) / ref));
        }
        const Fold f = foldLoss(l, r, sr);
        std::printf("  %-22s %+7.2f  %+7.2f  %+7.2f  %+7.2f dB  %+7.2f  %+7.2f at %.1f s\n", s.name,
                    db(rms(l, 0, n) / rms(in, 0, n)), db(rms(r, 0, n) / rms(in, 0, n)), db(pk / peak), hot, f.mean,
                    f.worst, f.at);
    }
    return 0;
}

int bench() {
    for (double sr : {48000.0, 96000.0})
        for (int block : {64, 512}) {
            Flanger f;
            f.prepare(sr);
            const Buf in = noise(block, 1);
            Buf l = in, r = in;
            const int blocks = static_cast<int>(sr * 20 / block);
            double best = 1e9;
            for (int rep = 0; rep < 5; ++rep) {
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < blocks; ++i) {
                    std::copy(in.begin(), in.end(), l.begin());
                    std::copy(in.begin(), in.end(), r.begin());
                    f.process(l.data(), r.data(), block, make(0.3f, 100, 100));
                }
                best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
            }
            std::printf("%.0f Hz, block %d, stereo: %.3f %% of one core\n", sr, block, 100 * best * sr / (blocks * block));
        }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--di") return reportDi(argv[2]);
    if (argc == 2 && std::string(argv[1]) == "--bench") return bench();
    testComb();
    testLatency();
    testStability();
    testTail();
    testTransparent();
    testBlocksAndChannels();
    testClicks();
    testFoldDown();
    testExtremes();
    testAllocations();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
