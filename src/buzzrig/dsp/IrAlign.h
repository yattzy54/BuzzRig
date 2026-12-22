#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace buzzrig {

/**
 * Time and polarity alignment of cabinet IRs (v3 card 11-cab-align). No JUCE, no processor; not for the audio
 * thread (allocates, tens of milliseconds of work for long IRs).
 *
 * Feed it what the convolutions really hold (DualCabIR::getConvolvedIr): the files are trimmed and resampled on
 * their way there, so a shift measured on the files themselves would be wrong.
 *
 * Every slot is compared with a reference slot by normalised cross-correlation within +-maxShiftMs. The sign of the
 * strongest peak is the polarity. The peak counts only when it is clearly above the next one: otherwise the slot
 * keeps its settings.
 */
class IrAlign {
public:
    // One cabinet slot. No samples (empty or switched-off slot): the slot is left alone.
    struct Slot {
        const float* const* channels = nullptr;
        int numChannels = 0; // a mono IR is compared with both channels of a stereo one
        int numSamples = 0;
    };

    struct Config {
        double maxShiftMs = 10.0;
        double tailMs = 50.0;           // what is compared: up to this long after the latest main peak
        double minCorrelation = 0.35;   // weaker than this the IRs have too little in common
        double minPeakRatio = 1.25;     // main peak against the next one, both by magnitude
    };

    struct SlotResult {
        // apply == false: change nothing on this slot, delaySamples and invert are 0 / false.
        bool apply = false;
        int delaySamples = 0;       // absolute value for Delay, >= 0; the latest of the aligned slots has 0
        bool invert = false;        // polarity against the reference slot
        // Diagnostics, relative to the reference slot
        double lagSamples = 0.0;    // > 0: this IR arrives later (sub-sample estimate)
        double correlation = 0.0;   // signed, at the main peak
        double peakRatio = 0.0;     // main peak / next peak
    };

    static double delayMs(const SlotResult& result, double sampleRate) noexcept {
        return 1000.0 * static_cast<double>(result.delaySamples) / sampleRate;
    }

    // One result per slot. If no slot matches the reference with confidence, no slot has apply set, the reference
    // included.
    static std::vector<SlotResult> align(const std::vector<Slot>& slots, int reference, double sampleRate,
                                         const Config& config) {
        std::vector<SlotResult> results(slots.size());
        if (reference < 0 || reference >= static_cast<int>(slots.size()) || sampleRate <= 0.0)
            return results;
        const auto& ref = slots[static_cast<size_t>(reference)];
        if (!usable(ref))
            return results;

        std::vector<int> lags(slots.size(), 0);
        int latest = 0; // the reference itself
        bool any = false;
        for (size_t i = 0; i < slots.size(); ++i) {
            if (static_cast<int>(i) == reference || !usable(slots[i]))
                continue;
            results[i] = compare(ref, slots[i], sampleRate, config, lags[i]);
            if (!results[i].apply)
                continue;
            latest = std::max(latest, lags[i]);
            any = true;
        }
        if (!any)
            return results;

        auto& own = results[static_cast<size_t>(reference)];
        own.apply = true;
        own.correlation = 1.0;
        for (size_t i = 0; i < slots.size(); ++i)
            if (results[i].apply)
                results[i].delaySamples = latest - lags[i];
        return results;
    }

    static std::vector<SlotResult> align(const std::vector<Slot>& slots, int reference, double sampleRate) {
        return align(slots, reference, sampleRate, Config{});
    }

private:
    static bool usable(const Slot& slot) noexcept {
        return slot.channels != nullptr && slot.numChannels > 0 && slot.numSamples > 0;
    }

    static int mainPeak(const Slot& slot) noexcept {
        int at = 0;
        float peak = 0.0f;
        for (int c = 0; c < slot.numChannels; ++c)
            for (int i = 0; i < slot.numSamples; ++i)
                if (const float v = std::abs(slot.channels[c][i]); v > peak) {
                    peak = v;
                    at = i;
                }
        return at;
    }

    // The slot with its channels, limited to `length` samples and padded with `pad` zeros on both sides.
    static std::vector<float> padded(const Slot& slot, int channel, int length, int pad) {
        std::vector<float> out(static_cast<size_t>(length + 2 * pad), 0.0f);
        const float* in = slot.channels[std::min(channel, slot.numChannels - 1)];
        std::copy(in, in + std::min(length, slot.numSamples), out.begin() + pad);
        return out;
    }

    static double dot(const float* a, const float* b, int n) noexcept {
        double sum = 0.0;
        for (int start = 0; start < n; start += 256) { // float inside a run (vectorised), double between runs
            const int len = std::min(256, n - start);
            float lanes[8] = {};
            int i = 0;
            for (; i + 8 <= len; i += 8)
                for (int k = 0; k < 8; ++k)
                    lanes[k] += a[start + i + k] * b[start + i + k];
            for (; i < len; ++i)
                lanes[0] += a[start + i] * b[start + i];
            for (const float lane : lanes)
                sum += static_cast<double>(lane);
        }
        return sum;
    }

    // lag: the peak in whole samples. The delays are made of it and not of the sub-sample estimate: no other whole
    // shift gives a louder sum, and a fractional delay would dull the top end.
    static SlotResult compare(const Slot& ref, const Slot& other, double sampleRate, const Config& config, int& lag) {
        SlotResult result;
        const int maxLag = std::max(1, static_cast<int>(std::ceil(config.maxShiftMs * 0.001 * sampleRate)));
        const int length = std::min(std::max(ref.numSamples, other.numSamples),
                                    std::max(mainPeak(ref), mainPeak(other))
                                        + static_cast<int>(config.tailMs * 0.001 * sampleRate) + 1);
        const int numChannels = std::max(ref.numChannels, other.numChannels);

        // corr[m]: other delayed by m - maxLag - 1 against ref; one lag more on each side to tell a peak from a slope
        const int numLags = 2 * maxLag + 3;
        std::vector<double> corr(static_cast<size_t>(numLags), 0.0);
        double refEnergy = 0.0, otherEnergy = 0.0;
        for (int c = 0; c < numChannels; ++c) {
            const auto a = padded(ref, c, length, 0);
            const auto b = padded(other, c, length, maxLag + 1);
            refEnergy += dot(a.data(), a.data(), length);
            otherEnergy += dot(b.data(), b.data(), static_cast<int>(b.size()));
            for (int m = 0; m < numLags; ++m)
                corr[static_cast<size_t>(m)] += dot(a.data(), b.data() + m, length);
        }
        const double scale = std::sqrt(refEnergy * otherEnergy);
        if (!(scale > 1.0e-20) || !std::isfinite(scale))
            return result;

        const auto mag = [&corr](int m) { return std::abs(corr[static_cast<size_t>(m)]); };
        int best = 1;
        for (int m = 2; m <= numLags - 2; ++m)
            if (mag(m) > mag(best))
                best = m;
        // The largest value at the end of the range is a slope towards a peak outside it.
        const bool inside = mag(best) >= mag(best - 1) && mag(best) >= mag(best + 1);
        double second = 0.0;
        for (int m = 1; m <= numLags - 2; ++m)
            if (std::abs(m - best) > 1 && mag(m) >= mag(m - 1) && mag(m) >= mag(m + 1))
                second = std::max(second, mag(m));

        double fraction = 0.0;
        const double curve = mag(best - 1) - 2.0 * mag(best) + mag(best + 1);
        if (inside && curve < 0.0)
            fraction = 0.5 * (mag(best - 1) - mag(best + 1)) / curve;

        lag = best - maxLag - 1;
        result.lagSamples = static_cast<double>(lag) + fraction;
        result.correlation = corr[static_cast<size_t>(best)] / scale;
        result.peakRatio = second > 0.0 ? mag(best) / second : 1.0e6;
        result.apply = inside && std::abs(result.correlation) >= config.minCorrelation
                       && result.peakRatio >= config.minPeakRatio;
        result.invert = result.apply && corr[static_cast<size_t>(best)] < 0.0;
        return result;
    }
};

} // namespace buzzrig
