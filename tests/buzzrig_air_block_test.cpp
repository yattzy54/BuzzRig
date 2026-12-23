// AIR MIX core (v3 25-air). Limits: docs/gojira-measurements/v3/iterations/25-air.md, table A1-A15, written before the
// first run. No reference samples of SplicePitchEngine are stored here: only properties and comparisons with itself.
// Usage: buzzrig_air_block_test [sample rate]   (default: 44100, 48000 and 96000)
#include "buzzrig/dsp/AirBlock.h"
#include "buzzrig/dsp/SubBlock.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <numbers>
#include <vector>

using buzzrig::AirBlock;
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

static AirBlock::Params on(float mix = 100.0f) { return {true, mix}; }
static constexpr double kWide = 20.0; // evaluation cutoff: the low cut out of the way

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
template <typename Core, typename Hook>
static Vec renderWith(Core& s, const Vec& in, Block blk, Hook hook, const Vec* gate = nullptr) {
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
template <typename Core>
static Vec render(Core& s, const Vec& in, Block blk = {}, const Vec* gate = nullptr) {
    return renderWith(s, in, blk, [&](size_t) { return in.size(); }, gate);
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
static AirBlock make(double sr, float mix = 100.0f, int maxBlock = 512, double cut = AirBlock::kCutoffHz) {
    AirBlock s;
    s.prepare(sr, maxBlock, cut);
    s.setParameters(on(mix));
    s.reset();
    return s;
}

// The voice alone with the same high-pass, computed here.
static Vec reference(double sr, const Vec& x, double cut) {
    polypitch::SplicePitchEngine e;
    e.prepare(sr, 1);
    e.setSemitones(12.0f);
    e.setMix(1.0f);
    e.reset();
    Vec y(x.size(), 0.0f);
    size_t first = 0; // as in ChugSubVoice: exact silence in front does not advance the voice
    while (first < x.size() && x[first] == 0.0f) ++first;
    const float* in[1] = {x.data() + first};
    float* out[1] = {y.data() + first};
    e.process(in, out, 1, static_cast<int>(x.size() - first));
    const double g = std::tan(std::numbers::pi * cut / sr), n = 1.0 / (1.0 + std::numbers::sqrt2 * g + g * g);
    const double a1 = 2.0 * (g * g - 1.0) * n, a2 = (1.0 - std::numbers::sqrt2 * g + g * g) * n;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (float& v : y) {
        const double in0 = v, o = n * (in0 - 2 * x1 + x2) - a1 * y1 - a2 * y2;
        x2 = x1; x1 = in0; y2 = y1; y1 = o;
        v = static_cast<float>(o);
    }
    return y;
}

static void transparent(double sr) {
    const Vec x = plucks(sr, 1.0);
    for (AirBlock::Params p : {AirBlock::Params{false, 100.0f}, AirBlock::Params{true, 0.0f}, AirBlock::Params{}}) {
        AirBlock s;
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
        check(same(l, l0) && same(r, r0) && ! s.isRunning(), "A1 off / MIX 0 %: buffer bit-identical, voice idle", sr);
    }
    // MIX turned to 0 while running: after the fade the buffer is untouched again.
    AirBlock s = make(sr);
    render(s, x);
    s.setParameters(on(0.0f));
    render(s, x);
    Vec y = x;
    const float* in[1] = {y.data()};
    float* out[1] = {y.data()};
    s.capture(in, 1, static_cast<int>(y.size()));
    s.mix(out, 1, static_cast<int>(y.size()));
    check(same(x, y) && ! s.isRunning(), "A1 MIX back to 0: bit-identical after the fade", sr);
}

static void blocksAndChannels(double sr) {
    const Vec x = plucks(sr, 1.6);
    Vec gate(x.size());
    for (size_t i = 0; i < gate.size(); ++i) gate[i] = 0.5f + 0.5f * static_cast<float>(std::sin(0.0007 * static_cast<double>(i)));
    const size_t ev[] = {at(sr, 0.3), at(sr, 0.5), at(sr, 0.503), at(sr, 0.7), at(sr, 0.9), at(sr, 1.2)};
    auto run = [&](Block b) {
        AirBlock s = make(sr, 60.0f, 512);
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
    bool ok = rms(ref, 0, ref.size()) > 0.002;
    for (Block b : {Block{1}, Block{64}, Block{4096}, Block{0, 7}, Block{0, 99}}) ok &= same(run(b), ref);
    check(ok, "A2 blocks 1/64/512/4096/random with automation: bit-identical", sr);

    const int n = static_cast<int>(at(sr, 0.4));
    AirBlock m = make(sr, 100.0f, n), s = make(sr, 100.0f, n), h = make(sr, 100.0f, n);
    const Vec part(x.begin(), x.begin() + n), zero(part.size(), 0.0f);
    Vec twice = part;
    for (float& v : twice) v *= 2.0f;
    const Vec mono = render(m, part);
    auto stereo = [&](AirBlock& k, const Vec& inL, const Vec& inR) {
        Vec l = zero, r = zero;
        const float* in[2] = {inL.data(), inR.data()};
        float* out[2] = {l.data(), r.data()};
        k.capture(in, 2, n);
        k.mix(out, 2, n);
        return same(l, r) && same(l, mono);
    };
    check(stereo(s, part, part), "A2 stereo: same octave in both channels, equal to mono", sr);
    check(stereo(h, twice, zero), "A2 one-sided input: the octave is the channel mean in both channels", sr);
}

static void notes(double sr) {
    double cents = 0, lo = 1e9, hi = -1e9, dryWide = -1e9, dryDef = -1e9;
    for (double f : {82.41, 110.0, 146.83, 196.0, 293.66, 440.0}) {
        AirBlock w = make(sr, 100.0f, 512, kWide), d = make(sr);
        const Vec x = sine(sr, f, 0.25, 3.0), yw = render(w, x), yd = render(d, x);
        const size_t a = at(sr, 1.0), b = at(sr, 3.0);
        double bestC = 0, best = 0;
        for (double c = -30; c <= 30; c += 1.0) {
            const double m = tone(yw, a, b, 2 * f * std::exp2(c / 1200), sr);
            if (m > best) { best = m; bestC = c; }
        }
        cents = std::max(cents, std::abs(bestC));
        const double level = db(best / (0.25 * AirBlock::kMaxGain));
        lo = std::min(lo, level); hi = std::max(hi, level);
        dryWide = std::max(dryWide, db(tone(yw, a, b, f, sr) / tone(yw, a, b, 2 * f, sr)));
        dryDef = std::max(dryDef, db(tone(yd, a, b, f, sr) / tone(yd, a, b, 2 * f, sr)));
    }
    check(cents <= 10.0, "A3 one octave up, worst error in cents (<=10)", sr, cents);
    check(lo >= -3.0, "A3 octave level against input x gain, lowest dB (>=-3)", sr, lo);
    check(hi <= 1.0, "A3 octave level against input x gain, highest dB (<=1)", sr, hi);
    check(dryWide <= -40.0, "A4 input pitch in the added signal, no low cut, dB re octave (<=-40)", sr, dryWide);
    check(dryDef <= -40.0, "A4 input pitch in the added signal, default low cut, dB re octave (<=-40)", sr, dryDef);
}

static void chords(double sr) {
    const std::vector<std::vector<double>> list{{220.0, 277.18, 329.63}, {146.83, 185.0, 220.0}, {110.0, 164.81}};
    int k = 0;
    for (const auto& c : list) {
        Vec x(at(sr, 3.0), 0.0f);
        const double amp = 0.3 / static_cast<double>(c.size());
        for (double f : c) {
            const Vec s = sine(sr, f, amp, 3.0);
            for (size_t i = 0; i < x.size(); ++i) x[i] += s[i];
        }
        AirBlock w = make(sr, 100.0f, 512, kWide);
        const Vec y = render(w, x);
        const size_t a = at(sr, 1.0), b = at(sr, 3.0);
        double lo = 1e9, hi = -1e9, weakest = 1e9, dry = 0;
        for (double f : c) {
            // best of +-30 cents: the splices move a partial of a chord slightly
            double best = 0;
            for (double ct = -30; ct <= 30; ct += 1.0) best = std::max(best, tone(y, a, b, 2 * f * std::exp2(ct / 1200), sr));
            const double level = db(best / (amp * AirBlock::kMaxGain));
            lo = std::min(lo, level); hi = std::max(hi, level);
            weakest = std::min(weakest, best);
            dry = std::max(dry, tone(y, a, b, f, sr));
        }
        ++k;
        std::printf("INFO: chord %d, octave tones %.2f..%.2f dB\n", k, lo, hi);
        check(lo >= -6.0 && hi <= 1.0, "A5 chord: every note has its octave, lowest dB (-6..+1)", sr, lo);
        check(db(dry / weakest) <= -30.0, "A5 chord: input pitches, dB re weakest octave (<=-30)", sr, db(dry / weakest));
    }
}

static void lowCut(double sr) {
    double err = 0;
    for (double f : {100.0, 200.0, 400.0, 800.0}) {
        const Vec x = sine(sr, f, 0.25, 2.0);
        AirBlock wide = make(sr, 100.0f, 512, kWide);
        const double flat = tone(render(wide, x), at(sr, 1.0), at(sr, 2.0), 2 * f, sr);
        for (double fc : {300.0, 400.0, 600.0}) {
            AirBlock s = make(sr, 100.0f, 512, fc);
            const double got = db(tone(render(s, x), at(sr, 1.0), at(sr, 2.0), 2 * f, sr) / flat);
            err = std::max(err, std::abs(got + 10 * std::log10(1 + std::pow(fc / (2 * f), 4))));
        }
    }
    check(err <= 0.3, "A6 high-pass 300/400/600 Hz, worst error in dB (<=0.3)", sr, err);
    AirBlock s = make(sr);
    const Vec y = render(s, sine(sr, 55.0, 0.25, 3.0));
    const double low = db(tone(y, at(sr, 1.0), at(sr, 3.0), 110.0, sr) / (0.25 * AirBlock::kMaxGain));
    check(low <= -20.0, "A6 octave of A1 (110 Hz) at the default cutoff, dB (<=-20)", sr, low);

    AirBlock a = make(sr, 100.0f), b = make(sr, 25.0f);
    const Vec x = sine(sr, 220.0, 0.25, 0.5);
    const Vec ya = render(a, x), yb = render(b, x);
    double e = 0;
    for (size_t i = 0; i < x.size(); ++i) e = std::max(e, std::abs(double(yb[i]) - 0.25 * ya[i]));
    check(e < 1e-6, "MIX is linear in amplitude: 25 % = a quarter of 100 %", sr, e);
}

static void alignment(double sr) {
    const Vec x = plucks(sr, 1.0);
    AirBlock probe = make(sr);
    const int v = probe.voiceLatencySamples();
    probe.setAlignment(v);
    const Vec y0 = render(probe, x);
    const Vec ref = reference(sr, x, AirBlock::kCutoffHz);
    double diff = 0;
    for (size_t i = 0; i < x.size(); ++i) diff = std::max(diff, std::abs(double(ref[i]) * AirBlock::kMaxGain - y0[i]));
    check(diff < 1e-5, "A7 main path as late as the voice: +12 voice and high-pass, sample for sample", sr, diff);
    Vec gate(x.size(), 1.0f);
    const size_t shut = at(sr, 0.45), end = shut + 700 + 58;
    std::fill(gate.begin() + static_cast<long>(shut), gate.end(), 0.0f);
    AirBlock gated = make(sr), open = make(sr);
    gated.setAlignment(700, 58); open.setAlignment(700, 58);
    const Vec yg = render(gated, x, {}, &gate), yo = render(open, x);
    check(std::equal(yg.begin(), yg.begin() + static_cast<long>(end), yo.begin()) && yg[end - 1] != 0.0f
              && peak(yg, end, yg.size()) == 0.0, "A7 gate gain lands exactly mainLatency + gateLatency later", sr);
    bool shift = true, late = v > 0, zero = true, asSub = true;
    SubBlock sub;
    sub.prepare(sr, 512);
    for (int m : {0, 1, v - 1, v, v + 1, 2 * v, 3 * v + 5, 4000}) {
        AirBlock s = make(sr);
        s.setAlignment(m);
        sub.setAlignment(m);
        const Vec y = render(s, x);
        zero &= s.latencySamples() == 0;
        const int d = std::max(0, m - v);
        late &= s.lateSamples() == std::max(0, v - m) && s.alignSamples() == d;
        asSub &= s.alignSamples() == sub.alignSamples() && s.lateSamples() == sub.lateSamples();
        for (size_t i = 0; i < y.size(); ++i)
            shift &= y[i] == (i < static_cast<size_t>(d) ? 0.0f : y0[i - static_cast<size_t>(d)]);
    }
    check(shift, "A7 longer main path: the octave moves by exactly the difference", sr, v);
    check(late, "A7 lateSamples() / alignSamples() equal the difference", sr);
    check(asSub, "A7 same delay as SubBlock for the same main path", sr);
    check(zero, "A7 latencySamples() is 0", sr);

    // Impulse through the main path: the sample stays where it is, only the octave is added.
    Vec imp(at(sr, 0.2), 0.0f);
    imp[100] = 1.0f;
    AirBlock s = make(sr);
    Vec out = imp;
    const float* in[1] = {imp.data()};
    float* o[1] = {out.data()};
    s.capture(in, 1, static_cast<int>(imp.size()));
    s.mix(o, 1, static_cast<int>(imp.size()));
    size_t first = 0;
    while (first < out.size() && std::abs(out[first] - imp[first]) < 0.01f) ++first;
    std::printf("INFO: impulse at 100, first added sample above -40 dB at %zu (voice latency %d) [%.0f]\n", first, v, sr);
    check(std::abs(out[100] - 1.0f) < 0.01f, "A7 impulse: main sample stays at its index", sr, out[100]);
}

// 10 ms RMS
static double win(const Vec& v, size_t from, double sr) { return rms(v, from, std::min(v.size(), from + at(sr, 0.010))); }

static void attacks(double sr) {
    double lo = 1e9, hi = -1e9, rise = 0, vsSub = 0;
    for (double f : {110.0, 196.0, 220.0, 440.0}) {
        const size_t start = at(sr, 0.3);
        Vec x(at(sr, 1.0), 0.0f);
        for (size_t i = start; i < x.size(); ++i) {
            const double u = static_cast<double>(i - start) / sr;
            x[i] = static_cast<float>(0.4 * std::sin(2 * std::numbers::pi * f * u + 1.0) * std::exp(-u / 0.15));
        }
        const int mainLat = 400;
        AirBlock s = make(sr, 100.0f, 512, kWide);
        s.setAlignment(mainLat);
        const Vec y = render(s, x);
        auto onset = [&](const Vec& v) { // first sample above 20 % of the peak
            const double lim = 0.2 * peak(v, 0, v.size());
            size_t i = 0;
            while (i < v.size() && std::abs(v[i]) < lim) ++i;
            return static_cast<double>(i);
        };
        const double ms = (onset(y) - static_cast<double>(start + mainLat)) * 1000.0 / sr;
        lo = std::min(lo, ms); hi = std::max(hi, ms);
        SubBlock sub;
        sub.prepare(sr, 512);
        sub.setParameters({true, 100.0f});
        sub.reset();
        sub.setAlignment(mainLat);
        vsSub = std::max(vsSub, std::abs(onset(render(sub, x)) - onset(y)) * 1000.0 / sr);
        // after the loudest window the level only falls: a replayed attack would rise again
        double top = 0;
        size_t from = 0;
        for (size_t p = start; p < start + at(sr, 0.1); p += at(sr, 0.002))
            if (win(y, p, sr) > top) { top = win(y, p, sr); from = p; }
        double low = top;
        for (size_t p = from; p < start + at(sr, 0.25); p += at(sr, 0.010)) {
            const double m = win(y, p, sr);
            rise = std::max(rise, db(m / low));
            low = std::min(low, m);
        }
    }
    check(lo >= -2.0, "A8 attack against the aligned main signal, earliest ms (>=-2)", sr, lo);
    check(hi <= 10.0, "A8 attack against the aligned main signal, latest ms (<=10)", sr, hi);
    check(rise <= 6.0, "A8 one pluck, one attack: largest later rise, dB (<=6)", sr, rise);
    std::printf("INFO: attack AIR against SUB, worst difference %.2f ms [%.0f]\n", vsSub, sr);
}

// A new pluck while the voice is already running on the end of the previous note (added after the first run: a pluck
// out of silence always meets a fresh voice).
static void repeatedAttacks(double sr) {
    double lo = 1e9, hi = -1e9;
    for (double f : {110.0, 196.0, 220.0, 440.0})
        for (double when : {0.700, 0.7037, 0.7111}) {
            const size_t first = at(sr, 0.1), second = at(sr, when);
            Vec x(at(sr, 1.0), 0.0f);
            for (size_t i = first; i < x.size(); ++i) {
                const bool again = i >= second;
                const double u = static_cast<double>(i - (again ? second : first)) / sr;
                const double prev = again ? 0.0 : 1.0;
                x[i] = static_cast<float>(0.4 * std::sin(2 * std::numbers::pi * (prev > 0 ? f * 1.335 : f) * u + 1.0)
                                          * std::exp(-u / 0.15));
            }
            const int mainLat = 400;
            AirBlock s = make(sr, 100.0f, 512, kWide);
            s.setAlignment(mainLat);
            const Vec y = render(s, x);
            // onset of the new note: first sample clearly above what was left of the old one
            const size_t due = second + mainLat;
            const double lim = 2.0 * peak(y, due - at(sr, 0.060), due - at(sr, 0.010));
            size_t i = due - at(sr, 0.010);
            while (i < y.size() && std::abs(y[i]) < lim) ++i;
            const double ms = (static_cast<double>(i) - static_cast<double>(due)) * 1000.0 / sr;
            lo = std::min(lo, ms); hi = std::max(hi, ms);
        }
    check(lo >= -2.0, "A8 attack over a ringing note, earliest ms (>=-2)", sr, lo);
    check(hi <= 10.0, "A8 attack over a ringing note, latest ms (<=10)", sr, hi);
}

static void clicks(double sr) {
    const Vec x = sine(sr, 220.0, 0.5, 2.0);
    AirBlock st = make(sr);
    const double still = maxStep(render(st, x), at(sr, 0.5), x.size());
    auto worst = [&](auto act) {
        AirBlock s = make(sr);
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
    const double a = worst([](AirBlock& s, int k) { s.setParameters({k % 2 != 0, 100.0f}); });
    const double b = worst([](AirBlock& s, int k) { s.setParameters(on(k % 2 ? 100.0f : 0.0f)); });
    const double c = worst([](AirBlock& s, int k) { s.setParameters(on(k % 2 ? 100.0f : 10.0f)); });
    const double d = worst([](AirBlock& s, int k) { s.setAlignment(k % 2 ? 200 : 700); });
    check(a <= 1.5, "A9 on/off: largest step / steady step (<=1.5)", sr, a);
    check(b <= 1.5, "A9 MIX 0<->100: largest step / steady step (<=1.5)", sr, b);
    check(c <= 1.5, "A9 MIX 10<->100: largest step / steady step (<=1.5)", sr, c);
    check(d <= 1.5, "A9 alignment change: largest step / steady step (<=1.5)", sr, d);
}

static void offAndReset(double sr) {
    const Vec x = sine(sr, 220.0, 0.5, 0.6), quiet = plucks(sr, 0.8);
    AirBlock s = make(sr);
    s.setAlignment(500);
    render(s, x);
    s.setParameters({false, 100.0f});
    const Vec y = render(s, x, {64});
    size_t last = 0;
    for (size_t i = 0; i < y.size(); ++i) if (y[i] != 0.0f) last = i + 1;
    check(last > at(sr, 0.010) && last <= at(sr, 0.015) + 1 && ! s.isRunning(),
          "A10 off: exact zero within 15 ms, ms", sr, 1000.0 * static_cast<double>(last) / sr);
    AirBlock fresh;
    fresh.prepare(sr, 512);
    fresh.setAlignment(500);
    fresh.reset();
    s.setParameters(on()); fresh.setParameters(on());
    check(same(render(s, quiet), render(fresh, quiet)), "A10 on again = new instance (nothing old is replayed)", sr);
    render(s, x);
    s.reset(); fresh.reset();
    check(same(render(s, quiet), render(fresh, quiet)), "A10 reset() = new instance", sr);
    s.reset();
    const Vec z = render(s, Vec(at(sr, 0.2), 0.0f));
    check(peak(z, 0, z.size()) == 0.0, "A10 silence after reset()", sr);
}

static void silence(double sr) {
    double worstZero = 0, worstTail = 0;
    bool denormal = false;
    for (double f : {82.41, 220.0, 440.0}) {
        Vec x = sine(sr, f, 0.9, 2.0);
        const size_t stop = at(sr, 1.0);
        std::fill(x.begin() + static_cast<long>(stop), x.end(), 0.0f);
        AirBlock s = make(sr, 100.0f, 512, kWide);
        const Vec y = render(s, x);
        const double lim = peak(y, stop - at(sr, 0.2), stop) * std::pow(10.0, -50.0 / 20.0);
        size_t last = 0, loud = 0;
        for (size_t i = 0; i < y.size(); ++i) {
            if (y[i] != 0.0f) last = i;
            if (std::abs(y[i]) > lim) loud = i;
            denormal |= std::fpclassify(y[i]) == FP_SUBNORMAL;
        }
        worstZero = std::max(worstZero, static_cast<double>(last) / sr - 1.0);
        const double tail = (static_cast<double>(loud) - static_cast<double>(stop)) * 1000.0 / sr;
        worstTail = std::max(worstTail, tail);
        const Vec r = reference(sr, x, kWide);
        const double rlim = peak(r, stop - at(sr, 0.2), stop) * std::pow(10.0, -50.0 / 20.0);
        size_t rloud = 0;
        for (size_t i = 0; i < r.size(); ++i) if (std::abs(r[i]) > rlim) rloud = i;
        std::printf("INFO: tail at %.2f Hz: block %.1f ms, voice alone %.1f ms [%.0f]\n", f, tail,
                    (static_cast<double>(rloud) - static_cast<double>(stop)) * 1000.0 / sr, sr);
    }
    // Written as 40 ms before the first run and not met (43.9): the voice repeats up to 35 ms of the past.
    // The owner accepted 44 ms on 2026-12-23 (R37).
    check(worstTail <= 44.0, "A11 input stops: last sample above -50 dB, ms (<=44, R37)", sr, worstTail);
    check(worstZero <= 0.3 && ! denormal, "A11 digital silence: exact zero after, s (<=0.3), no denormals", sr, worstZero);
}

static void badInput(double sr) {
    const Vec x = sine(sr, 220.0, 0.25, 3.0);
    AirBlock clean = make(sr);
    const double want = rms(render(clean, x), at(sr, 2.2), x.size());
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    double worst = 0;
    bool finite = true;
    for (float bad : {nan, inf, -inf, 1e30f}) {
        Vec z = x;
        for (size_t i = 0; i < 5; ++i) z[at(sr, 0.2) + i] = bad;
        AirBlock s = make(sr);
        const Vec y = render(s, z);
        for (float v : y) finite &= std::isfinite(v);
        worst = std::max(worst, std::abs(db(rms(y, at(sr, 2.2), y.size()) / want)));
    }
    check(finite, "A12 NaN/Inf/1e30 input: output is finite", sr);
    check(worst <= 0.5, "A12 level 2 s later against clean input, dB (<=0.5)", sr, worst);
    AirBlock s = make(sr);
    s.setParameters({true, nan});
    s.reset();
    check(peak(render(s, x), 0, x.size()) == 0.0, "A12 NaN parameter = off", sr);
    AirBlock g = make(sr);
    const Vec bad(x.size(), nan);
    const Vec closed = render(g, x, {}, &bad);
    check(peak(closed, 0, closed.size()) == 0.0, "A12 NaN gate gain = closed", sr);
}

static void allocations(double sr) {
    AirBlock s = make(sr);
    Vec l = plucks(sr, 0.8), r = l;
    gAllocs = 0;
    gCount = true;
    for (int k = 0; k < 40; ++k) {
        s.setParameters({k % 7 != 3, 5.0f * static_cast<float>(k % 21)});
        s.setAlignment(k * 13, 58);
        const float* in[2] = {l.data(), r.data()};
        float* out[2] = {l.data(), r.data()};
        const int n = k % 5 == 0 ? static_cast<int>(l.size()) : 512;
        s.capture(in, 2, n);
        s.mix(out, 2, n);
        if (k == 20) s.reset();
    }
    gCount = false;
    check(gAllocs == 0, "A13 allocations in capture/mix/reset", sr, static_cast<double>(gAllocs));
}

static void longBlocks(double sr) {
    const Vec x = sine(sr, 220.0, 0.5, 2.0);
    AirBlock ref = make(sr, 100.0f, 64);
    const int cap = ref.maxCaptureSamples();
    const Vec y0 = render(ref, x, {64});
    AirBlock s = make(sr, 100.0f, 64);
    check(same(render(s, x, {cap}), y0), "A14 block up to maxCaptureSamples(): same output", sr, cap);

    AirBlock o = make(sr, 100.0f, 64);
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
    check(! fits && step <= 1.5, "A14 longer block: reported, fades without a click, step ratio (<=1.5)", sr, step);
    check(peak(y, static_cast<size_t>(cap), static_cast<size_t>(big)) == 0.0, "A14 longer block: silent past the buffer", sr);
    check(std::abs(back) <= 0.5, "A14 the octave returns after the long block, dB (<=0.5)", sr, back);
}

// SUB and AIR around the same main signal, as they will be connected: each adds its own part and nothing else.
static void withSub(double sr) {
    const Vec x = plucks(sr, 1.0);
    auto makeSub = [&] {
        SubBlock s;
        s.prepare(sr, 512);
        s.setParameters({true, 50.0f});
        s.reset();
        s.setAlignment(300, 58);
        return s;
    };
    AirBlock a = make(sr), a2 = make(sr);
    a.setAlignment(300, 58); a2.setAlignment(300, 58);
    SubBlock s = makeSub(), s2 = makeSub();
    const Vec ya = render(a, x), ys = render(s, x);
    Vec both = x;
    for (size_t p = 0; p < x.size(); p += 512) {
        const int n = static_cast<int>(std::min<size_t>(512, x.size() - p));
        const float* in[1] = {x.data() + p};
        float* out[1] = {both.data() + p};
        s2.capture(in, 1, n);
        a2.capture(in, 1, n);
        s2.mix(out, 1, n);
        a2.mix(out, 1, n);
    }
    double e = 0;
    for (size_t i = 0; i < x.size(); ++i) e = std::max(e, std::abs(double(both[i]) - x[i] - ys[i] - ya[i]));
    check(e < 1e-6, "A15 with SUB: output = main + SUB + AIR", sr, e);
}

int main(int argc, char** argv) {
    std::vector<double> rates{44100.0, 48000.0, 96000.0};
    if (argc > 1) rates.assign(1, std::atof(argv[1]));
    for (double sr : rates) {
        transparent(sr);
        blocksAndChannels(sr);
        notes(sr);
        chords(sr);
        lowCut(sr);
        alignment(sr);
        attacks(sr);
        repeatedAttacks(sr);
        clicks(sr);
        offAndReset(sr);
        silence(sr);
        badInput(sr);
        allocations(sr);
        longBlocks(sr);
        withSub(sr);
    }
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
