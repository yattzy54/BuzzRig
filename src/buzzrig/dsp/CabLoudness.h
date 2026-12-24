// CabLoudness - how loud a cab slot is on a guitar, from its IR, its tone knobs and the guitar (11-mir-level).
// The energy of an IR does not tell it: JUCE has made that equal for every file, and the slots still differ by several dB, because
// a guitar has much more low end than top. So the response is weighted with the spectrum of the guitar and with K (BS.1770).
// How much that matters depends on the player and the amp (a ribbon against an SM57: 0.5 to 3.4 dB). So the guitar is the one just
// played into the cabinet (CabTap); without one kWeightDb stands in, the mean of recorded guitars: 11-mir-level-loudness.py.
// Everything but CabTap::push() is offline: allocates.
#pragma once

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <functional>
#include <vector>

namespace buzzrig::cabloudness {

using Weight = std::function<double(double hz)>; // power density, any scale

// What counts. Above, a guitar cabinet passes next to nothing, and dividing by its response would only bring up rounding noise.
inline constexpr double kLowestHz = 40.0, kHighestHz = 10000.0;
inline constexpr double kFirstHz = 50.0; // then three to the octave, 50 Hz .. 10 kHz
inline constexpr std::array<double, 24> kWeightDb{-19.3, -16.4, -13.6, -10.1, -8.0, -7.2, -6.0, 0.0, -2.8, -2.8, -4.1, -8.6,
                                                  -8.5, -10.6, -12.1, -12.6, -14.7, -19.5, -23.7, -27.5, -32.3, -37.5, -44.3, -50.5};

// The mean guitar behind K, 0 outside the table.
inline double meanGuitar(double hz) noexcept {
    const double at = 3.0 * std::log2(std::max(hz, 1.0) / kFirstHz);
    if (at < 0.0 || at > static_cast<double>(kWeightDb.size() - 1)) return 0.0;
    const auto i = std::min(static_cast<size_t>(at), kWeightDb.size() - 2);
    const double part = at - static_cast<double>(i);
    return std::pow(10.0, 0.1 * (kWeightDb[i] * (1.0 - part) + kWeightDb[i + 1] * part));
}

// Power gain of the K weighting, by its two filters at 48 kHz.
inline double kGain(double hz) noexcept {
    if (hz >= 24000.0) return 0.0;
    const auto z = std::polar(1.0, -juce::MathConstants<double>::twoPi * hz / 48000.0);
    const auto shelf = (1.53512485958697 + z * (-2.69169618940638 + z * 1.19839281085285)) / (1.0 + z * (-1.69065929318241 + z * 0.73248077421585));
    const auto cut = (1.0 + z * (-2.0 + z)) / (1.0 + z * (-1.99004745483398 + z * 0.99007225036621));
    return std::norm(shelf) * std::norm(cut);
}

// |H|^2, the mean of the channels, bins 0..size/2. The buffer must fit into the transform.
inline std::vector<double> powerSpectrum(const juce::AudioBuffer<float>& ir, int order) {
    juce::dsp::FFT fft(order);
    const auto size = static_cast<size_t>(fft.getSize());
    jassert(ir.getNumSamples() <= fft.getSize());
    std::vector<double> power(size / 2 + 1);
    std::vector<float> work(2 * size);
    for (int c = 0; c < ir.getNumChannels(); ++c) {
        std::fill(work.begin(), work.end(), 0.0f);
        std::copy_n(ir.getReadPointer(c), std::min(ir.getNumSamples(), fft.getSize()), work.begin());
        fft.performFrequencyOnlyForwardTransform(work.data(), true);
        for (size_t k = 0; k < power.size(); ++k) power[k] += static_cast<double>(work[k]) * work[k] / ir.getNumChannels();
    }
    return power;
}

// Loudness in dB, comparable between IRs at one rate. Not finite: silent or damaged. tone(bin): power gain of the knobs.
inline double loudnessDb(const std::vector<double>& ir, const std::function<double(size_t)>& tone, const Weight& weight, double rate) {
    double sum = 0.0;
    for (size_t k = 1; k < ir.size(); ++k)
        if (const double w = weight(0.5 * rate * static_cast<double>(k) / static_cast<double>(ir.size() - 1)); w > 0.0) sum += w * ir[k] * tone(k);
    return 10.0 * std::log10(sum);
}

// The last seconds that went into the cabinets. The audio thread only writes samples down; what they are is worked out on demand.
class CabTap {
public:
    static constexpr int kLength = 1 << 18; // 5.5 s at 48 kHz; above that rate every sample kept is the mean of a few

    void prepare(double rate) { // not while push() runs
        step_ = juce::jmax(1, juce::roundToInt(std::ceil(rate / 48000.0 - 1.0e-6)));
        rate_.store(rate / step_);
        sum_ = 0.0f;
        held_ = 0;
        written_.store(0);
    }

    void push(const juce::AudioBuffer<float>& b, int channels, int samples) noexcept { // audio thread
        const float* l = b.getReadPointer(0);
        const float* r = b.getReadPointer(std::max(0, channels - 1));
        const float scale = 0.5f / static_cast<float>(step_);
        auto at = written_.load(std::memory_order_relaxed);
        for (int i = 0; i < samples; ++i) {
            sum_ += l[i] + r[i];
            if (++held_ < step_) continue;
            ring_[at++ % kLength].store(sum_ * scale, std::memory_order_relaxed);
            sum_ = 0.0f;
            held_ = 0;
        }
        written_.store(at, std::memory_order_release);
    }

    // Spectrum of what was played, behind K. Empty function: less than a second of it was louder than kQuietDb.
    Weight guitar() const {
        constexpr int kOrder = 13, kSize = 1 << kOrder, kHop = kSize / 2;
        constexpr double kQuietDb = -50.0, kGateDb = 20.0; // of a frame; and against the loudest one
        const double rate = rate_.load();
        const auto end = written_.load(std::memory_order_acquire);
        const auto length = static_cast<int>(std::min<juce::uint64>(end, kLength - kLength / 16)); // the oldest are being overwritten
        juce::dsp::FFT fft(kOrder);
        std::vector<std::vector<double>> frames;
        std::vector<double> level;
        std::vector<float> work(2 * kSize);
        std::vector<double> k2(kSize / 2 + 1);
        for (size_t k = 1; k < k2.size(); ++k) k2[k] = kGain(rate * static_cast<double>(k) / kSize);
        for (int start = 0; start + kSize <= length; start += kHop) {
            std::fill(work.begin(), work.end(), 0.0f);
            for (int i = 0; i < kSize; ++i) {
                const float v = ring_[(end - static_cast<juce::uint64>(length - start - i)) % kLength].load(std::memory_order_relaxed);
                work[static_cast<size_t>(i)] = v * (0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(kSize)));
            }
            fft.performFrequencyOnlyForwardTransform(work.data(), true);
            std::vector<double> power(kSize / 2 + 1);
            double sum = 0.0;
            for (size_t k = 1; k < power.size(); ++k) {
                power[k] = static_cast<double>(work[k]) * work[k] * k2[k];
                sum += power[k];
            }
            if (!std::isfinite(sum)) continue;
            frames.push_back(std::move(power));
            level.push_back(10.0 * std::log10(sum * 2.0 / (0.375 * kSize * static_cast<double>(kSize)) + 1.0e-30)); // mean square
        }
        if (frames.empty()) return {};
        const double least = std::max(kQuietDb, *std::max_element(level.begin(), level.end()) - kGateDb);
        std::vector<double> total(kSize / 2 + 1);
        int used = 0;
        for (size_t i = 0; i < frames.size(); ++i) {
            if (level[i] < least) continue;
            ++used;
            for (size_t k = 0; k < total.size(); ++k) total[k] += frames[i][k];
        }
        if (used * kHop < rate) return {};
        return [total = std::move(total), perBin = rate / kSize](double hz) {
            if (hz < kLowestHz || hz > kHighestHz) return 0.0;
            const double at = hz / perBin;
            const auto i = static_cast<size_t>(at);
            if (i + 1 >= total.size()) return 0.0;
            return total[i] + (at - static_cast<double>(i)) * (total[i + 1] - total[i]);
        };
    }

private:
    std::vector<std::atomic<float>> ring_ = std::vector<std::atomic<float>>(kLength);
    std::atomic<juce::uint64> written_{0};
    std::atomic<double> rate_{48000.0};
    int step_ = 1, held_ = 0;
    float sum_ = 0.0f;
};

} // namespace buzzrig::cabloudness
