// transpose_m4_test — M4 test bench for Transpose (v3 card 09-m4-grid), report: iterations/09-m4-grid.md.
//
// Without options: checks the analyzer (these checks decide PASS/FAIL) and prints the current numbers of Live and HQ
// for the fixed inputs (a report only: better DSP must not break the test). A DI WAV as argument runs the DI suite.
//
//   transpose_m4_test [DI.wav ...] [--suite a,b,fifth,phase,bend,weak,di] [--engine hq,live] [--shift 7,-5]
//                     [--sr 44100,48000,96000] [--formant 0.65] [--csv out.csv]
//
// Any of --suite/--engine/--shift/--sr/--formant switches to "matrix" mode: suites x engines x shifts x rates.
#include "transpose_m4.h"

#include "buzzrig/dsp/TransposeModule.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using m4::kPi;

namespace {

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s  [%s]\n", ok ? "PASS" : "FAIL", name.c_str(), detail.c_str());
}

std::string num(double v, int digits = 2) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", digits, v);
    return b;
}

// ---------------------------------------------------------------- engines ----------------------------------------
struct Engine {
    bool hq = true;
    double formant = -1.0;   // < 0: TransposeModule as shipped. Otherwise HQ core alone with this Formant.
    const char* name() const { return hq ? "hq" : "live"; }
};

// Mono, from reset. Returns output of the same length (delayed by *latency samples).
std::vector<float> run(const Engine& e, double sr, int semitones, std::vector<float> x, int* latency) {
    constexpr int kBlock = 512;
    float* io[2] = {x.data(), x.data()};
    const int n = static_cast<int>(x.size());
    if (e.formant < 0.0) {
        static std::map<double, std::unique_ptr<buzzrig::TransposeModule>> modules;
        auto& m = modules[sr];
        if (!m) {
            m = std::make_unique<buzzrig::TransposeModule>();
            m->prepare(sr, kBlock);
        }
        m->reset();
        buzzrig::TransposeModule::Values v;
        v.semitones = static_cast<float>(semitones);
        v.hq = e.hq;
        if (latency != nullptr) *latency = m->latencySamples(e.hq);
        m->process(io, 1, n, v);
    } else {
        polypitch::PolyPitchEngine engine;
        engine.prepare(sr, 2, polypitch::QualityMode::Ultra);
        polypitch::EngineParams p;
        p.semitones = static_cast<float>(semitones);
        p.formantPreserve = static_cast<float>(e.formant);
        p.transientPreserve = buzzrig::TransposeModule::kTransientPreserveHq;
        p.mode = polypitch::QualityMode::Ultra;
        engine.setParams(p);
        engine.reset();
        if (latency != nullptr) *latency = engine.getLatencySamples();
        std::vector<float> y(x.size());
        for (int pos = 0; pos < n; pos += kBlock) {
            const float* in[1] = {x.data() + pos};
            float* out[1] = {y.data() + pos};
            engine.process(in, out, 1, std::min(kBlock, n - pos));
        }
        return y;
    }
    return x;
}

// ---------------------------------------------------------------- CSV and summary --------------------------------
struct Stat {
    int lines = 0, lost = 0, err3 = 0, low3 = 0;
    std::vector<double> err, target, spur;
};

struct Output {
    std::ofstream csv;
    std::map<std::string, Stat> stats;
    std::vector<std::string> order;
    int nonFinite = 0;

    void open(const std::string& path) {
        csv.open(path);
        csv << "suite,case,engine,formant,shift_st,sample_rate_hz,t_s,component,input_hz,target_hz,measured_hz,err_cents,"
               "peak_db,target_db,lost,spur_hz,spur_db\n";
    }

    void add(const std::string& suite, const std::string& name, const Engine& e, int st, double sr, double t,
             const std::vector<double>& inputHz, const std::vector<m4::Target>& targets, const m4::Report& r) {
        const std::string key = suite + " " + e.name() + " " + (st > 0 ? "+" : "") + std::to_string(st) + " st "
            + num(sr / 1000.0, 1) + " k" + (e.formant >= 0 ? " formant " + num(e.formant) : "");
        if (stats.find(key) == stats.end()) order.push_back(key);
        auto& s = stats[key];
        s.spur.push_back(r.spurDb);
        for (size_t i = 0; i < r.lines.size(); ++i) {
            const auto& l = r.lines[i];
            ++s.lines;
            s.target.push_back(l.targetDb);
            if (l.targetDb < -3.0) ++s.low3;
            if (l.lost) ++s.lost;
            else {
                s.err.push_back(std::abs(l.errCents));
                if (std::abs(l.errCents) > 3.0) ++s.err3;
            }
            csv << suite << ',' << name << ',' << e.name() << ',' << (e.formant >= 0 ? num(e.formant) : "stock") << ',' << st
                << ',' << static_cast<int>(sr) << ',' << num(t, 3) << ',' << i + 1 << ',' << num(inputHz[i], 3) << ','
                << num(targets[i].hz, 3) << ',' << (l.lost ? "" : num(l.hz, 3)) << ',' << (l.lost ? "" : num(l.errCents))
                << ',' << (l.lost ? "" : num(l.peakDb)) << ',' << num(l.targetDb) << ',' << (l.lost ? 1 : 0) << ','
                << num(r.spurHz, 2) << ',' << num(r.spurDb) << '\n';
        }
    }

    static double quantile(std::vector<double> v, double q) {
        if (v.empty()) return std::nan("");
        std::sort(v.begin(), v.end());
        return v[static_cast<size_t>(std::lround(q * static_cast<double>(v.size() - 1)))];
    }

    void print() const {
        std::printf("\nREPORT (not a threshold). err = |cents| of found lines; lost lines are only in 'lost';\n"
                    "tgt = level at the exact target frequency; spur = strongest side line of a case/frame.\n");
        std::printf("%-36s %5s %4s | %6s %6s %6s %4s | %7s %5s | %7s %7s\n", "suite engine shift rate", "lines", "lost",
                    "errMed", "errP95", "errMax", ">3ct", "tgtMin", "<-3dB", "spurMed", "spurMax");
        for (const auto& k : order) {
            const auto& s = stats.at(k);
            std::printf("%-36s %5d %4d | %6.2f %6.2f %6.2f %4d | %7.2f %5d | %7.2f %7.2f\n", k.c_str(), s.lines, s.lost,
                        quantile(s.err, 0.5), quantile(s.err, 0.95), quantile(s.err, 1.0), s.err3, quantile(s.target, 0.0),
                        s.low3, quantile(s.spur, 0.5), quantile(s.spur, 1.0));
        }
    }
};

// ---------------------------------------------------------------- stationary suites ------------------------------
struct Tone { double hz, amp, phase; };

// 3 s from reset, window 1 <= t < 3 s.
void stationary(Output& out, const std::string& suite, const std::string& name, const Engine& e, int st, double sr,
                const std::vector<Tone>& tones) {
    const int n = static_cast<int>(std::lround(3.0 * sr));
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        double v = 0;
        for (const auto& t : tones) v += t.amp * std::sin(2.0 * kPi * t.hz * i / sr + t.phase);
        x[static_cast<size_t>(i)] = static_cast<float>(v);
    }
    const auto y = run(e, sr, st, std::move(x), nullptr);
    for (float v : y) out.nonFinite += std::isfinite(v) ? 0 : 1;
    const int from = static_cast<int>(std::lround(sr));
    const m4::Spectrum s(y.data() + from, n - from, sr);
    const double r = std::pow(2.0, st / 12.0);
    std::vector<m4::Target> targets;
    std::vector<double> in;
    double top = 0;
    for (const auto& t : tones) {
        targets.push_back({t.hz * r, t.amp});
        in.push_back(t.hz);
        top = std::max(top, t.amp);
    }
    out.add(suite, name, e, st, sr, 1.0, in, targets, m4::measure(s, 2.0, targets, top));
}

// The two series of 09-audit: f2 = 96..125 Hz.
void seriesGrid(Output& out, const std::string& suite, const Engine& e, int st, double sr) {
    const bool a = suite == "a";
    const double f1 = a ? 82.0 : 79.0, phi = a ? 0.3 : 1.5;
    for (int f2 = 96; f2 <= 125; ++f2)
        stationary(out, suite, "f2=" + std::to_string(f2), e, st, sr, {{f1, 0.1, 0.0}, {static_cast<double>(f2), 0.1, phi}});
}

void seriesFifth(Output& out, const Engine& e, int st, double sr) {
    for (const double f1 : {55.0, 82.41, 110.0})
        for (const int d : {-30, -15, -7, 0, 7, 15, 30})
            stationary(out, "fifth", "f1=" + num(f1) + " d=" + std::to_string(d) + "ct", e, st, sr,
                       {{f1, 0.1, 0.0}, {f1 * 1.5 * std::pow(2.0, d / 1200.0), 0.1, 0.3}});
}

void seriesPhase(Output& out, const Engine& e, int st, double sr) {
    for (const double f2 : {103.0, 120.0, 123.0})
        for (int k = 0; k < 4; ++k)
            stationary(out, "phase", "f2=" + num(f2, 0) + " phi=" + std::to_string(k) + "pi/2", e, st, sr,
                       {{82.0, 0.1, 0.0}, {f2, 0.1, k * kPi / 2.0}});
}

// Fundamental 20 dB below the second harmonic. Every partial is a target with its own 0 dB.
void seriesWeak(Output& out, const Engine& e, int st, double sr) {
    for (const double f0 : {41.2, 61.74, 82.41, 110.0})
        stationary(out, "weak", "f0=" + num(f0), e, st, sr,
                   {{f0, 0.008, 0.0}, {2 * f0, 0.08, 0.7}, {3 * f0, 0.048, 1.9}, {4 * f0, 0.032, 3.1}});
}

// ---------------------------------------------------------------- bends ------------------------------------------
// The expected signal is the input frequency track times the ratio, delayed by the reported latency; it goes through
// the same window as the output, so the window itself adds no bias. Frames from 1 s to 3.9 s.
struct Voice { double hz, phase; double (*centsAt)(double); };

double flat(double) { return 0.0; }
double bendUp(double t) { return 200.0 * std::clamp(t - 1.5, 0.0, 1.0); }          // whole tone in 1 s
double bendDown(double t) { return 200.0 - bendUp(t); }
double vibrato(double t) { return 30.0 * std::sin(2.0 * kPi * 5.0 * t); }           // +-30 ct, 5 Hz

void bendCase(Output& out, const std::string& name, const Engine& e, int st, double sr, const std::vector<Voice>& voices,
              double window) {
    const int n = static_cast<int>(std::lround(4.0 * sr));
    const double r = std::pow(2.0, st / 12.0);
    std::vector<float> x(static_cast<size_t>(n), 0.0f);
    std::vector<std::vector<double>> phase(voices.size(), std::vector<double>(static_cast<size_t>(n)));
    for (size_t v = 0; v < voices.size(); ++v) {
        double p = voices[v].phase;
        for (int i = 0; i < n; ++i) {
            phase[v][static_cast<size_t>(i)] = p;
            x[static_cast<size_t>(i)] += static_cast<float>(0.1 * std::sin(p));
            p += 2.0 * kPi * voices[v].hz * std::pow(2.0, voices[v].centsAt(i / sr) / 1200.0) / sr;
        }
    }
    int lat = 0;
    const auto y = run(e, sr, st, std::move(x), &lat);
    for (float s : y) out.nonFinite += std::isfinite(s) ? 0 : 1;

    std::vector<std::vector<float>> ideal(voices.size(), std::vector<float>(static_cast<size_t>(n), 0.0f));
    for (size_t v = 0; v < voices.size(); ++v)
        for (int i = lat; i < n; ++i)
            ideal[v][static_cast<size_t>(i)] = static_cast<float>(
                0.1 * std::sin(voices[v].phase + r * (phase[v][static_cast<size_t>(i - lat)] - voices[v].phase)));

    const int len = static_cast<int>(std::lround(window * sr)), hop = static_cast<int>(std::lround(0.05 * sr));
    for (int from = static_cast<int>(std::lround(sr)); from + len <= static_cast<int>(std::lround(3.9 * sr)); from += hop) {
        std::vector<m4::Target> targets;
        std::vector<double> in;
        std::vector<float> mix(static_cast<size_t>(len), 0.0f);
        for (size_t v = 0; v < voices.size(); ++v) {
            for (int i = 0; i < len; ++i) mix[static_cast<size_t>(i)] += ideal[v][static_cast<size_t>(from + i)];
            const m4::Spectrum s(ideal[v].data() + from, len, sr);
            const auto& p = s.peaks();
            const auto best = std::max_element(p.begin(), p.end(), [](const m4::Peak& a, const m4::Peak& b) { return a.amp < b.amp; });
            targets.push_back({best->hz, best->amp});
            in.push_back(best->hz / r);
        }
        // Two voices pull each other's peak in a short window: take the expected values from the ideal mixture.
        const auto expected = m4::measure(m4::Spectrum(mix.data(), len, sr), window, targets, 0.1);
        for (size_t v = 0; v < voices.size(); ++v)
            if (!expected.lines[v].lost)
                targets[v] = {expected.lines[v].hz, targets[v].refAmp * std::pow(10.0, expected.lines[v].peakDb / 20.0)};
        double top = 0;
        for (const auto& t : targets) top = std::max(top, t.refAmp);
        const m4::Spectrum s(y.data() + from, len, sr);
        out.add("bend", name, e, st, sr, from / sr, in, targets, m4::measure(s, window, targets, top));
    }
}

void seriesBend(Output& out, const Engine& e, int st, double sr) {
    bendCase(out, "up 82", e, st, sr, {{82.41, 0.0, bendUp}}, 0.1);
    bendCase(out, "down 110", e, st, sr, {{110.0, 0.0, bendDown}}, 0.1);
    bendCase(out, "vibrato 110", e, st, sr, {{110.0, 0.0, vibrato}}, 0.1);
    bendCase(out, "pair 82+103 up", e, st, sr, {{82.0, 0.0, flat}, {103.0, 0.3, bendUp}}, 0.25);
}

// ---------------------------------------------------------------- DI ---------------------------------------------
// Minimal WAV reader: PCM 16/24 or float 32, first channel.
bool readWav(const std::string& path, std::vector<float>& out, double& sr) {
    std::ifstream f(path, std::ios::binary);
    char id[12];
    if (!f.read(id, 12) || std::memcmp(id, "RIFF", 4) != 0 || std::memcmp(id + 8, "WAVE", 4) != 0) return false;
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    while (f.read(id, 4)) {
        uint32_t size = 0;
        if (!f.read(reinterpret_cast<char*>(&size), 4)) break;
        if (std::memcmp(id, "fmt ", 4) == 0 && size >= 16) {
            std::vector<char> h(size);
            f.read(h.data(), size);
            std::memcpy(&format, h.data(), 2);
            std::memcpy(&channels, h.data() + 2, 2);
            std::memcpy(&rate, h.data() + 4, 4);
            std::memcpy(&bits, h.data() + 14, 2);
            if (format == 0xFFFE && size >= 26) std::memcpy(&format, h.data() + 24, 2);
        } else if (std::memcmp(id, "data", 4) == 0) {
            if (channels == 0 || !((format == 1 && (bits == 16 || bits == 24)) || (format == 3 && bits == 32))) return false;
            std::vector<unsigned char> raw(size);
            f.read(reinterpret_cast<char*>(raw.data()), size);
            const size_t step = channels * (bits / 8u), frames = static_cast<size_t>(f.gcount()) / step;
            out.resize(frames);
            for (size_t i = 0; i < frames; ++i) {
                const unsigned char* p = raw.data() + i * step;
                if (format == 3) std::memcpy(&out[i], p, 4);
                else if (bits == 16) out[i] = static_cast<int16_t>(p[0] | (p[1] << 8)) / 32768.0f;
                else out[i] = static_cast<float>(static_cast<int32_t>((uint32_t(p[0]) << 8) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 24)) / 2147483648.0);
            }
            sr = rate;
            return frames > 0;
        } else
            f.seekg(size + (size & 1), std::ios::cur);
    }
    return false;
}

// Up to 6 steady 0.5 s windows, chosen from the input only: level above -45 dBFS, halves within 3 dB,
// no 10 ms frame more than 6 dB above the window RMS; spread evenly over all candidates.
std::vector<int> steadyWindows(const std::vector<float>& x, double sr) {
    const int len = static_cast<int>(sr / 2), hop = len / 2, cell = static_cast<int>(sr / 100);
    auto rms = [&](int from, int n) {
        double s = 0;
        for (int i = from; i < from + n; ++i) s += double(x[static_cast<size_t>(i)]) * x[static_cast<size_t>(i)];
        return std::sqrt(s / n);
    };
    std::vector<int> all;
    int next = static_cast<int>(sr);
    for (int from = next; from + len + static_cast<int>(sr / 2) < static_cast<int>(x.size()); from += hop) {
        if (from < next) continue;
        const double whole = rms(from, len);
        if (m4::db(whole) < -45.0 || std::abs(m4::db(rms(from, len / 2) / std::max(rms(from + len / 2, len / 2), 1e-9))) > 3.0)
            continue;
        bool onset = false;
        for (int i = from; i + cell <= from + len; i += cell) onset = onset || m4::db(rms(i, cell) / whole) > 6.0;
        if (onset) continue;
        all.push_back(from);
        next = from + len;
    }
    std::vector<int> pick;
    const size_t count = std::min<size_t>(6, all.size());
    for (size_t k = 0; k < count; ++k) pick.push_back(all[k * all.size() / count]);
    return pick;
}

// Expected lines = strongest input lines (30..1000 Hz, within -30 dB of the strongest, up to 8) times the ratio.
// Output window is delayed by the latency. Lines down to -40 dB of the input are not counted as side lines.
bool seriesDi(Output& out, const std::string& path, const Engine& e, int st) {
    std::vector<float> x;
    double sr = 0;
    if (!readWav(path, x, sr)) return false;
    const std::string file = path.substr(path.find_last_of('/') + 1);
    const double r = std::pow(2.0, st / 12.0);
    const int len = static_cast<int>(sr / 2), pre = static_cast<int>(sr);
    for (const int from : steadyWindows(x, sr)) {
        int lat = 0;
        std::vector<float> part(x.begin() + (from - pre), x.begin() + from + len + static_cast<int>(sr / 2));
        const auto y = run(e, sr, st, std::move(part), &lat);
        for (float v : y) out.nonFinite += std::isfinite(v) ? 0 : 1;
        const m4::Spectrum in(x.data() + from, len, sr), s(y.data() + pre + lat, len, sr);
        std::vector<m4::Peak> lines;
        for (const auto& p : in.peaks())
            if (p.hz >= 30.0 && p.hz <= 1000.0) lines.push_back(p);
        std::sort(lines.begin(), lines.end(), [](const m4::Peak& a, const m4::Peak& b) { return a.amp > b.amp; });
        if (lines.empty()) continue;
        const double top = lines.front().amp;
        std::vector<m4::Target> targets;
        std::vector<double> hz, also;
        for (const auto& p : in.peaks())
            if (p.amp >= top * 0.01) also.push_back(p.hz * r);
        for (const auto& p : lines) {
            if (targets.size() == 8 || p.amp < top * std::pow(10.0, -30.0 / 20.0)) break;
            // skip a line with a stronger neighbour within 8 Hz (also a skipped one): it would be captured instead
            if (std::any_of(lines.begin(), lines.end(), [&](const m4::Peak& q) { return q.amp > p.amp && std::abs(q.hz - p.hz) < 4.0 / 0.5; }))
                continue;
            targets.push_back({p.hz * r, p.amp});
            hz.push_back(p.hz);
        }
        out.add("di", file, e, st, sr, from / sr, hz, targets, m4::measure(s, 0.5, targets, top, also));
    }
    return true;
}

// ---------------------------------------------------------------- analyzer checks --------------------------------
std::vector<float> sines(double sr, double seconds, const std::vector<Tone>& tones) {
    std::vector<float> x(static_cast<size_t>(sr * seconds));
    for (size_t i = 0; i < x.size(); ++i) {
        double v = 0;
        for (const auto& t : tones) v += t.amp * std::sin(2.0 * kPi * t.hz * static_cast<double>(i) / sr + t.phase);
        x[i] = static_cast<float>(v);
    }
    return x;
}

void checkAnalyzer() {
    double worstHz = 0, worstDb = 0;
    int lost = 0, cases = 0;
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const double f : {30.87, 82.0, 154.3262, 439.7, 1567.3})
            for (const double shift : {-10.0, 0.0, 10.0})
                for (const double phase : {0.0, 1.3}) {
                    const auto x = sines(sr, 2.0, {{f * std::pow(2.0, shift / 1200.0), 0.1, phase}});
                    const m4::Spectrum s(x.data(), static_cast<int>(x.size()), sr);
                    const auto r = m4::measure(s, 2.0, {{f, 0.1}}, 0.1);
                    ++cases;
                    if (r.lines[0].lost) { ++lost; continue; }
                    worstHz = std::max(worstHz, std::abs(r.lines[0].errCents - shift));
                    worstDb = std::max(worstDb, std::abs(r.lines[0].peakDb));
                }
    check(lost == 0 && worstHz <= 0.5, "analyzer: isolated line, shifts 0 and +-10 ct, error <= 0.5 ct",
          std::to_string(cases) + " cases, worst " + num(worstHz, 4) + " ct, lost " + std::to_string(lost));
    check(worstDb <= 0.05, "analyzer: isolated line level", "worst " + num(worstDb, 4) + " dB");

    const auto x = sines(48000.0, 2.0, {{123.0, 0.1, 0.0}, {174.25, 0.01, 1.0}});
    const m4::Spectrum s(x.data(), static_cast<int>(x.size()), 48000.0);
    const auto r = m4::measure(s, 2.0, {{123.0, 0.1}, {154.3, 0.1}}, 0.1);
    check(!r.lines[0].lost && r.lines[1].lost && r.lines[1].targetDb < -40.0,
          "analyzer: missing line is counted as lost, not as a frequency", "target " + num(r.lines[1].targetDb) + " dB");
    check(std::abs(r.spurHz - 174.25) < 0.05 && std::abs(r.spurDb + 20.0) < 0.1, "analyzer: known -20 dB side line",
          num(r.spurHz) + " Hz " + num(r.spurDb) + " dB");
    const auto one = sines(48000.0, 2.0, {{123.0, 0.1, 0.4}});
    const m4::Spectrum s1(one.data(), static_cast<int>(one.size()), 48000.0);
    const auto clean = m4::measure(s1, 2.0, {{123.0, 0.1}}, 0.1);
    check(clean.spurDb < -45.0, "analyzer: clean sine, side-line floor below -45 dB", num(clean.spurDb) + " dB");
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> v;
    size_t a = 0;
    for (size_t b; (b = s.find(',', a)) != std::string::npos; a = b + 1) v.push_back(s.substr(a, b - a));
    v.push_back(s.substr(a));
    return v;
}

} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> di, suites, engines;
    std::vector<int> shifts;
    std::vector<double> rates;
    double formant = -1.0;
    std::string csv = "transpose_m4.csv";
    bool matrix = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a.rfind("--", 0) != 0) { di.push_back(a); continue; }
        if (i + 1 >= argc) { std::fprintf(stderr, "value missing for %s\n", a.c_str()); return 2; }
        const std::string v = argv[++i];
        if (a == "--csv") { csv = v; continue; }
        matrix = true;
        if (a == "--suite") suites = split(v);
        else if (a == "--engine") engines = split(v);
        else if (a == "--shift") for (const auto& s : split(v)) shifts.push_back(std::atoi(s.c_str()));
        else if (a == "--sr") for (const auto& s : split(v)) rates.push_back(std::atof(s.c_str()));
        else if (a == "--formant") formant = std::atof(v.c_str());
        else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
    }
    for (const auto& s : suites)
        if (s != "a" && s != "b" && s != "fifth" && s != "phase" && s != "bend" && s != "weak" && s != "di") {
            std::fprintf(stderr, "unknown suite %s\n", s.c_str());
            return 2;
        }
    for (const auto& s : engines)
        if (s != "hq" && s != "live") { std::fprintf(stderr, "unknown engine %s\n", s.c_str()); return 2; }

    if (di.empty() && std::find(suites.begin(), suites.end(), "di") != suites.end()) {
        std::fprintf(stderr, "suite di needs a DI WAV\n");
        return 2;
    }

    checkAnalyzer();
    Output out;
    out.open(csv);

    bool diFailed = false;
    auto one = [&](const std::string& suite, const Engine& e, int st, double sr) {
        if (suite == "a" || suite == "b") seriesGrid(out, suite, e, st, sr);
        else if (suite == "fifth") seriesFifth(out, e, st, sr);
        else if (suite == "phase") seriesPhase(out, e, st, sr);
        else if (suite == "weak") seriesWeak(out, e, st, sr);
        else if (suite == "bend") seriesBend(out, e, st, sr);
        else if (suite == "di")   // the file sets the sample rate
            for (const auto& path : di)
                if (!seriesDi(out, path, e, st)) { std::printf("cannot read %s\n", path.c_str()); diFailed = true; }
    };

    if (matrix) {
        if (suites.empty()) suites = {"a", "b"};
        if (engines.empty()) engines = {"hq"};
        if (formant >= 0.0 && engines != std::vector<std::string>{"hq"}) { std::fprintf(stderr, "--formant is HQ only\n"); return 2; }
        for (const auto& suite : suites)
            for (const auto& name : engines) {
                const Engine e{name == "hq", formant};
                for (const int st : shifts.empty() ? std::vector<int>{suite == "b" ? -5 : 7} : shifts) {
                    const std::vector<double> own{suite == "b" ? 44100.0 : 48000.0};
                    for (const double sr : suite == "di" || rates.empty() ? own : rates) one(suite, e, st, sr);
                }
            }
    } else if (!di.empty()) {   // CTest "di" run
        for (const bool hq : {true, false})
            for (const int st : {7, -5}) one("di", {hq, -1.0}, st, 0.0);
    } else {                    // CTest run: the fixed base report
        const Engine hq{true, -1.0}, live{false, -1.0};
        one("a", hq, 7, 48000.0);
        one("b", hq, -5, 44100.0);
        one("a", live, -5, 48000.0);
        one("b", live, -5, 44100.0);
        for (const auto& e : {hq, live})
            for (const int st : {7, -5})
                for (const char* suite : {"fifth", "phase", "weak", "bend"}) one(suite, e, st, 48000.0);
    }

    out.print();
    std::printf("CSV: %s\n\n", csv.c_str());
    check(out.nonFinite == 0, "engines: finite output", std::to_string(out.nonFinite) + " bad samples");
    check(!diFailed, "DI files readable");
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
