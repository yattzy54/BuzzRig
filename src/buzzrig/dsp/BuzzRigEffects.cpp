#include "BuzzRigEffects.h"

#include "LiveProbe.h"
#include "LiveScreen.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace buzzrig {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr float kTwoPi = 6.28318530717958647692f;

inline float dbToGain(float db) noexcept {
    return std::pow(10.0f, db * 0.05f);
}

inline float lerpDelay(const std::vector<float>& buf, int writePos, int mask, float delaySamples) noexcept {
    const float d = std::max(1.0f, delaySamples);
    const int dInt = static_cast<int>(d);
    const float frac = d - static_cast<float>(dInt);
    const int r0 = (writePos - dInt) & mask;
    const int r1 = (writePos - dInt - 1) & mask;
    return buf[static_cast<size_t>(r0)] * (1.0f - frac) + buf[static_cast<size_t>(r1)] * frac;
}

// 4-point Catmull-Rom (cubic Hermite) fractional delay interpolation.
// Clamps delay >= 2 samples so the earliest tap (writePos - dInt + 1) is always already written.
inline float cubicDelay(const std::vector<float>& buf, int writePos, int mask, float delaySamples) noexcept {
    const float d = std::max(2.0f, delaySamples);
    const int dInt = static_cast<int>(d);
    const float frac = d - static_cast<float>(dInt);
    const float y0 = buf[static_cast<size_t>((writePos - dInt + 1) & mask)];
    const float y1 = buf[static_cast<size_t>((writePos - dInt) & mask)];
    const float y2 = buf[static_cast<size_t>((writePos - dInt - 1) & mask)];
    const float y3 = buf[static_cast<size_t>((writePos - dInt - 2) & mask)];
    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * frac + c2) * frac + c1) * frac + c0;
}

// OD (V2 pedal_17 calibration, fixes/amp-level.md)
constexpr double kOdHpfHz   = 380.0;
constexpr double kOdHumpDb  = 2.0;
constexpr float  kOdDriveK  = 20.7f;
constexpr float  kOdDriveP  = 0.836f;
constexpr float  kOdCeil    = 0.032f;
constexpr float  kOdInvCeil = 1.0f / kOdCeil;
constexpr float  kOdDry     = 0.22f;

// DRT (V2 pedal_21 calibration, fixes/amp-level.md): pre-clip drive in dB at Dist 0/25/50/75/100 %
constexpr std::array<float, 5> kDrtDriveDb = {13.95f, 31.25f, 48.45f, 61.0f, 67.5f};
inline float drtDriveGain(float dist01) noexcept {
    const float x = std::clamp(dist01, 0.0f, 1.0f) * 4.0f;
    const int i = std::min(3, static_cast<int>(x));
    const float db = kDrtDriveDb[static_cast<size_t>(i)] + (x - static_cast<float>(i)) * (kDrtDriveDb[static_cast<size_t>(i) + 1] - kDrtDriveDb[static_cast<size_t>(i)]);
    return std::pow(10.0f, db * 0.05f);
}
} // namespace

// ============================================================================
// SimpleBiquad
// ============================================================================

template <typename Sample>
void SimpleBiquadOf<Sample>::setHPF(double sr, double freq, double q) {
    const double w0 = 2.0 * kPi * std::clamp(freq, 15.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double a0 = 1.0 + alpha;
    b0 = static_cast<Sample>(((1.0 + cw) * 0.5) / a0);
    b1 = static_cast<Sample>((-(1.0 + cw)) / a0);
    b2 = static_cast<Sample>(((1.0 + cw) * 0.5) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha) / a0);
}

template <typename Sample>
void SimpleBiquadOf<Sample>::setHPF1(double sr, double freq) {
    const double k = std::tan(kPi * std::clamp(freq, 5.0, sr * 0.45) / sr);
    const double a0 = 1.0 + k;
    b0 = static_cast<Sample>(1.0 / a0);
    b1 = static_cast<Sample>(-1.0 / a0);
    b2 = 0;
    a1 = static_cast<Sample>((k - 1.0) / a0);
    a2 = 0;
}

template <typename Sample>
void SimpleBiquadOf<Sample>::setLPF1(double sr, double freq) {
    const double g = std::tan(kPi * std::clamp(freq, 20.0, sr * 0.45) / sr);
    const double k = g / (1.0 + g);
    b0 = static_cast<Sample>(k);
    b1 = static_cast<Sample>(k);
    b2 = 0;
    a1 = static_cast<Sample>((g - 1.0) / (1.0 + g));
    a2 = 0;
}

template <typename Sample>
void SimpleBiquadOf<Sample>::setLPF(double sr, double freq, double q) {
    const double w0 = 2.0 * kPi * std::clamp(freq, 40.0, sr * 0.48) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double a0 = 1.0 + alpha;
    b0 = static_cast<Sample>(((1.0 - cw) * 0.5) / a0);
    b1 = static_cast<Sample>((1.0 - cw) / a0);
    b2 = static_cast<Sample>(((1.0 - cw) * 0.5) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha) / a0);
}

template <typename Sample>
void SimpleBiquadOf<Sample>::setPeak(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double a0 = 1.0 + alpha / A;
    b0 = static_cast<Sample>((1.0 + alpha * A) / a0);
    b1 = static_cast<Sample>((-2.0 * cw) / a0);
    b2 = static_cast<Sample>((1.0 - alpha * A) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha / A) / a0);
}

template <typename Sample>
void SimpleBiquadOf<Sample>::setLowShelf(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double sA = 2.0 * std::sqrt(A) * alpha;
    const double a0 = (A + 1.0) + (A - 1.0) * cw + sA;
    b0 = static_cast<Sample>((A * ((A + 1.0) - (A - 1.0) * cw + sA)) / a0);
    b1 = static_cast<Sample>((2.0 * A * ((A - 1.0) - (A + 1.0) * cw)) / a0);
    b2 = static_cast<Sample>((A * ((A + 1.0) - (A - 1.0) * cw - sA)) / a0);
    a1 = static_cast<Sample>((-2.0 * ((A - 1.0) + (A + 1.0) * cw)) / a0);
    a2 = static_cast<Sample>(((A + 1.0) + (A - 1.0) * cw - sA) / a0);
}

template <typename Sample>
void SimpleBiquadOf<Sample>::setHighShelf(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 200.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double sA = 2.0 * std::sqrt(A) * alpha;
    const double a0 = (A + 1.0) - (A - 1.0) * cw + sA;
    b0 = static_cast<Sample>((A * ((A + 1.0) + (A - 1.0) * cw + sA)) / a0);
    b1 = static_cast<Sample>((-2.0 * A * ((A - 1.0) + (A + 1.0) * cw)) / a0);
    b2 = static_cast<Sample>((A * ((A + 1.0) + (A - 1.0) * cw - sA)) / a0);
    a1 = static_cast<Sample>((2.0 * ((A - 1.0) - (A + 1.0) * cw)) / a0);
    a2 = static_cast<Sample>(((A + 1.0) - (A - 1.0) * cw - sA) / a0);
}

template struct SimpleBiquadOf<float>;    // tests only: the control of the noise check
template struct SimpleBiquadOf<double>;

// ============================================================================
// 1. NoiseGate
// ============================================================================

// Fit to BuzzRig V2 gate-curve.csv / gate-thresholds.csv (fixes/gate-eq.md).
// Detector: mean square of max(L², R²), one-pole τ = 12.5 ms (attack = release), read as dB + 3.01
// so that a sine reads its peak level. Static curve, d = knee(setting) − level (dB below the knee):
//   gain = −[ k(d, s1, W1) + k(d − D2, s2 − s1, W2) ],  k = quadratic soft knee of slope s and width W;
//   s1 = 1.457 + 0.00665·setting (≈1:2.0 at −72), s2 = 1.931 + 0.00621·setting, W1 = 4.26, D2 = 16.33, W2 = 0.87.
// The knee position follows the reference knob law (piecewise linear table below): the −3 dB point
// equals the reference's (e.g. setting −60 → −52 dBFS peak).
namespace {
constexpr float kGateTauSec = 0.0125f;
constexpr float kGateCrestDb = 3.0103f;
constexpr float kGateMaxAttenDb = 90.0f;
constexpr float kGateS1a = 1.3905f, kGateS1b = 0.00554f, kGateW1 = 4.26f;
constexpr float kGateS2a = 1.869f,  kGateS2b = 0.00518f, kGateD2 = 16.33f, kGateW2 = 0.87f;
constexpr std::array<float, 7> kGateKnobDb = {-96.0f, -74.4f, -60.0f, -45.6f, -31.2f, -16.8f, 0.0f};
constexpr std::array<float, 7> kGateKneeDb = {-70.50f, -57.70f, -49.18f, -40.57f, -31.96f, -20.13f, -4.60f};

inline float softKnee(float d, float slope, float width) noexcept {
    const float h = 0.5f * width;
    if (d <= -h) return 0.0f;
    if (d >= h) return slope * d;
    const float t = d + h;
    return slope * t * t / (2.0f * width);
}
} // namespace

float NoiseGate::kneeDbForSetting(float s) noexcept {
    s = std::clamp(s, kGateKnobDb.front(), kGateKnobDb.back());
    for (size_t i = 1; i < kGateKnobDb.size(); ++i) {
        if (s <= kGateKnobDb[i]) {
            const float t = (s - kGateKnobDb[i - 1]) / (kGateKnobDb[i] - kGateKnobDb[i - 1]);
            return kGateKneeDb[i - 1] + t * (kGateKneeDb[i] - kGateKneeDb[i - 1]);
        }
    }
    return kGateKneeDb.back();
}

float NoiseGate::staticGainDb(float settingDb, float levelDb) noexcept {
    const float s1 = kGateS1a + kGateS1b * settingDb;
    const float s2 = kGateS2a + kGateS2b * settingDb;
    const float d = kneeDbForSetting(settingDb) - levelDb;
    const float g = -(softKnee(d, s1, kGateW1) + softKnee(d - kGateD2, s2 - s1, kGateW2));
    return std::max(g, -kGateMaxAttenDb);
}

void NoiseGate::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    msCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * kGateTauSec));
    reset();
}

void NoiseGate::reset() {
    ms_ = 0.0f;
    gain_ = 1.0f;
    gainStep_ = 0.0f;
    ctrlCount_ = 0;
    lastGain_ = 1.0f;
}

void NoiseGate::process(juce::AudioBuffer<float>& buffer, float thresholdDb, float* gainOut) {
    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    float* ch0 = numCh > 0 ? buffer.getWritePointer(0) : nullptr;
    float* ch1 = numCh > 1 ? buffer.getWritePointer(1) : nullptr;
    if (ch0 == nullptr) return;

    const bool off = thresholdDb <= kOffDb;
    if (off && gain_ >= 1.0f) {
        // Bypassed: keep the detector running so re-enabling starts from the right level.
        for (int i = 0; i < numSamples; ++i) {
            const float a = ch0[i] * ch0[i];
            const float b = ch1 ? ch1[i] * ch1[i] : 0.0f;
            ms_ += msCoef_ * (std::max(a, b) + 1.0e-20f - ms_);
        }
        ctrlCount_ = 0;
        lastGain_ = 1.0f;
        if (gainOut != nullptr) std::fill_n(gainOut, numSamples, 1.0f);
        return;
    }

    for (int i = 0; i < numSamples; ++i) {
        const float a = ch0[i] * ch0[i];
        const float b = ch1 ? ch1[i] * ch1[i] : 0.0f;
        ms_ += msCoef_ * (std::max(a, b) + 1.0e-20f - ms_);   // offset keeps the state out of denormals

        if (ctrlCount_ <= 0) {
            float target = 1.0f;
            if (!off) {
                const float levelDb = 10.0f * std::log10(ms_) + kGateCrestDb;
                target = dbToGain(staticGainDb(thresholdDb, levelDb));
            }
            gainStep_ = (target - gain_) / static_cast<float>(kCtrlInterval);
            ctrlCount_ = kCtrlInterval;
        }
        --ctrlCount_;
        gain_ += gainStep_;

        ch0[i] *= gain_;
        if (ch1) ch1[i] *= gain_;
        if (gainOut != nullptr) gainOut[i] = gain_;
    }
    if (off && gain_ > 0.9999f) gain_ = 1.0f;   // ramp to unity finished -> bypass path next block
    lastGain_ = gain_;
}

// ============================================================================
// 2. OverdrivePedal (OD - Overdrive Tightener)
// ============================================================================

// Tone law of the pedal (v3 07-od-tone). The reference Tone is not a single filter: S4 curves (Drive 5/10, saturated) move smoothly
// from a 1st-order roll-off with a 150 Hz lift (0 %) to a +6 dB hump at 1 kHz (100 %). Fitted as N(f, t) = reference - pre-tone response
// of this pedal (dB): five fixed RBJ peaks (150/400/1000/2400/5500 Hz, Q 1) + a bilinear 1st-order low-pass + overall gain, per knot.
// The corner is nearly constant for 1/8..7/8 and moves fast at the pot end stops, hence knots every 1/16 at both ends.
struct OdToneKnot { double t; double g[5]; double lpHz; double offDb; };
constexpr std::array<OdToneKnot, 11> kOdToneKnots = {{
    {0.0000, {1.772, 0.758, -1.924, -2.578, -1.584}, 826.4, -0.108},
    {0.0625, {1.816, 0.612, -3.081, -4.376, -2.133}, 1458.6, -0.156},
    {0.1250, {1.821, 0.677, -2.600, -3.383, -1.493}, 1653.9, -0.158},
    {0.2500, {1.793, 1.003, -1.120, -1.581, -0.950}, 1732.0, -0.114},
    {0.3750, {1.773, 1.515, 0.252, -0.516, -0.797}, 1749.9, -0.058},
    {0.5000, {1.767, 2.100, 1.468, 0.289, -0.690}, 1759.3, -0.001},
    {0.6250, {1.761, 2.683, 2.640, 1.131, -0.514}, 1772.9, 0.056},
    {0.7500, {1.736, 3.198, 3.858, 2.260, -0.127}, 1811.4, 0.115},
    {0.8750, {1.680, 3.542, 5.048, 3.859, 0.830}, 1996.4, 0.178},
    {0.9375, {1.633, 3.609, 5.448, 4.477, 1.561}, 2431.8, 0.218},
    {1.0000, {1.587, 3.596, 5.702, 4.181, 1.163}, 4845.0, 0.256},
}};

OverdrivePedal::ToneLaw OverdrivePedal::toneLaw(double tone01) noexcept {
    const double t = std::clamp(tone01, 0.0, 1.0);
    size_t k = 0;
    while (k + 2 < kOdToneKnots.size() && t > kOdToneKnots[k + 1].t)
        ++k;
    const auto& a = kOdToneKnots[k];
    const auto& b = kOdToneKnots[k + 1];
    const double u = (t - a.t) / (b.t - a.t);
    ToneLaw out{};
    for (int i = 0; i < kToneBands; ++i)
        out.gainDb[i] = a.g[i] + u * (b.g[i] - a.g[i]);
    out.lpHz = std::exp(std::log(a.lpHz) + u * (std::log(b.lpHz) - std::log(a.lpHz)));
    out.offDb = a.offDb + u * (b.offDb - a.offDb);
    return out;
}

double OverdrivePedal::driveLfCornerHz(double drive01) noexcept {
    const double d = std::clamp(drive01, 0.0, 1.0);
    return std::max(kDriveLfMinHz, kDriveLfHz * std::pow(1.0 - d, kDriveLfPow));
}

void OverdrivePedal::designTone(double tone01) {
    const ToneLaw law = toneLaw(tone01);
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        for (int i = 0; i < kToneBands; ++i)
            toneBand_[ci][static_cast<size_t>(i)].setPeak(sampleRate_, kToneBandHz[static_cast<size_t>(i)], kToneBandQ, law.gainDb[i]);
        toneLp_[ci].setLPF1(sampleRate_, law.lpHz);
    }
    toneGain_ = static_cast<float>(std::pow(10.0, law.offDb / 20.0));
    lastToneDesigned_ = tone01;
}

// 07-od-small-signal: a feedback-diode stage with a soft input limiter and
// an independent even component. The gain falls smoothly into the diode knee;
// the weak-signal harmonics are fitted separately from the odd transfer.
// Calibration and residuals: docs/gojira-measurements/v3/iterations/07-od-small-signal.md.
namespace {
constexpr double kSoftDriveGain = 22.8119756;
constexpr double kSoftDriveExponent = 0.90;
constexpr double kSoftFeedback = 704.724952;
constexpr double kSoftDiodeScale = 335747.149;
constexpr double kSoftInputLimit = 0.0500954803;
constexpr double kSoftOutputScale = 0.00302949522;
constexpr float kSoftPreGain = 0.3968259f;
constexpr float kSoftDryGain = 0.203008214f;

double solveFeedbackDiode(double input, double k) noexcept {
    // For input >= 0, k*v + sinh(v) is monotone and convex. Both
    // input/(k+1) and asinh(input) lie at or above its unique root.
    double v = std::min(input / (k + 1.0), std::asinh(input));
    for (int i = 0; i < 16; ++i) {
        const double e = std::exp(v), inv = 1.0 / e;
        const double delta = (k*v + 0.5*(e-inv) - input) / (k + 0.5*(e+inv));
        v -= delta;
        if (delta <= 1.0e-10 * (1.0 + v))
            break;
    }
    return v;
}
}

// The table is built once on prepare(), before audio processing. Piecewise
// spacing resolves the small-signal knee and covers the saturated input range
// without per-sample transcendental functions or audio-thread allocation.
struct OverdriveSoftClipTable {
    static constexpr int kDriveSteps = 128;
    static constexpr int kFineEnd = 1024;
    static constexpr int kMidEnd = kFineEnd + 896;
    static constexpr int kLast = kMidEnd + 960;
    using Row = std::array<std::array<float, 2>, kLast + 1>;
    std::array<Row, kDriveSteps + 1> values{};

    OverdriveSoftClipTable() {
        for (int i = 0; i <= kDriveSteps; ++i) {
            const double position = static_cast<double>(i) / kDriveSteps;
            const double drive = position * position;
            const double gain = 1.0 + kSoftDriveGain * std::pow(drive, kSoftDriveExponent);
            const double k = (kSoftFeedback + 1.0) / gain - 1.0;
            const double asymLogGain = 0.000839519955 * std::pow(1.24396646, drive);
            const double asymLogKnee = 0.0471187033 / std::pow(gain, 1.51585858);
            const double asymBellGain = 0.00877000897 * std::pow(0.36695235, drive);
            const double asymBellKnee = 0.0233017547 / std::pow(gain, 1.22875427);
            for (int j = 0; j <= kLast; ++j) {
                const double x = j <= kFineEnd ? j / 32768.0
                               : j <= kMidEnd ? 0.03125 + (j - kFineEnd) / 4096.0
                                              : 0.25 + (j - kMidEnd) / 256.0;
                const double input = kSoftDiodeScale * kSoftInputLimit * std::tanh(x / kSoftInputLimit);
                const double odd = kSoftOutputScale * solveFeedbackDiode(input, k);
                const double u = std::pow(x / asymLogKnee, 1.63279026);
                const double z = x / asymBellKnee;
                const double z2 = z*z;
                const double z4 = z2*z2;
                const double even = asymLogGain * (std::log1p(u) - std::log1p(u / 11633.1059))
                                  + asymBellGain * z4 / (1.0 + z4);
                values[static_cast<size_t>(i)][static_cast<size_t>(j)] = {
                    static_cast<float>(odd + even), static_cast<float>(-odd + even)
                };
            }
        }
    }

    float process(float input, float drive) const noexcept {
        const float x = std::abs(input);
        const float position = x <= 0.03125f ? x * 32768.0f
                             : x <= 0.25f ? kFineEnd + (x - 0.03125f) * 4096.0f
                                          : kMidEnd + (x - 0.25f) * 256.0f;
        const float bounded = std::min(position, static_cast<float>(kLast));
        const int j = std::min(static_cast<int>(bounded), kLast - 1);
        const int i = std::min(static_cast<int>(drive), kDriveSteps - 1);
        const size_t polarity = input < 0.0f ? 1u : 0u;
        const auto& lower = values[static_cast<size_t>(i)];
        const auto& upper = values[static_cast<size_t>(i + 1)];
        const float frac = bounded - static_cast<float>(j);
        const size_t index = static_cast<size_t>(j);
        const float a = lower[index][polarity] + frac * (lower[index + 1][polarity] - lower[index][polarity]);
        const float b = upper[index][polarity] + frac * (upper[index + 1][polarity] - upper[index][polarity]);
        return a + (drive - static_cast<float>(i)) * (b - a);
    }
};

void OverdrivePedal::designPre(Law law) {
    const bool soft = law == Law::feedback;
    for (size_t ci = 0; ci < 2; ++ci) {
        preHpf_[ci].setHPF1(sampleRate_, soft ? 239.138668 : kOdHpfHz);
        midHump_[ci].setPeak(sampleRate_, soft ? 1717.75128 : 740.0,
                            soft ? 0.263133462 : 0.9, soft ? 5.71142575 : kOdHumpDb);
        if (soft) {
            preShelf_[ci].setHighShelf(sampleRate_, 4658.37443, 0.59924477, 3.96160986);
            preBell_[ci].setPeak(sampleRate_, 218.716978, 2.99915875, 0.99961857);
            dryHp_[ci].setHPF1(sampleRate_, 52.5541249);
            dryBell_[ci].setPeak(sampleRate_, 227.401236, 0.7, 0.831771432);
            commonBell_[ci].setPeak(sampleRate_, 1172.96189, 0.7, 0.534260798);
        }
    }
}

void OverdrivePedal::prepare(double sampleRate) {
    static const OverdriveSoftClipTable table;
    softClipTable_ = &table;
    sampleRate_ = std::max(8000.0, sampleRate);
    smoothCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.015));
    subSmoothCoef_ = 1.0 - std::exp(-static_cast<double>(kSubBlock) / (sampleRate_ * 0.015));
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        // 1st-order HPF (V2 small-signal: 110/220 Hz are −11.8/−6.2 dB below 1 kHz ≈ 6 dB/oct, fc ≈ 380–420 Hz).
        // Was 2nd-order 520 Hz: its ~130° phase at 200 Hz cancelled the 0.22 dry blend (notch −17…−32 dB at 110–220 Hz).
        preHpf_[ci].setHPF1(sampleRate_, kOdHpfHz);
        midHump_[ci].setPeak(sampleRate_, 740.0, 0.9, kOdHumpDb);
        postLpf_[ci].setLPF(sampleRate_, 4200.0, 0.707);
        wetDcBlock_[ci].setHPF1(sampleRate_, 7.0);   // S4Drive dc_offset_dbc (fixes/pedal-rust-cab.md)
        driveLf_[ci].setHPF1(sampleRate_, kDriveLfHz);
    }
    designPre(lastLaw_);
    reset();
}

void OverdrivePedal::reset() {
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        preShelf_[ci].reset();
        preBell_[ci].reset();
        dryHp_[ci].reset();
        dryBell_[ci].reset();
        commonBell_[ci].reset();
        preHpf_[ci].reset();
        midHump_[ci].reset();
        postLpf_[ci].reset();
        driveLf_[ci].reset();
        for (auto& b : toneBand_[ci])
            b.reset();
        toneLp_[ci].reset();
        wetDcBlock_[ci].reset();
        os_[ci].reset();
        dryDelay_[ci].fill(0.0f);
    }
    lastLpfHz_ = -1.0;
    lastToneDesigned_ = -1.0;
    lastDriveLfHz_ = -1.0;
    snapSmooth_ = true;
}

void OverdrivePedal::process(juce::AudioBuffer<float>& buffer, bool enabled, float drive, float tone, float level, Law law) {
    if (!enabled) {
        if (wasEnabled_) {
            reset();
            wasEnabled_ = false;
        }
        return;
    }
    wasEnabled_ = true;

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    const bool legacyTone = law == Law::legacy;
    const bool soft = law == Law::feedback;
    if (law != lastLaw_) {
        const bool changedClipper = soft || lastLaw_ == Law::feedback;
        lastLaw_ = law;
        if (changedClipper) {
            designPre(law);
            reset();
        }
        for (int c = 0; c < 2; ++c) {
            const auto ci = static_cast<size_t>(c);
            postLpf_[ci].reset();
            driveLf_[ci].reset();
            for (auto& b : toneBand_[ci])
                b.reset();
            toneLp_[ci].reset();
        }
        lastLpfHz_ = -1.0;
        lastToneDesigned_ = -1.0;
        lastDriveLfHz_ = -1.0;
        snapSmooth_ = true;
    }

    // Small-signal wet gain (V2 pedal_17 @ 1 kHz, −60 dBFS, Level 50 %: Dist 0/25/50/100 % ≈ 0/+17/+21/+23 dB):
    // g = 1 + kOdDriveK·dist^kOdDriveP. The clipper ceiling is kOdCeil (saturated wet ≈ −30 dBFS RMS at Level 50 %),
    // the dry blend (≈ −13 dB) passes on top of it, as in the reference (output keeps rising ~0.7 dB/dB above the knee).
    const float drive01 = std::clamp(drive, 0.0f, 1.0f);
    const float targetDriveGain = soft ? std::sqrt(drive01) * OverdriveSoftClipTable::kDriveSteps
                                       : 1.0f + kOdDriveK * std::pow(drive01, kOdDriveP);
    const double targetLpfHz = 1600.0 + std::clamp(static_cast<double>(tone), 0.0, 1.0) * 6200.0;
    // Reference Level law: linear in amplitude (25/50/75/100% -> 0 / +6.0 / +9.5 / +12.0 dB)
    constexpr float kOdMaxGain = 2.0f;
    const float targetOutLevel = std::clamp(level, 0.0f, 1.0f) * kOdMaxGain;

    if (snapSmooth_) {
        smoothDriveGain_ = targetDriveGain;
        smoothOutLevel_ = targetOutLevel;
        curLpfHz_ = targetLpfHz;
        curTone_ = std::clamp(static_cast<double>(tone), 0.0, 1.0);
        curDrive01_ = std::clamp(static_cast<double>(drive), 0.0, 1.0);
        snapSmooth_ = false;
    }
    const double targetTone = std::clamp(static_cast<double>(tone), 0.0, 1.0);
    const double targetDrive01 = std::clamp(static_cast<double>(drive), 0.0, 1.0);

    // Asymmetric diode soft-clipper bias (reference H2 ≈ -32.4 dBc, H3 ≈ -38.6 dBc @ Dist 50%)
    constexpr float kOdBias = 0.08f;
    const float biasOffset = std::tanh(kOdBias);
    const double targetLogHz = std::log(targetLpfHz);

    for (int pos = 0; pos < numSamples; pos += kSubBlock) {
        const int blockEnd = std::min(pos + kSubBlock, numSamples);
        const double curLogHz = std::log(curLpfHz_);
        if (legacyTone) {
            curLpfHz_ = std::exp(curLogHz + subSmoothCoef_ * (targetLogHz - curLogHz));
            if (lastLpfHz_ < 0.0 || std::abs(curLpfHz_ - lastLpfHz_) > 0.5) {
                for (int c = 0; c < 2; ++c)
                    postLpf_[static_cast<size_t>(c)].setLPF(sampleRate_, curLpfHz_, 0.707);
                lastLpfHz_ = curLpfHz_;
            }
        } else {
            curTone_ += subSmoothCoef_ * (targetTone - curTone_);
            if (lastToneDesigned_ < 0.0 || std::abs(curTone_ - lastToneDesigned_) > 2.0e-4)
                designTone(curTone_);
            curDrive01_ += subSmoothCoef_ * (targetDrive01 - curDrive01_);
            const double lfHz = soft ? std::max(0.5, 58.5444057 * std::pow(1.0 - curDrive01_, 2.48161599))
                                     : driveLfCornerHz(curDrive01_);
            if (lastDriveLfHz_ < 0.0 || std::abs(lfHz - lastDriveLfHz_) > 0.02) {
                for (auto& f : driveLf_)
                    f.setHPF1(sampleRate_, lfHz);
                lastDriveLfHz_ = lfHz;
            }
        }

        const float startDrive = smoothDriveGain_;
        const float startLevel = smoothOutLevel_;
        for (int c = 0; c < numCh; ++c) {
            const auto ci = static_cast<size_t>(c);
            auto& hpf = preHpf_[ci];
            auto& lfHp = driveLf_[ci];
            auto& mid = midHump_[ci];
            auto& lpf = postLpf_[ci];
            auto& bands = toneBand_[ci];
            auto& tlp = toneLp_[ci];
            auto& os = os_[ci];
            auto& dd = dryDelay_[ci];

            float drv = startDrive;
            float lvl = startLevel;
            float* ptr = buffer.getWritePointer(c);
            for (int i = pos; i < blockEnd; ++i) {
                drv += smoothCoef_ * (targetDriveGain - drv);
                lvl += smoothCoef_ * (targetOutLevel - lvl);

                const float dry = ptr[i];
                // 4.5-sample dry delay to match Oversampler4x DC group delay (~4.488 samples @ 1x)
                const float delayedDry = soft ? (9.0f * (dd[3] + dd[4]) - (dd[2] + dd[5])) * (1.0f / 16.0f)
                                              : 0.5f * (dd[3] + dd[4]);
                dd[5] = dd[4];
                dd[4] = dd[3];
                dd[3] = dd[2];
                dd[2] = dd[1];
                dd[1] = dd[0];
                dd[0] = soft ? static_cast<float>(dryBell_[ci].process(dryHp_[ci].process(static_cast<double>(dry)))) : dry;

                double pre = hpf.process(static_cast<double>(dry));
                if (!legacyTone)
                    pre = lfHp.process(pre);   // v3 07-od-drive-lf: Drive-dependent extra pole of the wet path (Drive 0: 27 Hz)
                pre = mid.process(pre);
                if (soft)
                    pre = preBell_[ci].process(preShelf_[ci].process(pre)) * static_cast<double>(kSoftPreGain);
                const float s = static_cast<float>(pre);

                // 4x polyphase elliptic half-band oversampling around asymmetric diode clipper (zero allocations)
                float u0, u1, u2, u3;
                os.upsample(s, u0, u1, u2, u3);
                double y0;
                if (soft) {
                    const float c0 = softClipTable_->process(u0, drv);
                    const float c1 = softClipTable_->process(u1, drv);
                    const float c2 = softClipTable_->process(u2, drv);
                    const float c3 = softClipTable_->process(u3, drv);
                    y0 = wetDcBlock_[ci].process(static_cast<double>(os.downsample(c0, c1, c2, c3)));
                } else {
                    const float g = drv * kOdInvCeil;
                    const float c0 = std::tanh(u0 * g + kOdBias) - biasOffset;
                    const float c1 = std::tanh(u1 * g + kOdBias) - biasOffset;
                    const float c2 = std::tanh(u2 * g + kOdBias) - biasOffset;
                    const float c3 = std::tanh(u3 * g + kOdBias) - biasOffset;
                    y0 = wetDcBlock_[ci].process(static_cast<double>(os.downsample(c0, c1, c2, c3) * kOdCeil));
                }
                double out = y0 + static_cast<double>(delayedDry * (soft ? kSoftDryGain : kOdDry));
                if (soft)
                    out = commonBell_[ci].process(out);
                if (legacyTone) {
                    out = lpf.process(out) * static_cast<double>(lvl);
                } else {
                    for (auto& b : bands)
                        out = b.process(out);
                    out = tlp.process(out) * static_cast<double>(toneGain_ * lvl);
                }
                ptr[i] = static_cast<float>(out);
            }
            if (c == numCh - 1) {
                smoothDriveGain_ = drv;
                smoothOutLevel_ = lvl;
            }
        }
    }
}

// ============================================================================
// 3. DistortionPedal (DRT)
// ============================================================================

void DistortionPedal::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    smoothCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.015));
    subSmoothCoef_ = 1.0 - std::exp(-static_cast<double>(kSubBlock) / (sampleRate_ * 0.015));
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        postFilter_[ci].setLPF(sampleRate_, 3800.0, 0.75);
    }
    // one-pole high-pass of the RAT gain network 2 (RC/(RC + dt)); network 1 and the input high-pass follow the law
    ratA2_ = 1.0 / (1.0 + 2.0 * 3.14159265358979 * kRatF2Hz / sampleRate_);
    applyLowLaw(lastLegacy_);
    reset();
}

// Low-frequency law of the pedal (v3 07-drt-lf). Legacy (sessions without drtFilterLaw="rc"): input high-pass 80 Hz 2nd order
// (was 140 Hz: V2 pedal_21 Dist 0 has 110 Hz = 220 Hz) and RAT network 1 corner 60.5 Hz, the old sound within its filter roundoff (11-amp-double).
// New: the reference at Dist 0 is flat down to 55 Hz (S3 small signal, 55/110/220 Hz within 0.01 dB after removing a 10 Hz
// 1st-order cut), so the input high-pass is only a 10 Hz 1st-order DC/subsonic block, and the network 1 corner is 115 Hz
// (fit of S3 -60...-36 dBFS at 55/110 Hz, Dist 25...100 %). A 2nd-order biquad at 20-30 Hz in float gives a noise floor
// near -100 dBc and fails the H2 control (even_h2_max_dbc <= -90), the 1st-order one stays at -115 dBc.
void DistortionPedal::applyLowLaw(bool legacy) {
    for (int c = 0; c < 2; ++c) {
        auto& hpf = preHpf_[static_cast<size_t>(c)];
        if (legacy) hpf.setHPF(sampleRate_, kPreHpfLegacyHz, 0.707);
        else hpf.setHPF1(sampleRate_, kPreHpfHz);
    }
    ratA1_ = 1.0 / (1.0 + 2.0 * 3.14159265358979 * (legacy ? kRatF1LegacyHz : kRatF1Hz) / sampleRate_);
}

void DistortionPedal::reset() {
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        preHpf_[ci].reset();
        postFilter_[ci].reset();
        os_[ci].reset();
        lpState_[ci] = 0.0;
        ratHp1X_[ci] = ratHp1Y_[ci] = ratHp2X_[ci] = ratHp2Y_[ci] = 0.0;
        adaaPrev_[ci] = 0.0;
    }
    lastLpfHz_ = -1.0;
    snapSmooth_ = true;
}

double DistortionPedal::filterCutoffHz(double filter01) noexcept {
    const double x = std::clamp(filter01, 0.0, 1.0);
    return 1.0 / (2.0 * 3.14159265358979323846 * (kFilterTau0 + kFilterTauPot * std::pow(x, kFilterTaper)));
}

void DistortionPedal::process(juce::AudioBuffer<float>& buffer, bool enabled, float dist, float filter, float level, bool legacyFilter) {
    if (!enabled) {
        if (wasEnabled_) {
            reset();
            wasEnabled_ = false;
        }
        return;
    }
    wasEnabled_ = true;

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    // V2 pedal_21 (220 Hz, Level 50 %): small-signal gain Dist 0/25/50 % = −19.4/−2.1/+15.1 dB, saturation ceiling
    // −32.5 dBFS RMS for any Dist (was 3 + 32·dist linear and a ceiling ~21 dB higher, fixes/amp-level.md).
    // RAT gain network 1 + R*(Y1 + Y2), R = Rmax*dist (fixes/pedal-rust-cab.md): the reference gain rises with frequency
    // (S3 Dist 50 %, -60 dBFS: 1 kHz was -8 dB, real DI +3...+4.5 dB at 63-250 Hz / -2.5 dB at 1 kHz).
    // Drive is normalised so |gain(220 Hz)| keeps the kDrtDriveDb calibration above.
    const double ratR = kRatRmaxOhm * std::clamp(static_cast<double>(dist), 0.0, 1.0);
    const float targetW1 = static_cast<float>(ratR / kRatR1Ohm);
    const float targetW2 = static_cast<float>(ratR / kRatR2Ohm);
    const float ratNorm = [&] {
        const std::complex<double> j1(0.0, 220.0 / (legacyFilter ? kRatF1LegacyHz : kRatF1Hz)), j2(0.0, 220.0 / kRatF2Hz);
        return static_cast<float>(1.0 / std::abs(1.0 + static_cast<double>(targetW1) * j1 / (1.0 + j1)
                                                    + static_cast<double>(targetW2) * j2 / (1.0 + j2)));
    }();
    const float targetDrive = drtDriveGain(dist) * ratNorm;
    // RAT-style inverted Filter control: 0% -> 9000 Hz (bright), 50% -> ~3286 Hz, 100% -> 1200 Hz (dark)
    const double f = 1.0 - std::clamp(static_cast<double>(filter), 0.0, 1.0);
    const double targetCutHz = legacyFilter ? 1200.0 * std::pow(7.5, f) : filterCutoffHz(static_cast<double>(filter));
    if (legacyFilter != lastLegacy_) {   // law changed (state load): restart the filter from its target, no sweep
        lastLegacy_ = legacyFilter;
        applyLowLaw(legacyFilter);
        lastLpfHz_ = -1.0;
        lpState_ = {};
        for (int c = 0; c < 2; ++c) {
            const auto ci = static_cast<size_t>(c);
            preHpf_[ci].reset();
            ratHp1X_[ci] = ratHp1Y_[ci] = ratHp2X_[ci] = ratHp2Y_[ci] = 0.0;
        }
        curLpfHz_ = targetCutHz;
        for (int c = 0; c < 2; ++c) postFilter_[static_cast<size_t>(c)].reset();
    }
    // Reference Level law: power x^2.54 (25/50/75/100% -> 0 / +15.3 / +24.4 / +30.7 dB)
    constexpr float kDrtMaxGain = 0.1418f; // was 1.6 (+21 dB vs reference at saturation)
    const float targetOutLevel = std::pow(std::clamp(level, 0.0f, 1.0f), 2.54f) * kDrtMaxGain;

    if (snapSmooth_) {
        smoothDrive_ = targetDrive;
        smoothOutLevel_ = targetOutLevel;
        smoothW1_ = targetW1;
        smoothW2_ = targetW2;
        curLpfHz_ = targetCutHz;
        snapSmooth_ = false;
    }

    const double targetLogHz = std::log(targetCutHz);

    for (int pos = 0; pos < numSamples; pos += kSubBlock) {
        const int blockEnd = std::min(pos + kSubBlock, numSamples);
        const double curLogHz = std::log(curLpfHz_);
        curLpfHz_ = std::exp(curLogHz + subSmoothCoef_ * (targetLogHz - curLogHz));
        if (lastLpfHz_ < 0.0 || std::abs(curLpfHz_ - lastLpfHz_) > 0.5) {
            if (legacyFilter) {
                for (int c = 0; c < 2; ++c)
                    postFilter_[static_cast<size_t>(c)].setLPF(sampleRate_, curLpfHz_, 0.8);
            } else {   // TPT 1-pole at 4x: G = g / (1 + g), g = tan(pi fc / fs4); fc <= ~25 kHz stays far below fs4/2
                const double g = std::tan(3.14159265358979323846 * std::min(curLpfHz_, 0.45 * 4.0 * sampleRate_) / (4.0 * sampleRate_));
                rcG_ = g / (1.0 + g);
            }
            lastLpfHz_ = curLpfHz_;
        }

        const float startDrive = smoothDrive_;
        const float startLevel = smoothOutLevel_;
        const float startW1 = smoothW1_, startW2 = smoothW2_;
        for (int c = 0; c < numCh; ++c) {
            const auto ci = static_cast<size_t>(c);
            auto& hpf = preHpf_[ci];
            auto& flt = postFilter_[ci];
            auto& os = os_[ci];
            double lpS = lpState_[ci];

            float drv = startDrive;
            float lvl = startLevel;
            float w1 = startW1, w2 = startW2;
            double h1x = ratHp1X_[ci], h1y = ratHp1Y_[ci], h2x = ratHp2X_[ci], h2y = ratHp2Y_[ci];
            float* ptr = buffer.getWritePointer(c);
            for (int i = pos; i < blockEnd; ++i) {
                drv += smoothCoef_ * (targetDrive - drv);
                lvl += smoothCoef_ * (targetOutLevel - lvl);
                w1 += smoothCoef_ * (targetW1 - w1);
                w2 += smoothCoef_ * (targetW2 - w2);

                const double xin = hpf.process(static_cast<double>(ptr[i]));
                h1y = ratA1_ * (h1y + xin - h1x);
                h2y = ratA2_ * (h2y + xin - h2x);
                h1x = h2x = xin;
                const float s = static_cast<float>((xin + static_cast<double>(w1) * h1y + static_cast<double>(w2) * h2y) * static_cast<double>(drv));

                // 4x polyphase elliptic half-band oversampling around smooth symmetric silicon clipper (zero allocations)
                float u0, u1, u2, u3;
                os.upsample(s, u0, u1, u2, u3);
                // 1st-order antiderivative anti-aliasing (ADAA) of tanh at the 4x rate: Dist 0.5-1 aliasing was
                // +7...+27 dB above the reference (S4Drive, fixes/pedal-rust-cab.md). Odd -> stays strictly symmetric.
                double& xp = adaaPrev_[ci];
                auto adaa = [&xp](float u) noexcept {
                    const double x = 1.35 * static_cast<double>(u);
                    const double dx = x - xp;
                    double y;
                    if (std::abs(dx) > 1.0e-4) {
                        auto F = [](double v) { const double a = std::abs(v); return a + std::log1p(std::exp(-2.0 * a)) - 0.69314718055994531; };
                        y = (F(x) - F(xp)) / dx;
                    } else {
                        y = std::tanh(0.5 * (x + xp));
                    }
                    xp = x;
                    return static_cast<float>(y);
                };
                const float c0 = adaa(u0);
                const float c1 = adaa(u1);
                const float c2 = adaa(u2);
                const float c3 = adaa(u3);
                if (legacyFilter) {
                    ptr[i] = static_cast<float>(flt.process(static_cast<double>(os.downsample(c0, c1, c2, c3)))) * lvl;
                } else {
                    // RAT RC low-pass (1st order) at the 4x rate, before the half-band decimation
                    auto rc = [&](float x) noexcept {
                        const double v = (static_cast<double>(x) - lpS) * rcG_;
                        const double y = v + lpS;
                        lpS = y + v;
                        return static_cast<float>(y);
                    };
                    const float d0 = rc(c0), d1 = rc(c1), d2 = rc(c2), d3 = rc(c3);
                    ptr[i] = os.downsample(d0, d1, d2, d3) * lvl;
                }
            }
            lpState_[ci] = lpS;
            ratHp1X_[ci] = h1x; ratHp1Y_[ci] = h1y; ratHp2X_[ci] = h2x; ratHp2Y_[ci] = h2y;
            if (c == numCh - 1) {
                smoothDrive_ = drv;
                smoothOutLevel_ = lvl;
                smoothW1_ = w1;
                smoothW2_ = w2;
            }
        }
    }
}

// ============================================================================
// 4. PhaserPedal (PHSR - 4-stage All-Pass)
// ============================================================================

void PhaserPedal::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    smoothCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.015));
    hpCoef_ = std::exp(-kTwoPi * kLoopHpHz / static_cast<float>(sampleRate_));
    lpCoef_ = std::exp(-kTwoPi * std::min(kLoopLpHz, static_cast<float>(sampleRate_ * 0.45)) / static_cast<float>(sampleRate_));
    reset();
}

void PhaserPedal::reset() {
    phase_ = 0.0f;
    snapSmooth_ = true;
    for (auto& ch : apZ_) ch.fill(0.0f);
    hpX_.fill(0.0f);
    hpY_.fill(0.0f);
    lpY_.fill(0.0f);
}

void PhaserPedal::process(juce::AudioBuffer<float>& buffer, bool enabled, float rateHz, float depth, float feedback, float mix) {
    if (!enabled) {
        if (wasEnabled_) {
            reset();
            wasEnabled_ = false;
        }
        return;
    }
    wasEnabled_ = true;

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    const float targetRateHz = std::clamp(rateHz, kMinRateHz, kMaxRateHz);
    const float targetDepth = std::clamp(depth, 0.0f, 1.0f);
    const float targetFb = std::clamp(feedback, 0.0f, 0.85f) * kFbScale;
    const float targetMix = std::clamp(mix, 0.0f, 1.0f);
    const float invSr = 1.0f / static_cast<float>(sampleRate_);
    const float maxSectionHz = static_cast<float>(sampleRate_ * 0.45);
    const float hpC = hpCoef_;
    const float lpC = lpCoef_;

    if (snapSmooth_) {
        smoothRateHz_ = targetRateHz;
        smoothDepth_ = targetDepth;
        smoothFeedback_ = targetFb;
        smoothMix_ = targetMix;
        snapSmooth_ = false;
    }

    for (int i = 0; i < numSamples; ++i) {
        smoothRateHz_ += smoothCoef_ * (targetRateHz - smoothRateHz_);
        smoothDepth_ += smoothCoef_ * (targetDepth - smoothDepth_);
        smoothFeedback_ += smoothCoef_ * (targetFb - smoothFeedback_);
        smoothMix_ += smoothCoef_ * (targetMix - smoothMix_);

        // Skewed log-sine LFO of the reference; depth tapers with Rate (sweep narrows towards 10 Hz)
        const float rr = smoothRateHz_ * (1.0f / kTaperHz);
        const float taper = 1.0f / (1.0f + rr * rr);
        const float lfo = kLfoAmpLn * std::sin(phase_) + kLfoH2Ln * std::sin(2.0f * phase_);
        phase_ += kTwoPi * smoothRateHz_ * invSr;
        if (phase_ >= kTwoPi) phase_ -= kTwoPi;

        const float lnFc = kCenterLn + smoothDepth_ * (kTaperShiftLn * (1.0f - taper) + taper * lfo);
        const float fc = std::exp(lnFc);

        // Two 2nd-order all-pass sections (RBJ), shared by both channels (dual-mono)
        float a1[2], a2[2];
        const float sectionHz[2] = { fc * (1.0f / kStageSpread), std::min(fc * kStageSpread, maxSectionHz) };
        for (int s = 0; s < 2; ++s) {
            const float w = kTwoPi * sectionHz[s] * invSr;
            const float alpha = std::sin(w) * (0.5f / kStageQ);
            const float inv = 1.0f / (1.0f + alpha);
            a1[s] = -2.0f * std::cos(w) * inv;
            a2[s] = (1.0f - alpha) * inv;
        }

        const float gDry = 1.0f - (1.0f - kDryAtFullMix) * smoothMix_;
        const float gWet = kWetAtFullMix * smoothMix_;

        for (int c = 0; c < numCh; ++c) {
            const auto ch = static_cast<size_t>(c);
            float* ptr = buffer.getWritePointer(c);
            const float dry = ptr[i];
            float y = dry + smoothFeedback_ * std::tanh(lpY_[ch]);
            auto& z = apZ_[ch];
            // H(z) = (a2 + a1 z^-1 + z^-2) / (1 + a1 z^-1 + a2 z^-2), TDF-II
            for (int s = 0; s < 2; ++s) {
                const size_t k = static_cast<size_t>(2 * s);
                const float out = a2[s] * y + z[k];
                z[k] = a1[s] * (y - out) + z[k + 1];
                z[k + 1] = y - a2[s] * out;
                y = out;
            }
            // HP + LP inside the loop; wet = loop output
            const float hp = hpC * (hpY_[ch] + y - hpX_[ch]);
            hpX_[ch] = y;
            hpY_[ch] = hp;
            lpY_[ch] = (1.0f - lpC) * hp + lpC * lpY_[ch];
            ptr[i] = gDry * dry + gWet * lpY_[ch];
        }
    }
}

// ============================================================================
// 5. ChorusPedal (CHR - Stereo Analog BBD Chorus)
// ============================================================================

void ChorusPedal::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    smoothCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.015));
    int needed = static_cast<int>(sampleRate_ * 0.06) + 32;
    int sz = 1;
    while (sz < needed) sz <<= 1;
    mask_ = sz - 1;
    for (auto& dl : delayLine_) dl.assign(static_cast<size_t>(sz), 0.0f);
    reset();
}

void ChorusPedal::reset() {
    phase_ = 0.0f;
    writePos_ = 0;
    snapSmooth_ = true;
    for (auto& dl : delayLine_) std::fill(dl.begin(), dl.end(), 0.0f);
}

void ChorusPedal::process(juce::AudioBuffer<float>& buffer, bool enabled, float rateHz, float depth, float feedback, float mix) {
    if (!enabled) {
        if (wasEnabled_) {
            reset();
            wasEnabled_ = false;
        }
        return;
    }
    wasEnabled_ = true;

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    const float targetRateHz = std::clamp(rateHz, kMinRateHz, kMaxRateHz);
    const float targetDepth = std::clamp(depth, 0.0f, 1.0f);
    const float targetFb = std::clamp(feedback, 0.0f, kMaxFeedback);
    const float targetMix = std::clamp(mix, 0.0f, 1.0f);
    const float sr = static_cast<float>(sampleRate_);
    const float invSr = 1.0f / sr;
    const float msToSmp = 0.001f * sr;

    if (snapSmooth_) {
        smoothRateHz_ = targetRateHz;
        smoothDepth_ = targetDepth;
        smoothFeedback_ = targetFb;
        smoothMix_ = targetMix;
        snapSmooth_ = false;
    }

    for (int i = 0; i < numSamples; ++i) {
        smoothRateHz_ += smoothCoef_ * (targetRateHz - smoothRateHz_);
        smoothDepth_ += smoothCoef_ * (targetDepth - smoothDepth_);
        smoothFeedback_ += smoothCoef_ * (targetFb - smoothFeedback_);
        smoothMix_ += smoothCoef_ * (targetMix - smoothMix_);

        const float inc = kTwoPi * smoothRateHz_ * invSr;
        const float lfoL = std::sin(phase_);
        const float lfoR = std::sin(phase_ + 1.5707963f); // 90 deg stereo spread (preserved)
        phase_ += inc;
        if (phase_ >= kTwoPi) phase_ -= kTwoPi;

        const float d = smoothDepth_;
        const float baseDelayMs = 1.5f + 3.5f * d;                       // 1.5..5.0 ms (3.25 ms @ 50%)
        const float depthCurve  = d / (0.35f + 0.65f * d);               // 0 @ 0%, 0.741 @ 50%, 1.0 @ 100%
        const float rateRatio   = smoothRateHz_ * (1.0f / kRateTaperHz);
        const float rateTaper   = 1.0f / (1.0f + rateRatio * rateRatio); // caps Doppler pitch shift at high rates
        const float modRangeMs  = 3.0f * depthCurve * rateTaper;
        const float dL = std::max(2.0f, (baseDelayMs + lfoL * modRangeMs) * msToSmp);
        const float dR = std::max(2.0f, (baseDelayMs + lfoR * modRangeMs) * msToSmp);
        // Wet level vs Feedback: +0.6 dB * (fb/0.70)^4 (CHR Fb 100%: wet/dry -1.03 dB -> ~-0.4 dB of V2)
        const float fbNorm = smoothFeedback_ * (1.0f / 0.70f);
        const float fbNorm2 = fbNorm * fbNorm;
        const float wetGain = kWetMaxGain * smoothMix_ * (1.0f + 0.072f * fbNorm2 * fbNorm2);

        for (int c = 0; c < numCh; ++c) {
            float* ptr = buffer.getWritePointer(c);
            auto& dl = delayLine_[static_cast<size_t>(c)];
            const float dry = ptr[i];
            const float wet = cubicDelay(dl, writePos_, mask_, c == 0 ? dL : dR);
            // Inverted feedback loop with soft ceiling above |1.0| (linear on normal signals, stable at max fb)
            const float fbIn = dry - wet * smoothFeedback_;
            const float fbAbs = std::abs(fbIn);
            dl[static_cast<size_t>(writePos_)] = (fbAbs <= 1.0f)
                ? fbIn
                : std::copysign(1.0f + std::tanh(fbAbs - 1.0f), fbIn);
            // Constant unity dry + linear inverted wet gain (matches V2 Mix law)
            ptr[i] = dry - wet * wetGain;
        }
        writePos_ = (writePos_ + 1) & mask_;
    }
}

// ============================================================================
// 6. GraphicEQ9 (Classic Constant-Q / API 560 Proportional-Q / SSL 4000-G)
// ============================================================================

void GraphicEQ9::TptSvf::setBell(double sr, double freq, double q, double gainDb) noexcept {
    const double fc = std::clamp(freq, 15.0, sr * 0.485);
    const double A = std::pow(10.0, gainDb / 40.0);
    g = std::tan(kPi * fc / sr);
    invG = 1.0 / std::max(g, 1e-9);
    k = 1.0 / std::max(q * A, 1e-4);
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    m0 = 1.0;
    m1 = k * (A * A - 1.0);
    m2 = 0.0;
}

void GraphicEQ9::TptSvf::setLowShelf(double sr, double freq, double q, double gainDb) noexcept {
    const double fc = std::clamp(freq, 15.0, sr * 0.485);
    const double A = std::pow(10.0, gainDb / 40.0);
    g = std::tan(kPi * fc / sr) / std::sqrt(A);
    invG = 1.0 / std::max(g, 1e-9);
    k = 1.0 / std::max(q, 0.2);
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    m0 = 1.0;
    m1 = k * (A - 1.0);
    m2 = A * A - 1.0;
}

void GraphicEQ9::TptSvf::setHighShelf(double sr, double freq, double q, double gainDb) noexcept {
    const double fc = std::clamp(freq, 200.0, sr * 0.485);
    const double A = std::pow(10.0, gainDb / 40.0);
    g = std::tan(kPi * fc / sr) * std::sqrt(A);
    invG = 1.0 / std::max(g, 1e-9);
    k = 1.0 / std::max(q, 0.2);
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    m0 = A * A;
    m1 = k * (1.0 - A) * A;
    m2 = 1.0 - A * A;
}

void GraphicEQ9::TptSvf::setHPF(double sr, double freq, double q) noexcept {
    const double fc = std::clamp(freq, 15.0, sr * 0.485);
    g = std::tan(kPi * fc / sr);
    invG = 1.0 / std::max(g, 1e-9);
    k = 1.0 / std::max(q, 0.2);
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    m0 = 1.0;
    m1 = -k;
    m2 = -1.0;
}

void GraphicEQ9::TptSvf::setLPF(double sr, double freq, double q) noexcept {
    const double fc = std::clamp(freq, 40.0, sr * 0.485);
    g = std::tan(kPi * fc / sr);
    invG = 1.0 / std::max(g, 1e-9);
    k = 1.0 / std::max(q, 0.2);
    a1 = 1.0 / (1.0 + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    m0 = 0.0;
    m1 = 0.0;
    m2 = 1.0;
}

void GraphicEQ9::TptOnePole::setCutoff(double sr, double freq) noexcept {
    const double fc = std::clamp(freq, 5.0, sr * 0.485);
    g = std::tan(kPi * fc / sr);
    invG = 1.0 / std::max(g, 1e-9);
    a = g / (1.0 + g);
}

void GraphicEQ9::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    // one-pole smoothing of gains/frequencies, applied once per kSubBlock samples, tau = 15 ms
    smoothCoef_ = 1.0f - std::exp(-static_cast<float>(kSubBlock) / static_cast<float>(sampleRate_ * 0.015));
    mixStep_ = 1.0f / static_cast<float>(sampleRate_ * 0.005);   // 5 ms crossfade

    const double sr2 = sampleRate_ * 2.0;
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        apiLpf_[ci].setCutoff(sr2, 1800.0);
        sslHpf_[ci].setCutoff(sr2, 140.0);
        sslLpf_[ci].setCutoff(sr2, 4500.0);
        dcBlock_[ci].setCutoff(sampleRate_, 7.0);
    }
    reset();
}

void GraphicEQ9::resetAnalogState() noexcept {
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        os_[ci].reset();
        apiLpf_[ci].reset();
        sslHpf_[ci].reset();
        sslLpf_[ci].reset();
        dcBlock_[ci].reset();
        dryDelay2_[ci].fill(0.0f);
    }
    wasAnalogActive_ = false;
}

void GraphicEQ9::reset() {
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        for (auto& b : bands_[ci]) b.reset();
        hpf_[ci].reset();
        hpf1_[ci].reset();
        lpf_[ci].reset();
    }
    resetAnalogState();
    bandActive_.fill(false);
    hpfActive_ = lpfActive_ = false;
    hpfMix_ = lpfMix_ = hpf1Mix_ = analogMix_ = 0.0f;
    coefHpf_ = coefLpf_ = -1.0f;
    subPos_ = 0;
    snap_ = true;
}

double GraphicEQ9::getEffectiveQ(int band, double gainDb, EqMode mode) noexcept {
    const double absG = std::clamp(std::abs(gainDb), 0.0, 12.0);
    const bool isShelf = (band <= 0 || band >= kNumBands - 1);

    switch (mode) {
        case EqMode::Classic:
            return isShelf ? kQ : kClassicQ;

        case EqMode::Api:
            return isShelf ? kQ : kApiBaseQ * std::pow(10.0, absG / 20.0);

        case EqMode::Ssl: {
            if (isShelf)
                return kSslShelfBaseQ + kSslShelfDeltaQ * (absG / 12.0);
            const double t = absG / 12.0;
            const double midW = (band >= 2 && band <= 6) ? kSslMidFocus : 1.0;
            return (kSslBaseQ + kSslMaxDeltaQ * std::pow(t, kSslQExp)) * midW;
        }
    }
    return isShelf ? kQ : kApiBaseQ * std::pow(10.0, absG / 20.0);
}

void GraphicEQ9::designBandFilter(TptSvf& svf, double sampleRate, int band, double gainDb, EqMode mode) noexcept {
    const auto bi = static_cast<size_t>(std::clamp(band, 0, kNumBands - 1));
    const double f = kBandFreqs[bi];
    const double q = getEffectiveQ(band, gainDb, mode);
    if (band == 0)                  svf.setLowShelf(sampleRate, f, q, gainDb);
    else if (band == kNumBands - 1) svf.setHighShelf(sampleRate, f, q, gainDb);
    else                            svf.setBell(sampleRate, f, q, gainDb);
}

void GraphicEQ9::designHpfFilters(TptSvf& hpf2, TptOnePole& hpf1, double sampleRate, double hpfHz, EqMode mode) noexcept {
    const double fc = std::clamp(hpfHz, static_cast<double>(kHpfOffHz), 2000.0);
    if (mode == EqMode::Ssl) {
        hpf2.setHPF(sampleRate, fc, 1.0);   // 3rd-order Butterworth (18 dB/oct) pair: Q=1.0 + 1-pole
        hpf1.setCutoff(sampleRate, fc);
    } else {
        hpf2.setHPF(sampleRate, fc, kQ);    // 2nd-order Butterworth (12 dB/oct)
        hpf1.setCutoff(sampleRate, fc);     // kept warm at fc for click-free mode crossfade
    }
}

void GraphicEQ9::designLpfFilter(TptSvf& lpf2, double sampleRate, double lpfHz, EqMode mode) noexcept {
    const double fc = std::clamp(lpfHz, 200.0, static_cast<double>(kLpfOffHz));
    const double q = (mode == EqMode::Ssl) ? kSslLpfQ : kQ;
    lpf2.setLPF(sampleRate, fc, q);
}

void GraphicEQ9::evaluateResponseDb(double sampleRate,
                                    const std::array<float, kNumBands>& gainsDb,
                                    float hpfHz,
                                    float lpfHz,
                                    const float* freqsHz,
                                    float* outDb,
                                    int numPoints,
                                    EqMode mode) noexcept {
    if (freqsHz == nullptr || outDb == nullptr || numPoints <= 0)
        return;

    const double sr = std::max(8000.0, sampleRate);
    const bool hpfOn = hpfHz > kHpfOffHz;
    const bool lpfOn = lpfHz < kLpfOffHz;
    const bool sslHpf = (mode == EqMode::Ssl) && hpfOn;

    TptSvf hpf2, lpf2;
    TptOnePole hpf1;
    if (hpfOn) designHpfFilters(hpf2, hpf1, sr, static_cast<double>(hpfHz), mode);
    if (lpfOn) designLpfFilter(lpf2, sr, static_cast<double>(lpfHz), mode);

    std::array<TptSvf, kNumBands> bandFilters;
    std::array<bool, kNumBands> active{};
    for (int b = 0; b < kNumBands; ++b) {
        const auto bi = static_cast<size_t>(b);
        const double g = gainsDb[bi];
        if (std::abs(g) <= 0.001)
            continue;
        active[bi] = true;
        designBandFilter(bandFilters[bi], sr, b, g, mode);
    }

    const double piOverSr = kPi / sr;
    const double maxF = sr * 0.495;
    for (int i = 0; i < numPoints; ++i) {
        const double f = std::clamp(static_cast<double>(freqsHz[i]), 1.0, maxF);
        const double tanHalfW = std::tan(piOverSr * f);
        double magSq = 1.0;
        if (hpfOn)  magSq *= hpf2.magnitudeSq(tanHalfW);
        if (sslHpf) magSq *= hpf1.hpfMagnitudeSq(tanHalfW);
        if (lpfOn)  magSq *= lpf2.magnitudeSq(tanHalfW);
        for (int b = 0; b < kNumBands; ++b) {
            const auto bi = static_cast<size_t>(b);
            if (active[bi]) magSq *= bandFilters[bi].magnitudeSq(tanHalfW);
        }
        outDb[i] = static_cast<float>(10.0 * std::log10(std::max(1e-12, magSq)));
    }
}

void GraphicEQ9::setBandCoeffs(int b, EqMode mode) {
    const auto bi = static_cast<size_t>(b);
    const double g = curDb_[bi];
    for (auto& ch : bands_)
        designBandFilter(ch[bi], sampleRate_, b, g, mode);
    coefDb_[bi] = curDb_[bi];
}

void GraphicEQ9::setHpfCoeffs(EqMode mode) {
    // bypassed (<= kHpfOffHz) -> keep filters running at kHpfOffHz behind the crossfade
    coefHpf_ = std::max(curHpf_, kHpfOffHz);
    for (size_t c = 0; c < 2; ++c)
        designHpfFilters(hpf_[c], hpf1_[c], sampleRate_, coefHpf_, mode);
}

void GraphicEQ9::setLpfCoeffs(EqMode mode) {
    coefLpf_ = std::min(curLpf_, kLpfOffHz);
    for (auto& f : lpf_)
        designLpfFilter(f, sampleRate_, coefLpf_, mode);
}

namespace {
inline float softCeiling1p5(float y) noexcept {
    const float ay = std::abs(y);
    if (ay <= 1.5f) return y;
    return std::copysign(1.5f + 0.5f * std::tanh((ay - 1.5f) * 2.0f), y);
}

// API-style warm even+odd transformer saturation (unity small-signal slope at 0)
inline float apiSaturate(float warm) noexcept {
    constexpr float k = 0.45f;
    constexpr float bias = 0.12f;
    static const float tB = std::tanh(k * bias);
    static const float invSlope = 1.0f / (k * (1.0f - tB * tB));
    return (std::tanh(k * (warm + bias)) - tB) * invSlope;
}

// SSL-style symmetric 3rd-harmonic console saturation (unity small-signal slope at 0)
inline float sslSaturate(float mid) noexcept {
    constexpr float k = 0.36f;
    constexpr float invK = 1.0f / k;
    return std::tanh(k * mid) * invK;
}
} // namespace

void GraphicEQ9::process(juce::AudioBuffer<float>& buffer,
                         bool enabled,
                         const std::array<float, kNumBands>& gainsDb,
                         float hpfHz,
                         float lpfHz,
                         EqMode mode,
                         bool analogColor) {
    if (!enabled) {
        if (!snap_) reset();
        return;
    }

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    const float hpfT = std::clamp(hpfHz, 10.0f, 2000.0f);
    const float lpfT = std::clamp(lpfHz, 200.0f, 24000.0f);
    const float analogTarget = (analogColor && mode != EqMode::Classic) ? 1.0f : 0.0f;

    if (snap_) {
        prevDb_ = gainsDb;
        prevHpf_ = hpfT;
        prevLpf_ = lpfT;
        coefMode_ = mode;
        analogMix_ = analogTarget;
    }
    const float invN = 1.0f / static_cast<float>(std::max(1, numSamples));
    const float hpfRatio = hpfT / prevHpf_;
    const float lpfRatio = lpfT / prevLpf_;

    int start = 0;
    while (start < numSamples) {
        const int n = std::min(kSubBlock - subPos_, numSamples - start);

        if (subPos_ == 0) {
            const float frac = std::min(1.0f, static_cast<float>(start + kSubBlock) * invN);
            const float a = snap_ ? 1.0f : smoothCoef_;
            const bool modeChanged = (mode != coefMode_);

            for (int b = 0; b < kNumBands; ++b) {
                const auto bi = static_cast<size_t>(b);
                const float target = (frac >= 1.0f || gainsDb[bi] == prevDb_[bi])
                    ? gainsDb[bi] : prevDb_[bi] + (gainsDb[bi] - prevDb_[bi]) * frac;
                float& cur = curDb_[bi];
                cur += a * (target - cur);
                if (std::abs(target - cur) < 0.005f) cur = target;
                const bool active = std::abs(cur) > 0.001f;
                if (active && !bandActive_[bi])
                    for (auto& ch : bands_) ch[bi].reset();
                bandActive_[bi] = active;
                if (active && (snap_ || modeChanged || cur != coefDb_[bi])) setBandCoeffs(b, mode);
            }

            const float hT = (frac >= 1.0f || hpfRatio == 1.0f) ? hpfT : prevHpf_ * std::pow(hpfRatio, frac);
            const float lT = (frac >= 1.0f || lpfRatio == 1.0f) ? lpfT : prevLpf_ * std::pow(lpfRatio, frac);
            curHpf_ = snap_ ? hT : curHpf_ * std::pow(hT / curHpf_, a);
            if (std::abs(hT / curHpf_ - 1.0f) < 1.0e-3f) curHpf_ = hT;
            curLpf_ = snap_ ? lT : curLpf_ * std::pow(lT / curLpf_, a);
            if (std::abs(lT / curLpf_ - 1.0f) < 1.0e-3f) curLpf_ = lT;
            hpfActive_ = curHpf_ > kHpfOffHz;
            lpfActive_ = curLpf_ < kLpfOffHz;

            if (snap_) {
                hpfMix_ = hpfActive_ ? 1.0f : 0.0f;
                lpfMix_ = lpfActive_ ? 1.0f : 0.0f;
                hpf1Mix_ = (hpfActive_ && mode == EqMode::Ssl) ? 1.0f : 0.0f;
            }
            if (snap_ || modeChanged || std::max(curHpf_, kHpfOffHz) != coefHpf_) setHpfCoeffs(mode);
            if (snap_ || modeChanged || std::min(curLpf_, kLpfOffHz) != coefLpf_) setLpfCoeffs(mode);
            coefMode_ = mode;
            snap_ = false;
        }

        // --- filter
        const float hpMixT  = hpfActive_ ? 1.0f : 0.0f;
        const float hp1MixT = (hpfActive_ && mode == EqMode::Ssl) ? 1.0f : 0.0f;
        const float lpMixT  = lpfActive_ ? 1.0f : 0.0f;
        float hpMixEnd = hpfMix_, hp1MixEnd = hpf1Mix_, lpMixEnd = lpfMix_;
        float anMixEnd = analogMix_;
        const bool runAnalog = (analogTarget > 0.0f || analogMix_ > 0.0f);

        if (!runAnalog && wasAnalogActive_)
            resetAnalogState();

        for (int c = 0; c < numCh; ++c) {
            const auto ci = static_cast<size_t>(c);
            float* ptr = buffer.getWritePointer(c, start);

            // HPF 2nd-order stage (always warm)
            {
                auto& f = hpf_[ci];
                float m = hpfMix_;
                if (m == hpMixT) {
                    if (hpfActive_) for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]);
                    else            for (int i = 0; i < n; ++i) (void) f.process(ptr[i]);
                } else {
                    for (int i = 0; i < n; ++i) {
                        m = (hpMixT > m) ? std::min(hpMixT, m + mixStep_) : std::max(hpMixT, m - mixStep_);
                        const float y = f.process(ptr[i]);
                        ptr[i] += m * (y - ptr[i]);
                    }
                }
                hpMixEnd = m;
            }
            // HPF 3rd-order 1-pole stage (SSL 18 dB/oct, always warm)
            {
                auto& f = hpf1_[ci];
                float m = hpf1Mix_;
                if (m == hp1MixT) {
                    if (hp1MixT > 0.0f) for (int i = 0; i < n; ++i) ptr[i] = f.processHPF(ptr[i]);
                    else                for (int i = 0; i < n; ++i) (void) f.processHPF(ptr[i]);
                } else {
                    for (int i = 0; i < n; ++i) {
                        m = (hp1MixT > m) ? std::min(hp1MixT, m + mixStep_) : std::max(hp1MixT, m - mixStep_);
                        const float y = f.processHPF(ptr[i]);
                        ptr[i] += m * (y - ptr[i]);
                    }
                }
                hp1MixEnd = m;
            }
            // LPF 2nd-order stage (always warm)
            {
                auto& f = lpf_[ci];
                float m = lpfMix_;
                if (m == lpMixT) {
                    if (lpfActive_) for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]);
                    else            for (int i = 0; i < n; ++i) (void) f.process(ptr[i]);
                } else {
                    for (int i = 0; i < n; ++i) {
                        m = (lpMixT > m) ? std::min(lpMixT, m + mixStep_) : std::max(lpMixT, m - mixStep_);
                        const float y = f.process(ptr[i]);
                        ptr[i] += m * (y - ptr[i]);
                    }
                }
                lpMixEnd = m;
            }
            // Active EQ bands
            for (int b = 0; b < kNumBands; ++b) {
                if (!bandActive_[static_cast<size_t>(b)]) continue;
                auto& f = bands_[ci][static_cast<size_t>(b)];
                for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]);
            }

            // Optional 2x-oversampled frequency-weighted analog color stage
            if (runAnalog) {
                wasAnalogActive_ = true;
                auto& os = os_[ci];
                auto& apiLp = apiLpf_[ci];
                auto& sslHp = sslHpf_[ci];
                auto& sslLp = sslLpf_[ci];
                auto& dcb = dcBlock_[ci];
                auto& dd = dryDelay2_[ci];
                float m = analogMix_;
                const bool isApi = (mode == EqMode::Api);

                for (int i = 0; i < n; ++i) {
                    const float x = ptr[i];
                    const float dry2 = dd[1];
                    dd[1] = dd[0];
                    dd[0] = x;

                    float s0 = 0.0f, s1 = 0.0f;
                    os.upsample(x, s0, s1);

                    float y0, y1;
                    if (isApi) {
                        const float w0 = apiLp.processLPF(s0);
                        y0 = softCeiling1p5(apiSaturate(w0) + (s0 - w0));
                        const float w1 = apiLp.processLPF(s1);
                        y1 = softCeiling1p5(apiSaturate(w1) + (s1 - w1));
                    } else {
                        const float mid0 = sslLp.processLPF(sslHp.processHPF(s0));
                        y0 = softCeiling1p5(sslSaturate(mid0) + (s0 - mid0));
                        const float mid1 = sslLp.processLPF(sslHp.processHPF(s1));
                        y1 = softCeiling1p5(sslSaturate(mid1) + (s1 - mid1));
                    }

                    const float wet = dcb.processHPF(os.downsample(y0, y1));
                    if (m == analogTarget) {
                        ptr[i] = (analogTarget > 0.0f) ? wet : dry2;
                    } else {
                        m = (analogTarget > m) ? std::min(analogTarget, m + mixStep_)
                                               : std::max(analogTarget, m - mixStep_);
                        ptr[i] = dry2 + m * (wet - dry2);
                    }
                }
                anMixEnd = m;
            }
        }
        if (numCh > 0) {
            hpfMix_ = hpMixEnd;
            hpf1Mix_ = hp1MixEnd;
            lpfMix_ = lpMixEnd;
            analogMix_ = anMixEnd;
        }
        subPos_ = (subPos_ + n) % kSubBlock;
        start += n;
    }
    prevDb_ = gainsDb;
    prevHpf_ = hpfT;
    prevLpf_ = lpfT;
}

// ============================================================================
// 6b. Api550bEQ — 4-Band Stepped Proportional-Q Parametric EQ
// ============================================================================

double Api550bEQ::bandFreqHz(int band, int idx) noexcept {
    const int i = std::clamp(idx, 0, kNumFreqSteps - 1);
    switch (std::clamp(band, 0, kNumBands - 1)) {
        case 0:  return kLfFreqs[static_cast<size_t>(i)];
        case 1:  return kLmfFreqs[static_cast<size_t>(i)];
        case 2:  return kHmfFreqs[static_cast<size_t>(i)];
        default: return kHfFreqs[static_cast<size_t>(i)];
    }
}

double Api550bEQ::getBellQ(double gainDb) noexcept {
    const double absG = std::clamp(std::abs(gainDb), 0.0, 12.0);
    return 0.52 * std::pow(10.0, absG / 18.0);
}

double Api550bEQ::getShelfQ(double gainDb) noexcept {
    const double absG = std::clamp(std::abs(gainDb), 0.0, 12.0);
    return 0.58 + 0.1271 * (absG / 12.0);
}

void Api550bEQ::designBand(GraphicEQ9::TptSvf& svf, double sr, int band, double freqHz, double gainDb, bool isPeak) noexcept {
    const double fc = std::clamp(freqHz, 15.0, sr * 0.485);
    if (band == 0) {
        if (!isPeak) svf.setLowShelf(sr, fc, getShelfQ(gainDb), gainDb);
        else         svf.setBell(sr, fc, getBellQ(gainDb), gainDb);
    } else if (band == 3) {
        if (!isPeak) svf.setHighShelf(sr, fc, getShelfQ(gainDb), gainDb);
        else         svf.setBell(sr, fc, getBellQ(gainDb), gainDb);
    } else {
        svf.setBell(sr, fc, getBellQ(gainDb), gainDb);
    }
}

void Api550bEQ::evaluateResponseDb(double sampleRate,
                                   const Api550bParams& p,
                                   const float* freqsHz,
                                   float* outDb,
                                   int numPoints) noexcept {
    if (freqsHz == nullptr || outDb == nullptr || numPoints <= 0)
        return;

    const double sr = std::max(8000.0, sampleRate);
    std::array<GraphicEQ9::TptSvf, kNumBands> filters;
    std::array<bool, kNumBands> active{};
    for (int b = 0; b < kNumBands; ++b) {
        const auto bi = static_cast<size_t>(b);
        const double g = p.gainDb[bi];
        if (std::abs(g) <= 0.001)
            continue;
        active[bi] = true;
        const bool isPeak = (b == 0) ? p.lfPeak : (b == 3 ? p.hfPeak : true);
        designBand(filters[bi], sr, b, bandFreqHz(b, p.freqIdx[bi]), g, isPeak);
    }

    GraphicEQ9::TptSvf hpf, lpf;
    if (p.filterOn) {
        hpf.setHPF(sr, kFilterHpfHz, kButterworthQ);
        lpf.setLPF(sr, kFilterLpfHz, kButterworthQ);
    }

    const double piOverSr = kPi / sr;
    const double maxF = sr * 0.495;
    for (int i = 0; i < numPoints; ++i) {
        const double f = std::clamp(static_cast<double>(freqsHz[i]), 1.0, maxF);
        const double tanHalfW = std::tan(piOverSr * f);
        double magSq = 1.0;
        if (p.filterOn) {
            magSq *= hpf.magnitudeSq(tanHalfW);
            magSq *= lpf.magnitudeSq(tanHalfW);
        }
        for (int b = 0; b < kNumBands; ++b) {
            const auto bi = static_cast<size_t>(b);
            if (active[bi]) magSq *= filters[bi].magnitudeSq(tanHalfW);
        }
        outDb[i] = static_cast<float>(10.0 * std::log10(std::max(1e-12, magSq))) + p.outputDb;
    }
}

void Api550bEQ::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    smoothCoef_ = 1.0f - std::exp(-static_cast<float>(kSubBlock) / static_cast<float>(sampleRate_ * 0.015));
    mixStep_ = 1.0f / static_cast<float>(sampleRate_ * 0.005);

    const double sr2 = sampleRate_ * 2.0;
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        filterHpf_[ci].setHPF(sampleRate_, kFilterHpfHz, kButterworthQ);
        filterLpf_[ci].setLPF(sampleRate_, kFilterLpfHz, kButterworthQ);
        apiLpf_[ci].setCutoff(sr2, 1800.0);
        dcBlock_[ci].setCutoff(sampleRate_, 7.0);
    }
    reset();
}

void Api550bEQ::reset() {
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        for (auto& b : bands_[ci]) b.reset();
        filterHpf_[ci].reset();
        filterLpf_[ci].reset();
        os_[ci].reset();
        apiLpf_[ci].reset();
        dcBlock_[ci].reset();
    }
    bandActive_.fill(false);
    filterMix_ = 0.0f;
    curOutGain_ = prevOutGain_ = 1.0f;
    subPos_ = 0;
    snap_ = true;
}

void Api550bEQ::process(juce::AudioBuffer<float>& buffer, bool enabled, const Api550bParams& p) {
    if (!enabled) {
        if (!snap_) reset();
        return;
    }

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    std::array<float, kNumBands> tgtFreq{};
    for (int b = 0; b < kNumBands; ++b)
        tgtFreq[static_cast<size_t>(b)] = static_cast<float>(bandFreqHz(b, p.freqIdx[static_cast<size_t>(b)]));
    const float tgtOutGain = dbToGain(std::clamp(p.outputDb, -12.0f, 12.0f));
    const float filterT = p.filterOn ? 1.0f : 0.0f;

    if (snap_) {
        prevDb_ = p.gainDb;
        curDb_ = p.gainDb;
        prevFreq_ = tgtFreq;
        curFreq_ = tgtFreq;
        prevOutGain_ = tgtOutGain;
        curOutGain_ = tgtOutGain;
        coefLfPeak_ = p.lfPeak;
        coefHfPeak_ = p.hfPeak;
        filterMix_ = filterT;
    }

    const float invN = 1.0f / static_cast<float>(std::max(1, numSamples));
    int start = 0;
    while (start < numSamples) {
        const int n = std::min(kSubBlock - subPos_, numSamples - start);

        if (subPos_ == 0) {
            const float frac = std::min(1.0f, static_cast<float>(start + kSubBlock) * invN);
            const float a = snap_ ? 1.0f : smoothCoef_;
            const bool shapeChanged = (p.lfPeak != coefLfPeak_) || (p.hfPeak != coefHfPeak_);

            for (int b = 0; b < kNumBands; ++b) {
                const auto bi = static_cast<size_t>(b);
                const float gT = (frac >= 1.0f || p.gainDb[bi] == prevDb_[bi])
                    ? p.gainDb[bi] : prevDb_[bi] + (p.gainDb[bi] - prevDb_[bi]) * frac;
                curDb_[bi] += a * (gT - curDb_[bi]);
                if (std::abs(gT - curDb_[bi]) < 0.005f) curDb_[bi] = gT;

                const float fRatio = tgtFreq[bi] / std::max(15.0f, prevFreq_[bi]);
                const float fT = (frac >= 1.0f || fRatio == 1.0f)
                    ? tgtFreq[bi] : prevFreq_[bi] * std::pow(fRatio, frac);
                curFreq_[bi] = snap_ ? fT : curFreq_[bi] * std::pow(fT / std::max(15.0f, curFreq_[bi]), a);
                if (std::abs(fT / std::max(15.0f, curFreq_[bi]) - 1.0f) < 1.0e-3f) curFreq_[bi] = fT;

                const bool active = std::abs(curDb_[bi]) > 0.001f;
                const bool isPeak = (b == 0) ? p.lfPeak : (b == 3 ? p.hfPeak : true);
                if (active && !bandActive_[bi])
                    for (auto& ch : bands_) ch[bi].reset();
                bandActive_[bi] = active;
                if (active && (snap_ || shapeChanged || curDb_[bi] != coefDb_[bi] || curFreq_[bi] != coefFreq_[bi])) {
                    for (auto& ch : bands_)
                        designBand(ch[bi], sampleRate_, b, static_cast<double>(curFreq_[bi]), static_cast<double>(curDb_[bi]), isPeak);
                    coefDb_[bi] = curDb_[bi];
                    coefFreq_[bi] = curFreq_[bi];
                }
            }
            coefLfPeak_ = p.lfPeak;
            coefHfPeak_ = p.hfPeak;

            const float outT = (frac >= 1.0f) ? tgtOutGain : prevOutGain_ + (tgtOutGain - prevOutGain_) * frac;
            curOutGain_ = snap_ ? outT : curOutGain_ + a * (outT - curOutGain_);
            if (std::abs(outT - curOutGain_) < 1.0e-4f) curOutGain_ = outT;
            snap_ = false;
        }

        float fMixEnd = filterMix_;
        for (int c = 0; c < numCh; ++c) {
            const auto ci = static_cast<size_t>(c);
            float* ptr = buffer.getWritePointer(c, start);

            // Bandpass FILTER (50 Hz HPF + 15 kHz LPF), kept warm
            {
                auto& hp = filterHpf_[ci];
                auto& lp = filterLpf_[ci];
                float m = filterMix_;
                if (m == filterT) {
                    if (p.filterOn) {
                        for (int i = 0; i < n; ++i) ptr[i] = lp.process(hp.process(ptr[i]));
                    } else {
                        for (int i = 0; i < n; ++i) (void) lp.process(hp.process(ptr[i]));
                    }
                } else {
                    for (int i = 0; i < n; ++i) {
                        m = (filterT > m) ? std::min(filterT, m + mixStep_) : std::max(filterT, m - mixStep_);
                        const float y = lp.process(hp.process(ptr[i]));
                        ptr[i] += m * (y - ptr[i]);
                    }
                }
                fMixEnd = m;
            }

            // 4 API 550B bands
            for (int b = 0; b < kNumBands; ++b) {
                const auto bi = static_cast<size_t>(b);
                if (!bandActive_[bi]) continue;
                auto& f = bands_[ci][bi];
                for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]);
            }

            // Subtle baked-in 2x-oversampled API 2520 transformer color (unity small-signal slope)
            {
                auto& os = os_[ci];
                auto& apiLp = apiLpf_[ci];
                auto& dcb = dcBlock_[ci];
                for (int i = 0; i < n; ++i) {
                    const float x = ptr[i] * curOutGain_;
                    float s0 = 0.0f, s1 = 0.0f;
                    os.upsample(x, s0, s1);
                    const float w0 = apiLp.processLPF(s0);
                    const float y0 = softCeiling1p5(apiSaturate(w0) + (s0 - w0));
                    const float w1 = apiLp.processLPF(s1);
                    const float y1 = softCeiling1p5(apiSaturate(w1) + (s1 - w1));
                    ptr[i] = dcb.processHPF(os.downsample(y0, y1));
                }
            }
        }
        filterMix_ = fMixEnd;
        subPos_ = (subPos_ + n) % kSubBlock;
        start += n;
    }

    prevDb_ = p.gainDb;
    prevFreq_ = tgtFreq;
    prevOutGain_ = tgtOutGain;
}

// ============================================================================
// 6c. Ssl4000EQ — 4-Band Console EQ (E: 242 Black / G: 292 Pink)
// ============================================================================

double Ssl4000EQ::effectiveLmfFreq(const Ssl4000Params& p) noexcept {
    const double f = std::clamp(static_cast<double>(p.lmfFreqHz), 200.0, 2500.0);
    return (p.isGSeries && p.lmfDiv3) ? (f / 3.0) : f;
}

double Ssl4000EQ::effectiveHmfFreq(const Ssl4000Params& p) noexcept {
    const double f = std::clamp(static_cast<double>(p.hmfFreqHz), 600.0, 7000.0);
    return (p.isGSeries && p.hmfMul3) ? (f * 3.0) : f;
}

double Ssl4000EQ::getMidQ(double qKnob, double gainDb, bool isGSeries) noexcept {
    const double q = std::clamp(qKnob, 0.5, 3.5);
    if (!isGSeries)
        return q;
    const double t = std::clamp(std::abs(gainDb), 0.0, 15.0) / 15.0;
    return q * (0.62 + 0.78 * std::pow(t, 1.15));
}

double Ssl4000EQ::getShelfQ(double gainDb, bool isGSeries) noexcept {
    if (!isGSeries)
        return kButterworthQ;
    const double t = std::clamp(std::abs(gainDb), 0.0, 15.0) / 15.0;
    return 1.05 + 0.30 * t; // G-292 signature overshoot/undershoot shelf
}

void Ssl4000EQ::designLf(GraphicEQ9::TptSvf& svf, double sr, double freqHz, double gainDb, bool isGSeries, bool lfBell) noexcept {
    const double fc = std::clamp(freqHz, 15.0, sr * 0.485);
    if (!isGSeries && lfBell) svf.setBell(sr, fc, 0.90, gainDb);
    else                      svf.setLowShelf(sr, fc, getShelfQ(gainDb, isGSeries), gainDb);
}

void Ssl4000EQ::designHf(GraphicEQ9::TptSvf& svf, double sr, double freqHz, double gainDb, bool isGSeries, bool hfBell) noexcept {
    const double fc = std::clamp(freqHz, 200.0, sr * 0.485);
    if (!isGSeries && hfBell) svf.setBell(sr, fc, 0.90, gainDb);
    else                      svf.setHighShelf(sr, fc, getShelfQ(gainDb, isGSeries), gainDb);
}

void Ssl4000EQ::designMid(GraphicEQ9::TptSvf& svf, double sr, double freqHz, double qKnob, double gainDb, bool isGSeries) noexcept {
    const double fc = std::clamp(freqHz, 15.0, sr * 0.485);
    svf.setBell(sr, fc, getMidQ(qKnob, gainDb, isGSeries), gainDb);
}

void Ssl4000EQ::designHpf(GraphicEQ9::TptSvf& hpf2, GraphicEQ9::TptOnePole& hpf1, double sr, double hpfHz) noexcept {
    const double fc = std::clamp(hpfHz, static_cast<double>(kHpfOffHz), 1000.0);
    hpf2.setHPF(sr, fc, 1.0); // 3rd-order Butterworth 18 dB/oct
    hpf1.setCutoff(sr, fc);
}

void Ssl4000EQ::designLpf(GraphicEQ9::TptSvf& lpf2, double sr, double lpfHz) noexcept {
    const double fc = std::clamp(lpfHz, 1000.0, static_cast<double>(kLpfOffHz));
    lpf2.setLPF(sr, fc, kButterworthQ); // 2nd-order Butterworth 12 dB/oct
}

void Ssl4000EQ::evaluateResponseDb(double sampleRate,
                                   const Ssl4000Params& p,
                                   const float* freqsHz,
                                   float* outDb,
                                   int numPoints) noexcept {
    if (freqsHz == nullptr || outDb == nullptr || numPoints <= 0)
        return;

    const double sr = std::max(8000.0, sampleRate);
    const bool hpfOn = p.hpfHz > kHpfOffHz;
    const bool lpfOn = p.lpfHz < kLpfOffHz;
    const bool lfOn  = std::abs(p.lfGainDb)  > 0.001f;
    const bool lmfOn = std::abs(p.lmfGainDb) > 0.001f;
    const bool hmfOn = std::abs(p.hmfGainDb) > 0.001f;
    const bool hfOn  = std::abs(p.hfGainDb)  > 0.001f;

    GraphicEQ9::TptSvf hpf2, lpf2, lf, lmf, hmf, hf;
    GraphicEQ9::TptOnePole hpf1;
    if (hpfOn) designHpf(hpf2, hpf1, sr, static_cast<double>(p.hpfHz));
    if (lpfOn) designLpf(lpf2, sr, static_cast<double>(p.lpfHz));
    if (lfOn)  designLf(lf, sr, static_cast<double>(p.lfFreqHz), static_cast<double>(p.lfGainDb), p.isGSeries, p.lfBell);
    if (lmfOn) designMid(lmf, sr, effectiveLmfFreq(p), static_cast<double>(p.lmfQ), static_cast<double>(p.lmfGainDb), p.isGSeries);
    if (hmfOn) designMid(hmf, sr, effectiveHmfFreq(p), static_cast<double>(p.hmfQ), static_cast<double>(p.hmfGainDb), p.isGSeries);
    if (hfOn)  designHf(hf, sr, static_cast<double>(p.hfFreqHz), static_cast<double>(p.hfGainDb), p.isGSeries, p.hfBell);

    const double piOverSr = kPi / sr;
    const double maxF = sr * 0.495;
    for (int i = 0; i < numPoints; ++i) {
        const double f = std::clamp(static_cast<double>(freqsHz[i]), 1.0, maxF);
        const double tanHalfW = std::tan(piOverSr * f);
        double magSq = 1.0;
        if (hpfOn) {
            magSq *= hpf2.magnitudeSq(tanHalfW);
            magSq *= hpf1.hpfMagnitudeSq(tanHalfW);
        }
        if (lpfOn) magSq *= lpf2.magnitudeSq(tanHalfW);
        if (lfOn)  magSq *= lf.magnitudeSq(tanHalfW);
        if (lmfOn) magSq *= lmf.magnitudeSq(tanHalfW);
        if (hmfOn) magSq *= hmf.magnitudeSq(tanHalfW);
        if (hfOn)  magSq *= hf.magnitudeSq(tanHalfW);
        outDb[i] = static_cast<float>(10.0 * std::log10(std::max(1e-12, magSq)));
    }
}

void Ssl4000EQ::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    smoothCoef_ = 1.0f - std::exp(-static_cast<float>(kSubBlock) / static_cast<float>(sampleRate_ * 0.015));
    mixStep_ = 1.0f / static_cast<float>(sampleRate_ * 0.005);

    const double sr2 = sampleRate_ * 2.0;
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        sslHpf_[ci].setCutoff(sr2, 140.0);
        sslLpf_[ci].setCutoff(sr2, 4500.0);
        dcBlock_[ci].setCutoff(sampleRate_, 7.0);
    }
    reset();
}

void Ssl4000EQ::reset() {
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        lf_[ci].reset();
        lmf_[ci].reset();
        hmf_[ci].reset();
        hf_[ci].reset();
        hpf2_[ci].reset();
        hpf1_[ci].reset();
        lpf2_[ci].reset();
        os_[ci].reset();
        sslHpf_[ci].reset();
        sslLpf_[ci].reset();
        dcBlock_[ci].reset();
    }
    lfActive_ = lmfActive_ = hmfActive_ = hfActive_ = false;
    hpfActive_ = lpfActive_ = false;
    hpfMix_ = lpfMix_ = 0.0f;
    coefHpf_ = coefLpf_ = -1.0f;
    coefLfF_ = coefLmfF_ = coefHmfF_ = coefHfF_ = -1.0f;
    subPos_ = 0;
    snap_ = true;
}

void Ssl4000EQ::process(juce::AudioBuffer<float>& buffer, bool enabled, const Ssl4000Params& p) {
    if (!enabled) {
        if (!snap_) reset();
        return;
    }

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    const float tgtHpf  = std::clamp(p.hpfHz, 16.0f, 350.0f);
    const float tgtLpf  = std::clamp(p.lpfHz, 3000.0f, 22000.0f);
    const float tgtLfF  = std::clamp(p.lfFreqHz, 30.0f, 450.0f);
    const float tgtLfG  = std::clamp(p.lfGainDb, -15.0f, 15.0f);
    const float tgtLmfF = static_cast<float>(effectiveLmfFreq(p));
    const float tgtLmfG = std::clamp(p.lmfGainDb, -15.0f, 15.0f);
    const float tgtLmfQ = std::clamp(p.lmfQ, 0.5f, 3.5f);
    const float tgtHmfF = static_cast<float>(effectiveHmfFreq(p));
    const float tgtHmfG = std::clamp(p.hmfGainDb, -15.0f, 15.0f);
    const float tgtHmfQ = std::clamp(p.hmfQ, 0.5f, 3.5f);
    const float tgtHfF  = std::clamp(p.hfFreqHz, 1500.0f, 16000.0f);
    const float tgtHfG  = std::clamp(p.hfGainDb, -15.0f, 15.0f);

    if (snap_) {
        curHpf_ = prevHpf_ = tgtHpf;
        curLpf_ = prevLpf_ = tgtLpf;
        curLfF_ = prevLfF_ = tgtLfF;
        curLfG_ = prevLfG_ = tgtLfG;
        curLmfF_ = prevLmfF_ = tgtLmfF;
        curLmfG_ = prevLmfG_ = tgtLmfG;
        curLmfQ_ = prevLmfQ_ = tgtLmfQ;
        curHmfF_ = prevHmfF_ = tgtHmfF;
        curHmfG_ = prevHmfG_ = tgtHmfG;
        curHmfQ_ = prevHmfQ_ = tgtHmfQ;
        curHfF_ = prevHfF_ = tgtHfF;
        curHfG_ = prevHfG_ = tgtHfG;
        coefG_ = p.isGSeries;
        coefLfBell_ = p.lfBell;
        coefHfBell_ = p.hfBell;
    }

    auto glideLog = [](float& cur, float prev, float tgt, float frac, float a, bool snap) {
        const float ratio = tgt / std::max(10.0f, prev);
        const float t = (frac >= 1.0f || ratio == 1.0f) ? tgt : prev * std::pow(ratio, frac);
        cur = snap ? t : cur * std::pow(t / std::max(10.0f, cur), a);
        if (std::abs(t / std::max(10.0f, cur) - 1.0f) < 1.0e-3f) cur = t;
    };
    auto glideLin = [](float& cur, float prev, float tgt, float frac, float a, bool snap) {
        const float t = (frac >= 1.0f || tgt == prev) ? tgt : prev + (tgt - prev) * frac;
        cur = snap ? t : cur + a * (t - cur);
        if (std::abs(t - cur) < 0.004f) cur = t;
    };

    const float invN = 1.0f / static_cast<float>(std::max(1, numSamples));
    int start = 0;
    while (start < numSamples) {
        const int n = std::min(kSubBlock - subPos_, numSamples - start);

        if (subPos_ == 0) {
            const float frac = std::min(1.0f, static_cast<float>(start + kSubBlock) * invN);
            const float a = snap_ ? 1.0f : smoothCoef_;
            const bool gChanged = (p.isGSeries != coefG_);
            const bool lfShapeChanged = gChanged || (p.lfBell != coefLfBell_);
            const bool hfShapeChanged = gChanged || (p.hfBell != coefHfBell_);

            glideLog(curHpf_, prevHpf_, tgtHpf, frac, a, snap_);
            glideLog(curLpf_, prevLpf_, tgtLpf, frac, a, snap_);
            glideLog(curLfF_, prevLfF_, tgtLfF, frac, a, snap_);
            glideLin(curLfG_, prevLfG_, tgtLfG, frac, a, snap_);
            glideLog(curLmfF_, prevLmfF_, tgtLmfF, frac, a, snap_);
            glideLin(curLmfG_, prevLmfG_, tgtLmfG, frac, a, snap_);
            glideLin(curLmfQ_, prevLmfQ_, tgtLmfQ, frac, a, snap_);
            glideLog(curHmfF_, prevHmfF_, tgtHmfF, frac, a, snap_);
            glideLin(curHmfG_, prevHmfG_, tgtHmfG, frac, a, snap_);
            glideLin(curHmfQ_, prevHmfQ_, tgtHmfQ, frac, a, snap_);
            glideLog(curHfF_, prevHfF_, tgtHfF, frac, a, snap_);
            glideLin(curHfG_, prevHfG_, tgtHfG, frac, a, snap_);

            hpfActive_ = curHpf_ > kHpfOffHz;
            lpfActive_ = curLpf_ < kLpfOffHz;
            if (snap_) {
                hpfMix_ = hpfActive_ ? 1.0f : 0.0f;
                lpfMix_ = lpfActive_ ? 1.0f : 0.0f;
            }
            if (snap_ || std::max(curHpf_, kHpfOffHz) != coefHpf_) {
                coefHpf_ = std::max(curHpf_, kHpfOffHz);
                for (size_t c = 0; c < 2; ++c)
                    designHpf(hpf2_[c], hpf1_[c], sampleRate_, coefHpf_);
            }
            if (snap_ || std::min(curLpf_, kLpfOffHz) != coefLpf_) {
                coefLpf_ = std::min(curLpf_, kLpfOffHz);
                for (auto& f : lpf2_)
                    designLpf(f, sampleRate_, coefLpf_);
            }

            auto updateBand = [&](bool& activeFlag, float curG, float& coefG, float curF, float& coefF, auto&& fn) {
                const bool active = std::abs(curG) > 0.001f;
                if (active && !activeFlag) fn(true);
                activeFlag = active;
                if (active) fn(false);
                (void) coefG; (void) coefF;
            };
            (void) updateBand;

            // LF
            {
                const bool active = std::abs(curLfG_) > 0.001f;
                if (active && !lfActive_) for (auto& f : lf_) f.reset();
                lfActive_ = active;
                if (active && (snap_ || lfShapeChanged || curLfG_ != coefLfG_ || curLfF_ != coefLfF_)) {
                    for (auto& f : lf_)
                        designLf(f, sampleRate_, curLfF_, curLfG_, p.isGSeries, p.lfBell);
                    coefLfG_ = curLfG_;
                    coefLfF_ = curLfF_;
                }
            }
            // LMF
            {
                const bool active = std::abs(curLmfG_) > 0.001f;
                if (active && !lmfActive_) for (auto& f : lmf_) f.reset();
                lmfActive_ = active;
                if (active && (snap_ || gChanged || curLmfG_ != coefLmfG_ || curLmfF_ != coefLmfF_ || curLmfQ_ != coefLmfQ_)) {
                    for (auto& f : lmf_)
                        designMid(f, sampleRate_, curLmfF_, curLmfQ_, curLmfG_, p.isGSeries);
                    coefLmfG_ = curLmfG_;
                    coefLmfF_ = curLmfF_;
                    coefLmfQ_ = curLmfQ_;
                }
            }
            // HMF
            {
                const bool active = std::abs(curHmfG_) > 0.001f;
                if (active && !hmfActive_) for (auto& f : hmf_) f.reset();
                hmfActive_ = active;
                if (active && (snap_ || gChanged || curHmfG_ != coefHmfG_ || curHmfF_ != coefHmfF_ || curHmfQ_ != coefHmfQ_)) {
                    for (auto& f : hmf_)
                        designMid(f, sampleRate_, curHmfF_, curHmfQ_, curHmfG_, p.isGSeries);
                    coefHmfG_ = curHmfG_;
                    coefHmfF_ = curHmfF_;
                    coefHmfQ_ = curHmfQ_;
                }
            }
            // HF
            {
                const bool active = std::abs(curHfG_) > 0.001f;
                if (active && !hfActive_) for (auto& f : hf_) f.reset();
                hfActive_ = active;
                if (active && (snap_ || hfShapeChanged || curHfG_ != coefHfG_ || curHfF_ != coefHfF_)) {
                    for (auto& f : hf_)
                        designHf(f, sampleRate_, curHfF_, curHfG_, p.isGSeries, p.hfBell);
                    coefHfG_ = curHfG_;
                    coefHfF_ = curHfF_;
                }
            }

            coefG_ = p.isGSeries;
            coefLfBell_ = p.lfBell;
            coefHfBell_ = p.hfBell;
            snap_ = false;
        }

        const float hpMixT = hpfActive_ ? 1.0f : 0.0f;
        const float lpMixT = lpfActive_ ? 1.0f : 0.0f;
        float hpMixEnd = hpfMix_, lpMixEnd = lpfMix_;

        for (int c = 0; c < numCh; ++c) {
            const auto ci = static_cast<size_t>(c);
            float* ptr = buffer.getWritePointer(c, start);

            // 18 dB/oct HPF (always warm)
            {
                auto& f2 = hpf2_[ci];
                auto& f1 = hpf1_[ci];
                float m = hpfMix_;
                if (m == hpMixT) {
                    if (hpfActive_) for (int i = 0; i < n; ++i) ptr[i] = f1.processHPF(f2.process(ptr[i]));
                    else            for (int i = 0; i < n; ++i) (void) f1.processHPF(f2.process(ptr[i]));
                } else {
                    for (int i = 0; i < n; ++i) {
                        m = (hpMixT > m) ? std::min(hpMixT, m + mixStep_) : std::max(hpMixT, m - mixStep_);
                        const float y = f1.processHPF(f2.process(ptr[i]));
                        ptr[i] += m * (y - ptr[i]);
                    }
                }
                hpMixEnd = m;
            }
            // 12 dB/oct LPF (always warm)
            {
                auto& f2 = lpf2_[ci];
                float m = lpfMix_;
                if (m == lpMixT) {
                    if (lpfActive_) for (int i = 0; i < n; ++i) ptr[i] = f2.process(ptr[i]);
                    else            for (int i = 0; i < n; ++i) (void) f2.process(ptr[i]);
                } else {
                    for (int i = 0; i < n; ++i) {
                        m = (lpMixT > m) ? std::min(lpMixT, m + mixStep_) : std::max(lpMixT, m - mixStep_);
                        const float y = f2.process(ptr[i]);
                        ptr[i] += m * (y - ptr[i]);
                    }
                }
                lpMixEnd = m;
            }

            if (lfActive_)  { auto& f = lf_[ci];  for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]); }
            if (lmfActive_) { auto& f = lmf_[ci]; for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]); }
            if (hmfActive_) { auto& f = hmf_[ci]; for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]); }
            if (hfActive_)  { auto& f = hf_[ci];  for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]); }

            // Subtle baked-in 2x-oversampled SSL console saturation (unity small-signal slope)
            {
                auto& os = os_[ci];
                auto& hp = sslHpf_[ci];
                auto& lp = sslLpf_[ci];
                auto& dcb = dcBlock_[ci];
                for (int i = 0; i < n; ++i) {
                    const float x = ptr[i];
                    float s0 = 0.0f, s1 = 0.0f;
                    os.upsample(x, s0, s1);
                    const float m0 = lp.processLPF(hp.processHPF(s0));
                    const float y0 = softCeiling1p5(sslSaturate(m0) + (s0 - m0));
                    const float m1 = lp.processLPF(hp.processHPF(s1));
                    const float y1 = softCeiling1p5(sslSaturate(m1) + (s1 - m1));
                    ptr[i] = dcb.processHPF(os.downsample(y0, y1));
                }
            }
        }
        hpfMix_ = hpMixEnd;
        lpfMix_ = lpMixEnd;
        subPos_ = (subPos_ + n) % kSubBlock;
        start += n;
    }

    prevHpf_ = tgtHpf;
    prevLpf_ = tgtLpf;
    prevLfF_ = tgtLfF;
    prevLfG_ = tgtLfG;
    prevLmfF_ = tgtLmfF;
    prevLmfG_ = tgtLmfG;
    prevLmfQ_ = tgtLmfQ;
    prevHmfF_ = tgtHmfF;
    prevHmfG_ = tgtHmfG;
    prevHmfQ_ = tgtHmfQ;
    prevHfF_ = tgtHfF;
    prevHfG_ = tgtHfG;
}

// ============================================================================
// 6d. Neve1073EQ — Neve 1073 style console EQ with Marinair transformer colour
// ============================================================================

namespace {
// Marinair input transformer: asymmetric (2nd + 3rd harmonic) soft saturation, unity small-signal slope.
inline float neveCoreSaturate(float x, float k, float bias) noexcept {
    const float tB = std::tanh(k * bias);
    const float invSlope = 1.0f / (k * (1.0f - tB * tB));
    return (std::tanh(k * (x + bias)) - tB) * invSlope;
}
} // namespace

double Neve1073EQ::getMidQ(double gainDb) noexcept {
    // 1073 mid band is broad at low gain and tightens slowly when pushed
    return 0.55 + 0.030 * std::clamp(std::abs(gainDb), 0.0, 18.0);
}
double Neve1073EQ::getLfShelfQ() noexcept { return 0.80; }  // inductor shelf: ~1 dB bump at the corner
double Neve1073EQ::getHfShelfQ() noexcept { return 0.62; }

void Neve1073EQ::designHpf(GraphicEQ9::TptSvf& hpf2, GraphicEQ9::TptOnePole& hpf1, double sr, double hz) noexcept {
    const double fc = std::clamp(hz, 20.0, 1000.0);
    hpf2.setHPF(sr, fc, 1.0);   // 3rd-order Butterworth, 18 dB/oct
    hpf1.setCutoff(sr, fc);
}

void Neve1073EQ::designLf(GraphicEQ9::TptSvf& svf, double sr, double hz, double gainDb) noexcept {
    svf.setLowShelf(sr, std::clamp(hz, 15.0, sr * 0.45), getLfShelfQ(), gainDb);
}

void Neve1073EQ::designMid(GraphicEQ9::TptSvf& svf, double sr, double hz, double gainDb) noexcept {
    svf.setBell(sr, std::clamp(hz, 15.0, sr * 0.45), getMidQ(gainDb), gainDb);
}

void Neve1073EQ::designHf(GraphicEQ9::TptSvf& svf, double sr, double gainDb) noexcept {
    svf.setHighShelf(sr, std::min(kHfHz, sr * 0.45), getHfShelfQ(), gainDb);
}

void Neve1073EQ::evaluateResponseDb(double sampleRate, const Neve1073Params& p,
                                    const float* freqsHz, float* outDb, int numPoints) noexcept {
    if (freqsHz == nullptr || outDb == nullptr || numPoints <= 0)
        return;
    const double sr = std::max(8000.0, sampleRate);
    const int hi = std::clamp(p.hpfIdx, 0, kNumHpf - 1);
    const int li = std::clamp(p.lfIdx, 0, kNumLf - 1);
    const int mi = std::clamp(p.midIdx, 0, kNumMid - 1);
    const float lfG  = std::clamp(p.lfGainDb, -16.0f, 16.0f);
    const float midG = std::clamp(p.midGainDb, -18.0f, 18.0f);
    const float hfG  = std::clamp(p.hfGainDb, -16.0f, 16.0f);
    const bool hpfOn = hi > 0, lfOn = std::abs(lfG) > 0.001f, midOn = std::abs(midG) > 0.001f, hfOn = std::abs(hfG) > 0.001f;

    GraphicEQ9::TptSvf hpf2, lf, mid, hf;
    GraphicEQ9::TptOnePole hpf1;
    if (hpfOn) designHpf(hpf2, hpf1, sr, kHpfHz[static_cast<size_t>(hi)]);
    if (lfOn)  designLf(lf, sr, kLfHz[static_cast<size_t>(li)], lfG);
    if (midOn) designMid(mid, sr, kMidHz[static_cast<size_t>(mi)], midG);
    if (hfOn)  designHf(hf, sr, hfG);

    const double netDb = static_cast<double>(std::clamp(p.inputDb, -12.0f, 18.0f) + std::clamp(p.outputDb, -12.0f, 12.0f));
    const double piOverSr = kPi / sr;
    const double maxF = sr * 0.495;
    for (int i = 0; i < numPoints; ++i) {
        const double f = std::clamp(static_cast<double>(freqsHz[i]), 1.0, maxF);
        const double t = std::tan(piOverSr * f);
        double magSq = 1.0;
        if (hpfOn) magSq *= hpf2.magnitudeSq(t) * hpf1.hpfMagnitudeSq(t);
        if (lfOn)  magSq *= lf.magnitudeSq(t);
        if (midOn) magSq *= mid.magnitudeSq(t);
        if (hfOn)  magSq *= hf.magnitudeSq(t);
        outDb[i] = static_cast<float>(10.0 * std::log10(std::max(1e-12, magSq)) + netDb);
    }
}

void Neve1073EQ::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    smoothCoef_ = 1.0f - std::exp(-static_cast<float>(kSubBlock) / static_cast<float>(sampleRate_ * 0.015));
    gainSmooth_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.010));
    mixStep_ = 1.0f / static_cast<float>(sampleRate_ * 0.005);
    for (int c = 0; c < 2; ++c) {
        coreLp_[static_cast<size_t>(c)].setCutoff(sampleRate_ * 2.0, 130.0);
        dcBlock_[static_cast<size_t>(c)].setCutoff(sampleRate_, 7.0);
    }
    reset();
}

void Neve1073EQ::reset() {
    for (int c = 0; c < 2; ++c) {
        const auto ci = static_cast<size_t>(c);
        lf_[ci].reset(); mid_[ci].reset(); hf_[ci].reset(); hpf2_[ci].reset(); hpf1_[ci].reset();
        osIn_[ci].reset(); osOut_[ci].reset(); coreLp_[ci].reset(); dcBlock_[ci].reset();
    }
    lfActive_ = midActive_ = hfActive_ = hpfActive_ = false;
    hpfMix_ = 0.0f;
    coefLfF_ = coefMidF_ = coefHpf_ = -1.0f;
    coefLfG_ = coefMidG_ = coefHfG_ = 0.0f;
    subPos_ = 0;
    snap_ = true;
}

void Neve1073EQ::process(juce::AudioBuffer<float>& buffer, bool enabled, const Neve1073Params& p) {
    if (!enabled) {
        if (!snap_) reset();
        return;
    }
    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    const int hi = std::clamp(p.hpfIdx, 0, kNumHpf - 1);
    const float tgtHpf  = static_cast<float>(kHpfHz[static_cast<size_t>(hi)]);
    const float tgtLfF  = static_cast<float>(kLfHz[static_cast<size_t>(std::clamp(p.lfIdx, 0, kNumLf - 1))]);
    const float tgtMidF = static_cast<float>(kMidHz[static_cast<size_t>(std::clamp(p.midIdx, 0, kNumMid - 1))]);
    const float tgtLfG  = std::clamp(p.lfGainDb, -16.0f, 16.0f);
    const float tgtMidG = std::clamp(p.midGainDb, -18.0f, 18.0f);
    const float tgtHfG  = std::clamp(p.hfGainDb, -16.0f, 16.0f);
    const float tgtIn   = std::pow(10.0f, std::clamp(p.inputDb, -12.0f, 18.0f) / 20.0f);
    const float tgtOut  = std::pow(10.0f, std::clamp(p.outputDb, -12.0f, 12.0f) / 20.0f);

    if (snap_) {
        curLfF_ = tgtLfF; curMidF_ = tgtMidF; curHpf_ = tgtHpf;
        curLfG_ = tgtLfG; curMidG_ = tgtMidG; curHfG_ = tgtHfG;
        curIn_ = tgtIn;   curOut_ = tgtOut;
    }

    auto glideLog = [](float& cur, float tgt, float a) {
        cur *= std::pow(tgt / std::max(10.0f, cur), a);
        if (std::abs(tgt / std::max(10.0f, cur) - 1.0f) < 1.0e-3f) cur = tgt;
    };
    auto glideLin = [](float& cur, float tgt, float a) {
        cur += a * (tgt - cur);
        if (std::abs(tgt - cur) < 0.004f) cur = tgt;
    };

    const float hpMixT = (hi > 0) ? 1.0f : 0.0f;
    int start = 0;
    while (start < numSamples) {
        const int n = std::min(kSubBlock - subPos_, numSamples - start);

        if (subPos_ == 0) {
            const float a = snap_ ? 1.0f : smoothCoef_;
            glideLog(curLfF_, tgtLfF, a);
            glideLog(curMidF_, tgtMidF, a);
            glideLin(curLfG_, tgtLfG, a);
            glideLin(curMidG_, tgtMidG, a);
            glideLin(curHfG_, tgtHfG, a);

            // HPF: stepped switch; the cutoff jumps while the mix is faded (hardware-like click-free switch)
            if (hi > 0) {
                if (curHpf_ != tgtHpf) {
                    curHpf_ = tgtHpf;
                }
            }
            hpfActive_ = hi > 0;
            if (hpfActive_ && (snap_ || coefHpf_ != curHpf_)) {
                for (int c = 0; c < 2; ++c)
                    designHpf(hpf2_[static_cast<size_t>(c)], hpf1_[static_cast<size_t>(c)], sampleRate_, static_cast<double>(curHpf_));
                coefHpf_ = curHpf_;
            }

            {
                const bool active = std::abs(curLfG_) > 0.001f;
                if (active && !lfActive_) for (auto& f : lf_) f.reset();
                lfActive_ = active;
                if (active && (snap_ || curLfG_ != coefLfG_ || curLfF_ != coefLfF_)) {
                    for (auto& f : lf_) designLf(f, sampleRate_, curLfF_, curLfG_);
                    coefLfG_ = curLfG_; coefLfF_ = curLfF_;
                }
            }
            {
                const bool active = std::abs(curMidG_) > 0.001f;
                if (active && !midActive_) for (auto& f : mid_) f.reset();
                midActive_ = active;
                if (active && (snap_ || curMidG_ != coefMidG_ || curMidF_ != coefMidF_)) {
                    for (auto& f : mid_) designMid(f, sampleRate_, curMidF_, curMidG_);
                    coefMidG_ = curMidG_; coefMidF_ = curMidF_;
                }
            }
            {
                const bool active = std::abs(curHfG_) > 0.001f;
                if (active && !hfActive_) for (auto& f : hf_) f.reset();
                hfActive_ = active;
                if (active && (snap_ || curHfG_ != coefHfG_)) {
                    for (auto& f : hf_) designHf(f, sampleRate_, curHfG_);
                    coefHfG_ = curHfG_;
                }
            }
            snap_ = false;
        }

        float hpMixEnd = hpfMix_;
        const float inStart = curIn_, outStart = curOut_;
        float inEnd = inStart, outEnd = outStart;
        for (int c = 0; c < numCh; ++c) {
            const auto ci = static_cast<size_t>(c);
            float* ptr = buffer.getWritePointer(c, start);

            // 1. Input stage: drive + Marinair core saturation (LF band saturates earlier)
            {
                auto& os = osIn_[ci];
                auto& lp = coreLp_[ci];
                float g = inStart;
                for (int i = 0; i < n; ++i) {
                    g += gainSmooth_ * (tgtIn - g);
                    const float x = ptr[i] * g;
                    float s0 = 0.0f, s1 = 0.0f;
                    os.upsample(x, s0, s1);
                    const float l0 = lp.processLPF(s0);
                    const float y0 = neveCoreSaturate(s0 - l0, 0.30f, 0.05f) + neveCoreSaturate(l0, 0.55f, 0.10f);
                    const float l1 = lp.processLPF(s1);
                    const float y1 = neveCoreSaturate(s1 - l1, 0.30f, 0.05f) + neveCoreSaturate(l1, 0.55f, 0.10f);
                    ptr[i] = os.downsample(y0, y1);
                    inEnd = g;
                }
            }

            // 2. 18 dB/oct HPF
            {
                auto& f2 = hpf2_[ci];
                auto& f1 = hpf1_[ci];
                float m = hpfMix_;
                if (m == hpMixT) {
                    if (hpfActive_) for (int i = 0; i < n; ++i) ptr[i] = f1.processHPF(f2.process(ptr[i]));
                    else            for (int i = 0; i < n; ++i) (void) f1.processHPF(f2.process(ptr[i]));
                } else {
                    for (int i = 0; i < n; ++i) {
                        m = (hpMixT > m) ? std::min(hpMixT, m + mixStep_) : std::max(hpMixT, m - mixStep_);
                        const float y = f1.processHPF(f2.process(ptr[i]));
                        ptr[i] += m * (y - ptr[i]);
                    }
                }
                hpMixEnd = m;
            }

            // 3. LF shelf -> MID peak -> HF shelf
            if (lfActive_)  { auto& f = lf_[ci];  for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]); }
            if (midActive_) { auto& f = mid_[ci]; for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]); }
            if (hfActive_)  { auto& f = hf_[ci];  for (int i = 0; i < n; ++i) ptr[i] = f.process(ptr[i]); }

            // 4. Output amplifier: trim + light class-A (2nd harmonic) colour, DC-blocked
            {
                auto& os = osOut_[ci];
                auto& dcb = dcBlock_[ci];
                float g = outStart;
                for (int i = 0; i < n; ++i) {
                    g += gainSmooth_ * (tgtOut - g);
                    const float x = ptr[i] * g;
                    float s0 = 0.0f, s1 = 0.0f;
                    os.upsample(x, s0, s1);
                    const float y0 = softCeiling1p5(neveCoreSaturate(s0, 0.22f, 0.08f));
                    const float y1 = softCeiling1p5(neveCoreSaturate(s1, 0.22f, 0.08f));
                    ptr[i] = dcb.processHPF(os.downsample(y0, y1));
                    outEnd = g;
                }
            }
        }
        curIn_ = inEnd;
        curOut_ = outEnd;
        hpfMix_ = hpMixEnd;
        subPos_ = (subPos_ + n) % kSubBlock;
        start += n;
    }
}

// ============================================================================
// 7. StereoDoubler (BuzzRig Global Doubler)
// ============================================================================

void StereoDoubler::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    int needed = static_cast<int>(sampleRate_ * 0.04) + 32;
    int sz = 1;
    while (sz < needed) sz <<= 1;
    mask_ = sz - 1;
    delayLine_.assign(static_cast<size_t>(sz), 0.0f);
    // Delay slew: one-pole ~40 ms, plus a slope limit (0.05 => at most ~0.9 st pitch bend while turning).
    delayCoef_ = 1.0f - std::exp(-1.0f / (0.040f * static_cast<float>(sampleRate_)));
    maxSlew_ = 0.05f;
    gainStep_ = 1.0f / (0.010f * static_cast<float>(sampleRate_)); // 10 ms on/off fade
    reset();
}

void StereoDoubler::reset() {
    std::fill(delayLine_.begin(), delayLine_.end(), 0.0f);
    writePos_ = 0;
    curDelay_ = -1.0f;
    wetGain_ = 0.0f;
}

void StereoDoubler::process(juce::AudioBuffer<float>& buffer, bool enabled, float spreadMs, bool stereoMode) {
    if (buffer.getNumChannels() < 2 || delayLine_.empty())
        return;

    const int numSamples = buffer.getNumSamples();
    float* pL = buffer.getWritePointer(0);
    float* pR = buffer.getWritePointer(1);

    const float gainTarget = (enabled && !stereoMode) ? 1.0f : 0.0f;
    if (gainTarget == 0.0f && wetGain_ <= 0.0f) {
        // Fully bypassed: output untouched, but keep the line filled so a later enable fades in
        // real delayed audio (no step onset), and forget the delay position (next enable starts at target).
        for (int i = 0; i < numSamples; ++i) {
            delayLine_[static_cast<size_t>(writePos_)] = 0.5f * (pL[i] + pR[i]);
            writePos_ = (writePos_ + 1) & mask_;
        }
        curDelay_ = -1.0f;
        return;
    }

    const float ms = std::clamp(spreadMs, kMinSpreadMs, kMaxSpreadMs);
    // Integer target: once settled the read is an exact sample delay (no interpolation low-pass on R).
    const float target = std::round(ms * 0.001f * static_cast<float>(sampleRate_));
    if (curDelay_ < 0.0f)
        curDelay_ = target;

    for (int i = 0; i < numSamples; ++i) {
        const float mono = 0.5f * (pL[i] + pR[i]);
        delayLine_[static_cast<size_t>(writePos_)] = mono;

        if (curDelay_ != target) {
            float step = (target - curDelay_) * delayCoef_;
            step = std::clamp(step, -maxSlew_, maxSlew_);
            curDelay_ += step;
            if (std::abs(target - curDelay_) < 1.0e-3f)
                curDelay_ = target;
        }
        if (wetGain_ != gainTarget)
            wetGain_ = (wetGain_ < gainTarget) ? std::min(gainTarget, wetGain_ + gainStep_)
                                               : std::max(gainTarget, wetGain_ - gainStep_);

        const float doubled = lerpDelay(delayLine_, writePos_, mask_, curDelay_);
        writePos_ = (writePos_ + 1) & mask_;

        // L untouched (dry); R crossfades to the delayed mono sum (+1.3 dB, as the reference).
        pR[i] = pR[i] + wetGain_ * (kWetGain * doubled - pR[i]);
    }
}

// ============================================================================
// 8. TapeDelayPedal (DLY)
// ============================================================================

float TapeDelayPedal::noteToMs(int noteIdx, double bpm) noexcept {
    // beats (quarter notes) per note value, order = param "dlyNote" choices
    static constexpr float kBeats[kNumNotes] = {2.0f, 1.5f, 1.0f, 2.0f / 3.0f, 0.75f, 0.5f, 1.0f / 3.0f, 0.25f};
    const int idx = std::clamp(noteIdx, 0, kNumNotes - 1);
    const double b = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 30.0, 300.0);
    return static_cast<float>(60000.0 / b) * kBeats[idx];
}

float TapeDelayPedal::feedbackToLoopGain(float feedback) noexcept {
    // Reference asymptotic per-repeat energy decay (Tone 50 %, Sat 0): 25 % -12.2 dB, 50 % -6.15 dB,
    // 75 % -2.92 dB, 100 % -0.52 dB (RT60 ~48 s at 400 ms). Piecewise-linear between these points.
    static constexpr float kG[5] = {0.0f, 0.2455f, 0.4925f, 0.714f, 0.942f};
    const float x = std::clamp(feedback, 0.0f, 1.0f) * 4.0f;
    const int i = std::min(3, static_cast<int>(x));
    const float f = x - static_cast<float>(i);
    return kG[i] + (kG[i + 1] - kG[i]) * f;
}

void TapeDelayPedal::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    // longest time (kMaxDelayMs) + wow excursion + interpolation guard; allocation only here
    const int needed = static_cast<int>(sampleRate_ * (kMaxDelayMs * 0.001 + 0.05)) + 64;
    int sz = 1;
    while (sz < needed) sz <<= 1;
    mask_ = sz - 1;
    for (auto& dl : delayLine_) dl.assign(static_cast<size_t>(sz), 0.0f);
    timeCoef_ = 1.0 - std::exp(-1.0 / (0.050 * sampleRate_));
    enableStep_ = 1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.010));
    ducker_.prepare(sampleRate_);
    reset();
}

void TapeDelayPedal::clearLines() noexcept {
    ducker_.reset();
    for (auto& dl : delayLine_) std::fill(dl.begin(), dl.end(), 0.0f);
    for (int c = 0; c < 2; ++c) {
        fbLpf_[static_cast<size_t>(c)].reset();
        fbHpf_[static_cast<size_t>(c)].reset();
    }
}

void TapeDelayPedal::forget() noexcept {
    clearLines();
    timeInitialised_ = false;
    wasEnabled_ = false;
    tailSamples_ = quiet_ = 0;
    release_ = 0.0f;
}

void TapeDelayPedal::reset() {
    clearLines();
    ring_ = on_ = false;
    tailSamples_ = quiet_ = 0;
    release_ = 0.0f;
    writePos_ = 0;
    wowPhase_ = 0.0f;
    smoothedTimeSamples_ = static_cast<float>(sampleRate_ * 0.38);
    timeInitialised_ = false;
    wasEnabled_ = false;
    enableGain_ = 0.0f;
    firstBlock_ = true;
    lastTone_ = -1.0f;
}

void TapeDelayPedal::process(juce::AudioBuffer<float>& buffer,
                             bool enabled,
                             float timeMs,
                             float feedback,
                             float tone,
                             float tapeDrive,
                             float mix,
                             bool pingPong,
                             float duck) {
    run(buffer, enabled, timeMs, feedback, tone, tapeDrive, mix, pingPong, duck, NoProbe{});
}

void TapeDelayPedal::process(LiveScreen& live, int offset, juce::AudioBuffer<float>& buffer, bool enabled, float timeMs, float feedback,
                             float tone, float tapeDrive, float mix, bool pingPong, float duck) {
    run(buffer, enabled, timeMs, feedback, tone, tapeDrive, mix, pingPong, duck, live.probe(offset));
}

template <class ProbeType>
void TapeDelayPedal::run(juce::AudioBuffer<float>& buffer, bool enabled, float timeMs, float feedback, float tone, float tapeDrive,
                         float mix, bool pingPong, float duck, ProbeType probe) {
    on_ = enabled;
    if (enabled) {
        ring_ = tailLaw_ == TailLaw::ring;
        tailSamples_ = quiet_ = 0;
    }
    if (firstBlock_) {
        firstBlock_ = false;
        wasEnabled_ = enabled;
        enableGain_ = enabled ? 1.0f : 0.0f;
        if (!enabled)
            return;
    }
    if (!enabled && enableGain_ <= 0.0f && !(ring_ && wasEnabled_)) {
        if (wasEnabled_)
            forget();
        return;
    }
    if (enabled && !wasEnabled_) {
        clearLines();
        timeInitialised_ = false;
        wasEnabled_ = true;
    }

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    const float sr = static_cast<float>(sampleRate_);
    const float targetSamples = std::clamp(timeMs, kMinDelayMs, kMaxDelayMs) * 0.001f * sr;
    const float gTarget = feedbackToLoopGain(feedback);
    const float mTarget = std::clamp(mix, 0.0f, 1.0f);
    const float driveTarget = std::clamp(tapeDrive, 0.0f, 1.0f);
    if (!timeInitialised_) { // reset / re-enable: no ramps, start at the targets
        smoothedTimeSamples_ = targetSamples;
        prevTargetSamples_ = targetSamples;
        prevG_ = gTarget;
        prevMix_ = mTarget;
        prevDrive_ = driveTarget;
        timeInitialised_ = true;
    }
    // Linear in-block ramps (step 0 when not automated -> values identical to the targets, bit-exact output)
    const float invN = 1.0f / static_cast<float>(std::max(1, numSamples));
    const float timeStep = (targetSamples - prevTargetSamples_) * invN;
    const float gStep = (gTarget - prevG_) * invN;
    const float mStep = (mTarget - prevMix_) * invN;
    const float driveStep = (driveTarget - prevDrive_) * invN;
    const float timeFrom = prevTargetSamples_, gFrom = prevG_, mFrom = prevMix_, driveFrom = prevDrive_;
    prevTargetSamples_ = targetSamples;
    prevG_ = gTarget;
    prevMix_ = mTarget;
    prevDrive_ = driveTarget;
    const float wowInc = kTwoPi * 0.42f / sr;
    const float enableTarget = enabled ? 1.0f : 0.0f;

    // Tone = Butterworth HPF + LPF per pass (fitted to the reference first repeat, rms error 0.2 dB):
    // LPF 1469/2357/4934/9179/15171 Hz and HPF 100 + 148·t² Hz at t = 0/.25/.5/.75/1
    const float t = std::clamp(tone, 0.0f, 1.0f);
    auto setTone = [this](float tv) {
        static constexpr double kLpf[5] = {1469.0, 2357.0, 4934.0, 9179.0, 15171.0};
        const double x = static_cast<double>(tv) * 4.0;
        const int i = std::min(3, static_cast<int>(x));
        const double f = x - i;
        const double lpfHz = std::min(sampleRate_ * 0.45, std::exp(std::log(kLpf[i]) + (std::log(kLpf[i + 1]) - std::log(kLpf[i])) * f));
        const double hpfHz = 100.0 + 148.0 * static_cast<double>(tv) * static_cast<double>(tv);
        for (int c = 0; c < 2; ++c) {
            fbLpf_[static_cast<size_t>(c)].setLPF(sampleRate_, lpfHz, 0.7071);
            fbHpf_[static_cast<size_t>(c)].setHPF(sampleRate_, hpfHz, 0.7071);
        }
    };
    auto toneFilter = [this](size_t c, float x) noexcept {
        return static_cast<float>(fbLpf_[c].process(fbHpf_[c].process(static_cast<double>(x))));
    };
    // Tone glide (20.12.2026): an automated change is spread over the block in 32-sample sub-blocks
    // (coefficients at interpolated tone values); first block after reset snaps.
    const bool toneGlide = lastTone_ >= 0.0f && std::abs(t - lastTone_) > 1e-5f;
    const float toneFrom = lastTone_;
    if (!toneGlide && std::abs(t - lastTone_) > 1e-5f) {
        setTone(t);
        lastTone_ = t;
    }

    float* pL = buffer.getWritePointer(0);
    float* pR = (numCh >= 2) ? buffer.getWritePointer(1) : nullptr;
    // The tail after OFF (TailLaw::ring). Every sound in the lines is read once within the longer of the two times.
    const bool ringing = ring_ && !enabled;
    const bool unheard = mTarget <= 0.0f && mFrom <= 0.0f;
    const int freeSamples = static_cast<int>(tail::kFreeSeconds * sampleRate_);
    const int quietSamples = static_cast<int>(std::max(static_cast<double>(targetSamples), smoothedTimeSamples_) + 0.050 * sampleRate_);
    const float releaseGain = ringing ? tail::releaseGain((pingPong ? 2.0 : 1.0) * smoothedTimeSamples_ / sampleRate_) : 1.0f;
    auto& lineA = delayLine_[0];
    auto& lineB = delayLine_[1];

    for (int i = 0; i < numSamples; ++i) {
        const bool closed = ringing && enableGain_ <= 0.0f;
        if (closed && (unheard || quiet_ > quietSamples)) {
            forget(); // the rest of the block is dry already
            return;
        }
        if (toneGlide && (i & 31) == 0) {
            const int e = std::min(numSamples, i + 32);
            setTone(e == numSamples ? t : toneFrom + (t - toneFrom) * (static_cast<float>(e) / static_cast<float>(numSamples)));
            if (e == numSamples) lastTone_ = t;
        }
        const float k = static_cast<float>(i + 1);
        const float tgtNow = (i + 1 == numSamples) ? targetSamples : timeFrom + timeStep * k;
        const float gSet = (i + 1 == numSamples) ? gTarget : gFrom + gStep * k;
        if (closed && tailSamples_ < freeSamples)
            ++tailSamples_;
        const float releaseTarget = closed && tailSamples_ >= freeSamples ? 1.0f : 0.0f;
        if (release_ != releaseTarget)
            release_ = std::clamp(release_ + (releaseTarget > 0.0f ? enableStep_ : -enableStep_), 0.0f, 1.0f);
        const float g = release_ > 0.0f ? gSet * (1.0f + release_ * (releaseGain - 1.0f)) : gSet;
        const float m = (i + 1 == numSamples) ? mTarget : mFrom + mStep * k;
        const float drive = (i + 1 == numSamples) ? driveTarget : driveFrom + driveStep * k;
        const float wetMix = std::min(1.0f, m / 0.75f);          // reference: wet full from Mix 75 %
        const float dryGain = std::min(1.0f, (1.0f - m) / 0.25f); // reference: dry full up to 75 %, 0 at 100 %
        // Tape saturator in the loop: unity small-signal gain, soft ceiling 0.7 (drive 0) .. 0.175 (drive 10)
        const float ceilAmp = 0.7f / (1.0f + 3.0f * drive);
        const float invCeil = 1.0f / ceilAmp;
        const float wowDepth = 0.00045f * sr * drive;

        smoothedTimeSamples_ += timeCoef_ * (tgtNow - smoothedTimeSamples_);
        const float wow = std::sin(wowPhase_) * wowDepth;
        wowPhase_ += wowInc;
        if (wowPhase_ >= kTwoPi) wowPhase_ -= kTwoPi;

        const float delaySamples = static_cast<float>(smoothedTimeSamples_);
        const float dA = std::max(2.0f, delaySamples + wow);
        const float dB = std::max(2.0f, delaySamples - wow);
        const float tapA = lerpDelay(lineA, writePos_, mask_, dA);
        const float tapB = lerpDelay(lineB, writePos_, mask_, dB);

        const float inL = pL[i];
        const float inR = pR != nullptr ? pR[i] : inL;
        const float wetGain = wetMix * ducker_.process(inL, inR, duck); // by what is played, after OFF too: a tail gives way
        const auto w = static_cast<size_t>(writePos_);
        // Exactly 0 behind a closed input, whatever comes in (not 0 * NaN).
        const float sendL = !ring_ || enableGain_ >= 1.0f ? inL : closed ? 0.0f : inL * enableGain_;
        const float sendR = !ring_ || enableGain_ >= 1.0f ? inR : closed ? 0.0f : inR * enableGain_;
        if (closed) {
            const float level = std::abs(tapA) + std::abs(tapB);
            if (!std::isfinite(level)) { // broken by a NaN while it was on: nothing to ring out
                forget();
                return;
            }
            quiet_ = level < tail::kSilence ? quiet_ + 1 : 0;
        }

        if (pingPong) {
            // A: mono sum + loop -> Tone -> tape; B: copy of A's output, i.e. R = L delayed by T
            const float x = 0.5f * (sendL + sendR) + g * tapB;
            lineA[w] = ceilAmp * std::tanh(invCeil * toneFilter(0, x));
            lineB[w] = tapA;
        } else {
            lineA[w] = ceilAmp * std::tanh(invCeil * toneFilter(0, sendL + g * tapA));
            lineB[w] = ceilAmp * std::tanh(invCeil * toneFilter(1, sendR + g * tapB));
        }
        writePos_ = (writePos_ + 1) & mask_;

        if (enableGain_ < enableTarget)
            enableGain_ = std::min(enableTarget, enableGain_ + enableStep_);
        else if (enableGain_ > enableTarget)
            enableGain_ = std::max(enableTarget, enableGain_ - enableStep_);

        const float ownGain = ring_ ? wetGain : enableGain_ * wetGain;
        const float ownL = (pR == nullptr && pingPong ? 0.5f * (tapA + tapB) : tapA) * ownGain;
        probe.sound(i, ownL, pR != nullptr ? tapB * ownGain : ownL);
        probe(i, [&](auto& s) noexcept {
            s.ringing = ringing;
            s.duckDb = ducker_.reductionDb();
        });
        if (ring_ && enableGain_ < 1.0f) { // the dry sound moves between Mix and unity, the wet sound stays as it is
            const float dry = enableGain_ > 0.0f ? 1.0f + enableGain_ * (dryGain - 1.0f) : 1.0f;
            pL[i] = inL * dry + (pR == nullptr && pingPong ? 0.5f * (tapA + tapB) : tapA) * wetGain;
            if (pR != nullptr)
                pR[i] = inR * dry + tapB * wetGain;
        } else if (pR != nullptr) {
            const float procL = inL * dryGain + tapA * wetGain;
            const float procR = inR * dryGain + tapB * wetGain;
            pL[i] = (enableGain_ >= 1.0f) ? procL : (inL + enableGain_ * (procL - inL));
            pR[i] = (enableGain_ >= 1.0f) ? procR : (inR + enableGain_ * (procR - inR));
        } else {
            const float procL = inL * dryGain + (pingPong ? 0.5f * (tapA + tapB) : tapA) * wetGain;
            pL[i] = (enableGain_ >= 1.0f) ? procL : (inL + enableGain_ * (procL - inL));
        }
    }

    if (!enabled && enableGain_ <= 0.0f && !ring_)
        forget();
}

// ============================================================================
// 9. ChromaticTuner (YIN Difference Pitch Detector)
// ============================================================================

void ChromaticTuner::prepare(double sampleRate) {
    sampleRate_ = std::max(8000.0, sampleRate);
    reset();
}

void ChromaticTuner::reset() {
    ring_.fill(0.0f);
    writePos_ = 0;
    hopCount_ = 0;
    valid_.store(false, std::memory_order_relaxed);
    freqHz_.store(0.0f, std::memory_order_relaxed);
    midiNote_.store(0, std::memory_order_relaxed);
    cents_.store(0.0f, std::memory_order_relaxed);
}

void ChromaticTuner::pushSamples(const float* monoData, int numSamples) {
    if (!monoData || numSamples <= 0)
        return;

    for (int i = 0; i < numSamples; ++i) {
        ring_[static_cast<size_t>(writePos_)] = monoData[i];
        writePos_ = (writePos_ + 1) & (kFrameSize - 1);
        if (++hopCount_ >= 1024) {
            hopCount_ = 0;
            analyzeFrame();
        }
    }
}

void ChromaticTuner::analyzeFrame() {
    // Copy chronological frame
    float buf[kFrameSize];
    double rmsAcc = 0.0;
    for (int i = 0; i < kFrameSize; ++i) {
        const float s = ring_[static_cast<size_t>((writePos_ + i) & (kFrameSize - 1))];
        buf[i] = s;
        rmsAcc += static_cast<double>(s) * static_cast<double>(s);
    }

    const float rms = static_cast<float>(std::sqrt(rmsAcc / static_cast<double>(kFrameSize)));
    if (rms < 0.0025f) {
        valid_.store(false, std::memory_order_relaxed);
        return;
    }

    // YIN cumulative mean normalized difference (guitar range ~45 Hz to 1200 Hz)
    const int minLag = std::max(16, static_cast<int>(sampleRate_ / 1200.0));
    const int maxLag = std::min(kFrameSize / 2 - 2, static_cast<int>(sampleRate_ / 45.0));
    if (maxLag <= minLag)
        return;

    float cmnd[kFrameSize / 2];
    cmnd[0] = 1.0f;
    float runningSum = 0.0f;
    const int W = kFrameSize / 2;

    int bestLag = -1;
    float bestVal = 1.0f;

    for (int tau = 1; tau <= maxLag; ++tau) {
        float diff = 0.0f;
        for (int j = 0; j < W; j += 2) { // 2x stride for ultra-low CPU
            const float d = buf[j] - buf[j + tau];
            diff += d * d;
        }
        runningSum += diff;
        const float val = (runningSum > 1e-12f) ? (diff * static_cast<float>(tau) / runningSum) : 1.0f;
        cmnd[tau] = val;

        if (tau >= minLag && val < 0.18f) {
            // Walk to local minimum
            if (bestLag < 0 || val < bestVal) {
                bestLag = tau;
                bestVal = val;
            }
        } else if (bestLag >= 0 && tau > bestLag + 4) {
            break;
        }
    }

    if (bestLag <= minLag || bestLag >= maxLag - 1) {
        valid_.store(false, std::memory_order_relaxed);
        return;
    }

    // Parabolic refinement
    const float y0 = cmnd[bestLag - 1];
    const float y1 = cmnd[bestLag];
    const float y2 = cmnd[bestLag + 1];
    const float denom = 2.0f * (y0 - 2.0f * y1 + y2);
    float refinedLag = static_cast<float>(bestLag);
    if (std::abs(denom) > 1e-9f) {
        refinedLag += std::clamp((y0 - y2) / denom, -0.5f, 0.5f);
    }

    const float freq = static_cast<float>(sampleRate_) / std::max(1.0f, refinedLag);
    const float midiExact = 69.0f + 12.0f * std::log2(freq / 440.0f);
    const int midiInt = static_cast<int>(std::lround(midiExact));
    const float cents = (midiExact - static_cast<float>(midiInt)) * 100.0f;

    freqHz_.store(freq, std::memory_order_relaxed);
    midiNote_.store(midiInt, std::memory_order_relaxed);
    cents_.store(std::clamp(cents, -50.0f, 50.0f), std::memory_order_relaxed);
    valid_.store(true, std::memory_order_relaxed);
}

ChromaticTuner::Reading ChromaticTuner::getReading() const noexcept {
    Reading r;
    r.valid    = valid_.load(std::memory_order_relaxed);
    r.freqHz   = freqHz_.load(std::memory_order_relaxed);
    r.midiNote = midiNote_.load(std::memory_order_relaxed);
    r.cents    = cents_.load(std::memory_order_relaxed);
    return r;
}

} // namespace buzzrig
