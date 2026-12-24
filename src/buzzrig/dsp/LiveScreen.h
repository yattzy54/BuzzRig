// LiveScreen - what the live screens of the interface read from the audio thread (16-creative-live, R80). No JUCE.
//
// One writer (the audio thread), one reader (the message thread), one device at a time: the open one. The audio thread
// cuts what goes into and comes out of that device into frames of about 16 ms and puts them into a ring allocated at
// construction. It never waits, never allocates and never locks: a full ring drops the new frame. A frame is published
// whole and its slot is not written again until the reader has passed it.
//
// The ring is also the delay line of the screen. Every frame carries the time it is due (the time of the block, its place
// in the block and the latency behind the device); read() hands out only what is due. What the plug-in cannot know, the
// output buffer of the host and the interface, is not counted: the screen is ahead of the ear by that much.
//
// With no device selected a tap costs one relaxed atomic load.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

#include "buzzrig/dsp/GrainCloud.h"

namespace buzzrig {

class LiveScreen {
public:
    // New devices (MOD, SYNTH) are appended.
    enum class Device : std::uint32_t { none = 0, tranceGate, glitch, bitcrusher, radio, grainCloud,
                                        chordHold, tremolo, delay, reverseDelay, reverb, shimmer };
    // CHORD HOLD and FREEZE. Shimmer: waiting = pressed with nothing to hold yet, the first note will be caught; catching = that note
    // builds up the tail. Chord Hold: catching = the 20 ms before the held sound begins; empty = pressed on silence or taken over with a
    // project, it has to be pressed again.
    enum class Hold : std::uint8_t { none, waiting, catching, held, lettingGo, empty };
    enum Flags : std::uint32_t { kEffectOn = 1, kSectionOff = 2, kStereo = 4 };

    static constexpr int kSlots = 64;          // about 1 s
    static constexpr int kMaxPoints = 8;       // per frame
    static constexpr int kMaxSamples = 3072;   // per frame: 16 ms at 192 kHz
    static constexpr int kMaxBlock = 16384;    // a longer host block is not captured; the screen goes stale
    static constexpr int kStaleMs = 250;       // above a block of 8192 at 44.1 kHz (186 ms)
    static constexpr double kPointsPerSecond = 500.0;

    // About 2 ms. The peaks cover all samples of the point; the other fields are the state at its last sample.
    struct Point {
        float inPeak = 0.0f, outPeak = 0.0f;  // absolute, both channels
        // Trance Gate
        float gain = 1.0f;                    // applied to the sample, mix and on/off fade included. Also Tremolo and Chord Hold, below
        float stepPos = -1.0f;                // step index + share of the (swung) step played; -1: off or waiting
        // Glitch; lengths and distances in samples
        std::int64_t step = -1;               // grid step, as GlitchCore::stepAction takes it
        std::int32_t action = -1;             // GlitchCore::Action
        std::int32_t back = 0;                // the output reads this far before now; 0: live
        std::int32_t length = 0;              // of the looped slice or grain; 0: none
        std::int32_t captureBack = -1;        // the captured slice began this far before now; -1: none
        std::int32_t captureLength = 0;
        std::int32_t dir = 1;                 // -1: reversed
        float ratio = 1.0f;                   // playback speed (Laser)
        // POST-FX. The sound of the effect alone as it is added to the dry one, L and R: Mix, Duck and the on/off fade included.
        // Peaks over the point; mono: twice the same. Tremolo adds nothing: here its output, L and R, in Harmonic below and above 700 Hz.
        float ownPeak[2] = {0.0f, 0.0f};
        float tapePeak = 0.0f;                // Reverse Delay: what was recorded, input and repeats
        bool ringing = false;                 // switched off, the tail sounds (13-fx-tails)
        Hold hold = Hold::none;               // Shimmer, Chord Hold
        float duckDb = 0.0f;                  // Delay, Reverb, Shimmer: how much Duck takes away now
        float freezeAmount = 0.0f;            // Shimmer: 0 .. 1, crossfade into the held tail
        // Tremolo: gain and gain2 are those of L and R, in Harmonic of the bands below and above 700 Hz.
        // Chord Hold: gain is that of the chord with Attack, Release and Level, gain2 that of the one before, while it fades;
        // captureBack and captureLength (above) say what was caught.
        float gain2 = 1.0f;
        float phase = -1.0f;                  // Tremolo: 0 .. 1 in the period, left channel; -1: at rest
        // Reverse Delay: samples since the present head and the one before it started; -1: none. A head of age q reads 2q + 1 samples
        // before now. Over headHop samples the first one rises with sin^2(pi/2 q/headHop), the other falls by as much.
        std::int32_t headAge[2] = {-1, -1};
        std::int32_t headHop = 0;
    };

    struct Frame {
        Device device = Device::none;
        std::uint32_t generation = 0;
        std::uint32_t sequence = 0;           // a gap: frames were dropped
        std::uint32_t flags = 0;
        std::uint32_t dueMs = 0;
        float sampleRate = 0.0f;
        std::int64_t sampleEnd = 0;           // samples captured since select() / invalidate(), after this frame
        int samplesPerPoint = 0;
        int numPoints = 0;
        std::array<Point, kMaxPoints> points{};
        // Left channel. Bitcrusher, Radio: before and after. Chord Hold, Reverb, Shimmer: the input and the sound of the effect alone.
        int numSamples = 0;
        std::array<float, kMaxSamples> in{}, out{};
        int numGrains = 0;                    // Grain Cloud only
        std::int64_t grainsAt = 0;            // the sample (as sampleEnd) the grains were read at
        std::array<GrainCloud::View, GrainCloud::kMaxGrains> grains{};
    };

    // Given to a core: records its state at the last sample of every point. `offset` places a part of a block.
    class Probe {
    public:
        template <class Describe>
        void operator()(int i, Describe&& describe) noexcept {
            if (owner_ == nullptr || offset_ + i != next_) return;
            describe(owner_->trace_[static_cast<std::size_t>(count_)]);
            ++count_;
            next_ += owner_->samplesPerPoint_;
        }
        // POST-FX, for every sample that has it: see ownPeak and tapePeak. A sample without a call counts as silence.
        void sound(int i, float left, float right) noexcept {
            const auto at = static_cast<std::size_t>(offset_ + i);
            owner_->ownL_[at] = left;
            owner_->ownR_[at] = right;
        }
        void tape(int i, float peak) noexcept { owner_->tape_[static_cast<std::size_t>(offset_ + i)] = peak; }

    private:
        friend class LiveScreen;
        Probe(LiveScreen* o, int offset) noexcept : owner_(o), offset_(offset) {
            if (o == nullptr) return;
            const int spp = o->samplesPerPoint_;
            const int first = spp - 1 - o->pointFill_;  // last sample of the point under way
            count_ = offset <= first ? 0 : (offset - first + spp - 1) / spp;
            next_ = first + count_ * spp;
        }
        LiveScreen* owner_;
        int offset_;
        int next_ = 0, count_ = 0;
    };

    LiveScreen() : ring_(kSlots), dryL_(kMaxBlock), dryR_(kMaxBlock), trace_(kMaxBlock / 16 + 2),
                   ownL_(kMaxBlock), ownR_(kMaxBlock), tape_(kMaxBlock) {}

    // ---- any thread -----------------------------------------------------------------------------
    // Opens one device, or none. What was captured before is never handed out.
    void select(Device d) noexcept { change(static_cast<std::uint64_t>(d), true); }
    // What is on the screen is no longer true: reset, new sample rate, loaded project, bypass.
    void invalidate() noexcept { change(0, false); }
    static constexpr bool isPostFx(Device d) noexcept { return d >= Device::chordHold && d <= Device::shimmer; }
    Device selected() const noexcept { return static_cast<Device>(state_.load(std::memory_order_relaxed) & kDeviceMask); }

    // ---- audio thread ---------------------------------------------------------------------------
    bool wants(Device d) const noexcept { return selected() == d; }

    // Before the device runs: keeps its input. latencySamples: what lies behind the device up to the output of the plug-in.
    // False: not this device or nothing to capture; then neither probe() nor end() may be used.
    bool begin(Device d, const float* left, const float* right, int n, double sampleRate, std::uint32_t nowMs,
               int latencySamples, std::uint32_t flags) noexcept {
        const std::uint64_t s = state_.load(std::memory_order_relaxed);
        if (static_cast<Device>(s & kDeviceMask) != d || d == Device::none) return false;
        if (left == nullptr || n <= 0 || n > kMaxBlock || !(sampleRate >= 1000.0)) return false;
        if (s != writerState_ || sampleRate != sampleRate_ || static_cast<std::int32_t>(nowMs - lastMs_) > kStaleMs) {
            writerState_ = s;
            sampleRate_ = sampleRate;
            samplesPerPoint_ = std::clamp(static_cast<int>(std::lround(sampleRate / kPointsPerSecond)), 16, kMaxSamples);
            pointsPerFrame_ = std::clamp(kMaxSamples / samplesPerPoint_, 1, kMaxPoints);
            position_ = 0;
            pointFill_ = 0;
            frameFill_ = 0;
            slot_ = nullptr;
            open_ = false;
            point_ = {};
        }
        lastMs_ = nowMs;
        nowMs_ = nowMs;
        latency_ = std::max(0, latencySamples);
        flags_ = flags | (right != nullptr ? static_cast<std::uint32_t>(kStereo) : 0u);
        n_ = n;
        numGrains_ = 0;
        std::copy_n(left, n, dryL_.data());
        std::copy_n(right != nullptr ? right : left, n, dryR_.data());
        if (isPostFx(d))
            for (auto* own : {&ownL_, &ownR_, &tape_}) std::fill_n(own->data(), n, 0.0f);
        std::fill_n(trace_.data(), std::min(trace_.size(), static_cast<std::size_t>((pointFill_ + n) / samplesPerPoint_)), Point{});
        return true;
    }

    Probe probe(int offset = 0) noexcept { return {this, offset}; }

    // Grain Cloud: where its grains are after this block. Before end().
    void grains(const GrainCloud& cloud) noexcept {
        numGrains_ = cloud.views(grains_);
    }

    // After the device has run, on the same buffers and length.
    void end(const float* left, const float* right) noexcept {
        const bool samples = wantsSamples(), own = isPostFx(writerDevice());
        const std::int64_t blockStart = position_;
        int traced = 0;
        for (int at = 0; at < n_;) {
            if (!open_) openFrame();
            const int m = std::min(n_ - at, samplesPerPoint_ - pointFill_);
            float in = point_.inPeak, out = point_.outPeak;
            for (int i = at; i < at + m; ++i) {
                in = std::max({in, std::abs(dryL_[static_cast<std::size_t>(i)]), std::abs(dryR_[static_cast<std::size_t>(i)])});
                out = std::max({out, std::abs(left[i]), right != nullptr ? std::abs(right[i]) : 0.0f});
            }
            if (own)
                for (std::size_t i = static_cast<std::size_t>(at); i < static_cast<std::size_t>(at + m); ++i) {
                    point_.ownPeak[0] = std::max(point_.ownPeak[0], std::abs(ownL_[i]));
                    point_.ownPeak[1] = std::max(point_.ownPeak[1], std::abs(ownR_[i]));
                    point_.tapePeak = std::max(point_.tapePeak, std::abs(tape_[i]));
                }
            point_.inPeak = in;
            point_.outPeak = out;
            if (samples && slot_ != nullptr) {
                std::copy_n(dryL_.data() + at, m, slot_->in.data() + frameFill_);
                std::copy_n((own ? ownL_.data() : left) + at, m, slot_->out.data() + frameFill_);
            }
            at += m;
            pointFill_ += m;
            frameFill_ += m;
            position_ += m;
            if (pointFill_ < samplesPerPoint_) break;  // the block ends inside a point
            if (slot_ != nullptr) {
                Point p = trace_[static_cast<std::size_t>(traced)];
                p.inPeak = point_.inPeak;
                p.outPeak = point_.outPeak;
                std::copy_n(point_.ownPeak, 2, p.ownPeak);
                p.tapePeak = point_.tapePeak;
                slot_->points[static_cast<std::size_t>(frameFill_ / samplesPerPoint_ - 1)] = p;
            }
            ++traced;
            point_ = {};
            pointFill_ = 0;
            if (frameFill_ >= pointsPerFrame_ * samplesPerPoint_) publish(at, blockStart + n_);
        }
    }

    // ---- reader thread --------------------------------------------------------------------------
    // Calls fn(const Frame&) for every frame that is due, oldest first. The reference holds only inside fn.
    // Frames of an earlier selection and frames older than kStaleMs are thrown away.
    template <class Fn>
    int read(std::uint32_t nowMs, Fn&& fn) {
        int taken = 0;
        std::uint32_t r = readCount_.load(std::memory_order_relaxed);
        const std::uint32_t w = writeCount_.load(std::memory_order_acquire);
        for (; r != w; ++r) {
            const Frame& f = ring_[r % kSlots];
            if (f.generation == generation()) {
                const auto age = static_cast<std::int32_t>(nowMs - f.dueMs);
                if (age < 0) break;  // not heard yet
                if (age <= kStaleMs) {
                    fn(f);
                    shownMs_ = f.dueMs;
                    shownGeneration_ = f.generation;
                    ++taken;
                }
            }
            readCount_.store(r + 1, std::memory_order_release);
        }
        return taken;
    }

    // False: what was last read must not be shown as live.
    bool fresh(std::uint32_t nowMs) const noexcept {
        return shownGeneration_ == generation() && static_cast<std::int32_t>(nowMs - shownMs_) <= kStaleMs;
    }

private:
    static constexpr std::uint64_t kDeviceMask = 0xff;

    void change(std::uint64_t device, bool setDevice) noexcept {
        std::uint64_t s = state_.load(std::memory_order_relaxed), next;
        do {
            next = ((s & ~kDeviceMask) + (kDeviceMask + 1)) | (setDevice ? device : s & kDeviceMask);
        } while (!state_.compare_exchange_weak(s, next, std::memory_order_relaxed));
    }
    std::uint32_t generation() const noexcept { return static_cast<std::uint32_t>(state_.load(std::memory_order_relaxed) >> 8); }
    Device writerDevice() const noexcept { return static_cast<Device>(writerState_ & kDeviceMask); }
    bool wantsSamples() const noexcept {
        const auto d = writerDevice();
        return d == Device::bitcrusher || d == Device::radio || d == Device::chordHold || d == Device::reverb || d == Device::shimmer;
    }

    void openFrame() noexcept {
        open_ = true;
        frameFill_ = 0;
        const std::uint32_t w = writeCount_.load(std::memory_order_relaxed);
        slot_ = w - readCount_.load(std::memory_order_acquire) < kSlots ? &ring_[w % kSlots] : nullptr;
    }

    // `at`: samples of this block up to the end of the frame.
    void publish(int at, std::int64_t blockEnd) noexcept {
        ++sequence_;
        open_ = false;
        if (slot_ == nullptr) return;
        Frame& f = *slot_;
        slot_ = nullptr;
        f.device = writerDevice();
        f.generation = static_cast<std::uint32_t>(writerState_ >> 8);
        f.sequence = sequence_;
        f.flags = flags_;
        f.dueMs = nowMs_ + static_cast<std::uint32_t>(std::lround((at + latency_) * 1000.0 / sampleRate_));
        f.sampleRate = static_cast<float>(sampleRate_);
        f.sampleEnd = position_;
        f.samplesPerPoint = samplesPerPoint_;
        f.numPoints = frameFill_ / samplesPerPoint_;
        f.numSamples = wantsSamples() ? frameFill_ : 0;
        f.numGrains = numGrains_;
        f.grainsAt = blockEnd;
        std::copy_n(grains_.data(), numGrains_, f.grains.data());
        writeCount_.store(writeCount_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    }

    std::vector<Frame> ring_;
    std::atomic<std::uint64_t> state_{std::uint64_t{1} << 8};  // generation << 8 | device
    std::atomic<std::uint32_t> writeCount_{0}, readCount_{0};

    // Audio thread only.
    std::vector<float> dryL_, dryR_;
    std::vector<Point> trace_;  // the states of the points that end in this block
    std::vector<float> ownL_, ownR_, tape_;  // POST-FX: this block
    std::array<GrainCloud::View, GrainCloud::kMaxGrains> grains_{};
    Frame* slot_ = nullptr;
    Point point_{};
    std::uint64_t writerState_ = 0;
    double sampleRate_ = 0.0;
    std::int64_t position_ = 0;
    std::uint32_t sequence_ = 0, flags_ = 0, nowMs_ = 0, lastMs_ = 0;
    int samplesPerPoint_ = 96, pointsPerFrame_ = 8, pointFill_ = 0, frameFill_ = 0;
    int n_ = 0, latency_ = 0, numGrains_ = 0;
    bool open_ = false;

    // Reader thread only.
    std::uint32_t shownMs_ = 0, shownGeneration_ = 0;
};

}  // namespace buzzrig
