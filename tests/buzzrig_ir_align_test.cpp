// buzzrig_ir_align_test - IrAlign (v3 card 11-cab-align): delay and polarity that line the cabinet IRs up.
//
//   * known shifts 0 / 1 / 37 / 400 samples and fractional ones, both directions, both polarities, 44.1 / 48 / 96 kHz:
//     error <= 1 sample, right polarity;
//   * unlike cabinets: an extra shift moves the answer by that shift; a confident answer makes the sum louder;
//   * noise, two equal peaks, a shift out of range, empty slots: nothing is applied;
//   * through the real DualCabIR: files at another rate and with leading silence that JUCE trims, the proposed Delay and
//     Phase make the mono sum louder.
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include "buzzrig/dsp/DualCabIR.h"
#include "buzzrig/dsp/IrAlign.h"

#include <array>
#include <cmath>
#include <iostream>
#include <random>
#include <string>
#include <vector>

using buzzrig::DualCabIR;
using buzzrig::IrAlign;

namespace {

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}

using Vec = std::vector<float>;
constexpr double kPi = 3.14159265358979323846;
const double kRates[] = {44100.0, 48000.0, 96000.0};

// A cabinet-like IR: a sharp front and decaying resonances, starting `at` samples (fractional) into the buffer. Built
// from the formula, so a fractional start needs no interpolation.
struct Cab { std::vector<std::array<double, 4>> modes; }; // Hz, decay ms, level, phase
const Cab kCabA{{{105.0, 9.0, 0.35, 0.3}, {420.0, 3.0, 0.4, 1.1}, {1300.0, 1.2, 0.8, 0.2}, {2600.0, 0.6, 1.5, 0.0}, {4300.0, 0.3, 1.2, 0.4}}};
const Cab kCabB{{{90.0, 11.0, 0.3, 0.9}, {510.0, 2.4, 0.5, 0.4}, {1050.0, 1.0, 0.7, 0.6}, {2900.0, 0.5, 1.6, 0.2}, {3900.0, 0.35, 1.0, 0.1}}};

Vec makeIr(const Cab& cab, double sr, double at, double gain = 1.0, double seconds = 0.06) {
    Vec out(static_cast<size_t>(sr * seconds), 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = (static_cast<double>(i) - at) / sr;
        if (t < 0.0)
            continue;
        double y = 0.0;
        for (const auto& m : cab.modes)
            y += m[2] * std::exp(-t * 1000.0 / m[1]) * std::sin(2.0 * kPi * m[0] * t + m[3]);
        out[i] = static_cast<float>(gain * 0.3 * (1.0 - std::exp(-t * 20000.0)) * y);
    }
    return out;
}

Vec makeNoise(int n, unsigned seed, double sigma = 0.2) {
    std::mt19937 rng(seed);
    std::normal_distribution<float> d(0.0f, static_cast<float>(sigma));
    Vec v(static_cast<size_t>(n));
    for (auto& x : v) x = d(rng);
    return v;
}

std::vector<IrAlign::SlotResult> align(const std::vector<Vec>& irs, double sr, int reference = 0) {
    std::vector<const float*> pointers;
    for (const auto& v : irs) pointers.push_back(v.data());
    std::vector<IrAlign::Slot> slots;
    for (size_t i = 0; i < irs.size(); ++i)
        slots.push_back({&pointers[i], irs[i].empty() ? 0 : 1, static_cast<int>(irs[i].size())});
    return IrAlign::align(slots, reference, sr);
}

double sumEnergy(const Vec& a, int delayA, const Vec& b, int delayB, double signB) {
    double e = 0.0;
    const auto at = [](const Vec& v, int i) { return i >= 0 && i < static_cast<int>(v.size()) ? static_cast<double>(v[static_cast<size_t>(i)]) : 0.0; };
    for (int i = 0; i < static_cast<int>(std::max(a.size(), b.size())) + std::max(delayA, delayB); ++i) {
        const double y = at(a, i - delayA) + signB * at(b, i - delayB);
        e += y * y;
    }
    return e;
}

std::string num(double v) { return std::to_string(v); }

bool untouched(const std::vector<IrAlign::SlotResult>& r) {
    for (const auto& s : r)
        if (s.apply || s.delaySamples != 0 || s.invert) return false;
    return true;
}

// ---- Core ----------------------------------------------------------------------------------------------------------
void knownShifts(double sr) {
    const std::string at = " @" + std::to_string(static_cast<int>(sr));
    double worst = 0.0, minRatio = 1.0e9;
    int bad = 0, total = 0;
    for (double shift : {0.0, 1.0, 37.0, 400.0, 0.5, 12.3, 211.75})
        for (int direction : {1, -1})
            for (double polarity : {1.0, -1.0}) {
                const auto a = makeIr(kCabA, sr, 20.0 + (direction < 0 ? shift : 0.0));
                const auto b = makeIr(kCabA, sr, 20.0 + (direction > 0 ? shift : 0.0), 0.6 * polarity);
                const auto r = align({a, b}, sr);
                // The shift left after the proposed delays
                const double left = direction * shift + r[1].delaySamples - r[0].delaySamples;
                worst = std::max({worst, std::abs(left), std::abs(r[1].lagSamples - direction * shift)});
                minRatio = std::min(minRatio, r[1].peakRatio);
                ++total;
                if (!r[0].apply || !r[1].apply || r[0].invert || r[1].invert != (polarity < 0.0) || std::abs(left) > 1.0
                    || std::min(r[0].delaySamples, r[1].delaySamples) != 0)
                    ++bad;
            }
    check(bad == 0 && worst <= 1.0, "known shifts, both directions and polarities" + at,
          std::to_string(total - bad) + "/" + std::to_string(total) + ", worst error " + num(worst) + " samples, min peak ratio " + num(minRatio));
}

void unlikeCabinets(double sr) {
    const std::string at = " @" + std::to_string(static_cast<int>(sr));
    const auto a = makeIr(kCabA, sr, 420.0);
    const auto base = align({a, makeIr(kCabB, sr, 420.0)}, sr);
    bool moves = true, louder = true;
    for (double polarity : {1.0, -1.0})
        for (int shift : {-400, -37, -1, 1, 37, 400}) {
            const auto b = makeIr(kCabB, sr, 420.0 + shift, polarity);
            const auto r = align({a, b}, sr);
            const int move = (r[0].delaySamples - r[1].delaySamples) - (base[0].delaySamples - base[1].delaySamples);
            moves = moves && r[1].apply && std::abs(move - shift) <= 1 && r[1].invert == (base[1].invert != (polarity < 0.0));
            const double before = sumEnergy(a, 0, b, 0, 1.0), after = sumEnergy(a, r[0].delaySamples, b, r[1].delaySamples, r[1].invert ? -1.0 : 1.0);
            const bool changed = r[0].delaySamples != 0 || r[1].delaySamples != 0 || r[1].invert;
            louder = louder && (changed ? after > before : !(after < before));
        }
    check(base[1].apply && moves, "unlike cabinets: an extra shift and a flip move the answer by just that" + at,
          "correlation " + num(base[1].correlation) + ", peak ratio " + num(base[1].peakRatio) + ", lag " + num(base[1].lagSamples));
    check(louder, "unlike cabinets: the aligned mono sum is louder" + at);
}

void doubtful(double sr) {
    const std::string at = " @" + std::to_string(static_cast<int>(sr));
    const int n = static_cast<int>(sr * 0.06);
    const auto a = makeIr(kCabA, sr, 20.0);

    int applied = 0;
    for (unsigned seed = 1; seed <= 20; ++seed) {
        applied += untouched(align({makeNoise(n, seed), makeNoise(n, seed + 100)}, sr)) ? 0 : 1;
        applied += untouched(align({a, makeNoise(n, seed + 200)}, sr)) ? 0 : 1;
    }
    check(applied == 0, "unrelated noise: nothing applied (40 pairs)" + at, std::to_string(applied) + " applied");

    // The same arrival twice, equally strong, with either sign
    bool kept = true;
    for (double second : {1.0, -1.0}) {
        auto twice = makeIr(kCabA, sr, 20.0 + 37.0);
        const auto late = makeIr(kCabA, sr, 20.0 + 300.0, second);
        for (size_t i = 0; i < twice.size(); ++i) twice[i] += late[i];
        kept = kept && untouched(align({a, twice}, sr));
    }
    check(kept, "two equal peaks: nothing applied" + at);

    const auto far = align({a, makeIr(kCabA, sr, 20.0 + 0.0125 * sr)}, sr);
    check(untouched(far), "12.5 ms apart, outside the search range: nothing applied" + at, "correlation " + num(far[1].correlation) + ", peak ratio " + num(far[1].peakRatio));

    check(untouched(align({a, Vec(static_cast<size_t>(n), 0.0f)}, sr)) && untouched(align({a, Vec{}}, sr)) && untouched(align({a}, sr))
              && untouched(align({a, a}, sr, 5)) && align({}, sr).empty(),
          "silent, empty, single slot, wrong reference: nothing applied" + at);

    // Measurement noise 30 dB below the IR must not matter
    auto noisy = makeIr(kCabA, sr, 20.0 + 37.0, -1.0);
    const auto hiss = makeNoise(n, 7, 0.003);
    for (size_t i = 0; i < noisy.size(); ++i) noisy[i] += hiss[i];
    const auto r = align({a, noisy}, sr);
    check(r[1].apply && r[1].invert && std::abs(r[0].delaySamples - 37) <= 1, "a noisy IR is still aligned" + at, "ratio " + num(r[1].peakRatio));
}

void sixSlots(double sr) {
    const std::string at = " @" + std::to_string(static_cast<int>(sr));
    const std::vector<Vec> irs = {makeIr(kCabA, sr, 120.0), makeIr(kCabA, sr, 157.0), makeIr(kCabA, sr, 20.0, -1.0),
                                  makeNoise(static_cast<int>(sr * 0.06), 3), {}, makeIr(kCabA, sr, 121.0, -0.2)};
    const auto r = align(irs, sr);
    const int want[] = {37, 0, 137, 0, 0, 36};
    const bool invert[] = {false, false, true, false, false, true};
    bool ok = r.size() == 6;
    for (size_t i = 0; ok && i < 6; ++i)
        ok = std::abs(r[i].delaySamples - want[i]) <= (r[i].apply ? 1 : 0) && r[i].invert == invert[i] && r[i].apply == (i != 3 && i != 4);
    check(ok, "six slots, one of noise and one empty: the others are lined up with the latest" + at);
}

void stereo() {
    const double sr = 48000.0;
    const auto left = makeIr(kCabA, sr, 57.0, -1.0), right = makeIr(kCabB, sr, 57.0, -1.0), mono = makeIr(kCabA, sr, 20.0);
    const float* st[] = {left.data(), right.data()};
    const float* mn[] = {mono.data()};
    const int n = static_cast<int>(mono.size());
    const auto r = IrAlign::align({{mn, 1, n}, {st, 2, n}}, 0, sr);
    check(r[1].apply && r[1].invert && std::abs(r[0].delaySamples - 37) <= 1, "mono against stereo", "lag " + num(r[1].lagSamples));
}

// ---- Through DualCabIR ---------------------------------------------------------------------------------------------
struct TempIr {
    juce::File file = juce::File::createTempFile(".wav");
    TempIr(const Vec& ir, double sr) {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(ir.size()));
        buffer.copyFrom(0, 0, ir.data(), buffer.getNumSamples());
        juce::WavAudioFormat wav;
        auto os = std::make_unique<juce::FileOutputStream>(file);
        std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, 1, 32, {}, 0));
        if (w != nullptr) {
            os.release();
            w->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    }
    ~TempIr() { file.deleteFile(); }
};

std::vector<IrAlign::SlotResult> alignCab(DualCabIR& cab, double& sr) {
    juce::AudioBuffer<float> irs[2];
    std::vector<IrAlign::Slot> slots;
    for (int i = 0; i < 2; ++i) {
        const bool ok = cab.getConvolvedIr(i, irs[i], sr);
        slots.push_back({irs[i].getArrayOfReadPointers(), ok ? irs[i].getNumChannels() : 0, irs[i].getNumSamples()});
    }
    return IrAlign::align(slots, 0, sr);
}

// Energy of the mono sum of both cabs: noise in, equal levels, centre pan. Delays rounded to 0.01 ms.
double cabEnergyDb(DualCabIR& cab, double sr, const std::vector<IrAlign::SlotResult>& r) {
    cab.reset();
    buzzrig::CabChannelParams p[2];
    for (size_t i = 0; i < 2; ++i) {
        p[i].delayMs = static_cast<float>(std::round(IrAlign::delayMs(r[i], sr) * 100.0) / 100.0);
        p[i].phaseInvert = r[i].invert;
    }
    const auto in = makeNoise(static_cast<int>(sr * 0.5), 11, 0.1);
    double e = 0.0;
    juce::AudioBuffer<float> b(2, 512);
    for (int pos = 0; pos + 512 <= static_cast<int>(in.size()); pos += 512) {
        for (int c = 0; c < 2; ++c) b.copyFrom(c, 0, in.data() + pos, 512);
        cab.process(b, p[0], p[1], true);
        for (int i = 0; i < 512; ++i) e += static_cast<double>(b.getSample(0, i)) * b.getSample(0, i);
    }
    return 10.0 * std::log10(e + 1.0e-30);
}

void throughDualCab(double hostRate) {
    const std::string at = " @" + std::to_string(static_cast<int>(hostRate));
    const double fileRate = 48000.0;
    const std::vector<IrAlign::SlotResult> none(2);

    {
        DualCabIR cab;
        juce::AudioBuffer<float> ir;
        double sr = 0.0;
        check(!cab.getConvolvedIr(0, ir, sr) && !cab.getConvolvedIr(2, ir, sr), "no IR before prepare() and for a wrong slot" + at);
    }
    // Leading silence: JUCE trims it, so the convolutions start together and there is nothing to delay.
    {
        DualCabIR cab;
        const TempIr a(makeIr(kCabA, fileRate, 20.0), fileRate), b(makeIr(kCabA, fileRate, 420.0, -1.0), fileRate);
        cab.loadCustomIR(0, a.file);
        cab.loadCustomIR(1, b.file);
        cab.prepare(hostRate, 512);
        double sr = 0.0;
        const auto r = alignCab(cab, sr);
        check(sr == hostRate && r[1].apply && r[1].invert && r[0].delaySamples <= 1 && r[1].delaySamples <= 1,
              "400 samples of silence trimmed by the convolution: no delay, only the polarity" + at,
              "delays " + std::to_string(r[0].delaySamples) + " / " + std::to_string(r[1].delaySamples));
        const double before = cabEnergyDb(cab, hostRate, none), after = cabEnergyDb(cab, hostRate, r);
        check(after > before + 3.0, "mono sum louder after the flip" + at, num(before) + " -> " + num(after) + " dB");
    }
    // A tick at -60 dBFS on sample 0 keeps the trim off: the shift survives and is scaled to the host rate.
    for (int shift : {0, 1, 37, 400})
        for (double polarity : {1.0, -1.0}) {
            auto early = makeIr(kCabA, fileRate, 20.0), late = makeIr(kCabA, fileRate, 20.0 + shift, polarity);
            early[0] = late[0] = 0.001f;
            DualCabIR cab;
            const TempIr a(early, fileRate), b(late, fileRate);
            cab.loadCustomIR(0, a.file);
            cab.loadCustomIR(1, b.file);
            cab.prepare(hostRate, 512);
            double sr = 0.0;
            const auto r = alignCab(cab, sr);
            const double want = shift * hostRate / fileRate;
            const double before = cabEnergyDb(cab, hostRate, none), after = cabEnergyDb(cab, hostRate, r);
            const bool changed = shift != 0 || polarity < 0.0;
            check(r[1].apply && r[1].invert == (polarity < 0.0) && std::abs(r[0].delaySamples - want) <= 1.0 && r[1].delaySamples == 0
                      && (changed ? after > before : std::abs(after - before) < 0.01),
                  "48 kHz files, shift " + std::to_string(shift) + (polarity < 0.0 ? " inverted" : "") + at,
                  "delay " + std::to_string(r[0].delaySamples) + ", want " + num(want) + ", mono " + num(before) + " -> " + num(after) + " dB");
        }
    // Built-in cabinets: they start together, whatever is proposed must not make the sum quieter.
    {
        std::string all;
        bool ok = true;
        int applied = 0;
        for (int x = 0; x < DualCabIR::kNumBuiltinPresets; ++x)
            for (int y = x + 1; y < DualCabIR::kNumBuiltinPresets; ++y) {
                DualCabIR cab;
                cab.loadBuiltinIR(0, x);
                cab.loadBuiltinIR(1, y);
                cab.prepare(hostRate, 512);
                double sr = 0.0;
                const auto r = alignCab(cab, sr);
                const double before = cabEnergyDb(cab, hostRate, none), after = cabEnergyDb(cab, hostRate, r);
                applied += r[1].apply ? 1 : 0;
                ok = ok && r[1].apply != untouched(r) && after > before - 0.05;
                all += " " + std::to_string(x) + std::to_string(y) + (r[1].apply ? " lag " : " kept, lag ") + num(r[1].lagSamples) + " r " + num(r[1].correlation)
                       + " ratio " + num(r[1].peakRatio) + " gain " + num(after - before) + " dB;";
            }
        check(ok, "built-in pairs: the sum is not quieter" + at, std::to_string(applied) + "/6 applied;" + all);
    }
}

} // namespace

int main() {
    for (double sr : kRates) {
        knownShifts(sr);
        unlikeCabinets(sr);
        doubtful(sr);
        sixSlots(sr);
    }
    stereo();
    for (double sr : kRates)
        throughDualCab(sr);
    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
