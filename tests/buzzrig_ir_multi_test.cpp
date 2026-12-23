#include "buzzrig/dsp/IrMulti.h"
#include <array>
#include <chrono>
#include <complex>
#include <cstdio>
#include <limits>
#include <random>
#include <string_view>

namespace {
using Multi = buzzrig::IrMulti;
using Reason = Multi::Reason;
using Wave = std::vector<float>;
using Slots = std::vector<Multi::Slot>;
constexpr double tau = 2 * std::numbers::pi;
int checks = 0, failures = 0;

void check(bool ok, const char* name) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}

struct IR {
    Wave left, right;
    const float* ptr[2]{};
    Multi::Slot slot() {
        ptr[0] = left.data();
        ptr[1] = right.data();
        return {ptr, right.empty() ? 1 : 2, static_cast<int>(left.size())};
    }
};

IR impulse(int lag, float scale = 1) {
    IR x;
    x.left.resize(lag + 1);
    x.left.back() = scale;
    return x;
}

void pair(const Slots& slots, int ref, double rate) {
    const auto old = buzzrig::IrAlign::align(slots, ref, rate);
    const auto now = Multi::analyse(slots, ref, rate);
    for (size_t i = 0; i < 2; ++i) {
        const auto& a = old[i];
        const auto& b = now[i];
        check(a.apply == b.proposed() && a.invert == b.invert && a.correlation == b.correlation
              && a.peakRatio == b.peakRatio
              && std::abs(buzzrig::IrAlign::delayMs(a, rate) - b.delayMs) <= 0.005000001, "A/B");
    }
}

void copies(int rate) {
    const int step = std::lround(rate * 0.001);
    std::array<IR, 6> ir;
    Slots slots;
    for (int i = 0; i < 6; ++i) {
        ir[i] = impulse(i * step, i % 2 ? -1 : 1);
        slots.push_back(ir[i].slot());
    }
    double error = 0;
    for (int n = 2; n <= 6; ++n) {
        for (int ref = 0; ref < n; ++ref) {
            const auto result = Multi::analyse(Slots(slots.begin(), slots.begin() + n), ref, rate);
            for (int i = 0; i < n; ++i) {
                const auto& s = result[i];
                error = std::max(error, std::abs(s.delayMs - (n - 1 - i) * step * 1000.0 / rate));
                check(s.proposed() && s.invert == ((i + ref) % 2 != 0) && s.confidence() > 0.999
                      && s.delayMs >= 0 && s.delayMs <= 10 && std::abs(s.gainDb) < 0.01
                      && std::abs(s.delayMs * 100 - std::round(s.delayMs * 100)) < 1e-8, "copies");
            }
        }
    }
    check(error <= 0.005000001, "delay error");
    // Exact frequency response of delayed unit impulses, including the two
    // taps of DualCabIR's steady-state linear interpolation.
    const auto result = Multi::analyse(slots, 2, rate);
    double before = 0, after = 0;
    int f0 = 0, f1 = 0;
    for (int hz = 80; hz <= 8000; ++hz) {
        const double w = -tau * hz / rate;
        std::complex<double> a{}, b{};
        for (int i = 0; i < 6; ++i) {
            const auto x = std::polar(1.0, w * (ir[i].left.size() - 1)) * double(ir[i].left.back());
            const double d = result[i].delayMs * rate / 1000;
            const double frac = d - std::floor(d);
            a += x;
            b += x * (result[i].invert ? -1.0 : 1.0) * std::polar(1.0, w * std::floor(d))
                 * (1.0 - frac + frac * std::polar(1.0, w));
        }
        const auto db = [](auto x) { return 20 * std::log10(std::max(1e-12, std::abs(x) / 6)); };
        if (db(a) < before) { before = db(a); f0 = hz; }
        if (db(b) < after) { after = db(b); f1 = hz; }
    }
    check(before <= -12 && after >= -2, "mono");
    std::printf("%d error %.7f ms mono %.4f @%d -> %.4f @%d dB\n", rate, error, before, f0, after, f1);
}

void cases(int rate) {
    auto a = impulse(0), b = impulse(rate / 100, -0.5f);
    b.right = b.left;
    for (int ref : {0, 1}) {
        pair({a.slot(), b.slot()}, ref, rate);
        auto r = Multi::analyse({a.slot(), b.slot()}, ref, rate);
        check(r[0].delayMs == 10 && r[1].delayMs == 0 && r[1-ref].invert
              && std::abs(r[1-ref].gainDb - (ref ? -6.0206 : 6.0206)) < 0.01, "10 ms, mono/stereo gain");
    }
    auto mid = impulse(rate / 125), late = impulse(rate / 62), near = impulse(rate / 80);
    auto group = Multi::analyse({a.slot(), mid.slot(), late.slot(), near.slot()}, 1, rate);
    check(group[0].reason == Reason::exceedsSpan && group[1].proposed() && group[2].delayMs == 0
          && group[2].proposed() && group[3].proposed() && group[1].delayMs <= 10, "widest group");

    // A delayed reflection in the right channel adds energy but leaves
    // both channel peaks unchanged. The two filtered pulses barely overlap.
    auto stereo = impulse(rate / 20, 0.6f);
    stereo.left.front() = 1;
    stereo.right = stereo.left;
    stereo.left.back() = 0;
    const auto levels = Multi::analyse({a.slot(), stereo.slot()}, 0, rate);
    const double levelError = std::abs(levels[1].gainDb + 10 * std::log10(1.18));
    check(levels[1].proposed() && levelError < 0.01, "equal peaks, different stereo energy");
    std::printf("%d equal peaks gain %.6f dB, error %.8f dB\n", rate, levels[1].gainDb, levelError);

    // Keep the earlier cluster when it has more members. The latest
    // rejected IR must not shift any of the retained recommendations.
    auto early = impulse(rate / 250);
    group = Multi::analyse({a.slot(), mid.slot(), late.slot(), early.slot()}, 1, rate);
    check(group[2].reason == Reason::exceedsSpan && group[0].delayMs == std::round(100000.0 * (rate / 125) / rate) / 100
          && group[1].proposed() && group[1].delayMs == 0 && group[3].proposed()
          && group[3].delayMs == std::round(100000.0 * (rate / 125 - rate / 250) / rate) / 100, "rebase group");

    IR noise, similar, different, silent;
    std::mt19937 rng(123);
    for (int i = 0; i < 4096; ++i) {
        noise.left.push_back(float(double(rng()) / rng.max()) - 0.5f);
        different.left.push_back(float(std::sin(tau * 450 * i / rate) * std::exp(-i / 1000.0)));
    }
    silent.left.resize(128);
    similar = impulse(37, -0.5f);
    similar.left.resize(4096);
    similar.left[48] = 0.08f;
    for (size_t j = 0; j < noise.left.size(); ++j)
        similar.left[j] += noise.left[j] * 0.001f;
    auto r = Multi::analyse({a.slot(), similar.slot(), noise.slot(), different.slot(), {}, silent.slot()}, 0, rate);
    check(r[0].proposed() && r[1].proposed() && r[1].invert && std::abs(r[0].delayMs * rate / 1000 - 37) <= 0.5
          && r[2].reason == Reason::weakCorrelation && r[3].reason == Reason::weakCorrelation
          && r[4].reason == Reason::empty && r[5].reason == Reason::silent, "mixed slots");
    auto twin = impulse(80);
    twin.left[0] = 1;
    auto bad = impulse(2, std::numeric_limits<float>::quiet_NaN());
    const float* nullChannel = nullptr;
    r = Multi::analyse({a.slot(), twin.slot(), bad.slot(), {&nullChannel, 1, 1}, near.slot()}, 0, rate);
    check(r[0].reason == Reason::noMatch && r[1].reason == Reason::ambiguousPeak
          && r[2].reason == Reason::invalidData && r[3].reason == Reason::invalidData, "reject");
    for (const auto& s : r)
        check(!s.proposed() && s.delayMs == 0 && !s.invert && s.gainDb == 0 && std::isfinite(s.confidence()), "neutral");
    for (auto* x : {&twin, &noise, &different, &silent, &similar, &near})
        pair({a.slot(), x->slot()}, 0, rate);
    check(Multi::analyse({{}, a.slot()}, 0, rate)[1].reason == Reason::invalidReference
          && Multi::analyse({a.slot(), b.slot()}, -1, rate)[0].reason == Reason::invalidReference, "reference");
    check(Multi::analyse({a.slot()}, 0, rate).empty() && Multi::analyse(Slots(7), 0, rate).empty()
          && Multi::analyse(Slots(2), 0, std::numeric_limits<double>::infinity()).empty(), "arguments");

    // Common marker to disambiguate periodic tones. The two tone bursts
    // have equal amplitude, but the second lies outside the cabinet band.
    IR base = impulse(0), extra = impulse(0);
    for (int i = 0; i < rate / 10; ++i) {
        const double t = tau * i / rate;
        base.left.push_back(float(0.02 * std::sin(1000 * t)));
        extra.left.push_back(float(0.02 * (std::sin(1000 * t) + std::sin(18000 * t))));
    }
    r = Multi::analyse({base.slot(), extra.slot()}, 0, rate);
    check(r[1].proposed() && std::abs(r[1].gainDb) <= 0.1, "band weighting");
    std::printf("%d out-of-band gain %.6f dB\n", rate, r[1].gainDb);
}

void bench(int rate) {
    std::array<IR, 6> ir;
    Slots slots;
    for (int i = 0; i < 6; ++i) {
        auto& x = ir[i];
        x = impulse(i * 50);
        x.left.resize(rate / 2);
        x.right = x.left;
        for (int j = i * 50 + 1; j < rate / 2; ++j) {
            const double t = double(j - i * 50) / rate;
            x.left[j] = float(0.01 * std::exp(-20 * t) * std::sin(tau * 670 * t));
            x.right[j] = float(0.01 * std::exp(-20 * t) * std::sin(tau * 830 * t));
        }
        slots.push_back(x.slot());
    }
    std::array<double, 11> times;
    for (auto& ms : times) {
        const auto start = std::chrono::steady_clock::now();
        auto result = Multi::analyse(slots, 0, rate);
        ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        check(result.back().proposed(), "bench");
    }
    std::sort(times.begin(), times.end());
    std::printf("%d median %.3f max %.3f ms\n", rate, times[5], times.back());
}
} // namespace

int main(int argc, char** argv) {
    for (int rate : {44100, 48000, 96000}) {
        if (argc == 2 && std::string_view(argv[1]) == "--bench")
            bench(rate);
        else {
            copies(rate);
            cases(rate);
        }
    }
    std::printf("%d/%d passed\n", checks - failures, checks);
    return failures != 0;
}
