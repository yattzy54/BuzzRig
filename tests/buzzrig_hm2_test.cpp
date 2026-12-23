// 21-hm2: checks of the HM-2 style core, measured on its output only.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_hm2_test.cpp -o buzzrig_hm2_test        (add --bench for the CPU figure)
// The reference rows are measurements of Swedish Chainsaw (Helix Stadium Native 1.3.3) at knob positions that no fit has seen.
// The two regression cases below do not replace the full H3 and H5 grids (still FAIL, see 21-hm2-fit.md).
#include "buzzrig/dsp/Hm2Drive.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <numbers>
#include <random>
#include <vector>

using buzzrig::Hm2Drive;
using P = Hm2Drive::Parameters;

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

// Limits from 21-hm2.md, written before the core.
constexpr double kFrTolDb = 1.5, kLevelTolDb = 1.5, kThdTolDb = 3.0, kAliasMaxDbc = -40.0, kRateTolDb = 0.5;
constexpr double kClickMargin = 1.25;  // times the largest stationary step
constexpr double kPi = std::numbers::pi;
constexpr int kLat = Hm2Drive::kLatencySamples;

int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.8g)\n", what, v); }
}

using Buf = std::vector<float>;
Buf sine(int n, double sr, double f, double amp) {
    Buf v(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) v[static_cast<std::size_t>(i)] = static_cast<float>(amp * std::sin(2 * kPi * f * i / sr));
    return v;
}
Buf noise(int n, unsigned seed, float amp) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-amp, amp);
    Buf v(static_cast<std::size_t>(n));
    for (auto& x : v) x = d(r);
    return v;
}
void feed(Hm2Drive& d, Buf& l, Buf* r, int block, int from = 0, int to = -1) {  // block 0: random lengths
    std::mt19937 rng(77);
    const int end = to < 0 ? static_cast<int>(l.size()) : to;
    for (int s = from; s < end;) {
        const int n = std::min(end - s, block > 0 ? block : 1 + static_cast<int>(rng() % 3000));
        float* ch[2] = {l.data() + s, r ? r->data() + s : nullptr};
        d.process(ch, r ? 2 : 1, n);
        s += n;
    }
}
Buf render(const P& p, double sr, Buf x, int block = 512) {
    Hm2Drive d;
    d.setParameters(p);
    d.prepare(sr);
    feed(d, x, nullptr, block);
    return x;
}
bool same(const Buf& a, const Buf& b) { return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0; }
double db(double v) { return 20.0 * std::log10(std::max(v, 1e-15)); }
double bin(const Buf& y, int from, int n, double w, bool hann = false) {
    std::complex<double> s = 0;
    for (int i = 0; i < n; ++i)
        s += static_cast<double>(y[static_cast<std::size_t>(from + i)]) * (hann ? 1.0 - std::cos(2 * kPi * i / n) : 1.0) * std::polar(1.0, -w * i);
    return std::abs(s) * 2.0 / n;
}
double maxStep(const Buf& y, int from, int to) {
    double m = 0;
    for (int i = from + 1; i < to; ++i) m = std::max(m, std::abs(static_cast<double>(y[static_cast<std::size_t>(i)]) - y[static_cast<std::size_t>(i - 1)]));
    return m;
}

constexpr double kFrHz[9] = {60, 120, 230, 500, 1000, 1500, 3000, 6000, 10000};
constexpr double kToneHz[3] = {180, 900, 2600};
constexpr double kInDb[4] = {-62, -46, -30, -14};
// drive, bass, treble, level | small-signal gain in dB at kFrHz | for each tone, for each input level: fundamental dBFS, THD dBc
constexpr double kRef[8][37] = {
    {0.04, 0.72, 0.38, 0.45, -0.4, 4.92, 3.71, 1.36, 0.12, -0.1, -0.35, -2.91, -7.71, -57.58, -113.72, -43.05, -22.41, -37.41, -15.48, -36.83, -11.85, -61.77, -134.48, -47.8, -17.09, -42.99, -8.96, -42.66, -5.78, -62.22, -146.39, -47.84, -16.73, -42.45, -8.64, -41.98, -5.67},
    {0.22, 0.93, 0.88, 0.58, 19.01, 27.9, 25.12, 33, 40.22, 38.48, 29.19, 18.49, 9.04, -37.71, -17.21, -31.12, -3.48, -30.24, 0.84, -30.6, 2.04, -24.48, -21.25, -19.52, -17.59, -19.11, -13.29, -19.4, -11.13, -32.17, -24.92, -26.28, -18.51, -25.63, -15.11, -25.87, -14.01},
    {0.38, 0.15, 0.17, 0.33, -7.47, -0.53, 7.34, 6.25, 2.08, 2.61, 6.02, 4.43, -1.28, -57.77, -19.78, -51.89, -13.68, -51.15, -10.21, -51.52, -7.9, -61.91, -13.12, -57.52, -3.03, -57.22, 0, -57.5, 0.84, -58.13, -12.81, -52.85, -3.91, -52.33, -1.06, -52.57, -0.88},
    {0.57, 0.56, 0.93, 0.62, 15.59, 24.66, 30.07, 37.65, 47.03, 43.26, 32.68, 22.04, 12.71, -35.82, -11.83, -30.97, 0.5, -30.43, 3.96, -30.79, 4.87, -19.59, -22.64, -15.99, -19.78, -15.81, -15.54, -16.09, -13.47, -29.75, -22.71, -25.4, -17.39, -25.02, -14.52, -25.26, -13.61},
    {0.62, 0.97, 0.82, 0.52, 21.29, 30.53, 27.36, 34.08, 39.1, 38.21, 30.65, 20.04, 10.4, -36.74, -14.01, -32.38, -4.26, -31.91, -1.47, -32.28, -0.46, -27.35, -18.25, -24.13, -14.67, -24, -11.26, -24.27, -9.52, -32.49, -21.95, -28.59, -17.08, -28.27, -14.35, -28.5, -13.4},
    {0.72, 0.3, 0.45, 0.72, 14.17, 22.93, 29.54, 32.6, 32.95, 32.72, 31.08, 25.5, 17.9, -38.03, -13.37, -34.49, -7.04, -34.16, -4.8, -34.53, -3.47, -34.4, -13.24, -31.82, -8.06, -31.77, -6.04, -32.04, -5.13, -34.52, -14.05, -31.37, -8.75, -31.16, -6.69, -31.39, -6.3},
    {0.88, 0.85, 0.12, 0.38, 17.8, 26.97, 23.32, 17.35, 9.99, 10.98, 15.94, 14.35, 8.06, -42.72, -23.96, -40.16, -21.21, -39.99, -18.15, -40.36, -15.43, -58.88, -4.58, -57.07, 0.92, -57.1, 2.24, -57.37, 2.88, -52.95, -5.84, -50.71, -1.42, -50.61, 0.14, -50.82, 0.19},
    {0.96, 0.08, 0.78, 0.68, 11.23, 21.9, 35.81, 44.59, 48.98, 48.47, 42.16, 31.26, 20.64, -36.57, -2.71, -34.31, 3.05, -34.19, 4.57, -34.56, 5.37, -22.17, -14.86, -20.59, -12.25, -20.65, -9.87, -20.91, -8.44, -25.34, -18.66, -23.38, -15.53, -23.3, -13.66, -23.5, -12.92},
};

P refParams(const double* r) {
    P p;
    p.drive = static_cast<float>(r[0]); p.bass = static_cast<float>(r[1]); p.treble = static_cast<float>(r[2]); p.level = static_cast<float>(r[3]);
    return p;
}

double smallGainDb(const P& p, double sr, double hz) {
    static Buf y; static P last; static double lastSr = 0;
    if (lastSr != sr || std::memcmp(&last, &p, sizeof(float) * 4) != 0) {
        Buf x(static_cast<std::size_t>(sr), 0.0f);
        x[0] = 1.0e-5f;
        y = render(p, sr, x); last = p; lastSr = sr;
    }
    const int n = static_cast<int>(y.size());
    return db(bin(y, 0, n, 2 * kPi * hz / sr) * n / 2.0 / 1.0e-5);
}

void reference() {
    double wf = 0, wl = 0, wt = 0;
    for (const auto& r : kRef) {
        const P p = refParams(r);
        for (int i = 0; i < 9; ++i) wf = std::max(wf, std::abs(smallGainDb(p, 48000, kFrHz[i]) - r[4 + i]));
        for (int t = 0; t < 3; ++t) for (int l = 0; l < 4; ++l) {
            const double f = kToneHz[t];
            const Buf y = render(p, 48000, sine(24000, 48000, f, std::pow(10.0, kInDb[l] / 20)));
            const double h1 = bin(y, 19200, 4800, 2 * kPi * f / 48000);
            double e = 0;
            for (int k = 2; k <= 9 && k * f < 16000; ++k) { const double h = bin(y, 19200, 4800, 2 * kPi * k * f / 48000); e += h * h; }
            const double* q = r + 13 + 2 * (4 * t + l);
            wl = std::max(wl, std::abs(db(h1) - q[0]));
            if (q[1] > -40) wt = std::max(wt, std::abs(db(std::sqrt(e) / h1) - q[1]));
        }
    }
    std::printf("held-out: response %.2f dB, fundamental %.2f dB, THD %.2f dB\n", wf, wl, wt);
    check(wf <= kFrTolDb, "H1 small-signal response", wf);
    check(wl <= kLevelTolDb, "H2 fundamental", wl);
    check(wt <= kThdTolDb, "H4 THD", wt);
}

// Swedish Chainsaw, second held-out set (w), 21-hm2-compare.py. Check every
// reported line in each case, relative to the strongest input tone at the output.
void clippingRegression() {
    constexpr double rad = 2 * kPi / 48000;
    auto amplitude = [](const Buf& y, int hz) { return bin(y, 6720 + kLat, 4800, rad * hz); };
    const Buf tone = render(refParams(kRef[3]), 48000, sine(12000, 48000, 180, std::pow(10., -30. / 20)));
    constexpr double harmonics[]{.28095603, .67084926, .61369792, .62916523, .93286988, .20760406, .52121899, .03281254};
    const double fundamental = amplitude(tone, 180);
    for (int h = 2; h <= 9; ++h) {
        const double e = std::abs(amplitude(tone, 180 * h) / fundamental - harmonics[h - 2]);
        check(e <= .06, "H3 180 Hz at -30 dBFS", e);
    }

    Buf pair = sine(12000, 48000, 440, .005);
    const Buf other = sine(12000, 48000, 560, .005);
    for (std::size_t i = 0; i < pair.size(); ++i) pair[i] += other[i];
    const Buf imd = render(refParams(kRef[6]), 48000, pair);
    const double norm = std::max(amplitude(imd, 440), amplitude(imd, 560));
    constexpr int hz[]{120, 1000, 320, 680};
    constexpr double products[]{.46415626, .03786034, .43524480, .19946743};
    for (int j = 0; j < 4; ++j) {
        const double e = std::abs(amplitude(imd, hz[j]) / norm - products[j]);
        check(e <= .06, "H5 440/560 Hz at -40 dBFS", e);
    }
}

void aliasing() {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const int n = static_cast<int>(sr) / 2;
        const Buf y = render(P{}, sr, sine(2 * n, sr, 7310, std::pow(10.0, -12.0 / 20)));
        double total = 0, tone = 0, mean = 0;
        for (int i = 0; i < n; ++i) mean += y[static_cast<std::size_t>(n / 2 + i)];
        mean /= n;
        for (int i = 0; i < n; ++i) { const double v = (y[static_cast<std::size_t>(n / 2 + i)] - mean); total += v * v; }
        total /= n;
        // 7310 Hz has a whole number of periods in the half-second window, so harmonics and residue are orthogonal
        double first = 0;
        for (int k = 1; k * 7310 < sr / 2; ++k) { const double h = bin(y, n / 2, n, 2 * kPi * 7310 * k / sr); tone += h * h / 2; if (k == 1) first = h * h / 2; }
        const double r = 10 * std::log10(std::max(total - tone, 1e-30) / first);
        std::printf("aliasing %.0f Hz: %.1f dBc\n", sr, r);
        check(r <= kAliasMaxDbc, "H6 aliasing", r);
    }
}

void rates() {
    double w = 0;
    for (const auto& r : kRef) for (const double f : {100.0, 400.0, 1100.0, 3000.0, 8000.0}) {
        const double a = smallGainDb(refParams(r), 48000, f);
        w = std::max({w, std::abs(smallGainDb(refParams(r), 44100, f) - a), std::abs(smallGainDb(refParams(r), 96000, f) - a)});
    }
    std::printf("44.1/96 vs 48 kHz: %.2f dB\n", w);
    check(w <= kRateTolDb, "H8 sample rate", w);
}

void blocks() {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const Buf a = noise(20000, 1, 0.3f), b = noise(20000, 2, 0.05f);
        P p; p.drive = 0.7f; p.bass = 0.8f; p.treble = 0.9f;
        Buf l0 = a, r0 = b;
        Hm2Drive d; d.setParameters(p); d.prepare(sr);
        const auto automated = [&](Buf& l, Buf* r, int block) {
            d.setParameters(p); d.reset();
            feed(d, l, r, block, 0, 9001);
            P q = p; q.drive = 0.2f; q.bass = 0.1f; q.level = 0.8f;
            d.setParameters(q);
            feed(d, l, r, block, 9001, 15003);
            q.bypass = true; d.setParameters(q);
            feed(d, l, r, block, 15003);
        };
        automated(l0, &r0, 512);
        for (const int block : {1, 64, 4096, 0}) {
            Buf l = a, r = b;
            automated(l, &r, block);
            check(same(l, l0) && same(r, r0), "block split and reset are bit-exact", block);
        }
        Buf m = a;
        automated(m, nullptr, 64);
        check(same(m, l0), "mono equals the left channel", sr);
        Buf e = a, f = a;
        automated(e, &f, 64);
        check(same(e, f), "equal inputs give equal channels", sr);
        check(!same(l0, r0), "channels are independent", sr);
    }
}

void bypass() {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const Buf x = noise(12000, 5, 0.9f);
        P p; p.bypass = true;
        const Buf y = render(p, sr, x);
        bool ok = true;
        for (std::size_t i = 0; i < x.size(); ++i) ok &= y[i] == (i < kLat ? 0.0f : x[i - kLat]);
        check(ok, "bypass is the input delayed by latencySamples(), bit-exact", sr);
        // off -> on -> off: the dry path must come back bit-exact
        Hm2Drive d; d.setParameters(p); d.prepare(sr);
        Buf z = noise(30000, 6, 0.4f); const Buf in = z;
        feed(d, z, nullptr, 256, 0, 5000);
        d.setParameters(P{}); feed(d, z, nullptr, 256, 5000, 15000);
        d.setParameters(p); feed(d, z, nullptr, 256, 15000);
        ok = true;
        for (std::size_t i = 15000 + static_cast<std::size_t>(0.02 * sr); i < z.size(); ++i) ok &= z[i] == in[i - kLat];
        check(ok, "dry path after switching off", sr);
    }
    // causality of the wet path
    Buf x(4000, 0.0f); x[100] = 1.0e-4f;
    P p; p.treble = 1.0f;
    const Buf y = render(p, 48000, x);
    double before = 0, peak = 0;
    for (std::size_t i = 0; i < y.size(); ++i) { if (i < 100) before = std::max(before, std::abs(static_cast<double>(y[i]))); peak = std::max(peak, std::abs(static_cast<double>(y[i]))); }
    check(before == 0.0 && peak > 0.0, "nothing before the impulse", before);
}

void robustness() {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    Hm2Drive d; P p; p.drive = 1; p.bass = 1; p.treble = 1; p.level = 1;
    d.setParameters(p); d.prepare(48000);
    Buf x = noise(4000, 9, 0.5f);
    x[100] = nan; x[200] = inf; x[300] = -inf; x[400] = 1e30f; x[401] = -1e30f; x[500] = std::numeric_limits<float>::denorm_min();
    feed(d, x, nullptr, 64);
    bool ok = true; double peak = 0;
    for (const float v : x) { ok &= std::isfinite(v); peak = std::max(peak, std::abs(static_cast<double>(v))); }
    check(ok && peak < 4.0, "bad input stays finite and bounded", peak);
    Buf a(240000, 0.0f), t = sine(48000, 48000, 220, 0.1), u = t;
    feed(d, a, nullptr, 512);
    feed(d, t, nullptr, 512);
    Hm2Drive f; f.setParameters(p); f.prepare(48000); feed(f, u, nullptr, 512);
    double e = 0;
    for (std::size_t i = 0; i < t.size(); ++i) e = std::max(e, std::abs(static_cast<double>(t[i]) - u[i]));
    check(e < 1e-6, "state recovers after bad input", e);
    P bad; bad.drive = nan; bad.bass = inf; bad.treble = -5; bad.level = 7;
    ok = true;
    for (const float v : render(bad, 48000, sine(4800, 48000, 220, 0.1))) ok &= std::isfinite(v);
    check(ok, "bad parameters");
    check(d.latencySamples() == 4, "latency");
}

void silenceAndTail() {
    bool zero = true;
    for (const float v : render(P{}, 48000, Buf(20000, 0.0f))) zero &= v == 0.0f;
    check(zero, "silence in, silence out");
    P p; p.drive = 1; p.bass = 1; p.treble = 1; p.level = 1;
    for (const double sr : {44100.0, 96000.0}) {
        Buf x = noise(static_cast<int>(6 * sr), 3, 0.5f);
        std::fill(x.begin() + static_cast<long>(sr), x.end(), 0.0f);
        const Buf y = render(p, sr, x);
        double at1 = 0, late = 0; bool sub = false;
        for (std::size_t i = static_cast<std::size_t>(2 * sr); i < y.size(); ++i) {
            const double v = std::abs(static_cast<double>(y[i]));
            at1 = std::max(at1, v);
            if (i > static_cast<std::size_t>(5.5 * sr)) late = std::max(late, v);
            sub |= std::fpclassify(y[i]) == FP_SUBNORMAL && i > static_cast<std::size_t>(5.5 * sr);
        }
        std::printf("tail %.0f Hz: 1 s after the end %.1f dBFS\n", sr, db(at1));
        check(late == 0.0 && !sub, "tail reaches exact zero", late);
    }
}

void clicks() {
    // Sweeps every knob and toggles bypass on a 110 Hz tone; the largest step may not exceed the stationary one at either end.
    const Buf x = sine(48000, 48000, 110, 0.2);
    const auto steady = [&](const P& p) { const Buf y = render(p, 48000, x); return maxStep(y, 24000, 48000); };
    const auto run = [&](const P& a, const P& b, const char* what) {
        const double limit = kClickMargin * std::max(steady(a), steady(b));
        for (const int at : {24000, 24111, 24219, 24330}) {
            Hm2Drive d; d.setParameters(a); d.prepare(48000);
            Buf y = x;
            feed(d, y, nullptr, 64, 0, at);
            d.setParameters(b);
            feed(d, y, nullptr, 64, at);
            check(maxStep(y, at - 1, 48000) <= limit, what, maxStep(y, at - 1, 48000) / limit);
        }
    };
    P a, b;
    b.bypass = true; run(a, b, "click: off"); run(b, a, "click: on");
    a = P{}; b = P{}; a.drive = 0; b.drive = 1; run(a, b, "click: drive up"); run(b, a, "click: drive down");
    a = P{}; b = P{}; a.bass = 0; b.bass = 1; run(a, b, "click: bass up"); run(b, a, "click: bass down");
    a = P{}; b = P{}; a.treble = 0; b.treble = 1; run(a, b, "click: treble up"); run(b, a, "click: treble down");
    a = P{}; b = P{}; a.level = 0; b.level = 1; run(a, b, "click: level up"); run(b, a, "click: level down");
    // after a jump the output settles to what a fresh instance gives
    Hm2Drive d; d.setParameters(a); d.prepare(48000);
    Buf y = x; feed(d, y, nullptr, 64, 0, 4800); d.setParameters(b); feed(d, y, nullptr, 64, 4800);
    const Buf z = render(b, 48000, x);
    double e = 0;
    for (std::size_t i = 43200; i < 48000; ++i) e = std::max(e, std::abs(static_cast<double>(y[i]) - z[i]));
    check(e < 1e-5, "settles after automation", e);
}

void allocations() {
    Hm2Drive d; d.prepare(48000);
    Buf l = noise(8192, 1, 0.3f), r = l;
    gAllocs = 0; gCount = true;
    for (int i = 0; i < 16; ++i) {
        P p; p.drive = static_cast<float>(i) / 15.0f; p.treble = 1.0f - p.drive; p.bypass = i == 7;
        d.setParameters(p);
        float* ch[2] = {l.data() + i * 512, r.data() + i * 512};
        d.process(ch, 2, 512);
    }
    d.reset();
    gCount = false;
    check(gAllocs == 0, "no allocations", static_cast<double>(gAllocs));
}

void bench() {
    Hm2Drive d; d.prepare(48000);
    const Buf src = noise(480000, 4, 0.2f);
    Buf l = src, r = src;
    double best = 1e9;
    for (int k = 0; k < 5; ++k) {
        l = src; r = src;
        const auto t0 = std::chrono::steady_clock::now();
        feed(d, l, &r, 64);
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }
    std::printf("CPU stereo 48 kHz, block 64: %.2f %% of one core (best of 5)\n", best * 10.0);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) { bench(); return 0; }
    reference(); clippingRegression(); aliasing(); rates(); blocks(); bypass(); robustness(); silenceAndTail(); clicks(); allocations();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
