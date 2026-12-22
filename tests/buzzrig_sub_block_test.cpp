// SUB block core (v3 21-sub-block). Limits: docs/gojira-measurements/v3/iterations/21-sub-block.md, table S1-S13.
// No reference samples of SplicePitchEngine are stored here: only properties and comparisons of the core with itself.
// Usage: buzzrig_sub_block_test [sample rate]   (default: 44100, 48000 and 96000)
#include "buzzrig/dsp/SubBlock.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <numbers>
#include <vector>

using buzzrig::SubBlock;
using Vec = std::vector<float>;

static long gAllocs = 0;
static thread_local bool gCount = false;
void* operator new(std::size_t n) {
    if (gCount) ++gAllocs;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static int gPass = 0, gFail = 0;
static void check(bool ok, const char* what, double sr, double value = 0.0) {
    ++(ok ? gPass : gFail);
    std::printf("%s: %s [%.0f] (%.5g)\n", ok ? "PASS" : "FAIL", what, sr, value);
}

static bool same(const Vec& a, const Vec& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}
static size_t at(double sr, double sec) { return static_cast<size_t>(sr * sec); }
static Vec sine(double sr, double f, double amp, double sec) {
    Vec v(at(sr, sec));
    for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(amp * std::sin(2 * std::numbers::pi * f * static_cast<double>(i) / sr));
    return v;
}
// Decaying plucks with harmonics, the same musical content at every rate.
static Vec plucks(double sr, double sec) {
    Vec v(at(sr, sec));
    const double notes[] = {55.0, 61.74, 82.41, 103.83};
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        const int k = static_cast<int>(t / 0.4);
        const double u = t - 0.4 * k, f = notes[k % 4];
        double s = 0;
        for (int h = 1; h <= 6; ++h) s += std::sin(2 * std::numbers::pi * f * h * u + h) / h;
        v[i] = static_cast<float>(0.2 * s * std::exp(-u / 0.15) * std::min(1.0, u / 0.001));
    }
    return v;
}
static double rms(const Vec& v, size_t a, size_t b) {
    double s = 0;
    for (size_t i = a; i < b; ++i) s += double(v[i]) * v[i];
    return std::sqrt(s / static_cast<double>(b - a));
}
static double db(double x) { return 20.0 * std::log10(std::max(x, 1e-15)); }
static double maxStep(const Vec& v, size_t a, size_t b) {
    double m = 0;
    for (size_t i = std::max<size_t>(a, 1); i < b; ++i) m = std::max(m, std::abs(double(v[i]) - v[i - 1]));
    return m;
}
static double peak(const Vec& v, size_t a, size_t b) {
    double m = 0;
    for (size_t i = a; i < b; ++i) m = std::max(m, std::abs(double(v[i])));
    return m;
}

static SubBlock::Params on(float sub = 100.0f) { return {true, sub}; }

struct Block { // seed != 0: random length 1..3000
    int fixed = 512;
    uint32_t seed = 0;
    int next() {
        if (seed == 0) return fixed;
        seed = seed * 1664525u + 1013904223u;
        return 1 + static_cast<int>((seed >> 8) % 3000u);
    }
};

// The sub alone: mixed into a silent buffer. hook(pos) runs before each block and returns the longest allowed block.
template <typename Hook>
static Vec renderWith(SubBlock& s, const Vec& in, Block blk, Hook hook, const Vec* gate = nullptr) {
    Vec out(in.size(), 0.0f);
    for (size_t p = 0; p < in.size();) {
        const size_t lim = hook(p);
        const size_t n = std::min({static_cast<size_t>(blk.next()), in.size() - p, lim});
        const float* i[1] = {in.data() + p};
        float* o[1] = {out.data() + p};
        s.capture(i, 1, static_cast<int>(n), gate ? gate->data() + p : nullptr);
        s.mix(o, 1, static_cast<int>(n));
        p += n;
    }
    return out;
}
static Vec render(SubBlock& s, const Vec& in, Block blk = {}, const Vec* gate = nullptr) {
    return renderWith(s, in, blk, [&](size_t) { return in.size(); }, gate);
}
static SubBlock make(double sr, float sub = 100.0f, int maxBlock = 512, double cut = SubBlock::kCutoffHz) {
    SubBlock s;
    s.prepare(sr, maxBlock, cut);
    s.setParameters(on(sub));
    s.reset();
    return s;
}

static void transparent(double sr) {
    const Vec x = plucks(sr, 1.0);
    for (SubBlock::Params p : {SubBlock::Params{false, 100.0f}, SubBlock::Params{true, 0.0f}, SubBlock::Params{}}) {
        SubBlock s;
        s.prepare(sr, 512);
        s.setParameters(p);
        s.reset();
        Vec l = x, r = x;
        l[7] = -0.0f; r[9] = std::numeric_limits<float>::quiet_NaN();
        const Vec l0 = l, r0 = r;
        const float* in[2] = {l.data(), r.data()};
        float* out[2] = {l.data(), r.data()};
        s.capture(in, 2, static_cast<int>(x.size()));
        s.mix(out, 2, static_cast<int>(x.size()));
        check(same(l, l0) && same(r, r0) && ! s.isRunning(), "S1 off / SUB 0 %: buffer untouched, voice idle", sr);
    }
    SubBlock s = make(sr);
    Vec y = x;
    float* out[1] = {y.data()};
    s.mix(out, 1, 512);
    check(same(x, y), "S1 mix() without capture() adds nothing", sr);
}

static void blocksAndChannels(double sr) {
    const Vec x = plucks(sr, 1.6);
    Vec gate(x.size());
    for (size_t i = 0; i < gate.size(); ++i) gate[i] = 0.5f + 0.5f * static_cast<float>(std::sin(0.0007 * static_cast<double>(i)));
    const size_t ev[] = {at(sr, 0.3), at(sr, 0.5), at(sr, 0.503), at(sr, 0.7), at(sr, 0.9), at(sr, 1.2)};
    auto run = [&](Block b) {
        SubBlock s = make(sr, 60.0f, 512);
        s.setAlignment(300, 58);
        return renderWith(s, x, b, [&](size_t p) {
            if (p == ev[0]) s.setAlignment(20, 58);
            if (p == ev[1]) s.setAlignment(900, 100);
            if (p == ev[2]) s.setAlignment(500, 100);
            if (p == ev[3]) s.setParameters(on(20.0f));
            if (p == ev[4]) s.setParameters({false, 20.0f});
            if (p == ev[5]) s.setParameters(on(80.0f));
            for (size_t e : ev) if (e > p) return e - p;
            return x.size();
        }, &gate);
    };
    const Vec ref = run({512});
    bool ok = rms(ref, 0, ref.size()) > 0.01;
    for (Block b : {Block{1}, Block{64}, Block{4096}, Block{0, 7}, Block{0, 99}}) ok &= same(run(b), ref);
    check(ok, "S2 blocks 1/64/512/4096/random with automation: bit-identical", sr);

    const int n = static_cast<int>(at(sr, 0.4));
    SubBlock m = make(sr, 100.0f, n), s = make(sr, 100.0f, n), h = make(sr, 100.0f, n);
    const Vec part(x.begin(), x.begin() + n), zero(part.size(), 0.0f);
    Vec twice = part;
    for (float& v : twice) v *= 2.0f;
    const Vec mono = render(m, part);
    auto stereo = [&](SubBlock& k, const Vec& inL, const Vec& inR) {
        Vec l = zero, r = zero;
        const float* in[2] = {inL.data(), inR.data()};
        float* out[2] = {l.data(), r.data()};
        k.capture(in, 2, n);
        k.mix(out, 2, n);
        return same(l, r) && same(l, mono);
    };
    check(stereo(s, part, part), "S2 stereo: same sub in both channels, equal to mono", sr);
    check(stereo(h, twice, zero), "S2 one-sided input: the sub is the channel mean in both channels", sr);
}

// Amplitude at f over [a, b), Hann window.
static double tone(const Vec& v, size_t a, size_t b, double f, double sr) {
    double re = 0, im = 0, w = 0;
    for (size_t i = a; i < b; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * static_cast<double>(i - a) / static_cast<double>(b - a));
        const double ph = 2 * std::numbers::pi * f * static_cast<double>(i) / sr;
        re += h * v[i] * std::cos(ph); im += h * v[i] * std::sin(ph); w += h;
    }
    return 2.0 * std::hypot(re, im) / w;
}
static void pitchAndFilter(double sr) {
    double worst = 0;
    for (double f : {55.0, 61.74, 82.41, 110.0, 146.83, 196.0}) {
        SubBlock s = make(sr);
        const Vec y = render(s, sine(sr, f, 0.25, 3.0));
        double bestC = 0, best = 0;
        for (double c = -10; c <= 10; c += 0.5) {
            const double m = tone(y, at(sr, 1.0), at(sr, 3.0), 0.5 * f * std::exp2(c / 1200), sr);
            if (m > best) { best = m; bestC = c; }
        }
        worst = std::max(worst, best < 0.1 ? 99.0 : std::abs(bestC));
    }
    check(worst <= 1.0, "S3 one octave down, worst error in cents (<=1)", sr, worst);

    double err = 0;
    for (double f : {60.0, 125.0, 200.0, 400.0}) {
        const Vec x = sine(sr, f, 0.25, 2.0);
        SubBlock wide = make(sr, 100.0f, 512, 0.45 * sr);
        const double flat = tone(render(wide, x), at(sr, 1.0), at(sr, 2.0), f / 2, sr);
        for (double fc : {100.0, 125.0, 150.0}) {
            SubBlock s = make(sr, 100.0f, 512, fc);
            const double got = db(tone(render(s, x), at(sr, 1.0), at(sr, 2.0), f / 2, sr) / flat);
            err = std::max(err, std::abs(got + 10 * std::log10(1 + std::pow(f / 2 / fc, 4))));
        }
    }
    check(err <= 0.3, "S4 low-pass 100/125/150 Hz, worst error in dB (<=0.3)", sr, err);

    SubBlock a = make(sr, 100.0f), b = make(sr, 25.0f);
    const Vec x = sine(sr, 82.41, 0.25, 0.5);
    const Vec ya = render(a, x), yb = render(b, x);
    double e = 0;
    for (size_t i = 0; i < x.size(); ++i) e = std::max(e, std::abs(double(yb[i]) - 0.25 * ya[i]));
    check(e < 1e-6, "SUB is linear in amplitude: 25 % = a quarter of 100 %", sr, e);
}

static void alignment(double sr) {
    const Vec x = plucks(sr, 1.0);
    SubBlock ref = make(sr);
    const int v = ref.voiceLatencySamples();
    ref.setAlignment(v);
    const Vec y0 = render(ref, x);
    buzzrig::ChugSubVoice voice; // absolute reference: the voice itself, no offset and no gain
    voice.prepare(sr, 1, SubBlock::kCutoffHz);
    Vec raw(x.size());
    const float* in[1] = {x.data()};
    float* out[1] = {raw.data()};
    voice.process(in, out, 1, static_cast<int>(x.size()));
    double diff = 0;
    for (size_t i = 0; i < x.size(); ++i) diff = std::max(diff, std::abs(double(raw[i]) * SubBlock::kMaxGain - y0[i]));
    check(diff < 1e-6, "S5 main path as late as the voice: the output is the voice, sample for sample", sr, diff);
    Vec gate(x.size(), 1.0f); // gate shut at one exact detector sample
    const size_t shut = at(sr, 0.45), end = shut + 700 + 58;
    std::fill(gate.begin() + static_cast<long>(shut), gate.end(), 0.0f);
    SubBlock gated = make(sr), open = make(sr);
    gated.setAlignment(700, 58); open.setAlignment(700, 58);
    const Vec yg = render(gated, x, {}, &gate), yo = render(open, x);
    check(std::equal(yg.begin(), yg.begin() + static_cast<long>(end), yo.begin()) && yg[end - 1] != 0.0f
              && peak(yg, end, yg.size()) == 0.0, "S5 gate gain lands exactly mainLatency + gateLatency later", sr);
    bool shift = true, late = v > 0, zero = true;
    for (int m : {0, 1, v - 1, v, v + 1, 2 * v, 3 * v + 5, 4000}) {
        SubBlock s = make(sr);
        s.setAlignment(m);
        const Vec y = render(s, x);
        zero &= s.latencySamples() == 0;
        const int d = std::max(0, m - v);
        late &= s.lateSamples() == std::max(0, v - m) && s.alignSamples() == d;
        for (size_t i = 0; i < y.size(); ++i)
            shift &= y[i] == (i < static_cast<size_t>(d) ? 0.0f : y0[i - static_cast<size_t>(d)]);
    }
    check(shift, "S5 longer main path: the sub moves by exactly the difference", sr, v);
    check(late, "S5 lateSamples() / alignSamples() equal the difference", sr);
    check(zero, "S6 latencySamples() is 0", sr);
}

static void clicks(double sr) {
    const Vec x = sine(sr, 82.41, 0.5, 2.0);
    SubBlock st = make(sr);
    const double still = maxStep(render(st, x), at(sr, 0.5), x.size());
    auto worst = [&](auto act) {
        SubBlock s = make(sr);
        s.setAlignment(200);
        const size_t period = at(sr, 0.0437);
        size_t next = at(sr, 0.5);
        int k = 0;
        const Vec y = renderWith(s, x, {64}, [&](size_t p) {
            if (p >= next) { act(s, k++); next += period; }
            return x.size();
        });
        return maxStep(y, at(sr, 0.5), x.size()) / still;
    };
    const double a = worst([](SubBlock& s, int k) { s.setParameters({k % 2 != 0, 100.0f}); });
    const double b = worst([](SubBlock& s, int k) { s.setParameters(on(k % 2 ? 100.0f : 0.0f)); });
    const double c = worst([](SubBlock& s, int k) { s.setParameters(on(k % 2 ? 100.0f : 10.0f)); });
    const double d = worst([](SubBlock& s, int k) { s.setAlignment(k % 2 ? 200 : 700); });
    check(a <= 1.5, "S7 on/off: largest step / steady step (<=1.5)", sr, a);
    check(b <= 1.5, "S7 SUB 0<->100: largest step / steady step (<=1.5)", sr, b);
    check(c <= 1.5, "S7 SUB 10<->100: largest step / steady step (<=1.5)", sr, c);
    check(d <= 1.5, "S7 alignment change: largest step / steady step (<=1.5)", sr, d);
}

static void offAndReset(double sr) {
    const Vec x = sine(sr, 82.41, 0.5, 0.6), quiet = plucks(sr, 0.8);
    SubBlock s = make(sr);
    s.setAlignment(500);
    render(s, x);
    s.setParameters({false, 100.0f});
    const Vec y = render(s, x, {64});
    size_t last = 0;
    for (size_t i = 0; i < y.size(); ++i) if (y[i] != 0.0f) last = i + 1;
    check(last > at(sr, 0.010) && last <= at(sr, 0.015) + 1 && ! s.isRunning(),
          "S8 off: exact zero within 15 ms, ms", sr, 1000.0 * static_cast<double>(last) / sr);
    SubBlock fresh;
    fresh.prepare(sr, 512);
    fresh.setAlignment(500);
    fresh.reset(); // off, so that both fade in
    s.setParameters(on()); fresh.setParameters(on());
    check(same(render(s, quiet), render(fresh, quiet)), "S8 on again = new instance (nothing old is replayed)", sr);
    render(s, x);
    s.reset(); fresh.reset();
    check(same(render(s, quiet), render(fresh, quiet)), "S8 reset() = new instance", sr);
    s.reset();
    const Vec z = render(s, Vec(at(sr, 0.2), 0.0f));
    check(peak(z, 0, z.size()) == 0.0, "S8 silence after reset()", sr);
}

// Last moment above -50 dB of the peak in the 0.2 s before the gate closes, ms after closing.
static double tailEnd(const Vec& v, size_t close, double sr) {
    const double lim = peak(v, close - at(sr, 0.2), close) * std::pow(10.0, -50.0 / 20.0);
    size_t last = 0;
    for (size_t i = 0; i < v.size(); ++i) if (std::abs(v[i]) > lim) last = i;
    return (static_cast<double>(last) - static_cast<double>(close)) * 1000.0 / sr;
}
static void gateClosing(double sr) {
    double worst = -1e9, without = -1e9;
    const size_t gateLat = 58; // Transpose: the captured signal is the DI 58 samples ago
    for (double f : {41.2, 55.0, 82.41, 110.0})
        for (double rel : {0.005, 0.025, 0.1})
            for (size_t mainLat : {size_t{0}, size_t{58}, size_t{400}}) {
                const Vec di = sine(sr, f, 0.5, 1.2);
                const size_t close = at(sr, 0.7), total = gateLat + mainLat;
                Vec g(di.size(), 1.0f), cap(di.size(), 0.0f), gated = cap, main = cap;
                for (size_t i = close; i < g.size(); ++i)
                    g[i] = std::max(0.001f, 1.0f - static_cast<float>(static_cast<double>(i - close) / (rel * sr)));
                for (size_t i = gateLat; i < di.size(); ++i) { cap[i] = di[i - gateLat]; gated[i] = cap[i] * g[i - gateLat]; }
                for (size_t i = total; i < di.size(); ++i) main[i] = di[i - total] * g[i - total];
                SubBlock s = make(sr), n = make(sr);
                s.setAlignment(static_cast<int>(mainLat), gateLat);
                n.setAlignment(static_cast<int>(mainLat), gateLat);
                const double tm = tailEnd(main, close, sr);
                worst = std::max(worst, tailEnd(render(s, cap, {}, &g), close, sr) - tm);
                without = std::max(without, tailEnd(render(n, gated), close, sr) - tm); // gated only in front of the voice
            }
    check(worst <= 5.0, "S9 gate gain passed: sub tail minus main tail, worst ms (<=5)", sr, worst);
    std::printf("INFO: gate only in front of the voice: worst %.1f ms [%.0f]\n", without, sr);
}

static void badInput(double sr) {
    const Vec x = sine(sr, 82.41, 0.25, 3.0);
    SubBlock clean = make(sr);
    const double want = rms(render(clean, x), at(sr, 2.2), x.size());
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    double worst = 0;
    bool finite = true;
    for (float bad : {nan, inf, -inf, 1e30f}) {
        Vec z = x;
        for (size_t i = 0; i < 5; ++i) z[at(sr, 0.2) + i] = bad;
        SubBlock s = make(sr);
        const Vec y = render(s, z);
        for (float v : y) finite &= std::isfinite(v);
        worst = std::max(worst, std::abs(db(rms(y, at(sr, 2.2), y.size()) / want)));
    }
    check(finite, "S10 NaN/Inf/1e30 input: output is finite", sr);
    check(worst <= 0.1, "S10 level 2 s later against clean input, dB (<=0.1)", sr, worst);
    SubBlock s = make(sr);
    s.setParameters({true, nan});
    s.reset();
    check(peak(render(s, x), 0, x.size()) == 0.0, "S10 NaN parameter = off", sr);
    SubBlock g = make(sr);
    const Vec bad(x.size(), nan);
    const Vec closed = render(g, x, {}, &bad);
    check(peak(closed, 0, closed.size()) == 0.0, "S10 NaN gate gain = closed", sr);
}

static void silence(double sr) {
    for (double fc : {100.0, 125.0, 150.0}) {
        Vec x = sine(sr, 82.41, 0.9, 2.0);
        std::fill(x.begin() + static_cast<long>(at(sr, 1.0)), x.end(), 0.0f);
        SubBlock s = make(sr, 100.0f, 512, fc);
        const Vec y = render(s, x);
        size_t last = 0;
        bool denormal = false;
        for (size_t i = 0; i < y.size(); ++i) {
            if (y[i] != 0.0f) last = i;
            denormal |= std::fpclassify(y[i]) == FP_SUBNORMAL;
        }
        const double t = static_cast<double>(last) / sr - 1.0;
        check(t <= 0.3 && ! denormal, "S11 digital silence: exact zero after, s (<=0.3), no denormals", sr, t);
    }
}

static void allocations(double sr) {
    SubBlock s = make(sr);
    Vec l = plucks(sr, 0.8), r = l;
    gAllocs = 0;
    gCount = true;
    for (int k = 0; k < 40; ++k) {
        s.setParameters({k % 7 != 3, 5.0f * static_cast<float>(k % 21)});
        s.setAlignment(k * 13, 58);
        const float* in[2] = {l.data(), r.data()};
        float* out[2] = {l.data(), r.data()};
        const int n = k % 5 == 0 ? static_cast<int>(l.size()) : 512; // also longer than the capture buffer
        s.capture(in, 2, n);
        s.mix(out, 2, n);
    }
    gCount = false;
    check(gAllocs == 0, "S12 allocations in the audio calls", sr, static_cast<double>(gAllocs));
}

static void longBlocks(double sr) {
    const Vec x = sine(sr, 82.41, 0.5, 2.0);
    SubBlock ref = make(sr, 100.0f, 64);
    const int cap = ref.maxCaptureSamples();
    const Vec y0 = render(ref, x, {64});
    SubBlock s = make(sr, 100.0f, 64);
    check(same(render(s, x, {cap}), y0), "S13 block up to maxCaptureSamples(): same output", sr, cap);

    SubBlock o = make(sr, 100.0f, 64);
    Vec y(x.size(), 0.0f);
    const float* in[1] = {x.data()};
    float* out[1] = {y.data()};
    const int big = cap + static_cast<int>(at(sr, 0.1));
    const bool fits = o.capture(in, 1, big);
    o.mix(out, 1, big);
    for (size_t p = static_cast<size_t>(big); p < x.size(); p += 64) {
        const int n = static_cast<int>(std::min<size_t>(64, x.size() - p));
        in[0] = x.data() + p; out[0] = y.data() + p;
        o.capture(in, 1, n);
        o.mix(out, 1, n);
    }
    const double step = maxStep(y, at(sr, 0.05), y.size()) / maxStep(y0, at(sr, 0.05), y0.size());
    const double back = db(rms(y, at(sr, 1.5), y.size()) / rms(y0, at(sr, 1.5), y0.size()));
    check(! fits && step <= 1.5, "S13 longer block: reported, fades without a click, step ratio (<=1.5)", sr, step);
    check(peak(y, static_cast<size_t>(cap), static_cast<size_t>(big)) == 0.0, "S13 longer block: silent past the buffer", sr);
    check(std::abs(back) <= 0.1, "S13 the sub returns after the long block, dB", sr, back);
}

int main(int argc, char** argv) {
    std::vector<double> rates{44100.0, 48000.0, 96000.0};
    if (argc > 1) rates.assign(1, std::atof(argv[1]));
    for (double sr : rates) {
        transparent(sr);
        blocksAndChannels(sr);
        pitchAndFilter(sr);
        alignment(sr);
        clicks(sr);
        offAndReset(sr);
        gateClosing(sr);
        badInput(sr);
        silence(sr);
        allocations(sr);
        longBlocks(sr);
    }
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
