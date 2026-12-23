// buzzrig_ir_sphere_test — v3 card 11-ir-sphere: the core of the IR ball. No JUCE.
//   buzzrig_ir_sphere_test                                      the rules of the weights
//   buzzrig_ir_sphere_test --loud ir1.wav .. ir6.wav g.wav ..   loudness of the mix on real IRs and guitars, all laws
//   buzzrig_ir_sphere_test --riff outdir ir1.wav .. ir6.wav g.wav   the pair for listening: with the ball and without
// WAV: 48 kHz, PCM 16/24 or float 32; the left channel is used. Exit code 0 = all PASS.
#include "buzzrig/dsp/IrAlign.h"
#include "buzzrig/dsp/IrSphere.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <new>
#include <string>
#include <thread>
#include <vector>

using buzzrig::IrAlign;
using buzzrig::IrSphere;
using Mask = std::array<bool, 6>;
using Signal = std::vector<float>;

static std::atomic<long> g_news{0};
void* operator new(std::size_t n) { ++g_news; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {
// ---- Tolerances, written down before the first run ----
constexpr double kSumTol = 1e-5;          // sum of the weights against 1
constexpr double kEqualTol = 1e-6;        // FOCUS 0 %: each share against 1/N
constexpr double kNearestMin = 0.95;      // FOCUS 100 %, a slot exactly in front: its share at least
constexpr double kStepMax = 0.06;         // largest change of a weight per degree, any FOCUS
constexpr double kWrapTol = 1e-5;         // a full turn, and the same place reached over the pole
constexpr double kHomeGap = 0.40;         // smallest distance of two points on the screen at 0/0, in radii
constexpr double kClickRatio = 1.25;      // step of neighbouring samples against the steady sine, weights smoothed over 15 ms
constexpr double kLoudTolDb = 1.0;        // loudness at any rotation against the mean over all rotations, same FOCUS and slots

int g_pass = 0, g_fail = 0;
void check(bool ok, const char* name, double value, double limit) {
    std::printf("%s  %-58s %.6g  (limit %.6g)\n", ok ? "PASS" : "FAIL", name, value, limit);
    ok ? ++g_pass : ++g_fail;
}
Mask maskOf(int bits) {
    Mask m{};
    for (size_t i = 0; i < m.size(); ++i) m[i] = (bits >> i) & 1;
    return m;
}
double largestStep(const IrSphere::Weights& a, const IrSphere::Weights& b) {
    double d = 0.0;
    for (size_t i = 0; i < a.size(); ++i) d = std::max(d, std::abs(static_cast<double>(a[i]) - b[i]));
    return d;
}
void facing(const IrSphere::Vec& p, double& rotation, double& tilt) {
    constexpr double deg = 180.0 / 3.14159265358979323846;
    rotation = deg * std::atan2(-p.x, p.z);
    tilt = deg * std::atan2(p.y, std::hypot(p.x, p.z));
}

void testRules() {
    // Places: on the ball, evenly spaced, apart from each other on the screen.
    constexpr double evenly[] = {0, 0, 180.0, 120.0, 109.4712206, 90.0, 90.0}; // smallest angle between neighbours
    double offBall = 0, offAngle = 0, gap = 9;
    for (int n = 1; n <= 6; ++n) {
        const auto p = IrSphere::places(n);
        double nearest = 180.0;
        for (int i = 0; i < n; ++i) {
            const auto& a = p.at[static_cast<size_t>(i)];
            offBall = std::max(offBall, std::abs(std::sqrt(a.dot(a)) - 1.0));
            for (int j = 0; j < i; ++j) {
                const auto& b = p.at[static_cast<size_t>(j)];
                nearest = std::min(nearest, std::acos(std::clamp(a.dot(b), -1.0, 1.0)) * 180.0 / 3.14159265358979323846);
                gap = std::min(gap, std::hypot(a.x - b.x, a.y - b.y));
            }
        }
        if (n > 1) offAngle = std::max(offAngle, std::abs(nearest - evenly[n]));
    }
    check(offBall < 1e-9, "places: distance from the ball", offBall, 1e-9);
    check(offAngle < 1e-4, "places: smallest angle against the ideal figure, deg", offAngle, 1e-4);
    check(gap >= kHomeGap, "places: smallest gap on the screen at 0/0, radii", gap, kHomeGap);

    const long news = g_news;
    double sum = 0, equal = 0, step = 0, wrap = 0, silent = 0, one = 0, nearestShare = 1, order = -1;
    for (int bits = 0; bits < 64; ++bits) {
        const auto m = maskOf(bits);
        const int n = static_cast<int>(std::count(m.begin(), m.end(), true));
        for (int focus = 0; focus <= 10; ++focus) {
            const double f = focus / 10.0;
            for (int tilt = -180; tilt <= 180; tilt += 15)
                for (int rot = -180; rot <= 180; rot += 5) {
                    const auto w = IrSphere::weights(m, rot, tilt, f);
                    double s = 0;
                    for (size_t i = 0; i < 6; ++i) {
                        s += static_cast<double>(w[i]);
                        if (!m[i]) silent = std::max(silent, std::abs(static_cast<double>(w[i])));
                        if (m[i] && n == 1) one = std::max(one, std::abs(w[i] - 1.0));
                        if (m[i] && focus == 0) equal = std::max(equal, std::abs(IrSphere::weights(m, rot, tilt, 0)[i] - 1.0 / n));
                    }
                    if (n > 0) sum = std::max(sum, std::abs(s - 1.0));
                    step = std::max({step, largestStep(w, IrSphere::weights(m, rot + 1, tilt, f)),
                                     largestStep(w, IrSphere::weights(m, rot, tilt + 1, f))});
                    // Over the pole: tilt t and 180 - t with half a turn are the same view upside down.
                    wrap = std::max({wrap, largestStep(w, IrSphere::weights(m, rot + 360, tilt - 360, f)),
                                     largestStep(w, IrSphere::weights(m, rot + 180, 180 - tilt, f))});
                }
        }
        const auto p = IrSphere::places(n);
        for (size_t i = 0, k = 0; i < 6; ++i) {
            if (!m[i]) continue;
            double rot, tilt;
            facing(p.at[k++], rot, tilt);
            const auto w = IrSphere::weights(m, rot, tilt, 1.0);
            nearestShare = std::min(nearestShare, static_cast<double>(w[i]));
            for (size_t j = 0; j < 6; ++j) if (j != i) order = std::max(order, static_cast<double>(w[j]) - w[i]);
        }
    }
    check(g_news == news, "allocations while the weights are computed", static_cast<double>(g_news - news), 0);
    check(sum <= kSumTol, "sum of the weights, 64 sets of slots", sum, kSumTol);
    check(silent == 0, "a slot that does not play has weight 0", silent, 0);
    check(one == 0, "one slot: weight 1 at any angle and FOCUS", one, 0);
    check(equal <= kEqualTol, "FOCUS 0 %: all equal", equal, kEqualTol);
    check(nearestShare >= kNearestMin, "FOCUS 100 %: smallest share of the slot in front", nearestShare, kNearestMin);
    check(order < 0, "FOCUS 100 %: the slot in front is the loudest", order, 0);
    check(step <= kStepMax, "largest change of a weight per degree", step, kStepMax);
    check(wrap <= kWrapTol, "full turn and the way over the pole", wrap, kWrapTol);

    // Exactly through the pole in fine steps.
    double pole = 0;
    for (int i = -100; i < 100; ++i)
        for (int rot = 0; rot < 360; rot += 15)
            pole = std::max(pole, largestStep(IrSphere::weights(maskOf(63), rot, 90 + i * 0.01, 1), IrSphere::weights(maskOf(63), rot, 90 + (i + 1) * 0.01, 1)));
    check(pole <= kStepMax * 0.01 + 1e-6, "through the pole in steps of 0.01 deg", pole, kStepMax * 0.01 + 1e-6);

    double bad = 0;
    for (const double v : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -1e300, 1e300})
        for (int which = 0; which < 3; ++which) {
            const auto w = IrSphere::weights(maskOf(63), which == 0 ? v : 10, which == 1 ? v : 10, which == 2 ? v : 0.5);
            double s = 0;
            for (const float x : w) s += x >= 0.0f && x <= 1.0f ? x : 99;
            bad = std::max(bad, std::abs(s - 1.0));
        }
    check(bad <= kSumTol, "NaN, Inf and huge inputs: weights stay sound", bad, kSumTol);
}

// The hookup in small: the weights change once per block and pass a 15 ms one-pole; every slot plays the sine a bit later.
void testClicks() {
    double worst = 0;
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const int block : {1, 64, 512, 4096})
            for (const double hz : {82.0, 197.0, 1013.0}) {
                const double w0 = 2 * 3.14159265358979323846 * hz / sr, a = 1 - std::exp(-1 / (0.015 * sr));
                std::array<double, 6> g{};
                Mask m = maskOf(63);
                double last = 0, jump = 0;
                IrSphere::Weights t{};
                for (int n = 0; n < static_cast<int>(sr); ++n) {
                    if (n % block == 0) {
                        const int part = static_cast<int>(8.0 * n / sr); // eight jumps of everything in a second
                        constexpr int bits[] = {63, 63, 3, 63, 7, 63, 1, 32};
                        m = maskOf(bits[part]);
                        t = IrSphere::weights(m, part * 97.0, part * 53.0, part % 3 == 1 ? 1.0 : 0.6);
                    }
                    double y = 0;
                    for (size_t i = 0; i < 6; ++i) {
                        g[i] = n == 0 ? t[i] : g[i] + a * (t[i] - g[i]);
                        y += g[i] * std::sin(w0 * n - 0.1 * static_cast<double>(i));
                    }
                    if (n > 0) jump = std::max(jump, std::abs(y - last));
                    last = y;
                }
                worst = std::max(worst, jump / (2 * std::sin(w0 / 2)));
            }
    check(worst <= kClickRatio, "jumps of angle, FOCUS and slots, 15 ms smoothing: step", worst, kClickRatio);
}

// ---- Files ----
Signal readWav(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<unsigned char> b((std::istreambuf_iterator<char>(in)), {});
    const auto u = [&b](size_t at, int n) { uint32_t v = 0; for (int i = 0; i < n; ++i) v |= static_cast<uint32_t>(b[at + static_cast<size_t>(i)]) << (8 * i); return v; };
    Signal out;
    uint32_t channels = 0, bits = 0, rate = 0;
    for (size_t at = 12; at + 8 <= b.size();) {
        const size_t size = u(at + 4, 4), data = at + 8;
        if (std::memcmp(&b[at], "fmt ", 4) == 0) { channels = u(data + 2, 2); rate = u(data + 4, 4); bits = u(data + 14, 2); }
        if (std::memcmp(&b[at], "data", 4) == 0 && channels > 0) {
            const size_t bytes = bits / 8, frame = bytes * channels, end = std::min(b.size(), data + size);
            for (size_t f = data; f + frame <= end; f += frame) {
                if (bits == 32) { float x; std::memcpy(&x, &b[f], 4); out.push_back(x); }
                else out.push_back(static_cast<float>(static_cast<int32_t>(u(f, static_cast<int>(bytes)) << (32 - bits)) / 2147483648.0));
            }
        }
        at = data + size + (size & 1);
    }
    if (out.empty() || rate != 48000) { std::printf("cannot use %s: a 48 kHz WAV is needed\n", path.c_str()); std::exit(2); }
    return out;
}
void writeWav(const std::string& path, const Signal& x) { // mono, float 32
    std::ofstream out(path, std::ios::binary);
    const auto u = [&out](uint32_t v, int n) { for (int i = 0; i < n; ++i) out.put(static_cast<char>(v >> (8 * i))); };
    const auto bytes = static_cast<uint32_t>(x.size() * 4);
    out << "RIFF"; u(36 + bytes, 4); out << "WAVEfmt "; u(16, 4); u(3, 2); u(1, 2); u(48000, 4); u(192000, 4); u(4, 2); u(32, 2);
    out << "data"; u(bytes, 4);
    out.write(reinterpret_cast<const char*>(x.data()), static_cast<std::streamsize>(bytes));
}
std::string nameOf(const std::string& path) { return path.substr(path.find_last_of('/') + 1); }

Signal convolve(const Signal& x, const Signal& h) {
    Signal y(x.size() + h.size(), 0.0f);
    for (size_t n = 0; n < x.size(); ++n) {
        const float v = x[n];
        float* out = &y[n];
        for (size_t k = 0; k < h.size(); ++k) out[k] += v * h[k];
    }
    y.resize(x.size());
    return y;
}
// K-weighting of ITU-R BS.1770 at 48 kHz.
Signal kWeighted(const Signal& x) {
    constexpr double c[2][5] = {{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585},
                                {1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621}};
    Signal y = x;
    for (const auto& q : c) {
        double s1 = 0, s2 = 0;
        for (auto& v : y) {
            const double in = v, o = q[0] * in + s1;
            s1 = q[1] * in - q[3] * o + s2;
            s2 = q[2] * in - q[4] * o;
            v = static_cast<float>(o);
        }
    }
    return y;
}
double energy(const Signal& a, const Signal& b, size_t from, size_t to) {
    double s = 0;
    for (size_t i = from; i < to; ++i) s += static_cast<double>(a[i]) * b[i];
    return s / static_cast<double>(to - from);
}

// Other loudness laws, for the comparison only: the sum of weight^law is 1. The core has law 1.
IrSphere::Weights byLaw(IrSphere::Weights w, double law) {
    double sum = 0.0;
    for (const float x : w) sum += std::pow(static_cast<double>(x), law);
    for (auto& x : w) x = static_cast<float>(x * std::pow(sum, -1.0 / law));
    return w;
}

using Gram = std::array<std::array<double, 6>, 6>;
double levelDb(const Gram& g, const IrSphere::Weights& w) {
    double s = 0;
    for (size_t i = 0; i < 6; ++i)
        for (size_t j = 0; j < 6; ++j) s += static_cast<double>(w[i]) * w[j] * g[i][j];
    return 10 * std::log10(s + 1e-30);
}

// The six IRs as a user would have them: aligned by the ALIGN of the plug-in, equal in loudness on this guitar.
std::array<Signal, 6> cabs(std::array<Signal, 6> irs, const Signal& guitar, bool aligned) {
    if (aligned) {
        std::vector<const float*> channel(6);
        std::vector<IrAlign::Slot> slots(6);
        for (size_t i = 0; i < 6; ++i) { channel[i] = irs[i].data(); slots[i] = {&channel[i], 1, static_cast<int>(irs[i].size())}; }
        const auto r = IrAlign::align(slots, 0, 48000.0, IrAlign::Config{});
        for (size_t i = 0; i < 6; ++i) {
            std::printf("  ALIGN %zu: delay %d, invert %d, correlation %.3f%s\n", i + 1, r[i].delaySamples, r[i].invert, r[i].correlation, r[i].apply ? "" : "  (left alone)");
            irs[i].insert(irs[i].begin(), static_cast<size_t>(r[i].delaySamples), 0.0f);
            if (r[i].invert) for (auto& v : irs[i]) v = -v;
        }
    }
    std::array<Signal, 6> out;
    std::vector<std::thread> pool;
    for (size_t i = 0; i < 6; ++i)
        pool.emplace_back([&, i] {
            out[i] = convolve(guitar, irs[i]);
            const auto k = kWeighted(out[i]);
            const double g = 0.1 / std::sqrt(energy(k, k, 0, k.size()) + 1e-30);
            for (auto& v : out[i]) v = static_cast<float>(v * g);
        });
    for (auto& t : pool) t.join();
    return out;
}
std::array<Signal, 6> readIrs(char** paths) {
    std::array<Signal, 6> irs;
    for (size_t i = 0; i < 6; ++i) irs[i] = readWav(paths[i]);
    return irs;
}
constexpr size_t kPart = 20 * 48000; // seconds of a guitar that are used

void measure(const std::string& title, const std::array<Signal, 6>& y, bool judged) {
    std::array<Signal, 6> k;
    for (size_t i = 0; i < 6; ++i) k[i] = kWeighted(y[i]);
    Gram g;
    double least = 1;
    for (size_t i = 0; i < 6; ++i)
        for (size_t j = 0; j < 6; ++j) g[i][j] = energy(k[i], k[j], 0, k[i].size());
    for (size_t i = 0; i < 6; ++i) for (size_t j = 0; j < 6; ++j) least = std::min(least, g[i][j] / std::sqrt(g[i][i] * g[j][j]));
    std::printf("%s: smallest correlation of two slots %.3f\n", title.c_str(), least);
    for (const double law : {1.0, 1.25, 1.5, 2.0}) {
        double off = 0, span = 0, single = 0;
        for (int bits = 1; bits < 64; ++bits) {
            const auto m = maskOf(bits);
            for (int focus = 0; focus <= 10; ++focus) {
                double lo = 1e9, hi = -1e9, power = 0, area = 0;
                for (int tilt = -90; tilt <= 90; tilt += 10)
                    for (int rot = 0; rot < 360; rot += 10) {
                        const double db = levelDb(g, byLaw(IrSphere::weights(m, rot, tilt, focus / 10.0), law));
                        const double c = std::cos(tilt * 3.14159265358979323846 / 180) + 1e-9;
                        lo = std::min(lo, db); hi = std::max(hi, db);
                        power += c * std::pow(10, db / 10); area += c;
                    }
                const double mean = 10 * std::log10(power / area);
                off = std::max({off, hi - mean, mean - lo});
                span = std::max(span, hi - lo);
                single = std::max({single, std::abs(hi + 20), std::abs(lo + 20)}); // every slot alone is -20 dB
            }
        }
        const bool chosen = law == 1.0;
        std::printf("  law %.2f%s  rotation: from the mean %.2f dB, highest to lowest %.2f dB;  from one slot alone, any FOCUS: %.2f dB\n",
                    law, chosen ? " (core)" : "       ", off, span, single);
        if (chosen && judged) check(off <= kLoudTolDb, "loudness at any rotation, dB from the mean", off, kLoudTolDb);
    }
}

int loud(int count, char** paths) {
    if (count < 7) return 2;
    const auto irs = readIrs(paths);
    for (int i = 6; i < count; ++i) {
        auto guitar = readWav(paths[i]);
        guitar.resize(std::min(guitar.size(), kPart));
        const auto name = nameOf(paths[i]);
        measure(name, cabs(irs, guitar, true), true);
        if (i == 6) { // for the report only: what happens if ALIGN was not used
            auto late = irs;
            for (size_t s = 1; s < 6; ++s) late[s].insert(late[s].begin(), s * 12, 0.0f); // 0.25 ms more for each next slot
            measure(name + ", slots 0.25 ms apart, NOT aligned (not judged)", cabs(late, guitar, false), false);
        }
    }
    return 0;
}

int riff(int count, char** args) {
    if (count != 8) return 2;
    auto guitar = readWav(args[7]);
    constexpr size_t length = 24 * 48000;
    guitar.resize(std::min(guitar.size(), length));
    const auto y = cabs(readIrs(args + 1), guitar, true);
    const auto p = IrSphere::places(6);
    Signal ball(guitar.size()), plain(guitar.size());
    IrSphere::Weights target{};
    std::array<double, 6> g{};
    const double a = 1 - std::exp(-1 / (0.015 * 48000));
    for (size_t n = 0; n < ball.size(); ++n) {
        if (n % 512 == 0) { // like a host: once per block. Four seconds per slot: one second in front, three on the way to the next
            const double at = static_cast<double>(n) / (4 * 48000.0);
            const auto from = static_cast<size_t>(at) % 6;
            const double u = std::clamp((at - std::floor(at)) * 4 / 3 - 1.0 / 3, 0.0, 1.0), e = u * u * (3 - 2 * u) * 1.57079632679489662;
            const auto &q = p.at[from], &r = p.at[(from + 1) % 6]; // neighbours of the octahedron, 90 degrees apart
            const double c = std::cos(e), s = std::sin(e);
            double rot, tilt;
            facing({c * q.x + s * r.x, c * q.y + s * r.y, c * q.z + s * r.z}, rot, tilt);
            target = IrSphere::weights(maskOf(63), rot, tilt, 1.0);
        }
        double b = 0, e = 0;
        for (size_t i = 0; i < 6; ++i) {
            g[i] = n == 0 ? target[i] : g[i] + a * (target[i] - g[i]);
            b += g[i] * y[i][n];
            e += y[i][n] / 6.0;
        }
        ball[n] = static_cast<float>(b);
        plain[n] = static_cast<float>(e);
    }
    double peak = 0;
    std::array<Signal*, 2> both{&ball, &plain};
    for (auto* x : both) {
        const auto k = kWeighted(*x);
        const double gain = 0.1 / std::sqrt(energy(k, k, 0, k.size()));
        std::printf("  %s: level matched by %+.2f dB\n", x == &ball ? "with the ball" : "without", 20 * std::log10(gain));
        for (auto& v : *x) { v = static_cast<float>(v * gain); peak = std::max(peak, std::abs(static_cast<double>(v))); }
    }
    const double safe = std::min(1.0, 0.89 / peak); // the same for both
    for (auto* x : both) {
        for (size_t n = 0; n < x->size(); ++n) {
            const double fade = std::min({1.0, static_cast<double>(n) / 480.0, static_cast<double>(x->size() - 1 - n) / 9600.0});
            (*x)[n] = static_cast<float>((*x)[n] * safe * fade);
        }
    }
    const std::string dir = args[0];
    writeWav(dir + "/01-with-ball.wav", ball);
    writeWav(dir + "/02-without-ball.wav", plain);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--riff") return riff(argc - 2, argv + 2);
    if (mode == "--loud") {
        if (const int r = loud(argc - 2, argv + 2); r != 0) return r;
    } else {
        testRules();
        testClicks();
    }
    std::printf("%d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
