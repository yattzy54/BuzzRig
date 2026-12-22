#include "SplicePitchEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace polypitch {

namespace {
constexpr int kLagBatch = 8;
constexpr double kPi = 3.14159265358979323846;
inline int msToSamples(double ms, double sr) { return std::max(1, static_cast<int>(std::lround(ms * 0.001 * sr))); }

inline float normalizedFull(double xy, double ea, double eb) noexcept {
    if (ea < 1e-14 || eb < 1e-14)
        return (ea < 1e-14 && eb < 1e-14) ? 1.0f : 0.0f;
    return static_cast<float>(xy / std::sqrt(ea * eb));
}
} // namespace

void SplicePitchEngine::Biquad::setLPF(double sr, double fc, double q) {
    const double w0 = 2.0 * kPi * std::clamp(fc, 20.0, 0.49 * sr) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = static_cast<float>((1.0 - cw) * 0.5 / a0);
    b1 = static_cast<float>((1.0 - cw) / a0);
    b2 = b0;
    a1 = static_cast<float>(-2.0 * cw / a0);
    a2 = static_cast<float>((1.0 - alpha) / a0);
}

void SplicePitchEngine::prepare(double sampleRate, int numChannels, const Config& cfg) {
    cfg_ = cfg;
    sampleRate_ = std::max(8000.0, sampleRate);
    numChannels_ = std::clamp(numChannels, 1, kMaxChannels);

    minDelaySamples_ = std::max(4, msToSamples(cfg_.minDelayMs, sampleRate_));
    minJump_ = msToSamples(cfg_.minJumpMs, sampleRate_);
    maxJump_ = std::max(minJump_ + 2, msToSamples(cfg_.maxJumpMs, sampleRate_));
    corrWin_ = msToSamples(cfg_.corrWindowMs, sampleRate_);
    maxXfade_ = msToSamples(cfg_.maxXfadeMs, sampleRate_);
    minXfade_ = msToSamples(cfg_.minXfadeMs, sampleRate_);
    peakGuard_ = msToSamples(0.5, sampleRate_);
    corrWinMax_ = msToSamples(30.0, sampleRate_);
    decim_ = (sampleRate_ > 60000.0) ? 8 : 4; // power of two; keeps the tracker cost independent of rate
    trackWinDec_ = std::max(16, msToSamples(30.0, sampleRate_) / decim_);
    trackInterval_ = msToSamples(5.0, sampleRate_);
    onsetBackoff_ = std::max(minDelaySamples_ + 4, msToSamples(1.5, sampleRate_));
    silenceHoldSamples_ = msToSamples(3.0, sampleRate_);
    softMinLag_ = msToSamples(cfg_.softOnsetMinLagMs, sampleRate_);
    accMinLag_ = msToSamples(cfg_.accMinLagMs, sampleRate_);
    inPeakRel_ = static_cast<float>(std::pow(0.5, 1.0 / (cfg_.decayPeakMs * 0.001 * sampleRate_)));
    novWin_ = msToSamples(cfg_.novWinMs, sampleRate_);
    novBack_ = msToSamples(cfg_.novBackMs, sampleRate_);

    // Ring must hold: max delay (min + 2 * maxJump + xfade drift) + correlation window + margin
    const int needed = minDelaySamples_ + 3 * maxJump_ + 2 * maxXfade_ + 2 * corrWinMax_ + 64;
    int size = 1;
    while (size < needed) size <<= 1;
    ringMask_ = size - 1;
    for (auto& r : ring_) r.assign(static_cast<size_t>(size), 0.0f);
    midRing_.assign(static_cast<size_t>(size) + kLagBatch - 1, 0.0f);
    decMask_ = size / decim_ - 1;
    decRing_.assign(static_cast<size_t>(size / decim_), 0.0f);
    envMask_ = size / kEnvDecim - 1;
    envRing_.assign(static_cast<size_t>(size / kEnvDecim), 0.0f);

    ratioSmooth_ = 1.0 - std::exp(-1.0 / (0.005 * sampleRate_));
    aaBlendStep_ = 1.0f / static_cast<float>(msToSamples(4.0, sampleRate_));
    auto tc = [this](double sec) { return static_cast<float>(1.0 - std::exp(-1.0 / (sec * sampleRate_))); };
    envFastA_ = tc(0.0005);
    envFastR_ = tc(0.015);
    envSlowA_ = tc(0.025);
    envSlowR_ = tc(0.120);

    reset();
}

void SplicePitchEngine::reset() {
    for (auto& r : ring_) std::fill(r.begin(), r.end(), 0.0f);
    std::fill(midRing_.begin(), midRing_.end(), 0.0f);
    std::fill(decRing_.begin(), decRing_.end(), 0.0f);
    std::fill(envRing_.begin(), envRing_.end(), 0.0f);
    decAcc_ = 0.0f;
    midPower_ = sidePower_ = 0.0f;
    period_ = 0;
    periodConf_ = 0.0f;
    trackCountdown_ = 0;
    for (auto& ch : aa_)
        for (auto& b : ch) b.reset();
    n_ = 0;
    ratio_ = targetRatio_;
    aaRatio_ = 0.0;
    aaActive_ = (targetRatio_ > 1.0001);
    aaBlend_ = aaActive_ ? 1.0f : 0.0f;
    aaUpdateCounter_ = 0;
    if (aaActive_)
        updateAntiAlias(targetRatio_);
    cur_.delay = static_cast<double>(minDelaySamples_);
    old_ = cur_;
    inXfade_ = false;
    xfadePos_ = xfadeLen_ = 0;
    checkCountdown_ = 0;
    unisonSteps_ = 0;
    spliceCount_ = 0;
    envFast_ = envSlow_ = 0.0f;
    inEnv_ = outEnv_ = 0.0f;
    onsetPrev_ = 0.0f;
    xfadeFast_ = false;
    onsetCooldown_ = 0;
    lastOnsetPos_ = -1;
    onsetPending_ = false;
    softOnsetPending_ = false;
    softOnsetPos_ = -1;
    softCooldown_ = 0;
    inPeak_ = 0.0f;
    pcHist_[0] = pcHist_[1] = pcHist_[2] = 0.0f;
    novUntil_ = -1;
    riseCandPos_ = -1;
    riseAbove_ = false;
    silentSamples_ = 0;
    mixSnap_ = true;
    mixRampPending_ = true;
    mixRampPos_ = mixRampTotal_ = 0;
}

void SplicePitchEngine::setSemitones(float semitones) noexcept {
    targetRatio_ = std::pow(2.0, static_cast<double>(semitones) / 12.0);
}

void SplicePitchEngine::updateAntiAlias(double ratio) {
    const double effRatio = std::max(ratio, 1.0);
    if (aaRatio_ > 0.0 && std::abs(effRatio - aaRatio_) < 2e-3 * effRatio)
        return;
    aaRatio_ = effRatio;
    const double fc = 0.45 * sampleRate_ / effRatio;
    for (auto& ch : aa_) {
        ch[0].setLPF(sampleRate_, fc, 0.54119610);
        ch[1].setLPF(sampleRate_, fc, 1.30656296);
    }
}

float SplicePitchEngine::readCubic(const std::vector<float>& ring, double pos) const noexcept {
    const double fl = std::floor(pos);
    const auto i = static_cast<int64_t>(fl);
    const float t = static_cast<float>(pos - fl);
    const float xm1 = ring[static_cast<size_t>((i - 1) & ringMask_)];
    const float x0 = ring[static_cast<size_t>(i & ringMask_)];
    const float x1 = ring[static_cast<size_t>((i + 1) & ringMask_)];
    const float x2 = ring[static_cast<size_t>((i + 2) & ringMask_)];
    // Catmull-Rom
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

float SplicePitchEngine::corrFull(int64_t endA, int64_t endB, int W, int stride) const noexcept {
    double xy = 0.0, ea = 0.0, eb = 0.0;
    for (int k = 0; k < W; k += stride) {
        const float x = midRing_[static_cast<size_t>((endA - W + k) & ringMask_)];
        const float y = midRing_[static_cast<size_t>((endB - W + k) & ringMask_)];
        xy += static_cast<double>(x) * y;
        ea += static_cast<double>(x) * x;
        eb += static_cast<double>(y) * y;
    }
    return normalizedFull(xy, ea, eb);
}

float SplicePitchEngine::corrDec(int64_t endA, int64_t endB, int Wd) const noexcept {
    double xy = 0.0, ea = 0.0, eb = 0.0;
    for (int k = 0; k < Wd; ++k) {
        const float x = decRing_[static_cast<size_t>((endA - Wd + k) & decMask_)];
        const float y = decRing_[static_cast<size_t>((endB - Wd + k) & decMask_)];
        xy += static_cast<double>(x) * y;
        ea += static_cast<double>(x) * x;
        eb += static_cast<double>(y) * y;
    }
    if (ea < 1e-14 || eb < 1e-14)
        return 0.0f;
    return static_cast<float>(xy / std::sqrt(ea * eb));
}

void SplicePitchEngine::trackPeriod() noexcept {
    // Normalised autocorrelation of the decimated mid signal: the dominant repetition lag of the
    // material (fundamental period for single notes, common period / best self-similarity for chords).
    const int64_t endD = (n_ - minDelaySamples_) / decim_;
    const int Wd = trackWinDec_;
    const int lagLo = std::max(2, minJump_ / decim_ / 2);
    const int lagHi = maxJump_ / decim_ + 2;
    float best = 0.0f;
    std::array<float, kMaxTrackLags> c{};
    const int nLags = std::min(lagHi - lagLo + 1, kMaxTrackLags);
    for (int i = 0; i < nLags; ++i) {
        c[static_cast<size_t>(i)] = corrDec(endD, endD - (lagLo + i), Wd);
        best = std::max(best, c[static_cast<size_t>(i)]);
    }
    if (best < 0.5f) {
        periodConf_ = best;
        return;
    }
    // Smallest lag that is a local maximum within 92 % of the best (avoids octave-down errors)
    int pick = -1;
    for (int i = 1; i + 1 < nLags; ++i) {
        const float v = c[static_cast<size_t>(i)];
        if (v >= 0.92f * best && v >= c[static_cast<size_t>(i - 1)] && v >= c[static_cast<size_t>(i + 1)]) {
            pick = i;
            break;
        }
    }
    if (pick < 0) {
        periodConf_ = 0.0f;
        return;
    }
    // Refine at full resolution
    const int64_t end = n_ - minDelaySamples_;
    const int coarse = (lagLo + pick) * decim_;
    const int Wf = std::min(corrWinMax_, std::max(corrWin_, coarse + coarse / 2));
    float bc = -1.0f;
    int bl = coarse;
    for (int l = coarse - decim_ - 1; l <= coarse + decim_ + 1; ++l) {
        const float v = corrFull(end, end - l, Wf, 2);
        if (v > bc) { bc = v; bl = l; }
    }
    period_ = bl;
    periodConf_ = bc;
}

void SplicePitchEngine::searchJump(double curDelay, int jMin, int jMax, int dir, double& bestJ, float& bestCorr) const noexcept {
    bestJ = jMin;
    bestCorr = 0.0f;
    if (jMax < jMin)
        return;

    const int64_t pr = n_ - static_cast<int64_t>(std::lround(curDelay));
    auto endFor = [&](int J) { return (dir < 0) ? pr + J : pr - J; };
    auto latPenalty = [&](int J, float weight) {
        // On up-shift (dir > 0) newDelay = curDelay + J (smaller J = lower latency).
        // On down-shift (dir < 0) newDelay = curDelay - J (larger J = lower latency).
        const int dist = (dir < 0) ? std::max(0, jMax - J) : J;
        return weight * static_cast<float>(dist) / static_cast<float>(maxJump_);
    };

    float bestScore = -1e9f;
    if (periodConf_ >= 0.6f && period_ > 0) {
        // Candidates at whole multiples of the tracked period, refined locally without intra-peak bias
        // (avoids biasing broad low-frequency correlation peaks flat while still favouring lower latency).
        const int P = period_;
        const int Wf = std::min(corrWinMax_, std::max(corrWin_, P + P / 2));
        const int r = std::max(3, P / 40 + 2);
        const float multBias = (dir < 0) ? 0.08f : 0.15f;
        for (int k = std::max(1, (jMin - r) / P); k * P - r <= jMax; ++k) {
            const int c = k * P;
            float peakCorr = -1e9f;
            int peakJ = std::clamp(c, jMin, jMax);
            int J = std::max(jMin, c - r);
            const int last = std::min(jMax, c + r);
            // Vectorise across adjacent lags, never across time: each lane accumulates
            // in exactly the same order as corrFull(pr, endFor(J), Wf, 2).
            for (; J + kLagBatch - 1 <= last; J += kLagBatch) {
                const auto endB = endFor(dir < 0 ? J : J + kLagBatch - 1);
                double ea = 0.0;
                double xy[kLagBatch]{}, eb[kLagBatch]{};
                for (int t = 0; t < Wf; t += 2) {
                    const double x = midRing_[static_cast<size_t>((pr - Wf + t) & ringMask_)];
                    const float* ys = midRing_.data() + ((endB - Wf + t) & ringMask_);
                    ea += x * x;
                    for (int i = 0; i < kLagBatch; ++i) {
                        const double y = ys[i];
                        xy[i] += x * y;
                        eb[i] += y * y;
                    }
                }
                // Compare in ascending J order, including ties on flat peaks.
                for (int i = 0; i < kLagBatch; ++i) {
                    const int lane = dir < 0 ? i : kLagBatch - 1 - i;
                    const float v = normalizedFull(xy[lane], ea, eb[lane]);
                    if (v > peakCorr) { peakCorr = v; peakJ = J + i; }
                }
            }
            for (; J <= last; ++J) {
                const float v = corrFull(pr, endFor(J), Wf, 2);
                if (v > peakCorr) { peakCorr = v; peakJ = J; }
            }
            const float score = peakCorr - latPenalty(c, multBias);
            if (score > bestScore) { bestScore = score; bestJ = peakJ; bestCorr = peakCorr; }
        }
        if (bestScore > -1e8f) {
            // Sub-sample refinement (parabola through the correlation at J-1, J, J+1)
            const int J0 = static_cast<int>(bestJ);
            if (J0 - 1 >= jMin && J0 + 1 <= jMax) {
                const float ym = corrFull(pr, endFor(J0 - 1), Wf, 1);
                const float y0 = corrFull(pr, endFor(J0), Wf, 1);
                const float yp = corrFull(pr, endFor(J0 + 1), Wf, 1);
                const float den = ym - 2.0f * y0 + yp;
                if (den < -1e-9f)
                    bestJ = static_cast<double>(J0) + static_cast<double>(std::clamp(0.5f * (ym - yp) / den, -0.5f, 0.5f));
            }
            return;
        }
        if (periodConf_ >= 0.8f)
            return; // periodic material but no whole-period jump fits yet: wait (bestCorr = 0)
    }

    // Fallback: coarse scan on the decimated signal, then local refinement
    const int Wd = std::max(4, corrWin_ / decim_);
    const int64_t prD = pr / decim_;
    int coarseJ = jMin;
    for (int Jd = std::max(1, jMin / decim_); Jd * decim_ <= jMax; ++Jd) {
        const int64_t pcD = (dir < 0) ? prD + Jd : prD - Jd;
        const float v = corrDec(prD, pcD, Wd);
        const float score = v - latPenalty(Jd * decim_, static_cast<float>(cfg_.lagBias));
        if (score > bestScore) { bestScore = score; coarseJ = Jd * decim_; }
    }
    float bf = -1e9f;
    for (int J = std::max(jMin, coarseJ - decim_ - 1); J <= std::min(jMax, coarseJ + decim_ + 1); ++J) {
        const float v = corrFull(pr, endFor(J), corrWin_, 1);
        if (v > bf) { bf = v; bestJ = J; }
    }
    bestCorr = bf;
}

bool SplicePitchEngine::findUnisonStep(double& via) const noexcept {
    // Whole-sample delay that goes well with the current head and is as close as possible in phase to the dry signal.
    // Coarse scan on the decimated signal: the target is a slope of the correlation, not a peak, so no refinement.
    const int from = static_cast<int>(std::lround(cur_.delay));
    int hi = from;
    // A step back repeats up to half a period. Allowed only while everything from there to the newest sample still repeats
    // with the tracked period: a legato note that the onset detector missed must not be followed by the old one again.
    if (periodConf_ >= 0.6f && period_ > 0) {
        const int back = from + period_ / 2;
        if (back <= minDelaySamples_ + 2 * maxJump_ && corrFull(n_, n_ - period_, back, 1) >= kUnisonSteadyCorr)
            hi = back;
    }
    if (lastOnsetPos_ >= 0)
        hi = static_cast<int>(std::min<int64_t>(hi, n_ - lastOnsetPos_)); // never in front of the attack
    const int Wd = trackWinDec_;
    const int64_t curD = (n_ - from) / decim_, dryD = (n_ - minDelaySamples_) / decim_;
    const float direct = corrDec(curD, dryD, Wd);
    if (direct >= kUnisonMinCorr)
        return false;
    float best = direct + 0.1f;
    bool found = false;
    for (int d = minDelaySamples_ + decim_; d <= hi; d += decim_) {
        const int64_t e = (n_ - d) / decim_;
        const float toDry = corrDec(e, dryD, Wd);
        if (toDry > best && corrDec(curD, e, Wd) >= kUnisonStepCorr) {
            best = toDry + 0.01f; // equal phases one period apart: keep the shorter delay
            via = d;
            found = true;
        }
    }
    return found;
}

void SplicePitchEngine::startSplice(double newDelay, float rho, int xfadeLen) noexcept {
    old_ = cur_;
    cur_.delay = newDelay;
    inXfade_ = true;
    xfadePos_ = 0;
    xfadeLen_ = std::max(1, xfadeLen);
    xfadeRho_ = std::clamp(rho, 0.0f, 1.0f);
    xfadeFast_ = false;
    ++spliceCount_;
}

void SplicePitchEngine::detectOnset(float mono) noexcept {
    float v = mono;
    if (cfg_.onsetHighpass) {
        v = mono - onsetPrev_; // first difference: +6 dB/oct, emphasises the pick transient
        onsetPrev_ = mono;
    }
    const float a = std::abs(v);
    envFast_ += (a > envFast_ ? envFastA_ : envFastR_) * (a - envFast_);
    envSlow_ += (a > envSlow_ ? envSlowA_ : envSlowR_) * (a - envSlow_);
    const float floorAbs = cfg_.onsetHighpass ? 0.0006f : 0.003f;
    if (cfg_.novDrop > 0.0) {
        const bool above = envFast_ > floorAbs && envFast_ > static_cast<float>(cfg_.novRise) * envSlow_;
        if (above && !riseAbove_) {
            riseCandPos_ = n_ - onsetBackoff_;
            if (n_ <= novUntil_ && softCooldown_ <= 0) {
                softOnsetPos_ = riseCandPos_;
                softOnsetPending_ = true;
                softCooldown_ = static_cast<int>(0.06 * sampleRate_);
                novUntil_ = -1;
            }
        }
        riseAbove_ = above;
    }
    if (softCooldown_ > 0)
        --softCooldown_;
    if (onsetCooldown_ > 0) {
        --onsetCooldown_;
        return;
    }
    if (envFast_ > floorAbs && envFast_ > static_cast<float>(cfg_.onsetRatio) * envSlow_ + 0.03f * floorAbs) {
        lastOnsetPos_ = n_ - onsetBackoff_;
        onsetPending_ = true;
        onsetCooldown_ = static_cast<int>(0.06 * sampleRate_);
    }
}

void SplicePitchEngine::process(const float* const* inputs, float* const* outputs, int numChannels, int numSamples) {
    const int nc = std::clamp(numChannels, 1, numChannels_);

    const double dMin = static_cast<double>(minDelaySamples_);
    const double maxDelay = static_cast<double>(ringMask_ - 2 * corrWinMax_ - 8);
    constexpr int kCheckInterval = 8;

    if (mixSnap_) {
        mix_ = mixTarget_;
        mixSnap_ = false;
    }
    if (mixRampPending_ && numSamples > 0) {
        // New glide from the current value; length = the next process() call unless given in setMix()
        mixRampPending_ = false;
        mixFrom_ = mix_;
        mixRampTotal_ = std::max(1, mixRampLen_ > 0 ? mixRampLen_ : numSamples);
        mixRampPos_ = 0;
    }
    const float mixFrom = mixFrom_;
    const float mixStep = (mixTarget_ - mixFrom) / static_cast<float>(mixRampTotal_);

    for (int i = 0; i < numSamples; ++i) {
        if (mixRampPos_ < mixRampTotal_) {
            ++mixRampPos_;
            mix_ = (mixRampPos_ == mixRampTotal_) ? mixTarget_ : mixFrom + mixStep * static_cast<float>(mixRampPos_);
        } else {
            mix_ = mixTarget_;
        }
        // 1. Ratio smoothing (fast enough for expression-pedal sweeps, no zipper)
        if (std::abs(targetRatio_ - ratio_) > 1e-9)
            ratio_ += ratioSmooth_ * (targetRatio_ - ratio_);
        else
            ratio_ = targetRatio_;

        // 1b. Click-free anti-aliasing LPF engage/release (crossfade over ~4 ms; never resets while audible)
        const bool wantAA = (ratio_ > 1.0001 || targetRatio_ > 1.0001);
        if (wantAA && !aaActive_) {
            for (auto& ch : aa_)
                for (auto& b : ch) b.reset();
            aaActive_ = true;
            aaRatio_ = 0.0;
            updateAntiAlias(std::max(ratio_, targetRatio_));
            aaUpdateCounter_ = 32;
        }
        if (aaActive_) {
            if (--aaUpdateCounter_ <= 0) {
                aaUpdateCounter_ = 32;
                updateAntiAlias(std::max(ratio_, targetRatio_));
            }
            const float targetBlend = wantAA ? 1.0f : 0.0f;
            if (aaBlend_ < targetBlend)
                aaBlend_ = std::min(targetBlend, aaBlend_ + aaBlendStep_);
            else if (aaBlend_ > targetBlend)
                aaBlend_ = std::max(targetBlend, aaBlend_ - aaBlendStep_);
        }

        // 2. Write input (anti-aliased for up-shift) and the mid signal used for correlation
        ++n_;
        const auto w = static_cast<size_t>(n_ & ringMask_);
        float mid = 0.0f, rawMono = 0.0f;
        for (int c = 0; c < nc; ++c) {
            float x = inputs[c][i];
            rawMono += x;
            if (aaActive_) {
                const float filt = aa_[static_cast<size_t>(c)][1].process(aa_[static_cast<size_t>(c)][0].process(x));
                x = x + aaBlend_ * (filt - x);
            }
            ring_[static_cast<size_t>(c)][w] = x;
            mid += x;
        }
        if (!wantAA && aaActive_ && aaBlend_ <= 0.0f)
            aaActive_ = false;
        midRing_[w] = mid / static_cast<float>(nc);
        float monoIn = rawMono / static_cast<float>(nc);
        if (cfg_.stereoSideFallback && nc == 2) {
            // Preserve linked read heads, and use the left-polarity side only
            // when the mid is substantially weaker. The power averages avoid
            // switching analysis signals at individual waveform zero crossings.
            const float side = 0.5f * (inputs[0][i] - inputs[1][i]);
            midPower_ += envFastR_ * (monoIn * monoIn - midPower_);
            sidePower_ += envFastR_ * (side * side - sidePower_);
            const float weight = std::clamp(1.0f - 4.0f * midPower_ / std::max(sidePower_, 1e-20f), 0.0f, 1.0f);
            monoIn += weight * side;
            midRing_[w] += weight * 0.5f * (ring_[0][w] - ring_[1][w]);
        }
        // Mirror the prefix for contiguous reads across the ring boundary in searchJump.
        if (w < kLagBatch - 1)
            midRing_[w + static_cast<size_t>(ringMask_) + 1] = midRing_[w];
        decAcc_ += midRing_[w];
        if ((n_ % decim_) == 0) {
            decRing_[static_cast<size_t>((n_ / decim_) & decMask_)] = decAcc_ * (1.0f / static_cast<float>(decim_));
            decAcc_ = 0.0f;
        }
        if (--trackCountdown_ <= 0) {
            trackCountdown_ = trackInterval_;
            trackPeriod();
            if (cfg_.novDrop > 0.0) {
                const float pcNow = std::max(0.0f, periodConf_);
                const float pcMax = std::max(pcHist_[0], std::max(pcHist_[1], pcHist_[2]));
                if (pcMax >= 0.85f && pcMax - pcNow >= static_cast<float>(cfg_.novDrop) && novUntil_ < n_) {
                    if (riseCandPos_ >= 0 && n_ - riseCandPos_ <= novBack_ && softCooldown_ <= 0) {
                        softOnsetPos_ = riseCandPos_;
                        softOnsetPending_ = true;
                        softCooldown_ = static_cast<int>(0.06 * sampleRate_);
                    } else {
                        novUntil_ = n_ + novWin_;
                    }
                }
                pcHist_[2] = pcHist_[1];
                pcHist_[1] = pcHist_[0];
                pcHist_[0] = pcNow;
            }
        }
        if (cfg_.onsetTracking)
            detectOnset(monoIn);
        // Track input level for abrupt note-end detection
        const float absIn = std::abs(monoIn);
        inEnv_ += (absIn > inEnv_ ? envFastA_ : envFastR_) * (absIn - inEnv_);
        inPeak_ = std::max(inEnv_, inPeak_ * inPeakRel_);
        {
            // short-term input level history (max |x| per kEnvDecim samples) for the up-shift jump-back guard
            float& e = envRing_[static_cast<size_t>((n_ / kEnvDecim) & envMask_)];
            e = ((n_ % kEnvDecim) == 0) ? absIn : std::max(e, absIn);
        }
        if (absIn < 0.0005f)
            ++silentSamples_;
        else
            silentSamples_ = 0;

        // 3. Splice decisions
        const double r = ratio_;
        // Note end: the input falls well below its recent peak (choke / palm mute / release)
        const bool decaying = (cfg_.decayDrop > 0.0 && inPeak_ > 0.0005f &&
                               inEnv_ < static_cast<float>(cfg_.decayDrop) * inPeak_);
        const bool abruptSilence = (silentSamples_ >= silenceHoldSamples_ && cur_.delay > dMin + 1.0 && outEnv_ > 0.002f);
        if (inXfade_ && !xfadeFast_) {
            if (onsetPending_ && cfg_.onsetInterruptsXfade) {
                const double since = static_cast<double>(n_ - lastOnsetPos_);
                if (r <= 1.0 + 1e-6 || since >= onsetBackoff_) {
                    const float t = (static_cast<float>(xfadePos_) + 0.5f) / static_cast<float>(xfadeLen_);
                    xfadeFastFrom_ = 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * t);
                    xfadeFast_ = true;
                    xfadeFastPos_ = 0;
                }
            } else if (abruptSilence) {
                const float t = (static_cast<float>(xfadePos_) + 0.5f) / static_cast<float>(xfadeLen_);
                xfadeFastFrom_ = 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * t);
                xfadeFast_ = true;
                xfadeFastPos_ = 0;
            }
        }
        if (!inXfade_) {
            bool decided = false;

            // Onset: jump the head to the attack start. Down-shift: immediately (the head is slower than
            // real time, the attack material only accumulates). Up-shift: the head runs faster than real
            // time, so wait until about one period of post-attack material exists; otherwise the next
            // splice would have to jump back in front of the attack (gap + repeated pick, "flam").
            if (onsetPending_) {
                const double since = static_cast<double>(n_ - lastOnsetPos_);
                double needed = static_cast<double>(onsetBackoff_);
                if (r > 1.0 + 1e-6) {
                    const double P = (periodConf_ >= 0.6f && period_ > 0) ? static_cast<double>(period_) : 0.005 * sampleRate_;
                    needed = std::max(needed, kHardMinDelay + P * (r - 1.0) / r + 8.0);
                    needed = std::min(needed, dMin + 0.006 * sampleRate_);
                }
                if (since >= needed) {
                    onsetPending_ = false;
                    // Head has not reached the attack yet: jump straight to it
                    if (cur_.delay - since > 0.0003 * sampleRate_) {
                        startSplice(since, 0.0f, minXfade_);
                        decided = true;
                    }
                } else if (r > 1.0 + 1e-6) {
                    decided = true; // hold splices until the attack jump has happened
                }
            }

            // Soft onset (legato note change, no pick transient) on down-shift: if the head trails far behind,
            // jump straight to the new note instead of waiting for a whole-period correlation peak.
            if (softOnsetPending_) {
                softOnsetPending_ = false;
                if (!decided && r < 1.0 - 1e-6) {
                    const double since = static_cast<double>(n_ - softOnsetPos_);
                    if (cur_.delay - since > static_cast<double>(softMinLag_)) {
                        startSplice(since, 0.0f, minXfade_);
                        decided = true;
                    }
                }
            }

            if (!decided && abruptSilence) {
                startSplice(dMin, 0.0f, minXfade_);
                decided = true;
            }

            if (!decided && --checkCountdown_ <= 0) {
                checkCountdown_ = kCheckInterval;
                if (std::abs(targetRatio_ - 1.0) > 1e-6)
                    unisonSteps_ = 0; // the pedal left the heel before the return was over
                const int64_t p = n_ - static_cast<int64_t>(std::lround(cur_.delay));

                if (std::abs(r - 1.0) <= 1e-6 && std::abs(targetRatio_ - 1.0) <= 1e-6 && cur_.delay > dMin + 0.5) {
                    // Returning to unison (e.g. WOW pedal at heel 0%): crossfade back to exact dMin. At unison the
                    // head stands still, so a phase opposed to the dry signal stays opposed however long we wait:
                    // then turn the phase in steps small enough for a level crossfade, the last one onto dMin.
                    const float direct = corrFull(p, n_ - minDelaySamples_, corrWin_, 2);
                    double via = 0.0;
                    if (direct < kUnisonMinCorr && unisonSteps_ < kMaxUnisonSteps && findUnisonStep(via)) {
                        ++unisonSteps_;
                        const float corr = corrFull(p, n_ - static_cast<int64_t>(via), corrWin_, 2);
                        startSplice(via, corr, maxXfade_);
                    } else {
                        unisonSteps_ = 0;
                        startSplice(dMin, std::max(0.0f, direct), maxXfade_);
                    }
                } else if (r < 1.0 - 1e-6) {
                    // Down-shift: if input abruptly dropped to silence while the read head is still
                    // trailing in a loud sustain, jump straight to dMin to avoid an echo fragment.
                    if (r < 1.0 - 1e-6 && cur_.delay > dMin + minJump_ && inEnv_ < 0.001f && outEnv_ > 4.0f * inEnv_ + 0.002f) {
                        startSplice(dMin, 0.0f, minXfade_);
                    } else {
                    // Down-shift (delay grows) or settling back to the minimum delay at unison
                    const double avail = cur_.delay - dMin;
                    int jHi = std::min(maxJump_, static_cast<int>(std::floor(avail)));
                    if (lastOnsetPos_ > p)
                        jHi = std::min(jHi, static_cast<int>(lastOnsetPos_ - p)); // never skip an attack
                    int jLo = std::min(minJump_, static_cast<int>(std::floor(avail)));
                    const bool decayJump = decaying && cfg_.decayDrop > 0.0 && avail >= 2.0 * minJump_;
                    const bool forced = avail >= static_cast<double>(maxJump_) || decayJump;
                    if (decayJump)
                        jLo = std::min(jHi, std::max(jLo, static_cast<int>(cfg_.decayJumpFrac * avail)));
                    if (jHi >= jLo && jLo >= 1 && (avail >= minJump_ || std::abs(r - 1.0) <= 1e-6)) {
                        double J = jLo;
                        float corr = 0.0f;
                        searchJump(cur_.delay, jLo, jHi, -1, J, corr);
                        // Accept only a confirmed correlation peak: if the best lag sits at the upper edge of the
                        // range the true peak may still be ahead (early acceptance of a rising flank detunes the output).
                        const bool peakInside = J <= jHi - peakGuard_;
                        float accept = static_cast<float>(cfg_.acceptCorr);
                        if (cfg_.accRel > 0.0 && avail > accMinLag_) {
                            const float selfSim = std::max(0.0f, periodConf_);
                            const float rel = std::min(accept, std::max(static_cast<float>(cfg_.accFloor), static_cast<float>(cfg_.accRel) * selfSim));
                            const double resid = cur_.delay - J - dMin;
                            if (cfg_.accResidMs <= 0.0 || resid <= cfg_.accResidMs * 0.001 * sampleRate_)
                                accept = rel;
                        }
                        if ((corr >= accept && peakInside) || forced) {
                            const double drift = std::max(1.0 - r, 1e-3);
                            const int L = std::clamp(static_cast<int>(cfg_.xfadeFraction * J / drift), minXfade_, maxXfade_);
                            startSplice(cur_.delay - J, corr, L);
                        }
                    }
                    }
                } else if (r > 1.0 + 1e-6) {
                    // Up-shift (delay shrinks): splice back before the head reaches the minimum delay
                    const double drift = r - 1.0;
                    const double lNeed = std::min(static_cast<double>(maxXfade_), cfg_.xfadeFraction * minJump_ / drift);
                    // Shortly after an attack the head may run below the nominal minimum delay (down to the hard
                    // causal minimum) and must never jump back in front of the attack.
                    const int64_t room = (lastOnsetPos_ >= 0) ? p - lastOnsetPos_ : INT64_MAX;
                    const bool protect = room < static_cast<int64_t>(maxJump_) + minJump_;
                    const double floorDelay = protect ? kHardMinDelay : dMin;
                    if (cur_.delay - floorDelay <= drift * (lNeed + kCheckInterval) + 1.0) {
                        if (silentSamples_ >= silenceHoldSamples_ && cur_.delay <= dMin + 4.0 &&
                            cur_.delay + 4.0 < static_cast<double>(silentSamples_)) {
                            cur_.delay = dMin;
                        } else {
                            int jLo = minJump_;
                            int jHi = maxJump_;
                            if (decaying) {
                                // Input is dying away: do not jump back into the louder past (echo of a fragment)
                                const int shortJ = (periodConf_ >= 0.6f && period_ > 0) ? period_ + period_ / 20 + 3 : 2 * minJump_;
                                jHi = std::max(jLo + 2, std::min(jHi, shortJ));
                            }
                            if (cfg_.upEnvRatio > 0.0 &&
                                (cfg_.upEnvGate <= 0.0 || inEnv_ < static_cast<float>(cfg_.upEnvGate) * inPeak_)) {
                                // Do not jump back into material much louder than the input now (note end -> echo)
                                const float lim = static_cast<float>(cfg_.upEnvRatio) * std::max(inEnv_, 1e-4f);
                                const int64_t base = n_ - static_cast<int64_t>(std::lround(cur_.delay));
                                int ok = jHi;
                                for (int J = jLo; J <= jHi; J += kEnvDecim) {
                                    float m = 0.0f; // level of the segment the new head would play (about 2 windows ahead of target)
                                    for (int k = 0; k < 3; ++k)
                                        m = std::max(m, envRing_[static_cast<size_t>(((base - J) / kEnvDecim + k) & envMask_)]);
                                    if (m > lim) { ok = J - kEnvDecim; break; }
                                }
                                jHi = std::max(std::min(jHi, jLo + 2), ok);
                            }
                            if (protect) {
                                jHi = static_cast<int>(std::min<int64_t>(jHi, std::max<int64_t>(room, 1)));
                                jLo = std::min(jLo, jHi);
                                jLo = std::max(jLo, std::min(16, jHi));
                            }
                            double J = jLo;
                            float corr = 0.0f;
                            searchJump(cur_.delay, jLo, jHi, +1, J, corr);
                            const double newDelay = std::min(cur_.delay + J, maxDelay);
                            const double lCausal = (cur_.delay - 2.0) / drift; // old head must stay causal
                            const int L = std::clamp(static_cast<int>(std::min(cfg_.xfadeFraction * J / drift, lCausal)), 1, maxXfade_);
                            startSplice(newDelay, corr, L);
                        }
                    }
                }
            }
        }

        // 4. Read heads and crossfade
        const double posCur = static_cast<double>(n_) - cur_.delay;
        float g = 1.0f, a = 0.0f, b = 1.0f;
        double posOld = 0.0;
        if (inXfade_) {
            const float t = (static_cast<float>(xfadePos_) + 0.5f) / static_cast<float>(xfadeLen_);
            b = 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * t);
            if (xfadeFast_) {
                const float u = (static_cast<float>(xfadeFastPos_) + 0.5f) / static_cast<float>(minXfade_);
                b = xfadeFastFrom_ + (1.0f - xfadeFastFrom_) * (0.5f - 0.5f * std::cos(static_cast<float>(kPi) * std::min(u, 1.0f)));
            }
            a = 1.0f - b;
            g = 1.0f / std::sqrt(std::max(a * a + b * b + 2.0f * xfadeRho_ * a * b, 1e-6f));
            posOld = static_cast<double>(n_) - old_.delay;
        }
        const double posDry = static_cast<double>(n_) - dMin;
        float outAbs = 0.0f;
        for (int c = 0; c < nc; ++c) {
            const auto& ring = ring_[static_cast<size_t>(c)];
            float y = readCubic(ring, posCur);
            if (inXfade_)
                y = g * (a * readCubic(ring, posOld) + b * y);
            outAbs += std::abs(y);
            if (mix_ < 0.999f)
                y = mix_ * y + (1.0f - mix_) * readCubic(ring, posDry);
            outputs[c][i] = y;
        }
        outAbs /= static_cast<float>(nc);
        outEnv_ += (outAbs > outEnv_ ? envFastA_ : envFastR_) * (outAbs - outEnv_);

        // 5. Advance heads
        const double step = 1.0 - r;
        cur_.delay = std::clamp(cur_.delay + step, 2.0, maxDelay);
        if (inXfade_) {
            old_.delay = std::clamp(old_.delay + step, 2.0, maxDelay);
            ++xfadePos_;
            if (xfadeFast_ && ++xfadeFastPos_ >= minXfade_) {
                xfadeFast_ = false;
                inXfade_ = false;
            } else if (!xfadeFast_ && xfadePos_ >= xfadeLen_) {
                inXfade_ = false;
            }
        }
    }
}

} // namespace polypitch
