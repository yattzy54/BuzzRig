// Standalone reproducer for 09-low-out / X5 (09-hq-low two-partial model isolation).
// Build with or without the X5 patch applied to PolyPitchEngine.{h,cpp}:
//   clang++ -std=c++20 -O3 -Isrc -framework Accelerate \
//     src/dsp/PolyPitchEngine.cpp src/dsp/SplicePitchEngine.cpp \
//     docs/gojira-measurements/v3/iterations/09-hq-low-x5-bench.cpp -o /tmp/x5_bench
// Pass -DX5_HAS_LOW_PAIR=1 when building against e31dcff (to read getLowPairHopCount()).

#include "dsp/PolyPitchEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

using polypitch::EngineParams;
using polypitch::PolyPitchEngine;
using polypitch::QualityMode;

namespace {

constexpr double kPi = 3.14159265358979323846;

uint64_t fnv1a(const std::vector<float>& v) {
    uint64_t h = 14695981039346656037ull;
    const auto* bytes = reinterpret_cast<const uint8_t*>(v.data());
    const size_t n = v.size() * sizeof(float);
    for (size_t i = 0; i < n; ++i) {
        h ^= bytes[i];
        h *= 1099511628211ull;
    }
    return h;
}

double dbfs(double mag) {
    return 20.0 * std::log10(std::max(mag, 1e-12));
}

// Single-frequency DFT magnitude on a Hann-windowed buffer (normalized to peak 1.0 for unit sine).
double hannToneDb(const float* x, int len, double sr, double freqHz) {
    double re = 0.0, im = 0.0, wsum = 0.0;
    const double wStep = 2.0 * kPi / static_cast<double>(len - 1);
    const double pStep = 2.0 * kPi * freqHz / sr;
    for (int i = 0; i < len; ++i) {
        const double w = 0.5 * (1.0 - std::cos(wStep * i));
        const double s = x[i] * w;
        const double ph = pStep * i;
        re += s * std::cos(ph);
        im -= s * std::sin(ph);
        wsum += w;
    }
    const double amp = 2.0 * std::hypot(re, im) / std::max(wsum, 1e-12);
    return dbfs(amp);
}

std::unique_ptr<PolyPitchEngine> makeEngine(double sr, float st, int channels) {
    auto e = std::make_unique<PolyPitchEngine>();
    e->prepare(sr, channels, QualityMode::Ultra);
    EngineParams p;
    p.semitones = st;
    p.formantPreserve = 0.35f;
    p.transientPreserve = 0.88f;
    p.mode = QualityMode::Ultra;
    e->setParams(p);
    e->reset();
    return e;
}

struct RenderResult {
    std::vector<float> L, R;
    uint64_t pairHops = 0;
};

RenderResult runStereo(const std::vector<float>& inL,
                       const std::vector<float>& inR,
                       double sr,
                       float st,
                       int blockSize) {
    auto e = makeEngine(sr, st, 2);
    RenderResult r;
    r.L.resize(inL.size());
    r.R.resize(inR.size());
    const size_t n = inL.size();
    for (size_t pos = 0; pos < n; pos += static_cast<size_t>(blockSize)) {
        const int bs = static_cast<int>(std::min<size_t>(static_cast<size_t>(blockSize), n - pos));
        const float* inPtrs[2] = {inL.data() + pos, inR.data() + pos};
        float* outPtrs[2] = {r.L.data() + pos, r.R.data() + pos};
        e->process(inPtrs, outPtrs, 2, bs);
    }
#ifdef X5_HAS_LOW_PAIR
    r.pairHops = e->getLowPairHopCount();
#endif
    return r;
}

// 1) Joint vibrato + tremolo from 09-review.md:
// L = 0.1 * (1 + a*cos(2*pi*m*t)) * sin(2*pi*82*t + a*sin(2*pi*m*t)), R = 0.85 * L
void testVibratoTremolo(const char* label, double a, double m) {
    const double sr = 48000.0;
    const double sec = 6.0;
    const int block = 256;
    const float st = 7.0f;
    const size_t n = static_cast<size_t>(std::lround(sec * sr));
    std::vector<float> inL(n), inR(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double v = 0.1 * (1.0 + a * std::cos(2.0 * kPi * m * t))
                         * std::sin(2.0 * kPi * 82.0 * t + a * std::sin(2.0 * kPi * m * t));
        inL[i] = static_cast<float>(v);
        inR[i] = static_cast<float>(0.85 * v);
    }
    const auto out = runStereo(inL, inR, sr, st, block);
    const double ratio = std::pow(2.0, st / 12.0);
    const double f0 = 82.0 * ratio;
    const int winLen = static_cast<int>(4.0 * sr);
    const int winStart = static_cast<int>(2.0 * sr);
    const double dbF0 = hannToneDb(out.L.data() + winStart, winLen, sr, f0);
    const double dbP5 = hannToneDb(out.L.data() + winStart, winLen, sr, f0 + m);
    const double dbM5 = hannToneDb(out.L.data() + winStart, winLen, sr, f0 - m);
    const double dbP749 = hannToneDb(out.L.data() + winStart, winLen, sr, f0 + 7.49);
    const double dbM749 = hannToneDb(out.L.data() + winStart, winLen, sr, f0 - 7.49);
    const double db15 = hannToneDb(out.L.data() + winStart, winLen, sr, f0 + 2.0 * m);
    // Also find peak non-target energy in [f0 + 6, f0 + 12] Hz (resolution 0.25 Hz).
    double maxSpurDb = -240.0;
    double maxSpurHz = 0.0;
    for (double f = f0 + 6.0; f <= f0 + 12.0; f += 0.25) {
        const double d = hannToneDb(out.L.data() + winStart, winLen, sr, f);
        if (d > maxSpurDb) {
            maxSpurDb = d;
            maxSpurHz = f - f0;
        }
    }
    std::printf("[%s] a=%.2f m=%.1f Hz | pairHops=%llu | f0=%.2f dBFS | +m=%.2f -m=%.2f +2m=%.2f | +7.49=%.2f -7.49=%.2f | max(6..12)=%.2f @+%.2f Hz | hashL=%016llx hashR=%016llx\n",
                label, a, m, static_cast<unsigned long long>(out.pairHops),
                dbF0, dbP5, dbM5, db15, dbP749, dbM749, maxSpurDb, maxSpurHz,
                static_cast<unsigned long long>(fnv1a(out.L)),
                static_cast<unsigned long long>(fnv1a(out.R)));
}

// 2) Close pair 94+101 Hz zero phase (09-review.md RMS transition probe) and 82+89 Hz steady pair.
void testPair(const char* label, double f1, double f2, float st) {
    const double sr = 48000.0;
    const double sec = 5.0;
    const int block = 256;
    const size_t n = static_cast<size_t>(std::lround(sec * sr));
    std::vector<float> inL(n), inR(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double v = 0.1 * (std::sin(2.0 * kPi * f1 * t) + std::sin(2.0 * kPi * f2 * t));
        inL[i] = static_cast<float>(v);
        inR[i] = static_cast<float>(0.85 * v);
    }
    const auto out = runStereo(inL, inR, sr, st, block);
    const double ratio = std::pow(2.0, st / 12.0);
    const int winLen = static_cast<int>(2.0 * sr);
    const int winStart = static_cast<int>(2.0 * sr);
    const double db1 = hannToneDb(out.L.data() + winStart, winLen, sr, f1 * ratio);
    const double db2 = hannToneDb(out.L.data() + winStart, winLen, sr, f2 * ratio);
    // Find actual peak near each target within +/- 2 Hz
    auto peakNear = [&](double fc) {
        double bestDb = -240.0, bestHz = fc;
        for (double f = fc - 2.0; f <= fc + 2.0; f += 0.1) {
            const double d = hannToneDb(out.L.data() + winStart, winLen, sr, f);
            if (d > bestDb) {
                bestDb = d;
                bestHz = f;
            }
        }
        return std::pair<double, double>{bestDb, 1200.0 * std::log2(bestHz / fc)};
    };
    const auto p1 = peakNear(f1 * ratio);
    const auto p2 = peakNear(f2 * ratio);
    std::printf("[%s] %.0f+%.0f Hz st=%+.0f | pairHops=%llu | t1=%.2f dBFS (peak %.2f dBFS, %+.1f ct) | t2=%.2f dBFS (peak %.2f dBFS, %+.1f ct) | hashL=%016llx\n",
                label, f1, f2, st, static_cast<unsigned long long>(out.pairHops),
                db1, p1.first, p1.second, db2, p2.first, p2.second,
                static_cast<unsigned long long>(fnv1a(out.L)));
}

// 3) Single steady 82 Hz note to verify bit-identity without X5.
void testSteady(const char* label, double f0, float st) {
    const double sr = 48000.0;
    const double sec = 3.0;
    const int block = 256;
    const size_t n = static_cast<size_t>(std::lround(sec * sr));
    std::vector<float> inL(n), inR(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double v = 0.1 * std::sin(2.0 * kPi * f0 * t);
        inL[i] = static_cast<float>(v);
        inR[i] = static_cast<float>(0.85 * v);
    }
    const auto out = runStereo(inL, inR, sr, st, block);
    const double ratio = std::pow(2.0, st / 12.0);
    const int winLen = static_cast<int>(1.5 * sr);
    const int winStart = static_cast<int>(1.0 * sr);
    const double db = hannToneDb(out.L.data() + winStart, winLen, sr, f0 * ratio);
    std::printf("[%s] steady %.0f Hz st=%+.0f | pairHops=%llu | target=%.2f dBFS | hashL=%016llx hashR=%016llx\n",
                label, f0, st, static_cast<unsigned long long>(out.pairHops), db,
                static_cast<unsigned long long>(fnv1a(out.L)),
                static_cast<unsigned long long>(fnv1a(out.R)));
}

} // namespace

int main(int argc, char** argv) {
    const char* label = argc > 1 ? argv[1] : "run";
    testVibratoTremolo(label, 0.20, 5.0);
    testVibratoTremolo(label, 0.45, 7.0);
    testPair(label, 82.0, 89.0, 7.0f);
    testPair(label, 82.0, 89.0, -5.0f);
    testPair(label, 94.0, 101.0, 7.0f);
    testSteady(label, 82.0, 7.0f);
    return 0;
}
