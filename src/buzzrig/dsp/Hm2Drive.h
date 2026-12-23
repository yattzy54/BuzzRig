#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace buzzrig {

// HM-2 style distortion core (21-hm2). Host-free, JUCE-free, no allocation, no locks in process().
// Identified from input/output measurements of one software model (Swedish Chainsaw, Helix Stadium Native 1.3.3), see
// docs/gojira-measurements/v3/iterations/21-hm2.md. Parity with the hardware pedal is not claimed.
//
// Signal path
//   x -> 4x oversampling (two polyphase all-pass half-bands)
//     -> HP 117 Hz -> two real low-pass sections (4.4 and 9 kHz)
//     -> stage 1: 1 + g1(Drive) * band-pass        Drive 0..0.5 raises this gain
//     -> knee 1 : compresses the negative half-wave and expands the positive one -> HP 18 Hz (the DC it removes shifts the duty cycle to about 0.4)
//     -> stage 2: K * (1 + g2(Drive) * band-pass)  Drive 0.5..1 raises this gain
//     -> knee 2 : exactly linear inside [-kn, kp], hyperbolic to unequal ceilings outside
//     -> 4x down -> Bass bell (86 Hz) -> Treble bell (1.0..1.2 kHz)
//     -> 230 Hz dip that deepens to -5 dB only when both Bass and Treble are boosted -> Level
// Both knees use first-order antiderivative antialiasing. The bells sit after the clipper: they shape a wave of constant height.
//
// Latency: kLatencySamples at every rate, bypass included: the dry path is delayed by the same amount and is otherwise bit-exact.
class Hm2Drive {
public:
    struct Parameters {       // all 0..1 like the knobs of the reference, 0.5 = centre
        float drive = 0.5f;
        float bass = 0.5f;    // about -19 .. +19 dB at 86 Hz
        float treble = 0.5f;  // about -24 .. +22 dB at 1.1 kHz
        float level = 0.5f;   // -39.1 .. +14.7 dB, 0.5 = 0 dB
        bool bypass = false;  // true: delayed input, bit-exact
    };

    static constexpr int kLatencySamples = 4;
    static constexpr int kCtlStep = 16;

    void prepare(double sampleRate) noexcept {
        rate_ = std::clamp(sampleRate, 8000.0, 384000.0);
        smooth_ = 1.0 - std::exp(-kCtlStep / (0.015 * rate_));
        ramp_ = static_cast<float>(1.0 / (0.015 * rate_));
        const double fs = 4.0 * rate_;
        inHp_ = highPass(116.758, fs);
        inLp1_ = poleZero(4444.62, 23016.8, fs);
        inLp2_ = poleZero(8994.47, 1.0e9, fs);
        midHp_ = highPass(18.048, fs);
        setParameters(params_);
        reset();
    }

    void reset() noexcept {
        for (auto& c : ch_) c = Channel{};
        cur_ = target_;
        dryMix_ = params_.bypass ? 1.0f : 0.0f;
        ctl_ = 0;
        design(true);
    }

    void setParameters(const Parameters& p) noexcept {
        params_ = p;
        target_ = {unit(p.drive), unit(p.bass), unit(p.treble), unit(p.level)};
    }

    int latencySamples() const noexcept { return kLatencySamples; }

    // In place, 1 or 2 channels, any length. The result does not depend on how the stream is split into blocks.
    void process(float* const* io, int numCh, int n) noexcept {
        const int chs = std::min(numCh, 2);
        if (chs <= 0 || n <= 0) return;
        const float mixTarget = params_.bypass ? 1.0f : 0.0f;
        for (int i = 0; i < n; ++i) {
            if (ctl_ == 0) { ctl_ = kCtlStep; design(false); }
            --ctl_;
            scale_ += scaleStep_; g1_ += g1Step_; k_ += kStep_; g2_ += g2Step_; level_ += levelStep_;
            const float before = dryMix_;
            dryMix_ = mixTarget > dryMix_ ? std::min(mixTarget, dryMix_ + ramp_) : std::max(mixTarget, dryMix_ - ramp_);
            const bool idle = before >= 1.0f && dryMix_ >= 1.0f;
            for (int c = 0; c < chs; ++c) {
                Channel& s = ch_[static_cast<std::size_t>(c)];
                const float raw = io[c][i];
                const float x = std::isfinite(raw) ? raw : 0.0f;
                const float dry = s.delay[static_cast<std::size_t>(pos_)];
                s.delay[static_cast<std::size_t>(pos_)] = x;
                if (idle) { if (!s.clear) s.clearWet(); io[c][i] = dry; continue; }
                s.clear = false;
                const float wet = tick(s, std::clamp(static_cast<double>(x), -16.0, 16.0));
                io[c][i] = dryMix_ <= 0.0f ? wet : wet + dryMix_ * (dry - wet);
            }
            pos_ = (pos_ + 1) % kLatencySamples;
        }
    }

private:
    struct First { double b0 = 1.0, b1 = 0.0, a1 = 0.0; };
    struct Second { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };
    struct Knobs { double drive = 0.5, bass = 0.5, treble = 0.5, level = 0.5; };
    // Knee: linear up to k, then k + a v + (1 - a) v / (1 + v / c), v = |u| - k; separate constants per sign.
    struct Side { double k, c, a; };
    static constexpr Side kPos1{0.05077111, 1.20633825, 1.52649384}, kNeg1{0.02806547, 0.04722535, 0.0};
    static constexpr Side kPos2{0.00606048, 0.00686561, 0.0}, kNeg2{0.00181908, 0.00614682, 0.0};
    static constexpr double kInputGain = 0.838389;  // -1.5308 dB

    static constexpr std::array<double, 6> kHalf1{0.068204076045, 0.240270357972, 0.448676235926, 0.641122367146, 0.79999756369, 0.934482235535};
    static constexpr std::array<double, 3> kHalf2{0.103503787937, 0.371742874192, 0.751914290756};
    template <std::size_t N> struct HalfBand { std::array<double, N> x{}, y{}; };

    struct Channel {
        std::array<float, kLatencySamples> delay{};
        HalfBand<6> up1, down1;
        HalfBand<3> up2, down2;
        double hp = 0, lp1 = 0, lp2 = 0, s1h = 0, s1l = 0, mid = 0, s2h = 0, s2l = 0;
        double u1 = 0, f1 = 0, u2 = 0, f2 = 0;  // previous knee inputs and antiderivatives
        std::array<double, 2> bass{}, treble{}, dip{};
        bool clear = true;
        void clearWet() noexcept { const auto d = delay; *this = Channel{}; delay = d; }
    };

    static double unit(float v) noexcept { return std::isfinite(v) ? std::clamp(static_cast<double>(v), 0.0, 1.0) : 0.5; }
    static double finite(double v) noexcept { return std::abs(v) < 1.0e-18 ? 0.0 : v; }  // also flushes denormals

    // ---------- filters ----------
    static First bilinear(double n0, double n1, double d0, double d1, double fs) noexcept {
        const double c = 2.0 * fs, a = d0 + d1 * c;
        return {(n0 + n1 * c) / a, (n0 - n1 * c) / a, (d0 - d1 * c) / a};
    }
    static First highPass(double hz, double fs) noexcept { return bilinear(0.0, 1.0, 2.0 * std::numbers::pi * hz, 1.0, fs); }
    static First poleZero(double pole, double zero, double fs) noexcept {
        return bilinear(1.0, 1.0 / (2.0 * std::numbers::pi * zero), 1.0, 1.0 / (2.0 * std::numbers::pi * pole), fs);
    }
    static double run(const First& f, double x, double& s) noexcept {
        const double y = f.b0 * x + s;
        s = finite(f.b1 * x - f.a1 * y);
        return y;
    }
    static double run(const Second& f, double x, std::array<double, 2>& s) noexcept {
        const double y = f.b0 * x + s[0];
        s[0] = finite(f.b1 * x - f.a1 * y + s[1]);
        s[1] = finite(f.b2 * x - f.a2 * y);
        return y;
    }
    // (s^2 + n s + 1) / (s^2 + d s + 1): cut or boost of n / d at hz
    static Second bell(double hz, double n, double d, double fs) noexcept {
        const double t = std::tan(std::numbers::pi * std::min(hz / fs, 0.45)), q = t * t, a = 1.0 + d * t + q;
        return {(1.0 + n * t + q) / a, 2.0 * (q - 1.0) / a, (1.0 - n * t + q) / a, 2.0 * (q - 1.0) / a, (1.0 - d * t + q) / a};
    }
    template <std::size_t N>
    static void allpass(const std::array<double, N>& c, HalfBand<N>& s, double& even, double& odd) noexcept {
        for (std::size_t i = 0; i < N; ++i) {
            double& v = (i & 1U) ? odd : even;
            const double y = c[i] * (v - s.y[i]) + s.x[i];
            s.x[i] = finite(v);
            s.y[i] = finite(y);
            v = y;
        }
    }

    // ---------- knees ----------
    static double curve(double u, const Side& p, const Side& n) noexcept {
        const Side& s = u < 0.0 ? n : p;
        const double m = std::abs(u);
        if (m <= s.k) return u;
        const double v = m - s.k, y = s.k + s.a * v + (1.0 - s.a) * v * s.c / (s.c + v);
        return u < 0.0 ? -y : y;
    }
    static double integral(double u, const Side& p, const Side& n) noexcept {
        const Side& s = u < 0.0 ? n : p;
        const double m = std::abs(u);
        if (m <= s.k) return 0.5 * u * u;
        const double v = m - s.k;
        return 0.5 * s.k * s.k + s.k * v + 0.5 * s.a * v * v + (1.0 - s.a) * s.c * (v - s.c * std::log1p(v / s.c));
    }
    static double knee(double u, double& u0, double& f0, const Side& p, const Side& n) noexcept {
        const double f = integral(u, p, n), d = u - u0;
        const double y = std::abs(d) > 1.0e-6 * (1.0e-2 + std::abs(u)) ? (f - f0) / d : curve(0.5 * (u + u0), p, n);
        u0 = finite(u);
        f0 = u0 == 0.0 ? 0.0 : f;
        return y;
    }

    double core(Channel& s, double x) const noexcept {
        double u = run(inLp2_, run(inLp1_, run(inHp_, x * kInputGain, s.hp), s.lp1), s.lp2);
        u += g1_ * run(s1Lp_, run(s1Hp_, u, s.s1h), s.s1l);
        // Scale both sides of the same knee. Keep the ADAA history in normalised coordinates
        // so a Drive change never subtracts integrals of two different curves.
        u = run(midHp_, scale_ * knee(u / scale_, s.u1, s.f1, kPos1, kNeg1), s.mid);
        u = k_ * (u + g2_ * run(s2Lp_, run(s2Hp_, u, s.s2h), s.s2l));
        return knee(u, s.u2, s.f2, kPos2, kNeg2);
    }

    float tick(Channel& s, double x) const noexcept {
        double a = x, b = x;
        allpass(kHalf1, s.up1, a, b);
        const double two[2] = {a, b};
        double down[2];
        for (int j = 0; j < 2; ++j) {
            double p = two[j], q = two[j];
            allpass(kHalf2, s.up2, p, q);
            const double first = core(s, p), second = core(s, q);
            double e = second, o = first;
            allpass(kHalf2, s.down2, e, o);
            down[j] = 0.5 * (e + o);
        }
        double e = down[1], o = down[0];
        allpass(kHalf1, s.down1, e, o);
        return static_cast<float>(level_ * run(dip_, run(treble_, run(bass_, 0.5 * (e + o), s.bass), s.treble), s.dip));
    }

    // ---------- knob laws: monotone cubic through the measured positions ----------
    template <std::size_t N>
    static double curveAt(const std::array<double, N>& x, const std::array<double, N>& y, double v) noexcept {
        std::size_t i = 0;
        while (i + 2 < N && v >= x[i + 1]) ++i;
        const auto slope = [&](std::size_t k) { return (y[k + 1] - y[k]) / (x[k + 1] - x[k]); };
        const auto tangent = [&](std::size_t k) {
            if (k == 0) return slope(0);
            if (k == N - 1) return slope(N - 2);
            const double l = slope(k - 1), r = slope(k);
            if (l * r <= 0.0) return 0.0;
            const double hl = x[k] - x[k - 1], hr = x[k + 1] - x[k], w1 = 2.0 * hr + hl, w2 = hr + 2.0 * hl;
            return (w1 + w2) / (w1 / l + w2 / r);
        };
        const double h = x[i + 1] - x[i], t = (v - x[i]) / h, t2 = t * t, t3 = t2 * t;
        return (2 * t3 - 3 * t2 + 1) * y[i] + (t3 - 2 * t2 + t) * h * tangent(i) + (3 * t2 - 2 * t3) * y[i + 1] + (t3 - t2) * h * tangent(i + 1);
    }
    static constexpr std::array<double, 16> kDrive{0, .025, .05, .1, .125, .15, .2, .25, .35, .5, .6, .65, .75, .85, .9, 1};
    static constexpr std::array<double, 16> kMidDb{0, -4.544, -3.583, .427, 3.195, 3.355, 3.822, 4.162, 4.675, 5.434, 7.555, 8.626, 10.769, 12.861, 13.809, 15.499};
    static constexpr std::array<double, 16> kKDb{0, -4.544, -3.583, .427, 3.195, 3.355, 3.822, 4.162, 4.675, 5.434, -11.885, -11.921, -11.131, -12.289, -11.154, -10.95};
    static constexpr std::array<double, 16> kG1{0, 1.742, 3.0051, 5.7174, 6.98, 7.1806, 7.4534, 7.8641, 7.9528, 7.8446, 7.8446, 7.8446, 7.8446, 7.8446, 7.8446, 7.8446};
    static constexpr std::array<double, 16> kF1{20, 33.08, 55.3, 98.18, 119.84, 121.9, 125.97, 129.99, 129.98, 130.07, 130.07, 130.07, 130.07, 130.07, 130.07, 130.07};
    static constexpr std::array<double, 16> kP1{19256, 18277.8, 15125.8, 8965.6, 5893.5, 5732.8, 5397.5, 5074, 4992.1, 4849.4, 4849.4, 4849.4, 4849.4, 4849.4, 4849.4, 4849.4};
    static constexpr std::array<double, 16> kZ1{22024.5, 22052, 22162.7, 22528.6, 22832.3, 22851.3, 22892.1, 22932.9, 22943.5, 22962.2, 22962.2, 22962.2, 22962.2, 22962.2, 22962.2, 22962.2};
    static constexpr std::array<double, 16> kF2{9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 15.73, 22.44, 35.21, 48.01, 54.71, 68.09};
    static constexpr std::array<double, 16> kP2{20274.7, 20274.7, 20274.7, 20274.7, 20274.7, 20274.7, 20274.7, 20274.7, 20274.7, 20274.7, 19508.8, 18215.4, 15527.6, 12860.8, 11443.2, 8699.6};
    static constexpr std::array<double, 16> kZ2{21998.5, 21998.5, 21998.5, 21998.5, 21998.5, 21998.5, 21998.5, 21998.5, 21998.5, 21998.5, 22017.8, 22053.9, 22146.5, 22269, 22350.5, 22550.9};

    static constexpr std::array<double, 9> kKnob{0, .1, .25, .4, .5, .6, .75, .9, 1};
    static constexpr double kBassHz = 86.0, kDipHz = 230.0, kDipW = 0.818, kDipDb = -5.0;
    static constexpr std::array<double, 9> kBassDb{-19.491, -14.703, -7.506, -3.002, 0, 2.699, 6.747, 14.401, 19.496};
    static constexpr std::array<double, 9> kBassW{.8519, 1.0705, 1.9968, 2.6850, 2.55, 2.4118, 1.7502, .9531, .8172};
    static constexpr std::array<double, 9> kTrebleHz{1125, 1125, 1125, 1132.6, 1160, 1192.5, 1200, 1113, 1025};
    static constexpr std::array<double, 9> kTrebleDb{-24, -18.4, -7.251, -2.9, 0, 3.9, 9.75, 18.1, 22.5};
    static constexpr std::array<double, 9> kTrebleW{1.4142, 1.9611, 3.1623, 3.162, 3.162, 3.1628, 3.1622, 1.9423, 1.3802};
    static constexpr std::array<double, 9> kBoost{0, 0, 0, .01, .1, .22, .474, .82, 1};  // share of each knob in the 230 Hz dip
    static constexpr std::array<double, 9> kLevelDb{-39.1, -21.98, -10.7, -2.92, 0, 3.48, 8.7, 12.3, 14.7};

    static double gain(double db) noexcept { return std::pow(10.0, db / 20.0); }
    static double slew(double cur, double to, double c) noexcept { return std::abs(to - cur) < 1.0e-5 ? to : cur + c * (to - cur); }

    // Peak or dip of db at hz; width = sqrt(n d) is the same for a boost and the mirrored cut.
    static Second tone(double hz, double db, double width, double fs) noexcept {
        const double r = gain(0.5 * db);
        return bell(hz, width * r, width / r, fs);
    }

    // Every kCtlStep samples: move the knobs, redesign the filters when something moved, ramp the gains linearly.
    void design(bool snap) noexcept {
        const Knobs old = cur_;
        if (!snap) {
            cur_.drive = slew(cur_.drive, target_.drive, smooth_);
            cur_.bass = slew(cur_.bass, target_.bass, smooth_);
            cur_.treble = slew(cur_.treble, target_.treble, smooth_);
            cur_.level = slew(cur_.level, target_.level, smooth_);
        }
        const double fs = 4.0 * rate_;
        if (snap || cur_.drive != old.drive) {
            const double d = cur_.drive;
            s1Hp_ = highPass(curveAt(kDrive, kF1, d), fs);
            s1Lp_ = poleZero(curveAt(kDrive, kP1, d), curveAt(kDrive, kZ1, d), fs);
            s2Hp_ = highPass(curveAt(kDrive, kF2, d), fs);
            s2Lp_ = poleZero(curveAt(kDrive, kP2, d), curveAt(kDrive, kZ2, d), fs);
            // 21-hm2-fit: at low Drive the first stage clips later. Above 12.5%
            // the fitted threshold stays fixed.
            scaleTo_ = 1.0 + 0.65706899 * std::max(0.0, 1.0 - d / 0.125);
            g1To_ = curveAt(kDrive, kG1, d);
            const double kDb = curveAt(kDrive, kKDb, d);
            kTo_ = gain(kDb);
            g2To_ = std::max(0.0, gain(curveAt(kDrive, kMidDb, d) - kDb) - 1.0);
        }
        if (snap || cur_.bass != old.bass) bass_ = tone(kBassHz, curveAt(kKnob, kBassDb, cur_.bass), curveAt(kKnob, kBassW, cur_.bass), rate_);
        if (snap || cur_.treble != old.treble) treble_ = tone(curveAt(kKnob, kTrebleHz, cur_.treble), curveAt(kKnob, kTrebleDb, cur_.treble), curveAt(kKnob, kTrebleW, cur_.treble), rate_);
        if (snap || cur_.bass != old.bass || cur_.treble != old.treble)
            dip_ = tone(kDipHz, kDipDb * curveAt(kKnob, kBoost, cur_.bass) * curveAt(kKnob, kBoost, cur_.treble), kDipW, rate_);
        if (snap || cur_.level != old.level) levelTo_ = gain(curveAt(kKnob, kLevelDb, cur_.level));
        if (snap) {
            scale_ = scaleTo_; scaleStep_ = 0.0;
            g1_ = g1To_; k_ = kTo_; g2_ = g2To_; level_ = levelTo_;
            g1Step_ = kStep_ = g2Step_ = levelStep_ = 0.0;
        } else {
            const auto step = [](double& now, double& prevTo, double to, double& st) {
                now = prevTo;  // land exactly on the previous target, no accumulated rounding
                prevTo = to;
                st = (to - now) / kCtlStep;
            };
            step(scale_, scaleAt_, scaleTo_, scaleStep_);
            step(g1_, g1At_, g1To_, g1Step_);
            step(k_, kAt_, kTo_, kStep_);
            step(g2_, g2At_, g2To_, g2Step_);
            step(level_, levelAt_, levelTo_, levelStep_);
            return;
        }
        scaleAt_ = scaleTo_;
        g1At_ = g1To_; kAt_ = kTo_; g2At_ = g2To_; levelAt_ = levelTo_;
    }

    double rate_ = 48000.0, smooth_ = 1.0;
    float ramp_ = 1.0f, dryMix_ = 0.0f;
    Parameters params_;
    Knobs target_, cur_;
    int ctl_ = 0, pos_ = 0;
    First inHp_, inLp1_, inLp2_, midHp_, s1Hp_, s1Lp_, s2Hp_, s2Lp_;
    Second bass_, treble_, dip_;
    double scale_ = 1, scaleAt_ = 1, scaleTo_ = 1, scaleStep_ = 0;
    double g1_ = 0, k_ = 1, g2_ = 0, level_ = 1, g1To_ = 0, kTo_ = 1, g2To_ = 0, levelTo_ = 1;
    double g1At_ = 0, kAt_ = 1, g2At_ = 0, levelAt_ = 1, g1Step_ = 0, kStep_ = 0, g2Step_ = 0, levelStep_ = 0;
    std::array<Channel, 2> ch_{};
};

}  // namespace buzzrig
