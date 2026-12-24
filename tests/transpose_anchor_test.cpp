// transpose_anchor_test (v3 09-hq-phase): HQ frequency estimate when the FFT peak changes its bin.
//   * the two grids of 09-audit: the upper target line is >= -3 dB in all 60 pairs;
//   * 82 + 103 Hz, four starting phases: both lines within 3 cents (48 and 96 kHz);
//   * single notes within 1 cent at 44.1 / 48 / 96 kHz;
//   * bends and vibrato follow the input, nothing sticks to the old bin;
//   * the dominant channel may change; two instances do not share state; reset() forgets it; same PDC.
// Exit code 0 = all PASS. Measurement: tests/transpose_m4.h.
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

int gFail = 0;
void check(bool ok, const std::string& name, const std::string& detail) {
    std::printf("%s  %s  [%s]\n", ok ? "PASS" : "FAIL", name.c_str(), detail.c_str());
    gFail += ok ? 0 : 1;
}
std::string num(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", v);
    return b;
}

using Signal = std::vector<float>;
using Stereo = std::array<Signal, 2>;

// HQ as TransposeModule sets it up.
std::unique_ptr<PolyPitchEngine> engine(double sr, int semitones) {
    auto e = std::make_unique<PolyPitchEngine>();
    e->prepare(sr, 2, QualityMode::Ultra);
    polypitch::EngineParams p;
    p.semitones = static_cast<float>(semitones);
    p.formantPreserve = 0.35f;
    p.transientPreserve = 0.88f;
    p.mode = QualityMode::Ultra;
    e->setParams(p);
    e->reset();
    return e;
}

void block(PolyPitchEngine& e, const Stereo& in, Stereo& out, int pos) {
    const int len = std::min(512, static_cast<int>(in[0].size()) - pos);
    const float* i[2] = {in[0].data() + pos, in[1].data() + pos};
    float* o[2] = {out[0].data() + pos, out[1].data() + pos};
    e.process(i, o, 2, len);
}

Stereo render(PolyPitchEngine& e, const Stereo& in) {
    Stereo out{Signal(in[0].size()), Signal(in[0].size())};
    for (int pos = 0; pos < static_cast<int>(in[0].size()); pos += 512)
        block(e, in, out, pos);
    return out;
}

Signal make(double sr, double sec, const std::function<double(double)>& f) {
    Signal x(static_cast<size_t>(std::lround(sec * sr)));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(f(static_cast<double>(i) / sr));
    return x;
}

Signal tones(double sr, double f1, double f2, double phi, double sec = 3.0) {
    return make(sr, sec, [=](double t) {
        return 0.1 * std::sin(2 * kPi * f1 * t) + (f2 > 0 ? 0.1 * std::sin(2 * kPi * f2 * t + phi) : 0.0);
    });
}

// Lines of the output over [from, from + len) seconds against the shifted input frequencies.
m4::Report measure(const Signal& y, double sr, int st, const std::vector<double>& inputHz, double from = 1.0,
                   double len = 2.0) {
    const double r = std::pow(2.0, st / 12.0);
    std::vector<m4::Target> t;
    for (double f : inputHz) t.push_back({f * r, 0.1});
    const m4::Spectrum s(y.data() + std::lround(from * sr), static_cast<int>(std::lround(len * sr)), sr);
    return m4::measure(s, len, t, 0.1);
}

double worstCents(const m4::Report& r) {
    double w = 0;
    for (const auto& l : r.lines) w = std::max(w, l.lost ? 1200.0 : std::abs(l.errCents));
    return w;
}

void grids() {
    struct Grid { const char* name; double sr, f1, phi; int st; };
    for (const Grid g : {Grid{"grid 82 + 96..125 Hz, 48 k, +7", 48000.0, 82.0, 0.3, 7},
                         Grid{"grid 79 + 96..125 Hz, 44.1 k, -5", 44100.0, 79.0, 1.5, -5}}) {
        double low = 0;
        int bad = 0;
        for (int f2 = 96; f2 <= 125; ++f2) {
            auto e = engine(g.sr, g.st);
            const Signal x = tones(g.sr, g.f1, f2, g.phi);
            const auto r = measure(render(*e, {x, x})[0], g.sr, g.st, {g.f1, static_cast<double>(f2)});
            low = std::min(low, r.lines[1].targetDb);
            bad += r.lines[1].targetDb < -3.0 ? 1 : 0;
        }
        check(bad == 0, g.name, "upper line < -3 dB: " + std::to_string(bad) + "/30, worst " + num(low) + " dB");
    }
}

void phases() {
    for (const double sr : {48000.0, 96000.0})
        for (const int st : {7, -5}) {
            double worst = 0;
            for (int k = 0; k < 4; ++k) {
                auto e = engine(sr, st);
                const Signal x = tones(sr, 82.0, 103.0, k * kPi / 2);
                worst = std::max(worst, worstCents(measure(render(*e, {x, x})[0], sr, st, {82.0, 103.0})));
            }
            check(worst <= 3.0, "82 + 103 Hz, 4 phases, " + num(sr / 1000) + " k, " + std::to_string(st) + " st",
                  "worst " + num(worst) + " ct");
        }
}

void singleNotes() {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        double worst = 0, at = 0;
        for (const int st : {7, -5})
            for (double f = 61.74; f < 700.0; f *= std::pow(2.0, 1.0 / 12.0)) {
                auto e = engine(sr, st);
                const Signal x = tones(sr, f, 0, 0);
                const double c = worstCents(measure(render(*e, {x, x})[0], sr, st, {f}));
                if (c > worst) worst = c, at = f;
            }
        check(worst <= 1.0, "single note, " + num(sr / 1000) + " k", "worst " + num(worst) + " ct at " + num(at) + " Hz");
    }
}

// Pitch of the output in 0.1 s frames against the input track, delayed by the latency.
void bends() {
    struct Case { const char* name; double f; std::function<double(double)> cents; bool settles; double limit; };
    const auto up = [](double t) { return 200.0 * std::clamp(t - 1.5, 0.0, 1.0); };
    const Case cases[] = {
        {"bend up 82", 82.41, up, true, 30.0},
        {"bend down 110", 110.0, [=](double t) { return 200.0 - up(t); }, true, 30.0},
        {"vibrato 110", 110.0, [](double t) { return 30.0 * std::sin(2 * kPi * 5.0 * t); }, false, 30.0},
    };
    for (const double sr : {48000.0, 96000.0})
        for (const int st : {7, -5})
            for (const auto& c : cases) {
                double phase = 0;
                const Signal x = make(sr, 4.0, [&](double t) {
                    const double v = 0.1 * std::sin(phase);
                    phase += 2 * kPi * c.f * std::pow(2.0, c.cents(t) / 1200.0) / sr;
                    return v;
                });
                auto e = engine(sr, st);
                const int lat = e->getLatencySamples();
                const Signal y = render(*e, {x, x})[0];
                // Ideal output: the input phase times the ratio, through the same analysis window.
                const double r = std::pow(2.0, st / 12.0);
                double p = 0;
                Signal ideal(x.size(), 0.0f);
                for (size_t i = static_cast<size_t>(lat); i < ideal.size(); ++i) {
                    ideal[i] = static_cast<float>(0.1 * std::sin(r * p));
                    p += 2 * kPi * c.f * std::pow(2.0, c.cents((i - lat) / sr) / 1200.0) / sr;
                }
                const int len = static_cast<int>(0.1 * sr);
                auto top = [&](const Signal& s, int from) {
                    const m4::Spectrum sp(s.data() + from, len, sr);
                    m4::Peak best;
                    for (const auto& pk : sp.peaks())
                        if (pk.amp > best.amp) best = pk;
                    return best.hz;
                };
                double worst = 0;
                for (int from = static_cast<int>(sr); from + len <= static_cast<int>(3.9 * sr); from += len / 2)
                    worst = std::max(worst, std::abs(m4::cents(top(y, from), top(ideal, from))));
                const std::string tag = std::string(c.name) + ", " + num(sr / 1000) + " k, " + std::to_string(st) + " st";
                check(worst <= c.limit, tag + ": follows", "worst frame " + num(worst) + " ct");
                if (c.settles) { // one second after the bend ends: nothing left of the held bin
                    const double f = c.f * std::pow(2.0, c.cents(3.0) / 1200.0);
                    const double end = worstCents(measure(y, sr, st, {f}, 3.0, 1.0));
                    check(end <= 1.0, tag + ": settles", num(end) + " ct");
                }
            }
}

// 82 + 103 Hz while the louder channel changes from left to right.
void dominantChannel() {
    const double sr = 48000.0;
    auto e = engine(sr, 7);
    Stereo x;
    for (int ch = 0; ch < 2; ++ch)
        x[static_cast<size_t>(ch)] = make(sr, 5.0, [=](double t) {
            const double right = std::clamp(t - 2.0, 0.0, 1.0);
            const double g = ch == 0 ? 1.0 - 0.6 * right : 0.4 + 0.6 * right;
            return g * 0.1 * (std::sin(2 * kPi * 82.0 * t) + std::sin(2 * kPi * 103.0 * t + 0.3 + 0.4 * ch));
        });
    const Stereo y = render(*e, x);
    const double before = worstCents(measure(y[0], sr, 7, {82.0, 103.0}, 1.0, 1.0));
    const double after = worstCents(measure(y[1], sr, 7, {82.0, 103.0}, 3.5, 1.5));
    check(before <= 3.0 && after <= 3.0, "dominant channel L -> R", "before " + num(before) + " ct, after " + num(after) + " ct");
}

bool same(const Stereo& a, const Stereo& b) {
    for (size_t ch = 0; ch < 2; ++ch)
        if (a[ch].size() != b[ch].size() || std::memcmp(a[ch].data(), b[ch].data(), a[ch].size() * sizeof(float)) != 0)
            return false;
    return true;
}

void state() {
    const double sr = 48000.0;
    const Signal a = tones(sr, 82.0, 103.0, 0.3), b = tones(sr, 79.0, 120.0, 1.5);
    const Stereo inA{a, a}, inB{b, b};
    auto soloA = engine(sr, 7), soloB = engine(sr, 7);
    const Stereo refA = render(*soloA, inA), refB = render(*soloB, inB);

    auto eA = engine(sr, 7), eB = engine(sr, 7);
    Stereo outA{Signal(a.size()), Signal(a.size())}, outB = outA;
    for (int pos = 0; pos < static_cast<int>(a.size()); pos += 512) {
        block(*eA, inA, outA, pos);
        block(*eB, inB, outB, pos);
    }
    check(same(refA, outA) && same(refB, outB), "two instances, interleaved blocks", "bit comparison with solo runs");

    eA->reset();
    check(same(refB, render(*eA, inB)), "reset() drops the held bins", "bit comparison with a fresh instance");

    check(engine(44100.0, 7)->getLatencySamples() == 1023 && soloA->getLatencySamples() == 1023
              && engine(96000.0, 7)->getLatencySamples() == 2047,
          "latency unchanged", "1023 / 1023 / 2047");
}

} // namespace

int main() {
    grids();
    phases();
    singleNotes();
    bends();
    dominantChannel();
    state();
    std::printf("\n%d failure(s)\n", gFail);
    return gFail == 0 ? 0 : 1;
}
