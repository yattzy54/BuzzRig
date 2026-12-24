#include "ReverbEngine.h"

#include "LiveProbe.h"
#include "LiveScreen.h"

#include <algorithm>
#include <cmath>

namespace buzzrig {

namespace {
// Shimmer: +12 st feed is low-passed (one-pole) before re-entering the loop. Linear interpolation used to do
// this implicitly (and sample-rate dependently); with Hermite reads the 8 kHz band was over-fed (+40 % RT60).
constexpr double kShimFeedLpHz = 5600.0;
// Shimmer wet: first-order high-pass blended in with the Shimmer amount. The reference Shimmer wet has
// 5-8 dB less energy below 250 Hz than its plain Reverb (impulse octave levels, reverb_1_0.5 vs reverb_0_0.5);
// on real guitar (shimmer_mid_A01..A06) this low end dominated the wet level.
constexpr double kShimWetHpHz = 200.0;
// FREEZE on an empty Shimmer: what counts as empty (peak in the delay lines, -80 dBFS) and as a note (input, -40 dBFS).
constexpr float kFreezeEmpty = 1.0e-4f;
constexpr float kFreezeOnset = 1.0e-2f;
// The tail after OFF is over when it has been silent for this long: more than a pass through predelay, lines and pitch grains.
constexpr double kTailQuietSeconds = 0.5;
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr float kPredelayMs = 21.27f; // + shortest FDN line (29.73 ms) = 51.0 ms total onset

// Mutually prime / incommensurate delay line lengths in milliseconds.
// Average ~45.99 ms.
constexpr std::array<float, FdnShimmerReverb::kNumLines> kDelayMs = {
    29.73f, 33.17f, 37.91f, 41.29f, 46.83f, 52.19f, 59.41f, 67.37f
};

// Profiles share the same orthogonal network and vary its physical time scales.
struct ReverbProfile {
    float predelayMs;
    float lineScale;
    float minT60;
    float decayRange;
    float highRatio;
    float earlyGain;
};

constexpr std::array<ReverbProfile, 5> kProfiles = {{
    {kPredelayMs, 1.0f, 0.48f, 9.60f, 1.0f, 0.0f},
    {18.0f, 0.45f, 0.25f, 1.8f, 0.65f, 0.20f},
    {34.0f, 1.30f, 0.80f, 7.0f, 0.55f, 0.12f},
    {9.0f, 0.58f, 0.50f, 4.2f, 0.80f, 0.08f},
    {kPredelayMs, 1.0f, 0.20f, 14.8f, 0.50f, 0.0f}
}};

// Gentle LFO rates (Hz) for subtle pitch/echo decorrelation.
constexpr std::array<float, FdnShimmerReverb::kNumLines> kLfoRatesHz = {
    0.23f, 0.31f, 0.37f, 0.43f, 0.29f, 0.41f, 0.47f, 0.53f
};

// Orthogonal fast Walsh-Hadamard transform (normalized by 1/sqrt(8)).
inline void hadamard8(std::array<float, FdnShimmerReverb::kNumLines>& x) noexcept {
    // Stage 1
    for (int i = 0; i < 8; i += 2) {
        const float a = x[i];
        const float b = x[i + 1];
        x[i]     = a + b;
        x[i + 1] = a - b;
    }
    // Stage 2
    for (int i = 0; i < 8; i += 4) {
        for (int j = 0; j < 2; ++j) {
            const float a = x[i + j];
            const float b = x[i + j + 2];
            x[i + j]     = a + b;
            x[i + j + 2] = a - b;
        }
    }
    // Stage 3
    constexpr float kNorm = 0.35355339059327376220f; // 1 / sqrt(8)
    for (int j = 0; j < 4; ++j) {
        const float a = x[j];
        const float b = x[j + 4];
        x[j]     = (a + b) * kNorm;
        x[j + 4] = (a - b) * kNorm;
    }
}
} // namespace

template <typename Sample>
void FdnShimmerReverb::BiquadOf<Sample>::setHPF(double sr, double freq, double q) noexcept {
    const double f = std::clamp(freq, 10.0, sr * 0.48);
    const double w0 = kTwoPi * f / sr;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double a0Inv = 1.0 / (1.0 + alpha);

    b0 = static_cast<Sample>((1.0 + cosw) * 0.5 * a0Inv);
    b1 = static_cast<Sample>(-(1.0 + cosw) * a0Inv);
    b2 = b0;
    a1 = static_cast<Sample>(-2.0 * cosw * a0Inv);
    a2 = static_cast<Sample>((1.0 - alpha) * a0Inv);
}

template <typename Sample>
void FdnShimmerReverb::BiquadOf<Sample>::setLPF(double sr, double freq, double q) noexcept {
    const double f = std::clamp(freq, 20.0, sr * 0.48);
    const double w0 = kTwoPi * f / sr;
    const double cosw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double a0Inv = 1.0 / (1.0 + alpha);

    b0 = static_cast<Sample>((1.0 - cosw) * 0.5 * a0Inv);
    b1 = static_cast<Sample>((1.0 - cosw) * a0Inv);
    b2 = b0;
    a1 = static_cast<Sample>(-2.0 * cosw * a0Inv);
    a2 = static_cast<Sample>((1.0 - alpha) * a0Inv);
}

void FdnShimmerReverb::OnePoleHP::setCutoff(double sr, double freq) noexcept {
    const double f = std::clamp(freq, 5.0, sr * 0.45);
    const double rc = 1.0 / (kTwoPi * f);
    const double dt = 1.0 / sr;
    a = rc / (rc + dt);
}

void FdnShimmerReverb::ShimmerShifter::prepare(double sampleRate, double grainSeconds) {
    // Grain duration in seconds keeps the character consistent across sample rates.
    grainSize = static_cast<float>(std::max(1024.0, std::round(sampleRate * grainSeconds)));
    bufSize = static_cast<int>(grainSize * 2.5f) + 64;
    buf.assign(static_cast<size_t>(bufSize), 0.0f);
    reset();
}

void FdnShimmerReverb::ShimmerShifter::reset() {
    std::fill(buf.begin(), buf.end(), 0.0f);
    writePos = 0;
    phase0 = 0.0f;
    phase1 = 0.5f;
}

void FdnShimmerReverb::prepare(double sampleRate, int maxBlockSize) {
    sampleRate_ = (sampleRate > 8000.0) ? sampleRate : 48000.0;
    maxBlockSize_ = std::max(1, maxBlockSize);

    // Predelay buffer (~51 ms)
    predelayLen_ = std::max(1, static_cast<int>(std::round(sampleRate_ * kPredelayMs * 0.001)));
    predelayBuf_.assign(static_cast<size_t>(std::ceil(sampleRate_ * 0.034) + 2), 0.0f);
    predelaySide_.assign(predelayBuf_.size(), 0.0f);
    predelayWrite_ = 0;

    // LFO modulation depth (~0.35 ms)
    lfoDepthSamples_ = static_cast<float>(sampleRate_ * 0.00035);
    const int modPad = static_cast<int>(std::ceil(lfoDepthSamples_)) + 8;

    for (int i = 0; i < kNumLines; ++i) {
        delayBaseSamples_[i] = static_cast<float>(sampleRate_ * kDelayMs[i] * 0.001);
        delayMaxLen_[i] = static_cast<int>(std::ceil(delayBaseSamples_[i])) + modPad;
        delayBufs_[i].assign(static_cast<size_t>(std::ceil(sampleRate_ * kDelayMs[i] * 0.001 * 1.30) + modPad + 2), 0.0f);
        writePos_[i] = 0;

        lfoPhase_[i] = static_cast<float>(i) / static_cast<float>(kNumLines);
        lfoInc_[i] = static_cast<float>(kLfoRatesHz[i] / sampleRate_);
    }

    configureMode(Mode::Legacy);
    ducker_.prepare(sampleRate_);
    shimmer_.prepare(sampleRate_);
    shimmerLeft_.prepare(sampleRate_, 0.22);
    shimmerRight_.prepare(sampleRate_, 0.22);
    shimWetLPL_.a = shimWetLPR_.a = static_cast<float>(std::exp(-kTwoPi * kShimWetHpHz / sampleRate_));
    shimFeedLP_.a = static_cast<float>(std::exp(-kTwoPi * std::min(kShimFeedLpHz, sampleRate_ * 0.45) / sampleRate_));

    // Mean magnitude of the 4-point Hermite read at 8 kHz over the fractional delay (the LFO sweeps it slowly):
    // -0.12 dB/pass at 48 kHz, -0.16 at 44.1, -0.01 at 96. The loop damping divides it out so RT60(8k) does not
    // depend on the sample rate.
    interpMag8k_ = static_cast<float>(std::sqrt(std::clamp(hermiteMagnitude(kTwoPi * std::min(8000.0, sampleRate_ * 0.45) / sampleRate_), 0.5, 1.0)));

    // 10 ms enable/disable ramp step
    enableStep_ = 1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.010));
    freezeStep_ = 1.0f / static_cast<float>(sampleRate_ * 0.020);
    freezePowerCoef_ = std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.050));
    freezeSettleSamples_ = static_cast<int>(sampleRate_ * 0.300);
    wasEnabled_ = false;
    enableGain_ = 0.0f;

    // 15 ms parameter smoothing coefficients (per-sample and per-32-sample sub-block)
    smoothCoef_ = std::exp(-1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.015)));
    smoothSubCoef_ = std::exp(-32.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.015)));

    // Force coefficient refresh on first process()
    lastLowCut_ = -1.0f;
    lastHighCut_ = -1.0f;
    lastDecay_ = -1.0f;
    lastShimmer_ = -1.0f;
    filterCoeffsValid_ = false;
    fbParamsValid_ = false;
    prepared_ = true;

    reset();
}

void FdnShimmerReverb::configureMode(Mode mode) noexcept {
    mode_ = mode;
    const auto& profile = kProfiles[static_cast<size_t>(mode_)];
    predelayLen_ = std::max(1, static_cast<int>(std::round(sampleRate_ * profile.predelayMs * 0.001)));
    constexpr std::array<float, 4> fractions{0.51f, 0.67f, 0.81f, 0.93f};
    for (size_t i = 0; i < fractions.size(); ++i)
        earlySamples_[i] = std::max(1, static_cast<int>(std::round(predelayLen_ * fractions[i])));
    const int modPad = static_cast<int>(std::ceil(lfoDepthSamples_)) + 8;
    for (int i = 0; i < kNumLines; ++i) {
        delayBaseSamples_[i] = static_cast<float>(sampleRate_ * kDelayMs[i] * 0.001 * profile.lineScale);
        delayMaxLen_[i] = static_cast<int>(std::ceil(delayBaseSamples_[i])) + modPad;
        releaseLineGain_[i] = tail::releaseGain(static_cast<double>(delayBaseSamples_[i]) / sampleRate_);
    }
    fbParamsValid_ = false;
}

// Called for every sample with FREEZE pressed until the tail is held. True: hold it from here on.
bool FdnShimmerReverb::freezeMayHold() noexcept {
    if (freezeStage_ == FreezeStage::released) { // just pressed
        if (freezeAmount_ > 0.0f || (freezeNeedsOnset_ ? onsetLeft_ : soundLeft_) > 0) {
            freezeStage_ = FreezeStage::held;
            return true;
        }
        freezeStage_ = FreezeStage::waiting;
    }
    if (freezeStage_ == FreezeStage::waiting) {
        int read = predelayWrite_ - predelayLen_; // what enters the network now, not what is still on its way to it
        if (read < 0) read += predelayLen_ + 1;
        if (std::max(std::abs(predelayBuf_[read]), std::abs(predelaySide_[read])) < kFreezeOnset)
            return false;
        freezeStage_ = FreezeStage::gathering;
        const float decaySeconds = 0.20f + 14.8f * smoothDecay_;
        freezeGatherLeft_ = static_cast<int>(static_cast<float>(sampleRate_) * std::clamp(0.25f * decaySeconds, 0.1f, 1.0f));
    }
    if (--freezeGatherLeft_ > 0)
        return false;
    freezeStage_ = soundLeft_ > 0 ? FreezeStage::held : FreezeStage::waiting;
    return freezeStage_ == FreezeStage::held;
}

void FdnShimmerReverb::clearAudioState() {
    freezeStage_ = FreezeStage::released;
    freezeGatherLeft_ = 0;
    soundLeft_ = onsetLeft_ = 0;
    tailSamples_ = quiet_ = 0;
    release_ = 0.0f;
    freezeAmount_ = 0.0f;
    freezeWetPower_ = freezeReferencePower_ = 0.0f;
    freezeHoldSamples_ = 0;
    freezeWetGain_ = 1.0f;
    ducker_.reset();
    std::fill(predelayBuf_.begin(), predelayBuf_.end(), 0.0f);
    std::fill(predelaySide_.begin(), predelaySide_.end(), 0.0f);
    sideHPF_.reset();
    sideLPF_.reset();
    predelayWrite_ = 0;

    for (int i = 0; i < kNumLines; ++i) {
        std::fill(delayBufs_[i].begin(), delayBufs_[i].end(), 0.0f);
        writePos_[i] = 0;
        dampLP_[i].reset();
        dampHP_[i].reset();
        // LFO phases restart too (were kept from prepare(): output after reset() depended on how long the
        // engine had run before, e.g. on the host's warm-up length).
        lfoPhase_[i] = static_cast<float>(i) / static_cast<float>(kNumLines);
    }

    shimmer_.reset();
    shimmerLeft_.reset();
    shimmerRight_.reset();
    for (auto& channel : stereoPitchLP_)
        for (auto& filter : channel) filter.reset();
    lastStereoPitchCutoff_ = -1.0f;
    shimFeedLP_.reset();
    shimWetLPL_.reset();
    shimWetLPR_.reset();
    inHPF_.reset();
    inLPF_.reset();
    outHPFL_.reset();
    outHPFR_.reset();
    outLPFL_.reset();
    outLPFR_.reset();
    paramsInitialized_ = false;
}

void FdnShimmerReverb::endTail() {
    clearAudioState();
    wasEnabled_ = false;
    modeGain_ = 1.0f;
}

void FdnShimmerReverb::reset() {
    clearAudioState();
    wasEnabled_ = false;
    enableGain_ = 0.0f;
    firstBlock_ = true;
    ring_ = on_ = false;
    modeGain_ = 1.0f;
}

float FdnShimmerReverb::solveOnePoleAlpha(float targetMag, float omega) noexcept {
    // Solve |(1 - a) / (1 - a * e^-jw)| = M for a in [0, 0.9999]
    const float m = std::clamp(targetMag, 0.01f, 0.9999f);
    const float m2 = m * m;
    const float c = std::cos(omega);

    // Quadratic: (1 - m2) a^2 + 2(m2 c - 1) a + (1 - m2) = 0
    const float A = 1.0f - m2;
    const float B = 2.0f * (m2 * c - 1.0f);
    const float disc = std::max(0.0f, B * B - 4.0f * A * A);
    const float a = (-B - std::sqrt(disc)) / (2.0f * A);
    return std::clamp(a, 0.0f, 0.995f);
}

void FdnShimmerReverb::updateFilterParams(float lowCutHz, float highCutHz, bool darkMode) noexcept {
    const float lc = std::clamp(lowCutHz, 20.0f, 2000.0f);
    float hc = std::clamp(highCutHz, mode_ == Mode::Shimmer ? 200.0f : 1000.0f, static_cast<float>(sampleRate_ * 0.45));
    if (darkMode)
        hc = std::min(hc, 6500.0f);

    inHPF_.setHPF(sampleRate_, lc);
    inLPF_.setLPF(sampleRate_, hc);
    if (mode_ == Mode::Shimmer) {
        sideHPF_.setHPF(sampleRate_, lc);
        sideLPF_.setLPF(sampleRate_, hc);
    }
    outHPFL_.setHPF(sampleRate_, lc);
    outHPFR_.setHPF(sampleRate_, lc);
    outLPFL_.setLPF(sampleRate_, hc);
    outLPFR_.setLPF(sampleRate_, hc);

    lastLowCut_ = lowCutHz;
    lastHighCut_ = highCutHz;
    lastFilterDarkMode_ = darkMode;
    filterCoeffsValid_ = true;
}

double FdnShimmerReverb::hermiteMagnitude(double w) noexcept {
    double acc = 0.0;
    constexpr int kSteps = 64;
    for (int k = 0; k < kSteps; ++k) {
        const double t = (k + 0.5) / kSteps;
        const double cm1 = -0.5 * t + t * t - 0.5 * t * t * t;
        const double c0 = 1.0 - 2.5 * t * t + 1.5 * t * t * t;
        const double c1 = 0.5 * t + 2.0 * t * t - 1.5 * t * t * t;
        const double c2 = -0.5 * t * t + 0.5 * t * t * t;
        const double re = cm1 * std::cos(w) + c0 + c1 * std::cos(w) + c2 * std::cos(2.0 * w);
        const double im = cm1 * std::sin(w) - c1 * std::sin(w) - c2 * std::sin(2.0 * w);
        acc += std::sqrt(re * re + im * im);
    }
    return acc / kSteps;
}

FdnShimmerReverb::DecayTargets FdnShimmerReverb::decayTargets(Mode mode, float d, float s, bool darkMode) noexcept {
    // Target mid (500 Hz) and high (8 kHz) RT60 curves fit to reference measurements:
    //   Reverb  50%: mid ~5.22 s, 8k ~2.74 s
    //   Reverb 100%: mid ~9.93 s, 8k ~3.93 s
    //   Shimmer 50%: mid ~15.38 s, 8k ~4.49 s
    //   Shimmer 100%: mid ~27.05 s, 8k ~5.52 s
    // Recalibrated 2026-12-20 after the switch to Hermite reads (reverb-shimmer-interp.md): octave RT60
    // 125 Hz..8 kHz within -5..+5 % on Reverb 50/100 %; same on 44.1/48/96 kHz within 4 %.
    const float revMidT60 = 0.48f + 9.60f * d;       // was 0.50 + 10.60 d (linear interpolation)
    const float revHiT60  = 1.90f + 1.10f * d;       // was 2.10 + 3.80 d

    // Shimmer: the +12 st feed (shimInject) carries energy upwards, so the loop DC/mid T60 is set
    // shorter and the feed stronger to balance octave RT60 125 Hz..8 kHz (reverb-cal, 2026-12-19).
    const float shmMidT60 = 3.00f + 21.50f * d;      // was 2.00 + 23.00 d; BB 13.91 s / 25.97 s
    const float shmHiT60  = 1.70f + 3.00f * d;       // was 4.20 + 3.30 d; octaves 125 Hz..8 kHz within +-9 %

    const auto& profile = kProfiles[static_cast<size_t>(mode)];
    float targetMidT60 = mode == Mode::Legacy ? revMidT60 + s * (shmMidT60 - revMidT60)
                                                       : profile.minT60 + profile.decayRange * d;
    if (mode == Mode::Shimmer) {
        // The shifted projections lose energy on each traversal. Longer requested
        // decays use less replacement per traversal, with compensation for its
        // measured contribution to the inverse mid-band RT60.
        targetMidT60 /= 1.0f - 0.17f * std::min(targetMidT60, 2.0f) * s;
    }
    float targetHiT60        = revHiT60  + s * (shmHiT60  - revHiT60);
    if (mode != Mode::Legacy)
        targetHiT60 = targetMidT60 * profile.highRatio;
    if (darkMode)
        targetHiT60 *= 0.65f; // was 0.72: RT60(8k) dark/normal 0.86 -> 0.81 (<= 0.85)

    targetHiT60 = std::min(targetHiT60, targetMidT60 * 0.98f);
    return {targetMidT60, targetHiT60};
}

// The loop of updateFeedbackParams() at one frequency: the line gain, the two filters and the reads, over all lines.
double FdnShimmerReverb::decayTime(double hz, Mode mode, float decay, float shimmerAmt, bool darkMode, double sampleRate) noexcept {
    const float d = std::clamp(decay, 0.0f, 1.0f);
    const auto [mid, high] = decayTargets(mode, d, std::clamp(shimmerAmt, 0.0f, 1.0f), darkMode);
    const double w = kTwoPi * std::min(hz, sampleRate * 0.45) / sampleRate, w8k = kTwoPi * std::min(8000.0, sampleRate * 0.45) / sampleRate;
    const double interp8k = std::sqrt(std::clamp(hermiteMagnitude(w8k), 0.5, 1.0));
    OnePoleHP cut;
    cut.setCutoff(sampleRate, 8.0f + 4.0f * d);
    const auto pole = [w](double a) { return std::sqrt(1.0 - 2.0 * a * std::cos(w) + a * a); }; // |1 - a e^-jw|
    const double common = cut.a * pole(1.0) / pole(cut.a) * hermiteMagnitude(w);
    double seconds = 0.0, decades = 0.0;
    for (const float ms : kDelayMs) {
        const double line = ms * 0.001 * kProfiles[static_cast<size_t>(mode)].lineScale;
        const double gMid = std::pow(10.0, -3.0 * line / std::max(0.1f, mid)), gHigh = std::pow(10.0, -3.0 * line / std::max(0.1f, high));
        const double a = solveOnePoleAlpha(static_cast<float>(gHigh / (std::max(gMid, 1.0e-6) * interp8k)), static_cast<float>(w8k));
        seconds += line;
        decades -= std::log10(std::min(gMid, 0.9995) * (1.0 - a) / pole(a) * common);
    }
    return 3.0 * seconds / std::max(decades, 1.0e-9);
}

void FdnShimmerReverb::updateFeedbackParams(float decay, float shimmerAmt, bool darkMode) noexcept {
    const float d = std::clamp(decay, 0.0f, 1.0f);
    const float s = std::clamp(shimmerAmt, 0.0f, 1.0f);

    const auto& profile = kProfiles[static_cast<size_t>(mode_)];
    const auto [targetMidT60, targetHiT60] = decayTargets(mode_, d, s, darkMode);

    // Gentle HPF in the loop to match slight low-end (125 Hz) roll-off in reference RT60
    const float hpFreq = 8.0f + 4.0f * d;
    const float omega8k = static_cast<float>(kTwoPi * std::min(8000.0, sampleRate_ * 0.45) / sampleRate_);

    const bool snapTargets = !fbParamsValid_;
    for (int i = 0; i < kNumLines; ++i) {
        const float delaySec = (kDelayMs[i] * 0.001f) * profile.lineScale;
        const float gMid = std::pow(10.0f, -3.0f * delaySec / std::max(0.1f, targetMidT60));
        const float gHi  = std::pow(10.0f, -3.0f * delaySec / std::max(0.1f, targetHiT60));
        const float targetLpMag = gHi / (std::max(gMid, 1e-6f) * interpMag8k_);

        targetLineGain_[i] = std::clamp(gMid, 0.0f, 0.9995f);
        targetDampLpA_[i] = solveOnePoleAlpha(targetLpMag, omega8k);
        if (snapTargets) {
            lineGain_[i] = targetLineGain_[i];
            dampLP_[i].a = targetDampLpA_[i];
        }
        dampHP_[i].setCutoff(sampleRate_, hpFreq);
    }

    lastDecay_ = decay;
    lastShimmer_ = shimmerAmt;
    lastFbDarkMode_ = darkMode;
    fbParamsValid_ = true;
}

void FdnShimmerReverb::process(juce::AudioBuffer<float>& buffer,
                               bool enabled,
                               float decay,
                               float mix,
                               float shimmerAmt,
                               bool darkMode,
                               float lowCutHz,
                               float highCutHz, Mode mode, float duck, float pitchRatio, bool freeze) {
    run(buffer, enabled, decay, mix, shimmerAmt, darkMode, lowCutHz, highCutHz, mode, duck, pitchRatio, freeze, NoProbe{});
}

void FdnShimmerReverb::process(LiveScreen& live, juce::AudioBuffer<float>& buffer, bool enabled, float decay, float mix, float shimmerAmt,
                               bool darkMode, float lowCutHz, float highCutHz, Mode mode, float duck, float pitchRatio, bool freeze) {
    run(buffer, enabled, decay, mix, shimmerAmt, darkMode, lowCutHz, highCutHz, mode, duck, pitchRatio, freeze, live.probe());
}

template <class ProbeType>
void FdnShimmerReverb::run(juce::AudioBuffer<float>& buffer, bool enabled, float decay, float mix, float shimmerAmt, bool darkMode,
                           float lowCutHz, float highCutHz, Mode mode, float duck, float pitchRatio, bool freeze, ProbeType probe) {
    if (!prepared_)
        return;

    const bool ringing = ring_ && wasEnabled_ && !enabled; // the tail after OFF, or on the way to it
    // On again while it rings: FREEZE takes a tail that is still as loud as a note, otherwise it waits for one.
    freezeNeedsOnset_ = ring_ && enabled && !on_;
    on_ = enabled;

    // Fade only wet before changing the delay geometry; the dry and bypass laws stay independent.
    if (mode != mode_ && (firstBlock_ || !wasEnabled_ || modeGain_ <= 0.0f || (enableGain_ <= 0.0f && !ringing))) {
        const bool active = wasEnabled_ && enableGain_ > 0.0f;
        configureMode(mode);
        clearAudioState();
        modeGain_ = active ? 0.0f : 1.0f;
        if (ringing && !active)
            endTail(); // another room has no tail yet
    }
    if (enabled) {
        ring_ = tailLaw_ == TailLaw::ring;
        tailSamples_ = quiet_ = 0;
    }
    const float modeTarget = mode == mode_ ? 1.0f : 0.0f;

    if (firstBlock_) {
        firstBlock_ = false;
        wasEnabled_ = enabled;
        enableGain_ = enabled ? 1.0f : 0.0f;
        if (!enabled)
            return;
    }

    if (!enabled && enableGain_ <= 0.0f && !(ring_ && wasEnabled_)) {
        if (wasEnabled_) {
            clearAudioState();
            wasEnabled_ = false;
        }
        return;
    }

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (enabled && !wasEnabled_) {
        clearAudioState();
        wasEnabled_ = true;
    }

    const bool separateShimmer = mode_ == Mode::Shimmer;
    const bool freezeTarget = separateShimmer && freeze && !ringing; // a tail has to end: OFF lets go of it
    const float targetRatio = std::clamp(pitchRatio, 0.5f, 4.0f);
    const float targetMix = std::clamp(mix, 0.0f, 1.0f);
    const float targetShim = mode_ == Mode::Legacy ? std::clamp(shimmerAmt, 0.0f, 1.0f) : 0.0f;
    const float targetDecay = std::clamp(decay, 0.0f, 1.0f);
    const float targetLowCut = std::clamp(lowCutHz, 20.0f, 2000.0f);
    const float targetHighCut = std::clamp(highCutHz, mode_ == Mode::Shimmer ? 200.0f : 1000.0f, static_cast<float>(sampleRate_ * 0.45));

    const float targetLogLc = std::log(targetLowCut);
    const float targetLogHc = std::log(targetHighCut);

    if (!paramsInitialized_) {
        smoothMix_ = targetMix;
        smoothPitchRatio_ = targetRatio;
        smoothShimmer_ = targetShim;
        smoothDecay_ = targetDecay;
        smoothLowCut_ = targetLowCut;
        smoothHighCut_ = targetHighCut;
        smoothLogLc_ = targetLogLc;
        smoothLogHc_ = targetLogHc;
        prevTargetMix_ = targetMix;
        prevTargetShim_ = targetShim;
        prevTargetDecay_ = targetDecay;
        prevTargetLowCut_ = targetLowCut;
        prevTargetHighCut_ = targetHighCut;
        paramsInitialized_ = true;
    }

    // Host automation arrives once per block: every target is ramped linearly inside the block from the
    // previous block's value (block-size independent, as with per-sample automation), then smoothed.
    // Was a step per block -> revLowCut zipper -68 dB at block 512 (reverb-shimmer-interp.md).
    const float invN = 1.0f / static_cast<float>(numSamples);
    const float dMix = (targetMix - prevTargetMix_) * invN;
    const float dShim = (targetShim - prevTargetShim_) * invN;

    float* left = buffer.getWritePointer(0);
    float* right = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    const float enableTarget = enabled ? 1.0f : 0.0f;
    const int freeSamples = static_cast<int>(tail::kFreeSeconds * sampleRate_);
    const int quietSamples = static_cast<int>(kTailQuietSeconds * sampleRate_);

    // Constant input injection gain scaled for 8-channel energy balance
    constexpr float kInGain = 0.35355339f; // 1 / sqrt(8)
    constexpr float kOutGain = 0.312f; // was 0.33 (linear interp.), 0.55 before: wet tail at revMix=100% ~ reference
    constexpr int kSubBlock = 32;
    constexpr float kWetKneeInv = 1.0f / 0.75f; // wet reaches unity at revMix = 75 %
    constexpr float kDryKneeInv = 1.0f / 0.25f; // dry leaves unity above revMix = 75 %

    for (int offset = 0; offset < numSamples; offset += kSubBlock) {
        const int blockEnd = std::min(offset + kSubBlock, numSamples);

        // Smooth decay and filter cutoffs (log-domain) per sub-block. The coefficient follows the real
        // sub-block length (was the 32-sample one for any length: 32x faster smoothing at block size 1).
        const int subLen = blockEnd - offset;
        const float subCoef = (subLen == kSubBlock) ? smoothSubCoef_ : std::pow(smoothCoef_, static_cast<float>(subLen));
        const float oneMinusSub = 1.0f - subCoef;
        const float frac = static_cast<float>(blockEnd) * invN;
        const float rampDecay = prevTargetDecay_ + (targetDecay - prevTargetDecay_) * frac;
        // Cutoffs ramp linearly in Hz (as the host automates the plain value), smoothing runs in log(Hz).
        const float rampLogLc = std::log(prevTargetLowCut_ + (targetLowCut - prevTargetLowCut_) * frac);
        const float rampLogHc = std::log(prevTargetHighCut_ + (targetHighCut - prevTargetHighCut_) * frac);
        smoothDecay_ = subCoef * smoothDecay_ + oneMinusSub * rampDecay;
        smoothLogLc_ = subCoef * smoothLogLc_ + oneMinusSub * rampLogLc;
        smoothLogHc_ = subCoef * smoothLogHc_ + oneMinusSub * rampLogHc;
        // Snap when converged so coefficients stop being recomputed without automation.
        if (std::abs(smoothLogLc_ - targetLogLc) < 1.0e-6f) smoothLogLc_ = targetLogLc;
        if (std::abs(smoothLogHc_ - targetLogHc) < 1.0e-6f) smoothLogHc_ = targetLogHc;
        if (std::abs(smoothDecay_ - targetDecay) < 1.0e-6f) smoothDecay_ = targetDecay;
        smoothLowCut_ = std::exp(smoothLogLc_);
        smoothHighCut_ = std::exp(smoothLogHc_);

        // Filter coefficients follow every sub-block while the cutoffs move (was: only after a 0.5 Hz / 5 Hz
        // change, i.e. audible coefficient steps at low cutoffs).
        if (!filterCoeffsValid_
            || smoothLowCut_ != lastLowCut_
            || smoothHighCut_ != lastHighCut_
            || darkMode != lastFilterDarkMode_) {
            updateFilterParams(smoothLowCut_, smoothHighCut_, darkMode);
        }

        const float feedbackShimmer = separateShimmer
            ? std::min(1.0f, std::abs(smoothPitchRatio_ - 1.0f) * 20.0f) : smoothShimmer_;
        if (!fbParamsValid_
            || std::abs(smoothDecay_ - lastDecay_) > 0.001f
            || std::abs(feedbackShimmer - lastShimmer_) > 0.001f
            || darkMode != lastFbDarkMode_) {
            updateFeedbackParams(smoothDecay_, feedbackShimmer, darkMode);
        }

        // Smooth feedback gain and damping LP coefficient per sub-block
        for (int i = 0; i < kNumLines; ++i) {
            lineGain_[i] = subCoef * lineGain_[i] + oneMinusSub * targetLineGain_[i];
            dampLP_[i].a = subCoef * dampLP_[i].a + oneMinusSub * targetDampLpA_[i];
        }

        if (separateShimmer) {
            const float cutoff = std::min(smoothHighCut_, static_cast<float>(sampleRate_ * 0.40) / std::max({1.0f, targetRatio, smoothPitchRatio_}));
            if (cutoff != lastStereoPitchCutoff_) {
                // Fourth-order Butterworth before resampling: reject content
                // that would cross Nyquist at the current or incoming ratio.
                for (auto& channel : stereoPitchLP_) {
                    channel[0].setLPF(sampleRate_, cutoff, 0.5411961);
                    channel[1].setLPF(sampleRate_, cutoff, 1.3065630);
                }
                lastStereoPitchCutoff_ = cutoff;
            }
        }
        const float oneMinusSamp = 1.0f - smoothCoef_;

        for (int n = offset; n < blockEnd; ++n) {
            const bool closed = ringing && enableGain_ <= 0.0f;
            if (closed && (quiet_ > quietSamples || (targetMix <= 0.0f && smoothMix_ < tail::kSilence))) {
                endTail(); // the rest of the block is dry already
                return;
            }
            if (closed && tailSamples_ < freeSamples)
                ++tailSamples_;
            const float releaseTarget = closed && tailSamples_ >= freeSamples ? 1.0f : 0.0f;
            if (release_ != releaseTarget)
                release_ = std::clamp(release_ + (releaseTarget > 0.0f ? enableStep_ : -enableStep_), 0.0f, 1.0f);
            const float stepN = static_cast<float>(n + 1);
            smoothMix_ = smoothCoef_ * smoothMix_ + oneMinusSamp * (prevTargetMix_ + dMix * stepN);
            smoothShimmer_ = smoothCoef_ * smoothShimmer_ + oneMinusSamp * (prevTargetShim_ + dShim * stepN);

            // Mix law matched to the reference (reverb_133_*): wet rises linearly to full
            // at 75 % (wet = mix / 0.75: -9.54 / -3.52 / 0 dB at 25 / 50 / 75 %), dry stays at
            // unity up to 75 %. S8 at 80/85/90/95 % confirms the linear dry fade
            // (0.8/0.6/0.4/0.2 relative to 75 %) with constant wet energy.
            // Was a linear crossfade dry = 1 - mix, wet = mix. Piecewise-linear in the smoothed
            // mix value, so the 15 ms mix smoothing stays zipper-free.
            const float wetMix = std::min(1.0f, smoothMix_ * kWetKneeInv);
            const float dryMix = std::min(1.0f, (1.0f - smoothMix_) * kDryKneeInv);
            const float shim = smoothShimmer_;
            if (separateShimmer)
                smoothPitchRatio_ = smoothCoef_ * smoothPitchRatio_ + oneMinusSamp * targetRatio;
            if (!freezeTarget)
                freezeStage_ = FreezeStage::released;
            const bool hold = freezeTarget && (freezeStage_ == FreezeStage::held || freezeMayHold());
            // A fixed integer delay and an orthogonal matrix conserve the
            // energy already in the network. Crossfade at capture/release;
            // keep the normal filters and pitch grains running for release.
            if (hold && freezeAmount_ == 0.0f) {
                for (int i = 0; i < kNumLines; ++i)
                    frozenDelaySamples_[i] = static_cast<int>(std::round(delayBaseSamples_[i]
                        + std::sin(kTwoPi * lfoPhase_[i]) * lfoDepthSamples_));
            }
            if (hold)
                freezeAmount_ = std::min(1.0f, freezeAmount_ + freezeStep_);
            else if (freezeAmount_ > 0.0f)
                freezeAmount_ = std::max(0.0f, freezeAmount_ - freezeStep_);
            const float liveAmount = 1.0f - freezeAmount_;
            const float shimInject = shim * 0.32f; // was 0.14 (octave RT60 balance on Shimmer)

            // Ramp enable gain toward target (10 ms linear ramp)
            if (enableGain_ < enableTarget)
                enableGain_ = std::min(enableTarget, enableGain_ + enableStep_);
            else if (enableGain_ > enableTarget)
                enableGain_ = std::max(enableTarget, enableGain_ - enableStep_);

            const float inL = left[n];
            const float inR = right ? right[n] : inL;

            // Mono sum (L + R) * 0.5 -> L == -R produces exact digital silence (0.0f)
            // Behind OFF with TailLaw::ring the input closes: exactly 0 then, whatever comes in (not 0 * NaN).
            const bool open = !ring_ || enableGain_ >= 1.0f;
            const float sendL = open ? inL : enableGain_ > 0.0f ? inL * enableGain_ : 0.0f;
            const float sendR = open ? inR : enableGain_ > 0.0f ? inR * enableGain_ : 0.0f;
            const float monoIn = (sendL + sendR) * 0.5f;

            // Predelay (~51 ms)
            const int pdBufSize = predelayLen_ + 1;
            predelayBuf_[predelayWrite_] = monoIn * liveAmount;
            int pdRead = predelayWrite_ - predelayLen_;
            if (pdRead < 0) pdRead += pdBufSize;
            const float delayedIn = predelayBuf_[pdRead];
            float filteredSide = 0.0f;
            if (separateShimmer) {
                predelaySide_[predelayWrite_] = (sendL - sendR) * 0.5f * liveAmount;
                filteredSide = static_cast<float>(sideLPF_.process(sideHPF_.process(static_cast<double>(predelaySide_[pdRead])))) * kInGain;
            }
            float earlyL = 0.0f, earlyR = 0.0f;
            if (mode_ != Mode::Legacy && !separateShimmer) {
                std::array<float, 4> early{};
                for (size_t i = 0; i < early.size(); ++i) {
                    int read = predelayWrite_ - earlySamples_[i];
                    if (read < 0) read += pdBufSize;
                    early[i] = predelayBuf_[read];
                }
                const float gain = kProfiles[static_cast<size_t>(mode_)].earlyGain;
                earlyL = gain * (early[0] + 0.55f * early[2]);
                earlyR = gain * (early[1] - 0.55f * early[3]);
            }
            if (++predelayWrite_ >= pdBufSize) predelayWrite_ = 0;

            // Input conditioning
            const float filteredIn = static_cast<float>(inLPF_.process(inHPF_.process(static_cast<double>(delayedIn)))) * kInGain;

            // Read from 8 modulated delay lines
            std::array<float, kNumLines> tap{};
            float sum = 0.0f;
            for (int i = 0; i < kNumLines; ++i) {
                const float lfo = std::sin(kTwoPi * lfoPhase_[i]);
                lfoPhase_[i] += lfoInc_[i];
                if (lfoPhase_[i] >= 1.0f) lfoPhase_[i] -= 1.0f;

                const float d = delayBaseSamples_[i] + lfo * lfoDepthSamples_;
                const int bufLen = delayMaxLen_[i];
                float r = static_cast<float>(writePos_[i]) - d;
                while (r < 0.0f) r += static_cast<float>(bufLen);
                while (r >= static_cast<float>(bufLen)) r -= static_cast<float>(bufLen);
                int i0 = static_cast<int>(r);
                if (i0 >= bufLen) i0 = bufLen - 1;
                const float frac = r - static_cast<float>(i0);
                const int im1 = (i0 == 0) ? bufLen - 1 : i0 - 1;
                const int i1 = (i0 + 1 >= bufLen) ? i0 + 1 - bufLen : i0 + 1;
                const int i2 = (i0 + 2 >= bufLen) ? i0 + 2 - bufLen : i0 + 2;

                // 4-point Hermite (was linear: HF loss per pass depended on the sample rate, RT60 at 8 kHz
                // was ~37 % longer at 96 kHz than at 48 kHz).
                const float* line = delayBufs_[i].data();
                float s = hermite4(line[im1], line[i0], line[i1], line[i2], frac);
                if (freezeAmount_ > 0.0f) {
                    int frozenRead = writePos_[i] - frozenDelaySamples_[i];
                    if (frozenRead < 0) frozenRead += bufLen;
                    s = liveAmount * s + freezeAmount_ * line[frozenRead];
                }
                tap[i] = s;
                sum += s;
            }

            // Shimmer (+12 st) fed from average of FDN lines
            const float shimSig = (shim > 0.0001f) ? (shimFeedLP_.process(shimmer_.process(sum * 0.125f)) * shimInject) : 0.0f;

            // Orthogonal mixing (normalized Hadamard)
            std::array<float, kNumLines> mixed = tap;
            hadamard8(mixed);

            // Replace part of two orthonormal projections of the feedback with
            // independent, slightly detuned grains. The remaining six dimensions
            // retain the original orthogonal FDN feedback.
            std::array<float, 2> shiftedWet{};
            if (separateShimmer) {
                const float ratio = smoothPitchRatio_;
                const float pitchActivation = std::min(1.0f, std::abs(ratio - 1.0f) * 20.0f);
                const float decaySeconds = 0.20f + 14.8f * smoothDecay_;
                const float pitchMix = 0.30f * std::min(1.0f, 2.0f / decaySeconds) * pitchActivation;
                // The 220 ms grains would set a lower bound on short tails if
                // output directly. Gradually introduce their wet tap above 440 ms.
                const float pitchWetGain = 1.20f * kOutGain * pitchActivation
                                         * std::clamp(decaySeconds - 0.44f, 0.0f, 1.0f);
                for (int channel = 0; channel < 2; ++channel) {
                    float projection = 0.0f;
                    for (int i = channel; i < kNumLines; i += 2)
                        projection += mixed[i] * 0.5f;
                    auto& filter = stereoPitchLP_[channel];
                    auto& shifter = channel == 0 ? shimmerLeft_ : shimmerRight_;
                    const float detune = channel == 0 ? 0.998f : 1.002f;
                    const float limited = static_cast<float>(filter[1].process(filter[0].process(static_cast<double>(projection))));
                    const float shifted = shifter.process(limited, ratio * detune);
                    // Near unison, fade to the direct projection to avoid static combing.
                    // Preserve a wet pitch tap independently of the feedback
                    // level so long decays do not suppress the shimmer layer.
                    // The frozen network already contains the pitched tail. Fade
                    // the moving output grain too, so no additional pitch is
                    // generated from the captured sound during hold.
                    shiftedWet[channel] = shifted * pitchWetGain * liveAmount;
                    const float correction = 0.5f * pitchMix * (shifted - projection) * liveAmount;
                    for (int i = channel; i < kNumLines; i += 2)
                        mixed[i] += correction;
                }
            }

            // Apply per-line damping, gain, input injection, and shimmer feedback
            int sound = 0, onset = 0;
            for (int i = 0; i < kNumLines; ++i) {
                float fb = static_cast<float>(dampHP_[i].process(static_cast<double>(dampLP_[i].process(mixed[i])))) * lineGain_[i];
                if (freezeAmount_ > 0.0f)
                    fb = liveAmount * fb + freezeAmount_ * mixed[i];
                if (release_ > 0.0f)
                    fb *= 1.0f + release_ * (releaseLineGain_[i] - 1.0f);
                const float inSign = (i & 1) ? -1.0f : 1.0f;
                delayBufs_[i][writePos_[i]] = filteredIn * inSign * liveAmount + fb + shimSig;
                if (separateShimmer) {
                    delayBufs_[i][writePos_[i]] += filteredSide * ((i & 2) ? -1.0f : 1.0f) * liveAmount;
                    const float level = std::abs(delayBufs_[i][writePos_[i]]);
                    sound = std::max(sound, level >= kFreezeEmpty ? delayMaxLen_[i] : 0);
                    onset = std::max(onset, level >= kFreezeOnset ? delayMaxLen_[i] : 0);
                }
                if (++writePos_[i] >= delayMaxLen_[i])
                    writePos_[i] = 0;
            }
            soundLeft_ = std::max(soundLeft_ - 1, sound);
            onsetLeft_ = std::max(onsetLeft_ - 1, onset);

            // Stereo decorrelated output tap
            float wetRawL = (tap[0] + tap[2] + tap[4] + tap[6]) * kOutGain;
            float wetRawR = (tap[1] + tap[3] + tap[5] + tap[7]) * kOutGain;
            if (separateShimmer) {
                wetRawL += shiftedWet[0];
                wetRawR += shiftedWet[1];
            }

            float wetL = static_cast<float>(outLPFL_.process(outHPFL_.process(static_cast<double>(wetRawL + earlyL))));
            float wetR = static_cast<float>(outLPFR_.process(outHPFR_.process(static_cast<double>(wetRawR + earlyR))));
            if (freezeAmount_ > 0.0f) {
                // The lossless FDN conserves internal energy, but its stereo
                // output projection can beat even when total energy is fixed.
                // Measure the settled wet envelope after capture (six power
                // time constants). A bounded +/-3 dB output-only correction
                // reduces beating without changing feedback, Mix or Duck.
                // Measure ahead of the output filters: otherwise the correction
                // would undo Damping changes made while the tail is held.
                const float rawL = wetRawL + earlyL, rawR = wetRawR + earlyR;
                const float power = 0.5f * (rawL * rawL + rawR * rawR);
                freezeWetPower_ = freezePowerCoef_ * freezeWetPower_
                                + (1.0f - freezePowerCoef_) * power;
                if (freezeAmount_ < 1.0f) {
                    freezeHoldSamples_ = 0;
                } else if (freezeHoldSamples_ < freezeSettleSamples_) {
                    ++freezeHoldSamples_;
                    freezeReferencePower_ = freezeWetPower_;
                }
                const float targetGain = freezeHoldSamples_ == freezeSettleSamples_
                    && freezeReferencePower_ > 1.0e-12f
                    ? std::clamp(std::sqrt(freezeReferencePower_ / std::max(freezeWetPower_, 1.0e-12f)),
                                 0.70794578f, 1.41253754f) : 1.0f;
                freezeWetGain_ = smoothCoef_ * freezeWetGain_ + oneMinusSamp * targetGain;
                const float gain = 1.0f + freezeAmount_ * (freezeWetGain_ - 1.0f);
                wetL *= gain;
                wetR *= gain;
            } else if (separateShimmer) {
                freezeWetPower_ = freezeReferencePower_ = 0.0f;
                freezeWetGain_ = 1.0f;
                freezeHoldSamples_ = 0;
            }
            // Shimmer low end: wet - shim * LP200(wet) = first-order HPF 200 Hz at shim = 1.
            wetL -= shim * shimWetLPL_.process(wetL);
            wetR -= shim * shimWetLPR_.process(wetR);
            if (closed) {
                const float level = std::abs(wetL) + std::abs(wetR);
                if (!std::isfinite(level)) { // broken by a NaN while it was on: nothing to ring out
                    endTail();
                    return;
                }
                quiet_ = level < tail::kSilence ? quiet_ + 1 : 0;
            }
            // Shimmer wet law: the reference Shimmer at revMix 35 % (shimmer_mid_A01..A06, real guitar) is
            // 5-6.5 dB below (mix/0.75) x its own impulse response at 100 %, uniformly in time and over 63 Hz..1 kHz
            // (the reference is linear there). Squared law (mix/0.75)^2 fits that single point (-13.2 vs
            // -12.3 dB); at 75..100 % it equals the Reverb law, so all impulse calibrations stay valid.
            if (modeGain_ < modeTarget)
                modeGain_ = std::min(modeTarget, modeGain_ + enableStep_);
            else if (modeGain_ > modeTarget)
                modeGain_ = std::max(modeTarget, modeGain_ - enableStep_);
            const float wetG = wetMix * (1.0f - shim * (1.0f - wetMix))
                             * ducker_.process(inL, inR, duck) * modeGain_;

            const float own = ring_ ? wetG : enableGain_ * wetG;
            probe.sound(n, own * wetL, own * (right ? wetR : wetL));
            probe(n, [&](auto& s) noexcept {
                using Hold = decltype(s.hold);
                s.ringing = ringing;
                s.duckDb = ducker_.reductionDb();
                s.freezeAmount = freezeAmount_;
                s.hold = freezeStage_ == FreezeStage::waiting     ? Hold::waiting
                         : freezeStage_ == FreezeStage::gathering ? Hold::catching
                         : freezeStage_ == FreezeStage::held      ? Hold::held
                         : freezeAmount_ > 0.0f                   ? Hold::lettingGo
                                                                  : Hold::none;
            });

            if (ring_ && enableGain_ < 1.0f) { // the dry sound moves between Mix and unity, the wet sound stays as it is
                const float dry = enableGain_ > 0.0f ? 1.0f + enableGain_ * (dryMix - 1.0f) : 1.0f;
                left[n] = dry * inL + wetG * wetL;
                if (right)
                    right[n] = dry * inR + wetG * wetR;
                continue;
            }
            const float procL = dryMix * inL + wetG * wetL;
            const float procR = dryMix * inR + wetG * wetR;

            left[n] = inL + enableGain_ * (procL - inL);
            if (right)
                right[n] = inR + enableGain_ * (procR - inR);
        }
    }

    prevTargetMix_ = targetMix;
    prevTargetShim_ = targetShim;
    prevTargetDecay_ = targetDecay;
    prevTargetLowCut_ = targetLowCut;
    prevTargetHighCut_ = targetHighCut;

    if (!enabled && enableGain_ <= 0.0f && !ring_) {
        clearAudioState();
        wasEnabled_ = false;
    }
}

} // namespace buzzrig
