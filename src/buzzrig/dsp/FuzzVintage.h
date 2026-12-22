#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace buzzrig {

// Fuzz core, voicings Vintage and Modern (stage 06). Host-free, JUCE-free, no allocation. One implementation for BuzzRig and satellites.
//
// Structure (identified from the Rabea X Colossus Fuzz Vintage sweeps, see iterations/06-vintage.md):
//   x -> pre high-pass (2nd order, corner and Q follow Fuzz) -> Fuzz gain 43...71 dB
//     -> 4x oversampling -> asymmetric hard-knee clipper (order 8) with a signal-driven bias -> 4x down
//     -> post: DC block, +1 dB low shelf, 1st-order low-pass 3.06 kHz, Bass shelf, Treble 4-section EQ -> Level.
// Clipping happens before the tone controls, so Bass/Treble/Level shape a signal of nearly constant amplitude
// (the reference limits to about -25 dBFS RMS for anything above -48 dBFS at the input).
// Modern (06-modern-fit2) adds a static low-level path in parallel with the clipper: the reference Bass/Treble/Fuzz-tilt are shallow
// below about -60 dBFS and reach full depth by about -45 dBFS; out = clip(u) - r(u) + CORR(r(u)), see Voicing::corrT. Vintage skips it
// (corrT = 0) and is bitwise unchanged.
// Modern (06-modern-fit4) limits only the high-passed part of the drive and keeps a clean feed of the input: see Voicing::cleanK.
// Allocation-free: the coefficients are recomputed every kCtlStep samples only when a knob moves.
//
// Latency: the 4x half-band oversampler, 4.49 samples at any rate. Reported as latencySamples() = 4; the dry
// path used by Bypass is delayed by the same amount so the crossfade is aligned.
class FuzzVintage {
public:
    enum class Mode { Vintage = 0, Modern = 1 };
    struct Parameters {
        Mode mode = Mode::Vintage;  // changing it crossfades the two voicings over 15 ms
        float fuzzPercent = 50.0f;  // 0 .. 100
        float bassDb = 0.0f;        // -12 .. +12 (full travel = reference Bass 0..100 %)
        float trebleDb = 0.0f;      // -12 .. +12 (full travel = reference Treble 0..100 %)
        float levelDb = 0.0f;       // -18 .. +18, 0 = reference Level 50 %
        bool bypass = false;
    };

    static constexpr int kLatencySamples = 4;
    static constexpr int kCtlStep = 16;

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::clamp(sampleRate, 8000.0, 384000.0);
        designRate_ = 4.0 * sampleRate_;  // Pre/post filters run inside the 4x section, so the identification rate is kept
        smoothCoef_ = oneMinusExp(0.015, kCtlStep / sampleRate_);
        rampStep_ = static_cast<float>(1.0 / (0.015 * sampleRate_));
        for (std::size_t v = 0; v < 2; ++v) envCoef_[v] = static_cast<float>(oneMinusExp(1.0 / (2.0 * std::numbers::pi * voicing(v).envHz), 1.0 / (4.0 * sampleRate_)));
        dcCoef_ = static_cast<float>(oneMinusExp(1.0 / (2.0 * std::numbers::pi * 8.0), 1.0 / sampleRate_));
        for (std::size_t v = 0; v < 2; ++v) { buildFixedPost(v); buildFuzzTangents(v); }
        setParameters(parameters_);
        reset();
    }

    void reset() noexcept {
        for (auto& c : ch_) { c = Channel{}; for (std::size_t v = 0; v < 2; ++v) primeClipper(c.v[v], v); }
        mix_ = mixTarget_;
        modeIdle_[0] = modeIdle_[1] = false;
        fuzz_ = fuzzTarget_;
        bass_ = bassTarget_;
        treble_ = trebleTarget_;
        levelGain_ = levelGainTarget_;
        bypass_ = bypassTarget_;
        ctl_ = 0;
        coefValid_ = false;
        wetIdle_ = false;
        updateControl(true);
        for (auto& vc : vc_) { vc.gainCur = vc.gainNext = vc.gainTarget; vc.gainStep = 0.0f; }
        levelCur_ = levelNext_ = levelGain_;
        levelStep_ = 0.0f;
    }

    void setParameters(const Parameters& in) noexcept {
        Parameters p = in;
        p.fuzzPercent = std::clamp(finite(p.fuzzPercent, 50.0f), 0.0f, 100.0f);
        p.bassDb = std::clamp(finite(p.bassDb, 0.0f), -12.0f, 12.0f);
        p.trebleDb = std::clamp(finite(p.trebleDb, 0.0f), -12.0f, 12.0f);
        p.levelDb = std::clamp(finite(p.levelDb, 0.0f), -18.0f, 18.0f);
        parameters_ = p;
        fuzzTarget_ = p.fuzzPercent * 0.01f;
        bassTarget_ = p.bassDb * (1.0f / 12.0f);                 // -1 .. 1
        trebleTarget_ = 0.5f + p.trebleDb * (1.0f / 24.0f);      // 0 .. 1, 0.5 = flat
        levelGainTarget_ = static_cast<float>(std::pow(10.0, p.levelDb / 20.0));
        bypassTarget_ = p.bypass ? 1.0f : 0.0f;
        mixTarget_ = p.mode == Mode::Modern ? 1.0f : 0.0f;
    }

    int latencySamples() const noexcept { return kLatencySamples; }

    // In place. right == nullptr processes one channel.
    void process(float* left, float* right, int numSamples) noexcept {
        const bool stereo = right != nullptr;
        for (int i = 0; i < numSamples; ++i) {
            if (ctl_ == 0) { updateControl(false); ctl_ = kCtlStep; }
            --ctl_;
            for (auto& vc : vc_) vc.gainCur += vc.gainStep;
            levelCur_ += levelStep_;
            bypass_ = approach(bypass_, bypassTarget_, rampStep_);
            mix_ = approach(mix_, mixTarget_, rampStep_);

            // +-16 (+24 dBFS) bounds the bias follower, so a stray huge sample cannot park it for seconds
            const float inL = std::clamp(finite(left[i], 0.0f), -16.0f, 16.0f);
            const float inR = stereo ? std::clamp(finite(right[i], 0.0f), -16.0f, 16.0f) : inL;
            if (bypass_ >= 1.0f) {
                // Fully bypassed: keep the aligned dry path only and hold the wet state at rest.
                const float dl = delayDry(ch_[0], inL);
                const float dr = stereo ? delayDry(ch_[1], inR) : dl;
                if (!wetIdle_) { resetWet(); wetIdle_ = true; modeIdle_[0] = modeIdle_[1] = true; }
                left[i] = dl;
                if (stereo) right[i] = dr;
                continue;
            }
            wetIdle_ = false;
            updateIdle();
            const float wl = wetMix(ch_[0], inL);
            const float wr = stereo ? wetMix(ch_[1], inR) : wl;
            const float dl = delayDry(ch_[0], inL);
            const float dr = stereo ? delayDry(ch_[1], inR) : dl;
            const float w = 1.0f - bypass_;
            left[i] = w >= 1.0f ? wl : dl + w * (wl - dl);
            if (stereo) right[i] = w >= 1.0f ? wr : dr + w * (wr - dr);
        }
    }

    // ----- analysis helpers used by the acceptance test (not called from the audio thread) -----
    struct Anchor { double gainDb, hpHz, hpQ; };
    static Anchor fuzzAnchor(int i, Mode m = Mode::Vintage) noexcept { return voicing(static_cast<std::size_t>(m)).fuzz[static_cast<std::size_t>(i)]; }

private:
    // ---------- identified constants ----------
    // One Voicing per mode. Vintage: 06-vintage-fit.py; Modern: 06-vintage-fit.py --modern (iterations/06-modern.md).
    // The knee shape is shared (kKneeA/kKneeW); everything else is per voicing.
    static constexpr double kKneeA = 0.65032198, kKneeW = 0.34270960;  // see knee comment below
    static constexpr std::array<double, 7> kFuzzFinePos = {0.0, 0.0625, 0.1875, 0.25, 0.5, 0.75, 1.0};
    static constexpr std::size_t kCorrCentreSections = 3;
    static constexpr std::array<char, kCorrCentreSections> kCorrCentreKind = {'p', 'h', 'p'};
    static constexpr std::array<double, kCorrCentreSections> kCorrCentreHz = {10500.0, 8000.0, 8200.0}, kCorrCentreQ = {1.2, 0.7, 2.0};
    static constexpr double kCorrHpHz = 6000.0;
    static constexpr std::size_t kCorrSections = 9;
    static constexpr std::array<char, kCorrSections> kCorrKind = {'l', 'p', 'p', 'p', 'p', 'p', 'p', 'h', 'p'};
    static constexpr std::array<double, kCorrSections> kCorrHz = {60.0, 150.0, 450.0, 1400.0, 3000.0, 6000.0, 10500.0, 8000.0, 8200.0};
    static constexpr std::array<double, kCorrSections> kCorrQ = {0.7, 0.8, 0.7, 0.7, 0.7, 1.0, 1.2, 0.7, 2.0};
    struct Voicing {
        std::array<Anchor, 5> fuzz;      // Fuzz anchors at 0/25/50/75/100 %: gain dB, pre-HP corner Hz, Q
        double inPos, inRatio;           // input stage: levels (FS) of the +/- clip
        double clipPos, clipNegRatio;    // main clipper: positive level (FS), negative = ratio * positive
        double biasStatic;               // fixed offset ahead of the clipper (fraction of clipPos)
        double biasEnv;                  // bias follows the rectified drive
        double quadK, quadS;             // small-signal even-order curvature, dies out above drive s
        double envHz;                    // envelope corner of the bias follower
        double postLpHz, postShelfHz, postShelfDb;
        double postLp2Hz;                // optional second post low-pass pole, 0 = off
        double outputDb;                 // calibration so Level 0 dB = reference Level 50 %
        double bassCentreHz, bassZeroRatio, bassPoleRatio;  // Bass: zero = centre*zr^b, pole = centre*pr^-b, b = -1..1
        std::array<double, 4> trebleHz, trebleQ;
        std::array<std::array<double, 4>, 5> trebleDb;  // section gains at knob 0/0.25/0.5/0.75/1, piecewise linear
        // Low-level parallel path (Modern, 06-modern-fit2): the reference tone controls are shallow below about -60 dBFS
        // and reach full depth by about -45 dBFS (the same transition for Bass, Treble and Fuzz). Modelled as a static
        // bell-shaped nonlinearity r(u) = u / (1 + (u/corrT)^2) that replaces its own linear part by a filtered copy:
        // out = clip(u) - r + CORR(r). Above a few corrT r vanishes and only the limited-state tone network remains.
        // CORR = nine sections whose dB gains are the sum of the centre, Fuzz, Bass and Treble tables (piecewise linear in the knob).
        double corrT;                                       // 0 = path off (Vintage: bitwise unchanged)
        std::array<double, 5> bassD, bassFc;                // Bass shelf as DC gain (dB) and centre (Hz) at knob 0/.25/.5/.75/1; used when bassFc[0] > 0
        std::array<double, kCorrCentreSections> corrCentre;   // centre setting: its own sections on the part of r above kCorrHpHz
        std::array<std::array<double, kCorrSections>, 7> corrFuzz;      // at the seven Fuzz anchors kFuzzFinePos
        std::array<std::array<double, kCorrSections>, 5> corrBass, corrTreble;
        double postLp3Hz;                                   // optional third post low-pass pole, 0 = off (Modern: the reference rolls off faster above 8 kHz)
        std::array<double, 5> corrBassD, corrBassFc;        // one more shelf (DC gain dB, centre Hz) in the CORR path for Bass, interpolated like the post shelf
        bool fuzzFine;                                      // Modern: seven Fuzz anchors, gain amplitude / ln(HP) / Q piecewise linear (the reference gain is linear in the knob, the LF roll-off appears below 25 %)
        std::array<Anchor, 7> fuzzFineAnchors;
        // Mid-level gain expansion (Modern, 06-modern-fit3): the reference gain rises by 1-4 dB (more towards high frequencies and
        // with Treble) while the drive passes -60...-36 dBFS, before the clipper compresses, and the rise carries no extra
        // harmonics. Modelled as a slow gain term driven by the drive envelope, added ahead of the low-level path:
        // y += fa(Fuzz) * g(env) * (c0 * y + c1(treble) * highpass(y)), g(e) = q^M exp(M (1 - q^2)), q = e / expandTe (peak 1 at q = 1).
        // The reference shows no expansion at Fuzz 0-6 % and a growing one from 12.5 %: fa = clamp((Fuzz - fz0) / (fz1 - fz0), 0, 1)^pow.
        double expandTe;                                    // envelope at the peak of the expansion (0 = off, Vintage bitwise unchanged)
        double expandC0, expandC1, expandHpHz, expandTrebleK;   // broadband gain, extra gain above expandHpHz, c1 *= exp(K (treble - 0.5))
        double expandM, expandFz0, expandFz1, expandFzPow;
        // Clean feed (Modern, 06-modern-fit4): u = a + clip(u0 - a), a = cleanK * gain * x, u0 = the high-passed drive. The small signal is
        // exactly u0. Once the second term limits, u follows the input itself, so the low-frequency phase lead of the high-pass vanishes
        // (reference, 55 Hz: 74 deg at small signal, 27 / 14 / 8 deg at -24 / -18 / -12 dBFS) and the clipper switches with the input instead
        // of its slope: low strings are no longer chopped into several pulses per period. 0 = off (Vintage bitwise unchanged).
        double cleanK, cleanPos, cleanNeg;                  // share of the input, +/- limits of the high-passed part (drive units)
    };
    // Treble sections: LS (Q .7), bell, HS (Q .7), bell.
    static constexpr Voicing kVintage = {
        {{{43.0227, 59.6065, 0.2261}, {45.6201, 70.8957, 0.2665}, {49.58223, 86.85302, 0.30965},
          {55.6791, 123.7233, 0.4396}, {70.4067, 298.5809, 0.5267}}},
        0.35147, 0.62363,
        0.16346, 1.43818,
        -0.40051 * 0.16346,
        0.30335,
        0.37902, 0.116,
        4.36079,
        3105.56454, 399.97231, 1.34837,
        0.0,
        -12.09248,
        114.57, 3.0740, 3.0740,
        {320.0045, 545.997, 2282.014, 4220.470}, {0.7, 0.30039, 0.7, 0.34871},
        {{{3.3720, -0.6758, 12.2010, -12.7661},
          {1.3807, -0.6910, 4.4799, -5.5739},
          {0.0, 0.0, 0.0, 0.0},
          {-0.2098, 1.8259, 0.3794, 2.4987},
          {0.2809, 4.3369, 4.4904, 2.4314}}},
        0.0, {}, {}, {}, {}, {}, {}, 0.0, {}, {}, false, {}, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    // Modern: fitted with 06-vintage-fit.py --modern on 06-modern-ref.csv and 00e-modern-*.csv (iterations/06-modern.md).
    // Fuzz >= 25 % shares one pre-HP (the reference LF roll-off does not move), Fuzz 0 is nearly linear and unfiltered.
    static constexpr Voicing kModern = {
        {{{0.4863, 7.5131, 0.2808}, {30.7587, 60.80965, 0.17127}, {36.84162, 60.80965, 0.17127},
          {40.0377, 60.80965, 0.17127}, {41.8532, 60.80965, 0.17127}}},
        0.55, 0.21193,               // input stage: positive level set on Fuzz 0 at -12 dBFS (06-modern-fit4)
        0.331, 0.2013,               // clipper, bias and even-order term: 06-modern-fit4, fitted together with the clean feed
        0.4325 * 0.331,
        0.0437,
        0.18, 0.03,
        4.55447,
        2926.877, 60.55989, 2.11782,
        9242.56,
        -9.57487,
        135.0, 3.4, 3.4,   // fitted on the clipped state (-12 dBFS): the small-signal Bass is shallower, see iterations/06-modern.md
        {289.35, 790.03, 1433.27, 9153.89}, {0.7, 0.5165, 0.7, 2.1536},
        {{{-0.2258, -7.5898, -15.0, 7.2627},
          {-0.0714, -3.8509, -4.5975, 3.0152},
          {0.0, 0.0, 0.0, 0.0},
          {0.0611, 3.5226, 3.9048, -2.0513},
          {-0.1475, 6.4296, 12.4684, -3.1705}}},
        0.03,
        {-21.1095, -1.49162, 0, 1.59822, 18.4701}, {141.594, 203.12, 250, 229.458, 128.524},
        {9.81585, -7.3301, -3.2295},
        {{{0.887357, -0.128504, 0.444061, -0.150121, 1.13597, -0.423649, -7.13807, 3.28641, 2.83293},
          {2.0439, -1.46357, 0.209542, 0.397179, 1.62291, 0.283513, -11.3727, 5.13432, 3.39898},
          {-0.862042, -0.790031, -0.377542, 0.116664, 1.06664, -0.380857, -4.00696, -0.881298, 2.78529},
          {-0.547203, -0.636292, -0.447699, 0.0391585, 0.992534, -0.661885, -4.91165, 0.593822, 2.46291},
          {0, 0, 0, 0, 0, 0, 0, 0, 0},
          {-1.30045, -1.28904, -0.800125, 0.00949765, 0.889205, -0.285334, 3.89043, -3.38196, 0.422495},
          {-1.69566, -2.04088, -0.957358, 0.33372, 1.2363, -0.00184516, 3.71337, -1.29021, -0.0598521}}},
        {{{0.7595, -0.452902, 0.520229, -0.137451, 0.656937, -0.725889, 0.38888, -3.97416, 1.69794},
          {-1.45185, 0.147232, -0.101796, -0.171016, 0.657971, -0.589767, 3.49565, -5.89027, 1.11388},
          {0, 0, 0, 0, 0, 0, 0, 0, 0},
          {0.460347, -0.302874, -0.0727491, -0.257746, 0.614564, -0.589991, 3.72899, -5.84608, 0.9964},
          {-2.65447, 0.614152, -0.742853, -0.592684, 0.771228, -0.603173, 0.782619, -4.40285, 1.82216}}},
        {{{-1.62001, -2.44226, 0.63699, 2.36539, 3.64193, -0.746495, -8.96545, 24, -5.11034},
          {-1.35751, -1.35633, -0.246541, 0.350936, 1.43212, 1.20771, 4.47728, -5.70929, -1.30894},
          {0, 0, 0, 0, 0, 0, 0, 0, 0},
          {-0.246483, -0.553021, -1.24328, -0.84838, 0.00105974, -1.95701, 0.69459, -2.65089, 2.91115},
          {-0.0877708, -0.919514, -1.63221, -1.6127, -2.15076, -3.45896, -1.2064, -0.499918, 4.1835}}},
        16000,
        {12.1513, 0.756323, 0, -2.04853, -6.83096}, {214.782, 123.112, 250, 470.238, 216.19}, true,
        {{{0.4863, 7.5131, 0.2808}, {12.3069, 14.9898, 0.1}, {27.7701, 42.6001, 0.120646}, {30.7587, 60.8096, 0.17127}, {36.8416, 60.8096, 0.17127}, {40.0377, 60.8096, 0.17127}, {41.8532, 60.8096, 0.17127}}},
        0.1029, 0.16, 0.5236, 7058, 2.14, 1, 0.03292, 0.3492, 0.683,
        0.4737, 0.6538, 0.45};

    static constexpr std::array<double, 5> kFuzzPos = {0.0, 0.25, 0.5, 0.75, 1.0};

    struct Biquad {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };
    struct BiquadState { double z1 = 0, z2 = 0; };
    struct OnePole { double b0 = 1, b1 = 0, a1 = 0; };
    struct OnePoleState { double z1 = 0; };

    // 4x polyphase half-band oversampler, coefficients identical to Oversampler4x (BuzzRigEffects.h).
    struct Over4x {
        static constexpr std::array<float, 3> kS1A0 = {0.045362164f, 0.337149688f, 0.708064136f};
        static constexpr std::array<float, 3> kS1A1 = {0.168087481f, 0.522377854f, 0.897445591f};
        static constexpr std::array<float, 2> kS2A0 = {0.046348300f, 0.411986516f};
        static constexpr std::array<float, 2> kS2A1 = {0.183358170f, 0.757790031f};
        std::array<float, 3> up1B0{}, up1B1{}, dn1B0{}, dn1B1{};
        std::array<float, 2> up2B0{}, up2B1{}, dn2B0{}, dn2B1{};
        template <std::size_t N>
        static float chain(std::array<float, N>& st, const std::array<float, N>& coef, float x) noexcept {
            float y = x;
            for (std::size_t i = 0; i < N; ++i) {
                const float w = y - coef[i] * st[i];
                y = coef[i] * w + st[i];
                st[i] = w;
            }
            return y;
        }
        void up(float x, float& s0, float& s1, float& s2, float& s3) noexcept {
            const float a = chain(up1B0, kS1A0, x), b = chain(up1B1, kS1A1, x);
            s0 = chain(up2B0, kS2A0, a); s1 = chain(up2B1, kS2A1, a);
            s2 = chain(up2B0, kS2A0, b); s3 = chain(up2B1, kS2A1, b);
        }
        float down(float c0, float c1, float c2, float c3) noexcept {
            const float r0 = 0.5f * (chain(dn2B0, kS2A0, c1) + chain(dn2B1, kS2A1, c0));
            const float r1 = 0.5f * (chain(dn2B0, kS2A0, c3) + chain(dn2B1, kS2A1, c2));
            return 0.5f * (chain(dn1B0, kS1A0, r1) + chain(dn1B1, kS1A1, r0));
        }
    };

    struct Adaa { double x1 = 0.0, f1 = 0.0; };
    static constexpr int kDryLen = 8;
    // Everything the wet signal of one voicing owns, per channel.
    struct VoiceState {
        Adaa ad, adIn, adClean;
        BiquadState hp;
        float env = 0.0f, expandLp = 0.0f;
        Over4x os;
        float dc = 0.0f;
        OnePoleState shelf, lp, lp2, lp3, bass, corrShelf;
        std::array<BiquadState, 4> tre{};
        std::array<BiquadState, kCorrSections> corr{};
        std::array<BiquadState, kCorrCentreSections> corrC{};
        BiquadState corrHp{};
    };
    struct Channel {
        std::array<VoiceState, 2> v{};
        std::array<float, kDryLen> dry{};
        int dryPos = 0;
    };
    // Coefficients and ramps of one voicing, shared by both channels.
    struct VoiceCoef {
        double clipRest = 0.0;
        float outputGain = 1.0f;
        float gainTarget = 1.0f, gainCur = 1.0f, gainNext = 1.0f, gainStep = 0.0f;
        float expandHp = 0.0f, expandC0 = 0.0f, expandC1 = 0.0f, expandFa = 0.0f;   // mid-level expansion: high-pass coefficient (4x rate), gains
        Biquad hp{};
        OnePole shelf{}, lp{}, lp2{}, lp3{}, bass{}, corrShelf{};
        std::array<Biquad, 4> treble{};
        std::array<Biquad, kCorrSections> corr{};
        std::array<Biquad, kCorrCentreSections> corrC{};
        Biquad corrHp{};
        std::array<std::array<double, 5>, 3> tang{};
    };
    static constexpr const Voicing& voicing(std::size_t v) noexcept { return v == 0 ? kVintage : kModern; }

    static double oneMinusExp(double tau, double dt) noexcept { return 1.0 - std::exp(-dt / tau); }
    static float finite(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
    static float approach(float v, float target, float step) noexcept {
        if (v < target) return std::min(target, v + step);
        return std::max(target, v - step);
    }

    // Unit knee, odd: phi(v) and its even antiderivative G(v) = integral_0^v phi.
    static double kneePhi(double v) noexcept {
        const double m = std::abs(v);
        double y;
        if (m <= kKneeA) y = m;
        else if (m <= kKneeA + 2.0 * kKneeW) { const double t = m - kKneeA; y = m - t * t / (4.0 * kKneeW); }
        else y = kKneeA + kKneeW;
        return v < 0.0 ? -y : y;
    }
    static double kneeG(double v) noexcept {
        const double m = std::abs(v);
        constexpr double a = kKneeA, w = kKneeW, c = kKneeA + kKneeW;
        if (m <= a) return 0.5 * m * m;
        const double t = m - a;
        if (t <= 2.0 * w) return 0.5 * a * a + a * t + 0.5 * t * t - t * t * t / (12.0 * w);
        constexpr double g2 = 0.5 * a * a + 2.0 * a * w + 2.0 * w * w - 8.0 * w * w * w / (12.0 * w);
        return g2 + c * (m - a - 2.0 * w);
    }
    // Clipper with different positive/negative levels, value and antiderivative.
    static double asymPhi(double u, double ap, double an) noexcept {
        return u >= 0.0 ? ap * kneePhi(u / ap) : an * kneePhi(u / an);
    }
    static double asymF(double u, double ap, double an) noexcept {
        return u >= 0.0 ? ap * ap * kneeG(u / ap) : an * an * kneeG(u / an);
    }
    // First-order antiderivative anti-aliasing: mean of phi over the step [x1, x] = (F(x) - F(x1)) / (x - x1).
    static double adaa(Adaa& s, double x, double ap, double an) noexcept {
        const double f = asymF(x, ap, an), dx = x - s.x1;
        const double y = std::abs(dx) < 1e-6 ? asymPhi(0.5 * (x + s.x1), ap, an) : (f - s.f1) / dx;
        s.x1 = x; s.f1 = f;
        return y;
    }
    // The same mean, without divisions while both samples lie in the linear part or beyond the same knee (nearly always for the clean feed).
    static double adaaClean(Adaa& s, double x, double ap, double an) noexcept {
        constexpr double top = kKneeA + 2.0 * kKneeW, sat = kKneeA + kKneeW;
        const double x1 = s.x1, lo = std::min(x, x1), hi = std::max(x, x1);
        s.x1 = x;
        if (lo >= -kKneeA * an && hi <= kKneeA * ap) return 0.5 * (x + x1);
        if (lo >= top * ap) return sat * ap;
        if (hi <= -top * an) return -sat * an;
        const double dx = x - x1;
        return std::abs(dx) < 1e-6 ? asymPhi(0.5 * (x + x1), ap, an) : (asymF(x, ap, an) - asymF(x1, ap, an)) / dx;
    }

    // 1st-order section (u + zero)/(u + pole) with u = (1-z^-1)/(1+z^-1); zero/pole are tan(pi f / fs) values.
    static OnePole shelfSection(double zeroK, double poleK) noexcept {
        const double a0 = 1.0 + poleK;
        return {(1.0 + zeroK) / a0, (zeroK - 1.0) / a0, (poleK - 1.0) / a0};
    }
    double warp(double hz) const noexcept {
        return std::tan(std::numbers::pi * std::min(hz, 0.45 * designRate_) / designRate_);
    }
    static float run1(const OnePole& c, OnePoleState& s, float x) noexcept {
        const double y = c.b0 * x + s.z1;
        s.z1 = c.b1 * x - c.a1 * y;
        return static_cast<float>(y);
    }
    static float run2(const Biquad& c, BiquadState& s, float x) noexcept {
        const double y = c.b0 * x + s.z1;
        s.z1 = c.b1 * x - c.a1 * y + s.z2;
        s.z2 = c.b2 * x - c.a2 * y;
        return static_cast<float>(y);
    }

    Biquad rbj(char kind, double hz, double q, double gainDb, double rate) const noexcept {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * std::numbers::pi * std::min(hz, 0.45 * rate) / rate;
        const double c = std::cos(w), al = std::sin(w) / (2.0 * q), r = 2.0 * std::sqrt(A) * al;
        double b0, b1, b2, a0, a1, a2;
        if (kind == 'p') {  // peaking
            b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A;
        } else if (kind == 'l') {  // low shelf
            b0 = A * ((A + 1) - (A - 1) * c + r); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - r);
            a0 = (A + 1) + (A - 1) * c + r; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - r;
        } else if (kind == 'h') {  // high shelf
            b0 = A * ((A + 1) + (A - 1) * c + r); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - r);
            a0 = (A + 1) - (A - 1) * c + r; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - r;
        } else {  // high pass
            b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al;
        }
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }

    void buildFixedPost(std::size_t v) noexcept {
        const Voicing& d = voicing(v);
        VoiceCoef& c = vc_[v];
        const double k = warp(d.postShelfHz);
        c.shelf = shelfSection(k * std::pow(10.0, d.postShelfDb / 20.0), k);
        const double kl = warp(d.postLpHz);
        c.lp = {kl / (1.0 + kl), kl / (1.0 + kl), (kl - 1.0) / (1.0 + kl)};
        if (d.postLp2Hz > 0.0) { const double k2 = warp(d.postLp2Hz); c.lp2 = {k2 / (1.0 + k2), k2 / (1.0 + k2), (k2 - 1.0) / (1.0 + k2)}; }
        if (d.postLp3Hz > 0.0) { const double k3 = warp(d.postLp3Hz); c.lp3 = {k3 / (1.0 + k3), k3 / (1.0 + k3), (k3 - 1.0) / (1.0 + k3)}; }
        if (d.corrT > 0.0) {   // centre correction: constant coefficients
            c.corrHp = rbj('x', kCorrHpHz, 0.70710678, 0.0, designRate_);
            for (std::size_t i = 0; i < kCorrCentreSections; ++i) c.corrC[i] = rbj(kCorrCentreKind[i], kCorrCentreHz[i], kCorrCentreQ[i], d.corrCentre[i], designRate_);
        }
        if (d.expandTe > 0.0) { c.expandHp = static_cast<float>(oneMinusExp(1.0 / (2.0 * std::numbers::pi * d.expandHpHz), 1.0 / designRate_)); c.expandC0 = static_cast<float>(d.expandC0); }
        c.outputGain = static_cast<float>(std::pow(10.0, d.outputDb / 20.0));
        c.clipRest = asymPhi(d.biasStatic, d.clipPos, d.clipPos * d.clipNegRatio);  // clipper output for silence: removed so silence in = exact silence out
    }

    // Monotone cubic Hermite (Fritsch-Carlson) through the five Fuzz anchors for gain (dB), ln(hp Hz) and Q.
    void buildFuzzTangents(std::size_t v) noexcept {
        for (int k = 0; k < 3; ++k) {
            std::array<double, 5> y{};
            for (int i = 0; i < 5; ++i) y[static_cast<std::size_t>(i)] = fuzzValue(v, i, k);
            std::array<double, 4> d{};
            for (int i = 0; i < 4; ++i) d[static_cast<std::size_t>(i)] = (y[static_cast<std::size_t>(i + 1)] - y[static_cast<std::size_t>(i)]) / 0.25;
            auto& m = vc_[v].tang[static_cast<std::size_t>(k)];
            m[0] = d[0]; m[4] = d[3];
            for (int i = 1; i < 4; ++i) {
                const double a = d[static_cast<std::size_t>(i - 1)], b = d[static_cast<std::size_t>(i)];
                m[static_cast<std::size_t>(i)] = (a * b <= 0.0) ? 0.0 : 2.0 * a * b / (a + b);
            }
            for (int i = 0; i < 4; ++i) {  // Fritsch-Carlson limiter
                const double di = d[static_cast<std::size_t>(i)];
                if (di == 0.0) { m[static_cast<std::size_t>(i)] = m[static_cast<std::size_t>(i + 1)] = 0.0; continue; }
                const double a = m[static_cast<std::size_t>(i)] / di, b = m[static_cast<std::size_t>(i + 1)] / di, s = a * a + b * b;
                if (s > 9.0) { const double t = 3.0 / std::sqrt(s); m[static_cast<std::size_t>(i)] = t * a * di; m[static_cast<std::size_t>(i + 1)] = t * b * di; }
            }
        }
    }
    static double fuzzValue(std::size_t v, int i, int k) noexcept {
        const auto& a = voicing(v).fuzz[static_cast<std::size_t>(i)];
        return k == 0 ? a.gainDb : (k == 1 ? std::log(a.hpHz) : a.hpQ);
    }
    double fuzzInterp(std::size_t v, double x, int k) const noexcept {
        x = std::clamp(x, 0.0, 1.0);
        const int i = std::min(3, static_cast<int>(x * 4.0));
        const double h = 0.25, t = (x - i * h) / h, t2 = t * t, t3 = t2 * t;
        const auto& m = vc_[v].tang[static_cast<std::size_t>(k)];
        const double y0 = fuzzValue(v, i, k), y1 = fuzzValue(v, i + 1, k);
        return (2 * t3 - 3 * t2 + 1) * y0 + (t3 - 2 * t2 + t) * h * m[static_cast<std::size_t>(i)]
             + (-2 * t3 + 3 * t2) * y1 + (t3 - t2) * h * m[static_cast<std::size_t>(i + 1)];
    }

    // piecewise-linear interpolation of one column of a five-anchor table (anchors at 0, .25, .5, .75, 1)
    static double knobTable(const std::array<std::array<double, kCorrSections>, 5>& t, std::size_t col, double x) noexcept {
        x = std::clamp(x, 0.0, 1.0);
        const int i = std::min(3, static_cast<int>(x * 4.0));
        const double f = x * 4.0 - i;
        return t[static_cast<std::size_t>(i)][col] * (1.0 - f) + t[static_cast<std::size_t>(i + 1)][col] * f;
    }
    static double lerp5(const std::array<double, 5>& t, double x) noexcept {
        x = std::clamp(x, 0.0, 1.0);
        const int i = std::min(3, static_cast<int>(x * 4.0));
        const double f = x * 4.0 - i;
        return t[static_cast<std::size_t>(i)] * (1.0 - f) + t[static_cast<std::size_t>(i + 1)] * f;
    }
    static double bassTableGain(const Voicing& d, double k) noexcept {   // dB, sign follows the knob side
        constexpr double kFloor = 0.05;
        if (std::abs(k - 0.5) < 1e-9) return 0.0;
        std::array<double, 5> ln{};
        for (std::size_t i = 0; i < 5; ++i) ln[i] = std::log(std::max(std::abs(d.bassD[i]), kFloor));
        ln[2] = std::log(kFloor);
        return std::copysign(std::exp(lerp5(ln, k)), k - 0.5);
    }
    static double bassTableCentre(const Voicing& d, double k) noexcept {
        std::array<double, 5> ln{};
        for (std::size_t i = 0; i < 5; ++i) ln[i] = std::log(d.bassFc[i]);
        return std::exp(lerp5(ln, k));
    }

    // Modern Fuzz anchors (kFuzzFinePos): gain as amplitude, HP corner as ln(Hz) and Q, piecewise linear in the knob.
    // Gain is linear in the knob (amplitude); the HP corner, Q and the CORR table follow ln(gain), where the LF roll-off appears (0 -> 25 %).
    static void fineCell(const Voicing& d, double x, std::size_t& i, double& f, double& wLn, double& gDb) noexcept {
        x = std::clamp(x, 0.0, 1.0);
        i = 0;
        while (i < 5 && x > kFuzzFinePos[i + 1]) ++i;
        f = (x - kFuzzFinePos[i]) / (kFuzzFinePos[i + 1] - kFuzzFinePos[i]);
        const double g0 = std::pow(10.0, d.fuzzFineAnchors[i].gainDb / 20.0), g1 = std::pow(10.0, d.fuzzFineAnchors[i + 1].gainDb / 20.0);
        const double g = g0 + f * (g1 - g0);
        wLn = g1 != g0 ? std::clamp((std::log(g) - std::log(g0)) / (std::log(g1) - std::log(g0)), 0.0, 1.0) : f;
        gDb = 20.0 * std::log10(g);
    }
    static Anchor fineAnchor(const Voicing& d, double x) noexcept {
        std::size_t i; double f, w, gDb;
        fineCell(d, x, i, f, w, gDb);
        const Anchor& a = d.fuzzFineAnchors[i];
        const Anchor& b = d.fuzzFineAnchors[i + 1];
        return {gDb, std::exp(std::log(a.hpHz) + w * (std::log(b.hpHz) - std::log(a.hpHz))), a.hpQ + w * (b.hpQ - a.hpQ)};
    }
    static double fuzzCorr(const Voicing& d, std::size_t col, double x) noexcept {
        std::size_t i; double f, w, gDb;
        fineCell(d, x, i, f, w, gDb);
        return d.corrFuzz[i][col] * (1.0 - w) + d.corrFuzz[i + 1][col] * w;
    }
    // Interpolation between the five knob anchors of Bass/Treble: the reference depth grows exponentially with the knob (ln|depth| is linear
    // between the anchors), so the weight of the stronger anchor follows the depth law and not the knob position (06-modern-fit2).
    static void lawWeights(const std::array<double, 5>& depthAtAnchor, double k, std::size_t& lo, std::size_t& hi, double& w) noexcept {
        constexpr double kFloor = 0.05;
        std::array<double, 5> ln{};
        for (std::size_t i = 0; i < 5; ++i) ln[i] = std::log(std::max(std::abs(depthAtAnchor[i]), kFloor));
        ln[2] = std::log(kFloor);
        k = std::clamp(k, 0.0, 1.0);
        const std::size_t i = static_cast<std::size_t>(std::min(3, static_cast<int>(k * 4.0)));
        const double a = std::exp(ln[i]), b = std::exp(ln[i + 1]), depth = std::exp(lerp5(ln, k));
        lo = b >= a ? i : i + 1; hi = b >= a ? i + 1 : i;
        const double lw = std::min(a, b), hw = std::max(a, b);
        w = hw > lw ? (std::clamp(depth, lw, hw) - lw) / (hw - lw) : 0.0;
    }
    static void bassLaw(const Voicing& d, double k, std::size_t& lo, std::size_t& hi, double& w) noexcept { lawWeights(d.bassD, k, lo, hi, w); }
    static void trebleLaw(const Voicing& d, double k, std::size_t& lo, std::size_t& hi, double& w) noexcept {
        std::array<double, 5> depth{};
        for (std::size_t i = 0; i < 5; ++i) depth[i] = d.trebleDb[i][2];   // the 1.4 kHz high shelf carries the knob travel
        lawWeights(depth, k, lo, hi, w);
    }

    void updateControl(bool jump) noexcept {
        const float c = jump ? 1.0f : smoothCoef_;
        fuzz_ += c * (fuzzTarget_ - fuzz_);
        bass_ += c * (bassTarget_ - bass_);
        treble_ += c * (trebleTarget_ - treble_);
        levelGain_ += c * (levelGainTarget_ - levelGain_);
        if (std::abs(fuzz_ - fuzzTarget_) < 1e-5f) fuzz_ = fuzzTarget_;
        if (std::abs(bass_ - bassTarget_) < 1e-5f) bass_ = bassTarget_;
        if (std::abs(treble_ - trebleTarget_) < 1e-5f) treble_ = trebleTarget_;
        if (std::abs(levelGain_ - levelGainTarget_) < 1e-6f * levelGainTarget_) levelGain_ = levelGainTarget_;

        const bool fuzzChanged = !coefValid_ || fuzz_ != lastFuzz_;
        const bool bassChanged = !coefValid_ || bass_ != lastBass_;
        const bool trebleChanged = !coefValid_ || treble_ != lastTreble_;
        lastFuzz_ = fuzz_; lastBass_ = bass_; lastTreble_ = treble_;
        for (std::size_t v = 0; v < 2; ++v) {
            const Voicing& d = voicing(v);
            VoiceCoef& vc = vc_[v];
            if (fuzzChanged) {
                double gainDb = fuzzInterp(v, fuzz_, 0);
                if (d.fuzzFine) gainDb = fineAnchor(d, static_cast<double>(fuzz_)).gainDb;
                if (d.fuzzFine) { const Anchor an = fineAnchor(d, static_cast<double>(fuzz_)); vc.hp = rbj('x', an.hpHz, std::max(0.1, an.hpQ), 0.0, designRate_); }
                else vc.hp = rbj('x', std::exp(fuzzInterp(v, fuzz_, 1)), std::max(0.1, fuzzInterp(v, fuzz_, 2)), 0.0, designRate_);
                vc.gainTarget = static_cast<float>(std::pow(10.0, gainDb / 20.0));
            }
            if (bassChanged) {
                double z, p;
                if (d.bassFc[0] > 0.0) {   // table law: DC gain and centre per anchor, ln|D| and ln fc linear in the knob
                    const double D = bassTableGain(d, 0.5 * (static_cast<double>(bass_) + 1.0)), fc = bassTableCentre(d, 0.5 * (static_cast<double>(bass_) + 1.0));
                    z = fc * std::pow(10.0, D / 40.0); p = fc * std::pow(10.0, -D / 40.0);
                } else {
                    z = d.bassCentreHz * std::pow(d.bassZeroRatio, static_cast<double>(bass_));    // knob down: zero low, pole high = cut
                    p = d.bassCentreHz * std::pow(d.bassPoleRatio, -static_cast<double>(bass_));
                }
                vc.bass = shelfSection(warp(z), warp(p));
            }
            if (d.corrT > 0.0 && (fuzzChanged || bassChanged || trebleChanged)) {
                std::size_t bLo = 2, bHi = 2; double bW = 0.0;
                const double bk = 0.5 * (static_cast<double>(bass_) + 1.0);
                bassLaw(d, bk, bLo, bHi, bW);
                std::size_t tLo2 = 2, tHi2 = 2; double tW2 = 0.0;
                trebleLaw(d, std::clamp(static_cast<double>(treble_), 0.0, 1.0), tLo2, tHi2, tW2);
                {   // CORR shelf for Bass: DC gain and ln(centre) follow the same weights
                    const double cd = d.corrBassD[bLo] + bW * (d.corrBassD[bHi] - d.corrBassD[bLo]);
                    const double cf = std::exp(std::log(d.corrBassFc[bLo]) + bW * (std::log(d.corrBassFc[bHi]) - std::log(d.corrBassFc[bLo])));
                    vc.corrShelf = shelfSection(warp(cf * std::pow(10.0, cd / 40.0)), warp(cf * std::pow(10.0, -cd / 40.0)));
                }
                for (std::size_t sct = 0; sct < kCorrSections; ++sct) {
                    const double g = fuzzCorr(d, sct, static_cast<double>(fuzz_)) + (d.corrBass[bLo][sct] + bW * (d.corrBass[bHi][sct] - d.corrBass[bLo][sct]))
                                   + (d.corrTreble[tLo2][sct] + tW2 * (d.corrTreble[tHi2][sct] - d.corrTreble[tLo2][sct]));
                    vc.corr[sct] = rbj(kCorrKind[sct], kCorrHz[sct], kCorrQ[sct], g, designRate_);
                }
            }
            if (fuzzChanged && d.expandTe > 0.0)
                vc.expandFa = static_cast<float>(std::pow(std::clamp((static_cast<double>(fuzz_) - d.expandFz0) / (d.expandFz1 - d.expandFz0), 0.0, 1.0), d.expandFzPow));
            if (trebleChanged && d.expandTe > 0.0)
                vc.expandC1 = static_cast<float>(d.expandC1 * std::exp(d.expandTrebleK * (static_cast<double>(treble_) - 0.5)));
            if (trebleChanged) {
                const double pos = std::clamp(static_cast<double>(treble_), 0.0, 1.0);
                const int seg = std::min(3, static_cast<int>(pos * 4.0));
                const double t = pos * 4.0 - seg;
                const char kinds[4] = {'l', 'p', 'h', 'p'};
                std::size_t tLo = 2, tHi = 2; double tW = 0.0;
                if (d.corrT > 0.0) trebleLaw(d, pos, tLo, tHi, tW);
                for (std::size_t sct = 0; sct < 4; ++sct) {
                    const double g = d.corrT > 0.0 ? d.trebleDb[tLo][sct] + tW * (d.trebleDb[tHi][sct] - d.trebleDb[tLo][sct])
                                                   : d.trebleDb[static_cast<std::size_t>(seg)][sct] * (1.0 - t) + d.trebleDb[static_cast<std::size_t>(seg + 1)][sct] * t;
                    vc.treble[sct] = rbj(kinds[sct], d.trebleHz[sct], d.trebleQ[sct], g, designRate_);
                }
            }
        }
        coefValid_ = true;
        // Linear ramps over the next control period; the very first update jumps.
        const float steps = static_cast<float>(kCtlStep);
        levelNext_ = levelGain_;
        for (auto& vc : vc_) {
            vc.gainNext = vc.gainTarget;
            if (jump) { vc.gainCur = vc.gainNext; vc.gainStep = 0.0f; }
            else vc.gainStep = (vc.gainNext - vc.gainCur) / steps;
        }
        if (jump) { levelCur_ = levelNext_; levelStep_ = 0.0f; }
        else levelStep_ = (levelNext_ - levelCur_) / steps;
    }

    float delayDry(Channel& c, float x) noexcept {
        const float out = c.dry[static_cast<std::size_t>((c.dryPos + kDryLen - kLatencySamples) % kDryLen)];
        c.dry[static_cast<std::size_t>(c.dryPos)] = x;
        c.dryPos = (c.dryPos + 1) % kDryLen;
        return out;
    }

    // Wet path of the active voicing; during a mode change both run and are crossfaded. The voicing that is
    // not heard sits at rest (reset once, in updateIdle, when it drops out).
    float wetMix(Channel& c, float x) noexcept {
        if (mix_ <= 0.0f) return wet(c, 0, x);
        if (mix_ >= 1.0f) return wet(c, 1, x);
        const float a = wet(c, 0, x), b = wet(c, 1, x);
        return a + mix_ * (b - a);
    }
    void updateIdle() noexcept {
        if (mix_ > 0.0f && mix_ < 1.0f) { modeIdle_[0] = modeIdle_[1] = false; return; }
        const std::size_t idle = mix_ <= 0.0f ? 1 : 0;
        if (modeIdle_[idle]) return;
        for (auto& c : ch_) resetVoice(c.v[idle], idle);
        modeIdle_[idle] = true;
    }
    float wet(Channel& c, std::size_t vi, float x) noexcept {
        const Voicing& d = voicing(vi);
        const VoiceCoef& k = vc_[vi];
        VoiceState& st = c.v[vi];
        const double clipNeg = d.clipPos * d.clipNegRatio;
        float s[4];
        float gx = 0.0f;   // expansion gain from the (slow) drive envelope, once per host sample
        if (d.expandTe > 0.0 && k.expandFa > 0.0f) {
            const double q = static_cast<double>(st.env) / d.expandTe;
            gx = k.expandFa * static_cast<float>(std::pow(q * q, d.expandM) * std::exp(d.expandM * (1.0 - q * q)));
        }
        st.os.up(x, s[0], s[1], s[2], s[3]);
        for (float& v : s) {
            // input stage (asymmetric, antialiased), pre high-pass and Fuzz gain, all at the 4x rate
            const double xi = adaa(st.adIn, static_cast<double>(v), d.inPos, d.inPos * d.inRatio);
            float u = run2(k.hp, st.hp, static_cast<float>(xi)) * k.gainCur;
            if (d.cleanK > 0.0) {   // clean feed plus the limited high-passed part (see Voicing::cleanK)
                const double a = d.cleanK * xi * static_cast<double>(k.gainCur);
                u = static_cast<float>(a + adaaClean(st.adClean, static_cast<double>(u) - a, d.cleanPos, d.cleanNeg));
            }
            st.env += envCoef_[vi] * (std::abs(u) - st.env);
            const double ud = static_cast<double>(u), r = ud / d.quadS;
            const double arg = ud + d.biasStatic + d.biasEnv * static_cast<double>(st.env) + d.quadK * ud * ud / (1.0 + r * r);
            float y = static_cast<float>(adaa(st.ad, arg, d.clipPos, clipNeg) - k.clipRest);
            if (gx > 0.0f) {   // mid-level gain expansion (see Voicing::expandTe)
                st.expandLp += k.expandHp * (y - st.expandLp);
                y += gx * (k.expandC0 * y + k.expandC1 * (y - st.expandLp));
            }
            if (d.corrT > 0.0) {   // low-level parallel path: replace the bell-shaped part r(u) by its CORR-filtered copy
                const float r = static_cast<float>(ud / (1.0 + (ud / d.corrT) * (ud / d.corrT)));
                float rf = r;
                for (std::size_t i = 0; i < kCorrSections; ++i) rf = run2(k.corr[i], st.corr[i], rf);
                rf = run1(k.corrShelf, st.corrShelf, rf);
                const float rhf = run2(k.corrHp, st.corrHp, r);
                float rc = rhf;
                for (std::size_t i = 0; i < kCorrCentreSections; ++i) rc = run2(k.corrC[i], st.corrC[i], rc);
                y += rf - r + (rc - rhf);
            }
            // Tone network at the 4x rate: its warping then stays out of the audible band.
            y = run1(k.shelf, st.shelf, y);
            y = run1(k.lp, st.lp, y);
            if (d.postLp2Hz > 0.0) y = run1(k.lp2, st.lp2, y);
            if (d.postLp3Hz > 0.0) y = run1(k.lp3, st.lp3, y);
            y = run1(k.bass, st.bass, y);
            for (std::size_t i = 0; i < 4; ++i) y = run2(k.treble[i], st.tre[i], y);
            v = y;
        }
        float y = st.os.down(s[0], s[1], s[2], s[3]);
        st.dc += dcCoef_ * (y - st.dc);
        y -= st.dc;
        return y * levelCur_ * k.outputGain;
    }

    static void primeClipper(VoiceState& st, std::size_t v) noexcept {  // ADAA memory at the silent operating point
        const Voicing& d = voicing(v);
        st.ad.x1 = d.biasStatic;
        st.ad.f1 = asymF(d.biasStatic, d.clipPos, d.clipPos * d.clipNegRatio);
        st.adIn = {}; st.adClean = {};
    }
    static void resetVoice(VoiceState& st, std::size_t v) noexcept {
        st.hp = {}; st.env = 0.0f; st.os = {}; st.dc = 0.0f; st.shelf = {}; st.lp = {}; st.lp2 = {}; st.lp3 = {}; st.bass = {}; st.corrShelf = {}; st.tre = {}; st.corr = {}; st.corrC = {}; st.corrHp = {}; st.expandLp = 0.0f;
        primeClipper(st, v);
    }

    void resetWet() noexcept {
        for (auto& c : ch_) for (std::size_t v = 0; v < 2; ++v) resetVoice(c.v[v], v);
    }

    Parameters parameters_{};
    double sampleRate_ = 48000.0, designRate_ = 192000.0;
    float smoothCoef_ = 0.0f, rampStep_ = 0.0f, dcCoef_ = 0.0f;
    std::array<float, 2> envCoef_{};
    float fuzzTarget_ = 0.5f, bassTarget_ = 0.0f, trebleTarget_ = 0.5f, levelGainTarget_ = 1.0f, bypassTarget_ = 0.0f, mixTarget_ = 0.0f;
    float fuzz_ = 0.5f, bass_ = 0.0f, treble_ = 0.5f, levelGain_ = 1.0f, bypass_ = 0.0f, mix_ = 0.0f;
    float lastFuzz_ = -1.0f, lastBass_ = -2.0f, lastTreble_ = -1.0f;
    float levelCur_ = 1.0f, levelNext_ = 1.0f, levelStep_ = 0.0f;
    int ctl_ = 0;
    bool coefValid_ = false;
    bool wetIdle_ = false;
    std::array<bool, 2> modeIdle_{};
    std::array<VoiceCoef, 2> vc_{};
    std::array<Channel, 2> ch_{};
};

}  // namespace buzzrig
