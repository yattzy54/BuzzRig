#include "PolyPitchEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace polypitch {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kEps = 1e-12f;

inline float dbToGain(float db) noexcept {
    return std::pow(10.0f, db * 0.05f);
}

inline float gainToDb(float gain) noexcept {
    return 20.0f * std::log10(std::max(gain, 1e-5f));
}

// Scale FFT/window sizes by 2x for 88.2/96+ kHz so ms latency & Hz resolution stay consistent
inline int sampleRateMultiple(double sampleRate) noexcept { return sampleRate > 60000.0 ? 2 : 1; }
inline int fftSizeFor(double sampleRate, QualityMode mode) noexcept {
    return (mode == QualityMode::Ultra ? 8192 : 4096) * sampleRateMultiple(sampleRate);
}
// DTFT of the Ultra analysis window around its phase origin, -kWindowSpan .. +kWindowSpan bins, for N = 8192. The
// 16384 window of high sample rates has the same shape, so its transform in bins is this one times two. Built once per
// process by the first prepare(), never on the audio thread.
constexpr int kWindowSpan = 10;
constexpr int kWindowSteps = 64; // table points per bin
constexpr int kWindowTableFft = 8192;
using WindowTable = std::array<std::complex<float>, 2 * kWindowSpan * kWindowSteps + 2>;

const WindowTable& ultraWindowTable() {
    static const WindowTable table = [] {
        AsymmetricWindow w;
        w.build(kWindowTableFft, 1024);
        constexpr double twoPi = 6.283185307179586476925286766559;
        WindowTable t{};
        for (size_t i = 0; i < t.size(); ++i) {
            const double d = static_cast<double>(i) / kWindowSteps - kWindowSpan;
            std::complex<double> osc = std::polar(1.0, twoPi * d * w.phaseOrigin / kWindowTableFft);
            const std::complex<double> step = std::polar(1.0, -twoPi * d / kWindowTableFft);
            std::complex<double> sum = 0.0;
            for (float wa : w.analysis) {
                sum += osc * static_cast<double>(wa);
                osc *= step;
            }
            t[i] = {static_cast<float>(sum.real()), static_cast<float>(sum.imag())};
        }
        return t;
    }();
    return table;
}
} // namespace

void PolyPitchEngine::BiquadHPF::configure(double sampleRate, double cutoffHz) {
    const double sr = std::max(sampleRate, 8000.0);
    const double w0 = 2.0 * 3.14159265358979323846 * cutoffHz / sr;
    const double cosw = std::cos(w0);
    const double sinw = std::sin(w0);
    const double q = 0.7071067811865476; // Butterworth
    const double alpha = sinw / (2.0 * q);
    const double a0 = 1.0 + alpha;

    b0 = (1.0 + cosw) * 0.5 / a0;
    b1 = -(1.0 + cosw) / a0;
    b2 = (1.0 + cosw) * 0.5 / a0;
    a1 = -2.0 * cosw / a0;
    a2 = (1.0 - alpha) / a0;
}

void PolyPitchEngine::TptSvf::setStandard(double sampleRate, double cutoffHz, double q) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double fc = std::clamp(cutoffHz, 15.0, 0.45 * sr);
    g = static_cast<float>(std::tan(3.14159265358979323846 * fc / sr));
    k = static_cast<float>(1.0 / std::max(q, 0.1));
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    m1 = 0.0f;
}

void PolyPitchEngine::TptSvf::setBell(double sampleRate, double cutoffHz, double q, double gainDb) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double fc = std::clamp(cutoffHz, 15.0, 0.45 * sr);
    g = static_cast<float>(std::tan(3.14159265358979323846 * fc / sr));
    setBellGainFast(static_cast<float>(q), static_cast<float>(gainDb));
}

void PolyPitchEngine::configureChugFilters(double sampleRate) {
    const double sr = std::max(sampleRate, 8000.0);
    for (int ch = 0; ch < kMaxChannels; ++ch) {
        auto& st = chugState_[static_cast<size_t>(ch)];
        st.tightHpf.setStandard(sr, 68.0, 0.78);
        st.boxCutBell.setBell(sr, 360.0, 1.0, -1.8);
        st.focusBell.setBell(sr, 1750.0, 0.85, 2.8);
        st.dynChugBell.setBell(sr, 185.0, 1.15, 0.0);
        st.detLowMid.setStandard(sr, 185.0, 1.1);
        st.detAttack.setStandard(sr, 2400.0, 0.75);
    }

    auto timeConst = [sr](double sec) {
        return 1.0f - static_cast<float>(std::exp(-1.0 / std::max(1.0, sec * sr)));
    };
    chugEnvAtk3ms_  = timeConst(0.003);
    chugEnvRel65ms_ = timeConst(0.065);
    chugAtkFastUp_  = timeConst(0.001);
    chugAtkFastDn_  = timeConst(0.018);
    chugAtkSlowUp_  = timeConst(0.020);
    chugAtkSlowDn_  = timeConst(0.090);
}

PolyPitchEngine::PolyPitchEngine() {
    for (int ch = 0; ch < kMaxChannels; ++ch) {
        inRing_[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        outRing_[static_cast<size_t>(ch)].assign(kRingSize, 0.0f);
        dryDelay_[static_cast<size_t>(ch)].assign(kMaxFFTSize, 0.0f);

        specRe_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        specIm_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        outRe_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        outIm_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        mag_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        prevSpecRe_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        prevSpecIm_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        prevMag_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
    }

    fftTimeBuf_.assign(kMaxFFTSize, 0.0f);
    for (auto& b : synthTimeBuf_)
        b.assign(kMaxFFTSize, 0.0f);
    quadRe_.assign(kMaxBins, 0.0f);
    quadIm_.assign(kMaxBins, 0.0f);
    quadTime_.assign(kMaxFFTSize, 0.0f);
    for (auto& t : supportTerms_)
        t.assign(kMaxFFTSize / 2, 0.0);
    for (int ch = 0; ch < kMaxChannels; ++ch) {
        timeRe_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
        timeIm_[static_cast<size_t>(ch)].assign(kMaxBins, 0.0f);
    }
    timeWeightBuf_.assign(kMaxFFTSize, 0.0f);
    onsetCentroid_.assign(kMaxFFTSize, 0.0);
    linkedMag_.assign(kMaxBins, 0.0f);
    prevLinkedMag_.assign(kMaxBins, 0.0f);
    binCoverage_.assign(kMaxBins, 0.0f);
    nyquistTaper_.assign(kMaxBins, 1.0f);
    envLog_.assign(kMaxBins, -12.0f);
    smoothEnvLog_.assign(kMaxBins, -12.0f);
    peaks_.resize(kMaxPeaks);
    prevPeaks_.resize(kMaxPeaks);
    window_.analysis.reserve(kMaxFFTSize);
    window_.synthesis.reserve(kMaxFFTSize / 2);

    prepare(48000.0, 2, QualityMode::Balanced);
}

int PolyPitchEngine::latencySamplesFor(double sampleRate, QualityMode mode) noexcept {
    // Synthesis window length M minus one: 512 / 768 / 1024 samples, doubled above 60 kHz.
    return (512 + 256 * static_cast<int>(mode)) * sampleRateMultiple(std::max(sampleRate, 8000.0)) - 1;
}

void PolyPitchEngine::configureGeometry(double sampleRate, QualityMode mode) {
    sampleRate_ = std::max(sampleRate, 8000.0);
    currentMode_ = mode;

    fftSize_ = fftSizeFor(sampleRate_, mode);

    synthSize_ = latencySamplesFor(sampleRate_, mode) + 1;

    fftSize_ = std::min(fftSize_, kMaxFFTSize);
    synthSize_ = std::min(synthSize_, fftSize_ / 2);
    numBins_ = fftSize_ / 2 + 1;
    hopSize_ = synthSize_ / 4;
    latencySamples_ = synthSize_ - 1;

    window_.build(fftSize_, synthSize_);
    fft_ = &fftBank_[mode == QualityMode::Ultra ? 1 : 0]; // sized in prepare()

    // Reassignment inverse table: centroid (relative to n0) of w_a over frame[d .. N-1], increasing in d
    {
        const int n0 = window_.phaseOrigin;
        double s0 = 0.0, s1 = 0.0;
        for (int n = fftSize_ - 1; n >= 0; --n) {
            const double w = window_.analysis[static_cast<size_t>(n)];
            s0 += w;
            s1 += static_cast<double>(n - n0) * w;
            onsetCentroid_[static_cast<size_t>(n)] = (s0 > 1e-12) ? (s1 / s0) : static_cast<double>(n - n0);
        }
    }

    // Smooth anti-aliasing cosine taper near Nyquist (top 8% of spectrum)
    const int taperStart = static_cast<int>(static_cast<float>(numBins_ - 1) * 0.91f);
    const int taperEnd = numBins_ - 2;
    for (int k = 0; k < numBins_; ++k) {
        if (k <= taperStart) {
            nyquistTaper_[static_cast<size_t>(k)] = 1.0f;
        } else if (k >= taperEnd) {
            nyquistTaper_[static_cast<size_t>(k)] = 0.0f;
        } else {
            float t = static_cast<float>(k - taperStart) / static_cast<float>(taperEnd - taperStart);
            nyquistTaper_[static_cast<size_t>(k)] = 0.5f * (1.0f + std::cos(kPi * t));
        }
    }

    buildFormantBands();

    for (int ch = 0; ch < kMaxChannels; ++ch) {
        wetHpf_[static_cast<size_t>(ch)].configure(sampleRate_, 10.0);
    }
    configureChugFilters(sampleRate_);

    {   // 09-hq-stop-di tail limiter coefficients
        const float sr = static_cast<float>(sampleRate_);
        tailAlphaEnv_ = 1.0f - std::exp(-1.0f / (0.005f * sr));
        tailAlphaFast_ = 1.0f - std::exp(-1.0f / (0.003f * sr));
        tailAtk_ = 1.0f - std::exp(-1.0f / (0.001f * sr));
        tailRel_ = 1.0f - std::exp(-1.0f / (0.020f * sr));
        tailPeakDecay_ = std::exp(-1.0f / (0.100f * sr));
        tailHoldSamples_ = static_cast<int>(0.012f * sr);
    }
}

void PolyPitchEngine::buildFormantBands() {
    // Log-spaced (Bark-like) upper-envelope bands from ~60 Hz to Nyquist
    const double minFreq = 60.0;
    const double maxFreq = 0.48 * sampleRate_;
    const double binHz = sampleRate_ / static_cast<double>(fftSize_);
    const double ratio = std::pow(maxFreq / minFreq, 1.0 / static_cast<double>(kNumFormantBands));

    bandEdges_[0] = std::max(1, static_cast<int>(std::floor(minFreq / binHz)));
    for (int b = 0; b < kNumFormantBands; ++b) {
        double fHi = minFreq * std::pow(ratio, static_cast<double>(b + 1));
        int hiBin = std::clamp(static_cast<int>(std::round(fHi / binHz)), bandEdges_[static_cast<size_t>(b)] + 1, numBins_ - 1);
        bandEdges_[static_cast<size_t>(b + 1)] = hiBin;
        bandCenters_[static_cast<size_t>(b)] = 0.5f * static_cast<float>(bandEdges_[static_cast<size_t>(b)] + hiBin);
    }
}

void PolyPitchEngine::prepare(double sampleRate, int numChannels, QualityMode mode) {
    numChannels_ = std::clamp(numChannels, 1, kMaxChannels);
    params_.mode = mode;
    ultraWindowTable(); // built here, so that the audio thread only reads it
    for (size_t ch = 0; ch < kMaxChannels; ++ch) {
        lowHistory_[ch].assign(static_cast<size_t>(kLowHistory * kLowBins), Cplx{});
        restRe_[ch].assign(static_cast<size_t>(kMaxBins), 0.0f);
        restIm_[ch].assign(static_cast<size_t>(kMaxBins), 0.0f);
    }
    // RealFFT::resize does nothing for an unchanged size.
    fftBank_[0].resize(fftSizeFor(std::max(sampleRate, 8000.0), QualityMode::Balanced));
    fftBank_[1].resize(fftSizeFor(std::max(sampleRate, 8000.0), QualityMode::Ultra));
    configureGeometry(sampleRate, mode);
    reset();
}

void PolyPitchEngine::reset() {
    for (int ch = 0; ch < kMaxChannels; ++ch) {
        std::fill(inRing_[static_cast<size_t>(ch)].begin(), inRing_[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(outRing_[static_cast<size_t>(ch)].begin(), outRing_[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(dryDelay_[static_cast<size_t>(ch)].begin(), dryDelay_[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(prevSpecRe_[static_cast<size_t>(ch)].begin(), prevSpecRe_[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(prevSpecIm_[static_cast<size_t>(ch)].begin(), prevSpecIm_[static_cast<size_t>(ch)].end(), 0.0f);
        std::fill(prevMag_[static_cast<size_t>(ch)].begin(), prevMag_[static_cast<size_t>(ch)].end(), 0.0f);
        wetHpf_[static_cast<size_t>(ch)].reset();
        tailLim_[static_cast<size_t>(ch)].reset();
        chugState_[static_cast<size_t>(ch)].reset();
    }

    std::fill(prevLinkedMag_.begin(), prevLinkedMag_.end(), 0.0f);
    std::fill(envLog_.begin(), envLog_.end(), -12.0f);
    std::fill(smoothEnvLog_.begin(), smoothEnvLog_.end(), -12.0f);
    std::fill(displaySpectrum_.begin(), displaySpectrum_.end(), 0.0f);

    inWritePos_ = 0;
    outReadPos_ = 0;
    dryPos_ = 0;
    hopCounter_ = 0;
    identicalRun_ = kRingSize; // both rings are all zero
    numPeaks_ = 0;
    numPrevPeaks_ = 0;
    hasPrevFrame_ = false;
    lowPairs_ = {};
    lowPos_ = 0;
    lowCount_ = 0;
    runningFluxEma_ = 0.0f;
    prevFormantEnergyScale_ = 1.0f;
    supportTargetEma_ = 0.0;
    supportActualEma_ = 0.0;
    supportGain_ = 1.0f;
    transientCooldownHops_ = 0;
    lastTransientActivity_ = 0.0f;
    lastChugActivity_ = 0.0f;
    lastInputLevelDb_ = -96.0f;
    lastOutputLevelDb_ = -96.0f;

    const float totalSemitones = params_.semitones + params_.fineCents * 0.01f;
    smoothedPitchRatio_ = std::pow(2.0f, totalSemitones / 12.0f);
    prevPitchRatio_ = smoothedPitchRatio_;
    smoothedMix_ = params_.mix;
    smoothedChugMix_ = params_.chugMode ? 1.0f : 0.0f;
    smoothedInGain_ = dbToGain(params_.inputGainDb);
    smoothedOutGain_ = dbToGain(params_.outputGainDb);
}

void PolyPitchEngine::setParams(const EngineParams& params) {
    const bool modeChanged = (params.mode != currentMode_);
    params_ = params;
    params_.semitones = std::clamp(params_.semitones, -24.0f, 24.0f);
    params_.fineCents = std::clamp(params_.fineCents, -100.0f, 100.0f);
    params_.mix = std::clamp(params_.mix, 0.0f, 1.0f);
    params_.formantPreserve = std::clamp(params_.formantPreserve, 0.0f, 1.0f);
    params_.transientPreserve = std::clamp(params_.transientPreserve, 0.0f, 1.0f);
    params_.inputGainDb = std::clamp(params_.inputGainDb, -18.0f, 18.0f);
    params_.outputGainDb = std::clamp(params_.outputGainDb, -18.0f, 18.0f);

    if (modeChanged) {
        configureGeometry(sampleRate_, params_.mode);
        reset();
    }
}

inline float PolyPitchEngine::wrapPhase(float angle) noexcept {
    angle -= kTwoPi * std::floor((angle + kPi) / kTwoPi);
    return angle;
}

void PolyPitchEngine::computeSincKernel11(float dFrac, float kernel[11]) noexcept {
    // 11-tap Hann-windowed sinc kernel for ultra-flat fractional-bin translation (m = -5..+5)
    // Time-domain ripple < 0.02 dB across the entire synthesis window!
    if (std::abs(dFrac) < 1e-5f) {
        for (int i = 0; i < 11; ++i) kernel[i] = 0.0f;
        kernel[5] = 1.0f;
        return;
    }

    float sum = 0.0f;
    constexpr float halfWidth = 5.5f;
    for (int i = 0; i < 11; ++i) {
        const float m = static_cast<float>(i - 5);
        const float x = m - dFrac;
        float sincVal = 1.0f;
        if (std::abs(x) > 1e-6f) {
            const float px = kPi * x;
            sincVal = std::sin(px) / px;
        }
        const float w = (std::abs(x) < halfWidth)
                            ? (0.5f * (1.0f + std::cos(kPi * x / halfWidth)))
                            : 0.0f;
        const float tap = sincVal * w;
        kernel[i] = tap;
        sum += tap;
    }

    if (std::abs(sum) > 1e-6f) {
        const float invSum = 1.0f / sum;
        for (int i = 0; i < 11; ++i)
            kernel[i] *= invSum;
    }
}

void PolyPitchEngine::process(const float* const* inputs, float* const* outputs, int numChannels, int numSamples) {
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const int activeChannels = std::min(numChannels, kMaxChannels);
    const float targetInGain = dbToGain(params_.inputGainDb);
    const float targetOutGain = dbToGain(params_.outputGainDb);
    const float targetMix = params_.mix;

    // Sample-level smoothing (~5 ms time constant; ~10 ms clickless crossfade for CHUG toggle)
    const float smoothCoeff = 1.0f - std::exp(-1.0f / static_cast<float>(std::max(1.0, 0.005 * sampleRate_)));
    const float chugSmoothCoeff = 1.0f - std::exp(-1.0f / static_cast<float>(std::max(1.0, 0.010 * sampleRate_)));
    const float targetChugMix = params_.chugMode ? 1.0f : 0.0f;
    const int dryLen = std::max(1, latencySamples_);
    // Ultra's longer latency can open the tail limiter too early before a
    // quiet input rise. Use up to 15 ms of the existing dry delay for its
    // attack detector, without changing the dry/wet alignment or latency.
    const int attackAhead = currentMode_ == QualityMode::Ultra
        ? std::min(dryLen, static_cast<int>(0.015 * sampleRate_)) : dryLen;

    float peakIn = 0.0f;
    float peakOut = 0.0f;
    float blockChugActivity = 0.0f;
    const bool applyHpf = std::abs(smoothedPitchRatio_ - 1.0f) > 1e-3f;

    for (int i = 0; i < numSamples; ++i) {
        smoothedInGain_ += smoothCoeff * (targetInGain - smoothedInGain_);
        smoothedOutGain_ += smoothCoeff * (targetOutGain - smoothedOutGain_);
        smoothedMix_ += smoothCoeff * (targetMix - smoothedMix_);

        const float prevChugMix = smoothedChugMix_;
        smoothedChugMix_ += chugSmoothCoeff * (targetChugMix - smoothedChugMix_);
        if (!params_.chugMode && smoothedChugMix_ < 1e-4f) {
            smoothedChugMix_ = 0.0f;
            if (prevChugMix > 0.0f) {
                for (int ch = 0; ch < kMaxChannels; ++ch)
                    chugState_[static_cast<size_t>(ch)].reset();
            }
        }

        float drySamples[kMaxChannels];
        float attackSamples[kMaxChannels];
        float inSamples[kMaxChannels] = {0.0f, 0.0f};

        // 1. Push incoming samples into analysis ring buffer & exact-latency dry delay
        for (int ch = 0; ch < activeChannels; ++ch) {
            const float inVal = inputs[ch][i] * smoothedInGain_;
            peakIn = std::max(peakIn, std::abs(inVal));
            if (attackAhead < dryLen) {
                int attackPos = dryPos_ + attackAhead;
                if (attackPos >= dryLen)
                    attackPos -= dryLen;
                attackSamples[ch] = dryDelay_[static_cast<size_t>(ch)][static_cast<size_t>(attackPos)];
            } else {
                attackSamples[ch] = inVal;
            }

            inRing_[static_cast<size_t>(ch)][static_cast<size_t>(inWritePos_)] = inVal;
            inSamples[ch] = inVal;

            drySamples[ch] = dryDelay_[static_cast<size_t>(ch)][static_cast<size_t>(dryPos_)];
            dryDelay_[static_cast<size_t>(ch)][static_cast<size_t>(dryPos_)] = inVal;
        }

        // Bit comparison: -0 and +0 count as different. A mono call leaves ring 1 stale.
        if (activeChannels > 1 && std::memcmp(&inSamples[0], &inSamples[1], sizeof(float)) == 0)
            identicalRun_ = std::min(identicalRun_ + 1, kRingSize);
        else
            identicalRun_ = 0;

        inWritePos_ = (inWritePos_ + 1) & kRingMask;
        dryPos_ = (dryPos_ + 1);
        if (dryPos_ >= dryLen)
            dryPos_ = 0;

        // 2. Trigger spectral analysis + synthesis hop every H samples
        ++hopCounter_;
        if (hopCounter_ >= hopSize_) {
            hopCounter_ = 0;
            processHop(activeChannels);
        }

        // 3. Pop finished OLA wet sample, limit its stop tail, mix with exact-aligned dry
        float wetSamples[kMaxChannels];
        for (int ch = 0; ch < activeChannels; ++ch) {
            float wetVal = outRing_[static_cast<size_t>(ch)][static_cast<size_t>(outReadPos_)];
            outRing_[static_cast<size_t>(ch)][static_cast<size_t>(outReadPos_)] = 0.0f;

            if (applyHpf)
                wetVal = wetHpf_[static_cast<size_t>(ch)].process(wetVal);
            wetSamples[ch] = wetVal;
        }

        if (applyHpf) {
            // Floor 1e-9 (-90 dBFS power) keeps digital silence and the noise floor out of the ratio.
            constexpr float kFloor = 1e-9f;
            constexpr float kMargin = 1.9952623f;      // +3 dB power over the aligned dry envelope
            constexpr float kAttackRatio = 4.0f;       // look-ahead attack: 3 ms power > 4x aligned dry
            constexpr float kDecayRatio = 0.031622777f; // decay state: dry envelope <= peak - 15 dB
            float linkedGain = 1.0f;
            for (int ch = 0; ch < activeChannels; ++ch) {
                auto& tl = tailLim_[static_cast<size_t>(ch)];
                const float dry = drySamples[ch];
                const float wet = wetSamples[ch];
                tl.eFast += tailAlphaFast_ * (attackSamples[ch] * attackSamples[ch] - tl.eFast);
                tl.eDry += tailAlphaEnv_ * (dry * dry - tl.eDry);
                tl.eWet += tailAlphaEnv_ * (wet * wet - tl.eWet);
                tl.peak = std::max(tl.eDry, tl.peak * tailPeakDecay_);
                if (tl.eFast > kAttackRatio * tl.eDry + kFloor)
                    tl.hold = tailHoldSamples_;
                const bool attackNear = tl.hold > 0;
                if (tl.hold > 0)
                    --tl.hold;
                const float allowed = kMargin * tl.eDry + kFloor;
                float target = 1.0f;
                if (!attackNear && tl.eDry < kDecayRatio * tl.peak && tl.eWet > allowed)
                    target = std::sqrt(allowed / tl.eWet);
                tl.gain += ((target < tl.gain || attackNear) ? tailAtk_ : tailRel_) * (target - tl.gain);
                linkedGain = std::min(linkedGain, tl.gain);
            }
            for (int ch = 0; ch < activeChannels; ++ch)
                wetSamples[ch] *= linkedGain;
        } else {
            // 09-switch: the high-pass follows the signal also at unison, so that a later shift does not start from the
            // state of the last shifted note. Its output is not used here.
            for (int ch = 0; ch < activeChannels; ++ch)
                wetHpf_[static_cast<size_t>(ch)].process(wetSamples[ch]);
            for (int ch = 0; ch < kMaxChannels; ++ch)
                tailLim_[static_cast<size_t>(ch)].reset();
        }

        float mixedSamples[kMaxChannels];
        for (int ch = 0; ch < activeChannels; ++ch)
            mixedSamples[ch] = (1.0f - smoothedMix_) * drySamples[ch] + smoothedMix_ * wetSamples[ch];

        // 4. Optional CHUG stage: tight 68 Hz HPF + ratio-based dynamic 185 Hz palm-mute tamer
        //    + anti-boxiness & 1.75 kHz pick focus + phase-coherent 2.4 kHz transient bite
        if (smoothedChugMix_ > 0.0f) {
            float hpSamples[kMaxChannels];
            float bpAtkSamples[kMaxChannels];
            float chanCutDb[kMaxChannels] = {0.0f, 0.0f};
            float chanAtkBoost[kMaxChannels] = {0.0f, 0.0f};

            for (int ch = 0; ch < activeChannels; ++ch) {
                auto& st = chugState_[static_cast<size_t>(ch)];
                const float xHp = st.tightHpf.processHPF(mixedSamples[ch]);
                hpSamples[ch] = xHp;

                const float absFull = std::abs(xHp);
                const float absLm = std::abs(st.detLowMid.processBPF(xHp));
                const float bpAtk = st.detAttack.processBPF(xHp);
                bpAtkSamples[ch] = bpAtk;
                const float absAtk = std::abs(bpAtk);

                st.envFull   += ((absFull > st.envFull)   ? chugEnvAtk3ms_ : chugEnvRel65ms_) * (absFull - st.envFull);
                st.envLowMid += ((absLm   > st.envLowMid) ? chugEnvAtk3ms_ : chugEnvRel65ms_) * (absLm   - st.envLowMid);
                st.envAtkFast += ((absAtk > st.envAtkFast) ? chugAtkFastUp_ : chugAtkFastDn_) * (absAtk - st.envAtkFast);
                st.envAtkSlow += ((absAtk > st.envAtkSlow) ? chugAtkSlowUp_ : chugAtkSlowDn_) * (absAtk - st.envAtkSlow);
            }

            const bool linkStereo = (activeChannels > 1) && params_.stereoLink;
            for (int ch = 0; ch < activeChannels; ++ch) {
                auto& st = chugState_[static_cast<size_t>(ch)];
                const float eFull = linkStereo
                                        ? std::max(chugState_[0].envFull, chugState_[1].envFull)
                                        : st.envFull;
                const float eLm = linkStereo
                                      ? std::max(chugState_[0].envLowMid, chugState_[1].envLowMid)
                                      : st.envLowMid;
                const float eFast = linkStereo
                                        ? std::max(chugState_[0].envAtkFast, chugState_[1].envAtkFast)
                                        : st.envAtkFast;
                const float eSlow = linkStereo
                                        ? std::max(chugState_[0].envAtkSlow, chugState_[1].envAtkSlow)
                                        : st.envAtkSlow;

                float targetCutDb = 0.0f;
                if (eFull > 0.002f) {
                    const float ratio = eLm / (eFull + 1e-5f);
                    const float over = std::clamp((ratio - 0.36f) / 0.38f, 0.0f, 1.0f);
                    targetCutDb = -5.0f * over;
                }
                const float cutCoeff = (targetCutDb < st.smoothedDynCutDb) ? chugEnvAtk3ms_ : chugEnvRel65ms_;
                st.smoothedDynCutDb += cutCoeff * (targetCutDb - st.smoothedDynCutDb);
                chanCutDb[ch] = st.smoothedDynCutDb;

                float targetAtk = 0.0f;
                if (eFast > 0.0025f && eFast > eSlow * 1.15f) {
                    targetAtk = std::clamp(((eFast / (eSlow + 1e-4f)) - 1.15f) * 0.55f, 0.0f, 1.0f);
                }
                const float atkCoeff = (targetAtk > st.smoothedAtkBoost) ? chugAtkFastUp_ : chugAtkFastDn_;
                st.smoothedAtkBoost += atkCoeff * (targetAtk - st.smoothedAtkBoost);
                chanAtkBoost[ch] = st.smoothedAtkBoost;

                st.dynChugBell.setBellGainFast(1.15f, chanCutDb[ch]);
                float y = st.dynChugBell.processBell(hpSamples[ch]);
                y = st.boxCutBell.processBell(y);
                y = st.focusBell.processBell(y);
                y += 0.55f * chanAtkBoost[ch] * bpAtkSamples[ch];
                y *= 0.912f; // -0.8 dB makeup trim for honest loudness-matched punch

                mixedSamples[ch] += smoothedChugMix_ * (y - mixedSamples[ch]);

                const float chAct = std::clamp((-chanCutDb[ch] / 5.0f) * 0.7f + chanAtkBoost[ch] * 0.5f, 0.0f, 1.0f);
                blockChugActivity = std::max(blockChugActivity, chAct * smoothedChugMix_);
            }
        }

        // 5. Apply output gain and write output
        for (int ch = 0; ch < activeChannels; ++ch) {
            const float outVal = mixedSamples[ch] * smoothedOutGain_;
            outputs[ch][i] = outVal;
            peakOut = std::max(peakOut, std::abs(outVal));
        }

        // If host supplies extra channels beyond stereo, silence or copy safely
        for (int ch = activeChannels; ch < numChannels; ++ch) {
            outputs[ch][i] = inputs[ch][i];
        }

        outReadPos_ = (outReadPos_ + 1) & kRingMask;
    }

    // Smooth UI meters & CHUG activity indicator
    const float inDb = gainToDb(peakIn);
    const float outDb = gainToDb(peakOut);
    lastInputLevelDb_ = (inDb > lastInputLevelDb_) ? inDb : (0.85f * lastInputLevelDb_ + 0.15f * inDb);
    lastOutputLevelDb_ = (outDb > lastOutputLevelDb_) ? outDb : (0.85f * lastOutputLevelDb_ + 0.15f * outDb);
    lastChugActivity_ = (blockChugActivity > lastChugActivity_)
                            ? (0.5f * lastChugActivity_ + 0.5f * blockChugActivity)
                            : (0.85f * lastChugActivity_ + 0.15f * blockChugActivity);
}

bool PolyPitchEngine::detectTransient(int activeChannels, float& onsetOffsetSamples) {
    onsetOffsetSamples = 0.0f;
    if (!hasPrevFrame_ || params_.transientPreserve <= 1e-4f)
        return false;

    // 1. High-frequency weighted spectral flux (500 Hz .. 10 kHz: pick attack band)
    const double binHz = sampleRate_ / static_cast<double>(fftSize_);
    const int kLo = std::max(2, static_cast<int>(std::round(400.0 / binHz)));
    const int kHi = std::min(numBins_ - 2, static_cast<int>(std::round(11000.0 / binHz)));

    float fluxNum = 0.0f;
    float fluxDen = 1e-6f;
    for (int k = kLo; k <= kHi; ++k) {
        const float cur = linkedMag_[static_cast<size_t>(k)];
        const float prev = prevLinkedMag_[static_cast<size_t>(k)];
        const float diff = cur - prev;
        if (diff > 0.0f) {
            // Mildly emphasize upper-mid pick transient band
            const float w = 1.0f + 0.5f * static_cast<float>(k - kLo) / static_cast<float>(std::max(1, kHi - kLo));
            fluxNum += w * diff;
        }
        fluxDen += prev;
    }
    const float normFlux = fluxNum / fluxDen;

    // 2. Time-domain short-term RMS jump in the newest H samples vs preceding 3*H samples
    float recentEnergy = 0.0f;
    float pastEnergy = 0.0f;
    const int recentLen = hopSize_;
    const int pastLen = hopSize_ * 3;
    for (int ch = 0; ch < activeChannels; ++ch) {
        const auto& ring = inRing_[static_cast<size_t>(ch)];
        for (int i = 0; i < recentLen; ++i) {
            int idx = (inWritePos_ - 1 - i) & kRingMask;
            float s = ring[static_cast<size_t>(idx)];
            recentEnergy += s * s;
        }
        for (int i = recentLen; i < recentLen + pastLen; ++i) {
            int idx = (inWritePos_ - 1 - i) & kRingMask;
            float s = ring[static_cast<size_t>(idx)];
            pastEnergy += s * s;
        }
    }
    const float recentRms = std::sqrt(recentEnergy / static_cast<float>(recentLen * activeChannels) + kEps);
    const float pastRms = std::sqrt(pastEnergy / static_cast<float>(pastLen * activeChannels) + kEps);

    // Adaptive threshold scaled by transientPreserve sensitivity (slightly sharper in CHUG mode for fast gallops)
    const float sens = (0.65f + 0.7f * params_.transientPreserve) * (params_.chugMode ? 1.15f : 1.0f);
    const bool strongFlux = (normFlux > (1.15f / sens)) && (normFlux > runningFluxEma_ * (2.2f / sens));
    const bool strongRmsJump = (recentRms > 1.45f * pastRms) && (recentRms > 0.002f);

    runningFluxEma_ = 0.85f * runningFluxEma_ + 0.15f * std::min(normFlux, 4.0f);

    if (transientCooldownHops_ > 0) {
        --transientCooldownHops_;
        lastTransientActivity_ *= 0.82f;
        return false;
    }

    if (strongFlux && strongRmsJump) {
        // Estimate exact onset sample location within the newest 2*H samples of the frame
        // Frame index n corresponds to ring index (inWritePos_ - fftSize_ + n) & kRingMask
        const int searchStart = fftSize_ - 2 * hopSize_;
        const int searchEnd = fftSize_;
        float bestPeak = -1.0f;
        int bestN = window_.phaseOrigin;
        const int win = 8;

        for (int n = searchStart; n < searchEnd - win; n += 2) {
            float e = 0.0f;
            for (int j = 0; j < win; ++j) {
                int ringIdx = (inWritePos_ - fftSize_ + n + j) & kRingMask;
                for (int ch = 0; ch < activeChannels; ++ch) {
                    float s = inRing_[static_cast<size_t>(ch)][static_cast<size_t>(ringIdx)];
                    e += s * s;
                }
            }
            if (e > bestPeak) {
                bestPeak = e;
                bestN = n + win / 2;
            }
        }

        onsetOffsetSamples = static_cast<float>(bestN - window_.phaseOrigin);
        // ~18 ms refractory cooldown (~12 ms in CHUG mode for rapid 16th-note palm-muted gallops)
        const double cooldownSec = params_.chugMode ? 0.012 : 0.018;
        transientCooldownHops_ = std::max(2, static_cast<int>(std::round(cooldownSec * sampleRate_ / static_cast<double>(hopSize_))));
        lastTransientActivity_ = 1.0f;
        return true;
    }

    lastTransientActivity_ *= 0.85f;
    return false;
}

void PolyPitchEngine::estimateSpectralEnvelope() {
    // Upper-envelope peak-hold in log-spaced Bark bands using only active bands
    // (interpolating/extrapolating across empty bands so sparse harmonic spectra
    // never dip into the -120 dB noise floor).
    float maxFrameMag = 0.0f;
    for (int k = 1; k < numBins_ - 1; ++k) {
        maxFrameMag = std::max(maxFrameMag, linkedMag_[static_cast<size_t>(k)]);
    }
    const float activityFloor = std::max(1e-6f, maxFrameMag * 1e-3f); // -60 dB relative to frame peak

    std::array<bool, kNumFormantBands> bandActive{};
    int activeCount = 0;
    for (int b = 0; b < kNumFormantBands; ++b) {
        const int lo = bandEdges_[static_cast<size_t>(b)];
        const int hi = bandEdges_[static_cast<size_t>(b + 1)];
        float maxMag = 0.0f;
        for (int k = lo; k <= hi && k < numBins_; ++k) {
            maxMag = std::max(maxMag, linkedMag_[static_cast<size_t>(k)]);
        }
        if (maxMag > activityFloor) {
            bandEnvLog_[static_cast<size_t>(b)] = std::log(maxMag + 1e-6f);
            bandActive[static_cast<size_t>(b)] = true;
            ++activeCount;
        } else {
            bandActive[static_cast<size_t>(b)] = false;
        }
    }

    if (activeCount == 0) {
        // Silent frame: leave envelope untouched (no wild swings)
        return;
    }

    // Interpolate/extrapolate inactive bands from nearest active bands
    if (activeCount < kNumFormantBands) {
        int lastActive = -1;
        for (int b = 0; b < kNumFormantBands; ++b) {
            if (bandActive[static_cast<size_t>(b)]) {
                if (lastActive < 0) {
                    // Extrapolate backwards
                    for (int j = 0; j < b; ++j)
                        bandEnvLog_[static_cast<size_t>(j)] = bandEnvLog_[static_cast<size_t>(b)];
                } else if (b - lastActive > 1) {
                    // Linear interpolation between lastActive and b
                    const float c0 = bandCenters_[static_cast<size_t>(lastActive)];
                    const float c1 = bandCenters_[static_cast<size_t>(b)];
                    const float v0 = bandEnvLog_[static_cast<size_t>(lastActive)];
                    const float v1 = bandEnvLog_[static_cast<size_t>(b)];
                    for (int j = lastActive + 1; j < b; ++j) {
                        const float t = (bandCenters_[static_cast<size_t>(j)] - c0) / std::max(c1 - c0, 1e-4f);
                        bandEnvLog_[static_cast<size_t>(j)] = v0 * (1.0f - t) + v1 * t;
                    }
                }
                lastActive = b;
            }
        }
        // Extrapolate forwards
        for (int j = lastActive + 1; j < kNumFormantBands; ++j) {
            bandEnvLog_[static_cast<size_t>(j)] = bandEnvLog_[static_cast<size_t>(lastActive)];
        }
    }

    // Light 3-tap smoothing across bands in log domain
    std::array<float, kNumFormantBands> smoothedBands{};
    for (int b = 0; b < kNumFormantBands; ++b) {
        float prev = bandEnvLog_[static_cast<size_t>(std::max(0, b - 1))];
        float curr = bandEnvLog_[static_cast<size_t>(b)];
        float next = bandEnvLog_[static_cast<size_t>(std::min(kNumFormantBands - 1, b + 1))];
        smoothedBands[static_cast<size_t>(b)] = 0.25f * prev + 0.50f * curr + 0.25f * next;
    }

    // Piecewise-linear interpolation back to FFT bins
    int bIdx = 0;
    for (int k = 0; k < numBins_; ++k) {
        const float kf = static_cast<float>(k);
        while (bIdx + 1 < kNumFormantBands && bandCenters_[static_cast<size_t>(bIdx + 1)] < kf) {
            ++bIdx;
        }
        float val = smoothedBands[static_cast<size_t>(bIdx)];
        if (kf <= bandCenters_[0]) {
            val = smoothedBands[0];
        } else if (kf >= bandCenters_[kNumFormantBands - 1]) {
            val = smoothedBands[kNumFormantBands - 1];
        } else if (bIdx + 1 < kNumFormantBands) {
            const float c0 = bandCenters_[static_cast<size_t>(bIdx)];
            const float c1 = bandCenters_[static_cast<size_t>(bIdx + 1)];
            const float t = (kf - c0) / std::max(c1 - c0, 1e-4f);
            val = smoothedBands[static_cast<size_t>(bIdx)] * (1.0f - t) + smoothedBands[static_cast<size_t>(bIdx + 1)] * t;
        }
        envLog_[static_cast<size_t>(k)] = val;
    }

    // Temporal smoothing (~12 ms) so formant EQ never chatters
    const float hopSec = static_cast<float>(hopSize_) / static_cast<float>(sampleRate_);
    const float alpha = hasPrevFrame_ ? (1.0f - std::exp(-hopSec / 0.012f)) : 1.0f;
    for (int k = 0; k < numBins_; ++k) {
        smoothEnvLog_[static_cast<size_t>(k)] += alpha * (envLog_[static_cast<size_t>(k)] - smoothEnvLog_[static_cast<size_t>(k)]);
    }
}

void PolyPitchEngine::detectAndTrackPeaks(int activeChannels, bool isTransient, float onsetOffset, float pitchRatio) {
    // Find global peak magnitude for dynamic noise floor
    float maxFrameMag = 0.0f;
    for (int k = 1; k < numBins_ - 1; ++k) {
        maxFrameMag = std::max(maxFrameMag, linkedMag_[static_cast<size_t>(k)]);
    }
    const float peakFloor = maxFrameMag * 1e-4f; // -80 dB relative to frame peak

    numPeaks_ = 0;
    const float binToOmega = kTwoPi / static_cast<float>(fftSize_);
    const float invHop = 1.0f / static_cast<float>(hopSize_);

    int prevAnchorIdx = 0; // prevPeaks_ is sorted by exactBin, peaks are visited in ascending order

    // 1. Detect true sinusoidal spectral peaks (rejecting window sidelobes via
    //    instantaneous-frequency consistency so sidelobes translate rigidly with their parent peak!)
    for (int k = 1; k < numBins_ - 2; ++k) {
        const float mC = linkedMag_[static_cast<size_t>(k)];
        if (mC <= peakFloor)
            continue;
        const float mL = linkedMag_[static_cast<size_t>(k - 1)];
        const float mR = linkedMag_[static_cast<size_t>(k + 1)];
        if (mC > mL && mC >= mR) {
            if (numPeaks_ >= kMaxPeaks)
                break;

            // Dominant channel at this peak for stereo-linked phase tracking
            int domCh = 0;
            if (activeChannels > 1 && params_.stereoLink && mag_[1][static_cast<size_t>(k)] > mag_[0][static_cast<size_t>(k)]) {
                domCh = 1;
            }

            // Log-parabolic fractional bin interpolation
            const float lL = std::log(mL + kEps);
            const float lC = std::log(mC + kEps);
            const float lR = std::log(mR + kEps);
            const float denom = lL - 2.0f * lC + lR;
            float delta = 0.0f;
            if (std::abs(denom) > 1e-7f) {
                delta = std::clamp(0.5f * (lL - lR) / denom, -0.5f, 0.5f);
            }
            const float exactBin = static_cast<float>(k) + delta;

            // Instantaneous frequency from phase difference
            const float parabolicOmega = exactBin * binToOmega;
            float instOmega = parabolicOmega;
            float analysisPhase = 0.0f;
            bool havePhase = false;
            bool steadyState = hasPrevFrame_ && !isTransient
                               && (prevMag_[static_cast<size_t>(domCh)][static_cast<size_t>(k)] > 0.30f * mag_[static_cast<size_t>(domCh)][static_cast<size_t>(k)]);

            // Phase measurement bin (09-hq-phase). It is the current maximum only for a new trajectory: when
            // two partials overlap, the maximum hops between adjacent bins and the neighbour leaks into each of
            // them differently, so the frequency estimate would hop with it. A trajectory keeps the bin it was
            // measured at until the peak moves away from it, the bin gets weak, or a new attack arrives.
            int measBin = k;
            if (hasPrevFrame_ && !isTransient) {
                while (prevAnchorIdx < numPrevPeaks_
                       && prevPeaks_[static_cast<size_t>(prevAnchorIdx)].exactBin <= exactBin - kAnchorRange)
                    ++prevAnchorIdx;
                const Peak* prev = nullptr;
                float prevDist = kAnchorRange;
                for (int q = prevAnchorIdx; q < numPrevPeaks_; ++q) {
                    const Peak& cand = prevPeaks_[static_cast<size_t>(q)];
                    if (cand.exactBin >= exactBin + kAnchorRange)
                        break;
                    const float dist = std::abs(cand.exactBin - exactBin);
                    if (dist < prevDist) {
                        prevDist = dist;
                        prev = &cand;
                    }
                }
                if (prev != nullptr && mC <= kReartRatio * prev->mag
                    && std::abs(static_cast<float>(prev->measBin) - exactBin) < kAnchorRange) {
                    const size_t dc = static_cast<size_t>(domCh);
                    const size_t m = static_cast<size_t>(prev->measBin);
                    if (mag_[dc][m] > kAnchorWeakRatio * mag_[dc][static_cast<size_t>(k)]
                        && prevMag_[dc][m] > 0.30f * mag_[dc][m]) {
                        measBin = prev->measBin;
                        steadyState = true;
                    }
                }
            }

            if (steadyState) {
                const float expected = binToOmega * static_cast<float>(measBin) * static_cast<float>(hopSize_);
                const size_t dc = static_cast<size_t>(domCh);
                analysisPhase = binPhase(specRe_[dc], specIm_[dc], measBin);
                havePhase = true;
                const float dPhi = wrapPhase(analysisPhase
                                             - binPhase(prevSpecRe_[dc], prevSpecIm_[dc], measBin)
                                             - expected);
                const float pvOmega = binToOmega * static_cast<float>(measBin) + dPhi * invHop;
                const float pvBin = pvOmega / binToOmega;
                const float binDiff = std::abs(pvBin - exactBin);

                // Sidelobe rejection: faint window sidelobes (< -24 dB of frame peak) rotate at
                // their distant parent peak's frequency rather than their own bin!
                if (binDiff > 0.65f && mC < 0.08f * maxFrameMag) {
                    continue;
                }
                if (binDiff < 0.70f && pvOmega > 0.0f) {
                    instOmega = pvOmega;
                }
            } else if (mC < 0.03f * maxFrameMag) {
                // On first/transient frame, suppress faint window sidelobes (< -30 dB) near louder peaks
                bool nearLouder = false;
                const int rLo = std::max(1, k - 12);
                const int rHi = std::min(numBins_ - 2, k + 12);
                for (int j = rLo; j <= rHi; ++j) {
                    if (linkedMag_[static_cast<size_t>(j)] > mC * 32.0f) {
                        nearLouder = true;
                        break;
                    }
                }
                if (nearLouder)
                    continue;
            }

            Peak& pk = peaks_[static_cast<size_t>(numPeaks_++)];
            pk.bin = k;
            pk.measBin = measBin;
            pk.mag = mC;
            pk.domChannel = domCh;
            pk.exactBin = exactBin;
            pk.omega = instOmega;
            pk.analysisPhase = havePhase ? analysisPhase
                                         : binPhase(specRe_[static_cast<size_t>(domCh)], specIm_[static_cast<size_t>(domCh)], measBin);
        }
    }

    // 2. Partition spectrum into Regions of Influence (valley minima between adjacent peaks)
    for (int p = 0; p < numPeaks_; ++p) {
        Peak& pk = peaks_[static_cast<size_t>(p)];
        if (p == 0) {
            pk.roiLo = 1;
        } else {
            const int prevBin = peaks_[static_cast<size_t>(p - 1)].bin;
            int minBin = (prevBin + pk.bin) / 2;
            float minVal = linkedMag_[static_cast<size_t>(minBin)];
            for (int k = prevBin + 1; k < pk.bin; ++k) {
                if (linkedMag_[static_cast<size_t>(k)] < minVal) {
                    minVal = linkedMag_[static_cast<size_t>(k)];
                    minBin = k;
                }
            }
            pk.roiLo = minBin;
            peaks_[static_cast<size_t>(p - 1)].roiHi = std::max(prevBin, minBin - 1);
        }
        if (p == numPeaks_ - 1) {
            pk.roiHi = numBins_ - 2;
        }
    }

    // 3. Peak-to-peak tracking & synthesis phase accumulation
    int prevSearchIdx = 0;
    for (int p = 0; p < numPeaks_; ++p) {
        Peak& pk = peaks_[static_cast<size_t>(p)];
        const float omegaShifted = pk.omega * pitchRatio;
        pk.prevOmegaShifted = omegaShifted;

        const float analysisPhase = pk.analysisPhase;

        if (isTransient) {
            // Exact sample-accurate vertical phase alignment at the detected pick attack onset!
            // Ensures all shifted harmonics constructively align at n_onset (zero pre-echo, sharp attack).
            const float resetPhase = wrapPhase(analysisPhase - (omegaShifted - pk.omega) * onsetOffset);
            pk.synthPhase = resetPhase;
            continue;
        }

        // Match closest peak in previous frame (scales with frequency to track fast guitar bends/vibrato!)
        const float matchTol = std::max(1.75f, 0.008f * pk.exactBin);
        while (prevSearchIdx < numPrevPeaks_ && prevPeaks_[static_cast<size_t>(prevSearchIdx)].exactBin < pk.exactBin - matchTol) {
            ++prevSearchIdx;
        }

        int bestPrev = -1;
        float bestDist = matchTol;
        for (int q = prevSearchIdx; q < numPrevPeaks_; ++q) {
            const float dist = std::abs(prevPeaks_[static_cast<size_t>(q)].exactBin - pk.exactBin);
            if (dist < bestDist) {
                bestDist = dist;
                bestPrev = q;
            }
            if (prevPeaks_[static_cast<size_t>(q)].exactBin > pk.exactBin + matchTol)
                break;
        }

        const bool rearticulated = bestPrev >= 0 && hasPrevFrame_
                                   && pk.mag > kReartRatio * prevPeaks_[static_cast<size_t>(bestPrev)].mag;
        if (bestPrev >= 0 && hasPrevFrame_ && !rearticulated) {
            const Peak& prevPk = prevPeaks_[static_cast<size_t>(bestPrev)];
            // Trapezoidal phase integration for smooth pitch glides and guitar string bends
            const float avgOmega = 0.5f * (prevPk.prevOmegaShifted + omegaShifted);
            pk.synthPhase = wrapPhase(prevPk.synthPhase + avgOmega * static_cast<float>(hopSize_));
            // analysisPhase is read at the measurement bin, and the applied rotation is synthPhase - analysisPhase.
            // When the trajectory changes that bin, move synthPhase by the same step so the rotation does not jump.
            if (pk.measBin != prevPk.measBin) {
                const size_t dc = static_cast<size_t>(pk.domChannel);
                pk.synthPhase = wrapPhase(pk.synthPhase + analysisPhase
                                          - binPhase(specRe_[dc], specIm_[dc], prevPk.measBin));
            }
        } else {
            // New harmonic onset (or same-pitch re-articulation): keep the analysis phase relation at
            // the partial's own onset (reassigned) instead of at n0, so the shifted attack stays in place.
            const float off = peakOnsetOffset(pk);
            pk.synthPhase = (off != 0.0f) ? wrapPhase(analysisPhase - (omegaShifted - pk.omega) * off) : analysisPhase;
        }
    }
}

float PolyPitchEngine::peakOnsetOffset(const Peak& pk) const noexcept {
    if (!reassignValid_)
        return 0.0f;
    const size_t c = static_cast<size_t>(pk.domChannel);
    const size_t k = static_cast<size_t>(pk.bin);
    const float xr = specRe_[c][k];
    const float xi = specIm_[c][k];
    const float den = xr * xr + xi * xi;
    if (!(den > 1e-20f))
        return 0.0f;
    // Reassigned time (relative to n0): Re{X_tw / X_w}
    const double tHat = (static_cast<double>(timeRe_[c][k]) * xr + static_cast<double>(timeIm_[c][k]) * xi) / den;
    const int n0 = window_.phaseOrigin;
    // Only onsets inside [n0, N): tHat must exceed the centroid of a partial starting exactly at n0
    if (!(tHat > onsetCentroid_[static_cast<size_t>(n0)]))
        return 0.0f;
    int lo = n0;
    int hi = fftSize_ - 1;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (onsetCentroid_[static_cast<size_t>(mid)] < tHat) lo = mid + 1;
        else hi = mid;
    }
    return static_cast<float>(lo - n0);
}

PolyPitchEngine::Cplx PolyPitchEngine::windowTransform(float deltaBins) const noexcept {
    const float x = (deltaBins + static_cast<float>(kWindowSpan)) * kWindowSteps;
    if (!(x >= 0.0f) || x >= static_cast<float>(2 * kWindowSpan * kWindowSteps))
        return {};
    const WindowTable& t = ultraWindowTable();
    const int i = static_cast<int>(x);
    const float frac = x - static_cast<float>(i);
    return (t[static_cast<size_t>(i)] * (1.0f - frac) + t[static_cast<size_t>(i + 1)] * frac)
           * (static_cast<float>(fftSize_) / kWindowTableFft);
}

// Least squares X(k) = a0 W(k - f0) + a1 W(k - f1) on the bins of the two partials in the current frame.
bool PolyPitchEngine::solveLowPair(int ch, const float f[2], Cplx amp[2], float& residual) const noexcept {
    const float* re = specRe_[static_cast<size_t>(ch)].data();
    const float* im = specIm_[static_cast<size_t>(ch)].data();
    const int lo = std::max(1, static_cast<int>(f[0]) - 1);
    const int hi = static_cast<int>(f[1]) + 2;
    float g00 = 0.0f, g11 = 0.0f, energy = 0.0f;
    Cplx g01{}, b0{}, b1{};
    for (int k = lo; k <= hi; ++k) {
        const Cplx w0 = windowTransform(static_cast<float>(k) - f[0]);
        const Cplx w1 = windowTransform(static_cast<float>(k) - f[1]);
        const Cplx x(re[k], im[k]);
        g00 += std::norm(w0);
        g11 += std::norm(w1);
        g01 += std::conj(w0) * w1;
        b0 += std::conj(w0) * x;
        b1 += std::conj(w1) * x;
        energy += std::norm(x);
    }
    const float det = g00 * g11 - std::norm(g01);
    if (!(det > 1e-6f * g00 * g11) || !(energy > 1e-12f))
        return false;
    amp[0] = (g11 * b0 - g01 * b1) / det;
    amp[1] = (g00 * b1 - std::conj(g01) * b0) / det;
    float error = 0.0f;
    for (int k = lo; k <= hi; ++k)
        error += std::norm(Cplx(re[k], im[k]) - amp[0] * windowTransform(static_cast<float>(k) - f[0])
                           - amp[1] * windowTransform(static_cast<float>(k) - f[1]));
    residual = error / energy;
    return true;
}

// Two complex exponentials over the hop history of bins bin - 1 .. bin + 1. False unless they explain it (-30 dB),
// neither grows or dies fast and they are 0.65 .. 3.2 bins (4 .. 19 Hz at 48 kHz) apart. A single steady note has one
// exponential only, a vibrato or a bend does not fit two.
bool PolyPitchEngine::fitLowFrequencies(int activeChannels, int bin, float f[2]) const noexcept {
    float g00 = 0.0f, g11 = 0.0f, energy = 0.0f;
    Cplx g01{}, b0{}, b1{};
    for (int ch = 0; ch < activeChannels; ++ch) {
        const Cplx* history = lowHistory_[static_cast<size_t>(ch)].data();
        const auto row = [&](int back) { return history + ((lowPos_ - back + kLowHistory) % kLowHistory) * kLowBins; };
        for (int m = 0; m < kLowFitHops; ++m) {
            const Cplx* now = row(m);
            const Cplx* past = row(m + kLowDelayHops);
            const Cplx* older = row(m + 2 * kLowDelayHops);
            for (int k = bin - 1; k <= bin + 1; ++k) {
                g00 += std::norm(past[k]);
                g11 += std::norm(older[k]);
                g01 += std::conj(past[k]) * older[k];
                b0 += std::conj(past[k]) * now[k];
                b1 += std::conj(older[k]) * now[k];
                energy += std::norm(now[k]);
            }
        }
    }
    const float det = g00 * g11 - std::norm(g01);
    if (!(det > 1e-5f * g00 * g11))
        return false;
    const Cplx c1 = (g11 * b0 - g01 * b1) / det;
    const Cplx c2 = (g00 * b1 - std::conj(g01) * b0) / det;
    const float error = energy - std::real(std::conj(c1) * b0) - std::real(std::conj(c2) * b1);
    if (!(error < 1e-3f * energy))
        return false;

    const Cplx root = std::sqrt(c1 * c1 + 4.0f * c2);
    const Cplx z[2] = {0.5f * (c1 - root), 0.5f * (c1 + root)};
    // Phase advance over the delay per bin of frequency: the argument of a root is unwrapped around `bin`.
    const float radPerBin = kTwoPi * static_cast<float>(kLowDelayHops * hopSize_) / static_cast<float>(fftSize_);
    for (int i = 0; i < 2; ++i) {
        const float mag = std::abs(z[i]);
        if (!(mag > 0.93f && mag < 1.04f))
            return false;
        f[i] = static_cast<float>(bin) + wrapPhase(std::arg(z[i]) - radPerBin * static_cast<float>(bin)) / radPerBin;
    }
    if (f[0] > f[1])
        std::swap(f[0], f[1]);
    return f[1] - f[0] > 0.65f && f[1] - f[0] < 3.2f;
}

void PolyPitchEngine::trackLowPairs(int activeChannels) {
    lowPos_ = (lowPos_ + 1) % kLowHistory;
    for (int ch = 0; ch < activeChannels; ++ch) {
        Cplx* row = lowHistory_[static_cast<size_t>(ch)].data() + lowPos_ * kLowBins;
        for (int k = 0; k < kLowBins; ++k)
            row[k] = {specRe_[static_cast<size_t>(ch)][static_cast<size_t>(k)],
                      specIm_[static_cast<size_t>(ch)][static_cast<size_t>(k)]};
    }
    lowCount_ = std::min(lowCount_ + 1, kLowHistory);
    for (auto& pair : lowPairs_)
        pair.seen = false;

    float maxMag = 0.0f;
    for (int p = 0; p < numPeaks_; ++p)
        maxMag = std::max(maxMag, peaks_[static_cast<size_t>(p)].mag);
    const float binHz = static_cast<float>(sampleRate_) / static_cast<float>(fftSize_);

    // No reset on the transient detector: the beat of the two partials triggers it. An attack fails the fit anyway.
    float covered = -1.0f;
    for (int p = 0; p < numPeaks_ && lowCount_ >= kLowFitHops + 2 * kLowDelayHops; ++p) {
        const Peak& pk = peaks_[static_cast<size_t>(p)];
        if (pk.exactBin * binHz > kLowMaxHz || pk.bin + 1 >= kLowBins)
            break;
        if (pk.exactBin * binHz < kLowMinHz || pk.mag < 0.15f * maxMag || pk.exactBin <= covered)
            continue;
        float f[2];
        if (!fitLowFrequencies(activeChannels, pk.bin, f) || std::abs(0.5f * (f[0] + f[1]) - pk.exactBin) > 2.0f)
            continue;

        // The current frame has to agree in every channel that carries signal, with both partials above -15 dB.
        bool agrees = false;
        for (int ch = 0; ch < activeChannels; ++ch) {
            Cplx amp[2];
            float residual = 1.0f;
            if (!solveLowPair(ch, f, amp, residual))
                continue;
            const float a0 = std::abs(amp[0]), a1 = std::abs(amp[1]);
            agrees = residual < 0.01f && std::min(a0, a1) > 0.18f * std::max(a0, a1);
            if (!agrees)
                break;
        }
        if (!agrees)
            continue;

        LowPair* slot = nullptr;
        for (auto& pair : lowPairs_)
            if (pair.count > 0 && !pair.seen && std::abs(pair.f[0] - f[0]) < 0.1f && std::abs(pair.f[1] - f[1]) < 0.1f) {
                slot = &pair;
                break;
            }
        for (size_t i = 0; slot == nullptr && i < lowPairs_.size(); ++i)
            if (lowPairs_[i].count == 0)
                slot = &lowPairs_[i];
        if (slot == nullptr)
            continue;
        slot->f[0] = f[0];
        slot->f[1] = f[1];
        slot->seen = true;
        slot->count = std::min(slot->count + 1, kLowConfirmHops);
        if (slot->count == 1) // start from the rotation of the merged peak
            slot->theta[0] = slot->theta[1] = wrapPhase(pk.synthPhase - pk.analysisPhase);
        covered = f[1] + 1.5f;
    }
    for (auto& pair : lowPairs_)
        if (!pair.seen)
            pair = LowPair{};
}

float PolyPitchEngine::formantGainFor(int srcBin, int dstBin) const noexcept {
    if (!(params_.formantPreserve > 1e-4f))
        return 1.0f;
    const float rawLogDiff = smoothEnvLog_[static_cast<size_t>(dstBin)] - smoothEnvLog_[static_cast<size_t>(srcBin)];
    // Soft +/- 6 dB limiter (ln(2) = 0.693147f)
    constexpr float kMaxLogDiff = 0.693147f;
    const float logDiff = kMaxLogDiff * std::tanh(rawLogDiff / kMaxLogDiff);
    return std::exp(logDiff * params_.formantPreserve);
}

// Writes the confirmed pairs into the output spectrum, each partial at its own shifted frequency, and leaves the rest
// of the analysis spectrum in restRe_/restIm_ for the rigid translation. False if there is no confirmed pair.
bool PolyPitchEngine::renderLowPairs(int builtChannels, float pitchRatio) {
    bool any = false;
    const int maxValidBin = numBins_ - 2;
    const float radPerBin = kTwoPi * static_cast<float>(hopSize_) / static_cast<float>(fftSize_);
    for (auto& pair : lowPairs_) {
        if (pair.count < kLowConfirmHops)
            continue;
        if (!any) {
            any = true;
            ++lowPairHopCount_;
            for (size_t ch = 0; ch < static_cast<size_t>(builtChannels); ++ch) {
                std::copy_n(specRe_[ch].begin(), numBins_, restRe_[ch].begin());
                std::copy_n(specIm_[ch].begin(), numBins_, restIm_[ch].begin());
            }
        }
        for (int i = 0; i < 2; ++i)
            pair.theta[i] = wrapPhase(pair.theta[i] + (pitchRatio - 1.0f) * radPerBin * pair.f[i]);

        for (size_t ch = 0; ch < static_cast<size_t>(builtChannels); ++ch) {
            Cplx amp[2];
            float residual = 1.0f;
            if (!solveLowPair(static_cast<int>(ch), pair.f, amp, residual))
                continue;
            for (int i = 0; i < 2; ++i) {
                const float src = pair.f[i];
                for (int k = std::max(1, static_cast<int>(src) - 8); k <= static_cast<int>(src) + 9; ++k) {
                    const Cplx model = amp[i] * windowTransform(static_cast<float>(k) - src);
                    restRe_[ch][static_cast<size_t>(k)] -= model.real();
                    restIm_[ch][static_cast<size_t>(k)] -= model.imag();
                }
                const float dst = src * pitchRatio;
                const float gain = formantGainFor(std::clamp(static_cast<int>(std::lround(src)), 1, maxValidBin),
                                                  std::clamp(static_cast<int>(std::lround(dst)), 1, maxValidBin));
                const Cplx rotated = amp[i] * std::polar(gain, pair.theta[i]);
                const int last = std::min(maxValidBin, static_cast<int>(dst) + 9);
                for (int k = std::max(1, static_cast<int>(dst) - 8); k <= last; ++k) {
                    const Cplx value = rotated * windowTransform(static_cast<float>(k) - dst);
                    outRe_[ch][static_cast<size_t>(k)] += value.real();
                    outIm_[ch][static_cast<size_t>(k)] += value.imag();
                }
            }
        }
    }
    return any;
}

void PolyPitchEngine::synthesizeShiftedSpectrum(int activeChannels, float pitchRatio, bool sharedMono) {
    // Channels whose spectrum has to be built; on a shared hop channel 1 is a copy of channel 0.
    const int builtChannels = sharedMono ? 1 : activeChannels;

    // Clear output spectrum & coverage map
    for (int ch = 0; ch < activeChannels; ++ch) {
        std::fill(outRe_[static_cast<size_t>(ch)].begin(), outRe_[static_cast<size_t>(ch)].begin() + numBins_, 0.0f);
        std::fill(outIm_[static_cast<size_t>(ch)].begin(), outIm_[static_cast<size_t>(ch)].begin() + numBins_, 0.0f);
    }
    std::fill(binCoverage_.begin(), binCoverage_.begin() + numBins_, 0.0f);

    // Exact transparent identity shortcut when ratio == 1.0 (0.00 semitones)
    if (std::abs(pitchRatio - 1.0f) < 1e-4f) {
        for (int ch = 0; ch < activeChannels; ++ch) {
            std::memcpy(outRe_[static_cast<size_t>(ch)].data(), specRe_[static_cast<size_t>(ch)].data(),
                        static_cast<size_t>(numBins_) * sizeof(float));
            std::memcpy(outIm_[static_cast<size_t>(ch)].data(), specIm_[static_cast<size_t>(ch)].data(),
                        static_cast<size_t>(numBins_) * sizeof(float));
        }
        // Keep peak synthesis phases locked to analysis phases so gliding away from 0 st is seamless
        for (int p = 0; p < numPeaks_; ++p) {
            Peak& pk = peaks_[static_cast<size_t>(p)];
            pk.synthPhase = pk.analysisPhase;
        }
        for (auto& pair : lowPairs_)
            pair.theta[0] = pair.theta[1] = 0.0f;
        return;
    }

    const float formantAmt = params_.formantPreserve;
    const int maxValidBin = numBins_ - 2;
    const float omegaToBin = static_cast<float>(fftSize_) / kTwoPi;
    float kernel[11];

    const bool modelled = renderLowPairs(builtChannels, pitchRatio);

    // Rigid Peak Translation + 11-tap Windowed-Sinc Fractional-Bin Shift + Scaled Phase Locking
    for (int p = 0; p < numPeaks_; ++p) {
        const Peak& pk = peaks_[static_cast<size_t>(p)];
        // Use phase-vocoder instantaneous bin so spectral shift matches synthesis phase rate exactly!
        const float srcBinExact = pk.omega * omegaToBin;
        const float targetExactBin = srcBinExact * pitchRatio;
        if (targetExactBin < 0.5f || targetExactBin >= static_cast<float>(maxValidBin))
            continue;

        const float deltaExact = targetExactBin - srcBinExact;
        const int dInt = static_cast<int>(std::lround(deltaExact));
        const float dFrac = deltaExact - static_cast<float>(dInt);

        computeSincKernel11(dFrac, kernel);
        bool allTaps = true; // false only for a shift of (almost) a whole number of bins
        for (int t = 0; t < 11; ++t)
            allTaps = allTaps && kernel[t] != 0.0f;

        // Dominant-channel phase rotation applied identically to L and R (preserves stereo image!)
        const float dPhi = wrapPhase(pk.synthPhase - pk.analysisPhase);
        const float cosR = std::cos(dPhi);
        const float sinR = std::sin(dPhi);

        // Formant preservation gain computed from smoothed active-band Bark envelope
        const float formantGain = formantGainFor(std::clamp(pk.bin, 1, maxValidBin),
                                                 std::clamp(static_cast<int>(std::lround(targetExactBin)), 1, maxValidBin));

        const float rotRe = cosR * formantGain;
        const float rotIm = sinR * formantGain;

        const int lo = std::max(1, pk.roiLo);
        const int hi = std::min(maxValidBin, pk.roiHi);

        for (int k = lo; k <= hi; ++k) {
            const int centerDst = k + dInt;
            if (centerDst < -5 || centerDst > maxValidBin + 5)
                continue;

            for (int ch = 0; ch < builtChannels; ++ch) {
                const float xRe = (modelled ? restRe_ : specRe_)[static_cast<size_t>(ch)][static_cast<size_t>(k)];
                const float xIm = (modelled ? restIm_ : specIm_)[static_cast<size_t>(ch)][static_cast<size_t>(k)];

                // Rotate complex bin by peak's locked phase offset + formant scaling
                const float rRe = xRe * rotRe - xIm * rotIm;
                const float rIm = xRe * rotIm + xIm * rotRe;

                float* dstReArr = outRe_[static_cast<size_t>(ch)].data();
                float* dstImArr = outIm_[static_cast<size_t>(ch)].data();

                // Away from DC and Nyquist no tap needs a test: the same additions, vectorisable.
                const int first = centerDst - 5;
                if (allTaps && first > 0 && centerDst + 5 <= maxValidBin) {
                    float* re = dstReArr + first;
                    float* im = dstImArr + first;
                    for (int t = 0; t < 11; ++t)
                        re[t] += rRe * kernel[t];
                    for (int t = 0; t < 11; ++t)
                        im[t] += rIm * kernel[t];
                    continue;
                }

                for (int t = 0; t < 11; ++t) {
                    const float w = kernel[t];
                    if (w == 0.0f)
                        continue;
                    const int dst = centerDst + (t - 5);
                    if (dst > 0 && dst <= maxValidBin) {
                        dstReArr[dst] += rRe * w;
                        dstImArr[dst] += rIm * w;
                    } else if (dst < 0 && -dst <= maxValidBin) {
                        // Conjugate mirror across DC for ultra-low bass fundamentals
                        const int mirror = -dst;
                        dstReArr[mirror] += rRe * w;
                        dstImArr[mirror] -= rIm * w;
                    }
                }
            }
        }
    }

    // Apply Nyquist anti-aliasing rolloff & zero DC / Nyquist imaginary
    for (int ch = 0; ch < builtChannels; ++ch) {
        float* re = outRe_[static_cast<size_t>(ch)].data();
        float* im = outIm_[static_cast<size_t>(ch)].data();
        re[0] = 0.0f;
        im[0] = 0.0f;
        re[numBins_ - 1] = 0.0f;
        im[numBins_ - 1] = 0.0f;
        for (int k = 1; k < numBins_ - 1; ++k) {
            const float tap = nyquistTaper_[static_cast<size_t>(k)];
            re[k] *= tap;
            im[k] *= tap;
        }
    }

    if (sharedMono) {
        std::memcpy(outRe_[1].data(), outRe_[0].data(), static_cast<size_t>(numBins_) * sizeof(float));
        std::memcpy(outIm_[1].data(), outIm_[0].data(), static_cast<size_t>(numBins_) * sizeof(float));
    }

    // Time-smoothed per-frame energy normalization (compensates STFT/formant level shift)
    if (formantAmt > 1e-4f) {
        double inEnergy = 0.0;
        double outEnergy = 0.0;
        for (int ch = 0; ch < activeChannels; ++ch) {
            const float* inRe = specRe_[static_cast<size_t>(ch)].data();
            const float* inIm = specIm_[static_cast<size_t>(ch)].data();
            const float* oRe = outRe_[static_cast<size_t>(ch)].data();
            const float* oIm = outIm_[static_cast<size_t>(ch)].data();
            for (int k = 1; k < numBins_ - 1; ++k) {
                inEnergy += static_cast<double>(inRe[k]) * inRe[k] + static_cast<double>(inIm[k]) * inIm[k];
                outEnergy += static_cast<double>(oRe[k]) * oRe[k] + static_cast<double>(oIm[k]) * oIm[k];
            }
        }
        float targetScale = prevFormantEnergyScale_;
        if (inEnergy > 1e-10 && outEnergy > 1e-10) {
            targetScale = static_cast<float>(std::sqrt(inEnergy / outEnergy));
            targetScale = std::clamp(targetScale, 0.5f, 2.0f);
        }
        const float hopSec = static_cast<float>(hopSize_) / static_cast<float>(sampleRate_);
        const float alpha = hasPrevFrame_ ? (1.0f - std::exp(-hopSec / 0.015f)) : 1.0f;
        prevFormantEnergyScale_ += alpha * (targetScale - prevFormantEnergyScale_);
        for (int ch = 0; ch < activeChannels; ++ch) {
            float* oRe = outRe_[static_cast<size_t>(ch)].data();
            float* oIm = outIm_[static_cast<size_t>(ch)].data();
            for (int k = 1; k < numBins_ - 1; ++k) {
                oRe[k] *= prevFormantEnergyScale_;
                oIm[k] *= prevFormantEnergyScale_;
            }
        }
    } else {
        prevFormantEnergyScale_ = 1.0f;
    }
}

void PolyPitchEngine::processHop(int activeChannels) {
    // Smooth pitch ratio per hop (~6 ms glide: fast for pitch-pedal, smooth with zero zipper)
    const float totalSemitones = params_.semitones + params_.fineCents * 0.01f;
    const float targetRatio = std::pow(2.0f, totalSemitones / 12.0f);
    const float hopSec = static_cast<float>(hopSize_) / static_cast<float>(sampleRate_);
    const float pitchSmooth = 1.0f - std::exp(-hopSec / 0.006f);
    prevPitchRatio_ = smoothedPitchRatio_;
    smoothedPitchRatio_ += pitchSmooth * (targetRatio - smoothedPitchRatio_);
    if (std::abs(targetRatio - smoothedPitchRatio_) < 1e-5f)
        smoothedPitchRatio_ = targetRatio;

    const int N = fftSize_;
    const int M = synthSize_;
    const int n0 = window_.phaseOrigin;
    const int rightLen = N - n0; // M / 2
    // Reassignment only matters when shifting (identity overwrites synthesis phases) and once a
    // previous frame exists (first frame: all peaks new, locked at n0 as before).
    reassignValid_ = hasPrevFrame_ && std::abs(smoothedPitchRatio_ - 1.0f) >= 1e-4f;

    // Dual mono: the analysis frames of both channels are identical, so everything derived from them in this
    // hop is too. No other per-channel state enters the hop (the previous frame is committed from the copies).
    const bool sharedMono = dualMonoShortcut_ && activeChannels == 2 && identicalRun_ >= N;
    if (sharedMono)
        ++sharedHopCount_;
    const auto copyBins = [this](std::array<std::vector<float>, kMaxChannels>& a) {
        std::memcpy(a[1].data(), a[0].data(), static_cast<size_t>(numBins_) * sizeof(float));
    };

    // 1. Window + circularly phase-center at n0 + Forward Real FFT for each active channel
    for (int ch = 0; ch < activeChannels; ++ch) {
        if (ch == 1 && sharedMono) {
            copyBins(specRe_);
            copyBins(specIm_);
            copyBins(mag_);
            break;
        }
        const float* ring = inRing_[static_cast<size_t>(ch)].data();
        const float* wa = window_.analysis.data();

        // Circular rotation: frame[n0..N-1] -> fftTimeBuf[0..rightLen-1]
        //                    frame[0..n0-1] -> fftTimeBuf[rightLen..N-1]
        const int baseRingIdx = inWritePos_ - N;
        for (int n = n0; n < N; ++n) {
            const int rIdx = (baseRingIdx + n) & kRingMask;
            fftTimeBuf_[static_cast<size_t>(n - n0)] = ring[rIdx] * wa[n];
        }
        for (int n = 0; n < n0; ++n) {
            const int rIdx = (baseRingIdx + n) & kRingMask;
            fftTimeBuf_[static_cast<size_t>(rightLen + n)] = ring[rIdx] * wa[n];
        }

        fft_->forward(fftTimeBuf_.data(),
                     specRe_[static_cast<size_t>(ch)].data(),
                     specIm_[static_cast<size_t>(ch)].data());

        // Time-weighted frame (n - n0) * w_a * x for reassignment of new / re-articulated peaks.
        // Rotated layout: buf[j] holds frame[n0 + j] for j < rightLen, frame[j - rightLen] otherwise.
        if (reassignValid_) {
            for (int j = 0; j < N; ++j) {
                const float t = static_cast<float>(j < rightLen ? j : j - N);
                timeWeightBuf_[static_cast<size_t>(j)] = fftTimeBuf_[static_cast<size_t>(j)] * t;
            }
            fft_->forward(timeWeightBuf_.data(),
                         timeRe_[static_cast<size_t>(ch)].data(),
                         timeIm_[static_cast<size_t>(ch)].data());
        }

        // Compute magnitude (phase: binPhase(), where needed)
        const float* re = specRe_[static_cast<size_t>(ch)].data();
        const float* im = specIm_[static_cast<size_t>(ch)].data();
        float* mg = mag_[static_cast<size_t>(ch)].data();
        for (int k = 0; k < numBins_; ++k) {
            mg[k] = std::hypot(re[k], im[k]);
        }
    }

    // 2. Stereo-linked power magnitude spectrum
    if (activeChannels == 1) {
        std::memcpy(linkedMag_.data(), mag_[0].data(), static_cast<size_t>(numBins_) * sizeof(float));
    } else {
        for (int k = 0; k < numBins_; ++k) {
            const float m0 = mag_[0][static_cast<size_t>(k)];
            const float m1 = mag_[1][static_cast<size_t>(k)];
            linkedMag_[static_cast<size_t>(k)] = std::sqrt(0.5f * (m0 * m0 + m1 * m1));
        }
    }

    // 3. Transient detection & sample-accurate onset estimation
    float onsetOffset = 0.0f;
    const bool isTransient = detectTransient(activeChannels, onsetOffset);

    // 4. Bark-band upper spectral envelope (for formant preservation)
    estimateSpectralEnvelope();

    // 5. Peak detection, instantaneous frequency tracking & phase accumulation
    detectAndTrackPeaks(activeChannels, isTransient, onsetOffset, smoothedPitchRatio_);
    if (currentMode_ == QualityMode::Ultra)
        trackLowPairs(activeChannels);

    // 6. Rigid fractional-bin peak translation & spectrum synthesis
    synthesizeShiftedSpectrum(activeChannels, smoothedPitchRatio_, sharedMono);

    // 7. Inverse Real FFT + circular un-rotation + exact-COLA synthesis window + OLA
    const float* ws = window_.synthesis.data();
    const int halfM = M / 2;
    const bool identity = std::abs(smoothedPitchRatio_ - 1.0f) < 1e-4f;
    double eSpecIn = 0.0, eSpecOut = 0.0, eSupIn = 0.0, eSupOut = 0.0;
    double eSupInTarget = 0.0;
    constexpr double kSupportGateRatio = 0.1;   // -10 dB
    constexpr float kSupportGateFloor = 0.01f;  // -40 dB
    for (int ch = 0; ch < activeChannels; ++ch) {
        float* tb = synthTimeBuf_[static_cast<size_t>(ch)].data();
        if (!identity) {
            const float* iRe = specRe_[static_cast<size_t>(ch)].data();
            const float* iIm = specIm_[static_cast<size_t>(ch)].data();
            const float* oRe = outRe_[static_cast<size_t>(ch)].data();
            const float* oIm = outIm_[static_cast<size_t>(ch)].data();
            for (int k = 1; k < numBins_ - 1; ++k) {
                eSpecIn += static_cast<double>(iRe[k]) * iRe[k] + static_cast<double>(iIm[k]) * iIm[k];
                eSpecOut += static_cast<double>(oRe[k]) * oRe[k] + static_cast<double>(oIm[k]) * oIm[k];
            }
        }
        if (ch == 1 && sharedMono) {
            // Same frame as channel 0: replay its energy terms in the same order.
            if (!identity) {
                for (int i : {0, 2})
                    for (int m = 0; m < M; ++m)
                        eSupIn += supportTerms_[static_cast<size_t>(i)][static_cast<size_t>(m)];
                for (int i : {1, 3})
                    for (int m = 0; m < M; ++m)
                        eSupOut += supportTerms_[static_cast<size_t>(i)][static_cast<size_t>(m)];
            }
            break;
        }
        fft_->inverse(outRe_[static_cast<size_t>(ch)].data(),
                     outIm_[static_cast<size_t>(ch)].data(),
                     tb);
        if (!identity) {
            // Analytic-signal energy inside the synthesis support: identity frame (x * w_a * w_s) vs
            // shifted frame (y * w_s). Support [N - M .. N - 1] lives at buf[N - M/2 .. N - 1] + buf[0 .. M/2 - 1].
            auto supportIdx = [N, halfM](int m) { return static_cast<size_t>(m < halfM ? (N - halfM + m) : (m - halfM)); };
            auto addQuadratureEnergy = [&](const float* re, const float* im, double& acc, std::vector<double>& terms) {
                quadRe_[0] = quadIm_[0] = 0.0f;
                quadRe_[static_cast<size_t>(numBins_ - 1)] = quadIm_[static_cast<size_t>(numBins_ - 1)] = 0.0f;
                for (int k = 1; k < numBins_ - 1; ++k) {
                    quadRe_[static_cast<size_t>(k)] = im[k];
                    quadIm_[static_cast<size_t>(k)] = -re[k];
                }
                fft_->inverse(quadRe_.data(), quadIm_.data(), quadTime_.data());
                for (int m = 0; m < M; ++m) {
                    const float q = quadTime_[supportIdx(m)] * ws[m];
                    const double sq = static_cast<double>(q) * q;
                    terms[static_cast<size_t>(m)] = sq;
                    acc += sq;
                }
            };
            const float* ring = inRing_[static_cast<size_t>(ch)].data();
            const float* wa = window_.analysis.data();
            const int baseRingIdx = inWritePos_ - N;
            for (int m = 0; m < M; ++m) {
                const int n = N - M + m;
                const float xin = ring[(baseRingIdx + n) & kRingMask] * wa[n] * ws[m];
                const float yout = tb[supportIdx(m)] * ws[m];
                const double xinSq = static_cast<double>(xin) * xin;
                const double youtSq = static_cast<double>(yout) * yout;
                supportTerms_[0][static_cast<size_t>(m)] = xinSq;
                supportTerms_[1][static_cast<size_t>(m)] = youtSq;
                eSupIn += xinSq;
                eSupOut += youtSq;
            }
            addQuadratureEnergy(specRe_[static_cast<size_t>(ch)].data(), specIm_[static_cast<size_t>(ch)].data(), eSupIn, supportTerms_[2]);
            addQuadratureEnergy(outRe_[static_cast<size_t>(ch)].data(), outIm_[static_cast<size_t>(ch)].data(), eSupOut, supportTerms_[3]);
        }
    }

    // Support-energy compensation: keep the shifted frame's support/total energy fraction equal to the
    // input frame's (spectral energy changes from formant/Nyquist handling are preserved via eSpecOut/eSpecIn).
    // Energy-weighted ~50 ms EMA of target/actual (no per-frame AM; 20 ms raised low-note residual by ~1 dB), one gain for all channels (stereo image),
    // clamped to [-3, +6] dB. Pure sinusoids keep the fraction (gain ~ 1); dense chords/DI/noise lose 0.5..2.5 dB.
    if (identity) {
        supportTargetEma_ = 0.0;
        supportActualEma_ = 0.0;
        supportGain_ = 1.0f;
    } else if (eSpecIn > 1e-12 && eSupOut > 1e-14) {
        constexpr double kSupportTauSec = 0.050;
        double specRatio = eSpecOut / eSpecIn;
        if (params_.formantPreserve <= 1e-4f) {
            // Without formant EQ, avoid exposing the 11-tap sinc kernel's far-tail L2 attenuation
            // (~-0.38 dB at half-bin shifts) while still honoring Nyquist anti-aliasing rolloff.
            double eSpecKept = 0.0;
            for (int ch = 0; ch < activeChannels; ++ch) {
                const float* iRe = specRe_[static_cast<size_t>(ch)].data();
                const float* iIm = specIm_[static_cast<size_t>(ch)].data();
                for (int k = 1; k < numBins_ - 1; ++k) {
                    const int dst = static_cast<int>(std::lround(static_cast<float>(k) * smoothedPitchRatio_));
                    if (dst > 0 && dst < numBins_ - 1) {
                        const double tap = static_cast<double>(nyquistTaper_[static_cast<size_t>(dst)]);
                        eSpecKept += (static_cast<double>(iRe[k]) * iRe[k] + static_cast<double>(iIm[k]) * iIm[k]) * tap * tap;
                    }
                }
            }
            specRatio = eSpecKept / eSpecIn;
        }
        const double target = eSupIn * specRatio;
        eSupInTarget = target;
        const double hopSecD = static_cast<double>(hopSize_) / sampleRate_;
        const double alpha = (supportActualEma_ > 0.0) ? (1.0 - std::exp(-hopSecD / kSupportTauSec)) : 1.0;
        supportTargetEma_ += alpha * (target - supportTargetEma_);
        supportActualEma_ += alpha * (eSupOut - supportActualEma_);
        if (supportActualEma_ > 1e-14)
            supportGain_ = std::clamp(static_cast<float>(std::sqrt(supportTargetEma_ / supportActualEma_)), 0.70710678f, 2.0f);
    }
    float supportGain = supportGain_;
    // 09-hq-stop: after a hard stop the long analysis window still holds the note, so the shifted frame
    // smears it into a support that is already silent at the input (target/actual far below the -3 dB clamp
    // of the slow gain above). Instant per-frame gate: when the support energy is >10 dB above what the input
    // support justifies, scale this frame by the exact ratio (floor -40 dB) instead of waiting for the EMA.
    if (!identity && eSpecIn > 1e-12 && eSupOut > 1e-14) {
        const double instRatio = eSupInTarget / eSupOut;
        if (instRatio < kSupportGateRatio)
            supportGain = std::min(supportGain, std::max(static_cast<float>(std::sqrt(instRatio)), kSupportGateFloor));
    }

    for (int ch = 0; ch < activeChannels; ++ch) {
        const float* tb = synthTimeBuf_[static_cast<size_t>(sharedMono ? 0 : ch)].data();
        float* outR = outRing_[static_cast<size_t>(ch)].data();

        // First half of synthesis window [N - M .. n0 - 1] lives at tb[N - M/2 .. N - 1]
        for (int m = 0; m < halfM; ++m) {
            const int dstIdx = (outReadPos_ + m) & kRingMask;
            outR[dstIdx] += tb[static_cast<size_t>(N - halfM + m)] * ws[m] * supportGain;
        }
        // Second half of synthesis window [n0 .. N - 1] lives at tb[0 .. M/2 - 1]
        for (int m = halfM; m < M; ++m) {
            const int dstIdx = (outReadPos_ + m) & kRingMask;
            outR[dstIdx] += tb[static_cast<size_t>(m - halfM)] * ws[m] * supportGain;
        }
    }

    // 8. Update GUI spectrum telemetry (downsampled log-spaced output spectrum)
    const double minF = 55.0;
    const double maxF = std::min(12000.0, 0.45 * sampleRate_);
    const double binHz = sampleRate_ / static_cast<double>(fftSize_);
    const double fRatio = std::pow(maxF / minF, 1.0 / static_cast<double>(kDisplaySpecBins));
    const float normScale = 2.0f / static_cast<float>(fftSize_);
    for (int b = 0; b < kDisplaySpecBins; ++b) {
        int bLo = std::clamp(static_cast<int>(std::floor(minF * std::pow(fRatio, b) / binHz)), 1, numBins_ - 1);
        int bHi = std::clamp(static_cast<int>(std::ceil(minF * std::pow(fRatio, b + 1) / binHz)), bLo, numBins_ - 1);
        float maxM = 0.0f;
        for (int k = bLo; k <= bHi; ++k) {
            const float re = outRe_[0][static_cast<size_t>(k)];
            const float im = outIm_[0][static_cast<size_t>(k)];
            maxM = std::max(maxM, std::hypot(re, im));
        }
        const float db = gainToDb(maxM * normScale);
        const float norm = std::clamp((db + 72.0f) / 72.0f, 0.0f, 1.0f);
        displaySpectrum_[static_cast<size_t>(b)] = 0.7f * displaySpectrum_[static_cast<size_t>(b)] + 0.3f * norm;
    }

    // 9. Commit current frame state as previous frame
    for (int ch = 0; ch < activeChannels; ++ch) {
        std::memcpy(prevSpecRe_[static_cast<size_t>(ch)].data(), specRe_[static_cast<size_t>(ch)].data(),
                    static_cast<size_t>(numBins_) * sizeof(float));
        std::memcpy(prevSpecIm_[static_cast<size_t>(ch)].data(), specIm_[static_cast<size_t>(ch)].data(),
                    static_cast<size_t>(numBins_) * sizeof(float));
        std::memcpy(prevMag_[static_cast<size_t>(ch)].data(), mag_[static_cast<size_t>(ch)].data(),
                    static_cast<size_t>(numBins_) * sizeof(float));
    }
    std::memcpy(prevLinkedMag_.data(), linkedMag_.data(), static_cast<size_t>(numBins_) * sizeof(float));
    std::swap(peaks_, prevPeaks_);
    numPrevPeaks_ = numPeaks_;
    hasPrevFrame_ = true;
}

void PolyPitchEngine::copyDisplaySpectrum(float* dest, int numPoints) const noexcept {
    if (dest == nullptr || numPoints <= 0)
        return;
    for (int i = 0; i < numPoints; ++i) {
        const float pos = static_cast<float>(i) * static_cast<float>(kDisplaySpecBins - 1) / static_cast<float>(std::max(1, numPoints - 1));
        const int idx0 = std::clamp(static_cast<int>(pos), 0, kDisplaySpecBins - 1);
        const int idx1 = std::min(idx0 + 1, kDisplaySpecBins - 1);
        const float frac = pos - static_cast<float>(idx0);
        dest[i] = displaySpectrum_[static_cast<size_t>(idx0)] * (1.0f - frac)
                + displaySpectrum_[static_cast<size_t>(idx1)] * frac;
    }
}

} // namespace polypitch
