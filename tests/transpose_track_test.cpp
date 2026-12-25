// transpose_track_test (v3 09-hq-track): which peak of the previous frame each HQ peak takes its synthesis phase from.
//   * counter glides, detuned unison, legato, a re-attack over a held note; 44.1 / 48 / 96 kHz, Ultra and Tight;
//   * the engine takes the closest previous peak, so two peaks can share one predecessor. Counted on resolvable
//     partials (>= 2.5 bins apart): the totals must not grow above the measured ones (10 doubles, 16 swaps).
// A one-to-one assignment removes the doubles but made the held-out DI worse, so it is not applied
// (iterations/09-hq-track.md and .patch).
// The journal is read between process() calls (never inside the callback) from the engine's own state: the
// predecessor of a peak is the previous peak whose phase reproduces the peak's synthesis phase. The engine is not
// changed for it. Options: --journal file.csv (every link), WAV files (DI: double links among the strong peaks).
// Exit code 0 = all PASS.
#include "transpose_m4.h"

#include "dsp/PolyPitchEngine.h"

#include <array>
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

struct Seen { // one peak of one frame
    float exactBin, omega, mag, synthPhase, prevOmegaShifted, analysisPhase;
    int bin, measBin, domChannel;
    int pred = -1;  // index in the previous frame, -1 = started anew
    int label = -1; // ground truth partial, -1 = none
};

} // namespace

// Read-only access to the private frame history: an explicit instantiation may name private members.
namespace probe {
// Copies the frame that processHop() has just committed (prevPeaks_ after the swap).
template <auto Peaks, auto Count, auto SpecRe, auto SpecIm> struct Reader {
    friend void readFrame(const PolyPitchEngine& e, std::vector<Seen>& out) {
        out.clear();
        const auto& v = e.*Peaks;
        for (int i = 0; i < e.*Count; ++i) {
            const auto& p = v[static_cast<size_t>(i)];
            Seen s{p.exactBin, p.omega, p.mag, p.synthPhase, p.prevOmegaShifted, p.analysisPhase,
                   p.bin, p.measBin, p.domChannel};
            out.push_back(s);
        }
    }
    friend float binPhaseNow(const PolyPitchEngine& e, int ch, int bin) {
        const auto c = static_cast<size_t>(ch), k = static_cast<size_t>(bin);
        return std::atan2((e.*SpecIm)[c][k], (e.*SpecRe)[c][k]);
    }
};
template struct Reader<&PolyPitchEngine::prevPeaks_, &PolyPitchEngine::numPrevPeaks_, &PolyPitchEngine::specRe_,
                       &PolyPitchEngine::specIm_>;
void readFrame(const PolyPitchEngine&, std::vector<Seen>&);
float binPhaseNow(const PolyPitchEngine&, int, int);
} // namespace probe

namespace {

int gFail = 0;
FILE* gJournal = nullptr;

void check(bool ok, const std::string& name, const std::string& detail) {
    std::printf("%s  %s  [%s]\n", ok ? "PASS" : "FAIL", name.c_str(), detail.c_str());
    gFail += ok ? 0 : 1;
}

using Signal = std::vector<float>;
using Freq = std::function<double(double)>;

struct Partial {
    Freq hz;                     // time in seconds
    std::function<double(double)> amp;
};

struct Stats {
    long frames = 0, links = 0;  // links: labelled peaks that took a predecessor
    long swapped = 0;            // ... of another partial
    long doubled = 0;            // two different partials on one predecessor
    long doubledAny = 0;         // two peaks above -30 dB of the frame maximum on one predecessor
    long started = 0;            // labelled peak started anew although its partial had a peak in the previous frame
    std::string events; // the first swaps and doubles: time and the true frequencies of the two partials
    void note(const char* what, double t, double a, double b, double binHz) {
        if (events.size() > 400) return;
        char s[128];
        std::snprintf(s, sizeof s, "\n        %s at %.3f s: %.1f and %.1f Hz, %.2f bins apart", what, t, a, b, std::abs(a - b) / binHz);
        events += s;
    }
    void add(const Stats& o) {
        events += o.events;
        frames += o.frames; links += o.links; swapped += o.swapped; doubled += o.doubled;
        doubledAny += o.doubledAny; started += o.started;
    }
    std::string text() const {
        return std::to_string(frames) + " frames, " + std::to_string(links) + " links, swapped "
               + std::to_string(swapped) + ", double " + std::to_string(doubled) + " (any strong " + std::to_string(doubledAny)
               + "), restarted " + std::to_string(started) + events;
    }
};

float wrap(float a) {
    constexpr float twoPi = 6.28318530717958647692f, pi = 3.14159265358979323846f;
    return a - twoPi * std::floor((a + pi) / twoPi);
}

// Fills pred of every peak of `cur`: the previous peak whose phase reproduces cur.synthPhase (-1: none does).
void link(const PolyPitchEngine& e, std::vector<Seen>& cur, const std::vector<Seen>& prev, int hop) {
    for (auto& c : cur) {
        float best = 2.0e-3f, bestDist = 1.0e9f;
        const float reach = std::max(1.75f, 0.008f * c.exactBin);
        for (size_t q = 0; q < prev.size(); ++q) {
            const Seen& p = prev[q];
            const float dist = std::abs(p.exactBin - c.exactBin);
            if (dist >= reach)
                continue;
            float phi = wrap(p.synthPhase + 0.5f * (p.prevOmegaShifted + c.prevOmegaShifted) * static_cast<float>(hop));
            if (c.measBin != p.measBin)
                phi = wrap(phi + c.analysisPhase - probe::binPhaseNow(e, c.domChannel, p.measBin));
            const float err = std::abs(wrap(phi - c.synthPhase));
            if (err < best || (err < 2.0e-3f && dist < bestDist)) {
                best = std::min(best, err);
                bestDist = dist;
                c.pred = static_cast<int>(q);
            }
        }
    }
}

struct Run {
    double sr;
    QualityMode mode;
    int st = -5;
};

// Feeds `x` hop by hop and calls `frame(t, previous, current)` after every hop.
template <class F>
void track(const Run& r, const Signal& x, F&& frame) {
    auto e = std::make_unique<PolyPitchEngine>();
    e->prepare(r.sr, 1, r.mode);
    polypitch::EngineParams p;
    p.semitones = static_cast<float>(r.st);
    p.formantPreserve = 0.35f;
    p.transientPreserve = 0.88f;
    p.mode = r.mode;
    e->setParams(p);
    e->reset();
    const int hop = (e->getLatencySamples() + 1) / 4;
    Signal y(static_cast<size_t>(hop));
    std::vector<Seen> prev, cur;
    for (size_t pos = 0; pos + static_cast<size_t>(hop) <= x.size(); pos += static_cast<size_t>(hop)) {
        const float* in[1] = {x.data() + pos};
        float* out[1] = {y.data()};
        e->process(in, out, 1, hop);
        probe::readFrame(*e, cur);
        link(*e, cur, prev, hop);
        frame(static_cast<double>(pos + static_cast<size_t>(hop)) / r.sr, prev, cur);
        prev.swap(cur);
    }
}

int fftSizeOf(const Run& r) { return (r.mode == QualityMode::Ultra ? 8192 : 4096) * (r.sr > 60000.0 ? 2 : 1); }

// Time from the newest sample back to the energy centre of the analysis window.
double windowDelay(const Run& r) {
    polypitch::AsymmetricWindow w;
    const int n = fftSizeOf(r);
    w.build(n, PolyPitchEngine::latencySamplesFor(r.sr, r.mode) + 1);
    double s0 = 0, s1 = 0;
    for (int i = 0; i < n; ++i) s0 += w.analysis[static_cast<size_t>(i)], s1 += static_cast<double>(n - i) * w.analysis[static_cast<size_t>(i)];
    return s1 / s0 / r.sr;
}

Stats measure(const char* name, const Run& r, double seconds, const std::vector<Partial>& partials) {
    Signal x(static_cast<size_t>(std::lround(seconds * r.sr)));
    std::vector<double> phase(partials.size(), 0.3);
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / r.sr;
        double v = 0;
        for (size_t k = 0; k < partials.size(); ++k) {
            v += partials[k].amp(t) * std::sin(phase[k]);
            phase[k] += 2 * kPi * partials[k].hz(t) / r.sr;
        }
        x[i] = static_cast<float>(v);
    }

    const double binHz = r.sr / fftSizeOf(r), delay = windowDelay(r);
    Stats st;
    track(r, x, [&](double t, const std::vector<Seen>& prev, std::vector<Seen>& cur) {
        if (t < 0.25)
            return;
        ++st.frames;
        const double at = t - delay;
        float top = 0;
        for (const auto& c : cur) top = std::max(top, c.mag);
        // Ground truth: the strongest peak within 1.5 bins of a partial that is at least 2.5 bins from every other one.
        for (size_t k = 0; k < partials.size(); ++k) {
            const double f = partials[k].hz(at);
            bool apart = partials[k].amp(at) > 0.005;
            for (size_t j = 0; j < partials.size() && apart; ++j)
                apart = j == k || partials[j].amp(at) <= 0.005 || std::abs(partials[j].hz(at) - f) >= 2.5 * binHz;
            if (!apart)
                continue;
            int best = -1;
            for (size_t i = 0; i < cur.size(); ++i)
                if (std::abs(cur[i].exactBin * binHz - f) < 1.5 * binHz && cur[i].mag > 0.03f * top
                    && (best < 0 || cur[i].mag > cur[static_cast<size_t>(best)].mag))
                    best = static_cast<int>(i);
            if (best >= 0)
                cur[static_cast<size_t>(best)].label = static_cast<int>(k);
        }
        for (size_t i = 0; i < cur.size(); ++i) {
            const Seen& c = cur[i];
            const Seen* p = c.pred >= 0 ? &prev[static_cast<size_t>(c.pred)] : nullptr;
            if (gJournal && c.mag > 0.03f * top)
                std::fprintf(gJournal, "%s,%.0f,%d,%d,%.5f,%.2f,%.1f,%d,%.2f,%d\n", name, r.sr, static_cast<int>(r.mode), r.st, t,
                             c.exactBin * binHz, 20 * std::log10(c.mag / top), c.label, p ? p->exactBin * binHz : 0.0,
                             p ? p->label : -1);
            for (size_t j = i + 1; j < cur.size() && c.pred >= 0; ++j) {
                if (cur[j].pred != c.pred)
                    continue;
                if (c.mag > 0.03f * top && cur[j].mag > 0.03f * top) ++st.doubledAny;
                if (c.label >= 0 && cur[j].label >= 0) {
                    ++st.doubled;
                    st.note("double", t, partials[static_cast<size_t>(c.label)].hz(at), partials[static_cast<size_t>(cur[j].label)].hz(at), binHz);
                }
            }
            if (c.label < 0)
                continue;
            if (p) {
                ++st.links;
                if (p->label >= 0 && p->label != c.label) {
                    ++st.swapped;
                    st.note("swap", t, partials[static_cast<size_t>(c.label)].hz(at), partials[static_cast<size_t>(p->label)].hz(at), binHz);
                }
            } else {
                for (const auto& q : prev)
                    if (q.label == c.label) { ++st.started; break; }
            }
        }
    });
    return st;
}

Freq constant(double f) { return [=](double) { return f; }; }
std::function<double(double)> level(double a) { return [=](double) { return a; }; }
// From a to b between t0 and t0 + len.
Freq glide(double a, double b, double t0, double len) {
    return [=](double t) { return a * std::pow(b / a, std::clamp((t - t0) / len, 0.0, 1.0)); };
}

struct Scene { const char* name; double seconds; std::vector<Partial> partials; };

std::vector<Scene> scenes() {
    std::vector<Scene> s;
    const struct { const char* name; double lo, hi, len; } crossings[] = {
        {"counter glide 82/123 slow", 82, 123, 2.0},   {"counter glide 110/165 fast", 110, 165, 0.25},
        {"counter glide 196/392 slow", 196, 392, 2.0}, {"counter glide 330/660 fast", 330, 660, 0.2},
        {"counter glide 880/1320", 880, 1320, 1.0},
    };
    for (const auto& c : crossings)
        for (const double a2 : {0.1, 0.03})
            s.push_back({c.name, 0.6 + c.len,
                         {{glide(c.lo, c.hi, 0.4, c.len), level(0.1)}, {glide(c.hi, c.lo, 0.4, c.len), level(a2)}}});
    for (const double f : {82.41, 220.0, 660.0})
        for (const double d : {1.5, 3.0, 6.0, 12.0, 18.0, 24.0, 36.0})
            for (const double a2 : {0.1, 0.03})
                s.push_back({"detuned unison", 2.0, {{constant(f), level(0.1)}, {constant(f + d), level(a2)}}});
    // Legato: the melody changes pitch without a new attack over a held note.
    for (const double held : {82.41, 196.0}) {
        const double base = held * 2.3;
        s.push_back({"legato over held note", 2.4,
                     {{constant(held), level(0.08)}, {[=](double t) {
                           const double steps[] = {0, 2, 3, -2, 5, 1, -1, 7};
                           return base * std::pow(2.0, steps[static_cast<int>(t / 0.3) % 8] / 12.0);
                       }, level(0.1)}}});
    }
    // Re-attack of a second note (8 per second) while the first one is held.
    for (const double f : {98.0, 123.47, 146.83, 329.63})
        s.push_back({"re-attack over held note", 2.0, {{constant(82.41), level(0.1)}, {constant(f), [](double t) {
                          const double since = std::fmod(t, 0.125);
                          return 0.2 * std::exp(-since / 0.04) * std::min(1.0, since / 0.002);
                      }}}});
    // High partials of two strings: the match radius there (0.8 % of the frequency) spans several bins.
    for (const double f : {1500.0, 3000.0, 5000.0})
        for (const double bins : {3.0, 4.0, 6.0}) {
            const double d = bins * 48000.0 / 8192.0;
            s.push_back({"high pair", 2.0, {{constant(f), level(0.1)}, {constant(f + d), level(0.05)}}});
            s.push_back({"high pair bend", 2.0, {{constant(f), level(0.05)}, {glide(f + d, (f + d) * 1.122, 0.5, 0.3), level(0.1)}}});
        }
    // Two harmonic notes gliding against each other.
    {
        std::vector<Partial> p;
        for (int h = 1; h <= 6; ++h) {
            const Freq a = glide(110, 147, 0.5, 1.0), b = glide(196, 147, 0.5, 1.0);
            p.push_back({[=](double t) { return h * a(t); }, level(0.1 / h)});
            p.push_back({[=](double t) { return h * b(t); }, level(0.07 / h)});
        }
        s.push_back({"harmonic counter glide", 2.0, p});
    }
    return s;
}

void synthetic() {
    const auto list = scenes();
    long swapped = 0, doubled = 0;
    for (const QualityMode mode : {QualityMode::Ultra, QualityMode::Tight})
        for (const double sr : {44100.0, 48000.0, 96000.0}) {
            std::vector<std::pair<std::string, Stats>> groups;
            for (const int st : {7, -5})
                for (const auto& sc : list) {
                    const Stats one = measure(sc.name, {sr, mode, st}, sc.seconds, sc.partials);
                    std::string key = sc.name;
                    key = key.substr(0, key.find(' ', key.find(' ') + 1)); // the first two words
                    auto it = groups.begin();
                    while (it != groups.end() && it->first != key) ++it;
                    if (it == groups.end()) groups.push_back({key, one});
                    else it->second.add(one);
                }
            for (const auto& [key, s] : groups) {
                const std::string name = std::string(mode == QualityMode::Ultra ? "Ultra " : "Tight ")
                                         + std::to_string(static_cast<int>(sr)) + " " + key;
                check(s.links > 0, name, s.text());
                swapped += s.swapped;
                doubled += s.doubled;
            }
        }
    // st +7 and -5 count the same input events twice.
    check(doubled <= 10, "one predecessor for two resolvable partials, all cases", std::to_string(doubled));
    check(swapped <= 16, "swapped partials, all cases", std::to_string(swapped));
}

// DI has no ground truth: only two strong peaks on one predecessor are counted (report, not a check).
void di(const char* path) {
    FILE* f = std::fopen(path, "rb");
    unsigned char h[12];
    if (!f || std::fread(h, 1, 12, f) != 12) { check(false, path, "cannot read"); if (f) std::fclose(f); return; }
    Signal x;
    int channels = 0;
    unsigned char c[8];
    while (std::fread(c, 1, 8, f) == 8) {
        unsigned len;
        std::memcpy(&len, c + 4, 4);
        std::vector<unsigned char> d(len + (len & 1));
        if (std::fread(d.data(), 1, d.size(), f) < len) break;
        if (std::memcmp(c, "fmt ", 4) == 0) channels = d[2];
        if (std::memcmp(c, "data", 4) == 0 && channels > 0)
            for (size_t i = 0; i + 4 <= len; i += 4u * static_cast<unsigned>(channels)) {
                float v;
                std::memcpy(&v, d.data() + i, 4); // 32-bit float, first channel
                x.push_back(v);
            }
    }
    std::fclose(f);
    for (const int st : {7, -5}) {
        long frames = 0, links = 0, doubled = 0;
        double minGap = 1e9;
        track({48000.0, QualityMode::Ultra, st}, x, [&](double, const std::vector<Seen>&, const std::vector<Seen>& cur) {
            ++frames;
            float top = 0;
            for (const auto& p : cur) top = std::max(top, p.mag);
            for (size_t i = 0; i < cur.size(); ++i) {
                if (cur[i].pred < 0 || !(cur[i].mag > 0.03f * top) || top < 1.0f)
                    continue;
                ++links;
                for (size_t j = i + 1; j < cur.size(); ++j)
                    if (cur[j].pred == cur[i].pred && cur[j].mag > 0.03f * top) {
                        ++doubled;
                        minGap = std::min(minGap, static_cast<double>(cur[j].exactBin - cur[i].exactBin));
                    }
            }
        });
        std::printf("DI    %s %+d st: %ld frames, %ld links, double %ld, closest such pair %.2f bins\n", path, st, frames,
                    links, doubled, doubled ? minGap : 0.0);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::vector<const char*> wavs;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--journal") == 0 && i + 1 < argc) {
            gJournal = std::fopen(argv[++i], "w");
            if (gJournal) std::fprintf(gJournal, "case,sr,mode,shift_st,t_s,peak_hz,peak_db,partial,pred_hz,pred_partial\n");
        } else {
            wavs.push_back(argv[i]);
        }
    }
    synthetic();
    for (const char* w : wavs) di(w);
    if (gJournal) std::fclose(gJournal);
    std::printf("\n%d failure(s)\n", gFail);
    return gFail == 0 ? 0 : 1;
}
