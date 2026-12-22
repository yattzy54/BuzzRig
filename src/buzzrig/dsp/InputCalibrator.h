#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>

namespace buzzrig {

// Input auto-calibration core (23-autogain-core, LEARN). It only measures the
// mono input BEFORE inputGain and never writes audio. result() returns the
// absolute inputGain value (not a delta on the current one).
//
// Measurement: 4 s counted in samples (400 windows of round(10 ms)), absolute
// peak per window, windows louder than -50 dBFS go into a histogram of 0.1 dB
// bins over -50..+24 dBFS (peaks above +24 land in the top bin; the gain is
// then clamped anyway). Estimate = nearest-rank 99th percentile, reported as
// the bin centre (quantisation error <= 0.05 dB). gain = target - measured,
// clamped to +-24 dB. Fewer than 0.5 s of useful windows -> TooQuiet. NaN/Inf
// samples are ignored. Samples at or above 0 dBFS set `clipped`.
//
// Threads. start(), cancel(), state(), progress() and result() belong to ONE
// message thread. process() belongs to the audio thread: no locks, no
// allocation, no waiting. prepare() may only be called while process() is not
// running. Restoring the previous inputGain when the user cancels is the
// editor's job: this class never touches the parameter.
//
// Handshake and memory ordering:
//  * command_ = (sequence << 1) | isStart. The message thread publishes a new
//    value with release; the audio thread reads it with acquire and, when it
//    differs from the one it is serving, abandons the old run and (for a start)
//    clears the histogram itself. The histogram and run data are written by the
//    audio thread only.
//  * When a run is complete the audio thread stores its command value into
//    published_ with release and stops writing. The message thread reads run
//    data only after an acquire load of published_ equals its current command,
//    so all writes happen-before the reads.
//  * The data is reused only after the audio thread has seen a newer command.
//    The message thread issues that command (release) after its earlier reads,
//    so those reads happen-before the next clear. No data race, no waiting.
//  * progress_ packs (low 32 bits of command, fraction) in one atomic word, so
//    a stale value of an older run is never shown for a new one.
//
// If audio is not running the measurement does not progress; cancel() works
// regardless. prepare() with a different sample rate during a measurement
// restarts it from zero (a finished result stays valid); with the same rate the
// measurement continues.
class InputCalibrator {
public:
    enum class State { Idle, Measuring, Ready };
    enum class Status { Ok, NotReady, TooQuiet };

    struct Result {
        Status status = Status::NotReady;
        float gainDb = 0.0f;        // meaningful only when status == Ok
        bool limited = false;       // wanted more than +-24 dB
        float measuredDb = 0.0f;    // meaningful only when status == Ok
        float usefulSeconds = 0.0f; // valid for Ok and TooQuiet
        bool clipped = false;       // warning: input reached 0 dBFS
        bool nonFinite = false;     // warning: NaN/Inf samples were ignored
    };

    static constexpr int kWindows = 400;          // 4 s
    static constexpr int kMinUsefulWindows = 50;  // 0.5 s
    static constexpr float kGateDb = -50.0f, kTopDb = 24.0f, kBinDb = 0.1f;
    static constexpr int kBins = 740;             // (kTopDb - kGateDb) / kBinDb
    static constexpr float kMaxGainDb = 24.0f, kDefaultTargetDb = -12.0f;

    // ---- message thread ----------------------------------------------------
    void start() noexcept { issue(true); }
    void cancel() noexcept { issue(false); }

    State state() const noexcept {
        if (!(current_ & 1u)) return State::Idle;
        return published_.load(std::memory_order_acquire) == current_ ? State::Ready : State::Measuring;
    }

    float progress() const noexcept {
        const State s = state();
        if (s == State::Idle) return 0.0f;
        if (s == State::Ready) return 1.0f;
        const std::uint64_t p = progress_.load(std::memory_order_relaxed);
        if ((p >> 32) != (current_ & 0xffffffffu)) return 0.0f;
        return static_cast<float>(p & 0xffffffffu) / static_cast<float>(kProgressScale);
    }

    Result result(float targetDb = kDefaultTargetDb) const noexcept {
        Result r;
        if (state() != State::Ready) return r;
        if (!std::isfinite(targetDb)) targetDb = kDefaultTargetDb;
        r.clipped = clipped_;
        r.nonFinite = nonFinite_;
        r.usefulSeconds = static_cast<float>(useful_ * runWindowSeconds_);
        // Integer windows: 50 windows of round(10 ms) >= 0.5 s at any supported rate.
        if (useful_ < kMinUsefulWindows) { r.status = Status::TooQuiet; return r; }

        const int rank = (useful_ * 99 + 99) / 100; // ceil(0.99 * useful)
        int bin = 0, seen = 0;
        for (; bin < kBins - 1; ++bin) {
            seen += hist_[bin];
            if (seen >= rank) break;
        }
        r.measuredDb = kGateDb + (static_cast<float>(bin) + 0.5f) * kBinDb;
        const float wanted = targetDb - r.measuredDb;
        r.gainDb = std::clamp(wanted, -kMaxGainDb, kMaxGainDb);
        r.limited = r.gainDb != wanted;
        r.status = Status::Ok;
        return r;
    }

    // ---- audio stopped -----------------------------------------------------
    void prepare(double sampleRate) noexcept {
        if (!(sampleRate >= 1000.0 && sampleRate <= 1.0e6)) sampleRate = 48000.0; // also rejects NaN
        if (sampleRate == sampleRate_) return;
        sampleRate_ = sampleRate;
        windowLen_ = static_cast<int>(std::lround(sampleRate * 0.01));
        if (measuring_) { // restart: forget the command so process() picks it up again
            measuring_ = false;
            active_ = 0;
        }
    }

    // ---- audio thread ------------------------------------------------------
    void process(const float* mono, int n) noexcept {
        const std::uint64_t cmd = command_.load(std::memory_order_acquire);
        if (cmd != active_) begin(cmd);
        if (!measuring_ || mono == nullptr || n <= 0) return;

        for (int i = 0; i < n; ++i) {
            const std::uint32_t bits = std::bit_cast<std::uint32_t>(mono[i]) & 0x7fffffffu;
            if (bits >= 0x7f800000u) nonFinite_ = true; // bit test survives -ffast-math
            else {
                const float a = std::bit_cast<float>(bits);
                if (a > peak_) peak_ = a;
            }
            if (++pos_ == windowLen_) {
                closeWindow();
                if (windows_ == kWindows) {
                    measuring_ = false;
                    published_.store(active_, std::memory_order_release);
                    break;
                }
            }
        }
        const std::uint64_t done = static_cast<std::uint64_t>(windows_) * static_cast<std::uint64_t>(windowLen_)
                                   + static_cast<std::uint64_t>(pos_);
        const std::uint64_t total = static_cast<std::uint64_t>(kWindows) * static_cast<std::uint64_t>(windowLen_);
        progress_.store((active_ << 32) | (done * kProgressScale / total), std::memory_order_relaxed);
    }

private:
    static constexpr std::uint64_t kProgressScale = 1000000;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

    void issue(bool isStart) noexcept {
        current_ = (++sequence_ << 1) | (isStart ? 1u : 0u);
        command_.store(current_, std::memory_order_release);
    }

    // Bounded: clears kBins 16-bit counters (about 1.5 KB) once per start.
    void begin(std::uint64_t cmd) noexcept {
        active_ = cmd;
        measuring_ = (cmd & 1u) != 0;
        if (!measuring_) return;
        std::fill(hist_, hist_ + kBins, std::uint16_t{0});
        useful_ = windows_ = pos_ = 0;
        peak_ = 0.0f;
        clipped_ = nonFinite_ = false;
        runWindowSeconds_ = static_cast<double>(windowLen_) / sampleRate_;
    }

    void closeWindow() noexcept {
        if (peak_ >= 1.0f) clipped_ = true;
        if (peak_ > kGateLinear) {
            const float db = 20.0f * std::log10(peak_);
            const float x = std::clamp((db - kGateDb) / kBinDb, 0.0f, static_cast<float>(kBins - 1));
            ++hist_[static_cast<int>(x)];
            ++useful_;
        }
        peak_ = 0.0f;
        pos_ = 0;
        ++windows_;
    }

    static constexpr float kGateLinear = 0.0031622776601683794f; // -50 dBFS

    std::atomic<std::uint64_t> command_{0}, published_{0}, progress_{0};

    // message thread only
    std::uint64_t sequence_ = 0, current_ = 0;

    // audio thread only (and prepare() while audio is stopped)
    std::uint64_t active_ = 0;
    double sampleRate_ = 48000.0;
    int windowLen_ = 480, pos_ = 0, windows_ = 0;
    float peak_ = 0.0f;
    bool measuring_ = false;

    // run data: written by the audio thread, read by the message thread only
    // after published_ (see above)
    std::uint16_t hist_[kBins] = {};
    int useful_ = 0;
    double runWindowSeconds_ = 0.01;
    bool clipped_ = false, nonFinite_ = false;
};

} // namespace buzzrig
