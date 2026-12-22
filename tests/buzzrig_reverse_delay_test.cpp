// 23-reverse-delay-core: isolated checks of the Reverse Delay core.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_reverse_delay_test.cpp -o buzzrig_reverse_delay_test
#include "buzzrig/dsp/ReverseDelay.h"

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

using buzzrig::ReverseDelay;
using Params = ReverseDelay::Params;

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
// Acceptance limits, written before the first run.
constexpr double kRippleDb = 0.1;      // envelope ripple
constexpr double kClickMargin = 1.10;  // x stationary maximum adjacent-sample jump
constexpr double kGrowDb = 0.5;        // successive 10 s RMS windows, 30..60 s
constexpr double kSilence = 1.0e-5;    // -100 dBFS
constexpr int kTimeErr = 1;            // samples

int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) ++failures;
    if (!ok) std::printf("FAIL %s (%.6g)\n", what, v);
}
struct Worst {
    double v = 0.0;
    void add(double x) { if (!(x <= v)) v = x; }
};
Worst wTime, wRippleSteady, wRippleChange, wGrow, wOld, wTail, wClick;

using Vec = std::vector<float>;
Vec noise(int n, unsigned seed, float amp = 0.5f) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-amp, amp);
    Vec v(n);
    for (auto& x : v) x = d(r);
    return v;
}
Vec sine(int n, double sr, double f, double amp = 0.5) {
    Vec v(n);
    for (int i = 0; i < n; ++i) v[i] = (float)(amp * std::sin(2 * std::numbers::pi * f * i / sr));
    return v;
}
Params wide(float timeMs, float fb, float mix) { return {true, timeMs, fb, mix, 20.0f, 16000.0f}; }

// Mono run; par(sampleIndex) is read at block starts.
Vec run(ReverseDelay& d, const Vec& in, const std::function<Params(int)>& par, int block = 512) {
    Vec out = in;
    for (int at = 0; at < (int)out.size(); at += block)
        d.process(out.data() + at, nullptr, std::min(block, (int)out.size() - at), par(at));
    return out;
}
Vec run(double sr, const Vec& in, const Params& p) {
    ReverseDelay d;
    d.prepare(sr);
    return run(d, in, [&](int) { return p; });
}
double peak(const Vec& v, size_t from = 0, size_t to = ~size_t{0}) {
    double m = 0;
    for (size_t i = from; i < std::min(to, v.size()); ++i) {
        if (!std::isfinite(v[i])) return std::numeric_limits<double>::infinity();
        m = std::max(m, (double)std::abs(v[i]));
    }
    return m;
}
double rmsDb(const Vec& v, size_t from, size_t to) {
    double e = 0;
    for (size_t i = from; i < to; ++i) e += (double)v[i] * v[i];
    return 10 * std::log10(e / double(to - from) + 1e-30);
}
double maxJump(const Vec& v, size_t from, size_t to) {
    double m = 0;
    for (size_t i = std::max<size_t>(from, 1); i < to; ++i) m = std::max(m, (double)std::abs(v[i] - v[i - 1]));
    return m;
}

// Reversed order and timing: a sample m is replayed at t = 2T-1-m by the head
// that starts at T = j*h, h = round(timeMs*sr/2000).
void testImpulse(double sr, float timeMs) {
    const int h = (int)std::llround(timeMs * sr / 2000.0);
    const int gap = h / 8;
    const int m[3] = {h - gap, h, h + gap};
    const float amp[3] = {1.0f, 0.7f, 0.45f};
    Vec in(6 * h, 0.0f);
    for (int k = 0; k < 3; ++k) in[m[k]] = amp[k];
    Vec out = run(sr, in, wide(timeMs, 0, 100));
    int prevAt = 1 << 30;
    for (int k = 0; k < 3; ++k) { // head T = 2h: m comes back at 4h-1-m
        const int expect = 4 * h - 1 - m[k];
        int best = expect - gap / 2;
        for (int t = best; t <= expect + gap / 2; ++t)
            if (std::abs(out[t]) > std::abs(out[best])) best = t;
        wTime.add(std::abs(best - expect));
        check(std::abs(best - expect) <= kTimeErr, "echo time", best - expect);
        check(std::abs(out[best]) > 0.05, "echo present", out[best]);
        check(best < prevAt, "reversed order", best);
        prevAt = best;
    }
    // Nothing anywhere else: allowed times are 2T-1-m for any head T > m.
    std::vector<bool> allowed(in.size(), false);
    for (int k = 0; k < 3; ++k)
        for (int j = 1; j <= 6; ++j) {
            const int T = j * h, q = T - 1 - m[k];
            if (q < 0 || q >= 2 * h) continue;
            for (int t = 2 * T - 1 - m[k]; t < std::min<int>(2 * T - 1 - m[k] + 16, (int)in.size()); ++t) allowed[t] = true;
        }
    double stray = 0;
    for (size_t t = 0; t < out.size(); ++t)
        if (!allowed[t]) stray = std::max(stray, (double)std::abs(out[t]));
    check(stray < 0.02, "no energy outside the predicted echoes", stray);
}

// The longest fragment, far end of the read span (distance near 2N).
void testFarReach(double sr) {
    const int h = (int)std::llround(sr), N = 2 * h;
    const int T = 6 * h, q = (int)(0.85 * N), m = T - 1 - q, expect = 2 * T - 1 - m;
    Vec in(expect + 100, 0.0f);
    in[m] = 1.0f;
    Vec out = run(sr, in, wide(2000, 0, 100));
    int best = expect - 50;
    for (int t = best; t < expect + 50; ++t)
        if (std::abs(out[t]) > std::abs(out[best])) best = t;
    const double w = std::pow(std::sin(std::numbers::pi * q / N), 2);
    wTime.add(std::abs(best - expect));
    // first sample of the two one-poles (16 kHz LP, 20 Hz HP) times the window
    const double a = 1 - std::exp(-2 * std::numbers::pi * std::min(16000.0, 0.45 * sr) / sr);
    const double level = w * a * 0.5 * (1 + std::exp(-2 * std::numbers::pi * 20 / sr));
    check(std::abs(best - expect) <= kTimeErr && std::abs(out[best] - level) < 0.01 * level, "far read of the longest fragment", out[best] / level);
}

// Envelope ripple per sample: residual against one constant-amplitude sinusoid.
// 1 kHz is a whole number of cycles in every fragment used, so both heads are in
// phase and only the window sum shapes the envelope.
double rippleDb(const Vec& v, double sr, double f, size_t from, size_t to) {
    double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;
    const double w = 2 * std::numbers::pi * f / sr;
    const size_t fit = from + (size_t)(sr * 0.2); // fit on 0.2 s, judge everything
    for (size_t i = from; i < fit; ++i) {
        const double s = std::sin(w * i), c = std::cos(w * i);
        ss += s * s; cc += c * c; sc += s * c; ys += v[i] * s; yc += v[i] * c;
    }
    const double det = ss * cc - sc * sc, a = (ys * cc - yc * sc) / det, b = (yc * ss - ys * sc) / det;
    const double A = std::hypot(a, b);
    double res = 0;
    for (size_t i = from; i < to; ++i) res = std::max(res, std::abs(v[i] - a * std::sin(w * i) - b * std::cos(w * i)));
    if (!(A > 0.1) || res >= A) return 999;
    return 20 * std::log10((A + res) / (A - res));
}

void testRipple(double sr) {
    const int s = (int)sr;
    Vec in = sine(14 * s, sr, 1000);
    Vec out = run(sr, in, wide(500, 0, 100));
    const double r = rippleDb(out, sr, 1000, s, out.size());
    wRippleSteady.add(r);
    check(r <= kRippleDb, "ripple across head joins", r);
    for (int variant = 0; variant < 3; ++variant) { // one change, a longer one, automation
        ReverseDelay d;
        d.prepare(sr);
        Vec o = run(d, in, [&](int at) {
            if (variant == 0) return wide(at < 3 * s + 777 ? 500.f : 300.f, 0, 100);
            if (variant == 1) return wide(at < 3 * s + 777 ? 100.f : 2000.f, 0, 100);
            static const float times[] = {500, 100, 2000, 300, 700, 120, 1500};
            return wide(at < 5 * s ? 500.f : times[(at / (s / 3)) % 7], 0, 100);
        }, 64);
        // variant 2: a 2 s head needs 4 s of history, so judge from 5 s
        const double rc = rippleDb(o, sr, 1000, (variant == 2 ? 5 : 2) * s, o.size());
        wRippleChange.add(rc);
        check(rc <= kRippleDb, "ripple through a Time change", rc);
    }
}

void testNoGrowth(double sr) {
    const int s = (int)sr;
    Vec in = noise(60 * s, 7);
    const Params sets[] = {wide(100, 95, 100), wide(500, 95, 100), wide(2000, 95, 100),
                           {true, 250, 95, 100, 1000, 1000}, {true, 137, 95, 100, 20, 1000},
                           {true, 613, 95, 100, 1000, 16000}};
    for (const auto& p : sets) {
        Vec out = run(sr, in, p);
        double prev = rmsDb(out, 30 * s, 40 * s);
        for (int w = 40; w < 60; w += 10) {
            const double cur = rmsDb(out, w * s, (w + 10) * s);
            wGrow.add(cur - prev);
            check(cur - prev <= kGrowDb, "95 % does not grow", cur - prev);
            prev = cur;
        }
        // L2 bound 1/(1-g) = +26 dB over the input RMS
        check(rmsDb(out, 50 * s, 60 * s) <= rmsDb(in, 50 * s, 60 * s) + 26.1, "95 % within the L2 bound", rmsDb(out, 50 * s, 60 * s));
    }
    // Time automated all the time: bounded, and it dies away once the input stops.
    Vec burst = noise(60 * s, 8);
    std::fill(burst.begin() + 20 * s, burst.end(), 0.0f);
    for (int period : {s / 37, s / 5, s}) {
        ReverseDelay d;
        d.prepare(sr);
        std::mt19937 r(period);
        std::uniform_int_distribution<int> pick(0, 2);
        int last = -1;
        Params p = wide(100, 95, 100);
        Vec out = run(d, burst, [&](int at) {
            if (at / period != last) { last = at / period; const float t[] = {100, 300, 2000}; p.timeMs = t[pick(r)]; }
            return p;
        }, 128);
        check(peak(out) <= 18.0, "automation stays inside the absolute bound", peak(out));
        check(rmsDb(out, 50 * s, 60 * s) < rmsDb(out, 20 * s, 30 * s) - 6, "automation tail decays",
              rmsDb(out, 50 * s, 60 * s) - rmsDb(out, 20 * s, 30 * s));
    }
}

void testOffAndReset(double sr) {
    const int s = (int)sr;
    for (float timeMs : {100.f, 500.f, 2000.f}) {
        ReverseDelay d;
        d.prepare(sr);
        Params on = wide(timeMs, 95, 100), off = on;
        off.on = false;
        run(d, noise(9 * s, 3, 0.9f), [&](int) { return on; });
        Vec z(s / 50, 0.0f); // 20 ms: the shortest off that completes the fade
        run(d, z, [&](int) { return off; });
        Vec after = run(d, Vec(10 * s, 0.0f), [&](int) { return on; });
        wOld.add(peak(after));
        check(peak(after) < kSilence, "no old sound after off/on", peak(after));

        run(d, noise(9 * s, 4, 0.9f), [&](int) { return on; });
        d.reset();
        after = run(d, Vec(10 * s, 0.0f), [&](int) { return on; });
        wOld.add(peak(after));
        check(peak(after) < kSilence, "no old sound after reset", peak(after));
    }
    // New input after off/on sounds exactly like after a fresh off -> on.
    Params on = wide(500, 60, 50), off = on;
    off.on = false;
    const Vec probe = noise(3 * s, 5);
    auto seq = [&](ReverseDelay& d) {
        Vec z(s / 50, 0.0f);
        run(d, z, [&](int) { return off; });
        return run(d, probe, [&](int) { return on; });
    };
    ReverseDelay used, fresh;
    used.prepare(sr); fresh.prepare(sr);
    run(used, noise(5 * s, 6), [&](int) { return on; });
    check(seq(used) == seq(fresh), "off clears to the fresh state");
    // Stereo -> mono -> stereo: the right line holds nothing old.
    ReverseDelay d;
    d.prepare(sr);
    Vec l = noise(3 * s, 9), r = noise(3 * s, 10);
    d.process(l.data(), r.data(), 3 * s, on);
    Vec mono(5 * s, 0.0f);
    d.process(mono.data(), nullptr, 5 * s, on);
    Vec l2(s, 0.0f), r2(s, 0.0f);
    d.process(l2.data(), r2.data(), s, wide(2000, 60, 100));
    check(peak(r2) < kSilence, "no stale right channel after mono", peak(r2));
}

void testBitExactDry(double sr) {
    const int s = (int)sr;
    const Vec in = noise(2 * s, 11);
    Params off = wide(300, 50, 100);
    off.on = false;
    check(run(sr, in, off) == in, "off from the start is bit exact");
    check(run(sr, in, wide(300, 50, 0)) == in, "mix 0 is bit exact");
    for (bool viaOff : {true, false}) {
        ReverseDelay d;
        d.prepare(sr);
        Vec out = run(d, in, [&](int at) {
            Params p = wide(300, 50, 60);
            if (at >= s / 2) { if (viaOff) p.on = false; else p.mix = 0; }
            return p;
        }, 64);
        const size_t from = (size_t)(s / 2 + s / 5);
        check(std::equal(out.begin() + from, out.end(), in.begin() + from), viaOff ? "dry after off" : "dry after mix 0");
    }
    // mix law: dry unity up to 75 %, muted at 100 %
    Vec a = run(sr, Vec{0.5f, 0.25f}, wide(500, 0, 75));
    check(a[0] == 0.5f && a[1] == 0.25f, "dry unity at 75 %", a[0]);
    Vec b = run(sr, Vec{0.5f}, wide(500, 0, 100));
    check(b[0] == 0.0f, "dry muted at 100 %", b[0]);
}

void testTail(double sr) {
    const int s = (int)sr;
    const Params sets[] = {wide(100, 95, 100), {true, 100, 95, 100, 1000, 1000}, wide(500, 30, 100),
                           wide(500, 95, 100), {true, 2000, 50, 100, 100, 6000}, wide(300, 0, 100),
                           wide(700, 5, 100)};
    for (const auto& p : sets) {
        const double tail = ReverseDelay::tailSeconds(p);
        for (int burstLen : {1, s / 10}) {
            Vec in((size_t)((tail * 1.3 + 1.0) * sr), 0.0f);
            const int start = (int)(sr * p.timeMs * 0.0007); // away from the head grid
            const Vec n = noise(burstLen, 12, 0.9f);
            for (int i = 0; i < burstLen; ++i) in[start + i] = burstLen == 1 ? 0.9f : n[i];
            Vec out = run(sr, in, p);
            const double thr = peak(out) * 1.0e-3;
            size_t last = 0;
            for (size_t i = 0; i < out.size(); ++i)
                if (std::abs(out[i]) > thr) last = i;
            const double measured = (double)(last - std::min<size_t>(last, start + burstLen)) / sr;
            wTail.add(measured / tail);
            check(peak(out) > 0.001 && measured <= tail, "decay to -60 dB within tailSeconds", measured / tail);
        }
    }
    Params off;
    check(ReverseDelay::tailSeconds(off) == 0.0, "no tail when off");
}

void testBlocksAndStereo(double sr) {
    const int s = (int)sr, len = 4 * s;
    const Vec inL = noise(len, 13), inR = noise(len, 14);
    auto par = [&](int at) {
        Params p = wide(150, 80, 60);
        if (at >= s) p = {true, 420, 95, 100, 300, 3000};
        if (at >= 2 * s) p.on = false;
        if (at >= 2 * s + s / 4) p.on = true;
        return p;
    };
    const int cuts[] = {s, 2 * s, 2 * s + s / 4, len};
    auto render = [&](int block, bool mono) {
        ReverseDelay d;
        d.prepare(sr);
        Vec L = inL, R = inR;
        std::mt19937 rng(99);
        std::uniform_int_distribution<int> dist(1, 1500);
        int at = 0, cut = 0;
        while (at < len) {
            const int n = std::min(block > 0 ? block : dist(rng), cuts[cut] - at);
            d.process(L.data() + at, mono ? nullptr : R.data() + at, n, par(at));
            at += n;
            if (at == cuts[cut]) ++cut;
        }
        return std::pair{L, R};
    };
    const auto ref = render(512, false);
    check(peak(ref.first) > 0.1, "reference has signal");
    for (int block : {1, 64, 4096, 0}) check(render(block, false) == ref, "block size independence", block);
    check(render(512, false) == ref, "two renders identical");
    check(render(512, true).first == ref.first, "mono equals left of stereo");
    check(render(512, true).second == inR, "unused right buffer untouched");
    ReverseDelay d;
    d.prepare(sr);
    Vec a = run(d, inL, par);
    d.reset();
    check(run(d, inL, par) == a, "reset equals fresh");
}

void testClicks(double sr) {
    const int s = (int)sr;
    const Vec in = sine(10 * s, sr, 1000);
    for (float fb : {0.0f, 50.0f})
        for (float mix : {35.0f, 100.0f}) {
            const Params base = wide(500, fb, mix);
            Params off = base, dry = base, t300 = wide(300, fb, mix);
            off.on = false;
            dry.mix = 0;
            auto stationary = [&](const Params& p) { Vec o = run(sr, in, p); return maxJump(o, 3 * s, o.size()); };
            const double ref = std::max(stationary(base), maxJump(in, 1, in.size()));
            auto go = [&](const Params& other, const char* what, double limit) {
                ReverseDelay d;
                d.prepare(sr);
                Vec o = run(d, in, [&](int at) { // toggle every 0.7 s from 3 s, off-grid
                    if (at < 3 * s + 333) return base;
                    return ((at - 3 * s - 333) / (7 * s / 10)) % 2 == 0 ? other : base;
                }, 64);
                const double ratio = maxJump(o, 3 * s, o.size()) / limit;
                wClick.add(ratio);
                check(ratio <= kClickMargin, what, ratio);
            };
            // Each re-enable restarts the head grid at another phase of the sine,
            // which changes the stationary level of dry + wet. Reference: the
            // stationary maximum for every grid start used below.
            double refOnOff = ref;
            for (int k = 1; 3 * s + 333 + k * (7 * s / 10) < (int)in.size(); k += 2) {
                const int onAt = (3 * s + 333 + k * (7 * s / 10) + 63) / 64 * 64;
                ReverseDelay d;
                d.prepare(sr);
                // longer than `in`, so the last grid start also settles
                Vec o = run(d, sine(14 * s, sr, 1000), [&](int at) { return at < onAt ? off : base; }, 64);
                refOnOff = std::max(refOnOff, maxJump(o, onAt + 3 * s / 2, o.size()));
            }
            go(off, "on/off click", refOnOff);
            go(dry, "mix click", ref);
            go(t300, "Time change click", std::max(ref, stationary(t300)));
        }
}

void testSafety(double sr) {
    const int s = (int)sr;
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const Vec in = noise(s, 15, 1.0f);
    for (float v : {nan, inf, -inf, 1.0e30f, -1.0e30f, 0.0f}) {
        Vec out = run(sr, in, {true, v, v, v, v, v});
        check(std::isfinite(peak(out)), "extreme params finite", v);
        check(std::isfinite(ReverseDelay::tailSeconds({true, v, v, v, v, v})), "tail finite", v);
    }
    Vec bad = in;
    bad[100] = nan; bad[200] = inf; bad[300] = 1.0e30f;
    Vec out = run(sr, bad, wide(100, 95, 100));
    check(std::isfinite(peak(out)) && peak(out) < 64, "non-finite input does not poison the loop", peak(out));

    ReverseDelay d;
    d.prepare(sr);
    Vec L = noise(s, 16), R = noise(s, 17);
    gAllocs = 0;
    gCount = true;
    for (int k = 0; k < 400; ++k) {
        Params p = wide(k % 90 < 45 ? 100.f : 2000.f, 95, (float)(k % 101));
        p.on = k % 50 < 40;
        d.process(L.data(), k % 7 ? R.data() : nullptr, 512, p);
        if (k % 133 == 0) d.reset();
    }
    d.process(L.data(), R.data(), 0, wide(500, 30, 35));
    gCount = false;
    check(gAllocs == 0, "no allocations in process/reset", (double)gAllocs.load());
    check(d.latencySamples() == 0, "latency 0");

    // Silence after a burst ends in exact zeros or normal numbers only.
    Vec burst(20 * s, 0.0f);
    burst[10] = 1.0f;
    Vec tail = run(sr, burst, {true, 100, 50, 100, 20, 16000});
    bool denormal = false;
    for (float x : tail) denormal |= std::fpclassify(x) == FP_SUBNORMAL;
    check(!denormal && peak(tail, 15 * s) == 0.0, "decays to exact zero", peak(tail, 15 * s));
}
} // namespace

int main() {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        for (float t : {100.f, 500.f, 2000.f}) testImpulse(sr, t);
        testFarReach(sr);
        testRipple(sr);
        testOffAndReset(sr);
        testBitExactDry(sr);
        testBlocksAndStereo(sr);
        testClicks(sr);
        testSafety(sr);
    }
    testNoGrowth(48000.0);
    for (double sr : {44100.0, 96000.0}) { // growth at the other rates, one hard case
        const int s = (int)sr;
        Vec out = run(sr, noise(60 * s, 7), wide(500, 95, 100));
        const double d = std::max(rmsDb(out, 40 * s, 50 * s) - rmsDb(out, 30 * s, 40 * s),
                                  rmsDb(out, 50 * s, 60 * s) - rmsDb(out, 40 * s, 50 * s));
        wGrow.add(d);
        check(d <= kGrowDb, "95 % does not grow", d);
    }
    testTail(48000.0);
    testTail(44100.0);
    testTail(96000.0);
    // 192 kHz, longest fragment
    testFarReach(192000.0);
    testImpulse(192000.0, 2000);
    {
        Vec out = run(192000.0, noise(20 * 192000, 18, 1.0f), wide(2000, 95, 100));
        check(std::isfinite(peak(out)) && peak(out) < 18, "192 kHz max time", peak(out));
        testOffAndReset(192000.0);
    }
    std::printf("worst: time err %.0f smp, ripple steady %.4f dB, ripple Time change %.4f dB, growth %+.3f dB,\n"
                "       old sound %.3g, tail measured/estimate %.3f, click jump ratio %.3f (limit %.2f)\n",
                wTime.v, wRippleSteady.v, wRippleChange.v, wGrow.v, wOld.v, wTail.v, wClick.v, kClickMargin);
    std::printf("%d checks, %d passed, %d failed\n", checks, checks - failures, failures);
    return failures ? 1 : 0;
}
