// 16-creative-live: output hashes (or CPU times with --bench) of the five CREATIVE cores through the calls that exist on
// both sides, so that one source builds against the base and against the candidate:
//   c++ -std=c++20 -O3 -DNDEBUG -I<tree>/src 16-creative-live-dump.cpp -o dump
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "buzzrig/dsp/BitcrusherStage.h"
#include "buzzrig/dsp/GlitchCore.h"
#include "buzzrig/dsp/GrainCloudStage.h"
#include "buzzrig/dsp/RadioLoFi.h"
#include "buzzrig/dsp/TranceGate.h"

using namespace buzzrig;

namespace {

std::vector<float> signal(double sr, int n, std::uint32_t seed) {
    std::vector<float> x(static_cast<size_t>(n));
    std::uint32_t r = seed;
    for (int i = 0; i < n; ++i) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const double t = i / sr, env = std::exp(-6.0 * (t - std::floor(t * 3.0) / 3.0));
        x[static_cast<size_t>(i)] = static_cast<float>(0.7 * env * std::sin(6.283185307179586 * 110.0 * t)
                                                       + 0.05 * (static_cast<double>(r) / 4294967296.0 - 0.5));
    }
    return x;
}

int blockLength(int mode, int k) {
    static constexpr int irregular[] = {1, 511, 64, 7, 4096, 33, 1024, 2, 300};
    return mode == 0 ? irregular[k % 9] : mode;
}

// One effect of one variant: process(left, right, n, samples before this block).
template <class Make>
void run(const char* name, int variants, Make&& make, bool bench) {
    static constexpr double rates[] = {44100.0, 48000.0, 96000.0};
    static constexpr int blocks[] = {1, 64, 512, 4096, 0};
    if (bench) {
        for (const int block : {64, 512}) {
            const int n = 48000 * 20;
            const auto src = signal(48000.0, n, 1);
            double best = 1.0e9;
            for (int repeat = 0; repeat < 7; ++repeat) {
                auto l = src, r = src;
                auto fx = make(0, 48000.0);
                const auto a = std::chrono::steady_clock::now();
                for (int at = 0; at < n; at += block) fx(l.data() + at, r.data() + at, std::min(block, n - at), at);
                best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count());
            }
            std::printf("%s block %d: %.4f %% of real time\n", name, block, best / 20.0 * 100.0);
        }
        return;
    }
    std::uint64_t hash = 1469598103934665603ull;
    long long samples = 0;
    for (int v = 0; v < variants; ++v)
        for (const double sr : rates)
            for (const int block : blocks)
                for (const bool stereo : {false, true}) {
                    const int n = static_cast<int>(sr * (block == 1 ? 0.5 : 1.5));
                    auto l = signal(sr, n, 1), r = signal(sr, n, 2);
                    auto fx = make(v, sr);
                    for (int at = 0, k = 0; at < n; ++k) {
                        const int m = std::min(blockLength(block, k), n - at);
                        fx(l.data() + at, stereo ? r.data() + at : nullptr, m, at);
                        at += m;
                    }
                    for (const auto* buffer : {&l, &r})
                        for (const float s : *buffer) {
                            std::uint32_t bits;
                            std::memcpy(&bits, &s, 4);
                            hash = (hash ^ bits) * 1099511628211ull;
                            ++samples;
                        }
                }
    std::printf("%s: %d variants, %lld samples, hash %016llx\n", name, variants, samples, static_cast<unsigned long long>(hash));
}

}  // namespace

int main(int argc, char** argv) {
    const bool bench = argc > 1 && std::string(argv[1]) == "--bench";

    run("trancegate", 16, [](int v, double sr) {
        TranceGate::Params p;
        p.on = true;
        p.rate = v % 4;
        p.steps = v / 4 % 2 ? 32 : 16;
        p.trigger = v / 8 % 2;
        p.swing = v % 3 * 30.0f;
        p.mix = v % 5 == 4 ? 40.0f : 100.0f;
        return [g = std::make_shared<TranceGate>(), p, sr](float* l, float* r, int n, int at) {
            if (at == 0) g->prepare(sr);
            HostTransport t;
            t.playing = t.hasPpq = t.hasBpm = true;
            t.bpm = 137.0;
            t.ppq = at * t.bpm / (60.0 * sr);
            g->process(l, r, nullptr, n, p, t);
        };
    }, bench);

    run("glitch", 15, [](int v, double sr) {
        GlitchCore::Params p;
        p.mode = v % 3;
        p.rate = v / 3;
        p.chaos = 80.0f;
        p.filter = v % 4 == 1 ? -40.0f : 0.0f;
        p.pitchDrop = v % 2 ? 7.0f : -12.0f;
        auto g = std::make_shared<GlitchCore>();
        g->prepare(sr);
        return [g, p, sr](float* l, float* r, int n, int at) {
            GlitchCore::Transport t;
            t.playing = t.hasPpq = t.hasBpm = true;
            t.bpm = 137.0;
            t.ppq = at * t.bpm / (60.0 * sr);
            g->process(l, r, n, p, t);
        };
    }, bench);

    run("bitcrusher", 4, [](int v, double sr) {
        BitcrusherStage::Params p;
        p.on = true;
        p.bits = 4.0f + 3.5f * v;
        p.rateHz = v % 2 ? 6000.0f : 48000.0f;
        p.mix = v == 3 ? 50.0f : 100.0f;
        auto c = std::make_shared<BitcrusherStage>();
        c->prepare(sr);
        return [c, p](float* l, float* r, int n, int) { c->process(l, r, n, p); };
    }, bench);

    run("radio", 9, [](int v, double sr) {
        RadioLoFi::Parameters p;
        p.mode = static_cast<RadioLoFi::Mode>(v % 3);
        p.noise = static_cast<RadioLoFi::Noise>(v / 3);
        p.mono = v % 2 == 0;
        p.mixPercent = v % 4 == 3 ? 60.0f : 100.0f;
        auto c = std::make_shared<RadioLoFi>();
        c->prepare(sr);
        c->setParameters(p);
        c->reset();
        return [c, p](float* l, float* r, int n, int) {
            c->setParameters(p);
            c->process(l, r, n);
        };
    }, bench);

    run("graincloud", 4, [](int v, double sr) {
        GrainCloudStage::Params p;
        p.on = true;
        p.density = v == 3 ? 80.0f : 20.0f;
        p.sizeMs = v == 3 ? 300.0f : 40.0f + 60.0f * v;
        p.spread = v * 33.0f;
        p.mix = v == 0 ? 100.0f : 45.0f;
        auto c = std::make_shared<GrainCloudStage>();
        c->prepare(sr);
        return [c, p](float* l, float* r, int n, int) { c->process(l, r, n, p); };
    }, bench);
}
