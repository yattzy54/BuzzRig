#pragma once

#include "IrAlign.h"
#include <numbers>

namespace buzzrig {

// Offline only. Borrows 2..6 post-convolution IRs at one common rate for the
// duration of the call. No state, parameter writes or audio callback.
class IrMulti {
public:
    using Slot = IrAlign::Slot;
    enum class Reason {
        matched, empty, invalidData, silent, invalidReference, noMatch,
        weakCorrelation, ambiguousPeak, outsideRange, exceedsSpan
    };

    struct Suggestion {
        Reason reason = Reason::noMatch;
        bool proposed() const noexcept { return reason == Reason::matched; }
        double delayMs = 0.0;       // absolute, grid 0.01 ms
        bool invert = false;        // relative to the reference Phase
        double gainDb = 0.0;        // relative to the reference Level, before parameter limits
        double correlation = 0.0;   // signed IrAlign peak
        double peakRatio = 0.0;
        double confidence() const noexcept { return std::min(1.0, std::abs(correlation)); }
    };

    // An empty result means invalid count or rate. Otherwise indices are preserved.
    // maxDelayMs: the longest Delay of each slot, 10 ms for every slot if left out. A slot that would need more is not proposed.
    static std::vector<Suggestion> analyse(const std::vector<Slot>& slots, int reference, double rate, const std::vector<double>& maxDelayMs = {}) {
        if (slots.size() < 2 || slots.size() > 6 || !std::isfinite(rate) || rate <= 16000 || rate > 768000)
            return {};

        const size_t n = slots.size();
        const auto ref = static_cast<size_t>(reference);
        std::vector<Suggestion> out(n);
        auto valid = slots;
        std::vector<double> energy(n);
        for (size_t i = 0; i < n; ++i) {
            out[i].reason = measure(slots[i], rate, energy[i]);
            if (out[i].reason != Reason::noMatch)
                valid[i] = {};
        }
        if (ref >= n || !valid[ref].channels) {
            for (auto& s : out)
                if (s.reason == Reason::noMatch)
                    s.reason = Reason::invalidReference;
            return out;
        }

        const IrAlign::Config config;
        const auto aligned = IrAlign::align(valid, reference, rate, config);
        // IrAlign permits +/-10 ms around the reference. Choose the largest
        // group containing it whose delays all fit their slots. Ties favour less
        // reference delay. Never clamp a lag and claim a false match.
        std::vector<int> limit(n);
        for (size_t i = 0; i < n; ++i)
            limit[i] = static_cast<int>(std::floor(rate * 0.001 * (i < maxDelayMs.size() ? maxDelayMs[i] : 10.0)));
        int origin = aligned[ref].delaySamples;
        int most = 0;
        for (const auto& candidate : aligned) {
            if (!candidate.apply || candidate.delaySamples > aligned[ref].delaySamples
                || aligned[ref].delaySamples - candidate.delaySamples > limit[ref])
                continue;
            const int start = candidate.delaySamples;
            int count = 0;
            for (size_t i = 0; i < n; ++i)
                count += aligned[i].apply && aligned[i].delaySamples >= start && aligned[i].delaySamples - start <= limit[i] ? 1 : 0;
            if (count > most || (count == most && start > origin)) {
                most = count;
                origin = start;
            }
        }

        for (size_t i = 0; i < n; ++i) {
            if (!valid[i].channels)
                continue;
            const auto& a = aligned[i];
            auto& s = out[i];
            s.correlation = a.correlation;
            s.peakRatio = a.peakRatio;
            const int delay = a.delaySamples - origin;
            if (!a.apply) {
                if (i != ref) {
                    if (s.confidence() < config.minCorrelation)
                        s.reason = Reason::weakCorrelation;
                    else if (a.peakRatio < config.minPeakRatio)
                        s.reason = Reason::ambiguousPeak;
                    else
                        s.reason = Reason::outsideRange;
                }
            } else if (delay < 0 || delay > limit[i] || most < 2) {
                s.reason = Reason::exceedsSpan;
            } else {
                s.reason = Reason::matched;
                s.delayMs = std::round(100000.0 * delay / rate) / 100.0;
                s.invert = a.invert;
                s.gainDb = 10.0 * std::log10(energy[ref] / energy[i]);
            }
        }
        return out;
    }

private:
    // Two cascaded second-order Butterworth sections at each band edge.
    struct Filter {
        double b, sign, a1, a2, z1 = 0, z2 = 0;

        Filter(double rate, double hz, bool highPass) {
            const double k = std::tan(std::numbers::pi * hz / rate);
            const double t = k * std::numbers::sqrt2;
            const double norm = 1.0 / (1.0 + t + k * k);
            b = (highPass ? 1.0 : k * k) * norm;
            sign = highPass ? -2.0 : 2.0;
            a1 = 2.0 * (k * k - 1.0) * norm;
            a2 = (1.0 - t + k * k) * norm;
        }

        double tick(double x) {
            const double y = b * x + z1;
            z1 = sign * b * x - a1 * y + z2;
            z2 = b * x - a2 * y;
            return y;
        }
    };

    static Reason measure(const Slot& slot, double rate, double& energy) {
        if (!slot.channels || slot.numSamples <= 0 || slot.numChannels <= 0)
            return Reason::empty;
        if (slot.numChannels > 2)
            return Reason::invalidData;
        for (int c = 0; c < slot.numChannels; ++c) {
            const auto* samples = slot.channels[c];
            if (!samples)
                return Reason::invalidData;
            Filter hp(rate, 80, true), lp(rate, 8000, false);
            auto hp2 = hp, lp2 = lp;
            const auto accumulate = [&](double x) {
                const double y = lp2.tick(lp.tick(hp2.tick(hp.tick(x))));
                energy += y * y;
            };
            for (int j = 0; j < slot.numSamples; ++j) {
                if (!std::isfinite(samples[j]))
                    return Reason::invalidData;
                accumulate(samples[j]);
            }
            // Include the filter decay even for an impulse at the very last sample.
            for (int j = 0; j < static_cast<int>(rate * 0.05); ++j)
                accumulate(0.0);
        }
        energy /= slot.numChannels;
        return energy > 0.0 ? Reason::noMatch : Reason::silent;
    }
};

} // namespace buzzrig
