#pragma once

// ChordAnalyzer - audio chord analysis for Guitar Synth "audio Poly" (v3 stage 19). Separate from the
// monophonic NoteTracker. Header only, no JUCE. Up to three notes (dyads, triads) from a clean DI.
//
// Method: low-pass + decimation to about 12 kHz, Hann window that only covers the signal after the last
// attack (128..341 ms), 8192 point FFT, spectral peaks, then joint scoring of every 1..3 note subset of
// the best candidates (explained peak weight minus missing low harmonics minus a price per note).
// A set is published after two equal analyses in a row. Causal: the first chord arrives about 150 ms after
// the attack. No audio latency. Octave doublings are indistinguishable by design and usually report one note.
//
// Audio thread: push() and reset() do not allocate, lock or do I/O. ~110 KB: a member, not a stack local.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace buzzrig {

class ChordAnalyzer {
public:
    static constexpr int kMaxNotes = 3;

    struct Note {
        int midiNote = 0;
        float frequencyHz = 0.0f;
    };
    struct Chord {
        int count = 0;
        std::array<Note, kMaxNotes> notes{};
        float level = 0.0f; // linear input peak
    };

    void prepare(double sampleRate) noexcept {
        sr_ = std::clamp(sampleRate, 8000.0, 192000.0);
        factor_ = std::max(1, static_cast<int>(std::lround(sr_ / 12000.0)));
        decSr_ = sr_ / factor_;
        levelHop_ = std::max(16, static_cast<int>(std::lround(sr_ * 0.01)));
        const double lpHz = std::min(3800.0, sr_ * 0.3);
        lp_[0].setLowPass(sr_, lpHz, 0.541196);
        lp_[1].setLowPass(sr_, lpHz, 1.306563);
        for (int i = 0; i < kFft / 2; ++i) {
            const double w = -2.0 * kPi * i / kFft;
            cos_[static_cast<size_t>(i)] = static_cast<float>(std::cos(w));
            sin_[static_cast<size_t>(i)] = static_cast<float>(std::sin(w));
        }
        reset();
    }

    void reset() noexcept {
        ring_.fill(0.0f);
        levels_.fill(0.0f);
        lp_[0].clear();
        lp_[1].clear();
        pos_ = 0;
        decCount_ = hopCount_ = levelCount_ = 0;
        hopPeak_ = 0.0f;
        decTime_ = 0;
        attackAt_ = 0;
        sampleTime_ = lastAttackSample_ = 0;
        pending_ = {};
        current_ = {};
    }

    const Chord& chord() const noexcept { return current_; }

    // Returns true when chord() changed on this sample.
    bool push(float x) noexcept {
        if (!(std::abs(x) < 64.0f))
            x = 0.0f;
        bool changed = false;
        ++sampleTime_;
        hopPeak_ = std::max(hopPeak_, std::abs(x));
        const float f = lp_[1].tick(lp_[0].tick(x));
        if (++levelCount_ >= levelHop_) {
            levelCount_ = 0;
            const float ref = *std::max_element(levels_.begin(), levels_.end());
            if (hopPeak_ > kOpen && hopPeak_ > 1.6f * ref && sampleTime_ - lastAttackSample_ > levelHop_ * 8) {
                lastAttackSample_ = sampleTime_;
                attackAt_ = decTime_;
                pending_ = {};
            }
            for (size_t k = levels_.size() - 1; k > 0; --k)
                levels_[k] = levels_[k - 1];
            levels_[0] = hopPeak_;
            hopPeak_ = 0.0f;
            const float level = *std::max_element(levels_.begin(), levels_.end());
            if (level < kClose && current_.count > 0) {
                current_ = {};
                pending_ = {};
                changed = true;
            }
            current_.level = level;
        }
        if (++decCount_ >= factor_) {
            decCount_ = 0;
            ring_[static_cast<size_t>(pos_)] = f;
            pos_ = (pos_ + 1) & (kRing - 1);
            ++decTime_;
            if (++hopCount_ >= kHop) {
                hopCount_ = 0;
                changed = analyse() || changed;
            }
        }
        return changed;
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr int kFft = 8192, kRing = 8192, kMaxWindow = 4096, kMinWindow = 1536, kHop = 256;
    static constexpr int kMaxPeaks = 48, kCandidates = 18, kHarmonics = 40, kLowNote = 33, kHighNote = 86;
    static constexpr float kOpen = 0.006f, kClose = 0.003f;
    // Scoring constants, tuned on synthetic chords and single notes (see iterations/19-sat.md).
    static constexpr float kNotePrice = 0.035f, kMissPrice = 0.06f, kRoll = 0.07f;
    static constexpr float kOwnShare = 0.04f; // every note of a chord needs peaks of its own
    static constexpr float kCompression = 0.35f;

    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void setLowPass(double sr, double hz, double q) noexcept {
            const double w = 2.0 * kPi * hz / sr, c = std::cos(w), al = std::sin(w) / (2.0 * q);
            const double a0 = 1.0 + al;
            b0 = static_cast<float>((1.0 - c) * 0.5 / a0);
            b1 = 2.0f * b0;
            b2 = b0;
            a1 = static_cast<float>(-2.0 * c / a0);
            a2 = static_cast<float>((1.0 - al) / a0);
        }
        void clear() noexcept { z1 = z2 = 0; }
        float tick(float x) noexcept {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct Peak {
        float hz = 0.0f, mag = 0.0f;
    };
    struct Candidate {
        int midi = 0;
        float score = 0.0f;
        std::array<float, kMaxPeaks> gain{}; // weight of each peak this note explains, 0 = none
        float miss = 0.0f;                   // share of the low harmonics without a peak
        float hz = 0.0f;                     // refined fundamental
    };

    void fft() noexcept {
        for (int i = 1, j = 0; i < kFft; ++i) {
            int bit = kFft >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j |= bit;
            if (i < j) {
                std::swap(re_[static_cast<size_t>(i)], re_[static_cast<size_t>(j)]);
                std::swap(im_[static_cast<size_t>(i)], im_[static_cast<size_t>(j)]);
            }
        }
        for (int len = 2; len <= kFft; len <<= 1) {
            const int step = kFft / len;
            for (int i = 0; i < kFft; i += len)
                for (int k = 0; k < len / 2; ++k) {
                    const size_t a = static_cast<size_t>(i + k), b = a + static_cast<size_t>(len / 2),
                                 t = static_cast<size_t>(k * step);
                    const float vr = re_[b] * cos_[t] - im_[b] * sin_[t];
                    const float vi = re_[b] * sin_[t] + im_[b] * cos_[t];
                    re_[b] = re_[a] - vr;
                    im_[b] = im_[a] - vi;
                    re_[a] += vr;
                    im_[a] += vi;
                }
        }
    }

    int findPeaks(int window) noexcept {
        const float binHz = static_cast<float>(decSr_ / kFft);
        const int lo = static_cast<int>(50.0f / binHz), hi = std::min(kFft / 2 - 2, static_cast<int>(3600.0f / binHz));
        float top = 0.0f;
        for (int k = 0; k <= hi + 1; ++k) {
            const size_t s = static_cast<size_t>(k);
            mag_[s] = std::sqrt(re_[s] * re_[s] + im_[s] * im_[s]);
            if (k >= lo)
                top = std::max(top, mag_[s]);
        }
        // A peak must dominate 1.3 window bins on each side: this removes the Hann side lobes.
        const int radius = std::max(2, static_cast<int>(1.3f * static_cast<float>(kFft) / static_cast<float>(window)));
        int count = 0;
        for (int k = std::max(lo, radius); k <= hi; ++k) {
            const float m = mag_[static_cast<size_t>(k)];
            if (m < 0.012f * top)
                continue;
            bool isMax = true;
            for (int d = 1; d <= radius && isMax; ++d)
                isMax = m > mag_[static_cast<size_t>(k - d)] && m >= mag_[static_cast<size_t>(std::min(kFft / 2, k + d))];
            if (!isMax)
                continue;
            const float y0 = std::log(mag_[static_cast<size_t>(k - 1)] + 1e-12f), y1 = std::log(m + 1e-12f),
                        y2 = std::log(mag_[static_cast<size_t>(k + 1)] + 1e-12f);
            const float den = y0 - 2.0f * y1 + y2;
            const float off = den < -1e-9f ? std::clamp(0.5f * (y0 - y2) / den, -0.5f, 0.5f) : 0.0f;
            const Peak p{(static_cast<float>(k) + off) * binHz, m};
            if (count < kMaxPeaks) {
                peaks_[static_cast<size_t>(count++)] = p;
            } else {
                auto weakest = std::min_element(peaks_.begin(), peaks_.end(),
                                                [](const Peak& a, const Peak& b) { return a.mag < b.mag; });
                if (p.mag > weakest->mag)
                    *weakest = p;
            }
        }
        return count;
    }

    void describe(Candidate& c, int midi, int count) const noexcept {
        c.midi = midi;
        c.gain.fill(0.0f);
        const float f0 = 440.0f * std::pow(2.0f, (static_cast<float>(midi) - 69.0f) / 12.0f);
        float sumHz = 0.0f, sumW = 0.0f, missing = 0.0f, total = 0.0f;
        c.score = 0.0f;
        for (int h = 1; h <= kHarmonics; ++h) {
            const float target = f0 * static_cast<float>(h);
            if (target > 3600.0f)
                break;
            const float tol = std::min(0.016f * target + 1.0f, 0.22f * f0);
            int best = -1;
            float bestMag = 0.0f;
            for (int p = 0; p < count; ++p)
                if (std::abs(peaks_[static_cast<size_t>(p)].hz - target) <= tol && peaks_[static_cast<size_t>(p)].mag > bestMag) {
                    best = p;
                    bestMag = peaks_[static_cast<size_t>(p)].mag;
                }
            const float g = 1.0f / (1.0f + kRoll * static_cast<float>(h - 1));
            if (h <= 6) {
                total += g;
                if (best < 0)
                    missing += g;
            }
            if (best < 0)
                continue;
            const size_t b = static_cast<size_t>(best);
            c.gain[b] = std::max(c.gain[b], g);
            const float w = weight_[b] * g;
            c.score += w;
            if (h <= 4) {
                sumHz += w * peaks_[b].hz / static_cast<float>(h);
                sumW += w;
            }
        }
        c.miss = total > 0.0f ? missing / total : 1.0f;
        c.hz = sumW > 0.0f ? sumHz / sumW : f0;
        c.score *= 1.0f - 0.6f * c.miss;
    }

    float evaluate(const std::array<int, kMaxNotes>& set, int size, int count, float total) const noexcept {
        float explained = 0.0f, miss = 0.0f;
        for (int p = 0; p < count; ++p) {
            float g = 0.0f;
            for (int k = 0; k < size; ++k)
                g = std::max(g, cand_[static_cast<size_t>(set[static_cast<size_t>(k)])].gain[static_cast<size_t>(p)]);
            explained += g * weight_[static_cast<size_t>(p)];
        }
        for (int k = 0; k < size && size > 1; ++k) {
            float own = 0.0f;
            for (int p = 0; p < count; ++p) {
                float others = 0.0f;
                for (int j = 0; j < size; ++j)
                    if (j != k)
                        others = std::max(others, cand_[static_cast<size_t>(set[static_cast<size_t>(j)])].gain[static_cast<size_t>(p)]);
                if (others == 0.0f && cand_[static_cast<size_t>(set[static_cast<size_t>(k)])].gain[static_cast<size_t>(p)] > 0.0f)
                    own += weight_[static_cast<size_t>(p)];
            }
            if (own < kOwnShare * total)
                return -1.0f;
        }
        for (int k = 0; k < size; ++k)
            miss += cand_[static_cast<size_t>(set[static_cast<size_t>(k)])].miss;
        return explained / total - kNotePrice * static_cast<float>(size) - kMissPrice * miss;
    }

    Chord solve(int count) noexcept {
        float total = 1e-9f;
        for (int p = 0; p < count; ++p) {
            weight_[static_cast<size_t>(p)] = std::pow(peaks_[static_cast<size_t>(p)].mag, kCompression);
            total += weight_[static_cast<size_t>(p)];
        }
        int used = 0;
        for (int midi = kLowNote; midi <= kHighNote; ++midi) {
            Candidate& c = scratch_;
            describe(c, midi, count);
            // A note needs its fundamental or second harmonic.
            const float f0 = 440.0f * std::pow(2.0f, (static_cast<float>(midi) - 69.0f) / 12.0f);
            bool rooted = false;
            for (int p = 0; p < count && !rooted; ++p) {
                const float hz = peaks_[static_cast<size_t>(p)].hz;
                rooted = std::abs(hz - f0) <= 0.022f * f0 + 1.0f || std::abs(hz - 2.0f * f0) <= 0.044f * f0 + 1.0f;
            }
            if (!rooted || c.score <= 0.0f)
                continue;
            if (used < kCandidates) {
                cand_[static_cast<size_t>(used++)] = c;
            } else {
                auto weakest = std::min_element(cand_.begin(), cand_.end(),
                                                [](const Candidate& a, const Candidate& b) { return a.score < b.score; });
                if (c.score > weakest->score)
                    *weakest = c;
            }
        }
        std::array<int, kMaxNotes> set{}, best{};
        int bestSize = 0;
        float bestScore = 0.2f; // below this nothing is a confident chord
        auto consider = [&](int size) {
            const float s = evaluate(set, size, count, total);
            if (s > bestScore) {
                bestScore = s;
                bestSize = size;
                best = set;
            }
        };
        for (int a = 0; a < used; ++a) {
            set[0] = a;
            consider(1);
            for (int b = a + 1; b < used; ++b) {
                set[1] = b;
                consider(2);
                for (int c = b + 1; c < used; ++c) {
                    set[2] = c;
                    consider(3);
                }
            }
        }
        Chord out;
        out.count = bestSize;
        for (int k = 0; k < bestSize; ++k) {
            const Candidate& c = cand_[static_cast<size_t>(best[static_cast<size_t>(k)])];
            out.notes[static_cast<size_t>(k)] = {c.midi, c.hz};
        }
        std::sort(out.notes.begin(), out.notes.begin() + out.count,
                  [](const Note& a, const Note& b) { return a.midiNote < b.midiNote; });
        return out;
    }

    static bool sameNotes(const Chord& a, const Chord& b) noexcept {
        if (a.count != b.count)
            return false;
        for (int k = 0; k < a.count; ++k)
            if (a.notes[static_cast<size_t>(k)].midiNote != b.notes[static_cast<size_t>(k)].midiNote)
                return false;
        return true;
    }

    bool analyse() noexcept {
        const float level = *std::max_element(levels_.begin(), levels_.end());
        if (level < (current_.count > 0 ? kClose : kOpen))
            return false;
        const int skip = static_cast<int>(decSr_ * 0.012); // pick noise
        const int64_t available = decTime_ - attackAt_ - skip;
        if (available < kMinWindow)
            return false;
        const int n = static_cast<int>(std::min<int64_t>(available, kMaxWindow));
        re_.fill(0.0f);
        im_.fill(0.0f);
        const float step = static_cast<float>(2.0 * kPi / n);
        for (int i = 0; i < n; ++i)
            re_[static_cast<size_t>(i)] = ring_[static_cast<size_t>(pos_ - n + i) & (kRing - 1)]
                                          * (0.5f - 0.5f * std::cos(step * static_cast<float>(i)));
        fft();
        Chord found = solve(findPeaks(n));
        found.level = current_.level;
        const bool confirmed = sameNotes(found, pending_);
        pending_ = found;
        if (!confirmed)
            return false;
        const bool changed = !sameNotes(found, current_);
        current_ = found;
        return changed;
    }

    double sr_ = 48000.0, decSr_ = 12000.0;
    int factor_ = 4, pos_ = 0, decCount_ = 0, hopCount_ = 0, levelCount_ = 0, levelHop_ = 480;
    float hopPeak_ = 0.0f;
    int64_t decTime_ = 0, attackAt_ = 0, sampleTime_ = 0, lastAttackSample_ = 0;
    std::array<Biquad, 2> lp_{};
    std::array<float, kRing> ring_{};
    std::array<float, kFft> re_{}, im_{};
    std::array<float, kFft / 2> cos_{}, sin_{};
    std::array<float, kFft / 2 + 1> mag_{};
    std::array<float, 6> levels_{};
    std::array<Peak, kMaxPeaks> peaks_{};
    std::array<float, kMaxPeaks> weight_{};
    std::array<Candidate, kCandidates> cand_{};
    Candidate scratch_{};
    Chord pending_, current_;
};

} // namespace buzzrig
