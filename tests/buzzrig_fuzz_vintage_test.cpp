// 06-vintage / 06-modern: Fuzz DSP core acceptance test (every structural check runs for both voicings).
//   buzzrig_fuzz_vintage_test                      run all structural checks
//   buzzrig_fuzz_vintage_test --render in out [k=v ...]   process a float32 stereo WAV
//   keys: mode (0 Vintage, 1 Modern) fuzz bass treble level bypass (physical units: %, dB, dB, dB, 0/1), block (default 512)
// The comparison against Rabea X lives in iterations/06-vintage-eval.py and uses --render.
#include "buzzrig/dsp/FuzzVintage.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <random>
#include <string>
#include <vector>

using buzzrig::FuzzVintage;

// Single-threaded test executable. Count C++ allocations only around the audio calls.
static size_t allocations = 0;
void* operator new(size_t n) {
    ++allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

static int failures = 0;
static constexpr std::uint64_t kVintageGolden = 0xb635117ea5581518ull;  // 06-fuzz-controls: Vintage input gain and Treble cut
static FuzzVintage::Mode gMode = FuzzVintage::Mode::Vintage;   // voicing under test
static FuzzVintage::Parameters mk() { FuzzVintage::Parameters p; p.mode = gMode; return p; }
static void check(bool ok, const char* msg, double a = 0, double b = 0) {
    if (!ok) { std::printf("FAIL: %s (%.6g, %.6g)\n", msg, a, b); ++failures; }
}
static constexpr double kPi = 3.14159265358979323846;
static double db(double x) { return 20.0 * std::log10(std::max(std::abs(x), 1e-12)); }

struct Buf { std::vector<float> l, r; };

static Buf run(double sr, FuzzVintage::Parameters p, const std::vector<float>& in, int block, bool stereo = true) {
    FuzzVintage fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    Buf b{in, in};
    for (size_t i = 0; i < in.size(); i += static_cast<size_t>(block)) {
        const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), in.size() - i));
        fx.process(b.l.data() + i, stereo ? b.r.data() + i : nullptr, n);
    }
    return b;
}

static std::vector<float> sine(double sr, double f, double dbfs, double sec) {
    std::vector<float> x(static_cast<size_t>(sec * sr));
    const double a = std::pow(10.0, dbfs / 20.0);
    for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(a * std::sin(2 * kPi * f * static_cast<double>(i) / sr));
    return x;
}

// DI-like test material: decaying plucks of a few harmonics + a noise floor, deterministic.
static std::vector<float> pluckSignal(double sr, double sec) {
    std::vector<float> x(static_cast<size_t>(sec * sr), 0.0f);
    std::mt19937 rng(7); std::uniform_real_distribution<double> u(-1.0, 1.0);
    const double notes[] = {55.0, 61.7, 82.4, 110.0};
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / sr, ph = std::fmod(t, 0.5);
        const double f = notes[static_cast<int>(t / 0.5) % 4];
        double v = 0;
        for (int k = 1; k <= 6; ++k) v += std::sin(2 * kPi * f * k * t) / k;
        x[i] = static_cast<float>(0.12 * v * std::exp(-ph / 0.18) * std::min(1.0, ph / 0.003) + 0.0005 * u(rng));
    }
    return x;
}

static double rmsOf(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0; for (size_t i = a; i < b; ++i) s += static_cast<double>(x[i]) * x[i];
    return std::sqrt(s / static_cast<double>(b - a));
}
static double goertzel(const std::vector<float>& x, size_t from, size_t n, double f, double sr) {
    const double w = 2 * kPi * f / sr, c = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t i = 0; i < n; ++i) { const double s0 = x[from + i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return 2 * std::hypot(s1 - s2 * std::cos(w), s2 * std::sin(w)) / static_cast<double>(n);
}

static void testBlockIndependenceAndReset() {
    FuzzVintage::Parameters p = mk(); p.fuzzPercent = 63; p.bassDb = 5; p.trebleDb = -4; p.levelDb = 2;
    const auto in = pluckSignal(48000, 2.0);
    std::vector<float> ref;
    for (int block : {1, 7, 64, 513, 4096}) {
        const Buf b = run(48000, p, in, block);
        if (ref.empty()) ref = b.l;
        else check(std::memcmp(ref.data(), b.l.data(), ref.size() * 4) == 0, "block-size independent (bitwise)", block);
    }
    // The two channels are independent and identical for identical input.
    const Buf b = run(48000, p, in, 256);
    check(std::memcmp(b.l.data(), b.r.data(), b.l.size() * 4) == 0, "L == R for identical input");
    // Mono call (right == nullptr) equals the left channel of a stereo call.
    const Buf m = run(48000, p, in, 256, false);
    check(std::memcmp(m.l.data(), b.l.data(), b.l.size() * 4) == 0, "mono call equals stereo left");
    // reset() reproduces the render exactly.
    FuzzVintage fx; fx.prepare(48000); fx.setParameters(p); fx.reset();
    std::vector<float> a1 = in, a2 = in, d = in;
    fx.process(a1.data(), d.data(), static_cast<int>(in.size()));
    fx.reset(); d = in;
    fx.process(a2.data(), d.data(), static_cast<int>(in.size()));
    check(std::memcmp(a1.data(), a2.data(), a1.size() * 4) == 0, "reset reproduces the render bitwise");
    // Silence in -> silence out after reset.
    fx.reset(); std::vector<float> z(4800, 0.f), z2(4800, 0.f);
    fx.process(z.data(), z2.data(), 4800);
    bool zero = true; for (float v : z) zero = zero && v == 0.f;
    check(zero, "silence in -> exact silence out");
}

static void testTail() {
    // After a loud burst the output must settle to silence (below -140 dBFS) within 3 s, at maximum Fuzz and Bass.
    FuzzVintage::Parameters p = mk(); p.fuzzPercent = 100; p.bassDb = 12;
    FuzzVintage fx; fx.prepare(48000); fx.setParameters(p); fx.reset();
    std::vector<float> l = sine(48000, 110, -6, 0.5), r = l;
    l.resize(48000 * 4, 0.0f); r.resize(48000 * 4, 0.0f);
    fx.process(l.data(), r.data(), static_cast<int>(l.size()));
    double tail = 0;
    for (size_t i = 48000 * 3; i < l.size(); ++i) tail = std::max<double>(tail, std::abs(l[i]));
    std::printf("  tail level after 3 s of silence %.1f dBFS\n", db(tail));
    check(db(tail) < -140.0, "burst tail decays to silence", db(tail));
}

static void testSanitise() {
    FuzzVintage::Parameters p = mk(); p.fuzzPercent = 100; p.bassDb = 12; p.trebleDb = 12; p.levelDb = 18;
    FuzzVintage fx; fx.prepare(48000); fx.setParameters(p); fx.reset();
    std::vector<float> bad(4000, 0.1f); bad[100] = NAN; bad[200] = INFINITY; bad[300] = -INFINITY; bad[400] = 1e30f; bad[500] = -1e30f;
    std::vector<float> bad2 = bad;
    fx.process(bad.data(), bad2.data(), 4000);
    bool fin = true; double pk = 0;
    for (float v : bad) { fin = fin && std::isfinite(v); pk = std::max<double>(pk, std::abs(v)); }
    check(fin, "non-finite and huge input stays finite");
    check(pk < 8.0, "output bounded (+18 dBFS) even at maximum Bass/Treble/Level with hostile input", pk);
    // After the bad block the state recovers: a clean tone matches a fresh instance after the settle time.
    const auto tone = sine(48000, 200, -20, 1.0);
    std::vector<float> a = tone, ar = tone;
    fx.process(a.data(), ar.data(), static_cast<int>(a.size()));
    const Buf fresh = run(48000, p, tone, 512);
    double md = 0; for (size_t i = 30000; i < a.size(); ++i) md = std::max<double>(md, std::abs(a[i] - fresh.l[i]));
    check(md < 1e-3, "state recovers after non-finite input", md);
}

static void testBypassAndLevel() {
    const auto in = pluckSignal(48000, 1.5);
    FuzzVintage::Parameters p = mk(); p.bypass = true;
    const Buf b = run(48000, p, in, 256);
    bool exact = FuzzVintage::kLatencySamples == 4;
    for (size_t i = FuzzVintage::kLatencySamples; i < in.size(); ++i) exact = exact && b.l[i] == in[i - FuzzVintage::kLatencySamples];
    check(exact, "bypass is the input delayed by latencySamples() exactly");
    // Toggle bypass on loud material: the wet/dry crossfade is smooth (no step beyond the program's own slope).
    FuzzVintage fx; fx.prepare(48000);
    FuzzVintage::Parameters q = mk(); q.fuzzPercent = 50; fx.setParameters(q); fx.reset();
    const auto tone = sine(48000, 220, -12, 2.0);
    std::vector<float> l = tone, r = tone;
    double maxStep = 0, prev = 0;
    for (size_t i = 0; i < l.size(); i += 64) {
        q.bypass = ((i / 24000) % 2) == 1; fx.setParameters(q);
        fx.process(l.data() + i, r.data() + i, 64);
        for (size_t k = 0; k < 64; ++k) { if (i + k > 2000) maxStep = std::max(maxStep, std::abs(static_cast<double>(l[i + k]) - prev)); prev = l[i + k]; }
    }
    check(maxStep < 0.08, "bypass toggling is click-free", maxStep);
    // Level is the last linear gain at both small-signal and normal playing levels.
    const auto testLevel = [](const std::vector<float>& input, float fuzz) {
        auto params = mk();
        params.fuzzPercent = fuzz;
        const auto outputDb = [&](float level) {
            params.levelDb = level;
            return db(rmsOf(run(48000, params, input, 512).l, 0, input.size()));
        };
        const double ref = outputDb(0);
        for (float level : {-18.f, -6.f, 6.f, 18.f}) {
            const double delta = outputDb(level) - ref;
            check(std::abs(delta - level) <= 0.01, "Level within 0.01 dB", level, delta);
        }
    };
    testLevel(sine(48000, 300, -60, 0.6), 30);
    testLevel(in, 50);
}

// 06-fuzz-controls: the last 250 ms of a 500 ms sine contain an integer
// number of cycles at each probe frequency. All levels are peak dBFS.
static double fundamental(FuzzVintage::Parameters p, double hz) {
    const auto out = run(48000, p, sine(48000, hz, -12, 0.5), 512);
    return db(goertzel(out.l, 12000, 12000, hz, 48000));
}

static void testToneTravel() {
    const bool modern = gMode == FuzzVintage::Mode::Modern;
    for (double hz : {100., 4000., 8000.}) {
        if (modern != (hz == 100.)) continue;
        auto p = mk();
        const double centre = fundamental(p, hz);
        double previous = 0, quarter = 0;
        for (int percent = 0; percent <= (modern ? 100 : 50); percent += 5) {
            (modern ? p.bassDb : p.trebleDb) = static_cast<float>((percent - 50) * 0.24);
            const double gain = fundamental(p, hz) - centre;
            if (percent % 25 == 0)
                std::printf("  %.0f Hz at %d %%: %+.2f dB vs centre\n", hz, percent, gain);
            if (modern) {
                if (percent == 0) check(std::abs(gain + 13.04) <= 1, "Modern Bass minimum", gain);
                if (percent == 100) check(std::abs(gain - 10.93) <= 1, "Modern Bass maximum", gain);
                if (percent > 0) check(gain > previous, "Modern Bass rises every 5 %", previous, gain);
                if (percent % 25 == 0) {
                    if (percent > 0) check(gain - quarter >= 3 && gain - quarter <= 9,
                                           "Modern Bass quarter spans 3 to 9 dB", percent, gain - quarter);
                    quarter = gain;
                }
            } else {
                if (percent == 0) check(gain <= -2, "Vintage Treble minimum cuts at least 2 dB", hz, gain);
                else check(previous - gain <= 0.5, "closing Vintage Treble does not boost highs", hz, previous - gain);
            }
            previous = gain;
        }
    }
}

static double vintageThd(int percent, int inputDb) {
    auto p = mk();
    p.fuzzPercent = static_cast<float>(percent);
    const auto out = run(48000, p, sine(48000, 200, inputDb, 0.5), 512);
    const auto harmonic = [&](int k) { return goertzel(out.l, 12000, 12000, 200.0 * k, 48000); };
    const double h1 = harmonic(1);
    double power = 0;
    for (int k = 2; k <= 100; ++k) {
        const double h = harmonic(k);
        power += h * h;
    }
    const double thd = 100 * std::sqrt(power) / h1;
    check(std::isfinite(thd) && h1 > 0, "Vintage has a measurable fundamental", percent, inputDb);
    std::printf("  Fuzz %3d %% at %d dBFS: THD %.2f %%, H2 %.2f H3 %.2f dBc\n",
                percent, inputDb, thd, db(harmonic(2) / h1), db(harmonic(3) / h1));
    return thd;
}

static void testVintageDynamics() {
    const double loud = vintageThd(50, -12), quiet = vintageThd(50, -48);
    check(std::abs(loud - 42.81) <= 5, "Vintage retains saturation on strong input", loud);
    check(quiet <= 10, "Vintage cleans up on soft input", quiet);
    const double low = vintageThd(0, -24);
    double previous = low;
    for (int percent = 5; percent <= 100; percent += 5) {
        const double current = vintageThd(percent, -24);
        check(current >= previous, "Vintage drive increases with Fuzz", previous, current);
        previous = current;
    }
    check(previous - low >= 15, "Vintage Fuzz travel spans at least 15 THD percentage points", low, previous);
}

static void testAutomation() {
    // Random knob jumps every 64 samples for 10 s on a loud, busy signal: finite, bounded, no steps beyond the signal.
    FuzzVintage fx; fx.prepare(48000);
    FuzzVintage::Parameters p = mk(); fx.setParameters(p); fx.reset();
    const auto in = pluckSignal(48000, 10.0);
    std::vector<float> l = in, r = in;
    std::mt19937 rng(3); std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const auto before = allocations;
    for (size_t i = 0; i < l.size(); i += 64) {
        p.fuzzPercent = 100 * u(rng); p.bassDb = -12 + 24 * u(rng); p.trebleDb = -12 + 24 * u(rng); p.levelDb = -18 + 36 * u(rng);
        fx.setParameters(p);
        fx.process(l.data() + i, r.data() + i, static_cast<int>(std::min<size_t>(64, l.size() - i)));
    }
    check(allocations == before, "no C++ allocations during automation");
    bool fin = true; double pk = 0;
    for (float v : l) { fin = fin && std::isfinite(v); pk = std::max<double>(pk, std::abs(v)); }
    check(fin, "random automation stays finite");
    check(pk < 8.0, "random automation stays bounded", pk);
    // At unity Level and neutral tone the clipper ceiling keeps even a full-scale square wave far below full scale.
    {
        FuzzVintage::Parameters q = mk(); q.fuzzPercent = 100;
        std::vector<float> sq(48000); for (size_t i = 0; i < sq.size(); ++i) sq[i] = (i / 100) % 2 ? 1.0f : -1.0f;
        const Buf o = run(48000, q, sq, 512);
        double m = 0; for (float v : o.l) m = std::max<double>(m, std::abs(v));
        check(m < (gMode == FuzzVintage::Mode::Modern ? 0.5 : 0.2), "neutral settings: full-scale square stays below the voicing ceiling (-14 dBFS Vintage, -6 dBFS Modern)", m);
    }
    // Smooth sweep of each knob over 3 s on a 220 Hz tone: no discontinuity larger than the output's own slope.
    for (int what = 0; what < 4; ++what) {
        FuzzVintage g; g.prepare(48000); FuzzVintage::Parameters q = mk(); g.setParameters(q); g.reset();
        const int total = 3 * 48000;
        std::vector<float> a(static_cast<size_t>(total)), b;
        for (int i = 0; i < total; ++i) a[static_cast<size_t>(i)] = static_cast<float>(0.1 * std::sin(2 * kPi * 220 * i / 48000.0));
        b = a;
        for (int i = 0; i < total; i += 64) {
            const double t = static_cast<double>(i) / total;
            if (what == 0) q.fuzzPercent = static_cast<float>(100 * t);
            if (what == 1) q.bassDb = static_cast<float>(-12 + 24 * t);
            if (what == 2) q.trebleDb = static_cast<float>(-12 + 24 * t);
            if (what == 3) q.levelDb = static_cast<float>(-18 + 36 * t);
            g.setParameters(q);
            g.process(a.data() + i, b.data() + i, std::min(64, total - i));
        }
        double step = 0;
        for (int i = 4800; i < total; ++i) step = std::max<double>(step, std::abs(a[static_cast<size_t>(i)] - a[static_cast<size_t>(i - 1)]));
        // Bound: the steepest edge the same tone produces with the knob parked at either end or the middle.
        double bound = 0;
        for (double t : {0.0, 0.5, 1.0}) {
            FuzzVintage::Parameters s = mk();
            if (what == 0) s.fuzzPercent = static_cast<float>(100 * t);
            if (what == 1) s.bassDb = static_cast<float>(-12 + 24 * t);
            if (what == 2) s.trebleDb = static_cast<float>(-12 + 24 * t);
            if (what == 3) s.levelDb = static_cast<float>(-18 + 36 * t);
            std::vector<float> in2(48000);
            for (size_t i = 0; i < in2.size(); ++i) in2[i] = static_cast<float>(0.1 * std::sin(2 * kPi * 220 * static_cast<double>(i) / 48000.0));
            const Buf st = run(48000, s, in2, 64);
            for (size_t i = 24000; i < st.l.size(); ++i) bound = std::max<double>(bound, std::abs(st.l[i] - st.l[i - 1]));
        }
        std::printf("  sweep %d max sample step %.4f (parked-knob bound %.4f)\n", what, step, bound);
        check(step <= 1.25 * bound, "knob sweep is click-free", step, bound);
    }
}

static void testModeSwitch() {
    // Vintage <-> Modern on a loud tone, every 0.3 s, 64-sample blocks: no click beyond the voicings' own slopes,
    // no dropout, and after the fade the output is the new voicing's steady state.
    const auto tone = sine(48000, 220, -12, 3.0);
    auto steady = [&](FuzzVintage::Mode m) {
        FuzzVintage::Parameters q; q.mode = m; q.fuzzPercent = 70;
        return run(48000, q, tone, 64);
    };
    const Buf sv = steady(FuzzVintage::Mode::Vintage), sm = steady(FuzzVintage::Mode::Modern);
    double bound = 0, minRms = 1e9;
    for (const Buf* b : {&sv, &sm}) {
        for (size_t i = 24000; i < b->l.size(); ++i) bound = std::max<double>(bound, std::abs(b->l[i] - b->l[i - 1]));
        for (size_t i = 24000; i + 240 <= b->l.size(); i += 240) minRms = std::min(minRms, rmsOf(b->l, i, i + 240));
    }
    FuzzVintage fx; fx.prepare(48000);
    FuzzVintage::Parameters q; q.fuzzPercent = 70; fx.setParameters(q); fx.reset();
    std::vector<float> l = tone, r = tone;
    for (size_t i = 0; i < l.size(); i += 64) {
        q.mode = ((i / 14400) % 2) ? FuzzVintage::Mode::Modern : FuzzVintage::Mode::Vintage; fx.setParameters(q);
        fx.process(l.data() + i, r.data() + i, static_cast<int>(std::min<size_t>(64, l.size() - i)));
    }
    double step = 0, minWin = 1e9;
    for (size_t i = 24000; i < l.size(); ++i) step = std::max<double>(step, std::abs(l[i] - l[i - 1]));
    for (size_t i = 24000; i + 240 <= l.size(); i += 240) minWin = std::min(minWin, rmsOf(l, i, i + 240));
    std::printf("  mode switch: max step %.4f (voicing bound %.4f), min 5 ms RMS %.4f (voicing min %.4f)\n", step, bound, minWin, minRms);
    check(step <= 1.25 * bound, "mode switching is click-free", step, bound);
    check(minWin >= 0.5 * minRms, "mode switching has no dropout", minWin, minRms);
    // 0.3 s after the last switch (to Modern at 1.2 s*... index), the output equals steady-state Modern.
    // Switches happen at i = 14400*k; the last one before the end of the 3 s tone is k = 9 -> 129600 (Modern).
    double md = 0; for (size_t i = 129600 + 9600; i < l.size(); ++i) md = std::max<double>(md, std::abs(l[i] - sm.l[i]));
    check(md < 2e-3, "after the crossfade the output is the new voicing's steady state", md);
}

// ---- 06-modern-fit2: level-dependent tone depth of the Modern voicing (low-level parallel path) ----
static double toneGainDb(FuzzVintage::Parameters p, double f, double dbfs) {
    const auto in = sine(48000, f, dbfs, 0.6);
    const Buf o = run(48000, p, in, 256);
    return db(goertzel(o.l, 14400, 12000, f, 48000)) - dbfs;
}
static std::uint64_t fnv1a(const std::vector<float>& x) {
    std::uint64_t h = 1469598103934665603ull;
    for (float v : x) { std::uint32_t u; std::memcpy(&u, &v, 4); for (int k = 0; k < 4; ++k) { h ^= (u >> (8 * k)) & 0xffu; h *= 1099511628211ull; } }
    return h;
}
static void testModernLowLevelTone() {
    // The reference Bass/Treble are shallow below about -60 dBFS and reach full depth by about -45 dBFS (Rabea X Modern, 06-modern-fit2).
    FuzzVintage::Parameters c = mk(), b0 = mk(), t1 = mk();
    b0.bassDb = -12; t1.trebleDb = 12;
    const double bs = toneGainDb(b0, 40, -84) - toneGainDb(c, 40, -84), bl = toneGainDb(b0, 40, -24) - toneGainDb(c, 40, -24);
    const double ts = toneGainDb(t1, 1000, -84) - toneGainDb(c, 1000, -84), tl = toneGainDb(t1, 1000, -24) - toneGainDb(c, 1000, -24);
    std::printf("  tone depth small/limited: Bass 0 at 40 Hz %.1f / %.1f dB (reference -5.6 / -16.1), Treble 100 at 1 kHz %.1f / %.1f dB (reference +6.7 / +9.0)\n", bs, bl, ts, tl);
    check(bs > -8.0 && bs < -3.5, "Bass 0: small-signal depth at 40 Hz is shallow (reference -5.6 dB)", bs);
    check(bl < -14.0 && bl > -19.5, "Bass 0: limited-state depth at 40 Hz is full (reference -16.1 dB)", bl);
    check(ts > 5.0 && ts < 8.5, "Treble 100: small-signal depth at 1 kHz (reference +6.7 dB)", ts);
    check(tl > 7.5 && tl < 11.0, "Treble 100: limited-state depth at 1 kHz (reference +9.0 dB)", tl);
    // 06-modern-fit3: mid-level gain expansion. The reference gain at 100/200 Hz rises by about +1.8 dB at -54...-48 dBFS before the clipper
    // compresses (centre, Fuzz 50 %: 200 Hz 22.35 / 22.03 dB at -54 / -48, 100 Hz 17.8 / 18.0 dB, small signal 20.6 / 16.6 dB); it is absent at Fuzz 0 (flat to -0.1 dB up to -30 dBFS).
    // The absolute gain is checked (the small-signal gain of the core is 0.9 dB above the reference at 200 Hz, see iterations/06-modern-fit3.md).
    FuzzVintage::Parameters z0 = mk();
    z0.fuzzPercent = 0;
    const double g200a = toneGainDb(c, 200, -54), g200b = toneGainDb(c, 200, -48), g100a = toneGainDb(c, 100, -54), g100b = toneGainDb(c, 100, -48);
    const double z0d = toneGainDb(z0, 200, -30) - toneGainDb(z0, 200, -84);
    std::printf("  mid-level gain: 200 Hz %.2f / %.2f dB at -54 / -48 (reference 22.35 / 22.03; fit2 build 21.2 / 20.6), 100 Hz %.2f / %.2f dB (reference 17.8 / 18.0; fit2 build 16.7 / 16.5), Fuzz 0 at -30 %+.2f dB (reference -0.1)\n", g200a, g200b, g100a, g100b, z0d);
    check(std::abs(g200a - 22.35) < 0.7 && std::abs(g200b - 22.03) < 0.7, "centre: 200 Hz gain at -54 / -48 dBFS follows the reference expansion", g200a, g200b);
    check(std::abs(g100a - 17.8) < 0.9 && std::abs(g100b - 18.0) < 0.9, "centre: 100 Hz gain at -54 / -48 dBFS follows the reference expansion", g100a, g100b);
    check(std::abs(z0d) < 0.4, "Fuzz 0: no mid-level expansion (reference flat)", z0d);
    // The centre setting must not gain third-order distortion from that path: 200 Hz at -60 dBFS (reference H3 -57.4 dBc, H2 -63.2 dBc).
    const Buf o = run(48000, c, sine(48000, 200, -60, 0.6), 256);
    const double f1 = goertzel(o.l, 14400, 12000, 200, 48000), h2 = db(goertzel(o.l, 14400, 12000, 400, 48000) / f1), h3 = db(goertzel(o.l, 14400, 12000, 600, 48000) / f1);
    std::printf("  centre 200 Hz -60 dBFS: H2 %.1f dBc, H3 %.1f dBc (reference -63.2 / -57.4)\n", h2, h3);
    check(h3 < -52.0, "centre setting: H3 at -60 dBFS stays at the reference level", h3);
    check(h2 < -56.0, "centre setting: H2 at -60 dBFS stays at the reference level", h2);
    // Knob automation in the transition region (-54 dBFS) is click-free: bass / treble / fuzz swept over 3 s.
    for (int what = 0; what < 3; ++what) {
        FuzzVintage g; g.prepare(48000); FuzzVintage::Parameters q = mk(); g.setParameters(q); g.reset();
        const int total = 3 * 48000;
        std::vector<float> a(static_cast<size_t>(total)), b;
        for (int i = 0; i < total; ++i) a[static_cast<size_t>(i)] = static_cast<float>(0.002 * std::sin(2 * kPi * 220 * i / 48000.0));
        b = a;
        for (int i = 0; i < total; i += 64) {
            const double t = static_cast<double>(i) / total;
            if (what == 0) q.bassDb = static_cast<float>(-12 + 24 * t);
            if (what == 1) q.trebleDb = static_cast<float>(-12 + 24 * t);
            if (what == 2) q.fuzzPercent = static_cast<float>(100 * t);
            g.setParameters(q);
            g.process(a.data() + i, b.data() + i, std::min(64, total - i));
        }
        double step = 0, bound = 0;
        for (int i = 4800; i < total; ++i) step = std::max<double>(step, std::abs(a[static_cast<size_t>(i)] - a[static_cast<size_t>(i - 1)]));
        for (double t : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            FuzzVintage::Parameters s = mk();
            if (what == 0) s.bassDb = static_cast<float>(-12 + 24 * t);
            if (what == 1) s.trebleDb = static_cast<float>(-12 + 24 * t);
            if (what == 2) s.fuzzPercent = static_cast<float>(100 * t);
            std::vector<float> in2(48000);
            for (size_t i = 0; i < in2.size(); ++i) in2[i] = static_cast<float>(0.002 * std::sin(2 * kPi * 220 * static_cast<double>(i) / 48000.0));
            const Buf st = run(48000, s, in2, 64);
            for (size_t i = 24000; i < st.l.size(); ++i) bound = std::max<double>(bound, std::abs(st.l[i] - st.l[i - 1]));
        }
        std::printf("  transition-level sweep %d: max step %.5f (parked bound %.5f)\n", what, step, bound);
        check(step <= 1.25 * bound, "automation at -54 dBFS is click-free", step, bound);
    }
    // Block independence with the extreme tone settings at the transition level (bitwise).
    FuzzVintage::Parameters e = mk(); e.fuzzPercent = 18; e.bassDb = -12; e.trebleDb = 12;
    const auto in = sine(48000, 98, -54, 1.0);
    const Buf r1 = run(48000, e, in, 1), r2 = run(48000, e, in, 64), r3 = run(48000, e, in, 513);
    check(std::memcmp(r1.l.data(), r2.l.data(), r1.l.size() * 4) == 0 && std::memcmp(r1.l.data(), r3.l.data(), r1.l.size() * 4) == 0, "block independent at the transition level (bitwise)");
}
// ---- 06-modern-fit4: clean feed ahead of the clipper (reference: Rabea X Modern, centre setting, iterations/06-modern-fit4.md) ----
static void testModernLowStringDrive() {
    const FuzzVintage::Parameters c = mk();
    // A steady 55 Hz tone with eight 1/k harmonics: the reference limits it to one square wave per period; a clipper behind the bare high-pass
    // chops it into several pulses and loses 2.5 dB (criterion V8 on plucks). No input decay is involved.
    const auto saw = [](double dbfs) {
        std::vector<float> x(24000); double pk = 0; std::vector<double> d(x.size());
        for (std::size_t i = 0; i < d.size(); ++i) { for (int k = 1; k <= 8; ++k) d[i] += std::sin(2 * M_PI * 55 * k * static_cast<double>(i) / 48000) / k; pk = std::max(pk, std::abs(d[i])); }
        for (std::size_t i = 0; i < d.size(); ++i) x[i] = static_cast<float>(d[i] / pk * std::pow(10.0, dbfs / 20));
        return x;
    };
    const auto rmsDb = [](const std::vector<float>& y) { double e = 0; for (std::size_t i = 9600; i < 19200; ++i) e += static_cast<double>(y[i]) * y[i]; return 10 * std::log10(e / 9600); };
    const double s18 = rmsDb(run(48000, c, saw(-18), 256).l), s30 = rmsDb(run(48000, c, saw(-30), 256).l);
    std::printf("  saw 55 Hz: %.2f / %.2f dBFS RMS at -18 / -30 dBFS (reference -23.3 / -25.8)\n", s18, s30);
    check(std::abs(s18 + 23.3) < 1.0 && std::abs(s30 + 25.8) < 1.5, "low-string multi-harmonic tone keeps the reference level", s18, s30);
    // The low-frequency phase lead of the drive high-pass vanishes as the level rises (55 Hz, -12 against -66 dBFS: reference -66 deg;
    // the core starts from a small-signal lead of 92 deg instead of 74, so it has up to 20 deg more to lose).
    const auto phase = [&](double dbfs) {
        const auto y = run(48000, c, sine(48000, 55, dbfs, 0.6), 256).l; double a = 0, b = 0;
        for (std::size_t i = 9600; i < 19200; ++i) { const double w = 2 * M_PI * 55 * static_cast<double>(i) / 48000; a += y[i] * std::sin(w); b += y[i] * std::cos(w); }
        return std::atan2(b, a) * 180 / M_PI;
    };
    const double dp = std::remainder(phase(-12) - phase(-66), 360.0);
    std::printf("  55 Hz phase shift from -66 to -12 dBFS: %.0f deg (reference -66)\n", dp);
    check(dp < -45 && dp > -105, "low-frequency phase lead vanishes in the limited state", dp);
    // Onset of limiting (criterion V5.a): 200 Hz at -48 dBFS, THD H2-H9, reference -32.2 dB.
    const auto o = run(48000, c, sine(48000, 200, -48, 0.6), 256).l;
    const double f1 = goertzel(o, 14400, 12000, 200, 48000); double e = 0;
    for (int k = 2; k <= 9; ++k) { const double h = goertzel(o, 14400, 12000, 200.0 * k, 48000); e += h * h; }
    const double thd = db(std::sqrt(e) / f1);
    std::printf("  200 Hz -48 dBFS: THD %.1f dB (reference -32.2)\n", thd);
    check(std::abs(thd + 32.2) < 3.0, "THD at the onset of limiting follows the reference", thd);
}
// Guard Vintage against unintended changes when updating the shared core.
static void testVintageGolden() {
    const auto in = pluckSignal(48000, 2.0);
    FuzzVintage::Parameters p; p.mode = FuzzVintage::Mode::Vintage; p.fuzzPercent = 63; p.bassDb = 5; p.trebleDb = -4; p.levelDb = 2;
    const std::uint64_t h = fnv1a(run(48000, p, in, 256).l);
    std::printf("  Vintage golden hash %016llx\n", static_cast<unsigned long long>(h));
    check(h == kVintageGolden, "Vintage output is bitwise unchanged (golden hash)");
}

static void testRates() {
    // Small-signal gain at 1 kHz (-80 dBFS) must be the same at every host rate (identified at 48 kHz).
    double g48 = 0;
    for (double sr : {48000.0, 44100.0, 96000.0, 192000.0}) {
        FuzzVintage::Parameters p = mk();
        const auto x = sine(sr, 1000, -80, 0.5);
        const Buf b = run(sr, p, x, 512);
        const size_t from = static_cast<size_t>(0.25 * sr), n = static_cast<size_t>(0.2 * sr);
        const double g = db(goertzel(b.l, from, n, 1000, sr) / std::pow(10.0, -80.0 / 20.0));
        if (sr == 48000.0) g48 = g;
        std::printf("  %.0f Hz: gain at 1 kHz %.3f dB\n", sr, g);
        if (sr != 48000.0) check(std::abs(g - g48) < 0.3, "sample-rate independent response", g, g48);
        bool fin = true; for (float v : b.l) fin = fin && std::isfinite(v);
        check(fin, "finite at this rate", sr);
    }
}

static double cpuLoad(double sr, FuzzVintage::Parameters p) {
    FuzzVintage fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    const int blocks = 3000, bs = 512;
    std::vector<float> src = pluckSignal(sr, static_cast<double>(bs) / sr * 64), l(bs), r(bs);
    const auto t0 = std::chrono::steady_clock::now();
    double sink = 0;
    for (int b = 0; b < blocks; ++b) {
        const size_t off = static_cast<size_t>(b % 64) * bs;
        for (int i = 0; i < bs; ++i) l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = src[off + static_cast<size_t>(i)];
        fx.setParameters(p); fx.process(l.data(), r.data(), bs); sink += l[0];
    }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (sink == 12345.678) std::printf("?");
    return 100.0 * sec / (static_cast<double>(blocks) * bs / sr);
}

static bool readWav(const char* path, std::vector<float>& l, std::vector<float>& r, std::uint32_t& sr) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t pos = 12; std::uint16_t ch = 2;
    while (pos + 8 <= raw.size()) {
        std::uint32_t sz; std::memcpy(&sz, &raw[pos + 4], 4);
        if (!std::memcmp(&raw[pos], "fmt ", 4)) { std::memcpy(&ch, &raw[pos + 10], 2); std::memcpy(&sr, &raw[pos + 12], 4); }
        if (!std::memcmp(&raw[pos], "data", 4)) {
            const size_t n = sz / (4 * ch);
            l.resize(n); r.resize(n);
            for (size_t i = 0; i < n; ++i) { std::memcpy(&l[i], &raw[pos + 8 + i * 4 * ch], 4); std::memcpy(&r[i], &raw[pos + 8 + i * 4 * ch + (ch > 1 ? 4 : 0)], 4); }
            return true;
        }
        pos += 8 + sz + (sz & 1);
    }
    return false;
}

static int renderMode(int argc, char** argv) {
    if (argc < 4) return 2;
    std::vector<float> l, r; std::uint32_t sr = 48000;
    if (!readWav(argv[2], l, r, sr)) { std::fprintf(stderr, "cannot read %s\n", argv[2]); return 2; }
    FuzzVintage::Parameters p; int block = 512;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i]; const auto eq = a.find('=');
        const std::string k = a.substr(0, eq); const float v = std::strtof(a.c_str() + eq + 1, nullptr);
        if (k == "fuzz") p.fuzzPercent = v; else if (k == "bass") p.bassDb = v; else if (k == "treble") p.trebleDb = v;
        else if (k == "level") p.levelDb = v; else if (k == "mode") p.mode = v != 0 ? FuzzVintage::Mode::Modern : FuzzVintage::Mode::Vintage; else if (k == "bypass") p.bypass = v != 0; else if (k == "block") block = static_cast<int>(v);
    }
    FuzzVintage fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    for (size_t i = 0; i < l.size(); i += static_cast<size_t>(block)) {
        const int m = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), l.size() - i));
        fx.process(l.data() + i, r.data() + i, m);
    }
    std::ofstream o(argv[3], std::ios::binary);
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(l.size() * 8), riff = 36 + dataBytes, fmtSize = 16, rate = sr, byteRate = sr * 8;
    const std::uint16_t tag = 3, ch = 2, align = 8, bits = 32;
    o.write("RIFF", 4); o.write(reinterpret_cast<const char*>(&riff), 4); o.write("WAVEfmt ", 8);
    o.write(reinterpret_cast<const char*>(&fmtSize), 4); o.write(reinterpret_cast<const char*>(&tag), 2); o.write(reinterpret_cast<const char*>(&ch), 2);
    o.write(reinterpret_cast<const char*>(&rate), 4); o.write(reinterpret_cast<const char*>(&byteRate), 4);
    o.write(reinterpret_cast<const char*>(&align), 2); o.write(reinterpret_cast<const char*>(&bits), 2);
    o.write("data", 4); o.write(reinterpret_cast<const char*>(&dataBytes), 4);
    for (size_t i = 0; i < l.size(); ++i) { o.write(reinterpret_cast<const char*>(&l[i]), 4); o.write(reinterpret_cast<const char*>(&r[i]), 4); }
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--render")) return renderMode(argc, argv);
    for (const auto mode : {FuzzVintage::Mode::Vintage, FuzzVintage::Mode::Modern}) {
        gMode = mode;
        std::printf("===== %s =====\n", mode == FuzzVintage::Mode::Vintage ? "Vintage" : "Modern");
        std::printf("[block size / reset / channels]\n"); testBlockIndependenceAndReset();
        std::printf("[tail]\n"); testTail();
        std::printf("[sanitise]\n"); testSanitise();
        std::printf("[bypass / level]\n"); testBypassAndLevel();
        std::printf("[tone travel]\n"); testToneTravel();
        if (mode == FuzzVintage::Mode::Vintage) testVintageDynamics();
        std::printf("[automation]\n"); testAutomation();
        if (mode == FuzzVintage::Mode::Modern) { std::printf("[low-level tone path]\n"); testModernLowLevelTone(); std::printf("[low-string drive]\n"); testModernLowStringDrive(); }
        else { std::printf("[golden]\n"); testVintageGolden(); }
        std::printf("[sample rates]\n"); testRates();
        FuzzVintage::Parameters hot = mk(); hot.fuzzPercent = 100; hot.bassDb = 6; hot.trebleDb = 6;
        const double c48 = cpuLoad(48000, mk()), c48h = cpuLoad(48000, hot), c96 = cpuLoad(96000, mk());
        std::printf("[cpu] stereo, one core: 48 kHz default %.3f %%, 48 kHz fuzz 100 %.3f %%, 96 kHz %.3f %%\n", c48, c48h, c96);
        check(c48 < 2.0 && c48h < 2.0 && c96 < 4.0, "CPU within budget", c48, c96);
    }
    std::printf("===== mode switch =====\n"); testModeSwitch();
    {   // both voicings running during a crossfade must still fit the budget
        FuzzVintage::Parameters x; x.fuzzPercent = 100;
        FuzzVintage fx; fx.prepare(48000); fx.setParameters(x); fx.reset();
        const int bs = 512; std::vector<float> l(bs), r(bs);
        const auto src = pluckSignal(48000, 64.0 * bs / 48000.0);
        const auto t0 = std::chrono::steady_clock::now(); double sink = 0;
        for (int b = 0; b < 3000; ++b) {   // flip the mode every block: always crossfading
            x.mode = (b & 1) ? FuzzVintage::Mode::Modern : FuzzVintage::Mode::Vintage; fx.setParameters(x);
            for (int i = 0; i < bs; ++i) l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = src[static_cast<size_t>(b % 64) * bs + static_cast<size_t>(i)];
            fx.process(l.data(), r.data(), bs); sink += l[0];
        }
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double load = 100.0 * sec / (3000.0 * bs / 48000.0);
        if (sink == 12345.678) std::printf("?");
        std::printf("[cpu] both voicings running (mode flipped every block): %.3f %%\n", load);
        check(load < 4.0, "CPU during a crossfade within budget", load);
    }
    if (failures) { std::printf("%d check(s) FAILED\n", failures); return 1; }
    std::printf("ALL CHECKS PASSED\n");
    return 0;
}
