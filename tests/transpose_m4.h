// M4 analyzer for Transpose (v3 card 09-m4-grid). No JUCE, no product code: spectrum of a Hann window and, for a list
// of expected lines, frequency error, line level, lost lines and the strongest side line, each reported separately.
//
// The constants below were fixed BEFORE any DSP tuning (tasks 09-hq-*, 09-live-splice use them as they are).
// Changing one makes new numbers incomparable with iterations/09-m4-grid.md.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <vector>

namespace m4 {

constexpr double kPi = 3.14159265358979323846;
constexpr double kCaptureCents = 35.0;   // a target line is searched within this distance ...
constexpr double kCaptureBins = 1.2;     // ... or kCaptureBins * 2 / T Hz, whichever is wider (T = window, s)
constexpr double kLostDb = -12.0;        // no local maximum in the capture range above this = lost line
constexpr double kGuardBins = 4.0;       // side lines closer than kGuardBins / T Hz to a found line are its main lobe
                                         // (window side lobes set the side-line floor at about -48 dB)
constexpr double kSpurMinHz = 25.0, kSpurMaxHz = 2000.0;

inline double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-12)); }
inline double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

struct Peak { double hz = 0, amp = 0; };

// Hann window 1 - cos(2 pi k / N); amplitude of a sine of amplitude A reads as A.
class Spectrum {
public:
    Spectrum(const float* x, int n, double fs) : fs_(fs), w_(static_cast<size_t>(n)) {
        for (int k = 0; k < n; ++k) {
            const double w = 1.0 - std::cos(2.0 * kPi * k / n);
            w_[static_cast<size_t>(k)] = w * x[k];
            sumW_ += w;
        }
        size_t size = 1u << 16;
        while (size < static_cast<size_t>(n) * 4) size <<= 1;
        std::vector<std::complex<double>> a(size);
        for (size_t k = 0; k < w_.size(); ++k) a[k] = w_[k];
        fft(a);
        binHz_ = fs / static_cast<double>(size);
        const size_t top = std::min(size / 2 - 1, static_cast<size_t>((kSpurMaxHz * 1.2) / binHz_) + 2);
        mag_.resize(top + 1);
        for (size_t k = 0; k <= top; ++k) mag_[k] = 2.0 * std::abs(a[k]) / sumW_;
        // local maxima with parabolic interpolation on the log magnitude
        for (size_t k = 1; k + 1 <= top; ++k) {
            if (mag_[k] < mag_[k - 1] || mag_[k] <= mag_[k + 1] || mag_[k] < 1.0e-9) continue;
            const double l = std::log(mag_[k - 1] + 1e-30), c = std::log(mag_[k]), r = std::log(mag_[k + 1] + 1e-30);
            const double d = 0.5 * (l - r) / (l - 2.0 * c + r);
            peaks_.push_back({(static_cast<double>(k) + d) * binHz_, std::exp(c - 0.25 * (l - r) * d)});
        }
    }

    // Amplitude at exactly this frequency (not a peak): the "target line level" of 09-audit.
    double at(double hz) const {
        const std::complex<double> step = std::polar(1.0, -2.0 * kPi * hz / fs_);
        std::complex<double> osc = 1.0, sum = 0.0;
        for (double v : w_) { sum += v * osc; osc *= step; }
        return 2.0 * std::abs(sum) / sumW_;
    }

    const std::vector<Peak>& peaks() const { return peaks_; }

private:
    static void fft(std::vector<std::complex<double>>& a) {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i) {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }
        static std::map<size_t, std::vector<std::complex<double>>> cache;   // the bench is single-threaded
        auto& tw = cache[n];
        if (tw.empty())
            for (size_t k = 0; k < n / 2; ++k) tw.push_back(std::polar(1.0, -2.0 * kPi * static_cast<double>(k) / static_cast<double>(n)));
        for (size_t len = 2; len <= n; len <<= 1)
            for (size_t i = 0; i < n; i += len)
                for (size_t k = 0; k < len / 2; ++k) {
                    const auto u = a[i + k], v = a[i + k + len / 2] * tw[k * (n / len)];
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                }
    }

    double fs_, sumW_ = 0, binHz_ = 0;
    std::vector<double> w_, mag_;
    std::vector<Peak> peaks_;
};

struct Target { double hz; double refAmp; };   // expected output line and the amplitude that counts as 0 dB

struct Line {
    bool lost = true;
    double hz = 0, errCents = 0, peakDb = -240;  // valid only when !lost
    double targetDb = -240;                      // level at the exact expected frequency, always valid
};

struct Report {
    std::vector<Line> lines;   // one per target
    double spurHz = 0, spurDb = -240;
};

// windowSec: length of the analysed window. spurRefAmp: 0 dB of the side line. alsoExpected: further frequencies that
// are not measured but must not count as side lines (weak partials of a real input).
inline Report measure(const Spectrum& s, double windowSec, const std::vector<Target>& targets, double spurRefAmp,
                      const std::vector<double>& alsoExpected = {}) {
    Report r;
    std::vector<double> excluded = alsoExpected;
    for (size_t i = 0; i < targets.size(); ++i) {
        const auto& t = targets[i];
        double range = std::max(t.hz * (std::pow(2.0, kCaptureCents / 1200.0) - 1.0), kCaptureBins * 2.0 / windowSec);
        for (size_t j = 0; j < targets.size(); ++j)
            if (j != i) range = std::min(range, 0.5 * std::abs(targets[j].hz - t.hz));
        Line line;
        line.targetDb = db(s.at(t.hz) / t.refAmp);
        const Peak* best = nullptr;
        for (const auto& p : s.peaks())
            if (std::abs(p.hz - t.hz) <= range && (best == nullptr || p.amp > best->amp)) best = &p;
        if (best != nullptr && db(best->amp / t.refAmp) >= kLostDb) {
            line.lost = false;
            line.hz = best->hz;
            line.errCents = cents(best->hz, t.hz);
            line.peakDb = db(best->amp / t.refAmp);
            excluded.push_back(best->hz);
        }
        r.lines.push_back(line);
    }
    const double guard = kGuardBins / windowSec;
    for (const auto& p : s.peaks()) {
        if (p.hz < kSpurMinHz || p.hz > kSpurMaxHz || db(p.amp / spurRefAmp) <= r.spurDb) continue;
        if (std::any_of(excluded.begin(), excluded.end(), [&](double f) { return std::abs(p.hz - f) < guard; })) continue;
        r.spurHz = p.hz;
        r.spurDb = db(p.amp / spurRefAmp);
    }
    return r;
}

} // namespace m4
