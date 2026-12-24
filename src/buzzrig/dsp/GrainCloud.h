#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

namespace buzzrig {

// Granular cloud core (25-cloud). No JUCE, latency 0, no allocation or locks in process().
//
// The input is recorded into a ring buffer. About `density` times a second a grain starts: it replays the past at the
// original pitch and direction through a Hann window of `sizeMs`, from a random distance back, at a random place in
// the stereo image. Grains overlap; at most kMaxGrains play at once. Unlike GlitchCore's Texture there is one reader
// per grain instead of one in total, and no tempo grid.
//
// Spread sets how random the grains are: the distance back is kMinDelaySeconds + u * spread * (longest - shortest)
// and the pan angle leaves the centre by up to spread * 45 degrees, more often far than near. Spread 0 makes every grain a copy of the same short delay.
//
// Level: equal copies add in amplitude, unrelated copies add in power. The wet sum is therefore divided by the sum of
// the windows (Spread 0: the cloud can never be louder than the input) or by the root of the sum of their squares
// (Spread >= 5 %: the level of the input is kept). In between, each grain counts according to its own Spread. With
// fewer than about one grain sounding nothing is divided, so a sparse cloud stays sparse.
//
// Start times, distances and pans are a pure hash of (seed, grain number): the output does not depend on the block
// size and repeats after reset(). `right` may be null; mono output is not panned.
class GrainCloud {
public:
    struct Params {
        bool on = false;
        float density = 20.0f;   // 1 .. 80 grains per second
        float sizeMs = 120.0f;   // 20 .. 300 ms
        float spread = 50.0f;    // 0 .. 100 %
        float mix = 35.0f;       // 0 .. 100 %
        std::uint32_t seed = 1;  // not a knob: fixed by the caller, so that renders repeat
    };

    static constexpr int kMaxGrains = 32;
    static constexpr double kMinDelaySeconds = 0.020;
    static constexpr double kMaxDelaySeconds = 1.0;
    static constexpr double kMaxSizeSeconds = 0.300;
    static constexpr double kFadeSeconds = 0.015;
    static constexpr double kCoherentRangeSeconds = 0.050;

    // Allocates; not for the audio thread.
    void prepare(double sampleRate) {
        sampleRate_ = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
        std::size_t size = 1;
        while (static_cast<double>(size) < (kMaxDelaySeconds + 0.01) * sampleRate_) size <<= 1;
        mask_ = size - 1;
        for (auto& r : ring_) r.assign(size, 0.0f);
        for (std::size_t i = 0; i < window_.size(); ++i) {
            const double s = std::sin(std::numbers::pi * static_cast<double>(i) / (kWindowPoints - 1));
            window_[i] = static_cast<float>(i < kWindowPoints ? s * s : 0.0);
        }
        mixCoef_ = 1.0 - std::exp(-1.0 / (0.015 * sampleRate_));
        fadeStep_ = 1.0 / std::max(1.0, std::round(kFadeSeconds * sampleRate_));
        reset();
    }

    // Constant time: the ring is not cleared, only marked as empty, and no grain reads beyond what was written since.
    void reset() noexcept {
        for (auto& g : grains_) g.left = 0;
        active_ = 0;
        write_ = 0;
        written_ = 0;
        count_ = 0;
        dropped_ = 0;
        phase_ = wait_ = 0.0;
        fade_ = 0.0;
        primed_ = false;
        idle_ = true;
    }

    int latencySamples() const noexcept { return 0; }
    // After the input stops the output is exactly zero from this time on.
    static constexpr double tailSeconds() noexcept { return kMaxDelaySeconds + kMaxSizeSeconds + 0.001; }

    // One sounding grain, for the screen (16-creative-live). It plays the input of `delay` samples ago under a Hann window
    // of `length` samples, of which `elapsed` have been played; panL / panR are its gains.
    struct View {
        std::int32_t delay = 0, elapsed = 0, length = 0;
        float panL = 1.0f, panR = 1.0f;
    };

    // Audio thread. The grains after the last process(); returns how many.
    int views(std::array<View, kMaxGrains>& out) const noexcept {
        int n = 0;
        for (const auto& g : grains_) {
            if (g.left <= 0) continue;
            const auto elapsed = static_cast<std::int32_t>(std::llround(g.pos / g.step));
            out[static_cast<std::size_t>(n++)] = {static_cast<std::int32_t>(g.delay), elapsed, elapsed + g.left, g.pan[0], g.pan[1]};
        }
        return n;
    }

    // Diagnostics (audio thread / tests).
    int activeGrains() const noexcept { return active_; }
    std::uint64_t droppedGrains() const noexcept { return dropped_; }

    // In place. `right` may be null (mono). Any block length.
    void process(float* left, float* right, int n, const Params& p) noexcept {
        if (left == nullptr || n <= 0 || mask_ == 0) return;
        const bool first = !primed_;
        primed_ = true;
        if (!p.on && idle_) return;

        const double density = clean(p.density, 1.0f, 80.0f, 20.0f);
        const double size = clean(p.sizeMs, 20.0f, 300.0f, 120.0f) * 0.001;
        const double spread = clean(p.spread, 0.0f, 100.0f, 50.0f) * 0.01;
        const double mixTarget = clean(p.mix, 0.0f, 100.0f, 35.0f) * 0.01;
        if (idle_) {
            mix_ = mixTarget;
            fade_ = first ? 1.0 : 0.0;
            idle_ = false;
        }

        float* io[2] = {left, right};
        const int channels = right != nullptr ? 2 : 1;

        for (int i = 0; i < n; ++i) {
            fade_ = p.on ? std::min(1.0, fade_ + fadeStep_) : std::max(0.0, fade_ - fadeStep_);
            if (!p.on && fade_ <= 0.0) {
                reset();
                primed_ = true;
                return;
            }
            mix_ += mixCoef_ * (mixTarget - mix_);
            if (std::abs(mixTarget - mix_) < 1.0e-6) mix_ = mixTarget; // reaches Mix 0 exactly

            float x[2] = {0.0f, 0.0f};
            for (int c = 0; c < channels; ++c) {
                const float raw = io[c][i];
                // The clamp only keeps absurd input (above +120 dBFS) from overflowing the sum.
                x[c] = std::isfinite(raw) ? std::clamp(raw, -1.0e6f, 1.0e6f) : 0.0f;
                ring_[c][write_] = x[c];
            }
            if (channels == 1) ring_[1][write_] = x[0]; // a later stereo block must not find unwritten samples
            ++written_;

            phase_ += density / sampleRate_;
            if (phase_ >= wait_) start(size, spread, p.seed);

            double sum[2] = {0.0, 0.0};
            double amplitude = 0.0, power = 0.0, coherent = 0.0;
            for (auto& g : grains_) {
                if (g.left <= 0) continue;
                const double w = window(g.pos);
                const std::size_t at = (write_ - g.delay) & mask_;
                for (int c = 0; c < channels; ++c)
                    sum[c] += w * (channels == 2 ? g.pan[c] : 1.0f) * static_cast<double>(ring_[c][at]);
                amplitude += w;
                power += w * w;
                coherent += w * g.coherence;
                g.pos += g.step;
                if (--g.left == 0) --active_;
            }

            const double share = amplitude > 0.0 ? coherent / amplitude : 0.0;
            double gain = 1.0;
            if (amplitude > 1.0 || power > 1.0) {
                const double byPower = 1.0 / std::sqrt(std::max(1.0, power));
                const double byAmplitude = 1.0 / std::max(1.0, amplitude);
                gain = byPower + share * (byAmplitude - byPower);
            }

            const double wet = mix_ * fade_;
            if (wet > 0.0)
                for (int c = 0; c < channels; ++c)
                    io[c][i] = static_cast<float>(x[c] + wet * (gain * sum[c] - x[c]));
            write_ = (write_ + 1) & mask_;
        }
    }

private:
    struct Grain {
        std::size_t delay = 0;
        int left = 0; // samples still to play, 0 = free
        double pos = 0.0, step = 0.0; // position in the window table
        double coherence = 0.0;
        float pan[2] = {1.0f, 1.0f};
    };
    static constexpr std::size_t kWindowPoints = 2049;

    static double clean(float v, float lo, float hi, float fallback) noexcept {
        return static_cast<double>(std::isfinite(v) ? std::clamp(v, lo, hi) : fallback);
    }
    // Uniform [0, 1), as GlitchCore::random01.
    static double random01(std::uint32_t seed, std::uint64_t grain, std::uint32_t salt) noexcept {
        std::uint64_t z = grain * 0x9E3779B97F4A7C15ull + ((static_cast<std::uint64_t>(seed) << 32) | salt);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
    }

    double window(double pos) const noexcept {
        const auto i = std::min(static_cast<std::size_t>(pos), kWindowPoints - 1);
        const double f = pos - static_cast<double>(i);
        return window_[i] + f * (window_[i + 1] - window_[i]);
    }

    void start(double size, double spread, std::uint32_t seed) noexcept {
        const auto shortest = static_cast<std::uint64_t>(std::llround(kMinDelaySeconds * sampleRate_));
        if (written_ <= shortest) return; // nothing to replay yet; the first grain starts as soon as there is
        const std::uint64_t k = count_++;
        phase_ = 0.0;
        wait_ = 0.5 + random01(seed, k, 0); // 0.5 .. 1.5 of the mean distance between starts
        Grain* free = nullptr;
        for (auto& g : grains_)
            if (g.left <= 0) { free = &g; break; }
        if (free == nullptr) { ++dropped_; return; } // never steals: a cut grain would click

        const double range = spread * (kMaxDelaySeconds - kMinDelaySeconds);
        const auto wanted = shortest + static_cast<std::uint64_t>(random01(seed, k, 1) * range * sampleRate_);
        // Before the record began there was silence. Shortening the distance instead would make every early grain replay
        // the first attack: +3 dB on a plucked note.
        if (wanted >= written_) return;
        free->delay = static_cast<std::size_t>(wanted);
        free->left = std::max(2, static_cast<int>(std::lround(size * sampleRate_)));
        free->pos = 0.0;
        free->step = static_cast<double>(kWindowPoints - 1) / free->left;
        free->coherence = 1.0 - std::min(1.0, range / kCoherentRangeSeconds);
        // The square root moves grains towards the sides: an even pan would leave L and R 2/pi = 0.64 correlated.
        const double side = 2.0 * random01(seed, k, 2) - 1.0;
        const double angle = std::numbers::pi * 0.25 * (1.0 + spread * std::copysign(std::sqrt(std::abs(side)), side));
        free->pan[0] = static_cast<float>(std::numbers::sqrt2 * std::cos(angle));
        free->pan[1] = static_cast<float>(std::numbers::sqrt2 * std::sin(angle));
        if (spread <= 0.0) free->pan[0] = free->pan[1] = 1.0f;
        ++active_;
    }

    double sampleRate_ = 48000.0;
    std::array<std::vector<float>, 2> ring_;
    std::array<float, kWindowPoints + 1> window_{};
    std::array<Grain, kMaxGrains> grains_{};
    std::size_t write_ = 0, mask_ = 0;
    std::uint64_t written_ = 0, count_ = 0, dropped_ = 0;
    double mix_ = 0.35, mixCoef_ = 0.001, fade_ = 0.0, fadeStep_ = 0.001, phase_ = 0.0, wait_ = 0.0;
    int active_ = 0;
    bool idle_ = true, primed_ = false;
};

} // namespace buzzrig
