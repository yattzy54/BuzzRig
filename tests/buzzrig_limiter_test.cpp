// Output limiter core (24-limiter): ceiling bound, zero latency, stereo link, GR meter against the gain measured from
// the samples, switching and automation, damaged input, block sizes, allocations.
#include "buzzrig/dsp/OutputLimiter.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <numbers>
#include <random>
#include <thread>
#include <vector>

using buzzrig::OutputLimiter;
using Params = OutputLimiter::Params;
using Buf = std::vector<float>;

// --- allocation counter (process() must not allocate) -----------------------
static thread_local long gAllocs = 0;
static thread_local bool gCount = false;
void* operator new(std::size_t n) {
    if (gCount) ++gAllocs;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static int gPass = 0, gFail = 0;
static void check(bool ok, const char* what, double sr, double value) {
    if (ok) ++gPass; else ++gFail;
    std::printf("%s: %s, %.0f Hz (%.6g)\n", ok ? "PASS" : "FAIL", what, sr, value);
}

static double db(double lin) { return 20.0 * std::log10(std::max(lin, 1e-300)); }
static double lin(double d) { return std::pow(10.0, d / 20.0); }
static double peak(const Buf& v, size_t from = 0, size_t to = SIZE_MAX) {
    double p = 0;
    for (size_t i = from; i < std::min(to, v.size()); ++i) p = std::max(p, std::abs(double(v[i]))); // NaN is checked apart
    return p;
}
static bool finite(const Buf& v) {
    for (float s : v) if (!std::isfinite(s)) return false;
    return true;
}
static bool same(const Buf& a, const Buf& b) { return a.size() == b.size() && !std::memcmp(a.data(), b.data(), a.size() * 4); }

static Buf sine(double sr, double f, double amp, double sec) {
    Buf v(static_cast<size_t>(sr * sec));
    for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(amp * std::sin(2 * std::numbers::pi * f * i / sr));
    return v;
}
static Buf noiseBursts(double sr, double amp, double sec, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    Buf v(static_cast<size_t>(sr * sec));
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = std::fmod(i / sr, 0.23);
        v[i] = static_cast<float>(amp * u(rng) * std::exp(-t / 0.04));
    }
    return v;
}

static OutputLimiter& prepared(OutputLimiter& l, double sr) { l.prepare(sr); return l; }
static void run(OutputLimiter& lim, Buf& l, Buf* r, const Params& p, size_t from = 0, size_t to = SIZE_MAX) {
    to = std::min(to, l.size());
    if (to > from) lim.process(l.data() + from, r ? r->data() + from : nullptr, static_cast<int>(to - from), p);
}

static void ceilingBound(double sr) {
    double over = -1000;
    bool ok = true;
    for (float c : {-0.1f, -1.0f, -6.0f, -24.0f}) {
        std::vector<std::pair<Buf, Buf>> in;
        for (double amp : {0.5, 2.0, 16.0, 1000.0, 1e30}) in.push_back({noiseBursts(sr, amp, 0.6, 1), noiseBursts(sr, amp * 0.1, 0.6, 2)});
        for (double f : {41.2, 997.0, sr / 2 - 100}) in.push_back({sine(sr, f, 4, 0.5), sine(sr, f * 0.5, 0.3, 0.5)});
        Buf imp(static_cast<size_t>(sr)), quiet = sine(sr, 110, 0.2, 1);
        for (size_t i = 0; i < imp.size(); i += 4801) imp[i] = (i / 4801) & 1 ? -30.0f : 3.0f;
        in.push_back({imp, quiet});
        in.push_back({quiet, imp}); // the loud channel is the right one
        in.push_back({Buf(4000, std::numeric_limits<float>::max()), Buf(4000, -std::numeric_limits<float>::max())});
        for (auto& [l, r] : in) {
            OutputLimiter lim;
            run(prepared(lim, sr), l, &r, {true, c});
            ok = ok && finite(l) && finite(r);
            over = std::max(over, db(std::max(peak(l), peak(r))) - c);
        }
    }
    check(ok && over <= 0.01, "worst output peak above the ceiling, dB (<= 0.01)", sr, over);
}

static void latencyAndTransparency(double sr) {
    Buf imp(2000);
    imp[700] = 4.0f;
    OutputLimiter lim;
    run(prepared(lim, sr), imp, nullptr, {true, -6.0f});
    size_t at = 0;
    for (size_t i = 0; i < imp.size(); ++i) if (std::abs(imp[i]) > std::abs(imp[at])) at = i;
    bool alone = true;
    for (size_t i = 0; i < imp.size(); ++i) alone = alone && (i == 700 || imp[i] == 0.0f);
    check(at == 700 && alone && OutputLimiter::latencySamples() == 0, "impulse stays in place, delay in samples", sr, double(at) - 700);
    check(std::abs(db(imp[700]) + 6.0) <= 0.01, "impulse comes out at the ceiling, dB error", sr, db(imp[700]) + 6.0);

    const Buf src = sine(sr, 82.4, lin(-1.05), 0.5);
    Buf x = src;
    run(prepared(lim, sr), x, nullptr, {true, -1.0f});
    check(same(x, src) && lim.takeMaxReductionDb() == 0.0f, "on, below the ceiling: bit-exact, GR 0", sr, 0);

    // After a loud second the limiter lets go completely.
    Buf y = sine(sr, 82.4, 4, 1);
    const Buf quiet = sine(sr, 220, 0.3, 4);
    y.insert(y.end(), quiet.begin(), quiet.end());
    run(prepared(lim, sr), y, nullptr, {true, -1.0f});
    check(!std::memcmp(&y[y.size() - 1000], &quiet[quiet.size() - 1000], 4000), "bit-exact again after the release", sr, 0);
}

static void offUntouched(double sr) {
    Buf l = noiseBursts(sr, 8, 0.3, 3), r = l;
    l[5] = std::numeric_limits<float>::quiet_NaN();
    r[6] = std::numeric_limits<float>::infinity();
    l[7] = 1e-42f;
    const Buf l0 = l, r0 = r;
    OutputLimiter lim;
    run(prepared(lim, sr), l, &r, {false, -20.0f});
    check(same(l, l0) && same(r, r0) && lim.takeMaxReductionDb() == 0.0f, "off: buffer bit-exact, GR 0", sr, 0);

    // On, then off: dry again right after the fade, and it stays so.
    Buf x = sine(sr, 82.4, 2, 1);
    const Buf x0 = x;
    const size_t half = x.size() / 2, fade = static_cast<size_t>(std::lround(sr * 0.001 * OutputLimiter::kFadeMs));
    lim.reset();
    run(lim, x, nullptr, {true, -6.0f}, 0, half);
    run(lim, x, nullptr, {false, -6.0f}, half);
    check(!std::memcmp(&x[half + fade], &x0[half + fade], (x.size() - half - fade) * 4) && x[half + 40] != x0[half + 40],
          "switched off: bit-exact after the fade", sr, 0);
}

static void stereoLink(double sr) {
    Buf l = sine(sr, 61, 3, 1), r = sine(sr, 500, 0.25, 1);
    const Buf l0 = l, r0 = r;
    OutputLimiter lim;
    run(prepared(lim, sr), l, &r, {true, -3.0f});
    double worst = 0;
    for (size_t i = 0; i < l.size(); ++i)
        if (std::abs(l0[i]) > 0.02f && std::abs(r0[i]) > 0.02f)
            worst = std::max(worst, std::abs(db(double(l[i]) / l0[i]) - db(double(r[i]) / r0[i])));
    check(worst < 0.001, "both channels get one gain, dB difference", sr, worst);
    const double q = peak(r, r.size() / 10); // the first quarter wave of the loud channel is still below the ceiling
    check(q < 0.25 * 0.5, "the quiet channel is reduced with the loud one, peak", sr, q);

    Buf sl = r0, sr2 = l0;
    OutputLimiter swapped;
    run(prepared(swapped, sr), sl, &sr2, {true, -3.0f});
    check(same(sl, r) && same(sr2, l), "swapped channels give swapped output", sr, 0);

    Buf mono = l0, dupL = l0, dupR = l0;
    OutputLimiter a, b;
    run(prepared(a, sr), mono, nullptr, {true, -3.0f});
    run(prepared(b, sr), dupL, &dupR, {true, -3.0f});
    check(same(mono, dupL) && same(mono, dupR), "mono equals two equal channels", sr, 0);
}

// The meter against the coefficient recovered from the samples over the same window (out / in on a DC-free carrier
// that never gets close to zero: alternating sign).
static void meter(double sr) {
    std::mt19937 rng(5);
    double worst = 0, most = 0;
    OutputLimiter lim;
    lim.prepare(sr);
    for (int w = 0; w < 400; ++w) {
        const bool on = (w / 60) % 3 != 2;                    // also windows with fades and with the limiter off
        const float c = -1.0f - static_cast<float>(w / 90) * 3; // and with a moving ceiling
        double g = 1;
        for (int b = 0; b < 1 + static_cast<int>(rng() % 5); ++b) {
            Buf x(1 + rng() % 700);
            const float amp = static_cast<float>(lin(-20.0 + 32.0 * (rng() % 1000) / 1000.0));
            for (size_t i = 0; i < x.size(); ++i) x[i] = i & 1 ? amp : -amp;
            const Buf in = x;
            run(lim, x, nullptr, {on, c});
            for (size_t i = 0; i < x.size(); ++i) g = std::min(g, double(x[i]) / in[i]);
        }
        const double shown = lim.takeMaxReductionDb();
        worst = std::max(worst, std::abs(shown + db(g)));
        most = std::max(most, shown);
    }
    check(worst <= 0.1 && most > 6, "GR meter against the DSP gain, worst error dB (<= 0.1)", sr, worst);
    check(lim.takeMaxReductionDb() == 0.0f, "reading GR starts a new window", sr, 0);
}

static double maxStep(const Buf& v, size_t from, size_t to) {
    double m = 0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i) m = std::max(m, std::abs(double(v[i]) - v[i - 1]));
    return m;
}

// Allowed step: 1.25x the steepest step of the loudest steady signal around the change (margin set before the run).
static void clicks(double sr) {
    const double amp = 1.2;
    const Buf dry = sine(sr, 197, amp, 2);
    const double steady = maxStep(dry, 0, dry.size());
    double sw = 0, late = -1000;
    for (int phase = 0; phase < 24; ++phase) {
        const size_t p = static_cast<size_t>(sr / 197 * phase / 24), s = static_cast<size_t>(sr);
        Buf x = dry;
        OutputLimiter lim;
        lim.prepare(sr);
        const Params on{true, -12.0f}, off{false, -12.0f};
        const size_t a = s / 2 + p, b = s + p, c = b + s / 300, d = c + s / 400; // c, d: inside the running fade
        run(lim, x, nullptr, off, 0, a);
        run(lim, x, nullptr, on, a, b);
        run(lim, x, nullptr, off, b, c);
        run(lim, x, nullptr, on, c, d);
        run(lim, x, nullptr, off, d);
        sw = std::max(sw, maxStep(x, 0, x.size()) / steady);
        late = std::max(late, db(peak(x, a + s / 100 + 1, b)) + 12.0);
    }
    check(sw <= 1.25, "on/off/return: step against the steady sine (<= 1.25)", sr, sw);
    check(late <= 0.01, "ceiling holds from the end of the switch-on fade, dB", sr, late);

    double aut = 0;
    for (int block : {1, 64, 512}) {
        Buf x = dry;
        OutputLimiter lim;
        lim.prepare(sr);
        for (size_t i = 0; i < x.size(); i += block) {
            const double t = i / sr;
            const float c = t < 1 ? static_cast<float>(-12 + 11 * std::sin(2 * std::numbers::pi * 3 * t)) // sweep
                                  : (static_cast<int>(t * 9) & 1 ? -1.0f : -24.0f);                      // jumps
            run(lim, x, nullptr, {true, c}, i, i + block);
        }
        aut = std::max(aut, maxStep(x, 0, x.size()) / steady);
    }
    check(aut <= 1.25, "ceiling automation: step against the steady sine (<= 1.25)", sr, aut);

    Buf x = dry; // a jump of the ceiling is in force after the ramp
    OutputLimiter lim;
    lim.prepare(sr);
    const size_t s = static_cast<size_t>(sr);
    run(lim, x, nullptr, {true, -1.0f}, 0, s);
    run(lim, x, nullptr, {true, -18.0f}, s);
    check(db(peak(x, s + s / 100 + 1)) + 18 <= 0.01, "lowered ceiling holds after its ramp, dB", sr, db(peak(x, s + s / 100 + 1)) + 18);
}

static void damagedInput(double sr) {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const Buf src = sine(sr, 110, 2, 3);
    Buf l = src, r = src;
    for (size_t i = 1000; i < 1200; ++i) { l[i] = i & 1 ? nan : inf; r[i] = i & 2 ? -inf : 1e-40f; }
    l[1300] = 1e38f;
    for (size_t i = 3000; i < 4000; ++i) l[i] = r[i] = 1e-41f;
    Buf cl = src, cr = src;
    OutputLimiter lim, clean;
    run(prepared(lim, sr), l, &r, {true, -1.0f});
    run(prepared(clean, sr), cl, &cr, {true, -1.0f});
    check(finite(l) && finite(r) && db(std::max(peak(l), peak(r))) + 1 <= 0.01, "NaN/Inf/1e38 input: finite, below the ceiling", sr, db(peak(l)));
    double d = 0;
    for (size_t i = static_cast<size_t>(sr * 2); i < l.size(); ++i) d = std::max(d, std::abs(double(l[i]) - cl[i]));
    check(d < 1e-3, "2 s later the output is that of a clean run, difference", sr, d);

    Buf x = src;
    lim.reset();
    run(lim, x, nullptr, {true, nan});
    check(finite(x), "NaN ceiling parameter: finite output", sr, peak(x));
}

static void blockSizes(double sr) {
    const Buf l0 = noiseBursts(sr, 4, 1.5, 7), r0 = noiseBursts(sr, 1, 1.5, 8);
    // The parameters change at fixed samples (multiples of 4096), so every block size sees the same automation.
    auto params = [](size_t pos) {
        switch ((pos / 4096) % 5) {
            case 0: return Params{true, -1.0f};
            case 1: return Params{true, -9.0f};
            case 2: return Params{false, -9.0f};
            case 3: return Params{true, -3.0f};
            default: return Params{true, -3.0f};
        }
    };
    Buf refL, refR;
    int differ = 0;
    for (int block : {1, 64, 512, 4096, 0}) {
        Buf l = l0, r = r0;
        std::mt19937 rng(9);
        OutputLimiter lim;
        lim.prepare(sr);
        for (size_t i = 0; i < l.size();) {
            const size_t n = std::min<size_t>(block ? block : 1 + rng() % 1500, 4096 - i % 4096);
            run(lim, l, &r, params(i), i, i + n);
            i += n;
        }
        if (refL.empty()) { refL = l; refR = r; }
        else if (!same(l, refL) || !same(r, refR)) ++differ;
    }
    check(differ == 0 && !same(refL, l0), "blocks 1/64/512/4096/random are bit-identical, differing", sr, differ);

    Buf a = l0, b = l0;
    OutputLimiter lim;
    run(prepared(lim, sr), a, nullptr, {true, -6.0f});
    lim.reset();
    run(lim, b, nullptr, {true, -6.0f});
    check(same(a, b), "a run after reset() is bit-identical", sr, 0);
}

// Steady low notes 6 dB over the ceiling must be scaled, not reshaped: residual against a scaled copy of the input.
static void lowNotes(double sr) {
    double worst = -200;
    for (double f : {40.5, 55.0, 73.4, 82.4, 110.0})
        for (double second : {0.0, 0.5}) { // with a second harmonic the crests are asymmetric
            Buf x(static_cast<size_t>(sr * 2));
            for (size_t i = 0; i < x.size(); ++i) {
                const double w = 2 * std::numbers::pi * f * i / sr;
                x[i] = static_cast<float>(2 * lin(-1) / (1 + second) * (std::sin(w) + second * std::cos(2 * w)));
            }
            Buf y = x;
            OutputLimiter lim;
            run(prepared(lim, sr), y, nullptr, {true, -1.0f});
            double xx = 0, xy = 0, yy = 0;
            for (size_t i = x.size() / 2; i < x.size(); ++i) { xx += double(x[i]) * x[i]; xy += double(x[i]) * y[i]; yy += double(y[i]) * y[i]; }
            worst = std::max(worst, 10 * std::log10((yy - xy * xy / xx) / yy + 1e-15));
        }
    check(worst <= -60, "steady 40-110 Hz notes, residual dB (<= -60)", sr, worst);
}

static void allocationsAndThreads(double sr) {
    OutputLimiter lim;
    lim.prepare(sr);
    Buf l = noiseBursts(sr, 4, 0.5, 11), r = l;
    std::atomic<bool> stop{false}, bad{false};
    std::thread ui([&] {
        while (!stop.load()) {
            const float g = lim.takeMaxReductionDb();
            if (!(g >= 0.0f && g < 60.0f)) bad = true;
        }
    });
    gAllocs = 0;
    gCount = true;
    for (size_t i = 0; i < l.size(); i += 64)
        run(lim, l, &r, {(i / 6400) % 4 != 3, (i / 3200) & 1 ? -1.0f : -9.0f}, i, i + 64);
    gCount = false;
    stop = true;
    ui.join();
    check(gAllocs == 0, "allocations in process()", sr, double(gAllocs));
    check(!bad, "GR read from another thread stays in range", sr, 0);
}

int main() {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        ceilingBound(sr);
        latencyAndTransparency(sr);
        offUntouched(sr);
        stereoLink(sr);
        meter(sr);
        clicks(sr);
        damagedInput(sr);
        blockSizes(sr);
        lowNotes(sr);
        allocationsAndThreads(sr);
    }
    std::printf("%d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
