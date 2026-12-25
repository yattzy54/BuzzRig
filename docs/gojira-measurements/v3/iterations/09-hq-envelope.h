// 09-hq-envelope: offline experiment only, not product code. Wide spectral-envelope correction of an already shifted
// signal: gain = sqrt(smoothed input power / smoothed output power), both taken at the same time position.
// Settings fixed before listening: STFT 2048/256 at 48 kHz (scaled with the rate), smoothing +-1/2 octave but not
// narrower than +-150 Hz, gain limited to +-12 dB and smoothed over 12 ms, no correction below 250 Hz, full from 500 Hz.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace envw {

constexpr double kPi = 3.14159265358979323846;

inline void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const auto w = std::polar(1.0, (inverse ? 2.0 : -2.0) * kPi / static_cast<double>(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> t = 1.0;
            for (size_t k = 0; k < len / 2; ++k, t *= w) {
                const auto u = a[i + k], v = a[i + k + len / 2] * t;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

// Triangular weighting of power around each bin.
inline std::vector<double> smooth(const std::vector<std::complex<double>>& spec, double binHz) {
    const int half = static_cast<int>(spec.size() / 2);
    std::vector<double> p(static_cast<size_t>(half + 1)), s(p.size());
    for (int k = 0; k <= half; ++k) p[static_cast<size_t>(k)] = std::norm(spec[static_cast<size_t>(k)]);
    for (int k = 0; k <= half; ++k) {
        const double f = k * binHz;
        const double lo = std::max(0.0, std::min(f / std::sqrt(2.0), f - 150.0));
        const double hi = std::max(f * std::sqrt(2.0), f + 150.0);
        double sum = 0, weight = 0;
        for (int j = static_cast<int>(lo / binHz); j <= std::min(half, static_cast<int>(hi / binHz)); ++j) {
            const double x = j * binHz;
            const double w = x <= f ? (x - lo) / std::max(f - lo, binHz) : (hi - x) / std::max(hi - f, binHz);
            if (w <= 0) continue;
            sum += w * p[static_cast<size_t>(j)];
            weight += w;
        }
        s[static_cast<size_t>(k)] = weight > 0 ? sum / weight : p[static_cast<size_t>(k)];
    }
    return s;
}

// y is the shifted signal, delayed against x by `latency` samples. Corrected in place.
inline void apply(const std::vector<float>& x, std::vector<float>& y, int latency, double sr) {
    int n = 2048;
    if (sr > 60000.0) n = 4096;
    const int hop = n / 8, half = n / 2, len = static_cast<int>(y.size());
    const double binHz = sr / n, alpha = 1.0 - std::exp(-hop / (0.012 * sr));
    std::vector<double> window(static_cast<size_t>(n)), out(y.size(), 0.0), norm(y.size(), 0.0),
        gainDb(static_cast<size_t>(half + 1), 0.0);
    for (int i = 0; i < n; ++i) window[static_cast<size_t>(i)] = std::sin(kPi * (i + 0.5) / n);
    std::vector<std::complex<double>> a(static_cast<size_t>(n)), b(static_cast<size_t>(n));
    for (int start = -n + hop; start < len; start += hop) {
        for (int i = 0; i < n; ++i) {
            const int q = start + i, p = q - latency;
            const double w = window[static_cast<size_t>(i)];
            a[static_cast<size_t>(i)] = (p >= 0 && p < static_cast<int>(x.size())) ? w * x[static_cast<size_t>(p)] : 0.0;
            b[static_cast<size_t>(i)] = (q >= 0 && q < len) ? w * y[static_cast<size_t>(q)] : 0.0;
        }
        fft(a, false);
        fft(b, false);
        const auto in = smooth(a, binHz), shifted = smooth(b, binHz);
        const double eps = 1.0e-6 * std::max(*std::max_element(in.begin(), in.end()),
                                             *std::max_element(shifted.begin(), shifted.end())) + 1.0e-12;
        for (int k = 0; k <= half; ++k) {
            const double f = k * binHz;
            const double fade = std::clamp(std::log2(std::max(f, 1.0) / 250.0), 0.0, 1.0);
            const double want = fade * std::clamp(10.0 * std::log10((in[static_cast<size_t>(k)] + eps)
                                                                     / (shifted[static_cast<size_t>(k)] + eps)), -12.0, 12.0);
            gainDb[static_cast<size_t>(k)] += alpha * (want - gainDb[static_cast<size_t>(k)]);
            const double g = std::pow(10.0, gainDb[static_cast<size_t>(k)] / 20.0);
            b[static_cast<size_t>(k)] *= g;
            if (k > 0 && k < half) b[static_cast<size_t>(n - k)] *= g;
        }
        fft(b, true);
        for (int i = 0; i < n; ++i) {
            const int q = start + i;
            if (q < 0 || q >= len) continue;
            const double w = window[static_cast<size_t>(i)];
            out[static_cast<size_t>(q)] += w * b[static_cast<size_t>(i)].real() / n;
            norm[static_cast<size_t>(q)] += w * w;
        }
    }
    for (int i = 0; i < len; ++i)
        y[static_cast<size_t>(i)] = static_cast<float>(out[static_cast<size_t>(i)] / std::max(norm[static_cast<size_t>(i)], 1.0e-9));
}

} // namespace envw
