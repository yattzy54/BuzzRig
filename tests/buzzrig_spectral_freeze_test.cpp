// 25-freeze: isolated checks of the Spectral Freeze core, measured on its output.
//   clang++ -O3 -std=c++20 -Isrc tests/buzzrig_spectral_freeze_test.cpp -framework Accelerate -o buzzrig_spectral_freeze_test
//   --bench         time of a 64-sample block        --windows  window size against low-note resolution
//   --di FILE...    hold statistics on 48 kHz DI recordings (local files)
#include "buzzrig/dsp/SpectralFreeze.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <new>
#include <numbers>
#include <random>
#include <string>
#include <tuple>
#include <vector>

using buzzrig::SpectralFreeze;
using P = SpectralFreeze::Parameters;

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

// Acceptance limits, fixed before the first run (iterations/25-freeze.md).
constexpr double kOnsetMaxMs = 20.0, kDriftDb = 1.0, kRiseDb = 1.0, kSpreadDb = 1.5, kSlopeDbPerMin = 0.2, kPeakRiseDb = 3.0;
constexpr double kSineLevelDb = 0.3, kChordLevelDb = 1.0, kSineEnvDb = 0.5, kHopSineDb = -40.0, kHopNoiseDb = -30.0;
constexpr double kRepeat = 0.5, kPitchCents = 2.0, kNotePairDb = 1.0, kStereoDb = 0.1, kStereoDeg = 1.0, kClickMargin = 1.25;

const double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr double kPi = std::numbers::pi;
using Buf = std::vector<float>;
using Cplx = std::complex<double>;

int failures = 0, checks = 0;
void check(bool ok, const std::string& what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.6g)\n", what.c_str(), v); }
}
double db(double x) { return 20.0 * std::log10(std::max(x, 1e-30)); }

struct Stereo {
    Buf l, r;
    explicit Stereo(int n) : l(n, 0.0f), r(n, 0.0f) {}
    int size() const { return static_cast<int>(l.size()); }
};
void addSine(Buf& b, double sr, double f, double amp, double phase = 0.3, int from = 0, int to = -1, double decay = 0.0) {
    if (to < 0) to = static_cast<int>(b.size());
    for (int i = from; i < to; ++i) {
        const double t = (i - from) / sr;
        b[i] += static_cast<float>(amp * std::exp(-decay * t) * std::sin(2 * kPi * f * t + phase));
    }
}
// Plucked-string-like notes: harmonics 1/h, higher ones decay faster, slightly inharmonic.
void addNote(Buf& b, double sr, double f0, double amp, int from, int to, bool decays = true) {
    for (int h = 1; h <= 24 && h * f0 < 0.45 * sr; ++h)
        addSine(b, sr, h * f0 * std::sqrt(1 + 8e-5 * h * h), amp / h, 1.7 * h * h + f0, from, to, decays ? 0.5 + 0.25 * h : 0.0);
}
const std::vector<double> kEm = {82.41, 123.47, 164.81, 196.00, 246.94, 329.63};
void addChord(Buf& b, double sr, const std::vector<double>& notes, double amp, int from, int to, bool decays = true) {
    for (double f : notes) addNote(b, sr, f, amp, from, to, decays);
}
void addNoise(Buf& b, double amp, unsigned seed, int from, int to) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-1.0f, 1.0f);
    for (int i = from; i < to; ++i) b[i] += static_cast<float>(amp) * d(r);
}

struct Event { int at; P p; };
P make(bool freeze, float level = 100.0f, float attack = 5.0f, float release = 500.0f, bool on = true) {
    return {on, freeze, level, attack, release};
}

// Blocks are cut at events, as a host does with sample-accurate automation. block 0: random lengths.
void play(SpectralFreeze& f, Buf& l, Buf* r, const std::vector<Event>& ev, int block = 512) {
    std::mt19937 rng(77);
    std::size_t e = 0;
    const int total = static_cast<int>(l.size());
    for (int s = 0; s < total;) {
        while (e < ev.size() && ev[e].at <= s) f.setParameters(ev[e++].p);
        int n = std::min(block > 0 ? block : 1 + static_cast<int>(rng() % 3000), total - s);
        if (e < ev.size()) n = std::min(n, ev[e].at - s);
        float* ch[2] = {l.data() + s, r ? r->data() + s : nullptr};
        gCount = true;
        f.process(ch, r ? 2 : 1, n);
        gCount = false;
        s += n;
    }
}
Buf wetMono(double sr, const Buf& in, const std::vector<Event>& ev, int order = 0, std::uint32_t seed = SpectralFreeze::kDefaultSeed) {
    SpectralFreeze f;
    f.prepare(sr, seed, order);
    Buf out = in;
    play(f, out, nullptr, ev);
    for (std::size_t i = 0; i < out.size(); ++i) out[i] -= in[i];
    return out;
}

double rms(const Buf& b, int from, int to) {
    double s = 0;
    for (int i = from; i < to; ++i) s += double(b[i]) * b[i];
    return std::sqrt(s / std::max(1, to - from));
}
double peak(const Buf& b, int from, int to) {
    double p = 0;
    for (int i = from; i < to; ++i) p = std::max(p, std::abs(double(b[i])));
    return p;
}
double jump(const Buf& b, int from, int to) {
    double p = 0;
    for (int i = std::max(1, from); i < to; ++i) p = std::max(p, std::abs(double(b[i]) - b[i - 1]));
    return p;
}
// Hann-weighted complex amplitude of a sinusoid at f.
Cplx tone(const Buf& b, double sr, double f, int from, int to) {
    Cplx s = 0;
    double w = 0;
    for (int i = from; i < to; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2 * kPi * (i - from + 0.5) / (to - from));
        s += h * double(b[i]) * std::polar(1.0, -2 * kPi * f * i / sr);
        w += h;
    }
    return 2.0 * s / w;
}
// Magnitude of the analytic signal over 2^order samples from `from`; the edges are cut off.
std::vector<double> envelope(const Buf& b, int from, int order = 18) {
    const int n = 1 << order;
    polypitch::RealFFT fft(n);
    Buf x(b.begin() + from, b.begin() + from + n), re(n / 2 + 1), im(n / 2 + 1), h(n);
    fft.forward(x.data(), re.data(), im.data());
    for (int k = 0; k <= n / 2; ++k) { const float t = re[k]; re[k] = im[k]; im[k] = -t; }
    re[0] = im[0] = re[n / 2] = im[n / 2] = 0;
    fft.inverse(re.data(), im.data(), h.data());
    std::vector<double> e;
    for (int i = n / 8; i < n - n / 8; ++i) e.push_back(std::hypot(double(x[i]), double(h[i])));
    return e;
}
double envelopeRangeDb(const std::vector<double>& e) {
    const auto [a, b] = std::minmax_element(e.begin(), e.end());
    return db(*b) - db(*a);
}
double envelopeLineDb(const std::vector<double>& e, double cyclesPerSample) {
    Cplx s = 0;
    double mean = 0;
    const double n = static_cast<double>(e.size());
    for (std::size_t i = 0; i < e.size(); ++i) {
        const double h = 0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / n);
        s += h * e[i] * std::polar(1.0, -2 * kPi * cyclesPerSample * double(i));
        mean += h * e[i];
    }
    return db(2 * std::abs(s) / std::max(mean, 1e-30));
}
// Largest normalised autocorrelation of the 10 ms RMS envelope for lags of 0.2..10 s.
double repetition(const Buf& b, double sr, int from, int to) {
    const int w = static_cast<int>(0.01 * sr);
    std::vector<double> e;
    for (int i = from; i + w <= to; i += w) e.push_back(rms(b, i, i + w));
    double mean = 0;
    for (double x : e) mean += x / double(e.size());
    for (double& x : e) x -= mean;
    double best = -1;
    for (std::size_t lag = 20; lag <= 1000 && lag < e.size() / 2; ++lag) {
        double xy = 0, xx = 0, yy = 0;
        for (std::size_t i = 0; i + lag < e.size(); ++i) { xy += e[i] * e[i + lag]; xx += e[i] * e[i]; yy += e[i + lag] * e[i + lag]; }
        best = std::max(best, xy / std::sqrt(std::max(xx * yy, 1e-60)));
    }
    return best;
}

struct Hold { double first = 0, drift = 0, rise = 0, spread = 0, slope = 0, peakRise = 0, peak = 0; };
Hold holdStats(const Buf& w, double sr, int from, int seconds) {
    const int s = static_cast<int>(sr);
    std::vector<double> r, p;
    for (int k = 0; k < seconds; ++k) { r.push_back(db(rms(w, from + k * s, from + (k + 1) * s))); p.push_back(db(peak(w, from + k * s, from + (k + 1) * s))); }
    Hold h;
    h.first = r[0];
    h.drift = r.back() - r[0];
    const auto [lo, hi] = std::minmax_element(r.begin(), r.end());
    h.rise = *hi - r[0];
    h.spread = *hi - *lo;
    h.peak = *std::max_element(p.begin(), p.end());
    h.peakRise = h.peak - p[0];
    double mx = (seconds - 1) / 2.0, my = 0, xy = 0, xx = 0;
    for (double x : r) my += x / seconds;
    for (int k = 0; k < seconds; ++k) { xy += (k - mx) * (r[k] - my); xx += (k - mx) * (k - mx); }
    h.slope = 60 * xy / xx;
    return h;
}
void checkHold(const Hold& h, const std::string& name) {
    std::printf("  %-26s first %7.2f dBFS  drift %+6.3f  rise %+6.3f  spread %5.3f  slope %+6.3f dB/min  peak rise %+6.3f (max %.2f dBFS)\n",
                name.c_str(), h.first, h.drift, h.rise, h.spread, h.slope, h.peakRise, h.peak);
    check(std::isfinite(h.first) && h.first > -80, name + ": something is held", h.first);
    check(std::abs(h.drift) <= kDriftDb, name + ": drift", h.drift);
    check(h.rise <= kRiseDb, name + ": level build-up", h.rise);
    check(h.spread <= kSpreadDb, name + ": spread", h.spread);
    check(std::abs(h.slope) <= kSlopeDbPerMin, name + ": slope", h.slope);
    check(h.peakRise <= kPeakRiseDb, name + ": peak rise", h.peakRise);
}

void testTransparent() {
    for (double sr : kRates)
        for (int block : {1, 64, 512, 4096, 0})
            for (int mode = 0; mode < 3; ++mode) {
                const int n = static_cast<int>(sr);
                Stereo x(n);
                addNoise(x.l, 0.8, 1, 0, n);
                addNoise(x.r, 0.8, 2, 0, n);
                x.l[100] = -0.0f; x.l[101] = 1e-40f; x.r[102] = std::numeric_limits<float>::quiet_NaN();
                Stereo y = x;
                const P p = mode == 0 ? make(true, 100, 5, 500, false) : mode == 1 ? make(false) : make(true, 0);
                P idle = p;
                idle.freeze = false;
                SpectralFreeze f;
                f.setParameters(idle);
                f.prepare(sr);
                play(f, y.l, &y.r, {{n / 2, p}}, block);
                check(!std::memcmp(x.l.data(), y.l.data(), n * sizeof(float)) && !std::memcmp(x.r.data(), y.r.data(), n * sizeof(float)),
                      "transparent when off / not frozen / level 0", mode);
            }
}

void testOnsetAndDry() {
    for (double sr : kRates) {
        const int press = static_cast<int>(sr) + 13, n = press + static_cast<int>(sr);
        Buf in(n, 0.0f);
        addSine(in, sr, 440, 0.5);
        SpectralFreeze f;
        f.prepare(sr);
        const Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}});
        int first = 0;
        while (first < n && w[first] == 0.0f) ++first;
        const int delay = first - press;
        const double full = rms(w, n - static_cast<int>(0.2 * sr), n);
        int at90 = press;
        const int win = static_cast<int>(sr / 440 * 2);
        while (at90 + win < n && rms(w, at90, at90 + win) < 0.9 * full) ++at90;
        std::printf("  onset %.0f Hz: wet starts %d samples (%.2f ms) after the press, reported %d; 90%% level at %.2f ms with Attack 5 ms\n",
                    sr, delay, 1000 * delay / sr, f.onsetDelaySamples(), 1000 * (at90 + win / 2 - press) / sr);
        check(std::abs(delay - f.onsetDelaySamples()) <= 2, "onset equals onsetDelaySamples()", delay);
        check(1000 * delay / sr <= kOnsetMaxMs, "onset time", 1000 * delay / sr);
        check(f.latencySamples() == 0, "reported latency");

        // Dry during a hold: an impulse comes out in the same sample.
        Buf a(n, 0.0f);
        addSine(a, sr, 440, 0.5, 0.3, 0, press);
        Buf b = a;
        const int hit = n - 1000;
        b[hit] += 0.5f;
        const std::vector<Event> ev = {{0, make(false)}, {press, make(true)}};
        SpectralFreeze g;
        g.prepare(sr); play(g, a, nullptr, ev);
        g.reset(); g.setParameters(make(false)); play(g, b, nullptr, ev);
        double other = 0;
        for (int i = 0; i < n; ++i) if (i != hit) other = std::max(other, std::abs(double(b[i]) - a[i]));
        check(std::abs(b[hit] - a[hit] - 0.5) < 1e-6 && other == 0.0, "dry impulse during a hold", other);
    }
}

void testBlocks() {
    for (double sr : kRates) {
        const int n = static_cast<int>(4 * sr);
        const auto at = [&](double s) { return static_cast<int>(s * sr) + 7; };
        Stereo x(n);
        addChord(x.l, sr, kEm, 0.08, 0, n);
        addChord(x.r, sr, {110, 164.81, 220}, 0.1, 0, n);
        // Hold, release, re-press during a release, three quick presses (voice stealing), bypass, level.
        std::vector<Event> ev = {{0, make(false)}, {at(0.5), make(true, 80, 30)}, {at(1.0), make(false, 80, 30, 800)},
            {at(1.1), make(true)}, {at(1.2), make(false, 100, 5, 900)}, {at(1.25), make(true)}, {at(1.3), make(false, 100, 5, 900)},
            {at(1.302), make(true, 60)}, {at(1.8), make(true, 60, 5, 500, false)}, {at(2.2), make(true, 60)}, {at(2.7), make(true, 20)},
            {at(3.0), make(false, 20, 5, 300)}};
        for (bool stereo : {true, false}) {
            Stereo ref = x;
            SpectralFreeze f;
            f.prepare(sr);
            play(f, ref.l, stereo ? &ref.r : nullptr, ev, 1);
            check(rms(ref.l, at(1.5), at(1.7)) != rms(x.l, at(1.5), at(1.7)), "block scenario is active");
            for (int block : {64, 512, 4096, 0}) {
                Stereo y = x;
                f.reset();
                f.setParameters(make(false));
                play(f, y.l, stereo ? &y.r : nullptr, ev, block);
                // The first pass started with the module off: the bypass fade differs only before the first press.
                check(!std::memcmp(ref.l.data(), y.l.data(), n * sizeof(float)) && !std::memcmp(ref.r.data(), y.r.data(), n * sizeof(float)),
                      "block size independent, repeatable after reset", block);
            }
        }
    }
}

void testHold() {
    std::printf("Hold, 60 s of silence at the input:\n");
    const auto one = [](double sr, const std::string& name, const std::function<void(Buf&, int)>& fill, double levelTol, bool noise, bool sine) {
        const int press = static_cast<int>(1.0 * sr), n = press + static_cast<int>(61.5 * sr);
        Buf in(n, 0.0f);
        fill(in, press);
        const Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}});
        const int from = press + static_cast<int>(0.5 * sr);
        checkHold(holdStats(w, sr, from, 61), name + " " + std::to_string(int(sr)));
        const double hop = sr > 50000 ? 4096 : 2048;
        const auto e = envelope(w, from, sr > 50000 ? 20 : 19);
        const double line = envelopeLineDb(e, 1 / hop), rep = repetition(w, sr, from, from + static_cast<int>(40 * sr));
        std::printf("      envelope: hop line %.1f dB, repetition %.3f", line, rep);
        if (levelTol > 0) {
            const double d = db(rms(w, from, from + static_cast<int>(4 * sr)) / rms(in, press - static_cast<int>(0.4 * sr), press));
            std::printf(", held/input %+.3f dB", d);
            check(std::abs(d) <= levelTol, name + ": held level", d);
        }
        if (sine) {
            const double r = envelopeRangeDb(e);
            std::printf(", range %.3f dB", r);
            check(r <= kSineEnvDb, name + ": envelope range", r);
            check(line <= kHopSineDb, name + ": hop line", line);
        }
        if (noise) {
            check(line <= kHopNoiseDb, name + ": hop line", line);
            check(rep <= kRepeat, name + ": repetition", rep);
        }
        std::printf("\n");
    };
    for (double sr : kRates) {
        one(sr, "Em, decaying", [sr](Buf& b, int p) { addChord(b, sr, kEm, 0.08, p / 5, p); }, 0, false, false);
        one(sr, "Em, steady", [sr](Buf& b, int p) { addChord(b, sr, kEm, 0.08, 0, p, false); }, kChordLevelDb, false, false);
        one(sr, "A1 sine", [sr](Buf& b, int p) { addSine(b, sr, 55, 0.5, 0.3, 0, p); }, kSineLevelDb, false, true);
    }
    one(48000, "B1 sine", [](Buf& b, int p) { addSine(b, 48000, 61.735, 0.5, 0.3, 0, p); }, kSineLevelDb, false, true);
    one(48000, "440 Hz sine", [](Buf& b, int p) { addSine(b, 48000, 440, 0.5, 0.3, 0, p); }, kSineLevelDb, false, true);
    one(48000, "A1+E2 power chord", [](Buf& b, int p) { addChord(b, 48000, {55, 82.41}, 0.15, p / 5, p); }, 0, false, false);
    one(48000, "white noise", [](Buf& b, int p) { addNoise(b, 0.3, 5, 0, p); }, 0, true, false);
}

void testPitch() {
    for (double f0 : {55.0, 61.735, 82.41, 440.0, 1975.53}) {
        const double sr = 48000;
        const int press = 48000, n = press + 48000 * 11;
        Buf in(n, 0.0f);
        addSine(in, sr, f0, 0.5, 0.3, 0, press);
        const Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}});
        double phase = 0, last = 0, xy = 0, xx = 0;
        for (int k = 0; k < 40; ++k) {
            const int s = press + 24000 + k * 12000;
            const double a = std::arg(tone(w, sr, f0, s, s + 12000));
            if (k > 0) phase += std::remainder(a - last, 2 * kPi);
            last = a;
            xy += (k - 19.5) * phase; xx += (k - 19.5) * (k - 19.5);
        }
        const double cents = 1200 * std::log2(1 + xy / xx * sr / 12000 / (2 * kPi) / f0);
        std::printf("  pitch %.2f Hz: %+.3f cents\n", f0, cents);
        check(std::abs(cents) <= kPitchCents, "pitch of a held sine", cents);
    }
}

// Two low notes sounding together: level of each one over time, and the length of the memory before the press.
double notePair(double sr, int order, double fa, double fb, double phase = 1.1) {
    const int press = static_cast<int>(3 * sr), n = press + static_cast<int>(12 * sr);
    Buf in(n, 0.0f);
    addSine(in, sr, fa, 0.3, 0.3, 0, press);
    addSine(in, sr, fb, 0.3, phase, 0, press);
    const Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}}, order);
    double worst = 0;
    for (double f : {fa, fb})
        for (int k = 0; k < 10; ++k) {
            const int s = press + static_cast<int>((1 + k) * sr);
            worst = std::max(worst, std::abs(db(std::abs(tone(w, sr, f, s, s + static_cast<int>(sr))) / 0.3)));
        }
    return worst;
}
void testNotePair() {
    // Peaks 2.3..4 bins apart leak into each other (window 2^14 / 2^15).
    for (auto [name, fa, fb] : {std::tuple{"A1 + B1", 55.0, 61.735}, {"B1 + C#2", 61.735, 69.296}, {"220 + 228 Hz", 220.0, 228.0}})
        for (double sr : kRates) {
            double e = 0; // the error depends on the phase between the notes
            std::printf("  %s at %.0f Hz, note level error over 8 phases, dB:", name, sr);
            for (int k = 0; k < 8; ++k) {
                const double x = notePair(sr, 0, fa, fb, k * kPi / 4);
                std::printf(" %.2f", x);
                e = std::max(e, x);
            }
            std::printf("\n");
            check(e <= kNotePairDb, std::string(name) + ": both notes are held", e);
        }
}

// A strum with pick noise whose partials pile up late in the hold: +3.16 dB without the peak ceiling.
void testPeakPileUp() {
    const double sr = 48000;
    const int press = 48000, n = press + static_cast<int>(61.5 * sr);
    const unsigned seed = 95;
    std::mt19937 r(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    Buf in(n, 0.0f);
    for (int i = 0; i < 2 + static_cast<int>(seed % 4); ++i) {
        const double f = 55.0 * std::pow(2.0, std::floor(u(r) * 36) / 12);
        addNote(in, sr, f, 0.1, press - 14000 + static_cast<int>(u(r) * 6000), press);
    }
    addNoise(in, 0.05, seed, press - 3000 - static_cast<int>(u(r) * 6000), press);
    const Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}});
    const Hold h = holdStats(w, sr, press + 24000, 61);
    checkHold(h, "strum with pick noise");
    // The ceiling itself: nothing after the two reference seconds is more than 2 dB above the lower of their peaks.
    const int onset = press + 864, second = 48000;
    const double ref = std::min(peak(w, onset, onset + second), peak(w, onset + second, onset + 2 * second));
    const double over = db(peak(w, onset + 2 * second, n) / ref);
    std::printf("  peak after the reference seconds: %+.3f dB\n", over);
    check(over <= 2.001, "peak ceiling", over);
    for (int block : {1, 64, 4096, 0}) { // wetMono used 512
        SpectralFreeze f;
        f.prepare(sr);
        Buf y = in;
        play(f, y, nullptr, {{0, make(false)}, {press, make(true)}}, block);
        for (std::size_t i = 0; i < y.size(); ++i) y[i] -= in[i];
        check(y == w, "peak ceiling is block size independent", block);
    }
}

void windowTable() {
    std::printf("window  ms     A1+B1 dB  A1+C2 dB  A1+E2 dB  | held level, dB to steady, strum N ms before the press: 50 100 200 300\n");
    for (int order = 12; order <= 16; ++order) {
        const double sr = 48000;
        std::printf("2^%d   %6.1f  %7.2f  %7.2f  %7.2f  |", order, 1000 * (1 << order) / sr, notePair(sr, order, 55, 61.735),
                    notePair(sr, order, 55, 65.406), notePair(sr, order, 55, 82.41));
        for (int ms : {50, 100, 200, 300}) {
            const int press = 2 * 48000, n = press + 5 * 48000;
            Buf in(n, 0.0f);
            addChord(in, sr, kEm, 0.08, press - ms * 48, press, false);
            const Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}}, order);
            Buf full(n, 0.0f);
            addChord(full, sr, kEm, 0.08, 0, n, false);
            std::printf(" %6.1f", db(rms(w, press + 48000, n) / rms(full, press, n)));
        }
        std::printf("\n");
    }
}

void testStereo() {
    const double sr = 48000;
    const int press = 48000, n = press + 48000 * 20;
    Stereo x(n);
    // 220 Hz: R is an inverted half of L. 330 Hz: R is 90 degrees ahead at equal level.
    addSine(x.l, sr, 220, 0.3, 0, 0, press); addSine(x.r, sr, 220, 0.15, kPi, 0, press);
    addSine(x.l, sr, 330, 0.2, 0, 0, press); addSine(x.r, sr, 330, 0.2, kPi / 2, 0, press);
    SpectralFreeze f;
    f.prepare(sr);
    play(f, x.l, &x.r, {{0, make(false)}, {press, make(true)}});
    double worstDb = 0, worstDeg = 0;
    for (int k = 1; k < 19; ++k)
        for (auto [hz, ratio] : {std::pair{220.0, Cplx(-0.5, 0)}, std::pair{330.0, Cplx(0, 1)}}) {
            const int s = press + k * 48000;
            const Cplx e = tone(x.r, sr, hz, s, s + 48000) / tone(x.l, sr, hz, s, s + 48000) / ratio;
            worstDb = std::max(worstDb, std::abs(db(std::abs(e))));
            worstDeg = std::max(worstDeg, std::abs(std::arg(e)) * 180 / kPi);
        }
    std::printf("  stereo over 18 s: R/L level error %.5f dB, phase error %.4f deg\n", worstDb, worstDeg);
    check(worstDb <= kStereoDb, "stereo level", worstDb);
    check(worstDeg <= kStereoDeg, "stereo phase", worstDeg);

    // Mono equals the left channel of identical stereo.
    Buf m(4 * 48000, 0.0f);
    addChord(m, sr, kEm, 0.08, 0, press);
    Buf l = m, r = m;
    const std::vector<Event> ev = {{0, make(false)}, {press, make(true)}};
    SpectralFreeze a, b;
    a.prepare(sr); b.prepare(sr);
    play(a, m, nullptr, ev); play(b, l, &r, ev);
    double d = 0;
    for (std::size_t i = 0; i < m.size(); ++i) d = std::max({d, std::abs(double(m[i]) - l[i]), std::abs(double(l[i]) - r[i])});
    check(d < 1e-4, "mono equals dual mono", d);
}

void testEmpty() {
    for (double sr : kRates) {
        const int n = static_cast<int>(3 * sr), end = static_cast<int>(0.5 * sr), press = static_cast<int>(1.2 * sr);
        for (int mode = 0; mode < 3; ++mode) { // silence, a chord that ended before the window, noise at -140 dBFS
            Buf in(n, 0.0f);
            if (mode == 1) addChord(in, sr, kEm, 0.08, 0, end);
            if (mode == 2) addNoise(in, 1e-7, 3, 0, n);
            Buf y = in;
            SpectralFreeze f;
            f.prepare(sr);
            play(f, y, nullptr, {{0, make(false)}, {press, make(true)}});
            check(y == in, "empty capture is exact silence", mode);
            check(!f.active(), "empty capture leaves no voice", mode);
        }
    }
}

void testReleaseAndClicks() {
    for (double sr : kRates) {
        const int press = static_cast<int>(sr), rel = static_cast<int>(2.2 * sr), n = static_cast<int>(4 * sr);
        for (float ms : {20.0f, 500.0f, 1500.0f}) {
            Buf in(n, 0.0f);
            addSine(in, sr, 440, 0.5, 0.3, 0, press);
            SpectralFreeze f;
            f.prepare(sr);
            Buf w = in;
            play(f, w, nullptr, {{0, make(false)}, {press, make(true)}, {rel, make(false, 100, 5, ms)}});
            const int tail = f.releaseTailSamples();
            const double still = jump(w, rel - static_cast<int>(0.5 * sr), rel);
            check(jump(w, rel - 10, n) <= kClickMargin * still, "release without a click", jump(w, rel - 10, n) / still);
            check(peak(w, rel + tail, n) == 0.0, "exact zero after the release", peak(w, rel + tail, n));
            check(peak(w, rel + tail / 2, rel + tail) > 0.0, "release lasts as reported");
            const int win = static_cast<int>(sr / 440);
            double last = 1e9;
            bool falling = true;
            for (int i = rel; i + win < rel + tail; i += win) { const double r = rms(w, i, i + win); falling &= r <= last * 1.002; last = r; }
            check(falling, "release falls steadily", ms);
        }
        // Press and release before the first frame: nothing may sound.
        Buf s(n, 0.0f);
        addSine(s, sr, 440, 0.5);
        Buf y = s;
        SpectralFreeze f;
        f.prepare(sr);
        play(f, y, nullptr, {{0, make(false)}, {press, make(true)}, {press + static_cast<int>(0.01 * sr), make(false)}});
        check(y == s, "short press is silent");

        // Every switch while a sine plays, at many phases. Bound: slope of the dry sine plus both voices.
        double worst = 0;
        for (int k = 0; k < 12; ++k) {
            Buf c(n, 0.0f);
            addSine(c, sr, 440, 0.25, 0.5 * k);
            const auto at = [&](double t) { return static_cast<int>(t * sr) + 9 * k; };
            const double still = jump(c, 0, n);
            const std::vector<Event> ev = {{0, make(false)}, {at(0.6), make(true)}, {at(1.0), make(true, 10)}, {at(1.1), make(true)},
                {at(1.4), make(true, 100, 5, 500, false)}, {at(1.7), make(true)}, {at(2.0), make(false, 100, 5, 20)},
                {at(2.3), make(true)}, {at(2.6), make(true, 100, 5, 500, false)}, {at(2.605), make(true)}, {at(3.0), make(false)}};
            SpectralFreeze g;
            g.prepare(sr);
            play(g, c, nullptr, ev);
            worst = std::max(worst, jump(c, 0, n) / (2 * still)); // one coherent voice doubles the sine
        }
        std::printf("  switches at %.0f Hz: largest step %.3f x stationary\n", sr, worst);
        check(worst <= kClickMargin, "switches without clicks", worst);
    }
}

void testRecapture() {
    const double sr = 48000;
    const int n = 6 * 48000;
    Buf in(n, 0.0f);
    addSine(in, sr, 220, 0.4, 0.3, 0, 48000);
    addSine(in, sr, 330, 0.4, 0.3, 72000, 120000);
    // The second press comes during the 2 s release of the first chord; then 3 presses 8 ms apart.
    const std::vector<Event> a = {{0, make(false)}, {48000, make(true)}, {110000, make(false, 100, 5, 2000)}, {120000, make(true)}};
    std::vector<Event> b = {{0, make(false)}, {48000, make(true)}, {110000, make(false, 100, 5, 2000)}, {112000, make(true)},
        {115000, make(false, 100, 5, 2000)}, {115384, make(true)}, {118000, make(false, 100, 5, 2000)}, {118384, make(true)}};
    for (const auto& ev : {a, b}) {
        const Buf w = wetMono(sr, in, ev);
        const double old = std::abs(tone(w, sr, 220, 240000, n)), fresh = std::abs(tone(w, sr, 330, 240000, n));
        check(std::abs(db(fresh / 0.4)) < 0.5, "recapture holds the new note", db(fresh / 0.4));
        check(db(old / 0.4) < -60, "recapture drops the old note", db(old / 0.4));
        check(jump(w, 48000, n) <= kClickMargin * 0.4 * 2 * kPi * (220 + 330) / sr, "recapture without a click", jump(w, 48000, n));
    }
}

void testBypassAndReset() {
    for (double sr : kRates) {
        const int n = static_cast<int>(5 * sr), press = static_cast<int>(sr);
        const auto at = [&](double t) { return static_cast<int>(t * sr); };
        Buf in(n, 0.0f);
        addSine(in, sr, 220, 0.4, 0.3, 0, press);
        // Off while held, released while off, on again: the old chord must not return.
        Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}, {at(2), make(true, 100, 5, 500, false)}, {at(3), make(false, 100, 5, 500, false)}, {at(4), make(false)}});
        check(rms(w, at(1.5), at(2)) > 0.1, "bypass: chord held before");
        check(peak(w, at(2.0) + at(0.0155), n) == 0.0, "bypass: silent after 15 ms and after switching on", peak(w, at(2.0155), n));
        // On again with Freeze still pressed: captures what has just been played, not the old chord.
        addSine(in, sr, 330, 0.4, 0.3, at(2.5), at(4));
        w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}, {at(2), make(true, 100, 5, 500, false)}, {at(4), make(true)}});
        check(std::abs(db(std::abs(tone(w, sr, 330, at(4.3), n)) / 0.4)) < 0.5, "bypass: new capture when switched on");
        check(db(std::abs(tone(w, sr, 220, at(4.3), n)) / 0.4) < -60, "bypass: old chord is gone");

        // Transport stop: reset during a hold. Freeze stays pressed, silent until the next press.
        SpectralFreeze f;
        f.prepare(sr);
        Buf a(n, 0.0f);
        addSine(a, sr, 220, 0.4, 0.3, 0, press);
        play(f, a, nullptr, {{0, make(false)}, {press, make(true)}});
        check(f.holding(), "reset: held before");
        f.reset();
        check(!f.holding() && !f.active(), "reset: voices dropped");
        Buf z(at(1), 0.0f);
        play(f, z, nullptr, {{0, make(true)}});
        check(peak(z, 0, at(1)) == 0.0, "reset: exact silence", peak(z, 0, at(1)));
        play(f, z, nullptr, {{0, make(false)}, {at(0.5), make(true)}});
        check(peak(z, 0, at(1)) == 0.0, "reset: history is cleared");
    }
    // The seed: same seed gives the same render, another one gives another walk.
    const double sr = 48000;
    Buf in(6 * 48000, 0.0f);
    addChord(in, sr, kEm, 0.08, 0, 48000);
    const std::vector<Event> ev = {{0, make(false)}, {48000, make(true)}};
    check(wetMono(sr, in, ev, 0, 5) == wetMono(sr, in, ev, 0, 5), "same seed, same render");
    check(wetMono(sr, in, ev, 0, 5) != wetMono(sr, in, ev, 0, 6), "another seed, another render");
}

void testBadInput() {
    const double sr = 48000;
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    const int press = 48000, n = 4 * 48000;
    Stereo x(n);
    addSine(x.l, sr, 220, 0.4, 0.3, 0, press);
    addSine(x.r, sr, 220, 0.4, 0.3, 0, press);
    std::vector<int> bad = {40000, 41000, 42000, 43000, 100000, 100001};
    const float values[] = {nan, inf, -inf, 3e38f, nan, inf};
    for (int i = 0; i < 6; ++i) x.l[bad[i]] = x.r[bad[i]] = values[i];
    SpectralFreeze f;
    f.prepare(sr);
    play(f, x.l, &x.r, {{0, make(false)}, {press, make(true)}, {150000, make(false)}, {160000, make(true, nan, nan, nan)}, {170000, make(true)}});
    bool finite = true;
    double top = 0;
    int denormals = 0;
    for (int i = 0; i < n; ++i) {
        if (std::find(bad.begin(), bad.end(), i) != bad.end()) continue;
        finite &= std::isfinite(x.l[i]) && std::isfinite(x.r[i]);
        top = std::max(top, std::abs(double(x.l[i])));
        denormals += std::fpclassify(x.l[i]) == FP_SUBNORMAL;
    }
    check(finite, "NaN and Inf stay in their own samples");
    check(top < 1.0, "bad input does not raise the level", top);
    check(rms(x.l, 60000, 90000) > 0.2, "the hold survives bad input");
    check(denormals == 0, "no denormals", denormals);
    // Channel count changes during a hold, and more than two channels.
    Buf c[4];
    for (auto& b : c) { b.assign(n, 0.0f); addSine(b, sr, 220, 0.3, 0.3, 0, press); }
    f.reset();
    for (int s = 0, k = 0; s + 480 <= n; s += 480, ++k) {
        f.setParameters(make(s >= press));
        float* ch[4] = {c[0].data() + s, c[1].data() + s, c[2].data() + s, c[3].data() + s};
        f.process(ch, 1 + k % 4, 480);
    }
    for (const auto& b : c) check(std::isfinite(rms(b, 0, n)) && peak(b, 0, n) < 1.0, "changing channel count");
}

Buf readWav(const char* path) { // first channel of a PCM16/24 or float32 file
    std::ifstream s(path, std::ios::binary);
    const std::vector<char> d((std::istreambuf_iterator<char>(s)), {});
    const auto u32 = [&](std::size_t p) { std::uint32_t v; std::memcpy(&v, &d[p], 4); return v; };
    const auto u16 = [&](std::size_t p) { std::uint16_t v; std::memcpy(&v, &d[p], 2); return v; };
    Buf out;
    int bits = 0, align = 0;
    for (std::size_t p = 12; p + 8 <= d.size(); p += 8 + u32(p + 4) + (u32(p + 4) & 1)) {
        if (!std::memcmp(&d[p], "fmt ", 4)) { bits = u16(p + 22); align = u16(p + 20); }
        if (!std::memcmp(&d[p], "data", 4) && align > 0)
            for (std::size_t q = p + 8, e = std::min(d.size(), p + 8 + u32(p + 4)); q + align <= e; q += align) {
                if (bits == 32) { float v; std::memcpy(&v, &d[q], 4); out.push_back(v); }
                else { std::int32_t v = 0; std::memcpy(reinterpret_cast<char*>(&v) + 4 - bits / 8, &d[q], bits / 8); out.push_back(float(v * 0x1p-31)); }
            }
    }
    return out;
}
void diHold(const char* path) {
    const double sr = 48000;
    const Buf di = readWav(path);
    std::printf("%s: %.1f s\n", path, double(di.size()) / sr);
    check(di.size() > 48000 * 2, "DI is readable", double(di.size()));
    if (di.size() <= 96000) return;
    for (double part : {0.2, 0.4, 0.6, 0.8}) {
        const int press = static_cast<int>(part * double(di.size()));
        Buf in(di.begin(), di.begin() + press);
        if (db(rms(in, std::max(0, press - 16384), press)) < -60) { std::printf("  %.2f s: pause, skipped\n", press / sr); continue; }
        in.resize(press + static_cast<int>(61.5 * sr), 0.0f);
        const Buf w = wetMono(sr, in, {{0, make(false)}, {press, make(true)}});
        const int from = press + 24000;
        char name[64];
        std::snprintf(name, sizeof name, "press at %.2f s", press / sr);
        checkHold(holdStats(w, sr, from, 61), name);
        std::printf("      held/window %+.2f dB, hop line %.1f dB, repetition %.3f\n",
                    db(rms(w, from, from + 192000) / rms(in, press - 16384, press)),
                    envelopeLineDb(envelope(w, from, 19), 1 / 2048.0), repetition(w, sr, from, from + 40 * 48000));
    }
}

void bench() {
    using Clock = std::chrono::steady_clock;
    for (double sr : {48000.0, 96000.0})
        for (bool noise : {false, true}) // white noise has the most peaks: the longest capture step
        for (int mode = 0; mode < 4; ++mode) { // off, idle, hold, a press every 0.4 s with 2 s of release
            const char* names[] = {"off", "idle", "hold", "presses"};
            SpectralFreeze f;
            f.prepare(sr);
            const int blocks = static_cast<int>(60 * sr / 64);
            Stereo x(static_cast<int>(sr / 64) * 64);
            if (noise) { addNoise(x.l, 0.3, 5, 0, x.size()); addNoise(x.r, 0.3, 6, 0, x.size()); }
            else { addChord(x.l, sr, kEm, 0.08, 0, x.size(), false); addChord(x.r, sr, kEm, 0.07, 0, x.size(), false); }
            std::vector<double> t;
            t.reserve(blocks);
            Stereo y(64);
            for (int k = 0; k < blocks; ++k) {
                const int s = (k * 64) % x.size();
                std::copy_n(x.l.begin() + s, 64, y.l.begin());
                std::copy_n(x.r.begin() + s, 64, y.r.begin());
                const double sec = k * 64 / sr;
                P p = make(mode == 2 ? sec > 0.5 : mode == 3 && std::fmod(sec, 0.4) > 0.1, 100, 5, 2000, mode != 0);
                float* ch[2] = {y.l.data(), y.r.data()};
                const auto a = Clock::now();
                f.setParameters(p);
                f.process(ch, 2, 64);
                t.push_back(std::chrono::duration<double, std::micro>(Clock::now() - a).count());
            }
            double mean = 0;
            for (double v : t) mean += v / blocks;
            std::sort(t.begin(), t.end());
            const auto q = [&](double p) { return t[static_cast<std::size_t>(p * (blocks - 1))]; };
            const double limit = 0.2 * 64e6 / sr;
            std::printf("  %.0f Hz %-5s %-8s mean %.2f  p50 %.2f  p99 %.2f  p99.9 %.2f  max %.2f us of %.0f us\n", sr, noise ? "noise" : "chord", names[mode], mean, q(0.5), q(0.99), q(0.999), t.back(), 64e6 / sr);
            if (sr == 48000.0) check(q(0.999) <= limit, "CPU p99.9 of a 64-sample block", q(0.999));
        }
}

} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--bench") bench();
    else if (mode == "--windows") windowTable();
    else if (mode == "--di") { for (int i = 2; i < argc; ++i) diHold(argv[i]); }
    else {
        testTransparent();
        testOnsetAndDry();
        testBlocks();
        testHold();
        testPitch();
        testNotePair();
        testPeakPileUp();
        testStereo();
        testEmpty();
        testReleaseAndClicks();
        testRecapture();
        testBypassAndReset();
        testBadInput();
        check(gAllocs == 0, "allocations in process()", double(gAllocs));
    }
    std::printf("buzzrig_spectral_freeze_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
