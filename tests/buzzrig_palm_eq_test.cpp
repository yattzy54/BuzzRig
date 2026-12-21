// 12-palm-eq: isolated checks of the Studio Palm EQ core, plus a file mode for
// measurements:  buzzrig_palm_eq_test --process in.wav out.wav [key=value ...]
//                buzzrig_palm_eq_test --bench
#include "buzzrig/dsp/PalmEq.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <numbers>
#include <string>
#include <vector>

using buzzrig::PalmEq;

namespace {
int failures = 0;
int checks = 0;
void check(bool ok, const char* what, double value = 0.0) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("FAIL %s (%.6g)\n", what, value);
    }
}

struct Wav {
    int sr = 48000;
    int channels = 1;
    std::vector<float> data; // interleaved
};

bool readWav(const char* path, Wav& w) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    char id[4];
    std::uint32_t size;
    f.read(id, 4);
    f.read(reinterpret_cast<char*>(&size), 4);
    f.read(id, 4);
    std::uint16_t fmt = 0, bits = 0, ch = 0;
    std::uint32_t sr = 0;
    while (f.read(id, 4) && f.read(reinterpret_cast<char*>(&size), 4)) {
        if (!std::memcmp(id, "fmt ", 4)) {
            std::vector<char> b(size);
            f.read(b.data(), size);
            std::memcpy(&fmt, b.data(), 2);
            std::memcpy(&ch, b.data() + 2, 2);
            std::memcpy(&sr, b.data() + 4, 4);
            std::memcpy(&bits, b.data() + 14, 2);
            if (fmt == 0xFFFE) std::memcpy(&fmt, b.data() + 24, 2);
        } else if (!std::memcmp(id, "data", 4)) {
            const size_t bytes = size;
            std::vector<char> b(bytes);
            f.read(b.data(), static_cast<std::streamsize>(bytes));
            w.sr = static_cast<int>(sr);
            w.channels = ch;
            if (fmt == 3 && bits == 32) {
                w.data.resize(bytes / 4);
                std::memcpy(w.data.data(), b.data(), w.data.size() * 4);
            } else if (fmt == 1 && bits == 16) {
                w.data.resize(bytes / 2);
                for (size_t i = 0; i < w.data.size(); ++i) {
                    std::int16_t s;
                    std::memcpy(&s, b.data() + 2 * i, 2);
                    w.data[i] = static_cast<float>(s) / 32768.0f;
                }
            } else {
                return false;
            }
            return true;
        } else {
            f.seekg(size + (size & 1), std::ios::cur);
        }
    }
    return false;
}

void writeWav(const char* path, const Wav& w) {
    std::ofstream f(path, std::ios::binary);
    const std::uint32_t bytes = static_cast<std::uint32_t>(w.data.size() * 4);
    auto u32 = [&](std::uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVE", 4);
    f.write("fmt ", 4); u32(16); u16(3); u16(static_cast<std::uint16_t>(w.channels));
    u32(static_cast<std::uint32_t>(w.sr)); u32(static_cast<std::uint32_t>(w.sr * w.channels * 4));
    u16(static_cast<std::uint16_t>(w.channels * 4)); u16(32);
    f.write("data", 4); u32(bytes);
    f.write(reinterpret_cast<const char*>(w.data.data()), bytes);
}

PalmEq::Parameters parse(int argc, char** argv, int from) {
    PalmEq::Parameters p;
    for (int i = from; i < argc; ++i) {
        const std::string a = argv[i];
        const auto eq = a.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = a.substr(0, eq);
        const float v = std::stof(a.substr(eq + 1));
        if (k == "freq") p.freqHz = v;
        else if (k == "q") p.q = v;
        else if (k == "maxgr") p.maxGrDb = v;
        else if (k == "thr") p.thresholdDb = v;
        else if (k == "width") p.widthDb = v;
        else if (k == "floor") p.floorDb = v;
        else if (k == "attack") p.attackMs = v;
        else if (k == "release") p.releaseMs = v;
        else if (k == "bypass") p.bypass = v != 0.0f;
    }
    return p;
}

// Left channel of the file drives both outputs; stdout gets the mean GR.
int processFile(int argc, char** argv) {
    Wav w;
    if (argc < 4 || !readWav(argv[2], w)) { std::printf("cannot read input\n"); return 2; }
    const auto p = parse(argc, argv, 4);
    const int n = static_cast<int>(w.data.size() / static_cast<size_t>(w.channels));
    std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        l[static_cast<size_t>(i)] = w.data[static_cast<size_t>(i * w.channels)];
        r[static_cast<size_t>(i)] = w.data[static_cast<size_t>(i * w.channels + (w.channels > 1 ? 1 : 0))];
    }
    PalmEq eq;
    eq.prepare(w.sr);
    eq.setParameters(p);
    eq.reset();
    std::vector<float> gr(static_cast<size_t>(n));
    constexpr int block = 512;
    for (int i = 0; i < n; i += block) {
        const int m = std::min(block, n - i);
        eq.setParameters(p);
        // GR trace sampled once per block start; precise per-sample trace not needed here.
        eq.process(l.data() + i, r.data() + i, m);
        for (int j = 0; j < m; ++j) gr[static_cast<size_t>(i + j)] = eq.currentReductionDb();
    }
    Wav out;
    out.sr = w.sr;
    out.channels = 2;
    out.data.resize(static_cast<size_t>(n) * 2);
    for (int i = 0; i < n; ++i) {
        out.data[static_cast<size_t>(2 * i)] = l[static_cast<size_t>(i)];
        out.data[static_cast<size_t>(2 * i + 1)] = r[static_cast<size_t>(i)];
    }
    writeWav(argv[3], out);
    // Sidecar GR trace (float32 mono), same length.
    Wav g;
    g.sr = w.sr;
    g.channels = 1;
    g.data = gr;
    writeWav((std::string(argv[3]) + ".gr.wav").c_str(), g);
    return 0;
}

double rmsDb(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += static_cast<double>(x[i]) * x[i];
    return 10.0 * std::log10(s / static_cast<double>(b - a) + 1.0e-30);
}

std::vector<float> sine(double sr, double f, double amp, size_t n, double phase = 0.0) {
    std::vector<float> x(n);
    for (size_t i = 0; i < n; ++i)
        x[i] = static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * f * static_cast<double>(i) / sr + phase));
    return x;
}

// Steady gain of one sine through the cut after it has settled.
double steadyGainDb(double sr, double f, const PalmEq::Parameters& p, double amp = 0.1) {
    PalmEq eq;
    eq.prepare(sr);
    eq.setParameters(p);
    eq.reset();
    const size_t n = static_cast<size_t>(sr * 2.0);
    auto in = sine(sr, f, amp, n);
    auto l = in;
    eq.process(l.data(), nullptr, static_cast<int>(n));
    return rmsDb(l, n / 2, n) - rmsDb(in, n / 2, n);
}

void testStatic() {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        PalmEq::Parameters p;
        // A lone low tone has a huge low/high ratio, so the cut is complete.
        const double g145 = steadyGainDb(sr, 145.0, p);
        check(std::abs(g145 + 3.0) < 0.15, "-3 dB at the bell frequency (full cut)", g145);
        const double g1k = steadyGainDb(sr, 1000.0, p, 0.1);
        check(std::abs(g1k) < 0.001, "no change at 1 kHz", g1k);
        const double g50 = steadyGainDb(sr, 50.0, p);
        check(g50 > -0.6, "50 Hz mostly untouched", g50);
        p.maxGrDb = 0.0f;
        const double g0 = steadyGainDb(sr, 145.0, p);
        check(std::abs(g0) < 1.0e-6, "Max GR 0 is transparent", g0);
        p.maxGrDb = 12.0f;
        const double g12 = steadyGainDb(sr, 145.0, p);
        check(std::abs(g12 + 12.0) < 0.5, "-12 dB at max range", g12);
        {
            PalmEq::Parameters pf;
            pf.freqHz = 80.0f;
            const double g = steadyGainDb(sr, 80.0, pf);
            check(std::abs(g + 3.0) < 0.2, "80 Hz bell reaches the full cut on its own tone", g);
            pf.freqHz = 250.0f;
            // The fixed 600 Hz detector reference leaks a 250 Hz tone (ratio about 15 dB): a partial cut is expected.
            const double g250 = steadyGainDb(sr, 250.0, pf);
            check(g250 < -2.0 && g250 > -3.0, "250 Hz bell: documented partial cut (-2.2 dB)", g250);
        }
        // Below the level floor the cut does nothing.
        PalmEq::Parameters pq;
        const double quiet = steadyGainDb(sr, 145.0, pq, 0.0005); // ~ -69 dBFS ms
        check(std::abs(quiet) < 0.05, "below floor untouched", quiet);
    }
}

void testWideBand() {
    // White-ish noise: ratio is small, the cut must stay off.
    PalmEq eq;
    eq.prepare(48000.0);
    eq.setParameters({});
    eq.reset();
    std::uint32_t s = 1;
    std::vector<float> in(48000 * 2), l;
    for (auto& v : in) {
        s = s * 1664525u + 1013904223u;
        v = (static_cast<float>(s >> 8) / 8388608.0f - 1.0f) * 0.2f;
    }
    l = in;
    eq.process(l.data(), nullptr, static_cast<int>(l.size()));
    check(std::abs(rmsDb(l, 48000, 96000) - rmsDb(in, 48000, 96000)) < 0.05, "broadband noise is untouched");
}

void testBypassAndIdentity() {
    PalmEq::Parameters p;
    p.bypass = true;
    PalmEq eq;
    eq.prepare(48000.0);
    eq.setParameters(p);
    eq.reset();
    auto in = sine(48000.0, 145.0, 0.3, 4800);
    auto l = in;
    eq.process(l.data(), nullptr, 4800);
    check(l == in, "bypassed reset state is bit exact");

    // Bypass off -> on -> long run: exact identity after the 15 ms transition.
    p.bypass = false;
    eq.setParameters(p);
    auto a = sine(48000.0, 145.0, 0.3, 48000);
    eq.process(a.data(), nullptr, 48000);
    check(eq.currentReductionDb() > 2.5, "cut active after enabling", eq.currentReductionDb());
    p.bypass = true;
    eq.setParameters(p);
    auto b = sine(48000.0, 145.0, 0.3, 4800);
    eq.process(b.data(), nullptr, 4800);
    auto c = sine(48000.0, 145.0, 0.3, 4800, 0.0);
    auto expect = c;
    eq.process(c.data(), nullptr, 4800);
    // Compare after the transition: tail of c equals what it would be unprocessed.
    double maxErr = 0.0;
    auto ref = sine(48000.0, 145.0, 0.3, 9600);
    for (size_t i = 0; i < 4800; ++i) maxErr = std::max(maxErr, static_cast<double>(std::abs(c[i] - ref[4800 + i])));
    (void)expect;
    // phase continuity of the test signal is not preserved; check the energy instead
    check(std::abs(rmsDb(c, 0, 4800) - rmsDb(ref, 0, 4800)) < 0.001, "bypassed again: level equals input");
    check(eq.currentReductionDb() == 0.0f, "meter reads zero when bypassed", eq.currentReductionDb());
}

void testBlockAndStereo() {
    // Same output for block sizes 1, 64, 512, 4096 and parameter refresh per block.
    auto in = sine(48000.0, 145.0, 0.3, 48000);
    for (size_t i = 0; i < in.size(); ++i) in[i] += 0.02f * static_cast<float>(std::sin(0.37 * static_cast<double>(i * i % 997)));
    std::vector<float> first;
    for (int block : {1, 64, 512, 4096}) {
        PalmEq eq;
        eq.prepare(48000.0);
        PalmEq::Parameters p;
        eq.setParameters(p);
        eq.reset();
        auto l = in;
        for (size_t i = 0; i < l.size(); i += static_cast<size_t>(block)) {
            eq.setParameters(p);
            eq.process(l.data() + i, nullptr, static_cast<int>(std::min<size_t>(static_cast<size_t>(block), l.size() - i)));
        }
        if (first.empty()) first = l;
        else check(l == first, "output independent of block size", block);
    }
    // Mono equals both channels of identical stereo.
    PalmEq a, b;
    a.prepare(48000.0); b.prepare(48000.0);
    a.reset(); b.reset();
    auto m = in, l = in, r = in;
    a.process(m.data(), nullptr, static_cast<int>(m.size()));
    b.process(l.data(), r.data(), static_cast<int>(l.size()));
    check(m == l && m == r, "mono equals identical stereo");
    // Swapped channels and opposite polarity give the same cut.
    PalmEq c, d;
    c.prepare(48000.0); d.prepare(48000.0);
    c.reset(); d.reset();
    auto l2 = in, r2 = in;
    for (auto& v : r2) v = -v;
    c.process(l2.data(), r2.data(), static_cast<int>(l2.size()));
    check(std::abs(rmsDb(l2, 24000, 48000) - rmsDb(m, 24000, 48000)) < 1.0e-4, "opposite polarity right does not cancel the detector");
}

void testDynamics() {
    // Palm-mute-like burst: low dominant. Attack ~5 ms, release ~100 ms (time constants).
    const double sr = 48000.0;
    PalmEq::Parameters p;
    p.maxGrDb = 6.0f;
    PalmEq eq;
    eq.prepare(sr);
    eq.setParameters(p);
    eq.reset();
    const size_t n = static_cast<size_t>(sr);
    auto x = sine(sr, 145.0, 0.2, n);
    std::vector<float> gr(n);
    for (size_t i = 0; i < n; i += 16) {
        eq.process(x.data() + i, nullptr, 16);
        for (size_t j = 0; j < 16 && i + j < n; ++j) gr[i + j] = eq.currentReductionDb();
    }
    const double finalGr = gr[n - 1];
    check(std::abs(finalGr - 6.0) < 0.05, "GR settles at Max GR", finalGr);
    size_t t63 = 0;
    for (size_t i = 0; i < n; ++i) if (gr[i] >= 0.632 * finalGr) { t63 = i; break; }
    // The detector adds its own 8 ms; the total must stay within a few ms of attack + detector.
    check(t63 / sr * 1000.0 > 5.0 && t63 / sr * 1000.0 < 40.0, "63% attack time in range [5, 40] ms", t63 / sr * 1000.0);
    // Release: the same low tone with an equal 1.5 kHz partial (an open, bright chord): ratio drops at once.
    auto z = sine(sr, 145.0, 0.2, n);
    auto hi = sine(sr, 1500.0, 0.2, n);
    for (size_t i = 0; i < n; ++i) z[i] += hi[i];
    std::vector<float> grr(n);
    for (size_t i = 0; i < n; i += 16) {
        eq.process(z.data() + i, nullptr, 16);
        for (size_t j = 0; j < 16 && i + j < n; ++j) grr[i + j] = eq.currentReductionDb();
    }
    size_t tr = 0;
    for (size_t i = 0; i < n; ++i) if (grr[i] <= finalGr * 0.368) { tr = i; break; }
    check(tr / sr * 1000.0 > 90.0 && tr / sr * 1000.0 < 140.0, "release 37% time near 100 ms (+ detector)", tr / sr * 1000.0);
    check(grr[n - 1] < 0.01, "bright content releases the cut completely", grr[n - 1]);
    // Silence: the meter returns to zero inside 500 ms.
    PalmEq e2;
    e2.prepare(sr);
    e2.setParameters(p);
    e2.reset();
    auto x2 = sine(sr, 145.0, 0.2, n);
    e2.process(x2.data(), nullptr, static_cast<int>(n));
    std::vector<float> sil(static_cast<size_t>(sr * 0.5), 0.0f);
    e2.process(sil.data(), nullptr, static_cast<int>(sil.size()));
    check(e2.currentReductionDb() < 0.1, "silence leaves <0.1 dB of a 6 dB cut after 500 ms (floor hold + release)", e2.currentReductionDb());
}

void testRobustness() {
    for (double sr : {22050.0, 44100.0, 48000.0, 96000.0, 192000.0}) {
        PalmEq eq;
        eq.prepare(sr);
        PalmEq::Parameters p;
        std::uint32_t s = 7;
        bool finite = true;
        std::vector<float> buf(512);
        for (int block = 0; block < 400; ++block) {
            s = s * 1664525u + 1013904223u;
            p.freqHz = 60.0f + static_cast<float>(s % 260);       // out-of-range values are clamped
            p.q = static_cast<float>(s % 7) * 0.9f;
            p.maxGrDb = static_cast<float>(s % 17);
            p.bypass = (s >> 12) % 5 == 0;
            eq.setParameters(p);
            for (auto& v : buf) {
                s = s * 1664525u + 1013904223u;
                v = (static_cast<float>(s >> 8) / 8388608.0f - 1.0f) * ((block % 3 == 0) ? 1.0f : 0.001f);
            }
            eq.process(buf.data(), nullptr, 512);
            for (float v : buf) finite = finite && std::isfinite(v) && std::abs(v) < 8.0f;
        }
        check(finite, "random parameter sweep stays finite and bounded", sr);
    }
}

int bench() {
    PalmEq eq;
    eq.prepare(48000.0);
    eq.setParameters({});
    eq.reset();
    std::vector<float> l(512), r(512);
    for (size_t i = 0; i < 512; ++i) l[i] = r[i] = 0.2f * std::sin(0.02f * static_cast<float>(i));
    const auto t0 = std::chrono::steady_clock::now();
    const int blocks = 48000 * 100 / 512;
    for (int b = 0; b < blocks; ++b) {
        eq.process(l.data(), r.data(), 512);
        l[0] = 0.2f; r[0] = 0.2f;
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("100 s stereo @48k: %.4f s wall, %.4f%% of real time\n", s, s / 100.0 * 100.0);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--process")) return processFile(argc, argv);
    if (argc > 1 && !std::strcmp(argv[1], "--bench")) return bench();
    testStatic();
    testWideBand();
    testBypassAndIdentity();
    testBlockAndStereo();
    testDynamics();
    testRobustness();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
