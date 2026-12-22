// 24-limiter: hold/release sweep of src/buzzrig/dsp/OutputLimiter.h, interaction with the safety clipper, CPU.
//   clang++ -O3 -std=c++20 -Isrc docs/gojira-measurements/v3/iterations/24-limiter-probe.cpp -o <out>
//   <out> sweep DI.wav [DI.wav...] | <out> clip | <out> bench
// DI: mono/stereo WAV, PCM 16/24 or float 32 (first channel is used).
#include "buzzrig/dsp/OutputLimiter.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <vector>

using buzzrig::OutputLimiter;
using Buf = std::vector<float>;

static Buf readWav(const char* path, double& sr) {
    std::ifstream f(path, std::ios::binary);
    std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
    auto u32 = [&](size_t p) { uint32_t v; std::memcpy(&v, &d[p], 4); return v; };
    auto u16 = [&](size_t p) { uint16_t v; std::memcpy(&v, &d[p], 2); return v; };
    int ch = 1, bits = 16;
    Buf out;
    for (size_t p = 12; p + 8 <= d.size();) {
        const size_t len = u32(p + 4), body = p + 8;
        if (!std::memcmp(&d[p], "fmt ", 4)) { ch = u16(body + 2); sr = u32(body + 4); bits = u16(body + 14); }
        if (!std::memcmp(&d[p], "data", 4)) {
            const size_t bytes = bits / 8, frame = bytes * ch, end = std::min(d.size(), body + len);
            for (size_t q = body; q + frame <= end; q += frame) {
                if (bits == 32) { float v; std::memcpy(&v, &d[q], 4); out.push_back(v); }
                else {
                    int32_t v = 0;
                    std::memcpy(reinterpret_cast<char*>(&v) + (4 - bytes), &d[q], bytes);
                    out.push_back(static_cast<float>(v / 2147483648.0));
                }
            }
        }
        p = body + len + (len & 1);
    }
    return out;
}

// Energy of y that is not a scaled copy of x, dB re y; the scale is fitted per window (for a sine: THD+N).
static double residualDb(const Buf& x, const Buf& y, size_t from, size_t win) {
    double res = 0, tot = 1e-30;
    for (size_t a = from; a + win <= x.size(); a += win) {
        double xx = 1e-30, xy = 0, yy = 0;
        for (size_t i = a; i < a + win; ++i) { xx += double(x[i]) * x[i]; xy += double(x[i]) * y[i]; yy += double(y[i]) * y[i]; }
        res += std::max(0.0, yy - xy * xy / xx);
        tot += yy;
    }
    return 10 * std::log10(res / tot + 1e-15);
}

static Buf limited(const Buf& x, double sr, double hold, double rel, float ceilDb = -1.0f) {
    OutputLimiter lim;
    lim.prepare(sr, hold, rel);
    Buf y = x;
    lim.process(y.data(), nullptr, static_cast<int>(y.size()), {true, ceilDb});
    return y;
}

static Buf note(double sr, double f, double amp, bool asym) {
    Buf v(static_cast<size_t>(sr * 3));
    double pk = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const double w = 2 * std::numbers::pi * f * i / sr;
        v[i] = static_cast<float>(std::sin(w) + (asym ? 0.5 * std::cos(2 * w) : 0.0)); // crests -1.5 / +0.75
        pk = std::max(pk, std::abs(double(v[i])));
    }
    for (float& s : v) s = static_cast<float>(s / pk * amp);
    return v;
}

// Decaying low notes (kind 0) and beating low intervals (kind 1): here the gain has to move.
static Buf moving(double sr, int kind, double f, double amp) {
    Buf v(static_cast<size_t>(sr * 3));
    double pk = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const double w = 2 * std::numbers::pi * f * i / sr;
        v[i] = static_cast<float>(kind == 0 ? std::exp(-double(i) / sr / 0.8) * std::sin(w)
                                            : std::sin(w) + std::sin(w * 1.0594631) + 0.5 * std::sin(w * 1.4983));
        pk = std::max(pk, std::abs(double(v[i])));
    }
    for (float& s : v) s = static_cast<float>(s / pk * amp);
    return v;
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    const double ceil = std::pow(10.0, -1.0 / 20);
    if (mode == "sweep") {
        std::vector<Buf> di;
        double diSr = 48000;
        for (int a = 2; a < argc; ++a) {
            di.push_back(readWav(argv[a], diSr));
            float pk = 0;
            for (float s : di.back()) pk = std::max(pk, std::abs(s));
            for (float& s : di.back()) s /= pk;
            std::printf("# %s: %.1f s, %.0f Hz, peak %.4f\n", argv[a], di.back().size() / diSr, diSr, pk);
        }
        std::printf("worst residual, dB re output; 40/55/73.4/82.4/110 Hz; ceiling -1 dBFS; DI: 50 ms windows\n");
        std::printf("hold  rel | sine+1 sine+6 | asym+1 asym+6 | decay+12 beat+6 |  DI+6  DI+12 | DI+6 level loss dB | recovery to -0.5 dB, ms\n");
        for (double hold : {0.0, 5.0, 12.5, 25.0})
            for (double rel : {25.0, 50.0, 100.0, 200.0, 400.0}) {
                double r[4] = {-200, -200, -200, -200}, d[2] = {-200, -200}, loss = 0, m[2] = {-200, -200};
                for (double f : {40.0, 55.0, 73.4, 82.4, 110.0})
                    for (int k = 0; k < 2; ++k) {
                        const Buf x = moving(48000, k, f, ceil * std::pow(10.0, (k ? 6.0 : 12.0) / 20));
                        // from 0.1 s: without the clipped first crest
                        m[k] = std::max(m[k], residualDb(x, limited(x, 48000, hold, rel), 4800, 4800));
                    }
                for (double f : {40.0, 55.0, 73.4, 82.4, 110.0})
                    for (int k = 0; k < 4; ++k) {
                        const Buf x = note(48000, f, ceil * std::pow(10.0, (k & 1 ? 6.0 : 1.0) / 20), k >= 2);
                        r[k] = std::max(r[k], residualDb(x, limited(x, 48000, hold, rel), 48000, 48000));
                    }
                for (const Buf& src : di)
                    for (int k = 0; k < 2; ++k) {
                        Buf x = src;
                        for (float& s : x) s *= static_cast<float>(ceil * std::pow(10.0, (k ? 12.0 : 6.0) / 20));
                        const Buf y = limited(x, diSr, hold, rel);
                        d[k] = std::max(d[k], residualDb(x, y, 0, static_cast<size_t>(diSr * 0.05)));
                        if (k == 0) {
                            double ex = 1e-30, ey = 1e-30;
                            for (size_t i = 0; i < x.size(); ++i) { ex += double(x[i]) * x[i]; ey += double(y[i]) * y[i]; }
                            loss = std::max(loss, 10 * std::log10(ex / ey));
                        }
                    }
                // +6 dB impulse, then a small DC: its level shows the gain.
                Buf imp(96000, 0.1f);
                imp[0] = static_cast<float>(ceil * 2);
                const Buf y = limited(imp, 48000, hold, rel);
                size_t rec = 1;
                while (rec < y.size() && y[rec] < 0.1f * 0.94406f) ++rec;
                std::printf("%4.1f %4.0f | %6.1f %6.1f | %6.1f %6.1f | %6.1f %6.1f | %6.1f %6.1f | %6.2f | %6.1f\n",
                            hold, rel, r[0], r[1], r[2], r[3], m[0], m[1], d[0], d[1], loss, rec / 48.0);
            }
    } else if (mode == "clip") {
        // The curve of BuzzRigProcessor.cpp softClip() behind the limiter, 82.4 Hz sine 6 dB over the ceiling.
        for (float c : {0.0f, -0.3f, -0.5f, -1.0f, -1.5f}) {
            const Buf x = note(48000, 82.4, std::pow(10.0, (c + 6.0) / 20), false);
            Buf y = limited(x, 48000, OutputLimiter::kHoldMs, OutputLimiter::kReleaseMs, c);
            float pk = 0;
            for (float& s : y) {
                const float a = std::abs(s);
                if (a > 0.89f) s = std::copysign(0.89f + 0.11f * std::tanh((a - 0.89f) / 0.11f), s);
                pk = std::max(pk, std::abs(s));
            }
            std::printf("ceiling %5.1f dBFS: after the clipper peak %6.2f dBFS, residual %6.1f dB\n", c,
                        20 * std::log10(pk), residualDb(x, y, 48000, 48000));
        }
    } else if (mode == "bench") {
        for (double sr : {48000.0, 96000.0})
            for (int block : {64, 512})
                for (int kind = 0; kind < 3; ++kind) { // 0 off, 1 on below the ceiling, 2 on limiting
                    Buf l = note(sr, 82.4, kind == 2 ? 2.0 : 0.5, false), r = l;
                    const Buf src = l;
                    OutputLimiter lim;
                    lim.prepare(sr);
                    const OutputLimiter::Params p{kind != 0, -1.0f};
                    std::vector<double> t;
                    for (int pass = 0; pass < 20; ++pass) {
                        l = src; r = src;
                        for (size_t i = 0; i + block <= l.size(); i += block) {
                            const auto a = std::chrono::steady_clock::now();
                            lim.process(&l[i], &r[i], block, p);
                            t.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count());
                        }
                    }
                    std::sort(t.begin(), t.end());
                    const double budget = block / sr * 1e6;
                    std::printf("%6.0f/%3d %-8s median %.3f us (%.4f %%), p99 %.3f us, max %.3f us, n=%zu\n", sr, block,
                                kind == 0 ? "off" : kind == 1 ? "on idle" : "limiting", t[t.size() / 2],
                                100 * t[t.size() / 2] / budget, t[t.size() * 99 / 100], t.back(), t.size());
                }
    } else {
        std::fprintf(stderr, "usage: sweep DI.wav... | clip | bench\n");
        return 2;
    }
}
