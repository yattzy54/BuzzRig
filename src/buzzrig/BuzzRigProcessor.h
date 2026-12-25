#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/CabLoudness.h"
#include "dsp/DualCabIR.h"
#include "dsp/BitcrusherStage.h" // also the parameter IDs crush_*
#include "dsp/BuzzRigEffects.h"
#include "dsp/InputComp.h"
#include "dsp/ChugShaper.h"
#include "dsp/FlangerStage.h"
#include "dsp/FuzzVintage.h"
#include "dsp/GlitchCore.h"
#include "dsp/GrainCloudStage.h" // also the parameter IDs cloud_*
#include "dsp/LiveScreen.h"
#include "dsp/GrindPedal.h"
#include "dsp/Hm2Drive.h"
#include "dsp/InputCalibrator.h"
#include "dsp/IrMulti.h"
#include "dsp/KeyGate.h"
#include "dsp/MultivoicerStage.h"
#include "dsp/ReverbEngine.h"
#include "dsp/NamAmpEngine.h"
#include "dsp/OutputLimiter.h"
#include "dsp/PitchStage.h"
#include "dsp/PolyPitchEngine.h"
#include "dsp/PreEq.h"
#include "dsp/RadioLoFi.h"
#include "dsp/ReverseDelay.h"
#include "dsp/SoloBoost.h"
#include "dsp/SpectralFreezeStage.h"
#include "dsp/SplicePitchEngine.h"
#include "dsp/SubBlock.h"
#include "dsp/SynthStage.h"
#include "dsp/AirStage.h"
#include "dsp/TranceGate.h"
#include "dsp/Tremolo.h"
#include "MidiLearn.h"
#include "RelinkSearch.h"

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace buzzrig {

namespace param {
// Global top bar
inline constexpr const char* kInputGain    = "inputGain";
inline constexpr const char* kOutputGain   = "outputGain";
inline constexpr const char* kGateThresh   = "gateThresh";
inline constexpr const char* kTranspose    = "transpose";
inline constexpr const char* kPitchHq      = "pitchHq";
inline constexpr const char* kChug         = "chug";
inline constexpr const char* kStereoIn     = "stereoIn";
inline constexpr const char* kDoublerOn    = "doublerOn";
inline constexpr const char* kDoublerSprd  = "doublerSpread";
inline constexpr const char* kTunerMute    = "tunerMute";

// Studio Gate (08-key-host): independent detector (DI tap or External Key bus), gain applied after the Amp.
// kgOn=false (default, also for every older session) keeps the Legacy NoiseGate path untouched.
inline constexpr const char* kKgOn         = "kgOn";
inline constexpr const char* kKgThresh     = "kgThresh";     // -80..0 dB (peak after HPF)
inline constexpr const char* kKgRelease    = "kgRelease";    // 5..500 ms
inline constexpr const char* kKgHold       = "kgHold";       // 0..100 ms
inline constexpr const char* kKgRange      = "kgRange";      // -90..-10 dB
inline constexpr const char* kKgHpf        = "kgHpf";        // 20..400 Hz, detector only
inline constexpr const char* kKgDetector   = "kgDetector";   // 0=Internal (DI tap, default), 1=Key-Input (DI if the Key bus is disabled)
inline constexpr const char* kKgBypass     = "kgBypass";
inline constexpr const char* kKgMode       = "kgMode";     // 0 Gate, 1 Expander (08-gate-expander)

inline constexpr const char* kFuzzOn       = "fuzzOn";       // fourth pedal of DRIVE
inline constexpr const char* kFuzzMode     = "fuzzMode";     // 0 Vintage, 1 Modern (FuzzVintage::Mode)
inline constexpr const char* kFuzzAmount   = "fuzzAmount";   // 0..100 %
inline constexpr const char* kFuzzBass     = "fuzzBass";     // -12..+12 maps to 0..100%
inline constexpr const char* kFuzzTreble   = "fuzzTreble";   // -12..+12 maps to 0..100%
inline constexpr const char* kFuzzLevel    = "fuzzLevel";    // -18..+18 dB
inline constexpr const char* kDoublerLayout = "doublerLayout"; // 0 Legacy (after Cab), 1 Studio (last, after Delay/Reverb)

// Section bypasses
inline constexpr const char* kPitchSecOn   = "pitchSecOn";
inline constexpr const char* kPreFxSecOn   = "preFxSecOn";
inline constexpr const char* kAmpSecOn     = "ampSecOn";
inline constexpr const char* kEqSecOn      = "eqSecOn";
inline constexpr const char* kCabSecOn     = "cabSecOn";
inline constexpr const char* kPostFxSecOn  = "postFxSecOn";
// 24-sections: pitchSecOn covers PRE-FX (Compressor, Trance Gate) and PITCH (WOW, OCT); preFxSecOn covers DRIVE (Pedal NAM and
// the drive pedals) and MOD (Phaser, Flanger, Chorus; in old rigs Pre-EQ too, see hasPreEqOwnSwitch()). Both keep working for old
// projects and their automation. Each of the four sections also has its own switch, on by default, and runs while both are on.
inline constexpr const char* kSecPreFxOn   = "secPreFxOn";
inline constexpr const char* kSecPitchOn   = "secPitchOn";
inline constexpr const char* kSecDriveOn   = "secDriveOn";
inline constexpr const char* kSecModOn     = "secModOn";

// Pitch Pedals: WOW (Pitch Pedal) + OCT (Polyphonic Sub-Octaver)
inline constexpr const char* kWowOn        = "wowOn";
inline constexpr const char* kWowMode      = "wowMode";      // 0=Blade(+24), 1=OctUp(+12), 2=Fatso(-12), 3=Sub(-24), 4=Fifth(+7)
inline constexpr const char* kWowPedal     = "wowPedal";     // 0..100% expression
inline constexpr const char* kWowMix       = "wowMix";       // 0..100%

inline constexpr const char* kOctOn        = "octOn";
inline constexpr const char* kOctDry       = "octDry";       // 0..100%
inline constexpr const char* kOct1         = "oct1";         // 0..100% (-1 octave)
inline constexpr const char* kOct2         = "oct2";         // 0..100% (-2 octaves)

// Pre-FX Pedals: Grind (07-grind, first in the section), OD, DRT, PHSR, CHR
inline constexpr const char* kGrindOn      = "grindOn";      // default off: sessions saved before 07-grind load unchanged
inline constexpr const char* kGrindMode    = "grindMode";    // 0=Pre-EQ (linear, Fortin Grind fit), 1=Grind, 2=Tight Mid
inline constexpr const char* kGrindBoost   = "grindBoost";   // 0..100 %
inline constexpr const char* kGrindSat     = "grindSat";     // saturation of Grind / Tight Mid
inline constexpr const char* kGrindTrim    = "grindTrim";    // -24..+12 dB
inline constexpr const char* kOdOn         = "odOn";
inline constexpr const char* kOdDrive      = "odDrive";
inline constexpr const char* kOdTone       = "odTone";
inline constexpr const char* kOdLevel      = "odLevel";

inline constexpr const char* kDrtOn        = "drtOn";
inline constexpr const char* kDrtDist      = "drtDist";
inline constexpr const char* kDrtFilter    = "drtFilter";
inline constexpr const char* kDrtLevel     = "drtLevel";

inline constexpr const char* kPhsrOn       = "phsrOn";
inline constexpr const char* kPhsrRate     = "phsrRate";
inline constexpr const char* kPhsrDepth    = "phsrDepth";
inline constexpr const char* kPhsrFb       = "phsrFb";
inline constexpr const char* kPhsrMix      = "phsrMix";

inline constexpr const char* kChrOn        = "chrOn";
inline constexpr const char* kChrRate      = "chrRate";
inline constexpr const char* kChrDepth     = "chrDepth";
inline constexpr const char* kChrFb        = "chrFb";
inline constexpr const char* kChrMix       = "chrMix";

// Amp Head (Clean=0, Rust=1, Hot=2, Buzz=3)
inline constexpr const char* kAmpChannel   = "ampChannel";
inline constexpr const char* kAmpGain      = "ampGain";
inline constexpr const char* kAmpBass      = "ampBass";
inline constexpr const char* kAmpMid       = "ampMid";
inline constexpr const char* kAmpTreble    = "ampTreble";
inline constexpr const char* kAmpPresence  = "ampPresence";
inline constexpr const char* kAmpDepth     = "ampDepth";
inline constexpr const char* kAmpMaster    = "ampMaster";
inline constexpr const char* kAmpOutput    = "ampOutput";
inline constexpr const char* kAmpBright    = "ampBright";
inline constexpr const char* kAmpUseNam    = "ampUseNam";
inline constexpr const char* kAmpNormNam   = "ampNormNam";
inline constexpr const char* kAmpCabLink   = "ampCabLink";

// 9-Band Graphic EQ
inline constexpr const char* kEqBand[9] = {
    "eq65", "eq125", "eq250", "eq500", "eq1k", "eq2k", "eq4k", "eq8k", "eq16k"
};
inline constexpr const char* kEqHpf        = "eqHpf";
inline constexpr const char* kEqLpf        = "eqLpf";
inline constexpr const char* kEqMode       = "eqMode";   // 0=Classic, 1=API 550B, 2=SSL 4000, 3=Neve 1073

// API 550B 4-Band Stepped Proportional-Q EQ
inline constexpr const char* kApiLfFreq    = "apiLfFreq";
inline constexpr const char* kApiLfGain    = "apiLfGain";
inline constexpr const char* kApiLfPeak    = "apiLfPeak";
inline constexpr const char* kApiLmfFreq   = "apiLmfFreq";
inline constexpr const char* kApiLmfGain   = "apiLmfGain";
inline constexpr const char* kApiHmfFreq   = "apiHmfFreq";
inline constexpr const char* kApiHmfGain   = "apiHmfGain";
inline constexpr const char* kApiHfFreq    = "apiHfFreq";
inline constexpr const char* kApiHfGain    = "apiHfGain";
inline constexpr const char* kApiHfPeak    = "apiHfPeak";
inline constexpr const char* kApiFilter    = "apiFilter";
inline constexpr const char* kApiOut       = "apiOut";

// Neve 1073 3-Band Console EQ (stepped)
inline constexpr const char* kNeveHpf      = "neveHpf";      // 0=OUT, 1..4 = 50/80/160/300 Hz
inline constexpr const char* kNeveLfFreq   = "neveLfFreq";   // 35/60/110/220 Hz
inline constexpr const char* kNeveLfGain   = "neveLfGain";   // -16..+16 dB, 2 dB detents
inline constexpr const char* kNeveMidFreq  = "neveMidFreq";  // 360/700/1.6k/3.2k/4.8k/7.2k Hz
inline constexpr const char* kNeveMidGain  = "neveMidGain";  // -18..+18 dB, 3 dB detents
inline constexpr const char* kNeveHfGain   = "neveHfGain";   // 12 kHz shelf, -16..+16 dB, 2 dB detents
inline constexpr const char* kNeveInput    = "neveInput";    // drive into input transformer
inline constexpr const char* kNeveOut      = "neveOut";

// Chug Advanced (04-sub-c): the shared Chug module card (src/card/ModuleParams.cpp, chugModuleDesc) registered
// with the "chugAdv_" prefix, appended after every pre-existing parameter, plus the engine selector.
// Legacy "chug" stays the Legacy law; Advanced is used only while kChugAdvEngine = 1.
inline constexpr const char* kChugAdvPrefix   = "chugAdv_";
inline constexpr const char* kChugAdvChug     = "chugAdv_chug";
inline constexpr const char* kChugAdvLowCut   = "chugAdv_low_cut";
inline constexpr const char* kChugAdvFocus    = "chugAdv_focus_freq";
inline constexpr const char* kChugAdvTrim     = "chugAdv_out_trim";
inline constexpr const char* kChugAdvMode     = "chugAdv_mode";
inline constexpr const char* kChugAdvBypass   = "chugAdv_bypass";
inline constexpr const char* kChugAdvEngine   = "chugAdv_engine";   // 0 = Legacy (default), 1 = Advanced

// SSL 4000 E/G 4-Band Console EQ
inline constexpr const char* kSslType      = "sslType";    // 0=E (242 Black), 1=G (292 Pink)
inline constexpr const char* kSslHpf       = "sslHpf";
inline constexpr const char* kSslLpf       = "sslLpf";
inline constexpr const char* kSslLfFreq    = "sslLfFreq";
inline constexpr const char* kSslLfGain    = "sslLfGain";
inline constexpr const char* kSslLfBell    = "sslLfBell";
inline constexpr const char* kSslLmfFreq   = "sslLmfFreq";
inline constexpr const char* kSslLmfGain   = "sslLmfGain";
inline constexpr const char* kSslLmfQ      = "sslLmfQ";
inline constexpr const char* kSslLmfDiv3   = "sslLmfDiv3";
inline constexpr const char* kSslHmfFreq   = "sslHmfFreq";
inline constexpr const char* kSslHmfGain   = "sslHmfGain";
inline constexpr const char* kSslHmfQ      = "sslHmfQ";
inline constexpr const char* kSslHmfMul3   = "sslHmfMul3";
inline constexpr const char* kSslHfFreq    = "sslHfFreq";
inline constexpr const char* kSslHfGain    = "sslHfGain";
inline constexpr const char* kSslHfBell    = "sslHfBell";

// Dual Cab IR (Cab A & Cab B)
inline constexpr const char* kCabDynamics   = "cabDynamics";
inline constexpr const char* kCabAOn       = "cabAOn";
inline constexpr const char* kCabALevel    = "cabALevel";
inline constexpr const char* kCabAPan      = "cabAPan";
inline constexpr const char* kCabADelay    = "cabADelay";
inline constexpr const char* kCabAPhase    = "cabAPhase";
inline constexpr const char* kCabAHpf      = "cabAHpf";
inline constexpr const char* kCabALpf      = "cabALpf";
inline constexpr const char* kCabAMicPos   = "cabAMicPos";
inline constexpr const char* kCabAMicDist  = "cabAMicDist";

inline constexpr const char* kCabBOn       = "cabBOn";
inline constexpr const char* kCabBLevel    = "cabBLevel";
inline constexpr const char* kCabBPan      = "cabBPan";
inline constexpr const char* kCabBDelay    = "cabBDelay";
inline constexpr const char* kCabBPhase    = "cabBPhase";
inline constexpr const char* kCabBHpf      = "cabBHpf";
inline constexpr const char* kCabBLpf      = "cabBLpf";
inline constexpr const char* kCabBMicPos   = "cabBMicPos";
inline constexpr const char* kCabBMicDist  = "cabBMicDist";

// Post-FX: DLY + REV
inline constexpr const char* kDlyOn        = "dlyOn";
inline constexpr const char* kDlyTime      = "dlyTime";
inline constexpr const char* kDlyFb        = "dlyFb";
inline constexpr const char* kDlyTone      = "dlyTone";
inline constexpr const char* kDlyDrive     = "dlyDrive";
inline constexpr const char* kDlyMix       = "dlyMix";
inline constexpr const char* kDlyDuck      = "dlyDuck";
inline constexpr const char* kDlyPingPong  = "dlyPingPong";
inline constexpr const char* kDlySync      = "dlySync";  // choice: Free (dlyTime ms) / Host (dlyNote @ host tempo)
inline constexpr const char* kDlyNote      = "dlyNote";  // choice: 1/2, 1/4D, 1/4, 1/4T, 1/8D, 1/8, 1/8T, 1/16

inline constexpr const char* kShimmerOn = "shimmerOn";
inline constexpr const char* kShimmerPitch = "shimmerPitch";
inline constexpr const char* kShimmerDecay = "shimmerDecay";
inline constexpr const char* kShimmerDamping = "shimmerDamping";
inline constexpr const char* kShimmerDuck = "shimmerDuck";
inline constexpr const char* kShimmerMix = "shimmerMix";
inline constexpr const char* kShimmerFreeze = "shimmerFreeze";
// 23-tremolo: after the Doubler (Legacy position), before Delay; section postFxSecOn.
inline constexpr const char* kTremOn    = "tremOn";
inline constexpr const char* kTremMode  = "tremMode";   // choice: Standard, Harmonic, Stereo (= Tremolo::Mode)
inline constexpr const char* kTremShape = "tremShape";  // choice: Sine, Square, Saw (= Tremolo::Shape)
inline constexpr const char* kTremSync  = "tremSync";   // choice: Free (tremRate Hz) / Host (tremNote @ host tempo)
inline constexpr const char* kTremRate  = "tremRate";   // 0.1..20 Hz
inline constexpr const char* kTremNote  = "tremNote";   // same choices and order as dlyNote
inline constexpr const char* kTremDepth = "tremDepth";  // 0..100 %
inline constexpr const char* kTremPhase = "tremPhase";  // 0..180 deg, Stereo only
// 10-comp-connect: after Chug, before WOW (the Trance Gate goes between them); section PRE-FX.
inline constexpr const char* kCompOn      = "compOn";
inline constexpr const char* kCompMode    = "compMode";    // choice: VCA / Opt
inline constexpr const char* kCompThresh  = "compThresh";  // -60..0 dBFS
inline constexpr const char* kCompRatio   = "compRatio";   // 1..20
inline constexpr const char* kCompAttack  = "compAttack";  // 0.1..100 ms
inline constexpr const char* kCompRelease = "compRelease"; // 10..1000 ms
inline constexpr const char* kCompMix     = "compMix";     // 0..100 %
inline constexpr const char* kCompMakeup  = "compMakeup";  // -12..12 dB

// Trance Gate (23-trance-gate): after the Compressor, before the WOW. Section PRE-FX.
inline constexpr const char* kTgOn      = "tgOn";
inline constexpr const char* kTgSteps   = "tgSteps";   // 16, 32
inline constexpr const char* kTgRate    = "tgRate";    // 1/8, 1/16, 1/16T, 1/32
inline constexpr const char* kTgAttack  = "tgAttack";  // 1..200 ms
inline constexpr const char* kTgRelease = "tgRelease"; // 1..200 ms
inline constexpr const char* kTgSwing   = "tgSwing";   // 0..75 %
inline constexpr const char* kTgMix     = "tgMix";     // 0..100 %
inline constexpr const char* kTgTrigger = "tgTrigger"; // Host, Input
inline constexpr const char* kTgThresh  = "tgThresh";  // -60..0 dB
inline constexpr const char* kTgStep[32] = { // step levels 0..1
    "tgStep01", "tgStep02", "tgStep03", "tgStep04", "tgStep05", "tgStep06", "tgStep07", "tgStep08",
    "tgStep09", "tgStep10", "tgStep11", "tgStep12", "tgStep13", "tgStep14", "tgStep15", "tgStep16",
    "tgStep17", "tgStep18", "tgStep19", "tgStep20", "tgStep21", "tgStep22", "tgStep23", "tgStep24",
    "tgStep25", "tgStep26", "tgStep27", "tgStep28", "tgStep29", "tgStep30", "tgStep31", "tgStep32"};
// 23-reverse-delay: right after the Delay, before the reverbs; section postFxSecOn.
inline constexpr const char* kRdlOn      = "rdlOn";
inline constexpr const char* kRdlTime    = "rdlTime";    // 100..2000 ms, one reversed fragment
inline constexpr const char* kRdlSync    = "rdlSync";    // choice: Free (rdlTime) / Host (rdlNote @ host tempo)
inline constexpr const char* kRdlNote    = "rdlNote";    // same choices and order as dlyNote
inline constexpr const char* kRdlFb      = "rdlFb";      // 0..95 %
inline constexpr const char* kRdlMix     = "rdlMix";     // 0..100 %
inline constexpr const char* kRdlLowCut  = "rdlLowCut";  // 20..1000 Hz, in the loop
inline constexpr const char* kRdlHighCut = "rdlHighCut"; // 1000..16000 Hz, in the loop
inline constexpr const char* kRevMode      = "revMode";
inline constexpr const char* kRevDuck      = "revDuck";
inline constexpr const char* kRevOn        = "revOn";
inline constexpr const char* kRevDecay     = "revDecay";
inline constexpr const char* kRevMix       = "revMix";
inline constexpr const char* kRevShimmer   = "revShimmer";
inline constexpr const char* kRevDark      = "revDark";
inline constexpr const char* kRevLowCut    = "revLowCut";
inline constexpr const char* kRevHighCut   = "revHighCut";

// Pedal NAM (05-pedal-nam), appended last. A separate NAM slot without tone stack, in series before the Drive pedals (Pre-FX
// section). Off by default: old sessions and new instances are bit-identical to the build without it.
inline constexpr const char* kPedalNamOn   = "pedalNamOn";
inline constexpr const char* kPedalNamIn   = "pedalNamIn";   // input calibration before the model, -24..+24 dB
inline constexpr const char* kPedalNamOut  = "pedalNamOut";  // output trim after the model, -24..+24 dB
// 05-nam-pedal-chain: four pedals in a row, by the number of the pedal. The first is the one above; the others are appended last.
// The order in which they play is no parameter: BuzzRigProcessor::setPedalNamOrder().
struct PedalNamIds { const char *on, *in, *out; };
inline constexpr std::array<PedalNamIds, NamAmpEngine::kNumPedals> kPedalNam = {{
    {kPedalNamOn, kPedalNamIn, kPedalNamOut},
    {"pedalNam2On", "pedalNam2In", "pedalNam2Out"},
    {"pedalNam3On", "pedalNam3In", "pedalNam3Out"},
    {"pedalNam4On", "pedalNam4In", "pedalNam4Out"}}};

// Output limiter (24-limiter): after the Output Gain, before the safety clipper. Off by default. Sample peak, not true peak.
inline constexpr const char* kLimOn        = "limOn";
inline constexpr const char* kLimCeiling   = "limCeiling";   // -24..0 dBFS; above -1 the clipper behind it adds its own curve

// Pre-EQ (10-eq-connect): three bells after the Chorus, before the Amp; section MOD. Off by default.
inline constexpr const char* kPreEqOn      = "preEqOn";
inline constexpr const char* kPreEqFreq[PreEq::kBands] = {"preEq1Freq", "preEq2Freq", "preEq3Freq"}; // 40..16000 Hz
inline constexpr const char* kPreEqQ[PreEq::kBands]    = {"preEq1Q", "preEq2Q", "preEq3Q"};          // 0.3..8
inline constexpr const char* kPreEqGain[PreEq::kBands] = {"preEq1Gain", "preEq2Gain", "preEq3Gain"}; // -12..12 dB

// HM-2 (21-hm2), SAW in the editor: fifth pedal of DRIVE. Off by default.
inline constexpr const char* kHm2On        = "hm2On";
inline constexpr const char* kHm2Drive     = "hm2Drive";     // these four 0..100 %, 50 = centre of the reference knob
inline constexpr const char* kHm2Bass      = "hm2Bass";
inline constexpr const char* kHm2Treble    = "hm2Treble";
inline constexpr const char* kHm2Level     = "hm2Level";

// SUB (21-sub-block): octave down below 125 Hz, taken after Gate and Transpose, added after the Cab. Section PITCH. 0 % = off.
inline constexpr const char* kSubLevel     = "subLevel";     // 0..100 %
inline constexpr const char* kAirMix       = "airMix";       // 25-air: 0..100 %, card/modules/AirDesc.h

// EQ position (12-eq-position, R1): 0 = Pre-Cab (default, the only place of older builds), 1 = End: behind the time effects, before the
// Doubler in its Studio position.
inline constexpr const char* kEqPosition   = "eqPosition";

// Radio / Lo-Fi (15-radio-int): the module card (src/card/modules/RadioDesc.h) registered with the prefix "radio_". Behind Shimmer, in
// front of the EQ at the end of the chain. The one difference from the satellite: bypassed by default.
inline constexpr const char* kRadioPrefix  = "radio_";
inline constexpr const char* kRadioLowCut  = "radio_low_cut";
inline constexpr const char* kRadioHighCut = "radio_high_cut";
inline constexpr const char* kRadioDrive   = "radio_drive";
inline constexpr const char* kRadioMode    = "radio_mode";
inline constexpr const char* kRadioMono    = "radio_mono";
inline constexpr const char* kRadioNoise   = "radio_noise";
inline constexpr const char* kRadioMix     = "radio_mix";
inline constexpr const char* kRadioBypass  = "radio_bypass";

// Glitch / Stutter / Laser (17-glitch-int): the module card (src/card/GlitchCard.h) registered with the prefix "glitch_". Between
// Shimmer and Radio. As Radio, bypassed by default.
inline constexpr const char* kGlitchPrefix = "glitch_";
inline constexpr const char* kGlitchMode   = "glitch_mode";
inline constexpr const char* kGlitchRate   = "glitch_rate";
inline constexpr const char* kGlitchGrain  = "glitch_grain_len";
inline constexpr const char* kGlitchPitch  = "glitch_pitch_drop";
inline constexpr const char* kGlitchChaos  = "glitch_chaos";
inline constexpr const char* kGlitchFilter = "glitch_filter";
inline constexpr const char* kGlitchMix    = "glitch_mix";
inline constexpr const char* kGlitchSync   = "glitch_sync_daw";
inline constexpr const char* kGlitchBypass = "glitch_bypass";
inline constexpr const char* kGlitchBpm    = "glitch_free_bpm";
inline constexpr const char* kGlitchSmooth = "glitch_smooth";
inline constexpr const char* kGlitchSeed   = "glitch_seed";

// Multivoicer (20-multi-int): the module card (src/card/MultivoicerCard.h) registered with the prefix "mv_". In front of the drive
// or behind Radio. Bypassed by default.
inline constexpr const char* kMvPrefix   = "mv_";
inline constexpr const char* kMvKey      = "mv_key";
inline constexpr const char* kMvScale    = "mv_scale";
inline constexpr const char* kMvVoices   = "mv_voices";
inline constexpr const char* kMvDetune   = "mv_detune";
inline constexpr const char* kMvMix      = "mv_mix";
inline constexpr const char* kMvMode     = "mv_mode";
inline constexpr const char* kMvHumanize = "mv_humanize";
inline constexpr const char* kMvBypass   = "mv_bypass";
inline constexpr const char* kMvPosition = "mv_position";

// Guitar Synth (19-synth-int): the module card (src/card/modules/SynthDesc.h) registered with the prefix "synth_". Bypassed by default.
inline constexpr const char* kSynthPrefix = "synth_";
inline constexpr const char* kSynthBypass = "synth_bypass";

// IR ball (11-ir-sphere): the mix of the playing cab slots by turning a ball. Off by default.
inline constexpr const char* kIrBallOn       = "irBallOn";
inline constexpr const char* kIrBallRotation = "irBallRotation"; // -180..180 degrees, both ends are the same place
inline constexpr const char* kIrBallTilt     = "irBallTilt";     // -180..180 degrees
inline constexpr const char* kIrBallFocus    = "irBallFocus";    // 0..100 %

// Flanger (25-flanger): the module card (src/card/modules/FlangerDesc.h) with the prefix "flanger_". MOD, between Phaser and
// Chorus (R26). Off by default.
inline constexpr const char* kFlangerOn       = "flanger_on";
inline constexpr const char* kFlangerRate     = "flanger_rate";
inline constexpr const char* kFlangerDepth    = "flanger_depth";
inline constexpr const char* kFlangerFeedback = "flanger_feedback";
inline constexpr const char* kFlangerMix      = "flanger_mix";

// CHORD HOLD (25-freeze): the module card (src/card/modules/SpectralFreezeDesc.h) registered with the prefix "sfreeze_".
inline constexpr const char* kSfreezePrefix  = "sfreeze_";
inline constexpr const char* kSfreezeOn      = "sfreeze_on";
inline constexpr const char* kSfreezeHold    = "sfreeze_hold";
inline constexpr const char* kSfreezeLevel   = "sfreeze_level";
inline constexpr const char* kSfreezeAttack  = "sfreeze_attack";
inline constexpr const char* kSfreezeRelease = "sfreeze_release";

// Bitcrusher (26-crush): src/card/modules/BitcrusherDesc.h with the prefix "crush_". Between Glitch and Radio. Off by default.
inline constexpr const char* kCrushOn      = crush::kOn;
inline constexpr const char* kCrushBits    = crush::kBits;
inline constexpr const char* kCrushRate    = crush::kRate;
inline constexpr const char* kCrushMix     = crush::kMix;

// BOOST (24-lead): more level, gain and echoes for a solo, on top of the knobs, which stay where they are. Off by default.
inline constexpr const char* kBoostOn    = "boostOn";
inline constexpr const char* kBoostLevel = "boostLevel"; // 0..12 dB, behind the Cab, in front of the time effects
inline constexpr const char* kBoostGain  = "boostGain";  // 0..5, added to ampGain, together at most 10
inline constexpr const char* kBoostDelay = "boostDelay"; // 0..100 %, added to dlyMix (to 0 while the Delay is off), together at most 100

// Cab slots A..F (11-mir-dsp), one row per slot. Only A and B have Mic Position / Distance.
template <typename T>
struct CabSlotOf { T on, level, pan, delay, phase, hpf, lpf, mute, solo, micPos, micDist; };
inline constexpr std::array<CabSlotOf<const char*>, DualCabIR::kNumSlots> kCabSlots{{
    {kCabAOn, kCabALevel, kCabAPan, kCabADelay, kCabAPhase, kCabAHpf, kCabALpf, "cabAMute", "cabASolo",
     kCabAMicPos, kCabAMicDist},
    {kCabBOn, kCabBLevel, kCabBPan, kCabBDelay, kCabBPhase, kCabBHpf, kCabBLpf, "cabBMute", "cabBSolo",
     kCabBMicPos, kCabBMicDist},
    {"cabCOn", "cabCLevel", "cabCPan", "cabCDelay", "cabCPhase", "cabCHpf", "cabCLpf", "cabCMute", "cabCSolo",
     nullptr, nullptr},
    {"cabDOn", "cabDLevel", "cabDPan", "cabDDelay", "cabDPhase", "cabDHpf", "cabDLpf", "cabDMute", "cabDSolo",
     nullptr, nullptr},
    {"cabEOn", "cabELevel", "cabEPan", "cabEDelay", "cabEPhase", "cabEHpf", "cabELpf", "cabEMute", "cabESolo",
     nullptr, nullptr},
    {"cabFOn", "cabFLevel", "cabFPan", "cabFDelay", "cabFPhase", "cabFHpf", "cabFLpf", "cabFMute", "cabFSolo",
     nullptr, nullptr},
}};
} // namespace param

// 24-rig-ab: the parameters that belong to the project, not to side A or B: a side switch or a side copy leaves them alone.
// A factory program leaves the same ones alone and sets every other (24-presets). This is the only place that decides it
// (owner's decision R29). Every parameter not listed is part of a side. The stored
// side still contains the listed ones, so taking an entry out later gives them back their own values in old projects.
// Not parameters, never part of a side: MIDI Learn map, window scale, LEARN target, remembered Amp+Cab answer.
// The number of the factory program is kept per side (24-program-state).
inline constexpr const char* kAbSharedParams[] = {
    param::kInputGain, param::kStereoIn,                                                   // input
    param::kGateThresh, param::kKgOn, param::kKgThresh, param::kKgRelease, param::kKgHold, // both gates
    param::kKgRange, param::kKgHpf, param::kKgMode, param::kKgDetector, param::kKgBypass,
    param::kOutputGain, param::kLimOn, param::kLimCeiling,                                 // output
    param::kTunerMute,
    param::kBoostOn, param::kBoostLevel, param::kBoostGain, param::kBoostDelay,          // the foot of the player (24-lead)
};

// 05-routing-ux: where a loaded capture goes. Chosen by the user, or read from the gear type that the project keeps.
//   Pedal  -> Pedal NAM slot (no tone stack, input calibration + output trim)
//   Amp    -> Amp channel slot (NAM instead of the built-in tube amp); the Cab section is left as the user set it
//   AmpCab -> Amp channel slot; the capture already contains a cabinet, so the user is offered to switch the Cab off
//   IR     -> Cab slot A..F (turns the Cab section on)
enum class ModelKind { Pedal, Amp, AmpCab, IR };

// The gear types as the slots of a project store them: part of the state format.
namespace gear {
inline constexpr const char *kAmp = "amp", *kAmpCab = "amp-cab", *kPedal = "pedal", *kCab = "cab";
}

// Gear string -> kind. "pedal" -> Pedal, "amp-cab" -> AmpCab, "cab" -> IR, everything else (amp, outboard,
// space, empty) -> Amp, which is where those captures were loaded before this card.
ModelKind modelKindFromGear(const juce::String& gear) noexcept;

// What to do with the Cab section after an Amp+Cab capture is loaded. Ask = offer (default; a new instance takes the
// user's value for new projects).
enum class AmpCabChoice { Ask = 0, DisableCab = 1, KeepCab = 2 };

// 24-presets: sections of the program list. UserModel: programs made for the NAM model and the IRs of the user.
enum class ProgramGroup { Rhythm, Breakdown, Lead, Clean, Ambient, UserModel };

class BuzzRigProcessor : public juce::AudioProcessor,
                              public juce::ChangeBroadcaster,
                              private juce::Timer {
public:
    // Saved-state format version (root attribute "t3kStateVersion"; absent = 1).
    // 2 (19.12.2026): doublerSpread in ms 3..20 (was %), oct1/oct2 without hidden trims.
    // 3 (19.12.2026): gateThresh −96…0 dB (≤ −95.5 = off), was −80…0 (≤ −79.5 = off).
    // 4 (19.12.2026): pitchHq (bool, default false) switches Transpose to PolyPitchEngine (Ultra).
    // 5 (19.12.2026): ampOutput (dB, −60…+12, 0 = reference Output 50 %) + built-in amp trims; older states get
    //                 ampOutput = −trim of their channel (loudness kept), see fixes/amp-level.md.
    // 6 (20.12.2026): eqMode (0=Classic, 1=API, 2=SSL) and eqAnalog (removed in v7).
    // 7 (20.12.2026): eqAnalog removed; added authentic API 550B & SSL 4000 E/G EQ parameters; eqMode default 0 (Classic).
    static constexpr int kStateVersion = 7;

    // userSettingsFile: per-user settings (value of the Amp+Cab choice for new projects). Empty = nothing is read or
    // written (tests, tools); only createPluginFilter passes defaultUserSettingsFile().
    explicit BuzzRigProcessor(juce::File userSettingsFile = {});
    static juce::File defaultUserSettingsFile();
    ~BuzzRigProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    // 16-creative-live: both only mark the screens as stale and leave the sound to the base class.
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlockBypassed;
    void reset() override;
    // The live screens of CREATIVE and POST-FX: the editor opens one device and reads its frames (dsp/LiveScreen.h). Not a
    // parameter and not part of the state.
    LiveScreen& liveScreen() noexcept { return live_; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    // 24-program-state: 0 also for a rig that came from no program: the wrappers of JUCE need a valid number. See getProgramStatus().
    int getCurrentProgram() override { return std::max(0, currentProgram_.load(std::memory_order_relaxed)); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts_; }
    // Load of the DYNAMICS speaker after the last block, 0..1 (tests). Audio thread.
    float getCabDynamicsLoad() const noexcept { return cabEngine_.dynamicsLoad(); }

    // Async NAM & IR Loading (runs file parsing on worker thread, notifies UI via ChangeBroadcaster)
    void loadNamFileAsync(int ampChannel,
                          const juce::File& namFile,
                          const juce::String& displayName = {},
                          int toneId = 0,
                          int modelId = 0,
                          const juce::String& gear = "amp",
                          std::function<void(const juce::String& error)> onDone = {},
                          bool applySideEffects = true);
    void clearNamSlot(int ampChannel);
    // Pedal NAM slot (05-pedal-nam). Independent of the four amp slots; a failed load keeps the previous model.
    // Four of them (05-nam-pedal-chain): `pedal` is the number 0..3 that also picks the parameters, param::kPedalNam[pedal], not the
    // place in the chain. Without a number: the first one.
    void loadPedalNamFileAsync(int pedal,
                               const juce::File& namFile,
                               const juce::String& displayName = {},
                               int toneId = 0,
                               int modelId = 0,
                               std::function<void(const juce::String& error)> onDone = {},
                               bool applySideEffects = true);
    void loadPedalNamFileAsync(const juce::File& namFile,
                               const juce::String& displayName = {},
                               int toneId = 0,
                               int modelId = 0,
                               std::function<void(const juce::String& error)> onDone = {},
                               bool applySideEffects = true) {
        loadPedalNamFileAsync(0, namFile, displayName, toneId, modelId, std::move(onDone), applySideEffects);
    }
    void clearPedalNam(int pedal = 0);
    NamSlotInfo getPedalNamInfo(int pedal = 0) const { return ampEngine_.getPedalInfo(pedal); }
    // Any .nam is taken (R93). What to tell the user if the file says it is not a capture of a pedal; "" = nothing to say.
    juce::String getPedalNamHint(int pedal) const;
    // The numbers of the pedals from the first that plays to the last. Saved with the rig, not a parameter. Message thread; false:
    // not an order, nothing changes. A pedal takes its model and its parameters along; under sound the change is a short fade.
    NamAmpEngine::PedalOrder getPedalNamOrder() const noexcept { return ampEngine_.getPedalOrder(); }
    bool setPedalNamOrder(const NamAmpEngine::PedalOrder& order);
    bool movePedalNam(int from, int to); // places in the chain, 0..3; the pedals between them move up
    NamSlotInfo getNamSlotInfo(int ampChannel) const { return ampEngine_.getSlotInfo(ampChannel); }
    // A picked or restored model that is not in its slot yet (the info above may already name it).
    bool isNamLoadPending(int ampChannel) const { return ampEngine_.isLoadPending(ampChannel); }
    bool isPedalNamLoadPending(int pedal = 0) const { return ampEngine_.isPedalLoadPending(pedal); }

    void loadCabIrFileAsync(int cabIndex,
                            const juce::File& irFile,
                            const juce::String& displayName = {},
                            int toneId = 0,
                            int modelId = 0,
                            std::function<void(const juce::String& error)> onDone = {},
                            bool applySideEffects = true,
                            bool byProgram = false); // true: what it switches on is no movement of the user
    // Routed load (05-routing-ux): one entry for every captured-gear type. `slot` is the Amp channel 0..3 for Amp/AmpCab,
    // the Cab 0..5 for IR and ignored for Pedal, which is the first Pedal NAM. A failed load changes nothing (no slot, parameter or channel switch).
    // With `selectOnSuccess` a successful Amp/AmpCab load also makes its channel the active one (after the model is in).
    void loadModelRoutedAsync(ModelKind kind,
                              int slot,
                              const juce::File& file,
                              const juce::String& displayName,
                              int toneId,
                              int modelId,
                              const juce::String& gear,
                              bool selectOnSuccess,
                              std::function<void(const juce::String& error)> onDone = {});

    // Amp+Cab offer: pending after an Amp+Cab load while the choice is Ask and the Cab section is on.
    // The editor shows it; resolve on the message thread. `remember` stores the answer for later Amp+Cab loads.
    bool isAmpCabOfferPending() const noexcept { return ampCabOfferPending_.load(std::memory_order_acquire); }
    void resolveAmpCabOffer(bool disableCab, bool remember);
    AmpCabChoice getAmpCabChoice() const noexcept { return static_cast<AmpCabChoice>(ampCabChoice_.load(std::memory_order_relaxed)); }
    void setAmpCabChoice(AmpCabChoice c) noexcept { ampCabChoice_.store(static_cast<int>(c), std::memory_order_relaxed); }
    // Value new instances start with; a restored project keeps its own. Message thread only (file access).
    bool hasUserSettings() const noexcept { return userSettingsFile_ != juce::File(); }
    AmpCabChoice getAmpCabChoiceForNewProjects() const;
    bool saveAmpCabChoiceForNewProjects(); // writes the current choice and reports it in the status line; false = not saved
    // True while the Cab section is off because an Amp+Cab load switched it off (a later Amp load switches it back on).
    bool isCabAutoDisabled() const noexcept { return cabAutoOff_.load(std::memory_order_relaxed); }

    void loadBuiltinCab(int cabIndex, int builtinPresetIndex);
    void selectCabPreset(int cabIndex, int presetIndex);
    void clearCustomCabIr(int cabIndex); // C..F become empty, A and B play the built-in cabinet
    // Why the file last asked for is not in the slot, "" if nothing is wrong: a failed pick (the slot plays on as it was) or a
    // file of the project that is missing or broken (C..F are silent then, A and B play a built-in cabinet).
    juce::String getCabSlotError(int cabIndex) const;
    CabSlotInfo getCabSlotInfo(int cabIndex) const { return cabEngine_.getSlotInfo(cabIndex); }
    bool isCabIrLoadPending(int cabIndex) const { return cabEngine_.isLoadPending(cabIndex); }
    int getNumCabConvolutions() const { return cabEngine_.liveConvolutions(); }
    juce::uint64 getCabConvolutionRuns() const { return cabEngine_.convolutionRuns(); } // so far; a slot that is off adds none

    // Slots that are heard while the CAB section is on, by the values the audio thread uses.
    DualCabIR::SlotMask getPlayingCabSlots() const noexcept { return DualCabIR::sounding(readCabParams(), cabEngine_.slotsWithIr()); }

    // ---- 11-cab-align, 11-mir-align6: line up what the convolutions of the playing slots hold (message thread) ----
    // measure compares every playing slot with one of them, the reference, and only suggests: the Delay of each, and its Phase so
    // that it matches the reference (whose Phase is never written). apply writes the suggestion as one host gesture, undo puts back
    // exactly the values from before. A slot that is unlike the reference or needs more Delay than it has stays as it is. The levels
    // are left to matchCabLevels(). A suggestion ends with another IR, Delay or Phase of a slot in it, with a slot that joins or leaves,
    // another reference, side, project or preset; undo with any later change of what apply wrote. Nothing is saved.
    struct CabAlign {
        enum class State {
            Idle, Suggested, Applied, Undone,
            Unsure,       // no slot fits the reference: nothing to apply, each slot says why
            TooFew,       // fewer than two slots play
            ReferenceOff, // the chosen reference does not play
            Busy,         // an IR is still being read, or the sides are being exchanged
            Outdated      // what was measured has changed: measure again
        };
        struct Slot {
            bool compared = false;                             // it played when ALIGN was pressed
            IrMulti::Reason reason = IrMulti::Reason::noMatch; // matched: delayMs and inverted are the suggestion
            float delayMs = 0.0f;                              // on the grid of the parameter
            bool inverted = false;                             // Phase as it is after APPLY
            float match = 0.0f;                                // 0..1, correlation with the reference at the best shift
            bool fits() const noexcept { return compared && reason == IrMulti::Reason::matched; }
        };
        State state = State::Idle;
        std::array<Slot, DualCabIR::kNumSlots> slots{};
        int reference = -1;
        bool alreadySet = false; // Suggested, and every value is there
        bool canUndo = false;    // undoCabAlignment() has something to put back
        bool undoLevels = false; // and that is LEVEL, not Delay and Phase
    };
    CabAlign getCabAlignment();
    void measureCabAlignment(); // some 10 ms of work per slot
    void applyCabAlignment();
    void undoCabAlignment(); // the newer one of APPLY and matchCabLevels(); once more: the other one
    // 11-mir-level: sets the Level of every playing slot so that it is as loud as the reference on what was played into the cabinets
    // in the last seconds, or on a mean guitar if nothing was (dsp/CabLoudness.h). One host gesture. The Level of the reference stays,
    // unless another slot would leave the range of the knob: then all move together. The result is shown until anything about a
    // playing slot changes, undo ends with another Level, IR, side, project or preset.
    struct CabLevels {
        CabAlign::State state = CabAlign::State::Idle; // Applied, Undone, Unsure (a silent slot, or too far apart), TooFew, ReferenceOff, Busy
        struct Slot { bool set = false; float beforeDb = 0.0f, afterDb = 0.0f; };
        std::array<Slot, DualCabIR::kNumSlots> slots{};
        int reference = -1;
        float groupDb = 0.0f;    // by how much all moved to stay in the range
        bool alreadySet = false; // Applied, and nothing had to change
        bool heard = false;      // by the guitar just played, not by the mean one
    };
    CabLevels getCabLevels();
    void matchCabLevels();
    static constexpr int kCabAlignAuto = -1; // the first slot that plays
    void setCabAlignReference(int slot);
    int getCabAlignReference() const noexcept { return cabAlignChoice_; }
    // All slots that play were lined up by APPLY, or found so by ALIGN, and nothing has changed since. False also means "not known":
    // a project that was saved lined up has to be measured once.
    bool areCabSlotsAligned() const;

    // Message-thread housekeeping: reports PDC after pitchHq changes, reclaims retired NAM DSP objects,
    // syncs lock-free MIDI overrides back to APVTS/host. Driven by the processor's own timer (works with
    // the editor closed: automation / host generic UI); safe to call additionally from the editor.
    // Also publishes NAM/IR loader side-effects (ampUseNam, cabSecOn, cabA/BOn) to APVTS/host; offline
    // tools without a running message loop call it directly after a load (message thread only).
    void performHousekeeping();

    // Lock-free UI telemetry
    float getInputLevelDb() const noexcept  { return uiInDb_.load(std::memory_order_relaxed); }
    float getOutputLevelDb() const noexcept { return uiOutDb_.load(std::memory_order_relaxed); }
    float getGateOpen() const noexcept      { return uiGateOpen_.load(std::memory_order_relaxed); }
    // Studio Gate telemetry: true while the detector really listens to the External Key bus (false = DI / Internal).
    bool isKeyDetectorExternal() const noexcept { return uiKeyExternal_.load(std::memory_order_relaxed); }
    // Stereo sample peak after the FUZZ switch fade, before SAW. Linear, can exceed unity.
    float consumeFuzzPeak() noexcept { return uiFuzzPeak_.exchange(0.0f, std::memory_order_relaxed); }

    // 08-gate-ui: Key bus enabled by the host (independent of kgOn / kgDetector) and its peak since the previous call
    // (linear, 0 when nothing arrived). Both atomics are written by processBlock and polled by the editor timer.
    bool isKeyBusConnected() const noexcept { return uiKeyBusConnected_.load(std::memory_order_relaxed); }
    float takeKeyPeak() noexcept { return uiKeyPeak_.exchange(0.0f, std::memory_order_relaxed); }
    // 16-ui-mod-eq: where the LFO of Phaser (0), Flanger (1) and Chorus (2) stands, in cycles; written once per block.
    float getModPhase(int effect) const noexcept { return uiModPhase_[static_cast<size_t>(effect)].load(std::memory_order_relaxed); }
    float getChugActivity() const noexcept  { return uiChugActivity_.load(std::memory_order_relaxed); }
    // 10-comp-connect: largest gain reduction in the last block, dB >= 0 (0 while the compressor is off).
    float getCompReductionDb() const noexcept { return uiCompGrDb_.load(std::memory_order_relaxed); }
    // 24-limiter: gain reduction to show, dB >= 0: the largest of the last half second, then falling. Any number of
    // readers: performHousekeeping() is the only one that takes the maximum out of the limiter.
    float getLimiterReductionDb() const noexcept { return uiLimGrDb_.load(std::memory_order_relaxed); }
    // True once after the sample peak at the compressor input went above 0 dBFS while it was on; clears the flag.
    bool takeCompOverload() noexcept { return uiCompOver_.exchange(false, std::memory_order_relaxed); }
    ChromaticTuner::Reading getTunerReading() const noexcept { return tuner_.getReading(); }
    float getDelayEffectiveMs() const noexcept { return uiDlyTimeMs_.load(std::memory_order_relaxed); }
    // 23-reverse-delay: rdlNote at the last processed tempo, ms; not clamped to the 100..2000 ms of the line.
    int getTranceGateStep() const noexcept { return tranceGate_.uiStep(); } // -1: off or waiting
    float getReverseNoteMs() const noexcept { return uiRdlNoteMs_.load(std::memory_order_relaxed); }
    float getDelayHostBpm() const noexcept     { return uiDlyBpm_.load(std::memory_order_relaxed); }
    juce::String getLastStatusMessage() const;

    // ---- 16-tabs integration ----
    // MIDI Learn: arm / forget from the message thread; the map is saved with the project (not with presets).
    MidiLearn& getMidiLearn() noexcept { return midiLearn_; }
    // processBlock time / block duration: smoothed average and the peak since the previous takeCpuPeak().
    float getCpuLoad() const noexcept { return uiCpuLoad_.load(std::memory_order_relaxed); }
    float takeCpuPeak() noexcept { return uiCpuPeak_.exchange(0.0f, std::memory_order_relaxed); }
    // Actual internal oversampling of the running blocks of one area of the chain (message thread).
    enum class Area { None, PreFx, Pitch, Drive, Mod, Amp, Cab, PostFx, Eq, Creative };
    juce::String describeOversampling(Area area) const;
    // 15-radio-int: the knobs as the core gets them; the editor asks its own core for the band that results.
    SynthStage::Params readSynthParameters() const noexcept {
        return SynthStage::snapshot([this](const char* id) { return getRaw(id); });
    }
    SynthStage::Notes synthNotes() const noexcept { return synth_.notes(); }
    float synthLevel() const noexcept { return synth_.level(); }
    RadioLoFi::Parameters readRadioParameters() const noexcept;
    // 25-freeze: the knobs as the stage gets them (off with the POST-FX section), and whether a chord is held now.
    SpectralFreezeStage::Params readChordHoldParameters() const noexcept;
    bool isChordHeld() const noexcept { return chordHold_.holding(); }
    // 26-crush: the knobs as the effect gets them.
    BitcrusherStage::Params readCrushParameters() const noexcept {
        return BitcrusherStage::read([this](const char* id) { return getRaw(id); });
    }
    // 17-glitch-int: the knobs as the core gets them, and the grid step it plays (-1: none), for the indicators of the card.
    GlitchCore::Params readGlitchParameters() const noexcept;
    std::int64_t getGlitchStep() const noexcept { return glitch_.uiStep(); }
    // 20-multi-int: the knobs as the core gets them, and the notes that sound, for the lanes of the card.
    // Each voice has its own switch, interval, level, panorama, detune and delay (20-voice-edit, 20-voice-time).
    MultivoicerStage::Params readMultivoicerParameters() const noexcept;
    MultivoicerStage::Notes getMultivoicerNotes() const noexcept { return multivoicer_.notes(); }
    bool isMultivoicerKeyHeld(int note) const noexcept { return multivoicer_.isKeyHeld(note); }
    GrainCloudStage::Params readCloudParameters() const noexcept; // 25-cloud
    // 24-sections: PreFx, Pitch, Drive, Mod only. On = own switch and the switch shared by the pair (see kSecPreFxOn).
    struct SectionIds { const char* own; const char* shared; const char* siblingOwn; };
    static SectionIds sectionIds(Area area) noexcept;
    bool isSectionOn(Area area) const noexcept;
    // 10-eq-bypass: the Pre-EQ follows preEqOn only. false: a rig saved before that, where it also goes off with MOD (own switch or
    // that of the pair). Not a host parameter: root attribute "preEqLaw"="own" of the state, absent = false. New rigs and programs: true.
    bool hasPreEqOwnSwitch() const noexcept { return preEqOwnSwitch_.load(std::memory_order_relaxed); }
    bool isPreEqOn() const noexcept { return getBool(param::kPreEqOn) && (hasPreEqOwnSwitch() || isSectionOn(Area::Mod)); }
    // 13-fx-tails (R91): switched off, by its button or with POST-FX, the Delay, the Reverse Delay, the Reverb and the Shimmer ring out.
    // false: a rig saved before that, where OFF cuts them. As above: root attribute "fxTailLaw"="ring", absent = false.
    bool hasRingingFxTails() const noexcept { return fxTailsRing_.load(std::memory_order_relaxed); }
    // Those that are off and still heard, any thread.
    enum : int { kDelayRings = 1, kReverseDelayRings = 2, kReverbRings = 4, kShimmerRings = 8 };
    int getRingingFx() const noexcept { return getBool(param::kTunerMute) ? 0 : fxRinging_.load(std::memory_order_relaxed); } // the mute drops them
    // Message thread. Switches this section only: if the shared switch is off, turning one section on leaves the other off.
    void setSectionOn(Area area, bool on);
    // User presets: the whole rig (parameters and NAM/IR references) in one XML file. MIDI Learn and the window
    // scale belong to the project and are kept. Returns an empty string on success; a rejected file changes nothing.
    juce::String saveUserPreset(const juce::File& file);
    juce::String loadUserPreset(const juce::File& file);
    // ---- 24-rig-ab: two sides of the whole rig, 0 = A, 1 = B (message thread) ----
    // The active side is the live state: what the host automates, saves and undoes. The other one is a stored copy of it (parameters,
    // DRT / OD laws, NAM and IR references) and costs neither CPU nor loaded models. Until something is put there it is empty.
    // A switch reads the files of the other side first; if one is missing or broken, nothing changes and the playing side goes
    // on. Then the output fades out, everything is exchanged in silence and fades in with the new latency. Equal sides: no gap.
    // performHousekeeping() carries a switch on; the first step is taken at once, so without audio and files it is complete here.
    struct AbStatus {
        int active = 0;
        bool otherEmpty = true;
        bool busy = false;     // a switch or a copy onto the playing side is under way
        juce::String error;    // why the last one was refused; empty after the next successful action
    };
    AbStatus getAbStatus() const;
    void selectAbSide(int side);   // an empty side starts as a copy of the playing one
    void copyAbSide(int fromSide); // onto the other side; copying an empty side is refused
    // 16-ui-rig-safe: a copy over a side that is in use is asked for first. The plan says what it would do and comes back with the
    // answer: if another rig has been put in place on either side meanwhile, nothing is copied and the result is false.
    struct AbCopy {
        int from = 0, active = 0;
        bool replaces = false; // both sides are in use: a rig would be lost
        std::uint32_t rig = 0, sides = 0;
        bool operator==(const AbCopy&) const = default;
    };
    AbCopy planAbCopy(int fromSide) const;
    bool isAbCopyCurrent(const AbCopy& plan) const { return !getAbStatus().busy && plan == planAbCopy(plan.from); }
    bool copyAbSide(const AbCopy& plan);
    struct AbSide { juce::String amp, program; }; // the amp it plays, the preset file or factory program it came from (empty: none)
    AbSide describeAbSide(int side) const;
    // ---- 24-relink: files of either side that are not where the project says (message thread) ----
    // The rig plays without them and keeps the references, also through save and open. One entry per file, however often it is used.
    // startRelink() searches in the background. Files with the saved content are put in at once; `unsure` has those only the name
    // speaks for, and they wait for confirmRelink(). Until then, and after cancelRelink(), nothing has changed.
    std::vector<MissingFile> getMissingFiles();
    std::uint32_t getMissingFilesRevision() const noexcept { return missingRevision_.load(); } // changes when the list may have
    struct RelinkStatus {
        bool searching = false;
        std::vector<RelinkSearch::Match> unsure;
        std::vector<RelinkSearch::Match> refused; // of the last search, with the reason
        juce::String message;
    };
    const RelinkStatus& getRelinkStatus() const noexcept { return relink_; }
    void startRelink(const juce::File& fileOrFolder, const std::vector<MissingFile>& wanted);
    void confirmRelink(const MissingFile& missing);
    void cancelRelink();
    // Editor scale in percent (100 / 150 / 200), stored with the project.
    int getUiScalePercent() const noexcept { return uiScalePct_.load(std::memory_order_relaxed); }
    static constexpr std::array<int, 6> kUiScales{100, 110, 125, 150, 175, 200};
    // The nearest of kUiScales: a project may hold any number.
    void setUiScalePercent(int pct) noexcept {
        int best = kUiScales.front();
        for (const int s : kUiScales)
            if (std::abs(s - pct) < std::abs(best - pct)) best = s;
        uiScalePct_.store(best, std::memory_order_relaxed);
    }

    // ---- 23-autogain: LEARN, input trim calibration ----
    // Everything here belongs to the message thread. Nothing but startInputLearn() (the editor's button) starts a
    // measurement: no parameter, no MIDI, no state restore. The result is the ABSOLUTE inputGain, written by
    // performHousekeeping() as one automation gesture, so a knob turned during the measurement is overwritten.
    // setStateInformation() / setCurrentProgram() (any thread) and cancelInputLearn() discard the measurement.
    struct InputLearnOutcome {
        enum class Kind { None, Applied, TooQuiet, Cancelled };
        Kind kind = Kind::None;
        float gainDb = 0.0f, measuredDb = 0.0f; // Applied only
        int targetDb = -12;                     // Applied only
        bool limited = false, clipped = false, nonFinite = false;
        std::uint32_t serial = 0;               // +1 for every finished or cancelled measurement
    };
    void startInputLearn();
    void cancelInputLearn();
    bool isInputLearning() const noexcept { return learnPending_ && learnEpoch_.load() == learnStartEpoch_; }
    float getInputLearnProgress() const noexcept { return calibrator_.progress(); }
    const InputLearnOutcome& getInputLearnOutcome() const noexcept { return learnOutcome_; }
    // The editor holds the result back while the user drags the INPUT knob (no nested gesture, no fight).
    void setInputLearnHold(bool hold) noexcept { learnHold_ = hold; }
    // Target peak level: -18, -12 (default) or -6 dBFS. Editor data saved with the project, not a parameter.
    int getInputLearnTarget() const noexcept { return learnTargetDb_.load(std::memory_order_relaxed); }
    void setInputLearnTarget(int db) noexcept { learnTargetDb_.store(db <= -15 ? -18 : db >= -9 ? -6 : -12, std::memory_order_relaxed); }

    // 21-hm2: the core keeps the quiet output of its reference. This constant puts it, all knobs at the centre, at the mean
    // loudness of the four other pedals at their defaults (iterations/21-hm2-level.py).
    static constexpr float kHm2MakeupDb = 13.0f;

    // 07-drive-chain (R99): GRIT -> OD -> DIRT -> FUZZ -> SAW, each with its own switch. Every pedal brings the delay of its 4x
    // oversampler, 4.5 samples and a little more from the filters around the clipper. A pedal that is off is replaced by a plain delay of whole samples, so
    // the time through DRIVE is the same whatever is on, also with the section off (iterations/07-drive-chain.md).
    static constexpr std::array<int, 5> kDriveDelay{4, 4, 5, 5, 4};
    static constexpr int kDriveLatency = 22; // their sum

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    // 24-names: the names the choices of a parameter had before they were renamed, in the same order; empty = never renamed.
    // Hosts and scripts may still send them as text.
    static juce::StringArray getOldChoiceNames(const juce::String& paramId);
    static juce::StringArray getFactoryPresetNames();
    static ProgramGroup getProgramGroup(int index); // of a factory program, for the list in the editor
    // 24-program-state: the program the playing rig came from. Saved with the project, with each side and with a user preset;
    // restoring it applies nothing. `modified` is found by comparing with the program, so it follows undo and a knob turned back.
    // kAbSharedParams do not count, nor does which NAM and IR of the user programs 7 and 8 play. Message thread.
    struct ProgramStatus {
        int index = -1;         // -1: none (a new instance, a project saved before this)
        bool modified = false;
        std::uint32_t rig = 0;  // another number: another rig was put in place of the playing one
    };
    ProgramStatus getProgramStatus();
    // 16-ui-preset-mark: the preset file the playing side was last loaded from or saved to with success. `modified` is found by
    // comparing with what was loaded or saved: every parameter of the file, the laws of the state and the content of the NAM and IR
    // slots. Kept per side as long as the plug-in lives, not in the project. Message thread.
    struct UserPresetStatus {
        juce::String name;      // empty: the side did not come from a preset file
        bool modified = false;
    };
    UserPresetStatus getUserPresetStatus();
    static constexpr const char* kUserPresetPrefix = "USER: "; // how such a name is shown: a file may be called like a factory program

private:
    float getRaw(const char* paramId) const noexcept;
    bool getBool(const char* paramId) const noexcept { return getRaw(paramId) >= 0.5f; }
    void setStatusMessage(const juce::String& msg);
    bool writeAmpCabChoiceSetting() const;
    void updateReportedLatency();
    void publishPendingValues(); // message thread: CC and loader values the audio already uses -> parameters

    // 11-cab-align, 11-mir-align6
    struct CabAlignValues { // raw Delay and Phase of every slot
        std::array<float, DualCabIR::kNumSlots> delay{}, phase{};
    };
    struct CabAlignKey {
        std::array<juce::uint32, DualCabIR::kNumSlots> ir{};
        std::array<std::array<float, 2>, DualCabIR::kNumSlots> knobs{}; // Position / Distance where they are the IR
        std::uint32_t rig = 0;
        int side = 0;
        bool operator==(const CabAlignKey&) const = default;
    };
    struct CabAlignMark { // what a result belongs to: these slots with these IRs and values
        CabAlignKey key;
        DualCabIR::SlotMask slots{};
        CabAlignValues values;
    };
    CabAlignKey cabAlignKey() const;
    CabAlignKey cabAlignKey(const DualCabIR::SlotParams& slots) const;
    CabAlignValues readCabAlignValues() const;
    bool stillTrue(const CabAlignMark& mark) const;
    void pollCabAlignment(); // drops what no longer fits
    struct CabAlignUndo {
        CabAlignMark after;
        std::array<std::array<float, 2>, DualCabIR::kNumSlots> before{}; // normalised Delay and Phase
    };
    // The IRs of the slots that play and the slot to compare with. Idle: read; otherwise why not.
    struct CabIrs {
        std::array<juce::AudioBuffer<float>, DualCabIR::kNumSlots> ir; // empty: does not play
        double rate = 0.0;
        int reference = -1;
    };
    CabAlign::State readPlayingIrs(const CabAlignKey& key, const DualCabIR::SlotMask& plays, CabIrs& out);
    struct CabLevelMark { // what a result of matchCabLevels() belongs to
        CabAlignKey key;
        DualCabIR::SlotMask slots{};
        std::array<float, DualCabIR::kNumSlots> level{};
        std::array<std::array<float, 4>, DualCabIR::kNumSlots> tone{}; // HPF, LPF, Position, Distance
    };
    CabLevelMark readCabLevelMark() const;
    static bool sameCabLevels(const CabLevelMark& mark, const CabLevelMark& now, bool withTone);
    struct CabLevelUndo {
        CabLevelMark after;
        std::array<float, DualCabIR::kNumSlots> before{}; // normalised
    };
    CabLevels cabLevels_;
    CabLevelMark cabLevelMark_; // of cabLevels_
    std::optional<CabLevelUndo> cabLevelUndo_;
    bool cabLevelsNewer_ = false; // than APPLY: UNDO takes it first
    CabAlign cabAlign_;
    CabAlignMark cabAlignMark_; // of cabAlign_; its slots are those that played
    int cabAlignChoice_ = kCabAlignAuto;
    std::optional<CabAlignUndo> cabAlignUndo_;
    std::optional<CabAlignMark> cabAligned_; // what areCabSlotsAligned() knows
    std::atomic<std::uint32_t> rigEpoch_{0}; // +1 with every rig that replaces the playing one: project, preset, program, side

    // Saved state. The rig is what a side or a user preset holds; `withProject` adds MIDI map, scale and LEARN target.
    std::unique_ptr<juce::XmlElement> createRigXml(bool withProject);
    void completeRigXml(juce::XmlElement& rig) const; // adds parameters an older build did not know, migrates to kStateVersion
    // fromSide: keeps kAbSharedParams and the Amp+Cab answer, loads only files that are not in their slot yet, empties the others.
    void restoreRig(juce::XmlElement& rig, bool fromSide);
    void writeRigExtras(juce::XmlElement& rig, bool withProject); // what createRigXml() adds to the parameters: laws, slots, routing

    // 16-ui-preset-mark
    struct SlotContent {
        juce::String path;         // of the file; empty: none
        FileFingerprint content;
        int builtin = -1;          // cabinets without a file
    };
    using SlotContents = std::array<SlotContent, static_cast<size_t>(NamAmpEngine::kNumChannels + NamAmpEngine::kNumPedals + DualCabIR::kNumSlots)>; // amps, pedals, cabinets
    static void readSlotContents(const juce::XmlElement& rig, SlotContents& out); // slots the rig does not mention stay as they are in `out`
    struct PresetBase {
        juce::String name;
        std::vector<float> values; // normalised, in the order of getParameters()
        juce::StringArray laws;
        NamAmpEngine::PedalOrder pedalOrder{};
        SlotContents slots;
    };
    std::shared_ptr<const PresetBase> makePresetBase(const juce::File& file, const juce::XmlElement& saved);
    std::array<std::shared_ptr<const PresetBase>, 2> presetBase_; // by side; under abMutex_
    std::shared_ptr<const PresetBase> presetSlotsOf_;             // message thread: the preset presetSlotsModified_ belongs to
    bool presetSlotsModified_ = false;

    // 24-relink. missing_: the elements of the state whose files were not there, by slot ("NAM2", "PEDAL", "PEDAL2", "CAB0"). One counts while
    // its slot is empty (Amp, Pedal, Cab C..F) or plays a built-in cabinet; clearing the slot or choosing a built-in one drops it.
    std::unique_ptr<juce::XmlElement> missingElement(const juce::String& slot) const;
    void setMissing(const juce::String& slot, const juce::XmlElement* element); // null: none
    void rememberFingerprint(const juce::File& file);                           // loader thread
    void writeFingerprint(juce::XmlElement& element) const;
    void pollRelink();
    int applyRelink(const RelinkSearch::Match& match); // number of places
    juce::uint32 startCabPick(int cabIndex); // forgets the error of the slot; the number tells a late failure from the current pick
    std::array<juce::String, DualCabIR::kNumSlots> cabErrors_;
    std::array<juce::uint32, DualCabIR::kNumSlots> cabPicks_{};
    mutable std::mutex filesMutex_;                    // the maps and cabErrors_: the host may save on any thread
    std::map<juce::String, std::unique_ptr<juce::XmlElement>> missing_;
    std::map<juce::String, FileFingerprint> fingerprints_; // by full path
    std::atomic<std::uint32_t> missingRevision_{0};
    RelinkStatus relink_;
    std::shared_ptr<RelinkSearch> relinkSearch_;
    juce::ThreadPool relinkPool_{1}; // not loaderPool_: a search through a large folder must not hold up a side switch

    // 24-rig-ab
    enum class AbStage { Idle, Preparing, Muting, Loading, Settling };
    struct AbProbe { std::atomic<bool> done{false}; juce::String error; }; // error: read after done
    void startAb(int side, bool copy);
    void advanceAb();
    void applyAb();
    void finishAb(const juce::String& error);
    bool isRigLive(const juce::XmlElement& rig); // the playing side already is this rig
    bool isAudioRunning() const noexcept { return juce::Time::getMillisecondCounter() - abBlockMs_.load(std::memory_order_relaxed) < 250u; }
    mutable std::mutex abMutex_;                  // abActive_, abOther_: the host may save on any thread
    int abActive_ = 0;
    std::unique_ptr<juce::XmlElement> abOther_;   // the side that is not playing, always complete and of kStateVersion; null = empty
    std::atomic<std::uint32_t> abEpoch_{0};       // +1 with every restored state: a running switch is dropped
    std::atomic<int> loadsInFlight_{0};           // NAM and IR loads whose completion has not run yet
    // Message thread
    AbStage abStage_ = AbStage::Idle;
    int abWanted_ = 0;
    bool abCopy_ = false;                         // the stored side is copied onto the playing one, which stays active
    std::uint32_t abStartEpoch_ = 0;
    std::shared_ptr<AbProbe> abProbe_;
    juce::String abError_, abLoadError_;
    std::unique_ptr<juce::XmlElement> abLeaving_, abTarget_; // to go back if a file fails after all
    // Message thread -> audio thread and back
    enum AbPhase : int { kAbOpen, kAbMoving, kAbSilent };
    std::atomic<bool> abMute_{false};
    std::atomic<int> abPhase_{kAbOpen};
    std::atomic<juce::uint32> abBlockMs_{0};
    // Audio thread. The gain acts in front of the time effects (so that nothing of the change gets into an echo) and at the output.
    void beginAbBlock() noexcept;
    void applyAbGain(juce::AudioBuffer<float>& buffer, int numSamples, bool last) noexcept;
    void resetAbFade() noexcept;
    int settleSamples() const noexcept;
    // 24-presets: a factory program chosen while audio is running
    void setProgramCab(int cabIndex, int builtinPresetIndex, bool preferUserIr);
    using ProgramTargets = std::vector<std::pair<juce::RangedAudioParameter*, float>>; // normalised values
    ProgramTargets programTargets(int index) const;
    int programTargetsOf_ = -1; // message thread: the program programTargets_ belongs to
    ProgramTargets programTargets_;
    bool beginProgramBlock() noexcept;
    bool programPending() const noexcept;
    void startProgramRelease() noexcept;
    void addProgramRelease(juce::AudioBuffer<float>& buffer, int numSamples) noexcept;
    std::atomic<int> programWrites_{0};            // > 0 while setCurrentProgram() is writing
    std::atomic<std::uint32_t> programEpoch_{0};   // +1 when it is done
    std::uint32_t programSeen_ = 0;                // audio thread, as the rest
    bool programSilent_ = false;
    std::array<float, 2> lastOut_{}, programRelease_{};
    int programReleaseLeft_ = 0;
    bool abMuteNow_ = false;
    float abGain_ = 1.0f;
    int abFadeSamples_ = 480, abSettleLeft_ = 0;
    void feedInputLearn(const juce::AudioBuffer<float>& di, bool stereoIn, int numSamples) noexcept; // audio thread
    void pollInputLearn(); // message thread

    juce::AudioProcessorValueTreeState apvts_;
    MidiLearn midiLearn_;
    std::atomic<float> uiCpuLoad_{0.0f};
    std::atomic<float> uiCpuPeak_{0.0f};
    std::atomic<int> uiScalePct_{100};
    struct ScopedCpuMeter;
    // Loader completions are posted to the message loop and may arrive after the processor is gone: they hold this,
    // check `alive` under the mutex and keep it locked while they use the processor.
    struct LoaderGuard {
        std::recursive_mutex mutex; // recursive: onDone may destroy the processor from inside a completion
        bool alive = true;
    };
    std::shared_ptr<LoaderGuard> loaderGuard_ = std::make_shared<LoaderGuard>();
    juce::ThreadPool loaderPool_{2};

    // DSP Chain
    NoiseGate gate_;
    // Studio Gate (08-key-host). The detector runs on the DI tap (or the Key bus) at the block start; its per-sample
    // gain goes into a history ring and is read back `latency` samples later, at the post-Amp application point.
    KeyGate keyGate_;
    juce::AudioBuffer<float> keyScratch_;      // copy of the Key bus (taken before the Main view is touched)
    std::vector<float> keyGainHist_;           // power-of-two ring of detector gains
    std::size_t keyHistMask_ = 0;
    std::size_t keyHistWrite_ = 0;             // write position (running, masked on access)
    std::size_t keyBlockStart_ = 0;            // keyHistWrite_ at the start of the current block
    bool keyGateActive_ = false;               // Studio Gate applied in the current block
    bool keyGateWasOn_ = false;
    bool keyConnected_ = false;                // Key bus enabled and copied into keyScratch_ for this block
    std::atomic<bool> uiKeyExternal_{false};
    std::atomic<bool> uiKeyBusConnected_{false};
    std::atomic<float> uiKeyPeak_{0.0f};       // max |Key| since the editor last took it
    void captureKeyBus(juce::AudioBuffer<float>& host, int numSamples);
    void runKeyGateDetector(const juce::AudioBuffer<float>& di, int numSamples);
    void applyKeyGateGain(juce::AudioBuffer<float>& main, int channels, int numSamples, int latency);
    polypitch::SplicePitchEngine transposeEngine_;
    polypitch::PolyPitchEngine transposeHqEngine_;
    ChugShaper chugShaper_;
    ChugShaper chugAdvanced_;            // Advanced topology, no added latency
    // 04-chug-switch: both engines always run, so the one switched to is in its settled state. The position moves
    // over the whole length in 10 ms: 0 = Legacy, middle = Legacy delayed by the Advanced latency, end = Advanced. One half
    // shifts the time, the other changes the engine between aligned signals. Audio thread only.
    void processChug(juce::AudioBuffer<float>& buffer, int numSamples, bool advanced);
    int chugPos_ = 0, chugLength_ = 480; // chugPos_ < 0: nothing to hand over from, start in the selected engine
    std::atomic<bool> resetChug_{false};  // 04-chug-reset: reset() may come on any thread, the audio thread clears the cores
    std::array<float, 2> chugRotator_{}; // 04-chug-fade: state of the allpass that turns the phase during a switch
    juce::AudioBuffer<float> chugAdvScratch_;
    // Engine whose latency the PDC contains, set by the audio thread when a switch has finished. -1 = follow the
    // parameter: nothing processed yet, or a state was just restored.
    std::atomic<juce::uint32> lastBlockMs_{0};
    polypitch::SplicePitchEngine wowEngine_;
    polypitch::SplicePitchEngine oct1Engine_;
    polypitch::SplicePitchEngine oct2Engine_;

    GrindPedal grindPedal_;
    FuzzVintage fuzzPedal_;
    std::atomic<float> uiFuzzPeak_{0.0f};
    Hm2Drive hm2Pedal_;
    // 07-drive-chain. `pair` = preFxSecOn: off is a hard bypass by the same delay. feedDriveBypass(): the signal in front of the section.
    void processDrive(juce::AudioBuffer<float>& buffer, bool pair) noexcept;
    void feedDriveBypass(const juce::AudioBuffer<float>& buffer) noexcept;
    void clearDriveLines() noexcept;
    void resetDrive() noexcept;
    std::array<float, 5> driveMix_{};     // 0..1 over 15 ms; GRIT fades by itself
    std::array<bool, 5> driveRunning_{};
    std::array<FixedDelay, 5> driveDry_;  // by pedal; [0] is not used: GRIT has its own
    FixedDelay driveBypass_;
    juce::AudioBuffer<float> driveScratch_, driveBypassScratch_;
    // 24-sections: 10 ms crossfade of a section's own switch around pedals that start and stop at once. 1 = section on;
    // the shared switch stays the hard bypass it always was. `run(view, enabled)` processes a buffer in place. On the way in
    // the pedals first run unheard for `warmupMs` (a sample counter), so that a delay line does not start in the middle of the fade.
    struct SectionFade {
        float mix = 1.0f;
        int warmupLeft = 0; // samples
        bool on = true;     // the switch in the previous block
        void settle(bool isOn) noexcept { mix = isOn ? 1.0f : 0.0f; warmupLeft = 0; on = isOn; }
    };
    template <typename Run>
    void runSwitched(juce::AudioBuffer<float>& buffer, SectionFade& fade, bool on, float warmupMs, Run&& run);
    SectionFade modFade_;
    bool drivePairWasOn_ = false; // 07-od-stale: preFxSecOn in the previous block
    bool wasSilenced_ = false;    // 24-mute-stale: the same for tunerMute
    void forgetAudio() noexcept;
    PreEq preEq_;                 // 10-eq-connect
    std::atomic<bool> preEqOwnSwitch_{true};
    std::atomic<bool> fxTailsRing_{true};
    std::atomic<int> fxRinging_{0};
    int preEqRunSamples_ = 0;     // > 0 while it runs: it is on, or its 15 ms bypass fade is still going
    void processPreEq(juce::AudioBuffer<float>& buffer, bool on) noexcept;
    juce::AudioBuffer<float> sectionDry_;
    GlitchCore glitch_;           // 17-glitch-int
    int glitchRunSamples_ = 0;    // > 0 while it runs: it is on, or its bypass fade is still going
    void processGlitch(juce::AudioBuffer<float>& buffer, int channels, int numSamples, const HostTransport& transport, int latency) noexcept;
    SpectralFreezeStage chordHold_; // 25-freeze: after the Cab, in front of Tremolo, Delay and Reverb
    BitcrusherStage crush_;       // 26-crush: between Glitch and Radio
    RadioLoFi radio_;             // 15-radio-int
    int radioRunSamples_ = 0;     // > 0 while it runs: it is on, or its 15 ms bypass fade is still going
    void processRadio(juce::AudioBuffer<float>& buffer, int channels, int numSamples) noexcept;
    LiveScreen live_;             // 16-creative-live, 16-post-live
    int liveBehindGate_ = 0;      // audio thread: latency behind the Trance Gate and behind everything from Chord Hold to the Grain Cloud
    int liveBehind_ = 0;
    GrainCloudStage cloud_;       // 25-cloud: behind Radio
    OverdrivePedal odPedal_;
    DistortionPedal drtPedal_;
    PhaserPedal phsrPedal_;
    FlangerStage flanger_;        // 25-flanger
    ChorusPedal chrPedal_;
    NamAmpEngine ampEngine_;
    // 12-eq-position: one set of the four models for each place. Only the selected set runs. A change runs the other set unheard
    // for 30 ms, so that its filters are settled, and then crossfades the two over 10 ms.
    // Two half-open EQs in series would raise the level (up to 6 dB with strong settings), so the law of the fade follows the gain g
    // the EQ has on the signal just before it: the two places give g^(1-w) and g^w.
    struct EqSettings {
        bool on = false; // section switch
        int mode = 0;
        std::array<float, 9> gains{};
        float hpfHz = 0.0f, lpfHz = 0.0f;
        Api550bParams api;
        Ssl4000Params ssl;
        Neve1073Params neve;
    };
    struct EqSet {
        GraphicEQ9 classic;
        Api550bEQ api;
        Ssl4000EQ ssl;
        Neve1073EQ neve;
        void prepare(double sampleRate);
        void reset();
        void process(juce::AudioBuffer<float>& buffer, const EqSettings& s, bool run); // run = false: clears the models once, no audio
    };
    EqSettings readEqSettings() const noexcept;
    void processEqAt(bool end, juce::AudioBuffer<float>& buffer, const EqSettings& s) noexcept;
    int eqPositionAt(int samples) const noexcept; // eqPos_ that many samples after the start of the block
    EqSet eqPreCab_, eqEnd_;
    // Audio thread: 0 = Pre-Cab, eqFadeLength_ = End, in between both are heard.
    int eqPos_ = 0, eqFadeLength_ = 480;
    int eqTarget_ = 0, eqWarmupLeft_ = 0; // samples before eqPos_ starts to move
    double eqDryEnergy_ = 0.0, eqWetEnergy_ = 0.0; // at the Pre-Cab place, last 20 ms of the 30
    float eqFadeGain_ = 1.0f;
    DualCabIR cabEngine_;
    cabloudness::CabTap cabTap_; // 11-mir-level: what goes into the cabinets
    MultivoicerStage multivoicer_; // 20-multi-int: capture() on the DI, process() after OCT and behind Radio
    SubBlock sub_;                // 21-sub-block: capture() after Transpose, mix() after the Cab
    SynthStage synth_;            // 19-synth-int: capture() on the DI, process() between Chug and the compressor
    std::atomic<bool> resetSynth_{false};
    AirStage air_;                // 25-air: the same two points as sub_
    std::vector<float> subGate_;  // gain of the running gate, one value per sample of the block; sized as the core's buffer
    StereoDoubler doubler_;       // Legacy position: after Cab, before Delay/Reverb
    StereoDoubler doublerEnd_;    // Studio position (12-doubler): after Delay/Reverb; the layout switch crossfades the two (10 ms each)
    InputComp inputComp_;         // 10-comp-connect: between Chug and WOW
    int compRunSamples_ = 0;      // > 0 while the compressor runs: it is on, or its 15 ms bypass fade is still going
    std::atomic<float> uiCompGrDb_{0.0f};
    std::atomic<bool> uiCompOver_{false};
    void processInputComp(juce::AudioBuffer<float>& buffer, int channels, int numSamples, bool on) noexcept;
    // 23-trance-gate: between the Compressor and the WOW. Each tempo-synced effect behind latent stages has its own
    // delayed copy of the host transport.
    TranceGate tranceGate_;
    TransportDelay gateTransport_, tremTransport_, glitchTransport_;
    std::array<std::atomic<float>*, TranceGate::kMaxSteps> tgStepRaw_{};
    std::array<param::CabSlotOf<const std::atomic<float>*>, DualCabIR::kNumSlots> cabRaw_{};
    std::array<std::array<const std::atomic<float>*, card::kVoiceFields>, card::kVoiceCount> mvVoiceRaw_{}; // [voice][card::VoiceField]
    DualCabIR::SlotParams readCabParams() const noexcept;
    Tremolo tremolo_;             // 23-tremolo: between the Legacy Doubler and the Delay
    TapeDelayPedal delayPedal_;
    SoloBoost boost_;             // 24-lead: level behind the Cab, echoes beside delayPedal_
    ReverseDelay reverseDelay_;   // 23-reverse-delay: between the Delay and the reverbs
    std::atomic<float> uiRdlNoteMs_{375.0f}; // rdlNote at the last seen tempo, before the 100..2000 ms clamp
    std::atomic<float> uiDlyTimeMs_{380.0f}; // effective DLY time (Free ms or Host note @ tempo)
    std::atomic<float> uiDlyBpm_{120.0f};    // host tempo seen by the DLY (120 when the host gives none)
    FdnShimmerReverb reverbPedal_;
    FdnShimmerReverb shimmerPedal_;
    OutputLimiter outputLimiter_;  // 24-limiter
    std::atomic<float> uiLimGrDb_{0.0f};
    juce::uint32 limGrHeldAtMs_ = 0, limGrPolledAtMs_ = 0; // message thread
    void pollLimiterMeter();
    ChromaticTuner tuner_;

    // 23-autogain. learnActive_ is all the audio thread looks at while nothing is being measured.
    InputCalibrator calibrator_;
    std::atomic<bool> learnActive_{false};
    std::vector<float> learnScratch_;            // Stereo In: max(|L|,|R|), sized in prepareToPlay
    std::atomic<std::uint32_t> learnEpoch_{0};   // +1 on every state / preset load
    std::uint32_t learnStartEpoch_ = 0;          // the rest: message thread only
    bool learnPending_ = false, learnHold_ = false;
    InputLearnOutcome learnOutcome_;
    std::atomic<int> learnTargetDb_{-12};

    // Latency-aligned pitch stages (constant reported latency, no time jumps when intervals change)
    PitchStage<polypitch::SplicePitchEngine> transposeStage_;
    PitchStage<polypitch::PolyPitchEngine> transposeHqStage_;
    PitchStage<polypitch::SplicePitchEngine> wowStage_;
    static constexpr int kWowPedalStep = 32; // samples between ratio updates while the WOW pedal moves
    float wowPedalSm_ = 0.0f, wowPedalTarget_ = 0.0f; // audio thread: pedal position 0..1, gliding to the target
    int wowPedalLeft_ = 0, wowLastBlock_ = 0;         // samples left of the glide; length of the previous host block
    PitchStage<polypitch::SplicePitchEngine> oct1Stage_;
    PitchStage<polypitch::SplicePitchEngine> oct2Stage_;
    FixedDelay octDryDelay_;          // OCT dry voice aligned with the octave voices
    float octEnableGain_ = 0.0f;      // crossfade OCT in/out of the path
    int pitchFadeSamples_ = 480;

    juce::AudioBuffer<float> transposeXfadeScratch_;
    juce::AudioBuffer<float> octDryScratch_;
    juce::AudioBuffer<float> oct1Scratch_;
    juce::AudioBuffer<float> oct2Scratch_;

    QualityHandover transposeHandover_; // Live <-> HQ
    std::atomic<int> transposeHeard_{-1};  // quality whose latency the output has: -1 none yet, 0 Live, 1 HQ
    // Stage 9 anti-zipper: per-block parameters ramped linearly across the block (snap on prepare/reset)
    float inGainSm_ = 1.0f;
    float outGainSm_ = 1.0f;
    float octLvlSm_[3] = {1.0f, 1.0f, 0.0f}; // dry, -1 oct, -2 oct
    bool rampSnap_ = true;
    std::atomic<int>  lastReportedLatency_{0};
    std::atomic<int>  chainLatency_{0}; // the same without the Multivoicer: what is in front of its POST place
    std::atomic<bool> pendingPostFxReset_{false};
    // Audio thread only, once per block: the play head at the first sample (tempo-synced post-FX).
    HostTransport readHostTransport() const noexcept;
    void processTranceGate(juce::AudioBuffer<float>& buffer, int channels, int numSamples, bool on,
                           const HostTransport& transport, int latencySamples) noexcept;
    void timerCallback() override { performHousekeeping(); }
    static constexpr int kHousekeepingHz = 20; // PDC follows pitchHq within <= 50 ms

    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
    std::atomic<int> currentProgram_{-1}; // -1: none

    // RT-safe MIDI CC #1 / CC #11 override for WOW pedal (synced to APVTS in performHousekeeping)
    std::atomic<float> midiWow_{-1.0f}; // CC1 / CC11 not yet written to the parameter, 0..1; < 0: none

    // Offline-safe atomic overrides for NAM/IR loader side-effects (-1 = use APVTS, 0 = off, 1 or kOnByProgram = on)
    static constexpr int kOnByProgram = 2;
    // DRT Filter law: false = RAT RC low-pass (07-drt-filter, new instances and states saved by this build),
    // true = pre-07 2nd-order filter. Not a host parameter: root attribute "drtFilterLaw"="rc" in the saved state marks
    // the new law, every older state lacks it and so keeps its sound (also across re-saves). Written on the message thread.
    std::atomic<bool> drtLegacyFilter_{false};
    // OD state markers distinguish the original low-pass, the Tone bank and
    // the feedback clipper. Fresh instances use the feedback law.
    std::atomic<OverdrivePedal::Law> odLaw_{OverdrivePedal::Law::feedback};
    std::atomic<int> ampUseNamOverride_{-1};
    std::array<std::atomic<int>, NamAmpEngine::kNumPedals> pedalNamOnOverride_{-1, -1, -1, -1};
    struct PedalNamRaw { std::atomic<float> *on = nullptr, *in = nullptr, *out = nullptr; };
    std::array<PedalNamRaw, NamAmpEngine::kNumPedals> pedalNamRaw_{};
    bool isPedalNamOn(size_t pedal) const noexcept { // its own switch, with a load that is not in the parameter yet
        const int pending = pedalNamOnOverride_[pedal].load(std::memory_order_acquire);
        return pending >= 0 ? pending != 0 : pedalNamRaw_[pedal].on->load(std::memory_order_relaxed) >= 0.5f;
    }
    std::atomic<int> cabSecOnOverride_{-1};
    std::array<std::atomic<int>, DualCabIR::kNumSlots> cabOnOverride_{-1, -1, -1, -1, -1, -1};
    // 05-routing-ux
    const juce::File  userSettingsFile_;
    std::atomic<int>  ampCabChoice_{static_cast<int>(AmpCabChoice::Ask)};
    std::atomic<bool> ampCabOfferPending_{false};
    std::atomic<bool> cabAutoOff_{false};     // Cab section was switched off by an Amp+Cab load, not by the user
    std::atomic<bool> routingWrite_{false};   // true while this class itself writes cabSecOn (not a user change)
    struct CabSecListener : juce::AudioProcessorValueTreeState::Listener {
        explicit CabSecListener(BuzzRigProcessor& o) : owner(o) {}
        void parameterChanged(const juce::String&, float) override;
        BuzzRigProcessor& owner;
    } cabSecListener_{*this};
    // Loader worker: decides the Cab side-effect of an Amp/AmpCab load; returns a short note for the status line.
    juce::String applyCabRoutingForAmpLoad(ModelKind kind);
    // Stage 9: copies the overrides above into APVTS (message thread), then releases them (-1).
    void applyLoaderOverridesToParams();

    std::atomic<float> uiInDb_{-96.0f};
    std::atomic<float> uiOutDb_{-96.0f};
    std::atomic<float> uiGateOpen_{1.0f};
    std::array<std::atomic<float>, 3> uiModPhase_{};
    std::atomic<float> uiChugActivity_{0.0f};

    mutable std::mutex statusMutex_;
    juce::String statusMessage_{"Ready  /  BuzzRig Engine + NAM/IR"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BuzzRigProcessor)
};

} // namespace buzzrig
