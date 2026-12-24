#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "buzzrig/dsp/LiveProbe.h"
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
//             Peaks up to kPairBins apart still leak into each other: the two are solved as two Hann-windowed
//             sinusoids, and each one's share of the neighbouring region turns with its own partial. Only where
//             that model explains the bins (kPairMisfit), so noise and attacks are not touched.
//   hold    : frame k = A with every region rotated k times, inverse FFT, Hann window, overlap-add (8 frames,
//             the sum of Hann^2 is 3). Bin magnitudes never change, so the level cannot build up.
//             A small random walk (kPhaseWalk per hop) keeps beats between partials from repeating exactly.
//             The walk restarts from the seed at every capture: the same input gives the same output.
//   ceiling : partials with free phases sometimes pile up into a peak well above what was heard at the start.
//             Reference = the lower of the peaks of the first and the second second of the hold (one spike at the
//             start does not set it). From then on a soft knee keeps the voice within +2 dB of it, L and R alike.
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
    static constexpr int kPairBins = 4;
    static constexpr int kPairIterations = 4;
    static constexpr int kMaxPairs = 128; // the loudest ones: bounds the capture step (noise has thousands)
    static constexpr float kPairMisfit = 0.01f; // unexplained share of the power of a pair
    static constexpr float kPeakRefMs = 1000.0f; // each of the two reference windows
    static constexpr float kKnee = 1.1220185f;    // +1 dB over the reference peak
    static constexpr float kCeiling = 1.2589254f; // +2 dB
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
        pairPower_.assign(bins, 0.0f);
        for (auto& v : voices_) {
            for (auto& s : v.spec) { s.re.assign(bins, 0.0f); s.im.assign(bins, 0.0f); }
            for (auto& o : v.ola) o.assign(2 * n, 0.0f);
            v.regions.assign(bins, Region{});
            for (auto& s : v.leak) { s.re.assign(bins, 0.0f); s.im.assign(bins, 0.0f); }
            v.other.assign(bins, -1);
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
    void process(float* const* ch, int numCh, int n) noexcept { process(ch, numCh, n, NoProbe{}); }
    // As above; `probe` may read the held sound, its gain and what was caught (16-post-live). The sound is the same.
    template <class ProbeType>
    void process(float* const* ch, int numCh, int n, ProbeType&& probe) noexcept {
        if (numCh <= 0 || n <= 0 || n_ == 0) return;
        const int channels = std::min(numCh, 2);
        for (int at = 0; at < n;) {
            if (capturePending_) tryCapture(channels);
            // Segments end at every state change, so the result does not depend on the host block.
            int len = std::min(n - at, untilStep_);
            for (const auto& v : voices_) len = std::min(len, untilEvent(v));
            record(ch, channels, at, len);
            render(ch, channels, at, len, probe);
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
        float refPeak[2] = {}; // of the two reference windows
        int refLeft = 0;
        std::uint32_t rng = 1;
        int numRegions = 0;
        Spectrum spec[2];
        std::vector<float> ola[2];
        std::vector<Region> regions;
        Spectrum leak[2];       // part of a bin that belongs to the neighbouring partial
        std::vector<int> other; // its region, -1 for none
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
            v.refPeak[0] = v.refPeak[1] = 0.0f;
            v.refLeft = 2 * samples(kPeakRefMs);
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

    template <class ProbeType>
    void render(float* const* ch, int channels, int at, int len, ProbeType& probe) noexcept {
        for (int i = 0; i < len; ++i) {
            if (level_ != levelTarget_) {
                level_ += levelCoef_ * (levelTarget_ - level_);
                // The step must be larger than half an ulp of level_, or the slew stalls short of the target.
                if (std::abs(level_ - levelTarget_) < 1.0e-4f) level_ = levelTarget_;
            }
            bypass_ = params_.on ? std::min(1.0f, bypass_ + bypassStep_) : std::max(0.0f, bypass_ - bypassStep_);
            const float out = level_ * bypass_;
            float own[2] = {}; // for the screen
            for (auto& v : voices_) {
                if (v.state == State::Idle || v.state == State::Prepare) continue;
                if (v.state != State::Hold) {
                    const float t = static_cast<float>(++v.fadePos) / static_cast<float>(v.fadeLen);
                    const float s = t * t * (3.0f - 2.0f * t);
                    v.gain = v.state == State::Attack ? s : v.fadeFrom * (1.0f - s);
                }
                const std::size_t k = index(pos_ + i);
                const float g = v.gain * out * ceiling(v, k);
                if (g != 0.0f)
                    for (int c = 0; c < channels; ++c) {
                        ch[c][at + i] += g * v.ola[std::min(c, v.channels - 1)][k];
                        own[c] += g * v.ola[std::min(c, v.channels - 1)][k];
                    }
                for (int c = 0; c < v.channels; ++c) v.ola[c][k] = 0.0f;
            }
            probe.sound(at + i, own[0], own[channels - 1]);
            probe(at + i, [&](auto& s) noexcept { describe(s, pos_ + i); });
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

    // For the screen (16-post-live): the voice that is held, or the louder of those that fade.
    template <class Point>
    void describe(Point& s, std::int64_t now) const noexcept {
        using Hold = decltype(s.hold);
        const auto gainOf = [&](const Voice& v) { return v.state == State::Idle ? 0.0f : v.gain * level_ * bypass_; };
        const int first = held_ >= 0 ? held_ : gainOf(voices_[1]) > gainOf(voices_[0]) ? 1 : 0;
        const Voice& v = voices_[first];
        s.gain = gainOf(v);
        s.gain2 = gainOf(voices_[1 - first]);
        const bool sounds = v.state != State::Idle;
        if (sounds) {
            s.captureBack = static_cast<std::int32_t>(std::min<std::int64_t>(now - v.origin + n_, 0x7fffffff));
            s.captureLength = n_;
        }
        if (!params_.on) s.hold = sounds && bypass_ > 0.0f ? Hold::lettingGo : Hold::none;
        else if (capturePending_ || v.state == State::Prepare) s.hold = Hold::catching;
        else if (held_ >= 0) s.hold = Hold::held;
        else if (sounds) s.hold = Hold::lettingGo;
        else s.hold = params_.freeze ? Hold::empty : Hold::none;
    }

    // Gain for this sample, common to both channels: 1 up to the knee, the result never passes the ceiling.
    float ceiling(Voice& v, std::size_t k) noexcept {
        float m = 0.0f;
        for (int c = 0; c < v.channels; ++c) m = std::max(m, std::abs(v.ola[c][k]));
        if (v.refLeft > 0) {
            float& ref = v.refPeak[v.refLeft > samples(kPeakRefMs) ? 0 : 1];
            ref = std::max(ref, m);
            --v.refLeft;
            return 1.0f;
        }
        const float ref = std::min(v.refPeak[0], v.refPeak[1]);
        const float knee = kKnee * ref, room = (kCeiling - kKnee) * ref;
        if (!(m > knee) || !(room > 0.0f)) return 1.0f;
        return (knee + room * std::tanh((m - knee) / room)) / m;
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
        std::fill(v.other.begin(), v.other.end(), -1);
        separatePairs(v);
    }

    // Close pairs, ranked by the power of the weaker peak. power_ still holds the spectrum from findRegions().
    void separatePairs(Voice& v) noexcept {
        const auto close = [&](int r) { return v.regions[r + 1].peak - v.regions[r].peak <= kPairBins; };
        const auto weaker = [&](int r) { return std::min(power_[v.regions[r].peak], power_[v.regions[r + 1].peak]); };
        int count = 0;
        for (int r = 0; r + 1 < v.numRegions; ++r)
            if (close(r)) pairPower_[count++] = weaker(r);
        float floor = 0.0f;
        if (count > kMaxPairs) {
            std::nth_element(pairPower_.begin(), pairPower_.begin() + (kMaxPairs - 1), pairPower_.begin() + count,
                             [](float a, float b) { return a > b; });
            floor = pairPower_[kMaxPairs - 1];
        }
        for (int r = 0, done = 0; r + 1 < v.numRegions && done < kMaxPairs; ++r)
            if (close(r) && weaker(r) >= floor) { separate(v, r); ++done; }
    }

    // Hann-windowed sinusoid at f, seen in the bin d = k - f away: 1 / (d (1 - d^2)) times a factor of f alone.
    static float lobe(float d) noexcept {
        for (float pole : {-1.0f, 0.0f, 1.0f})
            if (std::abs(d - pole) < 1.0e-3f) d = pole + 1.0e-3f;
        return 1.0f / (d * (1.0f - d * d));
    }

    void separate(Voice& v, int r) noexcept {
        Region& a = v.regions[r];
        Region& b = v.regions[r + 1];
        const int ka = a.peak, kb = b.peak;
        const float binStep = 6.2831853f / kOverlap;
        const auto bins = [&](float re, float im, int k) {
            float w = std::atan2(im, re) - binStep * static_cast<float>(k % kOverlap);
            w -= 6.2831853f * std::round(w / 6.2831853f);
            return static_cast<float>(k) + w / binStep;
        };
        float fa = bins(a.stepRe, a.stepIm, ka), fb = bins(b.stepRe, b.stepIm, kb);
        float ca[2][2][2], inv[4];
        for (int it = 0;; ++it) {
            if (!(std::abs(fa - ka) < 1.0f && std::abs(fb - kb) < 1.0f && fb - fa > 1.0f)) return;
            const float aa = lobe(ka - fa), ab = lobe(ka - fb), ba = lobe(kb - fa), bb = lobe(kb - fb);
            const float det = aa * bb - ab * ba;
            if (!(std::abs(det) > 1.0e-12f)) return;
            inv[0] = bb / det; inv[1] = -ab / det; inv[2] = -ba / det; inv[3] = aa / det;
            float sa[2] = {0, 0}, sb[2] = {0, 0};
            for (int c = 0; c < v.channels; ++c) {
                float amp[2][2][2]; // [frame][partial][re, im]
                for (int t = 0; t < 2; ++t) {
                    const Spectrum& x = t == 0 ? v.spec[c] : earlier_[c];
                    for (int i = 0; i < 2; ++i) {
                        const float xa = i == 0 ? x.re[ka] : x.im[ka], xb = i == 0 ? x.re[kb] : x.im[kb];
                        amp[t][0][i] = inv[0] * xa + inv[1] * xb;
                        amp[t][1][i] = inv[2] * xa + inv[3] * xb;
                    }
                }
                for (int p = 0; p < 2; ++p) {
                    float* sum = p == 0 ? sa : sb;
                    sum[0] += amp[0][p][0] * amp[1][p][0] + amp[0][p][1] * amp[1][p][1];
                    sum[1] += amp[0][p][1] * amp[1][p][0] - amp[0][p][0] * amp[1][p][1];
                    ca[c][p][0] = amp[0][p][0];
                    ca[c][p][1] = amp[0][p][1];
                }
            }
            if (it == kPairIterations) {
                const auto set = [](Region& g, const float* s) {
                    const float m = std::sqrt(s[0] * s[0] + s[1] * s[1]);
                    if (m > 0.0f) { g.stepRe = s[0] / m; g.stepIm = s[1] / m; }
                };
                // Only where two steady partials explain the bins; noise and attacks stay as they were.
                float miss = 0.0f, all = 0.0f;
                for (int c = 0; c < v.channels; ++c)
                    for (int k = std::max(0, ka - 1); k <= std::min(n_ / 2, kb + 1); ++k) {
                        const float ga = lobe(k - fa), gb = lobe(k - fb);
                        miss += sq(v.spec[c].re[k] - ga * ca[c][0][0] - gb * ca[c][1][0])
                              + sq(v.spec[c].im[k] - ga * ca[c][0][1] - gb * ca[c][1][1]);
                        all += sq(v.spec[c].re[k]) + sq(v.spec[c].im[k]);
                    }
                if (!(miss <= kPairMisfit * all)) return;
                set(a, sa); set(b, sb);
                // Right half of a holds some of b, left half of b some of a.
                const auto share = [&](int from, int to, float f, int p, int owner) {
                    for (int k = from; k < to; ++k) {
                        const float g = lobe(k - f);
                        v.other[k] = owner;
                        for (int c = 0; c < v.channels; ++c) {
                            v.leak[c].re[k] = g * ca[c][p][0];
                            v.leak[c].im[k] = g * ca[c][p][1];
                        }
                    }
                };
                share(ka, regionEnd(v, r), fb, 1, r + 1);
                share(b.begin, kb + 1, fa, 0, r);
                return;
            }
            fa = bins(sa[0], sa[1], ka);
            fb = bins(sb[0], sb[1], kb);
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
                if (const int o = v.other[k]; o >= 0) { // the neighbour's part turns with the neighbour
                    const float re = v.regions[o].re - g.re, im = v.regions[o].im - g.im;
                    const float lr = v.leak[v.frameCh].re[k], li = v.leak[v.frameCh].im[k];
                    work_.re[k] += lr * re - li * im;
                    work_.im[k] += lr * im + li * re;
                }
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
    std::vector<float> window_, frame_, power_, pairPower_;
    std::vector<float> history_[2];
    Spectrum earlier_[2], work_;
    Voice voices_[2];
};

} // namespace buzzrig
