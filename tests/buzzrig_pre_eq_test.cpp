// 10-eq: isolated checks of the Pre-EQ core (three bell bands).
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_pre_eq_test.cpp -o buzzrig_pre_eq_test
#include "buzzrig/dsp/PreEq.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <numbers>
#include <random>
#include <vector>

using buzzrig::PreEq;

static std::atomic<long> gAllocs{0};
static thread_local bool gCount = false;  // the processBlock thread only: JUCE timer / loader threads may allocate meanwhile
void* operator new(std::size_t n) {
    if (gCount) ++gAllocs;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {
int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.6g)\n", what, v); }
}

// Independent RBJ cookbook evaluation of |H| in dB for one peaking band.
double rbjDb(double sr, double f0, double q, double g, double f) {
    const double A = std::pow(10.0, g / 40.0), w0 = 2 * std::numbers::pi * f0 / sr;
    const double al = std::sin(w0) / (2 * q), c = std::cos(w0);
    const double b[3] = {1 + al * A, -2 * c, 1 - al * A}, a[3] = {1 + al / A, -2 * c, 1 - al / A};
    const double w = 2 * std::numbers::pi * f / sr;
    auto mag2 = [&](const double* k) {
        const double re = k[0] + k[1] * std::cos(w) + k[2] * std::cos(2 * w);
        const double im = -(k[1] * std::sin(w) + k[2] * std::sin(2 * w));
        return re * re + im * im;
    };
    return 10 * std::log10(mag2(b) / mag2(a));
}

double dtftDb(const std::vector<float>& h, double sr, double f) {
    double re = 0, im = 0;
    const double w = 2 * std::numbers::pi * f / sr;
    for (size_t n = 0; n < h.size(); ++n) { re += h[n] * std::cos(w * n); im -= h[n] * std::sin(w * n); }
    return 10 * std::log10(re * re + im * im + 1e-300);
}

std::vector<float> noise(int n, unsigned seed, float amp = 0.5f) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-amp, amp);
    std::vector<float> v(n);
    for (auto& x : v) x = d(r);
    return v;
}

PreEq makeEq(double sr, const PreEq::Parameters& p) {
    PreEq e;
    e.setParameters(p);
    e.prepare(sr);
    return e;
}

PreEq::Parameters params(double f0, double q0, double g0, double f1, double q1, double g1, double f2, double q2, double g2) {
    PreEq::Parameters p;
    p.band[0] = {(float)f0, (float)q0, (float)g0};
    p.band[1] = {(float)f1, (float)q1, (float)g1};
    p.band[2] = {(float)f2, (float)q2, (float)g2};
    return p;
}

void testFlatAndBypass() {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        auto in = noise(20000, 1);
        auto inR = noise(20000, 2);
        PreEq::Parameters p; // defaults: all gains 0
        auto eq = makeEq(sr, p);
        auto L = in, R = inR;
        float* ch[2] = {L.data(), R.data()};
        eq.process(ch, 2, (int)L.size());
        check(std::memcmp(L.data(), in.data(), in.size() * 4) == 0 && std::memcmp(R.data(), inR.data(), in.size() * 4) == 0,
              "flat EQ bitwise identical", sr);

        // gains non-zero but bypassed from the start: bitwise after the 15 ms fade
        p = params(200, 1, 12, 1500, 2, -12, 4500, 4, 9);
        p.bypass = true;
        eq = makeEq(sr, p);
        L = in; R = inR;
        float* c2[2] = {L.data(), R.data()};
        eq.process(c2, 2, (int)L.size());
        check(std::memcmp(L.data(), in.data(), in.size() * 4) == 0, "bypass bitwise identical", sr);

        // bypass toggled on at runtime: bitwise after the fade (>15 ms)
        p.bypass = false;
        eq = makeEq(sr, p);
        L = in;
        float* c3[1] = {L.data()};
        eq.process(c3, 1, 2000);
        p.bypass = true;
        eq.setParameters(p);
        eq.process(c3, 1, 5000); // not asserted
        std::vector<float> tail(in.begin() + 7000, in.begin() + 12000), t2 = tail;
        float* c4[1] = {t2.data()};
        eq.process(c4, 1, (int)t2.size());
        check(std::memcmp(t2.data(), tail.data(), tail.size() * 4) == 0, "bypass after fade is exact", sr);
        // back on: reaches processed state, differs from input
        p.bypass = false;
        eq.setParameters(p);
        std::vector<float> t3 = noise(20000, 3), ref = t3;
        float* c5[1] = {t3.data()};
        eq.process(c5, 1, (int)t3.size());
        double d = 0;
        for (size_t i = 10000; i < t3.size(); ++i) d += std::abs(t3[i] - ref[i]);
        check(d > 1.0, "re-enable after bypass processes again", d);
    }
}

// Impulse -> DTFT vs analytic RBJ product.
void testResponse() {
    struct Cfg { double f0, q0, g0, f1, q1, g1, f2, q2, g2; };
    const Cfg cfgs[] = {
        {200, 1, 6, 1500, 1, -6, 4500, 1, 3},       // moderate
        {40, 0.3, 12, 40, 1, 12, 40, 8, 12},         // 40 Hz boost, three Qs stacked
        {40, 8, -12, 40, 0.3, -12, 40, 1, -12},      // 40 Hz cut
        {16000, 0.3, 12, 16000, 8, 12, 16000, 1, -12},
        {16000, 8, -12, 16000, 1, 12, 16000, 0.3, -12},
        {200, 8, 12, 1500, 0.3, -12, 4500, 8, 12},
        {100, 0.3, 12, 800, 3, 12, 8000, 0.3, -12},
    };
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        double worst = 0;
        for (const auto& c : cfgs) {
            auto eq = makeEq(sr, params(c.f0, c.q0, c.g0, c.f1, c.q1, c.g1, c.f2, c.q2, c.g2));
            const int N = 1 << 19; // long enough for the 40 Hz, Q 8 ring-out
            std::vector<float> h(N, 0.0f);
            h[0] = 1.0f;
            float* ch[1] = {h.data()};
            eq.process(ch, 1, N);
            const double fMax = std::min(0.45 * sr, 20000.0);
            for (double lf = std::log(20.0); lf <= std::log(fMax); lf += 0.06) {
                const double f = std::exp(lf);
                const double ref = rbjDb(sr, std::min(c.f0, 0.45 * sr), c.q0, c.g0, f) + rbjDb(sr, std::min(c.f1, 0.45 * sr), c.q1, c.g1, f) +
                                   rbjDb(sr, std::min(c.f2, 0.45 * sr), c.q2, c.g2, f);
                worst = std::max(worst, std::abs(dtftDb(h, sr, f) - ref));
            }
            // band centres: gain at f0 of a lone band equals the set gain
        }
        std::printf("  response worst |err| at sr %.0f: %.5f dB\n", sr, worst);
        check(worst <= 0.1, "bell response vs analytic RBJ <= 0.1 dB", worst);
    }
    // lone-band centre gain equals the set gain (analytic RBJ property)
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        double worst = 0;
        for (double f : {40.0, 200.0, 1500.0, 4500.0, 16000.0})
            for (double g : {-12.0, -5.0, 7.0, 12.0})
                for (double q : {0.3, 1.0, 8.0}) {
                    auto eq = makeEq(sr, params(f, q, g, 1500, 1, 0, 4500, 1, 0));
                    std::vector<float> h(1 << 19, 0.0f);
                    h[0] = 1.0f;
                    float* ch[1] = {h.data()};
                    eq.process(ch, 1, (int)h.size());
                    worst = std::max(worst, std::abs(dtftDb(h, sr, f) - g));
                }
        std::printf("  centre-gain worst |err| at sr %.0f: %.5f dB\n", sr, worst);
        check(worst <= 0.1, "bell centre gain equals set gain <= 0.1 dB", worst);
    }
}

double maxDiff(const std::vector<float>& v, size_t a, size_t b) {
    double m = 0;
    for (size_t i = std::max<size_t>(a, 1); i < b; ++i) m = std::max<double>(m, std::abs(v[i] - v[i - 1]));
    return m;
}

// Automation: a parameter jump must not produce a click. A click shows up as a
// neighbour-sample difference far above that of a pure steady-state sine.
void testNoClicks() {
    const double sr = 48000.0;
    const int N = 48000;
    auto sine = [&](double f, int n) { return std::sin(2 * std::numbers::pi * f * n / sr) * 0.4; };
    struct Case { const char* name; PreEq::Parameters from, to; double f; };
    PreEq::Parameters flat;
    const Case cases[] = {
        {"gain -12 -> +12", params(1000, 1, -12, 1500, 1, 0, 4500, 1, 0), params(1000, 1, 12, 1500, 1, 0, 4500, 1, 0), 1000},
        {"gain 0 -> +12", flat, params(200, 1, 12, 1500, 1, 12, 4500, 1, 12), 1500},
        {"gain +12 -> 0", params(200, 1, 12, 1500, 1, 12, 4500, 1, 12), flat, 1500},
        {"freq 100 -> 8000", params(100, 4, 12, 1500, 1, 0, 4500, 1, 0), params(8000, 4, 12, 1500, 1, 0, 4500, 1, 0), 1000},
        {"Q 0.3 -> 8", params(1000, 0.3, 12, 1500, 1, 0, 4500, 1, 0), params(1000, 8, 12, 1500, 1, 0, 4500, 1, 0), 1000},
    };
    for (const auto& c : cases) {
        auto eq = makeEq(sr, c.from);
        std::vector<float> a(N), b(N);
        for (int i = 0; i < N; ++i) a[i] = b[i] = (float)sine(c.f, i);
        float* ch[1] = {a.data()};
        eq.process(ch, 1, N / 2);
        eq.setParameters(c.to);
        float* ch2[1] = {a.data() + N / 2};
        eq.process(ch2, 1, N / 2);
        // reference: steady state at each end (maximum neighbour diff per phase)
        auto e1 = makeEq(sr, c.from), e2 = makeEq(sr, c.to);
        std::vector<float> s1 = b, s2 = b;
        float* p1[1] = {s1.data()};
        float* p2[1] = {s2.data()};
        e1.process(p1, 1, N);
        e2.process(p2, 1, N);
        double ref = std::max(maxDiff(s1, N / 4, N), maxDiff(s2, N / 4, N));
        if (std::strcmp(c.name, "freq 100 -> 8000") == 0) ref = std::max(ref, 0.21); // bell passes the tone: legit x4 gain
        const double got = maxDiff(a, 0, N);
        std::printf("  %-18s max neighbour diff %.4f (steady %.4f)\n", c.name, got, ref);
        check(got <= ref * 1.15 + 1e-4, c.name, got / ref);
    }
    // continuous freq sweep via per-block setParameters (block 64): no click either
    {
        auto eq = makeEq(sr, params(100, 4, 12, 1500, 1, 0, 4500, 1, 0));
        std::vector<float> a(N);
        for (int i = 0; i < N; ++i) a[i] = (float)sine(1000, i);
        for (int blk = 0; blk < N / 64; ++blk) {
            const double f = 100.0 * std::pow(80.0, (double)blk / (N / 64));
            eq.setParameters(params(f, 4, 12, 1500, 1, 0, 4500, 1, 0));
            float* ch[1] = {a.data() + blk * 64};
            eq.process(ch, 1, 64);
        }
        std::printf("  swept freq max neighbour diff %.4f\n", maxDiff(a, 0, N));
        // peak gain 12 dB (x4) on sine 0.4 at 1 kHz: max diff <= 4*0.4*2*pi*1000/48000 ~ 0.21
        check(maxDiff(a, 0, N) <= 0.25, "freq sweep without clicks", maxDiff(a, 0, N));
    }
}

void testExtremes() {
    const float fs[] = {40.0f, 16000.0f, 1000.0f, 1e-3f, 1e9f};
    const float qs[] = {0.3f, 8.0f, 1.0f, 0.0f, 1e9f};
    const float gs[] = {-12.0f, 12.0f, 0.0f, -100.0f, 100.0f};
    double worst = 0;
    bool finite = true;
    for (double sr : {22050.0, 44100.0, 96000.0, 192000.0})
        for (float f : fs)
            for (float q : qs)
                for (float g : gs) {
                    PreEq::Parameters p = params(f, q, g, f, q, g, f, q, g);
                    auto eq = makeEq(sr, p);
                    auto x = noise(4000, 5, 1.0f);
                    float* ch[1] = {x.data()};
                    eq.process(ch, 1, 4000);
                    for (float v : x) { if (!std::isfinite(v)) finite = false; worst = std::max<double>(worst, std::abs(v)); }
                }
    check(finite, "extreme params stay finite");
    check(worst < 200.0, "extreme params bounded (3 stacked +12 dB bells on full-scale noise)", worst);
    PreEq::Parameters p = params(NAN, NAN, NAN, INFINITY, -INFINITY, NAN, 1000, 1, 3);
    auto eq = makeEq(48000, p);
    auto x = noise(2000, 6);
    float* ch[1] = {x.data()};
    eq.process(ch, 1, 2000);
    bool ok = true;
    for (float v : x) ok = ok && std::isfinite(v);
    check(ok, "NaN/inf parameters tolerated");
    // 20 s of sweeping at random extreme values, state must not blow up
    std::mt19937 r(9);
    auto eq2 = makeEq(44100, PreEq::Parameters{});
    std::uniform_real_distribution<float> u(-1, 1);
    double mx = 0;
    for (int blk = 0; blk < 4000; ++blk) {
        PreEq::Parameters q;
        for (auto& b : q.band) b = {std::exp(std::log(40.0f) + (u(r) * 0.5f + 0.5f) * (std::log(16000.0f) - std::log(40.0f))),
                                    std::exp(std::log(0.3f) + (u(r) * 0.5f + 0.5f) * (std::log(8.0f) - std::log(0.3f))), u(r) * 12.0f};
        eq2.setParameters(q);
        float buf[220];
        for (auto& v : buf) v = u(r);
        float* c[1] = {buf};
        eq2.process(c, 1, 220);
        for (float v : buf) mx = std::max<double>(mx, std::abs(v));
    }
    check(std::isfinite(mx) && mx < 200.0, "random automation at extremes stays bounded", mx);
}

void testStructure() {
    const double sr = 48000.0;
    auto p = params(300, 2, 8, 1200, 0.5, -7, 6000, 3, 5);
    auto inL = noise(30000, 11), inR = noise(30000, 12);

    auto run = [&](int block, bool stereo, std::vector<float>& L, std::vector<float>& R) {
        auto eq = makeEq(sr, p);
        L = inL; R = inR;
        for (int i = 0; i < 30000; i += block) {
            const int n = std::min(block, 30000 - i);
            float* ch[2] = {L.data() + i, R.data() + i};
            if (i == 10000) { auto q = p; q.band[1].gainDb = 4; eq.setParameters(q); }
            eq.process(ch, stereo ? 2 : 1, n);
        }
    };
    std::vector<float> L1, R1, L2, R2;
    run(10000, true, L1, R1);
    bool same = true;
    for (int b : {1, 8, 100, 2500, 10000}) {
        run(b, true, L2, R2);
        // setParameters lands at i == 10000, a block boundary for all of these sizes
        same = same && L1 == L2 && R1 == R2;
    }
    check(same, "output independent of block size (bitwise)");
    run(64, false, L2, R2);
    run(64, true, L1, R1);
    check(L1 == L2, "mono equals left channel of stereo (bitwise)");
    check(R2 == inR, "mono processing leaves right buffer untouched");
    // channels independent: identical input on both -> identical output
    {
        auto eq = makeEq(sr, p);
        auto a = inL, b = inL;
        float* ch[2] = {a.data(), b.data()};
        eq.process(ch, 2, 30000);
        check(a == b, "stereo channels processed identically");
    }
    // reset
    {
        auto eq = makeEq(sr, p);
        auto a = inL;
        float* ch[1] = {a.data()};
        eq.process(ch, 1, 30000);
        eq.reset();
        auto b = inL;
        float* ch2[1] = {b.data()};
        eq.process(ch2, 1, 30000);
        check(a == b, "reset restores initial state (bitwise)");
    }
    // zero-length / zero-channel calls
    {
        auto eq = makeEq(sr, p);
        float x = 0.5f;
        float* ch[1] = {&x};
        eq.process(ch, 1, 0);
        eq.process(ch, 0, 10);
        check(x == 0.5f, "empty block / zero channels untouched");
        check(eq.latencySamples() == 0, "latency 0");
    }
    // block length honoured: samples after n untouched
    {
        auto eq = makeEq(sr, p);
        std::vector<float> a(100, 0.3f);
        float* ch[1] = {a.data()};
        eq.process(ch, 1, 37);
        bool tail = true;
        for (int i = 37; i < 100; ++i) tail = tail && a[i] == 0.3f;
        check(tail, "samples beyond the block length untouched");
    }
    // impulse delay 0: first sample is b0*x (processed in place, no latency)
    {
        auto eq = makeEq(sr, params(1000, 1, 12, 1500, 1, 0, 4500, 1, 0));
        std::vector<float> h(256, 0.0f);
        h[0] = 1.0f;
        float* ch[1] = {h.data()};
        eq.process(ch, 1, 256);
        const auto c = PreEq::rbjPeak(sr, 1000, 1, 12);
        check(std::abs(h[0] - c.b0) < 1e-6, "zero latency: first output sample equals b0", h[0] - c.b0);
    }
}

void testAllocations() {
    auto eq = makeEq(48000, params(200, 1, 6, 1500, 2, -6, 4500, 1, 3));
    auto x = noise(512, 3);
    auto y = noise(512, 4);
    float* ch[2] = {x.data(), y.data()};
    PreEq::Parameters q = params(300, 2, 9, 1000, 1, -3, 8000, 4, 6);
    gAllocs = 0;
    gCount = true;
    for (int i = 0; i < 200; ++i) {
        q.band[0].gainDb = (i % 2) ? 9.0f : -9.0f;
        q.bypass = (i % 50) > 40;
        eq.setParameters(q);
        eq.process(ch, 2, 512);
    }
    gCount = false;
    check(gAllocs == 0, "0 allocations in setParameters/process", (double)gAllocs.load());
}

} // namespace

int main() {
    testFlatAndBypass();
    testResponse();
    testNoClicks();
    testExtremes();
    testStructure();
    testAllocations();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
