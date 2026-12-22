// buzzrig_glitch_satellite_test — Glitch satellite (v3 stage 17): M7 grid accuracy, loop/seek, seed, block sizes,
// crossfades, Laser pitch(t), filter, stereo/bypass, preset JSON, state, editor, allocations. Exit 0 = all PASS.
// Optional argument: path for a PNG snapshot of the editor.
#include "satellite/GlitchSatelliteProcessor.h"

#include <juce_events/juce_events.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <random>
#include <string>
#include <vector>

static thread_local bool g_countAllocs = false;  // the processBlock thread only: JUCE timer / loader threads may allocate meanwhile
static std::atomic<long> g_allocs{0};
void* operator new(std::size_t n) {
    if (g_countAllocs) ++g_allocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using buzzrig::GlitchCore;
using buzzrig::satellite::GlitchSatelliteEditor;
using buzzrig::satellite::GlitchSatelliteProcessor;
using Vec = std::vector<float>;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
static std::string num(double v) { return juce::String(v, 4).toStdString(); }

static constexpr double kSr = 48000.0;

static Vec noise(size_t n, uint32_t seed = 7) {
    std::mt19937 r(seed);
    Vec v(n);
    for (auto& x : v) x = static_cast<float>(static_cast<int>(r() % 20001) - 10000) / 20000.0f;
    return v;
}
static Vec sine(size_t n, double hz, double amp = 0.5) {
    Vec v(n);
    for (size_t i = 0; i < n; ++i) v[i] = static_cast<float>(amp * std::sin(2.0 * juce::MathConstants<double>::pi * hz * i / kSr));
    return v;
}

struct Run {
    Vec l, r;
    std::vector<int64_t> onsets;
};

// Host timeline: constant or changing tempo, PPQ integrated per sample. `blockFn` returns the next block length.
struct Host {
    double startPpq = 0.0;
    double bpm = 120.0;
    int64_t tempoAt = -1;  // sample of a tempo change
    double bpm2 = 120.0;
    int64_t seekAt = -1;
    double seekTo = 0.0;
    bool loop = false, splitAtLoop = true;
    double loopStart = 0.0, loopEnd = 0.0;
    bool splitAtTempo = true;

    double tempo(int64_t n) const { return tempoAt >= 0 && n >= tempoAt ? bpm2 : bpm; }
    // ppq of sample n (no loop).
    double ppq(int64_t n) const {
        const auto seg = [this](int64_t from, int64_t to) { // beats between two samples
            const int64_t cut = tempoAt < 0 ? to : std::clamp(tempoAt, from, to);
            return (cut - from) * bpm / (60.0 * kSr) + (to - cut) * bpm2 / (60.0 * kSr);
        };
        if (seekAt >= 0 && n >= seekAt) return seekTo + seg(seekAt, n);
        return startPpq + seg(0, n);
    }
};

static Run run(const Vec& inL, const Vec& inR, const GlitchCore::Params& p, const Host& h,
               const std::function<int(int64_t)>& blockFn) {
    GlitchCore core;
    core.prepare(kSr);
    Run o{inL, inR, {}};
    const auto total = static_cast<int64_t>(inL.size());
    int64_t n = 0, seen = 0;
    double loopPpq = h.startPpq;
    while (n < total) {
        int64_t len = std::min<int64_t>(blockFn(n), total - n);
        for (int64_t edge : {h.seekAt, h.splitAtTempo ? h.tempoAt : -1})
            if (edge > n && edge < n + len) len = edge - n;
        GlitchCore::Transport t;
        t.playing = t.hasPpq = t.hasBpm = true;
        t.bpm = h.tempo(n);
        t.ppq = h.ppq(n);
        if (h.loop) {
            const double inc = t.bpm / (60.0 * kSr);
            t.looping = true;
            t.loopStart = h.loopStart;
            t.loopEnd = h.loopEnd;
            t.ppq = loopPpq;
            if (h.splitAtLoop)
                len = std::min<int64_t>(len, std::max<int64_t>(1, static_cast<int64_t>(std::ceil((h.loopEnd - loopPpq) / inc - 1e-6))));
            loopPpq += len * inc;
            if (loopPpq >= h.loopEnd - 1e-9) loopPpq -= h.loopEnd - h.loopStart;
        }
        core.process(o.l.data() + n, o.r.data() + n, static_cast<int>(len), p, t);
        if (core.onsetCount() != seen) { seen = core.onsetCount(); o.onsets.push_back(core.lastOnsetSample()); }
        n += len;
    }
    return o;
}
static std::function<int(int64_t)> fixed(int n) { return [n](int64_t) { return n; }; }

// Onsets logged with 1-sample blocks against the analytic grid: returns the largest distance in samples.
static double onsetError(const Host& h, int rate, int64_t total, size_t& count, bool& complete) {
    GlitchCore::Params p;
    p.rate = rate;
    const Vec in = noise(static_cast<size_t>(total));
    const auto o = run(in, in, p, h, fixed(1));
    const double beats = GlitchCore::stepBeats(rate);
    std::vector<int64_t> expect;
    for (int64_t n = 0; n < total; ++n) {
        const double a = std::floor((h.ppq(n) + 1e-7) / beats);
        const bool first = n == 0 ? std::abs(h.ppq(0) - a * beats) < 1e-7
                                  : a != std::floor((h.ppq(n - 1) + 1e-7) / beats) && h.ppq(n) - a * beats < 0.01;
        if (first) expect.push_back(n);
    }
    count = expect.size();
    complete = expect.size() == o.onsets.size();
    double worst = 0.0;
    for (size_t i = 0; i < std::min(expect.size(), o.onsets.size()); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(expect[i] - o.onsets[i])));
    return worst;
}

// Audio check: in the repeat steps the output must be the captured slice; find the shift that matches it.
static int audioAlignment(double bpm, int rate, float grainMs, double& matched) {
    GlitchCore::Params p;
    p.rate = rate;
    p.chaos = 0.0f;
    p.grainMs = grainMs;
    Host h;
    h.bpm = bpm;
    const double step = GlitchCore::stepBeats(rate) * 60.0 / bpm * kSr;
    const auto total = static_cast<size_t>(step * 17);
    const Vec in = noise(total);
    const auto o = run(in, in, p, h, fixed(512));
    const int fade = static_cast<int>(std::lround(0.003 * kSr));
    int worst = 0;
    matched = 1.0;
    for (int group = 0; group < 4; ++group) {
        const auto cap = static_cast<int64_t>(std::ceil(group * 4 * step - 1e-6));
        for (int s = 1; s < 4; ++s) {
            const auto b = static_cast<int64_t>(std::ceil((group * 4 + s) * step - 1e-6));
            const auto len = static_cast<int64_t>(std::llround(std::min(grainMs * 0.001 * kSr, step)));
            int best = 99;
            double bestRatio = 0.0;
            for (int shift = -20; shift <= 20; ++shift) {
                int hit = 0, all = 0;
                for (int64_t n = b + fade + 24; n < b + len - 24; ++n, ++all)
                    hit += o.l[static_cast<size_t>(n)] == in[static_cast<size_t>(cap + n - b - shift)];
                if (all > 0 && static_cast<double>(hit) / all > bestRatio) { bestRatio = static_cast<double>(hit) / all; best = shift; }
            }
            worst = std::max(worst, std::abs(best));
            matched = std::min(matched, bestRatio);
        }
    }
    return worst;
}

static double maxStep(const Vec& v) {
    double m = 0.0;
    for (size_t i = 1; i < v.size(); ++i) m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 1]));
    return m;
}
static double rms(const Vec& v, size_t a, size_t b) {
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += static_cast<double>(v[i]) * v[i];
    return std::sqrt(s / static_cast<double>(b - a));
}
// Mean frequency from rising zero crossings (linear interpolation) in [a, b).
static double freq(const Vec& v, size_t a, size_t b) {
    double first = -1.0, last = 0.0;
    int n = 0;
    for (size_t i = a + 1; i < b; ++i)
        if (v[i - 1] < 0.0f && v[i] >= 0.0f) {
            const double t = static_cast<double>(i - 1) + v[i - 1] / (v[i - 1] - v[i]);
            if (first < 0.0) first = t; else ++n;
            last = t;
        }
    return n > 0 ? n * kSr / (last - first) : 0.0;
}

static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static const char* kIds[] = {"mode", "rate", "grain_len", "pitch_drop", "chaos", "filter", "mix", "sync_daw",
                             "bypass", "free_bpm", "smooth", "seed"};
static std::string snapshot(juce::AudioProcessorValueTreeState& a) {
    std::string s;
    for (auto* id : kIds) s += std::string(id) + "=" + std::to_string(a.getRawParameterValue(id)->load()) + ";";
    return s;
}

struct TestPlayHead : juce::AudioPlayHead {
    double ppq = 0.0, bpm = 140.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo i;
        i.setIsPlaying(playing);
        i.setPpqPosition(ppq);
        i.setBpm(bpm);
        return i;
    }
};

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const Vec inL = noise(static_cast<size_t>(kSr * 4), 11), inR = noise(static_cast<size_t>(kSr * 4), 22);

    std::cout << "--- M7: grid accuracy (48 kHz, onset error in samples) ---\n";
    {
        const char* rates[] = {"1/4", "1/8", "1/16", "1/16T", "1/32"};
        for (double bpm : {60.0, 120.0, 180.0, 137.3})
            for (int rate = 0; rate < 5; ++rate) {
                Host h;
                h.bpm = bpm;
                size_t n = 0;
                bool all = false;
                const double e = onsetError(h, rate, static_cast<int64_t>(kSr * 6), n, all);
                check(all && e <= 1.0, "onsets " + num(bpm) + " BPM " + rates[rate],
                      "max " + num(e) + " smp, " + std::to_string(n) + " steps");
            }
        for (double start : {1.37, 7.999, -1.0}) {
            Host h;
            h.startPpq = start;
            size_t n = 0;
            bool all = false;
            const double e = onsetError(h, 2, static_cast<int64_t>(kSr * 3), n, all);
            check(all && e <= 1.0, "start off the bar, ppq " + num(start), "max " + num(e) + " smp, " + std::to_string(n) + " steps");
        }
        Host h;
        h.tempoAt = 50000;
        h.bpm2 = 173.0;
        size_t n = 0;
        bool all = false;
        double e = onsetError(h, 3, static_cast<int64_t>(kSr * 4), n, all);
        check(all && e <= 1.0, "tempo change 120 -> 173 inside a phrase (block edge), triplets",
              "max " + num(e) + " smp, " + std::to_string(n) + " steps");

        // Block-only tempo: the change falls inside a 512-sample block, the host reports one tempo per block.
        h.splitAtTempo = false;
        h.tempoAt = 51750; // just before the step boundary due at sample ~52000 inside block [51712, 52224)
        GlitchCore::Params p;
        p.rate = 3;
        const auto o = run(inL, inR, p, h, fixed(512));
        double worst = 0.0;
        for (auto on : o.onsets) {
            const double beats = GlitchCore::stepBeats(3);
            const double k = std::round(h.ppq(on) / beats);
            worst = std::max(worst, std::abs(h.ppq(on) - k * beats) * 60.0 / h.tempo(on) * kSr);
        }
        std::cout << "INFO  tempo change mid-block 512, block-only tempo: max onset error " << num(worst) << " smp\n";

        for (double bpm : {60.0, 120.0, 180.0})
            for (int rate : {2, 3}) {
                double matched = 0.0;
                const int shift = audioAlignment(bpm, rate, 500.0f, matched);
                check(shift <= 1 && matched > 0.999, "audio: repeats equal the captured slice " + num(bpm) + " BPM rate " + std::to_string(rate),
                      "shift " + std::to_string(shift) + " smp, match " + num(matched));
            }
        // Grain length: 45 ms loop inside a 1/4 step -> output period 2160 samples.
        GlitchCore::Params g;
        g.rate = 0;
        g.chaos = 0;
        g.grainMs = 45;
        const auto og = run(inL, inR, g, Host{}, fixed(480));
        int same = 0, total = 0;
        for (size_t i = 2160 + 200; i < 4000; ++i, ++total) same += og.l[i] == og.l[i + 2160];
        check(same == total, "grain length 45 ms: loop period 2160 samples", std::to_string(same) + "/" + std::to_string(total));
    }

    std::cout << "--- loop / seek / stop ---\n";
    {
        GlitchCore::Params p;
        p.chaos = 60;
        for (int mode = 0; mode < 3; ++mode) {
            p.mode = mode;
            Host h;
            h.seekAt = 70001;
            h.seekTo = 33.1;
            Vec otherL = inL, otherR = inR;
            const Vec alt = noise(static_cast<size_t>(h.seekAt), 99);
            std::copy(alt.begin(), alt.end(), otherL.begin());
            std::copy(alt.begin(), alt.end(), otherR.begin());
            const auto a = run(inL, inR, p, h, fixed(512));
            const auto b = run(otherL, otherR, p, h, fixed(512));
            size_t diff = 0;
            for (size_t i = static_cast<size_t>(h.seekAt) + 144; i < inL.size(); ++i) diff += a.l[i] != b.l[i] || a.r[i] != b.r[i];
            check(diff == 0, "seek drops old grains, mode " + std::to_string(mode) + " (nothing from before the seek after the 3 ms declick)",
                  std::to_string(diff) + " differing samples");
        }
        // Loop of one bar at 120 BPM = 96000 samples: two passes over identical input must sound identical.
        for (int mode = 0; mode < 3; ++mode) {
            p.mode = mode;
            Host h;
            h.loop = true;
            h.loopStart = 4.0;
            h.loopEnd = 8.0;
            h.startPpq = 4.0;
            Vec l = noise(96000, 5);
            Vec twice = l;
            twice.insert(twice.end(), l.begin(), l.end());
            twice.insert(twice.end(), l.begin(), l.end());
            const auto split = run(twice, twice, p, h, fixed(512));
            h.splitAtLoop = false;
            const auto whole = run(twice, twice, p, h, fixed(512));
            size_t d = 0, ds = 0;
            for (size_t i = 144; i < 96000; ++i) d += split.l[96000 + i] != split.l[192000 + i];
            for (size_t i = 0; i < twice.size(); ++i) ds += std::abs(split.l[i] - whole.l[i]) > 0.0f;
            check(d == 0, "loop: every pass is identical, mode " + std::to_string(mode), std::to_string(d) + " differing samples");
            check(ds == 0, "loop end inside a block == host splitting the block, mode " + std::to_string(mode), std::to_string(ds));
        }
    }

    std::cout << "--- seed / block sizes / repeatability ---\n";
    {
        Host h;
        h.startPpq = 0.73;
        h.tempoAt = 100000;
        h.bpm2 = 150.0;
        for (int mode = 0; mode < 3; ++mode) {
            GlitchCore::Params p;
            p.mode = mode;
            p.chaos = 80;
            p.rate = 3;
            p.seed = 1234;
            p.filter = -30;
            p.mix = 70;
            p.pitchDrop = mode == 2 ? 7.0f : -12.0f;
            const auto ref = run(inL, inR, p, h, fixed(512));
            const auto again = run(inL, inR, p, h, fixed(512));
            check(ref.l == again.l && ref.r == again.r, "same seed, repeated render is bit-identical, mode " + std::to_string(mode));
            size_t bad = 0;
            for (int bs : {1, 32, 64, 480, 4096, 0}) {
                std::mt19937 r(3);
                const auto o = run(inL, inR, p, h, bs > 0 ? fixed(bs) : std::function<int(int64_t)>([&r](int64_t) { return 1 + static_cast<int>(r() % 1500); }));
                for (size_t i = 0; i < o.l.size(); ++i) bad += std::abs(o.l[i] - ref.l[i]) > 1.0e-6f || std::abs(o.r[i] - ref.r[i]) > 1.0e-6f;
            }
            check(bad == 0, "blocks 1/32/64/480/4096/random == 512, mode " + std::to_string(mode), std::to_string(bad) + " differing samples");
            p.seed = 1235;
            const auto other = run(inL, inR, p, h, fixed(512));
            check(other.l != ref.l, "another seed changes the output, mode " + std::to_string(mode));
        }
    }

    std::cout << "--- crossfades, Laser, filter, stereo, mix/bypass ---\n";
    {
        const Vec s = sine(static_cast<size_t>(kSr * 4), 110.0);
        const double base = maxStep(s);
        for (int mode = 0; mode < 3; ++mode)
            for (float smooth : {2.0f, 5.0f}) {
                GlitchCore::Params p;
                p.mode = mode;
                p.chaos = 100;
                p.rate = 4;
                p.smoothMs = smooth;
                p.grainMs = 37;
                const auto o = run(s, s, p, Host{}, fixed(512));
                const double fadeBound = base + 1.0 / (smooth * 0.001 * kSr); // full-scale difference of 2 * 0.5
                check(maxStep(o.l) <= (mode == 2 ? 4.0 * base + fadeBound : fadeBound) * 1.05,
                      "no hard cuts, mode " + std::to_string(mode) + " smooth " + num(smooth) + " ms",
                      "max sample step " + num(maxStep(o.l)) + ", sine " + num(base) + ", bound " + num(fadeBound));
            }

        const Vec tone = sine(static_cast<size_t>(kSr * 2), 1000.0);
        for (float drop : {-12.0f, -24.0f, 12.0f}) {
            GlitchCore::Params p;
            p.mode = GlitchCore::Laser;
            p.rate = 0;
            p.grainMs = 200;
            p.chaos = 0;
            p.pitchDrop = drop;
            const auto o = run(tone, tone, p, Host{}, fixed(512));
            const size_t t0 = static_cast<size_t>(kSr); // step starting at 1.0 s
            std::string row;
            bool ok = true;
            for (double ms : {20.0, 100.0, 180.0, 350.0}) {
                const size_t c = t0 + static_cast<size_t>(ms * 48);
                const double f = freq(o.l, c - 480, c + 480);
                const double want = 1000.0 * std::pow(2.0, drop / 12.0 * std::min(1.0, ms / 200.0));
                const double cents = 1200.0 * std::log2(f / want);
                ok = ok && std::abs(cents) < 40.0;
                row += num(ms) + "ms " + num(f) + "Hz(" + num(cents) + "c) ";
            }
            check(ok, "Laser pitch(t), drop " + num(drop) + " st over 200 ms from 1 kHz", row);
        }

        const auto gain = [](float filter, double hz) {
            GlitchCore::Params p;
            p.chaos = 0;
            p.filter = filter;
            p.rate = 0;
            p.grainMs = 500;
            const Vec x = sine(24000, hz);
            const auto o = run(x, x, p, Host{}, fixed(512)); // first quarter note = live capture through the filter
            return 20.0 * std::log10(rms(o.l, 12000, 23000) / rms(x, 12000, 23000));
        };
        for (float f : {-100.0f, -50.0f, 0.0f, 50.0f, 100.0f}) {
            std::cout << "INFO  filter " << num(f) << " %: gain dB";
            for (double hz : {100.0, 200.0, 1000.0, 2000.0, 5000.0, 10000.0}) std::cout << "  " << hz << " Hz " << num(gain(f, hz));
            std::cout << "\n";
        }
        check(std::abs(gain(-100, 200) + 3.0) < 0.5 && gain(-100, 2000) < -35, "Filter -100 %: low-pass -3 dB at 200 Hz");
        check(std::abs(gain(100, 5000) + 3.0) < 0.5 && gain(100, 500) < -35, "Filter +100 %: high-pass -3 dB at 5 kHz");
        {
            GlitchCore::Params p;
            p.chaos = 0;
            p.rate = 0;
            p.grainMs = 500;
            const auto o = run(inL, inR, p, Host{}, fixed(512));
            size_t diff = 0;
            for (size_t i = 0; i < 23000; ++i) diff += o.l[i] != inL[i] || o.r[i] != inR[i];
            check(diff == 0, "Filter 0 %, capture step: input passes bit-exact, L and R stay independent", std::to_string(diff));
        }
        for (int variant = 0; variant < 2; ++variant) {
            GlitchCore::Params p;
            p.chaos = 90;
            (variant == 0 ? p.mix : p.filter) = 0;
            p.bypass = variant == 1;
            const auto o = run(inL, inR, p, Host{}, fixed(512));
            check(o.l == inL && o.r == inR, variant == 0 ? "Mix 0 %: output == input bit-exact" : "Bypass: output == input bit-exact");
        }
        {
            // Re-engage after bypass: material recorded while bypassed must not come back.
            GlitchCore a, b;
            a.prepare(kSr);
            b.prepare(kSr);
            Vec x = inL, y = inL;
            const Vec alt = noise(60000, 77);
            std::copy(alt.begin(), alt.end(), y.begin());
            GlitchCore::Params p;
            p.mode = GlitchCore::Texture;
            p.chaos = 100;
            for (size_t n = 0; n < x.size(); n += 500) {
                p.bypass = n < 60000;
                GlitchCore::Transport t;
                t.playing = t.hasPpq = t.hasBpm = true;
                t.ppq = static_cast<double>(n) / 24000.0;
                a.process(x.data() + n, nullptr, 500, p, t);
                b.process(y.data() + n, nullptr, 500, p, t);
            }
            size_t diff = 0;
            for (size_t i = 60000; i < x.size(); ++i) diff += x[i] != y[i];
            check(diff == 0, "bypass stops recording: nothing captured while bypassed returns (mono)", std::to_string(diff));
        }
        {
            // Internal clock: DAW Sync off uses Free BPM; no host position falls back to it too.
            GlitchCore core;
            core.prepare(kSr);
            GlitchCore::Params p;
            p.syncDaw = false;
            p.freeBpm = 90;
            Vec x = inL;
            std::vector<int64_t> on;
            int64_t seen = 0;
            for (size_t n = 0; n < 96000; ++n) {
                core.process(x.data() + n, nullptr, 1, p, {});
                if (core.onsetCount() != seen) { seen = core.onsetCount(); on.push_back(static_cast<int64_t>(n)); }
            }
            double worst = 0;
            for (size_t i = 0; i < on.size(); ++i) worst = std::max(worst, std::abs(on[i] - static_cast<double>(i) * 8000.0));
            check(on.size() == 12 && worst <= 1.0, "Free BPM 90 1/16: 8000-sample grid", "max " + num(worst) + " smp, " + std::to_string(on.size()) + " steps");
        }
    }

    std::cout << "--- plugin: shape, preset JSON, state, editor, allocations ---\n";
    {
        GlitchSatelliteProcessor p;
        auto& a = p.getValueTreeState();
        check(p.getLatencySamples() == 0 && p.getTailLengthSeconds() > 0, "PDC 0, non-zero tail");
        check(p.getBypassParameter() == a.getParameter("bypass"), "host bypass parameter");
        const auto dp = p.currentParams();
        check(std::abs(dp.freeBpm - 120.0f) < 1e-3f && dp.rate == 2 && std::abs(dp.grainMs - 45.0f) < 1e-3f
                  && std::abs(dp.chaos - 30.0f) < 1e-3f && dp.seed == 1,
              "defaults: rate 1/16, grain 45, chaos 30, Free BPM 120, seed 1",
              num(dp.freeBpm) + "/" + num(dp.rate) + "/" + num(dp.grainMs) + "/" + juce::String(dp.chaos, 8).toStdString() + "/" + std::to_string(dp.seed));
        bool hints = true;
        for (auto* id : kIds) hints = hints && a.getParameter(id) != nullptr && a.getParameter(id)->getVersionHint() == 1;
        check(hints && p.getParameters().size() == 12, "12 parameters with versionHint 1");

        const double custom[] = {2, 3, 123, 7, 81, -35, 66, 0, 1, 97.5, 4.5, 4321};
        for (size_t i = 0; i < 12; ++i) setPlain(a, kIds[i], custom[i]);
        const auto json = p.exportPresetJson();
        GlitchSatelliteProcessor q;
        std::string err;
        check(q.importPresetJson(json, err) && snapshot(q.getValueTreeState()) == snapshot(a) && q.exportPresetJson() == json,
              "preset export -> import -> export is identical", err);
        const auto before = snapshot(a);
        const char* bad[] = {
            R"({"schemaVersion":1,"module":"chug","params":{},"assets":[]})",
            R"({"schemaVersion":2,"module":"glitch","params":{},"assets":[]})",
            R"({"schemaVersion":1,"module":"glitch","params":{"mix":10,"rate":"1/64"},"assets":[]})",
            R"({"schemaVersion":1,"module":"glitch","params":{"mix":10,"free_bpm":300},"assets":[]})",
            R"({"schemaVersion":1,"module":"glitch","params":{"mix":NaN},"assets":[]})",
            "not json"};
        bool rejected = true;
        for (auto* j : bad) rejected = rejected && ! p.importPresetJson(j, err) && ! err.empty() && snapshot(a) == before;
        check(rejected, "foreign / newer / bad enum / range / NaN / non-JSON cards rejected, nothing applied");

        juce::MemoryBlock s1, s2;
        p.getStateInformation(s1);
        GlitchSatelliteProcessor r;
        r.setStateInformation(s1.getData(), static_cast<int>(s1.getSize()));
        r.getStateInformation(s2);
        check(snapshot(r.getValueTreeState()) == before && s1 == s2, "state save -> open -> save is byte-identical (seed included)",
              std::to_string(s1.getSize()) + " bytes");
        r.setStateInformation("garbage", 7);
        check(snapshot(r.getValueTreeState()) == before, "garbage state ignored");
    }
    {
        GlitchSatelliteProcessor p;
        auto& a = p.getValueTreeState();
        TestPlayHead head;
        p.setPlayHead(&head);
        p.setPlayConfigDetails(2, 2, kSr, 512);
        p.prepareToPlay(kSr, 512);
        juce::AudioBuffer<float> buf(2, 4096);
        juce::MidiBuffer midi;
        std::mt19937 r(1);
        bool finite = true;
        double worstMs = 0.0;
        g_allocs = 0;
        for (int block = 0; block < 3000; ++block) {
            if (block % 100 == 0) {
                setPlain(a, "mode", (block / 100) % 3);
                setPlain(a, "rate", (block / 300) % 5);
                setPlain(a, "filter", static_cast<int>(r() % 201) - 100);
                setPlain(a, "pitch_drop", static_cast<int>(r() % 49) - 24);
                setPlain(a, "grain_len", 10 + static_cast<int>(r() % 491));
                setPlain(a, "bypass", block % 700 == 0 && block > 0);
                head.playing = block % 900 != 800;
            }
            if (block % 501 == 500) head.ppq = static_cast<double>(r() % 64);
            const int n = 1 + static_cast<int>(r() % 4096);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) buf.setSample(c, i, static_cast<float>(static_cast<int>(r() % 2001) - 1000) / 2000.0f);
            juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, n);
            const auto t0 = std::chrono::steady_clock::now();
            g_countAllocs = true;
            p.processBlock(view, midi);
            g_countAllocs = false;
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            worstMs = std::max(worstMs, ms / (1000.0 * n / kSr));
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) finite = finite && std::isfinite(view.getSample(c, i)) && std::abs(view.getSample(c, i)) < 8.0f;
            head.ppq += n * head.bpm / (60.0 * kSr);
        }
        check(g_allocs.load() == 0, "0 allocations in processBlock (3000 blocks, all modes, random sizes)", std::to_string(g_allocs.load()));
        check(finite, "output finite and bounded under parameter/transport changes");
        std::cout << "INFO  worst callback / block duration: " << num(worstMs) << "\n";

        std::unique_ptr<juce::AudioProcessorEditor> base(p.createEditor());
        auto* ed = dynamic_cast<GlitchSatelliteEditor*>(base.get());
        check(ed != nullptr && ed->getWidth() > 0, "editor constructs");
        if (ed != nullptr) {
            ed->selectPreset(0);
            check(ed->modeOn(0) && ! ed->freeBpmEnabled(), "preset 1: Stutter selected, Free BPM disabled while synced",
                  "rate text '" + ed->knobText(0).toStdString() + "'");
            check(ed->knobText(0).startsWith("1/16"), "Rate shows the division");
            ed->selectPreset(2);
            check(ed->modeOn(2), "preset 3: Laser selected");
            if (argc > 1 && juce::String::fromUTF8(argv[1]).endsWithIgnoreCase(".png")) {
                juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
                out.deleteFile();
                juce::FileOutputStream stream(out);
                juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds()), stream);
            }
        }
    }

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
