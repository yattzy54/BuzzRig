// 23-trance-gate-core: isolated checks of the Trance Gate core. Everything is measured on the output.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_trance_gate_test.cpp -o buzzrig_trance_gate_test
#include "buzzrig/dsp/TranceGate.h"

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
#include <string>
#include <vector>

using buzzrig::HostTransport;
using buzzrig::TranceGate;
using Params = TranceGate::Params;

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
int failures = 0, checks = 0;
void check(bool ok, const std::string& what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.9g)\n", what.c_str(), v); }
}
std::string str(double v) { char b[32]; std::snprintf(b, sizeof b, "%g", v); return b; }

const double kRates[] = {44100.0, 48000.0, 96000.0};
using i64 = long long;

// Test-side musical positions are integers in 1/192 quarter note.
const i64 kStep192[] = {96, 48, 32, 24};
i64 stepPos(i64 index, int rate, int swingPct) {
    const i64 s = kStep192[rate];
    const bool odd = (index % 2 + 2) % 2 == 1;
    return index * s + (odd ? s * swingPct / 200 : 0);
}
i64 ceilDiv(__int128 a, __int128 b) { // b > 0
    __int128 q = a / b;
    if (q * b < a) ++q;
    return (i64)q;
}
// First sample n with ppq(n) >= pos, for ppq(n) = start + n * bpm10 / (600 sr).
i64 onsetSample(i64 pos192, i64 start192, i64 bpm10, i64 sr) {
    return ceilDiv((__int128)(pos192 - start192) * 600 * sr, (__int128)192 * bpm10);
}
i64 firstIndexAfter(i64 start192, int rate, int swingPct) {
    i64 k = start192 / kStep192[rate] - 3;
    while (stepPos(k, rate, swingPct) <= start192) ++k;
    return k;
}

Params gateOn(float lo = 0.25f) { // every step changes the level
    Params p;
    p.on = true;
    p.attackMs = p.releaseMs = 1.0f;
    for (int i = 0; i < 32; ++i) p.level[i] = (i & 1) ? lo : 1.0f;
    return p;
}

// Host model. ppqAt is the true position of sample n (no loop).
struct Host {
    double start = 0.0, bpm = 120.0, sr = 48000.0;
    bool playing = true, loop = false, split = false;
    double loopStart = 0.0, loopEnd = 0.0;
};

// Runs n samples of constant/arbitrary input through the gate with block sizes from `block`.
void run(TranceGate& g, std::vector<float>& L, float* R, const float* key, const Params& p, const Host& h,
         const std::function<int()>& block) {
    const i64 n = (i64)L.size();
    const double inc = h.bpm / (60.0 * h.sr);
    double loopPpq = h.start;
    for (i64 pos = 0; pos < n;) {
        i64 len = std::min<i64>(block(), n - pos);
        HostTransport t;
        t.playing = h.playing; t.hasPpq = true; t.hasBpm = true; t.bpm = h.bpm;
        t.ppq = h.start + (double)pos * inc;
        if (h.loop) {
            t.looping = true; t.loopStart = h.loopStart; t.loopEnd = h.loopEnd;
            t.ppq = loopPpq;
            if (h.split)
                len = std::min<i64>(len, std::max<i64>(1, (i64)std::ceil((h.loopEnd - loopPpq) / inc - 1e-6)));
            loopPpq += (double)len * inc;
            while (loopPpq >= h.loopEnd - 1e-9) loopPpq -= h.loopEnd - h.loopStart;
        }
        g.process(L.data() + pos, R ? R + pos : nullptr, key ? key + pos : nullptr, (int)len, p, t);
        pos += len;
    }
}
std::function<int()> fixed(int b) { return [b] { return b; }; }
std::function<int()> randomBlocks(unsigned seed) {
    auto r = std::make_shared<std::mt19937>(seed);
    return [r] { return 1 + (int)((*r)() % 3000); };
}

std::vector<float> render(const Params& p, const Host& h, i64 n, const std::function<int()>& block,
                          float in = 1.0f) {
    TranceGate g;
    g.prepare(h.sr);
    std::vector<float> L((size_t)n, in);
    run(g, L, nullptr, nullptr, p, h, block);
    return L;
}

// Onsets on a constant input: first moved sample after a flat stretch.
std::vector<i64> onsets(const std::vector<float>& o) {
    std::vector<i64> v;
    for (size_t i = 2; i < o.size(); ++i)
        if (o[i] != o[i - 1] && o[i - 1] == o[i - 2]) v.push_back((i64)i);
    return v;
}

// Compares detected onsets in [from, to) with the expected list; returns max error, -1 if counts differ.
i64 onsetError(const std::vector<i64>& got, const std::vector<i64>& want, i64 from, i64 to) {
    std::vector<i64> a, b;
    for (auto x : got) if (x >= from && x < to) a.push_back(x);
    for (auto x : want) if (x >= from && x < to) b.push_back(x);
    if (a.size() != b.size() || b.empty()) return -1;
    i64 e = 0;
    for (size_t i = 0; i < a.size(); ++i) e = std::max(e, std::llabs(a[i] - b[i]));
    return e;
}

std::vector<i64> expected(i64 start192, i64 bpm10, i64 sr, int rate, int swing, i64 n, i64 offset = 0) {
    std::vector<i64> v;
    for (i64 k = firstIndexAfter(start192, rate, swing);; ++k) {
        const i64 s = offset + onsetSample(stepPos(k, rate, swing), start192, bpm10, sr);
        if (s >= n) break;
        v.push_back(s);
    }
    return v;
}

void testGrid() {
    i64 worst = 0, configs = 0, total = 0;
    for (double sr : kRates)
        for (i64 bpm10 : {600, 1200, 1800, 1373})
            for (int rate = 0; rate < 4; ++rate)
                for (int swing : {0, 50, 75})
                    for (i64 start : {(i64)0, (i64)1001, (i64)-389}) { // 1001/192 and -389/192: off the bar
                        auto p = gateOn();
                        p.rate = rate; p.swing = (float)swing;
                        Host h; h.sr = sr; h.bpm = bpm10 / 10.0; h.start = start / 192.0;
                        const i64 n = (i64)(sr * 6);
                        const auto out = render(p, h, n, fixed(512));
                        const auto want = expected(start, bpm10, (i64)sr, rate, swing, n);
                        // skip the first 2 ms: the ramp into the starting step is not a grid onset
                        const i64 e = onsetError(onsets(out), want, (i64)(sr * 0.002), n);
                        worst = std::max(worst, e < 0 ? 1000000 : e);
                        total += (i64)want.size(); ++configs;
                        check(e == 0, "grid sr " + str(sr) + " bpm10 " + str((double)bpm10) + " rate " + str(rate)
                                          + " swing " + str(swing) + " start " + str((double)start), (double)e);
                    }
    std::printf("grid: %lld configs, %lld onsets, worst error %lld samples\n", configs, total, worst);
}

void testLongRun() {
    for (double sr : kRates) {
        auto p = gateOn();
        p.rate = 3; p.swing = 75.0f;
        const i64 n = (i64)(sr * 300), bpm10 = 1373, start = 1001;
        TranceGate g;
        g.prepare(sr);
        std::vector<float> buf(512);
        std::vector<i64> got;
        float a = 1.0f, b = 1.0f; // two previous outputs
        for (i64 pos = 0; pos < n; pos += 512) {
            std::fill(buf.begin(), buf.end(), 1.0f);
            HostTransport t;
            t.playing = t.hasPpq = t.hasBpm = true; t.bpm = 137.3;
            t.ppq = start / 192.0 + (double)pos * (137.3 / (60.0 * sr));
            g.process(buf.data(), nullptr, nullptr, 512, p, t);
            for (int i = 0; i < 512; ++i) {
                if (buf[(size_t)i] != a && a == b) got.push_back(pos + i);
                b = a; a = buf[(size_t)i];
            }
        }
        const auto want = expected(start, bpm10, (i64)sr, 3, 75, n);
        const i64 e = onsetError(got, want, (i64)(sr * 0.002), n);
        check(e == 0, "300 s run sr " + str(sr), (double)e);
        std::printf("long run 300 s sr %g: %zu onsets, error %lld\n", sr, want.size(), e);
    }
}

void testSeekAndTempo() {
    for (double sr : kRates) {
        for (int swing : {0, 75}) {
            auto p = gateOn();
            p.swing = (float)swing;
            const i64 isr = (i64)sr, cut = 2 * isr, n = 5 * isr;
            // segment 2 starts at sample cut: seek to s2, or (tempo) continue at 768 = 4 qn in 120 BPM
            struct Seg { const char* name; i64 s2; i64 bpm2; };
            const Seg segs[] = {{"seek forward", 5000, 1200}, {"seek back", 77, 1200}, {"seek pre-roll", -500, 1200},
                                {"tempo 120->180", 768, 1800}, {"tempo 120->60", 768, 600}, {"tempo 120->137.3", 768, 1373}};
            for (const auto& s : segs) {
                TranceGate g;
                g.prepare(sr);
                std::vector<float> L((size_t)n, 1.0f);
                for (i64 pos = 0; pos < n;) {
                    const bool second = pos >= cut;
                    const i64 len = std::min<i64>(512, (second ? n : cut) - pos);
                    HostTransport t;
                    t.playing = t.hasPpq = t.hasBpm = true;
                    t.bpm = second ? s.bpm2 / 10.0 : 120.0;
                    t.ppq = second ? s.s2 / 192.0 + (double)(pos - cut) * (t.bpm / (60.0 * sr))
                                   : (double)pos * (120.0 / (60.0 * sr));
                    g.process(L.data() + pos, nullptr, nullptr, (int)len, p, t);
                    pos += len;
                }
                const auto want = expected(s.s2, s.bpm2, isr, 1, swing, n, cut);
                const i64 e = onsetError(onsets(L), want, cut + isr / 500, n);
                check(e == 0, std::string(s.name) + " sr " + str(sr) + " swing " + str(swing), (double)e);
                // after the cut the gain reaches the level of the current step within 1 ms (44..96 samples)
                i64 k = s.s2 / 48 - 3;
                while (stepPos(k + 1, 1, swing) <= s.s2) ++k;
                const float level = (k % 2 != 0) ? 0.25f : 1.0f;
                const i64 att = (i64)std::llround(sr * 0.001);
                if (want.front() - cut > att)
                    check(L[(size_t)(cut + att - 1)] == level, std::string(s.name) + " settles at step level",
                          L[(size_t)(cut + att - 1)]);
            }
        }
    }
}

// The core only knows the block-start tempo. The change position is swept over two step lengths so that onsets
// fall between the change and the next block boundary; the error is measured. Derived bound: the core runs at
// the old tempo for less than one block, so the error is below block * |1 - new/old| samples of old-tempo
// travel, i.e. block * |old/new - 1| samples at the new tempo (+1 for rounding).
void testTempoInsideBlock() {
    const double sr = 48000.0;
    for (int block : {64, 512, 4096})
        for (auto [b1, b2] : {std::pair{1200, 1800}, {1800, 600}, {1200, 1210}}) {
            const auto p = gateOn();
            const i64 n = 3 * 48000;
            const double i1 = b1 / 10.0 / (60 * sr), i2 = b2 / 10.0 / (60 * sr);
            i64 worst = 0;
            int extraMax = 0, missingMax = 0, runs = 0;
            bool exactAfter = true;
            for (i64 m = 48000; m < 60000; m += 37, ++runs) { // tempo changes at sample m
                auto truePpq = [&](i64 s) { return s < m ? s * i1 : m * i1 + (s - m) * i2; };
                TranceGate g;
                g.prepare(sr);
                std::vector<float> L((size_t)n, 1.0f);
                for (i64 pos = 0; pos < n; pos += block) {
                    HostTransport t;
                    t.playing = t.hasPpq = t.hasBpm = true;
                    t.bpm = (pos < m ? b1 : b2) / 10.0;
                    t.ppq = truePpq(pos);
                    g.process(L.data() + pos, nullptr, nullptr, (int)std::min<i64>(block, n - pos), p, t);
                }
                std::vector<i64> want;
                for (i64 k = 1;; ++k) {
                    const double q = k * 0.25;
                    const i64 s = q <= m * i1 ? (i64)std::ceil(q / i1 - 1e-6) : m + (i64)std::ceil((q - m * i1) / i2 - 1e-6);
                    if (s >= n) break;
                    want.push_back(s);
                }
                const auto got = onsets(L);
                for (auto x : got) {
                    i64 best = 1000000000;
                    for (auto w : want) best = std::min(best, std::llabs(x - w));
                    worst = std::max(worst, best);
                }
                extraMax = std::max(extraMax, (int)got.size() - (int)want.size());
                missingMax = std::max(missingMax, (int)want.size() - (int)got.size());
                const i64 boundary = (m + block - 1) / block * block;
                // skip one step: a corrective ramp at the boundary itself is not a grid onset
                const i64 after = boundary + (i64)(0.25 / i2) + 100;
                exactAfter = exactAfter && onsetError(got, want, after, n) == 0;
            }
            const double bound = block * std::max(std::abs((double)b1 / b2 - 1.0), std::abs((double)b2 / b1 - 1.0)) + 1;
            std::printf("tempo inside block %4d, %d->%d (%d positions): worst onset error %lld samples "
                        "(bound %.0f), extra gain moves up to %d, missing up to %d\n",
                        block, b1 / 10, b2 / 10, runs, worst, bound, extraMax, missingMax);
            check((double)worst <= bound, "tempo inside block: error within the derived bound", (double)worst);
            check(exactAfter, "tempo inside block: exact again after the next boundary");
        }
}

void testBlockSizes() {
    for (double sr : kRates)
        for (int swing : {0, 50, 75}) {
            auto p = gateOn(0.1f);
            p.swing = (float)swing; p.rate = 2; p.attackMs = 7; p.releaseMs = 40;
            Host h; h.sr = sr; h.bpm = 137.3; h.start = 1001 / 192.0;
            const i64 n = (i64)(sr * 8);
            const auto ref = render(p, h, n, fixed(512));
            for (int b : {1, 64, 4096}) check(render(p, h, n, fixed(b)) == ref, "block " + str(b) + " sr " + str(sr));
            for (unsigned seed : {1u, 2u, 3u})
                check(render(p, h, n, randomBlocks(seed)) == ref, "random blocks sr " + str(sr));
        }
}

void testLoop() {
    for (double sr : kRates) {
        for (double ls : {4.0, 4.1}) { // on the grid, and mid-step ends
            const double le = ls == 4.0 ? 8.0 : 7.3;
            for (int swing : {0, 75}) {
                auto p = gateOn(0.1f);
                p.swing = (float)swing; p.attackMs = 30; p.releaseMs = 200;
                Host h; h.sr = sr; h.loop = true; h.loopStart = ls; h.loopEnd = le; h.start = ls;
                const i64 len = std::llround((le - ls) * sr * 0.5); // integer number of samples at 120 BPM
                const i64 n = len * 6;
                const auto a = render(p, h, n, fixed(512));
                i64 diff = 0;
                for (int pass = 2; pass < 6; ++pass)
                    for (i64 i = 0; i < len; ++i) diff += a[(size_t)(len + i)] != a[(size_t)(pass * len + i)];
                check(diff == 0, "loop passes bit-identical sr " + str(sr) + " ls " + str(ls), (double)diff);
                for (int b : {1, 64, 4096})
                    check(render(p, h, n, fixed(b)) == a, "loop, block " + str(b) + " sr " + str(sr));
                check(render(p, h, n, randomBlocks(9)) == a, "loop, random blocks sr " + str(sr));
                auto hs = h; hs.split = true;
                check(render(p, hs, n, fixed(4096)) == a, "loop wrap inside block == host split sr " + str(sr));
                // onsets inside a later pass, independent positions (1 ms ramps)
                auto q = gateOn(); q.swing = (float)swing;
                const auto o = render(q, h, n, fixed(512));
                if (ls == 4.0) {
                    std::vector<i64> want;
                    for (i64 pass = 0; pass < 6; ++pass)
                        for (i64 k = 16; k < 32; ++k) {
                            const i64 s = pass * len + onsetSample(stepPos(k, 1, swing), 768, 1200, (i64)sr);
                            if (s > 0) want.push_back(s);
                        }
                    const i64 e = onsetError(onsets(o), want, len, n);
                    check(e == 0, "loop onsets sr " + str(sr) + " swing " + str(swing), (double)e);
                }
            }
        }
        // loop whose length is not a whole number of samples: bit identity is impossible, measure the onsets
        auto p = gateOn();
        Host h; h.sr = sr; h.bpm = 137.3; h.loop = true; h.loopStart = 4; h.loopEnd = 8; h.start = 4;
        const double len = 4.0 / (137.3 / (60 * sr));
        const auto o = onsets(render(p, h, (i64)(len * 20), fixed(512)));
        double worst = 0;
        for (auto x : o) {
            const double inPass = std::fmod((double)x, len), stepLen = len / 16;
            double d = std::fmod(inPass, stepLen);
            d = std::min(d, stepLen - d);
            worst = std::max(worst, d);
        }
        std::printf("non-integer loop sr %g: %zu onsets, worst distance from the exact grid %.3f samples\n", sr,
                    o.size(), worst);
        check(o.size() >= 318 && worst < 1.0, "non-integer loop: onsets within 1 sample", worst);
    }
}

void testEnvelope() {
    for (double sr : kRates) {
        for (float ms : {1.0f, 7.5f, 50.0f, 200.0f}) {
            auto p = gateOn(0.25f);
            p.rate = 0; p.attackMs = ms; p.releaseMs = ms; // 1/8 at 120 BPM = 250 ms > 200 ms
            Host h; h.sr = sr;
            const i64 stepN = (i64)sr / 4, want = std::llround(ms * 0.001 * sr);
            const auto o = render(p, h, stepN * 3, fixed(64));
            for (int k : {1, 2}) { // k = 1 release, k = 2 attack
                const float target = k == 1 ? 0.25f : 1.0f, from = k == 1 ? 1.0f : 0.25f;
                const i64 s = k * stepN;
                i64 got = 0;
                while (s + got < (i64)o.size() && o[(size_t)(s + got)] != target) ++got;
                ++got;
                check(o[(size_t)(s - 1)] == from && o[(size_t)s] != from && got == want,
                      "ramp " + str(ms) + " ms sr " + str(sr), (double)(got - want));
                const float mid = o[(size_t)(s + want / 2 - 1)];
                check(std::abs(mid - 0.625f) < 0.02f, "ramp is linear", mid);
            }
        }
        // limited to the step: 200 ms on 1/32 (62.5 ms), swing 75 % (odd step 0.625 of that)
        auto p = gateOn(0.0f);
        p.rate = 3; p.attackMs = p.releaseMs = 200; p.swing = 75;
        Host h; h.sr = sr;
        const i64 n = (i64)sr * 2;
        const auto o = render(p, h, n, fixed(512));
        int bad = 0;
        for (i64 k = 1; k < 30; ++k) {
            const i64 next = onsetSample(stepPos(k + 1, 3, 75), 0, 1200, (i64)sr);
            const float level = (k & 1) ? 0.0f : 1.0f;
            bad += o[(size_t)(next - 1)] != level;
            // the ramp takes the whole step: halfway through it the gain is half way
            const i64 here = onsetSample(stepPos(k, 3, 75), 0, 1200, (i64)sr);
            bad += std::abs(o[(size_t)((here + next) / 2)] - 0.5f) > 0.01f;
        }
        check(bad == 0, "long ramps finish inside the step sr " + str(sr), bad);
    }
}

void testTransparency() {
    std::mt19937 r(5);
    std::uniform_real_distribution<float> d(-1, 1);
    for (double sr : kRates) {
        const i64 n = (i64)sr * 3;
        std::vector<float> in((size_t)n);
        for (auto& x : in) x = d(r);
        Host h; h.sr = sr; h.start = 1001 / 192.0;
        auto same = [&](const Params& p, const char* what) {
            TranceGate g;
            g.prepare(sr);
            auto L = in, R = in;
            run(g, L, R.data(), nullptr, p, h, fixed(512));
            check(std::memcmp(L.data(), in.data(), (size_t)n * 4) == 0 && std::memcmp(R.data(), in.data(), (size_t)n * 4) == 0,
                  std::string("bit-exact: ") + what);
        };
        auto p = gateOn(0.0f); p.on = false; same(p, "off");
        p.on = true; p.mix = 0; same(p, "mix 0");
        p.mix = 100; for (auto& l : p.level) l = 1.0f; same(p, "all levels 1");
        p.trigger = TranceGate::Input; same(p, "all levels 1, Input");
        // runtime: off / mix 0 / levels 1 after a working stretch; exact 10 ms later
        for (int mode = 0; mode < 3; ++mode) {
            auto a = gateOn(0.0f), b = a;
            if (mode == 0) b.on = false;
            if (mode == 1) b.mix = 0;
            if (mode == 2) for (auto& l : b.level) l = 1.0f;
            TranceGate g;
            g.prepare(sr);
            auto L = in;
            HostTransport t;
            t.playing = t.hasPpq = t.hasBpm = true;
            g.process(L.data(), nullptr, nullptr, (int)sr, a, t);
            t.ppq = 2.0;
            g.process(L.data() + (i64)sr, nullptr, nullptr, (int)sr, b, t);
            const i64 from = (i64)sr + (i64)(sr * 0.01);
            check(std::memcmp(L.data() + from, in.data() + from, (size_t)((i64)(2 * sr) - from) * 4) == 0,
                  "bit-exact after switching, mode " + str(mode));
        }
    }
}

// Criterion written before measuring: on a sine of amplitude A the adjacent-sample jump may not exceed
// A * (2 sin(pi f / sr) + 1 / round(1 ms) + 1 / round(5 ms)): the sine itself, the fastest gain ramp (1 ms)
// and the on/mix slew (5 ms).
void testClicks() {
    const double A = 0.9, f = 997.0;
    for (double sr : kRates) {
        const double bound = A * (2 * std::sin(std::numbers::pi * f / sr) + 1.0 / std::llround(sr * 0.001)
                                  + 1.0 / std::llround(sr * 0.005)) + 1e-6;
        const i64 n = (i64)sr * 6;
        std::vector<float> in((size_t)n), key((size_t)n, 0.0f);
        for (i64 i = 0; i < n; ++i) {
            in[(size_t)i] = (float)(A * std::sin(2 * std::numbers::pi * f * i / sr));
            if (i % (i64)(sr / 3) < (i64)(sr / 100)) key[(size_t)i] = 0.8f;
        }
        const char* names[] = {"on/off", "mix", "trigger", "steps", "rate", "swing", "levels", "transport", "seek", "tempo", "onsets"};
        for (int what = 0; what < 11; ++what) {
            TranceGate g;
            g.prepare(sr);
            auto L = in;
            std::mt19937 r(100 + what);
            int flip = 0;
            double ppq = 0;
            for (i64 pos = 0; pos < n;) {
                const i64 len = std::min<i64>(1 + (i64)(r() % 2000), n - pos);
                auto p = gateOn(0.0f);
                HostTransport t;
                t.playing = t.hasPpq = t.hasBpm = true;
                t.bpm = 120;
                const bool alt = (++flip % 2) == 0;
                if (what == 0) p.on = alt;
                if (what == 1) p.mix = (float)(r() % 101);
                if (what == 2) p.trigger = alt;
                if (what == 3) { p.steps = alt ? 32 : 16; for (int i = 16; i < 32; ++i) p.level[i] = 0.5f; }
                if (what == 4) p.rate = (int)(r() % 4);
                if (what == 5) p.swing = (float)(r() % 76);
                if (what == 6) for (auto& l : p.level) l = (float)(r() % 101) / 100.0f;
                if (what == 7) t.playing = alt;
                if (what == 8 && r() % 4 == 0) ppq = (double)(r() % 640) / 10.0 - 4.0;
                if (what == 9) t.bpm = 30.0 + (double)(r() % 271);
                t.ppq = ppq;
                g.process(L.data() + pos, nullptr, key.data() + pos, (int)len, p, t);
                ppq += (double)len * t.bpm / (60 * sr);
                pos += len;
            }
            double worst = 0;
            for (i64 i = 1; i < n; ++i) worst = std::max(worst, (double)std::abs(L[(size_t)i] - L[(size_t)i - 1]));
            check(worst <= bound, std::string("click ") + names[what] + " sr " + str(sr), worst);
            std::printf("click %-9s sr %g: max jump %.5f, bound %.5f\n", names[what], sr, worst, bound);
        }
    }
}

// Plucked tone added to `key` from sample `at`: two harmonics, exponential decay.
void pluck(std::vector<float>& key, double sr, i64 at, double f, double tau, double amp) {
    for (i64 i = at; i < (i64)key.size(); ++i) {
        const double s = (double)(i - at) / sr, w = 2 * std::numbers::pi * f * s;
        key[(size_t)i] += (float)(amp * std::exp(-s / tau) * (0.7 * std::sin(w) + 0.3 * std::sin(2 * w + 1.0)));
    }
}

// Audio 1.0 and level[i] = (i + 1) / 64 make the output identify the step; a restart shows as a return to 1/64.
struct Starts { std::vector<i64> at; i64 firstMove = -1; std::vector<float> out; };
Starts inputRun(double sr, const std::vector<float>& key, float threshDb, int block) {
    Params p;
    p.on = true; p.steps = 32; p.trigger = TranceGate::Input; p.thresholdDb = threshDb;
    p.attackMs = p.releaseMs = 1;
    for (int i = 0; i < 32; ++i) p.level[i] = (float)(i + 1) / 64.0f;
    TranceGate g;
    g.prepare(sr);
    Starts s;
    s.out.assign(key.size(), 1.0f);
    HostTransport t; // stopped, no tempo: 120 BPM
    for (i64 pos = 0; pos < (i64)key.size(); pos += block)
        g.process(s.out.data() + pos, nullptr, key.data() + pos,
                  (int)std::min<i64>(block, (i64)key.size() - pos), p, t);
    const float first = 1.0f / 64.0f;
    for (i64 i = 0; i < (i64)s.out.size(); ++i) {
        const float cur = s.out[(size_t)i], prev = i ? s.out[(size_t)i - 1] : 1.0f;
        if (s.firstMove < 0 && cur != 1.0f) s.firstMove = i;
        // a start: the gain begins to fall from a settled value towards step 0 and arrives at 1/64
        const bool settled = i < 2 || prev == s.out[(size_t)i - 2];
        const i64 end = i + (i64)std::llround(sr * 0.001) - 1;
        if (cur < prev && settled && end < (i64)s.out.size() && s.out[(size_t)end] == first) s.at.push_back(i);
    }
    return s;
}

void testInputTrigger() {
    i64 worstLat = 0;
    for (double sr : kRates) {
        const i64 n = (i64)(sr * 3.0), t0 = (i64)(sr * 0.2);
        for (double f : {41.2, 82.4, 196.0, 1200.0})
            for (double tau : {0.1, 0.5, 1.5})
                for (float th : {-40.0f, -30.0f, -18.0f}) {
                    std::vector<float> key((size_t)n, 0.0f);
                    pluck(key, sr, t0, f, tau, 0.8);
                    const auto s = inputRun(sr, key, th, 512);
                    i64 cross = t0;
                    while (std::abs(key[(size_t)cross]) < std::pow(10.0f, th / 20.0f)) ++cross;
                    const std::string id = " f " + str(f) + " tau " + str(tau) + " th " + str(th) + " sr " + str(sr);
                    check(s.at.size() == 1, "one start on a decaying pluck" + id, (double)s.at.size());
                    const i64 lat = s.firstMove - cross;
                    worstLat = std::max(worstLat, std::llabs(lat));
                    check(s.firstMove >= 0 && lat == 0, "start on the threshold sample" + id, (double)lat);
                }
        // second note: after silence, and over the still ringing first one
        for (double gapTau : {0.05, 0.5}) {
            std::vector<float> key((size_t)n, 0.0f);
            const i64 t1 = t0 + (i64)(sr * 0.8);
            pluck(key, sr, t0, 82.4, gapTau, 0.5);
            pluck(key, sr, t1, 110.0, gapTau, 0.5);
            const auto s = inputRun(sr, key, -30, 64);
            check(s.at.size() == 2 && s.at[1] >= t1 && s.at[1] < t1 + (i64)(sr * 0.005),
                  "retrigger on the next note, tau " + str(gapTau) + " sr " + str(sr), (double)s.at.size());
            if (s.at.size() == 2)
                std::printf("retrigger sr %g tau %g: second start %lld samples after the note begins\n", sr, gapTau,
                            s.at[1] - t1);
        }
        // chugs at 1/8 180 BPM
        std::vector<float> key((size_t)n, 0.0f);
        for (int k = 0; k < 8; ++k) pluck(key, sr, t0 + (i64)(sr * k / 6.0), 82.4, 0.03, 0.7);
        const auto s = inputRun(sr, key, -30, 512);
        check(s.at.size() == 8, "8 palm-muted notes give 8 starts sr " + str(sr), (double)s.at.size());
        // silence: pass-through; pattern loops after its end
        std::vector<float> quiet((size_t)n, 0.001f);
        const auto q = inputRun(sr, quiet, -30, 512);
        check(q.firstMove < 0, "no trigger below the threshold: pass-through");
        std::vector<float> one((size_t)(sr * 9), 0.0f);
        one[100] = 0.9f;
        const auto o = inputRun(sr, one, -30, 512);
        const i64 len = (i64)sr * 4;
        check(o.firstMove == 100 && o.out[(size_t)(100 + len + 1000)] == o.out[(size_t)(100 + 1000)],
              "pattern loops until the next attack sr " + str(sr));
        // null key uses the left channel
        TranceGate a, b;
        a.prepare(sr); b.prepare(sr);
        auto p = gateOn(); p.trigger = TranceGate::Input;
        std::vector<float> src((size_t)n, 0.0f);
        pluck(src, sr, t0, 196, 0.5, 0.8);
        auto x = src, y = src;
        HostTransport t;
        a.process(x.data(), nullptr, nullptr, (int)n, p, t);
        b.process(y.data(), nullptr, src.data(), (int)n, p, t);
        check(x == y && x != src, "null key == left channel");
    }
    std::printf("input trigger: worst latency %lld samples from the first key sample over threshold\n", worstLat);
}

void testMisc() {
    for (double sr : kRates) {
        std::mt19937 r(11);
        std::uniform_real_distribution<float> d(-1, 1);
        std::vector<float> in((size_t)sr * 2);
        for (auto& x : in) x = d(r);
        auto p = gateOn(0.1f); p.swing = 50;
        Host h; h.sr = sr; h.bpm = 137.3;
        TranceGate g;
        g.prepare(sr);
        auto L = in, R = in, M = in;
        run(g, L, R.data(), nullptr, p, h, fixed(512));
        g.reset();
        run(g, M, nullptr, nullptr, p, h, fixed(512));
        check(L == M && R == L && L != in, "mono == left (== right) of stereo, identical after reset sr " + str(sr));

        // stopped / no ppq: internal clock from zero, host bpm or 120
        for (i64 bpm10 : {0, 1373}) {
            auto q = gateOn();
            TranceGate s;
            s.prepare(sr);
            std::vector<float> o((size_t)sr * 4, 1.0f);
            for (i64 pos = 0; pos < (i64)o.size(); pos += 512) {
                HostTransport t;
                t.hasBpm = bpm10 != 0; t.bpm = bpm10 / 10.0;
                t.ppq = 33.3; t.hasPpq = true; // stopped: ignored
                s.process(o.data() + pos, nullptr, nullptr, (int)std::min<i64>(512, (i64)o.size() - pos), q, t);
            }
            const auto want = expected(0, bpm10 ? bpm10 : 1200, (i64)sr, 1, 0, (i64)o.size());
            const i64 e = onsetError(onsets(o), want, 2, (i64)o.size());
            check(e == 0, "internal clock, bpm10 " + str((double)bpm10) + " sr " + str(sr), (double)e);
        }
    }
    // uiStep
    TranceGate g;
    g.prepare(48000);
    float x[8] = {};
    HostTransport t;
    t.playing = t.hasPpq = true; t.ppq = 1.3;
    auto p = gateOn();
    g.process(x, nullptr, nullptr, 8, p, t);
    check(g.uiStep() == 5, "uiStep", g.uiStep());
    p.on = false;
    g.process(x, nullptr, nullptr, 8, p, t);
    check(g.uiStep() == -1, "uiStep off", g.uiStep());
    check(g.latencySamples() == 0, "latency 0");
}

void testRobustness() {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const float vals[] = {nan, inf, -inf, -1e30f, 1e30f, -1, 0, 1, 1000};
    std::mt19937 r(21);
    auto pick = [&] { return vals[r() % 9]; };
    for (double sr : {8000.0, 44100.0, 48000.0, 96000.0, 192000.0}) {
        TranceGate g;
        g.prepare(sr);
        std::vector<float> L(4096), R(4096), K(4096);
        bool ok = true;
        long allocs = 0;
        for (int it = 0; it < 600; ++it) {
            Params p;
            p.on = true; p.steps = (int)(r() % 100) - 50; if (r() % 2) p.steps = 32;
            p.rate = (int)(r() % 100) - 50; p.trigger = (int)(r() % 3);
            p.attackMs = pick(); p.releaseMs = pick(); p.swing = pick(); p.mix = pick(); p.thresholdDb = pick();
            for (auto& l : p.level) l = pick();
            HostTransport t;
            t.playing = r() % 4 != 0; t.hasPpq = r() % 4 != 0; t.hasBpm = r() % 4 != 0; t.looping = r() % 2;
            const double dv[] = {std::nan(""), HUGE_VAL, -HUGE_VAL, -1e300, 1e300, -3.7, 0, 1.5, 8, 137.3, 1e11};
            t.ppq = dv[r() % 11]; t.bpm = dv[r() % 11]; t.loopStart = dv[r() % 11]; t.loopEnd = dv[r() % 11];
            const int n = 1 + (int)(r() % 4096);
            for (int i = 0; i < n; ++i) { L[(size_t)i] = R[(size_t)i] = 0.7f; K[(size_t)i] = (i % 97 == 0) ? pick() : 0.1f; }
            gAllocs = 0; gCount = true;
            g.process(L.data(), R.data(), K.data(), n, p, t);
            gCount = false;
            allocs += gAllocs;
            for (int i = 0; i < n; ++i)
                ok = ok && std::isfinite(L[(size_t)i]) && L[(size_t)i] >= 0 && L[(size_t)i] <= 0.700001f && L[(size_t)i] == R[(size_t)i];
        }
        check(ok, "extreme/NaN params and transport: finite, within input sr " + str(sr));
        check(allocs == 0, "0 allocations in process() sr " + str(sr), (double)allocs);
        float one = 0.5f;
        HostTransport t;
        g.process(&one, nullptr, nullptr, 0, Params{}, t);
        g.process(nullptr, nullptr, nullptr, 8, Params{}, t);
        check(one == 0.5f, "zero length / null left ignored");
    }
}
} // namespace

int main() {
    testGrid();
    testLongRun();
    testSeekAndTempo();
    testTempoInsideBlock();
    testBlockSizes();
    testLoop();
    testEnvelope();
    testTransparency();
    testClicks();
    testInputTrigger();
    testMisc();
    testRobustness();
    std::printf("trance gate core: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
