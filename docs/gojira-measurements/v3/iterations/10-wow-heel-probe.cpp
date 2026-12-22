// 10-wow-heel: returns to unison on other material and the CPU of the return. Raw mono float32 on stdin, or sine/chord built in.
//   probe RATE notes            sines 41..880 Hz and chords: returns with a level dip below -3 dB against the dry signal
//   probe RATE di < mono.f32    the same on a DI, the pedal goes 100 -> 0 % in 150 ms every 0.5 s, five modes
//   probe RATE cpu < mono.f32   time per 64-sample block in the same run: p50, p99, p99.9, max, us
#include "dsp/SplicePitchEngine.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static const float kSt[5] = {24, 12, -12, -24, 7};
static std::vector<float> play(const std::vector<float>& x, double sr, int mode, int& lat, std::vector<double>* us = nullptr) {
    polypitch::SplicePitchEngine e;
    e.prepare(sr, 2); e.setSemitones(kSt[mode]); e.setMix(1.0f); e.reset();
    lat = e.getLatencySamples();
    std::vector<float> y(x.size()), r(x.size());
    const int period = static_cast<int>(0.5 * sr), stroke = static_cast<int>(0.15 * sr);
    for (size_t p = 0; p < x.size(); p += 32) {
        const int t = static_cast<int>(p % static_cast<size_t>(period));  // 0.2 s at the toe, 0.15 s down, 0.15 s at the heel
        const int a = static_cast<int>(0.2 * sr);
        e.setSemitones(t < a ? kSt[mode] : kSt[mode] * std::max(0.0f, 1.0f - static_cast<float>(t - a) / static_cast<float>(stroke)));
        const int n = static_cast<int>(std::min<size_t>(32, x.size() - p));
        const float* in[2] = {&x[p], &x[p]}; float* out[2] = {&y[p], &r[p]};
        const auto t0 = std::chrono::steady_clock::now();
        e.process(in, out, 2, n);
        const double d = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        if (us) { if ((p / 32) % 2 == 0) us->push_back(d); else us->back() += d; }
    }
    return y;
}
// dips of every return: min over the heel rest of RMS(y)/RMS(x), window w
static void dips(const std::vector<float>& x, const std::vector<float>& y, double sr, int lat, double winMs, std::vector<double>& all) {
    const int period = static_cast<int>(0.5 * sr), from = static_cast<int>(0.37 * sr), w = static_cast<int>(winMs * 0.001 * sr);
    for (size_t p = 0; p + static_cast<size_t>(period) < x.size(); p += static_cast<size_t>(period)) {
        double worst = 100; bool used = false;
        for (int i = from; i + w < period; i += w / 4) {
            double a = 1e-20, b = 1e-20;
            for (int k = 0; k < w; ++k) {
                const size_t q = p + static_cast<size_t>(i + k);
                a += y[q] * y[q]; if (q >= static_cast<size_t>(lat)) b += x[q - static_cast<size_t>(lat)] * x[q - static_cast<size_t>(lat)];
            }
            if (b / w < 1e-5) continue; // below -50 dBFS
            // The head plays the past, so an attack or a note end in the dry signal is not a cancellation: compare with
            // the quietest window the head may be playing (up to 40 ms back, step 2 ms).
            for (int g = 1; g <= 20; ++g) {
                double c = 1e-20;
                for (int k = 0; k < w; ++k) {
                    const auto q = static_cast<int64_t>(p) + i + k - lat - static_cast<int64_t>(g * 0.002 * sr);
                    if (q >= 0) c += x[static_cast<size_t>(q)] * x[static_cast<size_t>(q)];
                }
                b = std::min(b, c);
            }
            used = true; worst = std::min(worst, 10 * std::log10(a / b));
        }
        if (used) all.push_back(worst);
    }
}
static void report(const std::string& n, std::vector<double> d) {
    if (d.empty()) { std::printf("%-22s empty\n", n.c_str()); return; }
    std::sort(d.begin(), d.end());
    std::printf("%-22s returns %4zu, below -3 dB %3d, below -6 dB %3d, worst %6.2f, 5 %% %6.2f, median %6.2f dB\n", n.c_str(), d.size(),
                static_cast<int>(std::lower_bound(d.begin(), d.end(), -3.0) - d.begin()), static_cast<int>(std::lower_bound(d.begin(), d.end(), -6.0) - d.begin()),
                d[0], d[d.size() / 20], d[d.size() / 2]);
}
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    const double sr = std::atof(argv[1]); const std::string what = argv[2];
    int lat = 0;
    if (what == "notes") {
        const std::vector<std::pair<std::string, std::vector<double>>> notes = {
            {"41 Hz", {41.2}}, {"62 Hz", {61.7}}, {"82 Hz", {82.4}}, {"110 Hz", {110}}, {"330 Hz", {329.6}}, {"440 Hz", {440}}, {"880 Hz", {880}},
            {"E5 power chord", {82.4, 123.5, 164.8}}, {"E major", {82.4, 123.5, 164.8, 207.7, 246.9, 329.6}}, {"A minor high", {440, 523.3, 659.3}}};
        for (const auto& [name, f] : notes) {
            std::vector<double> all;
            for (int harm : {1, 0}) {   // pure, then six harmonics 1/k
                all.clear();
                std::vector<float> x(static_cast<size_t>(12.0 * sr));
                for (size_t i = 0; i < x.size(); ++i) {
                    double s = 0;
                    for (double q : f) for (int k = 1; k <= (harm ? 1 : 6); ++k) s += std::sin(2 * M_PI * q * (1 + 0.0007 * k * (harm ? 0 : 1)) * k * static_cast<double>(i) / sr + q + k) / k;
                    x[i] = static_cast<float>(0.1 * s / static_cast<double>(f.size()));
                }
                for (int m = 0; m < 5; ++m) { const auto y = play(x, sr, m, lat); dips(x, y, sr, lat, std::max(10.0, 1000.0 / f[0]), all); }
                report(name + (harm ? "" : " +harm"), all);
            }
        }
        return 0;
    }
    std::vector<float> x; float b[4096];
    while (size_t n = std::fread(b, 4, 4096, stdin)) x.insert(x.end(), b, b + n);
    for (int m = 0; m < 5; ++m) {
        const std::string name = "mode " + std::to_string(m);
        if (what == "di") { std::vector<double> d; const auto y = play(x, sr, m, lat); dips(x, y, sr, lat, 10.0, d); report(name, d); }
        else { std::vector<double> us; play(x, sr, m, lat, &us); std::sort(us.begin(), us.end()); const auto q = [&](double f) { return us[static_cast<size_t>(f * static_cast<double>(us.size() - 1))]; };
               std::printf("%s p50 %.1f p99 %.1f p99.9 %.1f max %.1f us\n", name.c_str(), q(.5), q(.99), q(.999), q(1)); }
    }
}
