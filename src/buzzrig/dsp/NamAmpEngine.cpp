#include "NamAmpEngine.h"

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include "NAM/nam_file.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace buzzrig {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kTargetLoudnessDb = -18.0;

// Run on a disposable model on the loading thread, before the slot is published.
// Inspect raw NAM output: processMono's finite check and clamp would hide a defective model.
// silentLevel: the constant output it settles to at zero input.
bool validateNamOutput(nam::DSP& dsp, double hostRate, double& silentLevel) {
    constexpr int block = 512;
    constexpr int blocksPerSignal = 8;
    constexpr double maxOutput = 128.0;
    const double modelRate = dsp.GetExpectedSampleRate() > 0.0 ? dsp.GetExpectedSampleRate() : 48000.0;
    const double rate = dsp.SupportsArbitrarySampleRate() ? hostRate : modelRate;
    if (!std::isfinite(rate) || rate <= 0.0)
        return false;

    dsp.Reset(rate, block);
    std::array<double, block> input{}, output{};
    uint32_t noise = 12345u;
    for (int b = 0; b < 3 * blocksPerSignal; ++b) {
        for (int i = 0; i < block; ++i) {
            if (b >= 2 * blocksPerSignal) {
                noise = noise * 1664525u + 1013904223u;
                input[i] = 2.0 * (static_cast<double>(noise >> 8) / 16777216.0) - 1.0;
            } else if (b >= blocksPerSignal) {
                input[i] = 0.125 * std::sin(2.0 * kPi * 55.0 * (b * block + i) / rate);
            }
        }
        double* in = input.data();
        double* out = output.data();
        dsp.process(&in, &out, block);
        for (const double sample : output)
            if (!std::isfinite(sample) || std::abs(sample) > maxOutput)
                return false;
        if (b == blocksPerSignal - 1) // the end of the silence that comes first
            silentLevel = output.back();
    }
    return true;
}

inline float dbToGain(float db) noexcept {
    return std::pow(10.0f, db * 0.05f);
}

inline float softTriode(float x, float bias, float asym) noexcept {
    const float shifted = x + bias;
    float y = std::tanh(shifted);
    if (shifted > 0.0f)
        y = std::tanh(shifted * (1.0f + asym));
    return y - std::tanh(bias);
}
} // namespace

// ============================================================================
// Biquad
// ============================================================================

template <typename Sample>
void NamAmpEngine::BiquadOf<Sample>::setLowShelf(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 15.0, sr * 0.45) / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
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
void NamAmpEngine::BiquadOf<Sample>::setHighShelf(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double sA = 2.0 * std::sqrt(A) * alpha;

    const double a0 = (A + 1.0) - (A - 1.0) * cw + sA;
    b0 = static_cast<Sample>((A * ((A + 1.0) + (A - 1.0) * cw + sA)) / a0);
    b1 = static_cast<Sample>((-2.0 * A * ((A - 1.0) + (A + 1.0) * cw)) / a0);
    b2 = static_cast<Sample>((A * ((A + 1.0) + (A - 1.0) * cw - sA)) / a0);
    a1 = static_cast<Sample>((2.0 * ((A - 1.0) - (A + 1.0) * cw)) / a0);
    a2 = static_cast<Sample>(((A + 1.0) - (A - 1.0) * cw - sA) / a0);
}

template <typename Sample>
void NamAmpEngine::BiquadOf<Sample>::setPeak(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));

    const double a0 = 1.0 + alpha / A;
    b0 = static_cast<Sample>((1.0 + alpha * A) / a0);
    b1 = static_cast<Sample>((-2.0 * cw) / a0);
    b2 = static_cast<Sample>((1.0 - alpha * A) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha / A) / a0);
}

template <typename Sample>
void NamAmpEngine::BiquadOf<Sample>::setHPF(double sr, double freq, double q) {
    const double w0 = 2.0 * kPi * std::clamp(freq, 10.0, sr * 0.45) / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));

    const double a0 = 1.0 + alpha;
    b0 = static_cast<Sample>(((1.0 + cw) * 0.5) / a0);
    b1 = static_cast<Sample>((-(1.0 + cw)) / a0);
    b2 = static_cast<Sample>(((1.0 + cw) * 0.5) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha) / a0);
}

template <typename Sample>
void NamAmpEngine::BiquadOf<Sample>::setLPF(double sr, double freq, double q) {
    const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.48) / sr;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));

    const double a0 = 1.0 + alpha;
    b0 = static_cast<Sample>(((1.0 - cw) * 0.5) / a0);
    b1 = static_cast<Sample>((1.0 - cw) / a0);
    b2 = static_cast<Sample>(((1.0 - cw) * 0.5) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha) / a0);
}

// ============================================================================
// New built-in voices (R39)
// ============================================================================

// Fitted to measurements, see iterations/11-buzz-mzero.md (BUZZ) and 11-lead-slo.md (LEAD). Frequencies in Hz, gains in dB.
struct NamAmpEngine::DriveVoice {
    struct Peak { double freq, q, gainDb; };
    double inputHpf, inputHpfQ; // before everything, in the tone stack
    Peak pre;
    double preLpf;
    std::array<double, 3> gainDb; // of the stages at Gain 5
    std::array<double, 3> bias, asym;
    std::array<double, 4> between; // high-pass, low-pass after stage 1; after stage 2
    double lowCut, lowCutQ;
    std::array<Peak, 3> post;
    double topLpf, topLpfQ; // after everything, in the tone stack
    double levelDb;
    // Taken off the knob's 1.72 above Gain 5: a stage then ends at 1.86 - topCut / 2 of its gain (11-lead-alias).
    double topCut = 0.0;
};

const NamAmpEngine::DriveVoice* NamAmpEngine::driveVoice(int voice) noexcept {
    static constexpr DriveVoice buzz{
        25.8, 0.446, {726, 0.305, 6.33}, 7620,
        {34.49, 24.37, 3.39}, {0.16, -0.43, 0.25}, {0.09, 0.32, 0.11},
        {84.2, 5360, 21.7, 5560},
        53.4, 0.918, {{{71.6, 1.69, 1.33}, {467, 0.332, -9.81}, {4130, 0.546, -2.4}}},
        13700, 0.943, -4.9};
    static constexpr DriveVoice lead{
        33, 0.419, {933, 0.252, 17.56}, 6920,
        {24.41, 20.93, 3.51}, {0.06, -0.27, 0.29}, {0.17, 0.19, 0.15},
        {41.9, 3490, 14.9, 17500},
        28.1, 1.18, {{{99.5, 1.29, 6.59}, {458, 0.481, -9.82}, {6000, 0.492, -0.75}}},
        17200, 0.88, -8.25,
        1.02}; // the full 1.86 at Gain 10 aliased more than the former "singing" LEAD
    // RHYTHM (R103): MESA Dual Rectifier 2025 "RHYTHM #3", see iterations/11-rhythm-rectifier.md.
    static constexpr DriveVoice rhythm{
        86.31, 1.081, {1662, 0.3039, 10.16}, 1.088e+04,
        {18.55, 16.65, 27.88}, {0.04418, -0.2421, 0.2402}, {0.1746, 0.06382, 0.1447},
        {382.2, 5303, 20.36, 3109},
        20.32, 0.4629, {{{105.1, 1.567, 9.875}, {642.7, 0.3104, -8.973}, {1560, 0.3468, -1.758}}},
        9579, 1.026, -7.01};
    if (voice == kVoiceRhythm) return &rhythm;
    return voice == kVoiceBuzz ? &buzz : voice == kVoiceLead ? &lead : nullptr;
}

void NamAmpEngine::DriveStages::reset() noexcept {
    for (auto& f : pre) f.reset();
    for (auto& f : between) f.reset();
    for (auto& f : post) f.reset();
    up.fill({});
    down.fill({});
}

void NamAmpEngine::DriveStages::prepare(double sr, const DriveVoice& v) noexcept {
    voice = &v;
    pre[0].setPeak(sr, v.pre.freq, v.pre.q, v.pre.gainDb);
    pre[1].setLPF(sr, v.preLpf, 0.6);
    for (size_t i = 0; i < between.size(); i += 2) {
        between[i].setHPF(2.0 * sr, v.between[i], 0.6);
        between[i + 1].setLPF(2.0 * sr, v.between[i + 1], 0.6);
    }
    post[0].setHPF(sr, v.lowCut, v.lowCutQ);
    for (size_t i = 0; i < v.post.size(); ++i)
        post[i + 1].setPeak(sr, v.post[i].freq, v.post[i].q, v.post[i].gainDb);
    for (size_t i = 0; i < offset.size(); ++i) {
        offset[i] = std::tanh(v.bias[i]);
        gain[i] = std::pow(10.0, v.gainDb[i] / 20.0);
    }
    level = std::pow(10.0, v.levelDb / 20.0);
}

template <bool Settle>
double NamAmpEngine::DriveStages::run(double x, float gain01, float sagComp) noexcept {
    const auto filter = [](Biquad& f, double in) noexcept {
        if constexpr (Settle) return f.settle(in);
        else return f.process(in);
    };
    const auto allPass = [](AllPass& f, double in, [[maybe_unused]] double c) noexcept {
        if constexpr (Settle) return f.settle(in);
        else return f.process(in, c);
    };
    constexpr std::array<double, 4> kHalfBand{0.0798664262, 0.2838293431, 0.5453236451, 0.8344118914};

    const double in = filter(pre[1], filter(pre[0], x));
    std::array<double, 2> s{allPass(up[2], allPass(up[0], in, kHalfBand[0]), kHalfBand[2]),
                            allPass(up[3], allPass(up[1], in, kHalfBand[1]), kHalfBand[3])};
    // Every stage from 0.14 (Gain 0) over 1 (Gain 5) to 1.86 (Gain 10; LEAD: 1.35) of its gain.
    double knob = 0.14 + 1.72 * static_cast<double>(gain01);
    knob -= voice->topCut * std::max(0.0, static_cast<double>(gain01) - 0.5);
    const std::array<double, 3> g{gain[0] * knob, gain[1] * knob, gain[2] * knob * static_cast<double>(sagComp)};
    for (auto& v : s)
        for (size_t stage = 0; stage < g.size(); ++stage) {
            const double shifted = v * g[stage] + voice->bias[stage];
            const double driven = shifted > 0.0 ? shifted * (1.0 + voice->asym[stage]) : shifted;
            v = static_cast<double>(std::tanh(static_cast<float>(driven))) - offset[stage];
            if (stage < 2)
                v = filter(between[2 * stage + 1], filter(between[2 * stage], v));
        }
    double out = 0.5 * (allPass(down[2], allPass(down[0], s[1], kHalfBand[0]), kHalfBand[2])
                        + allPass(down[3], allPass(down[1], s[0], kHalfBand[1]), kHalfBand[3]));
    for (auto& f : post) out = filter(f, out);
    return out * level;
}

// ============================================================================
// CLEAN (R103)
// ============================================================================

// Fitted to the capture "73 Twin N676 DI" at unity input, Gain 5, on quiet and hot DI: iterations/11-clean-range.md.
namespace {
constexpr double kCleanBias = -0.237, kCleanNegativeKnee = 1.17;

// The clipper of CLEAN: a soft knee at 1 above zero and at kCleanNegativeKnee below; the bias gives the even harmonics.
double cleanKnee(double v) noexcept {
    const double k = v > 0.0 ? v : v / kCleanNegativeKnee;
    return v / std::sqrt(1.0 + k * k);
}
// Its antiderivative, zero at zero.
double cleanKneeArea(double v) noexcept {
    const double k = v > 0.0 ? 1.0 : kCleanNegativeKnee;
    return k * (std::sqrt(k * k + v * v) - k);
}
} // namespace

void NamAmpEngine::CleanStages::reset() noexcept {
    for (auto& f : pre) f.reset();
    for (auto& f : post) f.reset();
    up.fill({});
    down.fill({});
    knob = -1.0f;
    last = kCleanBias;
    lastArea = cleanKneeArea(kCleanBias);
}

void NamAmpEngine::CleanStages::prepare(double sr) noexcept {
    pre[0].setHPF(sr, 30.2, 0.7);
    pre[1].setLowShelf(sr, 72.5, 0.528, 8.34);
    pre[2].setPeak(sr, 479.0, 0.467, -8.84);
    pre[3].setHighShelf(sr, 2436.0, 0.6, 7.15);
    post[0].setLowShelf(sr, 168.4, 0.6, 2.44);
    post[1].setPeak(sr, 439.3, 1.139, -3.48);
    post[2].setPeak(sr, 1679.0, 0.624, 2.54);
    post[3].setHighShelf(sr, 9553.0, 0.6, 2.90);
}

double NamAmpEngine::CleanStages::run(double x, float gain01) noexcept {
    constexpr std::array<double, 4> kHalfBand{0.0798664262, 0.2838293431, 0.5453236451, 0.8344118914};
    constexpr double kDriveDb = 9.84, kLevelDb = 1.43;
    if (gain01 != knob) { // the logarithm and the powers, only while the knob moves
        knob = gain01;
        // Small signal: -11.6 dB at Gain 0, 0 at 5, +4.8 at 10. Above 5 the knob also drives the clipper harder
        // than it raises the level (+12 dB at 10), so the amp starts to break up.
        const double gain = std::clamp(static_cast<double>(gain01), 0.0, 1.0);
        const double smallDb = 20.0 * std::log10((1.0 + 5.6 * gain) / 3.8);
        const double driveDb = gain > 0.5 ? (gain - 0.5) * 24.0 : smallDb;
        drive = std::pow(10.0, (kDriveDb + driveDb) / 20.0);
        level = std::pow(10.0, (kLevelDb + smallDb - driveDb) / 20.0);
    }
    const double rest = cleanKnee(kCleanBias);

    for (auto& f : pre) x = f.process(x);
    std::array<double, 2> s{up[2].process(up[0].process(x, kHalfBand[0]), kHalfBand[2]),
                            up[3].process(up[1].process(x, kHalfBand[1]), kHalfBand[3])};
    // The mean of the knee between two samples (first-order antiderivative anti-aliasing), in time order.
    for (auto& v : s) {
        const double u = v * drive + kCleanBias;
        const double area = cleanKneeArea(u), step = u - last;
        v = (std::abs(step) > 1.0e-6 ? (area - lastArea) / step : cleanKnee(0.5 * (u + last))) - rest;
        last = u;
        lastArea = area;
    }
    double out = 0.5 * (down[2].process(down[0].process(s[1], kHalfBand[0]), kHalfBand[2])
                        + down[3].process(down[1].process(s[0], kHalfBand[1]), kHalfBand[3]));
    for (auto& f : post) out = f.process(out);
    return out * level;
}

// ============================================================================
// ToneStack & BuiltinTubeState
// ============================================================================

void NamAmpEngine::ToneStack::reset() noexcept {
    clearFilters();
    dcFromBuiltin = false;
    coeffsValid = false;
}

void NamAmpEngine::ToneStack::clearFilters() noexcept {
    preBright.reset();
    preTightHpf.reset();
    bassShelf.reset();
    midPeak.reset();
    trebleShelf.reset();
    presencePeak.reset();
    depthShelf.reset();
    for (auto& f : rhythm) f.reset();
    dcBlock.reset();
    dcLevel = 0.0;
    fizzLpf.reset();
}

void NamAmpEngine::ToneStack::update(double sr, int voice, const AmpChannelParams& p, bool isNamActive) {
    if (coeffsValid &&
        lastSr == sr &&
        lastVoice == voice &&
        lastIsNam == isNamActive &&
        lastBass == p.bass &&
        lastMid == p.mid &&
        lastTreble == p.treble &&
        lastPresence == p.presence &&
        lastDepth == p.depth &&
        lastBright == p.bright) {
        return;
    }

    const int ampChannel = channelOfVoice(voice);
    const DriveVoice* drive = isNamActive ? nullptr : driveVoice(voice);
    const double brightDb = (p.bright && ampChannel == 0) ? 4.5 : 0.0;
    preBright.setHighShelf(sr, 2600.0, 0.707, brightDb);

    // Subtle sub-cleanup HPF before built-in high-gain stages; bypassed (14 Hz) for NAM.
    const double hpfFreq = isNamActive ? 14.0
                         : (ampChannel == 3 ? 82.0 : (ampChannel == 2 ? 78.0 : 28.0));
    preTightHpf.setHPF(sr, drive != nullptr ? drive->inputHpf : hpfFreq, drive != nullptr ? drive->inputHpfQ : 0.707);

    if (!std::exchange(rhythmKnobs, !isNamActive && voice == 1) && rhythmKnobs)
        for (auto& f : rhythm) f.reset(); // not run by the other amps: they hold an old note
    setToneFilters(sr, ampChannel, p.bass, p.mid, p.treble, p.presence, p.depth);
    dcBlock.setHPF(sr, 18.0, 0.707);
    if (drive != nullptr)
        fizzLpf.setLPF(sr, drive->topLpf, drive->topLpfQ);
    else // NAM and the Twin of CLEAN are open at the top
        fizzLpf.setLPF(sr, isNamActive || ampChannel == 0 ? 19500.0 : (ampChannel == 3 ? 8600.0 : 8200.0), 0.707);

    coeffsValid = true;
    lastSr = sr;
    lastVoice = voice;
    lastIsNam = isNamActive;
    lastBass = p.bass;
    lastMid = p.mid;
    lastTreble = p.treble;
    lastPresence = p.presence;
    lastDepth = p.depth;
    lastBright = p.bright;
}

void NamAmpEngine::ToneStack::setToneFilters(double sr, int ampChannel, float bass, float mid, float treble,
                                              float presence, float depth) {
    // At 5.0 (noon), all tone controls are 0 dB neutral so NAM captures stay 100% faithful at noon!
    const double bassDb     = (static_cast<double>(bass) - 5.0) * 1.3;      // -6.5..+6.5 dB
    const double midDb      = (static_cast<double>(mid) - 5.0) * 1.1;       // -5.5..+5.5 dB
    const double trebleDb   = (static_cast<double>(treble) - 5.0) * 1.3;    // -6.5..+6.5 dB
    const double presenceDb = (static_cast<double>(presence) - 5.0) * 1.3;  // -6.5..+6.5 dB
    const double depthDb    = (static_cast<double>(depth) - 5.0) * 1.2;     // -6.0..+6.0 dB

    // Channel-tailored interactive tonestack frequencies (Clean / Rust / Hot / BuzzÖuter)
    const double bassFreq   = (ampChannel == 0) ? 140.0 : (ampChannel == 1 ? 125.0 : (ampChannel == 2 ? 115.0 : 120.0));
    const double midFreq    = (ampChannel == 0) ? 620.0 : (ampChannel == 1 ? 760.0 : (ampChannel == 2 ? 850.0 : 820.0));
    const double trebleFreq = (ampChannel == 0) ? 2400.0 : (ampChannel == 1 ? 2900.0 : (ampChannel == 2 ? 3200.0 : 3050.0));

    bassShelf.setLowShelf(sr, bassFreq, 0.75, bassDb);
    midPeak.setPeak(sr, midFreq, 0.85, midDb);
    trebleShelf.setHighShelf(sr, trebleFreq, 0.75, trebleDb);
    if (rhythmKnobs) {
        // Fitted to the reference RST (21-presence-shape.py fit): frequency and Q are fixed, these dB follow the knob.
        static constexpr double kKnob[] = {0.0, 2.5, 5.0, 7.5, 8.75, 10.0};
        const auto at = [](float knob, const double (&db)[6]) {
            const double x = std::clamp(static_cast<double>(knob), 0.0, 10.0);
            int i = 0;
            while (i < 4 && x > kKnob[i + 1]) ++i;
            return db[i] + (x - kKnob[i]) / (kKnob[i + 1] - kKnob[i]) * (db[i + 1] - db[i]);
        };
        rhythm[0].setLowShelf(sr, 241.8, 0.683, at(presence, {-0.08, 0.0, 0.0, -0.22, -0.99, -2.18}));
        rhythm[1].setPeak(sr, 3537.9, 0.35, at(presence, {0.35, 0.11, 0.0, -0.19, 2.15, 13.0}));
        rhythm[2].setHighShelf(sr, 695.3, 0.472, at(presence, {-0.88, -0.42, 0.0, 1.79, 2.78, -4.59}));
        rhythm[3].setLowShelf(sr, 123.9, 0.654, at(depth, {-2.19, -3.32, 0.0, 4.16, 5.745, 7.33}));
        rhythm[4].setLowShelf(sr, 507.0, 0.368, at(depth, {-6.64, -1.73, 0.0, -0.17, -0.41, -0.65}));
    } else {
        presencePeak.setPeak(sr, 4100.0, 0.9, presenceDb);
        depthShelf.setLowShelf(sr, 92.0, 0.8, depthDb);
    }

    lastBass = bass;
    lastMid = mid;
    lastTreble = treble;
    lastPresence = presence;
    lastDepth = depth;
}

void NamAmpEngine::BuiltinTubeState::reset() noexcept {
    stage1Hpf.reset();
    stage2Hpf.reset();
    stage3Lpf.reset();
    powerLpf.reset();
    voicingLow.reset();
    voicingMid.reset();
    driveStages.reset();
    cleanStages.reset();
    lastVoice_ = -1;
    sagEnv = 0.0f;
}

void NamAmpEngine::BuiltinTubeState::prepare(double sr) {
    sr_ = std::max(8000.0, sr);
    stage1Hpf.setHPF(sr_, 95.0, 0.707);
    stage2Hpf.setHPF(sr_, 135.0, 0.707);
    stage3Lpf.setLPF(sr_, 6400.0, 0.707);
    powerLpf.setLPF(sr_, 7800.0, 0.707);
    sagAttack = static_cast<float>(0.004 * 48000.0 / sr_);
    sagRelease = static_cast<float>(0.0003 * 48000.0 / sr_);
    voicingLow.reset();
    voicingMid.reset();
    lastVoice_ = -1;
}

bool NamAmpEngine::BuiltinTubeState::updateVoicing(int voice) noexcept {
    if (voice == lastVoice_)
        return false;
    if (const auto* v = driveVoice(voice)) {
        driveStages.prepare(sr_, *v);
        lastVoice_ = voice;
        return true;
    }
    if (voice == 0) {
        cleanStages.prepare(sr_);
        sagEnv = 0.0f; // CLEAN does not follow it: the next overdriven channel would start with what the last one left
        lastVoice_ = voice;
        return true;
    }
    const int ampChannel = voice; // a legacy voice

    // Inter-stage coupling HPF.
    stage1Hpf.setHPF(sr_, 95.0, 0.707);
    if (ampChannel == 3) {
        voicingLow.setLowShelf(sr_, 120.0, 0.75, 2.0);
        voicingMid.setPeak(sr_, 780.0, 0.85, -3.5);
    } else {
        // HOT (channel 2)
        voicingLow.setLowShelf(sr_, 115.0, 0.75, 2.5);
        voicingMid.setPeak(sr_, 850.0, 0.80, -5.0);
    }
    lastVoice_ = voice;
    return true;
}

// One sample through the stages, or (Settle) the filters set to their steady state for a constant input x.
template <bool Settle>
float NamAmpEngine::BuiltinTubeState::runStages(float x, int voice, float gain01) noexcept {
    if (voice == 0) { // Bright acts before the stages (ToneStack)
        if constexpr (Settle) { // x is 0, and so is the output: the clipper is taken about its bias
            cleanStages.reset();
            return 0.0f;
        } else {
            return static_cast<float>(cleanStages.run(static_cast<double>(x), gain01));
        }
    }
    if (isDriveVoice(voice)) {
        if constexpr (!Settle) {
            const float level = std::abs(x);
            sagEnv += (level > sagEnv ? sagAttack : sagRelease) * (level - sagEnv);
        }
        return static_cast<float>(driveStages.run<Settle>(static_cast<double>(x), gain01, 1.0f / (1.0f + 0.35f * sagEnv)));
    }
    const int ampChannel = voice;
    const auto run = [](Biquad& filter, double in) noexcept {
        if constexpr (Settle) return filter.settle(in);
        else return filter.process(in);
    };

    // Power supply sag envelope
    if constexpr (!Settle) {
        const float ax = std::abs(x);
        sagEnv += (ax > sagEnv ? 0.004f : 0.0003f) * (ax - sagEnv);
    }
    const float sagComp = 1.0f / (1.0f + 0.35f * sagEnv);

    float out = 0.0f;
    if (ampChannel == 3) {
        // BUZZ: Raw, gritty BuzzÖuter alt-metal / punk-metal multi-stage asymmetric saturation
        const float drive1 = 1.6f + gain01 * 20.0f;
        float s = softTriode(x * drive1, 0.20f, 0.34f);
        s = static_cast<float>(run(stage1Hpf, static_cast<double>(s)));
        s = softTriode(s * (1.6f + gain01 * 7.0f), -0.24f, 0.40f);
        s = static_cast<float>(run(stage2Hpf, static_cast<double>(s)));
        s = softTriode(s * (1.5f + gain01 * 4.5f), 0.14f, 0.26f);
        s = static_cast<float>(run(stage3Lpf, static_cast<double>(s)));
        s = std::tanh(s * (1.5f + gain01 * 2.1f) * sagComp);
        out = s * 0.29f;
    } else {
        // HOT: Ultra-high-gain modern tight lead & chug (asymmetric power stage retains even harmonics)
        const float drive1 = 1.6f + gain01 * 24.5f;
        float s = softTriode(x * drive1, 0.18f, 0.28f);
        s = static_cast<float>(run(stage1Hpf, static_cast<double>(s)));
        s = softTriode(s * (1.6f + gain01 * 8.5f), -0.22f, 0.38f);
        s = static_cast<float>(run(stage2Hpf, static_cast<double>(s)));
        s = softTriode(s * (1.6f + gain01 * 5.0f), 0.22f, 0.35f);
        s = static_cast<float>(run(stage3Lpf, static_cast<double>(s)));
        s = softTriode(s * (1.5f + gain01 * 2.1f) * sagComp, 0.14f, 0.24f);
        out = s * 0.28f;
    }

    return static_cast<float>(run(powerLpf, run(voicingMid, run(voicingLow, static_cast<double>(out)))));
}

float NamAmpEngine::BuiltinTubeState::processSample(float x, int voice, float gain01) noexcept {
    return runStages<false>(x, voice, gain01);
}

float NamAmpEngine::BuiltinTubeState::settle(int voice, float gain01) noexcept {
    return runStages<true>(0.0f, voice, gain01);
}

// ============================================================================
// LoadedNam
// ============================================================================

namespace {
double besselI0(double x) noexcept {
    const double y = 0.25 * x * x;
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k < 32; ++k) {
        term *= y / (static_cast<double>(k) * static_cast<double>(k));
        sum += term;
        if (term < 1.0e-15 * sum)
            break;
    }
    return sum;
}

double sincNorm(double x) noexcept {
    if (std::abs(x) < 1.0e-12)
        return 1.0;
    const double px = juce::MathConstants<double>::pi * x;
    return std::sin(px) / px;
}
} // namespace

void NamAmpEngine::LoadedNam::ResamplerTable::build(double ratio, int halfWidthBase, Window window,
                                                    double beta, double cutoffFrac) {
    const double scale = std::max(1.0, ratio);
    halfTaps = std::max(4, static_cast<int>(std::ceil(static_cast<double>(halfWidthBase) * scale)));
    taps = 2 * halfTaps;
    const double fc = 0.5 * cutoffFrac / scale;
    const double i0Beta = (window == Window::Kaiser) ? besselI0(beta) : 1.0;
    coeffs.assign(static_cast<size_t>(kNumPhases + 1) * static_cast<size_t>(taps), 0.0f);

    for (int ph = 0; ph <= kNumPhases; ++ph) {
        const double frac = static_cast<double>(ph) / static_cast<double>(kNumPhases);
        float* row = coeffs.data() + static_cast<size_t>(ph) * static_cast<size_t>(taps);
        double sum = 0.0;
        for (int k = 0; k < taps; ++k) {
            // Center of impulse response is at input position (halfTaps - 1) + frac.
            const double t = static_cast<double>(k - (halfTaps - 1)) - frac;
            const double u = t / static_cast<double>(halfTaps);
            double w = 0.0;
            if (std::abs(u) < 1.0) {
                if (window == Window::Kaiser)
                    w = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - u * u))) / i0Beta;
                else
                    w = sincNorm(u);
            }
            const double h = (2.0 * fc * sincNorm(2.0 * fc * t)) * w;
            row[k] = static_cast<float>(h);
            sum += h;
        }
        if (std::abs(sum) > 1.0e-12) {
            const float inv = static_cast<float>(1.0 / sum);
            for (int k = 0; k < taps; ++k)
                row[k] *= inv;
        }
    }
}

// DC group delay (host samples) of the host -> model -> host converter chain with an identity model,
// measured on an impulse in 64-sample blocks (centroid of the response). Runs on the loading thread only.
double NamAmpEngine::LoadedNam::measureResamplerLatency(double hostSr, double modelSr, int prime,
                                                      const ResamplerTable& upTbl, const ResamplerTable& downTbl) {
    constexpr int kBlock = 64, kBlocks = 64;
    StreamResampler up, down;
    up.prepare(kBlock, &upTbl);
    down.prepare(kBlock * 4, &downTbl);
    down.prime(prime);
    const double upRatio = hostSr / modelSr, downRatio = modelSr / hostSr;
    std::vector<float> in(kBlock, 0.0f), mid(static_cast<size_t>(kBlock * 4), 0.0f);
    std::vector<float> out(static_cast<size_t>(kBlock));
    double sum = 0.0, moment = 0.0;
    for (int b = 0; b < kBlocks; ++b) {
        std::fill(in.begin(), in.end(), 0.0f);
        if (b == 0) in[8] = 1.0f;
        up.push(in.data(), kBlock);
        const int m = up.availableOutputs(upRatio, kBlock * 4);
        if (m > 0) {
            up.pull(upRatio, mid.data(), m);
            down.push(mid.data(), m);
        }
        down.pull(downRatio, out.data(), kBlock);
        for (int i = 0; i < kBlock; ++i) {
            sum += out[static_cast<size_t>(i)];
            moment += out[static_cast<size_t>(i)] * static_cast<double>(b * kBlock + i - 8);
        }
    }
    if (std::abs(sum) < 1.0e-6)
        return 0.0;
    return std::max(0.0, moment / sum);
}

void NamAmpEngine::LoadedNam::prepareForHost(double hostSr, int maxBlock) {
    hostSampleRate = hostSr;
    const double modelSr = (expectedSampleRate > 0.0) ? expectedSampleRate : hostSr;
    const bool supportsArbitrary = dspL && dspL->SupportsArbitrarySampleRate();

    needsResample = (!supportsArbitrary) && (std::abs(hostSr - modelSr) > 1.0);
    const double runRate = needsResample ? modelSr : hostSr;
    const int maxRunBlock = needsResample
                                ? static_cast<int>(std::ceil(static_cast<double>(maxBlock) * (modelSr / hostSr))) + 64
                                : maxBlock + 64;

    this->runRate = runRate;
    this->maxRunBlock = maxRunBlock;
    if (dspL) dspL->Reset(runRate, maxRunBlock);
    if (dspR) dspR->Reset(runRate, maxRunBlock);

    // Polyphase windowed-sinc stream converters (11-nam-resample): host -> model (up*) and model -> host (down*).
    // Kaiser-24 (beta = 9.2, cutoffFrac = 0.85) keeps 0..16 kHz flat (< 0.01 dB) and attenuates aliasing < -90 dB.
    const int maxHostBlock = std::max(1, maxBlock);
    resamplerLatency = 0.0;
    if (needsResample) {
        const double upRatio = hostSr / modelSr;
        const double downRatio = modelSr / hostSr;
        upTable.build(upRatio);
        downTable.build(downRatio);
        upL.prepare(maxHostBlock, &upTable);
        upR.prepare(maxHostBlock, &upTable);
        downL.prepare(maxRunBlock, &downTable);
        downR.prepare(maxRunBlock, &downTable);
        const int prime = (downRatio < 1.0) ? 1 : 0;
        downL.prime(prime); downR.prime(prime);
        downPrime = prime;
        resamplerLatency = measureResamplerLatency(hostSr, modelSr, prime, upTable, downTable);
    } else {
        upL.prepare(maxHostBlock, nullptr); upR.prepare(maxHostBlock, nullptr);
        downL.prepare(maxRunBlock, nullptr); downR.prepare(maxRunBlock, nullptr);
        downPrime = 0;
    }

    resampIn.assign(static_cast<size_t>(maxRunBlock), 0.0f);
    resampOut.assign(static_cast<size_t>(maxRunBlock), 0.0f);
    namIn.assign(static_cast<size_t>(maxRunBlock), 0.0);
    namOut.assign(static_cast<size_t>(maxRunBlock), 0.0);
}

void NamAmpEngine::LoadedNam::resetState() {
    // Same state as prepareForHost() leaves behind, without reallocating the converter buffers: a core rebuilt and
    // pre-warmed by Reset, empty converters, the model -> host FIFO primed with its zeros.
    if (dspL) dspL->Reset(runRate, maxRunBlock);
    if (dspR) dspR->Reset(runRate, maxRunBlock);
    upL.reset(); upR.reset();
    downL.reset(); downR.reset();
    if (needsResample) {
        downL.prime(downPrime);
        downR.prime(downPrime);
    }
    for (auto& core : cores) {
        core.state.store(Core::Playing, std::memory_order_relaxed);
        core.played = core.used = false;
        core.idleSamples = 0;
    }
}

void NamAmpEngine::LoadedNam::flush(bool isRight) noexcept {
    const juce::ScopedNoDenormals noDenormals; // on every thread, for the same samples
    auto& dsp = isRight ? *dspR : *dspL;
    // What Reset() would run. Models that do not tell (slimmable WaveNet) get what the core gives an LSTM.
    int remaining = dsp.GetPrewarmSamples();
    if (remaining <= 0)
        remaining = static_cast<int>(0.5 * runRate);
    std::array<double, 256> in, out;
    const int chunk = std::min(static_cast<int>(in.size()), std::max(1, maxRunBlock));
    for (; remaining > 0; remaining -= chunk) {
        in.fill(0.0);
        double* inPtr = in.data();
        double* outPtr = out.data();
        dsp.process(&inPtr, &outPtr, chunk);
    }
}

bool NamAmpEngine::LoadedNam::aheadOfClock(const Core& core, double nowMs) const noexcept {
    const double playedMs = static_cast<double>(core.idleSamples) * 1000.0 / hostSampleRate;
    return playedMs - (nowMs - core.idleSinceMs) >= 0.5 * kIdleMs;
}

NamAmpEngine::CoreStart NamAmpEngine::LoadedNam::takeCore(bool isRight) noexcept {
    auto& core = cores[isRight ? 1 : 0];
    core.used = true;
    int state = core.state.load(std::memory_order_acquire);
    if (state == Core::Stale && core.state.compare_exchange_strong(state, Core::Playing, std::memory_order_acq_rel, std::memory_order_acquire))
        state = Core::Playing;
    if (state == Core::Cleaning)
        return CoreStart::Busy;
    if (!std::exchange(core.played, true)) // loaded or reset: pre-warmed with silence (05-nam-start-click)
        return CoreStart::FromSilence;
    if (state == Core::Clean) {
        core.state.store(Core::Playing, std::memory_order_relaxed);
        return CoreStart::FromSilence;
    }
    // Idle long enough, but nobody has cleaned it. A render does it here; live there is no time for that.
    if (static_cast<double>(core.idleSamples) * 1000.0 >= kIdleMs * hostSampleRate && aheadOfClock(core, wallClockMs())) {
        flush(isRight);
        return CoreStart::FromSilence;
    }
    return CoreStart::AsIs;
}

void NamAmpEngine::LoadedNam::endBlock(int numSamples, double nowMs) noexcept {
    for (auto& core : cores) {
        if (std::exchange(core.used, false)) {
            core.idleSamples = 0;
            core.idleSinceMs = nowMs;
            continue;
        }
        if (!core.played || core.state.load(std::memory_order_relaxed) != Core::Playing)
            continue;
        core.idleSamples += numSamples;
        const double idleMs = std::max(nowMs - core.idleSinceMs,
                                       static_cast<double>(core.idleSamples) * 1000.0 / hostSampleRate);
        // A render keeps the core: the housekeeping runs by the clock and would reach it at a random sample.
        if (idleMs >= kIdleMs && !aheadOfClock(core, nowMs))
            core.state.store(Core::Stale, std::memory_order_release);
    }
}

void NamAmpEngine::LoadedNam::cleanIdleCores() noexcept {
    for (size_t c = 0; c < cores.size(); ++c) {
        auto& state = cores[c].state;
        int expected = Core::Stale;
        if (!state.compare_exchange_strong(expected, Core::Cleaning, std::memory_order_acq_rel))
            continue;
        flush(c == 1);
        state.store(Core::Clean, std::memory_order_release);
    }
}

float NamAmpEngine::LoadedNam::startFromSilence(bool isRight, bool applyLoudnessNorm) noexcept {
    const float level = silentOutput(applyLoudnessNorm);
    if (needsResample) {
        (isRight ? upR : upL).reset();
        (isRight ? downR : downL).settle(level, downPrime);
    }
    return level;
}

void NamAmpEngine::LoadedNam::processMono(float* data, int numSamples, bool isRight, bool applyLoudnessNorm) {
    auto* dsp = (isRight && dspR) ? dspR.get() : dspL.get();
    if (!dsp || numSamples <= 0)
        return;

    const float gain = normGain(applyLoudnessNorm);

    if (!needsResample) {
        const int maxChunk = static_cast<int>(namIn.size());
        if (maxChunk <= 0)
            return;
        for (int offset = 0; offset < numSamples; offset += maxChunk) {
            const int n = std::min(numSamples - offset, maxChunk);
            float* chunkData = data + offset;
            for (int i = 0; i < n; ++i)
                namIn[static_cast<size_t>(i)] = static_cast<double>(chunkData[i]);

            double* inPtr = namIn.data();
            double* outPtr = namOut.data();
            dsp->process(&inPtr, &outPtr, n);

            for (int i = 0; i < n; ++i) {
                chunkData[i] = cleanOutput(static_cast<float>(namOut[static_cast<size_t>(i)]) * gain);
            }
        }
        return;
    }

    // host -> model (continuous stream) -> NAM -> host; each host chunk yields exactly chunkHost outputs.
    const double upRatio = hostSampleRate / expectedSampleRate;     // host samples per model sample
    const double downRatio = expectedSampleRate / hostSampleRate;   // model samples per host sample
    const int resampCap = static_cast<int>(resampIn.size());
    if (resampCap <= 0)
        return;
    const int upTaps = upTable.taps;
    const int maxHostChunk = std::max(1, static_cast<int>(upL.fifo.size()) - upTaps - 32);

    auto& up = isRight ? upR : upL;
    auto& down = isRight ? downR : downL;

    for (int offset = 0; offset < numSamples; offset += maxHostChunk) {
        const int chunkHost = std::min(numSamples - offset, maxHostChunk);
        float* chunkData = data + offset;

        up.push(chunkData, chunkHost);
        const int modelSamples = up.availableOutputs(upRatio, resampCap);
        if (modelSamples > 0) {
            up.pull(upRatio, resampIn.data(), modelSamples);
            for (int i = 0; i < modelSamples; ++i)
                namIn[static_cast<size_t>(i)] = static_cast<double>(resampIn[static_cast<size_t>(i)]);

            double* inPtr = namIn.data();
            double* outPtr = namOut.data();
            dsp->process(&inPtr, &outPtr, modelSamples);

            for (int i = 0; i < modelSamples; ++i) {
                resampOut[static_cast<size_t>(i)] = cleanOutput(static_cast<float>(namOut[static_cast<size_t>(i)]) * gain);
            }
            down.push(resampOut.data(), modelSamples);
        }
        down.pull(downRatio, chunkData, chunkHost);
    }
}

// ============================================================================
// NamAmpEngine
// ============================================================================

struct NamAmpEngine::NamRequest {
    // Written once before the ticket is handed out, then read-only.
    Slot* slot = nullptr; // nullptr: rejected at once
    juce::File file;
    juce::String displayName;
    int toneId = 0;
    int modelId = 0;
    juce::String gear;
    juce::uint64 seq = 0;
    // Guarded by loadMutex_.
    bool done = false;
    bool superseded = false;
    juce::String error;
};

double (*NamAmpEngine::wallClockMs)() noexcept = []() noexcept { return juce::Time::getMillisecondCounterHiRes(); };

NamAmpEngine::NamAmpEngine() {
    for (auto& slot : retiredSlots_)
        slot.store(nullptr, std::memory_order_relaxed);
}

NamAmpEngine::~NamAmpEngine() {
    for (auto& slot : slots_) {
        delete slot.active.exchange(nullptr);
        delete slot.pending.exchange(nullptr);
    }
    delete incoming_;
    for (auto& pedal : pedals_) {
        delete pedal.slot.active.exchange(nullptr);
        delete pedal.slot.pending.exchange(nullptr);
    }
    collectGarbage();
}

void NamAmpEngine::prepare(double sampleRate, int maxBlockSize) {
    // Held throughout: no loader thread may publish a model (or read sampleRate_) while the slots are re-prepared.
    const std::lock_guard<std::mutex> loadLock(loadMutex_);

    sampleRate_ = std::max(8000.0, sampleRate);
    maxBlockSize_ = std::max(64, maxBlockSize);
    crossfadeTotalSamples_ = std::max(64, static_cast<int>(sampleRate_ * 0.015));
    gainSmoothCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.010));

    stopSwap();
    voices_[0] = {};
    swapBuffer_.setSize(2, maxBlockSize_);
    for (auto& tb : tubeState_) {
        tb.reset();
        tb.prepare(sampleRate_);
    }

    pedalDry_.assign(static_cast<size_t>(maxBlockSize_), 0.0f);
    order_ = wantedOrder_.load(std::memory_order_relaxed);
    chainMix_ = 1.0f;
    chainSettleLeft_ = 0;
    chainCalled_ = chainPlayed_ = false;

    // Nothing is playing: the first block picks its channel as is, without the fade-in of a change.
    lastAmpChannel_ = -1;
    blockLength_ = previousBlock_ = usualBlock_ = 0;

    for (auto& pedal : pedals_) {
        pedal.restart();
        prepareSlotLocked(pedal.slot);
        installPublished(pedal.slot);
    }
    for (auto& slot : slots_) {
        prepareSlotLocked(slot);
        installPublished(slot);
    }
}

// process() is not running, so the published model goes in here. The replaced one is freed by the housekeeping: the
// fixed retired list is for the audio thread.
void NamAmpEngine::installPublished(Slot& slot) {
    if (LoadedNam* incoming = slot.pending.exchange(nullptr, std::memory_order_acq_rel)) {
        if (LoadedNam* old = slot.active.exchange(incoming, std::memory_order_acq_rel)) {
            std::lock_guard<std::mutex> lock(garbageMutex_);
            garbage_.emplace_back(old);
        }
    }
}

// A change that is under way is over: its model is in the slot, the voice that played is the current one.
void NamAmpEngine::stopSwap() {
    if (LoadedNam* incoming = std::exchange(incoming_, nullptr))
        if (LoadedNam* old = slots_[static_cast<size_t>(incomingChannel_)].active.exchange(incoming, std::memory_order_acq_rel)) {
            std::lock_guard<std::mutex> lock(garbageMutex_);
            garbage_.emplace_back(old);
        }
    voices_[0] = voices_[static_cast<size_t>(std::exchange(currentVoice_, 0))];
    swapLeft_ = 0;
    playedLast_ = false;
}

// The newest queued pick that can be built; otherwise the model the slot holds, again for the new sample rate.
void NamAmpEngine::prepareSlotLocked(Slot& slot) {
    while (!slot.requests.empty()) {
        const auto request = slot.requests.back();
        std::unique_ptr<LoadedNam> model;
        auto error = buildModel(*request, sampleRate_, maxBlockSize_, model);
        bool overtaken = false; // a newer pick is already in: fall through and reload that one
        if (applyRequestLocked(request, std::move(model), std::move(error), &overtaken).isEmpty() && !overtaken) {
            for (auto& older : slot.requests)
                older->done = older->superseded = true;
            slot.requests.clear();
            return;
        }
    }

    NamRequest held;
    {
        std::lock_guard<std::mutex> lock(slot.infoMutex);
        if (!slot.info.hasModel || slot.info.filePath.isEmpty())
            return;
        held.file = juce::File(slot.info.filePath);
        held.displayName = slot.info.displayName;
        held.toneId = slot.info.toneId;
        held.modelId = slot.info.modelId;
        held.gear = slot.info.gear;
    }
    std::unique_ptr<LoadedNam> model;
    if (held.file.existsAsFile() && buildModel(held, sampleRate_, maxBlockSize_, model).isEmpty())
        publishLocked(slot, std::move(model));
}

void NamAmpEngine::reset() {
    const std::lock_guard<std::mutex> serviceLock(serviceMutex_);
    stopSwap();
    auto& v = voices_[0];
    for (auto& ts : v.tone) ts.reset();
    v.fadeInLeft.fill(0);
    v.coreWasBusy.fill(false);
    v.gainsValid = false;
    for (auto& tb : tubeState_) tb.reset();
    // NAM cores keep a receptive field of history (~85 ms) that the tone-stack reset does not touch (05-nam-reset).
    for (auto& slot : slots_)
        if (auto* nam = slot.active.load(std::memory_order_acquire))
            nam->resetState();
    resetPedalLocked();
}

bool NamAmpEngine::looksLikeNamJson(const juce::File& f) {
    juce::FileInputStream in(f);
    if (! in.openedOk())
        return false;
    char head[64] = {};
    const int n = in.read(head, static_cast<int>(sizeof(head)));
    int i = 0;
    if (n >= 3 && static_cast<unsigned char>(head[0]) == 0xEF && static_cast<unsigned char>(head[1]) == 0xBB
        && static_cast<unsigned char>(head[2]) == 0xBF)
        i = 3; // UTF-8 BOM
    while (i < n && (head[i] == ' ' || head[i] == '\t' || head[i] == '\r' || head[i] == '\n'))
        ++i;
    return i < n && head[i] == '{';
}

NamSlotInfo NamAmpEngine::requestedInfo(const NamRequest& request) {
    NamSlotInfo info;
    info.hasModel = true;
    info.isAmpCab = (request.gear == "amp-cab");
    info.toneId = request.toneId;
    info.modelId = request.modelId;
    info.displayName = request.displayName.isNotEmpty() ? request.displayName : request.file.getFileNameWithoutExtension();
    info.filePath = request.file.getFullPathName();
    info.gear = request.gear;
    return info;
}

NamAmpEngine::NamTicket NamAmpEngine::registerRequest(Slot& slot, NamTicket request, bool announce) {
    if (!request->file.existsAsFile()) {
        request->error = "NAM file does not exist: " + request->file.getFullPathName();
        request->done = true;
        return request;
    }
    const std::lock_guard<std::mutex> loadLock(loadMutex_);
    request->slot = &slot;
    request->seq = ++slot.lastSeq;
    slot.requests.push_back(request);
    if (announce) {
        std::lock_guard<std::mutex> lock(slot.infoMutex);
        slot.announced = requestedInfo(*request);
        slot.announcedSeq = request->seq;
    }
    return request;
}

NamAmpEngine::NamTicket NamAmpEngine::requestNam(int ampChannel, const juce::File& namFile, const juce::String& displayName,
                                                 int toneId, int modelId, const juce::String& gear, bool announce) {
    auto request = std::make_shared<NamRequest>();
    request->file = namFile;
    request->displayName = displayName;
    request->toneId = toneId;
    request->modelId = modelId;
    request->gear = gear;
    if (ampChannel < 0 || ampChannel >= kNumChannels) {
        request->error = "Invalid amp channel index.";
        request->done = true;
        return request;
    }
    return registerRequest(slots_[static_cast<size_t>(ampChannel)], std::move(request), announce);
}

NamAmpEngine::NamTicket NamAmpEngine::requestPedal(int pedal, const juce::File& namFile, const juce::String& displayName,
                                                   int toneId, int modelId, bool announce) {
    auto request = std::make_shared<NamRequest>();
    request->file = namFile;
    request->displayName = displayName;
    request->toneId = toneId;
    request->modelId = modelId;
    request->gear = "pedal";
    if (!isPedal(pedal)) {
        request->error = "Invalid pedal index.";
        request->done = true;
        return request;
    }
    return registerRequest(pedals_[static_cast<size_t>(pedal)].slot, std::move(request), announce);
}

juce::String NamAmpEngine::completeRequest(const NamTicket& request, bool* superseded) {
    if (superseded != nullptr)
        *superseded = false;

    double rate = 0.0;
    int block = 0;
    bool needBuild = false;
    {
        const std::lock_guard<std::mutex> loadLock(loadMutex_);
        rate = sampleRate_;
        block = maxBlockSize_;
        needBuild = !request->done;
    }
    // Outside the lock: prepare(), picks and clears do not wait for this build. A prepare() that changes the rate
    // meanwhile takes the request itself, so a model built for the old rate is never published.
    std::unique_ptr<LoadedNam> model;
    juce::String error;
    if (needBuild)
        error = buildModel(*request, rate, block, model);

    const std::lock_guard<std::mutex> loadLock(loadMutex_);
    if (request->done) { // prepare() took it, a clear dropped it, or it was rejected at once
        if (superseded != nullptr)
            *superseded = request->superseded;
        return request->error;
    }
    return applyRequestLocked(request, std::move(model), std::move(error), superseded);
}

juce::String NamAmpEngine::applyRequestLocked(const NamTicket& request, std::unique_ptr<LoadedNam> model,
                                              juce::String error, bool* superseded) {
    auto& slot = *request->slot;
    request->done = true;
    slot.requests.erase(std::remove(slot.requests.begin(), slot.requests.end(), request), slot.requests.end());

    const bool overtaken = request->seq < slot.appliedSeq;
    if (overtaken) {
        request->superseded = true;
        error.clear();
    } else if (error.isEmpty()) {
        slot.appliedSeq = request->seq;
        publishLocked(slot, std::move(model));
    }
    request->error = error;
    if (superseded != nullptr)
        *superseded = overtaken;

    std::lock_guard<std::mutex> lock(slot.infoMutex);
    if (slot.announced && (slot.announcedSeq == request->seq || slot.announcedSeq <= slot.appliedSeq))
        slot.announced.reset();
    return error;
}

void NamAmpEngine::publishLocked(Slot& slot, std::unique_ptr<LoadedNam> model) {
    auto infoCopy = model->info;
    LoadedNam* prevPending = slot.pending.exchange(model.release(), std::memory_order_acq_rel);
    if (prevPending != nullptr) {
        std::lock_guard<std::mutex> lock(garbageMutex_);
        garbage_.emplace_back(prevPending);
    }

    std::lock_guard<std::mutex> lock(slot.infoMutex);
    slot.info = infoCopy;
}

bool NamAmpEngine::isLoadPending(int ampChannel) const {
    if (ampChannel < 0 || ampChannel >= kNumChannels)
        return false;
    const std::lock_guard<std::mutex> loadLock(loadMutex_);
    return !slots_[static_cast<size_t>(ampChannel)].requests.empty();
}

bool NamAmpEngine::isPedalLoadPending(int pedal) const {
    if (!isPedal(pedal))
        return false;
    const std::lock_guard<std::mutex> loadLock(loadMutex_);
    return !pedals_[static_cast<size_t>(pedal)].slot.requests.empty();
}

juce::String NamAmpEngine::loadNamModel(int ampChannel,
                                        const juce::File& namFile,
                                        const juce::String& displayName,
                                        int toneId,
                                        int modelId,
                                        const juce::String& gear) {
    return completeRequest(requestNam(ampChannel, namFile, displayName, toneId, modelId, gear, false));
}

namespace {

// 05-nam-bad-file. The NAM core trusts the sizes in the file: a zero or negative one, or fewer weights than an LSTM needs,
// makes it read outside its arrays. Checked here for the model and every model nested in it.
// Missing fields are caught by NamJsonGuard.h. Throws; buildModel() turns that into the error text of the slot.
void checkNamDimensions(const nlohmann::json& node) {
    static constexpr std::array<const char*, 17> kSizes{
        "receptive_field", "in_channels", "out_channels", "num_layers", "input_size", "hidden_size", "channels",
        "bottleneck", "condition_size", "head_size", "head_dilation", "kernel_size", "kernel_sizes", "dilations",
        "groups", "groups_input", "groups_input_mixin"};
    const auto refuse = [](const std::string& key) {
        throw std::runtime_error("the model file is damaged: wrong value of \"" + key + "\"");
    };
    if (node.is_array()) {
        for (const auto& item : node)
            if (item.is_structured()) checkNamDimensions(item);
        return;
    }
    if (!node.is_object()) return;
    for (const auto& [key, value] : node.items()) {
        if (key == "weights" || key == "metadata") continue;
        if (std::find(kSizes.begin(), kSizes.end(), key) != kSizes.end()) {
            const auto good = [](const nlohmann::json& v) {
                return v.is_number_integer() && v.get<double>() >= 1.0 && v.get<double>() <= 16777216.0;
            };
            if (value.is_array() ? value.empty() || !std::all_of(value.begin(), value.end(), good)
                                 : !value.is_null() && !good(value))
                refuse(key);
        }
        if (value.is_structured()) checkNamDimensions(value);
    }

    // WaveNet: every layer array takes what the one before it gives.
    if (const auto layers = node.find("layers"); layers != node.end()) {
        if (!layers->is_array() || layers->empty()) refuse("layers");
        const int channels = node.value("in_channels", 1);
        const auto condition = node.find("condition_dsp");
        const bool plain = condition == node.end() || condition->is_null();
        int before = channels;
        for (const auto& layer : *layers) {
            if (!layer.is_object() || layer.value("input_size", 0) != before) refuse("input_size");
            if (plain && layer.value("condition_size", 0) != channels) refuse("condition_size");
            before = layer.value("channels", 0);
        }
    }

    const auto arch = node.find("architecture"), config = node.find("config"), weights = node.find("weights");
    if (arch == node.end() || config == node.end() || weights == node.end()) return;
    if (!config->is_object() || !weights->is_array()) refuse("config");
    // Containers keep the weights in their submodels, every other architecture has its own.
    if (weights->empty() && (*arch == "WaveNet" || *arch == "LSTM" || *arch == "ConvNet" || *arch == "Linear"))
        refuse("weights");
    const auto size = [&config](const char* key, double absent) { return config->value(key, absent); };
    double needed = 0.0;
    if (*arch == "LSTM") {
        const double h = size("hidden_size", 0.0), out = size("out_channels", 1.0);
        double in = size("input_size", 0.0);
        if (in != size("in_channels", 1.0)) refuse("input_size");
        for (double layer = 0.0; layer < size("num_layers", 0.0) && needed <= 1.0e9; layer += 1.0, in = h)
            needed += 4.0 * h * (in + h) + 4.0 * h + 2.0 * h;
        needed += out * h + out;
        if (static_cast<double>(weights->size()) != needed) refuse("weights");
    }
}

} // namespace

juce::String NamAmpEngine::buildModel(const NamRequest& request, double hostRate, int maxBlock,
                                      std::unique_ptr<LoadedNam>& out) {
    const auto& namFile = request.file;
    if (!namFile.existsAsFile())
        return "NAM file does not exist: " + namFile.getFullPathName();
    // The NAM core also opens WAV containers, so an impulse response handed to a NAM slot used to be accepted
    // (05-routing-ux): a .nam capture is a JSON document, anything else is the wrong kind of file for this slot.
    if (!looksLikeNamJson(namFile))
        return "Not a NAM capture (a .nam file is JSON): " + namFile.getFileName();

    try {
        const auto fsPath = std::filesystem::path(namFile.getFullPathName().toStdString());
        const auto file = nam::validate_nam_file(fsPath);
        checkNamDimensions(file);
        nam::dspData config;
        auto validationDsp = nam::get_dsp(file, config);
        if (!validationDsp)
            return "Failed to instantiate NAM model.";
        // The wrapper sends one input and one output to each NAM instance.
        if (validationDsp->NumInputChannels() != 1 || validationDsp->NumOutputChannels() != 1)
            return "NAM model must have one input and one output.";
        double silentLevel = 0.0;
        if (!validateNamOutput(*validationDsp, hostRate, silentLevel))
            return "NAM model produced non-finite or excessive output during validation.";
        validationDsp.reset();

        // The validation signal must never become part of the live model's history.
        // Both channels are constructed from the same parsed file as the validator.
        auto leftConfig = config;
        auto dspL = nam::get_dsp(leftConfig);
        auto dspR = nam::get_dsp(config);
        if (!dspL || !dspR)
            return "Failed to instantiate NAM model.";

        auto loaded = std::make_unique<LoadedNam>();
        loaded->expectedSampleRate = dspL->GetExpectedSampleRate();
        if (loaded->expectedSampleRate <= 0.0)
            loaded->expectedSampleRate = 48000.0;

        loaded->silentLevel = static_cast<float>(silentLevel);
        loaded->info = requestedInfo(request);
        loaded->info.hasLoudness = dspL->HasLoudness();
        loaded->info.loudnessDb = dspL->HasLoudness() ? dspL->GetLoudness() : kTargetLoudnessDb;
        loaded->info.expectedSampleRate = loaded->expectedSampleRate;
        if (const auto meta = file.find("metadata"); meta != file.end() && meta->is_object())
            if (const auto type = meta->find("gear_type"); type != meta->end() && type->is_string())
                loaded->info.fileGear = juce::String::fromUTF8(type->get<std::string>().c_str()).trim();

        if (loaded->info.hasLoudness) {
            const double deltaDb = std::clamp(kTargetLoudnessDb - loaded->info.loudnessDb, -24.0, 24.0);
            loaded->loudnessScale = dbToGain(static_cast<float>(deltaDb));
        } else {
            loaded->loudnessScale = 1.0f;
        }

        loaded->dspL = std::move(dspL);
        loaded->dspR = std::move(dspR);
        loaded->prepareForHost(hostRate, maxBlock);
        loaded->info.resamplerLatency = loaded->resamplerLatency;
        loaded->info.resamplerLatencySamples = static_cast<int>(std::lround(loaded->resamplerLatency));
        out = std::move(loaded);
        return {};
    } catch (const std::exception& e) {
        return juce::String("NAM load error: ") + e.what();
    } catch (...) {
        return "Unknown error loading NAM file.";
    }
}

void NamAmpEngine::clearNamModel(int ampChannel) {
    if (ampChannel < 0 || ampChannel >= kNumChannels)
        return;
    clearSlot(slots_[static_cast<size_t>(ampChannel)]);
}

void NamAmpEngine::clearSlot(Slot& slot) {
    const std::lock_guard<std::mutex> loadLock(loadMutex_);
    // The newest choice: a load still queued for this slot must not bring a model back.
    slot.appliedSeq = ++slot.lastSeq;
    for (auto& older : slot.requests)
        older->done = older->superseded = true;
    slot.requests.clear();

    // To stay lock-free on the audio thread, an empty LoadedNam (dspL == nullptr) is swapped in like a model.
    auto emptyMarker = std::make_unique<LoadedNam>();
    publishLocked(slot, std::move(emptyMarker));
    std::lock_guard<std::mutex> lock(slot.infoMutex);
    slot.announced.reset();
    slot.info = {};
}

NamSlotInfo NamAmpEngine::getSlotInfo(int ampChannel) const {
    if (ampChannel < 0 || ampChannel >= kNumChannels)
        return {};
    const auto& slot = slots_[static_cast<size_t>(ampChannel)];
    std::lock_guard<std::mutex> lock(slot.infoMutex);
    return slot.announced ? *slot.announced : slot.info;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pedal NAM (05-pedal-nam, 05-nam-pedal-chain): no tone stack, no built-in fallback. Independent of the 4 amp slots.
// ---------------------------------------------------------------------------------------------------------------------
juce::String NamAmpEngine::loadPedalModel(int pedal, const juce::File& namFile, const juce::String& displayName, int toneId, int modelId) {
    return completeRequest(requestPedal(pedal, namFile, displayName, toneId, modelId, false));
}

void NamAmpEngine::clearPedalModel(int pedal) {
    if (isPedal(pedal))
        clearSlot(pedals_[static_cast<size_t>(pedal)].slot);
}

NamSlotInfo NamAmpEngine::getPedalInfo(int pedal) const {
    if (!isPedal(pedal))
        return {};
    const auto& slot = pedals_[static_cast<size_t>(pedal)].slot;
    std::lock_guard<std::mutex> lock(slot.infoMutex);
    return slot.announced ? *slot.announced : slot.info;
}

bool NamAmpEngine::isPedalFading(int pedal) const noexcept { return isPedal(pedal) && pedals_[static_cast<size_t>(pedal)].heard(); }

void NamAmpEngine::resetPedal() {
    const std::lock_guard<std::mutex> serviceLock(serviceMutex_);
    resetPedalLocked();
}

void NamAmpEngine::resetPedalLocked() {
    for (auto& pedal : pedals_) {
        if (auto* nam = pedal.slot.active.load(std::memory_order_acquire))
            nam->resetState();
        pedal.restart();
    }
    order_ = wantedOrder_.load(std::memory_order_relaxed);
    chainMix_ = 1.0f;
    chainSettleLeft_ = 0;
    chainCalled_ = chainPlayed_ = false;
}

bool NamAmpEngine::setPedalOrder(const PedalOrder& order) noexcept {
    unsigned packed = 0, seen = 0;
    for (int place = 0; place < kNumPedals; ++place) {
        const int pedal = order[static_cast<size_t>(place)];
        if (!isPedal(pedal))
            return false;
        packed |= static_cast<unsigned>(pedal) << (2 * place);
        seen |= 1u << pedal;
    }
    if (seen != (1u << kNumPedals) - 1u)
        return false;
    wantedOrder_.store(packed, std::memory_order_relaxed);
    return true;
}

NamAmpEngine::PedalOrder NamAmpEngine::getPedalOrder() const noexcept {
    const auto packed = wantedOrder_.load(std::memory_order_relaxed);
    PedalOrder order{};
    for (int place = 0; place < kNumPedals; ++place)
        order[static_cast<size_t>(place)] = pedalAt(packed, place);
    return order;
}

void NamAmpEngine::processPedals(juce::AudioBuffer<float>& buffer, const std::array<PedalParams, kNumPedals>& params, bool normalize,
                                 bool stereoInput) {
    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    chainCalled_ = true;
    std::array<bool, kNumPedals> sounds{}; // which pedals are to be heard
    for (size_t k = 0; k < pedals_.size(); ++k) {
        const auto* nam = modelIn(pedals_[k].slot.active.load(std::memory_order_acquire));
        sounds[k] = nam != nullptr && (params[k].on || pedals_[k].heard());
    }
    const auto line = [&sounds](unsigned order) { // the pedals that sound, in their order
        unsigned pedals = 1;
        for (int place = 0; place < kNumPedals; ++place)
            if (const int pedal = pedalAt(order, place); sounds[static_cast<size_t>(pedal)])
                pedals = (pedals << 2) | static_cast<unsigned>(pedal);
        return pedals;
    };
    const auto wanted = wantedOrder_.load(std::memory_order_relaxed);
    if (!chainPlayed_ || line(wanted) == 1u) { // nothing to change from, or nothing to hear
        order_ = wanted;
        chainMix_ = 1.0f;
        chainSettleLeft_ = 0;
    } else if (line(wanted) == line(order_)) {
        order_ = wanted;
    }

    // hold: the chain is on its way out for a new order. Other models and switches that come with it wait until it is not heard:
    // a pedal that fades in front of a high-gain one is an attack to that one.
    const auto play = [&](juce::AudioBuffer<float>& part, bool hold) {
        for (int place = 0; place < kNumPedals; ++place) {
            const auto k = static_cast<size_t>(pedalAt(order_, place));
            auto& pedal = pedals_[k];
            auto p = params[k];
            if (hold) p.on = pedal.wasOn;
            pedal.wasOn = p.on;
            playPedal(pedal, part, p, normalize, stereoInput, hold);
        }
    };
    if ((order_ == wanted && chainMix_ >= 1.0f) || swapBuffer_.getNumSamples() == 0) {
        order_ = wanted;
        play(buffer, false);
        return;
    }

    // Other models or switches that change together with the order: the chain comes back when they have settled as well.
    const auto changing = [&] {
        for (size_t k = 0; k < pedals_.size(); ++k) {
            const auto& pedal = pedals_[k];
            const bool on = params[k].on && modelIn(pedal.slot.active.load(std::memory_order_relaxed)) != nullptr;
            if (pedal.leaving || pedal.settleLeft > 0 || (on ? pedal.mix[0] < 1.0f : pedal.heard()))
                return true;
        }
        return false;
    };
    const int settle = static_cast<int>(sampleRate_ * kPedalSettleMs * 0.001);
    const float step = 1.0f / static_cast<float>(crossfadeTotalSamples_);
    for (int done = 0; done < numSamples;) {
        if (order_ != wanted && chainMix_ <= 0.0f) {
            order_ = wanted;
            chainSettleLeft_ = settle;
        }
        const bool leaving = order_ != wanted;
        // Short parts while nothing is heard: whether the pedals have settled is looked up once a part.
        int n = std::min({numSamples - done, swapBuffer_.getNumSamples(), chainMix_ > 0.0f ? numSamples : 64});
        if (leaving) // to the sample at which the new order begins
            n = std::min(n, static_cast<int>(std::ceil(chainMix_ * static_cast<float>(crossfadeTotalSamples_))) + 1); // + 1: rounding of the steps
        juce::AudioBuffer<float> part(buffer.getArrayOfWritePointers(), numCh, done, n);
        for (int c = 0; c < numCh; ++c)
            swapBuffer_.copyFrom(c, 0, part, stereoInput ? c : 0, 0, n);
        play(part, leaving);
        if (!leaving && chainMix_ <= 0.0f && changing())
            chainSettleLeft_ = settle + n;
        float mix = chainMix_;
        for (int c = 0; c < numCh; ++c) {
            mix = chainMix_;
            float* y = part.getWritePointer(c);
            const float* dry = swapBuffer_.getReadPointer(c);
            for (int i = 0; i < n; ++i) {
                if (leaving)
                    mix = std::max(0.0f, mix - step);
                else if (i >= chainSettleLeft_)
                    mix = std::min(1.0f, mix + step);
                if (mix < 1.0f)
                    y[i] = dry[i] + mix * (y[i] - dry[i]);
            }
        }
        chainMix_ = mix;
        if (!leaving)
            chainSettleLeft_ = std::max(0, chainSettleLeft_ - n);
        done += n;
    }
    if (blockLength_ > 0) // set by a pedal that played, to the length of its part
        blockLength_ = numSamples;
}

void NamAmpEngine::processPedal(juce::AudioBuffer<float>& buffer, float inputDb, float outputDb, bool normalize, bool stereoInput, bool enabled) {
    playPedal(pedals_[0], buffer, {inputDb, outputDb, enabled}, normalize, stereoInput, false);
}

void NamAmpEngine::playPedal(Pedal& pedal, juce::AudioBuffer<float>& buffer, const PedalParams& params, bool normalize, bool stereoInput,
                             bool hold) noexcept {
    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    int done = 0;
    if ((!hold || pedal.leaving) && canTakePending(pedal.slot)) { // otherwise the old model does not leave yet
        // 05-pedal-swap: the model that is heard leaves first. One that did not play in the block before is not brought back.
        const auto* nam = pedal.slot.active.load(std::memory_order_acquire);
        const bool playing = nam != nullptr && nam->dspL != nullptr && nam->cores[0].played && nam->cores[0].idleSamples == 0;
        if (playing && pedal.heard()) {
            pedal.leaving = true;
            const float left = std::max(pedal.mix[0], pedal.mix[1]) * static_cast<float>(crossfadeTotalSamples_);
            done = std::min(numSamples, static_cast<int>(std::ceil(left)) + 1); // + 1: rounding of the steps
            runPedal(pedal, buffer, 0, done, params.inputDb, params.outputDb, normalize, stereoInput, false);
        }
        if (!pedal.heard() || done == 0) {
            const bool settle = playing || (nam != nullptr && nam->dspL == nullptr); // or the model was taken out before
            if (takePending(pedal.slot)) {
                pedal.leaving = false;
                pedal.mix.fill(0.0f); // the new model fades in from the dry signal
                pedal.settleLeft = settle ? static_cast<int>(sampleRate_ * kPedalSettleMs * 0.001) : 0;
            }
        }
    }
    if (done < numSamples)
        runPedal(pedal, buffer, done, numSamples - done, params.inputDb, params.outputDb, normalize, stereoInput, params.on);
}

// Only the audio thread fills the places, so one that is free here stays free until takePending(). A change in the amp that
// is under way and every pedal whose model is fading out have one spoken for.
bool NamAmpEngine::canTakePending(const Slot& slot) const noexcept {
    if (slot.pending.load(std::memory_order_relaxed) == nullptr)
        return false;
    if (slot.active.load(std::memory_order_relaxed) == nullptr)
        return true;
    auto needed = incoming_ != nullptr ? 2 : 1;
    for (const auto& pedal : pedals_)
        if (pedal.leaving && &pedal.slot != &slot)
            ++needed;
    return std::count_if(retiredSlots_.begin(), retiredSlots_.end(),
                         [](const auto& place) { return place.load(std::memory_order_relaxed) == nullptr; }) >= needed;
}

bool NamAmpEngine::takePending(Slot& slot) noexcept {
    if (!canTakePending(slot))
        return false;
    LoadedNam* incoming = slot.pending.exchange(nullptr, std::memory_order_acq_rel); // perhaps a newer one by now
    if (incoming == nullptr)
        return false;
    retire(slot.active.exchange(incoming, std::memory_order_acq_rel));
    return true;
}

void NamAmpEngine::retire(LoadedNam* old) noexcept {
    if (old == nullptr)
        return;
    for (auto& place : retiredSlots_)
        if (place.load(std::memory_order_relaxed) == nullptr) {
            place.store(old, std::memory_order_release);
            break;
        }
}

void NamAmpEngine::installIncoming() noexcept {
    if (LoadedNam* incoming = std::exchange(incoming_, nullptr))
        retire(slots_[static_cast<size_t>(incomingChannel_)].active.exchange(incoming, std::memory_order_acq_rel));
    swapLeft_ = 0;
}

void NamAmpEngine::dropSwap() noexcept {
    // The built-in stages may hold the sound of the voice that goes, and the current one may need them next.
    if (modelIn(incoming_) == nullptr)
        for (auto& tb : tubeState_) tb.bypassed();
    installIncoming();
}

void NamAmpEngine::beginSwap(int ampChannel, bool audible) noexcept {
    auto& slot = slots_[static_cast<size_t>(ampChannel)];
    if (incoming_ != nullptr || !canTakePending(slot))
        return;
    incoming_ = slot.pending.exchange(nullptr, std::memory_order_acq_rel); // from here on only this thread knows it
    if (incoming_ == nullptr)
        return;
    incomingChannel_ = ampChannel;
    auto& current = voices_[static_cast<size_t>(currentVoice_)];
    LoadedNam* next = modelIn(incoming_);
    LoadedNam* playing = modelIn(slot.active.load(std::memory_order_relaxed));
    if (!audible || (next == nullptr && playing == nullptr)) { // the built-in amp plays before and after
        installIncoming();
        return;
    }
    if (!playedLast_ || swapBuffer_.getNumSamples() == 0) { // the latter: prepare() has not run
        installIncoming();
        if (lastAmpChannel_ >= 0) // not the first block after prepare(): there is nothing to change from
            current.fadeInLeft.fill(crossfadeTotalSamples_);
        return;
    }
    auto& v = voices_[static_cast<size_t>(1 - currentVoice_)];
    if (next != nullptr && playing != nullptr) {
        v = current; // the same filters: they go on, the DC blocker moves to the level of the new model
        v.fadeInLeft.fill(0);
        v.coreWasBusy.fill(false);
    } else {
        v = {};
    }
    swapLeft_ = static_cast<int>(sampleRate_ * kSwapSettleMs * 0.001) + crossfadeTotalSamples_;
}

void NamAmpEngine::runPedal(Pedal& pedal, juce::AudioBuffer<float>& buffer, int start, int numSamples, float inputDb, float outputDb, bool normalize,
                            bool stereoInput, bool enabled) noexcept {
    const int numCh = std::min(buffer.getNumChannels(), 2);
    auto* nam = pedal.slot.active.load(std::memory_order_acquire);
    const bool run = nam != nullptr && nam->dspL != nullptr;
    const float targetMix = (run && enabled) ? 1.0f : 0.0f;
    if (!run || !enabled)
        pedal.settleLeft = 0;
    if ((!run || !enabled) && !pedal.heard())
        return; // nothing loaded or switched off and faded out: transparent
    blockLength_ = buffer.getNumSamples();

    const float tIn = dbToGain(std::clamp(inputDb, -36.0f, 36.0f));
    const float tOut = dbToGain(std::clamp(outputDb, -36.0f, 36.0f));
    if (!pedal.gainsValid) { pedal.inGain = tIn; pedal.outGain = tOut; pedal.gainsValid = true; }

    const int procCh = stereoInput ? numCh : 1;
    const float coef = gainSmoothCoef_;
    const float mixStep = 1.0f / static_cast<float>(crossfadeTotalSamples_);
    // Biased models put out a constant at zero input. It would go on into the drives and the amp (05-pedal-dc), and there
    // is no filter here to take it out: the notes stay as they are, the lows included.
    const float constant = run ? nam->silentOutput(normalize) : 0.0f;
    // A host block may exceed the prepared one (05-pedal-block): chunks of the scratch size. Every channel starts a
    // chunk from the same gain and fade state, which advances once per chunk.
    const int chunkMax = static_cast<int>(pedalDry_.size());
    if (chunkMax <= 0) // prepare() has not run
        return;
    std::array<bool, 2> busy{};
    if (run) {
        for (int c = 0; c < procCh; ++c) {
            const auto core = nam->takeCore(c == 1);
            if (core == CoreStart::FromSilence)
                nam->startFromSilence(c == 1, normalize);
            if (core == CoreStart::Busy) { // dry until the core is clean, then the usual fade-in
                busy[static_cast<size_t>(c)] = true;
                pedal.mix[static_cast<size_t>(c)] = 0.0f;
            }
        }
    }
    for (int pos = 0; pos < numSamples; pos += chunkMax) {
        const int n = std::min(chunkMax, numSamples - pos);
        float inEnd = pedal.inGain, outEnd = pedal.outGain;
        for (int c = 0; c < procCh; ++c) {
            if (busy[static_cast<size_t>(c)])
                continue;
            float* ptr = buffer.getWritePointer(c, start) + pos;
            std::copy(ptr, ptr + n, pedalDry_.begin());
            float gi = pedal.inGain;
            for (int i = 0; i < n; ++i) {
                gi += coef * (tIn - gi);
                ptr[i] *= gi;
            }
            inEnd = gi;
            if (run)
                nam->processMono(ptr, n, c == 1, normalize);
            float go = pedal.outGain, mix = pedal.mix[static_cast<size_t>(c)];
            for (int i = 0; i < n; ++i) {
                go += coef * (tOut - go);
                if (i >= pedal.settleLeft)
                    mix = mix < targetMix ? std::min(targetMix, mix + mixStep) : std::max(targetMix, mix - mixStep);
                ptr[i] = pedalDry_[static_cast<size_t>(i)] + mix * ((ptr[i] - constant) * go - pedalDry_[static_cast<size_t>(i)]);
            }
            outEnd = go; pedal.mix[static_cast<size_t>(c)] = mix;
        }
        pedal.inGain = inEnd; pedal.outGain = outEnd;
        pedal.settleLeft = std::max(0, pedal.settleLeft - n);
    }
    if (procCh < 2)
        pedal.mix[1] = pedal.mix[0];
    if (!stereoInput && numCh > 1)
        buffer.copyFrom(1, start, buffer, 0, start, numSamples);
}

void NamAmpEngine::collectGarbage() {
    const std::lock_guard<std::mutex> serviceLock(serviceMutex_);
    for (auto& slot : retiredSlots_) {
        LoadedNam* retired = slot.exchange(nullptr, std::memory_order_acq_rel);
        delete retired;
    }

    std::vector<std::unique_ptr<LoadedNam>> toDelete;
    {
        std::lock_guard<std::mutex> lock(garbageMutex_);
        toDelete.swap(garbage_);
    }
    toDelete.clear();

    // A model replaced meanwhile stays valid: it is freed by the next call at the earliest.
    for (auto& slot : slots_)
        if (auto* nam = slot.active.load(std::memory_order_acquire))
            nam->cleanIdleCores();
    for (auto& pedal : pedals_)
        if (auto* nam = pedal.slot.active.load(std::memory_order_acquire))
            nam->cleanIdleCores();
}

void NamAmpEngine::endBlock() noexcept {
    int numSamples = std::exchange(blockLength_, 0);
    if (numSamples <= 0)
        numSamples = usualBlock_;
    else if (std::exchange(previousBlock_, numSamples) == numSamples)
        usualBlock_ = usualBlock_ > 0 ? std::min(usualBlock_, numSamples) : numSamples;
    chainPlayed_ = std::exchange(chainCalled_, false);
    const double now = wallClockMs();
    for (auto& slot : slots_)
        if (auto* nam = slot.active.load(std::memory_order_relaxed))
            nam->endBlock(numSamples, now);
    if (incoming_ != nullptr)
        incoming_->endBlock(numSamples, now);
    for (auto& pedal : pedals_)
        if (auto* nam = pedal.slot.active.load(std::memory_order_relaxed))
            nam->endBlock(numSamples, now);
}

void NamAmpEngine::skipped(int numSamples) noexcept {
    if (lastAmpChannel_ < 0) lastAmpChannel_ = kNumChannels; // no real channel: the next one differs from it
    if (incoming_ != nullptr) {
        dropSwap();
        voices_[static_cast<size_t>(currentVoice_)].fadeInLeft.fill(crossfadeTotalSamples_); // the new sound begins after the pause
    }
    playedLast_ = false;
    for (auto& ts : voices_[static_cast<size_t>(currentVoice_)].tone) ts.paused = true;
    for (auto& tb : tubeState_) tb.bypassed();
    if (numSamples > 0) blockLength_ = numSamples;
    endBlock();
}

void NamAmpEngine::process(juce::AudioBuffer<float>& buffer,
                           int activeAmpChannel,
                           const AmpChannelParams& params,
                           bool stereoInput) {
    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    activeAmpChannel = std::clamp(activeAmpChannel, 0, kNumChannels - 1);
    heard_ = nullptr;

    // A change goes on only while its channel plays and NAM is on.
    if (incoming_ != nullptr && (activeAmpChannel != incomingChannel_ || !params.useNam))
        dropSwap();
    if (activeAmpChannel != lastAmpChannel_)
        playedLast_ = false; // this channel did not

    // Lock-free swap of the models published meanwhile. The channel that plays takes its time.
    for (int i = 0; i < kNumChannels; ++i)
        if (i != activeAmpChannel)
            takePending(slots_[static_cast<size_t>(i)]);
    // The 15 ms fade-in is for changes during playback. The first block after prepare() has nothing to change from,
    // even if its model was published after prepare().
    if (lastAmpChannel_ >= 0 && activeAmpChannel != lastAmpChannel_)
        voices_[static_cast<size_t>(currentVoice_)].fadeInLeft.fill(crossfadeTotalSamples_);
    beginSwap(activeAmpChannel, params.useNam);
    lastAmpChannel_ = activeAmpChannel;
    blockLength_ = numSamples;

    const auto& slot = slots_[static_cast<size_t>(activeAmpChannel)];
    const auto active = [&] { return params.useNam ? modelIn(slot.active.load(std::memory_order_acquire)) : nullptr; };
    int done = 0;
    while (swapLeft_ > 0 && done < numSamples) {
        // Both sounds from the same input; a host block may exceed the prepared one.
        const int n = std::min({numSamples - done, swapLeft_, swapBuffer_.getNumSamples()});
        juce::AudioBuffer<float> oldPart(buffer.getArrayOfWritePointers(), numCh, done, n);
        juce::AudioBuffer<float> newPart(swapBuffer_.getArrayOfWritePointers(), numCh, 0, n);
        for (int c = 0; c < numCh; ++c)
            newPart.copyFrom(c, 0, oldPart, c, 0, n);
        LoadedNam* const oldNam = active();
        LoadedNam* const newNam = modelIn(incoming_);
        playVoice(voices_[static_cast<size_t>(currentVoice_)], oldNam, oldPart, activeAmpChannel, params, stereoInput, newNam == nullptr);
        playVoice(voices_[static_cast<size_t>(1 - currentVoice_)], newNam, newPart, activeAmpChannel, params, stereoInput, oldNam == nullptr);
        for (int i = std::max(0, swapLeft_ - crossfadeTotalSamples_); i < n; ++i) {
            const float mix = 1.0f - static_cast<float>(swapLeft_ - i - 1) / static_cast<float>(crossfadeTotalSamples_);
            for (int c = 0; c < numCh; ++c) {
                float& y = oldPart.getWritePointer(c)[i];
                y += mix * (newPart.getReadPointer(c)[i] - y);
            }
        }
        swapLeft_ -= n;
        done += n;
        if (swapLeft_ == 0) {
            installIncoming();
            currentVoice_ = 1 - currentVoice_;
            if (newNam != nullptr)
                for (auto& tb : tubeState_) tb.bypassed();
        }
    }
    auto& current = voices_[static_cast<size_t>(currentVoice_)];
    if (done == 0) {
        playVoice(current, active(), buffer, activeAmpChannel, params, stereoInput, false);
    } else if (done < numSamples) {
        juce::AudioBuffer<float> rest(buffer.getArrayOfWritePointers(), numCh, done, numSamples - done);
        playVoice(current, active(), rest, activeAmpChannel, params, stereoInput, false);
    }
    const LoadedNam* heard = swapLeft_ > 0 && swapLeft_ <= crossfadeTotalSamples_ ? modelIn(incoming_) : active();
    heard_ = heard != nullptr ? &heard->info : nullptr;
    playedLast_ = true;
    endBlock();
}

void NamAmpEngine::playVoice(Voice& v, LoadedNam* activeNam, juce::AudioBuffer<float>& buffer, int activeAmpChannel,
                             const AmpChannelParams& params, bool stereoInput, bool tubesInUse) noexcept {
    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    const bool runNam = activeNam != nullptr;
    const int voice = activeAmpChannel == 3 ? kVoiceBuzz
                    : activeAmpChannel == 2 ? kVoiceLead : activeAmpChannel;
    if (!runNam && v.lastBuiltinVoice >= 0 && voice != v.lastBuiltinVoice) // another law of the same channel counts, too
        v.fadeInLeft.fill(crossfadeTotalSamples_);
    v.lastBuiltinVoice = runNam ? -1 : voice;

    // Update interactive tone stack filters. Structural changes (channel, NAM, bright, rate, reset) snap all
    // coefficients here; knob-only changes of processed channels glide in the post-stage (32-sample sub-blocks).
    const int procChTs = stereoInput ? numCh : 1;
    for (int c = 0; c < numCh; ++c) {
        auto& ts = v.tone[static_cast<size_t>(c)];
        if (c >= procChTs || !ts.sameStructure(sampleRate_, runNam ? activeAmpChannel : voice, params, runNam))
            ts.update(sampleRate_, runNam ? activeAmpChannel : voice, params, runNam);
    }

    // Input gain: for NAM, Gain knob at 5.0 = 0 dB unity, sweeps -12 dB .. +14 dB so you can clean up or push any NAM capture!
    const float targetInGain = runNam ? dbToGain((params.gain - 5.0f) * 2.6f) : 1.0f;
    // Master (±14 dB) + Amp Output (−60…+12 dB) + built-in channel trim (NAM: loudness-normalised, no trim)
    const float trimDb = runNam ? 0.0f : kBuiltinTrimDb[static_cast<size_t>(activeAmpChannel)];
    const float targetMaster = dbToGain((params.master - 5.0f) * 2.8f + std::clamp(params.outputDb, -60.0f, 12.0f) + trimDb);
    const float gain01 = std::clamp(params.gain * 0.1f, 0.0f, 1.0f);

    if (!v.gainsValid) {
        v.inputGain = targetInGain;
        v.masterGain = targetMaster;
        v.tubeGain = gain01;
        v.prevTargetMaster = targetMaster;
        v.gainsValid = true;
    }
    // RHYTHM fading in from zero starts at its own level: a glide from the louder trim of CLEAN would make the first
    // edges steeper than the steady ones.
    if (!runNam && voice == kVoiceRhythm && v.fadeInLeft[0] == crossfadeTotalSamples_)
        v.masterGain = v.prevTargetMaster = targetMaster;
    // Master: linear in-block ramp of the target from the previous block (step 0 when static -> bit-exact)
    const float masterFrom = v.prevTargetMaster;
    const float masterStep = (targetMaster - masterFrom) / static_cast<float>(numSamples);
    v.prevTargetMaster = targetMaster;

    const float coef = gainSmoothCoef_;
    const int procCh = stereoInput ? numCh : 1;

    std::array<CoreStart, 2> coreStart{CoreStart::AsIs, CoreStart::AsIs};
    for (int c = 0; c < numCh; ++c) {
        auto& ts = v.tone[static_cast<size_t>(c)];
        if (c >= procCh) {
            ts.paused = true;
            continue;
        }
        const bool paused = std::exchange(ts.paused, false);
        if (!runNam) {
            if (paused)
                ts.clearFilters(); // they hold an old note; the tube stages start over as well (bypassed())
            continue;
        }
        const auto start = coreStart[static_cast<size_t>(c)] = activeNam->takeCore(c == 1);
        if (start != CoreStart::AsIs && paused)
            ts.clearFilters(); // they hold the note the core has just forgotten
        if (std::exchange(v.coreWasBusy[static_cast<size_t>(c)], start == CoreStart::Busy) && start != CoreStart::Busy)
            v.fadeInLeft[static_cast<size_t>(c)] = crossfadeTotalSamples_;
    }

    // Pre-stage: input gain + bright + tight HPF
    for (int c = 0; c < procCh; ++c) {
        float* ptr = buffer.getWritePointer(c);
        auto& ts = v.tone[static_cast<size_t>(c)];
        float gIn = v.inputGain;
        for (int i = 0; i < numSamples; ++i) {
            gIn += coef * (targetInGain - gIn);
            double s = static_cast<double>(ptr[i] * gIn);
            s = ts.preTightHpf.process(s);
            s = ts.preBright.process(s);
            ptr[i] = static_cast<float>(s);
        }
        if (c == procCh - 1)
            v.inputGain = gIn;
    }

    // Core Amp Stage: NAM Neural Inference OR Built-in Multi-Stage Tube Amp
    if (runNam) {
        for (int c = 0; c < procCh; ++c) {
            // A new, reset or cleaned core starts with its constant output. The DC blocker moves there from the level it
            // holds, zero or that of another model, and keeps what it remembers of the sound. After the built-in amp it
            // starts over: it holds the level of those stages.
            auto& ts = v.tone[static_cast<size_t>(c)];
            const bool fromBuiltin = std::exchange(ts.dcFromBuiltin, false);
            const auto start = coreStart[static_cast<size_t>(c)];
            if (start == CoreStart::Busy) { // the core is being cleaned: silence for these few blocks, then a fade-in
                const float level = activeNam->silentOutput(params.normalizeNam);
                ts.dcBlock.settle(static_cast<double>(level));
                ts.dcLevel = static_cast<double>(level);
                juce::FloatVectorOperations::fill(buffer.getWritePointer(c), level, numSamples);
                continue;
            }
            if (fromBuiltin || start == CoreStart::FromSilence) {
                const auto level = static_cast<double>(activeNam->startFromSilence(c == 1, params.normalizeNam));
                if (fromBuiltin) ts.dcBlock.settle(level);
                else ts.dcBlock.shift(level - ts.dcLevel);
            }
            ts.dcLevel = static_cast<double>(activeNam->silentOutput(params.normalizeNam));
            activeNam->processMono(buffer.getWritePointer(c), numSamples, c == 1, params.normalizeNam);
        }
        v.tubeGain = gain01;
        if (!tubesInUse)
            for (auto& tb : tubeState_) tb.bypassed();
    } else {
        if (procCh < 2) tubeState_[1].bypassed();
        for (int c = 0; c < procCh; ++c) {
            float* ptr = buffer.getWritePointer(c);
            auto& tb = tubeState_[static_cast<size_t>(c)];
            // First block after prepare() / reset(), another channel, or these stages were not in use in the block before.
            if (tb.updateVoicing(voice)) {
                if (c == 0) v.tubeGain = gain01; // a new sound: no glide from the gain of the previous one
                v.tone[static_cast<size_t>(c)].dcBlock.settle(
                    static_cast<double>(tb.settle(voice, v.tubeGain)));
            }
            v.tone[static_cast<size_t>(c)].dcFromBuiltin = true;
            float gTube = v.tubeGain;
            for (int i = 0; i < numSamples; ++i) {
                gTube += coef * (gain01 - gTube);
                ptr[i] = tb.processSample(ptr[i], voice, gTube);
            }
            if (c == procCh - 1)
                v.tubeGain = gTube;
        }
    }

    // Post-stage: Interactive Bass / Mid / Treble / Presence / Depth / Master + soft fade-in on swap
    for (int c = 0; c < procCh; ++c) {
        float* ptr = buffer.getWritePointer(c);
        auto& ts = v.tone[static_cast<size_t>(c)];
        float gOut = v.masterGain;
        int fadeRem = v.fadeInLeft[static_cast<size_t>(c)];
        const bool toneGlide = !ts.sameKnobs(params);
        const float tFrom[5] = {ts.lastBass, ts.lastMid, ts.lastTreble, ts.lastPresence, ts.lastDepth};
        const float tTo[5] = {params.bass, params.mid, params.treble, params.presence, params.depth};
        constexpr int kToneSub = 32;
        for (int i = 0; i < numSamples; ++i) {
            if (toneGlide && i % kToneSub == 0) {
                // knob values interpolated to the end of this sub-block (last sub-block lands exactly on target)
                const int e = std::min(numSamples, i + kToneSub);
                float v[5];
                for (int k = 0; k < 5; ++k)
                    v[k] = (e == numSamples) ? tTo[k]
                         : tFrom[k] + (tTo[k] - tFrom[k]) * (static_cast<float>(e) / static_cast<float>(numSamples));
                const auto from = ts.rhythm;
                ts.setToneFilters(sampleRate_, activeAmpChannel, v[0], v[1], v[2], v[3], v[4]);
                if (ts.rhythmKnobs)
                    for (size_t k = 0; k < from.size(); ++k) ts.rhythm[k].glide(from[k], juce::roundToInt(sampleRate_ * 0.01)); // 10 ms for any block
            }
            const float tm = (i + 1 == numSamples) ? targetMaster : masterFrom + masterStep * static_cast<float>(i + 1);
            gOut += coef * (tm - gOut);
            double s = ts.dcBlock.process(static_cast<double>(ptr[i]));
            s = ts.bassShelf.process(s);
            s = ts.midPeak.process(s);
            s = ts.trebleShelf.process(s);
            if (ts.rhythmKnobs)
                for (auto& f : ts.rhythm) s = f.process(s);
            else
                s = ts.depthShelf.process(ts.presencePeak.process(s));
            s = ts.fizzLpf.process(s);
            s *= static_cast<double>(gOut);

            if (fadeRem > 0) {
                const float alpha = 1.0f - static_cast<float>(fadeRem) / static_cast<float>(crossfadeTotalSamples_);
                s *= static_cast<double>(alpha);
                --fadeRem;
            }
            ptr[i] = static_cast<float>(s);
        }
        if (c == procCh - 1)
            v.masterGain = gOut;
        v.fadeInLeft[static_cast<size_t>(c)] = fadeRem;
    }
    if (procCh < 2)
        v.fadeInLeft[1] = v.fadeInLeft[0];

    // Mirror mono amp output to stereo right channel if mono input mode
    if (!stereoInput && numCh >= 2) {
        buffer.copyFrom(1, 0, buffer, 0, 0, numSamples);
    }
}

} // namespace buzzrig
