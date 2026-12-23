// 25-cloud: isolated checks of the granular cloud core, measured on its output, and a comparison with Texture.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_grain_cloud_test.cpp -o buzzrig_grain_cloud_test
//   buzzrig_grain_cloud_test                 checks, exit code 1 on failure
//   buzzrig_grain_cloud_test --di FILE.wav   level and peak on a recording (report only)
//   buzzrig_grain_cloud_test --bench         CPU load
#include "buzzrig/dsp/GlitchCore.h" // Texture, read only: for the comparison
#include "buzzrig/dsp/GrainCloud.h"

#include <chrono>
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

using buzzrig::GlitchCore;
using buzzrig::GrainCloud;
using P = GrainCloud::Params;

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

// Acceptance limits, fixed before the first run. Levels are long-term RMS at Mix 100 against the input.
constexpr double kMaxRiseDb = 2.0;        // any signal, any setting: never louder than this
constexpr double kNoiseLevelDb = 1.5;     // white noise, density * size >= 4, Spread >= 5 %: within +-
constexpr double kDensityRiseDb = 1.5;    // density 10 -> 80 at Size 300 ms: rise at most
constexpr double kPeakGainDb = 12.0;      // peak over the input peak, any setting
constexpr double kClickMargin = 1.25;     // times the stationary maximum adjacent-sample jump (sine)
constexpr double kDcStep = 0.02;          // adjacent-sample jump with a constant 0.5 at the input
constexpr double kStereoCorrelation = 0.6; // L/R of the wet noise at Spread 100: at most

const double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr double kPi = std::numbers::pi;

int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.8g)\n", what, v); }
}

using Buf = std::vector<float>;
double db(double g) { return 20.0 * std::log10(g + 1e-30); }

Buf sine(int n, double sr, double f, double amp = 0.3) {
    Buf v(n);
    for (int i = 0; i < n; ++i) v[i] = static_cast<float>(amp * std::sin(2 * kPi * f * i / sr + 0.3));
    return v;
}
Buf noise(int n, unsigned seed) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-0.3f, 0.3f);
    Buf v(n);
    for (auto& x : v) x = d(r);
    return v;
}
// Held harmonic tones (six partials, 1/k). `chord`: E2, B2, E3 together, otherwise E2 alone.
Buf tones(int n, double sr, bool chord) {
    Buf v(n, 0.0f);
    for (double f : {82.41, 123.47, 164.81}) {
        for (int k = 1; k <= 6; ++k)
            for (int i = 0; i < n; ++i)
                v[i] += static_cast<float>(0.12 / k * std::sin(2 * kPi * f * k * i / sr + 0.7 * k + f));
        if (!chord) break;
    }
    return v;
}
P make(float density, float size, float spread, float mix = 100.0f) { return {true, density, size, spread, mix, 1}; }

using Automation = std::function<P(int)>; // parameters at an absolute sample

// block == 0: random lengths. Blocks are split at `events`, so parameters change at the same sample in every run.
void run(GrainCloud& f, const Automation& a, Buf& l, Buf* r, int block, const std::vector<int>& events = {}) {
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
    GrainCloud f;
    f.prepare(sr);
    run(f, [&](int) { return p; }, l, r, block);
}
bool same(const Buf& a, const Buf& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}
double maxStep(const Buf& v, int from = 1) {
    double m = 0;
    for (int i = std::max(1, from); i < static_cast<int>(v.size()); ++i)
        m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 1]));
    return m;
}
double rms(const Buf& v, int from, int to) {
    double e = 0;
    for (int i = from; i < to; ++i) e += static_cast<double>(v[i]) * v[i];
    return std::sqrt(e / std::max(1, to - from));
}
double peak(const Buf& v) {
    double m = 0;
    for (float x : v) m = std::max(m, std::abs(static_cast<double>(x)));
    return m;
}
double correlation(const Buf& a, const Buf& b, int from) {
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = from; i < a.size(); ++i) {
        ab += static_cast<double>(a[i]) * b[i];
        aa += static_cast<double>(a[i]) * a[i];
        bb += static_cast<double>(b[i]) * b[i];
    }
    return ab / std::sqrt(aa * bb + 1e-30);
}

// ---- latency, transparency ------------------------------------------------------------------------------------

void testImpulse() {
    double earliest = 1e9, latest = 0;
    for (double sr : kRates)
        for (float spread : {0.0f, 50.0f, 100.0f})
            for (float mix : {0.0f, 35.0f, 100.0f}) {
                const int at = static_cast<int>(sr), n = static_cast<int>(sr * 4);
                Buf l(n, 0.0f);
                l[at] = 1.0f;
                Buf r = l;
                render(sr, make(20, 120, spread, mix), l, &r);
                check(std::abs(l[at] - (1.0 - mix / 100)) < 1e-6, "dry impulse has no delay", l[at]);
                int first = -1, last = -1;
                for (int i = 0; i < n; ++i)
                    if (i != at && (l[i] != 0 || r[i] != 0)) { if (first < 0) first = i; last = i; }
                if (mix == 0) { check(first < 0, "Mix 0: nothing but the impulse"); continue; }
                if (first < 0) continue; // a sparse cloud may pass by a single sample
                earliest = std::min(earliest, (first - at) / sr);
                latest = std::max(latest, (last - at) / sr);
                check(first > at + static_cast<int>(0.020 * sr) - 2, "no wet sound earlier than 20 ms", (first - at) / sr);
                check((last - at) / sr <= GrainCloud::tailSeconds(), "impulse is gone after tailSeconds()", (last - at) / sr);
            }
    check(GrainCloud().latencySamples() == 0, "reported latency 0");
    std::printf("impulse: dry at the same sample; wet copies from %.3f s to %.3f s after it\n", earliest, latest);
}

void testTransparent() {
    for (double sr : kRates) {
        Buf in = noise(60000, 1), inR = noise(60000, 2);
        in[5] = -0.0f; in[6] = 0.0f; in[7] = 1.0e-42f; in[8] = std::numeric_limits<float>::quiet_NaN();
        for (bool on : {false, true})
            for (bool stereo : {false, true}) {
                P p = make(80, 300, 100, on ? 0.0f : 100.0f);
                p.on = on;
                Buf l = in, r = inR;
                render(sr, p, l, stereo ? &r : nullptr);
                check(same(l, in) && same(r, inR), on ? "Mix 0 is bit-exact" : "off is bit-exact", sr);
            }
        for (bool viaMix : {false, true}) {
            GrainCloud f;
            f.prepare(sr);
            Buf l = in;
            l[8] = 0.0f;
            const Buf ref = l;
            P p = make(40, 100, 80);
            f.process(l.data(), nullptr, 5000, p);
            if (viaMix) p.mix = 0; else p.on = false;
            f.process(l.data() + 5000, nullptr, 55000, p);
            const int done = 5000 + static_cast<int>(sr * (viaMix ? 0.3 : 0.015)) + 2;
            check(std::memcmp(l.data() + done, ref.data() + done, (60000 - done) * sizeof(float)) == 0,
                  viaMix ? "exact input after Mix reaches 0" : "exact input after the off fade", sr);
        }
    }
}

// ---- blocks, channels, seed, reset ----------------------------------------------------------------------------

void testRepeatable() {
    for (double sr : kRates) {
        const int n = static_cast<int>(sr * 3);
        const std::vector<int> ev = {n / 5, n / 3, n / 2, n * 2 / 3, n * 4 / 5};
        const Automation a = [&](int s) {
            if (s < ev[0]) return make(20, 120, 50, 35);
            if (s < ev[1]) return make(80, 300, 100, 100);
            if (s < ev[2]) return P{};
            if (s < ev[3]) return make(1, 20, 0, 100);
            if (s < ev[4]) return make(40, 60, 3, 0);
            return make(10, 200, 100, 50);
        };
        const Buf inL = noise(n, 11), inR = noise(n, 12);
        GrainCloud f;
        f.prepare(sr);
        Buf l1 = inL, r1 = inR;
        run(f, a, l1, &r1, 1, ev);
        for (int block : {64, 512, 4096, 0}) {
            f.reset();
            Buf l = inL, r = inR;
            run(f, a, l, &r, block, ev);
            check(same(l, l1) && same(r, r1), "block size (and reset) do not change the output", block);
        }
        // seed
        P p = make(20, 120, 100);
        Buf a1 = inL, a2 = inL, a3 = inL;
        render(sr, p, a1);
        render(sr, p, a2);
        p.seed = 2;
        render(sr, p, a3);
        check(same(a1, a2), "same seed, same output", sr);
        check(!same(a1, a3), "another seed, another cloud", sr);
        // mono and stereo at Spread 0 (no pan): the left channel is the mono output
        Buf m = inL, sl = inL, sR = inR;
        render(sr, make(20, 120, 0), m);
        render(sr, make(20, 120, 0), sl, &sR);
        check(same(m, sl), "Spread 0: mono equals the left channel", sr);
    }
}

void testResetAndTail() {
    double lastSound = 0;
    for (double sr : kRates) {
        const int n = static_cast<int>(sr * 3);
        const Buf loud = noise(n, 5);
        const P p = make(80, 300, 100);
        GrainCloud f;
        f.prepare(sr);
        Buf a = loud, b = loud;
        f.process(a.data(), b.data(), n, p);
        f.reset();
        Buf z(n, 0.0f), zr = z;
        f.process(z.data(), zr.data(), n, p);
        check(peak(z) == 0 && peak(zr) == 0, "no old sound after reset()", peak(z));

        Buf l = noise(n, 6), r = noise(n, 7), fl = l, fr = r;
        f.reset();
        f.process(l.data(), r.data(), n, p);
        render(sr, p, fl, &fr);
        check(same(l, fl) && same(r, fr), "after reset() as a new instance", sr);

        // off, then on again: the old material is gone
        P off = p;
        off.on = false;
        Buf o(n, 0.0f);
        a = loud;
        f.process(a.data(), nullptr, n, p);
        f.process(o.data(), nullptr, n, off);
        o.assign(n, 0.0f);
        f.process(o.data(), nullptr, n, p);
        check(peak(o) == 0, "no old sound after off and on", peak(o));

        for (float density : {1.0f, 20.0f, 80.0f})
            for (float size : {20.0f, 300.0f}) {
                const int burst = static_cast<int>(sr * 2);
                Buf t = noise(burst + static_cast<int>(sr * 3), 8);
                std::fill(t.begin() + burst, t.end(), 0.0f);
                Buf tr = t;
                render(sr, make(density, size, 100), t, &tr);
                int last = burst;
                for (size_t i = burst; i < t.size(); ++i)
                    if (t[i] != 0 || tr[i] != 0) last = static_cast<int>(i);
                const double s = (last - burst) / sr;
                lastSound = std::max(lastSound, s);
                check(s <= GrainCloud::tailSeconds(), "exact zeros after tailSeconds()", s);
            }
    }
    std::printf("tail: exact zeros %.3f s after the input stops at most (declared %.3f s)\n", lastSound,
                GrainCloud::tailSeconds());
}

// ---- level ----------------------------------------------------------------------------------------------------

void testLevel() {
    const double sr = 48000;
    const int n = static_cast<int>(sr * 20), from = static_cast<int>(sr * 2);
    const char* names[] = {"white noise", "sine 110 Hz", "note E2", "chord E5"};
    const Buf signals[] = {noise(n, 3), sine(n, sr, 110), tones(n, sr, false), tones(n, sr, true)};
    std::printf("level at Mix 100, 48 kHz, 18 s, dB against the input (left channel of a stereo run)\n"
                "  density size spread | noise   sine   note  chord | peak (worst)  max active\n");
    double highest = -400, highestPeak = -400, noiseWorst = 0;
    int mostActive = 0;
    for (float density : {1.0f, 5.0f, 20.0f, 40.0f, 80.0f})
        for (float size : {20.0f, 120.0f, 300.0f})
            for (float spread : {0.0f, 1.0f, 5.0f, 50.0f, 100.0f}) {
                double level[4], pk = -400;
                int active = 0;
                for (int s = 0; s < 4; ++s) {
                    Buf l = signals[s], r = signals[s];
                    GrainCloud f;
                    f.prepare(sr);
                    for (int at = 0; at < n; at += 64) {
                        f.process(l.data() + at, r.data() + at, std::min(64, n - at), make(density, size, spread));
                        active = std::max(active, f.activeGrains());
                    }
                    check(f.droppedGrains() == 0, "the voice limit is never reached", static_cast<double>(f.droppedGrains()));
                    level[s] = db(rms(l, from, n) / rms(signals[s], from, n));
                    pk = std::max(pk, db(std::max(peak(l), peak(r)) / peak(signals[s])));
                    highest = std::max(highest, std::max(level[s], db(rms(r, from, n) / rms(signals[s], from, n))));
                }
                highestPeak = std::max(highestPeak, pk);
                mostActive = std::max(mostActive, active);
                if (density * size >= 4000 && spread >= 5) {
                    noiseWorst = std::max(noiseWorst, std::abs(level[0]));
                    check(std::abs(level[0]) <= kNoiseLevelDb, "dense cloud keeps the level of noise", level[0]);
                }
                if (spread == 0 || spread == 100 || (spread == 1 && density == 20))
                    std::printf("  %7.0f %4.0f %6.0f | %+5.1f  %+5.1f  %+5.1f  %+5.1f | %+5.1f %12d\n", density, size,
                                spread, level[0], level[1], level[2], level[3], pk, active);
            }
    check(highest <= kMaxRiseDb, "no setting is louder than +2 dB", highest);
    check(highestPeak <= kPeakGainDb, "peak gain", highestPeak);
    check(mostActive <= GrainCloud::kMaxGrains, "voice limit", mostActive);
    std::printf("level: highest %+.2f dB, noise (dense, Spread >= 5) within %.2f dB, highest peak %+.2f dB, most grains %d\n",
                highest, noiseWorst, highestPeak, mostActive);

    double worstRise = -400;
    for (float spread : {0.0f, 50.0f, 100.0f})
        for (int s = 0; s < 4; ++s) {
            Buf a = signals[s], b = signals[s];
            render(sr, make(10, 300, spread), a);
            render(sr, make(80, 300, spread), b);
            const double rise = db(rms(b, from, n) / rms(a, from, n));
            worstRise = std::max(worstRise, rise);
            check(rise <= kDensityRiseDb, names[s], rise);
        }
    std::printf("density 10 -> 80 at 300 ms: highest rise %+.2f dB\n", worstRise);
}

// One plucked note and one plucked chord, then silence: the same limits of level and peak, and an end.
void testPlucked() {
    double rise = -400, top = -400, end = 0;
    for (double sr : kRates)
        for (bool chord : {false, true}) {
            const int n = static_cast<int>(sr * 4), cut = static_cast<int>(sr * 2), soft = static_cast<int>(sr * 0.003);
            Buf in = tones(n, sr, chord);
            for (int i = 0; i < n; ++i)
                in[i] *= i < cut ? static_cast<float>(std::exp(-i / (0.5 * sr)) * std::min(1.0, i / double(soft))) : 0.0f;
            for (float spread : {0.0f, 50.0f, 100.0f}) {
                Buf l = in, r = in;
                render(sr, make(20, 120, spread), l, &r);
                const double level = db(std::max(rms(l, 0, n), rms(r, 0, n)) / rms(in, 0, n));
                const double pk = db(std::max(peak(l), peak(r)) / peak(in));
                rise = std::max(rise, level);
                top = std::max(top, pk);
                int last = cut;
                for (int i = cut; i < n; ++i)
                    if (l[i] != 0 || r[i] != 0) last = i;
                end = std::max(end, (last - cut) / sr);
                check(level <= kMaxRiseDb, "plucked: level", level);
                check(pk <= kPeakGainDb, "plucked: peak", pk);
                check((last - cut) / sr <= GrainCloud::tailSeconds(), "plucked: ends", (last - cut) / sr);
            }
        }
    std::printf("plucked note and chord: level %+.2f dB at most, peak %+.2f dB, silent %.3f s after the cut\n", rise, top, end);
}

// ---- transitions ----------------------------------------------------------------------------------------------

void testClicks() {
    struct Case { const char* name; P a, b; };
    P off = make(40, 120, 80);
    off.on = false;
    const Case cases[] = {
        {"on/off", make(40, 120, 80), off},
        {"mix 0/100", make(30, 120, 60, 0), make(30, 120, 60, 100)},
        {"density 1/80", make(1, 120, 60), make(80, 120, 60)},
        {"size 20/300", make(40, 20, 60), make(40, 300, 60)},
        {"spread 0/100", make(40, 120, 0), make(40, 120, 100)},
    };
    double worst = 0, worstDc = 0;
    for (double sr : kRates)
        for (const Case& c : cases) {
            const int period = static_cast<int>(sr * 0.41), n = period * 24;
            std::vector<int> ev;
            for (int k = 1; k < 24; ++k) ev.push_back(k * period + k * 37);
            const Automation a = [&](int s) {
                int k = 0;
                for (int e : ev) k += s >= e;
                return k % 2 ? c.b : c.a;
            };
            for (double freq : {82.4, 197.0, 1013.0}) {
                Buf in = sine(n, sr, freq);
                const int soft = static_cast<int>(sr * 0.05);
                for (int i = 0; i < soft; ++i) in[i] *= static_cast<float>(0.5 - 0.5 * std::cos(kPi * i / soft));
                double still = maxStep(in);
                for (const P& p : {c.a, c.b}) {
                    Buf s = in, sR = in;
                    render(sr, p, s, &sR);
                    still = std::max({still, maxStep(s), maxStep(sR)});
                }
                Buf l = in, r = in;
                GrainCloud f;
                f.prepare(sr);
                run(f, a, l, &r, 512, ev);
                const double ratio = std::max(maxStep(l), maxStep(r)) / still;
                worst = std::max(worst, ratio);
                check(ratio <= kClickMargin, c.name, ratio);
            }
            Buf l(n, 0.5f), r(n, 0.5f);
            GrainCloud f;
            f.prepare(sr);
            run(f, a, l, &r, 512, ev);
            const double step = std::max(maxStep(l), maxStep(r));
            worstDc = std::max(worstDc, step);
            check(step <= kDcStep, c.name, step);
        }
    std::printf("transitions: worst jump %.3f x stationary on a sine; %.4f on a constant 0.5\n", worst, worstDc);
}

// ---- robustness -----------------------------------------------------------------------------------------------

void testExtremes() {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const float vals[] = {nan, inf, -inf, -1.0e30f, 1.0e30f, 0.0f, -1.0f, 1.0e-30f, 100.0f};
    bool finite = true, recovered = true;
    for (double sr : {0.0, 8000.0, 22050.0, 44100.0, 96000.0, 192000.0, 1.0e9}) {
        GrainCloud f;
        f.prepare(sr);
        std::mt19937 r(9);
        const Buf in = noise(512, 6);
        for (int it = 0; it < 1000; ++it) {
            auto pick = [&] { return vals[r() % 9]; };
            const P p{r() % 5 != 0, pick(), pick(), pick(), pick(), static_cast<std::uint32_t>(r())};
            Buf a = in, b = in;
            f.process(a.data(), b.data(), 512, p);
            for (int i = 0; i < 512; ++i) finite &= std::isfinite(a[i]) && std::isfinite(b[i]);
        }
        f.reset();
        const P p = make(80, 300, 100);
        const double used = std::isfinite(sr) ? std::clamp(sr, 8000.0, 768000.0) : 48000.0;
        for (float bad : {nan, inf, -inf, std::numeric_limits<float>::max()}) {
            Buf a(static_cast<size_t>(used / 4), bad), z(static_cast<size_t>(used * 2), 0.0f);
            f.process(a.data(), nullptr, static_cast<int>(a.size()), p);
            f.process(z.data(), nullptr, static_cast<int>(z.size()), p);
            for (float x : a) finite &= std::isfinite(x);
            for (float x : z) finite &= std::isfinite(x);
            recovered &= z.back() == 0.0f;
        }
    }
    check(finite, "finite output with extreme and NaN parameters and input");
    check(recovered, "silence again after NaN / Inf / FLT_MAX input");

    GrainCloud f;
    float x = 0.5f;
    f.process(&x, nullptr, 1, make(20, 120, 50)); // not prepared
    f.prepare(48000);
    f.process(&x, nullptr, 0, make(20, 120, 50));
    f.process(nullptr, nullptr, 8, make(20, 120, 50));
    check(x == 0.5f, "unprepared, empty and null blocks are ignored");

    // mono and stereo blocks in turn: a stereo block never reads samples of the right channel that were not written
    Buf m = noise(48000, 1), l(48000, 0.0f), rr(48000, 0.0f);
    f.prepare(48000);
    f.process(m.data(), nullptr, 48000, make(80, 300, 100));
    f.process(l.data(), rr.data(), 48000, make(80, 300, 100));
    check(std::isfinite(rr[0]) && peak(rr) <= 1.0, "stereo after mono");
}

void testAllocations() {
    GrainCloud f;
    f.prepare(48000);
    const Buf in = noise(512, 1);
    Buf a = in, b = in;
    gAllocs = 0;
    gCount = true;
    for (int i = 0; i < 1200; ++i) {
        std::copy(in.begin(), in.end(), a.begin());
        P p = make(static_cast<float>(i % 81), static_cast<float>(20 + i % 281), static_cast<float>(i % 101));
        p.on = i % 90 < 80;
        f.process(a.data(), b.data(), 512, p);
        if (i == 300) f.reset();
    }
    gCount = false;
    check(gAllocs == 0, "0 allocations in process and reset", static_cast<double>(gAllocs.load()));
    std::printf("allocations: %ld\n", gAllocs.load());
}

// ---- comparison with Texture ----------------------------------------------------------------------------------

struct Wet { Buf l, r; };
Wet texture(const Buf& in, double sr, float chaos, uint32_t seed, double bpm = 120.0) {
    GlitchCore g;
    g.prepare(sr);
    GlitchCore::Params p; // card defaults: 1/16, grain 45 ms, Chaos 30
    p.mode = GlitchCore::Texture;
    p.chaos = chaos;
    p.seed = seed;
    p.syncDaw = false;
    p.freeBpm = static_cast<float>(bpm);
    Wet w{in, in};
    for (int at = 0; at < static_cast<int>(in.size()); at += 512)
        g.process(w.l.data() + at, w.r.data() + at, std::min(512, static_cast<int>(in.size()) - at), p, {});
    return w;
}
Wet cloud(const Buf& in, double sr, uint32_t seed, float spread = 50.0f) {
    P p = make(20, 120, spread);
    p.seed = seed;
    Wet w{in, in};
    render(sr, p, w.l, &w.r);
    return w;
}

void compareWithTexture() {
    const double sr = 48000;
    const int seeds = 100;
    // one 5 ms noise burst: how often does it come back, and when
    const Buf click = [&] {
        Buf v(static_cast<size_t>(sr * 4), 0.0f);
        const Buf nz = noise(240, 4);
        std::copy(nz.begin(), nz.end(), v.begin() + static_cast<long>(sr));
        return v;
    }();
    std::printf("comparison with Texture (120 BPM, 1/16, grain 45 ms, Chaos 30) and cloud (20/s, 120 ms, Spread 50)\n");
    for (int kind = 0; kind < 2; ++kind) {
        double energy = 0, latest = 0, sumCopies = 0;
        std::vector<double> late;
        for (int s = 1; s <= seeds; ++s) {
            const Wet w = kind == 0 ? texture(click, sr, 30, s) : cloud(click, sr, s);
            int copies = 0;
            const int win = 960; // 20 ms
            bool was = false;
            for (int at = static_cast<int>(sr); at + win < static_cast<int>(click.size()); at += win) {
                const double e = rms(w.l, at, at + win) + rms(w.r, at, at + win);
                const bool is = e > 1e-3;
                if (is && !was) { ++copies; latest = std::max(latest, at / sr - 1); }
                was = is;
            }
            sumCopies += copies;
            double el = 0;
            for (float x : w.l) el += static_cast<double>(x) * x;
            for (float x : w.r) el += static_cast<double>(x) * x;
            double ec = 0;
            for (float x : click) ec += 2.0 * x * x;
            energy += el / ec;
        }
        std::printf("  burst, %-7s: separate returns %.2f on average, latest %.2f s, energy %.2f of the burst\n",
                    kind == 0 ? "Texture" : "cloud", sumCopies / seeds, latest, energy / seeds);
    }
    // sustained material: level, envelope, stereo
    const int n = static_cast<int>(sr * 20), from = static_cast<int>(sr * 2);
    const Buf signals[] = {noise(n, 3), tones(n, sr, false), tones(n, sr, true)};
    const char* names[] = {"noise", "note", "chord"};
    for (int s = 0; s < 3; ++s)
        for (int kind = 0; kind < 2; ++kind) {
            const Wet w = kind == 0 ? texture(signals[s], sr, 30, 1) : cloud(signals[s], sr, 1);
            const int win = 960;
            double sum = 0, sum2 = 0;
            int count = 0;
            for (int at = from; at + win <= n; at += win, ++count) {
                const double e = rms(w.l, at, at + win);
                sum += e;
                sum2 += e * e;
            }
            const double mean = sum / count;
            std::printf("  %-5s %-7s: level %+5.2f dB, 20 ms envelope variation %4.1f %%, L/R correlation %.3f\n",
                        names[s], kind == 0 ? "Texture" : "cloud", db(rms(w.l, from, n) / rms(signals[s], from, n)),
                        100 * std::sqrt(std::max(0.0, sum2 / count - mean * mean)) / mean, correlation(w.l, w.r, from));
            if (s == 0 && kind == 0) check(correlation(w.l, w.r, from) > 0.999, "Texture keeps identical channels identical");
        }
    // tempo
    const Buf in = noise(n / 4, 2);
    const Wet a = texture(in, sr, 30, 1, 90), b = texture(in, sr, 30, 1, 150);
    check(!same(a.l, b.l), "Texture follows the tempo");
    std::printf("  tempo 90 against 150 BPM: Texture %s; the cloud has no tempo input\n",
                same(a.l, b.l) ? "unchanged" : "changes");
    const Wet wide = cloud(noise(n, 3), sr, 1, 100);
    const double c = correlation(wide.l, wide.r, from);
    check(c <= kStereoCorrelation, "Spread 100 decorrelates the channels", c);
    std::printf("  cloud, Spread 100, noise: L/R correlation %.3f\n", c);
}

// ---- recordings and CPU ---------------------------------------------------------------------------------------

struct Setting { const char* name; P p; };
const Setting kSettings[] = {
    {"default 20/120/50/35", make(20, 120, 50, 35)}, {"default, wet 100", make(20, 120, 50)},
    {"sparse 3/80/100/100", make(3, 80, 100)},       {"tight 40/60/0/100", make(40, 60, 0)},
    {"dense 80/300/100/100", make(80, 300, 100)},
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
    const int n = static_cast<int>(in.size());
    std::printf("%s: %.0f Hz, %.1f s, RMS %.2f dBFS, peak %.2f dBFS\n", path, sr, n / sr, db(rms(in, 0, n)), db(peak(in)));
    for (const Setting& s : kSettings) {
        Buf l = in, r = in;
        render(sr, s.p, l, &r);
        std::printf("  %-22s level L %+6.2f R %+6.2f dB, peak %+6.2f dB, L/R correlation %.3f\n", s.name,
                    db(rms(l, 0, n) / rms(in, 0, n)), db(rms(r, 0, n) / rms(in, 0, n)),
                    db(std::max(peak(l), peak(r)) / peak(in)), correlation(l, r, 0));
    }
    return 0;
}

int bench() {
    for (double sr : {48000.0, 96000.0})
        for (int block : {64, 512})
            for (const P& p : {make(20, 120, 50, 35), make(80, 300, 100)}) {
                GrainCloud f;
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
                        f.process(l.data(), r.data(), block, p);
                    }
                    best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
                }
                std::printf("%.0f Hz, block %d, %.0f/s x %.0f ms: %.3f %% of one core (best of 5)\n", sr, block,
                            p.density, p.sizeMs, 100 * best / (blocks * block / sr));
            }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "--di") == 0) return reportDi(argv[2]);
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) return bench();
    testImpulse();
    testTransparent();
    testRepeatable();
    testResetAndTail();
    testLevel();
    testPlucked();
    testClicks();
    testExtremes();
    testAllocations();
    compareWithTexture();
    std::printf("%d checks, %d FAIL\n", checks, failures);
    return failures ? 1 : 0;
}
