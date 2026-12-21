#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace buzzrig {

// Pre-EQ core (10-eq): three independent bell (peaking) bands in front of the
// amp. Each band is an RBJ peaking biquad (transposed direct form II, double
// state) with gain +-12 dB, 40..16000 Hz and Q 0.3..8. Defaults: centres
// 200 / 1500 / 4500 Hz, Q 1, gain 0 dB.
//
// A band whose gain is exactly 0 dB (current and target) is skipped, so a flat
// EQ is bit-exact. Gain (dB), frequency (log) and Q (log) slide with a 10 ms
// one-pole; coefficients are recomputed per sample only while a band is moving.
// Bypass is a 15 ms linear crossfade and exactly the input once finished.
// Latency 0, no allocation and no locks in process().
class PreEq {
public:
    static constexpr int kBands = 3;
    static constexpr float kMinFreq = 40.0f, kMaxFreq = 16000.0f;
    static constexpr float kMinQ = 0.3f, kMaxQ = 8.0f, kMaxGainDb = 12.0f;

    struct Band {
        float freqHz;
        float q = 1.0f;
        float gainDb = 0.0f;
    };
    struct Parameters {
        Band band[kBands] = {{200.0f}, {1500.0f}, {4500.0f}};
        bool bypass = false;
    };

    // RBJ peaking coefficients, normalised (a0 = 1); shared with the tests.
    struct Coefs { double b0, b1, b2, a1, a2; };
    static Coefs rbjPeak(double sr, double f, double q, double gainDb) noexcept {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * std::numbers::pi * f / sr;
        const double alpha = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        const double a0 = 1.0 + alpha / A;
        return {(1.0 + alpha * A) / a0, -2.0 * c / a0, (1.0 - alpha * A) / a0,
                -2.0 * c / a0, (1.0 - alpha / A) / a0};
    }

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::max(8000.0, sampleRate);
        smoothCoef_ = 1.0 - std::exp(-1.0 / (0.010 * sampleRate_));
        bypassStep_ = static_cast<float>(1.0 / (0.015 * sampleRate_));
        setParameters(parameters_);
        reset();
        for (auto& b : bands_) { // start settled on the targets
            b.gain = b.tGain; b.lf = b.tLf; b.lq = b.tLq;
            updateCoefs(b);
        }
        bypassMix_ = bypassTarget_;
    }

    void reset() noexcept {
        for (auto& b : bands_) b.z[0][0] = b.z[0][1] = b.z[1][0] = b.z[1][1] = 0.0;
        bypassMix_ = bypassTarget_;
    }

    void setParameters(const Parameters& p) noexcept {
        parameters_ = p;
        const double fMax = std::min<double>(kMaxFreq, 0.45 * sampleRate_);
        for (int i = 0; i < kBands; ++i) {
            auto& b = bands_[i];
            const double f = std::clamp<double>(finite(p.band[i].freqHz, 1000.0f), kMinFreq, fMax);
            b.tLf = std::log(f);
            b.tLq = std::log(std::clamp<double>(finite(p.band[i].q, 1.0f), kMinQ, kMaxQ));
            b.tGain = std::clamp<double>(finite(p.band[i].gainDb, 0.0f), -kMaxGainDb, kMaxGainDb);
        }
        bypassTarget_ = p.bypass ? 1.0f : 0.0f;
    }

    // In place; ch[0..numCh-1] each hold n samples. n is the real block length.
    void process(float* const* ch, int numCh, int n) noexcept {
        if (numCh <= 0 || n <= 0) return;
        numCh = std::min(numCh, 2);
        for (int s = 0; s < n; ++s) {
            if (bypassMix_ == 1.0f && bypassTarget_ == 1.0f) return; // exact input
            for (auto& b : bands_) advance(b);
            if (bypassMix_ != bypassTarget_) {
                const float d = bypassTarget_ - bypassMix_;
                bypassMix_ = std::abs(d) <= bypassStep_ ? bypassTarget_
                                                        : bypassMix_ + (d > 0.0f ? bypassStep_ : -bypassStep_);
            }
            for (int c = 0; c < numCh; ++c) {
                const float in = ch[c][s];
                double y = in;
                for (auto& b : bands_) {
                    if (b.passthrough) continue;
                    const double out = b.c.b0 * y + b.z[c][0];
                    b.z[c][0] = b.c.b1 * y - b.c.a1 * out + b.z[c][1];
                    b.z[c][1] = b.c.b2 * y - b.c.a2 * out;
                    y = out;
                }
                float o = static_cast<float>(y);
                if (bypassMix_ > 0.0f) o = bypassMix_ >= 1.0f ? in : o + (in - o) * bypassMix_;
                ch[c][s] = o;
            }
        }
    }

    int latencySamples() const noexcept { return 0; }

private:
    struct BandState {
        double gain = 0.0, lf = 0.0, lq = 0.0;
        double tGain = 0.0, tLf = 0.0, tLq = 0.0;
        Coefs c{1.0, 0.0, 0.0, 0.0, 0.0};
        bool passthrough = true;
        double z[2][2] = {};
    };

    static float finite(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }

    void updateCoefs(BandState& b) noexcept {
        b.passthrough = (b.gain == 0.0);
        if (b.passthrough) b.z[0][0] = b.z[0][1] = b.z[1][0] = b.z[1][1] = 0.0;
        else b.c = rbjPeak(sampleRate_, std::exp(b.lf), std::exp(b.lq), b.gain);
    }

    void advance(BandState& b) noexcept {
        if (b.gain == b.tGain && b.lf == b.tLf && b.lq == b.tLq) return;
        b.gain += (b.tGain - b.gain) * smoothCoef_;
        b.lf += (b.tLf - b.lf) * smoothCoef_;
        b.lq += (b.tLq - b.lq) * smoothCoef_;
        if (std::abs(b.tGain - b.gain) < 1.0e-4) b.gain = b.tGain;
        if (std::abs(b.tLf - b.lf) < 1.0e-6) b.lf = b.tLf;
        if (std::abs(b.tLq - b.lq) < 1.0e-6) b.lq = b.tLq;
        updateCoefs(b);
    }

    Parameters parameters_;
    BandState bands_[kBands];
    double sampleRate_ = 48000.0;
    double smoothCoef_ = 0.002;
    float bypassStep_ = 0.001f;
    float bypassMix_ = 0.0f, bypassTarget_ = 0.0f;
};

} // namespace buzzrig
