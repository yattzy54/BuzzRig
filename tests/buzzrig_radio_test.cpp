// 15-core: Radio / Lo-Fi DSP acceptance test.
//   buzzrig_radio_test                      run all checks, print metrics
//   buzzrig_radio_test --render in out [k=v ...]   process a float32 stereo WAV (48 kHz probe etc.)
//   keys: low high drive mode(0..2) mono(0/1) noise(0..2) mix bypass
#include "buzzrig/dsp/RadioLoFi.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using buzzrig::RadioLoFi;
using Mode = RadioLoFi::Mode;
using Noise = RadioLoFi::Noise;

static int failures = 0;
static void check(bool ok, const char* msg, double a = 0, double b = 0) {
    if (!ok) {
        std::printf("FAIL: %s (%.6g, %.6g)\n", msg, a, b);
        ++failures;
    }
}
static double db(double x) { return 20.0 * std::log10(std::max(std::abs(x), 1e-12)); }
static constexpr double kPi = 3.14159265358979323846;

struct Buf { std::vector<float> l, r; };

static double goertzel(const std::vector<float>& x, int from, int n, double f, double sr) {
    const double w = 2 * kPi * f / sr, c = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2 * kPi * i / (n - 1));
        const double s0 = x[from + i] * h + c * s1 - s2;
        s2 = s1; s1 = s0;
    }
    const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
    return 2 * std::hypot(re, im) / (0.5 * n) ;  // hann coherent gain 0.5
}

static RadioLoFi::Parameters linearParams(float low, float high) {
    RadioLoFi::Parameters p;
    p.lowCutHz = low; p.highCutHz = high; p.drivePercent = 0; p.mono = false;
    p.noise = Noise::off; p.mixPercent = 100; p.bypass = false;
    return p;
}

// Steady sine through the whole block API; returns buffers.
static Buf run(double sr, const RadioLoFi::Parameters& p, double f, double amp, double seconds, bool antiphase = false, int block = 512) {
    RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    const int n = static_cast<int>(seconds * sr);
    Buf b; b.l.resize(n); b.r.resize(n);
    for (int i = 0; i < n; ++i) {
        const float x = static_cast<float>(amp * std::sin(2 * kPi * f * i / sr));
        b.l[i] = x; b.r[i] = antiphase ? -x : x;
    }
    for (int i = 0; i < n; i += block) {
        const int m = std::min(block, n - i);
        fx.setParameters(p);
        fx.process(b.l.data() + i, b.r.data() + i, m);
    }
    return b;
}

static double gainDb(double sr, const RadioLoFi::Parameters& p, double f, double ampDb = -24) {
    const double amp = std::pow(10.0, ampDb / 20);
    const Buf b = run(sr, p, f, amp, 0.6);
    const int n = static_cast<int>(0.2 * sr);
    return db(goertzel(b.l, static_cast<int>(0.35 * sr), n, f, sr) / amp);
}

// -3 dB point by bisection on the steady-state gain (linear mode, passband = 0 dB).
static double findCorner(double sr, const RadioLoFi::Parameters& p, double lo, double hi, bool rising) {
    for (int i = 0; i < 24; ++i) {
        const double mid = std::sqrt(lo * hi);
        const double g = gainDb(sr, p, mid);
        const bool above = g > -3.0103;
        if (above == rising) hi = mid; else lo = mid;
    }
    return std::sqrt(lo * hi);
}

static void testCorners(double sr) {
    struct C { float low, high; } cases[] = {{80, 8000}, {420, 2800}, {1500, 8000}, {200, 1000}, {900, 5000}};
    for (auto c : cases) {
        const auto p = linearParams(c.low, c.high);
        RadioLoFi tmp; tmp.prepare(sr); tmp.setParameters(p);
        const double effHigh = tmp.effectiveHighCutHz();
        const double fl = findCorner(sr, p, c.low * 0.4, c.low * 1.6, true);
        const double fh = findCorner(sr, p, effHigh * 0.5, std::min(effHigh * 2.0, 0.49 * sr), false);
        std::printf("  corner sr=%.0f low %.0f -> %.1f (%+.2f%%) high %.0f(eff %.0f) -> %.1f (%+.2f%%)\n", sr, c.low, fl,
                    100 * (fl / c.low - 1), c.high, effHigh, fh, 100 * (fh / effHigh - 1));
        check(std::abs(fl / c.low - 1) <= 0.03, "low corner within 3%", fl, c.low);
        check(std::abs(fh / effHigh - 1) <= 0.03 || effHigh > 0.4 * sr, "high corner within 3%", fh, effHigh);
    }
    // Slope: 18 dB/oct well outside the corners, and flat passband for a wide band.
    const auto p = linearParams(300, 6000);
    const double s1 = gainDb(sr, p, 37.5) - gainDb(sr, p, 75);
    const double s2 = gainDb(sr, p, 12000) - gainDb(sr, p, 24000 > 0.45 * sr ? 0.45 * sr : 24000);
    std::printf("  slope low %.2f dB/oct, mid gain %.3f dB\n", -s1, gainDb(sr, p, 1200));
    check(std::abs(-s1 - 18.0) <= 1.5, "HP slope 18 dB/oct", -s1);
    check(std::abs(gainDb(sr, p, 1200)) <= 0.5, "passband gain 0 dB", gainDb(sr, p, 1200));
    (void)s2;
}

static void testEffectiveHigh() {
    RadioLoFi fx; fx.prepare(48000);
    auto p = linearParams(1500, 1000);
    fx.setParameters(p);
    check(std::abs(fx.effectiveHighCutHz() - 1650.0f) < 0.5f && fx.highCutLimited(), "high cut limited to 1.1 x low", fx.effectiveHighCutHz());
    p = linearParams(420, 2800); fx.setParameters(p);
    check(fx.effectiveHighCutHz() == 2800.0f && !fx.highCutLimited(), "no limit when separated");
    p = linearParams(1000, 1050); fx.setParameters(p);
    check(std::abs(fx.effectiveHighCutHz() - 1100.0f) < 0.5f, "limit 1.1x", fx.effectiveHighCutHz());
    std::printf("  effective high cut: 1500/1000 -> %.1f, 1000/1050 -> %.1f\n", 1650.0, fx.effectiveHighCutHz());
}

static void testMixBypass(double sr) {
    auto p = linearParams(420, 2800); p.drivePercent = 60;
    // Mix 0 and finished bypass are bit-exact dry.
    for (int mode = 0; mode < 2; ++mode) {
        auto q = p;
        if (mode == 0) q.mixPercent = 0; else q.bypass = true;
        RadioLoFi fx; fx.prepare(sr); fx.setParameters(q); fx.reset();
        // For bypass settle the ramp first.
        std::vector<float> w(static_cast<int>(sr * 0.1), 0.25f);
        fx.process(w.data(), w.data(), static_cast<int>(w.size()));
        Buf b = run(sr, q, 440, 0.3, 0.2); Buf ref = run(sr, p, 440, 0.0, 0.01);
        (void)ref;
        RadioLoFi g; g.prepare(sr); g.setParameters(q); g.reset();
        std::vector<float> settle(static_cast<int>(sr * 0.1), 0.f);
        g.process(settle.data(), settle.data(), static_cast<int>(settle.size()));
        std::vector<float> l(4800), r(4800), l0, r0;
        for (int i = 0; i < 4800; ++i) l[i] = r[i] = static_cast<float>(0.3 * std::sin(2 * kPi * 440 * i / sr));
        l0 = l; r0 = r;
        g.process(l.data(), r.data(), 4800);
        bool exact = std::memcmp(l.data(), l0.data(), 4800 * 4) == 0 && std::memcmp(r.data(), r0.data(), 4800 * 4) == 0;
        check(exact, mode == 0 ? "mix 0 is bit-exact dry" : "finished bypass is bit-exact dry");
    }
    // Linear mix: out = dry + m (wet - dry), m = 0.37.
    auto q = p; q.mixPercent = 37;
    auto q1 = p; q1.mixPercent = 100;
    const Buf a = run(sr, q, 700, 0.2, 0.5), w = run(sr, q1, 700, 0.2, 0.5), d = run(sr, q1, 700, 0.2, 0.0);
    double maxErr = 0;
    for (size_t i = static_cast<size_t>(0.3 * sr); i < a.l.size(); ++i) {
        const double dry = 0.2 * std::sin(2 * kPi * 700 * i / sr);
        maxErr = std::max(maxErr, std::abs(a.l[i] - (dry + 0.37 * (w.l[i] - dry))));
    }
    (void)d;
    std::printf("  mix linearity max err %.2e\n", maxErr);
    check(maxErr < 2e-4, "mix linear", maxErr);
    // Bypass transition: smooth (no step larger than a ramp share).
    RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    std::vector<float> l(static_cast<int>(sr * 0.2)), r;
    for (size_t i = 0; i < l.size(); ++i) l[i] = static_cast<float>(0.3 * std::sin(2 * kPi * 440 * i / sr));
    r = l;
    fx.process(l.data(), r.data(), 4800);
    auto pb = p; pb.bypass = true; fx.setParameters(pb);
    std::vector<float> l2(l.begin() + 4800, l.end()), r2 = l2;
    // process rest
    fx.process(l2.data(), r2.data(), static_cast<int>(l2.size()));
    double maxStep = 0;
    for (size_t i = 1; i < l2.size(); ++i) maxStep = std::max<double>(maxStep, std::abs(l2[i] - l2[i - 1]));
    std::printf("  bypass transition max step %.4f (sine step %.4f)\n", maxStep, 0.3 * 2 * kPi * 440 / sr);
    check(maxStep < 0.3 * 2 * kPi * 440 / sr * 2.5, "bypass transition smooth", maxStep);
}

static void testMono(double sr) {
    for (int m = 0; m < 3; ++m) {
        auto p = linearParams(420, 2800); p.mono = true; p.drivePercent = 50; p.mode = static_cast<Mode>(m);
        // L != R input: outputs identical.
        RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
        std::vector<float> l(24000), r(24000);
        for (int i = 0; i < 24000; ++i) { l[i] = static_cast<float>(0.2 * std::sin(2 * kPi * 600 * i / sr)); r[i] = static_cast<float>(0.1 * std::sin(2 * kPi * 900 * i / sr)); }
        fx.process(l.data(), r.data(), 24000);
        bool same = std::memcmp(l.data(), r.data(), 24000 * 4) == 0;
        check(same, "Mono: L == R at mix 100");
        // Antiphase.
        const Buf a = run(sr, p, 700, 0.2, 0.5, true);
        double peak = 0;
        for (size_t i = static_cast<size_t>(0.3 * sr); i < a.l.size(); ++i) peak = std::max<double>(peak, std::abs(a.l[i]));
        std::printf("  mono antiphase residual mode=%d peak %.1f dBFS (input -14 dBFS)\n", m, db(peak));
        if (m == 1) check(db(peak) < -110, "antiphase nulls for odd-symmetric colour", db(peak));
        else check(db(peak) < -20, "antiphase residual (even harmonics only) below -20 dBFS", db(peak));
        // L only: wet is (L+R)/2 -> -6 dB at both outputs in the linear region.
    }
    auto p = linearParams(420, 2800); p.mono = true;
    RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    const double amp = 0.1;
    std::vector<float> l(24000), r(24000, 0.f);
    for (int i = 0; i < 24000; ++i) l[i] = static_cast<float>(amp * std::sin(2 * kPi * 1000 * i / sr));
    fx.process(l.data(), r.data(), 24000);
    const double g = db(goertzel(l, 12000, 8000, 1000, sr) / amp);
    std::printf("  mono L-only gain %.3f dB (expected -6.02 + filter)\n", g);
    check(std::abs(g + 6.02) < 0.4, "L-only into Mono is -6 dB", g);
}

static void testNoise(double sr) {
    for (int k = 0; k < 3; ++k) {
        auto p = linearParams(420, 2800); p.noise = static_cast<Noise>(k); p.mono = (k == 2) ? false : true; p.mixPercent = 100;
        RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
        std::vector<float> l(static_cast<int>(sr * 4)), r(l.size());
        fx.process(l.data(), r.data(), static_cast<int>(l.size()));
        double e = 0, pk = 0; int nz = 0;
        for (size_t i = static_cast<size_t>(sr * 0.5); i < l.size(); ++i) { e += l[i] * l[i]; pk = std::max<double>(pk, std::abs(l[i])); nz += l[i] != 0.f; }
        const double rms = std::sqrt(e / (l.size() - static_cast<size_t>(sr * 0.5)));
        std::printf("  noise=%d mono=%d rms %.1f dBFS peak %.1f dBFS nonzero %d\n", k, p.mono, db(rms), db(pk), nz);
        if (k == 0) check(nz == 0, "Noise Off adds exactly zero", nz);
        else check(nz > 0, "noise present");
        if (k == 2) {
            double corr = 0, el = 0, er = 0;
            for (size_t i = static_cast<size_t>(sr * 0.5); i < l.size(); ++i) { corr += l[i] * r[i]; el += l[i] * l[i]; er += r[i] * r[i]; }
            check(std::abs(corr / std::sqrt(el * er)) < 0.2, "stereo noise decorrelated", corr / std::sqrt(el * er));
        }
        // Reproducible after reset.
        std::vector<float> l2(l.size()), r2(l.size());
        fx.reset(); fx.process(l2.data(), r2.data(), static_cast<int>(l2.size()));
        check(std::memcmp(l.data(), l2.data(), l.size() * 4) == 0, "noise reproducible after reset");
    }
    // Noise off at bypass; mix 0 silent.
    auto p = linearParams(420, 2800); p.noise = Noise::high; p.bypass = true;
    RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    std::vector<float> l(24000, 0.f), r(24000, 0.f);
    fx.process(l.data(), r.data(), 24000);
    bool allz = true; for (float v : l) allz = allz && v == 0.f;
    check(allz, "noise is silent in bypass");
    p.bypass = false; p.mixPercent = 0; fx.setParameters(p); fx.reset();
    fx.process(l.data(), r.data(), 24000);
    allz = true; for (float v : l) allz = allz && v == 0.f;
    check(allz, "noise is silent at Mix 0");
    // Noise switched on mid-stream ramps (no click above hiss+crackle peak).
    p.mixPercent = 100; p.noise = Noise::off; fx.setParameters(p); fx.reset();
    fx.process(l.data(), r.data(), 24000);
    p.noise = Noise::high; fx.setParameters(p);
    std::vector<float> l3(48000, 0.f), r3(48000, 0.f);
    fx.process(l3.data(), r3.data(), 48000);
    double pk = 0; for (float v : l3) pk = std::max<double>(pk, std::abs(v));
    check(db(pk) < -20, "noise switch-on peak", db(pk));
}

static double thd(double sr, const RadioLoFi::Parameters& p, double f, double ampDb, double* alias = nullptr, double* gainOut = nullptr) {
    const double amp = std::pow(10.0, ampDb / 20);
    const Buf b = run(sr, p, f, amp, 0.8);
    const int n = static_cast<int>(0.4 * sr), s = static_cast<int>(0.35 * sr);
    const double fund = goertzel(b.l, s, n, f, sr);
    double h2 = 0;
    for (int k = 2; k * f < 0.45 * sr; ++k) { const double h = goertzel(b.l, s, n, k * f, sr); h2 += h * h; }
    if (gainOut) *gainOut = db(fund / amp);
    if (alias) {
        // Alias probe: energy at a frequency that harmonics only reach by folding (set by caller).
        *alias = 0;
    }
    return db(std::sqrt(h2) / std::max(fund, 1e-12));
}

static void testDrive(double sr) {
    const char* names[3] = {"tube", "transistor", "telephone"};
    for (int m = 0; m < 3; ++m) {
        double prevThd = -200;
        for (int d : {0, 10, 25, 50, 75, 100}) {
            auto p = linearParams(80, 8000); p.drivePercent = static_cast<float>(d); p.mode = static_cast<Mode>(m);
            double g = 0;
            const double t = thd(sr, p, 1000, -18, nullptr, &g);
            std::printf("  %-10s drive %3d: THD %7.2f dB gain@-18dBFS %+6.2f dB\n", names[m], d, t, g);
            if (d > 0 && prevThd > -100) check(t >= prevThd - 0.5, "THD grows with drive", t, prevThd);
            if (d == 0) check(t < -90, "drive 0 is linear", t);
            if (d > 0) check(std::abs(g) < 3.0, "level compensation within 3 dB at -18 dBFS", g);
            prevThd = t;
        }
        // Full-scale peak at max drive: bounded.
        auto p = linearParams(80, 8000); p.drivePercent = 100; p.mode = static_cast<Mode>(m);
        const Buf b = run(sr, p, 300, 1.0, 0.5);
        double pk = 0; for (float v : b.l) pk = std::max<double>(pk, std::abs(v));
        std::printf("  %-10s full-scale 300 Hz at drive 100 peak %.2f dBFS\n", names[m], db(pk));
        check(pk <= 1.0, "no clipping above 0 dBFS at full scale", pk);
        // Aliasing: 5.3 kHz tone, 24x harmonics fold; measure sum of components that are not harmonics of f.
        p.lowCutHz = 80; p.highCutHz = 8000;
        const double f = 5300, amp = std::pow(10.0, -12.0 / 20);
        const Buf a = run(sr, p, f, amp, 0.8);
        const int n = static_cast<int>(0.4 * sr), s = static_cast<int>(0.35 * sr);
        const double fund = goertzel(a.l, s, n, f, sr);
        // Candidate alias bins: fold of 5th harmonic (26.5k -> 21.5k), 6th (31.8k -> 16.2k), 7th (37.1k -> 10.9k).
        const double bins[3] = {21500, 16200, 10900};
        double worst = -200;
        for (double bf : bins) worst = std::max(worst, db(goertzel(a.l, s, n, bf, sr) / fund));
        std::printf("  %-10s alias (5.3 kHz, -12 dBFS, drive 100): worst fold bin %.1f dB re fundamental\n", names[m], worst);
        check(worst < -45, "alias below -45 dB", worst);
    }
}

static void testAutomation(double sr) {
    // Sweep every parameter in blocks of 64; output must stay finite and bounded, no big per-sample jumps.
    RadioLoFi fx; fx.prepare(sr);
    RadioLoFi::Parameters p;
    fx.setParameters(p); fx.reset();
    std::uint32_t rng = 7;
    auto rnd = [&rng]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.0f; };
    double maxAbs = 0, maxStep = 0; bool finite = true;
    float prev = 0;
    std::vector<float> l(64), r(64);
    for (int blk = 0; blk < 4000; ++blk) {
        p.lowCutHz = 80 + 1420 * rnd(); p.highCutHz = 1000 + 7000 * rnd(); p.drivePercent = 100 * rnd();
        p.mode = static_cast<Mode>(static_cast<int>(rnd() * 2.999f)); p.mono = rnd() > 0.5f;
        p.noise = static_cast<Noise>(static_cast<int>(rnd() * 2.999f)); p.mixPercent = 100 * rnd(); p.bypass = rnd() > 0.8f;
        fx.setParameters(p);
        for (int i = 0; i < 64; ++i) { l[i] = static_cast<float>(0.5 * std::sin(2 * kPi * 300 * (blk * 64 + i) / sr)); r[i] = l[i]; }
        fx.process(l.data(), r.data(), 64);
        for (int i = 0; i < 64; ++i) {
            finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
            maxAbs = std::max<double>(maxAbs, std::abs(l[i]));
            maxStep = std::max<double>(maxStep, std::abs(l[i] - prev)); prev = l[i];
        }
    }
    std::printf("  random automation 4000 blocks: finite=%d max|y|=%.3f max step %.3f\n", finite, maxAbs, maxStep);
    check(finite, "automation finite");
    check(maxAbs < 3.0, "automation bounded", maxAbs);
    // Slow smooth sweeps of Low Cut / Mode: no click on a sustained tone.
    for (int what = 0; what < 3; ++what) {
        RadioLoFi g; g.prepare(sr);
        auto q = linearParams(100, 4000); q.drivePercent = 40; q.mono = false;
        g.setParameters(q); g.reset();
        const int total = static_cast<int>(sr * 1.0);
        std::vector<float> a(total), b(total);
        for (int i = 0; i < total; ++i) a[i] = b[i] = static_cast<float>(0.3 * std::sin(2 * kPi * 500 * i / sr));
        for (int i = 0; i < total; i += 64) {
            const double t = static_cast<double>(i) / total;
            if (what == 0) q.lowCutHz = static_cast<float>(100 * std::pow(15.0, t));
            if (what == 1) q.highCutHz = static_cast<float>(4000 * std::pow(0.25, t));
            if (what == 2) q.mode = (i / 6400) % 3 == 0 ? Mode::tube : ((i / 6400) % 3 == 1 ? Mode::transistor : Mode::telephone);
            g.setParameters(q);
            g.process(a.data() + i, b.data() + i, std::min(64, total - i));
        }
        double step = 0;
        for (int i = static_cast<int>(0.1 * sr) + 1; i < total; ++i) step = std::max<double>(step, std::abs(a[i] - a[i - 1]));
        std::printf("  sweep %d max sample step %.4f\n", what, step);
        check(step < 0.3 * 2 * kPi * 500 / sr * 3.5, "sweep click-free", step);
    }
}

static void testBlockAndRate() {
    // Block-size independence (constant parameters): bit-exact.
    auto p = linearParams(300, 3000); p.drivePercent = 45; p.mono = true; p.noise = Noise::low; p.mode = Mode::tube;
    std::vector<float> ref;
    for (int block : {1, 7, 64, 513, 4096}) {
        const Buf b = run(48000, p, 440, 0.25, 0.6, false, block);
        if (ref.empty()) ref = b.l;
        else check(std::memcmp(ref.data(), b.l.data(), ref.size() * 4) == 0, "block-size independent", block);
    }
    // Corner positions at four sample rates.
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) testCorners(sr);
}

// Regression (found on real DI): first sample after reset() must not spike when the input starts at a non-zero value
// (the ADAA memory was primed with F=0 instead of F(0) for the asymmetric Tube colour).
static void testStartTransient(double sr) {
    for (int m = 0; m < 3; ++m)
        for (float amp : {0.001f, 0.05f, 0.9f}) {
            auto p = linearParams(80, 8000); p.drivePercent = 100; p.mode = static_cast<Mode>(m);
            RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
            std::vector<float> l(2048), r;
            for (int i = 0; i < 2048; ++i) l[i] = amp * (i % 64 < 32 ? 1.0f : -1.0f) * (0.2f + 0.8f * ((i * 37) % 11) / 10.0f);
            r = l;
            fx.process(l.data(), r.data(), 2048);
            double pk = 0; for (float v : l) pk = std::max<double>(pk, std::abs(v));
            check(pk < 1.2, "no start-up spike after reset", pk, m);
        }
}

static void testFlushAndReset(double sr) {
    auto p = linearParams(420, 2800); p.drivePercent = 80; p.mode = Mode::telephone;
    RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    std::vector<float> l(4800, 0.9f), r(4800, -0.7f);
    fx.process(l.data(), r.data(), 4800);
    fx.reset();
    std::vector<float> z(4800, 0.f), z2(4800, 0.f);
    fx.process(z.data(), z2.data(), 4800);
    bool zero = true; for (float v : z) zero = zero && v == 0.f;
    check(zero, "reset clears all state (silence in -> silence out)");
    // NaN / Inf input does not poison the state.
    std::vector<float> bad(2000, 0.1f); bad[100] = NAN; bad[200] = INFINITY;
    std::vector<float> bad2 = bad;
    fx.process(bad.data(), bad2.data(), 2000);
    bool fin = true; for (float v : bad) fin = fin && std::isfinite(v);
    check(fin, "non-finite input is sanitised");
    // Impulse tail decays.
    fx.reset(); std::vector<float> im(48000, 0.f), im2(48000, 0.f); im[0] = im2[0] = 1.0f;
    fx.process(im.data(), im2.data(), 48000);
    double tail = 0; for (int i = 24000; i < 48000; ++i) tail = std::max<double>(tail, std::abs(im[i]));
    check(db(tail) < -120, "impulse tail decays", db(tail));
}

static double cpuLoad(double sr, RadioLoFi::Parameters p) {
    RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    const int blocks = 4000, bs = 512;
    std::vector<float> l(bs), r(bs);
    for (int i = 0; i < bs; ++i) l[i] = r[i] = static_cast<float>(0.3 * std::sin(2 * kPi * 220 * i / sr));
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; ++b) { fx.setParameters(p); fx.process(l.data(), r.data(), bs); for (int i = 0; i < bs; ++i) l[i] = r[i] = static_cast<float>(0.3 * std::sin(2 * kPi * 220 * i / sr)); }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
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
    RadioLoFi::Parameters p;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i]; const auto eq = a.find('=');
        const std::string k = a.substr(0, eq); const float v = std::strtof(a.c_str() + eq + 1, nullptr);
        if (k == "low") p.lowCutHz = v; else if (k == "high") p.highCutHz = v; else if (k == "drive") p.drivePercent = v;
        else if (k == "mode") p.mode = static_cast<Mode>(static_cast<int>(v)); else if (k == "mono") p.mono = v != 0;
        else if (k == "noise") p.noise = static_cast<Noise>(static_cast<int>(v)); else if (k == "mix") p.mixPercent = v;
        else if (k == "bypass") p.bypass = v != 0;
    }
    RadioLoFi fx; fx.prepare(sr); fx.setParameters(p); fx.reset();
    for (size_t i = 0; i < l.size(); i += 512) { const int m = static_cast<int>(std::min<size_t>(512, l.size() - i)); fx.process(l.data() + i, r.data() + i, m); }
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
    std::printf("[effective high cut]\n"); testEffectiveHigh();
    std::printf("[block size / sample rates / corners]\n"); testBlockAndRate();
    std::printf("[mix / bypass]\n"); for (double sr : {44100.0, 48000.0, 96000.0}) testMixBypass(sr);
    std::printf("[mono]\n"); testMono(48000);
    std::printf("[noise]\n"); testNoise(48000);
    std::printf("[drive / colours]\n"); testDrive(48000);
    std::printf("[automation]\n"); testAutomation(48000);
    std::printf("[reset / sanitise / start transient]\n"); testStartTransient(48000); testStartTransient(44100); testFlushAndReset(48000);
    RadioLoFi::Parameters cp; cp.mode = Mode::tube; cp.noise = Noise::high; cp.mono = false; cp.drivePercent = 60;
    std::printf("[cpu] stereo 48 kHz: telephone+mono %.3f %%, tube+noise stereo %.3f %%, mono sat at 96 kHz %.3f %%\n",
                cpuLoad(48000, RadioLoFi::Parameters{}), cpuLoad(48000, cp), cpuLoad(96000, RadioLoFi::Parameters{}));
    if (failures) { std::printf("%d check(s) FAILED\n", failures); return 1; }
    std::printf("ALL CHECKS PASSED\n");
    return 0;
}
