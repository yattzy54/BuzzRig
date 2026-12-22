#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "KeyGate.h"

namespace buzzrig {

// Auto Swell core (25-swell): a volume pedal that closes on every pick and opens again smoothly.
// No JUCE, latency 0, no lookahead, no allocation or locks.
//
// Signal path
//   presence : KeyGate (unchanged) used only as a detector: linked HPF peak, 4.5 dB hysteresis, 100 ms hold.
//   attack   : two linked peaks: broadband |x| and |x| above kPickHz (3 one-pole stages), where the pick noise
//              stands clear of a ringing string. Partials that a legato note moves up reach that band too, so
//              it only counts above kPickShare of the ringing level.
//              A candidate exceeds Retrigger x the maximum of the previous kHops * kHopMs = 48 ms (the
//              NoteTracker rule). An envelope growing linearly out of a beat null gains at most
//              (24 + 4) / 24 = 1.3 dB per hop there, whatever the beat rate, so beating does not restart.
//              The rise must still be there 0.5 .. 1.25 ms later: a single click or a hard cut is ignored.
//              Then kRefractoryMs without a new decision.
//   gain     : attack -> raised-cosine drop to 0 in kDropMs from the current gain -> smoothstep 0 .. 1 in Rise.
//              500 ms below Threshold (KeyGate hold + kRearmMs) -> fade to 0 in kCloseMs; the next sound then
//              starts from a closed gain, so its pick is not heard. Any sound above Threshold reopens it.
//   output   : y = x * (1 + mix * on * (gain - 1)), one gain for both channels.
//              gain 1, Mix 0 or a finished switch-off leave the buffer bit-exact.
//
// Switched on while running, the gain starts open: a ringing note is not ducked, the next pick swells.
// If the first block after prepare() / reset() is already on, it starts closed.
class AutoSwell {
public:
    struct Parameters {
        bool on = false;
        float riseMs = 300.0f;      // 20 .. 3000, full 0 -> 1 time
        float thresholdDb = -50.0f; // -80 .. -20 dBFS peak: quieter input is not a note
        float retriggerDb = 6.0f;   // 3 .. 24: rise over the last 48 ms that restarts the swell
        float mixPercent = 100.0f;  // 0 .. 100
    };

    static constexpr double kHopMs = 4.0;
    static constexpr int kHops = 12;
    static constexpr double kPickHz = 6000.0;
    static constexpr int kPickPoles = 3;
    static constexpr float kPickFloor = 0.0625f; // pick band against Threshold, -24 dB
    static constexpr float kPickShare = 0.002f;  // and against the ringing level, -54 dB
    static constexpr double kConfirmFromMs = 0.5, kConfirmMs = 1.25;
    static constexpr double kRefractoryMs = 50.0;
    static constexpr double kDropMs = 4.0;
    static constexpr double kRearmMs = 400.0;
    static constexpr double kCloseMs = 100.0;
    static constexpr double kFadeMs = 15.0;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(8000.0, sampleRate) : 48000.0;
        const double g = std::tan(std::numbers::pi * kPickHz / sampleRate_);
        pickG_ = static_cast<float>(g / (1.0 + g));
        hopLen_ = samples(kHopMs);
        confirmFrom_ = samples(kConfirmFromMs);
        confirmLen_ = samples(kConfirmMs);
        refractoryLen_ = samples(kRefractoryMs);
        rearmLen_ = samples(kRearmMs);
        dropStep_ = 1.0f / static_cast<float>(samples(kDropMs));
        closeStep_ = 1.0f / static_cast<float>(samples(kCloseMs));
        fadeStep_ = 1.0f / static_cast<float>(samples(kFadeMs));
        gate_.prepare(sampleRate_);
        applyParameters();
        reset();
    }

    void reset() noexcept {
        clearDetector(0.0f);
        stage_ = Stage::Closed;
        gain_ = 0.0f;
        on_ = 0.0f;
        idle_ = true;
        primed_ = false;
        swells_ = 0;
    }

    // Call once per parameter snapshot; out-of-range values are clamped, NaN gives the default.
    void setParameters(const Parameters& p) noexcept {
        params_ = p;
        applyParameters();
    }

    // In place. `right` may be null (mono). Any block length.
    void process(float* left, float* right, int n) noexcept {
        if (left == nullptr || n <= 0) return;
        const bool first = !primed_;
        primed_ = true;
        if (idle_) {
            if (!params_.on) return;
            idle_ = false;
            mix_ = mixTarget_;
            if (first) {
                on_ = 1.0f; // state left by reset(): closed, no fade
            } else {
                // Unknown past: the full history keeps the ringing note from looking like an attack.
                clearDetector(kUnknownPast);
                stage_ = Stage::Open;
                gain_ = 1.0f;
            }
        }
        const float onTarget = params_.on ? 1.0f : 0.0f;
        for (int i = 0; i < n; ++i) {
            on_ += std::clamp(onTarget - on_, -fadeStep_, fadeStep_);
            mix_ += std::clamp(mixTarget_ - mix_, -fadeStep_, fadeStep_);
            if (on_ == 0.0f && !params_.on) {
                idle_ = true;
                return;
            }
            const float l = clean(left[i]);
            const float r = right != nullptr ? clean(right[i]) : l;
            advanceGain(detect(l, r));
            const float k = mix_ * on_;
            if (k == 0.0f || gain_ == 1.0f) {
                left[i] = l;
                if (right != nullptr) right[i] = r;
                continue;
            }
            const float g = 1.0f + k * (gain_ - 1.0f);
            left[i] = l * g;
            if (right != nullptr) right[i] = r * g;
        }
    }

    float currentGain() const noexcept { return idle_ ? 1.0f : gain_; } // before Mix, for the UI meter
    unsigned swellCount() const noexcept { return swells_; }            // swells started since reset()
    static constexpr int latencySamples() noexcept { return 0; }

private:
    enum class Stage { Closed, Drop, Rise, Open, Closing };
    static constexpr float kUnknownPast = 1.0e9f;

    static float clean(float x) noexcept { return std::abs(x) < 1.0e6f ? x : 0.0f; } // false for NaN
    static float param(float v, float lo, float hi, float fallback) noexcept {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
    }
    static float dbGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }
    int samples(double ms) const noexcept {
        return std::max(1, static_cast<int>(std::lround(ms * 0.001 * sampleRate_)));
    }

    void applyParameters() noexcept {
        const Parameters d;
        riseStep_ = static_cast<float>(1000.0 / (sampleRate_ * param(params_.riseMs, 20.0f, 3000.0f, d.riseMs)));
        mixTarget_ = param(params_.mixPercent, 0.0f, 100.0f, d.mixPercent) * 0.01f;
        ratio_ = dbGain(param(params_.retriggerDb, 3.0f, 24.0f, d.retriggerDb));
        const float thresholdDb = param(params_.thresholdDb, -80.0f, -20.0f, d.thresholdDb);
        threshold_ = dbGain(thresholdDb);
        KeyGate::Parameters g;
        g.thresholdDb = thresholdDb;
        g.releaseMs = 5.0f;
        g.holdMs = 100.0f;
        g.rangeDb = -90.0f;
        g.hpfHz = 40.0f;
        gate_.setParameters(g);
    }

    void clearDetector(float past) noexcept {
        gate_.reset();
        gateGain_ = 1.0f; // the closed floor gain is above 0: do not read it as opening
        for (auto& c : pickState_) c.fill(0.0f);
        level_.fill(past);
        pick_.fill(past);
        refLevel_ = refPick_ = past;
        hopLevel_ = hopPick_ = 0.0f;
        hopPos_ = hopIndex_ = 0;
        confirm_ = refractory_ = absent_ = 0;
    }

    float pickBand(float x, std::size_t channel) noexcept {
        for (float& s : pickState_[channel]) {
            const float v = pickG_ * (x - s);
            const float low = v + s;
            s = low + v;
            if (std::abs(s) < 1.0e-20f) s = 0.0f;
            x -= low;
        }
        return std::abs(x);
    }

    // True on the sample where a swell has to (re)start.
    bool detect(float l, float r) noexcept {
        const float gateGain = gate_.detect(l, r);
        const bool present = gateGain > gateGain_ || gateGain > 0.999f; // KeyGate is open: rising or fully up
        gateGain_ = gateGain;
        absent_ = present ? 0 : std::min(absent_ + 1, rearmLen_);

        const float level = std::max(std::abs(l), std::abs(r));
        const float pick = std::max(pickBand(l, 0), pickBand(r, 1));

        bool start = false;
        if (confirm_ > 0) {
            if (confirm_ <= confirmLen_ - confirmFrom_) {
                confirmLevel_ = std::max(confirmLevel_, level);
                confirmPick_ = std::max(confirmPick_, pick);
            }
            if (--confirm_ == 0) start = confirmLevel_ > needLevel_ || confirmPick_ > 0.5f * needPick_;
        } else if (refractory_ > 0) {
            --refractory_;
        } else if (present) {
            needLevel_ = std::max(ratio_ * refLevel_, threshold_);
            needPick_ = std::max({ratio_ * refPick_, kPickFloor * threshold_, kPickShare * std::min(refLevel_, 1.0e6f)});
            if (level > needLevel_ || pick > needPick_) {
                confirm_ = confirmLen_;
                confirmLevel_ = confirmPick_ = 0.0f;
            }
        }
        // From a closed gain there is nothing to drop and no ringing note to protect.
        if (present && (stage_ == Stage::Closed || stage_ == Stage::Closing)) start = true;
        if (start) {
            confirm_ = 0;
            refractory_ = refractoryLen_;
        }

        hopLevel_ = std::max(hopLevel_, level);
        hopPick_ = std::max(hopPick_, pick);
        if (++hopPos_ >= hopLen_) {
            level_[static_cast<std::size_t>(hopIndex_)] = hopLevel_;
            pick_[static_cast<std::size_t>(hopIndex_)] = hopPick_;
            hopIndex_ = (hopIndex_ + 1) % kHops;
            refLevel_ = *std::max_element(level_.begin(), level_.end());
            refPick_ = *std::max_element(pick_.begin(), pick_.end());
            hopLevel_ = hopPick_ = 0.0f;
            hopPos_ = 0;
        }
        return start;
    }

    void beginFall(Stage stage) noexcept {
        stage_ = stage;
        from_ = gain_;
        phase_ = 0.0f;
    }

    void advanceGain(bool start) noexcept {
        if (start) {
            ++swells_;
            beginFall(gain_ > 0.0f ? Stage::Drop : Stage::Rise);
        } else if (absent_ >= rearmLen_ && (stage_ == Stage::Rise || stage_ == Stage::Open)) {
            beginFall(Stage::Closing);
        }
        switch (stage_) {
            case Stage::Closed:
            case Stage::Open:
                break;
            case Stage::Drop:
            case Stage::Closing:
                phase_ += stage_ == Stage::Drop ? dropStep_ : closeStep_;
                if (phase_ < 1.0f) {
                    gain_ = from_ * (0.5f + 0.5f * std::cos(std::numbers::pi_v<float> * phase_));
                } else {
                    gain_ = 0.0f;
                    phase_ = 0.0f;
                    stage_ = stage_ == Stage::Drop ? Stage::Rise : Stage::Closed;
                }
                break;
            case Stage::Rise:
                phase_ += riseStep_;
                if (phase_ < 1.0f) {
                    gain_ = phase_ * phase_ * (3.0f - 2.0f * phase_);
                } else {
                    gain_ = 1.0f;
                    stage_ = Stage::Open;
                }
                break;
        }
    }

    Parameters params_;
    double sampleRate_ = 48000.0;
    KeyGate gate_;
    float gateGain_ = 0.0f;
    float pickG_ = 0.09f;
    std::array<std::array<float, kPickPoles>, 2> pickState_{};
    std::array<float, kHops> level_{}, pick_{};
    float refLevel_ = 0.0f, refPick_ = 0.0f, hopLevel_ = 0.0f, hopPick_ = 0.0f;
    float needLevel_ = 0.0f, needPick_ = 0.0f, confirmLevel_ = 0.0f, confirmPick_ = 0.0f;
    int hopLen_ = 192, hopPos_ = 0, hopIndex_ = 0;
    int confirmFrom_ = 24, confirmLen_ = 60, confirm_ = 0;
    int refractoryLen_ = 2400, refractory_ = 0;
    int rearmLen_ = 19200, absent_ = 0;
    float threshold_ = 0.00316f, ratio_ = 2.0f;
    float riseStep_ = 0.0f, dropStep_ = 0.0f, closeStep_ = 0.0f, fadeStep_ = 0.0f;
    float mixTarget_ = 1.0f, mix_ = 1.0f, on_ = 0.0f;
    Stage stage_ = Stage::Closed;
    float gain_ = 0.0f, from_ = 0.0f, phase_ = 0.0f;
    bool idle_ = true;
    bool primed_ = false;
    unsigned swells_ = 0;
};

} // namespace buzzrig
