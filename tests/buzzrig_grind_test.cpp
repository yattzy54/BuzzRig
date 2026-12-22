// buzzrig_grind_test — v3 card 07-grind: GrindPedal DSP (header only). Exit 0 = all PASS.
// Criteria G1..G13 of docs/gojira-measurements/v3/iterations/07-grind.md (set before implementation).
#include "buzzrig/dsp/GrindPedal.h"

#include <atomic>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <string>
#include <vector>

using buzzrig::GrindPedal;

static std::atomic<long> g_allocs{0};
static thread_local bool g_count = false;  // the processBlock thread only: JUCE timer / loader threads may allocate meanwhile
void* operator new(std::size_t n) { if (g_count) ++g_allocs; if (void* p = std::malloc(n)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
static std::string num(double v, int prec = 3) { char b[64]; std::snprintf(b, sizeof b, "%.*f", prec, v); return b; }
static double db(double a) { return 20.0 * std::log10(std::max(a, 1e-30)); }

// Reference table of 00e-boost (Boost 50 %): shape re 1 kHz (22 points) and tones (re their own 1 kHz = +8.18 dB).
static const std::pair<double, double> kShape[] = {
    {62, -20.44}, {79, -19.82}, {99, -18.92}, {125, -17.68}, {157, -16.05}, {198, -14.03}, {250, -11.67}, {315, -9.1},
    {397, -6.47}, {500, -4.0}, {630, -1.96}, {794, -0.59}, {1000, 0.0}, {1260, -0.02}, {1587, -0.35}, {2000, -0.77},
    {2520, -1.13}, {3175, -1.38}, {4000, -1.5}, {5040, -1.55}, {6350, -1.68}, {8000, -2.19},
    {50, -12.67 - 8.18}, {60, -12.34 - 8.18}, {100, -10.70 - 8.18}, {180, -6.74 - 8.18}, {400, 1.80 - 8.18},
    {3000, 6.86 - 8.18}, {6000, 6.56 - 8.18}, {10000, 4.80 - 8.18}};

// Single-tone response through the pedal: returns complex amplitude of the output at f (window = whole cycles after settling).
static std::complex<double> tone(GrindPedal& p, const GrindPedal::Parameters& prm, double sr, double f, double amp, int block = 512,
                                 std::vector<float>* rawOut = nullptr) {
    const int settle = static_cast<int>(0.6 * sr);
    const int cycles = std::max(1, static_cast<int>(0.4 * f));
    const int win = static_cast<int>(std::lround(cycles * sr / f));
    const int total = settle + win;
    std::vector<float> x(total), y;
    for (int i = 0; i < total; ++i) x[i] = static_cast<float>(amp * std::sin(2.0 * M_PI * f * i / sr));
    y = x;
    for (int pos = 0; pos < total; pos += block) {
        const int n = std::min(block, total - pos);
        float* ch[1] = {y.data() + pos};
        p.process(ch, 1, n, prm);
    }
    std::complex<double> acc = 0;
    for (int i = settle; i < total; ++i) acc += static_cast<double>(y[i]) * std::polar(1.0, -2.0 * M_PI * f * i / sr);
    if (rawOut) *rawOut = y;
    return acc * (2.0 / win) / amp;   // gain (complex)
}
static double gainDb(GrindPedal::Parameters prm, double sr, double f, double amp = 0.01) {
    GrindPedal p; p.prepare(sr); return db(std::abs(tone(p, prm, sr, f, amp)));
}
// THD H2..H9 of f0 and the non-harmonic residual, from a long window of whole cycles.
struct Spec { double fund = 0, thd = 0, resid = 0; };
static Spec spectrum(GrindPedal::Parameters prm, double sr, double f0, double ampDb, bool wantResid = false) {
    GrindPedal p; p.prepare(sr);
    const int settle = static_cast<int>(0.5 * sr);
    const int cycles = std::max(8, static_cast<int>(0.5 * f0));
    const int win = static_cast<int>(std::lround(cycles * sr / f0));
    const int total = settle + win;
    const double amp = std::pow(10.0, ampDb / 20.0);
    std::vector<float> y(total);
    for (int i = 0; i < total; ++i) y[i] = static_cast<float>(amp * std::sin(2.0 * M_PI * f0 * i / sr));
    for (int pos = 0; pos < total; pos += 512) { float* ch[1] = {y.data() + pos}; p.process(ch, 1, std::min(512, total - pos), prm); }
    auto bin = [&](double f) {
        std::complex<double> a = 0;
        for (int i = settle; i < total; ++i) a += static_cast<double>(y[i]) * std::polar(1.0, -2.0 * M_PI * f * i / sr);
        return std::abs(a) * 2.0 / win;
    };
    Spec s; s.fund = bin(f0);
    double h = 0;
    for (int k = 2; k <= 9 && k * f0 < 0.45 * sr; ++k) { const double b = bin(k * f0); h += b * b; }
    s.thd = db(std::sqrt(h) / std::max(s.fund, 1e-30));
    if (wantResid) {   // residual power after removing all harmonics up to Nyquist (Hann-free: whole cycles => exact for harmonics)
        double tot = 0, harm = 0;
        for (int i = settle; i < total; ++i) tot += static_cast<double>(y[i]) * y[i];
        tot /= win;
        for (int k = 1; k * f0 < 0.5 * sr; ++k) { const double b = bin(k * f0); harm += b * b / 2.0; }
        s.resid = db(std::sqrt(std::max(tot - harm, 1e-30)) / std::max(s.fund, 1e-30) * std::sqrt(2.0));
    }
    return s;
}
static GrindPedal::Parameters P(int mode, double boost, bool sat = true, double trim = 0.0) {
    GrindPedal::Parameters p; p.on = true; p.mode = mode; p.boostPct = static_cast<float>(boost); p.saturation = sat; p.trimDb = static_cast<float>(trim); return p;
}
static std::vector<float> render(const std::vector<float>& in, double sr, int block, const std::vector<GrindPedal::Parameters>& perBlockParams) {
    GrindPedal p; p.prepare(sr);
    std::vector<float> y = in;
    int bi = 0;
    for (int pos = 0; pos < static_cast<int>(y.size()); pos += block, ++bi) {
        float* ch[1] = {y.data() + pos};
        p.process(ch, 1, std::min(block, static_cast<int>(y.size()) - pos), perBlockParams[std::min<int>(bi, perBlockParams.size() - 1)]);
    }
    return y;
}

int main() {
    const double srs[] = {44100.0, 48000.0, 96000.0};

    // G1 / G1b: shape against the reference table
    for (double sr : srs) {
        double worst = 0, worstF = 0;
        for (const auto& [f, ref] : kShape) {
            const double g = gainDb(P(0, 50, true), sr, f) - gainDb(P(0, 50, true), sr, 1000.0);
            if (std::abs(g - ref) > worst) { worst = std::abs(g - ref); worstF = f; }
        }
        const double tol = sr == 48000.0 ? 0.25 : 0.5;
        check(worst <= tol, std::string(sr == 48000.0 ? "G1 " : "G1b ") + "Pre-EQ shape vs table 31 points @" + num(sr, 0), "max " + num(worst) + " dB @ " + num(worstF, 0) + " Hz");
    }
    // G2: gain law at 1 kHz
    for (double sr : srs) {
        double worst = 0;
        for (int i = 0; i < GrindPedal::kKnots; ++i)
            worst = std::max(worst, std::abs(gainDb(P(0, GrindPedal::kKnotPct[i]), sr, 1000.0) - GrindPedal::kKnotDb[i]));
        check(worst <= 0.1, "G2 gain law at 1 kHz, 7 knots @" + num(sr, 0), "max " + num(worst) + " dB");
    }
    // G3: Boost 0 % = silence, continuity 0..5 %
    {
        GrindPedal p; p.prepare(48000.0);
        std::vector<float> y(48000); for (size_t i = 0; i < y.size(); ++i) y[i] = static_cast<float>(0.5 * std::sin(2 * M_PI * 1000.0 * i / 48000.0));
        for (size_t pos = 0; pos < y.size(); pos += 512) { float* ch[1] = {y.data() + pos}; p.process(ch, 1, static_cast<int>(std::min<size_t>(512, y.size() - pos)), P(0, 0)); }
        float pk = 0; for (size_t i = 24000; i < y.size(); ++i) pk = std::max(pk, std::abs(y[i]));
        check(pk == 0.0f, "G3 Boost 0 % -> exactly 0 after settling", "peak " + num(pk, 9));
        const double a0 = GrindPedal::boostAmplitude(0), a4 = GrindPedal::boostAmplitude(4.99), a5 = GrindPedal::boostAmplitude(5.0);
        check(a0 == 0.0 && std::abs(a5 - a4) < 1e-3 && a4 > 0.0, "G3 amplitude law continuous 0 -> 5 %", num(a4, 5) + " " + num(a5, 5));
    }
    // G4: monotone
    {
        bool mono = true, finite = true; double prev = -1;
        for (int b = 0; b <= 100; ++b) {
            const double a = GrindPedal::boostAmplitude(b);
            if (!(a >= prev)) mono = false;
            if (!std::isfinite(a)) finite = false;
            prev = a;
        }
        check(mono && finite, "G4 gain non-decreasing over Boost 0..100 % (step 1), finite");
    }
    // G5: linearity of Pre-EQ
    {
        double worst = -300;
        for (double sr : srs) for (double boost : {25.0, 50.0, 75.0}) for (double lvl : {-60.0, -30.0, -6.0})
            worst = std::max(worst, spectrum(P(0, boost), sr, 200.0, lvl).thd);
        check(worst <= -100.0, "G5 Pre-EQ THD H2-H9 200 Hz, -60..-6 dBFS, Boost 25/50/75, 3 SR", "worst " + num(worst, 1) + " dBc");
    }
    // G6 / G7: Grind and Tight Mid shapes (saturation off, small signal)
    {
        auto rel = [&](int mode, double f, double ref) { return gainDb(P(mode, 0, false), 48000.0, f) - gainDb(P(mode, 0, false), 48000.0, ref); };
        const double hp50 = rel(1, 50.0, 1500.0), pk = rel(1, 1500.0, 400.0);
        check(hp50 <= -10.0 && pk >= 4.0, "G6 Grind: 50 Hz vs 1.5 kHz, 1.5 kHz vs 400 Hz", num(hp50, 2) + " dB, +" + num(pk, 2) + " dB");
        auto width = [&](int mode) {   // -6 dB width (octaves) of the response around its maximum, log grid
            double best = -1e9, fb = 0; std::vector<std::pair<double, double>> r;
            for (double f = 100; f <= 12000; f *= 1.02) { const double g = gainDb(P(mode, 0, false), 48000.0, f); r.push_back({f, g}); if (g > best) { best = g; fb = f; } }
            double lo = fb, hi = fb;
            for (auto& [f, g] : r) if (g >= best - 6.0) { lo = std::min(lo, f); hi = std::max(hi, f); }
            return std::log2(hi / lo);
        };
        const double wg = width(1), wt = width(2);
        check(wt < 0.7 * wg, "G7 Tight Mid -6 dB width < 0.7 x Grind", num(wt, 2) + " vs " + num(wg, 2) + " oct");
    }
    // G8: saturation
    {
        const Spec on = spectrum(P(1, 100, true), 48000.0, 1000.0, -12.0), off = spectrum(P(1, 100, false), 48000.0, 1000.0, -12.0);
        check(on.thd >= -30.0, "G8 saturation on: H2-H9 >= -30 dBc (1 kHz, -12 dBFS, Boost 100)", num(on.thd, 1) + " dBc");
        check(off.thd <= -100.0, "G8 saturation off: THD <= -100 dBc", num(off.thd, 1) + " dBc");
        float pk = 0;
        GrindPedal p; p.prepare(48000.0); std::vector<float> y(48000);
        for (size_t i = 0; i < y.size(); ++i) y[i] = static_cast<float>(1.0 * std::sin(2 * M_PI * 150.0 * i / 48000.0));
        for (size_t pos = 0; pos < y.size(); pos += 512) { float* ch[1] = {y.data() + pos}; p.process(ch, 1, static_cast<int>(std::min<size_t>(512, y.size() - pos)), P(2, 100, true)); }
        for (size_t i = 24000; i < y.size(); ++i) pk = std::max(pk, std::abs(y[i]));
        check(pk <= 1.0f, "G8 output peak <= 1.0 at 0 dBFS in, Boost 100 (Tight Mid)", num(pk, 3));
    }
    // G9: aliasing
    for (double sr : srs) {
        const Spec s = spectrum(P(1, 100, true), sr, 7310.0, -12.0, true);
        check(s.resid <= -60.0, "G9 non-harmonic residual 7310 Hz, Boost 100, saturation @" + num(sr, 0), num(s.resid, 1) + " dBc");
    }
    // signals for G10..G13
    const double SR = 48000.0;
    std::vector<float> in(static_cast<size_t>(SR));
    for (size_t i = 0; i < in.size(); ++i) in[i] = static_cast<float>(0.2 * std::sin(2 * M_PI * 220.0 * i / SR) + 0.1 * std::sin(2 * M_PI * 1500.0 * i / SR));
    // G10: off = exact input
    {
        GrindPedal::Parameters off = P(1, 100); off.on = false;
        const auto y = render(in, SR, 512, {off});
        check(std::memcmp(y.data(), in.data(), in.size() * sizeof(float)) == 0, "G10 Grind off = bit-exact input");
    }
    // G11: block invariance
    for (int mode = 0; mode < 3; ++mode) {
        const auto a = render(in, SR, 64, {P(mode, 70)}), b = render(in, SR, 512, {P(mode, 70)}), c = render(in, SR, 1024, {P(mode, 70)});
        check(a == b && b == c, "G11 blocks 64/512/1024 identical, mode " + std::to_string(mode));
    }
    // G12: on/off and mode switching without clicks
    {
        auto maxStep = [](const std::vector<float>& y, size_t a, size_t b) { float m = 0; for (size_t i = std::max<size_t>(a, 1); i < b; ++i) m = std::max(m, std::abs(y[i] - y[i - 1])); return m; };
        for (int mode = 0; mode < 3; ++mode) {
            GrindPedal::Parameters off = P(mode, 60); off.on = false;
            std::vector<GrindPedal::Parameters> seq;
            for (int b = 0; b < 94; ++b) seq.push_back(b < 20 ? off : b < 60 ? P(mode, 60) : off);
            const auto y = render(in, SR, 512, seq);
            const auto steady = render(in, SR, 512, {P(mode, 60)});
            const float ref = maxStep(steady, 24000, 48000);
            const float worst = maxStep(y, 0, y.size());
            // dry parts alone step at most the input slope; compare to max(ref, input slope)
            float inSlope = 0; for (size_t i = 1; i < in.size(); ++i) inSlope = std::max(inSlope, std::abs(in[i] - in[i - 1]));
            check(worst <= 1.5f * std::max(ref, inSlope), "G12 on/off crossfade, mode " + std::to_string(mode), "max step " + num(worst, 4) + " vs " + num(1.5f * std::max(ref, inSlope), 4));
            bool dry = true;
            // after the fade-out the output is the dry input again (tail of the render: blocks 60+ are off, fade 15 ms = 720 smp)
            for (size_t i = 60 * 512 + 800; i < in.size(); ++i) if (y[i] != in[i]) { dry = false; break; }
            check(dry, "G12 after fade-out the output is the bit-exact input, mode " + std::to_string(mode));
        }
        // mode switch on a held signal (Pre-EQ -> Grind -> Tight Mid), saturation toggle
        std::vector<GrindPedal::Parameters> seq;
        for (int b = 0; b < 94; ++b) seq.push_back(b < 30 ? P(0, 60) : b < 60 ? P(1, 60, true) : P(2, 60, false));
        const auto y = render(in, SR, 512, seq);
        float worst = 0; for (size_t i = 1; i < y.size(); ++i) worst = std::max(worst, std::abs(y[i] - y[i - 1]));
        float lim = 0;
        for (int m = 0; m < 3; ++m) { const auto s = render(in, SR, 512, {P(m, 60, m != 2)}); for (size_t i = 24000; i < s.size(); ++i) lim = std::max(lim, std::abs(s[i] - s[i - 1])); }
        check(worst <= 1.5f * lim, "G12 mode / saturation switch crossfade has no step above 1.5x steady", num(worst, 4) + " vs " + num(1.5f * lim, 4));
    }
    // G13: reset + re-enable reproduces the first run
    {
        GrindPedal p; p.prepare(SR);
        auto run = [&](GrindPedal& q) { std::vector<float> y = in; for (size_t pos = 0; pos < y.size(); pos += 512) { float* ch[1] = {y.data() + pos}; q.process(ch, 1, static_cast<int>(std::min<size_t>(512, y.size() - pos)), P(1, 80)); } return y; };
        const auto a = run(p); p.reset(); const auto b = run(p);
        check(a == b, "G13 reset() then rerun is bit-identical");
        GrindPedal::Parameters off = P(1, 80); off.on = false;
        { std::vector<float> y = in; for (size_t pos = 0; pos < y.size(); pos += 512) { float* ch[1] = {y.data() + pos}; p.process(ch, 1, static_cast<int>(std::min<size_t>(512, y.size() - pos)), off); } }
        const auto c = run(p);
        check(a == c, "G13 off -> on again after a full fade-out gives the first-run output");
    }
    // stereo + zero-length + hostile parameters
    {
        GrindPedal p; p.prepare(SR);
        std::vector<float> l = in, r = in; float* ch[2] = {l.data(), r.data()};
        GrindPedal::Parameters bad = P(7, std::nan(""), true, 1e9); bad.mode = 99;
        p.process(ch, 2, 0, bad); p.process(ch, 2, 512, bad);
        bool ok = true; for (int i = 0; i < 512; ++i) if (!std::isfinite(l[i]) || !std::isfinite(r[i])) ok = false;
        check(ok, "NaN / out-of-range parameters and n = 0 are safe");
        check(std::memcmp(l.data(), r.data(), 512 * sizeof(float)) == 0, "stereo channels with identical input stay identical");
    }
    // G14 (DSP): no allocation in process() in any mode, with parameter changes
    {
        GrindPedal p; p.prepare(SR); std::vector<float> y = in; float* ch[1] = {y.data()};
        g_allocs = 0; g_count = true;
        for (int m = 0; m < 3; ++m) for (int k = 0; k < 8; ++k) p.process(ch, 1, 512, P(m, 10.0 + 11 * k, (k & 1) != 0, k - 4));
        g_count = false;
        check(g_allocs == 0, "G14 no operator-new inside process() (3 modes, parameter + mode changes)", std::to_string(g_allocs.load()));
    }
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
