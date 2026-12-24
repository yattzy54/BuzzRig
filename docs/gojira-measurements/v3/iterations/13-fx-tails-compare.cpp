// 13-fx-tails-compare: Delay, Reverse Delay, Reverb and Shimmer of this tree against those of the base commit, bit for bit, in the
// law every old project keeps (nothing set). Random knobs, moves, switching and FREEZE; built and run by 13-fx-tails-compare.sh.
// FREEZE is pressed only while the Shimmer sounds: an empty one behaves differently on purpose (14-shimmer-freeze).
#include "base/BuzzRigEffects.h"
#include "base/ReverbEngine.h"
#include "base/ReverseDelay.h"
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/ReverbEngine.h"
#include "buzzrig/dsp/ReverseDelay.h"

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

int main() {
    compare<DelayDriver<buzzbase::TapeDelayPedal>, DelayDriver<buzzrig::TapeDelayPedal>>("Delay", false);
    compare<ReverseDriver<buzzbase::ReverseDelay>, ReverseDriver<buzzrig::ReverseDelay>>("Reverse Delay", false);
    compare<ReverbDriver<buzzbase::FdnShimmerReverb>, ReverbDriver<buzzrig::FdnShimmerReverb>>("Reverb, four modes", false);
    compare<ShimmerDriver<buzzbase::FdnShimmerReverb>, ShimmerDriver<buzzrig::FdnShimmerReverb>>("Shimmer with FREEZE", true);
    std::cout << g_cases << " cases, " << g_samples << " samples, " << g_bad << " bad" << std::endl;
    return g_bad == 0 ? 0 : 1;
}
