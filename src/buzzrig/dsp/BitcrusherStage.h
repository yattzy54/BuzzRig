#pragma once

#include "buzzrig/dsp/Bitcrusher.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace buzzrig {

// Host IDs of the module card (src/card/modules/BitcrusherDesc.h) with its prefix.
namespace crush {
inline constexpr const char* kPrefix = "crush_";
inline constexpr const char* kOn     = "crush_on";
inline constexpr const char* kBits   = "crush_bits";
inline constexpr const char* kRate   = "crush_rate";
inline constexpr const char* kMix    = "crush_mix";
} // namespace crush

// Bitcrusher as BuzzRig runs it (26-crush): the core, a level correction for low Bits, on / off and Mix.
//
//   x --+--> core, always fully wet --> makeup(Bits) --> wet
//       +--> y = x + mix * fade * (wet - x)
//
// Low Bits are louder: a level just above half a step comes out as a whole step. The correction depends on Bits only, so it
// takes the average difference away and leaves the decay of a note as the core makes it. At 8 bits and more it is 0 dB, and
// at Mix 100 the output is then the core's bit for bit.
//
// No JUCE, latency 0, no allocation or locks. Call process() in every block, also while off: it finishes the 15 ms fade and
// then returns at once with the buffer untouched. The first block after reset() starts at full level.
class BitcrusherStage {
public:
    using Params = Bitcrusher::Params;

    static constexpr float kMinBits = 4.0f, kMaxBits = Bitcrusher::kMaxBits;

    // `raw(id)` returns the plain value of a parameter. The host's 0..1 mapping leaves it a few ULP off its step.
    template <typename Raw>
    static Params read(Raw&& raw) {
        Params p;
        p.on = raw(crush::kOn) >= 0.5f;
        p.bits = std::round(raw(crush::kBits) * 10.0f) / 10.0f;
        p.rateHz = std::round(raw(crush::kRate));
        p.mix = std::round(raw(crush::kMix));
        return p;
    }

    // Median loudness change (LUFS) of 20 guitar renders behind Amp and Cab, Rate 48 kHz, taken back.
    static double makeupDb(double bits) noexcept {
        struct Point { double bits, db; };
        constexpr Point t[] = {{4.0, -1.45}, {4.25, -1.95}, {4.5, -1.95}, {4.75, -1.5}, {5.0, -1.1}, {5.5, -0.6}, {6.0, -0.3}, {7.0, -0.1}, {8.0, 0.0}};
        if (bits <= t[0].bits) return t[0].db;
        for (std::size_t i = 1; i < std::size(t); ++i)
            if (bits < t[i].bits)
                return t[i - 1].db + (t[i].db - t[i - 1].db) * (bits - t[i - 1].bits) / (t[i].bits - t[i - 1].bits);
        return 0.0;
    }

    void prepare(double sampleRate) noexcept {
        core_.prepare(sampleRate);
        const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
        coef_ = 1.0 - std::exp(-1.0 / (0.015 * sr));
        fadeStep_ = 1.0 / std::max(1.0, std::round(Bitcrusher::kFadeSeconds * sr));
        reset();
    }

    void reset() noexcept {
        core_.reset();
        fade_ = 0.0;
        running_ = false;
        first_ = true;
    }

    // It is on, or its fade out is still going.
    bool isRunning() const noexcept { return running_; }
    int latencySamples() const noexcept { return 0; }
    // One hold at the lowest Rate; the fade out is shorter than anything a host cuts off.
    double tailSeconds() const noexcept { return 1.0 / static_cast<double>(Bitcrusher::kMinRateHz); }

    // In place. `right` may be null (mono). Any block length.
    void process(float* left, float* right, int n, const Params& p) noexcept {
        if (left == nullptr || n <= 0) return;
        const bool first = first_;
        first_ = false;
        if (!p.on && !running_) return;

        Params wet = p;
        wet.on = true;
        wet.bits = std::isfinite(p.bits) ? std::clamp(p.bits, kMinBits, kMaxBits) : Params{}.bits;
        wet.mix = 100.0f;
        const double mix = std::isfinite(p.mix) ? std::clamp(static_cast<double>(p.mix), 0.0, 100.0) * 0.01 : 1.0;
        const double bits = wet.bits;
        if (!running_) {
            core_.reset(); // fully wet from its first sample; the fade is ours
            running_ = true;
            fade_ = first ? 1.0 : 0.0;
            mix_ = mix;
            bits_ = bits;
            gain_ = gainFor(bits_);
        }

        float* const io[2] = {left, right};
        const int channels = right != nullptr ? 2 : 1;
        std::array<std::array<float, kChunk>, 2> buf;
        for (int at = 0; at < n; at += kChunk) {
            const int m = std::min(kChunk, n - at);
            for (int c = 0; c < channels; ++c) std::copy_n(io[c] + at, m, buf[static_cast<std::size_t>(c)].data());
            core_.process(buf[0].data(), channels > 1 ? buf[1].data() : nullptr, m, wet);
            for (int i = 0; i < m; ++i) {
                if (bits_ != bits) { // as the core moves its own
                    bits_ += coef_ * (bits - bits_);
                    if (std::abs(bits - bits_) < 1.0e-4) bits_ = bits;
                    gain_ = gainFor(bits_);
                }
                if (mix_ != mix) {
                    mix_ += coef_ * (mix - mix_);
                    if (std::abs(mix - mix_) < 1.0e-6) mix_ = mix; // reaches Mix 0 exactly
                }
                fade_ = p.on ? std::min(1.0, fade_ + fadeStep_) : std::max(0.0, fade_ - fadeStep_);
                if (!p.on && fade_ <= 0.0) {
                    reset();
                    first_ = false;
                    return;
                }
                const double w = mix_ * fade_;
                if (w <= 0.0) continue;
                for (int c = 0; c < channels; ++c) {
                    float& s = io[c][at + i];
                    const double x = std::isfinite(s) ? static_cast<double>(s) : 0.0;
                    const double y = gain_ * static_cast<double>(buf[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)]);
                    s = static_cast<float>(w >= 1.0 ? y : x + w * (y - x));
                }
            }
        }
    }

private:
    static constexpr int kChunk = 64;
    static double gainFor(double bits) noexcept {
        const double db = makeupDb(bits);
        return db == 0.0 ? 1.0 : std::pow(10.0, db / 20.0);
    }

    Bitcrusher core_;
    double coef_ = 0.001, fadeStep_ = 0.001;
    double fade_ = 0.0, mix_ = 1.0, bits_ = 8.0, gain_ = 1.0;
    bool running_ = false, first_ = true;
};

} // namespace buzzrig
