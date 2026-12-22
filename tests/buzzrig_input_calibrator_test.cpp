// 23-autogain-core: isolated checks of the input auto-calibration core.
//   clang++ -O2 -std=c++20 -Isrc tests/buzzrig_input_calibrator_test.cpp -o buzzrig_input_calibrator_test
//   ./buzzrig_input_calibrator_test [di.wav]
#include "buzzrig/dsp/InputCalibrator.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <numbers>
#include <random>
#include <thread>
#include <vector>

using buzzrig::InputCalibrator;
using State = InputCalibrator::State;
using Status = InputCalibrator::Status;
using Result = InputCalibrator::Result;

static std::atomic<long> gAllocs{0};
static std::atomic<bool> gCount{false};
void* operator new(std::size_t n) {
    if (gCount) ++gAllocs;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {
int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.6g)\n", what, v); }
}

constexpr double kPi = std::numbers::pi;
const double kRates[] = {44100.0, 48000.0, 96000.0};
const float kTargets[] = {-18.0f, -12.0f, -6.0f};
double lin(double db) { return std::pow(10.0, db / 20.0); }
int windowOf(double sr) { return static_cast<int>(std::lround(sr * 0.01)); }
int runLength(double sr) { return 400 * windowOf(sr); }

// Feeds x in blocks of `block` samples (0 = random 1..3000) after start().
void feed(InputCalibrator& c, const std::vector<float>& x, int block, unsigned seed = 7) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> d(1, 3000);
    for (size_t i = 0; i < x.size();) {
        const int n = static_cast<int>(std::min<size_t>(block > 0 ? block : d(rng), x.size() - i));
        c.process(x.data() + i, n);
        i += static_cast<size_t>(n);
    }
}

// Independent reference: exact sort of window peaks; windows are gated on the
// ORIGINAL signal (> -50 dBFS), peaks are taken after applying gainDb.
double refPercentileDb(const std::vector<float>& x, double sr, double gainDb, int* useful = nullptr) {
    const int w = windowOf(sr);
    const double g = lin(gainDb);
    std::vector<double> peaks;
    for (int k = 0; k < 400 && static_cast<size_t>((k + 1) * w) <= x.size(); ++k) {
        double p = 0.0;
        for (int i = k * w; i < (k + 1) * w; ++i)
            if (std::isfinite(x[i])) p = std::max(p, std::abs(static_cast<double>(x[i])));
        if (p > lin(-50.0)) peaks.push_back(p * g);
    }
    if (useful != nullptr) *useful = static_cast<int>(peaks.size());
    if (peaks.empty()) return -1000.0;
    std::sort(peaks.begin(), peaks.end());
    const size_t rank = static_cast<size_t>(std::ceil(0.99 * static_cast<double>(peaks.size()) - 1e-9));
    return 20.0 * std::log10(peaks[rank - 1]);
}

double worstTarget = 0.0; // worst |percentile after gain - target|, not limited

Result measure(const std::vector<float>& x, double sr, int block, float target) {
    InputCalibrator c;
    c.prepare(sr);
    c.start();
    feed(c, x, block);
    return c.result(target);
}

// Full acceptance for one signal: all targets, blocks 64/512/1/4096/random.
void accept(const char* name, const std::vector<float>& x, double sr) {
    for (float t : kTargets) {
        const Result base = measure(x, sr, 512, t);
        check(base.status == Status::Ok, name, sr);
        if (base.status != Status::Ok) return;
        const double raw = refPercentileDb(x, sr, 0.0);
        if (std::abs(t - raw) <= 23.9) {
            const double err = std::abs(refPercentileDb(x, sr, base.gainDb) - t);
            worstTarget = std::max(worstTarget, err);
            check(err <= 0.5 && !base.limited, name, err);
        } else if (std::abs(t - raw) >= 24.1) {
            check(base.limited && base.gainDb == (t > raw ? 24.0f : -24.0f), name, base.gainDb);
        }
        for (int block : {64, 1, 4096, 0}) {
            const Result r = measure(x, sr, block, t);
            check(r.status == base.status && r.gainDb == base.gainDb && r.measuredDb == base.measuredDb
                      && r.usefulSeconds == base.usefulSeconds && r.limited == base.limited,
                  "block size independent", block);
        }
    }
}

std::vector<float> sine(double sr, double f, double db, double phase = 0.3) {
    std::vector<float> v(runLength(sr));
    for (size_t i = 0; i < v.size(); ++i)
        v[i] = static_cast<float>(lin(db) * std::sin(2 * kPi * f * static_cast<double>(i) / sr + phase));
    return v;
}

std::vector<float> noiseBursts(double sr, double db, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> d(-1.0f, 1.0f);
    std::vector<float> v(runLength(sr));
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        const bool on = std::fmod(t, 0.7) < 0.3; // 300 ms burst, 400 ms pause
        v[i] = d(rng) * static_cast<float>(on ? lin(db) : lin(-70.0));
    }
    return v;
}

std::vector<float> plucks(double sr, double db, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> d(-12.0, 0.0);
    std::vector<float> v(runLength(sr), 0.0f);
    const double freqs[] = {41.2, 82.4, 110.0, 196.0, 329.6};
    const int step = static_cast<int>(0.33 * sr);
    for (int n = 0; n * step < static_cast<int>(v.size()); ++n) {
        const double f = freqs[n % 5], a = lin(db + (n == 3 ? 0.0 : d(rng)));
        for (int i = 0; i < step && n * step + i < static_cast<int>(v.size()); ++i) {
            const double t = i / sr;
            v[n * step + i] = static_cast<float>(a * std::exp(-t / 0.09) * std::min(1.0, t / 0.002)
                * (0.7 * std::sin(2 * kPi * f * t) + 0.3 * std::sin(2 * kPi * 3.01 * f * t)));
        }
    }
    return v;
}

// Silence with `windows` whole windows of a square-ish signal at db, starting at window 37.
std::vector<float> partial(double sr, int windows, double db) {
    std::vector<float> v(runLength(sr), 0.0f);
    const int w = windowOf(sr);
    for (int i = 37 * w; i < (37 + windows) * w; ++i) v[i] = static_cast<float>((i & 1 ? -1.0 : 1.0) * lin(db));
    return v;
}

void testSignals() {
    double worstSine = 0.0, worstLow = 0.0;
    for (double sr : kRates) {
        for (double f : {41.0, 110.0, 997.0, 5000.0})
            for (double db : {-3.0, -12.0, -20.3, -33.0, -44.0}) {
                const auto x = sine(sr, f, db);
                accept("sine", x, sr);
                const Result r = measure(x, sr, 512, -12.0f);
                const double e = std::abs(r.measuredDb - db);
                worstSine = std::max(worstSine, e);
                if (f == 41.0) worstLow = std::max(worstLow, e);
                check(e <= 0.5, "sine measured vs true amplitude", e);
            }
        for (double f : {30.0, 41.0})
            for (int k = 0; k < 16; ++k) { // start phase sweep for low notes
                const auto x = sine(sr, f, -20.0, k * kPi / 8);
                const double e = std::abs(measure(x, sr, 512, -12.0f).measuredDb + 20.0);
                worstLow = std::max(worstLow, e);
                check(e <= 0.5, "low sine phase sweep", e);
            }
        for (double db : {-6.0, -18.0, -35.0}) {
            accept("noise bursts", noiseBursts(sr, db, 11), sr);
            accept("plucks", plucks(sr, db, 5), sr);
        }
    }
    std::printf("worst |percentile(after gain) - target| = %.4f dB\n", worstTarget);
    std::printf("worst sine measured - true amplitude = %.4f dB (30/41 Hz: %.4f dB)\n", worstSine, worstLow);
}

void testRejectAndLimits() {
    for (double sr : kRates) {
        std::vector<float> silence(runLength(sr), 0.0f);
        Result r = measure(silence, sr, 512, -12.0f);
        check(r.status == Status::TooQuiet && r.gainDb == 0.0f && r.usefulSeconds == 0.0f, "silence", sr);

        auto floor60 = silence;
        std::mt19937 rng(3);
        std::uniform_real_distribution<float> d(-1.0f, 1.0f);
        for (auto& s : floor60) s = d(rng) * static_cast<float>(lin(-60.0));
        r = measure(floor60, sr, 512, -12.0f);
        check(r.status == Status::TooQuiet && r.gainDb == 0.0f, "noise floor -60", sr);

        for (auto base : {silence, floor60}) {
            base[base.size() / 3] = 0.9f;
            r = measure(base, sr, 512, -12.0f);
            check(r.status == Status::TooQuiet && r.gainDb == 0.0f, "single click", r.usefulSeconds);
        }
        // useful signal below / at / just over 0.5 s
        r = measure(partial(sr, 49, -20), sr, 512, -12.0f);
        check(r.status == Status::TooQuiet && std::abs(r.usefulSeconds - 0.49f) < 1e-4, "0.49 s", r.usefulSeconds);
        r = measure(partial(sr, 50, -20), sr, 512, -12.0f);
        check(r.status == Status::Ok && std::abs(r.usefulSeconds - 0.50f) < 1e-4, "0.50 s", r.usefulSeconds);
        r = measure(partial(sr, 51, -20), sr, 64, -12.0f);
        check(r.status == Status::Ok && std::abs(r.gainDb - 8.0f) <= 0.5f, "0.51 s", r.gainDb);

        // more than 24 dB needed, both directions
        r = measure(sine(sr, 997, -45.0), sr, 512, -12.0f);
        check(r.status == Status::Ok && r.limited && r.gainDb == 24.0f, "limit +24", r.gainDb);
        auto hot = sine(sr, 997, 20.0);
        r = measure(hot, sr, 512, -12.0f);
        check(r.status == Status::Ok && r.limited && r.gainDb == -24.0f && r.clipped, "limit -24", r.gainDb);
        hot = sine(sr, 997, 40.0); // above the histogram range
        r = measure(hot, sr, 512, -6.0f);
        check(r.status == Status::Ok && r.limited && r.gainDb == -24.0f, "above +24 dBFS", r.gainDb);

        // clipping flag: exactly 0 dBFS and just below
        auto clip = sine(sr, 997, -12.0);
        check(!measure(clip, sr, 512, -12.0f).clipped, "no clip flag", sr);
        clip[1000] = -1.0f;
        check(measure(clip, sr, 512, -12.0f).clipped, "clip flag at 0 dBFS", sr);
        clip[1000] = 0.999f;
        check(!measure(clip, sr, 512, -12.0f).clipped, "no clip flag below 0 dBFS", sr);

        // non-finite samples
        auto bad = sine(sr, 997, -20.0);
        const Result clean = measure(bad, sr, 512, -12.0f);
        for (size_t i = 5; i < bad.size(); i += 997) bad[i] = std::numeric_limits<float>::quiet_NaN();
        bad[100] = std::numeric_limits<float>::infinity();
        bad[200] = -std::numeric_limits<float>::infinity();
        r = measure(bad, sr, 512, -12.0f);
        check(r.status == Status::Ok && r.nonFinite && !r.clipped && std::isfinite(r.gainDb)
                  && std::abs(r.gainDb - clean.gainDb) <= 0.1f, "NaN/Inf", r.gainDb);
        std::vector<float> nans(runLength(sr), std::numeric_limits<float>::quiet_NaN());
        r = measure(nans, sr, 512, -12.0f);
        check(r.status == Status::TooQuiet && r.gainDb == 0.0f && r.nonFinite, "all NaN", sr);

        r = measure(sine(sr, 997, -20.0), sr, 512, std::numeric_limits<float>::quiet_NaN());
        check(r.status == Status::Ok && std::abs(r.gainDb - 8.0f) <= 0.5f, "NaN target -> default", r.gainDb);
    }
}

void testControl() {
    for (double sr : kRates) {
        const int len = runLength(sr);
        InputCalibrator c;
        c.prepare(sr);
        const auto loud = sine(sr, 997, -6.0), quiet = sine(sr, 997, -30.0);
        check(c.state() == State::Idle && c.progress() == 0.0f && c.result().status == Status::NotReady, "initial", sr);
        c.process(loud.data(), len);
        check(c.state() == State::Idle && c.result().status == Status::NotReady, "no start, no measurement", sr);

        c.start();
        check(c.state() == State::Measuring && c.progress() == 0.0f, "measuring before audio", sr);
        c.process(loud.data(), len / 2);
        check(std::abs(c.progress() - 0.5f) < 1e-3f, "progress half", c.progress());
        check(c.result().status == Status::NotReady && c.result().gainDb == 0.0f, "no value while measuring", sr);
        c.cancel();
        check(c.state() == State::Idle && c.progress() == 0.0f && c.result().status == Status::NotReady, "cancel", sr);
        c.process(loud.data(), len);
        check(c.state() == State::Idle, "stays idle after cancel", sr);

        // cancel then immediate start: nothing of the loud run remains
        c.start();
        c.process(loud.data(), len / 2);
        c.cancel();
        c.start();
        check(c.progress() == 0.0f, "no stale progress", c.progress());
        feed(c, quiet, 512);
        check(c.state() == State::Ready && std::abs(c.result(-12).measuredDb + 30.0f) < 0.2f
                  && std::abs(c.result().usefulSeconds - 4.0f) < 1e-4f, "cancel + restart", c.result().measuredDb);

        // start twice while measuring: the second one starts from zero
        c.start();
        c.process(loud.data(), len - 1);
        c.start();
        c.process(quiet.data(), len - 1);
        check(c.state() == State::Measuring, "second start restarts the count", sr);
        c.process(quiet.data() + len - 1, 1);
        check(c.state() == State::Ready && std::abs(c.result().measuredDb + 30.0f) < 0.2f
                  && std::abs(c.result().usefulSeconds - 4.0f) < 1e-4f, "start twice", c.result().measuredDb);
        check(c.progress() == 1.0f, "progress ready", c.progress());

        // Ready is frozen; other targets reuse it; cancel discards it
        const float m = c.result().measuredDb;
        c.process(loud.data(), len);
        check(c.result().measuredDb == m && std::abs(c.result(-6).gainDb - c.result(-18).gainDb - 12.0f) < 1e-4f,
              "ready frozen", m);
        c.prepare(sr == 96000.0 ? 48000.0 : 96000.0);
        check(c.state() == State::Ready && c.result().measuredDb == m, "prepare keeps a finished result", sr);
        c.cancel();
        check(c.state() == State::Idle && c.result().status == Status::NotReady, "cancel after ready", sr);

        // prepare with a new rate while measuring restarts; same rate continues
        InputCalibrator p;
        p.prepare(sr);
        p.start();
        p.process(loud.data(), len / 2);
        p.prepare(sr);
        p.process(loud.data(), len / 2);
        check(p.state() == State::Ready, "same rate continues", sr);
        p.start();
        p.process(loud.data(), len / 2);
        const double sr2 = sr == 96000.0 ? 48000.0 : 96000.0;
        p.prepare(sr2);
        const auto q2 = sine(sr2, 997, -30.0);
        p.process(q2.data(), runLength(sr2) - 1);
        check(p.state() == State::Measuring, "new rate restarts", sr);
        p.process(q2.data() + runLength(sr2) - 1, 1);
        check(p.state() == State::Ready && std::abs(p.result().measuredDb + 30.0f) < 0.2f
                  && std::abs(p.result().usefulSeconds - 4.0f) < 1e-4f, "restarted result", p.result().measuredDb);

        // process must not touch input or allocate
        InputCalibrator a;
        a.prepare(sr);
        auto x = noiseBursts(sr, -10, 4);
        x[50] = std::numeric_limits<float>::quiet_NaN();
        const auto copy = x;
        a.start();
        gAllocs = 0;
        gCount = true;
        feed(a, x, 512);
        a.process(x.data(), 512);
        a.process(nullptr, 512);
        a.process(x.data(), 0);
        a.cancel();
        a.process(x.data(), 512);
        a.start();
        a.process(x.data(), 512);
        gCount = false;
        check(gAllocs == 0, "0 allocations", static_cast<double>(gAllocs));
        check(std::memcmp(x.data(), copy.data(), x.size() * sizeof(float)) == 0, "input unchanged", sr);
    }
}

// Audio thread runs continuously; message thread issues start/cancel/result.
// Each run has its own level: after setting a new level the message thread
// waits until the audio thread has generated a block with it, then start()s.
void testThreads() {
    InputCalibrator c;
    c.prepare(8000.0); // 32000 samples per run: many runs per second
    std::atomic<int> level{0};
    std::atomic<std::uint64_t> seen{0}; // (level + 1) used by the last finished block
    std::atomic<bool> quit{false};
    std::thread audio([&] {
        std::vector<float> buf(1024);
        std::mt19937 rng(1);
        std::uniform_int_distribution<int> d(1, 1024);
        while (!quit.load(std::memory_order_relaxed)) {
            const int lv = level.load(std::memory_order_acquire);
            const int n = d(rng);
            const float a = static_cast<float>(lin(-40.0 + lv));
            for (int i = 0; i < n; ++i) buf[i] = (i & 1) ? -a : a;
            c.process(buf.data(), n);
            seen.store(static_cast<std::uint64_t>(lv) + 1, std::memory_order_release);
            std::this_thread::yield();
        }
    });

    std::mt19937 rng(9);
    int verified = 0, bad = 0, cancels = 0, restarts = 0;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    auto spin = [&](int us) {
        const auto t = std::chrono::steady_clock::now() + std::chrono::microseconds(us);
        while (std::chrono::steady_clock::now() < t) {
            (void)c.state();
            (void)c.progress();
            (void)c.result();
            std::this_thread::yield();
        }
    };
    int lv = 0;
    while (std::chrono::steady_clock::now() < end) {
        lv = (lv + 7 + static_cast<int>(rng() % 20)) % 37; // -40..-4 dBFS, always a change
        level.store(lv, std::memory_order_release);
        while (seen.load(std::memory_order_acquire) != static_cast<std::uint64_t>(lv) + 1) std::this_thread::yield();
        c.start();
        const unsigned action = rng() % 5;
        if (action == 0) { // abort mid-way
            spin(static_cast<int>(rng() % 2000));
            c.cancel();
            ++cancels;
            if (c.state() != State::Idle || c.result().status != Status::NotReady) ++bad;
            if (rng() & 1) continue;
            c.start();
        } else if (action == 1) { // restart while (probably) measuring
            spin(static_cast<int>(rng() % 2000));
            c.start();
            ++restarts;
        }
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (c.state() != State::Ready && std::chrono::steady_clock::now() < limit) {
            (void)c.progress();
            (void)c.result();
            std::this_thread::yield();
        }
        const Result r = c.result(-12.0f);
        ++verified;
        if (r.status != Status::Ok || std::abs(r.measuredDb - static_cast<float>(-40 + lv)) > 0.11f
            || std::abs(r.usefulSeconds - 4.0f) > 1e-4f) ++bad;
    }
    quit = true;
    audio.join();
    std::printf("threads: %d results checked, %d cancels, %d restarts, %d bad\n", verified, cancels, restarts, bad);
    check(bad == 0, "results never mix runs", bad);
    check(verified > 50 && cancels > 5 && restarts > 5, "stress exercised", verified);
}

// ---- optional real DI ------------------------------------------------------
bool readWav(const char* path, std::vector<float>& mono, double& sr, int& channels, int& bits) {
    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) return false;
    std::vector<unsigned char> d;
    unsigned char tmp[65536];
    for (size_t n; (n = std::fread(tmp, 1, sizeof tmp, f)) > 0;) d.insert(d.end(), tmp, tmp + n);
    std::fclose(f);
    auto u16 = [&](size_t p) { return static_cast<std::uint32_t>(d[p] | (d[p + 1] << 8)); };
    auto u32 = [&](size_t p) { return u16(p) | (u16(p + 2) << 16); };
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) return false;
    std::uint32_t fmt = 0;
    channels = bits = 0;
    for (size_t p = 12; p + 8 <= d.size();) {
        const size_t size = u32(p + 4), body = p + 8;
        if (std::memcmp(d.data() + p, "fmt ", 4) == 0 && size >= 16 && body + size <= d.size()) {
            fmt = u16(body);
            channels = static_cast<int>(u16(body + 2));
            sr = u32(body + 4);
            bits = static_cast<int>(u16(body + 14));
            if (fmt == 0xfffe && size >= 26) fmt = u16(body + 24);
        } else if (std::memcmp(d.data() + p, "data", 4) == 0 && channels > 0) {
            const bool ok = (fmt == 1 && (bits == 16 || bits == 24)) || (fmt == 3 && bits == 32);
            if (!ok) return false;
            const size_t bytes = static_cast<size_t>(bits / 8), frame = bytes * static_cast<size_t>(channels);
            const size_t frames = std::min(size, d.size() - body) / frame;
            mono.assign(frames, 0.0f);
            for (size_t i = 0; i < frames; ++i) {
                float sum = 0.0f;
                for (int ch = 0; ch < channels; ++ch) {
                    const size_t q = body + i * frame + static_cast<size_t>(ch) * bytes;
                    float v;
                    if (bits == 16) v = static_cast<float>(static_cast<std::int16_t>(u16(q))) / 32768.0f;
                    else if (bits == 24)
                        v = static_cast<float>(static_cast<std::int32_t>((u16(q) | (static_cast<std::uint32_t>(d[q + 2]) << 16)) << 8) >> 8) / 8388608.0f;
                    else std::memcpy(&v, d.data() + q, 4);
                    sum += v;
                }
                mono[i] = sum / static_cast<float>(channels);
            }
            return true;
        }
        p = body + size + (size & 1);
    }
    return false;
}

// Measures 4 s from the first window above -50 dBFS (as if the player pressed LEARN and started).
void testDi(const char* path) {
    std::vector<float> x;
    double sr = 0;
    int ch = 0, bits = 0;
    const bool ok = readWav(path, x, sr, ch, bits);
    check(ok, "read DI wav");
    if (!ok) return;
    const size_t w = static_cast<size_t>(windowOf(sr));
    size_t first = 0;
    while (first + w <= x.size()) {
        float p = 0.0f;
        for (size_t i = first; i < first + w; ++i) p = std::max(p, std::abs(x[i]));
        if (p > lin(-50.0)) break;
        first += w;
    }
    std::vector<float> seg(x.begin() + static_cast<long>(std::min(first, x.size())), x.end());
    seg.resize(static_cast<size_t>(runLength(sr)), 0.0f);
    for (float t : kTargets) {
        const Result r = measure(seg, sr, 512, t);
        const double after = refPercentileDb(seg, sr, r.gainDb);
        std::printf("DI %.0f Hz %d ch %d bit, start %.2f s, target %.0f: status %d measured %.2f gain %.2f limited %d "
                    "useful %.2f s clipped %d, percentile after gain %.3f\n",
                    sr, ch, bits, static_cast<double>(first) / sr, t, static_cast<int>(r.status), r.measuredDb, r.gainDb,
                    r.limited, r.usefulSeconds, r.clipped, after);
        if (r.status == Status::Ok && !r.limited) check(std::abs(after - t) <= 0.5, "DI target", after - t);
    }
}
} // namespace

int main(int argc, char** argv) {
    testSignals();
    testRejectAndLimits();
    testControl();
    testThreads();
    if (argc > 1) testDi(argv[1]);
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
