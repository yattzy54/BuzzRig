// 09-hq-envelope: offline renderer and timbre metrics (see 09-hq-envelope.py). Not product code.
//   tool render IN.f32 OUT.f32 SR SEMITONES FORMANT(0..1) WIDE(0|1)   mono float32, output latency compensated
//   tool synth                                                        source-filter test with a known resonance
//   tool ltas REF.f32 TEST.f32 SR                                     1/3-octave long-term difference, 500-8000 Hz
#include "09-hq-envelope.h"
#include "transpose_m4.h"

#include "dsp/PolyPitchEngine.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace {

std::vector<float> render(const std::vector<float>& x, double sr, int st, double formant, bool wide) {
    polypitch::PolyPitchEngine engine;
    engine.prepare(sr, 2, polypitch::QualityMode::Ultra);
    polypitch::EngineParams p;   // as TransposeModule / BuzzRig HQ, except Formant
    p.semitones = static_cast<float>(st);
    p.formantPreserve = static_cast<float>(formant);
    p.transientPreserve = 0.88f;
    p.mode = polypitch::QualityMode::Ultra;
    engine.setParams(p);
    engine.reset();
    const int latency = engine.getLatencySamples();
    std::vector<float> in = x;
    in.resize(x.size() + static_cast<size_t>(latency), 0.0f);
    std::vector<float> y(in.size());
    for (int pos = 0; pos < static_cast<int>(in.size()); pos += 512) {
        const float* i[1] = {in.data() + pos};
        float* o[1] = {y.data() + pos};
        engine.process(i, o, 1, std::min(512, static_cast<int>(in.size()) - pos));
    }
    if (wide) envw::apply(x, y, latency, sr);
    return std::vector<float>(y.begin() + latency, y.end());
}

std::vector<float> load(const char* path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) { std::fprintf(stderr, "cannot read %s\n", path); std::exit(1); }
    std::vector<float> x(static_cast<size_t>(f.tellg()) / 4);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(x.data()), static_cast<std::streamsize>(x.size() * 4));
    return x;
}

// "Pickup": resonance +12 dB at 3 kHz (Q 2), second-order roll-off above it.
double pickup(double f) {
    const double r = f / 3000.0, q = 4.0;
    return 1.0 / std::sqrt((1 - r * r) * (1 - r * r) + (r / q) * (r / q));
}

void synth() {
    const double sr = 48000.0;
    std::printf("f0_hz,shift_st,variant,rms_to_kept_envelope_db,rms_to_moved_envelope_db,centroid_vs_kept,max_abs_cents,lines\n");
    for (const double f0 : {82.41, 110.0, 196.0})
        for (const int st : {7, -5}) {
            const double ratio = std::pow(2.0, st / 12.0);
            const int n = static_cast<int>(3 * sr);
            std::vector<float> x(static_cast<size_t>(n), 0.0f);
            for (int k = 1; k * f0 < 9000.0; ++k) {
                const double a = 0.05 / k * pickup(k * f0);
                for (int i = 0; i < n; ++i)
                    x[static_cast<size_t>(i)] += static_cast<float>(a * std::sin(2 * envw::kPi * k * f0 * i / sr + 1.7 * k * k));
            }
            struct V { const char* name; double formant; bool wide; };
            for (const V v : {V{"F0", 0, false}, V{"F35", 0.35, false}, V{"F65", 0.65, false}, V{"W", 0, true}}) {
                const auto y = render(x, sr, st, v.formant, v.wide);
                const m4::Spectrum s(y.data() + static_cast<int>(sr), static_cast<int>(1.5 * sr), sr);
                std::vector<double> kept, moved;
                double worst = 0, sumF = 0, sumA = 0, refF = 0, refA = 0;
                for (int k = 1; k * f0 * ratio < 6000.0 && k * f0 < 9000.0; ++k) {
                    const double f = k * f0 * ratio;
                    if (f < 500.0) continue;
                    const m4::Peak* best = nullptr;
                    for (const auto& p : s.peaks())
                        if (std::abs(m4::cents(p.hz, f)) < 20.0 && (!best || p.amp > best->amp)) best = &p;
                    const double amp = best ? best->amp : s.at(f);
                    if (best) worst = std::max(worst, std::abs(m4::cents(best->hz, f)));
                    const double ideal = 0.05 / k * pickup(f), src = 0.05 / k * pickup(k * f0);
                    kept.push_back(m4::db(amp / ideal));
                    moved.push_back(m4::db(amp / src));
                    sumF += f * amp * amp; sumA += amp * amp;
                    refF += f * ideal * ideal; refA += ideal * ideal;
                }
                auto rms = [](const std::vector<double>& d) {   // overall level removed
                    double mean = 0, e = 0;
                    for (double v : d) mean += v / static_cast<double>(d.size());
                    for (double v : d) e += (v - mean) * (v - mean);
                    return std::sqrt(e / static_cast<double>(d.size()));
                };
                std::printf("%.2f,%d,%s,%.2f,%.2f,%.3f,%.2f,%zu\n", f0, st, v.name, rms(kept), rms(moved),
                            (sumF / sumA) / (refF / refA), worst, kept.size());
            }
        }
}

std::vector<double> bands(const std::vector<float>& x, double sr) {
    const int n = 4096;
    std::vector<double> e(13, 0.0);   // centres 500 Hz * 2^(i/3), i = 0..12
    std::vector<std::complex<double>> a(n);
    for (size_t pos = 0; pos + n <= x.size(); pos += n / 2) {
        for (int i = 0; i < n; ++i)
            a[static_cast<size_t>(i)] = (0.5 - 0.5 * std::cos(2 * envw::kPi * i / n)) * x[pos + static_cast<size_t>(i)];
        envw::fft(a, false);
        for (int k = 1; k < n / 2; ++k) {
            const int b = static_cast<int>(std::lround(3.0 * std::log2(k * sr / n / 500.0)));
            if (b >= 0 && b < 13) e[static_cast<size_t>(b)] += std::norm(a[static_cast<size_t>(k)]);
        }
    }
    return e;
}

} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "synth") { synth(); return 0; }
    if (mode == "render" && argc == 8) {
        const auto y = render(load(argv[2]), std::atof(argv[4]), std::atoi(argv[5]), std::atof(argv[6]), std::atoi(argv[7]) != 0);
        std::ofstream f(argv[3], std::ios::binary);
        f.write(reinterpret_cast<const char*>(y.data()), static_cast<std::streamsize>(y.size() * 4));
        return f ? 0 : 1;
    }
    if (mode == "ltas" && argc == 5) {
        const double sr = std::atof(argv[4]);
        const auto a = bands(load(argv[2]), sr), b = bands(load(argv[3]), sr);
        std::vector<double> d;
        for (size_t i = 0; i < a.size(); ++i) d.push_back(10 * std::log10((b[i] + 1e-20) / (a[i] + 1e-20)));
        double mean = 0, e = 0, tilt = 0;
        for (double v : d) mean += v / 13.0;
        for (double v : d) e += (v - mean) * (v - mean) / 13.0;
        for (size_t i = 7; i < 13; ++i) tilt += (d[i] - mean) / 6.0;   // 2.5-8 kHz against the 0.5-8 kHz mean
        std::printf("%.3f %.3f\n", std::sqrt(e), tilt);
        return 0;
    }
    std::fprintf(stderr, "usage: render|synth|ltas\n");
    return 2;
}
