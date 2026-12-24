#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

#include "LiveProbe.h"
#include "TailLaw.h"

namespace buzzrig {

// Reverse Delay core (23-reverse-delay-core). No JUCE, latency 0 (the reverse
// time is the effect itself and is not reported as PDC).
//
// HEADS. timeMs is the length N of one reversed fragment, h = N/2 (rounded to
// samples). A head that starts at sample T reads x[T-1-p] at sample T+p, so a
// recorded sample m comes out at t = 2T-1-m, and the head's distance behind the
// write pointer is 2p+1 <= 2N. A new head starts every hop. During a hop of
// length L the new head rises with r = sin^2(pi/2 * q/L) and the previous one
// falls with 1-r (q = 0..L-1): two Hann halves offset by half a window.
//
// TIME CHANGE. The sum r + (1-r) is 1 by construction, whatever the hop
// lengths are. A head latches, when it starts, the length of its FALLING half
// (the next hop); its rising half has to equal the fall of the previous head.
// So after a Time change one head has a hybrid window (old rise, new fall) and
// all later ones have the new length. Nothing changes inside a running hop.
//
// MIX. Same law as TapeDelayPedal: wet = min(1, mix/0.75),
// dry = min(1, (1-mix)/0.25) (dry at unity up to 75 %, muted at 100 %).
//
// STABILITY. Loop: reversed read K -> one-pole low-pass -> one-pole high-pass
// -> times g <= 0.95 -> soft limit -> ring.
// Constant Time: every output of K is a convex combination of two ring samples
// (row sum 1) and every ring sample is read by two heads with weights r and 1-r
// (column sum 1), so ||K||2 <= 1 by the Schur test, whatever the correlation of
// the heads. Both one-poles have |H(f)| <= 1 at every frequency (LP: 1 at DC,
// HP: scaled by (1+k)/2, 1 at Nyquist), the limiter has |s(v)| <= |v|. Hence
// ||ring|| <= ||input|| / (1-g): the loop cannot grow.
// Changing Time: column sums are no longer 1, so the energy argument does not
// hold for the windows around a change. What holds for ANY automation is an
// absolute bound: stored samples are input (clamped to +-16) plus feedback
// limited to +-2. The limiter is linear below |1|.
//
// OFF / RESET. The ring is never zeroed: positions count from the last clear
// and anything recorded before it reads as silence (O(1) clear). on=false
// fades over 15 ms (input to the line included), then clears. Re-enabling
// before the fade has finished keeps the content. With TailLaw::ring (13-fx-tails) only the input fades, the heads go on
// reading until 2N + 50 ms have been silent, and then it clears.
class ReverseDelay {
public:
    static constexpr float kMinTimeMs = 100.0f, kMaxTimeMs = 2000.0f;
    static constexpr float kMaxFeedback = 95.0f;

    struct Params {
        bool on = false;
        float timeMs = 500.0f;    // one reversed fragment; sync is resolved by the caller
        float feedback = 30.0f;   // %, 0..95
        float mix = 35.0f;        // %, 0..100
        float lowCutHz = 100.0f;  // 20..1000, inside the loop
        float highCutHz = 6000.0f; // 1000..16000, inside the loop
    };

    // Allocates. The ring holds at least twice the longest fragment.
    void prepare(double sampleRate) {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(8000.0, sampleRate) : 48000.0;
        maxHalf_ = static_cast<std::int64_t>(std::llround(kMaxTimeMs * sampleRate_ / 2000.0));
        std::size_t size = 1;
        while (size < static_cast<std::size_t>(4 * maxHalf_ + 4)) size <<= 1;
        for (auto& r : ring_) r.assign(size, 0.0f);
        mask_ = static_cast<std::int64_t>(size) - 1;
        smooth_ = static_cast<float>(1.0 - std::exp(-1.0 / (0.010 * sampleRate_)));
        enableStep_ = static_cast<float>(1.0 / (0.015 * sampleRate_));
        reset();
    }

    // O(1). The next process() starts exactly like a fresh instance.
    void reset() noexcept {
        clearState();
        firstBlock_ = true;
        ringOut_ = on_ = false;
    }

    // What OFF does to the tail, see TailLaw.h. isRinging(): switched off, and the tail still sounds. Audio thread, both.
    void setTailLaw(TailLaw law) noexcept { tailLaw_ = law; }
    bool isRinging() const noexcept { return ringOut_ && dirty_ && !on_; }

    // In place; right may be null (mono). Any block length.
    void process(float* left, float* right, int n, const Params& p) noexcept { process(left, right, n, p, NoProbe{}); }
    // As above; `probe` may read the tape, the heads and the repeats (16-post-live). The sound is the same.
    template <class ProbeType>
    void process(float* left, float* right, int n, const Params& p, ProbeType&& probe) noexcept {
        if (left == nullptr || n <= 0 || ring_[0].empty()) return;
        const Targets t = targets(p, sampleRate_);
        on_ = p.on;
        if (p.on) {
            ringOut_ = tailLaw_ == TailLaw::ring;
            tailSamples_ = quiet_ = 0;
        }
        if (firstBlock_) {
            firstBlock_ = false;
            enable_ = p.on ? 1.0f : 0.0f;
        }
        if (!p.on && enable_ <= 0.0f && !(ringOut_ && dirty_)) {
            if (dirty_) clearState();
            return; // exact dry
        }
        const std::int64_t half = std::clamp<std::int64_t>(
            std::llround(static_cast<double>(t.timeMs) * sampleRate_ / 2000.0), 1, maxHalf_);
        if (!dirty_) { // start of an epoch: no ramps, first head at position 0
            dirty_ = true;
            g_ = t.g; wet_ = t.wet; dry_ = t.dry; lp_ = t.lp; hp_ = t.hp;
            hop_ = nextHop_ = half;
            curStart_ = 0;
            prevStart_ = -half;
        }
        const float enableTarget = p.on ? 1.0f : 0.0f;
        float* const io[2] = {left, right};
        const std::int64_t freeSamples = static_cast<std::int64_t>(tail::kFreeSeconds * sampleRate_);
        const std::int64_t margin = static_cast<std::int64_t>(0.050 * sampleRate_);
        const float releaseGain = ringOut_ && !p.on ? tail::releaseGain(2.0 * static_cast<double>(hop_) / sampleRate_) : 1.0f;

        for (int i = 0; i < n; ++i) {
            if (enable_ != enableTarget) {
                const float d = enableTarget - enable_;
                enable_ = std::abs(d) <= enableStep_ ? enableTarget
                                                     : enable_ + (d > 0.0f ? enableStep_ : -enableStep_);
            }
            const bool closed = !p.on && enable_ <= 0.0f;
            // Fade finished inside this block, or the tail has: two heads read every sample within 2N.
            if (closed && (!ringOut_ || (t.wet <= 0.0f && wet_ <= 0.0f) || quiet_ > 4 * std::max({half, hop_, nextHop_}) + margin)) {
                clearState();
                return;
            }
            if (closed && tailSamples_ < freeSamples) ++tailSamples_;
            const float releaseTarget = closed && tailSamples_ >= freeSamples ? 1.0f : 0.0f;
            if (release_ != releaseTarget)
                release_ = std::clamp(release_ + (releaseTarget > 0.0f ? enableStep_ : -enableStep_), 0.0f, 1.0f);
            slide(g_, t.g); slide(wet_, t.wet); slide(dry_, t.dry);
            slide(lp_, t.lp); slide(hp_, t.hp);

            if (pos_ - curStart_ >= hop_) { // next head
                prevStart_ = curStart_;
                curStart_ = pos_;
                hop_ = nextHop_;
                nextHop_ = half;
            }
            const std::int64_t q = pos_ - curStart_;
            const float s = static_cast<float>(std::sin(0.5 * std::numbers::pi * static_cast<double>(q)
                                                        / static_cast<double>(hop_)));
            const float rise = s * s;
            const std::int64_t readCur = curStart_ - 1 - q;
            const std::int64_t readPrev = prevStart_ - 1 - (pos_ - prevStart_);

            const float wetGain = ringOut_ ? wet_ : wet_ * enable_;
            const float g = release_ > 0.0f ? g_ * (1.0f + release_ * (releaseGain - 1.0f)) : g_;
            float level = 0.0f;
            const float dryGain = 1.0f + (dry_ - 1.0f) * enable_;
            const std::size_t w = static_cast<std::size_t>(pos_ & mask_);
            const float hpScale = 0.5f * (1.0f + hp_);
            // The recording itself fades in over 15 ms after a clear: read
            // backwards, an abrupt start would be an abrupt stop in the wet.
            const float send = enable_ * std::min(1.0f, static_cast<float>(pos_ + 1) * enableStep_);
            float own[2] = {}, taped = 0.0f; // for the screen

            for (int c = 0; c < 2; ++c) {
                if (io[c] == nullptr) { // keep the unused line silent, not stale
                    ring_[c][w] = 0.0f;
                    lpZ_[c] = hpX_[c] = hpY_[c] = 0.0f;
                    continue;
                }
                const float in = io[c][i];
                const float dryIn = std::isfinite(in) ? in : 0.0f; // only used while processing
                const float a = read(c, readCur), b = read(c, readPrev);
                const float x = b + (a - b) * rise;
                lpZ_[c] = flush(lpZ_[c] + lp_ * (x - lpZ_[c]));
                const float y = flush(hpScale * (lpZ_[c] - hpX_[c]) + hp_ * hpY_[c]);
                hpX_[c] = lpZ_[c];
                hpY_[c] = y;
                level += std::abs(y);

                const float clean = std::isfinite(in) ? std::clamp(in, -16.0f, 16.0f) : 0.0f;
                ring_[c][w] = flush(clean * send + softLimit(g * y));

                if (wetGain != 0.0f || dryGain != 1.0f)
                    io[c][i] = dryIn * dryGain + y * wetGain;
                own[c] = y * wetGain;
                taped = std::max(taped, std::abs(ring_[c][w]));
            }
            probe.sound(i, own[0], io[1] != nullptr ? own[1] : own[0]);
            probe.tape(i, taped);
            probe(i, [&](auto& s) noexcept {
                s.ringing = ringOut_ && !p.on;
                s.headAge[0] = static_cast<std::int32_t>(q);
                s.headAge[1] = static_cast<std::int32_t>(pos_ - prevStart_);
                s.headHop = static_cast<std::int32_t>(hop_);
            });
            if (closed) quiet_ = level < tail::kSilence ? quiet_ + 1 : 0;
            ++pos_;
        }
    }

    int latencySamples() const noexcept { return 0; }

    // Time after the input stops until the repeats are 60 dB down. For constant
    // Time the ring obeys |v(t)| <= M*exp(-lambda*t), lambda = L/N, when
    // g*(r*e^(L*u) + (1-r)*e^(L*(u+1))) <= 1 for all u in [0,1), r = sin^2(pi*u/2)
    // (the two read distances are u*N and (u+1)*N). L is the largest such value;
    // one read span (2N) and a 5 % + 0.1 s margin for the filters are added.
    // Not on the audio path's inner loop, but allocation-free and bounded.
    static double tailSeconds(const Params& p) noexcept {
        if (!p.on) return 0.0;
        const Targets t = targets(p, 48000.0); // time and feedback only
        const double n = static_cast<double>(t.timeMs) * 0.001;
        const double g = static_cast<double>(t.g);
        double passes = 0.0;
        if (g > 1.0e-4) {
            double lo = 0.0, hi = -std::log(g);
            for (int it = 0; it < 30; ++it) {
                const double L = 0.5 * (lo + hi);
                double worst = 0.0;
                for (int k = 0; k <= 64; ++k) {
                    const double u = k / 64.0;
                    const double s = std::sin(0.5 * std::numbers::pi * u);
                    worst = std::max(worst, s * s * std::exp(L * u) + (1.0 - s * s) * std::exp(L * (u + 1.0)));
                }
                (g * worst <= 1.0 ? lo : hi) = L;
            }
            passes = std::log(1000.0) / std::max(lo, 1.0e-6);
        }
        return 1.05 * n * (2.0 + passes) + 0.1;
    }

private:
    struct Targets { float timeMs, g, wet, dry, lp, hp; };

    // Clamped parameters; non-finite values fall back to the defaults.
    static Targets targets(const Params& p, double sr) noexcept {
        const Params d;
        const float mix = std::clamp(finite(p.mix, d.mix), 0.0f, 100.0f) * 0.01f;
        const double high = std::min<double>(std::clamp(finite(p.highCutHz, d.highCutHz), 1000.0f, 16000.0f), 0.45 * sr);
        const double low = std::clamp(finite(p.lowCutHz, d.lowCutHz), 20.0f, 1000.0f);
        const double w = 2.0 * std::numbers::pi / sr;
        return {std::clamp(finite(p.timeMs, d.timeMs), kMinTimeMs, kMaxTimeMs),
                std::clamp(finite(p.feedback, d.feedback), 0.0f, kMaxFeedback) * 0.01f,
                std::min(1.0f, mix / 0.75f), std::min(1.0f, (1.0f - mix) / 0.25f),
                static_cast<float>(1.0 - std::exp(-w * high)), static_cast<float>(std::exp(-w * low))};
    }

    static float finite(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
    static float flush(float v) noexcept { return std::abs(v) < 1.0e-20f ? 0.0f : v; }
    static float softLimit(float v) noexcept {
        const float a = std::abs(v);
        return a <= 1.0f ? v : std::copysign(1.0f + std::tanh(a - 1.0f), v);
    }

    void clearState() noexcept {
        pos_ = 0;
        dirty_ = false;
        enable_ = 0.0f;
        tailSamples_ = quiet_ = 0;
        release_ = 0.0f;
        for (int c = 0; c < 2; ++c) lpZ_[c] = hpX_[c] = hpY_[c] = 0.0f;
    }

    void slide(float& v, float target) const noexcept {
        if (v == target) return;
        const float next = v + (target - v) * smooth_;
        v = (next == v || std::abs(target - next) < 1.0e-5f) ? target : next;
    }

    float read(int c, std::int64_t at) const noexcept {
        return at < 0 ? 0.0f : ring_[c][static_cast<std::size_t>(at & mask_)];
    }

    std::vector<float> ring_[2];
    std::int64_t mask_ = 0, maxHalf_ = 1;
    std::int64_t pos_ = 0, curStart_ = 0, prevStart_ = 0, hop_ = 1, nextHop_ = 1;
    double sampleRate_ = 48000.0;
    float smooth_ = 0.002f, enableStep_ = 0.001f;
    float enable_ = 0.0f, g_ = 0.0f, wet_ = 0.0f, dry_ = 1.0f, lp_ = 1.0f, hp_ = 1.0f;
    float lpZ_[2] = {}, hpX_[2] = {}, hpY_[2] = {};
    bool dirty_ = false, firstBlock_ = true;
    TailLaw tailLaw_ = TailLaw::cut;
    bool ringOut_ = false, on_ = false;        // the law of the last block that was on; on in the last block
    std::int64_t tailSamples_ = 0, quiet_ = 0; // since the input has closed; of them, the last ones without a sound
    float release_ = 0.0f;                     // 0..1: how much of the extra release is in
};

} // namespace buzzrig
