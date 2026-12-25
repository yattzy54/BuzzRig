#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "buzzrig/dsp/Flanger.h"
#include "card/modules/FlangerDesc.h"

namespace buzzrig {

// The Flanger core as a stage of BuzzRig (25-flanger): MOD, between Phaser and Chorus. Latency 0. Knows nothing of the processor.
//
// Level guard. A resonance of the comb that stays on a note makes that note louder: up to 5 dB with Feedback 0 and more with
// Feedback, and the Amp behind turns this into more drive. The guard follows the power of the input and of the core output
// (two poles of 3 ms: fast enough for the end of a note, smooth enough not to distort) and turns the output down as far as it
// is more than 1.5 dB above the input. Below that its gain is exactly 1 and the output is that of the core, bit for bit.
// After a switch-on the limit rises from 0 to 1.5 dB within 50 ms: a resonance that builds up would otherwise overshoot.
// The core itself is unchanged. Each channel has its own guard, so mono is still the left channel of stereo.
class FlangerStage {
public:
    using Params = Flanger::Params;

    static constexpr double kGuardSeconds = 0.003;
    static constexpr double kGuardPower = 1.41;    // +1.5 dB
    static constexpr double kEaseSeconds = 0.050;
    static constexpr double kFloorPower = 1.0e-12; // -120 dBFS: below it the guard lets go

    // Appends flanger_on, _rate, _depth, _feedback, _mix.
    static bool append(card::ParamList& list, int versionHint, std::string& error) {
        auto options = card::flangerRegisterOptions("flanger_", versionHint);
        for (auto& info : options.info) info.name = "FLANGER " + info.name;
        return card::appendModuleParams(list, card::flangerModuleDesc(), options, error);
    }

    // read(id): the raw value of a parameter, e.g. getRawParameterValue(id)->load().
    template <class Read>
    static Params snapshot(Read&& read) noexcept {
        return {read("flanger_on") >= 0.5f, read("flanger_rate"), read("flanger_depth"), read("flanger_feedback"), read("flanger_mix")};
    }

    static constexpr int latencySamples() noexcept { return 0; }
    float lfoPhase() const noexcept { return core_.lfoPhase(); }
    static double tailSeconds(float feedback) noexcept { return Flanger::tailSeconds(feedback); }

    // Allocates; not for the audio thread.
    void prepare(double sampleRate) {
        core_.prepare(sampleRate);
        coef_ = 1.0 - std::exp(-1.0 / (kGuardSeconds * std::max(8000.0, sampleRate)));
        easeStep_ = 1.0 / (kEaseSeconds * std::max(8000.0, sampleRate));
        fadeSamples_ = static_cast<int>(std::ceil((Flanger::kFadeSeconds + 0.001) * std::max(8000.0, sampleRate)));
        reset();
    }

    // Everything as after prepare(): an effect that is on starts at full level.
    void reset() noexcept {
        core_.reset();
        guard_ = {};
        left_ = 0;
        ease_ = 1.0;
    }

    // The stage was cut off from the sound (section switch): the old sound is gone, the next switch-on fades in.
    void forget() noexcept {
        if (left_ > 0) reset();
        core_.process(&scratch_, nullptr, 1, {}); // off: only tells the core that this is no start
        ease_ = 0.0;
    }

    // In place. `right` may be null (mono). Any block length. Call it when off too: the fade-out runs here.
    void process(float* left, float* right, int n, const Params& p) noexcept {
        if (left == nullptr || n <= 0) return;
        if (!p.on && left_ <= 0) {
            core_.process(left, right, n, p); // idle: does not touch the buffer
            ease_ = 0.0;
            return;
        }
        if (p.on) left_ = fadeSamples_;

        float* io[2] = {left, right};
        const int channels = right != nullptr ? 2 : 1;
        std::array<std::array<float, kChunk>, 2> dry;
        for (int start = 0; start < n; start += kChunk) {
            const int m = std::min(kChunk, n - start);
            for (int c = 0; c < channels; ++c) std::copy_n(io[c] + start, m, dry[static_cast<std::size_t>(c)].begin());
            core_.process(left + start, right != nullptr ? right + start : nullptr, m, p);
            for (int i = 0; i < m; ++i) {
                bool holding = false;
                const double limit = 1.0 + (kGuardPower - 1.0) * ease_;
                ease_ = std::min(1.0, ease_ + easeStep_);
                for (int c = 0; c < channels; ++c)
                    holding = guard_[static_cast<std::size_t>(c)].run(dry[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)], io[c][start + i], coef_, limit) || holding;
                if (p.on) continue;
                // Behind the fade of the core the guard goes on until it has let go: no step at the end. Decided per sample,
                // so the block size does not matter; from here on the output of the core is its input.
                left_ = std::max(left_ - 1, 0);
                if (left_ > 0) continue;
                if (holding) {
                    left_ = 1;
                    continue;
                }
                guard_ = {};
                ease_ = 0.0;
                return core_.process(left + start + m, right != nullptr ? right + start + m : nullptr, n - start - m, p);
            }
        }
    }

private:
    static constexpr int kChunk = 64;

    struct Guard {
        double in[2] = {}, out[2] = {};
        static double follow(double (&s)[2], double power, double coef) noexcept {
            for (auto& pole : s) {
                pole += coef * (power - pole);
                if (pole < 1.0e-30) pole = 0.0; // no denormals
                power = pole;
            }
            return power;
        }
        // True while the gain is below 1.
        bool run(float dry, float& y, double coef, double limit) noexcept {
            const double x = std::isfinite(dry) ? std::clamp(static_cast<double>(dry), -1.0e6, 1.0e6) : 0.0;
            const double allowed = limit * follow(in, x * x, coef) + kFloorPower;
            const double power = follow(out, static_cast<double>(y) * y, coef);
            if (power <= allowed) return false;
            y = static_cast<float>(y * std::sqrt(allowed / power));
            return true;
        }
    };

    Flanger core_;
    std::array<Guard, 2> guard_{};
    double coef_ = 0.0, ease_ = 1.0, easeStep_ = 0.0;
    float scratch_ = 0.0f;
    int fadeSamples_ = 0;
    int left_ = 0; // > 0 while it runs: it is on, fades out, or the guard still holds
};

} // namespace buzzrig
