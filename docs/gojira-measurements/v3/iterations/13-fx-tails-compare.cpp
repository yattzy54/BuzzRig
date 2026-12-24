// 13-fx-tails-compare: Delay, Reverse Delay, Reverb and Shimmer of this tree against those of the base commit, bit for bit, in the
// law every old project keeps (nothing set). Random knobs, moves, switching and FREEZE; built and run by 13-fx-tails-compare.sh.
// With "freeze": the block in which FREEZE is pressed on a sounding Shimmer. With "bench": CPU of the base, of both laws, of a tail and after it.
// FREEZE is pressed only while the Shimmer sounds: an empty one behaves differently on purpose (14-shimmer-freeze).
#include "base/BuzzRigEffects.h"
#include "base/ReverbEngine.h"
#include "base/ReverseDelay.h"
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/ReverbEngine.h"
#include "buzzrig/dsp/ReverseDelay.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <vector>

using Buf = juce::AudioBuffer<float>;

struct Knobs { // 0..1 each, the drivers scale them
    bool on = true, flag = false, freeze = false;
    int mode = 0, pitch = 4;
    float a = 0.5f, b = 0.5f, c = 0.5f, d = 0.5f, mix = 0.5f, duck = 0.0f;
};
constexpr float kRatios[] = {0.5f, 1.0f, 1.33483985f, 1.49830708f, 2.0f, 4.0f};

template <typename Delay> struct DelayDriver {
    Delay core;
    void prepare(double sr) { core.prepare(sr); }
    void process(Buf& b, const Knobs& k) { core.process(b, k.on, 20.0f + 1200.0f * k.a, k.b, k.c, k.d, k.mix, k.flag, k.duck); }
};
template <typename Reverse> struct ReverseDriver {
    Reverse core;
    void prepare(double sr) { core.prepare(sr); }
    void process(Buf& b, const Knobs& k) {
        typename Reverse::Params p;
        p.on = k.on; p.timeMs = 100.0f + 900.0f * k.a; p.feedback = 95.0f * k.b; p.mix = 100.0f * k.mix;
        p.lowCutHz = 20.0f + 980.0f * k.c; p.highCutHz = 1000.0f + 15000.0f * k.d;
        core.process(b.getWritePointer(0), b.getNumChannels() > 1 ? b.getWritePointer(1) : nullptr, b.getNumSamples(), p);
    }
};
template <typename Reverb> struct ReverbDriver {
    Reverb core;
    void prepare(double sr) { core.prepare(sr, 1024); }
    void process(Buf& b, const Knobs& k) {
        core.process(b, k.on, k.a, k.mix, k.b, k.flag, 20.0f + 500.0f * k.c, 1000.0f + 13000.0f * k.d, static_cast<typename Reverb::Mode>(k.mode), k.duck);
    }
};
template <typename Reverb> struct ShimmerDriver {
    Reverb core;
    void prepare(double sr) { core.prepare(sr, 1024); }
    void process(Buf& b, const Knobs& k) {
        core.process(b, k.on, k.a, k.mix, 0.0f, false, 40.0f, 200.0f + 13800.0f * k.d, Reverb::Mode::Shimmer, k.duck, kRatios[k.pitch], k.freeze);
    }
};

int g_cases = 0, g_bad = 0;
long long g_samples = 0;

template <typename Base, typename Now>
void compare(const char* name, bool shimmer) {
    int cases = 0, bad = 0, sounding = 0;
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {1, 64, 512, 0})
            for (int channels : {1, 2})
                for (unsigned seed = 0; seed < 8; ++seed) {
                    std::mt19937 rng(seed * 977u + static_cast<unsigned>(block) * 31u + static_cast<unsigned>(channels));
                    std::uniform_real_distribution<float> u(0.0f, 1.0f);
                    auto base = std::make_unique<Base>();
                    auto now = std::make_unique<Now>();
                    base->prepare(sr);
                    now->prepare(sr);
                    Knobs k;
                    auto draw = [&](bool all) {
                        if (all || u(rng) < 0.3f) k.a = u(rng);
                        if (all || u(rng) < 0.3f) k.b = u(rng) < 0.2f ? 1.0f : u(rng);
                        if (all || u(rng) < 0.3f) k.c = u(rng);
                        if (all || u(rng) < 0.3f) k.d = u(rng);
                        if (all || u(rng) < 0.3f) k.mix = u(rng) < 0.2f ? 1.0f : u(rng);
                        if (all || u(rng) < 0.3f) k.duck = u(rng) < 0.5f ? 0.0f : u(rng);
                        if (all || u(rng) < 0.2f) k.flag = u(rng) < 0.5f;
                        if (all || u(rng) < 0.2f) k.mode = static_cast<int>(u(rng) * 3.999f);
                        if (all || u(rng) < 0.2f) k.pitch = static_cast<int>(u(rng) * 5.999f);
                    };
                    draw(true);
                    k.on = seed % 4 != 3;
                    const int total = static_cast<int>(sr * (block == 1 ? 4.0 : 5.0));
                    int nextMove = 0, onSince = 0;
                    float phase = 0.0f;
                    double energy = 0.0;
                    bool same = true, heardOn = k.on;
                    for (int pos = 0, i = 0; pos < total; ++i) {
                        const int n = std::min(block > 0 ? block : kUneven[i % 7], total - pos);
                        if (pos >= nextMove) {
                            nextMove = pos + static_cast<int>(sr * (0.004 + 0.5 * u(rng)));
                            if (seed > 0 && pos > 0) draw(false);
                            if (seed > 1 && pos > 0 && (u(rng) < 0.4f || !heardOn)) {
                                k.on = !k.on;
                                heardOn = true;
                                if (k.on) { onSince = pos; k.freeze = false; }
                            }
                            if (shimmer && k.on && pos - onSince > static_cast<int>(0.4 * sr)) k.freeze = u(rng) < 0.5f;
                        }
                        Buf x(channels, n), y(channels, n);
                        for (int s = 0; s < n; ++s) {
                            phase += static_cast<float>(1400.0 / sr);
                            if (phase > 6.2831853f) phase -= 6.2831853f;
                            const float env = std::exp(-4.0f * std::fmod(static_cast<float>((pos + s) / sr), 0.7f)) + 0.05f;
                            for (int c = 0; c < channels; ++c) {
                                const float v = env * (0.35f * std::sin(phase + 0.7f * static_cast<float>(c)) + 0.05f * (u(rng) - 0.5f));
                                x.setSample(c, s, v);
                                y.setSample(c, s, v);
                                energy += v * v;
                            }
                        }
                        Buf dry(x);
                        base->process(x, k);
                        now->process(y, k);
                        for (int c = 0; c < channels; ++c) {
                            same = same && std::memcmp(x.getReadPointer(c), y.getReadPointer(c), sizeof(float) * static_cast<size_t>(n)) == 0;
                            if (std::memcmp(x.getReadPointer(c), dry.getReadPointer(c), sizeof(float) * static_cast<size_t>(n)) != 0) energy = 1.0e9;
                        }
                        pos += n;
                        g_samples += n;
                    }
                    ++cases;
                    if (energy >= 1.0e9) ++sounding;
                    if (!same) {
                        ++bad;
                        std::cout << "  differs: " << name << " " << sr << " Hz, block " << block << ", " << channels << " ch, seed " << seed << "\n";
                    }
                }
    std::cout << (bad == 0 && sounding == cases ? "PASS  " : "FAIL  ") << name << ": " << cases - bad << " of " << cases << " bit for bit, the effect was heard in "
              << sounding << std::endl;
    g_cases += cases;
    g_bad += bad + (cases - sounding);
}

// Percent of one core at 48 kHz, block 64: the median of 1 s stretches; and the longest single block.
struct Load { double percent = 0.0, worstUs = 0.0; };
template <typename Driver>
Load load(Driver& d, const Knobs& k, double seconds, bool playing) {
    constexpr int kBlock = 64;
    std::vector<double> parts;
    Load r;
    Buf b(2, kBlock);
    long long pos = 0;
    for (int second = 0; second < static_cast<int>(seconds); ++second) {
        double sum = 0.0;
        for (int i = 0; i < 750; ++i, pos += kBlock) {
            for (int s = 0; s < kBlock; ++s) {
                const float v = playing ? 0.2f * std::sin(0.03f * static_cast<float>((pos + s) % 200000)) : 0.0f;
                b.setSample(0, s, v);
                b.setSample(1, s, -0.5f * v);
            }
            const auto t0 = std::chrono::steady_clock::now();
            d.process(b, k);
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            sum += us;
            r.worstUs = std::max(r.worstUs, us);
        }
        parts.push_back(sum / 1.0e6 * 100.0);
    }
    std::sort(parts.begin(), parts.end());
    r.percent = parts[parts.size() / 2];
    return r;
}
template <typename Base, typename Now>
void bench(const char* name, Knobs k) {
    const juce::ScopedNoDenormals noDenormals;
    auto base = std::make_unique<Base>();
    auto cut = std::make_unique<Now>(), ring = std::make_unique<Now>();
    base->prepare(48000.0);
    cut->prepare(48000.0);
    ring->prepare(48000.0);
    ring->core.setTailLaw(buzzrig::TailLaw::ring);
    double on[3] = {1.0e9, 1.0e9, 1.0e9}; // the best of three rounds in turn
    for (int round = 0; round < 3; ++round) {
        on[0] = std::min(on[0], load(*base, k, 5, true).percent);
        on[1] = std::min(on[1], load(*cut, k, 5, true).percent);
        on[2] = std::min(on[2], load(*ring, k, 5, true).percent);
    }
    k.on = false;
    const auto baseOff = load(*base, k, 5, true);
    const auto tail = load(*ring, k, 5, true);
    const bool rang = ring->core.isRinging();
    const auto rest = load(*ring, k, 35, true);
    const bool over = !ring->core.isRinging();
    const auto idle = load(*ring, k, 5, true);
    std::printf("%-14s on: base %.3f, old law %.3f, new law %.3f %% | tail %.3f %% (%s) | after it %.4f %% (%s), base off %.4f %% | longest block: OFF in the base %.0f us, end of the tail %.0f us\n",
                name, on[0], on[1], on[2], tail.percent, rang ? "rings" : "over", idle.percent, over ? "over" : "RINGS", baseOff.percent, baseOff.worstUs, rest.worstUs);
}

// The longest and the median block of 64 in which FREEZE is pressed, against the blocks in front of it.
void freezePress() {
    const juce::ScopedNoDenormals noDenormals;
    for (double sr : {48000.0, 96000.0, 192000.0}) {
        ShimmerDriver<buzzrig::FdnShimmerReverb> now;
        ShimmerDriver<buzzbase::FdnShimmerReverb> base;
        now.prepare(sr);
        base.prepare(sr);
        std::vector<double> at[2], before[2];
        Buf b(2, 64);
        long long pos = 0;
        for (int press = 0; press < 400; ++press)
            for (int i = 0; i < 40; ++i, pos += 64) {
                Knobs k;
                k.freeze = i >= 30;
                for (int e = 0; e < 2; ++e) {
                    for (int s = 0; s < 64; ++s)
                        for (int c = 0; c < 2; ++c) b.setSample(c, s, 0.2f * std::sin(0.01f * static_cast<float>((pos + s) % 100000)));
                    const auto t0 = std::chrono::steady_clock::now();
                    if (e == 0) base.process(b, k); else now.process(b, k);
                    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
                    if (i == 30) at[e].push_back(us);
                    if (i >= 20 && i < 30) before[e].push_back(us);
                }
            }
        for (int e = 0; e < 2; ++e) {
            std::sort(at[e].begin(), at[e].end());
            std::sort(before[e].begin(), before[e].end());
            const double budget = 64.0e6 / sr;
            std::printf("%6.0f Hz, budget %.0f us, %s: press median %.1f us, p99 %.1f, longest %.1f (%.1f %% of the budget) | blocks before it: median %.1f, p99 %.1f, longest %.1f us\n", sr, budget,
                        e == 0 ? "base" : "now ", at[e][at[e].size() / 2], at[e][at[e].size() * 99 / 100], at[e].back(), 100.0 * at[e].back() / budget,
                        before[e][before[e].size() / 2], before[e][before[e].size() * 99 / 100], before[e].back());
        }
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "freeze") { freezePress(); return 0; }
    if (argc > 1 && std::string(argv[1]) == "bench") {
        Knobs k;
        k.b = 1.0f; k.a = 0.5f; k.duck = 0.3f;
        bench<DelayDriver<buzzbase::TapeDelayPedal>, DelayDriver<buzzrig::TapeDelayPedal>>("Delay", k);
        bench<ReverseDriver<buzzbase::ReverseDelay>, ReverseDriver<buzzrig::ReverseDelay>>("Reverse Delay", k);
        k.a = 1.0f;
        bench<ReverbDriver<buzzbase::FdnShimmerReverb>, ReverbDriver<buzzrig::FdnShimmerReverb>>("Reverb Legacy", k);
        bench<ShimmerDriver<buzzbase::FdnShimmerReverb>, ShimmerDriver<buzzrig::FdnShimmerReverb>>("Shimmer", k);
        return 0;
    }
    compare<DelayDriver<buzzbase::TapeDelayPedal>, DelayDriver<buzzrig::TapeDelayPedal>>("Delay", false);
    compare<ReverseDriver<buzzbase::ReverseDelay>, ReverseDriver<buzzrig::ReverseDelay>>("Reverse Delay", false);
    compare<ReverbDriver<buzzbase::FdnShimmerReverb>, ReverbDriver<buzzrig::FdnShimmerReverb>>("Reverb, four modes", false);
    compare<ShimmerDriver<buzzbase::FdnShimmerReverb>, ShimmerDriver<buzzrig::FdnShimmerReverb>>("Shimmer with FREEZE", true);
    std::cout << g_cases << " cases, " << g_samples << " samples, " << g_bad << " bad" << std::endl;
    return g_bad == 0 ? 0 : 1;
}
