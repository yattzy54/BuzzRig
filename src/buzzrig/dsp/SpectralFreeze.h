#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "dsp/RealFFT.h"

namespace buzzrig {

// Spectral Freeze core (25-freeze): captures the spectrum of the last ~0.34 s and holds it as a steady pad.
// Separate from the Shimmer Freeze in ReverbEngine. No JUCE, no allocation or locks after prepare().
//
// Signal path
//   out     = x + Level * bypassFade * (voice A + voice B). The dry signal is never delayed or scaled.
//   history : the input is always recorded, so a press captures what has ALREADY sounded.
//   capture : two Hann frames of N samples, ending at the press (A) and one hop H = N/8 earlier (B).
//             The power spectrum L + R is cut into regions at the minima between its peaks. The phase step of a
//             region per hop is arg(A * conj(B)) at its peak bin, summed over both channels: no frequency estimate
//             and no unwrapping, and a steady partial continues with its own frequency and phase. Only the
//             peak bin is used: the others leak from a neighbouring low note (A1 + B1: 2.3 bins apart).
//   hold    : frame k = A with every region rotated k times, inverse FFT, Hann window, overlap-add (8 frames,
//             the sum of Hann^2 is 3). Bin magnitudes never change, so the level cannot build up.
//             A small random walk (kPhaseWalk per hop) keeps beats between partials from repeating exactly.
//             The walk restarts from the seed at every capture: the same input gives the same output.
//   stereo  : one rotation per region for both channels, so level and phase between them are kept in every bin.
//   voices  : two, so a new chord can be captured while the previous one is still being released.
//
// Load: at most one FFT-sized job per N/512 samples (32 at 48 kHz), placed by sample count. The output does not
// depend on the block size. The first frames take onsetDelaySamples() after the press, then the Attack begins.
class SpectralFreeze {
public:
    struct Parameters {
        bool on = false;            // module switch
        bool freeze = false;        // rising edge captures, falling edge releases
        float levelPercent = 50.0f; // 0..100, linear gain of the held sound
        float attackMs = 50.0f;     // 5..2000
        float releaseMs = 500.0f;   // 20..5000
    };

    static constexpr int kOverlap = 8;
    static constexpr int kStepsPerHop = 64;
    // FFT 4, regions 2, first frames 16, frames of the other voice up to 4, grid alignment 1.
    static constexpr int kOnsetSteps = 27;
    static constexpr float kPhaseWalk = 0.08f;     // rad RMS per hop
    static constexpr float kLowCutHz = 20.0f;      // bins below are dropped (DC, rumble)
    static constexpr float kEmptyPower = 1.0e-12f; // mean square of the window: a quieter capture is empty
    static constexpr float kBypassMs = 15.0f;
    static constexpr float kStealMs = 5.0f;
    static constexpr std::uint32_t kDefaultSeed = 0x9E3779B9u;

    // windowOrder 0 selects 2^14 samples up to 50 kHz, 2^15 up to 100 kHz, 2^16 above (0.33..0.37 s).
    // Other values are for measurements. Allocates; call outside the audio thread.
    void prepare(double sampleRate, std::uint32_t seed = kDefaultSeed, int windowOrder = 0) {
        sampleRate_ = std::max(8000.0, sampleRate);
        seed_ = seed != 0 ? seed : kDefaultSeed;
        if (windowOrder <= 0) windowOrder = sampleRate_ <= 50000.0 ? 14 : sampleRate_ <= 100000.0 ? 15 : 16;
        n_ = 1 << std::clamp(windowOrder, 11, 17);
        hop_ = n_ / kOverlap;
        step_ = hop_ / kStepsPerHop;
        mask_ = 2 * n_ - 1;
        fft_.resize(n_);
        const auto n = static_cast<std::size_t>(n_);
        const std::size_t bins = n / 2 + 1;
        window_.resize(n);
        for (int i = 0; i < n_; ++i)
            window_[static_cast<std::size_t>(i)] =
                static_cast<float>(0.5 - 0.5 * std::cos(6.283185307179586 * i / n_));
        for (auto& h : history_) h.assign(2 * n, 0.0f);
        for (auto& b : earlier_) { b.re.assign(bins, 0.0f); b.im.assign(bins, 0.0f); }
        work_.re.assign(bins, 0.0f);
        work_.im.assign(bins, 0.0f);
        frame_.assign(n, 0.0f);
        power_.assign(bins, 0.0f);
        for (auto& v : voices_) {
            for (auto& s : v.spec) { s.re.assign(bins, 0.0f); s.im.assign(bins, 0.0f); }
            for (auto& o : v.ola) o.assign(2 * n, 0.0f);
            v.regions.assign(bins, Region{});
        }
        levelCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate_ * 0.010)));
        bypassStep_ = 1.0f / static_cast<float>(samples(kBypassMs));
        reset();
    }

    // Drops the held sound and the history (transport stop, seek, sample rate change). If Freeze stays pressed,
    // the module is silent until it is pressed again.
    void reset() noexcept {
        for (auto& h : history_) std::fill(h.begin(), h.end(), 0.0f);
        for (auto& v : voices_) v.state = State::Idle;
        held_ = -1;
        capturePending_ = false;
        pos_ = 0;
        untilStep_ = step_;
        level_ = levelTarget_;
        bypass_ = params_.on ? 1.0f : 0.0f;
    }

    // Once per block or automation segment; edges take effect at the next processed sample.
    void setParameters(const Parameters& p) noexcept {
        const bool pressed = p.freeze && !params_.freeze;
        const bool released = !p.freeze && params_.freeze;
        const bool enabled = p.on && !params_.on;
        params_ = p;
        params_.levelPercent = limit(p.levelPercent, 0.0f, 100.0f);
        params_.attackMs = limit(p.attackMs, 5.0f, 2000.0f);
        params_.releaseMs = limit(p.releaseMs, 20.0f, 5000.0f);
        levelTarget_ = params_.levelPercent * 0.01f;
        if (released) {
            capturePending_ = false;
            if (held_ >= 0) release(voices_[held_], releaseTailSamples());
            held_ = -1;
        }
        if (p.on && p.freeze && (pressed || (enabled && held_ < 0))) capturePending_ = true;
        if (!p.on) capturePending_ = false;
    }

    // In place, any n. Channels above the second pass through untouched.
    void process(float* const* ch, int numCh, int n) noexcept {
        if (numCh <= 0 || n <= 0 || n_ == 0) return;
        const int channels = std::min(numCh, 2);
        for (int at = 0; at < n;) {
            if (capturePending_) tryCapture(channels);
            // Segments end at every state change, so the result does not depend on the host block.
            int len = std::min(n - at, untilStep_);
            for (const auto& v : voices_) len = std::min(len, untilEvent(v));
            record(ch, channels, at, len);
            render(ch, channels, at, len);
            at += len;
            pos_ += len;
            untilStep_ -= len;
            if (untilStep_ == 0) {
                untilStep_ = step_;
                runStep();
            }
        }
    }

    int latencySamples() const noexcept { return 0; } // dry path, for the host
    int onsetDelaySamples() const noexcept { return kOnsetSteps * step_; } // press -> start of the Attack
    int windowSamples() const noexcept { return n_; }
    int hopSamples() const noexcept { return hop_; }
    // The held sound does not decay: report an infinite tail while this is true, Release otherwise.
    bool holding() const noexcept { return held_ >= 0; }
    bool active() const noexcept {
        return capturePending_ || voices_[0].state != State::Idle || voices_[1].state != State::Idle;
    }
    int releaseTailSamples() const noexcept { return samples(params_.releaseMs); }

private:
    enum class State { Idle, Prepare, Attack, Hold, Release };
    struct Spectrum { std::vector<float> re, im; };
    struct Region {
        int begin = 0, peak = 0;
        float stepRe = 1.0f, stepIm = 0.0f; // rotation per hop
        float re = 1.0f, im = 0.0f;         // current rotation
    };
    struct Voice {
        State state = State::Idle;
        int channels = 1;
        int job = 0;                // capture jobs done
        int frame = 1, frameCh = 0; // next frame and channel to synthesise
        std::int64_t origin = 0;    // press position: frame k covers [origin - N + kH, origin + kH)
        int fadePos = 0, fadeLen = 1;
        float gain = 0.0f, fadeFrom = 0.0f;
        std::uint32_t rng = 1;
        int numRegions = 0;
        Spectrum spec[2];
        std::vector<float> ola[2];
        std::vector<Region> regions;
    };

    // NaN becomes the lower limit.
    static float limit(float x, float lo, float hi) noexcept { return x > lo ? std::min(x, hi) : lo; }

    int samples(float ms) const noexcept {
        return std::max(1, static_cast<int>(sampleRate_ * 0.001 * static_cast<double>(ms) + 0.5));
    }

    int untilEvent(const Voice& v) const noexcept {
        switch (v.state) {
            case State::Prepare: return static_cast<int>(v.origin + onsetDelaySamples() - pos_);
            case State::Attack:
            case State::Release: return v.fadeLen - v.fadePos;
            default: return n_;
        }
    }

    void release(Voice& v, int length) noexcept {
        if (v.state == State::Prepare) v.state = State::Idle; // nothing has sounded yet
        if (v.state == State::Idle) return;
        v.state = State::Release;
        v.fadeFrom = v.gain;
        v.fadePos = 0;
        v.fadeLen = length;
    }

    void tryCapture(int channels) noexcept {
        if (held_ >= 0) { release(voices_[held_], samples(kStealMs)); held_ = -1; }
        for (int i = 0; i < 2; ++i) {
            Voice& v = voices_[i];
            if (v.state != State::Idle) continue;
            v.state = State::Prepare;
            v.channels = channels;
            v.job = 0;
            v.frame = 1;
            v.frameCh = 0;
            v.origin = pos_;
            v.gain = 0.0f;
            v.rng = seed_;
            held_ = i;
            capturePending_ = false;
            return;
        }
        // Both voices are fading: shorten the one that is closer to its end and capture when it is done.
        Voice& a = voices_[0];
        Voice& b = voices_[1];
        const int steal = samples(kStealMs);
        const int leftA = a.fadeLen - a.fadePos, leftB = b.fadeLen - b.fadePos;
        if (std::min(leftA, leftB) > steal) release(leftA <= leftB ? a : b, steal);
    }

    void record(float* const* ch, int channels, int at, int len) noexcept {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < len; ++i) {
                const float x = c < channels ? ch[c][at + i] : 0.0f;
                // Also rejects NaN, so a bad sample cannot be held.
                history_[c][index(pos_ + i)] = std::abs(x) <= 64.0f ? x : 0.0f;
            }
    }

    void render(float* const* ch, int channels, int at, int len) noexcept {
        for (int i = 0; i < len; ++i) {
            if (level_ != levelTarget_) {
                level_ += levelCoef_ * (levelTarget_ - level_);
                // The step must be larger than half an ulp of level_, or the slew stalls short of the target.
                if (std::abs(level_ - levelTarget_) < 1.0e-4f) level_ = levelTarget_;
            }
            bypass_ = params_.on ? std::min(1.0f, bypass_ + bypassStep_) : std::max(0.0f, bypass_ - bypassStep_);
            const float out = level_ * bypass_;
            for (auto& v : voices_) {
                if (v.state == State::Idle || v.state == State::Prepare) continue;
                if (v.state != State::Hold) {
                    const float t = static_cast<float>(++v.fadePos) / static_cast<float>(v.fadeLen);
                    const float s = t * t * (3.0f - 2.0f * t);
                    v.gain = v.state == State::Attack ? s : v.fadeFrom * (1.0f - s);
                }
                const std::size_t k = index(pos_ + i);
                const float g = v.gain * out;
                if (g != 0.0f)
                    for (int c = 0; c < channels; ++c) ch[c][at + i] += g * v.ola[std::min(c, v.channels - 1)][k];
                for (int c = 0; c < v.channels; ++c) v.ola[c][k] = 0.0f;
            }
        }
        for (auto& v : voices_) {
            if (v.state == State::Prepare && pos_ + len == v.origin + onsetDelaySamples()) {
                v.state = State::Attack;
                v.fadePos = 0;
                v.fadeLen = samples(params_.attackMs);
            } else if (v.state == State::Attack && v.fadePos == v.fadeLen) {
                v.state = State::Hold;
                v.gain = 1.0f;
            } else if (v.state == State::Release && v.fadePos == v.fadeLen) {
                v.state = State::Idle;
            }
        }
    }

    // At most one job per call. Frames of a sounding voice have a deadline and go first.
    void runStep() noexcept {
        if (!params_.on && bypass_ == 0.0f) { // the bypass fade is over: the old chord must not come back
            for (auto& v : voices_) v.state = State::Idle;
            held_ = -1;
        }
        for (auto& v : voices_)
            if (v.state != State::Idle && v.state != State::Prepare
                && pos_ >= v.origin + static_cast<std::int64_t>(v.frame - kOverlap - 1) * hop_) {
                synthesise(v);
                return;
            }
        for (auto& v : voices_)
            if (v.state == State::Prepare) { prepareStep(v); return; }
    }

    void prepareStep(Voice& v) noexcept {
        const int ffts = 2 * v.channels;
        if (v.job < ffts) {
            const int c = v.job / 2;
            const bool late = v.job % 2 == 0;
            if (v.job == 0) capturedPower_ = 0.0f;
            if (late) std::fill(v.ola[c].begin(), v.ola[c].end(), 0.0f);
            analyse(v.origin - (late ? 0 : hop_), c, late ? v.spec[c] : earlier_[c], late);
        } else if (v.job == ffts) {
            // Hann^2 has a mean of 3/8.
            if (capturedPower_ < kEmptyPower * 0.375f * static_cast<float>(n_)) {
                v.state = State::Idle; // empty capture: exact silence
                held_ = -1;            // only the held voice can be in Prepare
                return;
            }
            findRegions(v);
        } else if (v.job == ffts + 1) {
            measureRotation(v);
        } else if (v.frame <= kOverlap) {
            synthesise(v);
        }
        ++v.job;
    }

    void analyse(std::int64_t end, int c, Spectrum& out, bool countPower) noexcept {
        float sum = 0.0f;
        for (int i = 0; i < n_; ++i) {
            const float x = history_[c][index(end - n_ + i)] * window_[static_cast<std::size_t>(i)];
            frame_[static_cast<std::size_t>(i)] = x;
            sum += x * x;
        }
        if (countPower) capturedPower_ += sum;
        fft_.forward(frame_.data(), out.re.data(), out.im.data());
        const int low = std::min(n_ / 2, static_cast<int>(std::ceil(kLowCutHz * n_ / sampleRate_)));
        std::fill(out.re.begin(), out.re.begin() + low, 0.0f);
        std::fill(out.im.begin(), out.im.begin() + low, 0.0f);
        out.re.back() = out.im.back() = 0.0f;
    }

    void findRegions(Voice& v) noexcept {
        const int bins = n_ / 2 + 1;
        for (int k = 0; k < bins; ++k) {
            float p = 0.0f;
            for (int c = 0; c < v.channels; ++c) p += sq(v.spec[c].re[k]) + sq(v.spec[c].im[k]);
            power_[k] = p;
        }
        v.numRegions = 0;
        int lastPeak = -1;
        // Nearest neighbours only: two low notes a tone apart (A1 + B1) are 2.3 bins from each other.
        for (int k = 1; k < bins - 1; ++k) {
            const float p = power_[k];
            if (!(p > power_[k - 1] && p >= power_[k + 1])) continue;
            int begin = 0;
            if (lastPeak >= 0) {
                begin = lastPeak + 1;
                for (int j = begin; j < k; ++j)
                    if (power_[j] < power_[begin]) begin = j;
            }
            v.regions[v.numRegions++] = Region{begin, k};
            lastPeak = k;
        }
        if (v.numRegions == 0) v.regions[v.numRegions++] = Region{};
    }

    int regionEnd(const Voice& v, int r) const noexcept {
        return r + 1 < v.numRegions ? v.regions[r + 1].begin : n_ / 2 + 1;
    }

    void measureRotation(Voice& v) noexcept {
        for (int r = 0; r < v.numRegions; ++r) {
            Region& g = v.regions[r];
            float re = 0.0f, im = 0.0f;
            for (int c = 0; c < v.channels; ++c) {
                const float ar = v.spec[c].re[g.peak], ai = v.spec[c].im[g.peak];
                const float br = earlier_[c].re[g.peak], bi = earlier_[c].im[g.peak];
                re += ar * br + ai * bi;
                im += ai * br - ar * bi;
            }
            const float mag = std::sqrt(re * re + im * im);
            if (mag > 1.0e-18f) { g.stepRe = re / mag; g.stepIm = im / mag; }
        }
    }

    void synthesise(Voice& v) noexcept {
        if (v.frameCh == 0)
            for (int r = 0; r < v.numRegions; ++r) {
                Region& g = v.regions[r];
                v.rng ^= v.rng << 13; v.rng ^= v.rng >> 17; v.rng ^= v.rng << 5;
                // Uniform within +-sqrt(3) * kPhaseWalk; 1 + jw, normalised, rotates by about w.
                const float w = kPhaseWalk * 1.7320508f * static_cast<float>(static_cast<std::int32_t>(v.rng)) * 0x1p-31f;
                const float sr = g.stepRe - w * g.stepIm, si = g.stepIm + w * g.stepRe;
                const float re = g.re * sr - g.im * si, im = g.re * si + g.im * sr;
                const float norm = 1.0f / std::sqrt(re * re + im * im);
                g.re = re * norm;
                g.im = im * norm;
            }
        const Spectrum& s = v.spec[v.frameCh];
        for (int r = 0; r < v.numRegions; ++r) {
            const Region g = v.regions[r];
            for (int k = g.begin, end = regionEnd(v, r); k < end; ++k) {
                work_.re[k] = s.re[k] * g.re - s.im[k] * g.im;
                work_.im[k] = s.re[k] * g.im + s.im[k] * g.re;
            }
        }
        fft_.inverse(work_.re.data(), work_.im.data(), frame_.data());
        const std::int64_t start = v.origin + static_cast<std::int64_t>(v.frame - kOverlap) * hop_;
        // Samples before the onset are never read, and the reader would not clear them.
        const int from = static_cast<int>(std::max<std::int64_t>(0, v.origin + onsetDelaySamples() - start));
        auto& ola = v.ola[v.frameCh];
        for (int i = from; i < n_; ++i)
            ola[index(start + i)] += frame_[static_cast<std::size_t>(i)] * window_[static_cast<std::size_t>(i)] * (1.0f / 3.0f);
        if (++v.frameCh == v.channels) { v.frameCh = 0; ++v.frame; }
    }

    static float sq(float x) noexcept { return x * x; }
    std::size_t index(std::int64_t p) const noexcept { return static_cast<std::size_t>(p & mask_); }

    Parameters params_;
    double sampleRate_ = 48000.0;
    std::uint32_t seed_ = kDefaultSeed;
    int n_ = 0, hop_ = 0, step_ = 1;
    std::int64_t mask_ = 0, pos_ = 0;
    int untilStep_ = 1;
    int held_ = -1;
    bool capturePending_ = false;
    float capturedPower_ = 0.0f;
    float levelCoef_ = 0.0f, bypassStep_ = 0.0f;
    float levelTarget_ = 0.5f, level_ = 0.5f, bypass_ = 0.0f;

    polypitch::RealFFT fft_;
    std::vector<float> window_, frame_, power_;
    std::vector<float> history_[2];
    Spectrum earlier_[2], work_;
    Voice voices_[2];
};

} // namespace buzzrig
