// 23-trance-gate: TransportDelay (HostTransport.h). An effect fed with audio delayed by L samples and given the
// compensated transport has to produce the undelayed output, delayed by L samples.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_transport_delay_test.cpp -o buzzrig_transport_delay_test
#include "buzzrig/dsp/HostTransport.h"
#include "buzzrig/dsp/TranceGate.h"
#include "buzzrig/dsp/Tremolo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <numbers>
#include <string>
#include <vector>

using buzzrig::HostTransport;
using buzzrig::TranceGate;
using buzzrig::TransportDelay;
using buzzrig::Tremolo;

static thread_local long gAllocs = 0;
static thread_local bool gCount = false;
void* operator new(std::size_t n) {
    if (gCount) ++gAllocs;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {
int failures = 0, checks = 0;
void check(bool ok, const std::string& what, double v = 0.0) {
    ++checks;
    if (!ok) { if (++failures <= 30) std::printf("FAIL %s (%.9g)\n", what.c_str(), v); }
}
std::string str(double v) { char b[32]; std::snprintf(b, sizeof b, "%g", v); return b; }

constexpr double kSr = 48000.0;

struct Scenario {
    const char* name = "";
    double start = 0.37;                    // ppq of sample 0
    double bpm = 120.0, bpm2 = 0.0;         // bpm2: tempo from sample changeAt on
    int changeAt = -1;
    int seekAt = -1;                        // jump to seekTo at this sample
    double seekTo = 0.0;
    bool loop = false, split = false;       // split: the host also cuts the block at the loop end
    double loopStart = 0.0, loopEnd = 0.0;
};

struct Block { int pos, n; HostTransport t; };

// Host model: true position of every input sample and the block list.
struct Timeline {
    std::vector<double> truth;
    std::vector<Block> blocks;
};

Timeline makeTimeline(const Scenario& s, int total, int blockSize) {
    Timeline tl;
    tl.truth.resize(static_cast<size_t>(total));
    const double len = s.loopEnd - s.loopStart;
    double origin = s.start, inc = s.bpm / (60.0 * kSr);
    int originAt = 0, passes = 0;
    bool wrapping = s.loop && s.start < s.loopEnd;
    std::vector<int> cuts;
    for (int i = 0; i < total; ++i) {
        if (i == s.changeAt) { origin += (i - originAt) * inc; originAt = i; inc = s.bpm2 / (60.0 * kSr); }
        if (i == s.seekAt) {
            origin = s.seekTo; originAt = i; passes = 0;
            wrapping = s.loop && s.seekTo < s.loopEnd;
            cuts.push_back(i);
        }
        double p = origin + (i - originAt) * inc - passes * len;
        if (wrapping)
            while (p >= s.loopEnd - 1.0e-9) { p -= len; ++passes; if (s.split) cuts.push_back(i); }
        tl.truth[static_cast<size_t>(i)] = p;
    }
    size_t cut = 0;
    for (int pos = 0; pos < total;) {
        int n = std::min(blockSize - pos % blockSize, total - pos);
        while (cut < cuts.size() && cuts[cut] <= pos) ++cut;
        if (cut < cuts.size()) n = std::min(n, cuts[cut] - pos);
        HostTransport t;
        t.playing = t.hasPpq = t.hasBpm = true;
        t.bpm = s.changeAt >= 0 && pos >= s.changeAt ? s.bpm2 : s.bpm;
        t.ppq = tl.truth[static_cast<size_t>(pos)];
        t.looping = s.loop;
        t.loopStart = s.loopStart;
        t.loopEnd = s.loopEnd;
        tl.blocks.push_back({pos, n, t});
        pos += n;
    }
    return tl;
}

TranceGate::Params gateParams() {
    TranceGate::Params p;
    p.on = true;
    p.rate = TranceGate::ThirtySecond;
    p.attackMs = p.releaseMs = 2.0f;
    p.swing = 40.0f;
    for (int i = 0; i < 32; ++i) p.level[i] = (i & 1) ? 0.25f : (i % 4 == 0 ? 1.0f : 0.6f);
    return p;
}

Tremolo::Params tremParams(int variant) {
    Tremolo::Params p;
    p.on = true;
    p.hostSync = true;
    p.noteBeats = 0.25f;
    p.depth = 100.0f;
    p.mode = variant == 1 ? Tremolo::Harmonic : Tremolo::Standard;
    p.shape = variant == 0 ? Tremolo::Square : variant == 1 ? Tremolo::Sine : Tremolo::Saw;
    return p;
}

// Runs one effect. latency < 0: the reference, plain transport.
template <typename Fn>
std::vector<float> render(const Timeline& tl, const std::vector<float>& in, int latency, Fn&& process) {
    std::vector<float> x(in.size(), 0.0f);
    const int lat = std::max(0, latency);
    for (size_t i = static_cast<size_t>(lat); i < in.size(); ++i) x[i] = in[i - static_cast<size_t>(lat)];
    TransportDelay delay;
    delay.prepare(kSr);
    for (const auto& b : tl.blocks) {
        HostTransport t = b.t;
        if (latency >= 0) t = delay.apply(t, latency, b.n);
        process(x.data() + b.pos, b.n, t);
    }
    return x;
}

// Onsets of the gain movement on a DC input of 1.
std::vector<int> onsets(const std::vector<float>& y, int from) {
    std::vector<int> r;
    for (int i = std::max(2, from); i < static_cast<int>(y.size()); ++i)
        if (y[static_cast<size_t>(i)] != y[static_cast<size_t>(i - 1)] && y[static_cast<size_t>(i - 1)] == y[static_cast<size_t>(i - 2)])
            r.push_back(i);
    return r;
}

struct Worst { double pos = 0.0, gate = 0.0, trem = 0.0, tremShort = 0.0; int onset = 0, onsetCount = 0; } worst;

void compare(const Scenario& s, int latency, int blockSize) {
    const int total = 72000, settle = 1024; // 1.5 s; settle > gate ramp (96) and tremolo fade (480)
    const Timeline tl = makeTimeline(s, total, blockSize);
    const std::string tag = std::string(s.name) + " bpm " + str(s.bpm) + " L " + str(latency) + " block " + str(blockSize);

    // Samples where the delayed run cannot match by definition: the start and L samples after a seek.
    auto valid = [&](int n) {
        if (n < latency + settle) return false;
        return ! (s.seekAt >= 0 && n >= s.seekAt && n < s.seekAt + latency + settle);
    };

    // 1. The position itself, in samples of the current tempo.
    {
        TransportDelay delay;
        delay.prepare(kSr);
        double err = 0.0;
        for (const auto& b : tl.blocks) {
            const HostTransport t = delay.apply(b.t, latency, b.n);
            if (! valid(b.pos)) continue;
            err = std::max(err, std::abs(t.ppq - tl.truth[static_cast<size_t>(b.pos - latency)]) * 60.0 * kSr / s.bpm);
        }
        { check(err < 1.0e-5, "position " + tag, err); worst.pos = std::max(worst.pos, err); }
    }

    // 2. Trance Gate, DC input: the output is the gain.
    const std::vector<float> dc(static_cast<size_t>(total), 1.0f);
    auto gate = [&](int lat) {
        TranceGate g;
        g.prepare(kSr);
        const auto p = gateParams();
        return render(tl, dc, lat, [&](float* d, int n, const HostTransport& t) { g.process(d, nullptr, nullptr, n, p, t); });
    };
    const auto g0 = gate(-1), g1 = gate(latency);
    if (latency == 0) check(g0 == g1, "gate L = 0 is the plain transport, " + tag);
    double gd = 0.0;
    for (int n = latency; n < total; ++n)
        if (valid(n)) gd = std::max(gd, std::abs(double(g1[static_cast<size_t>(n)]) - g0[static_cast<size_t>(n - latency)]));
    std::vector<float> shifted(static_cast<size_t>(total), 1.0f);
    for (int n = latency; n < total; ++n) shifted[static_cast<size_t>(n)] = g0[static_cast<size_t>(n - latency)];
    auto keep = [&](std::vector<int> v) {
        std::erase_if(v, [&](int n) { return ! valid(n); });
        return v;
    };
    const auto a = keep(onsets(shifted, latency)), b = keep(onsets(g1, latency));
    {
        check(gd == 0.0, "gate bit-identical " + tag, gd);
        // A loop shorter than a step has one level and so no onsets.
        check(a == b && (! a.empty() || (s.loop && s.loopEnd - s.loopStart < 0.125)), "gate onsets " + tag, static_cast<double>(a.size()));
        worst.gate = std::max(worst.gate, gd);
        worst.onsetCount += static_cast<int>(a.size());
        for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) worst.onset = std::max(worst.onset, std::abs(a[i] - b[i]));
    }

    // 3. Tremolo, three variants, sine input.
    std::vector<float> sine(static_cast<size_t>(total));
    for (int i = 0; i < total; ++i) sine[static_cast<size_t>(i)] = 0.8f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 997.0 * i / kSr));
    for (int v = 0; v < 3; ++v) {
        auto trem = [&](int lat) {
            Tremolo fx;
            fx.prepare(kSr);
            const auto p = tremParams(v);
            return render(tl, sine, lat, [&](float* d, int n, const HostTransport& t) { fx.process(d, nullptr, n, p, t); });
        };
        const auto y0 = trem(-1), y1 = trem(latency);
        double d = 0.0;
        // Harmonic has a filter state; it is the same signal delayed, so no extra settling is needed.
        for (int n = latency; n < total; ++n)
            if (valid(n)) d = std::max(d, std::abs(double(y1[static_cast<size_t>(n)]) - y0[static_cast<size_t>(n - latency)]));
        // Known core limit, not the compensation: with several wraps inside one block Tremolo can put a wrap sample
        // at loopEnd instead of loopStart (the reference itself is then not periodic). Measured, not judged.
        const bool coreLimit = s.loop && (s.loopEnd - s.loopStart) * 60.0 * kSr / s.bpm < blockSize;
        if (coreLimit) worst.tremShort = std::max(worst.tremShort, d);
        else { check(d < 1.0e-6, "tremolo " + str(v) + " " + tag, d); worst.trem = std::max(worst.trem, d); }
    }
}

std::vector<Scenario> scenarios(double bpm) {
    const double q = bpm / (60.0 * kSr); // quarter notes per sample
    std::vector<Scenario> v;
    v.push_back({.name = "off-beat start", .start = 3.37, .bpm = bpm});
    v.push_back({.name = "negative start", .start = -0.61, .bpm = bpm});
    v.push_back({.name = "loop, whole samples", .start = 4.0, .bpm = bpm, .loop = true, .loopStart = 4.0, .loopEnd = 4.0 + 12000 * q});
    v.push_back({.name = "loop, fractional", .start = 4.11, .bpm = bpm, .loop = true, .loopStart = 4.11, .loopEnd = 4.89});
    v.push_back({.name = "loop, host splits", .start = 4.11, .bpm = bpm, .loop = true, .split = true, .loopStart = 4.11, .loopEnd = 4.89});
    v.push_back({.name = "loop entered from the left", .start = 3.2, .bpm = bpm, .loop = true, .loopStart = 4.0, .loopEnd = 4.7});
    v.push_back({.name = "start just after loopStart", .start = 4.001, .bpm = bpm, .loop = true, .loopStart = 4.0, .loopEnd = 6.0});
    v.push_back({.name = "loop shorter than L", .start = 4.0, .bpm = bpm, .loop = true, .loopStart = 4.0, .loopEnd = 4.0 + 700 * q});
    v.push_back({.name = "playback beyond the loop", .start = 9.3, .bpm = bpm, .loop = true, .loopStart = 4.0, .loopEnd = 5.0});
    v.push_back({.name = "seek back", .start = 8.3, .bpm = bpm, .seekAt = 32768, .seekTo = 1.15});
    v.push_back({.name = "seek to loopStart", .start = 4.6, .bpm = bpm, .seekAt = 16384, .seekTo = 4.0, .loop = true, .loopStart = 4.0, .loopEnd = 6.0});
    return v;
}

// Tempo change at a block boundary: exact when the delayed boundary also lands on one.
void tempo() {
    std::printf("tempo change at sample 32768, gate onset error in samples (max over the run):\n");
    for (const double to : {121.0, 180.0, 60.0})
        for (const int latency : {0, 58, 2048})
            for (const int blockSize : {1, 64, 512, 4096}) {
                Scenario s{.name = "tempo", .start = 0.37, .bpm = 120.0, .bpm2 = to, .changeAt = 32768};
                const int total = 72000;
                const Timeline tl = makeTimeline(s, total, blockSize);
                const std::vector<float> dc(static_cast<size_t>(total), 1.0f);
                auto run = [&](const Timeline& line, int lat) {
                    TranceGate g;
                    g.prepare(kSr);
                    const auto p = gateParams();
                    return render(line, dc, lat, [&](float* d, int n, const HostTransport& t) { g.process(d, nullptr, nullptr, n, p, t); });
                };
                // Ideal reference: one-sample blocks, so the core follows the change exactly.
                const auto ideal = run(makeTimeline(s, total, 1), -1);
                std::vector<float> shifted(static_cast<size_t>(total), 1.0f);
                for (int n = latency; n < total; ++n) shifted[static_cast<size_t>(n)] = ideal[static_cast<size_t>(n - latency)];
                auto error = [&](const std::vector<float>& y) {
                    const auto a = onsets(shifted, latency + 1024), b = onsets(y, latency + 1024);
                    int worstShift = 0;
                    for (const int n : b) {
                        int best = 1 << 30;
                        for (const int m : a) best = std::min(best, std::abs(n - m));
                        worstShift = std::max(worstShift, best);
                    }
                    return worstShift;
                };
                const int e = error(run(tl, latency));
                const double ratio = std::max(to, 120.0) / std::min(to, 120.0);
                check(e <= blockSize * (ratio - 1.0) + 1.0, "tempo error bound " + str(to) + " L " + str(latency), e);
                if (latency % blockSize == 0) check(e == 0, "tempo 120 -> " + str(to) + " L " + str(latency) + " block " + str(blockSize), e);
                std::printf("  120->%g L %d block %d: %d\n", to, latency, blockSize, e);

                // Positions at block starts are exact for every L and block size.
                TransportDelay delay;
                delay.prepare(kSr);
                double err = 0.0;
                for (const auto& b : tl.blocks) {
                    const auto t = delay.apply(b.t, latency, b.n);
                    if (b.pos >= latency)
                        err = std::max(err, std::abs(t.ppq - tl.truth[static_cast<size_t>(b.pos - latency)]) * 60.0 * kSr / 120.0);
                }
                check(err < 1.0e-5, "tempo position " + str(to) + " L " + str(latency) + " block " + str(blockSize), err);
            }
}

void latencyChanges() {
    for (const int blockSize : {1, 64, 512}) {
        Scenario s{.name = "L changes", .start = 4.11, .bpm = 137.3, .loop = true, .loopStart = 4.11, .loopEnd = 4.89};
        const Timeline tl = makeTimeline(s, 72000, blockSize);
        TransportDelay delay;
        delay.prepare(kSr);
        double err = 0.0;
        int i = 0;
        for (const auto& b : tl.blocks) {
            const int latency = (i++ % 3 == 0) ? 2048 : (i % 3 == 0 ? 58 : 0);
            const auto t = delay.apply(b.t, latency, b.n);
            if (b.pos >= 2048)
                err = std::max(err, std::abs(t.ppq - tl.truth[static_cast<size_t>(b.pos - latency)]) * 60.0 * kSr / 137.3);
        }
        check(err < 1.0e-5, "latency changing between blocks, block " + str(blockSize), err);
    }
}

bool same(const HostTransport& a, const HostTransport& b) {
    auto eq = [](double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); };
    return a.playing == b.playing && a.hasPpq == b.hasPpq && eq(a.ppq, b.ppq) && a.hasBpm == b.hasBpm && eq(a.bpm, b.bpm)
           && a.looping == b.looping && eq(a.loopStart, b.loopStart) && eq(a.loopEnd, b.loopEnd);
}

void passThrough() {
    HostTransport ok;
    ok.playing = ok.hasPpq = ok.hasBpm = true;
    ok.ppq = 5.0;
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    TransportDelay d;
    d.prepare(kSr);
    auto bad = [&](auto mutate, const char* what) {
        HostTransport t = ok;
        mutate(t);
        check(same(d.apply(t, 2048, 64), t), std::string("pass through: ") + what);
    };
    bad([](HostTransport& t) { t.playing = false; }, "stopped");
    bad([](HostTransport& t) { t.hasPpq = false; }, "no ppq");
    bad([](HostTransport& t) { t.hasBpm = false; }, "no bpm");
    bad([&](HostTransport& t) { t.ppq = nan; }, "NaN ppq");
    bad([&](HostTransport& t) { t.ppq = inf; }, "inf ppq");
    bad([&](HostTransport& t) { t.ppq = 1.0e13; }, "huge ppq");
    bad([&](HostTransport& t) { t.bpm = nan; }, "NaN bpm");
    bad([](HostTransport& t) { t.bpm = 0.0; }, "bpm 0");

    d.reset();
    HostTransport t = ok;
    t.looping = true;
    t.loopStart = nan;
    t.loopEnd = 8.0;
    auto r = d.apply(t, 480, 64);
    check(std::abs(r.ppq - (5.0 - 480 * 120.0 / (60.0 * kSr))) < 1.0e-12 && ! r.looping, "invalid loop is ignored");
    d.reset();
    r = d.apply(ok, -100, 64);
    check(same(r, ok), "negative latency = 0");
    d.reset();
    r = d.apply(ok, 1 << 30, 64);
    check(std::abs(r.ppq - (5.0 - TransportDelay::kMaxLatency * 120.0 / (60.0 * kSr))) < 1.0e-9, "huge latency is clamped", r.ppq);
    d.reset();
    d.apply(ok, 100, 0);
    r = d.apply(ok, 100, -5);
    check(std::isfinite(r.ppq), "zero and negative block length");
    d.prepare(0.0);
    check(std::isfinite(d.apply(ok, 100, 64).ppq), "invalid sample rate");

    // Stop forgets the wrap: after it, a start at loopStart is not folded.
    d.prepare(kSr);
    HostTransport l = ok;
    l.looping = true;
    l.loopStart = 4.0;
    l.loopEnd = 4.0 + 64 * 120.0 / (60.0 * kSr);
    l.ppq = 4.0;
    d.apply(l, 32, 64);
    r = d.apply(l, 32, 64); // wrapped
    check(r.ppq > 4.0, "after a wrap the position is in the loop tail", r.ppq);
    HostTransport stopped = l;
    stopped.playing = false;
    d.apply(stopped, 32, 64);
    r = d.apply(l, 32, 64);
    check(r.ppq < 4.0, "after stop and start it is before loopStart", r.ppq);
}

void noAllocations() {
    TransportDelay d;
    d.prepare(kSr);
    HostTransport t;
    t.playing = t.hasPpq = t.hasBpm = t.looping = true;
    t.loopStart = 0.0;
    t.loopEnd = 1.0;
    double acc = 0.0;
    gAllocs = 0;
    gCount = true;
    for (int i = 0; i < 5000; ++i) {
        t.bpm = 100.0 + i % 50; // fills the segment ring many times
        t.ppq = std::fmod(i * 0.01, 1.0);
        acc += d.apply(t, i % 4000, 64).ppq;
    }
    gCount = false;
    check(gAllocs == 0 && std::isfinite(acc), "0 allocations in apply", static_cast<double>(gAllocs));
    std::printf("allocations: %ld\n", gAllocs);
}
} // namespace

int main() {
    int configs = 0;
    for (const double bpm : {60.0, 120.0, 137.3, 180.0})
        for (const auto& s : scenarios(bpm))
            for (const int latency : {0, 58, 2048})
                for (const int blockSize : {1, 64, 512, 4096}) { compare(s, latency, blockSize); ++configs; }
    std::printf("%d configurations: position error %.3g samples, gate max diff %.3g, onset shift %d over %d onsets, tremolo max diff %.3g "
                "(loop shorter than the block, core limit: %.3g)\n",
                configs, worst.pos, worst.gate, worst.onset, worst.onsetCount, worst.trem, worst.tremShort);
    tempo();
    latencyChanges();
    passThrough();
    noAllocations();
    std::printf("%d PASS, %d FAIL\n", checks - failures, failures);
    return failures == 0 ? 0 : 1;
}
