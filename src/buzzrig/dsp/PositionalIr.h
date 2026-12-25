#pragma once

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace buzzrig {

// One microphone on a grid of places on the cone and distances (11-cab-positions). The IRs of the nodes are aligned in
// time and matched in level when the grid is made, so that a sum of neighbours neither combs nor jumps. Between the nodes
// the IR is bilinear: in the place on the cone and in the logarithm of the distance. Immutable once finish() has run.
struct MicGrid {
    // Radial place as a share of the speaker radius: centre, edge of the dust cap, mid cone, edge. Distances in cm.
    static constexpr std::array<float, 4> kPlaces{0.0f, 0.30f, 0.55f, 0.80f};
    static constexpr std::array<float, 6> kCm{1.0f, 3.0f, 6.0f, 12.0f, 20.0f, 30.0f};
    static constexpr int kNodes = static_cast<int>(kPlaces.size() * kCm.size());
    static constexpr int kReferencePlace = 1, kReferenceCm = 1; // dust cap edge at 3 cm: the IR of 11-cab-mics
    static int nodeAt(int place, int cm) noexcept { return place * static_cast<int>(kCm.size()) + cm; }

    // Position 0..1: centre, edge of the dust cap at 0.25 (the default of the knob), edge of the cone at 1.
    static float placeOf(float position) noexcept {
        const float p = std::clamp(position, 0.0f, 1.0f);
        return p <= 0.25f ? p * 1.2f : 0.30f + (p - 0.25f) * (0.50f / 0.75f);
    }
    // Distance 0..1: 1 to 30 cm.
    static float cmOf(float distance) noexcept { return 1.0f + 29.0f * std::clamp(distance, 0.0f, 1.0f); }

    struct Weights {
        std::array<int, 4> node{};
        std::array<float, 4> gain{};
    };
    static Weights weights(float position, float distance) noexcept {
        const auto cell = [](const auto& at, float v, auto scale) {
            int i = 0;
            while (i + 2 < static_cast<int>(at.size()) && v >= at[static_cast<size_t>(i + 1)]) ++i;
            const float a = scale(at[static_cast<size_t>(i)]), b = scale(at[static_cast<size_t>(i + 1)]);
            return std::pair<int, float>{i, std::clamp((scale(v) - a) / (b - a), 0.0f, 1.0f)};
        };
        const auto [p, tp] = cell(kPlaces, placeOf(position), [](float v) { return v; });
        const auto [d, td] = cell(kCm, cmOf(distance), [](float v) { return std::log(v); });
        return {{nodeAt(p, d), nodeAt(p, d + 1), nodeAt(p + 1, d), nodeAt(p + 1, d + 1)},
                {(1.0f - tp) * (1.0f - td), (1.0f - tp) * td, tp * (1.0f - td), tp * td}};
    }

    int block = 64;   // partition, samples
    int length = 0;   // of every node
    int segments = 0; // partitions after the first
    std::array<std::vector<float>, kNodes> ir;      // in time
    std::array<std::vector<float>, kNodes> head;    // the first partition, backwards
    std::array<std::vector<float>, kNodes> spectra; // segments x (block + 1) complex

    int bins() const noexcept { return 2 * block + 2; } // floats of one spectrum
    static int fftOrder(int block) noexcept { return juce::roundToInt(std::log2(2 * block)); }

    // After ir[] holds `length` samples for every node.
    void finish() {
        segments = std::max(0, (length + block - 1) / block - 1);
        juce::dsp::FFT fft(fftOrder(block));
        std::vector<float> work(static_cast<size_t>(4 * block));
        for (size_t n = 0; n < ir.size(); ++n) {
            head[n].assign(static_cast<size_t>(block), 0.0f);
            for (int i = 0; i < std::min(block, length); ++i)
                head[n][static_cast<size_t>(block - 1 - i)] = ir[n][static_cast<size_t>(i)];
            spectra[n].assign(static_cast<size_t>(segments) * static_cast<size_t>(bins()), 0.0f);
            for (int s = 0; s < segments; ++s) {
                const int from = (s + 1) * block, count = std::min(block, length - from);
                std::fill(work.begin(), work.end(), 0.0f);
                std::copy_n(ir[n].data() + from, count, work.data());
                fft.performRealOnlyForwardTransform(work.data(), true);
                std::copy_n(work.data(), bins(), spectra[n].data() + s * bins());
            }
        }
    }

    std::vector<float> impulse(float position, float distance) const {
        const auto w = weights(position, distance);
        std::vector<float> out(static_cast<size_t>(length), 0.0f);
        for (size_t k = 0; k < w.node.size(); ++k)
            for (size_t i = 0; i < out.size(); ++i)
                out[i] += w.gain[k] * ir[static_cast<size_t>(w.node[k])][i];
        return out;
    }
};

// Convolution of two channels with the IR of a MicGrid at a place and distance that move while it runs. No latency: the
// first partition is a direct FIR, the others are partitioned FFT convolution with one partition of head start. The
// input spectra are independent of the IR, so another IR costs a sum of spectra; over one partition the old output
// crosses into the new one. process() neither allocates nor waits.
class PositionalConvolver {
public:
    PositionalConvolver(std::shared_ptr<const MicGrid> grid, double sampleRate)
        : grid_(std::move(grid)), block_(grid_->block), fft_(MicGrid::fftOrder(block_)) {
        const auto bins = static_cast<size_t>(grid_->bins()), segments = static_cast<size_t>(grid_->segments);
        for (auto& c : channel_) {
            c.input.assign(static_cast<size_t>(2 * block_), 0.0f);
            c.history.assign(segments * bins, 0.0f);
            for (auto& t : c.tail) t.assign(static_cast<size_t>(block_), 0.0f);
        }
        for (auto& h : head_) h.assign(static_cast<size_t>(block_), 0.0f);
        for (auto& s : spectra_) s.assign(segments * bins, 0.0f);
        work_.assign(static_cast<size_t>(4 * block_), 0.0f);
        glide_ = 1.0f - std::exp(-static_cast<float>(block_ / (sampleRate * 0.015)));
    }

    const MicGrid& grid() const noexcept { return *grid_; }

    void reset() noexcept {
        for (auto& c : channel_) {
            std::fill(c.input.begin(), c.input.end(), 0.0f);
            std::fill(c.history.begin(), c.history.end(), 0.0f);
            for (auto& t : c.tail) std::fill(t.begin(), t.end(), 0.0f);
        }
        fill_ = newest_ = 0;
        moving_ = started_ = false;
    }

    // position, distance: the knobs, 0..1. The first call after reset() starts there, later ones glide (~15 ms).
    void process(float* left, float* right, int count, float position, float distance) noexcept {
        if (!started_) {
            position_ = position;
            distance_ = distance;
            mixNodes(current_);
            started_ = true;
        }
        float* data[2] = {left, right};
        for (int done = 0; done < count;) {
            const int n = std::min(count - done, block_ - fill_);
            for (size_t c = 0; c < 2; ++c) {
                auto& ch = channel_[c];
                float* io = data[c] + done;
                std::copy_n(io, n, ch.input.data() + block_ + fill_);
                const float* first = ch.input.data() + fill_ + 1;
                const float* now = head_[current_].data();
                const float* nowTail = ch.tail[current_].data() + fill_;
                if (!moving_) {
                    for (int i = 0; i < n; ++i) io[i] = dot(now, first + i) + nowTail[i];
                    continue;
                }
                const auto other = current_ ^ 1u;
                const float* before = head_[other].data();
                const float* beforeTail = ch.tail[other].data() + fill_;
                for (int i = 0; i < n; ++i) {
                    const float a = static_cast<float>(fill_ + i + 1) / static_cast<float>(block_);
                    const float was = dot(before, first + i) + beforeTail[i];
                    io[i] = was + a * (dot(now, first + i) + nowTail[i] - was);
                }
            }
            done += n;
            fill_ += n;
            if (fill_ == block_) advance(position, distance);
        }
    }

private:
    float dot(const float* a, const float* b) const noexcept {
        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        for (int i = 0; i < block_; i += 4) {
            s0 += a[i] * b[i];
            s1 += a[i + 1] * b[i + 1];
            s2 += a[i + 2] * b[i + 2];
            s3 += a[i + 3] * b[i + 3];
        }
        return (s0 + s1) + (s2 + s3);
    }

    void mixNodes(size_t into) noexcept {
        const auto w = MicGrid::weights(position_, distance_);
        const auto sum = [&w](std::vector<float>& out, const std::array<std::vector<float>, MicGrid::kNodes>& nodes) {
            if (out.empty()) return;
            const int size = static_cast<int>(out.size());
            juce::FloatVectorOperations::copyWithMultiply(out.data(), nodes[static_cast<size_t>(w.node[0])].data(), w.gain[0], size);
            for (size_t k = 1; k < w.node.size(); ++k)
                juce::FloatVectorOperations::addWithMultiply(out.data(), nodes[static_cast<size_t>(w.node[k])].data(), w.gain[k], size);
        };
        sum(head_[into], grid_->head);
        sum(spectra_[into], grid_->spectra);
    }

    // The partition just filled becomes history; the tails of the next one are computed from it.
    void advance(float position, float distance) noexcept {
        const int segments = grid_->segments, bins = grid_->bins();
        const auto step = [this](float& value, float target) {
            if (juce::exactlyEqual(value, target)) return false;
            value += glide_ * (target - value);
            if (std::abs(target - value) < 1.0e-5f) value = target;
            return true;
        };
        const bool movedPosition = step(position_, position);
        const bool movedDistance = step(distance_, distance);
        moving_ = movedPosition || movedDistance;
        if (moving_) {
            current_ ^= 1u;
            mixNodes(current_);
        }
        if (segments > 0) newest_ = (newest_ + 1) % segments;
        for (auto& ch : channel_) {
            if (segments > 0) {
                std::fill(work_.begin(), work_.end(), 0.0f);
                std::copy(ch.input.begin(), ch.input.end(), work_.begin());
                fft_.performRealOnlyForwardTransform(work_.data(), true);
                std::copy_n(work_.data(), bins, ch.history.data() + newest_ * bins);
            }
            tailInto(ch, current_);
            if (moving_) tailInto(ch, current_ ^ 1u);
            std::copy_n(ch.input.data() + block_, block_, ch.input.data());
        }
        fill_ = 0;
    }

    struct Channel {
        std::vector<float> input;   // the partition before and the one being filled
        std::vector<float> history; // spectra of the last `segments` input frames, a ring
        std::array<std::vector<float>, 2> tail;
    };

    void tailInto(Channel& ch, size_t which) noexcept {
        const int segments = grid_->segments, bins = grid_->bins();
        std::fill(work_.begin(), work_.end(), 0.0f);
        for (int s = 0; s < segments; ++s) {
            const float* x = ch.history.data() + ((newest_ - s + segments) % segments) * bins;
            const float* h = spectra_[which].data() + s * bins;
            for (int k = 0; k < bins; k += 2) {
                work_[static_cast<size_t>(k)] += x[k] * h[k] - x[k + 1] * h[k + 1];
                work_[static_cast<size_t>(k + 1)] += x[k] * h[k + 1] + x[k + 1] * h[k];
            }
        }
        if (segments > 0) fft_.performRealOnlyInverseTransform(work_.data());
        std::copy_n(work_.data() + block_, block_, ch.tail[which].data()); // overlap-save: the second half is valid
    }

    std::shared_ptr<const MicGrid> grid_;
    const int block_;
    juce::dsp::FFT fft_;
    std::array<Channel, 2> channel_;
    std::array<std::vector<float>, 2> head_, spectra_; // of the IR now and, while it moves, of the one before
    std::vector<float> work_;
    size_t current_ = 0;
    int fill_ = 0, newest_ = 0;
    float position_ = 0.0f, distance_ = 0.0f, glide_ = 1.0f;
    bool moving_ = false, started_ = false;
};

} // namespace buzzrig
