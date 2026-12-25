// transpose_low_pair_test (v3 09-hq-low): two close low partials in HQ (5 .. 15 Hz apart) and single notes.
// Metric: share of 1 s output frames (hop 0.25 s, 1 .. 7 s) in which BOTH lines are within +-3 cents of the
// shifted frequencies and not below -3 dB of their input level. Measurement: tests/transpose_m4.h.
// FAIL: the analyzer does not read the ideal signal as 100 %; 82 + 89 Hz at equal level below 95 % (baseline 0 %);
// a single note (steady, vibrato, tremolo, decaying) engages the two-partial model; a steady single note is off by
// more than 1 cent or grows a second line; entering or leaving the model makes a step; two instances or reset()
// disagree. Everything else is a report.
//   ./transpose_low_pair_test            summary
//   ./transpose_low_pair_test --cases    every case
#include "transpose_m4.h"

#include "dsp/PolyPitchEngine.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using m4::kPi;
using polypitch::PolyPitchEngine;
using polypitch::QualityMode;

namespace {

using Signal = std::vector<float>;
bool gCases = false;
bool gIdeal = false;       // analyzer check: the ideal shifted signal instead of the engine
uint64_t gPairHops = 0;    // hops of the last render() in which the two-partial model was active
int gFail = 0;

void check(bool ok, const std::string& name, const std::string& detail) {
    std::printf("%s  %s  [%s]\n", ok ? "PASS" : "FAIL", name.c_str(), detail.c_str());
    gFail += ok ? 0 : 1;
}

// HQ as TransposeModule sets it up.
std::unique_ptr<PolyPitchEngine> engine(double sr, int st, int channels = 1) {
    auto e = std::make_unique<PolyPitchEngine>();
    e->prepare(sr, channels, QualityMode::Ultra);
    polypitch::EngineParams p;
    p.semitones = static_cast<float>(st);
    p.formantPreserve = 0.35f;
    p.transientPreserve = 0.88f;
    p.mode = QualityMode::Ultra;
    e->setParams(p);
    e->reset();
    return e;
}

void block(PolyPitchEngine& e, const Signal& x, Signal& y, size_t pos) {
    const float* i = x.data() + pos;
    float* o = y.data() + pos;
    e.process(&i, &o, 1, static_cast<int>(std::min<size_t>(512, x.size() - pos)));
}

Signal render(PolyPitchEngine& e, const Signal& x) {
    Signal y(x.size());
    for (size_t pos = 0; pos < x.size(); pos += 512)
        block(e, x, y, pos);
    return y;
}

Signal render(const Signal& x, double sr, int st) {
    const auto e = engine(sr, st);
    const uint64_t before = e->getLowPairHopCount();
    Signal y = render(*e, x);
    gPairHops = e->getLowPairHopCount() - before;
    return y;
}

Signal make(double sr, double sec, const std::function<double(double)>& f) {
    Signal x(static_cast<size_t>(std::lround(sec * sr)));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(f(static_cast<double>(i) / sr));
    return x;
}

struct Score {
    int good = 0, goodFreq = 0, frames = 0;
    double errSum = 0, spurMax = -240;
    void add(const Score& o) {
        good += o.good;
        goodFreq += o.goodFreq;
        frames += o.frames;
        errSum += o.errSum;
        spurMax = std::max(spurMax, o.spurMax);
    }
};

Score frames(const Signal& y, double sr, const std::vector<m4::Target>& t) {
    Score s;
    const int len = static_cast<int>(sr);
    for (double from = 1.0; from + 1.0 <= static_cast<double>(y.size()) / sr + 1e-9; from += 0.25) {
        const m4::Spectrum sp(y.data() + std::lround(from * sr), len, sr);
        const auto r = m4::measure(sp, 1.0, t, t[0].refAmp);
        bool freq = true, level = true;
        double err = 0;
        for (const auto& l : r.lines) {
            const double c = l.lost ? 100.0 : std::min(100.0, std::abs(l.errCents));
            freq = freq && c <= 3.0;
            level = level && !l.lost && l.peakDb >= -3.0;
            err += c / static_cast<double>(r.lines.size());
        }
        s.good += freq && level ? 1 : 0;
        s.goodFreq += freq ? 1 : 0;
        s.errSum += err;
        s.spurMax = std::max(s.spurMax, r.spurDb);
        ++s.frames;
    }
    return s;
}

void row(const std::string& name, const Score& s) {
    std::printf("%-34s both ok %3d/%3d (%5.1f %%)  freq only %5.1f %%  mean err %6.2f ct  spur max %6.1f dB\n",
                name.c_str(), s.good, s.frames, 100.0 * s.good / s.frames, 100.0 * s.goodFreq / s.frames,
                s.errSum / s.frames, s.spurMax);
}

// Two partials (harmonics > 1: two harmonic notes, amplitude 0.1 / h); ratioDb is the level of the upper one.
Score pairCase(double sr, int st, double f1, double f2, double phi, double ratioDb, int harmonics) {
    const double a2 = 0.1 * std::pow(10.0, ratioDb / 20.0);
    const Signal x = make(sr, 7.0, [&](double t) {
        double v = 0;
        for (int h = 1; h <= harmonics; ++h)
            v += (0.1 * std::sin(2 * kPi * h * f1 * t) + a2 * std::sin(2 * kPi * h * f2 * t + h * phi)) / h;
        return v;
    });
    const double r = std::pow(2.0, st / 12.0);
    Signal y;
    if (gIdeal)
        y = make(sr, 7.0, [&](double t) {
            double v = 0;
            for (int h = 1; h <= harmonics; ++h)
                v += (0.1 * std::sin(2 * kPi * h * r * f1 * t) + a2 * std::sin(2 * kPi * h * r * f2 * t + h * phi)) / h;
            return v;
        });
    else
        y = render(x, sr, st);
    const Score s = frames(y, sr, {{f1 * r, 0.1}, {f2 * r, a2}});
    if (gCases)
        row("  " + std::to_string(static_cast<int>(sr)) + " st " + std::to_string(st) + " " + std::to_string((int) f1) + "+"
                + std::to_string((int) f2) + " phi " + std::to_string(phi).substr(0, 4) + " " + std::to_string((int) ratioDb)
                + " dB h" + std::to_string(harmonics),
            s);
    return s;
}

void pairs() {
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const int st : {7, -5}) {
            Score s;
            for (int k = 0; k < 4; ++k)
                s.add(pairCase(sr, st, 82, 89, k * kPi / 2, 0, 1));
            const std::string tag = "82+89 equal, " + std::to_string((int) sr) + ", " + std::to_string(st) + " st";
            row(tag, s);
            if (!gIdeal)
                check(s.good >= 0.95 * s.frames, tag + ": both lines", std::to_string(s.good) + "/" + std::to_string(s.frames));
        }
    for (const double ratio : {0.0, -6.0, -12.0})
        for (const double d : {5.0, 7.0, 10.0, 12.0, 15.0}) {
            Score s;
            for (const int st : {7, -5})
                for (int k = 0; k < 4; ++k)
                    s.add(pairCase(48000, st, 82, 82 + d, k * kPi / 2, ratio, 1));
            row("48 k, 82+" + std::to_string((int) (82 + d)) + ", " + std::to_string((int) ratio) + " dB", s);
        }
    for (const int harmonics : {4}) {
        Score s;
        for (const int st : {7, -5})
            for (int k = 0; k < 4; ++k)
                s.add(pairCase(48000, st, 82, 89, k * kPi / 2, 0, harmonics));
        row("48 k, harmonic notes 82+89", s); // fundamentals only are scored
    }
}

// Single notes must never engage the model, so their output is that of the engine without it.
void singles() {
    struct Kind { const char* name; double cents, tremolo, decaySec; };
    const Kind kinds[] = {{"steady", 0, 0, 0}, {"vibrato 30 ct 5 Hz", 30, 0, 0}, {"vibrato 15 ct 7 Hz", 15, 0, 0},
                          {"tremolo 50 % 7 Hz", 0, 0.5, 0}, {"tremolo 100 % 5 Hz", 0, 1.0, 0}, {"decay 1.5 s", 0, 0, 1.5}};
    for (const auto& kind : kinds) {
        uint64_t engaged = 0;
        double worst = 0, side = -240;
        for (const double sr : {44100.0, 48000.0, 96000.0})
            for (const int st : {7, -5})
                for (const double f : {55.0, 82.0, 89.0, 110.0, 147.0}) {
                    double phase = 0;
                    const Signal x = make(sr, 4.0, [&](double t) {
                        const double depth = 0.5 * kind.tremolo * (1.0 - std::cos(2 * kPi * (kind.tremolo >= 1 ? 5.0 : 7.0) * t));
                        const double env = (1.0 - depth) * (kind.decaySec > 0 ? std::exp(-t / kind.decaySec) : 1.0);
                        const double v = 0.1 * env * std::sin(phase);
                        const double rate = kind.cents == 15 ? 7.0 : 5.0;
                        phase += 2 * kPi * f * std::pow(2.0, kind.cents * std::sin(2 * kPi * rate * t) / 1200.0) / sr;
                        return v;
                    });
                    const Signal y = render(x, sr, st);
                    engaged += gPairHops;
                    if (std::strcmp(kind.name, "steady") != 0)
                        continue;
                    const m4::Spectrum sp(y.data() + std::lround(sr), static_cast<int>(2 * sr), sr);
                    const auto r = m4::measure(sp, 2.0, {{f * std::pow(2.0, st / 12.0), 0.1}}, 0.1);
                    worst = std::max(worst, r.lines[0].lost ? 1200.0 : std::abs(r.lines[0].errCents));
                    side = std::max(side, r.spurDb);
                }
        check(engaged == 0, std::string("single ") + kind.name + ": model not engaged", std::to_string(engaged) + " hops");
        if (std::strcmp(kind.name, "steady") == 0)
            check(worst <= 1.0 && side <= -30.0, "single steady: pitch and no second line",
                  std::to_string(worst) + " ct, side " + std::to_string(side) + " dB");
    }
}

// Less ideal pairs: a report of how long the model holds.
void robustness() {
    struct Case { const char* name; double noiseDb, decaySec, driftCents; };
    for (const Case c : {Case{"noise -60 dB", -60, 0, 0}, Case{"noise -40 dB", -40, 0, 0}, Case{"noise -30 dB", -30, 0, 0},
                         Case{"decay 2 s", -200, 2.0, 0}, Case{"decay 0.7 s", -200, 0.7, 0},
                         Case{"drift 5 ct", -200, 0, 5}, Case{"drift 15 ct", -200, 0, 15}}) {
        const double sr = 48000.0, r = std::pow(2.0, 7 / 12.0);
        unsigned seed = 1;
        double p1 = 0, p2 = 1.0;
        const Signal x = make(sr, 7.0, [&](double t) {
            seed = seed * 1664525u + 1013904223u;
            const double noise = 0.1 * std::pow(10.0, c.noiseDb / 20.0) * ((seed >> 16) / 32768.0 - 1.0);
            const double env = c.decaySec > 0 ? std::exp(-t / c.decaySec) : 1.0;
            const double v = 0.1 * env * (std::sin(p1) + std::sin(p2)) + noise;
            const double drift = std::pow(2.0, c.driftCents * std::sin(2 * kPi * 0.4 * t) / 1200.0);
            p1 += 2 * kPi * 82.0 * drift / sr;
            p2 += 2 * kPi * 89.0 / sr;
            return v;
        });
        const Signal y = render(x, sr, 7);
        const double share = static_cast<double>(gPairHops) / static_cast<double>(x.size() / 256);
        std::string line = "model active " + std::to_string(static_cast<int>(100 * share + 0.5)) + " % of hops";
        if (c.decaySec == 0 && c.driftCents == 0) {
            const Score s = frames(y, sr, {{82 * r, 0.1}, {89 * r, 0.1}});
            line += ", both ok " + std::to_string(s.good) + "/" + std::to_string(s.frames);
        }
        std::printf("      pair 82+89, %-14s %s\n", c.name, line.c_str());
    }
}

// The model engages, drops out (one partial stops, or a louder attack arrives) and engages again: the output must
// not step more than the ideal two sines of this level can.
void transitions() {
    const double sr = 48000.0;
    for (const int st : {7, -5}) {
        const Signal x = make(sr, 6.0, [&](double t) {
            // 20 ms ramps, so that the input itself has no step.
            const auto ramp = [t](double at) { return std::clamp((t - at) / 0.02, 0.0, 1.0); };
            const double second = 1.0 - ramp(2.0) + ramp(3.0);
            const double hit = 0.2 * (ramp(4.0) - ramp(4.3)) * std::sin(2 * kPi * 330.0 * t);
            return 0.1 * (std::sin(2 * kPi * 82.0 * t) + second * std::sin(2 * kPi * 89.0 * t + 1.0)) + hit;
        });
        const Signal y = render(x, sr, st);
        const uint64_t hops = gPairHops;
        double step = 0;
        for (size_t i = static_cast<size_t>(sr); i < static_cast<size_t>(1.99 * sr); ++i)
            step = std::max(step, std::abs(static_cast<double>(y[i + 1] - y[i])));
        double other = 0, at = 0;
        for (size_t i = static_cast<size_t>(0.1 * sr); i + 1 < static_cast<size_t>(3.99 * sr); ++i)
            if (std::abs(static_cast<double>(y[i + 1] - y[i])) > other) {
                other = std::abs(static_cast<double>(y[i + 1] - y[i]));
                at = static_cast<double>(i) / sr;
            }
        check(hops > 0 && other <= 1.5 * step, "model in and out, " + std::to_string(st) + " st: no step",
              "largest " + std::to_string(other) + " at " + std::to_string(at) + " s, steady " + std::to_string(step));
    }
}

void state() {
    const double sr = 48000.0;
    const Signal a = make(sr, 3.0, [](double t) { return 0.1 * (std::sin(2 * kPi * 82 * t) + std::sin(2 * kPi * 89 * t)); });
    const Signal b = make(sr, 3.0, [](double t) { return 0.1 * (std::sin(2 * kPi * 98 * t) + std::sin(2 * kPi * 106 * t)); });
    const Signal refA = render(a, sr, 7), refB = render(b, sr, 7);
    const auto eA = engine(sr, 7), eB = engine(sr, 7);
    Signal outA(a.size()), outB(b.size());
    for (size_t pos = 0; pos < a.size(); pos += 512) {
        block(*eA, a, outA, pos);
        block(*eB, b, outB, pos);
    }
    check(refA == outA && refB == outB, "two instances, interleaved blocks", "bit comparison with solo runs");
    // Stereo with identical channels: the dual-mono shortcut against both channels computed, pair active.
    Signal out[2][2];
    uint64_t pairHops = 0;
    for (int shortcut = 0; shortcut < 2; ++shortcut) {
        const auto e = engine(sr, 7, 2);
        e->setDualMonoShortcut(shortcut != 0);
        for (auto& ch : out[shortcut]) ch.resize(a.size());
        for (size_t pos = 0; pos < a.size(); pos += 512) {
            const float* i[2] = {a.data() + pos, a.data() + pos};
            float* o[2] = {out[shortcut][0].data() + pos, out[shortcut][1].data() + pos};
            e->process(i, o, 2, static_cast<int>(std::min<size_t>(512, a.size() - pos)));
        }
        pairHops = e->getLowPairHopCount();
    }
    check(pairHops > 0 && out[0][0] == out[1][0] && out[0][1] == out[1][1] && out[0][0] == out[0][1],
          "dual mono with a pair", "bit comparison, shortcut on / off");

    eA->reset();
    check(render(*eA, b) == refB, "reset() drops the pairs", "bit comparison with a fresh instance");
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--cases") == 0) gCases = true;
    gIdeal = true;
    check(pairCase(44100, -5, 82, 87, 0, -12, 1).good == 21, "analyzer reads the ideal signal", "82+87, -12 dB, -5 st");
    gIdeal = false;
    pairs();
    singles();
    robustness();
    transitions();
    state();
    std::printf("\n%d failure(s)\n", gFail);
    return gFail == 0 ? 0 : 1;
}
