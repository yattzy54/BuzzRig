#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace polypitch {

/**
 * Low-latency time-domain polyphonic pitch shifter (plan stage 1N).
 *
 * Two read heads run over an input ring buffer at speed r = 2^(st/12). The head delay
 * drifts by (1 - r) per sample; when it leaves the allowed range a new head is started
 * at a delay chosen by normalised cross-correlation (WSOLA-like), and the heads are
 * crossfaded with a correlation-aware gain law. No pitch detector is needed, so chords
 * work. Onsets are tracked so a splice never skips an attack (down-shift) and avoids
 * replaying it (up-shift); on an onset the head jumps straight to the attack, which keeps
 * attack latency close to the fixed minimum delay.
 *
 * Reported latency = minimum delay (≈1.2 ms). The extra delay of the shifted signal
 * varies with the interval and the material, like the reference.
 * Stereo heads are linked (same delay on L/R), correlation is computed on the mid signal.
 * No allocations in process().
 */
class SplicePitchEngine {
public:
    static constexpr int kMaxChannels = 2;

    struct Config {
        double minDelayMs = 1.2;     // fixed latency, reported to the host
        double minJumpMs = 2.5;      // smallest splice jump
        double maxJumpMs = 35.0;     // largest splice jump (>= one period of the lowest note, B0 = 32 ms)
        double corrWindowMs = 7.0;   // minimum correlation window (grows to 1.5 periods, max 30 ms)
        double maxXfadeMs = 12.0;    // crossfade length cap
        double minXfadeMs = 1.0;
        double xfadeFraction = 0.75; // crossfade as a fraction of the expected segment length
        double acceptCorr = 0.92;    // opportunistic splice threshold (down-shift)
        double lagBias = 0.06;       // score penalty for long jumps (favours low latency)
        bool onsetTracking = true;
        bool onsetHighpass = true;       // detect onsets on the first difference (pick transient)
        bool onsetInterruptsXfade = true; // an onset cuts a running crossfade short (1 ms)
        double onsetRatio = 2.2;         // fast/slow HF envelope ratio of a (pick) onset
        // v11: legato changes, note ends
        double accRel = 0.9;        // down-shift: accept a splice with corr >= accRel * periodicity confidence ...
        double accFloor = 0.6;      // ... but not below accFloor (acceptCorr stays the upper bound)
        double accMinLagMs = 5.0;   // relaxed acceptance only once the head trails the input by more than this
        double accResidMs = 5.0;    // ... and only for splices that land within this of the minimum delay (0 = any)
        double novDrop = 0.25;      // legato change: drop of the periodicity confidence from >= 0.85 (0 = off)
        double novRise = 1.3;       // HF fast/slow envelope ratio crossing that locates the change
        double novWinMs = 12.0;     // a rise up to this long after the confidence drop still counts
        double novBackMs = 15.0;    // a rise up to this long before the confidence drop counts
        double softOnsetMinLagMs = 4.0; // a legato jump is made only if the head trails by more than this
        double decayDrop = 0.35;    // note end: input envelope below decayDrop * recent peak (0 = off)
        double decayPeakMs = 50.0;  // recent-peak hold falls by 6 dB in this time
        double decayJumpFrac = 0.7; // down-shift during a note end: splice at least this fraction of the lag
        double upEnvRatio = 2.0;    // up-shift during a note end: never jump back into material > upEnvRatio * input level
        double upEnvGate = 0.6;     // ... the guard is active while the input is below upEnvGate * recent peak
        bool stereoSideFallback = false; // use side analysis when stereo mid nearly cancels
    };

    void prepare(double sampleRate, int numChannels, const Config& cfg);
    void prepare(double sampleRate, int numChannels) { prepare(sampleRate, numChannels, Config{}); }
    void reset();

    void setSemitones(float semitones) noexcept;
    // Mix glides linearly from the current value to the target (no per-block zipper); the first call
    // after reset() starts at the target (bit-exact with the former step behaviour when static).
    // setMix(m): the glide spans the next process() call. setMix(m, n): the glide spans the next n samples,
    // also across several process() calls (host block split into chunks by PitchStage).
    void setMix(float mix01) noexcept { setMix(mix01, 0); }
    void setMix(float mix01, int rampSamples) noexcept {
        mixTarget_ = mix01;
        mixRampLen_ = std::max(0, rampSamples);
        mixRampPending_ = true;
    }

    int getLatencySamples() const noexcept { return minDelaySamples_; }
    double getLatencyMs() const noexcept { return 1000.0 * minDelaySamples_ / sampleRate_; }

    void process(const float* const* inputs, float* const* outputs, int numChannels, int numSamples);

    // Telemetry for tests
    double getCurrentDelaySamples() const noexcept { return cur_.delay; }
    int64_t getSpliceCount() const noexcept { return spliceCount_; }

private:
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float z1 = 0, z2 = 0;
        void setLPF(double sr, double fc, double q);
        inline float process(float x) noexcept {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept { z1 = z2 = 0; }
    };

    struct Head {
        double delay = 0.0;
    };

    void updateAntiAlias(double ratio);
    float readCubic(const std::vector<float>& ring, double pos) const noexcept;
    // Returns best jump (samples, signed: + = further back) and its normalised correlation.
    float corrFull(int64_t endA, int64_t endB, int W, int stride) const noexcept;
    float corrDec(int64_t endA, int64_t endB, int Wd) const noexcept;
    void trackPeriod() noexcept;
    void searchJump(double curDelay, int jMin, int jMax, int dir, double& bestJ, float& bestCorr) const noexcept;
    // Intermediate delay on the way back to unison when the head is out of phase with the dry signal.
    bool findUnisonStep(double& via) const noexcept;
    void startSplice(double newDelay, float rho, int xfadeLen) noexcept;
    void detectOnset(float mono) noexcept;

    Config cfg_;
    double sampleRate_ = 48000.0;
    int numChannels_ = 2;

    std::array<std::vector<float>, kMaxChannels> ring_;
    std::vector<float> midRing_;
    int ringMask_ = 0;
    int64_t n_ = 0; // absolute index of the most recently written sample

    std::array<std::array<Biquad, 2>, kMaxChannels> aa_;
    bool aaActive_ = false;
    double aaRatio_ = 1.0;
    float aaBlend_ = 0.0f;
    float aaBlendStep_ = 0.0f;
    int aaUpdateCounter_ = 0;

    double targetRatio_ = 1.0;
    double ratio_ = 1.0;
    double ratioSmooth_ = 0.0;
    float mix_ = 1.0f;
    float mixTarget_ = 1.0f;
    bool mixSnap_ = true;
    bool mixRampPending_ = true;
    int mixRampLen_ = 0;     // 0 = over the next process() call
    int mixRampTotal_ = 0;   // current glide length, samples
    int mixRampPos_ = 0;     // samples of the current glide already done
    float mixFrom_ = 1.0f;

    int minDelaySamples_ = 58;
    int minJump_ = 120, maxJump_ = 1200, corrWin_ = 336;
    int maxXfade_ = 576, minXfade_ = 48;
    int peakGuard_ = 24;
    static constexpr double kHardMinDelay = 4.0; // causal limit for the cubic reader (+ margin)
    int corrWinMax_ = 1440;

    // Periodicity tracker on the mid signal decimated by decim_ (4 at 44.1/48 kHz, 8 at 88.2/96 kHz)
    int decim_ = 4;
    static constexpr int kMaxTrackLags = 1024;
    std::vector<float> decRing_;
    int decMask_ = 0;
    float decAcc_ = 0.0f;
    int trackWinDec_ = 360, trackInterval_ = 240, trackCountdown_ = 0;
    int period_ = 0;
    float periodConf_ = 0.0f;

    Head cur_, old_;
    bool inXfade_ = false;
    int xfadePos_ = 0, xfadeLen_ = 0;
    float xfadeRho_ = 1.0f;
    int checkCountdown_ = 0;
    // Correlation needed to crossfade at unison: onto the dry signal, and onto an intermediate delay (60 degrees of a
    // sine). The first is lower, so that a half turn takes three crossfades and not a tiny fourth one.
    static constexpr float kUnisonMinCorr = 0.45f, kUnisonStepCorr = 0.5f;
    static constexpr float kUnisonSteadyCorr = 0.98f;
    static constexpr int kMaxUnisonSteps = 3;
    int unisonSteps_ = 0;
    int64_t spliceCount_ = 0;

    // Onset tracking (absolute sample positions)
    float envFast_ = 0.0f, envSlow_ = 0.0f, onsetPrev_ = 0.0f;
    float inEnv_ = 0.0f, outEnv_ = 0.0f;
    bool xfadeFast_ = false;
    float xfadeFastFrom_ = 0.0f;
    int xfadeFastPos_ = 0;
    int onsetCooldown_ = 0;
    int64_t lastOnsetPos_ = -1;
    bool onsetPending_ = false;
    bool softOnsetPending_ = false;
    int64_t softOnsetPos_ = -1;
    int softCooldown_ = 0;
    int softMinLag_ = 192;
    int accMinLag_ = 240;
    float inPeak_ = 0.0f, inPeakRel_ = 0.9997f;
    static constexpr int kEnvDecim = 16;
    std::vector<float> envRing_;
    int envMask_ = 0;
    float pcHist_[3] = {0, 0, 0};
    int64_t novUntil_ = -1;
    int64_t riseCandPos_ = -1;
    bool riseAbove_ = false;
    int novWin_ = 576, novBack_ = 720;
    float midPower_ = 0, sidePower_ = 0;
    float envFastA_ = 0, envFastR_ = 0, envSlowA_ = 0, envSlowR_ = 0;
    int onsetBackoff_ = 72;
    int silentSamples_ = 0;
    int silenceHoldSamples_ = 144;
};

} // namespace polypitch
