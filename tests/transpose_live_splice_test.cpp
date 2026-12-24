// transpose_live_splice_test — guard rails of the Live (Splice) core for v3 card 09-live-splice,
// report: iterations/09-live-splice.md.
//
// PASS/FAIL: PDC, the fifth-like pair 82+123 Hz within +-1 dB, no heap calls in process(), finite output.
// Report only: the inexact pairs 82+103 / 82+124 Hz, head delay on 82+103 and the block time.
//
//   transpose_live_splice_test [--multi]     --multi: Config::multiLag, only with iterations/09-live-splice/experiment.patch
#include "transpose_m4.h"

#include "dsp/SplicePitchEngine.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

namespace {
bool g_counting = false;
long g_heapCalls = 0;
} // namespace

void* operator new(std::size_t n) {
    if (g_counting) ++g_heapCalls;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    if (g_counting && p != nullptr) ++g_heapCalls;
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }

namespace {

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& name) {
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", name.c_str());
}

// Templates, so that this file also builds against the shipped engine, which has no such switch.
template <class Config>
bool enableMultiLag(Config& c) {
    if constexpr (requires { c.multiLag; }) {
        c.multiLag = true;
        return true;
    } else {
        return false;
    }
}

struct Run {
    std::vector<float> out;
    std::vector<double> headMs, blockUs;
    int latency = 0;
};

Run run(double sr, int semitones, double f2, int block, bool multi) {
    polypitch::SplicePitchEngine::Config config;
    if (multi) enableMultiLag(config);
    polypitch::SplicePitchEngine engine;
    engine.prepare(sr, 1, config);
    engine.setSemitones(static_cast<float>(semitones));
    engine.reset();

    const int n = static_cast<int>(3.0 * sr);
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t>(i)] = static_cast<float>(0.1 * std::sin(2.0 * m4::kPi * 82.0 * i / sr)
                                                       + 0.1 * std::sin(2.0 * m4::kPi * f2 * i / sr + 0.3));
    Run r;
    r.latency = engine.getLatencySamples();
    r.out.resize(x.size());
    r.headMs.reserve(static_cast<size_t>(n / block + 1));
    r.blockUs.reserve(static_cast<size_t>(n / block + 1));
    for (int pos = 0; pos < n; pos += block) {
        const int len = std::min(block, n - pos);
        const float* in[1] = {x.data() + pos};
        float* out[1] = {r.out.data() + pos};
        g_counting = true;
        const auto t0 = std::chrono::steady_clock::now();
        engine.process(in, out, 1, len);
        const auto t1 = std::chrono::steady_clock::now();
        g_counting = false;
        r.blockUs.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        if (pos >= static_cast<int>(sr))
            r.headMs.push_back(1000.0 * (engine.getCurrentDelaySamples() - r.latency) / sr);
    }
    return r;
}

double quantile(std::vector<double> v, double q) {
    std::sort(v.begin(), v.end());
    return v[static_cast<size_t>(std::lround(q * static_cast<double>(v.size() - 1)))];
}

} // namespace

int main(int argc, char** argv) {
    const bool multi = argc > 1 && std::strcmp(argv[1], "--multi") == 0;
    if (multi) {
        polypitch::SplicePitchEngine::Config probe;
        if (!enableMultiLag(probe)) {
            std::fprintf(stderr, "this engine has no Config::multiLag (apply experiment.patch)\n");
            return 2;
        }
    }

    bool finite = true;
    std::printf("levels at the exact target frequency, dB against the input line (82 Hz / second)\n");
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const int pdc = sr == 44100.0 ? 53 : sr == 48000.0 ? 58 : 115;
        for (const int st : {2, -2, -5, -12, 7}) {
            const double ratio = std::pow(2.0, st / 12.0);
            std::printf("%5.1f k %+3d st:", sr / 1000.0, st);
            for (const double f2 : {103.0, 123.0, 124.0}) {
                const auto r = run(sr, st, f2, 512, multi);
                for (const float v : r.out) finite = finite && std::isfinite(v);
                const int from = static_cast<int>(sr);
                const m4::Spectrum s(r.out.data() + from, static_cast<int>(r.out.size()) - from, sr);
                const double a = m4::db(s.at(82.0 * ratio) / 0.1), b = m4::db(s.at(f2 * ratio) / 0.1);
                std::printf("   %3.0f: %6.2f / %6.2f", f2, a, b);
                if (f2 == 103.0) std::printf(" (head p95 %4.1f ms)", quantile(r.headMs, 0.95));
                if (r.latency != pdc) check(false, "PDC " + std::to_string(r.latency));
                if (f2 == 123.0) {
                    std::printf("\n");
                    check(std::abs(a) <= 1.0 && std::abs(b) <= 1.0,
                          "82+123 within +-1 dB, " + std::to_string(static_cast<int>(sr)) + " Hz, " + std::to_string(st) + " st");
                    std::printf("                ");
                }
            }
            std::printf("\n");
        }
    }
    check(g_fail == 0, "PDC 53 / 58 / 115 samples and the levels above");

    std::printf("\nblock time on 82+103, -5 st, us (depends on the machine load)\n");
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const int block : {64, 512}) {
            const auto r = run(sr, -5, 103.0, block, multi);
            std::printf("  %5.1f k block %3d: median %6.1f  p99 %6.1f  budget %7.1f\n", sr / 1000.0, block,
                        quantile(r.blockUs, 0.5), quantile(r.blockUs, 0.99), 1.0e6 * block / sr);
        }

    check(g_heapCalls == 0, "no heap calls in process(): " + std::to_string(g_heapCalls));
    check(finite, "finite output");
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
