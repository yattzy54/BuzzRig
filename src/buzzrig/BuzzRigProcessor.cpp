#include "BuzzRigProcessor.h"
#include "ParamGesture.h"
#include "BuzzRigEditor.h"
#include "card/GlitchCard.h"
#include "card/ModuleParams.h"
#include "card/StateMigration.h"
#include "card/modules/AirDesc.h"
#include "card/modules/BitcrusherDesc.h"
#include "card/modules/GrainCloudDesc.h"
#include "card/modules/RadioDesc.h"
#include "card/modules/SpectralFreezeDesc.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>

namespace buzzrig {

// card/StateMigration keeps its own frozen id literals; they must stay equal to the live parameter ids.
namespace {
constexpr bool sameId(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) { ++a; ++b; }
    return *a == *b;
}
static_assert(BuzzRigProcessor::kStateVersion == buzzrig::state::kCurrentStateVersion, "state version registry out of step");
static_assert(NamAmpEngine::kNumChannels == 4 && DualCabIR::kNumCabs == 2, "StateMigration context sizes");
static_assert(sameId(param::kDoublerSprd, "doublerSpread") && sameId(param::kOct1, "oct1") && sameId(param::kOct2, "oct2")
              && sameId(param::kGateThresh, "gateThresh") && sameId(param::kAmpChannel, "ampChannel")
              && sameId(param::kAmpUseNam, "ampUseNam") && sameId(param::kAmpOutput, "ampOutput")
              && sameId(param::kCabALevel, "cabALevel") && sameId(param::kCabBLevel, "cabBLevel")
              && sameId(param::kEqMode, "eqMode"), "StateMigration ids differ from param:: ids");
static_assert(DualCabIR::kNumSlots == 6, "param::kCabSlots, cabOnOverride_ and the saved parameters are written for six slots");
} // namespace

namespace {
// Formant correction for live mode is not used by SplicePitchEngine (time-domain).
// For optional HQ mode (pitchHq = true -> PolyPitchEngine Ultra), use mild formant preservation
// (reduced from 0.70f -> 0.35f in TC-04 to cut DI coloration while keeping attack/tremolo stability).
constexpr float kFormantPreserveHq = 0.35f;

// Output safety clipper: identity below kClipKnee, above it knee + range * tanh((|x| - knee) / range).
// Value and first derivative are continuous at the knee; output never exceeds kClipCeiling.
constexpr float kClipKnee = 0.89f;    // ~ -1 dBFS
constexpr float kClipCeiling = 1.0f;
inline float softClip(float x) noexcept {
    const float a = std::abs(x);
    if (a <= kClipKnee)
        return x;
    constexpr float range = kClipCeiling - kClipKnee;
    const float y = kClipKnee + range * std::tanh((a - kClipKnee) / range);
    return std::copysign(y, x);
}

inline float dbToGain(float db) noexcept {
    return std::pow(10.0f, db * 0.05f);
}

inline float computePeakDb(const juce::AudioBuffer<float>& buf) noexcept {
    float peak = 0.0f;
    for (int c = 0; c < buf.getNumChannels(); ++c) {
        const float* p = buf.getReadPointer(c);
        for (int i = 0; i < buf.getNumSamples(); ++i)
            peak = std::max(peak, std::abs(p[i]));
    }
    return peak > 1e-6f ? 20.0f * std::log10(peak) : -96.0f;
}
} // namespace

namespace {
// Note values of dlyNote and tremNote; order = TapeDelayPedal::noteToMs.
juce::StringArray kNoteChoices() { return {"1/2", "1/4D", "1/4", "1/4T", "1/8D", "1/8", "1/8T", "1/16"}; }
} // namespace

// ============================================================================
// Parameter Layout
// ============================================================================

juce::StringArray BuzzRigProcessor::getOldChoiceNames(const juce::String& paramId) {
    if (paramId == param::kAmpChannel) return {"CLEAN", "RUST", "HOT", "BUZZ"};
    if (paramId == param::kEqMode)     return {"Classic", "API 550B", "SSL 4000", "Neve 1073"};
    if (paramId == param::kSslType)    return {"E (242 Black)", "G (292 Pink)"};
    if (paramId == param::kWowMode)    return {"Blade (+2 Oct)", "Octave (+1 Oct)", "Fatso (-1 Oct)", "Sub (-2 Oct)", "Fifth (+7 st)"};
    if (paramId == param::kGrindMode)  return {"Pre-EQ", "Grind", "Tight Mid"};
    return {};
}

juce::AudioProcessorValueTreeState::ParameterLayout BuzzRigProcessor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto addFloat = [&](const char* id, const char* name, float lo, float hi, float step, float def,
                        const char* unit = "", float skew = 1.0f) {
        juce::NormalisableRange<float> rng(lo, hi, step);
        if (std::abs(skew - 1.0f) > 1e-4f) rng.skew = skew;
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id, 1}, name, rng, def,
            juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    // R23: steps of 0.01 ms, so that a whole sample of 96 kHz can be set. Values of the old 0.05 ms grid stay the very same
    // floats: 0.05f * 7 and 0.01f * 35 need not be.
    auto addCabDelay = [&](const char* id, const char* name, float def) {
        const juce::NormalisableRange<float>::ValueRemapFunction linear; // empty: as without functions
        juce::NormalisableRange<float> rng(0.0f, 20.0f, linear, linear, [](float lo, float hi, float v) {
            const float old = juce::NormalisableRange<float>(lo, hi, 0.05f).snapToLegalValue(v);
            const juce::NormalisableRange<float> grid(lo, hi, 0.01f);
            const float fine = grid.snapToLegalValue(v);
            if (std::abs(fine - old) < 0.005f) return old;
            // Half way between two old steps the two roundings may go apart: stay on the side of the old one.
            return std::abs(fine - old) < 0.025f ? fine : grid.snapToLegalValue(old + (fine > old ? 0.02f : -0.02f));
        });
        rng.interval = 0.01f; // for the host, the knob and the text
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, rng, def,
                                                                juce::AudioParameterFloatAttributes().withLabel("ms")));
    };
    auto addBool = [&](const char* id, const char* name, bool def) {
        p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id, 1}, name, def));
    };
    auto addChoice = [&](const char* id, const char* name, juce::StringArray choices, int def) {
        p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{id, 1}, name, choices, def,
                                                                 card::readsOldNames(choices, getOldChoiceNames(id))));
    };

    // Global
    addFloat(param::kInputGain,   "Input Gain",     -24.0f, 24.0f, 0.1f,  0.0f, "dB");
    addFloat(param::kOutputGain,  "Output Gain",    -24.0f, 24.0f, 0.1f,  0.0f, "dB");
    // Gate: soft-knee expander, knob in the reference's scale −96…0 dB; ≤ −95.5 = off
    // (was −80…0 with ≤ −79.5 = off before state v3; migrated in setStateInformation).
    addFloat(param::kGateThresh,  "Noise Gate",     -96.0f,  0.0f, 0.1f, -58.0f, "dB");
    addFloat(param::kTranspose,   "Transpose",      -12.0f, 12.0f, 1.0f,  0.0f, "st");
    addBool (param::kPitchHq,     "Pitch HQ (Ultra)", false);
    addFloat(param::kChug,        "Chug",             0.0f, 100.0f, 1.0f,  0.0f, "%");
    addBool (param::kStereoIn,    "Stereo Input",   false);
    addBool (param::kDoublerOn,   "Doubler",        false);
    // Spread = R delay in ms (reference law 3 + 17x). Was 0..100 % (7.5..17 ms + LFO) before 19.12.2026;
    // old saved states are migrated in setStateInformation (kStateVersion).
    addFloat(param::kDoublerSprd, "Doubler Spread",   3.0f, 20.0f, 0.1f, 11.5f, "ms");
    addBool (param::kTunerMute,   "Tuner Mute",     false);

    // Section enables
    addBool(param::kAmpSecOn,     "Amp Section",    true);
    addBool(param::kEqSecOn,      "EQ Section",     true);
    addBool(param::kCabSecOn,     "Cab Section",    true);
    addBool(param::kPostFxSecOn,  "Post-FX Section",true);

    // Pitch Pedals: WOW + OCT
    addBool  (param::kWowOn,    "Bend On",     false);
    addChoice(param::kWowMode,  "Bend Mode",   {"+2 Oct", "+1 Oct", "-1 Oct", "-2 Oct", "Fifth (+7 st)"}, 1);
    addFloat (param::kWowPedal, "Bend Pedal",  0.0f, 100.0f, 0.0f, 100.0f, "%");
    addFloat (param::kWowMix,   "Bend Mix",    0.0f, 100.0f, 1.0f, 100.0f, "%");

    addBool (param::kOctOn,     "OCT On",     false);
    addFloat(param::kOctDry,    "OCT Dry",    0.0f, 100.0f, 1.0f, 100.0f, "%");
    // 100 % = unity (no hidden 0.75/0.65 voice trims since 19.12.2026); defaults keep the old sound
    addFloat(param::kOct1,      "OCT -1",     0.0f, 100.0f, 1.0f,  41.0f, "%");
    addFloat(param::kOct2,      "OCT -2",     0.0f, 100.0f, 1.0f,  20.0f, "%");

    // Pre-FX
    // Grind (07-grind). New parameters, off by default: sessions saved before them load with Grind off (see setStateInformation).
    addBool  (param::kGrindOn,    "Grit On",     false);
    addChoice(param::kGrindMode,  "Grit Mode",   {"Pre-EQ", "Grit", "Tight Mid"}, 0);
    addFloat (param::kGrindBoost, "Grit Boost",  0.0f, 100.0f, 1.0f, 50.0f, "%");
    addBool  (param::kGrindSat,   "Grit Saturation", true);
    addFloat (param::kGrindTrim,  "Grit Trim",   -24.0f, 12.0f, 0.1f, 0.0f, "dB");
    addBool (param::kOdOn,      "OD On",      true);
    addFloat(param::kOdDrive,   "OD Drive",   0.0f, 10.0f, 0.1f, 1.5f);
    addFloat(param::kOdTone,    "OD Tone",    0.0f, 10.0f, 0.1f, 6.2f);
    addFloat(param::kOdLevel,   "OD Level",   0.0f, 10.0f, 0.1f, 7.5f);

    addBool (param::kDrtOn,     "Dirt On",     false);
    addFloat(param::kDrtDist,   "Dirt Dist",   0.0f, 10.0f, 0.1f, 5.5f);
    addFloat(param::kDrtFilter, "Dirt Filter", 0.0f, 10.0f, 0.1f, 6.0f);
    addFloat(param::kDrtLevel,  "Dirt Level",  0.0f, 10.0f, 0.1f, 5.5f);

    addBool (param::kPhsrOn,    "PHSR On",    false);
    // Knob law of the reference: f(x) = 0.12 + 9.88 * x^4.87 (skew 1/4.87); was 0.05..10 Hz, skew 0.25 (state keeps Hz)
    addFloat(param::kPhsrRate,  "PHSR Rate",  0.12f, 10.0f, 0.01f, 0.65f, "Hz", 1.0f / 4.87f);
    addFloat(param::kPhsrDepth, "PHSR Depth", 0.0f, 10.0f, 0.1f, 6.0f);
    addFloat(param::kPhsrFb,    "PHSR Fb",    0.0f, 10.0f, 0.1f, 4.5f);
    addFloat(param::kPhsrMix,   "PHSR Mix",   0.0f, 10.0f, 0.1f, 5.0f);

    addBool (param::kChrOn,     "CHR On",     false);
    addFloat(param::kChrRate,   "CHR Rate",   0.05f, 10.0f, 0.01f, 0.85f, "Hz", 0.40f);
    addFloat(param::kChrDepth,  "CHR Depth",  0.0f, 10.0f, 0.1f, 5.5f);
    addFloat(param::kChrFb,     "CHR Fb",     0.0f, 10.0f, 0.1f, 2.0f);
    addFloat(param::kChrMix,    "CHR Mix",    0.0f, 10.0f, 0.1f, 4.5f);

    // Amp Section
    addChoice(param::kAmpChannel, "Amp Channel", {"CLEAN", "RHYTHM", "LEAD", "BUZZ"}, 2);
    addFloat (param::kAmpGain,    "Amp Gain",     0.0f, 10.0f, 0.05f, 6.2f);
    addFloat (param::kAmpBass,    "Amp Bass",     0.0f, 10.0f, 0.05f, 5.2f);
    addFloat (param::kAmpMid,     "Amp Mid",      0.0f, 10.0f, 0.05f, 5.4f);
    addFloat (param::kAmpTreble,  "Amp Treble",   0.0f, 10.0f, 0.05f, 6.0f);
    addFloat (param::kAmpPresence,"Amp Presence", 0.0f, 10.0f, 0.05f, 5.8f);
    addFloat (param::kAmpDepth,   "Amp Depth",    0.0f, 10.0f, 0.05f, 5.5f);
    addFloat (param::kAmpMaster,  "Amp Master",   0.0f, 10.0f, 0.05f, 5.5f);
    // Amp Output: reference law −60…+12 dB, 0 dB at the knob centre (skew = ln 0.5 / ln(60/72) = 3.8018).
    addFloat (param::kAmpOutput,  "Amp Output",  -60.0f, 12.0f, 0.1f, 0.0f, "dB", 3.8018f);
    addBool  (param::kAmpBright,  "Amp Bright",   false);
    addBool  (param::kAmpUseNam,  "Use NAM Model",true);
    addBool  (param::kAmpNormNam, "NAM Loudness Norm", true);
    addBool  (param::kAmpCabLink, "Amp/Cab Link", true);

    // 9-Band Graphic EQ
    const char* eqLabels[9] = {"EQ 65Hz", "EQ 125Hz", "EQ 250Hz", "EQ 500Hz", "EQ 1kHz",
                               "EQ 2kHz", "EQ 4kHz", "EQ 8kHz", "EQ 16kHz"};
    for (int i = 0; i < 9; ++i)
        addFloat(param::kEqBand[i], eqLabels[i], -12.0f, 12.0f, 0.1f, 0.0f, "dB");
    // Knob law as in the reference: f = min + (max − min)·x^(5/3) (skew 0.6); LPF from 1 kHz (was 2 kHz, skew 0.45).
    addFloat(param::kEqHpf, "EQ HPF", 20.0f, 500.0f, 1.0f, 65.0f, "Hz", 0.6f);
    addFloat(param::kEqLpf, "EQ LPF", 1000.0f, 20000.0f, 10.0f, 14500.0f, "Hz", 0.6f);
    addChoice(param::kEqMode, "EQ Mode", {"Classic", "American EQ", "British Console", "British Vintage"}, 0);

    // API 550B 4-Band Stepped Proportional-Q EQ
    addChoice(param::kApiLfFreq,  "American EQ LF Freq",  {"30 Hz", "40 Hz", "50 Hz", "100 Hz", "200 Hz", "300 Hz", "400 Hz"}, 3);
    addFloat (param::kApiLfGain,  "American EQ LF Gain",  -12.0f, 12.0f, 0.1f, 0.0f, "dB");
    addBool  (param::kApiLfPeak,  "American EQ LF Peak",  false);
    addChoice(param::kApiLmfFreq, "American EQ LMF Freq", {"75 Hz", "150 Hz", "180 Hz", "240 Hz", "500 Hz", "700 Hz", "1 kHz"}, 3);
    addFloat (param::kApiLmfGain, "American EQ LMF Gain", -12.0f, 12.0f, 0.1f, 0.0f, "dB");
    addChoice(param::kApiHmfFreq, "American EQ HMF Freq", {"800 Hz", "1.5 kHz", "3 kHz", "5 kHz", "8 kHz", "10 kHz", "12.5 kHz"}, 2);
    addFloat (param::kApiHmfGain, "American EQ HMF Gain", -12.0f, 12.0f, 0.1f, 0.0f, "dB");
    addChoice(param::kApiHfFreq,  "American EQ HF Freq",  {"2.5 kHz", "5 kHz", "7 kHz", "10 kHz", "12.5 kHz", "15 kHz", "20 kHz"}, 3);
    addFloat (param::kApiHfGain,  "American EQ HF Gain",  -12.0f, 12.0f, 0.1f, 0.0f, "dB");
    addBool  (param::kApiHfPeak,  "American EQ HF Peak",  false);
    addBool  (param::kApiFilter,  "American EQ Filter",   false);
    addFloat (param::kApiOut,     "American EQ Output",   -12.0f, 12.0f, 0.1f, 0.0f, "dB");

    // Neve 1073 3-Band Console EQ
    addChoice(param::kNeveHpf,     "British Vintage HPF",      {"OUT", "50 Hz", "80 Hz", "160 Hz", "300 Hz"}, 0);
    addChoice(param::kNeveLfFreq,  "British Vintage LF Freq",  {"35 Hz", "60 Hz", "110 Hz", "220 Hz"}, 1);
    addFloat (param::kNeveLfGain,  "British Vintage LF Gain",  -16.0f, 16.0f, 2.0f, 0.0f, "dB");
    addChoice(param::kNeveMidFreq, "British Vintage Mid Freq", {"360 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz", "7.2 kHz"}, 2);
    addFloat (param::kNeveMidGain, "British Vintage Mid Gain", -18.0f, 18.0f, 3.0f, 0.0f, "dB");
    addFloat (param::kNeveHfGain,  "British Vintage HF Gain",  -16.0f, 16.0f, 2.0f, 0.0f, "dB");
    addFloat (param::kNeveInput,   "British Vintage Input",    -12.0f, 18.0f, 0.1f, 0.0f, "dB");
    addFloat (param::kNeveOut,     "British Vintage Output",   -12.0f, 12.0f, 0.1f, 0.0f, "dB");

    // SSL 4000 E/G 4-Band Console EQ
    addChoice(param::kSslType,    "British Console Type",     {"E Black", "G Pink"}, 0);
    addFloat (param::kSslHpf,     "British Console HPF",      16.0f, 350.0f, 1.0f, 16.0f, "Hz", 0.45f);
    addFloat (param::kSslLpf,     "British Console LPF",      3000.0f, 22000.0f, 10.0f, 22000.0f, "Hz", 0.55f);
    addFloat (param::kSslLfFreq,  "British Console LF Freq",  30.0f, 450.0f, 1.0f, 100.0f, "Hz", 0.42f);
    addFloat (param::kSslLfGain,  "British Console LF Gain",  -15.0f, 15.0f, 0.1f, 0.0f, "dB");
    addBool  (param::kSslLfBell,  "British Console LF Bell",  false);
    addFloat (param::kSslLmfFreq, "British Console LMF Freq", 200.0f, 2500.0f, 1.0f, 600.0f, "Hz", 0.40f);
    addFloat (param::kSslLmfGain, "British Console LMF Gain", -15.0f, 15.0f, 0.1f, 0.0f, "dB");
    addFloat (param::kSslLmfQ,    "British Console LMF Q",    0.5f, 3.5f, 0.01f, 1.2f, "", 0.65f);
    addBool  (param::kSslLmfDiv3, "British Console LMF /3",   false);
    addFloat (param::kSslHmfFreq, "British Console HMF Freq", 600.0f, 7000.0f, 1.0f, 2200.0f, "Hz", 0.40f);
    addFloat (param::kSslHmfGain, "British Console HMF Gain", -15.0f, 15.0f, 0.1f, 0.0f, "dB");
    addFloat (param::kSslHmfQ,    "British Console HMF Q",    0.5f, 3.5f, 0.01f, 1.2f, "", 0.65f);
    addBool  (param::kSslHmfMul3, "British Console HMF x3",   false);
    addFloat (param::kSslHfFreq,  "British Console HF Freq",  1500.0f, 16000.0f, 10.0f, 8000.0f, "Hz", 0.42f);
    addFloat (param::kSslHfGain,  "British Console HF Gain",  -15.0f, 15.0f, 0.1f, 0.0f, "dB");
    addBool  (param::kSslHfBell,  "British Console HF Bell",  false);

    // Dual Cab IR
    addBool (param::kCabAOn,      "Cab A On",       true);
    addFloat(param::kCabALevel,   "Cab A Level",    -24.0f, 6.0f, 0.1f, 0.0f, "dB");
    addFloat(param::kCabAPan,     "Cab A Pan",      -1.0f, 1.0f, 0.01f, -0.18f);
    addCabDelay(param::kCabADelay, "Cab A Delay",   0.0f);
    addBool (param::kCabAPhase,   "Cab A Phase",    false);
    addFloat(param::kCabAHpf,     "Cab A HPF",      20.0f, 500.0f, 1.0f, 75.0f, "Hz", 0.45f);
    addFloat(param::kCabALpf,     "Cab A LPF",      2000.0f, 20000.0f, 10.0f, 11500.0f, "Hz", 0.45f);
    addFloat(param::kCabAMicPos,  "Cab A Mic Pos",  0.0f, 1.0f, 0.01f, 0.22f);
    addFloat(param::kCabAMicDist, "Cab A Mic Dist", 0.0f, 1.0f, 0.01f, 0.15f);

    addBool (param::kCabBOn,      "Cab B On",       true);
    addFloat(param::kCabBLevel,   "Cab B Level",    -24.0f, 6.0f, 0.1f, -2.5f, "dB");
    addFloat(param::kCabBPan,     "Cab B Pan",      -1.0f, 1.0f, 0.01f,  0.18f);
    addCabDelay(param::kCabBDelay, "Cab B Delay",   0.35f);
    addBool (param::kCabBPhase,   "Cab B Phase",    false);
    addFloat(param::kCabBHpf,     "Cab B HPF",      20.0f, 500.0f, 1.0f, 85.0f, "Hz", 0.45f);
    addFloat(param::kCabBLpf,     "Cab B LPF",      2000.0f, 20000.0f, 10.0f, 9800.0f, "Hz", 0.45f);
    addFloat(param::kCabBMicPos,  "Cab B Mic Pos",  0.0f, 1.0f, 0.01f, 0.45f);
    addFloat(param::kCabBMicDist, "Cab B Mic Dist", 0.0f, 1.0f, 0.01f, 0.25f);

    // Post-FX
    addBool (param::kDlyOn,       "DLY On",         false);
    {   // DLY Time: continuous (no 1 ms snapping: host automation in 1 ms steps made the delay-time glide
        // uneven -> zipper on dlyTime sweeps; 20.12.2026, fixes/param-smoothing.md). Host text: 1 decimal.
        // interval 1/1024 ms (exact in float): integer-ms values stay bit-exact after the normalised round trip
        juce::NormalisableRange<float> rng(20.0f, 1500.0f, 1.0f / 1024.0f);
        rng.skew = 0.5f;
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{param::kDlyTime, 1}, "DLY Time", rng, 380.0f,
            juce::AudioParameterFloatAttributes().withLabel("ms").withStringFromValueFunction(
                [](float v, int len) { auto s = juce::String(v, 1); return len > 0 ? s.substring(0, len) : s; })));
    }
    addFloat(param::kDlyFb,       "DLY Feedback",   0.0f, 100.0f, 1.0f, 34.0f, "%"); // was 0..90 before 19.12.2026
    addFloat(param::kDlyTone,     "DLY Tone",       0.0f, 10.0f, 0.1f, 5.5f);
    addFloat(param::kDlyDrive,    "DLY Tape Drive", 0.0f, 10.0f, 0.1f, 4.0f);
    addFloat(param::kDlyMix,      "DLY Mix",        0.0f, 100.0f, 1.0f, 25.0f, "%");
    addBool (param::kDlyPingPong, "DLY Ping-Pong",  true);
    addChoice(param::kDlySync,    "DLY Sync",       {"Free", "Host"}, 0);
    addChoice(param::kDlyNote,    "DLY Note",       kNoteChoices(), 4);

    addBool (param::kRevOn,       "REV On",         false);
    addFloat(param::kRevDecay,    "REV Decay",      0.0f, 10.0f, 0.1f, 5.5f);
    addFloat(param::kRevMix,      "REV Mix",        0.0f, 100.0f, 1.0f, 28.0f, "%");
    addFloat(param::kRevShimmer,  "REV Shimmer",    0.0f, 100.0f, 1.0f, 35.0f, "%");
    addBool (param::kRevDark,     "REV Dark Mode",  true);
    {   // REV Low Cut: interval 1/64 Hz (was 5 Hz: host automation snapped to 5 Hz steps at block rate ->
        // zipper -68 dB at block 512; 20.12.2026, fixes/reverb-shimmer-interp.md). Old 5 Hz values stay exact.
        juce::NormalisableRange<float> rng(40.0f, 1000.0f, 1.0f / 64.0f);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{param::kRevLowCut, 1}, "REV Low Cut", rng, 180.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction(
                [](float v, int len) { auto s = juce::String(v, 0); return len > 0 ? s.substring(0, len) : s; })));
    }
    addFloat(param::kRevHighCut,  "REV High Cut",   1500.0f, 16000.0f, 25.0f, 5200.0f, "Hz");

    // Studio Gate / Key-Input (08-key-host). Appended last; absent in older sessions = defaults = Legacy gate.
    addBool  (param::kKgOn,       "Studio Gate",    false);
    addFloat (param::kKgThresh,   "Gate Threshold", -80.0f, 0.0f, 0.1f, -42.0f, "dB");
    addFloat (param::kKgRelease,  "Gate Release",   5.0f, 500.0f, 1.0f, 25.0f, "ms", 0.45f);
    addFloat (param::kKgHold,     "Gate Hold",      0.0f, 100.0f, 1.0f, 12.0f, "ms");
    addFloat (param::kKgRange,    "Gate Range",     -90.0f, -10.0f, 1.0f, -60.0f, "dB");
    addFloat (param::kKgHpf,      "Gate HPF",       20.0f, 400.0f, 1.0f, 120.0f, "Hz", 0.5f);
    // Default Internal (DI): AU hosts (REAPER) enable the Key bus on every track and feed it silence when nothing is
    // routed, which is indistinguishable from a connected silent Key (that must keep the gate closed), so a default of
    // Key-Input would mute Main on any plain AU track. Key-Input is an explicit choice (08-key-host H3).
    addChoice(param::kKgDetector, "Gate Detector",  {"Internal (DI)", "Key-Input"}, 0);
    addBool  (param::kKgBypass,   "Gate Bypass",    false);

    // 04-sub-c: Chug Advanced module card, appended after all pre-existing IDs. Version hint 2
    // keeps AU/Logic parameter order stable. Engine selector last: Legacy (0) = old sessions and new instances.
    {
        std::string error;
        const bool ok = card::appendModuleParams(p, card::chugModuleDesc(), card::chugRegisterOptions(param::kChugAdvPrefix, 2), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param::kChugAdvEngine, 2}, "Chug Engine", juce::StringArray{"Legacy", "Advanced"}, 0));

    // 08-gate-expander: Studio Gate mode, appended last. Gate (0) = old sessions and new instances.
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param::kKgMode, 2}, "Gate Mode", juce::StringArray{"Gate", "Expander"}, 0));

    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kFuzzOn, 2}, "Fuzz On", false));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param::kFuzzMode, 2}, "Fuzz Mode", juce::StringArray{"Vintage", "Modern"}, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kFuzzAmount, 2}, "Fuzz Amount", juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f));
    // Keep host steps and stored values. The physical response depends on the voicing and frequency.
    const auto fuzzToneText = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) {
            return juce::String((v + 12.0f) * (100.0f / 24.0f), 1) + "%";
        })
        .withValueFromStringFunction([](const juce::String& text) {
            return juce::jlimit(0.0f, 100.0f, text.replaceCharacter(',', '.').getFloatValue()) * 0.24f - 12.0f;
        });
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kFuzzBass, 2}, "Fuzz Bass", juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f, fuzzToneText));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kFuzzTreble, 2}, "Fuzz Treble", juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f, fuzzToneText));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kFuzzLevel, 2}, "Fuzz Level", juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f));

    // 05-pedal-nam: appended last (version hint 2). Off / 0 dB = old sessions unchanged.
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kPedalNamOn, 2}, "Pedal NAM On", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kPedalNamIn, 2}, "Pedal NAM Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kPedalNamOut, 2}, "Pedal NAM Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));


    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kDlyDuck, 3}, "DLY Duck", juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    // 12-doubler: Doubler position, appended last (version hint 2). Legacy (0) = after Cab, before Delay/Reverb; Studio (1) = last stage.
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param::kDoublerLayout, 2}, "Doubler Layout", juce::StringArray{"Legacy", "Studio"}, 0));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param::kRevMode, 4}, "REV Mode", juce::StringArray{"Legacy", "Room", "Hall", "Plate"}, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kRevDuck, 4}, "REV Duck", juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kShimmerOn, 5}, "Shimmer On", false));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kShimmerPitch, 5}, "Shimmer Pitch",
        juce::StringArray{"-12", "0", "+5", "+7", "+12", "+24"}, 4));
    auto shimmerFloat = [&](const char* id, const char* name, float min, float max, float step, float def, const char* unit) {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 5}, name,
            juce::NormalisableRange<float>(min, max, step), def, juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    shimmerFloat(param::kShimmerDecay, "Shimmer Decay", 0.2f, 15.0f, 0.1f, 4.5f, "s");
    shimmerFloat(param::kShimmerDamping, "Shimmer Damping", 200.0f, 14000.0f, 1.0f, 6500.0f, "Hz");
    shimmerFloat(param::kShimmerDuck, "Shimmer Duck", 0.0f, 100.0f, 1.0f, 35.0f, "%");
    shimmerFloat(param::kShimmerMix, "Shimmer Mix", 0.0f, 100.0f, 1.0f, 30.0f, "%");
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kShimmerFreeze, 5}, "Shimmer Freeze", false));

    // 23-tremolo: appended last (version hint 6). Off by default; absent in old sessions = defaults.
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kTremOn, 6}, "TREM On", false));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kTremMode, 6}, "TREM Mode",
        juce::StringArray{"Standard", "Harmonic", "Stereo"}, 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kTremShape, 6}, "TREM Shape",
        juce::StringArray{"Sine", "Square", "Saw"}, 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kTremSync, 6}, "TREM Sync",
        juce::StringArray{"Free", "Host"}, 0));
    juce::NormalisableRange<float> tremRate(0.1f, 20.0f, 0.01f);
    tremRate.setSkewForCentre(4.0f); // the knob's mid position is the default
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{param::kTremRate, 6}, "TREM Rate",
        tremRate, 4.0f, juce::AudioParameterFloatAttributes().withLabel("Hz")));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kTremNote, 6}, "TREM Note", kNoteChoices(), 4));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{param::kTremDepth, 6}, "TREM Depth",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f, juce::AudioParameterFloatAttributes().withLabel("%")));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{param::kTremPhase, 6}, "TREM Phase",
        juce::NormalisableRange<float>(0.0f, 180.0f, 1.0f), 180.0f, juce::AudioParameterFloatAttributes().withLabel("deg")));

    // 23-reverse-delay: appended after trem* with the same version hint 6 (they ship together). Off by default.
    auto rdlFloat = [&](const char* id, const char* name, float lo, float hi, float centre, float def, const char* unit) {
        juce::NormalisableRange<float> range(lo, hi, 1.0f);
        if (centre > lo) range.setSkewForCentre(centre);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 6}, name, range, def,
            juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kRdlOn, 6}, "REVERSE On", false));
    rdlFloat(param::kRdlTime, "REVERSE Time", ReverseDelay::kMinTimeMs, ReverseDelay::kMaxTimeMs, 500.0f, 500.0f, "ms");
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kRdlSync, 6}, "REVERSE Sync",
        juce::StringArray{"Free", "Host"}, 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kRdlNote, 6}, "REVERSE Note", kNoteChoices(), 4));
    rdlFloat(param::kRdlFb, "REVERSE Feedback", 0.0f, ReverseDelay::kMaxFeedback, 0.0f, 30.0f, "%");
    rdlFloat(param::kRdlMix, "REVERSE Mix", 0.0f, 100.0f, 0.0f, 35.0f, "%");
    rdlFloat(param::kRdlLowCut, "REVERSE Low Cut", 20.0f, 1000.0f, 100.0f, 100.0f, "Hz");
    rdlFloat(param::kRdlHighCut, "REVERSE High Cut", 1000.0f, 16000.0f, 4000.0f, 6000.0f, "Hz");

    // 10-comp-connect: appended after rdl* with the same version hint 6 (unreleased series). Off by default.
    auto compFloat = [&](const char* id, const char* name, float lo, float hi, float step, float centre, float def,
                         const char* unit) {
        juce::NormalisableRange<float> range(lo, hi, step);
        if (centre > lo) range.setSkewForCentre(centre);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 6}, name, range, def,
            juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kCompOn, 6}, "COMP On", false));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kCompMode, 6}, "COMP Mode",
        juce::StringArray{"VCA", "Opt"}, 0));
    compFloat(param::kCompThresh, "COMP Threshold", -60.0f, 0.0f, 0.1f, -60.0f, -24.0f, "dB");
    compFloat(param::kCompRatio, "COMP Ratio", 1.0f, 20.0f, 0.1f, 4.0f, 4.0f, ":1");
    compFloat(param::kCompAttack, "COMP Attack", 0.1f, 100.0f, 0.1f, 10.0f, 10.0f, "ms");
    compFloat(param::kCompRelease, "COMP Release", 10.0f, 1000.0f, 1.0f, 100.0f, 100.0f, "ms");
    compFloat(param::kCompMix, "COMP Mix", 0.0f, 100.0f, 1.0f, 0.0f, 50.0f, "%");
    compFloat(param::kCompMakeup, "COMP Makeup", -12.0f, 12.0f, 0.1f, -12.0f, 0.0f, "dB");

    // 23-trance-gate: appended after comp* with the same version hint 6. Off by default.
    const TranceGate::Params tg; // the defaults of the core
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kTgOn, 6}, "GATE SEQ On", false));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kTgSteps, 6}, "GATE SEQ Steps",
        juce::StringArray{"16", "32"}, 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kTgRate, 6}, "GATE SEQ Rate",
        juce::StringArray{"1/8", "1/16", "1/16T", "1/32"}, tg.rate));
    compFloat(param::kTgAttack, "GATE SEQ Attack", 1.0f, 200.0f, 0.1f, 20.0f, tg.attackMs, "ms");
    compFloat(param::kTgRelease, "GATE SEQ Release", 1.0f, 200.0f, 0.1f, 20.0f, tg.releaseMs, "ms");
    compFloat(param::kTgSwing, "GATE SEQ Swing", 0.0f, 75.0f, 1.0f, 0.0f, tg.swing, "%");
    compFloat(param::kTgMix, "GATE SEQ Mix", 0.0f, 100.0f, 1.0f, 0.0f, tg.mix, "%");
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kTgTrigger, 6}, "GATE SEQ Trigger",
        juce::StringArray{"Host", "Input"}, 0));
    compFloat(param::kTgThresh, "GATE SEQ Threshold", -60.0f, 0.0f, 0.1f, -60.0f, tg.thresholdDb, "dB");
    for (int i = 0; i < TranceGate::kMaxSteps; ++i)
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{param::kTgStep[i], 6},
            "GATE SEQ Step " + juce::String(i + 1), juce::NormalisableRange<float>(0.0f, 1.0f), tg.level[i]));

    // 24-sections: first of the series with version hint 7. On by default: the shared switches alone decide, as before.
    auto sectionSwitch = [&](const char* id, const char* name) {
        p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id, 7}, name, true));
    };
    sectionSwitch(param::kSecPreFxOn, "PRE-FX Tab On");
    sectionSwitch(param::kSecPitchOn, "PITCH Tab On");
    sectionSwitch(param::kSecDriveOn, "DRIVE Tab On");
    sectionSwitch(param::kSecModOn, "MOD Tab On");

    // 24-limiter: same series, version hint 7. Off by default.
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kLimOn, 7}, "LIMITER On", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{param::kLimCeiling, 7}, "LIMITER Ceiling",
        juce::NormalisableRange<float>(-24.0f, 0.0f, 0.1f), -1.0f, juce::AudioParameterFloatAttributes().withLabel("dBFS")));

    // 10-eq-connect: same series, version hint 7. Off by default; ranges and defaults of the core.
    const PreEq::Parameters preEq;
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kPreEqOn, 7}, "PRE-EQ On", false));
    for (int i = 0; i < PreEq::kBands; ++i) {
        const auto name = "PRE-EQ " + juce::String(i + 1);
        auto add = [&](const char* id, const char* what, juce::NormalisableRange<float> range, float centre, float def, const char* unit) {
            range.setSkewForCentre(centre); // the geometric mean of a frequency or Q range in the middle of the travel
            p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 7}, name + what, range, def,
                juce::AudioParameterFloatAttributes().withLabel(unit)));
        };
        add(param::kPreEqFreq[i], " Freq", {PreEq::kMinFreq, PreEq::kMaxFreq, 1.0f}, std::sqrt(PreEq::kMinFreq * PreEq::kMaxFreq), preEq.band[i].freqHz, "Hz");
        add(param::kPreEqQ[i], " Q", {PreEq::kMinQ, PreEq::kMaxQ, 0.1f}, std::sqrt(PreEq::kMinQ * PreEq::kMaxQ), preEq.band[i].q, "");
        add(param::kPreEqGain[i], " Gain", {-PreEq::kMaxGainDb, PreEq::kMaxGainDb, 0.1f}, 0.0f, preEq.band[i].gainDb, "dB");
    }

    // 21-hm2: first of the series with version hint 8. Off by default.
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kHm2On, 8}, "Saw On", false));
    for (const auto& [id, name] : {std::pair{param::kHm2Drive, "Saw Drive"}, std::pair{param::kHm2Bass, "Saw Bass"},
                                   std::pair{param::kHm2Treble, "Saw Treble"}, std::pair{param::kHm2Level, "Saw Level"}})
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 8}, name,
            juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f, juce::AudioParameterFloatAttributes().withLabel("%")));

    // 21-sub-block: same series, version hint 8. 0 % = off, so there is no switch of its own.
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{param::kSubLevel, 8}, "SUB Level",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f, juce::AudioParameterFloatAttributes().withLabel("%")));

    // 12-eq-position: first of the series with version hint 9. Pre-Cab = every older session.
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{param::kEqPosition, 9}, "EQ Position",
        juce::StringArray{"Pre-Cab", "End"}, 0));

    // 15-radio-int: same series, version hint 9. Bypassed by default: older sessions and new instances sound as before.
    {
        auto desc = card::radioModuleDesc();
        auto options = card::radioRegisterOptions(param::kRadioPrefix, 9);
        for (std::size_t i = 0; i < desc.params.size(); ++i) {
            options.info[i].name = "RADIO " + options.info[i].name;
            if (desc.params[i].id == "bypass") desc.params[i].def = 1;
        }
        std::string error;
        const bool ok = card::appendModuleParams(p, desc, options, error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }

    // 17-glitch-int: first of the series with version hint 10. Bypassed by default: older sessions and new instances sound as before.
    {
        auto desc = card::glitchModuleDesc();
        auto options = card::glitchRegisterOptions(param::kGlitchPrefix, 10);
        for (std::size_t i = 0; i < desc.params.size(); ++i) {
            options.info[i].name = "GLITCH " + options.info[i].name;
            if (desc.params[i].id == "bypass") desc.params[i].def = 1;
        }
        std::string error;
        const bool ok = card::appendModuleParams(p, desc, options, error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{param::kCabDynamics, 11}, "Cab Dynamics", juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f),
        0.0f, juce::AudioParameterFloatAttributes().withLabel("%")));

    // 11-mir-dsp: version hint 12, after Cab Dynamics (11), which was installed first. Everything off: older sessions and new instances sound as before.
    for (int i = 0; i < DualCabIR::kNumSlots; ++i) {
        const auto& id = param::kCabSlots[static_cast<size_t>(i)];
        const auto name = "Cab " + DualCabIR::getSlotName(i);
        auto toggle = [&](const char* paramId, const char* what) {
            p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{paramId, 12}, name + what, false));
        };
        auto knob = [&](const char* paramId, const char* what, juce::NormalisableRange<float> range, float def, const char* unit) {
            p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{paramId, 12}, name + what, range, def,
                juce::AudioParameterFloatAttributes().withLabel(unit)));
        };
        if (i >= DualCabIR::kNumCabs) { // ranges of A and B; the filters start open: the file as it is
            toggle(id.on, " On");
            knob(id.level, " Level", {-24.0f, 6.0f, 0.1f}, 0.0f, "dB");
            knob(id.pan, " Pan", {-1.0f, 1.0f, 0.01f}, 0.0f, "");
            knob(id.delay, " Delay", {0.0f, 10.0f, 0.01f}, 0.0f, "ms");
            toggle(id.phase, " Phase");
            knob(id.hpf, " HPF", {20.0f, 500.0f, 1.0f, 0.45f}, 20.0f, "Hz");
            knob(id.lpf, " LPF", {2000.0f, 20000.0f, 10.0f, 0.45f}, 20000.0f, "Hz");
        }
        toggle(id.mute, " Mute");
        toggle(id.solo, " Solo");
    }

    // 20-multi-int: version hint 13. Bypassed by default: older sessions and new instances sound as before.
    {
        std::string error;
        const bool ok = MultivoicerStage::append(p, param::kMvPrefix, 13, error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    // 19-synth-int: version hint 14, installed after the Multivoicer. Bypassed by default.
    {
        std::string error;
        const bool ok = SynthStage::append(p, param::kSynthPrefix, 14, error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }

    // 11-ir-sphere: version hint 15 (14 belongs to 19-synth-int, installed first). Off by default: older sessions and new instances sound as before.
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kIrBallOn, 15}, "IR Ball On", false));
    // Own snapping: steps of 0.1 counted from -180 miss 0 by a rounding error.
    const juce::NormalisableRange<float> degrees(-180.0f, 180.0f, [](float a, float b, float n) { return a + (b - a) * n; },
                                                 [](float a, float b, float v) { return (v - a) / (b - a); },
                                                 [](float a, float b, float v) { return std::clamp(std::round(v * 10.0f) / 10.0f + 0.0f, a, b); });
    for (const auto& [id, name] : {std::pair{param::kIrBallRotation, "IR Ball Rotation"}, std::pair{param::kIrBallTilt, "IR Ball Tilt"}})
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 15}, name, degrees, 0.0f,
            juce::AudioParameterFloatAttributes().withLabel("deg").withStringFromValueFunction([](float v, int) { return juce::String(v, 1); })));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{param::kIrBallFocus, 15}, "IR Ball Focus",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f, juce::AudioParameterFloatAttributes().withLabel("%")));

    // The five effects of R42 share version hint 16 and are installed together: 25-flanger, 25-air, 25-freeze, 25-cloud, 26-crush.
    // All are off by default: older sessions and new instances sound as before.
    {
        std::string error;
        const bool ok = FlangerStage::append(p, 16, error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    // 25-air: 0 % = off.
    {
        std::string error;
        const bool ok = card::appendModuleParams(p, card::airModuleDesc(), card::airRegisterOptions(card::kAirPrefix, 16), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    // 25-freeze: CHORD HOLD.
    {
        std::string error;
        const bool ok = card::appendModuleParams(p, card::spectralFreezeModuleDesc(), card::spectralFreezeRegisterOptions(param::kSfreezePrefix, 16), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    // 25-cloud: Grain Cloud.
    {
        std::string error;
        const bool ok = card::appendModuleParams(p, card::grainCloudModuleDesc(), card::grainCloudRegisterOptions(param::kCloudPrefix, 16), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    // 26-crush: Bitcrusher.
    {
        auto options = card::bitcrusherRegisterOptions(crush::kPrefix, 16);
        for (auto& info : options.info) info.name = "CRUSH " + info.name;
        std::string error;
        const bool ok = card::appendModuleParams(p, card::bitcrusherModuleDesc(), options, error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }

    // 24-lead: version hint 17 (16 belongs to the five modules installed first). Off by default: older sessions and new instances sound as before.
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{param::kBoostOn, 17}, "Boost On", false));
    const auto boost = [&p](const char* id, const char* name, float max, float step, float def, const char* unit) {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 17}, name, juce::NormalisableRange<float>(0.0f, max, step), def,
            juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    boost(param::kBoostLevel, "Boost Volume", 12.0f, 0.1f, 3.0f, "dB");
    boost(param::kBoostGain, "Boost Gain", 5.0f, 0.1f, 1.5f, "");
    boost(param::kBoostDelay, "Boost Delay", 100.0f, 1.0f, 20.0f, "%");
    // 05-nam-pedal-chain: pedals 2..4, off by default.
    for (size_t k = 1; k < param::kPedalNam.size(); ++k) {
        const auto& id = param::kPedalNam[k];
        const auto name = "Pedal NAM " + juce::String(static_cast<int>(k) + 1);
        p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id.on, 18}, name + " On", false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id.in, 18}, name + " Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id.out, 18}, name + " Output", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
    }
    // 20-voice-edit, 20-voice-time: seven parameters for each voice of the Multivoicer.
    {
        std::string error;
        const bool ok = MultivoicerStage::appendVoices(p, param::kMvPrefix, 19, error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
    }
    return {p.begin(), p.end()};
}

// ============================================================================
// Factory programs (24-presets)
// ============================================================================
// The order is the host's program number: append only. A program sets every parameter except kAbSharedParams: what is not
// written here gets the value of kProgramCommon or, without one there, the default of the parameter.
namespace {
using ParamValues = std::vector<std::pair<const char*, float>>;
struct FactoryProgram {
    const char* name;
    ProgramGroup group;
    float levelDb;     // brings the program to the common loudness: added to the Amp Output (iterations/24-presets.md)
    ParamValues values;
    bool userModels = false; // plays the NAM model and the IRs of the user if there are any
    int cabA = 2, cabB = 1;  // built-in cabinets
};

const ParamValues kProgramCommon{{param::kOdOn, 0.0f}, {param::kAmpUseNam, 0.0f}};

ParamValues gatePattern(std::initializer_list<float> steps) { // 16 steps, repeated for 17..32
    ParamValues v;
    for (int k = 0; k < TranceGate::kMaxSteps; ++k)
        v.push_back({param::kTgStep[k], std::data(steps)[static_cast<size_t>(k) % steps.size()]});
    return v;
}

ParamValues operator+(ParamValues a, const ParamValues& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

const std::vector<FactoryProgram>& factoryPrograms() {
    using G = ProgramGroup;
    static const std::vector<FactoryProgram> programs{
        {"Modern Rhythm (High-Gain)", G::Rhythm, -1.1f,
         {{param::kOdOn, 1.0f}, {param::kOdDrive, 1.2f}, {param::kOdTone, 6.4f}, {param::kOdLevel, 7.8f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 6.2f}, {param::kAmpBass, 5.2f}, {param::kAmpMid, 5.5f},
          {param::kAmpTreble, 6.2f}, {param::kAmpPresence, 6.0f}, {param::kAmpDepth, 5.6f}, {param::kAmpMaster, 5.5f},
          {param::kEqBand[1], -1.8f}, {param::kEqBand[4], 1.5f}, {param::kEqBand[6], 1.8f}}},
        {"Crunch Rhythm (Tight)", G::Rhythm, 0.0f,
         {{param::kOdOn, 1.0f}, {param::kOdDrive, 2.0f}, {param::kOdTone, 5.8f}, {param::kOdLevel, 7.0f},
          {param::kAmpChannel, 1.0f}, {param::kAmpGain, 5.8f}, {param::kAmpBass, 5.6f}, {param::kAmpMid, 6.2f},
          {param::kAmpTreble, 5.8f}, {param::kAmpPresence, 5.5f}, {param::kAmpDepth, 5.4f}, {param::kAmpMaster, 5.8f}}},
        {"Frozen Shimmer (Ambient Clean)", G::Ambient, 4.8f,
         {{param::kChrOn, 1.0f}, {param::kChrRate, 0.65f}, {param::kChrDepth, 5.0f}, {param::kChrMix, 4.2f},
          {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.2f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 4.6f},
          {param::kAmpTreble, 6.4f}, {param::kAmpPresence, 6.2f}, {param::kAmpDepth, 4.8f}, {param::kAmpMaster, 6.2f},
          {param::kAmpBright, 1.0f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 440.0f}, {param::kDlyFb, 62.0f}, {param::kDlyMix, 24.0f},
          {param::kRevOn, 1.0f}, {param::kRevDecay, 7.8f}, {param::kRevMix, 44.0f}, {param::kRevShimmer, 52.0f}}},
        {"Octave Dive (Bend +2 Oct)", G::Lead, -0.3f,
         {{param::kWowOn, 1.0f}, {param::kWowMode, 0.0f},
          {param::kOdOn, 1.0f}, {param::kOdDrive, 1.5f}, {param::kOdLevel, 8.0f},
          {param::kAmpChannel, 2.0f}, {param::kAmpGain, 6.8f}, {param::kAmpMid, 5.0f}, {param::kAmpTreble, 6.2f}}},
        {"Drop C Chug (-4 st + Doubler)", G::Breakdown, -2.3f,
         {{param::kTranspose, -4.0f}, {param::kChug, 100.0f}, {param::kDoublerOn, 1.0f}, {param::kDoublerSprd, 13.4f},
          {param::kOdOn, 1.0f}, {param::kOdDrive, 1.0f}, {param::kOdTone, 6.8f}, {param::kOdLevel, 8.2f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 6.4f}, {param::kAmpBass, 4.8f}, {param::kAmpMid, 5.8f},
          {param::kAmpTreble, 6.4f}, {param::kAmpPresence, 6.5f},
          {param::kEqBand[0], -2.5f}, {param::kEqBand[2], -2.0f}, {param::kEqBand[5], 2.2f}}},
        {"Octave Doom Wall (OCT Sub)", G::Breakdown, -0.1f,
         {{param::kOctOn, 1.0f}, {param::kOctDry, 95.0f}, {param::kOct1, 51.0f}, {param::kOct2, 23.0f},
          {param::kDrtOn, 1.0f}, {param::kDrtDist, 5.8f}, {param::kDrtFilter, 6.0f}, {param::kDrtLevel, 6.2f},
          {param::kAmpChannel, 1.0f}, {param::kAmpGain, 6.2f}, {param::kAmpDepth, 6.8f},
          {param::kRevOn, 1.0f}, {param::kRevDecay, 6.0f}, {param::kRevMix, 22.0f}, {param::kRevShimmer, 15.0f}}},
        {"Soaring Tape Lead (DLY/REV)", G::Lead, 0.0f,
         {{param::kOdOn, 1.0f}, {param::kOdDrive, 2.4f}, {param::kOdTone, 6.0f}, {param::kOdLevel, 7.6f},
          {param::kAmpChannel, 2.0f}, {param::kAmpGain, 7.4f}, {param::kAmpMid, 5.0f}, {param::kAmpTreble, 6.2f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 410.0f}, {param::kDlyFb, 58.0f}, {param::kDlyDrive, 5.5f}, {param::kDlyMix, 22.0f},
          {param::kRevOn, 1.0f}, {param::kRevDecay, 6.2f}, {param::kRevMix, 26.0f}, {param::kRevShimmer, 20.0f}}},
        {"Neutral Rig (Noon EQ)", G::UserModel, 3.6f,
         {{param::kAmpChannel, 2.0f}, {param::kAmpGain, 5.0f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 5.0f},
          {param::kAmpTreble, 5.0f}, {param::kAmpPresence, 5.0f}, {param::kAmpDepth, 5.0f}, {param::kAmpMaster, 5.0f},
          {param::kAmpUseNam, 1.0f}}, true},
        {"BuzzOuter Signature (Custom IR)", G::UserModel, 2.3f,
         {{param::kAmpChannel, 3.0f}, {param::kAmpGain, 5.0f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 5.0f},
          {param::kAmpTreble, 5.0f}, {param::kAmpPresence, 5.0f}, {param::kAmpDepth, 5.0f}, {param::kAmpMaster, 5.0f},
          {param::kAmpUseNam, 1.0f}}, true, 3},

        {"Saw Rhythm", G::Rhythm, 1.6f,
         {{param::kHm2On, 1.0f}, {param::kHm2Drive, 85.0f}, {param::kHm2Bass, 80.0f},
          {param::kHm2Treble, 85.0f}, {param::kHm2Level, 60.0f},
          {param::kAmpChannel, 1.0f}, {param::kAmpGain, 3.0f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 6.0f},
          {param::kAmpTreble, 5.2f}, {param::kAmpPresence, 5.0f}, {param::kEqBand[2], -2.0f}, {param::kEqLpf, 9500.0f}}},
        {"Low Tight Rhythm (Pre-EQ)", G::Rhythm, 0.4f,
         {{param::kTranspose, -2.0f}, {param::kChug, 35.0f},
          {param::kPreEqOn, 1.0f}, {param::kPreEqFreq[0], 110.0f}, {param::kPreEqQ[0], 0.7f}, {param::kPreEqGain[0], -7.0f},
          {param::kPreEqFreq[1], 750.0f}, {param::kPreEqQ[1], 0.8f}, {param::kPreEqGain[1], 4.0f},
          {param::kPreEqFreq[2], 2400.0f}, {param::kPreEqQ[2], 1.0f}, {param::kPreEqGain[2], 3.0f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 5.6f}, {param::kAmpBass, 5.4f}, {param::kAmpMid, 5.2f},
          {param::kAmpTreble, 5.8f}, {param::kAmpPresence, 5.8f}, {param::kAmpDepth, 5.8f}}},
        {"Sub Drop Breakdown (SUB)", G::Breakdown, -1.7f,
         {{param::kTranspose, -5.0f}, {param::kChug, 85.0f}, {param::kSubLevel, 55.0f},
          {param::kDoublerOn, 1.0f}, {param::kDoublerSprd, 11.0f}, {param::kDoublerLayout, 1.0f},
          {param::kOdOn, 1.0f}, {param::kOdDrive, 0.8f}, {param::kOdTone, 6.6f}, {param::kOdLevel, 8.4f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 6.0f}, {param::kAmpBass, 4.6f}, {param::kAmpMid, 5.6f},
          {param::kAmpTreble, 6.2f}, {param::kAmpPresence, 6.4f},
          {param::kEqPosition, 1.0f}, {param::kEqBand[2], -2.0f}, {param::kEqBand[6], 1.5f}}},
        {"Stutter Breakdown (Gate Pattern)", G::Breakdown, 1.2f,
         ParamValues{{param::kTgOn, 1.0f}, {param::kTgTrigger, 1.0f}, {param::kTgThresh, -36.0f}, {param::kTgRate, 1.0f},
          {param::kTgAttack, 2.0f}, {param::kTgRelease, 8.0f}, {param::kTranspose, -3.0f},
          {param::kOdOn, 1.0f}, {param::kOdDrive, 1.0f}, {param::kOdTone, 6.6f}, {param::kOdLevel, 8.0f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 5.6f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 5.4f},
          {param::kAmpTreble, 6.0f}, {param::kAmpPresence, 6.0f}}
          + gatePattern({1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f})},
        {"Smooth Lead (Comp + Hall)", G::Lead, 1.2f,
         {{param::kCompOn, 1.0f}, {param::kCompMode, 1.0f}, {param::kCompThresh, -34.0f}, {param::kCompRatio, 4.0f},
          {param::kCompAttack, 12.0f}, {param::kCompRelease, 180.0f}, {param::kCompMix, 80.0f}, {param::kCompMakeup, 4.0f},
          {param::kOdOn, 1.0f}, {param::kOdDrive, 3.2f}, {param::kOdTone, 5.0f}, {param::kOdLevel, 7.0f},
          {param::kAmpChannel, 2.0f}, {param::kAmpGain, 6.6f}, {param::kAmpBass, 5.4f}, {param::kAmpMid, 5.0f},
          {param::kAmpTreble, 5.2f}, {param::kAmpPresence, 5.2f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 460.0f}, {param::kDlyFb, 36.0f}, {param::kDlyMix, 20.0f}, {param::kDlyDuck, 45.0f},
          {param::kRevOn, 1.0f}, {param::kRevMode, 2.0f}, {param::kRevDecay, 5.0f}, {param::kRevMix, 22.0f},
          {param::kRevShimmer, 0.0f}, {param::kRevDark, 0.0f}, {param::kRevDuck, 35.0f}}},
        {"Old Radio Solo (Lo-Fi)", G::Lead, 2.7f,
         {{param::kOdOn, 1.0f}, {param::kOdDrive, 3.0f}, {param::kOdTone, 6.0f}, {param::kOdLevel, 7.0f},
          {param::kAmpChannel, 1.0f}, {param::kAmpGain, 5.0f}, {param::kAmpMid, 6.6f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 130.0f}, {param::kDlyFb, 18.0f}, {param::kDlyMix, 18.0f},
          {param::kRadioBypass, 0.0f}, {param::kRadioLowCut, 380.0f}, {param::kRadioHighCut, 3200.0f}, {param::kRadioDrive, 35.0f},
          {param::kRadioMix, 100.0f}}},
        {"Glass Clean (Comp + Chorus)", G::Clean, 6.2f,
         {{param::kCompOn, 1.0f}, {param::kCompThresh, -36.0f}, {param::kCompRatio, 4.0f}, {param::kCompAttack, 3.0f},
          {param::kCompRelease, 160.0f}, {param::kCompMix, 100.0f}, {param::kCompMakeup, 8.0f},
          {param::kChrOn, 1.0f}, {param::kChrRate, 0.5f}, {param::kChrDepth, 4.0f}, {param::kChrMix, 3.4f},
          {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.0f}, {param::kAmpBass, 4.8f}, {param::kAmpMid, 4.8f},
          {param::kAmpTreble, 7.4f}, {param::kAmpPresence, 7.2f}, {param::kAmpBright, 1.0f},
          {param::kEqBand[2], -2.5f}, {param::kEqBand[5], 3.0f}, {param::kEqBand[6], 4.5f},
          {param::kRevOn, 1.0f}, {param::kRevMode, 1.0f}, {param::kRevDecay, 3.0f}, {param::kRevMix, 18.0f},
          {param::kRevShimmer, 0.0f}, {param::kRevDark, 0.0f}, {param::kRevHighCut, 9000.0f}}, false, 0, 1},
        {"Pulse Clean (Tremolo + Plate)", G::Clean, 9.8f,
         {{param::kCompOn, 1.0f}, {param::kCompMode, 1.0f}, {param::kCompThresh, -36.0f}, {param::kCompRatio, 3.0f},
          {param::kCompMix, 100.0f}, {param::kCompMakeup, 7.0f},
          {param::kAmpChannel, 0.0f}, {param::kAmpGain, 4.4f}, {param::kAmpBass, 5.2f}, {param::kAmpMid, 5.6f},
          {param::kAmpTreble, 6.6f}, {param::kAmpPresence, 6.2f},
          {param::kEqBand[2], -1.5f}, {param::kEqBand[5], 3.0f}, {param::kEqBand[6], 4.0f},
          {param::kTremOn, 1.0f}, {param::kTremMode, 1.0f}, {param::kTremRate, 4.6f}, {param::kTremDepth, 62.0f},
          {param::kRevOn, 1.0f}, {param::kRevMode, 3.0f}, {param::kRevDecay, 4.2f}, {param::kRevMix, 24.0f},
          {param::kRevShimmer, 0.0f}, {param::kRevDark, 0.0f}, {param::kRevHighCut, 7500.0f}}, false, 0, 1},
        {"Backwards Bloom (Reverse)", G::Ambient, 6.9f,
         {{param::kCompOn, 1.0f}, {param::kCompMode, 1.0f}, {param::kCompThresh, -34.0f}, {param::kCompRatio, 3.0f}, {param::kCompMix, 18.0f}, {param::kCompMakeup, 5.0f},
          {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.6f}, {param::kAmpBass, 4.8f}, {param::kAmpMid, 5.0f},
          {param::kAmpTreble, 6.8f}, {param::kAmpPresence, 6.4f},
          {param::kRdlOn, 1.0f}, {param::kRdlTime, 620.0f}, {param::kRdlFb, 38.0f}, {param::kRdlMix, 55.0f},
          {param::kRevOn, 1.0f}, {param::kRevMode, 2.0f}, {param::kRevDecay, 7.5f}, {param::kRevMix, 38.0f},
          {param::kRevShimmer, 0.0f}, {param::kRevHighCut, 7000.0f},
          {param::kShimmerOn, 1.0f}, {param::kShimmerMix, 18.0f}, {param::kShimmerDecay, 5.0f},
          {param::kEqPosition, 1.0f}, {param::kEqBand[2], -3.0f}, {param::kEqBand[5], 3.0f}, {param::kEqBand[6], 3.5f}}, false, 0, 1},

        // ---- 24-bank: expanded 1.0 factory library (indices 18..33) ----
        {"Studio Clean (Comp + Room)", G::Clean, 6.5f,
         {{param::kCompOn, 1.0f}, {param::kCompMode, 0.0f}, {param::kCompThresh, -32.0f}, {param::kCompRatio, 3.0f},
          {param::kCompAttack, 10.0f}, {param::kCompRelease, 140.0f}, {param::kCompMix, 85.0f}, {param::kCompMakeup, 6.0f},
          {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.4f}, {param::kAmpBass, 5.2f}, {param::kAmpMid, 5.0f},
          {param::kAmpTreble, 6.2f}, {param::kAmpPresence, 6.0f}, {param::kAmpMaster, 6.0f},
          {param::kRevOn, 1.0f}, {param::kRevMode, 0.0f}, {param::kRevDecay, 2.4f}, {param::kRevMix, 16.0f}}, false, 0, 1},
        {"Warm Jazz Clean", G::Clean, 7.0f,
         {{param::kCompOn, 1.0f}, {param::kCompMode, 1.0f}, {param::kCompThresh, -30.0f}, {param::kCompRatio, 2.5f},
          {param::kCompMix, 75.0f}, {param::kCompMakeup, 5.0f},
          {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.8f}, {param::kAmpBass, 5.8f}, {param::kAmpMid, 5.6f},
          {param::kAmpTreble, 4.4f}, {param::kAmpPresence, 4.2f}, {param::kAmpDepth, 5.6f}, {param::kAmpMaster, 6.2f},
          {param::kRevOn, 1.0f}, {param::kRevMode, 1.0f}, {param::kRevDecay, 2.8f}, {param::kRevMix, 14.0f}}, false, 0, 1},
        {"Tight Modern Blend (Cab C+D)", G::Rhythm, -1.2f,
         {{param::kOdOn, 1.0f}, {param::kOdDrive, 1.0f}, {param::kOdTone, 6.5f}, {param::kOdLevel, 8.0f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 6.0f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 5.6f},
          {param::kAmpTreble, 6.2f}, {param::kAmpPresence, 6.2f}, {param::kAmpDepth, 5.4f}, {param::kAmpMaster, 5.4f},
          {"cabCOn", 1.0f}, {"cabCLevel", -3.0f}, {"cabCPan", -0.35f},
          {"cabDOn", 1.0f}, {"cabDLevel", -3.0f}, {"cabDPan", 0.35f}}},
        {"Mid-Forward Thrash", G::Rhythm, -0.6f,
         {{param::kOdOn, 1.0f}, {param::kOdDrive, 1.6f}, {param::kOdTone, 6.8f}, {param::kOdLevel, 7.6f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 5.8f}, {param::kAmpBass, 4.6f}, {param::kAmpMid, 6.8f},
          {param::kAmpTreble, 6.4f}, {param::kAmpPresence, 6.0f}, {param::kAmpMaster, 5.6f},
          {param::kEqBand[1], -1.0f}, {param::kEqBand[3], 2.0f}, {param::kEqBand[5], 1.5f}}},
        {"Singing Octave Lead (Boost)", G::Lead, 0.2f,
         {{param::kOdOn, 1.0f}, {param::kOdDrive, 2.2f}, {param::kOdTone, 5.8f}, {param::kOdLevel, 7.5f},
          {param::kAmpChannel, 2.0f}, {param::kAmpGain, 7.0f}, {param::kAmpMid, 5.8f}, {param::kAmpTreble, 6.0f},
          {param::kBoostOn, 1.0f}, {param::kBoostLevel, 2.0f}, {param::kBoostGain, 1.0f}, {param::kBoostDelay, 15.0f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 380.0f}, {param::kDlyFb, 42.0f}, {param::kDlyMix, 18.0f},
          {param::kRevOn, 1.0f}, {param::kRevDecay, 4.5f}, {param::kRevMix, 22.0f}}},
        {"Eight-String Sludge (-6 st)", G::Breakdown, -1.5f,
         {{param::kTranspose, -6.0f}, {param::kChug, 90.0f}, {param::kSubLevel, 30.0f},
          {param::kOdOn, 1.0f}, {param::kOdDrive, 1.2f}, {param::kOdTone, 6.6f}, {param::kOdLevel, 8.2f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 6.2f}, {param::kAmpBass, 4.4f}, {param::kAmpMid, 5.8f},
          {param::kAmpTreble, 6.4f}, {param::kAmpPresence, 6.4f}, {param::kAmpDepth, 5.8f}}},
        {"Sub Bass Foundation (SUB)", G::Sub, -1.0f,
         {{param::kChug, 60.0f}, {param::kSubLevel, 70.0f},
          {param::kAmpChannel, 1.0f}, {param::kAmpGain, 4.6f}, {param::kAmpBass, 5.8f}, {param::kAmpMid, 5.4f},
          {param::kAmpTreble, 5.0f}, {param::kAmpPresence, 4.8f}, {param::kAmpDepth, 6.2f}, {param::kAmpMaster, 5.8f}}},
        {"Thall Sub Pulse (Drop -5)", G::Sub, -1.6f,
         {{param::kTranspose, -5.0f}, {param::kChug, 95.0f}, {param::kSubLevel, 65.0f},
          {param::kOdOn, 1.0f}, {param::kOdDrive, 0.8f}, {param::kOdTone, 6.8f}, {param::kOdLevel, 8.4f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 5.8f}, {param::kAmpBass, 4.6f}, {param::kAmpMid, 5.8f},
          {param::kAmpTreble, 6.4f}, {param::kAmpPresence, 6.5f}}},
        {"Mono Lead Synth (Saw)", G::Synth, 0.5f,
         {{param::kSynthBypass, 0.0f}, {"synth_osc_wave", 0.0f}, {"synth_cutoff", 2200.0f}, {"synth_resonance", 35.0f},
          {"synth_mix", 85.0f}, {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.2f}, {param::kAmpMaster, 5.5f},
          {param::kRevOn, 1.0f}, {param::kRevDecay, 4.0f}, {param::kRevMix, 20.0f}}},
        {"Bass Acid Synth (Filter)", G::Synth, 0.0f,
         {{param::kSynthBypass, 0.0f}, {"synth_osc_wave", 1.0f}, {"synth_cutoff", 950.0f}, {"synth_resonance", 65.0f},
          {"synth_env_mod", 60.0f}, {"synth_mix", 90.0f}, {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.0f},
          {param::kAmpMaster, 5.5f}}},
        {"Hybrid Guitar Synth Blend", G::Synth, 0.2f,
         {{param::kSynthBypass, 0.0f}, {"synth_osc_wave", 2.0f}, {"synth_cutoff", 1800.0f}, {"synth_mix", 42.0f},
          {param::kAmpChannel, 1.0f}, {param::kAmpGain, 5.2f}, {param::kAmpMid, 5.6f}, {param::kAmpMaster, 5.6f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 390.0f}, {param::kDlyFb, 36.0f}, {param::kDlyMix, 20.0f}}},
        {"Glitch Stutter Machine", G::Creative, 0.4f,
         {{param::kGlitchBypass, 0.0f}, {param::kGlitchMode, 1.0f}, {param::kGlitchRate, 3.0f}, {param::kGlitchMix, 65.0f},
          {param::kAmpChannel, 3.0f}, {param::kAmpGain, 6.0f}, {param::kAmpMid, 5.5f}, {param::kAmpTreble, 6.0f}}},
        {"Lo-Fi Bitcrush Tape", G::Creative, 0.8f,
         {{param::kCrushOn, 1.0f}, {param::kCrushBits, 6.0f}, {param::kCrushRate, 4.0f}, {param::kCrushMix, 55.0f},
          {param::kAmpChannel, 1.0f}, {param::kAmpGain, 4.8f}, {param::kAmpMid, 6.0f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 320.0f}, {param::kDlyFb, 40.0f}, {param::kDlyMix, 24.0f}}},
        {"Frozen Cloud Pad", G::Creative, 5.2f,
         {{param::kSfreezeOn, 1.0f}, {param::kSfreezeHold, 0.0f}, {param::kSfreezeLevel, 65.0f},
          {"cloud_on", 1.0f}, {"cloud_density", 55.0f}, {"cloud_size", 60.0f}, {"cloud_mix", 45.0f},
          {param::kAmpChannel, 0.0f}, {param::kAmpGain, 3.4f}, {param::kAmpMaster, 6.0f},
          {param::kRevOn, 1.0f}, {param::kRevDecay, 8.0f}, {param::kRevMix, 42.0f}}, false, 0, 1},
        {"External NAM Clean (Noon)", G::UserModel, 3.8f,
         {{param::kAmpChannel, 0.0f}, {param::kAmpGain, 5.0f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 5.0f},
          {param::kAmpTreble, 5.0f}, {param::kAmpPresence, 5.0f}, {param::kAmpDepth, 5.0f}, {param::kAmpMaster, 5.0f},
          {param::kAmpUseNam, 1.0f}}, true},
        {"External NAM Lead (Custom IR)", G::UserModel, 2.4f,
         {{param::kAmpChannel, 2.0f}, {param::kAmpGain, 5.0f}, {param::kAmpBass, 5.0f}, {param::kAmpMid, 5.0f},
          {param::kAmpTreble, 5.0f}, {param::kAmpPresence, 5.0f}, {param::kAmpDepth, 5.0f}, {param::kAmpMaster, 5.0f},
          {param::kAmpUseNam, 1.0f},
          {param::kDlyOn, 1.0f}, {param::kDlyTime, 400.0f}, {param::kDlyFb, 40.0f}, {param::kDlyMix, 20.0f},
          {param::kRevOn, 1.0f}, {param::kRevDecay, 5.0f}, {param::kRevMix, 22.0f}}, true, 3},
    };
    return programs;
}
} // namespace

juce::StringArray BuzzRigProcessor::getFactoryPresetNames() {
    juce::StringArray names;
    for (const auto& program : factoryPrograms())
        names.add(program.name);
    return names;
}

ProgramGroup BuzzRigProcessor::getProgramGroup(int index) {
    const auto& programs = factoryPrograms();
    return programs[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(programs.size()) - 1))].group;
}

juce::String BuzzRigProcessor::getProgramGroupName(ProgramGroup group) {
    switch (group) {
        case ProgramGroup::Rhythm:    return "RHYTHM";
        case ProgramGroup::Breakdown: return "BREAKDOWN";
        case ProgramGroup::Lead:      return "LEAD";
        case ProgramGroup::Clean:     return "CLEAN";
        case ProgramGroup::Ambient:   return "AMBIENT";
        case ProgramGroup::Sub:       return "SUB / BASS";
        case ProgramGroup::Synth:     return "SYNTH";
        case ProgramGroup::Creative:  return "CREATIVE";
        case ProgramGroup::UserModel: return "YOUR NAM / IR";
    }
    return {};
}

bool BuzzRigProcessor::isProgramUserModel(int index) {
    const auto& programs = factoryPrograms();
    if (index < 0 || index >= static_cast<int>(programs.size()))
        return false;
    return programs[static_cast<size_t>(index)].userModels;
}

// A small JSON object; it holds no secrets. Never touched from the audio thread.
namespace {
constexpr int kMaxSettingsBytes = 16384; // a larger file is not ours: ignored (and replaced by the next save)
constexpr const char* kAmpCabChoiceKey = "ampCabChoice";
constexpr const char* kFavoriteProgramsKey = "favoritePrograms";

juce::var readSettings(const juce::File& file) {
    if (file == juce::File() || !file.existsAsFile())
        return {};
    // One read from one open file. File::loadFileAsString takes the length by path, so it cuts the text short when
    // another instance replaces the file in between.
    juce::FileInputStream in(file);
    char text[kMaxSettingsBytes + 1];
    const int size = in.openedOk() ? in.read(text, static_cast<int>(sizeof(text))) : 0;
    if (size <= 0 || size > kMaxSettingsBytes)
        return {};
    return juce::JSON::parse(juce::String::fromUTF8(text, size));
}

// The same words in the saved state (ROUTING) and in the settings file; anything else means Ask.
const char* ampCabChoiceName(AmpCabChoice c) noexcept {
    return c == AmpCabChoice::DisableCab ? "disable" : c == AmpCabChoice::KeepCab ? "keep" : "ask";
}
AmpCabChoice ampCabChoiceFromName(const juce::String& s) noexcept {
    return s == "disable" ? AmpCabChoice::DisableCab : s == "keep" ? AmpCabChoice::KeepCab : AmpCabChoice::Ask;
}
} // namespace

// ============================================================================
// Lifecycle
// ============================================================================

BuzzRigProcessor::BuzzRigProcessor(juce::File userSettingsFile)
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         // Optional External Key for the Studio Gate (08-key-host): disabled until the host connects it.
                         .withInput("Key", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "BUZZRIG_STATE", createParameterLayout()),
      userSettingsFile_(std::move(userSettingsFile)) {
    for (size_t k = 0; k < pedalNamRaw_.size(); ++k) {
        const auto& id = param::kPedalNam[k];
        pedalNamRaw_[k] = {apvts_.getRawParameterValue(id.on), apvts_.getRawParameterValue(id.in), apvts_.getRawParameterValue(id.out)};
    }
    // 05-amp-cab-global: a new instance starts with the user's value; setStateInformation replaces it with the project's.
    setAmpCabChoice(getAmpCabChoiceForNewProjects());
    // D1 (19.12.2026): housekeeping used to run only from the editor's timer, so with the window closed the
    // host never learned the new PDC after a pitchHq change (58 vs 1023 smp). Offline tools without a
    // MessageManager (buzzrig_smoke_test) get no timer; they read getLatencySamples() after prepareToPlay.
    // Stage 9 / AU (19.12.2026): hosts query the latency right after construction / setStateInformation,
    // before prepareToPlay; it used to be 0 then (AU in REAPER showed PDC 0 for ~2.5 s after a reload).
    // Prepare the Transpose engines at a provisional 48 kHz so a valid PDC is reported from the start;
    // prepareToPlay re-prepares them at the real rate and reports the exact value.
    transposeEngine_.prepare(48000.0, 2);
    transposeHqEngine_.prepare(48000.0, 2, polypitch::QualityMode::Ultra);
    chugAdvanced_.prepare(48000.0, ChugShaper::Topology::Advanced);
    multivoicer_.prepare(48000.0, 512);
    updateReportedLatency();
    midiLearn_.attach(apvts_);
    for (int i = 0; i < TranceGate::kMaxSteps; ++i)
        tgStepRaw_[static_cast<size_t>(i)] = apvts_.getRawParameterValue(param::kTgStep[i]);
    for (size_t i = 0; i < cabRaw_.size(); ++i) {
        const auto& id = param::kCabSlots[i];
        auto raw = [this](const char* paramId) { return paramId != nullptr ? apvts_.getRawParameterValue(paramId) : nullptr; };
        cabRaw_[i] = {raw(id.on), raw(id.level), raw(id.pan), raw(id.delay), raw(id.phase), raw(id.hpf), raw(id.lpf),
                      raw(id.mute), raw(id.solo), raw(id.micPos), raw(id.micDist)};
    }
    const auto voices = card::multivoicerVoicesDesc();
    for (size_t i = 0; i < voices.params.size(); ++i)
        mvVoiceRaw_[i / card::kVoiceFields][i % card::kVoiceFields] = apvts_.getRawParameterValue(param::kMvPrefix + juce::String(voices.params[i].id));
    apvts_.addParameterListener(param::kCabSecOn, &cabSecListener_);
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(kHousekeepingHz);
}

BuzzRigProcessor::~BuzzRigProcessor() {
    apvts_.removeParameterListener(param::kCabSecOn, &cabSecListener_);
    stopTimer();
    // Queued loads are dropped; a running one uses the engines, so wait for it however long the file takes.
    if (relinkSearch_ != nullptr) relinkSearch_->cancel = true;
    relinkPool_.removeAllJobs(true, -1);
    loaderPool_.removeAllJobs(true, -1);
    const std::lock_guard<std::recursive_mutex> lock(loaderGuard_->mutex);
    loaderGuard_->alive = false;
}

double BuzzRigProcessor::getTailLengthSeconds() const {
    if (getBool(param::kPostFxSecOn) && getBool(param::kShimmerOn) && getBool(param::kShimmerFreeze))
        return std::numeric_limits<double>::infinity();
    const auto hold = readChordHoldParameters();
    if (SpectralFreezeStage::endless(hold))
        return std::numeric_limits<double>::infinity();
    // 30 s is the allowance of the plugin without the Reverse Delay. Called from any thread: parameters and atomics only.
    constexpr double kBaseTail = 30.0;
    const int ringing = getRingingFx(); // switched off, still heard (13-fx-tails); each ends within kBaseTail
    if (!getBool(param::kPostFxSecOn) || !getBool(param::kRdlOn)) {
        const bool reverbs = (ringing & (kReverbRings | kShimmerRings)) != 0
                          || (getBool(param::kPostFxSecOn) && (getBool(param::kRevOn) || getBool(param::kShimmerOn)));
        double tail = kBaseTail;
        if ((ringing & kReverseDelayRings) != 0) { // what comes behind it as below
            static_assert(tail::kMaxSeconds <= kBaseTail);
            if (reverbs) tail += kBaseTail;
            if (!getBool(param::kGlitchBypass)) tail += glitch_.tailSeconds();
            if (getBool(param::kCloudOn)) tail += GrainCloudStage::tailSeconds();
        }
        return tail + SpectralFreezeStage::tailSeconds(hold);
    }
    ReverseDelay::Params rp;
    rp.on = true;
    // Host: the tempo may change at any time, so take the note at 30 BPM, the slowest noteToMs knows
    // (tailSeconds clamps it to the longest fragment): never shorter than what will be heard.
    rp.timeMs = std::lround(getRaw(param::kRdlSync)) == 1
        ? TapeDelayPedal::noteToMs(static_cast<int>(std::lround(getRaw(param::kRdlNote))), 30.0)
        : getRaw(param::kRdlTime);
    rp.feedback = getRaw(param::kRdlFb);
    double tail = ReverseDelay::tailSeconds(rp);
    // A reverb behind it rings on after the last repeat: the two tails add up.
    if (getBool(param::kRevOn) || getBool(param::kShimmerOn) || (ringing & (kReverbRings | kShimmerRings)) != 0)
        tail += kBaseTail;
    if (!getBool(param::kGlitchBypass))
        tail += glitch_.tailSeconds(); // it repeats what it has recorded
    if (getBool(param::kCloudOn))
        tail += GrainCloudStage::tailSeconds();
    return std::max(kBaseTail, tail) + SpectralFreezeStage::tailSeconds(hold); // Delay and Reverb ring on after it
}

float BuzzRigProcessor::getRaw(const char* paramId) const noexcept {
    if (auto* v = apvts_.getRawParameterValue(paramId))
        return midiLearn_.value(v, v->load(std::memory_order_relaxed)); // a not yet published learned CC wins
    return 0.0f;
}

void BuzzRigProcessor::setStatusMessage(const juce::String& msg) {
    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        statusMessage_ = msg;
    }
    sendChangeMessage();
}

juce::String BuzzRigProcessor::getLastStatusMessage() const {
    std::lock_guard<std::mutex> lock(statusMutex_);
    return statusMessage_;
}

// ============================================================================
// DRIVE (07-drive-chain): GRIT -> OD -> DIRT -> FUZZ -> SAW
// ============================================================================
// OD, DIRT, FUZZ and SAW start clean, fade in and out over 15 ms against the signal in front of them, delayed as they are, and
// are not run while they are off. A steady pedal is heard as it is, without the mix. GRIT does the same by itself.
void BuzzRigProcessor::clearDriveLines() noexcept {
    for (auto& line : driveDry_) line.reset();
    driveBypass_.reset();
}

void BuzzRigProcessor::resetDrive() noexcept {
    driveMix_.fill(0.0f);
    driveRunning_.fill(false); // the start of a pedal resets it
    grindPedal_.reset();
    clearDriveLines();
}

void BuzzRigProcessor::feedDriveBypass(const juce::AudioBuffer<float>& buffer) noexcept {
    const int numCh = std::min(buffer.getNumChannels(), 2), cap = driveBypassScratch_.getNumSamples();
    for (int pos = 0; cap > 0 && pos < buffer.getNumSamples(); pos += cap) {
        const float* in[2] = {buffer.getReadPointer(0, pos), buffer.getReadPointer(numCh - 1, pos)};
        driveBypass_.process(in, driveBypassScratch_.getArrayOfWritePointers(), numCh, std::min(cap, buffer.getNumSamples() - pos));
    }
}

void BuzzRigProcessor::processDrive(juce::AudioBuffer<float>& buffer, bool pair) noexcept {
    const int numCh = std::min(buffer.getNumChannels(), 2), total = buffer.getNumSamples(), cap = driveScratch_.getNumSamples();
    if (numCh <= 0 || cap <= 0) return;

    const bool section = pair && getBool(param::kSecDriveOn);
    const std::array<bool, 5> on{section && getBool(param::kGrindOn), section && getBool(param::kOdOn), section && getBool(param::kDrtOn),
                                 section && getBool(param::kFuzzOn), section && getBool(param::kHm2On)};
    if (rampSnap_ || !pair)
        for (size_t k = 0; k < on.size(); ++k) driveMix_[k] = on[k] ? 1.0f : 0.0f;
    const float step = static_cast<float>(1.0 / (0.015 * sampleRate_));

    GrindPedal::Parameters gp;
    gp.on = on[0];
    gp.mode = std::clamp(static_cast<int>(std::lround(getRaw(param::kGrindMode))), 0, GrindPedal::kModes - 1);
    gp.boostPct = getRaw(param::kGrindBoost);
    gp.saturation = getBool(param::kGrindSat);
    gp.trimDb = getRaw(param::kGrindTrim);
    FuzzVintage::Parameters fp;
    fp.mode = getRaw(param::kFuzzMode) >= 0.5f ? FuzzVintage::Mode::Modern : FuzzVintage::Mode::Vintage;
    fp.fuzzPercent = getRaw(param::kFuzzAmount);
    fp.bassDb = getRaw(param::kFuzzBass);
    fp.trebleDb = getRaw(param::kFuzzTreble);
    fp.levelDb = getRaw(param::kFuzzLevel);
    const Hm2Drive::Parameters hp{getRaw(param::kHm2Drive) * 0.01f, getRaw(param::kHm2Bass) * 0.01f,
                                  getRaw(param::kHm2Treble) * 0.01f, getRaw(param::kHm2Level) * 0.01f, false};
    const float hm2Gain = dbToGain(kHm2MakeupDb);

    for (int pos = 0; pos < total; pos += cap) {
        const int n = std::min(cap, total - pos);
        juce::AudioBuffer<float> io(buffer.getArrayOfWritePointers(), numCh, pos, n);
        float* const* x = io.getArrayOfWritePointers();
        // With the pair off the pedals are passed too: their delays are then full of the plain signal when it returns.
        if (!pair) driveBypass_.process(x, driveBypassScratch_.getArrayOfWritePointers(), numCh, n);
        grindPedal_.process(x, numCh, n, gp);
        for (size_t k = 1; k < on.size(); ++k) {
            float& mix = driveMix_[k];
            if (!on[k] && mix <= 0.0f) {
                driveRunning_[k] = false;
                driveDry_[k].process(x, x, numCh, n);
                continue;
            }
            const bool start = !std::exchange(driveRunning_[k], true);
            driveDry_[k].process(x, driveScratch_.getArrayOfWritePointers(), numCh, n);
            if (k == 1) {
                if (start) odPedal_.reset();
                odPedal_.process(io, true, getRaw(param::kOdDrive) * 0.1f, getRaw(param::kOdTone) * 0.1f, getRaw(param::kOdLevel) * 0.1f);
            } else if (k == 2) {
                if (start) drtPedal_.reset();
                drtPedal_.process(io, true, getRaw(param::kDrtDist) * 0.1f, getRaw(param::kDrtFilter) * 0.1f, getRaw(param::kDrtLevel) * 0.1f);
            } else if (k == 3) {
                fuzzPedal_.setParameters(fp);
                if (start) fuzzPedal_.reset(); // on the current knobs
                fuzzPedal_.process(x[0], numCh > 1 ? x[1] : nullptr, n);
            } else {
                hm2Pedal_.setParameters(hp);
                if (start) hm2Pedal_.reset();
                hm2Pedal_.process(x, numCh, n);
                io.applyGain(hm2Gain);
            }
            for (int i = 0; i < n && (mix < 1.0f || !on[k]); ++i) {
                mix = on[k] ? std::min(1.0f, mix + step) : std::max(0.0f, mix - step);
                for (int c = 0; c < numCh; ++c) {
                    const float dry = driveScratch_.getReadPointer(c)[i];
                    if (mix < 1.0f) x[c][i] = mix > 0.0f ? dry + mix * (x[c][i] - dry) : dry;
                }
            }
            if (k == 3) {
                const float peak = io.getMagnitude(0, n);
                if (peak > uiFuzzPeak_.load(std::memory_order_relaxed))
                    uiFuzzPeak_.store(peak, std::memory_order_relaxed);
            }
        }
        if (!pair)
            for (int c = 0; c < numCh; ++c) io.copyFrom(c, 0, driveBypassScratch_, c, 0, n);
    }
}

template <typename Run>
void BuzzRigProcessor::runSwitched(juce::AudioBuffer<float>& buffer, SectionFade& fade, bool on, float warmupMs, Run&& run) {
    if (on != fade.on) {
        fade.on = on;
        fade.warmupLeft = on && fade.mix <= 0.0f ? static_cast<int>(std::lround(0.001 * warmupMs * sampleRate_)) : 0;
    }
    if (sectionDry_.getNumSamples() <= 0)
        fade.settle(on); // not prepared
    const float target = on ? 1.0f : 0.0f;
    if (fade.mix == target) {
        run(buffer, on);
        return;
    }
    const int channels = std::min(buffer.getNumChannels(), 2), total = buffer.getNumSamples();
    const float step = static_cast<float>(1.0 / (0.010 * sampleRate_));
    for (int pos = 0; pos < total;) {
        const int n = std::min(sectionDry_.getNumSamples(), total - pos);
        juce::AudioBuffer<float> io(buffer.getArrayOfWritePointers(), channels, pos, n);
        const bool fading = fade.mix != target;
        if (fading)
            for (int c = 0; c < channels; ++c)
                sectionDry_.copyFrom(c, 0, io, c, 0, n);
        run(io, on || fading);
        for (int i = 0; fading && i < n; ++i) {
            if (fade.warmupLeft > 0)
                --fade.warmupLeft;
            else
                fade.mix = on ? std::min(1.0f, fade.mix + step) : std::max(0.0f, fade.mix - step);
            if (fade.mix < 1.0f)
                for (int c = 0; c < channels; ++c) {
                    const float dry = sectionDry_.getSample(c, i);
                    io.setSample(c, i, fade.mix > 0.0f ? dry + fade.mix * (io.getSample(c, i) - dry) : dry);
                }
        }
        pos += n;
    }
}

BuzzRigProcessor::SectionIds BuzzRigProcessor::sectionIds(Area area) noexcept {
    switch (area) {
        case Area::PreFx: return {param::kSecPreFxOn};
        case Area::Pitch: return {param::kSecPitchOn};
        case Area::Drive: return {param::kSecDriveOn};
        default:          return {param::kSecModOn};
    }
}

bool BuzzRigProcessor::isSectionOn(Area area) const noexcept {
    return getBool(sectionIds(area).own);
}

void BuzzRigProcessor::setSectionOn(Area area, bool on) {
    auto* prm = apvts_.getParameter(sectionIds(area).own);
    if ((prm->getValue() >= 0.5f) == on) return;
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(on ? 1.0f : 0.0f);
    prm->endChangeGesture();
}

void BuzzRigProcessor::updateReportedLatency() {
    std::lock_guard<std::mutex> lock(latencyMutex_);
    updateReportedLatencyLocked();
}

void BuzzRigProcessor::updateReportedLatencyLocked() {
    // 09-pdc: once audio has run since prepare/release, both internal alignment and host PDC follow the quality
    // actually heard (transposeHeard_), without a wall-clock timeout that could diverge during pause or offline render.
    const int heard = transposeHeard_.load(std::memory_order_acquire);
    const int transposeLat = (heard >= 0 ? heard != 0 : getBool(param::kPitchHq))
        ? transposeHqEngine_.getLatencySamples()
        : transposeEngine_.getLatencySamples();
    int nonTranspose = 0;
    // 01a: WOW sits in series after Transpose; while it is in the path (stage enabled) its dry/wet output is
    // delayed by the WOW engine latency, so that delay belongs to the reported PDC. Like pitchHq this is
    // published from the message thread (timer / state restore / prepare), never from the audio callback.
    if (isSectionOn(Area::Pitch) && getBool(param::kWowOn))
        nonTranspose += wowEngine_.getLatencySamples();
    // 01b: OCT is a parallel block (dry + -12/-24 voices), all branches aligned to the Splice latency
    // (octDryDelay_ == oct1Engine_ latency), so it adds that delay once, and only while it is in the path.
    if (isSectionOn(Area::Pitch) && getBool(param::kOctOn))
        nonTranspose += oct1Engine_.getLatencySamples();
    nonTranspose += kDriveLatency; // 07-drive-chain: whatever is on there
    // 01c-nam: a NAM model trained at another rate than the host runs behind a host->model->host converter that
    // delays the signal in series; counted while the amp section runs that model (same condition as the engine).
    if (getBool(param::kAmpSecOn)) {
        const int useNamOvr = ampUseNamOverride_.load(std::memory_order_acquire);
        const bool useNam = (useNamOvr >= 0) ? (useNamOvr != 0) : getBool(param::kAmpUseNam);
        if (useNam) {
            const int ampCh = std::clamp(static_cast<int>(std::lround(getRaw(param::kAmpChannel))), 0, 3);
            const auto info = ampEngine_.getSlotInfo(ampCh);
            if (info.hasModel)
                nonTranspose += info.resamplerLatencySamples;
        }
    }
    // 05-pedal-nam, 05-nam-pedal-chain: the converters of the pedal models are in series. The sum is rounded, not each of them.
    if (isSectionOn(Area::Drive)) {
        double pedals = 0.0;
        for (int k = 0; k < NamAmpEngine::kNumPedals; ++k)
            if (isPedalNamOn(static_cast<size_t>(k)))
                if (const auto info = ampEngine_.getPedalInfo(k); info.hasModel)
                    pedals += info.resamplerLatency;
        nonTranspose += static_cast<int>(std::lround(pedals));
    }
    chainWithoutTranspose_.store(nonTranspose, std::memory_order_release);
    int want = transposeLat + nonTranspose;
    chainLatency_.store(want, std::memory_order_release);
    if (!getBool(param::kMvBypass)) // 20-multi-int: the same at PRE and at POST
        want += multivoicer_.latencySamples();
    // 16-race-fix: a project restored while the host prepares the plugin runs this on two threads. If they cross, the
    // number the host has differs from the one remembered here; the next call (30 Hz housekeeping) puts it right.
    if (lastReportedLatency_.exchange(want) != want || getLatencySamples() != want)
        setLatencySamples(want);
}

void BuzzRigProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    std::lock_guard<std::mutex> lock(latencyMutex_);
    live_.invalidate();
    sampleRate_ = std::max(8000.0, sampleRate);
    maxBlockSize_ = std::max(64, samplesPerBlock);

    gate_.prepare(sampleRate_);
    keyGate_.prepare(sampleRate_);
    keyScratch_.setSize(2, maxBlockSize_, false, true, true);
    {
        // Detector-gain history, read back at the PDC delay: >= 0.5 s and >= 4 blocks, power of two.
        std::size_t n = 1;
        const auto want = std::max<std::size_t>(static_cast<std::size_t>(sampleRate_ * 0.5), 4u * static_cast<std::size_t>(maxBlockSize_));
        while (n < want) n <<= 1;
        keyGainHist_.assign(n, 1.0f);
        keyHistMask_ = n - 1;
        keyHistWrite_ = keyBlockStart_ = 0;
        keyGateWasOn_ = false;
        keyConnected_ = false;
    }
    transposeEngine_.prepare(sampleRate_, 2);
    transposeHqEngine_.prepare(sampleRate_, 2, polypitch::QualityMode::Ultra);
    chugShaper_.prepare(sampleRate_);
    chugAdvanced_.prepare(sampleRate_, ChugShaper::Topology::Advanced);
    chugAdvScratch_.setSize(2, maxBlockSize_, false, true, true);
    chugLength_ = static_cast<int>(std::lround(0.010 * sampleRate_));
    inputComp_.prepare(sampleRate_);
    compRunSamples_ = 0;
    uiCompGrDb_.store(0.0f, std::memory_order_relaxed);
    uiCompOver_.store(false, std::memory_order_relaxed);
    wowEngine_.prepare(sampleRate_, 2);
    oct1Engine_.prepare(sampleRate_, 2);
    oct2Engine_.prepare(sampleRate_, 2);

    grindPedal_.prepare(sampleRate_, kDriveDelay[0]);
    fuzzPedal_.prepare(sampleRate_);
    uiFuzzPeak_.store(0.0f, std::memory_order_relaxed);
    hm2Pedal_.prepare(sampleRate_);
    static_assert(std::accumulate(kDriveDelay.begin(), kDriveDelay.end(), 0) == kDriveLatency);
    for (size_t k = 1; k < driveDry_.size(); ++k) driveDry_[k].prepare(kDriveDelay[k], maxBlockSize_);
    driveBypass_.prepare(kDriveLatency, maxBlockSize_);
    driveScratch_.setSize(2, maxBlockSize_, false, true, true);
    driveBypassScratch_.setSize(2, maxBlockSize_, false, true, true);
    resetDrive();
    sectionDry_.setSize(2, maxBlockSize_, false, true, true);
    odPedal_.prepare(sampleRate_);
    drtPedal_.prepare(sampleRate_);
    phsrPedal_.prepare(sampleRate_);
    flanger_.prepare(sampleRate_);
    chrPedal_.prepare(sampleRate_);
    preEqRunSamples_ = 0;
    ampEngine_.prepare(sampleRate_, maxBlockSize_);
    eqPreCab_.prepare(sampleRate_);
    eqEnd_.prepare(sampleRate_);
    glitch_.prepare(sampleRate_);
    glitchRunSamples_ = 0;
    chordHold_.prepare(sampleRate_);
    cloud_.prepare(sampleRate_);
    crush_.prepare(sampleRate_);
    radio_.prepare(sampleRate_);
    radioRunSamples_ = 0;
    eqFadeLength_ = std::max(1, static_cast<int>(std::lround(0.010 * sampleRate_)));
    cabEngine_.prepare(sampleRate_, maxBlockSize_);
    cabTap_.prepare(sampleRate_);
    ++missingRevision_; // it takes an IR of C..F that has come back
    multivoicer_.prepare(sampleRate_, maxBlockSize_);
    sub_.prepare(sampleRate_, maxBlockSize_);
    air_.prepare(sampleRate_, maxBlockSize_);
    subGate_.assign(static_cast<std::size_t>(std::max(sub_.maxCaptureSamples(), air_.maxCaptureSamples())), 1.0f);
    doubler_.prepare(sampleRate_);
    doublerEnd_.prepare(sampleRate_);
    tremolo_.prepare(sampleRate_);
    tranceGate_.prepare(sampleRate_);
    gateTransport_.prepare(sampleRate_);
    tremTransport_.prepare(sampleRate_);
    glitchTransport_.prepare(sampleRate_);
    delayPedal_.prepare(sampleRate_);
    boost_.prepare(sampleRate_, maxBlockSize_);
    reverseDelay_.prepare(sampleRate_);
    reverbPedal_.prepare(sampleRate_, maxBlockSize_);
    shimmerPedal_.prepare(sampleRate_, maxBlockSize_);
    outputLimiter_.prepare(sampleRate_);
    tuner_.prepare(sampleRate_);
    calibrator_.prepare(sampleRate_); // a running LEARN restarts only if the rate changed
    learnScratch_.assign(static_cast<size_t>(maxBlockSize_), 0.0f);

    transposeXfadeScratch_.setSize(2, maxBlockSize_, false, true, true);
    octDryScratch_.setSize(2, maxBlockSize_, false, true, true);
    oct1Scratch_.setSize(2, maxBlockSize_, false, true, true);
    oct2Scratch_.setSize(2, maxBlockSize_, false, true, true);

    // Pitch stages: live mode uses low-latency SplicePitchEngine (~1.2 ms: 58 smp @48k, 53 @44.1k, 115 @96k).
    // Transpose is always in the path (0 st = latency-matched dry), so the host-reported latency stays constant.
    // Optional pitchHq=true routes Transpose through PolyPitchEngine (Ultra) with mild formant preservation (0.35);
    // host-reported latency remains SplicePitchEngine's live latency.
    const int pitchLatency = transposeEngine_.getLatencySamples();
    const int spliceWarmup = static_cast<int>(std::lround(0.008 * sampleRate_)); // ~8 ms warmup for SplicePitchEngine
    const int hqWarmup = static_cast<int>(std::lround(0.09 * sampleRate_));      // STFT history fill for Ultra
    pitchFadeSamples_ = static_cast<int>(std::lround(0.010 * sampleRate_));
    abFadeSamples_ = pitchFadeSamples_;
    using SpliceOff = PitchStage<polypitch::SplicePitchEngine>::OffOutput;
    using PolyOff = PitchStage<polypitch::PolyPitchEngine>::OffOutput;
    transposeStage_.prepare(pitchLatency, maxBlockSize_, spliceWarmup, pitchFadeSamples_, SpliceOff::DelayedDry);
    transposeStage_.setEnabledImmediately(true);
    transposeHqStage_.prepare(transposeHqEngine_.getLatencySamples(), maxBlockSize_, hqWarmup, pitchFadeSamples_, PolyOff::DelayedDry);
    transposeHqStage_.setEnabledImmediately(true);
    transposeHqStage_.keepEngineWarm(true); // 09-switch: 0 -> -5 st in HQ without 90 ms of unshifted signal
    synth_.prepare(sampleRate_, maxBlockSize_, std::max(pitchLatency, transposeHqEngine_.getLatencySamples()));
    wowStage_.prepare(wowEngine_.getLatencySamples(), maxBlockSize_, spliceWarmup, pitchFadeSamples_, SpliceOff::DelayedDry);
    oct1Stage_.prepare(oct1Engine_.getLatencySamples(), maxBlockSize_, spliceWarmup, pitchFadeSamples_, SpliceOff::Silence);
    oct1Stage_.setEnabledImmediately(true);
    oct2Stage_.prepare(oct2Engine_.getLatencySamples(), maxBlockSize_, spliceWarmup, pitchFadeSamples_, SpliceOff::Silence);
    oct2Stage_.setEnabledImmediately(true);
    octDryDelay_.prepare(oct1Engine_.getLatencySamples(), maxBlockSize_);
    octEnableGain_ = 0.0f;
    transposeHeard_.store(-1, std::memory_order_release); // the first block snaps the quality
    rampSnap_ = true;
    resetAbFade();
    pendingPostFxReset_.store(false, std::memory_order_relaxed);
    lastReportedLatency_ = -1;
    updateReportedLatencyLocked();
}

void BuzzRigProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    live_.invalidate();
    juce::AudioProcessor::processBlockBypassed(buffer, midiMessages);
}

void BuzzRigProcessor::reset() {
    live_.invalidate();
    cabEngine_.forget(); // the host may call this on any thread: the audio thread clears the cabinet itself
    resetChug_.store(true, std::memory_order_release);
    uiChugActivity_.store(0.0f, std::memory_order_relaxed);
    uiChugMeter_.store(0u, std::memory_order_relaxed);
}

void BuzzRigProcessor::releaseResources() {
    std::lock_guard<std::mutex> lock(latencyMutex_);
    live_.invalidate();
    synth_.reset();
    gate_.reset();
    keyGate_.reset();
    std::fill(keyGainHist_.begin(), keyGainHist_.end(), 1.0f);
    keyHistWrite_ = keyBlockStart_ = 0;
    keyGateWasOn_ = false;
    transposeEngine_.reset();
    transposeHqEngine_.reset();
    chugShaper_.reset();
    chugAdvanced_.reset();
    uiChugActivity_.store(0.0f, std::memory_order_relaxed);
    uiChugMeter_.store(0u, std::memory_order_relaxed);
    inputComp_.reset();
    compRunSamples_ = 0;
    uiCompGrDb_.store(0.0f, std::memory_order_relaxed);
    uiCompOver_.store(false, std::memory_order_relaxed);
    wowEngine_.reset();
    oct1Engine_.reset();
    oct2Engine_.reset();
    resetDrive();
    phsrPedal_.reset();
    flanger_.reset();
    chrPedal_.reset();
    preEqRunSamples_ = 0;
    ampEngine_.reset();
    eqPreCab_.reset();
    eqEnd_.reset();
    glitch_.reset();
    glitchRunSamples_ = 0;
    chordHold_.reset();
    cloud_.reset();
    crush_.reset();
    radio_.reset();
    radioRunSamples_ = 0;
    cabEngine_.reset();
    multivoicer_.reset();
    sub_.reset();
    air_.reset();
    doubler_.reset();
    doublerEnd_.reset();
    tremolo_.reset();
    tranceGate_.reset();
    gateTransport_.reset();
    tremTransport_.reset();
    glitchTransport_.reset();
    delayPedal_.reset();
    boost_.reset();
    reverseDelay_.reset();
    reverbPedal_.reset();
    shimmerPedal_.reset();
    outputLimiter_.reset();
    tuner_.reset();
    transposeStage_.reset();
    transposeStage_.setEnabledImmediately(true);
    transposeHqStage_.reset();
    transposeHqStage_.setEnabledImmediately(true);
    wowStage_.reset();
    oct1Stage_.reset();
    oct1Stage_.setEnabledImmediately(true);
    oct2Stage_.reset();
    oct2Stage_.setEnabledImmediately(true);
    octDryDelay_.reset();
    octEnableGain_ = 0.0f;
    transposeHeard_.store(-1, std::memory_order_release);
    rampSnap_ = true;
    resetAbFade();
    pendingPostFxReset_.store(false, std::memory_order_relaxed);
}

bool BuzzRigProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& outSet = layouts.getMainOutputChannelSet();
    const auto& inSet = layouts.getMainInputChannelSet();
    if (outSet != juce::AudioChannelSet::mono() && outSet != juce::AudioChannelSet::stereo())
        return false;
    if (inSet != juce::AudioChannelSet::mono() && inSet != juce::AudioChannelSet::stereo())
        return false;
    if (inSet == juce::AudioChannelSet::stereo() && outSet == juce::AudioChannelSet::mono())
        return false;
    // Optional Key bus: disabled, mono or stereo (Main and Key are independent).
    if (layouts.inputBuses.size() > 1) {
        const auto& keySet = layouts.getChannelSet(true, 1);
        if (!keySet.isDisabled() && keySet != juce::AudioChannelSet::mono() && keySet != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

// ============================================================================
// Real-Time Audio Processing Chain (BuzzRig Signal Path)
// ============================================================================

// Copies the Key bus out of the host buffer before anything else touches it: with an enabled Key bus the host
// buffer carries its channels after the Main inputs, and with a mono Main they share index 1 with the Main output.
void BuzzRigProcessor::captureKeyBus(juce::AudioBuffer<float>& host, int numSamples) {
    keyConnected_ = false;
    auto* keyBus = getBus(true, 1);
    if (keyBus == nullptr || !keyBus->isEnabled() || numSamples > keyScratch_.getNumSamples()) {
        uiKeyBusConnected_.store(false, std::memory_order_relaxed);
        return;
    }
    const int keyCh = keyBus->getNumberOfChannels();
    if (keyCh <= 0) {
        uiKeyBusConnected_.store(false, std::memory_order_relaxed);
        return;
    }
    const auto keyView = getBusBuffer(host, true, 1);
    if (keyView.getNumChannels() < keyCh || keyView.getNumSamples() < numSamples) {
        uiKeyBusConnected_.store(false, std::memory_order_relaxed);
        return;
    }
    for (int c = 0; c < 2; ++c)
        keyScratch_.copyFrom(c, 0, keyView, std::min(c, keyCh - 1), 0, numSamples); // mono Key -> both
    keyConnected_ = true;

    // UI telemetry (08-gate-ui): connected flag and peak accumulated until the editor takes it.
    float peak = 0.0f;
    for (int c = 0; c < 2; ++c)
        peak = std::max(peak, keyScratch_.getMagnitude(c, 0, numSamples));
    uiKeyBusConnected_.store(true, std::memory_order_relaxed);
    if (peak > uiKeyPeak_.load(std::memory_order_relaxed))
        uiKeyPeak_.store(peak, std::memory_order_relaxed);
}

// Detector stage of the Studio Gate: DI tap or Key bus -> per-sample gain history (applied after the Amp).
void BuzzRigProcessor::runKeyGateDetector(const juce::AudioBuffer<float>& di, int numSamples) {
    KeyGate::Parameters kp;
    kp.thresholdDb = getRaw(param::kKgThresh);
    kp.releaseMs   = getRaw(param::kKgRelease);
    kp.holdMs      = getRaw(param::kKgHold);
    kp.rangeDb     = getRaw(param::kKgRange);
    kp.hpfHz       = getRaw(param::kKgHpf);
    kp.bypass      = getBool(param::kKgBypass);
    kp.expander    = std::lround(getRaw(param::kKgMode)) == 1;
    keyGate_.setParameters(kp);

    const bool useKey = keyConnected_ && std::lround(getRaw(param::kKgDetector)) == 1;
    uiKeyExternal_.store(useKey, std::memory_order_relaxed);
    const float* l = useKey ? keyScratch_.getReadPointer(0) : di.getReadPointer(0);
    const float* r = useKey ? keyScratch_.getReadPointer(1) : (di.getNumChannels() > 1 ? di.getReadPointer(1) : l);

    keyBlockStart_ = keyHistWrite_;
    float g = 1.0f;
    for (int i = 0; i < numSamples; ++i) {
        g = keyGate_.detect(l[i], r[i]);
        keyGainHist_[(keyHistWrite_ + static_cast<std::size_t>(i)) & keyHistMask_] = g;
    }
    keyHistWrite_ += static_cast<std::size_t>(numSamples);
    uiGateOpen_.store(g, std::memory_order_relaxed);
}

// Applies the detector gain at the post-Amp point. The signal there is the DI delayed by the reported PDC
// (Transpose/WOW/OCT/NAM resampler; Chug is zero-latency) without a Multivoicer behind this point, and so is the gain read from the history.
void BuzzRigProcessor::applyKeyGateGain(juce::AudioBuffer<float>& main, int channels, int numSamples, int latency) {
    const std::size_t size = keyHistMask_ + 1;
    const int maxLat = static_cast<int>(size) - numSamples - 1;
    const auto lat = static_cast<std::size_t>(std::clamp(latency, 0, std::max(0, maxLat)));
    for (int c = 0; c < channels; ++c) {
        float* ptr = main.getWritePointer(c);
        for (int i = 0; i < numSamples; ++i)
            ptr[i] *= keyGainHist_[(keyBlockStart_ + static_cast<std::size_t>(i) + size - lat) & keyHistMask_];
    }
}

// 10-comp-connect. Off: the core is bypassed, fades out over its 15 ms and is then not run at all. The next switch-on
// starts from a cleared core (no old envelope or Opt memory) and fades in; on the first block after prepare there
// is no fade, the compressor is simply on.
void BuzzRigProcessor::processInputComp(juce::AudioBuffer<float>& buffer, int channels, int numSamples, bool on) noexcept {
    if (!on && compRunSamples_ <= 0) {
        uiCompGrDb_.store(0.0f, std::memory_order_relaxed);
        return;
    }
    InputComp::Parameters cp;
    cp.mode = std::lround(getRaw(param::kCompMode)) == 1 ? InputComp::Mode::Opt : InputComp::Mode::VCA;
    cp.thresholdDb = getRaw(param::kCompThresh);
    cp.ratio = getRaw(param::kCompRatio);
    cp.attackMs = getRaw(param::kCompAttack);
    cp.releaseMs = getRaw(param::kCompRelease);
    cp.mixPercent = getRaw(param::kCompMix);
    cp.makeupDb = getRaw(param::kCompMakeup);
    if (compRunSamples_ <= 0) {
        cp.bypass = !rampSnap_;
        inputComp_.setParameters(cp);
        inputComp_.reset();
    }
    cp.bypass = !on;
    inputComp_.setParameters(cp);
    compRunSamples_ = on ? static_cast<int>(0.02 * sampleRate_) // longer than the fade of the core
                         : compRunSamples_ - numSamples;

    if (on)
        for (int c = 0; c < channels; ++c)
            if (buffer.getMagnitude(c, 0, numSamples) > 1.0f)
                uiCompOver_.store(true, std::memory_order_relaxed);

    // Short chunks only to catch the largest reduction for the meter; the core is sample by sample.
    float reduction = 0.0f;
    for (int pos = 0; pos < numSamples; pos += 32) {
        float* io[2] = {buffer.getWritePointer(0) + pos, buffer.getWritePointer(std::min(1, channels - 1)) + pos};
        inputComp_.process(io, channels, std::min(32, numSamples - pos));
        reduction = std::max(reduction, inputComp_.currentReductionDb());
    }
    uiCompGrDb_.store(on ? reduction : 0.0f, std::memory_order_relaxed);
}

DualCabIR::SlotParams BuzzRigProcessor::readCabParams() const noexcept {
    DualCabIR::SlotParams slots;
    auto value = [this](const std::atomic<float>* raw) { return midiLearn_.value(raw, raw->load(std::memory_order_relaxed)); };
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto& raw = cabRaw_[i];
        const int onOvr = cabOnOverride_[i].load(std::memory_order_acquire);
        auto& p = slots[i];
        p.enabled     = onOvr >= 0 ? onOvr != 0 : value(raw.on) >= 0.5f;
        p.levelDb     = value(raw.level);
        p.pan         = value(raw.pan);
        p.delayMs     = value(raw.delay);
        p.phaseInvert = value(raw.phase) >= 0.5f;
        p.hpfHz       = value(raw.hpf);
        p.lpfHz       = value(raw.lpf);
        p.mute        = value(raw.mute) >= 0.5f;
        p.solo        = value(raw.solo) >= 0.5f;
        if (raw.micPos != nullptr) {
            p.micPos  = value(raw.micPos);
            p.micDist = value(raw.micDist);
        }
    }
    return slots;
}

MultivoicerStage::Params BuzzRigProcessor::readMultivoicerParameters() const noexcept {
    auto p = MultivoicerStage::snapshot([this](const char* id) { return getRaw(id); });
    for (size_t k = 0; k < p.voice.size(); ++k) {
        const auto value = [&](card::VoiceField field) { // resolved once: no lookup by name here
            const auto* raw = mvVoiceRaw_[k][field];
            return midiLearn_.value(raw, raw->load(std::memory_order_relaxed));
        };
        p.voice[k] = MultivoicerStage::voiceFromRaw(value(card::kVoiceOn), value(card::kVoiceDegree), value(card::kVoiceSemitones),
                                                    value(card::kVoiceLevel), value(card::kVoicePan), value(card::kVoiceDetune), value(card::kVoiceDelay));
    }
    return p;
}

// 17-glitch-int. Read as in the satellite: the two then sound the same bit for bit.
GlitchCore::Params BuzzRigProcessor::readGlitchParameters() const noexcept {
    auto whole = [this](const char* id) { return static_cast<int>(std::lround(getRaw(id))); };
    GlitchCore::Params gp;
    gp.mode = whole(param::kGlitchMode);
    gp.rate = whole(param::kGlitchRate);
    gp.grainMs = getRaw(param::kGlitchGrain);
    gp.pitchDrop = getRaw(param::kGlitchPitch);
    gp.chaos = getRaw(param::kGlitchChaos);
    gp.filter = getRaw(param::kGlitchFilter);
    gp.mix = getRaw(param::kGlitchMix);
    gp.syncDaw = getBool(param::kGlitchSync);
    gp.bypass = getBool(param::kGlitchBypass);
    gp.freeBpm = getRaw(param::kGlitchBpm);
    gp.smoothMs = getRaw(param::kGlitchSmooth);
    gp.seed = static_cast<std::uint32_t>(whole(param::kGlitchSeed));
    return gp;
}

// As Radio: bypassed, it fades out and is then not run at all. The next switch-on knows nothing of what was played before and
// joins the grid of the host at its next step. The tempo history goes on meanwhile.
void BuzzRigProcessor::processGlitch(juce::AudioBuffer<float>& buffer, int channels, int numSamples,
                                     const HostTransport& transport, int latency) noexcept {
    const bool on = !getBool(param::kGlitchBypass);
    if (!on && glitchRunSamples_ <= 0) {
        glitchTransport_.forEachPart(transport, latency, numSamples, [](const HostTransport&, int, int) {});
        return;
    }
    if (glitchRunSamples_ <= 0)
        glitch_.reset(!rampSnap_);
    glitchRunSamples_ = on ? static_cast<int>(0.05 * sampleRate_) // longer than the fade of the core (37 ms to 1e-4)
                           : glitchRunSamples_ - numSamples;
    const auto gp = readGlitchParameters();
    float* l = buffer.getWritePointer(0);
    float* r = channels > 1 ? buffer.getWritePointer(1) : nullptr;
    const bool watched = live_.begin(LiveScreen::Device::glitch, l, r, numSamples, sampleRate_,
                                     lastBlockMs_.load(std::memory_order_relaxed), liveBehind_,
                                     on ? LiveScreen::kEffectOn : 0u);
    glitchTransport_.forEachPart(transport, latency, numSamples, [&](const HostTransport& t, int pos, int n) {
        float* const pl = l + pos;
        float* const pr = r != nullptr ? r + pos : nullptr;
        const GlitchCore::Transport gt{t.playing, t.hasPpq, t.ppq, t.hasBpm, t.bpm, t.looping, t.loopStart, t.loopEnd};
        if (watched)
            glitch_.process(pl, pr, n, gp, gt, live_.probe(pos));
        else
            glitch_.process(pl, pr, n, gp, gt);
    });
    if (watched)
        live_.end(l, r);
}

GrainCloudStage::Params BuzzRigProcessor::readCloudParameters() const noexcept {
    return GrainCloudStage::read([this](const char* id) { return getRaw(id); });
}

// 15-radio-int. Float parameters have a step of 1, but their skewed mapping leaves the raw value a few ULP off the whole number
// (420 -> 419.99997). Rounded as in the satellite: the two then sound the same bit for bit.
RadioLoFi::Parameters BuzzRigProcessor::readRadioParameters() const noexcept {
    auto choice = [this](const char* id) { return std::clamp(static_cast<int>(std::lround(getRaw(id))), 0, 2); };
    RadioLoFi::Parameters rp;
    rp.lowCutHz = std::round(getRaw(param::kRadioLowCut));
    rp.highCutHz = std::round(getRaw(param::kRadioHighCut));
    rp.drivePercent = std::round(getRaw(param::kRadioDrive));
    rp.mode = static_cast<RadioLoFi::Mode>(choice(param::kRadioMode));
    rp.mono = getBool(param::kRadioMono);
    rp.noise = static_cast<RadioLoFi::Noise>(choice(param::kRadioNoise));
    rp.mixPercent = std::round(getRaw(param::kRadioMix));
    rp.bypass = getBool(param::kRadioBypass);
    return rp;
}

// 25-freeze.
SpectralFreezeStage::Params BuzzRigProcessor::readChordHoldParameters() const noexcept {
    auto hp = SpectralFreezeStage::read([this](const char* id) {
        using namespace std::string_view_literals;
        return getRaw(id == "on"sv ? param::kSfreezeOn : id == "hold"sv ? param::kSfreezeHold : id == "level"sv ? param::kSfreezeLevel
                      : id == "attack"sv ? param::kSfreezeAttack : param::kSfreezeRelease);
    });
    hp.on = hp.on && getBool(param::kPostFxSecOn);
    return hp;
}

// As the compressor: bypassed, it fades out over the 15 ms of the core and is then not run at all. The next switch-on starts from
// cleared filters settled on the current settings and fades in; the first block after prepare plays at once.
void BuzzRigProcessor::processRadio(juce::AudioBuffer<float>& buffer, int channels, int numSamples) noexcept {
    const bool on = !getBool(param::kRadioBypass);
    if (!on && radioRunSamples_ <= 0)
        return;
    auto rp = readRadioParameters();
    if (radioRunSamples_ <= 0) {
        rp.bypass = !rampSnap_;
        radio_.setParameters(rp);
        radio_.reset();
    }
    rp.bypass = !on;
    radio_.setParameters(rp);
    radioRunSamples_ = on ? static_cast<int>(0.02 * sampleRate_) // longer than the fade of the core
                          : radioRunSamples_ - numSamples;
    float* const l = buffer.getWritePointer(0);
    float* const r = channels > 1 ? buffer.getWritePointer(1) : nullptr;
    const bool watched = live_.begin(LiveScreen::Device::radio, l, r, numSamples, sampleRate_,
                                     lastBlockMs_.load(std::memory_order_relaxed), liveBehind_,
                                     on ? LiveScreen::kEffectOn : 0u);
    radio_.process(l, r, numSamples);
    if (watched)
        live_.end(l, r);
}

// 12-eq-position. Read once per block for both places.
BuzzRigProcessor::EqSettings BuzzRigProcessor::readEqSettings() const noexcept {
    EqSettings s;
    s.on = getBool(param::kEqSecOn);
    s.mode = std::clamp(static_cast<int>(std::lround(getRaw(param::kEqMode))), 0, 3);
    auto index = [this](const char* id, int last) { return std::clamp(static_cast<int>(std::lround(getRaw(id))), 0, last); };
    if (!s.on)
        return s;
    if (s.mode == 0) {
        for (int i = 0; i < 9; ++i)
            s.gains[static_cast<size_t>(i)] = getRaw(param::kEqBand[i]);
        s.hpfHz = getRaw(param::kEqHpf);
        s.lpfHz = getRaw(param::kEqLpf);
    } else if (s.mode == 1) {
        auto& ap = s.api;
        ap.freqIdx = {index(param::kApiLfFreq, 6), index(param::kApiLmfFreq, 6), index(param::kApiHmfFreq, 6), index(param::kApiHfFreq, 6)};
        ap.gainDb = {getRaw(param::kApiLfGain), getRaw(param::kApiLmfGain), getRaw(param::kApiHmfGain), getRaw(param::kApiHfGain)};
        ap.lfPeak     = getBool(param::kApiLfPeak);
        ap.hfPeak     = getBool(param::kApiHfPeak);
        ap.filterOn   = getBool(param::kApiFilter);
        ap.outputDb   = getRaw(param::kApiOut);
    } else if (s.mode == 2) {
        auto& sp = s.ssl;
        sp.isGSeries = static_cast<int>(std::lround(getRaw(param::kSslType))) != 0;
        sp.hpfHz     = getRaw(param::kSslHpf);
        sp.lpfHz     = getRaw(param::kSslLpf);
        sp.lfFreqHz  = getRaw(param::kSslLfFreq);
        sp.lfGainDb  = getRaw(param::kSslLfGain);
        sp.lfBell    = getBool(param::kSslLfBell);
        sp.lmfFreqHz = getRaw(param::kSslLmfFreq);
        sp.lmfGainDb = getRaw(param::kSslLmfGain);
        sp.lmfQ      = getRaw(param::kSslLmfQ);
        sp.lmfDiv3   = getBool(param::kSslLmfDiv3);
        sp.hmfFreqHz = getRaw(param::kSslHmfFreq);
        sp.hmfGainDb = getRaw(param::kSslHmfGain);
        sp.hmfQ      = getRaw(param::kSslHmfQ);
        sp.hmfMul3   = getBool(param::kSslHmfMul3);
        sp.hfFreqHz  = getRaw(param::kSslHfFreq);
        sp.hfGainDb  = getRaw(param::kSslHfGain);
        sp.hfBell    = getBool(param::kSslHfBell);
    } else {
        auto& np = s.neve;
        np.hpfIdx    = index(param::kNeveHpf, 4);
        np.lfIdx     = index(param::kNeveLfFreq, 3);
        np.lfGainDb  = getRaw(param::kNeveLfGain);
        np.midIdx    = index(param::kNeveMidFreq, 5);
        np.midGainDb = getRaw(param::kNeveMidGain);
        np.hfGainDb  = getRaw(param::kNeveHfGain);
        np.inputDb   = getRaw(param::kNeveInput);
        np.outputDb  = getRaw(param::kNeveOut);
    }
    return s;
}

void BuzzRigProcessor::EqSet::prepare(double sampleRate) {
    classic.prepare(sampleRate);
    api.prepare(sampleRate);
    ssl.prepare(sampleRate);
    neve.prepare(sampleRate);
}

void BuzzRigProcessor::EqSet::reset() {
    classic.reset();
    api.reset();
    ssl.reset();
    neve.reset();
}

void BuzzRigProcessor::EqSet::process(juce::AudioBuffer<float>& buffer, const EqSettings& s, bool run) {
    classic.process(buffer, run && s.mode == 0, s.gains, s.hpfHz, s.lpfHz, EqMode::Classic, false);
    api.process(buffer, run && s.mode == 1, s.api);
    ssl.process(buffer, run && s.mode == 2, s.ssl);
    neve.process(buffer, run && s.mode == 3, s.neve);
}

int BuzzRigProcessor::eqPositionAt(int samples) const noexcept {
    const int moved = std::max(0, samples - eqWarmupLeft_);
    return eqTarget_ > eqPos_ ? std::min(eqTarget_, eqPos_ + moved) : std::max(eqTarget_, eqPos_ - moved);
}

// Both places start from the same eqPos_; processBlock moves it on after the second one.
void BuzzRigProcessor::processEqAt(bool end, juce::AudioBuffer<float>& buffer, const EqSettings& s) noexcept {
    auto& eq = end ? eqEnd_ : eqPreCab_;
    if (eqPos_ == eqTarget_) {
        eq.process(buffer, s, s.on && (eqTarget_ > 0) == end);
        return;
    }
    const int channels = std::min(buffer.getNumChannels(), 2), total = buffer.getNumSamples();
    const float scale = 1.0f / static_cast<float>(eqFadeLength_);
    for (int start = 0; start < total;) {
        const int n = std::min(sectionDry_.getNumSamples(), total - start);
        juce::AudioBuffer<float> io(buffer.getArrayOfWritePointers(), channels, start, n);
        for (int c = 0; c < channels; ++c)
            sectionDry_.copyFrom(c, 0, io, c, 0, n);
        eq.process(io, s, true);
        for (int i = 0; i < n; ++i) {
            const int at = start + i;
            if (!end && at < eqWarmupLeft_) {
                if (at >= eqWarmupLeft_ - 2 * eqFadeLength_)
                    for (int c = 0; c < channels; ++c) {
                        const double x = sectionDry_.getSample(c, i), y = io.getSample(c, i);
                        eqDryEnergy_ += x * x;
                        eqWetEnergy_ += y * y;
                    }
                if (at == eqWarmupLeft_ - 1)
                    eqFadeGain_ = eqDryEnergy_ > 1.0e-9 && eqWetEnergy_ > 1.0e-9
                        ? static_cast<float>(std::clamp(std::sqrt(eqWetEnergy_ / eqDryEnergy_), 0.05, 20.0)) : 1.0f;
            }
            const int pos = eqPositionAt(at + 1);
            const int own = end ? pos : eqFadeLength_ - pos;
            if (own == eqFadeLength_)
                continue;
            float w = scale * static_cast<float>(own);
            if (own > 0 && std::abs(eqFadeGain_ - 1.0f) > 1.0e-3f)
                w = (std::pow(eqFadeGain_, w) - 1.0f) / (eqFadeGain_ - 1.0f);
            for (int c = 0; c < channels; ++c) {
                const float dry = sectionDry_.getSample(c, i);
                io.setSample(c, i, own > 0 ? dry + w * (io.getSample(c, i) - dry) : dry);
            }
        }
        start += n;
    }
}

// 10-eq-connect. As the compressor: off, it fades out over the 15 ms of the core and is then not run at all. The next
// switch-on starts from cleared filters settled on the current settings and fades in; on the first block after prepare, or
// after the hard bypass of the pair, nothing old is left either.
void BuzzRigProcessor::processPreEq(juce::AudioBuffer<float>& buffer, bool on) noexcept {
    if (!on && preEqRunSamples_ <= 0)
        return;
    PreEq::Parameters ep;
    for (int i = 0; i < PreEq::kBands; ++i) {
        const float gain = getRaw(param::kPreEqGain[i]);
        // The 0.1 dB grid of the parameter puts "0 dB" at about 5e-7; the core passes a band through at exactly 0.
        ep.band[i] = {getRaw(param::kPreEqFreq[i]), getRaw(param::kPreEqQ[i]), std::abs(gain) < 0.01f ? 0.0f : gain};
    }
    if (preEqRunSamples_ <= 0) {
        ep.bypass = !rampSnap_;
        preEq_.setParameters(ep);
        preEq_.prepare(sampleRate_); // settles the bands and clears the filters; no allocation
    }
    ep.bypass = !on;
    preEq_.setParameters(ep);
    const int numSamples = buffer.getNumSamples();
    preEqRunSamples_ = on ? static_cast<int>(0.02 * sampleRate_) // longer than the fade of the core
                          : preEqRunSamples_ - numSamples;
    preEq_.process(buffer.getArrayOfWritePointers(), std::min(buffer.getNumChannels(), 2), numSamples);
}

void BuzzRigProcessor::processTranceGate(juce::AudioBuffer<float>& buffer, int channels, int numSamples, bool on,
                                         const HostTransport& transport, int latencySamples) noexcept {
    TranceGate::Params p;
    p.on = on;
    p.steps = std::lround(getRaw(param::kTgSteps)) == 1 ? 32 : 16;
    p.rate = static_cast<int>(std::lround(getRaw(param::kTgRate)));
    p.attackMs = getRaw(param::kTgAttack);
    p.releaseMs = getRaw(param::kTgRelease);
    p.swing = getRaw(param::kTgSwing);
    p.mix = getRaw(param::kTgMix);
    p.trigger = static_cast<int>(std::lround(getRaw(param::kTgTrigger)));
    p.thresholdDb = getRaw(param::kTgThresh);
    for (size_t i = 0; i < tgStepRaw_.size(); ++i) // resolved once: no lookup by name here
        p.level[i] = midiLearn_.value(tgStepRaw_[i], tgStepRaw_[i]->load(std::memory_order_relaxed));

    float* l = buffer.getWritePointer(0);
    float* r = channels > 1 ? buffer.getWritePointer(1) : nullptr;
    // 16-creative-live: lastBlockMs_ is the time of this block, taken by processChug() before.
    const bool watched = live_.wants(LiveScreen::Device::tranceGate)
                         && live_.begin(LiveScreen::Device::tranceGate, l, r, numSamples, sampleRate_,
                                        lastBlockMs_.load(std::memory_order_relaxed), liveBehindGate_,
                                        (on ? LiveScreen::kEffectOn : 0u) | (isSectionOn(Area::PreFx) ? 0u : LiveScreen::kSectionOff));
    gateTransport_.forEachPart(transport, latencySamples, numSamples, [&](const HostTransport& t, int pos, int n) {
        float* const pl = l + pos;
        float* const pr = r != nullptr ? r + pos : nullptr;
        if (watched)
            tranceGate_.process(pl, pr, nullptr, n, p, t, live_.probe(pos));
        else
            tranceGate_.process(pl, pr, nullptr, n, p, t);
    });
    if (watched)
        live_.end(l, r);
}

// 16-tabs: CPU readout. Two monotonic clock reads and two relaxed atomics per block.
struct BuzzRigProcessor::ScopedCpuMeter {
    ScopedCpuMeter(BuzzRigProcessor& o, int n) noexcept : owner(o), samples(n), start(juce::Time::getHighResolutionTicks()) {}
    ~ScopedCpuMeter() {
        if (samples <= 0) return;
        const double block = static_cast<double>(samples) / owner.sampleRate_;
        const double used = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start);
        const float load = static_cast<float>(used / block);
        const float k = static_cast<float>(std::min(1.0, block / 0.3)); // ~300 ms average, any block size
        const float avg = owner.uiCpuLoad_.load(std::memory_order_relaxed);
        owner.uiCpuLoad_.store(avg + k * (load - avg), std::memory_order_relaxed);
        if (load > owner.uiCpuPeak_.load(std::memory_order_relaxed))
            owner.uiCpuPeak_.store(load, std::memory_order_relaxed);
    }
    BuzzRigProcessor& owner;
    const int samples;
    const juce::int64 start;
};

void BuzzRigProcessor::processBlock(juce::AudioBuffer<float>& hostBuffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    const ScopedCpuMeter cpuMeter(*this, hostBuffer.getNumSamples());

    // Main bus only (08-key-host): channels of an enabled Key bus are neither processed nor counted as Main.
    const int totalIn = getMainBusNumInputChannels();
    const int totalOut = getMainBusNumOutputChannels();
    const int numSamples = hostBuffer.getNumSamples();
    captureKeyBus(hostBuffer, numSamples);
    juce::AudioBuffer<float> buffer(hostBuffer.getArrayOfWritePointers(),
                                    std::min(hostBuffer.getNumChannels(), std::max(totalIn, totalOut)), numSamples);

    for (int ch = totalIn; ch < totalOut; ++ch)
        buffer.clear(ch, 0, numSamples);
    if (numSamples <= 0 || totalIn <= 0)
        return;

    // Optional MIDI CC #1 / CC #11 expression control for WOW pedal (RT-safe: no APVTS/host call on audio thread)
    // Read in place (24-midi-rt): MidiMessageMetadata::getMessage() allocates for anything above 8 bytes, i.e. SysEx.
    // Controllers only; one cut short or with a status bit in its data bytes is ignored.
    for (const auto metadata : midiMessages) {
        const auto* d = metadata.data;
        if (metadata.numBytes < 3 || (d[0] & 0xf0) != 0xb0 || ((d[1] | d[2]) & 0x80) != 0)
            continue;
        const int number = d[1], value = d[2];
        if (number == 1 || number == 11) {
            midiWow_.store(static_cast<float>(value) / 127.0f, std::memory_order_release);
        }
        midiLearn_.handleController(number, value); // MIDI Learn; CC1 / CC11 are protected there
    }

    beginAbBlock(); // 24-rig-ab
    const bool newProgram = beginProgramBlock();
    const bool stereoIn = getBool(param::kStereoIn) && (totalIn >= 2);
    if (!stereoIn && totalOut >= 2) {
        if (totalIn >= 2) {
            // Mono mode on a stereo bus: (L+R)/2 to both channels (as the reference:
            // L-only/R-only -> -6 dB on both outputs, L=R -> unity, L=-R -> silence).
            float* l = buffer.getWritePointer(0);
            float* r = buffer.getWritePointer(1);
            for (int i = 0; i < numSamples; ++i) {
                const float m = 0.5f * (l[i] + r[i]);
                l[i] = m;
                r[i] = m;
            }
        } else {
            // Mono input bus: the only input channel duplicated to both outputs at unity
            buffer.copyFrom(1, 0, buffer, 0, 0, numSamples);
        }
    }

    // 23-autogain: LEARN reads the DI before inputGain and writes nothing.
    if (learnActive_.load(std::memory_order_acquire))
        feedInputLearn(buffer, stereoIn, numSamples);

    // 1. Input Gain (Stage 9: linear ramp over the block instead of a per-block step -> no zipper noise)
    const float inGain = dbToGain(getRaw(param::kInputGain));
    if (rampSnap_)
        inGainSm_ = inGain;
    if (inGainSm_ == inGain)
        buffer.applyGain(inGain);
    else
        buffer.applyGainRamp(0, numSamples, inGainSm_, inGain);
    inGainSm_ = inGain;
    uiInDb_.store(computePeakDb(buffer), std::memory_order_relaxed);

    // Host transport, read once. An effect behind latent stages gets it delayed by what is in front of it
    // (23-trance-gate): the Trance Gate by Transpose, the Tremolo by everything, i.e. the PDC.
    const HostTransport transport = readHostTransport();
    const bool pitchHq = getBool(param::kPitchHq);
    if (rampSnap_) { // first block after prepare / release: nothing to hand over from
        transposeHandover_.snap(pitchHq);
        if (pitchHq)
            transposeHqStage_.startWithEngine();
    }
    const bool heardHq = transposeHandover_.heardHq(); // the timing of the signal; the parameter is ahead of it
    const int gateLatency = heardHq ? transposeHqEngine_.getLatencySamples() : transposeEngine_.getLatencySamples();
    // 09-pdc: derive the audio-thread chain latency directly from heardHq so it never diverges from transposeLatency
    // during pauses or offline renders before updateReportedLatency() runs.
    const int blockChainLatency = gateLatency + chainWithoutTranspose_.load(std::memory_order_acquire);
    chainLatency_.store(blockChainLatency, std::memory_order_relaxed);
    // 20-multi-int: on, it delays what follows its place; at POST it is behind everything that is aligned here.
    const auto mvParams = readMultivoicerParameters();
    const int mvAhead = !mvParams.bypass && mvParams.position == MultivoicerStage::Position::Pre ? multivoicer_.latencySamples() : 0;
    const int tremLatency = blockChainLatency + mvAhead; // after the Tremolo only a Multivoicer at POST is latent
    // 16-creative-live: what the screens wait for, the reported latency less what is in front of the device.
    const int liveTotal = blockChainLatency + (mvParams.bypass ? 0 : multivoicer_.latencySamples());
    liveBehindGate_ = liveTotal - gateLatency;
    liveBehind_ = liveTotal - tremLatency;

    // 2. Feed Live Chromatic Tuner directly from clean DI input
    tuner_.pushSamples(buffer.getReadPointer(0), numSamples);
    if (getBool(param::kTunerMute) || newProgram) {
        buffer.clear();
        uiOutDb_.store(-96.0f, std::memory_order_relaxed);
        uiCompGrDb_.store(0.0f, std::memory_order_relaxed);
        if (!std::exchange(wasSilenced_, true))
            forgetAudio();
        // These two forget by themselves, given time: the Amp off the audio thread, the Cab as with its section off.
        ampEngine_.skipped(numSamples);
        CabChannelParams off;
        off.enabled = false;
        cabEngine_.process(buffer, off, off, true);
        buffer.clear(); // the Cab was fading out
        auto noProcessing = [](const HostTransport&, int, int) {}; // the tempo history must not get holes
        gateTransport_.forEachPart(transport, gateLatency, numSamples, noProcessing);
        tremTransport_.forEachPart(transport, tremLatency, numSamples, noProcessing);
        glitchTransport_.forEachPart(transport, tremLatency, numSamples, noProcessing);
        applyAbGain(buffer, numSamples, true); // silence already; a switch of the sides must not wait for the end of the mute
        addProgramRelease(buffer, numSamples);
        return;
    }

    wasSilenced_ = false;

    const float transposeSt = std::round(getRaw(param::kTranspose));
    // 20-multi-int: notes from the DI, before the gates; MIDI notes beside BEND (CC1, CC11) and MIDI Learn, which have read the buffer above.
    multivoicer_.capture(buffer.getReadPointer(0), buffer.getReadPointer(buffer.getNumChannels() - 1), numSamples, midiMessages,
                         mvParams, juce::roundToInt(transposeSt), transport.playing);

    // 19-synth-int: analysis before either gate. Only the voice follows the Transpose latency.
    if (resetSynth_.exchange(false, std::memory_order_acquire)) synth_.reset();
    auto synthParams = readSynthParameters();
    if (!synthParams.bypass) synthParams.transposeRatio = std::exp2(transposeSt / 12.0f);
    synth_.capture(buffer, midiMessages, synthParams, {transport.hasPpq, transport.playing, transport.bpm, transport.ppq});

    // 21-sub-block. At 0 %, with PITCH off and after the 15 ms fade nothing below runs.
    const float subLevel = getRaw(param::kSubLevel);
    const bool subOn = subLevel > 0.0f && isSectionOn(Area::Pitch);
    sub_.setParameters({subOn, subLevel});
    if (rampSnap_ && subOn)
        sub_.reset(); // first block after prepare: on at once, as the other effects
    const bool subRuns = subOn || sub_.isRunning();
    // 25-air: beside SUB. It asks for the gate gains by itself, SUB may be off.
    const bool airRuns = air_.begin(getRaw(param::kAirMix), isSectionOn(Area::Pitch), rampSnap_);
    float* subGate = (subRuns || airRuns) && static_cast<std::size_t>(numSamples) <= subGate_.size() ? subGate_.data() : nullptr;

    // 3. Noise gate. Studio Gate (kgOn) replaces the Legacy gate: its detector listens to this DI tap or to the
    //    External Key, and its gain is applied after the Amp (step 7) so that it follows the PDC delay.
    keyGateActive_ = getBool(param::kKgOn) && keyGainHist_.size() >= 2u * static_cast<std::size_t>(numSamples);
    if (keyGateActive_) {
        if (!keyGateWasOn_) {
            keyGate_.reset();
            std::fill(keyGainHist_.begin(), keyGainHist_.end(), 1.0f);
        }
        runKeyGateDetector(buffer, numSamples);
        for (int i = 0; subGate != nullptr && i < numSamples; ++i)
            subGate[i] = keyGainHist_[(keyBlockStart_ + static_cast<std::size_t>(i)) & keyHistMask_];
    } else {
        if (keyGateWasOn_) {
            gate_.reset();
            uiKeyExternal_.store(false, std::memory_order_relaxed);
        }
        gate_.process(buffer, getRaw(param::kGateThresh), subGate);
        uiGateOpen_.store(gate_.getGateOpenAmount(), std::memory_order_relaxed);
    }
    keyGateWasOn_ = keyGateActive_;

    // 4. Global Transpose: live mode uses low-latency SplicePitchEngine (0 st = latency-matched dry).
    //    When pitchHq is true, routes through PolyPitchEngine (Ultra) with mild formant preservation (0.35).
    //    Live <-> HQ: the incoming one is prepared first, then crossfaded over pitchFadeSamples_ (10 ms), see QualityHandover.
    const int procCh = std::min(buffer.getNumChannels(), 2);
    {
        auto configureLive = [&] {
            transposeEngine_.setSemitones(transposeSt);
            transposeEngine_.setMix(1.0f);
        };
        auto configureHq = [&] {
            polypitch::EngineParams tp;
            tp.semitones = transposeSt;
            tp.mix = 1.0f;
            tp.formantPreserve = kFormantPreserveHq;
            tp.transientPreserve = 0.88f;
            tp.chugMode = false; // Handled by dedicated zero-latency ChugShaper right after Transpose
            tp.stereoLink = true;
            tp.mode = polypitch::QualityMode::Ultra;
            transposeHqEngine_.setParams(tp);
        };

        const bool transposeActive = std::abs(transposeSt) > 0.05f;
        transposeHandover_.begin(transposeStage_, transposeHqStage_, pitchHq);
        if (!transposeHandover_.hqRuns()) {
            // Steady live
            float* io[2] = {buffer.getWritePointer(0), buffer.getWritePointer(std::min(1, procCh - 1))};
            configureLive();
            transposeStage_.process(transposeEngine_, io, procCh, numSamples, true, transposeActive);
        } else if (!transposeHandover_.liveRuns()) {
            // Steady HQ
            float* io[2] = {buffer.getWritePointer(0), buffer.getWritePointer(std::min(1, procCh - 1))};
            configureHq();
            transposeHqStage_.process(transposeHqEngine_, io, procCh, numSamples, true, transposeActive);
        } else {
            // Both run: the incoming one unheard until it is settled, then the crossfade
            configureLive();
            configureHq();
            const float step = 1.0f / static_cast<float>(std::max(1, pitchFadeSamples_));
            const int chunkMax = std::max(1, transposeXfadeScratch_.getNumSamples());
            for (int pos = 0; pos < numSamples; pos += chunkMax) {
                const int n = std::min(chunkMax, numSamples - pos);
                for (int c = 0; c < procCh; ++c)
                    transposeXfadeScratch_.copyFrom(c, 0, buffer, c, pos, n);

                float* liveP[2] = {buffer.getWritePointer(0) + pos,
                                   buffer.getWritePointer(std::min(1, procCh - 1)) + pos};
                float* hqP[2]   = {transposeXfadeScratch_.getWritePointer(0),
                                   transposeXfadeScratch_.getWritePointer(1)};

                const int hold = pitchHq ? transposeHqStage_.samplesUntilSettled(transposeActive)
                                         : transposeStage_.samplesUntilSettled(transposeActive);
                transposeStage_.process(transposeEngine_, liveP, procCh, n, true, transposeActive);
                transposeHqStage_.process(transposeHqEngine_, hqP, procCh, n, true, transposeActive);
                transposeHandover_.mix(liveP, hqP, procCh, n, pitchHq, hold, step);
            }
        }
        transposeHeard_.store(transposeHandover_.heardHq() ? 1 : 0, std::memory_order_release);
    }

    // 4a. SUB and AIR, first half: the signal as it leaves Transpose. Their octaves are held back to meet the main path at the Cab output.
    if (subRuns || airRuns) {
        const int transposeLatency = heardHq ? transposeHqEngine_.getLatencySamples() : transposeEngine_.getLatencySamples();
        const int mainLatency = tremLatency - transposeLatency; // without a Multivoicer at POST: it stands behind the mix
        const float* in[2] = {buffer.getReadPointer(0), buffer.getReadPointer(std::min(1, procCh - 1))};
        if (subRuns) {
            sub_.setAlignment(mainLatency, transposeLatency);
            sub_.capture(in, procCh, numSamples, subGate);
        }
        air_.capture(in, procCh, numSamples, mainLatency, transposeLatency, subGate);
    }

    // 4b. Global CHUG Tightener & Dynamic Palm-Mute Shaper (zero-latency, works at any transpose incl. 0 st)
    // 04-sub-c: Legacy law (default) or the shared Advanced module.
    processChug(buffer, numSamples, getBool(param::kChugAdvEngine));
    synth_.process(buffer, gateLatency);

    const bool preFxSec = isSectionOn(Area::PreFx), pitchSec = isSectionOn(Area::Pitch);
    // 4c. Input compressor (10-comp-connect): zero latency, one linked detector.
    processInputComp(buffer, procCh, numSamples, preFxSec && getBool(param::kCompOn));

    // 4d. Trance Gate (23-trance-gate, R13): zero latency, before the WOW and the distortion. Run also while off (it
    //     then leaves the samples alone and keeps the pattern going). Input trigger listens to the audio right here.
    processTranceGate(buffer, procCh, numSamples, preFxSec && getBool(param::kTgOn), transport, gateLatency);

    // 5. Pitch FX Pedals (WOW Pitch Pedal + OCT Polyphonic Sub-Octaver)
    //    WOW: while switched on the engine keeps running (also at heel / 0 st), so pedal sweeps never
    //    bypass the engine and the timing never jumps. OCT: dry voice delayed to match the octave voices.
    {
        const bool wowOn = pitchSec && getBool(param::kWowOn);
        const int modeIdx = std::clamp(static_cast<int>(std::lround(getRaw(param::kWowMode))), 0, 4);
        constexpr float kModeTargets[5] = {24.0f, 12.0f, -12.0f, -24.0f, 7.0f};
        const float midiWow = midiWow_.load(std::memory_order_acquire);
        const float pedalPos = midiWow >= 0.0f
            ? midiWow
            : getRaw(param::kWowPedal) * 0.01f;
        const float mix = getRaw(param::kWowMix) * 0.01f;

        wowEngine_.setMix(mix, numSamples); // glide over the whole host block, even if it is split below

        // 10-wow-fix: a new pedal position is reached over one block. Setting it at once makes the ratio jump after a
        // long block, which the splice engine answers with spikes and level dips. With uneven blocks the glide is never
        // shorter than the block before (the host moved the pedal by that much) or than what is left of the running
        // glide. A pedal at rest, and an engine about to start from reset, use the position directly.
        if (pedalPos != wowPedalTarget_) {
            wowPedalTarget_ = pedalPos;
            wowPedalLeft_ = std::max({numSamples, wowLastBlock_, wowPedalLeft_});
        }
        wowLastBlock_ = numSamples;
        if (!wowStage_.isEngineRunning())
            wowPedalLeft_ = 0;
        float* io[2] = {buffer.getWritePointer(0), buffer.getWritePointer(std::min(1, procCh - 1))};
        for (int pos = 0; pos < numSamples;) {
            int n = numSamples - pos;
            if (wowPedalLeft_ > 0) {
                n = std::min({n, wowPedalLeft_, kWowPedalStep});
                wowPedalSm_ += (wowPedalTarget_ - wowPedalSm_) * static_cast<float>(n) / static_cast<float>(wowPedalLeft_);
                wowPedalLeft_ -= n;
            }
            if (wowPedalLeft_ == 0)
                wowPedalSm_ = wowPedalTarget_;
            wowEngine_.setSemitones(kModeTargets[modeIdx] * wowPedalSm_);
            float* part[2] = {io[0] + pos, io[1] + pos};
            wowStage_.process(wowEngine_, part, procCh, n, wowOn, mix > 0.01f);
            pos += n;
        }
    }

    {
        const bool octOn = pitchSec && getBool(param::kOctOn);
        // Stage 9: voice levels ramp linearly across the block (from the previous block's values)
        const float lvlTarget[3] = {getRaw(param::kOctDry) * 0.01f, getRaw(param::kOct1) * 0.01f,
                                    getRaw(param::kOct2) * 0.01f};
        if (rampSnap_)
            for (int k = 0; k < 3; ++k) octLvlSm_[k] = lvlTarget[k];
        const float oct1Lvl = lvlTarget[1];
        const float oct2Lvl = lvlTarget[2];
        const float lvlStep[3] = {(lvlTarget[0] - octLvlSm_[0]) / static_cast<float>(numSamples),
                                  (lvlTarget[1] - octLvlSm_[1]) / static_cast<float>(numSamples),
                                  (lvlTarget[2] - octLvlSm_[2]) / static_cast<float>(numSamples)};
        const float lvlStart[3] = {octLvlSm_[0], octLvlSm_[1], octLvlSm_[2]};

        oct1Engine_.setSemitones(-12.0f);
        oct1Engine_.setMix(1.0f);
        oct2Engine_.setSemitones(-24.0f);
        oct2Engine_.setMix(1.0f);

        const float enableStep = 1.0f / static_cast<float>(std::max(1, pitchFadeSamples_));
        const float enableTarget = octOn ? 1.0f : 0.0f;
        const int chunkMax = octDryScratch_.getNumSamples();

        // Processed in chunks of the prepared block size: no allocation if the host sends larger blocks.
        for (int pos = 0; pos < numSamples; pos += chunkMax) {
            const int n = std::min(chunkMax, numSamples - pos);
            const float* inP[2] = {buffer.getReadPointer(0) + pos, buffer.getReadPointer(std::min(1, procCh - 1)) + pos};
            float* dryP[2] = {octDryScratch_.getWritePointer(0), octDryScratch_.getWritePointer(1)};
            octDryDelay_.process(inP, dryP, procCh, n); // always fed, so re-enabling never plays stale audio

            const bool busy = octOn || octEnableGain_ > 0.0f || oct1Stage_.isEngineRunning() || oct2Stage_.isEngineRunning();
            if (!busy)
                continue;

            for (int c = 0; c < procCh; ++c) {
                oct1Scratch_.copyFrom(c, 0, buffer, c, pos, n);
                oct2Scratch_.copyFrom(c, 0, buffer, c, pos, n);
            }
            float* v1[2] = {oct1Scratch_.getWritePointer(0), oct1Scratch_.getWritePointer(1)};
            float* v2[2] = {oct2Scratch_.getWritePointer(0), oct2Scratch_.getWritePointer(1)};
            oct1Stage_.process(oct1Engine_, v1, procCh, n, true, octOn && oct1Lvl > 0.01f);
            oct2Stage_.process(oct2Engine_, v2, procCh, n, true, octOn && oct2Lvl > 0.01f);

            float* outP[2] = {buffer.getWritePointer(0) + pos, buffer.getWritePointer(std::min(1, procCh - 1)) + pos};
            for (int i = 0; i < n; ++i) {
                if (octEnableGain_ != enableTarget)
                    octEnableGain_ = (octEnableGain_ < enableTarget) ? std::min(enableTarget, octEnableGain_ + enableStep)
                                                                     : std::max(enableTarget, octEnableGain_ - enableStep);
                const float e = octEnableGain_;
                const float t = static_cast<float>(pos + i + 1);
                const float dryLvl = lvlStart[0] + lvlStep[0] * t;
                const float l1 = lvlStart[1] + lvlStep[1] * t;
                const float l2 = lvlStart[2] + lvlStep[2] * t;
                for (int c = 0; c < procCh; ++c) {
                    // Linear amplitude law, 100 % = unity for every voice (reference: 50 % = -6 dB)
                    const float octMix = dryLvl * dryP[c][i] + l1 * v1[c][i] + l2 * v2[c][i];
                    outP[c][i] = e * octMix + (1.0f - e) * outP[c][i];
                }
            }
        }
        for (int k = 0; k < 3; ++k)
            octLvlSm_[k] = lvlTarget[k];
    }

    // 5b. Multivoicer, place PRE (20-multi-int). In mono the amp reads one channel: the voices are then summed.
    {
        float* io[2] = {buffer.getWritePointer(0), buffer.getWritePointer(std::min(1, procCh - 1))};
        const int ahead = gateLatency + (pitchSec && getBool(param::kWowOn) ? wowEngine_.getLatencySamples() : 0)
                          + (pitchSec && getBool(param::kOctOn) ? oct1Engine_.getLatencySamples() : 0);
        multivoicer_.process(MultivoicerStage::Position::Pre, io, procCh, numSamples, ahead, !stereoIn);
    }

    // 6. Pre-FX Stompboxes: GRIT -> OD -> DIRT -> FUZZ -> SAW -> PHSR -> Flanger -> CHR -> Pre-EQ
    const bool driveOwn = getBool(param::kSecDriveOn), modOwn = getBool(param::kSecModOn);
    if (rampSnap_)
        modFade_.settle(modOwn);
    feedDriveBypass(buffer);
    // 05-pedal-nam, 05-nam-pedal-chain: model pedals, in series before the Drive pedals; with none to be heard the buffer
    // is not touched. Called for every block, the engine fades what is switched off.
    std::array<NamAmpEngine::PedalParams, NamAmpEngine::kNumPedals> pedals;
    for (size_t k = 0; k < pedals.size(); ++k)
        pedals[k] = {pedalNamRaw_[k].in->load(std::memory_order_relaxed), pedalNamRaw_[k].out->load(std::memory_order_relaxed),
                     driveOwn && isPedalNamOn(k)};
    ampEngine_.processPedals(buffer, pedals, false, stereoIn);
    processDrive(buffer, true);
    {
        runSwitched(buffer, modFade_, modOwn, 30.0f, [&](juce::AudioBuffer<float>& io, bool enabled) {
            phsrPedal_.process(io, enabled && getBool(param::kPhsrOn),
                               getRaw(param::kPhsrRate),
                               getRaw(param::kPhsrDepth) * 0.1f,
                               getRaw(param::kPhsrFb) * 0.085f,
                               getRaw(param::kPhsrMix) * 0.1f);

            // 25-flanger. It fades its own switch; behind the fade of the section it must be silent at once.
            if (enabled)
                flanger_.process(io.getWritePointer(0), io.getNumChannels() > 1 ? io.getWritePointer(1) : nullptr, io.getNumSamples(),
                                 FlangerStage::snapshot([this](const char* id) { return getRaw(id); }));
            else
                flanger_.forget();

            chrPedal_.process(io, enabled && getBool(param::kChrOn),
                              getRaw(param::kChrRate),
                              getRaw(param::kChrDepth) * 0.1f,
                              getRaw(param::kChrFb) * 0.070f,
                              getRaw(param::kChrMix) * 0.1f);
        });
        const float lfo[] = {phsrPedal_.lfoPhase(), flanger_.lfoPhase(), chrPedal_.lfoPhase()}; // 16-ui-mod-eq: for the screens
        for (size_t k = 0; k < uiModPhase_.size(); ++k) uiModPhase_[k].store(lfo[k], std::memory_order_relaxed);

    }
    // 10-eq-connect: last before the Amp; it fades by itself.
    processPreEq(buffer, getBool(param::kPreEqOn));

    const bool boostOn = getBool(param::kBoostOn); // 24-lead
    // 11-cab-cal. The gain on the detector of DYNAMICS. Its load must not depend on NORM, so with NORM off a NAM model gets
    // the NORM gain there anyway: -18 dB less the loudness of the file, at most 24 dB, 1 without loudness (the law of
    // NamAmpEngine). 0: an Amp+Cab capture. Of the model that is heard, not of the one picked.
    float cabDrive = 1.0f;

    // 7. 4-Channel Amplifier Section (CLEAN / RUST / HOT / BUZZ — Built-in or NAM)
    const int ampCh = std::clamp(static_cast<int>(std::lround(getRaw(param::kAmpChannel))), 0, 3);
    if (getBool(param::kAmpSecOn)) {
        AmpChannelParams ap;
        ap.gain         = getRaw(param::kAmpGain); // the amp glides to a new gain by itself (10 ms), built-in and NAM
        if (boostOn)
            ap.gain = std::min(10.0f, ap.gain + getRaw(param::kBoostGain));
        ap.bass         = getRaw(param::kAmpBass);
        ap.mid          = getRaw(param::kAmpMid);
        ap.treble       = getRaw(param::kAmpTreble);
        ap.presence     = getRaw(param::kAmpPresence);
        ap.depth        = getRaw(param::kAmpDepth);
        ap.master       = getRaw(param::kAmpMaster);
        ap.outputDb     = getRaw(param::kAmpOutput);
        ap.bright       = getBool(param::kAmpBright);
        const int useNamOvr = ampUseNamOverride_.load(std::memory_order_acquire);
        ap.useNam       = (useNamOvr >= 0) ? (useNamOvr != 0) : getBool(param::kAmpUseNam);
        ap.normalizeNam = getBool(param::kAmpNormNam);

        ampEngine_.process(buffer, ampCh, ap, stereoIn);
        if (const auto* nam = ampEngine_.heardModel(); nam != nullptr && nam->isAmpCab)
            cabDrive = 0.0f;
        else if (nam != nullptr && nam->hasLoudness && !ap.normalizeNam)
            cabDrive = juce::Decibels::decibelsToGain(static_cast<float>(std::clamp(-18.0 - nam->loudnessDb, -24.0, 24.0)));
    } else {
        ampEngine_.skipped(numSamples);
    }
    if (keyGateActive_)
        applyKeyGateGain(buffer, procCh, numSamples, tremLatency);

    // 8. EQ Section (Classic 9-Band / API 550B / SSL 4000 E/G / Neve 1073), here or at the end of the chain (step 11b)
    const auto eq = readEqSettings();
    const int eqTarget = std::lround(getRaw(param::kEqPosition)) == 1 ? eqFadeLength_ : 0;
    if (rampSnap_ || !eq.on || sectionDry_.getNumSamples() <= 0)
        eqPos_ = eqTarget;
    if (eqTarget != eqTarget_) {
        eqTarget_ = eqTarget;
        // turned back within the fade: both sets run already
        eqWarmupLeft_ = 0;
        if (eqPos_ == 0 || eqPos_ == eqFadeLength_) {
            eqWarmupLeft_ = 3 * eqFadeLength_;
            eqDryEnergy_ = eqWetEnergy_ = 0.0;
            (eqTarget > 0 ? eqEnd_ : eqPreCab_).reset(); // a block longer than the last fade has not cleared it yet
        }
    }
    processEqAt(false, buffer, eq);

    // 9. Dual Cabinet / IR Loader Section
    cabTap_.push(buffer, procCh, numSamples); // reads only
    const int cabSecOvr = cabSecOnOverride_.load(std::memory_order_acquire);
    if ((cabSecOvr >= 0) ? (cabSecOvr != 0) : getBool(param::kCabSecOn)) {
        // 0: the capture holds its own speaker, DYNAMICS does not add a second one.
        cabEngine_.setDynamics(cabDrive > 0.0f ? getRaw(param::kCabDynamics) * 0.01f : 0.0f, cabDrive);
        cabEngine_.setBall({getBool(param::kIrBallOn), getRaw(param::kIrBallRotation), getRaw(param::kIrBallTilt), getRaw(param::kIrBallFocus) * 0.01f});
        cabEngine_.process(buffer, readCabParams(), true);
    } else {
        // 07-od-stale: both slots off instead of no call. They fade out, forget the note and are then not run at all;
        // with nothing left to fade the buffer is not touched.
        CabChannelParams off;
        off.enabled = false;
        cabEngine_.process(buffer, off, off, true);
    }

    // 9b. SUB and AIR, second half: added past the Amp and the Cab, also with their sections off; Doubler and Post-FX act on them.
    if (subRuns || airRuns) {
        float* out[2] = {buffer.getWritePointer(0), buffer.getWritePointer(std::min(1, procCh - 1))};
        if (subRuns) sub_.mix(out, procCh, numSamples);
        air_.mix(out, procCh, numSamples);
    }

    // 10. Global Stereo Doubler
    // Mono mode only: L dry, R = (L+R)/2 delayed by Spread ms; bypassed in Stereo mode (as the reference).
    // Legacy: here, before Delay/Reverb. Studio (12-doubler): the last stage, after Delay/Reverb (step 11c). Each position has its own
    // instance; the one that is not selected fades out / stays bypassed (keeps its line filled), so a layout switch is a 10 ms crossfade.
    const bool doublerStudio = getBool(param::kDoublerLayout);
    const bool doublerOn = getBool(param::kDoublerOn);
    const float doublerSpread = getRaw(param::kDoublerSprd);
    doubler_.process(buffer, doublerOn && !doublerStudio, doublerSpread, stereoIn);
    // 10a. Volume of BOOST (24-lead): in front of the time effects, so that what rings in them does not jump when it goes off.
    boost_.processLevel(buffer, boostOn, getRaw(param::kBoostLevel), rampSnap_);
    applyAbGain(buffer, numSamples, false);

    // A bypassed section still runs the pedals with enabled=false: Tremolo fades out, the tails of Delay, Reverse Delay, Reverb and
    // Shimmer ring out (13-fx-tails; in old rigs each pedal fades and drops its state, see hasRingingFxTails()). Either way time goes
    // on in them: the section never returns with a frozen echo or tail (02a).
    const bool postFxOn = getBool(param::kPostFxSecOn);
    if (pendingPostFxReset_.exchange(false, std::memory_order_acquire)) {
        tremolo_.reset();
        delayPedal_.reset();
        boost_.reset();
        reverseDelay_.reset();
        reverbPedal_.reset();
        shimmerPedal_.reset();
        chordHold_.reset(); // a program, a project or the other side of the rig: the old chord must not go on
        cloud_.reset();     // nor its last 1.3 s in new grains
    }
    // 16-post-live: the screens of the six devices up to Shimmer, before each of them runs. True: it gets the probe, then live_.end().
    float* const postL = buffer.getWritePointer(0);
    float* const postR = procCh > 1 ? buffer.getWritePointer(1) : nullptr;
    const auto watch = [&](LiveScreen::Device device, bool on) {
        return live_.begin(device, postL, postR, numSamples, sampleRate_, lastBlockMs_.load(std::memory_order_relaxed), liveBehind_,
                           (on ? LiveScreen::kEffectOn : 0u) | (postFxOn ? 0u : LiveScreen::kSectionOff));
    };
    // 10a2. CHORD HOLD (25-freeze, R26), behind the level of BOOST: a chord keeps the level it was caught at: latency 0; off = buffer untouched, it only records.
    {
        const auto hp = readChordHoldParameters();
        if (watch(LiveScreen::Device::chordHold, hp.on)) {
            chordHold_.process(buffer.getArrayOfWritePointers(), procCh, numSamples, hp, transport.playing, live_.probe());
            live_.end(postL, postR);
        } else {
            chordHold_.process(buffer.getArrayOfWritePointers(), procCh, numSamples, hp, transport.playing);
        }
    }
    // 10b. Tremolo (23-tremolo): no latency, no tail; off = buffer untouched.
    {
        Tremolo::Params tp;
        tp.on = postFxOn && getBool(param::kTremOn);
        tp.mode = static_cast<Tremolo::Mode>(std::lround(getRaw(param::kTremMode)));
        tp.shape = static_cast<Tremolo::Shape>(std::lround(getRaw(param::kTremShape)));
        tp.hostSync = std::lround(getRaw(param::kTremSync)) == 1;
        tp.rateHz = getRaw(param::kTremRate);
        // Quarter notes per note value: the DLY table read at 60 BPM, where one quarter note is 1000 ms.
        tp.noteBeats = TapeDelayPedal::noteToMs(static_cast<int>(std::lround(getRaw(param::kTremNote))), 60.0) / 1000.0f;
        // (/ 1000 gives the nearest float; * 0.001f was one step off and drifted the LFO against the grid late in a song)
        tp.depth = getRaw(param::kTremDepth);
        tp.phaseDeg = getRaw(param::kTremPhase);
        const bool watched = watch(LiveScreen::Device::tremolo, tp.on);
        tremTransport_.forEachPart(transport, tremLatency, numSamples, [&](const HostTransport& t, int pos, int n) {
            float* const pr = postR != nullptr ? postR + pos : nullptr;
            if (watched)
                tremolo_.process(postL + pos, pr, n, tp, t, live_.probe(pos));
            else
                tremolo_.process(postL + pos, pr, n, tp, t);
        });
        if (watched)
            live_.end(postL, postR);
    }

    // 11. Post-FX Time Pedals (Tape DLY -> Shimmer REV)
    // DLY time: Free = dlyTime ms; Host = dlyNote at the host tempo (no play head / no tempo -> 120 BPM)
    const double dlyBpm = transport.hasBpm && transport.bpm > 1.0 ? transport.bpm : 120.0;
    const bool dlyHostSync = std::lround(getRaw(param::kDlySync)) == 1;
    const float dlyTimeMs = dlyHostSync
        ? TapeDelayPedal::noteToMs(static_cast<int>(std::lround(getRaw(param::kDlyNote))), dlyBpm)
        : getRaw(param::kDlyTime);
    uiDlyTimeMs_.store(std::clamp(dlyTimeMs, TapeDelayPedal::kMinDelayMs, TapeDelayPedal::kMaxDelayMs), std::memory_order_relaxed);
    uiDlyBpm_.store(static_cast<float>(dlyBpm), std::memory_order_relaxed);
    // REVERSE time: the same note table and tempo as the DLY; the core clamps to 100..2000 ms.
    const float rdlNoteMs = TapeDelayPedal::noteToMs(static_cast<int>(std::lround(getRaw(param::kRdlNote))), dlyBpm);
    uiRdlNoteMs_.store(rdlNoteMs, std::memory_order_relaxed);

    {
        delayPedal_.setTailLaw(TailLaw::ring);
        reverseDelay_.setTailLaw(TailLaw::ring);
        reverbPedal_.setTailLaw(TailLaw::ring);
        shimmerPedal_.setTailLaw(TailLaw::ring);

        const bool dlyOn = postFxOn && getBool(param::kDlyOn);
        const float dlyFb = getRaw(param::kDlyFb) * 0.01f, dlyTone = getRaw(param::kDlyTone) * 0.1f, dlyDrive = getRaw(param::kDlyDrive) * 0.1f;
        const float dlyMix = getRaw(param::kDlyMix) * 0.01f, dlyDuck = getRaw(param::kDlyDuck) * 0.01f;
        const bool dlyPingPong = getBool(param::kDlyPingPong);
        const bool dlyWatched = watch(LiveScreen::Device::delay, dlyOn);
        // 24-lead: the echoes of BOOST come from a Delay of their own beside this one, also while this one or POST-FX is off.
        const bool echoes = boost_.beginBlock(boostOn, {getRaw(param::kBoostDelay) * 0.01f, dlyOn ? dlyMix : 0.0f, dlyTimeMs, dlyFb, dlyTone,
                                                        dlyDrive, dlyDuck, dlyPingPong}, delayPedal_, rampSnap_);
        const int part = echoes ? boost_.maxPart() : numSamples; // one part unless the host sends more than it has announced
        for (int pos = 0; pos < numSamples; pos += part) {
            const int n = std::min(part, numSamples - pos);
            float* io[2] = {buffer.getWritePointer(0) + pos, buffer.getWritePointer(std::min(1, procCh - 1)) + pos};
            if (echoes)
                boost_.render(io, procCh, n);
            juce::AudioBuffer<float> view(io, procCh, n);
            if (dlyWatched)
                delayPedal_.process(live_, pos, view, dlyOn, dlyTimeMs, dlyFb, dlyTone, dlyDrive, dlyMix, dlyPingPong, dlyDuck);
            else
                delayPedal_.process(view, dlyOn, dlyTimeMs, dlyFb, dlyTone, dlyDrive, dlyMix, dlyPingPong, dlyDuck);
            if (echoes)
                boost_.add(io, n);
        }
        boost_.endBlock();
        if (dlyWatched)
            live_.end(postL, postR);

        // 11a. Reverse Delay (23-reverse-delay): latency 0; off = buffer untouched.
        ReverseDelay::Params rp;
        rp.on = postFxOn && getBool(param::kRdlOn);
        rp.timeMs = std::lround(getRaw(param::kRdlSync)) == 1 ? rdlNoteMs : getRaw(param::kRdlTime);
        rp.feedback = getRaw(param::kRdlFb);
        rp.mix = getRaw(param::kRdlMix);
        rp.lowCutHz = getRaw(param::kRdlLowCut);
        rp.highCutHz = getRaw(param::kRdlHighCut);
        if (watch(LiveScreen::Device::reverseDelay, rp.on)) {
            reverseDelay_.process(postL, postR, numSamples, rp, live_.probe());
            live_.end(postL, postR);
        } else {
            reverseDelay_.process(postL, postR, numSamples, rp);
        }

        // Called with live_ in front or with nothing: the settings are the same.
        const bool revOn = postFxOn && getBool(param::kRevOn), shimmerOn = postFxOn && getBool(param::kShimmerOn);
        const auto reverb = [&](auto&... live) {
            reverbPedal_.process(live..., buffer, revOn,
                                 getRaw(param::kRevDecay) * 0.1f,
                                 getRaw(param::kRevMix) * 0.01f,
                                 getRaw(param::kRevShimmer) * 0.01f,
                                 getBool(param::kRevDark),
                                 getRaw(param::kRevLowCut),
                                 getRaw(param::kRevHighCut),
                                 static_cast<FdnShimmerReverb::Mode>(static_cast<int>(getRaw(param::kRevMode))),
                                 getRaw(param::kRevDuck) * 0.01f);
        };
        if (watch(LiveScreen::Device::reverb, revOn)) {
            reverb(live_);
            live_.end(postL, postR);
        } else {
            reverb();
        }
        constexpr std::array<float, 6> pitchRatios{0.5f, 1.0f, 1.33483985f, 1.49830708f, 2.0f, 4.0f};
        const auto shimmer = [&](auto&... live) {
            shimmerPedal_.process(live..., buffer, shimmerOn,
                                  (getRaw(param::kShimmerDecay) - 0.2f) / 14.8f,
                                  getRaw(param::kShimmerMix) * 0.01f, 0.0f, false, 40.0f,
                                  getRaw(param::kShimmerDamping), FdnShimmerReverb::Mode::Shimmer,
                                  getRaw(param::kShimmerDuck) * 0.01f,
                                  pitchRatios[static_cast<size_t>(getRaw(param::kShimmerPitch))],
                                  getBool(param::kShimmerFreeze));
        };
        if (watch(LiveScreen::Device::shimmer, shimmerOn)) {
            shimmer(live_);
            live_.end(postL, postR);
        } else {
            shimmer();
        }
        fxRinging_.store((delayPedal_.isRinging() ? kDelayRings : 0) | (reverseDelay_.isRinging() ? kReverseDelayRings : 0)
                             | (reverbPedal_.isRinging() ? kReverbRings : 0) | (shimmerPedal_.isRinging() ? kShimmerRings : 0),
                         std::memory_order_relaxed);
    }

    // 11a1. Glitch (17-glitch-int): tab CREATIVE as Radio. No latency behind it, so it hears the same delayed transport as the Tremolo.
    processGlitch(buffer, procCh, numSamples, transport, tremLatency);

    // 11a2. Bitcrusher (26-crush): in front of Radio, so that Radio can filter what it adds and its noise is not crushed. No latency.
    {
        float* const l = buffer.getWritePointer(0);
        float* const r = procCh > 1 ? buffer.getWritePointer(1) : nullptr;
        const auto p = readCrushParameters();
        const bool watched = live_.begin(LiveScreen::Device::bitcrusher, l, r, numSamples, sampleRate_,
                                         lastBlockMs_.load(std::memory_order_relaxed), liveBehind_,
                                         p.on ? LiveScreen::kEffectOn : 0u);
        crush_.process(l, r, numSamples, p);
        if (watched)
            live_.end(l, r);
    }

    // 11a3. Radio (15-radio-int): tab CREATIVE, so POST-FX does not switch it. No latency, no tail.
    processRadio(buffer, procCh, numSamples);

    // 11a4. Grain Cloud (25-cloud): behind Radio, whose MONO would take the width of the grains away (provisional, the owner has not
    // chosen the order). No latency. Called while off too: it then finishes its fade and leaves the buffer alone.
    {
        float* const l = buffer.getWritePointer(0);
        float* const r = procCh > 1 ? buffer.getWritePointer(1) : nullptr;
        const auto p = readCloudParameters();
        const bool watched = live_.begin(LiveScreen::Device::grainCloud, l, r, numSamples, sampleRate_,
                                         lastBlockMs_.load(std::memory_order_relaxed), liveBehind_,
                                         p.on ? LiveScreen::kEffectOn : 0u);
        cloud_.process(l, r, numSamples, p);
        if (watched) {
            live_.grains(cloud_.core());
            live_.end(l, r);
        }
    }

    // 11a5. Multivoicer, place POST (20-multi-int).
    {
        float* io[2] = {buffer.getWritePointer(0), buffer.getWritePointer(std::min(1, procCh - 1))};
        multivoicer_.process(MultivoicerStage::Position::Post, io, procCh, numSamples, chainLatency_.load(std::memory_order_relaxed), false);
    }

    // 11b. EQ at the end (12-eq-position): behind every effect, so that it shapes the finished sound. No latency.
    processEqAt(true, buffer, eq);
    eqPos_ = eqPositionAt(numSamples);
    eqWarmupLeft_ = std::max(0, eqWarmupLeft_ - numSamples);

    // 11c. Studio layout: Doubler after the time effects, before the output trim (no latency, PDC unchanged).
    doublerEnd_.process(buffer, doublerOn && doublerStudio, doublerSpread, stereoIn);

    // 12. Output Gain + Soft Safety Clipper: linear up to the knee, then a tanh curve that joins it
    //     with matching value and slope (continuous, no jump) and approaches the ceiling asymptotically.
    //     Stage 9: the gain ramps linearly from the previous block's value (no zipper on automation).
    const float outGain = dbToGain(getRaw(param::kOutputGain));
    if (rampSnap_)
        outGainSm_ = outGain;
    const float outStep = (outGain - outGainSm_) / static_cast<float>(numSamples);
    for (int c = 0; c < procCh; ++c) {
        float* ptr = buffer.getWritePointer(c);
        for (int i = 0; i < numSamples; ++i)
            ptr[i] *= outGainSm_ + outStep * static_cast<float>(i + 1);
    }
    // 12b. Output limiter (24-limiter): latency 0. Called while off too: it then finishes its fade and leaves the buffer alone.
    outputLimiter_.process(buffer.getWritePointer(0), procCh > 1 ? buffer.getWritePointer(1) : nullptr, numSamples,
                           {getBool(param::kLimOn), getRaw(param::kLimCeiling)});
    for (int c = 0; c < procCh; ++c) {
        float* ptr = buffer.getWritePointer(c);
        for (int i = 0; i < numSamples; ++i)
            ptr[i] = softClip(ptr[i]);
    }
    applyAbGain(buffer, numSamples, true);
    addProgramRelease(buffer, numSamples);
    outGainSm_ = outGain;
    rampSnap_ = false;

    uiOutDb_.store(computePeakDb(buffer), std::memory_order_relaxed);
}

// 24-mute-stale. The first block of the tuner mute: nothing below the mute runs from here on, so whatever it holds would be
// heard after it. Tails of Delay, Reverb, Shimmer and Reverse Delay go too: after tuning, only what is played then.
// Clearing only, no allocation, no lock. Everything goes on where it is: what was on is on, without a new fade.
// The gates hold no audio and stay as they are: a closed one must not let the hum through again. Rhythm goes on too (tempo
// history, Trance Gate pattern).
void BuzzRigProcessor::forgetAudio() noexcept {
    live_.invalidate();
    multivoicer_.reset();
    synth_.reset();
    sub_.setParameters({}); // it fades in again after the mute
    sub_.reset();
    air_.forget();
    if (transposeHandover_.liveRuns()) transposeStage_.forget(transposeEngine_); // an idle one is reset when it starts
    if (transposeHandover_.hqRuns()) transposeHqStage_.forget(transposeHqEngine_);
    chugShaper_.reset();
    chugAdvanced_.reset();
    uiChugActivity_.store(0.0f, std::memory_order_relaxed);
    uiChugMeter_.store(0u, std::memory_order_relaxed);
    chugPos_ = -1; // a switch cut off by the mute must not run on into the next attack
    if (compRunSamples_ > 0) inputComp_.reset(); // these three are reset by every start
    if (preEqRunSamples_ > 0) preEq_.reset();
    if (glitchRunSamples_ > 0) glitch_.reset();
    cloud_.reset();
    if (crush_.isRunning()) crush_.reset();
    if (radioRunSamples_ > 0) radio_.reset();
    wowStage_.forget(wowEngine_);
    oct1Stage_.forget(oct1Engine_);
    oct2Stage_.forget(oct2Engine_);
    octDryDelay_.reset();
    grindPedal_.reset();
    odPedal_.reset();
    drtPedal_.reset();
    if (driveRunning_[3]) fuzzPedal_.reset();
    if (driveRunning_[4]) hm2Pedal_.reset();
    clearDriveLines();
    phsrPedal_.reset();
    flanger_.reset();
    chrPedal_.reset();
    eqPreCab_.reset();
    eqEnd_.reset();
    doubler_.reset();
    doublerEnd_.reset();
    chordHold_.reset();
    tremolo_.reset();
    delayPedal_.reset();
    boost_.reset();
    reverseDelay_.reset();
    reverbPedal_.reset();
    shimmerPedal_.reset();
    outputLimiter_.reset();
}

void BuzzRigProcessor::processChug(juce::AudioBuffer<float>& buffer, int numSamples, bool advanced) {
    lastBlockMs_.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    const int target = advanced ? chugLength_ : 0;
    if (resetChug_.exchange(false, std::memory_order_acquire)) {
        chugShaper_.reset();
        chugAdvanced_.reset();
        chugPos_ = -1;
    }
    if (rampSnap_ || chugPos_ < 0)
        chugPos_ = target; // nothing has been heard yet

    ChugShaper::ModuleValues v;
    v.chugPct = getRaw(param::kChugAdvChug);
    v.lowCutHz = getRaw(param::kChugAdvLowCut);
    v.focusHz = getRaw(param::kChugAdvFocus);
    v.trimDb = getRaw(param::kChugAdvTrim);
    v.mode = getRaw(param::kChugAdvMode) >= 0.5f ? 1 : 0;
    v.bypass = getBool(param::kChugAdvBypass);

    const float legacyAmount = getRaw(param::kChug) * 0.01f;
    const int channels = std::min(buffer.getNumChannels(), 2);
    const auto smooth = [](float u) { return u * u * (3.0f - 2.0f * u); };
    for (int pos = 0; pos < numSamples; pos += maxBlockSize_) {
        const int n = std::min(maxBlockSize_, numSamples - pos);
        juce::AudioBuffer<float> legacy(buffer.getArrayOfWritePointers(), channels, pos, n);
        juce::AudioBuffer<float> adv(chugAdvScratch_.getArrayOfWritePointers(), channels, n);
        for (int c = 0; c < channels; ++c)
            adv.copyFrom(c, 0, legacy, c, 0, n);
        chugAdvanced_.processModule(adv, v, true);
        chugShaper_.process(legacy, legacyAmount, true);

        if (chugPos_ == target) {
            chugRotator_ = {};
            if (advanced)
                for (int c = 0; c < channels; ++c)
                    legacy.copyFrom(c, 0, adv, c, 0, n);
            continue;
        }
        // 04-chug-fade: above its crossover Legacy is inverted against Advanced, so a plain mix of the two cancels.
        // Instead: fade from Legacy to Advanced through an allpass with Legacy's phase, move the allpass corner up
        // (constant magnitude), then fade the almost transparent allpass out. Everything depends on the position
        // only, so a switch turned around half way goes back the same way.
        const double top = std::min(20000.0, 0.45 * sampleRate_);
        const double inverted = chugShaper_.legacyWetBlend(); // 0 = Legacy passes dry, nothing to turn
        const double low = top * std::pow(ChugShaper::kLegacyCrossoverHz / top, inverted);
        constexpr float kEnter = 0.3f, kLeave = 0.9f;
        for (int i = 0; i < n; ++i) {
            if (chugPos_ != target)
                chugPos_ += target > chugPos_ ? 1 : -1;
            const float u = static_cast<float>(chugPos_) / static_cast<float>(chugLength_);
            const float sweep = smooth(std::clamp((u - kEnter) / (kLeave - kEnter), 0.0f, 1.0f));
            const double corner = low * std::pow(top / low, static_cast<double>(sweep));
            const auto t = static_cast<float>(std::tan(juce::MathConstants<double>::pi * corner / sampleRate_));
            const float a = (t - 1.0f) / (t + 1.0f);
            for (int c = 0; c < channels; ++c) {
                const float from = legacy.getSample(c, i), to = adv.getSample(c, i);
                auto& state = chugRotator_[static_cast<size_t>(c)];
                const float turned = a * to + state;
                state = to - a * turned;
                float out = turned;
                if (u >= 1.0f)
                    out = to;
                else if (u < kEnter)
                    out = from + smooth(u / kEnter) * (turned - from);
                else if (u > kLeave)
                    out = turned + smooth((u - kLeave) / (1.0f - kLeave)) * (to - turned);
                legacy.setSample(c, i, out);
            }
        }
    }
    const bool chugActive = getBool(param::kSecPreFxOn) && !(advanced && v.bypass);
    const float chugGrDb = chugActive ? (advanced ? chugAdvanced_ : chugShaper_).reductionDb(channels) : 0.0f;
    uint32_t chugGrBits = 0u;
    std::memcpy(&chugGrBits, &chugGrDb, sizeof(float));
    const uint64_t packedChugMeter = static_cast<uint64_t>(chugGrBits) | (advanced ? (uint64_t{1} << 32) : uint64_t{0});
    uiChugMeter_.store(packedChugMeter, std::memory_order_relaxed);
    uiChugActivity_.store((advanced ? chugAdvanced_ : chugShaper_).getActivity(), std::memory_order_relaxed);
}

// ============================================================================
// 24-rig-ab: silence around an exchange of the sides (audio thread)
// ============================================================================

void BuzzRigProcessor::beginAbBlock() noexcept {
    abBlockMs_.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    const bool wasMuted = abMuteNow_;
    abMuteNow_ = abMute_.load(std::memory_order_acquire);
    if (!wasMuted || abMuteNow_ || abGain_ > 0.0f)
        return;
    abSettleLeft_ = settleSamples(); // asked here, not during the mute: until now the parameters were those of the old side
}

// How long a new rig runs unheard: the longest fade inside is that of an IR (50 ms), Transpose HQ also has to fill its frames.
int BuzzRigProcessor::settleSamples() const noexcept {
    const double ms = getBool(param::kPitchHq) ? 150.0 : 60.0;
    return static_cast<int>(sampleRate_ * ms * 0.001) + std::max(0, lastReportedLatency_.load(std::memory_order_relaxed));
}

// ============================================================================
// 24-presets: a factory program chosen while audio is running (audio thread)
// ============================================================================
// Its values are in at once, so the old sound cannot play on: the output lets go of its last sample over 10 ms, every effect
// forgets the old note, and the new program fades in after the pause of a RIG A/B switch. True: this block is silent.
bool BuzzRigProcessor::beginProgramBlock() noexcept {
    if (!programPending())
        return false;
    const bool writing = programWrites_.load(std::memory_order_acquire) > 0; // before the epoch: see setCurrentProgram()
    if (!writing)
        programSeen_ = programEpoch_.load(std::memory_order_acquire);
    if (rampSnap_ && !writing) // first block after prepare: nothing has been heard yet
        return false;
    startProgramRelease();
    abGain_ = 0.0f;
    abSettleLeft_ = settleSamples();
    return true;
}

bool BuzzRigProcessor::programPending() const noexcept {
    return programWrites_.load(std::memory_order_acquire) > 0 || programEpoch_.load(std::memory_order_acquire) != programSeen_;
}

void BuzzRigProcessor::startProgramRelease() noexcept {
    if (std::exchange(programSilent_, true))
        return;
    programRelease_ = lastOut_;
    programReleaseLeft_ = abFadeSamples_;
}

// Last in the block: also keeps the sample the next program has to start from.
void BuzzRigProcessor::addProgramRelease(juce::AudioBuffer<float>& buffer, int numSamples) noexcept {
    const int channels = std::min(buffer.getNumChannels(), 2);
    if (!programSilent_ && !rampSnap_ && programPending()) { // chosen while this block was being computed: a mixture of two programs
        buffer.clear();
        startProgramRelease();
    }
    for (int i = 0; i < numSamples && programReleaseLeft_ > 0; ++i) {
        const float u = static_cast<float>(--programReleaseLeft_) / static_cast<float>(abFadeSamples_);
        const float g = u * u * (3.0f - 2.0f * u);
        for (int c = 0; c < channels; ++c)
            buffer.getWritePointer(c)[i] += g * programRelease_[static_cast<size_t>(c)];
    }
    for (int c = 0; c < channels; ++c)
        lastOut_[static_cast<size_t>(c)] = buffer.getSample(c, numSamples - 1);
    if (programReleaseLeft_ == 0 && !programPending())
        programSilent_ = false;
}

// Called twice per block with the same gains; the last call keeps where they ended.
void BuzzRigProcessor::applyAbGain(juce::AudioBuffer<float>& buffer, int numSamples, bool last) noexcept {
    if (!abMuteNow_ && abGain_ >= 1.0f)
        return;
    float gain = abGain_;
    int wait = abSettleLeft_;
    const float step = 1.0f / static_cast<float>(std::max(1, abFadeSamples_));
    const int channels = std::min(buffer.getNumChannels(), 2);
    for (int i = 0; i < numSamples; ++i) {
        if (abMuteNow_) {
            gain = std::max(0.0f, gain - step);
        } else if (gain <= 0.0f && wait > 0) {
            --wait;
        } else {
            gain = std::min(1.0f, gain + step);
        }
        const float g = gain * gain * (3.0f - 2.0f * gain);
        for (int c = 0; c < channels; ++c)
            buffer.getWritePointer(c)[i] *= g;
    }
    if (!last)
        return;
    abGain_ = gain;
    abSettleLeft_ = wait;
    abPhase_.store(gain <= 0.0f ? kAbSilent : gain >= 1.0f ? kAbOpen : kAbMoving, std::memory_order_release);
}

// Nothing is playing: the next block starts at once, unless an exchange is still under way.
void BuzzRigProcessor::resetAbFade() noexcept {
    const bool mute = abMuteNow_ = abMute_.load(std::memory_order_acquire);
    abGain_ = mute ? 0.0f : 1.0f;
    abSettleLeft_ = 0;
    lastOut_ = {};
    programReleaseLeft_ = 0;
    programSilent_ = false;
    abPhase_.store(mute ? kAbSilent : kAbOpen, std::memory_order_release);
}

HostTransport BuzzRigProcessor::readHostTransport() const noexcept {
    HostTransport t;
    if (auto* head = getPlayHead()) {
        if (const auto pos = head->getPosition()) {
            t.playing = pos->getIsPlaying() || pos->getIsRecording();
            if (const auto ppq = pos->getPpqPosition()) { t.hasPpq = true; t.ppq = *ppq; }
            if (const auto bpm = pos->getBpm()) { t.hasBpm = true; t.bpm = *bpm; }
            if (const auto loop = pos->getLoopPoints()) {
                // An offline render with Repeat on reports the loop but plays straight through it
                // (same rule as the Glitch satellite), so a non-realtime block never wraps.
                t.looping = pos->getIsLooping() && ! isNonRealtime();
                t.loopStart = loop->ppqStart;
                t.loopEnd = loop->ppqEnd;
            }
        }
    }
    return t;
}

// ============================================================================
// Async NAM & IR Loading
// ============================================================================

void BuzzRigProcessor::publishPendingValues() {
    if (float v = midiWow_.load(std::memory_order_acquire); v >= 0.0f) {
        if (auto* wowParam = apvts_.getParameter(param::kWowPedal))
            wowParam->setValueNotifyingHost(v);
        // 16-race-fix: a pedal position that came meanwhile stays pending, it may be the last one.
        midiWow_.compare_exchange_strong(v, -1.0f, std::memory_order_acq_rel);
    }
    midiLearn_.publish();
    applyLoaderOverridesToParams();
}

void BuzzRigProcessor::performHousekeeping() {
    publishPendingValues();
    if (midiLearn_.takeMapChanged())
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    pollInputLearn(); // after publish(): a CC value still pending must not overwrite the result
    ampEngine_.collectGarbage();
    cabEngine_.collectGarbage();
    updateReportedLatency(); // engines are valid from the constructor on (provisional 48 kHz)
    pollLimiterMeter();
    advanceAb();
    pollRelink();
    pollCabAlignment();
}

// By the clock: the processor's timer and every open editor call this, so the number of calls says nothing.
void BuzzRigProcessor::pollLimiterMeter() {
    constexpr int kHoldMs = 500;
    constexpr float kFallDbPerMs = 0.03f; // 30 dB/s
    const float now = outputLimiter_.takeMaxReductionDb(), shown = uiLimGrDb_.load(std::memory_order_relaxed);
    const auto ms = juce::Time::getMillisecondCounter();
    const int sinceHold = static_cast<int>(ms - limGrHeldAtMs_) - kHoldMs, sincePoll = static_cast<int>(ms - limGrPolledAtMs_);
    limGrPolledAtMs_ = ms;
    if (now >= shown)
        limGrHeldAtMs_ = ms;
    const float fall = now >= shown ? 0.0f : kFallDbPerMs * static_cast<float>(std::max(0, std::min(sinceHold, sincePoll)));
    uiLimGrDb_.store(std::max(now, shown - fall), std::memory_order_relaxed);
}

// ============================================================================
// 23-autogain: LEARN
// ============================================================================

void BuzzRigProcessor::feedInputLearn(const juce::AudioBuffer<float>& di, bool stereoIn, int numSamples) noexcept {
    if (!stereoIn || learnScratch_.empty()) { // mono mode: channel 0 already holds the folded DI
        calibrator_.process(di.getReadPointer(0), numSamples);
        return;
    }
    const float* l = di.getReadPointer(0);
    const float* r = di.getReadPointer(1);
    const int chunk = static_cast<int>(learnScratch_.size());
    for (int pos = 0; pos < numSamples; pos += chunk) {
        const int n = std::min(chunk, numSamples - pos);
        for (int i = 0; i < n; ++i)
            learnScratch_[static_cast<size_t>(i)] = std::max(std::abs(l[pos + i]), std::abs(r[pos + i]));
        calibrator_.process(learnScratch_.data(), n);
    }
}

void BuzzRigProcessor::startInputLearn() {
    learnStartEpoch_ = learnEpoch_.load();
    learnPending_ = true;
    calibrator_.start();
    learnActive_.store(true, std::memory_order_release); // after start(): the audio thread sees the new command
}

void BuzzRigProcessor::cancelInputLearn() {
    if (!learnPending_)
        return;
    learnPending_ = false;
    learnActive_.store(false, std::memory_order_release);
    calibrator_.cancel();
    const auto serial = learnOutcome_.serial + 1;
    learnOutcome_ = {};
    learnOutcome_.kind = InputLearnOutcome::Kind::Cancelled;
    learnOutcome_.serial = serial;
}

void BuzzRigProcessor::pollInputLearn() {
    if (!learnPending_ || !juce::MessageManager::existsAndIsCurrentThread())
        return;
    if (learnEpoch_.load() != learnStartEpoch_) { // a state or preset was loaded
        cancelInputLearn();
        return;
    }
    if (learnHold_ || calibrator_.state() != InputCalibrator::State::Ready)
        return;

    const int target = getInputLearnTarget();
    const auto result = calibrator_.result(static_cast<float>(target));
    learnPending_ = false;
    learnActive_.store(false, std::memory_order_release);

    InputLearnOutcome out;
    out.kind = result.status == InputCalibrator::Status::Ok ? InputLearnOutcome::Kind::Applied
                                                            : InputLearnOutcome::Kind::TooQuiet;
    out.gainDb = result.gainDb;
    out.measuredDb = result.measuredDb;
    out.targetDb = target;
    out.limited = result.limited;
    out.clipped = result.clipped;
    out.nonFinite = result.nonFinite;
    out.serial = learnOutcome_.serial + 1;
    learnOutcome_ = out;

    if (out.kind == InputLearnOutcome::Kind::Applied)
        if (auto* prm = apvts_.getParameter(param::kInputGain)) {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost(prm->convertTo0to1(result.gainDb));
            prm->endChangeGesture();
        }
}

// Stage 9 (19.12.2026): NAM/IR loader side-effects no longer depend on MessageManager::callAsync.
// The worker sets the atomic overrides (audio uses them at once); here, on the message thread, they are
// written to APVTS/host and released. Driven by the processor timer, by the loaders' async finish and,
// in offline tools without a dispatched message loop, by an explicit performHousekeeping() call.
void BuzzRigProcessor::applyLoaderOverridesToParams() {
    if (! juce::MessageManager::existsAndIsCurrentThread())
        return;
    auto apply = [this](std::atomic<int>& ovr, const char* id) {
        int v = ovr.load(std::memory_order_acquire);
        if (v < 0)
            return;
        if (auto* p = apvts_.getParameter(id)) {
            const float value = v != 0 ? 1.0f : 0.0f;
            routingWrite_.store(true, std::memory_order_release); // a loader's own write is not a user change of cabSecOn
            // APVTS raw value is updated synchronously. The user picked the file (16-gestures), unless a program did.
            if (v == kOnByProgram) p->setValueNotifyingHost(value);
            else setAsGesture({{p, value}});
            routingWrite_.store(false, std::memory_order_release);
        }
        ovr.compare_exchange_strong(v, -1, std::memory_order_acq_rel); // keep a newer load's value
    };
    apply(ampUseNamOverride_, param::kAmpUseNam);
    for (size_t k = 0; k < pedalNamOnOverride_.size(); ++k)
        apply(pedalNamOnOverride_[k], param::kPedalNam[k].on);
    apply(cabSecOnOverride_, param::kCabSecOn);
    for (size_t i = 0; i < cabOnOverride_.size(); ++i)
        apply(cabOnOverride_[i], param::kCabSlots[i].on);
}

ModelKind modelKindFromGear(const juce::String& gear) noexcept {
    if (gear == gear::kPedal)  return ModelKind::Pedal;
    if (gear == gear::kAmpCab) return ModelKind::AmpCab;
    if (gear == gear::kCab)    return ModelKind::IR;
    return ModelKind::Amp;
}

void BuzzRigProcessor::CabSecListener::parameterChanged(const juce::String&, float) {
    // A change of cabSecOn that did not come from a loader or the offer is the user's (or the host's) decision:
    // the Cab is no longer "off because of an Amp+Cab capture", so a later Amp load must not switch it back on.
    if (! owner.routingWrite_.load(std::memory_order_acquire))
        owner.cabAutoOff_.store(false, std::memory_order_relaxed);
}

// Loader worker thread. The only place that decides what an Amp / Amp+Cab load does to the Cab section.
juce::String BuzzRigProcessor::applyCabRoutingForAmpLoad(ModelKind kind) {
    const int ovr = cabSecOnOverride_.load(std::memory_order_acquire);
    const bool cabOn = ovr >= 0 ? ovr != 0 : getRaw(param::kCabSecOn) >= 0.5f;
    if (kind == ModelKind::AmpCab) {
        if (! cabOn) {
            ampCabOfferPending_.store(false, std::memory_order_release);
            return "Amp+Cab capture, Cab section already off";
        }
        switch (getAmpCabChoice()) {
            case AmpCabChoice::DisableCab:
                cabAutoOff_.store(true, std::memory_order_relaxed);
                cabSecOnOverride_.store(0, std::memory_order_release);
                ampCabOfferPending_.store(false, std::memory_order_release);
                return "Amp+Cab capture: Cab section switched off";
            case AmpCabChoice::KeepCab:
                ampCabOfferPending_.store(false, std::memory_order_release);
                return "Amp+Cab capture: Cab section kept on";
            case AmpCabChoice::Ask:
            default:
                ampCabOfferPending_.store(true, std::memory_order_release);
                return "Amp+Cab capture: Cab section is still on, switch it off?";
        }
    }
    // Amp: leave the Cab as the user set it, except to undo our own earlier "Cab off" for an Amp+Cab capture.
    ampCabOfferPending_.store(false, std::memory_order_release);
    if (cabAutoOff_.exchange(false, std::memory_order_relaxed) && ! cabOn) {
        cabSecOnOverride_.store(1, std::memory_order_release);
        return "Cab section switched back on";
    }
    return {};
}

void BuzzRigProcessor::resolveAmpCabOffer(bool disableCab, bool remember) {
    if (remember)
        setAmpCabChoice(disableCab ? AmpCabChoice::DisableCab : AmpCabChoice::KeepCab);
    if (disableCab && getRaw(param::kCabSecOn) >= 0.5f) {
        if (auto* p = apvts_.getParameter(param::kCabSecOn)) {
            routingWrite_.store(true, std::memory_order_release);
            setAsGesture({{p, 0.0f}});
            routingWrite_.store(false, std::memory_order_release);
            cabAutoOff_.store(true, std::memory_order_relaxed);
        }
    }
    ampCabOfferPending_.store(false, std::memory_order_release);
    setStatusMessage(disableCab ? "Cab section switched off" : "Cab section kept on");
}

void BuzzRigProcessor::loadModelRoutedAsync(ModelKind kind, int slot, const juce::File& file, const juce::String& displayName,
                                            int toneId, int modelId, const juce::String& gear, bool selectOnSuccess,
                                            std::function<void(const juce::String&)> onDone) {
    switch (kind) {
        case ModelKind::Pedal:
            loadPedalNamFileAsync(file, displayName, toneId, modelId, std::move(onDone));
            break;
        case ModelKind::IR:
            loadCabIrFileAsync(std::clamp(slot, 0, DualCabIR::kNumSlots - 1), file, displayName, toneId, modelId, std::move(onDone));
            break;
        case ModelKind::Amp:
        case ModelKind::AmpCab: {
            const int ch = std::clamp(slot, 0, 3);
            const juce::String g = kind == ModelKind::AmpCab ? juce::String(gear::kAmpCab)
                                 : gear.isNotEmpty() ? gear : juce::String(gear::kAmp);
            loadNamFileAsync(ch, file, displayName, toneId, modelId, g,
                [this, ch, selectOnSuccess, onDone = std::move(onDone)](const juce::String& err) {
                    // Switch to the slot only once its model is in: a rejected file must not move the player to another sound.
                    if (err.isEmpty() && selectOnSuccess)
                        if (auto* chP = apvts_.getParameter(param::kAmpChannel))
                            setAsGesture({{chP, chP->convertTo0to1(static_cast<float>(ch))}});
                    if (onDone) onDone(err);
                });
            break;
        }
    }
}

void BuzzRigProcessor::loadNamFileAsync(int ampChannel,
                                             const juce::File& namFile,
                                             const juce::String& displayName,
                                             int toneId,
                                             int modelId,
                                             const juce::String& gear,
                                             std::function<void(const juce::String&)> onDone,
                                             bool applySideEffects) {
    setStatusMessage("Loading NAM: " + (displayName.isNotEmpty() ? displayName : namFile.getFileName()) + "...");
    // Registered here, not in the job: picks keep the order they were made in, and prepareToPlay() loads a pick the
    // pool has not reached yet. A state restore (no side effects) also reports the pick at once.
    const auto request = ampEngine_.requestNam(ampChannel, namFile, displayName, toneId, modelId, gear,
                                               /*announce*/ !applySideEffects);
    ++loadsInFlight_;
    loaderPool_.addJob([this, guard = loaderGuard_, ampChannel, namFile, displayName, gear, request, onDone, applySideEffects] {
        rememberFingerprint(namFile);
        bool superseded = false;
        auto err = ampEngine_.completeRequest(request, &superseded);
        juce::String cabNote;
        if (err.isEmpty() && !superseded && applySideEffects) { // a newer pick or a clear decides for itself
            // Apply side-effects atomically immediately so offline mode without MessageManager works.
            // ampUseNam=1; the Cab section is only touched by an Amp+Cab capture, and then per the user's choice.
            ampUseNamOverride_.store(1, std::memory_order_release);
            cabNote = applyCabRoutingForAmpLoad(modelKindFromGear(gear) == ModelKind::AmpCab ? ModelKind::AmpCab : ModelKind::Amp);
        }
        auto finish = [this, guard, ampChannel, displayName, namFile, err, superseded, onDone, cabNote] {
            const std::lock_guard<std::recursive_mutex> alive(guard->mutex);
            if (!guard->alive) return;
            --loadsInFlight_;
            ++missingRevision_;
            if (err.isEmpty()) {
                applyLoaderOverridesToParams();
                const char* chNames[4] = {"CLEAN", "RHYTHM", "LEAD", "BUZZ"};
                const auto name = displayName.isNotEmpty() ? displayName : namFile.getFileNameWithoutExtension();
                if (! superseded) // a newer pick or a clear: its own message stays
                    setStatusMessage("Loaded NAM into Amp " + juce::String(chNames[std::clamp(ampChannel, 0, 3)]) + ": " + name
                                 + (cabNote.isNotEmpty() ? " (" + cabNote + ")" : juce::String()));
            } else {
                setStatusMessage(err);
            }
            if (onDone) onDone(err);
        };
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            juce::MessageManager::callAsync(finish);
        else
            finish();
    });
}

namespace {
juce::String pedalNamTitle(int pedal) { return pedal > 0 ? "Pedal NAM " + juce::String(pedal + 1) : juce::String("Pedal NAM"); }
juce::String pedalSlotName(int pedal) { return pedal > 0 ? "PEDAL" + juce::String(pedal + 1) : juce::String("PEDAL"); } // in missing_
int pedalOfSlotName(const juce::String& slot) { return slot == "PEDAL" ? 0 : slot.getLastCharacter() - '1'; }

// Saved state: pedal 1 stays in PEDAL_NAM. PEDAL_CHAIN holds the rest and is written only if there is any: another order, or a file.
constexpr const char* kPedalChain = "PEDAL_CHAIN";
juce::String orderText(const NamAmpEngine::PedalOrder& order) { // the pedals as they play, 0 is the first one
    juce::StringArray t;
    for (int k : order) t.add(juce::String(k));
    return t.joinIntoString(",");
}
NamAmpEngine::PedalOrder orderFrom(const juce::XmlElement* chain) { // anything but a full order: as numbered
    NamAmpEngine::PedalOrder order{0, 1, 2, 3};
    if (chain == nullptr) return order;
    const auto read = juce::StringArray::fromTokens(chain->getStringAttribute("order"), ",", {});
    auto left = order;
    if (read.size() != static_cast<int>(order.size())) return order;
    for (int i = 0; i < read.size(); ++i) {
        const auto text = read[i].trim();
        const auto it = std::find_if(left.begin(), left.end(), [&text](int k) { return k >= 0 && text == juce::String(k); });
        if (it == left.end()) return {0, 1, 2, 3};
        order[static_cast<size_t>(i)] = std::exchange(*it, -1);
    }
    return order;
}
// fn(pedal, element) for every pedal the rig names a file of.
template <typename Rig, typename Fn>
void forEachPedalElement(Rig& rig, Fn&& fn) {
    if (auto* first = rig.getChildByName("PEDAL_NAM")) fn(0, *first);
    if (auto* chain = rig.getChildByName(kPedalChain))
        for (auto* e : chain->getChildIterator())
            if (const int k = e->getIntAttribute("index", -1); k > 0 && k < NamAmpEngine::kNumPedals && e->getStringAttribute("filePath").isNotEmpty())
                fn(k, *e);
}
} // namespace

void BuzzRigProcessor::loadPedalNamFileAsync(int pedal,
                                             const juce::File& namFile,
                                             const juce::String& displayName,
                                             int toneId,
                                             int modelId,
                                             std::function<void(const juce::String&)> onDone,
                                             bool applySideEffects) {
    const auto title = pedalNamTitle(pedal);
    setStatusMessage("Loading " + title + ": " + (displayName.isNotEmpty() ? displayName : namFile.getFileName()) + "...");
    const auto request = ampEngine_.requestPedal(pedal, namFile, displayName, toneId, modelId, /*announce*/ !applySideEffects);
    ++loadsInFlight_;
    loaderPool_.addJob([this, guard = loaderGuard_, pedal, title, namFile, displayName, request, onDone, applySideEffects] {
        rememberFingerprint(namFile);
        bool superseded = false;
        auto err = ampEngine_.completeRequest(request, &superseded);
        if (err.isEmpty() && !superseded && applySideEffects)
            pedalNamOnOverride_[static_cast<size_t>(pedal)].store(1, std::memory_order_release);
        auto finish = [this, guard, title, displayName, namFile, err, superseded, onDone] {
            const std::lock_guard<std::recursive_mutex> alive(guard->mutex);
            if (!guard->alive) return;
            --loadsInFlight_;
            ++missingRevision_;
            if (err.isEmpty()) {
                applyLoaderOverridesToParams();
                if (! superseded)
                    setStatusMessage("Loaded " + title + ": " + (displayName.isNotEmpty() ? displayName : namFile.getFileNameWithoutExtension()));
            } else {
                setStatusMessage(err);
            }
            if (onDone) onDone(err);
        };
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            juce::MessageManager::callAsync(finish);
        else
            finish();
    });
}

void BuzzRigProcessor::clearPedalNam(int pedal) {
    if (pedal < 0 || pedal >= NamAmpEngine::kNumPedals) return;
    ampEngine_.clearPedalModel(pedal);
    setMissing(pedalSlotName(pedal), nullptr);
    setStatusMessage("Cleared " + pedalNamTitle(pedal));
}

bool BuzzRigProcessor::setPedalNamOrder(const NamAmpEngine::PedalOrder& order) {
    if (order == ampEngine_.getPedalOrder()) return true;
    if (!ampEngine_.setPedalOrder(order)) return false;
    // No parameter: the host has to be told that the project has changed, and may put an undo point here.
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    return true;
}

bool BuzzRigProcessor::movePedalNam(int from, int to) {
    auto order = ampEngine_.getPedalOrder();
    const int last = NamAmpEngine::kNumPedals - 1;
    if (from < 0 || from > last || to < 0 || to > last) return false;
    const auto place = order.begin();
    if (from < to) std::rotate(place + from, place + from + 1, place + to + 1);
    else std::rotate(place + to, place + from, place + from + 1);
    return setPedalNamOrder(order);
}

// R93: any .nam goes into a pedal. gear_type as the NAM format has it: amp, pedal, pedal_amp, amp_cab, amp_pedal_cab, preamp, studio.
juce::String BuzzRigProcessor::getPedalNamHint(int pedal) const {
    const auto info = ampEngine_.getPedalInfo(pedal);
    if (!info.hasModel || info.fileGear.isEmpty() || info.fileGear.equalsIgnoreCase("pedal")) return {};
    return "This file is marked as " + info.fileGear.replaceCharacters("_-", "  ").toUpperCase() + ", not as a pedal";
}

void BuzzRigProcessor::clearNamSlot(int ampChannel) {
    ampEngine_.clearNamModel(ampChannel);
    setMissing("NAM" + juce::String(ampChannel), nullptr);
    const char* chNames[4] = {"CLEAN", "RHYTHM", "LEAD", "BUZZ"};
    setStatusMessage("Cleared NAM on Amp " + juce::String(chNames[std::clamp(ampChannel, 0, 3)]) + " (using Built-in Tube Amp)");
}

void BuzzRigProcessor::loadCabIrFileAsync(int cabIndex,
                                               const juce::File& irFile,
                                               const juce::String& displayName,
                                               int toneId,
                                               int modelId,
                                               std::function<void(const juce::String&)> onDone,
                                               bool applySideEffects,
                                               bool byProgram) {
    setStatusMessage("Loading IR: " + (displayName.isNotEmpty() ? displayName : irFile.getFileName()) + "...");
    // Registered here, not in the job: picks keep the order they were made in, and prepareToPlay() loads a pick the
    // pool has not reached yet. A state restore (no side effects) also reports the pick at once.
    const auto request = cabEngine_.requestCustomIR(cabIndex, irFile, displayName, toneId, modelId,
                                                    /*announce*/ !applySideEffects);
    const auto pick = startCabPick(cabIndex);
    ++loadsInFlight_;
    loaderPool_.addJob([this, guard = loaderGuard_, cabIndex, irFile, displayName, request, pick, onDone, applySideEffects, byProgram] {
        rememberFingerprint(irFile);
        bool superseded = false;
        auto err = cabEngine_.completeRequest(request, &superseded);
        if (err.isNotEmpty() && pick != 0 && (applySideEffects || cabIndex < DualCabIR::kNumCabs)) { // else CabSlotInfo::error has it
            const std::lock_guard<std::mutex> lock(filesMutex_);
            const auto i = static_cast<size_t>(cabIndex);
            if (cabPicks_[i] == pick) cabErrors_[i] = err;
        }
        if (err.isEmpty() && applySideEffects) {
            // Apply side-effects atomically immediately so offline mode without MessageManager works.
            const int on = byProgram ? kOnByProgram : 1;
            cabSecOnOverride_.store(on, std::memory_order_release);
            cabOnOverride_[static_cast<size_t>(cabIndex)].store(on, std::memory_order_release);
            cabAutoOff_.store(false, std::memory_order_relaxed);        // the user put a cabinet in: the Cab is wanted
            ampCabOfferPending_.store(false, std::memory_order_release); // and an open "switch the Cab off" offer is void
        }
        auto finish = [this, guard, cabIndex, displayName, irFile, err, superseded, onDone] {
            const std::lock_guard<std::recursive_mutex> alive(guard->mutex);
            if (!guard->alive) return;
            --loadsInFlight_;
            ++missingRevision_;
            if (err.isEmpty()) {
                applyLoaderOverridesToParams(); // cabSecOn=1, cabXOn=1 (set as overrides by the worker)
                const auto name = displayName.isNotEmpty() ? displayName : irFile.getFileNameWithoutExtension();
                if (! superseded) // a newer pick is in the slot: its own message stays
                    setStatusMessage("Loaded IR into Cab " + DualCabIR::getSlotName(cabIndex) + ": " + name);
            } else {
                setStatusMessage("Cab " + DualCabIR::getSlotName(cabIndex) + ": " + err);
            }
            if (onDone) onDone(err);
        };
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            juce::MessageManager::callAsync(finish);
        else
            finish();
    });
}

juce::uint32 BuzzRigProcessor::startCabPick(int cabIndex) {
    if (cabIndex < 0 || cabIndex >= DualCabIR::kNumSlots)
        return 0;
    const std::lock_guard<std::mutex> lock(filesMutex_);
    const auto i = static_cast<size_t>(cabIndex);
    cabErrors_[i].clear();
    return ++cabPicks_[i];
}

juce::String BuzzRigProcessor::getCabSlotError(int cabIndex) const {
    if (cabIndex < 0 || cabIndex >= DualCabIR::kNumSlots)
        return {};
    const auto info = cabEngine_.getSlotInfo(cabIndex);
    {
        const std::lock_guard<std::mutex> lock(filesMutex_);
        if (const auto& failed = cabErrors_[static_cast<size_t>(cabIndex)]; failed.isNotEmpty())
            return failed;
    }
    if (const auto lost = missingElement("CAB" + juce::String(cabIndex)); lost != nullptr && !info.isCustomIr)
        return "IR file does not exist: " + lost->getStringAttribute("filePath");
    return info.error;
}

void BuzzRigProcessor::loadBuiltinCab(int cabIndex, int builtinPresetIndex) {
    startCabPick(cabIndex);
    cabEngine_.loadBuiltinIR(cabIndex, builtinPresetIndex);
    setMissing("CAB" + juce::String(cabIndex), nullptr);
    setStatusMessage("Cab " + DualCabIR::getSlotName(cabIndex) + " -> " + DualCabIR::getBuiltinName(builtinPresetIndex));
}

void BuzzRigProcessor::selectCabPreset(int cabIndex, int presetIndex) {
    if (presetIndex == 3) {
        const auto info = cabEngine_.getSlotInfo(cabIndex);
        if (info.lastCustomIrPath.isNotEmpty() && juce::File(info.lastCustomIrPath).existsAsFile()) {
            loadCabIrFileAsync(cabIndex, juce::File(info.lastCustomIrPath),
                               info.lastCustomIrName, info.lastCustomToneId, info.lastCustomModelId);
            return;
        }
    }
    loadBuiltinCab(cabIndex, presetIndex);
}

void BuzzRigProcessor::clearCustomCabIr(int cabIndex) {
    startCabPick(cabIndex);
    cabEngine_.clearCustomIR(cabIndex);
    setMissing("CAB" + juce::String(cabIndex), nullptr);
    setStatusMessage("Cleared Custom IR on Cab " + DualCabIR::getSlotName(cabIndex)
                     + (cabIndex < DualCabIR::kNumCabs ? " (using the built-in BUZZ 4x12)" : ""));
}

// ============================================================================
// 11-cab-align, 11-mir-align6 (message thread)
// ============================================================================

BuzzRigProcessor::CabAlignKey BuzzRigProcessor::cabAlignKey() const { return cabAlignKey(readCabParams()); }

BuzzRigProcessor::CabAlignKey BuzzRigProcessor::cabAlignKey(const DualCabIR::SlotParams& slots) const {
    CabAlignKey key{{}, {}, rigEpoch_.load(), getAbStatus().active};
    for (size_t i = 0; i < key.ir.size(); ++i) {
        key.ir[i] = cabEngine_.getIrRevision(static_cast<int>(i));
        if (cabEngine_.irFollowsKnobs(static_cast<int>(i)))
            key.knobs[i] = {slots[i].micPos, slots[i].micDist};
    }
    return key;
}

BuzzRigProcessor::CabAlignValues BuzzRigProcessor::readCabAlignValues() const {
    CabAlignValues v;
    for (size_t i = 0; i < v.delay.size(); ++i) {
        v.delay[i] = apvts_.getRawParameterValue(param::kCabSlots[i].delay)->load();
        v.phase[i] = apvts_.getRawParameterValue(param::kCabSlots[i].phase)->load();
    }
    return v;
}

bool BuzzRigProcessor::stillTrue(const CabAlignMark& mark) const {
    const auto key = cabAlignKey();
    const auto now = readCabAlignValues();
    bool same = key.rig == mark.key.rig && key.side == mark.key.side;
    for (size_t i = 0; i < mark.slots.size(); ++i)
        same = same && (!mark.slots[i] || (key.ir[i] == mark.key.ir[i] && key.knobs[i] == mark.key.knobs[i]
                                           && juce::exactlyEqual(now.delay[i], mark.values.delay[i])
                                           && juce::exactlyEqual(now.phase[i], mark.values.phase[i])));
    return same;
}

BuzzRigProcessor::CabLevelMark BuzzRigProcessor::readCabLevelMark() const {
    const auto slots = readCabParams();
    CabLevelMark mark{cabAlignKey(slots), getPlayingCabSlots(), {}, {}};
    for (size_t i = 0; i < slots.size(); ++i) {
        mark.level[i] = slots[i].levelDb;
        mark.tone[i] = {slots[i].hpfHz, slots[i].lpfHz, slots[i].micPos, slots[i].micDist};
    }
    return mark;
}

bool BuzzRigProcessor::sameCabLevels(const CabLevelMark& mark, const CabLevelMark& now, bool withTone) {
    bool same = now.key.rig == mark.key.rig && now.key.side == mark.key.side && (!withTone || now.slots == mark.slots);
    for (size_t i = 0; i < mark.slots.size(); ++i)
        same = same && (!mark.slots[i] || (now.key.ir[i] == mark.key.ir[i] && juce::exactlyEqual(now.level[i], mark.level[i])
                                           && (!withTone || now.tone[i] == mark.tone[i])));
    return same;
}

void BuzzRigProcessor::pollCabAlignment() {
    using S = CabAlign::State;
    if ((cabAlign_.state == S::Idle && !cabAlignUndo_ && cabLevels_.state == S::Idle && !cabLevelUndo_) || !juce::MessageManager::existsAndIsCurrentThread())
        return;
    const auto levels = readCabLevelMark();
    if (cabLevelUndo_ && !sameCabLevels(cabLevelUndo_->after, levels, false))
        cabLevelUndo_.reset();
    if (cabLevels_.state != S::Idle && !sameCabLevels(cabLevelMark_, levels, true))
        cabLevels_ = {};
    if (cabAlignUndo_ && !stillTrue(cabAlignUndo_->after))
        cabAlignUndo_.reset();
    if (cabAlign_.state == S::Applied) {
        if (!cabAlignUndo_) cabAlign_ = {}; // someone went on from there
    } else if (cabAlign_.state != S::Idle && cabAlign_.state != S::Outdated
               && (!stillTrue(cabAlignMark_) || getPlayingCabSlots() != cabAlignMark_.slots)) {
        const bool lost = cabAlign_.state == S::Suggested;
        cabAlign_ = {};
        if (lost) cabAlign_.state = S::Outdated;
    }
}

BuzzRigProcessor::CabAlign BuzzRigProcessor::getCabAlignment() {
    pollCabAlignment();
    auto out = cabAlign_;
    out.canUndo = cabAlignUndo_ || cabLevelUndo_;
    out.undoLevels = cabLevelUndo_ && (cabLevelsNewer_ || !cabAlignUndo_);
    out.alreadySet = out.state == CabAlign::State::Suggested;
    const auto now = readCabAlignValues();
    for (size_t i = 0; i < out.slots.size(); ++i)
        if (const auto& s = out.slots[i]; s.fits())
            out.alreadySet = out.alreadySet && juce::exactlyEqual(now.delay[i], s.delayMs) && (now.phase[i] >= 0.5f) == s.inverted;
    return out;
}

void BuzzRigProcessor::setCabAlignReference(int slot) {
    if (std::exchange(cabAlignChoice_, juce::jlimit(kCabAlignAuto, DualCabIR::kNumSlots - 1, slot)) == slot) return;
    cabLevels_ = {};
    if (cabAlign_.state == CabAlign::State::Applied) return; // UNDO still belongs to it
    const bool lost = cabAlign_.state == CabAlign::State::Suggested;
    cabAlign_ = {};
    if (lost) cabAlign_.state = CabAlign::State::Outdated;
}

BuzzRigProcessor::CabAlign::State BuzzRigProcessor::readPlayingIrs(const CabAlignKey& key, const DualCabIR::SlotMask& plays, CabIrs& out) {
    using S = CabAlign::State;
    const auto loading = [this] {
        bool any = getAbStatus().busy;
        for (int i = 0; i < DualCabIR::kNumSlots; ++i) any = any || cabEngine_.isLoadPending(i);
        return any;
    };
    if (loading()) return S::Busy;
    if (std::count(plays.begin(), plays.end(), true) < 2) return S::TooFew;
    out.reference = cabAlignChoice_ != kCabAlignAuto ? cabAlignChoice_ : static_cast<int>(std::find(plays.begin(), plays.end(), true) - plays.begin());
    if (!plays[static_cast<size_t>(out.reference)]) return S::ReferenceOff;
    for (size_t i = 0; i < plays.size(); ++i) {
        if (!plays[i]) continue;
        double own = 0.0;
        if (!cabEngine_.getConvolvedIr(static_cast<int>(i), out.ir[i], own, key.knobs[i][0], key.knobs[i][1])
            || (out.rate > 0.0 && !juce::exactlyEqual(own, out.rate))) return S::Busy;
        out.rate = own;
    }
    // A loader thread or prepareToPlay() may have come in between.
    if (loading()) return S::Busy;
    return cabAlignKey() != key ? S::Outdated : S::Idle;
}

void BuzzRigProcessor::measureCabAlignment() {
    using S = CabAlign::State;
    publishPendingValues(); // an IR that has just arrived also switches its cab on
    pollCabAlignment();
    cabAlign_ = {};
    cabLevels_ = {};
    const auto plays = getPlayingCabSlots();
    cabAlignMark_ = {cabAlignKey(), plays, readCabAlignValues()};
    const auto finish = [this](S state) { cabAlign_.state = state; };
    CabIrs irs;
    if (const auto fault = readPlayingIrs(cabAlignMark_.key, plays, irs); fault != S::Idle) return finish(fault);
    const int ref = irs.reference;
    std::vector<IrMulti::Slot> slots(plays.size()); // a slot that does not play stays empty
    std::vector<double> longest(plays.size());
    for (size_t i = 0; i < plays.size(); ++i) {
        longest[i] = apvts_.getParameterRange(param::kCabSlots[i].delay).end;
        if (plays[i]) slots[i] = {irs.ir[i].getArrayOfReadPointers(), irs.ir[i].getNumChannels(), irs.ir[i].getNumSamples()};
    }

    const auto result = IrMulti::analyse(slots, ref, irs.rate, longest);
    if (result.empty()) return finish(S::Unsure);
    const bool refPhase = cabAlignMark_.values.phase[static_cast<size_t>(ref)] >= 0.5f;
    int fits = 0;
    for (size_t i = 0; i < result.size(); ++i) {
        const auto* prm = apvts_.getParameter(param::kCabSlots[i].delay);
        const auto& r = result[i];
        cabAlign_.slots[i] = {plays[i], r.reason, prm->convertFrom0to1(prm->convertTo0to1(static_cast<float>(r.delayMs))), refPhase != r.invert,
                              static_cast<float>(r.confidence())};
        fits += cabAlign_.slots[i].fits() ? 1 : 0;
    }
    cabAlign_.reference = ref;
    finish(fits >= 2 ? S::Suggested : S::Unsure);
    if (getCabAlignment().alreadySet) {
        cabAligned_ = cabAlignMark_;
        for (size_t i = 0; i < plays.size(); ++i) cabAligned_->slots[i] = cabAlign_.slots[i].fits();
    }
}

void BuzzRigProcessor::applyCabAlignment() {
    publishPendingValues();
    pollCabAlignment();
    if (cabAlign_.state != CabAlign::State::Suggested || getAbStatus().busy)
        return;
    CabAlignUndo undo;
    std::vector<ParamValue> values;
    juce::StringArray names;
    for (size_t i = 0; i < cabAlign_.slots.size(); ++i) {
        const auto& s = cabAlign_.slots[i];
        if (!s.fits()) continue;
        auto* delay = apvts_.getParameter(param::kCabSlots[i].delay);
        auto* phase = apvts_.getParameter(param::kCabSlots[i].phase);
        undo.before[i] = {delay->getValue(), phase->getValue()};
        undo.after.slots[i] = true;
        values.push_back({delay, delay->convertTo0to1(s.delayMs)});
        values.push_back({phase, s.inverted ? 1.0f : 0.0f});
        names.add(DualCabIR::getSlotName(static_cast<int>(i)));
    }
    setAsGesture(values);
    undo.after.key = cabAlignMark_.key;
    undo.after.values = readCabAlignValues();
    cabAlignUndo_ = undo;
    cabAligned_ = undo.after;
    cabAlign_.state = CabAlign::State::Applied;
    cabLevels_ = {};
    cabLevelsNewer_ = false;
    setStatusMessage("Cab " + names.joinIntoString(", ") + " aligned");
}

bool BuzzRigProcessor::areCabSlotsAligned() const {
    const auto plays = getPlayingCabSlots();
    if (std::count(plays.begin(), plays.end(), true) < 2) return true;
    if (!cabAligned_) return false;
    auto mark = *cabAligned_;
    for (size_t i = 0; i < plays.size(); ++i) {
        if (plays[i] && !mark.slots[i]) return false;
        mark.slots[i] = plays[i]; // the others may change
    }
    return stillTrue(mark);
}

void BuzzRigProcessor::undoCabAlignment() {
    publishPendingValues();
    pollCabAlignment();
    if (getAbStatus().busy)
        return;
    if (cabLevelUndo_ && (cabLevelsNewer_ || !cabAlignUndo_)) {
        const auto undo = *cabLevelUndo_;
        cabLevelUndo_.reset();
        std::vector<ParamValue> values;
        for (size_t i = 0; i < undo.before.size(); ++i)
            if (undo.after.slots[i]) values.push_back({apvts_.getParameter(param::kCabSlots[i].level), undo.before[i]});
        setAsGesture(values);
        cabLevels_ = {};
        cabLevels_.state = CabAlign::State::Undone;
        cabLevelMark_ = readCabLevelMark();
        setStatusMessage("Cab levels are back");
        return;
    }
    if (!cabAlignUndo_)
        return;
    const auto undo = *cabAlignUndo_;
    cabAlignUndo_.reset();
    std::vector<ParamValue> values;
    for (size_t i = 0; i < undo.before.size(); ++i)
        if (undo.after.slots[i]) {
            values.push_back({apvts_.getParameter(param::kCabSlots[i].delay), undo.before[i][0]});
            values.push_back({apvts_.getParameter(param::kCabSlots[i].phase), undo.before[i][1]});
        }
    setAsGesture(values);
    cabAlign_ = {};
    cabLevels_ = {};
    cabAlign_.state = CabAlign::State::Undone;
    cabAlignMark_ = {cabAlignKey(), getPlayingCabSlots(), readCabAlignValues()};
    setStatusMessage("Cab alignment undone");
}

BuzzRigProcessor::CabLevels BuzzRigProcessor::getCabLevels() {
    pollCabAlignment();
    return cabLevels_;
}

void BuzzRigProcessor::matchCabLevels() {
    using S = CabAlign::State;
    publishPendingValues();
    pollCabAlignment();
    cabLevels_ = {};
    cabLevelMark_ = readCabLevelMark();
    const auto finish = [this](S state) { cabLevels_.state = state; };
    const auto& plays = cabLevelMark_.slots;
    CabIrs irs;
    if (const auto fault = readPlayingIrs(cabLevelMark_.key, plays, irs); fault != S::Idle) return finish(fault == S::Outdated ? S::Busy : fault);

    // The knobs of a slot, heard through a cabinet module of its own with the same built-in IR everywhere: the filters of A and B
    // (slot 0) and of C..F (slot 2) against a slot 2 that is wide open. So they are always the filters of the sound.
    constexpr int kBlock = 4096;
    DualCabIR probe;
    probe.loadBuiltinIR(0, 3);
    probe.loadBuiltinIR(2, 3);
    probe.prepare(irs.rate, kBlock);
    juce::AudioBuffer<float> tap(1, kBlock * static_cast<int>(std::ceil(0.25 * irs.rate / kBlock)));
    int longest = tap.getNumSamples();
    for (const auto& ir : irs.ir) longest = std::max(longest, ir.getNumSamples());
    const int order = juce::roundToInt(std::log2(juce::nextPowerOfTwo(longest)));
    const auto through = [&](size_t slot, CabChannelParams knobs) {
        DualCabIR::SlotParams all;
        for (auto& p : all) p.enabled = false;
        knobs.enabled = true;
        knobs.mute = knobs.solo = knobs.phaseInvert = false;
        knobs.levelDb = knobs.pan = knobs.delayMs = 0.0f;
        all[slot] = knobs;
        tap.clear();
        tap.setSample(0, 0, 1.0f);
        probe.reset();
        for (int at = 0; at < tap.getNumSamples(); at += kBlock) {
            float* data = tap.getWritePointer(0, at);
            juce::AudioBuffer<float> block(&data, 1, kBlock);
            probe.process(block, all, true);
        }
        return cabloudness::powerSpectrum(tap, order);
    };
    CabChannelParams open;
    open.hpfHz = 20.0f;
    open.lpfHz = 20000.0f;
    const auto wide = through(2, open);
    auto guitar = cabTap_.guitar();
    cabLevels_.heard = static_cast<bool>(guitar);
    if (!guitar) guitar = cabloudness::meanGuitar;
    std::array<double, DualCabIR::kNumSlots> loud{};
    for (size_t i = 0; i < plays.size(); ++i) {
        if (!plays[i]) continue;
        if (i < DualCabIR::kNumCabs) probe.voiceAs(0, cabEngine_, static_cast<int>(i)); // Distance depends on its IR
        CabChannelParams knobs; // those of the mark: the same snapshot the IR was read with
        knobs.hpfHz = cabLevelMark_.tone[i][0];
        knobs.lpfHz = cabLevelMark_.tone[i][1];
        knobs.micPos = cabLevelMark_.tone[i][2];
        knobs.micDist = cabLevelMark_.tone[i][3];
        const auto tone = through(i < DualCabIR::kNumCabs ? 0 : 2, knobs);
        loud[i] = cabloudness::loudnessDb(cabloudness::powerSpectrum(irs.ir[i], order), [&](size_t k) { return tone[k] / std::max(wide[k], 1.0e-30); }, guitar, irs.rate);
        if (!std::isfinite(loud[i])) return finish(S::Unsure); // silent or damaged
    }

    const auto& range = apvts_.getParameterRange(param::kCabSlots[0].level);
    const auto ref = static_cast<size_t>(irs.reference);
    std::array<double, DualCabIR::kNumSlots> want{};
    double lo = cabLevelMark_.level[ref], hi = lo;
    for (size_t i = 0; i < plays.size(); ++i) {
        if (!plays[i]) continue;
        want[i] = cabLevelMark_.level[ref] + loud[ref] - loud[i];
        lo = std::min(lo, want[i]);
        hi = std::max(hi, want[i]);
    }
    if (hi - lo > range.end - range.start) return finish(S::Unsure);
    const double shift = hi > range.end ? range.end - hi : lo < range.start ? range.start - lo : 0.0;

    CabLevelUndo undo;
    std::vector<ParamValue> values;
    for (size_t i = 0; i < plays.size(); ++i) {
        if (!plays[i]) continue;
        auto* level = apvts_.getParameter(param::kCabSlots[i].level);
        const float to = level->convertTo0to1(static_cast<float>(want[i] + shift));
        undo.before[i] = level->getValue();
        auto& shown = cabLevels_.slots[i] = {true, cabLevelMark_.level[i], level->convertFrom0to1(to)};
        if (std::abs(shown.afterDb - shown.beforeDb) > 0.5f * range.interval) values.push_back({level, to});
        else shown.afterDb = shown.beforeDb; // stays to the bit
    }
    cabLevels_.reference = irs.reference;
    cabLevels_.groupDb = static_cast<float>(shift);
    cabLevels_.alreadySet = values.empty();
    if (!values.empty()) {
        setAsGesture(values);
        cabLevelMark_ = undo.after = readCabLevelMark();
        cabLevelUndo_ = undo;
        cabLevelsNewer_ = true;
        setStatusMessage("Cab levels matched");
    }
    finish(S::Applied);
}

// ============================================================================
// Factory Presets (BuzzRig)
// ============================================================================

int BuzzRigProcessor::getNumPrograms() {
    return getFactoryPresetNames().size();
}

const juce::String BuzzRigProcessor::getProgramName(int index) {
    auto names = getFactoryPresetNames();
    return (index >= 0 && index < names.size()) ? names[index] : juce::String();
}

void BuzzRigProcessor::setCurrentProgram(int index) {
    if (index < 0 || index >= getNumPrograms())
        return;
    const auto& program = factoryPrograms()[static_cast<size_t>(index)];
    live_.invalidate();
    ++programWrites_; // the audio thread plays silence until the last value is in
    ++learnEpoch_; // 23-autogain: a preset discards a running LEARN
    ++rigEpoch_;
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        presetBase_[static_cast<size_t>(abActive_)].reset();
    }
    currentProgram_.store(index, std::memory_order_relaxed);
    midiLearn_.dropPendingValues(); // the preset wins over values not published yet: of a CC, of the pedal, of a loader
    midiWow_.store(-1.0f, std::memory_order_release);
    for (auto* pending : {&ampUseNamOverride_, &cabSecOnOverride_})
        pending->store(-1, std::memory_order_release);
    for (auto& pending : pedalNamOnOverride_)
        pending.store(-1, std::memory_order_release);
    for (auto& pending : cabOnOverride_)
        pending.store(-1, std::memory_order_release);

    // What is right already is not sent to the host again.
    for (const auto& [p, normalised] : programTargets(index))
        if (!juce::exactlyEqual(p->convertFrom0to1(normalised), apvts_.getRawParameterValue(p->getParameterID())->load()))
            p->setValueNotifyingHost(normalised);
    setProgramCab(0, program.cabA, program.userModels);
    setProgramCab(1, program.cabB, program.userModels);

    pendingPostFxReset_.store(true, std::memory_order_release);
    ++programEpoch_;
    --programWrites_;
}

BuzzRigProcessor::ProgramTargets BuzzRigProcessor::programTargets(int index) const {
    const auto& program = factoryPrograms()[static_cast<size_t>(index)];
    ProgramTargets targets;
    std::map<juce::String, float> own;
    for (const auto* values : {&kProgramCommon, &program.values})
        for (const auto& [id, val] : *values) own[id] = val;
    const auto trim = [](size_t channel) { return NamAmpEngine::kBuiltinTrimDb[channel]; };
    own[param::kAmpOutput] = trim(2) - trim(static_cast<size_t>(own.at(param::kAmpChannel))) + program.levelDb;
    for (auto* base : getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(base)) {
            const auto& id = p->getParameterID();
            if (std::any_of(std::begin(kAbSharedParams), std::end(kAbSharedParams), [&id](const char* s) { return id == s; }))
                continue;
            const auto it = own.find(id);
            // The same rounding for a default and for a value of the table.
            targets.push_back({p, p->convertTo0to1(it != own.end() ? it->second : p->convertFrom0to1(p->getDefaultValue()))});
        }
    return targets;
}

BuzzRigProcessor::ProgramStatus BuzzRigProcessor::getProgramStatus() {
    ProgramStatus status{currentProgram_.load(std::memory_order_relaxed), false, rigEpoch_.load()};
    if (status.index < 0)
        return status;
    if (programTargetsOf_ != status.index) {
        programTargets_ = programTargets(status.index);
        programTargetsOf_ = status.index;
    }
    // Far below one step of any knob, above the rounding of a value that went through the text of a saved state.
    status.modified = std::any_of(programTargets_.begin(), programTargets_.end(), [](const auto& t) {
        return std::abs(t.first->getValue() - t.first->convertTo0to1(t.first->convertFrom0to1(t.second))) > 1.0e-5f;
    });
    const auto& program = factoryPrograms()[static_cast<size_t>(status.index)];
    for (int cab = 0; cab < DualCabIR::kNumCabs && !status.modified; ++cab) {
        const auto info = cabEngine_.getSlotInfo(cab);
        const bool same = info.isCustomIr || missingElement("CAB" + juce::String(cab)) != nullptr ? program.userModels : info.builtinPreset == (cab == 0 ? program.cabA : program.cabB);
        status.modified = !same && !cabEngine_.isLoadPending(cab);
    }
    return status;
}

// The IR of the user stays remembered in the slot (item 4 of the CAB list brings it back).
void BuzzRigProcessor::setProgramCab(int cabIndex, int builtinPresetIndex, bool preferUserIr) {
    const auto info = cabEngine_.getSlotInfo(cabIndex);
    const bool settled = !cabEngine_.isLoadPending(cabIndex);
    if (preferUserIr) {
        if ((info.isCustomIr && info.error.isEmpty()) || missingElement("CAB" + juce::String(cabIndex)) != nullptr)
            return;
        if (const juce::File ir(info.lastCustomIrPath); info.lastCustomIrPath.isNotEmpty() && ir.existsAsFile()) {
            loadCabIrFileAsync(cabIndex, ir, info.lastCustomIrName, info.lastCustomToneId, info.lastCustomModelId, {},
                               /*applySideEffects*/ true, /*byProgram*/ true);
            return;
        }
    }
    if (!settled || info.isCustomIr || info.builtinPreset != builtinPresetIndex)
        cabEngine_.loadBuiltinIR(cabIndex, builtinPresetIndex);
    startCabPick(cabIndex);
    setMissing("CAB" + juce::String(cabIndex), nullptr);
}

// ============================================================================
// Per-user settings (05-amp-cab-global)
// ============================================================================

juce::File BuzzRigProcessor::defaultUserSettingsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("BuzzOuter/BuzzRig/settings.json");
}

AmpCabChoice BuzzRigProcessor::getAmpCabChoiceForNewProjects() const {
    return ampCabChoiceFromName(readSettings(userSettingsFile_).getProperty(kAmpCabChoiceKey, {}).toString());
}

bool BuzzRigProcessor::saveAmpCabChoiceForNewProjects() {
    const bool saved = writeAmpCabChoiceSetting();
    setStatusMessage(saved ? "Amp + Cab choice saved for new projects" : "Could not save the choice for new projects");
    return saved;
}

bool BuzzRigProcessor::writeAmpCabChoiceSetting() const {
    if (!hasUserSettings() || userSettingsFile_.getParentDirectory().createDirectory().failed())
        return false;
    auto settings = readSettings(userSettingsFile_);
    if (settings.getDynamicObject() == nullptr)
        settings = juce::var(new juce::DynamicObject());
    settings.getDynamicObject()->setProperty(kAmpCabChoiceKey, ampCabChoiceName(getAmpCabChoice()));
    // Temporary file + rename: another instance or process never reads a half-written file.
    const juce::TemporaryFile temp(userSettingsFile_);
    return temp.getFile().appendText(juce::JSON::toString(settings), false, false, "\n")
        && temp.overwriteTargetFileWithTemporary();
}

std::vector<int> BuzzRigProcessor::getFavoritePrograms() const {
    std::vector<int> out;
    const auto settings = readSettings(userSettingsFile_);
    const auto favVar = settings.getProperty(kFavoriteProgramsKey, {});
    if (!favVar.isArray())
        return out;
    const auto& programs = factoryPrograms();
    for (const auto& item : *favVar.getArray()) {
        const auto name = item.toString();
        for (size_t i = 0; i < programs.size(); ++i) {
            if (name == programs[i].name) {
                const int idx = static_cast<int>(i);
                if (std::find(out.begin(), out.end(), idx) == out.end())
                    out.push_back(idx);
                break;
            }
        }
    }
    return out;
}

bool BuzzRigProcessor::isProgramFavorite(int index) const {
    const auto& programs = factoryPrograms();
    if (index < 0 || index >= static_cast<int>(programs.size()))
        return false;
    const auto favs = getFavoritePrograms();
    return std::find(favs.begin(), favs.end(), index) != favs.end();
}

bool BuzzRigProcessor::setProgramFavorite(int index, bool favorite) {
    const auto& programs = factoryPrograms();
    if (index < 0 || index >= static_cast<int>(programs.size()))
        return false;
    if (!hasUserSettings() || userSettingsFile_.getParentDirectory().createDirectory().failed())
        return false;
    auto settings = readSettings(userSettingsFile_);
    if (settings.getDynamicObject() == nullptr)
        settings = juce::var(new juce::DynamicObject());
    auto favs = getFavoritePrograms();
    const auto it = std::find(favs.begin(), favs.end(), index);
    if (favorite && it == favs.end())
        favs.push_back(index);
    else if (!favorite && it != favs.end())
        favs.erase(it);
    juce::Array<juce::var> arr;
    for (int idx : favs)
        arr.add(juce::var(juce::String(programs[static_cast<size_t>(idx)].name)));
    settings.getDynamicObject()->setProperty(kFavoriteProgramsKey, juce::var(arr));
    const juce::TemporaryFile temp(userSettingsFile_);
    return temp.getFile().appendText(juce::JSON::toString(settings), false, false, "\n")
        && temp.overwriteTargetFileWithTemporary();
}

std::vector<int> BuzzRigProcessor::filterPrograms(const juce::String& query, int groupFilter, bool favoritesOnly) const {
    std::vector<int> out;
    const auto& programs = factoryPrograms();
    const auto q = query.trim().toLowerCase();
    const auto favs = favoritesOnly ? getFavoritePrograms() : std::vector<int>{};
    for (size_t i = 0; i < programs.size(); ++i) {
        const auto& prog = programs[i];
        if (groupFilter >= 0 && static_cast<int>(prog.group) != groupFilter)
            continue;
        if (favoritesOnly && std::find(favs.begin(), favs.end(), static_cast<int>(i)) == favs.end())
            continue;
        if (q.isNotEmpty()) {
            const juce::String name = juce::String(prog.name).toLowerCase();
            const juce::String groupName = getProgramGroupName(prog.group).toLowerCase();
            if (!name.contains(q) && !groupName.contains(q))
                continue;
        }
        out.push_back(static_cast<int>(i));
    }
    return out;
}

// ============================================================================
// State Persistence (Parameters + Loaded NAM & IR Paths/Metadata)
// ============================================================================

namespace {
constexpr const char* kProgramAttribute = "program"; // 24-program-state
int programOf(const juce::XmlElement& rig) { // -1: none, or one this build does not have
    const auto text = rig.getStringAttribute(kProgramAttribute);
    const int index = text.isNotEmpty() && text.length() < 6 && text.containsOnly("0123456789") ? text.getIntValue() : -1;
    return index < static_cast<int>(factoryPrograms().size()) ? index : -1;
}
} // namespace

// 24-relink
namespace {
constexpr const char* kMissingAttribute = "missing"; // the file was not there when this was saved
constexpr const char* kShaAttribute = "sha256";
constexpr const char* kSizeAttribute = "fileSize";
FileFingerprint fingerprintOf(const juce::XmlElement& e) {
    return {e.getStringAttribute(kShaAttribute), e.getStringAttribute(kSizeAttribute).getLargeIntValue()};
}
void putFingerprint(juce::XmlElement& e, const FileFingerprint& f) {
    if (!f.known()) return;
    e.setAttribute(kShaAttribute, f.sha256);
    e.setAttribute(kSizeAttribute, juce::String(f.size));
}
// Every reference to a file in a rig: (is an IR, slot as in missing_, shown place, element).
template <typename Fn>
void forEachReference(juce::XmlElement& rig, Fn&& fn) {
    static constexpr const char* kChannels[4] = {"CLEAN", "RHYTHM", "LEAD", "BUZZ"};
    if (auto* nam = rig.getChildByName("NAM_SLOTS"))
        for (auto* e : nam->getChildIterator())
            if (const int ch = e->getIntAttribute("channel", -1); ch >= 0 && ch < NamAmpEngine::kNumChannels && e->getBoolAttribute("hasModel"))
                fn(false, "NAM" + juce::String(ch), juce::String("AMP ") + kChannels[ch], *e);
    forEachPedalElement(rig, [&fn](int k, juce::XmlElement& e) {
        fn(false, pedalSlotName(k), k > 0 ? "PEDAL " + juce::String(k + 1) : juce::String("PEDAL"), e);
    });
    if (auto* cab = rig.getChildByName("CAB_SLOTS"))
        for (auto* e : cab->getChildIterator())
            if (const int i = e->getIntAttribute("index", -1); i >= 0 && i < DualCabIR::kNumSlots && e->getBoolAttribute("isCustomIr"))
                fn(true, "CAB" + juce::String(i), "CAB " + DualCabIR::getSlotName(i), *e);
}
bool fileIsThere(const juce::String& path) { return juce::File::isAbsolutePath(path) && juce::File(path).existsAsFile(); }
} // namespace

std::unique_ptr<juce::XmlElement> BuzzRigProcessor::missingElement(const juce::String& slot) const {
    const std::lock_guard<std::mutex> lock(filesMutex_);
    const auto it = missing_.find(slot);
    return it == missing_.end() ? nullptr : std::make_unique<juce::XmlElement>(*it->second);
}

void BuzzRigProcessor::setMissing(const juce::String& slot, const juce::XmlElement* element) {
    {
        const std::lock_guard<std::mutex> lock(filesMutex_);
        if (element == nullptr) {
            if (missing_.erase(slot) == 0) return;
        } else {
            auto copy = std::make_unique<juce::XmlElement>(*element);
            copy->setAttribute(kMissingAttribute, true);
            missing_[slot] = std::move(copy);
        }
    }
    ++missingRevision_;
}

void BuzzRigProcessor::rememberFingerprint(const juce::File& file) {
    const auto f = FileFingerprint::of(file);
    if (!f.known()) return;
    const std::lock_guard<std::mutex> lock(filesMutex_);
    fingerprints_[file.getFullPathName()] = f;
}

void BuzzRigProcessor::writeFingerprint(juce::XmlElement& element) const {
    const std::lock_guard<std::mutex> lock(filesMutex_);
    if (const auto it = fingerprints_.find(element.getStringAttribute("filePath")); it != fingerprints_.end())
        putFingerprint(element, it->second);
}

std::vector<MissingFile> BuzzRigProcessor::getMissingFiles() {
    std::vector<MissingFile> out;
    std::unique_ptr<juce::XmlElement> other;
    int active = 0;
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        if (abOther_ != nullptr) other = std::make_unique<juce::XmlElement>(*abOther_);
        active = abActive_;
    }
    auto collect = [&](juce::XmlElement& rig, int side, bool live) {
        forEachReference(rig, [&](bool ir, const juce::String&, const juce::String& place, juce::XmlElement& e) {
            const auto path = e.getStringAttribute("filePath");
            // A playing slot without the mark has its model loaded, wherever the file is now.
            if (live ? !e.getBoolAttribute(kMissingAttribute) : fileIsThere(path)) return;
            MissingFile m{ir, e.getStringAttribute("displayName"), path, {}, fingerprintOf(e)};
            if (m.name.isEmpty()) m.name = m.fileName();
            auto it = std::find_if(out.begin(), out.end(), [&m](const MissingFile& o) { return o.sameFile(m); });
            if (it == out.end()) it = out.insert(out.end(), std::move(m));
            it->places.add(other != nullptr ? juce::String(side == 0 ? "RIG A " : "RIG B ") + place : place);
        });
    };
    const auto live = createRigXml(false);
    collect(*live, active, true);
    if (other != nullptr) collect(*other, 1 - active, false);
    return out;
}

void BuzzRigProcessor::startRelink(const juce::File& source, const std::vector<MissingFile>& wanted) {
    cancelRelink();
    if (wanted.empty() || !source.exists()) return;
    relink_.searching = true;
    relink_.message = source.isDirectory() ? "Searching " + source.getFileName() + "..." : "Checking " + source.getFileName() + "...";
    relinkSearch_ = std::make_shared<RelinkSearch>();
    relinkPool_.addJob([search = relinkSearch_, source, wanted] { search->run(source, wanted); });
}

void BuzzRigProcessor::cancelRelink() {
    if (relinkSearch_ != nullptr) relinkSearch_->cancel = true;
    relinkSearch_.reset();
    relink_ = {};
}

void BuzzRigProcessor::pollRelink() {
    if (relinkSearch_ == nullptr || !relinkSearch_->done.load(std::memory_order_acquire) || !juce::MessageManager::existsAndIsCurrentThread()
        || getAbStatus().busy) // the sides are being exchanged: right after that
        return;
    const auto search = std::exchange(relinkSearch_, nullptr);
    relink_ = {};
    int put = 0;
    for (const auto& m : search->matches) {
        if (m.file == juce::File()) relink_.refused.push_back(m);
        else if (!m.verified) relink_.unsure.push_back(m);
        else if (applyRelink(m) > 0) ++put;
    }
    juce::StringArray parts;
    if (put > 0) parts.add(juce::String(put) + (put == 1 ? " file found" : " files found"));
    if (!relink_.unsure.empty()) parts.add(juce::String(relink_.unsure.size()) + " to confirm");
    if (!relink_.refused.empty()) parts.add(juce::String(relink_.refused.size()) + " still missing");
    relink_.message = parts.joinIntoString(", ");
    ++missingRevision_;
}

void BuzzRigProcessor::confirmRelink(const MissingFile& missing) {
    if (getAbStatus().busy) {
        relink_.message = "Switching rigs, try again";
        return;
    }
    auto& unsure = relink_.unsure;
    const auto it = std::find_if(unsure.begin(), unsure.end(), [&missing](const auto& m) { return m.missing.sameFile(missing); });
    if (it == unsure.end()) return;
    const auto match = *it;
    unsure.erase(it);
    // The user has agreed to the file that was checked, not to one that has taken its place since.
    const bool same = FileFingerprint::of(match.file) == match.fingerprint;
    relink_.message = !same ? "The file has changed: search again" : applyRelink(match) > 0 ? "Loaded " + match.file.getFileName() : juce::String();
    ++missingRevision_;
}

// Puts the file in at every place that asks for the missing one. A project opened since the search asks for others: no place.
int BuzzRigProcessor::applyRelink(const RelinkSearch::Match& match) {
    const auto path = match.file.getFullPathName();
    int places = 0;
    auto relinked = [&](juce::XmlElement& e) {
        const auto old = e.getStringAttribute("filePath");
        if (e.getStringAttribute("lastCustomIrPath") == old && old.isNotEmpty()) e.setAttribute("lastCustomIrPath", path);
        e.setAttribute("filePath", path);
        e.removeAttribute(kMissingAttribute);
        putFingerprint(e, match.fingerprint);
        ++places;
    };
    auto asks = [&match](bool ir, const juce::XmlElement& e) {
        return ir == match.missing.ir && e.getStringAttribute("filePath") == match.missing.path && fingerprintOf(e) == match.missing.fingerprint;
    };
    {
        const std::lock_guard<std::mutex> lock(filesMutex_);
        fingerprints_[path] = match.fingerprint;
    }
    const auto live = createRigXml(false);
    forEachReference(*live, [&](bool ir, const juce::String& slot, const juce::String&, juce::XmlElement& e) {
        if (!e.getBoolAttribute(kMissingAttribute) || !asks(ir, e)) return;
        relinked(e);
        const auto name = e.getStringAttribute("displayName");
        const int tone = e.getIntAttribute("toneId"), model = e.getIntAttribute("modelId");
        // No side effects: the saved parameters already say how the rig sounds with this file.
        if (ir) loadCabIrFileAsync(slot.getLastCharacter() - '0', match.file, name, tone, model, {}, false);
        else if (slot.startsWith("PEDAL")) loadPedalNamFileAsync(pedalOfSlotName(slot), match.file, name, tone, model, {}, false);
        else loadNamFileAsync(slot.getLastCharacter() - '0', match.file, name, tone, model, e.getStringAttribute("gear", "amp"), {}, false);
    });
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        if (abOther_ != nullptr)
            forEachReference(*abOther_, [&](bool ir, const juce::String&, const juce::String&, juce::XmlElement& e) {
                if (asks(ir, e) && !fileIsThere(e.getStringAttribute("filePath"))) relinked(e);
            });
    }
    if (places > 0) updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    return places;
}

std::unique_ptr<juce::XmlElement> BuzzRigProcessor::createRigXml(bool withProject) {
    auto state = apvts_.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    writeRigExtras(*xml, withProject);
    return xml;
}

void BuzzRigProcessor::writeRigExtras(juce::XmlElement& rig, bool withProject) {
    auto* const xml = &rig;
    xml->setAttribute("t3kStateVersion", kStateVersion);
    if (const int program = currentProgram_.load(std::memory_order_relaxed); program >= 0)
        xml->setAttribute(kProgramAttribute, program); // absent = none: such states stay byte-identical to before

    // Persist NAM slot assignments
    auto* namXml = xml->createNewChildElement("NAM_SLOTS");
    for (int i = 0; i < NamAmpEngine::kNumChannels; ++i) {
        auto info = ampEngine_.getSlotInfo(i);
        if (auto lost = missingElement("NAM" + juce::String(i)); lost != nullptr && !info.hasModel) {
            namXml->addChildElement(lost.release());
            continue;
        }
        auto* slotEl = namXml->createNewChildElement("SLOT");
        slotEl->setAttribute("channel", i);
        slotEl->setAttribute("hasModel", info.hasModel);
        slotEl->setAttribute("filePath", info.filePath);
        slotEl->setAttribute("displayName", info.displayName);
        slotEl->setAttribute("toneId", info.toneId);
        slotEl->setAttribute("modelId", info.modelId);
        slotEl->setAttribute("gear", info.gear);
        writeFingerprint(*slotEl);
    }

    // 05-pedal-nam: separate element, so NAM_SLOTS (4 amp channels) and its migration are unchanged. 05-nam-pedal-chain: the same
    // for pedals 2..4 and the order, so that rigs without them are saved as before.
    const auto pedalElement = [this](int k, const char* tag) -> std::unique_ptr<juce::XmlElement> {
        const auto info = ampEngine_.getPedalInfo(k);
        if (!info.hasModel) return missingElement(pedalSlotName(k));
        auto pe = std::make_unique<juce::XmlElement>(tag);
        if (k > 0) pe->setAttribute("index", k);
        pe->setAttribute("filePath", info.filePath);
        pe->setAttribute("displayName", info.displayName);
        pe->setAttribute("toneId", info.toneId);
        pe->setAttribute("modelId", info.modelId);
        writeFingerprint(*pe);
        return pe;
    };
    if (auto pe = pedalElement(0, "PEDAL_NAM"))
        xml->addChildElement(pe.release());
    const auto order = ampEngine_.getPedalOrder();
    auto chain = std::make_unique<juce::XmlElement>(kPedalChain);
    chain->setAttribute("order", orderText(order));
    for (int k = 1; k < NamAmpEngine::kNumPedals; ++k)
        if (auto pe = pedalElement(k, "SLOT"))
            chain->addChildElement(pe.release());
    if (chain->getNumChildElements() > 0 || order != orderFrom(nullptr))
        xml->addChildElement(chain.release());

    {   // 05-routing-ux: remembered Amp+Cab answer and "Cab was switched off by an Amp+Cab load". Absent = Ask / false,
        // so states of users who never met the offer stay byte-identical to before.
        const auto choice = getAmpCabChoice();
        const bool autoOff = cabAutoOff_.load(std::memory_order_relaxed);
        if (choice != AmpCabChoice::Ask || autoOff) {
            auto* re = xml->createNewChildElement("ROUTING");
            re->setAttribute("ampCabChoice", ampCabChoiceName(choice));
            re->setAttribute("cabAutoOff", autoOff);
        }
    }

    // 16-tabs: project-level editor data, written only when used (states of other users stay as before).
    if (withProject) {
        if (const int target = getInputLearnTarget(); target != -12)
            xml->setAttribute("inputLearnTarget", target);
        if (const int scale = getUiScalePercent(); scale != 100)
            xml->setAttribute("uiScale", scale);
        if (const auto maps = midiLearn_.mappings(); !maps.empty()) {
            auto* ml = xml->createNewChildElement("MIDI_LEARN");
            for (const auto& [cc, id] : maps) {
                auto* e = ml->createNewChildElement("MAP");
                e->setAttribute("cc", cc);
                e->setAttribute("param", id);
            }
        }
    }

    // Persist Cab IR slot assignments
    auto* cabXml = xml->createNewChildElement("CAB_SLOTS");
    for (int i = 0; i < DualCabIR::kNumSlots; ++i) {
        auto info = cabEngine_.getSlotInfo(i);
        if (auto lost = missingElement("CAB" + juce::String(i)); lost != nullptr && (!info.isCustomIr || info.isEmpty)) {
            cabXml->addChildElement(lost.release());
            continue;
        }
        if (info.isEmpty && !info.isCustomIr)
            continue; // C..F with nothing in it: CAB_SLOTS stays as it was with two slots
        auto* slotEl = cabXml->createNewChildElement("CAB");
        slotEl->setAttribute("index", i);
        slotEl->setAttribute("isCustomIr", info.isCustomIr);
        slotEl->setAttribute("builtinPreset", info.builtinPreset);
        slotEl->setAttribute("filePath", info.filePath);
        slotEl->setAttribute("displayName", info.displayName);
        slotEl->setAttribute("toneId", info.toneId);
        slotEl->setAttribute("modelId", info.modelId);
        slotEl->setAttribute("lastCustomIrPath", info.lastCustomIrPath);
        slotEl->setAttribute("lastCustomIrName", info.lastCustomIrName);
        slotEl->setAttribute("lastCustomToneId", info.lastCustomToneId);
        slotEl->setAttribute("lastCustomModelId", info.lastCustomModelId);
        if (info.isEmpty) slotEl->setAttribute(kMissingAttribute, true); // broken, or gone while it was being read
        else if (info.isCustomIr) writeFingerprint(*slotEl);
    }
}

void BuzzRigProcessor::getStateInformation(juce::MemoryBlock& destData) {
    const auto xml = createRigXml(true);
    {   // 24-rig-ab: the side that is not playing. Absent while it is empty: such states stay byte-identical to before.
        const std::lock_guard<std::mutex> lock(abMutex_);
        if (abOther_ != nullptr) {
            auto* ab = xml->createNewChildElement("AB_SIDES");
            ab->setAttribute("active", abActive_);
            ab->addChildElement(new juce::XmlElement(*abOther_));
        }
    }
    copyXmlToBinary(*xml, destData);
}

void BuzzRigProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (!xmlState || !xmlState->hasTagName(apvts_.state.getType()))
        return;

    live_.invalidate();
    ++learnEpoch_; // 23-autogain: a restored state discards a running LEARN
    setInputLearnTarget(xmlState->getIntAttribute("inputLearnTarget", -12));
    xmlState->removeAttribute("inputLearnTarget");
    midiLearn_.clear(); // a state without MIDI_LEARN must not keep the previous map
    if (auto* ml = xmlState->getChildByName("MIDI_LEARN")) {
        for (auto* e : ml->getChildIterator())
            midiLearn_.set(e->getIntAttribute("cc", -1), e->getStringAttribute("param"));
        xmlState->removeChildElement(ml, true);
    }
    midiLearn_.takeMapChanged(); // restoring is not a user edit
    setUiScalePercent(xmlState->getIntAttribute("uiScale", 100));
    xmlState->removeAttribute("uiScale");

    // 24-rig-ab: a state without AB_SIDES (every older one) opens as side A with an empty side B.
    std::unique_ptr<juce::XmlElement> other;
    int active = 0;
    if (auto* ab = xmlState->getChildByName("AB_SIDES")) {
        if (auto* rig = ab->getChildByName(apvts_.state.getType())) {
            other = std::make_unique<juce::XmlElement>(*rig);
            completeRigXml(*other);
            active = ab->getIntAttribute("active") == 1 ? 1 : 0;
        }
        xmlState->removeChildElement(ab, true);
    }
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        abOther_ = std::move(other);
        abActive_ = active;
        presetBase_ = {};
    }
    ++abEpoch_;
    restoreRig(*xmlState, false);
    abMute_.store(false, std::memory_order_release); // a switch that was under way is dropped
}

void BuzzRigProcessor::completeRigXml(juce::XmlElement& rig) const {
    // Grind (07-grind): sessions saved before these parameters carry no PARAM for them. APVTS::replaceState() leaves a missing
    // parameter at its current value, so add the defaults explicitly (Grind off) - an old session must not inherit a live Grind.
    std::vector<const char*> added{param::kGrindOn, param::kGrindMode, param::kGrindBoost, param::kGrindSat, param::kGrindTrim,
                           param::kFuzzOn, param::kFuzzMode, param::kFuzzAmount,
                           param::kFuzzBass, param::kFuzzTreble, param::kFuzzLevel, param::kDlyDuck, param::kRevMode, param::kRevDuck,
                           param::kPedalNamOn, param::kPedalNamIn, param::kPedalNamOut, param::kDoublerLayout,
                           param::kShimmerOn, param::kShimmerPitch, param::kShimmerDecay, param::kShimmerDamping,
                           param::kShimmerDuck, param::kShimmerMix, param::kShimmerFreeze,
                           param::kTremOn, param::kTremMode, param::kTremShape, param::kTremSync, param::kTremRate,
                           param::kTremNote, param::kTremDepth, param::kTremPhase,
                           param::kRdlOn, param::kRdlTime, param::kRdlSync, param::kRdlNote, param::kRdlFb, param::kRdlMix,
                           param::kRdlLowCut, param::kRdlHighCut,
                           param::kCompOn, param::kCompMode, param::kCompThresh, param::kCompRatio, param::kCompAttack,
                           param::kCompRelease, param::kCompMix, param::kCompMakeup,
                           param::kTgOn, param::kTgSteps, param::kTgRate, param::kTgAttack, param::kTgRelease,
                           param::kTgSwing, param::kTgMix, param::kTgTrigger, param::kTgThresh,
                           param::kSecPreFxOn, param::kSecPitchOn, param::kSecDriveOn, param::kSecModOn,
                           param::kLimOn, param::kLimCeiling, param::kPreEqOn,
                           param::kHm2On, param::kHm2Drive, param::kHm2Bass, param::kHm2Treble, param::kHm2Level,
                           param::kSubLevel, param::kEqPosition,
                           param::kRadioLowCut, param::kRadioHighCut, param::kRadioDrive, param::kRadioMode, param::kRadioMono,
                           param::kRadioNoise, param::kRadioMix, param::kRadioBypass,
                           param::kGlitchMode, param::kGlitchRate, param::kGlitchGrain, param::kGlitchPitch, param::kGlitchChaos,
                           param::kGlitchFilter, param::kGlitchMix, param::kGlitchSync, param::kGlitchBypass, param::kGlitchBpm,
                           param::kGlitchSmooth, param::kGlitchSeed, param::kCabDynamics,
                           param::kIrBallOn, param::kIrBallRotation, param::kIrBallTilt, param::kIrBallFocus,
                           param::kFlangerOn, param::kFlangerRate, param::kFlangerDepth, param::kFlangerFeedback, param::kFlangerMix,
                           param::kAirMix,
                           param::kSfreezeOn, param::kSfreezeHold, param::kSfreezeLevel, param::kSfreezeAttack, param::kSfreezeRelease,
                           param::kCloudOn, param::kCloudDensity, param::kCloudSize, param::kCloudSpread, param::kCloudMix,
                           param::kCrushOn, param::kCrushBits, param::kCrushRate, param::kCrushMix,
                           param::kBoostOn, param::kBoostLevel, param::kBoostGain, param::kBoostDelay};
    for (const auto* ids : {param::kPreEqFreq, param::kPreEqQ, param::kPreEqGain}) added.insert(added.end(), ids, ids + PreEq::kBands);
    added.insert(added.end(), std::begin(param::kTgStep), std::end(param::kTgStep));
    for (size_t k = 1; k < param::kPedalNam.size(); ++k)
        added.insert(added.end(), {param::kPedalNam[k].on, param::kPedalNam[k].in, param::kPedalNam[k].out});
    for (size_t i = 0; i < param::kCabSlots.size(); ++i) {
        const auto& id = param::kCabSlots[i];
        added.insert(added.end(), {id.mute, id.solo});
        if (i >= DualCabIR::kNumCabs)
            added.insert(added.end(), {id.on, id.level, id.pan, id.delay, id.phase, id.hpf, id.lpf});
    }
    for (auto* base : getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(base))
            if (p->paramID.startsWith(param::kSynthPrefix) || p->paramID.startsWith(param::kMvPrefix)) added.push_back(p->paramID.toRawUTF8());
    for (const char* id : added) {
        bool found = false;
        for (auto* e : rig.getChildIterator())
            if (e->hasTagName("PARAM") && e->getStringAttribute("id") == id) { found = true; break; }
        if (!found)
            if (auto* prm = apvts_.getParameter(id)) {
                auto* e = rig.createNewChildElement("PARAM");
                e->setAttribute("id", id);
                e->setAttribute("value", static_cast<double>(prm->convertFrom0to1(prm->getDefaultValue())));
            }
    }

    // Saved-state format migration (v1..v7): ordered step registry in card/StateMigration (stage 03c).
    buzzrig::state::MigrationContext migCtx;
    if (auto* namXml = rig.getChildByName("NAM_SLOTS"))
        for (auto* e : namXml->getChildIterator()) {
            const int ch = e->getIntAttribute("channel", -1);
            const auto path = e->getStringAttribute("filePath");
            if (ch >= 0 && ch < NamAmpEngine::kNumChannels && e->getBoolAttribute("hasModel") && path.isNotEmpty())
                migCtx.namLoaded[static_cast<size_t>(ch)] = juce::File(path).existsAsFile();
        }
    if (auto* cabXml = rig.getChildByName("CAB_SLOTS"))
        for (auto* e : cabXml->getChildIterator())
            if (const int idx = e->getIntAttribute("index", -1); idx >= 0 && idx < DualCabIR::kNumCabs)
                migCtx.cabBuiltin[static_cast<size_t>(idx)] = !e->getBoolAttribute("isCustomIr");
    for (size_t i = 0; i < migCtx.builtinTrimDb.size(); ++i) migCtx.builtinTrimDb[i] = NamAmpEngine::kBuiltinTrimDb[i];
    migCtx.cabBuiltinLevelTrimDb = DualCabIR::kBuiltinLevelTrimDb;
    buzzrig::state::migrateState(rig, migCtx);
    rig.setAttribute("t3kStateVersion", kStateVersion);
}

namespace {
template <typename Info> // NamSlotInfo, CabSlotInfo
bool sameFile(const Info& info, const juce::XmlElement& e) {
    return info.filePath == e.getStringAttribute("filePath") && info.displayName == e.getStringAttribute("displayName")
        && info.toneId == e.getIntAttribute("toneId") && info.modelId == e.getIntAttribute("modelId");
}
bool sameModel(const NamSlotInfo& info, const juce::XmlElement& e) {
    return info.hasModel && sameFile(info, e) && (!e.hasAttribute("gear") || info.gear == e.getStringAttribute("gear"));
}
} // namespace

void BuzzRigProcessor::restoreRig(juce::XmlElement& rig, bool fromSide) {
    ++rigEpoch_;
    auto* const xmlState = &rig;
    completeRigXml(rig);
    rig.removeAttribute("t3kStateVersion");

    {
        const std::lock_guard<std::mutex> lock(filesMutex_);
        missing_.clear();
    }
    ++missingRevision_;
    // A side that was left while a file was missing may come back without it; one that needs a file gone since then may not.
    auto lost = [this, fromSide](const juce::String& slot, const juce::XmlElement& e) {
        if (fromSide && !e.getBoolAttribute(kMissingAttribute)) return false;
        setMissing(slot, &e);
        return true;
    };

    // Extract NAM/IR metadata before replacing APVTS state
    std::function<void(const juce::String&)> onLoaded;
    if (fromSide)
        onLoaded = [this](const juce::String& error) { if (error.isNotEmpty()) abLoadError_ = error; };
    std::array<bool, NamAmpEngine::kNumChannels> empty{}; // the rig says so, or its file is gone
    if (auto* namXml = xmlState->getChildByName("NAM_SLOTS")) {
        for (auto* slotEl : namXml->getChildIterator()) {
            const int ch = slotEl->getIntAttribute("channel", -1);
            const bool hasModel = slotEl->getBoolAttribute("hasModel", false);
            const auto path = slotEl->getStringAttribute("filePath");
            if (ch >= 0 && ch < NamAmpEngine::kNumChannels && !hasModel)
                empty[static_cast<size_t>(ch)] = true;
            if (ch >= 0 && ch < NamAmpEngine::kNumChannels && hasModel && path.isNotEmpty()) {
                juce::File f(path);
                if (f.existsAsFile()) {
                    if (fromSide && sameModel(ampEngine_.getSlotInfo(ch), *slotEl))
                        continue;
                    loadNamFileAsync(ch, f,
                                     slotEl->getStringAttribute("displayName"),
                                     slotEl->getIntAttribute("toneId", 0),
                                     slotEl->getIntAttribute("modelId", 0),
                                     slotEl->getStringAttribute("gear", "amp"),
                                     onLoaded, /*applySideEffects*/ false); // saved params win over loader defaults
                } else if (sameModel(ampEngine_.getSlotInfo(ch), *slotEl)) {
                    // undo in the host: the model is in the slot, whatever became of its file
                } else if (lost("NAM" + juce::String(ch), *slotEl))
                    empty[static_cast<size_t>(ch)] = true;
                else
                    onLoaded("Missing model: " + slotEl->getStringAttribute("displayName")); // gone since startAb() looked
            }
        }
        xmlState->removeChildElement(namXml, true);
    }
    // Undo of a side switch in the host restores a whole state over the models of the other side.
    for (int ch = 0; ch < NamAmpEngine::kNumChannels; ++ch)
        if (empty[static_cast<size_t>(ch)] && (ampEngine_.getSlotInfo(ch).hasModel || ampEngine_.isLoadPending(ch)))
            ampEngine_.clearNamModel(ch);

    std::array<bool, NamAmpEngine::kNumPedals> pedalNamed{};
    forEachPedalElement(*xmlState, [&](int k, juce::XmlElement& pe) {
        if (std::exchange(pedalNamed[static_cast<size_t>(k)], true)) return; // twice in a damaged state
        const juce::File f(pe.getStringAttribute("filePath"));
        if ((fromSide || !f.existsAsFile()) && sameModel(ampEngine_.getPedalInfo(k), pe))
            {} // it is in the slot
        else if (f.existsAsFile())
            loadPedalNamFileAsync(k, f, pe.getStringAttribute("displayName"), pe.getIntAttribute("toneId", 0),
                                  pe.getIntAttribute("modelId", 0), onLoaded, /*applySideEffects*/ false);
        else {
            ampEngine_.clearPedalModel(k);
            if (!lost(pedalSlotName(k), pe))
                onLoaded("Missing model: " + pe.getStringAttribute("displayName"));
        }
    });
    for (int k = 0; k < NamAmpEngine::kNumPedals; ++k)
        if (!pedalNamed[static_cast<size_t>(k)])
            ampEngine_.clearPedalModel(k); // a state without a pedal model must not keep the previous one
    ampEngine_.setPedalOrder(orderFrom(xmlState->getChildByName(kPedalChain)));
    xmlState->deleteAllChildElementsWithTagName("PEDAL_NAM");
    xmlState->deleteAllChildElementsWithTagName(kPedalChain);

    AmpCabChoice restoredChoice = AmpCabChoice::Ask; // a state without ROUTING is Ask, never the value for new projects
    bool restoredAutoOff = false;
    if (auto* re = xmlState->getChildByName("ROUTING")) {
        restoredChoice = ampCabChoiceFromName(re->getStringAttribute("ampCabChoice"));
        restoredAutoOff = re->getBoolAttribute("cabAutoOff", false);
        xmlState->removeChildElement(re, true);
    }

    for (int i = 0; i < DualCabIR::kNumSlots; ++i)
        startCabPick(i);
    std::array<bool, DualCabIR::kNumSlots> named{};
    if (auto* cabXml = xmlState->getChildByName("CAB_SLOTS")) {
        for (auto* slotEl : cabXml->getChildIterator()) {
            const int idx = slotEl->getIntAttribute("index", -1);
            if (idx < 0 || idx >= DualCabIR::kNumSlots) continue;
            named[static_cast<size_t>(idx)] = true;
            const auto info = cabEngine_.getSlotInfo(idx);
            if (slotEl->getBoolAttribute("isCustomIr", false)) {
                juce::File f(slotEl->getStringAttribute("filePath"));
                if ((fromSide || !f.existsAsFile()) && info.isCustomIr && !info.isEmpty && sameFile(info, *slotEl))
                    continue;
                if (f.existsAsFile()) {
                    loadCabIrFileAsync(idx, f,
                                       slotEl->getStringAttribute("displayName"),
                                       slotEl->getIntAttribute("toneId", 0),
                                       slotEl->getIntAttribute("modelId", 0),
                                       onLoaded, /*applySideEffects*/ false);
                } else if (idx >= DualCabIR::kNumCabs && (!fromSide || slotEl->getBoolAttribute(kMissingAttribute))) {
                    // Empty and silent, but it names the file and says what is wrong.
                    const auto error = cabEngine_.completeRequest(cabEngine_.requestCustomIR(
                        idx, f, slotEl->getStringAttribute("displayName"), slotEl->getIntAttribute("toneId", 0),
                        slotEl->getIntAttribute("modelId", 0), /*announce*/ true));
                    setStatusMessage("Cab " + DualCabIR::getSlotName(idx) + ": " + error);
                    lost("CAB" + juce::String(idx), *slotEl);
                } else if (!fromSide || slotEl->getBoolAttribute(kMissingAttribute)) {
                    const int preset = idx == 0 ? 2 : 1; // of a new instance
                    if (info.isCustomIr || info.builtinPreset != preset || cabEngine_.isLoadPending(idx))
                        loadBuiltinCab(idx, preset);
                    cabEngine_.setRememberedCustomIR(idx, slotEl->getStringAttribute("lastCustomIrPath"),
                                                     slotEl->getStringAttribute("lastCustomIrName"),
                                                     slotEl->getIntAttribute("lastCustomToneId", 0),
                                                     slotEl->getIntAttribute("lastCustomModelId", 0));
                    lost("CAB" + juce::String(idx), *slotEl);
                } else
                    onLoaded("Missing IR: " + slotEl->getStringAttribute("displayName"));
            } else {
                const int preset = slotEl->getIntAttribute("builtinPreset", idx == 0 ? 2 : 1);
                if (!fromSide || info.isCustomIr || info.isEmpty || info.builtinPreset != preset)
                    loadBuiltinCab(idx, preset);
                // Also when there is none: the one of the other side or of the previous state must not stay.
                cabEngine_.setRememberedCustomIR(idx, slotEl->getStringAttribute("lastCustomIrPath"),
                                                 slotEl->getStringAttribute("lastCustomIrName"),
                                                 slotEl->getIntAttribute("lastCustomToneId", 0),
                                                 slotEl->getIntAttribute("lastCustomModelId", 0));
            }
        }
        xmlState->removeChildElement(cabXml, true);
    }
    for (int i = DualCabIR::kNumCabs; i < DualCabIR::kNumSlots; ++i)
        if (!named[static_cast<size_t>(i)])
            cabEngine_.clearCustomIR(i); // the IR of the previous project or of the other side must not stay

    currentProgram_.store(programOf(rig), std::memory_order_relaxed); // a label: the values are those of the state
    rig.removeAttribute(kProgramAttribute);

    if (fromSide)
        for (const char* id : kAbSharedParams)
            if (auto* e = rig.getChildByAttribute("id", id))
                e->setAttribute("value", static_cast<double>(apvts_.getRawParameterValue(id)->load(std::memory_order_relaxed)));

    routingWrite_.store(true, std::memory_order_release); // restoring cabSecOn is not a user change either
    apvts_.replaceState(juce::ValueTree::fromXml(*xmlState));
    resetSynth_.store(true, std::memory_order_release);
    routingWrite_.store(false, std::memory_order_release);
    multivoicer_.requestRelease(); // no voice of the old project
    if (!fromSide)
        setAmpCabChoice(restoredChoice);
    cabAutoOff_.store(restoredAutoOff && getRaw(param::kCabSecOn) < 0.5f, std::memory_order_relaxed);
    ampCabOfferPending_.store(false, std::memory_order_release);
    // The restored ampUseNam / cabSecOn / cabA/BOn are authoritative: an explicit NAM/IR load that is still
    // waiting for housekeeping must not override them, neither in the audio path nor when it is published.
    ampUseNamOverride_.store(-1, std::memory_order_release);
    for (auto& pending : pedalNamOnOverride_)
        pending.store(-1, std::memory_order_release);
    cabSecOnOverride_.store(-1, std::memory_order_release);
    for (auto& pending : cabOnOverride_)
        pending.store(-1, std::memory_order_release);
    pendingPostFxReset_.store(true, std::memory_order_release);
    // Stage 9 / AU: report the PDC of the restored pitchHq at once, also before prepareToPlay
    // (engines carry a provisional 48 kHz latency from the constructor); not only from the timer.
    // 01-host: AU hosts register kAudioUnitProperty_Latency listeners after construction; if the
    // restored state matches the constructor's provisional latency (e.g. Live 58 smp),
    // setLatencySamples() is a no-op and REAPER would keep showing PDC=0 until prepareToPlay.
    if (fromSide)
        return; // advanceAb() reports the latency once the models are in
    const int prevLatency = lastReportedLatency_.load(std::memory_order_relaxed);
    updateReportedLatency();
    if (lastReportedLatency_.load(std::memory_order_relaxed) == prevLatency)
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withLatencyChanged(true));
}

// ============================================================================
// 16-tabs: user presets and oversampling readout
// ============================================================================

juce::String BuzzRigProcessor::saveUserPreset(const juce::File& file) {
    const auto xml = createRigXml(false); // the playing side
    if (!xml->writeTo(file)) return "Could not write " + file.getFileName();
    auto base = makePresetBase(file, *xml);
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        presetBase_[static_cast<size_t>(abActive_)] = std::move(base);
    }
    setStatusMessage("Preset saved: " + file.getFileNameWithoutExtension());
    return {};
}

juce::String BuzzRigProcessor::loadUserPreset(const juce::File& file) {
    auto xml = juce::XmlDocument::parse(file);
    if (!xml || !xml->hasTagName(apvts_.state.getType())) return "Not a BuzzRig preset";
    const int version = xml->getIntAttribute("t3kStateVersion", 0);
    if (version < 1 || version > kStateVersion) return "Preset version " + juce::String(version) + " is not supported";

    // Validate everything first, so a rejected preset changes nothing.
    int params = 0;
    for (auto* e : xml->getChildIterator()) {
        if (!e->hasTagName("PARAM")) continue;
        const auto text = e->getStringAttribute("value").trim();
        if (text.isEmpty() || !text.containsOnly("0123456789.+-eE") || !std::isfinite(text.getDoubleValue()))
            return "Invalid value of " + e->getStringAttribute("id");
        ++params;
    }
    if (params == 0) return "Preset has no parameters";
    // A preset saved while a file was missing says so and opens the same way; any other one is refused.
    auto missing = [](const juce::XmlElement& e) { return !fileIsThere(e.getStringAttribute("filePath")) && !e.getBoolAttribute(kMissingAttribute); };
    std::array<bool, NamAmpEngine::kNumChannels> hasNam{};
    if (auto* nam = xml->getChildByName("NAM_SLOTS"))
        for (auto* e : nam->getChildIterator()) {
            const int ch = e->getIntAttribute("channel", -1);
            if (ch < 0 || ch >= NamAmpEngine::kNumChannels || !e->getBoolAttribute("hasModel")) continue;
            if (missing(*e)) return "Missing model: " + e->getStringAttribute("displayName");
            hasNam[static_cast<size_t>(ch)] = true;
        }
    juce::String missingPedal;
    forEachPedalElement(*xml, [&](int, const juce::XmlElement& e) {
        if (missingPedal.isEmpty() && missing(e)) missingPedal = "Missing model: " + e.getStringAttribute("displayName");
    });
    if (missingPedal.isNotEmpty()) return missingPedal;
    if (auto* cab = xml->getChildByName("CAB_SLOTS"))
        for (auto* e : cab->getChildIterator())
            if (e->getBoolAttribute("isCustomIr") && missing(*e))
                return "Missing IR: " + e->getStringAttribute("displayName");

    for (int ch = 0; ch < NamAmpEngine::kNumChannels; ++ch)
        if (!hasNam[static_cast<size_t>(ch)]) ampEngine_.clearNamModel(ch);

    // MIDI map, window scale and LEARN target stay those of the project.
    const auto maps = midiLearn_.mappings();
    const int scale = getUiScalePercent();
    const int learnTarget = getInputLearnTarget();
    // 24-rig-ab: a preset goes into the playing side, the other one stays.
    std::unique_ptr<juce::XmlElement> other;
    int active = 0;
    std::array<std::shared_ptr<const PresetBase>, 2> bases;
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        if (abOther_ != nullptr) other = std::make_unique<juce::XmlElement>(*abOther_);
        active = abActive_;
        bases = presetBase_;
    }
    xml->deleteAllChildElementsWithTagName("AB_SIDES");
    xml->deleteAllChildElementsWithTagName("MIDI_LEARN");
    juce::MemoryBlock block;
    copyXmlToBinary(*xml, block);
    setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    for (const auto& [cc, id] : maps) midiLearn_.set(cc, id);
    midiLearn_.takeMapChanged();
    setUiScalePercent(scale);
    setInputLearnTarget(learnTarget);
    bases[static_cast<size_t>(active)] = makePresetBase(file, *xml);
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        abOther_ = std::move(other);
        abActive_ = active;
        presetBase_ = std::move(bases);
    }
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    setStatusMessage("Preset loaded: " + file.getFileNameWithoutExtension());
    return {};
}

void BuzzRigProcessor::readSlotContents(const juce::XmlElement& rig, SlotContents& out) {
    const auto fileOf = [](const juce::XmlElement& e) { return SlotContent{e.getStringAttribute("filePath"), fingerprintOf(e)}; };
    if (const auto* nam = rig.getChildByName("NAM_SLOTS"))
        for (const auto* e : nam->getChildIterator())
            if (const int ch = e->getIntAttribute("channel", -1); ch >= 0 && ch < NamAmpEngine::kNumChannels)
                out[static_cast<size_t>(ch)] = e->getBoolAttribute("hasModel") ? fileOf(*e) : SlotContent{};
    forEachPedalElement(rig, [&](int k, const juce::XmlElement& e) { out[static_cast<size_t>(NamAmpEngine::kNumChannels + k)] = fileOf(e); });
    if (const auto* cab = rig.getChildByName("CAB_SLOTS"))
        for (const auto* e : cab->getChildIterator())
            if (const int i = e->getIntAttribute("index", -1); i >= 0 && i < DualCabIR::kNumSlots)
                out[static_cast<size_t>(NamAmpEngine::kNumChannels + NamAmpEngine::kNumPedals + i)] =
                    e->getBoolAttribute("isCustomIr") ? fileOf(*e) : SlotContent{{}, {}, e->getIntAttribute("builtinPreset", i == 0 ? 2 : 1)};
}

// Called when the parameters are in and the slots are not: files are still being read, so what they will hold is taken from the preset.
std::shared_ptr<const BuzzRigProcessor::PresetBase> BuzzRigProcessor::makePresetBase(const juce::File& file, const juce::XmlElement& saved) {
    auto base = std::make_shared<PresetBase>();
    base->name = file.getFileNameWithoutExtension();
    if (base->name.isEmpty()) base->name = file.getFileName();
    for (const auto* p : getParameters()) base->values.push_back(p->getValue());
    juce::XmlElement live(apvts_.state.getType());
    writeRigExtras(live, false);
    base->pedalOrder = ampEngine_.getPedalOrder();
    readSlotContents(live, base->slots);
    readSlotContents(saved, base->slots);
    return base;
}

BuzzRigProcessor::UserPresetStatus BuzzRigProcessor::getUserPresetStatus() {
    std::shared_ptr<const PresetBase> base;
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        base = presetBase_[static_cast<size_t>(abActive_)];
    }
    if (base == nullptr) return {};
    if (std::exchange(presetSlotsOf_, base) != base) presetSlotsModified_ = false;
    juce::XmlElement live(apvts_.state.getType());
    writeRigExtras(live, false);
    bool loading = loadsInFlight_.load() > 0; // a slot still names what it held before
    for (int i = 0; i < DualCabIR::kNumSlots; ++i) loading = loading || cabEngine_.isLoadPending(i);
    if (!loading) {
        SlotContents now;
        readSlotContents(live, now);
        presetSlotsModified_ = !std::equal(now.begin(), now.end(), base->slots.begin(), [](const SlotContent& a, const SlotContent& b) {
            return a.builtin == b.builtin && (a.path == b.path || (a.content.known() && a.content == b.content)); // the same file elsewhere
        });
    }
    const auto& parameters = getParameters();
    bool modified = presetSlotsModified_ || ampEngine_.getPedalOrder() != base->pedalOrder;
    for (int i = 0; i < parameters.size() && !modified; ++i) // as in getProgramStatus(): below one step of any knob, above rounding
        modified = std::abs(parameters[i]->getValue() - base->values[static_cast<size_t>(i)]) > 1.0e-5f;
    return {base->name, modified};
}

// ============================================================================
// 24-rig-ab: sides A and B (message thread)
// ============================================================================

namespace {
juce::String abName(int side) { return side == 0 ? "A" : "B"; }

struct RigFile { bool ir; juce::File file; juce::String name; bool knownMissing; };
std::vector<RigFile> filesOf(const juce::XmlElement& rig) {
    std::vector<RigFile> out;
    auto add = [&out](bool ir, const juce::XmlElement& e) {
        const auto path = e.getStringAttribute("filePath"), name = e.getStringAttribute("displayName");
        out.push_back({ir, juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File(),
                       name.isNotEmpty() ? name : path.fromLastOccurrenceOf("/", false, false), e.getBoolAttribute(kMissingAttribute)});
    };
    if (auto* nam = rig.getChildByName("NAM_SLOTS"))
        for (auto* e : nam->getChildIterator())
            if (e->getBoolAttribute("hasModel")) add(false, *e);
    forEachPedalElement(rig, [&add](int, const juce::XmlElement& e) { add(false, e); });
    if (auto* cab = rig.getChildByName("CAB_SLOTS"))
        for (auto* e : cab->getChildIterator())
            if (e->getBoolAttribute("isCustomIr")) add(true, *e);
    return out;
}
} // namespace

BuzzRigProcessor::AbStatus BuzzRigProcessor::getAbStatus() const {
    const std::lock_guard<std::mutex> lock(abMutex_);
    return {abActive_, abOther_ == nullptr, abStage_ != AbStage::Idle && abStartEpoch_ == abEpoch_.load(), abError_};
}

void BuzzRigProcessor::selectAbSide(int side) {
    side = side == 1 ? 1 : 0;
    if (abStage_ != AbStage::Idle && abStartEpoch_ == abEpoch_.load()) {
        if (!abCopy_) abWanted_ = side; // advanceAb() turns back or goes on from there
        return;
    }
    if (side == getAbStatus().active)
        abError_.clear();
    else
        startAb(side, false);
}

void BuzzRigProcessor::copyAbSide(int fromSide) {
    const auto now = getAbStatus();
    if (now.busy)
        return;
    if (fromSide != now.active) {
        if (now.otherEmpty)
            abError_ = "Rig " + abName(fromSide) + " is empty";
        else
            startAb(now.active, true);
        return;
    }
    if (loadsInFlight_.load() > 0) { // the slots do not name a file that is still being read
        abError_ = "Still loading, try again";
        return;
    }
    publishPendingValues();
    auto rig = createRigXml(false);
    completeRigXml(*rig);
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        abOther_ = std::move(rig);
        presetBase_[static_cast<size_t>(1 - abActive_)] = presetBase_[static_cast<size_t>(abActive_)];
    }
    abError_.clear();
    setStatusMessage("Rig " + abName(fromSide) + " copied to " + abName(1 - fromSide));
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
}

BuzzRigProcessor::AbCopy BuzzRigProcessor::planAbCopy(int fromSide) const {
    const auto now = getAbStatus();
    return {fromSide == 1 ? 1 : 0, now.active, !now.otherEmpty, rigEpoch_.load(), abEpoch_.load()};
}

bool BuzzRigProcessor::copyAbSide(const AbCopy& plan) {
    if (!isAbCopyCurrent(plan)) {
        setStatusMessage("The rigs have changed since: nothing was copied");
        return false;
    }
    copyAbSide(plan.from);
    return true;
}

BuzzRigProcessor::AbSide BuzzRigProcessor::describeAbSide(int side) const {
    float channel = getRaw(param::kAmpChannel);
    int program = currentProgram_.load(std::memory_order_relaxed);
    std::shared_ptr<const PresetBase> preset;
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        preset = presetBase_[static_cast<size_t>(side == 1 ? 1 : 0)];
        if (side != abActive_) {
            if (abOther_ == nullptr) return {};
            program = programOf(*abOther_);
            if (const auto* e = abOther_->getChildByAttribute("id", param::kAmpChannel)) channel = static_cast<float>(e->getDoubleAttribute("value"));
        }
    }
    const auto* prm = apvts_.getParameter(param::kAmpChannel);
    return {prm->getText(prm->convertTo0to1(channel), 32), preset != nullptr ? kUserPresetPrefix + preset->name : program >= 0 ? getFactoryPresetNames()[program] : juce::String()};
}

void BuzzRigProcessor::startAb(int side, bool copy) {
    if (!juce::MessageManager::existsAndIsCurrentThread())
        return;
    abStartEpoch_ = abEpoch_.load();
    abWanted_ = side;
    abCopy_ = copy;
    abError_.clear();
    abTarget_.reset();
    {
        const std::lock_guard<std::mutex> lock(abMutex_);
        if (abOther_ != nullptr) abTarget_ = std::make_unique<juce::XmlElement>(*abOther_);
    }

    // Read every file the other side needs before anything is touched. The engines read them again when they are exchanged.
    std::vector<RigFile> files;
    if (abTarget_ != nullptr) {
        const auto live = filesOf(*createRigXml(false));
        for (auto& f : filesOf(*abTarget_)) {
            if (!f.file.existsAsFile()) {
                if (f.knownMissing) continue; // the side was left without it
                finishAb((f.ir ? "Missing IR: " : "Missing model: ") + f.name);
                return;
            }
            if (std::none_of(live.begin(), live.end(), [&f](const RigFile& l) { return l.ir == f.ir && l.file == f.file; }))
                files.push_back(std::move(f));
        }
    }
    abProbe_ = std::make_shared<AbProbe>();
    if (files.empty())
        abProbe_->done = true;
    else
        loaderPool_.addJob([probe = abProbe_, files] {
            NamAmpEngine nam;
            DualCabIR cab;
            for (const auto& f : files) {
                const auto error = f.ir ? cab.loadCustomIR(0, f.file) : nam.loadNamModel(0, f.file);
                if (error.isNotEmpty()) { probe->error = error; break; }
            }
            probe->done.store(true, std::memory_order_release);
        });
    abStage_ = AbStage::Preparing;
    if (isTimerRunning())
        startTimerHz(200); // the gap must not depend on the 50 ms of the housekeeping
    advanceAb();
}

void BuzzRigProcessor::finishAb(const juce::String& error) {
    abStage_ = AbStage::Idle;
    abProbe_.reset();
    abLeaving_.reset();
    abTarget_.reset();
    if (isTimerRunning())
        startTimerHz(kHousekeepingHz);
    if (error.isEmpty())
        return;
    abError_ = error;
    ++missingRevision_;
    const auto now = getAbStatus().active;
    setStatusMessage("Rig " + abName(1 - now) + " not loaded, " + abName(now) + " goes on. " + error);
}

bool BuzzRigProcessor::isRigLive(const juce::XmlElement& rig) {
    for (auto* e : rig.getChildWithTagNameIterator("PARAM")) {
        const auto id = e->getStringAttribute("id");
        const auto* raw = apvts_.getRawParameterValue(id);
        const bool shared = std::any_of(std::begin(kAbSharedParams), std::end(kAbSharedParams), [&id](const char* s) { return id == s; });
        if (raw != nullptr && !shared && !juce::exactlyEqual(raw->load(), static_cast<float>(e->getDoubleAttribute("value"))))
            return false;
    }
    const auto live = createRigXml(false);
    for (const char* slots : {"NAM_SLOTS", "PEDAL_NAM", kPedalChain, "CAB_SLOTS"}) {
        auto plain = [slots](const juce::XmlElement& from) { // without the content: an older project does not know it
            auto* e = from.getChildByName(slots);
            auto copy = e != nullptr ? std::make_unique<juce::XmlElement>(*e) : nullptr;
            auto strip = [](juce::XmlElement& x) { x.removeAttribute(kShaAttribute); x.removeAttribute(kSizeAttribute); };
            if (copy != nullptr) {
                strip(*copy);
                for (auto* child : copy->getChildIterator()) {
                    strip(*child);
                    if (child->hasTagName("CAB") && !child->getBoolAttribute("isCustomIr"))
                        child->removeAttribute("displayName"); // builtinPreset says which; older projects hold its old name (24-names)
                }
            }
            return copy;
        };
        const auto a = plain(rig), b = plain(*live);
        if ((a == nullptr) != (b == nullptr) || (a != nullptr && !a->isEquivalentTo(b.get(), true)))
            return false;
    }
    const auto* routing = rig.getChildByName("ROUTING");
    return (routing != nullptr && routing->getBoolAttribute("cabAutoOff")) == cabAutoOff_.load(std::memory_order_relaxed);
}

void BuzzRigProcessor::advanceAb() {
    if (abStage_ == AbStage::Idle || !juce::MessageManager::existsAndIsCurrentThread())
        return;
    if (abStartEpoch_ != abEpoch_.load()) { // a project or a preset came in between and has replaced everything
        abMute_.store(false, std::memory_order_release);
        finishAb({});
        return;
    }
    if (abStage_ == AbStage::Preparing) {
        if (!abCopy_ && abWanted_ == getAbStatus().active) { // clicked back
            finishAb({});
            return;
        }
        // A file the user has just picked belongs to the side that is being left.
        if (!abProbe_->done.load(std::memory_order_acquire) || loadsInFlight_.load() > 0)
            return;
        if (abProbe_->error.isNotEmpty()) {
            finishAb(juce::String(abProbe_->error));
            return;
        }
        publishPendingValues();
        if (abTarget_ == nullptr || isRigLive(*abTarget_)) { // nothing to exchange: not a sample changes
            if (!abCopy_) {
                auto leaving = createRigXml(false);
                completeRigXml(*leaving);
                const std::lock_guard<std::mutex> lock(abMutex_);
                abOther_ = std::move(leaving);
                if (abTarget_ == nullptr) // an empty side starts as a copy
                    presetBase_[static_cast<size_t>(abWanted_)] = presetBase_[static_cast<size_t>(abActive_)];
                abActive_ = abWanted_;
            }
            if (abTarget_ != nullptr) // the same sound may have come from another program
                currentProgram_.store(programOf(*abTarget_), std::memory_order_relaxed);
            ++missingRevision_;
            abStage_ = AbStage::Settling;
        } else {
            abMute_.store(true, std::memory_order_release);
            abStage_ = AbStage::Muting;
        }
    }
    if (abStage_ == AbStage::Muting) {
        if (isAudioRunning() && abPhase_.load(std::memory_order_acquire) != kAbSilent)
            return;
        if (loadsInFlight_.load() > 0)
            return;
        if (!abCopy_ && abWanted_ == getAbStatus().active) { // clicked back
            abMute_.store(false, std::memory_order_release);
            finishAb({});
            return;
        }
        applyAb();
        abStage_ = AbStage::Loading;
    }
    if (abStage_ == AbStage::Loading) {
        if (loadsInFlight_.load() > 0)
            return;
        if (abLoadError_.isNotEmpty() && abLeaving_ != nullptr) { // the file broke after it had been checked: go back, still unheard
            abError_ = abLoadError_;
            abLoadError_.clear();
            if (!abCopy_) {
                const std::lock_guard<std::mutex> lock(abMutex_);
                abOther_ = std::make_unique<juce::XmlElement>(*abTarget_);
                abActive_ = 1 - abActive_;
                abWanted_ = abActive_;
            }
            restoreRig(*abLeaving_, true);
            abLeaving_.reset();
            if (loadsInFlight_.load() > 0)
                return;
        }
        updateReportedLatency();
        abMute_.store(false, std::memory_order_release);
        abStage_ = AbStage::Settling;
    }
    if (isAudioRunning() && abPhase_.load(std::memory_order_acquire) != kAbOpen)
        return;
    const auto error = abError_;
    const int wanted = abWanted_;
    const bool again = !abCopy_ && wanted != getAbStatus().active;
    if (abCopy_ && error.isEmpty()) {
        const std::lock_guard<std::mutex> lock(abMutex_);
        presetBase_[static_cast<size_t>(wanted)] = presetBase_[static_cast<size_t>(1 - wanted)];
    }
    finishAb(error);
    if (error.isEmpty())
        setStatusMessage(abCopy_ ? "Rig " + abName(1 - wanted) + " copied to " + abName(wanted) : "Rig " + abName(getAbStatus().active));
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    if (again) // the other button was pressed during the fade
        startAb(wanted, false);
}

// Unheard: the output is silent or no audio is running.
void BuzzRigProcessor::applyAb() {
    publishPendingValues();
    abLeaving_ = createRigXml(false);
    completeRigXml(*abLeaving_);
    if (!abCopy_) {
        const std::lock_guard<std::mutex> lock(abMutex_);
        abOther_ = std::make_unique<juce::XmlElement>(*abLeaving_);
        abActive_ = abWanted_;
    }
    abLoadError_.clear();
    juce::XmlElement rig(*abTarget_);
    restoreRig(rig, true);
}

// The factors are fixed properties of each DSP block (BuzzRigEffects / GrindPedal / FuzzVintage), not a user setting.
juce::String BuzzRigProcessor::describeOversampling(Area area) const {
    juce::StringArray parts;
    switch (area) {
        case Area::Drive: {
            if (!isSectionOn(area)) return "SECTION OFF";
            for (int k = 0; k < NamAmpEngine::kNumPedals; ++k)
                if (getBool(param::kPedalNam[static_cast<size_t>(k)].on) && ampEngine_.getPedalInfo(k).hasModel) {
                    parts.add("PEDAL model rate");
                    break;
                }
            if (getBool(param::kGrindOn))
                parts.add(std::lround(getRaw(param::kGrindMode)) != 0 && getBool(param::kGrindSat) ? "GRIT 4x" : "GRIT 1x");
            if (getBool(param::kOdOn)) parts.add("OD 4x");
            if (getBool(param::kDrtOn)) parts.add("DIRT 4x");
            if (getBool(param::kFuzzOn)) parts.add("FUZZ 4x");
            if (getBool(param::kHm2On)) parts.add("SAW 4x");
            break;
        }
        case Area::PreFx:
            if (!isSectionOn(area)) return "SECTION OFF";
            if (getBool(param::kCompOn)) parts.add("COMP 1x");
            if (getBool(param::kTgOn)) parts.add("GATE 1x");
            break;
        case Area::Pitch:
            if (!isSectionOn(area)) return "SECTION OFF";
            if (getBool(param::kWowOn) || getBool(param::kOctOn) || getRaw(param::kSubLevel) > 0.0f
                || getRaw(param::kAirMix) > 0.0f) parts.add("PITCH 1x");
            break;
        case Area::Mod:
            if (!isSectionOn(area)) return isPreEqOn() ? "PRE-EQ 1x" : "SECTION OFF";
            if (getBool(param::kPhsrOn) || getBool(param::kFlangerOn) || getBool(param::kChrOn) || getBool(param::kPreEqOn)) parts.add("MOD 1x");
            break;
        case Area::Amp: {
            if (!getBool(param::kAmpSecOn)) return "SECTION OFF";
            const auto info = ampEngine_.getSlotInfo(std::clamp(static_cast<int>(std::lround(getRaw(param::kAmpChannel))), 0, 3));
            parts.add(getBool(param::kAmpUseNam) && info.hasModel
                          ? "NAM " + juce::String(info.expectedSampleRate / 1000.0, 1) + " kHz model"
                          : juce::String("AMP 1x"));
            break;
        }
        case Area::Cab:
            if (!getBool(param::kCabSecOn)) return "SECTION OFF";
            parts.add("CAB 1x");
            break;
        case Area::PostFx:
            if (!getBool(param::kPostFxSecOn)) return "SECTION OFF";
            if (getBool(param::kSfreezeOn)) parts.add("HOLD 1x");
            if (getBool(param::kTremOn)) parts.add("TREM 1x");
            if (getBool(param::kRdlOn)) parts.add("REVERSE 1x");
            if (getBool(param::kDlyOn) || getBool(param::kRevOn) || getBool(param::kShimmerOn)) parts.add("TIME FX 1x");
            break;
        case Area::Eq: {
            if (!getBool(param::kEqSecOn)) return "SECTION OFF";
            static constexpr const char* kEq[4] = {"EQ 1x", "AMERICAN 2x", "CONSOLE 2x", "VINTAGE 2x"};
            parts.add(kEq[std::clamp(static_cast<int>(std::lround(getRaw(param::kEqMode))), 0, 3)]);
            break;
        }
        case Area::Creative:
            if (!getBool(param::kGlitchBypass)) parts.add("GLITCH 1x");
            if (getBool(param::kCrushOn)) parts.add("CRUSH 1x");
            if (!getBool(param::kRadioBypass)) parts.add("RADIO 2x");
            if (getBool(param::kCloudOn)) parts.add("CLOUD 1x");
            if (!getBool(param::kMvBypass)) parts.add("VOICES 1x");
            break;
        case Area::None:
            return "-";
    }
    return parts.isEmpty() ? juce::String("-") : parts.joinIntoString(" + ");
}

juce::AudioProcessorEditor* BuzzRigProcessor::createEditor() {
    return new BuzzRigEditor(*this);
}

} // namespace buzzrig

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new buzzrig::BuzzRigProcessor(buzzrig::BuzzRigProcessor::defaultUserSettingsFile());
}
