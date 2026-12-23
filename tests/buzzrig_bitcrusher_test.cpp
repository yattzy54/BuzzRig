// 26-crush: checks of the Bitcrusher core, measured on its output, and the comparison with RadioLoFi.
//   buzzrig_bitcrusher_test                       checks, exit code 1 on failure
//   buzzrig_bitcrusher_test --di FILE.wav [DIR]   the same, then a report on a recording: decay, closest Radio setting;
//                                                 with DIR also writes level-matched WAVs for listening
//   buzzrig_bitcrusher_test --bench               CPU load
#include "buzzrig/dsp/Bitcrusher.h"
#include "buzzrig/dsp/RadioLoFi.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <new>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <vector>

using buzzrig::Bitcrusher;
using buzzrig::RadioLoFi;
using P = Bitcrusher::Params;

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

// Acceptance limits, fixed before the first run.
constexpr double kStepTol = 1.0e-6;          // level spacing against 1 / M (float output)
constexpr double kHoldMeanTol = 0.001;       // relative mean hold length, non-integer ratio
constexpr double kDcLimit = 1.0e-3;          // mean of the output on a sine
constexpr double kClickMargin = 1.25;        // times the largest stationary adjacent-sample jump over the knob range
constexpr double kGroupDelayTol = 1.0;       // samples, against (N - 1) / 2
constexpr double kInharmonicMin = -20.0;     // dB of total power, crusher at 8 kHz
constexpr double kInharmonicOverRadio = 20.0; // dB above the worst Radio setting of the grid

const double kSampleRates[] = {44100.0, 48000.0, 96000.0};
constexpr double kPi = std::numbers::pi;

int failures = 0, checks = 0;
void check(bool ok, const char* what, double v = 0.0) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s (%.8g)\n", what, v); }
}

using Buf = std::vector<float>;
double db(double g) { return 20.0 * std::log10(g + 1e-30); }

Buf sine(int n, double sr, double f, double amp) {
    Buf v(n);
    for (int i = 0; i < n; ++i) v[i] = static_cast<float>(amp * std::sin(2 * kPi * f * i / sr + 0.3));
    return v;
}
Buf noise(int n, unsigned seed, float amp = 0.7f) {
    std::mt19937 r(seed);
    std::uniform_real_distribution<float> d(-amp, amp);
    Buf v(n);
    for (auto& x : v) x = d(r);
    return v;
}
P make(float bits, float rate, float mix = 100.0f) { return {true, bits, rate, mix}; }

using Automation = std::function<P(int)>; // parameters at an absolute sample

// block == 0: random lengths. Blocks are split at `events`, so parameters change at the same sample in every run.
void run(Bitcrusher& c, const Automation& a, Buf& l, Buf* r, int block, const std::vector<int>& events = {}) {
    std::mt19937 rng(77);
    const int total = static_cast<int>(l.size());
    for (int pos = 0; pos < total;) {
        int n = block > 0 ? block : 1 + static_cast<int>(rng() % 700);
        n = std::min(n, total - pos);
        for (int e : events)
            if (e > pos) n = std::min(n, e - pos);
        c.process(l.data() + pos, r != nullptr ? r->data() + pos : nullptr, n, a(pos));
        pos += n;
    }
}
Buf render(double sr, const P& p, Buf in) {
    Bitcrusher c;
    c.prepare(sr);
    run(c, [&](int) { return p; }, in, nullptr, 512);
    return in;
}

double maxJump(const Buf& v, int from = 1) {
    double m = 0;
    for (int i = std::max(1, from); i < static_cast<int>(v.size()); ++i)
        m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 1]));
    return m;
}
double rms(const Buf& v) {
    double e = 0;
    for (float x : v) e += static_cast<double>(x) * x;
    return v.empty() ? 0.0 : std::sqrt(e / static_cast<double>(v.size()));
}

// ---------------------------------------------------------------------------------------------- levels and hold
void testLevels() {
    for (double sr : kSampleRates)
        for (int bits = 2; bits <= 16; ++bits) {
            Buf in(400000);
            for (std::size_t i = 0; i < in.size(); ++i)
                in[i] = static_cast<float>(-1.2 + 2.4 * static_cast<double>(i) / static_cast<double>(in.size() - 1));
            const Buf out = render(sr, make(static_cast<float>(bits), 48000.0f), in);
            const std::set<float> levels(out.begin(), out.end());
            const int expected = (1 << bits) - 1;
            check(static_cast<int>(levels.size()) == expected, "number of levels", static_cast<double>(levels.size()));
            const double step = 1.0 / Bitcrusher::stepsPerSide(bits);
            double worst = 0, previous = -2;
            for (float v : levels) {
                if (previous > -1.5) worst = std::max(worst, std::abs((v - previous) - step));
                previous = v;
            }
            check(worst <= kStepTol, "level spacing", worst);
            check(levels.count(0.0f) == 1 && *levels.begin() == -1.0f && *levels.rbegin() == 1.0f, "range and zero", bits);
        }
}

std::vector<int> changes(const Buf& v) {
    std::vector<int> at;
    for (int i = 1; i < static_cast<int>(v.size()); ++i)
        if (v[i] != v[i - 1]) at.push_back(i);
    return at;
}

void testHold() {
    for (double sr : kSampleRates) {
        for (int n : {2, 6, 12, 80}) {
            const float rate = static_cast<float>(sr / n);
            if (rate < Bitcrusher::kMinRateHz || rate > Bitcrusher::kMaxRateHz || static_cast<double>(rate) != sr / n) continue;
            for (const Buf& in : {noise(96000, 3), sine(96000, sr, 997.0, 0.7)}) {
                const auto at = changes(render(sr, make(16.0f, rate), in));
                std::map<int, int> runs;
                bool onGrid = !at.empty();
                for (std::size_t i = 0; i < at.size(); ++i) {
                    onGrid = onGrid && at[i] % n == 0;
                    if (i > 0) ++runs[at[i] - at[i - 1]];
                }
                int mode = 0, best = 0;
                for (auto [len, count] : runs)
                    if (count > best) { best = count; mode = len; }
                check(onGrid, "changes only on the hold grid", n);
                check(mode == n, "hold length", mode);
            }
        }
        // Non-integer ratios: neighbouring integers only, right on average.
        for (double rate : {7000.0, 11000.0, 17000.0}) {
            const double n = sr / rate;
            // A saw that moves by more than a 16-bit step each sample: two captures can never read the same value.
            Buf saw(static_cast<std::size_t>(sr) * 2);
            for (std::size_t i = 0; i < saw.size(); ++i) saw[i] = static_cast<float>(-0.9 + 1.0e-4 * static_cast<double>(i % 18000));
            const auto at = changes(render(sr, make(16.0f, static_cast<float>(rate)), saw));
            bool near = true;
            for (std::size_t i = 1; i < at.size(); ++i) {
                const int len = at[i] - at[i - 1];
                near = near && len >= static_cast<int>(n) && len <= static_cast<int>(n) + 1;
            }
            const double mean = static_cast<double>(at.back() - at.front()) / static_cast<double>(at.size() - 1);
            check(near, "non-integer hold lengths", rate);
            check(std::abs(mean / n - 1.0) <= kHoldMeanTol, "mean hold length", mean / n - 1.0);
        }
        // Rate at or above the host rate: only the quantiser is left.
        if (sr <= 48000.0) {
            const Buf in = noise(48000, 5);
            const Buf out = render(sr, make(16.0f, 48000.0f), in);
            double worst = 0;
            for (std::size_t i = 0; i < in.size(); ++i) worst = std::max(worst, std::abs(static_cast<double>(out[i]) - in[i]));
            check(worst <= 0.5 / Bitcrusher::stepsPerSide(16) + 1e-7, "full rate, 16 bits: error below half a step", worst);
        }
    }
}

// ---------------------------------------------------------------------------------------------- decay, DC, extremes
void testDecay() {
    for (double sr : kSampleRates)
        for (float bits : {2.0f, 6.0f, 8.0f, 12.0f, 16.0f})
            for (float rate : {500.0f, 12000.0f, 48000.0f}) {
                const int n = static_cast<int>(sr) * 3, stop = static_cast<int>(sr) * 2;
                Buf in = sine(n, sr, 110.0, 0.9);
                for (int i = 0; i < n; ++i)
                    in[i] = i < stop ? static_cast<float>(in[i] * std::exp(-6.0 * i / sr)) : 0.0f; // -104 dB at 2 s
                const Buf out = render(sr, make(bits, rate), in);
                const double half = 0.5 / Bitcrusher::stepsPerSide(bits);
                const int hold = static_cast<int>(std::ceil(std::max(1.0, sr / rate))) + 1;
                // After the last input sample at or above half a step, one hold period at most.
                int last = 0;
                for (int i = 0; i < n; ++i)
                    if (std::abs(in[i]) >= half) last = i;
                bool silent = true;
                for (int i = last + hold; i < n; ++i) silent = silent && out[i] == 0.0f;
                check(silent, "exact zeros after the signal fell below half a step", bits);
                bool endZero = true;
                for (int i = stop + hold; i < n; ++i) endZero = endZero && out[i] == 0.0f;
                check(endZero, "silence in, silence out", bits);
            }
    for (double sr : kSampleRates)
        for (float bits : {2.0f, 8.0f, 16.0f}) {
            const Buf out = render(sr, make(bits, 48000.0f), sine(static_cast<int>(sr), sr, 100.0, 0.9));
            const double mean = std::accumulate(out.begin(), out.end(), 0.0) / static_cast<double>(out.size());
            check(std::abs(mean) <= kDcLimit, "DC on a sine", mean);
        }
}

void testExtremes() {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    for (double sr : {8000.0, 44100.0, 48000.0, 96000.0, 192000.0})
        for (float bits : {-100.0f, 2.0f, 16.0f, 100.0f, nan, inf})
            for (float rate : {-1.0f, 500.0f, 48000.0f, 1e9f, nan, inf})
                for (float mix : {0.0f, 100.0f, 1e9f, nan}) {
                    Buf in = noise(512, 6, 4.0f);
                    in[10] = nan; in[11] = inf; in[12] = -inf; in[13] = std::numeric_limits<float>::max();
                    const Buf out = render(sr, make(bits, rate, mix), in);
                    bool finite = true, bounded = true;
                    for (std::size_t i = 20; i < out.size(); ++i) {
                        finite = finite && std::isfinite(out[i]);
                        const bool wetOnly = !(mix < 100.0f); // NaN falls back to 100
                        if (wetOnly) bounded = bounded && std::abs(out[i]) <= 1.0f;
                    }
                    check(finite, "finite after NaN / Inf input", bits);
                    check(bounded, "wet within +-1", rate);
                }
}

// ---------------------------------------------------------------------------------------------- host behaviour
void testTransparency() {
    for (double sr : kSampleRates) {
        const Buf in = noise(20000, 8, 1.5f), inR = noise(20000, 9, 1.5f);
        for (const P& p : {P{false, 4.0f, 1000.0f, 100.0f}, P{true, 4.0f, 1000.0f, 0.0f}}) {
            Bitcrusher c;
            c.prepare(sr);
            Buf l = in, r = inR;
            run(c, [&](int) { return p; }, l, &r, 0);
            check(l == in && r == inR, "off / Mix 0 leaves the buffer as it was", p.mix);
        }
        // Switched off while playing: exact input after the fade, Mix turned to 0: exact input after the glide.
        for (const P& target : {P{false, 4.0f, 1000.0f, 100.0f}, P{true, 4.0f, 1000.0f, 0.0f}}) {
            Bitcrusher c;
            c.prepare(sr);
            Buf l = noise(static_cast<int>(sr), 10);
            const Buf source = l;
            const int at = 4000;
            run(c, [&](int pos) { return pos < at ? make(4.0f, 1000.0f) : target; }, l, nullptr, 64, {at});
            bool same = true;
            for (int i = at + static_cast<int>(0.4 * sr); i < static_cast<int>(sr); ++i) same = same && l[i] == source[i];
            check(same, "bit-exact after switching off / Mix 0", target.mix);
        }
    }
}

void testBlocksAndReset() {
    for (double sr : kSampleRates) {
        const std::vector<int> events{3001, 9002, 15003, 21004, 27005};
        const Automation a = [](int pos) {
            if (pos < 3001) return P{false, 8.0f, 12000.0f, 100.0f};
            if (pos < 9002) return make(8.0f, 12000.0f);
            if (pos < 15003) return make(3.0f, 700.0f, 60.0f);
            if (pos < 21004) return make(14.0f, 48000.0f);
            if (pos < 27005) return P{false, 5.0f, 5000.0f, 100.0f};
            return make(5.0f, 5000.0f);
        };
        const Buf inL = noise(36000, 11), inR = noise(36000, 12);
        std::vector<Buf> ls, rs;
        for (int block : {1, 64, 512, 4096, 0}) {
            Bitcrusher c;
            c.prepare(sr);
            Buf l = inL, r = inR;
            run(c, a, l, &r, block, events);
            ls.push_back(l);
            rs.push_back(r);
        }
        for (std::size_t i = 1; i < ls.size(); ++i) check(ls[i] == ls[0] && rs[i] == rs[0], "independent of block size", i);

        Bitcrusher m, s;
        m.prepare(sr);
        s.prepare(sr);
        Buf mono = inL, left = inL, right = inL;
        run(m, a, mono, nullptr, 512, events);
        run(s, a, left, &right, 512, events);
        check(mono == ls[0] && left == right && left == mono, "mono equals the left channel, no channel crosstalk");

        // reset(): nothing of the old sound, same output as a new instance.
        Bitcrusher c;
        c.prepare(sr);
        Buf loud = noise(5000, 13);
        run(c, [](int) { return make(16.0f, 500.0f); }, loud, nullptr, 512);
        c.reset();
        Buf zero(4096, 0.0f);
        run(c, [](int) { return make(16.0f, 500.0f); }, zero, nullptr, 512);
        check(rms(zero) == 0.0, "no old sound after reset", rms(zero));
        c.reset();
        Buf again = inL;
        run(c, a, again, nullptr, 512, events);
        check(again == ls[0], "reset equals a new instance");

        // Switched off and on again: the held sample of the old note must not come back.
        Bitcrusher d;
        d.prepare(sr);
        Buf x(static_cast<std::size_t>(sr), 0.0f);
        for (int i = 0; i < 4000; ++i) x[i] = 0.8f;
        run(d, [](int pos) { return pos >= 4000 && pos < 8000 ? P{false, 16.0f, 500.0f, 100.0f} : make(16.0f, 500.0f); }, x,
            nullptr, 64, {4000, 8000});
        bool silent = true;
        for (std::size_t i = 8000; i < x.size(); ++i) silent = silent && x[i] == 0.0f;
        check(silent, "no old sample after off / on");

        // Mono block in between stereo blocks: the right channel starts from the current sound, not an old one.
        Bitcrusher e;
        e.prepare(sr);
        Buf l1(2000, 0.5f), r1(2000, -0.9f), l2(2000, 0.0f), l3(200, 0.0f), r3(200, 0.0f);
        e.process(l1.data(), r1.data(), 2000, make(16.0f, 500.0f));
        e.process(l2.data(), nullptr, 2000, make(16.0f, 500.0f));
        e.process(l3.data(), r3.data(), 200, make(16.0f, 500.0f));
        check(rms(r3) == 0.0, "no stale right channel after mono", rms(r3));
    }
}

void testClicks() {
    struct Move { const char* name; P a, b; };
    const Move moves[] = {
        {"on / off, 8 bits", {false, 8, 12000, 100}, make(8, 12000)},
        {"on / off, 2 bits", {false, 2, 500, 100}, make(2, 500)},
        {"bits 16 <-> 2", make(16, 48000), make(2, 48000)},
        {"bits 12 <-> 4 at 6 kHz", make(12, 6000), make(4, 6000)},
        {"rate 500 <-> 48000", make(16, 500), make(16, 48000)},
        {"rate 2000 <-> 20000, 6 bits", make(6, 2000), make(6, 20000)},
        {"mix 0 <-> 100", make(4, 3000, 0), make(4, 3000, 100)},
    };
    std::map<std::string, double> worst;
    for (double sr : kSampleRates)
        for (double f : {82.0, 197.0, 1013.0})
            for (const Move& m : moves) {
                const int n = static_cast<int>(sr), seg = n / 8;
                const Buf in = sine(n, sr, f, 0.9);
                double still = maxJump(in);
                for (int k = 0; k <= 16; ++k) { // stationary settings along the way
                    const double t = k / 16.0;
                    P p = m.b;
                    p.bits = static_cast<float>(m.a.bits + t * (m.b.bits - m.a.bits));
                    p.rateHz = static_cast<float>(m.a.rateHz * std::pow(m.b.rateHz / m.a.rateHz, t));
                    p.mix = static_cast<float>(m.a.mix + t * (m.b.mix - m.a.mix));
                    still = std::max(still, maxJump(render(sr, p, in)));
                }
                Bitcrusher c;
                c.prepare(sr);
                Buf out = in;
                std::vector<int> events;
                for (int i = 1; i < 8; ++i) events.push_back(i * seg + 137 * i);
                run(c, [&](int pos) {
                    int k = 0;
                    for (int e : events) k += pos >= e;
                    return k % 2 == 0 ? m.a : m.b;
                }, out, nullptr, 512, events);
                const double ratio = maxJump(out) / still;
                worst[m.name] = std::max(worst[m.name], ratio);
                check(ratio <= kClickMargin, m.name, ratio);
            }
    for (auto& [name, ratio] : worst) std::printf("  jump / stationary  %-30s %.3f\n", name.c_str(), ratio);
}

void testLatency() {
    for (double sr : kSampleRates) {
        Bitcrusher c;
        c.prepare(sr);
        check(c.latencySamples() == 0, "reported latency");
        if (sr <= 48000.0)
            for (int at : {0, 1, 511, 512, 1000}) {
                Buf in(2048, 0.0f);
                in[at] = 0.9f;
                const Buf out = render(sr, make(16.0f, 48000.0f), in);
                int where = -1, count = 0;
                for (int i = 0; i < 2048; ++i)
                    if (out[i] != 0.0f) { where = i; ++count; }
                check(count == 1 && where == at, "impulse at full rate stays in place", where - at);
            }
        for (int n : {2, 6, 24, 80}) { // mean delay of the hold over all impulse positions
            const float rate = static_cast<float>(sr / n);
            if (rate > Bitcrusher::kMaxRateHz || static_cast<double>(rate) != sr / n) continue;
            double moment = 0, area = 0;
            for (int at = 960; at < 960 + n; ++at) {
                Buf in(4096, 0.0f);
                in[at] = 0.9f;
                const Buf out = render(sr, make(16.0f, rate), in);
                for (int i = 0; i < 4096; ++i) { moment += (i - at) * static_cast<double>(out[i]); area += out[i]; }
            }
            const double delay = area > 0 ? moment / area : -1e9;
            check(std::abs(delay - 0.5 * (n - 1)) <= kGroupDelayTol, "group delay of the hold", delay);
        }
    }
}

void testAllocations() {
    Bitcrusher c;
    c.prepare(96000.0);
    Buf l = noise(4096, 14), r = noise(4096, 15);
    gAllocs = 0;
    gCount = true;
    c.process(l.data(), r.data(), 4096, make(5.0f, 3000.0f));
    c.process(l.data(), r.data(), 4096, make(12.0f, 30000.0f, 40.0f));
    c.process(l.data(), nullptr, 4096, P{false, 8.0f, 8000.0f, 100.0f});
    c.reset();
    gCount = false;
    check(gAllocs == 0, "no allocation in process / reset", static_cast<double>(gAllocs.load()));
}

// ---------------------------------------------------------------------------------------------- against Radio
struct RadioSetting {
    RadioLoFi::Parameters p;
    std::string name;
};
std::vector<RadioSetting> radioGrid() {
    std::vector<RadioSetting> grid;
    for (int mode = 0; mode < 3; ++mode)
        for (float drive : {0.0f, 25.0f, 50.0f, 75.0f, 100.0f})
            for (float low : {80.0f, 200.0f, 420.0f})
                for (float high : {2000.0f, 4000.0f, 8000.0f}) {
                    RadioLoFi::Parameters p;
                    p.mode = static_cast<RadioLoFi::Mode>(mode);
                    p.drivePercent = drive;
                    p.lowCutHz = low;
                    p.highCutHz = high;
                    p.mono = false;
                    grid.push_back({p, std::string(RadioLoFi::kModeKeys[mode]) + " drive " + std::to_string(static_cast<int>(drive))
                                           + " lowcut " + std::to_string(static_cast<int>(low)) + " highcut "
                                           + std::to_string(static_cast<int>(high))});
                }
    return grid;
}
Buf renderRadio(double sr, const RadioLoFi::Parameters& p, Buf in) {
    RadioLoFi radio;
    radio.prepare(sr);
    radio.setParameters(p);
    radio.reset();
    for (std::size_t pos = 0; pos < in.size(); pos += 512)
        radio.process(in.data() + pos, nullptr, static_cast<int>(std::min<std::size_t>(512, in.size() - pos)));
    return in;
}

// Power outside the harmonics of f, relative to the total, on exactly one second (integer f: no leakage).
double inharmonicDb(const Buf& out, int sr, int f) {
    const int skip = static_cast<int>(out.size()) - sr;
    double total = 0, mean = 0;
    for (int i = 0; i < sr; ++i) mean += out[skip + i];
    mean /= sr;
    for (int i = 0; i < sr; ++i) { const double v = out[skip + i] - mean; total += v * v / sr; }
    double harmonic = 0;
    for (int h = f; h < sr / 2; h += f) {
        double re = 0, im = 0;
        for (int i = 0; i < sr; ++i) {
            const double a = 2 * kPi * static_cast<double>((static_cast<long long>(h) * i) % sr) / sr;
            const double v = out[skip + i] - mean;
            re += v * std::cos(a);
            im -= v * std::sin(a);
        }
        harmonic += 2.0 * (re * re + im * im) / (static_cast<double>(sr) * sr);
    }
    return 10.0 * std::log10(std::max(total - harmonic, 1e-20) / std::max(total, 1e-20));
}

void testAgainstRadio() {
    const int sr = 48000, f = 1103;
    const Buf in = sine(2 * sr, sr, f, 0.25);
    const double crush = inharmonicDb(render(sr, make(16.0f, 8000.0f), in), sr, f);
    double radio = -300;
    std::string which;
    for (const auto& s : radioGrid()) {
        const double v = inharmonicDb(renderRadio(sr, s.p, in), sr, f);
        if (v > radio) { radio = v; which = s.name; }
    }
    std::printf("  inharmonic power, 1103 Hz at -12 dBFS: crusher 8 kHz %.1f dB; Radio worst %.1f dB (%s)\n", crush, radio,
                which.c_str());
    check(crush >= kInharmonicMin, "the hold makes inharmonic images", crush);
    check(crush - radio >= kInharmonicOverRadio, "Radio does not make them", crush - radio);

    for (double level : {-6.0, -30.0, -50.0, -70.0}) {
        const Buf s = sine(2 * sr, sr, f, std::pow(10.0, level / 20.0));
        const double a = rms(render(sr, make(8.0f, 48000.0f), s)) / rms(s);
        RadioLoFi::Parameters p;
        p.mono = false;
        const double b = rms(renderRadio(sr, p, s)) / rms(s);
        std::printf("  sine at %4.0f dBFS: 8 bits out/in %8.2f dB; Radio default out/in %6.2f dB\n", level, db(a), db(b));
    }
}

// ---------------------------------------------------------------------------------------------- report on a recording
bool readWav(const char* path, Buf& mono, int& sr) {
    std::ifstream file(path, std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.size() < 44 || std::memcmp(data.data(), "RIFF", 4) != 0) return false;
    int format = 0, channels = 0, bits = 0;
    const auto u32 = [&](std::size_t at) { std::uint32_t v; std::memcpy(&v, &data[at], 4); return v; };
    const auto u16 = [&](std::size_t at) { std::uint16_t v; std::memcpy(&v, &data[at], 2); return v; };
    for (std::size_t at = 12; at + 8 <= data.size();) {
        const std::size_t size = std::min<std::size_t>(u32(at + 4), data.size() - at - 8);
        if (std::memcmp(&data[at], "fmt ", 4) == 0 && size >= 16) {
            format = u16(at + 8);
            channels = u16(at + 10);
            sr = static_cast<int>(u32(at + 12));
            bits = u16(at + 22);
            if (format == 0xfffe && size >= 40) format = u16(at + 32);
        } else if (std::memcmp(&data[at], "data", 4) == 0 && channels > 0) {
            const std::size_t frame = static_cast<std::size_t>(channels * bits / 8);
            for (std::size_t i = at + 8; frame > 0 && i + frame <= at + 8 + size; i += frame) {
                float v = 0;
                if (format == 3 && bits == 32) std::memcpy(&v, &data[i], 4);
                else if (format == 1 && bits == 24) {
                    std::int32_t s = 0;
                    std::memcpy(reinterpret_cast<char*>(&s) + 1, &data[i], 3);
                    v = static_cast<float>(s) / 2147483648.0f;
                } else return false;
                mono.push_back(v);
            }
        }
        at += 8 + size + (size & 1);
    }
    return !mono.empty();
}
void writeWav(const std::string& path, const Buf& mono, int sr) {
    std::ofstream f(path, std::ios::binary);
    const auto u32 = [&](std::uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&](std::uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const auto bytes = static_cast<std::uint32_t>(mono.size() * 4);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8); u32(16); u16(3); u16(1);
    u32(static_cast<std::uint32_t>(sr)); u32(static_cast<std::uint32_t>(sr) * 4); u16(4); u16(32);
    f.write("data", 4); u32(bytes);
    f.write(reinterpret_cast<const char*>(mono.data()), bytes);
    if (!f) { std::printf("cannot write %s (does the folder exist?)\n", path.c_str()); ++failures; }
}

// BS.1770 K-weighted level without gating, 48 kHz coefficients.
double kLevel(const Buf& v) {
    double z1 = 0, z2 = 0, w1 = 0, w2 = 0, e = 0;
    for (float x : v) {
        const double a = x - (-1.69065929318241 * z1 + 0.73248077421585 * z2);
        const double s = 1.53512485958697 * a - 2.69169618940638 * z1 + 1.19839281085285 * z2;
        z2 = z1; z1 = a;
        const double b = s - (-1.99004745483398 * w1 + 0.99007225036621 * w2);
        const double y = b - 2.0 * w1 + w2;
        w2 = w1; w1 = b;
        e += y * y;
    }
    return db(std::sqrt(e / static_cast<double>(v.size())));
}
Buf matched(Buf v, double target) {
    const float g = static_cast<float>(std::pow(10.0, (target - kLevel(v)) / 20.0));
    for (auto& x : v) x *= g;
    return v;
}

void fft(std::vector<double>& re, std::vector<double>& im) {
    const std::size_t n = re.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (std::size_t len = 2; len <= n; len <<= 1)
        for (std::size_t i = 0; i < n; i += len)
            for (std::size_t k = 0; k < len / 2; ++k) {
                const double a = -2 * kPi * static_cast<double>(k) / static_cast<double>(len);
                const double wr = std::cos(a), wi = std::sin(a);
                const std::size_t p = i + k, q = p + len / 2;
                const double tr = re[q] * wr - im[q] * wi, ti = re[q] * wi + im[q] * wr;
                re[q] = re[p] - tr; im[q] = im[p] - ti;
                re[p] += tr; im[p] += ti;
            }
}
// Third-octave levels of 2048-sample frames, 80 Hz .. 20 kHz.
std::vector<std::vector<double>> bands(const Buf& v) {
    std::vector<std::vector<double>> frames;
    for (std::size_t at = 0; at + 2048 <= v.size(); at += 4096) {
        std::vector<double> re(2048), im(2048, 0.0);
        for (std::size_t i = 0; i < 2048; ++i)
            re[i] = v[at + i] * (0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / 2048.0));
        fft(re, im);
        std::vector<double> frame;
        for (double lo = 80.0; lo < 20000.0; lo *= std::cbrt(2.0)) {
            const int a = static_cast<int>(lo * 2048 / 48000), b = std::max(a + 1, static_cast<int>(lo * std::cbrt(2.0) * 2048 / 48000));
            double e = 0;
            for (int k = a; k < b && k < 1024; ++k) e += re[k] * re[k] + im[k] * im[k];
            frame.push_back(10.0 * std::log10(e + 1e-20));
        }
        frames.push_back(frame);
    }
    return frames;
}
// RMS difference of band levels over frames within 45 dB of the loudest one; floor 50 dB under the frame's top band.
double distance(const std::vector<std::vector<double>>& ref, const std::vector<std::vector<double>>& other) {
    double loudest = -300;
    for (const auto& f : ref) loudest = std::max(loudest, *std::max_element(f.begin(), f.end()));
    double sum = 0;
    long count = 0;
    for (std::size_t i = 0; i < ref.size() && i < other.size(); ++i) {
        const double top = *std::max_element(ref[i].begin(), ref[i].end());
        if (top < loudest - 45.0) continue;
        for (std::size_t k = 0; k < ref[i].size(); ++k) {
            const double d = std::max(ref[i][k], top - 50.0) - std::max(other[i][k], top - 50.0);
            sum += d * d;
            ++count;
        }
    }
    return count > 0 ? std::sqrt(sum / static_cast<double>(count)) : 0.0;
}

void report(const char* path, const char* dir) {
    Buf di;
    int sr = 0;
    if (!readWav(path, di, sr) || sr != 48000) { std::printf("DI report: cannot read %s as 48 kHz WAV\n", path); ++failures; return; }
    const double level = kLevel(di);
    double peak = 0;
    for (float x : di) peak = std::max(peak, std::abs(static_cast<double>(x)));
    std::printf("\nDI %s: peak %.1f dBFS, K level %.1f\n", path, db(peak), level);

    std::printf("  muted 20 ms windows that are not silent in the input (above -70 dBFS peak), by Bits:\n");
    for (float bits : {4.0f, 6.0f, 8.0f, 10.0f, 12.0f}) {
        const Buf out = render(sr, make(bits, 48000.0f), di);
        int playing = 0, muted = 0;
        for (std::size_t at = 0; at + 960 <= di.size(); at += 960) {
            float in = 0, o = 0;
            for (std::size_t i = at; i < at + 960; ++i) { in = std::max(in, std::abs(di[i])); o = std::max(o, std::abs(out[i])); }
            if (db(in) > -70.0) { ++playing; muted += o == 0.0f; }
        }
        std::printf("    %2.0f bits: %5.1f %% (threshold %.1f dBFS), level change %+.2f dB\n", bits, 100.0 * muted / std::max(1, playing),
                    db(0.5 / Bitcrusher::stepsPerSide(bits)), kLevel(out) - level);
    }

    struct Preset { const char* name; P p; };
    const Preset presets[] = {{"bits6", make(6, 48000)}, {"rate6k", make(16, 6000)}, {"b8r12k", make(8, 12000)}, {"b6r8k", make(6, 8000)}};
    const auto grid = radioGrid();
    std::vector<Buf> radio;
    std::vector<std::vector<std::vector<double>>> radioBands;
    for (const auto& s : grid) {
        radio.push_back(matched(renderRadio(sr, s.p, di), level));
        radioBands.push_back(bands(radio.back()));
    }
    std::printf("  third-octave difference at equal K level, dB RMS: crusher to dry / to the closest of %zu Radio settings\n", grid.size());
    const std::string out = dir != nullptr ? std::string(dir) + "/" : std::string();
    if (dir != nullptr) writeWav(out + "dry.wav", di, sr);
    for (const auto& preset : presets) {
        const Buf wet = matched(render(sr, preset.p, di), level);
        const auto wetBands = bands(wet);
        std::size_t best = 0;
        double closest = 1e9;
        for (std::size_t i = 0; i < grid.size(); ++i) {
            const double d = distance(wetBands, radioBands[i]);
            if (d < closest) { closest = d; best = i; }
        }
        double wetPeak = 0;
        for (float x : wet) wetPeak = std::max(wetPeak, std::abs(static_cast<double>(x)));
        std::printf("    %-7s %5.2f / %5.2f  (%s), matched peak %.1f dBFS\n", preset.name, distance(wetBands, bands(di)), closest,
                    grid[best].name.c_str(), db(wetPeak));
        if (dir != nullptr) {
            writeWav(out + preset.name + ".wav", wet, sr);
            writeWav(out + preset.name + "_radio.wav", radio[best], sr);
        }
    }
}

void bench() {
    Bitcrusher c;
    c.prepare(48000.0);
    Buf l = noise(64, 16), r = noise(64, 17);
    const int blocks = 48000 * 60 / 64;
    for (const P& p : {make(8.0f, 12000.0f), make(16.0f, 48000.0f), make(2.0f, 500.0f)}) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < blocks; ++i) c.process(l.data(), r.data(), 64, p);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("CPU, stereo, 48 kHz, block 64, %2.0f bits %5.0f Hz: %.4f %% of real time\n", p.bits, p.rateHz, 100.0 * s / 60.0);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) { bench(); return 0; }
    testLevels();
    testHold();
    testDecay();
    testExtremes();
    testTransparency();
    testBlocksAndReset();
    testClicks();
    testLatency();
    testAllocations();
    testAgainstRadio();
    if (argc > 2 && std::strcmp(argv[1], "--di") == 0) report(argv[2], argc > 3 ? argv[3] : nullptr);
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
