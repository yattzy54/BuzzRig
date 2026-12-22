// Auto Swell on real DI (25-swell): swell starts against an independent, non-causal onset estimate.
// clang++ -std=c++20 -O2 -Isrc docs/gojira-measurements/v3/iterations/25-swell-di.cpp -o swell_di
// ./swell_di DI.wav [retriggerDb [out.wav]]      float32 WAV only
// Reference: spectral flux of log magnitudes (Hann 1024, hop 256, 100 Hz .. 8 kHz, against the frame 2 hops back),
// local maximum within +-30 ms, above 3 x the median of +-0.5 s and a share of the file's 99th percentile:
// 0.15 = weak, 0.40 = strong; "louder" = strong with the peak 3 dB up as well (a legato note is mostly not). It is an estimate, not a human labelling.
#include "buzzrig/dsp/AutoSwell.h"

#include <algorithm>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

using buzzrig::AutoSwell;
using Cpx = std::complex<double>;

static void fft(std::vector<Cpx>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const Cpx step = std::polar(1.0, -2.0 * std::numbers::pi / double(len));
        for (size_t i = 0; i < n; i += len) {
            Cpx w = 1.0;
            for (size_t k = 0; k < len / 2; ++k, w *= step) {
                const Cpx u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<char> raw((std::istreambuf_iterator<char>(f)), {});
    int channels = 0;
    uint32_t rate = 0;
    std::vector<float> data;
    size_t dataAt = 0;
    for (size_t p = 12; p + 8 <= raw.size();) {
        uint32_t size;
        std::memcpy(&size, &raw[p + 4], 4);
        if (!std::memcmp(&raw[p], "fmt ", 4)) {
            uint16_t c, bits;
            std::memcpy(&c, &raw[p + 10], 2);
            std::memcpy(&rate, &raw[p + 12], 4);
            std::memcpy(&bits, &raw[p + 22], 2);
            if (bits != 32) return 2;
            channels = c;
        } else if (!std::memcmp(&raw[p], "data", 4)) {
            dataAt = p + 8;
            data.resize(std::min<size_t>(size, raw.size() - dataAt) / 4);
            std::memcpy(data.data(), &raw[dataAt], data.size() * 4);
            break;
        }
        p += 8 + size + (size & 1);
    }
    if (channels < 1 || data.empty()) return 2;
    const double sr = rate;
    const size_t n = data.size() / size_t(channels);
    std::vector<float> l(n), r(n);
    for (size_t i = 0; i < n; ++i) {
        l[i] = data[i * size_t(channels)];
        r[i] = data[i * size_t(channels) + size_t(channels > 1)];
    }

    // reference
    constexpr size_t W = 1024, H = 256;
    std::vector<std::vector<double>> mag;
    std::vector<double> flux, level;
    std::vector<Cpx> buf(W);
    for (size_t t = 0; t + W <= n; t += H) {
        double peak = 0;
        for (size_t i = 0; i < W; ++i) {
            buf[i] = double(l[t + i]) * (0.5 - 0.5 * std::cos(2 * std::numbers::pi * double(i) / W));
            peak = std::max(peak, std::abs(double(l[t + i])));
        }
        fft(buf);
        std::vector<double> m;
        for (size_t b = size_t(100 * W / sr); b < size_t(8000 * W / sr); ++b) m.push_back(std::log10(1.0 + 1000.0 * std::abs(buf[b]) * 4 / W));
        double s = 0;
        if (mag.size() >= 2)
            for (size_t b = 0; b < m.size(); ++b) s += std::max(0.0, m[b] - mag[mag.size() - 2][b]);
        flux.push_back(s);
        level.push_back(peak);
        mag.push_back(std::move(m));
    }
    std::vector<double> sorted = flux;
    std::sort(sorted.begin(), sorted.end());
    const double p99 = sorted[sorted.size() * 99 / 100];
    std::vector<double> weak, strong, louder;
    const long near = std::lround(0.03 * sr / H), wide = std::lround(0.5 * sr / H), F = long(flux.size());
    for (long t = 0; t < F; ++t) {
        const double v = flux[size_t(t)];
        if (v < 0.15 * p99 || level[size_t(t)] < 0.00316) continue;
        bool top = true;
        for (long k = std::max(0L, t - near); k <= std::min(F - 1, t + near); ++k) top &= flux[size_t(k)] < v || k == t || (flux[size_t(k)] == v && k > t);
        if (!top) continue;
        std::vector<double> around(flux.begin() + std::max(0L, t - wide), flux.begin() + std::min(F, t + wide));
        std::nth_element(around.begin(), around.begin() + long(around.size() / 2), around.end());
        if (v < 3.0 * around[around.size() / 2]) continue;
        const double when = (double(t) * H + W / 2) / sr;
        weak.push_back(when);
        if (v >= 0.40 * p99) {
            strong.push_back(when);
            auto peak = [&](double from, double to) {
                float m = 1e-6f;
                for (size_t i = size_t(std::max(0.0, from) * sr); i < std::min(n, size_t(to * sr)); ++i) m = std::max(m, std::abs(l[i]));
                return m;
            };
            if (peak(when, when + 0.03) >= 1.4125f * peak(when - 0.065, when - 0.015)) louder.push_back(when); // +3 dB
        }
    }

    // candidate
    AutoSwell s;
    s.prepare(sr);
    AutoSwell::Parameters p;
    p.on = true;
    if (argc > 2) p.retriggerDb = float(std::atof(argv[2]));
    s.setParameters(p);
    const std::vector<float> dry = l;
    std::vector<double> starts;
    unsigned seen = 0;
    double balance = 0;
    for (size_t i = 0; i < n; ++i) {
        const float inL = l[i], inR = r[i];
        s.process(&l[i], &r[i], 1);
        balance = std::max(balance, std::abs(double(l[i]) * inR - double(r[i]) * inL));
        if (s.swellCount() != seen) starts.push_back(double(i) / sr);
        seen = s.swellCount();
    }
    // Each reference onset may use one start and the other way round, tolerance +-40 ms.
    auto matched = [&](const std::vector<double>& ref) {
        size_t hits = 0, j = 0;
        for (double o : ref) {
            while (j < starts.size() && starts[j] < o - 0.04) ++j;
            if (j < starts.size() && starts[j] <= o + 0.04) ++hits, ++j;
        }
        return hits;
    };
    // Places where the reference sees nothing for 0.5 s before and 0.1 s after.
    std::vector<double> lonely;
    for (double t : starts)
        if (std::none_of(weak.begin(), weak.end(), [&](double o) { return o > t - 0.5 && o < t + 0.1; })) lonely.push_back(t);
    const size_t w = matched(weak), g = matched(strong), u = matched(louder);
    std::printf("%s: %.1f s, starts %zu | strong %zu/%zu found | louder %zu/%zu found | weak %zu/%zu found | starts without a weak onset %zu | in a >0.5 s hold %zu | balance %.2g\n",
                std::strrchr(argv[1], '/') ? std::strrchr(argv[1], '/') + 1 : argv[1], double(n) / sr, starts.size(), g, strong.size(), u, louder.size(),
                w, weak.size(), starts.size() - w, lonely.size(), balance);
    for (double t : lonely) std::printf("  hold %.3f s\n", t);
    if (std::getenv("SWELL_LIST"))
        for (double o : strong)
            if (std::none_of(starts.begin(), starts.end(), [&](double t) { return std::abs(t - o) <= 0.04; })) std::printf("  missed %.3f s\n", o);
    if (argc > 3) {
        for (size_t i = 0; i < n; ++i) {
            data[i * size_t(channels)] = l[i];
            if (channels > 1) data[i * size_t(channels) + 1] = r[i];
        }
        std::memcpy(&raw[dataAt], data.data(), data.size() * 4);
        std::ofstream(argv[3], std::ios::binary).write(raw.data(), long(raw.size()));
    }
}
