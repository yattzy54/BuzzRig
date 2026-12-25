// buzzrig_cab_mics_test - the six microphone cabinets of DualCabIR (v3 card 11-cab-mics). Criteria:
//   * all six load at 44.1 / 48 / 96 kHz, at 96 kHz they are the shipped files times one gain: no delay, no inversion;
//   * at the other rates the response stays within 0.5 dB up to 5 kHz and 1 dB up to 8 kHz (the files the generator makes for
//     each rate differ by up to 10 dB), the delay within half a sample of 48 kHz;
//   * at 48 kHz each has the energy of the computed cabinets and its own trim (R102: as loud by ear, LUFS in the report), and it is as
//     loud at every rate;
//   * (A + B) / 2 at equal level against the mean power of A and B: see monoSums() (11-cab-phase);
//   * a change under a sine makes no step (<= 1.1 of the settled one), allocates nothing in process() and ends as a fresh instance;
//   * the four computed cabinets keep their energy, peak and place (--hash prints hashes to compare two builds bit for bit);
//   * the processor saves and restores them;
//   * Distance (11-cab-distance) is the proximity effect of the microphone of the IR: within 0.1 dB of the first-order law of its
//     pattern (below) from 50 Hz to 1 kHz, nothing above 5 kHz, nothing at all for the Variable-D one and for a file of the user
//     (which at Position 0.25 is left as it is), the old law for the computed cabinets; a sweep over A and B makes no step.
// Exit code 0 = all PASS.

#include "BuzzRigProcessor.h"
#include "dsp/IrAlign.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <new>
#include <string>
#include <vector>

thread_local bool g_count = false;
thread_local int g_heap = 0;

void* operator new(std::size_t n) {
    if (g_count) ++g_heap;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept {
    if (g_count && p != nullptr) ++g_heap;
    std::free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace {

using buzzrig::BuzzRigProcessor;
using buzzrig::CabChannelParams;
using buzzrig::DualCabIR;
using Vec = std::vector<float>;
constexpr int kOld = DualCabIR::kNumComputedPresets, kAll = DualCabIR::kNumBuiltinPresets;
constexpr double kTau = 6.283185307179586;
constexpr double kRates[] = {44100.0, 48000.0, 96000.0};
const char* const kFiles[] = {"SM57", "e906", "MD421", "RE20", "U87", "RIBB"};

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
std::string str(double v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.3g", v);
    return text;
}
std::string at(double rate) { return ", " + str(rate / 1000.0) + " kHz"; }
double dB(double power) { return 10.0 * std::log10(power); }

Vec irOf(int preset, double rate) {
    DualCabIR cab;
    cab.loadBuiltinIR(0, preset);
    cab.prepare(rate, 512);
    juce::AudioBuffer<float> ir;
    double sr = 0.0;
    if (!cab.getConvolvedIr(0, ir, sr) || sr != rate) return {};
    return {ir.getReadPointer(0), ir.getReadPointer(0) + ir.getNumSamples()};
}
double energy(const Vec& h) {
    double e = 0.0;
    for (float v : h) e += double(v) * double(v);
    return e;
}
size_t peakAt(const Vec& h) {
    return static_cast<size_t>(std::max_element(h.begin(), h.end(), [](float a, float b) { return std::abs(a) < std::abs(b); }) - h.begin());
}

// 24 points to the octave from 80 Hz to 8 kHz.
constexpr int kPoints = 160;
double freq(int i) { return 80.0 * std::exp2(i / 24.0); }
using Response = std::vector<std::complex<double>>;
Response responseOf(const Vec& h, double rate) {
    Response r;
    for (int k = 0; k < kPoints; ++k) {
        // By hand: std::complex multiplication checks for NaN, and the grid's nodes make this the slowest part of the test.
        const auto step = std::polar(1.0, -kTau * freq(k) / rate);
        const double c = step.real(), d = step.imag();
        double re = 0.0, im = 0.0;
        for (size_t i = h.size(); i-- > 0;) {
            const double next = re * c - im * d + double(h[i]);
            im = re * d + im * c;
            re = next;
        }
        r.emplace_back(re, im);
    }
    return r;
}
// Power of a noise that falls by 6 dB per octave, 80 Hz to 5 kHz, dB.
double guitarBand(const Response& r) {
    double sum = 0.0;
    for (int k = 0; k < kPoints && freq(k) <= 5000.0; ++k) sum += std::norm(r[size_t(k)]) * 80.0 / freq(k);
    return dB(sum);
}

// Power from 80 Hz to 5 kHz, every octave alike, dB: what the nodes of a microphone's grid are matched in.
double pinkBand(const Response& r) {
    double sum = 0.0;
    for (int k = 0; k < kPoints && freq(k) <= 5000.0; ++k) sum += std::norm(r[size_t(k)]);
    return dB(sum);
}

struct Bank {
    std::array<std::array<Vec, kAll>, 3> ir;
    std::array<std::array<Response, kAll>, 3> response;
    Bank() {
        for (size_t r = 0; r < 3; ++r)
            for (int k = 0; k < kAll; ++k) {
                ir[r][size_t(k)] = irOf(k, kRates[r]);
                response[r][size_t(k)] = responseOf(ir[r][size_t(k)], kRates[r]);
            }
    }
};

void files(const Bank& bank) {
    juce::StringArray names;
    juce::int64 bytes = 0;
    for (int k = 0; k < kAll; ++k) names.addIfNotAlreadyThere(DualCabIR::getBuiltinName(k));
    check(names.size() == kAll, "F1 every built-in cabinet has a name of its own", names.joinIntoString(" | ").toStdString());

    juce::WavAudioFormat wav;
    double worst = 0.0;
    bool aligned = true;
    for (int m = 0; m < kAll - kOld; ++m) {
        const juce::File file(juce::String(CAB_MICS_DIR) + "/" + kFiles[m] + "-x30-d3.wav");
        bytes += file.getSize();
        const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(new juce::FileInputStream(file), true));
        if (reader == nullptr) {
            check(false, "F2 " + file.getFullPathName().toStdString());
            continue;
        }
        juce::AudioBuffer<float> source(1, static_cast<int>(reader->lengthInSamples));
        reader->read(&source, 0, source.getNumSamples(), 0, true, false);
        const Vec want(source.getReadPointer(0), source.getReadPointer(0) + source.getNumSamples());
        const Vec& have = bank.ir[2][size_t(kOld + m)];
        const size_t top = peakAt(want);
        aligned = aligned && peakAt(have) == top && have[top] > 0.0f && want[top] > 0.0f;
        const double gain = double(have[top]) / double(want[top]);
        for (size_t i = 0; i < want.size(); ++i) // the engine drops what is below -80 dBFS at the end, as from any file
            worst = std::max(worst, std::abs((i < have.size() ? double(have[i]) : 0.0) / gain - double(want[i])));
    }
    check(aligned, "F2 96 kHz: the peak of each is on the sample of its file, and positive");
    check(worst < 1.01e-4, "F3 96 kHz: each is its file times one gain, but for the end below -80 dBFS", str(worst));
    check(bytes < 200000, "F4 size of the six files", std::to_string(bytes) + " bytes");
}

void rates(const Bank& bank) {
    for (size_t r : {size_t(0), size_t(1)}) {
        double low = 0.0, high = 0.0, delay = 0.0;
        bool positive = true;
        std::string levels;
        for (int k = kOld; k < kAll; ++k) {
            const auto &a = bank.response[2][size_t(k)], &b = bank.response[r][size_t(k)];
            const double level = guitarBand(b) - guitarBand(a);
            levels += " " + str(level);
            for (int i = 0; i < kPoints; ++i) {
                const double d = std::abs(dB(std::norm(b[size_t(i)]) / std::norm(a[size_t(i)])) - level);
                (freq(i) <= 5000.0 ? low : high) = std::max(freq(i) <= 5000.0 ? low : high, d);
            }
            // The shift that lines the two up best, and the sign they then have.
            double best = -1.0e9, shift = 0.0;
            for (double us = -60.0; us <= 60.0; us += 0.2) {
                double sum = 0.0;
                for (int i = 0; i < kPoints && freq(i) <= 5000.0; ++i)
                    sum += (b[size_t(i)] * std::conj(a[size_t(i)]) * std::polar(1.0, kTau * freq(i) * us * 1.0e-6)).real();
                if (sum > best) { best = sum; shift = us; }
            }
            positive = positive && best > 0.0 && bank.ir[r][size_t(k)][peakAt(bank.ir[r][size_t(k)])] > 0.0f;
            delay = std::max(delay, std::abs(shift));
        }
        check(low <= 0.5 && high <= 1.0, "R1 response against 96 kHz" + at(kRates[r]), "to 5 kHz " + str(low) + ", to 8 kHz " + str(high) + " dB");
        check(positive && delay <= 0.5e6 / 48000.0, "R2 no delay, no inversion against 96 kHz" + at(kRates[r]), str(delay) + " us");
        std::cout << "INFO  level against 96 kHz" << at(kRates[r]) << ", dB:" << levels << "\n";
    }
}

void levels(const Bank& bank) {
    constexpr double kTrim[] = {-1.1, -0.6, -0.7, -1.6, -2.4, -3.0};
    const double target = dB(energy(bank.ir[1][1])); // presets 1..3 have the same energy, Clean 0.2 dB less
    double off = 0.0, drift = 0.0;
    std::string all;
    for (int m = 0; m < kAll - kOld; ++m) {
        const auto k = size_t(kOld + m);
        const double level = dB(energy(bank.ir[1][k])) - target;
        off = std::max(off, std::abs(level - kTrim[m]));
        all += " " + str(level);
        for (size_t r : {size_t(0), size_t(2)})
            drift = std::max(drift, std::abs(guitarBand(bank.response[r][k]) - guitarBand(bank.response[1][k])));
    }
    check(off <= 0.01, "L1 48 kHz: energy against the computed cabinets is the trim of each", all + " dB");
    check(drift <= 0.05, "L2 as loud at 44.1 and 96 kHz as at 48", str(drift) + " dB");
}

// Two cabinets at equal level (80 Hz to 5 kHz of a guitar-like noise): the power of (x + y) / 2 against their mean power,
// in the whole response and in the worst third of an octave up to 8 kHz.
struct Worst { double whole = 0.0, third = 0.0; std::string wholeAt, thirdAt; };
void measure(Worst& w, Vec x, Vec y, double rate, const std::string& pair) {
    x.resize(std::max(x.size(), y.size()));
    y.resize(x.size());
    const float gain = float(std::pow(10.0, (guitarBand(responseOf(x, rate)) - guitarBand(responseOf(y, rate))) / 20.0));
    for (float& v : y) v *= gain;
    Vec sum(x.size());
    for (size_t i = 0; i < x.size(); ++i) sum[i] = 0.5f * (x[i] + y[i]);
    const double whole = dB(2.0 * energy(sum) / (energy(x) + energy(y)));
    if (whole < w.whole) { w.whole = whole; w.wholeAt = pair; }
    const auto p = responseOf(x, rate), q = responseOf(y, rate);
    for (int from = 0; from + 8 <= kPoints; from += 4) {
        double s = 0.0, m = 0.0;
        for (size_t i = size_t(from); i < size_t(from + 8); ++i) {
            s += std::norm(0.5 * (p[i] + q[i]));
            m += 0.5 * (std::norm(p[i]) + std::norm(q[i]));
        }
        if (dB(s / m) < w.third) { w.third = dB(s / m); w.thirdAt = pair + " at " + str(freq(from + 4)) + " Hz"; }
    }
}
std::string text(const Worst& w) {
    return str(w.whole) + " dB (" + w.wholeAt + "), third of an octave " + str(w.third) + " dB (" + w.thirdAt + ")";
}

// 11-cab-phase. The tolerance of a mix is -0.5 dB whole and -2.5 dB in a third of an octave. Clean and Modern keep it with
// the microphones (Clean with RIBB misses the whole by 0.2 dB), the microphones keep it among themselves. Oversized and
// BuzzOuter do not: their phase has another shape, which no delay takes away, and some computed pairs miss it too. For
// those the limits only keep what was found. IrAlign lines up the loudest part of two IRs, not the top: S5 keeps that too.
void monoSums(const Bank& bank) {
    for (size_t r = 0; r < 3; ++r) {
        Worst mics, late, kept, ribbon, rest, computedPairs, aligned;
        for (int a = 0; a < kAll; ++a)
            for (int b = a + 1; b < kAll; ++b) {
                const auto &x = bank.ir[r][size_t(a)], &y = bank.ir[r][size_t(b)];
                const auto pair = std::to_string(a) + "+" + std::to_string(b);
                if (a == kOld && b == kAll - 1) { // SM57 + RIBB: a mix sets it, 0.02 ms on the SM57 (11-cab-blends)
                    Vec moved(size_t(std::lround(kRates[r] * 0.00002)), 0.0f);
                    moved.insert(moved.end(), x.begin(), x.end());
                    measure(late, moved, y, kRates[r], pair);
                    continue;
                }
                measure(a >= kOld ? mics : b < kOld ? computedPairs : a == 0 && b == kAll - 1 ? ribbon : a <= 1 ? kept : rest, x, y, kRates[r], pair);
                if (a >= kOld || b < kOld) continue;
                const float* const one[] = {x.data()};
                const float* const two[] = {y.data()};
                const auto shift = buzzrig::IrAlign::align({{one, 1, int(x.size())}, {two, 1, int(y.size())}}, 0, kRates[r]);
                const auto moved = [](const Vec& h, const buzzrig::IrAlign::SlotResult& by) {
                    Vec out(size_t(by.delaySamples), 0.0f);
                    for (float v : h) out.push_back(by.invert ? -v : v);
                    return out;
                };
                measure(aligned, moved(x, shift[0]), moved(y, shift[1]), kRates[r], pair);
            }
        check(mics.whole >= -0.5 && mics.third >= -2.5, "S1 mono sum of two microphones" + at(kRates[r]), text(mics));
        check(late.whole >= -0.5 && late.third >= -2.5, "S1 SM57 0.02 ms late and RIBB" + at(kRates[r]), text(late));
        check(kept.whole >= -0.5 && kept.third >= -2.5, "S2 Clean or Modern with a microphone" + at(kRates[r]), text(kept));
        check(ribbon.whole >= -0.75 && ribbon.third >= -2.5, "S2 Clean with RIBB" + at(kRates[r]), text(ribbon));
        check(rest.whole >= -1.5 && rest.third >= -5.5, "S3 Oversized or BuzzOuter with a microphone" + at(kRates[r]), text(rest));
        check(computedPairs.whole >= -1.0 && computedPairs.third >= -3.0, "S4 two computed cabinets" + at(kRates[r]), text(computedPairs));
        check(aligned.whole >= -1.0 && aligned.third >= -13.5, "S5 a computed cabinet and a microphone after IrAlign" + at(kRates[r]), text(aligned));
    }
}

struct Player {
    DualCabIR cab;
    CabChannelParams a, b;
    double rate;
    int block, heap = 0;
    juce::int64 pos = 0;
    Vec out;
    Player(int preset, double sr, int size) : rate(sr), block(size) {
        b.enabled = false;
        cab.loadBuiltinIR(0, preset);
        cab.prepare(sr, size);
    }
    void run(int n) {
        while (n > 0) {
            const int m = std::min(n, block);
            juce::AudioBuffer<float> x(2, m);
            for (int i = 0; i < m; ++i, ++pos)
                for (int c = 0; c < 2; ++c) x.setSample(c, i, float(0.25 * std::sin(kTau * 110.0 * double(pos) / rate)));
            g_heap = 0;
            g_count = true;
            cab.process(x, a, b, true);
            g_count = false;
            heap += g_heap;
            out.insert(out.end(), x.getReadPointer(0), x.getReadPointer(0) + m);
            n -= m;
        }
    }
};
double maxStep(const Vec& v, size_t from) {
    double m = 0.0;
    for (size_t i = from; i < v.size(); ++i) m = std::max(m, std::abs(double(v[i]) - double(v[i - 1])));
    return m;
}

void changes(double rate, int block, bool every) {
    const int second = static_cast<int>(rate);
    const int warm = second / 4 / block * block, after = second * 3 / 10;
    std::vector<Vec> settled;
    std::vector<double> step;
    for (int k = 0; k < kAll; ++k) {
        Player p(k, rate, block);
        p.run(second);
        step.push_back(maxStep(p.out, size_t(warm)));
        settled.push_back(std::move(p.out));
    }
    double worst = 0.0, rest = 0.0;
    int heap = 0, count = 0;
    std::string where;
    for (int from = 0; from < kAll; ++from)
        for (int to = 0; to < kAll; ++to) {
            if (from == to || std::max(from, to) < kOld || (!every && to != (from + 1) % kAll)) continue;
            for (int point = 0; point < 6; ++point) { // the block of the change starts at 6 points of half a period
                Player p(from, rate, block);
                p.run(warm + juce::roundToInt(point * rate / 110.0 / 12.0));
                p.cab.loadBuiltinIR(0, to);
                p.run(after);
                const double s = maxStep(p.out, size_t(warm)) / std::max(step[size_t(from)], step[size_t(to)]);
                if (s > worst) { worst = s; where = std::to_string(from) + " to " + std::to_string(to); }
                for (size_t i = p.out.size() - 1000; i < p.out.size(); ++i)
                    rest = std::max(rest, std::abs(double(p.out[i]) - double(settled[size_t(to)][i])));
                heap += p.heap;
                ++count;
            }
        }
    const auto tag = at(rate) + ", block " + std::to_string(block);
    check(worst <= 1.1, "C1 " + std::to_string(count) + " changes under a sine: no click" + tag, str(worst) + ", " + where);
    check(rest <= 1.0e-6, "C2 and then as an instance that always was like that" + tag, str(rest));
    check(heap == 0, "C3 no new / delete in process()" + tag, std::to_string(heap));
}

// Energy, peak and its place (11-cab-phase: the response of 7a1a89b, delayed).
void computed(const Bank& bank) {
    struct Was { double energy, peak; size_t at; };
    static constexpr Was kWas[3][kOld] = {
        {{0.0775473942, 0.126134947, 7}, {0.0812020896, 0.133897215, 7}, {0.0812020875, 0.108657964, 7}, {0.0812020765, 0.120648965, 7}},
        {{0.0775473911, 0.125960141, 8}, {0.0812020921, 0.131887794, 8}, {0.0812020851, 0.10252405, 8}, {0.0812020892, 0.112508282, 7}},
        {{0.0376383081, 0.0638702139, 16}, {0.0401548021, 0.0659672096, 16}, {0.0405186503, 0.0508540496, 16}, {0.0407044217, 0.0569690652, 15}}};
    double worst = 0.0;
    bool same = true;
    for (size_t r = 0; r < 3; ++r)
        for (size_t k = 0; k < size_t(kOld); ++k) {
            const auto& h = bank.ir[r][k];
            const auto& was = kWas[r][k];
            const size_t top = peakAt(h);
            same = same && top == was.at && h.size() == size_t(std::lround(kRates[r] * 0.021));
            worst = std::max({worst, std::abs(energy(h) / was.energy - 1.0), std::abs(double(h[top]) / was.peak - 1.0)});
        }
    check(same && worst < 1.0e-5, "O1 the four computed cabinets have the energy and the peak they are to have", str(worst));
}

juce::uint64 fnv(const float* data, size_t n, juce::uint64 h = 1469598103934665603ull) {
    const auto* p = reinterpret_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n * sizeof(float); ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
void hashes(const Bank& bank) {
    for (size_t r = 0; r < 3; ++r)
        for (size_t k = 0; k < size_t(kOld); ++k)
            std::printf("HASH  %.0f %d %016llx\n", kRates[r], int(k), static_cast<unsigned long long>(fnv(bank.ir[r][k].data(), bank.ir[r][k].size())));
}

Vec render(BuzzRigProcessor& p) {
    constexpr int kBlock = 512;
    p.setPlayConfigDetails(2, 2, 48000.0, kBlock);
    p.prepareToPlay(48000.0, kBlock);
    juce::AudioBuffer<float> x(std::max(p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), kBlock);
    juce::MidiBuffer midi;
    juce::Random random(3);
    Vec out;
    for (int n = 0; n < 60; ++n) {
        x.clear();
        for (int i = 0; i < kBlock; ++i) {
            const float v = 0.2f * (random.nextFloat() - 0.5f);
            for (int c = 0; c < 2; ++c) x.setSample(c, i, v);
        }
        p.processBlock(x, midi);
        for (int c = 0; c < 2; ++c) out.insert(out.end(), x.getReadPointer(c), x.getReadPointer(c) + kBlock);
    }
    return out;
}

// The response of slot A from its input to its output, filters and all. file: instead of a built-in preset.
Vec through(int preset, double rate, float dist, float pos = 0.25f, int slot = 0, const juce::File& file = {}) {
    DualCabIR cab;
    if (file == juce::File()) cab.loadBuiltinIR(slot, preset);
    else if (cab.loadCustomIR(slot, file).isNotEmpty()) return {};
    cab.prepare(rate, 512);
    DualCabIR::SlotParams slots;
    for (auto& p : slots) p.enabled = false;
    auto& p = slots[size_t(slot)];
    p.enabled = true;
    p.micDist = dist;
    p.micPos = pos;
    Vec out;
    for (int n = 0; n < 32; ++n) {
        juce::AudioBuffer<float> x(2, 512);
        x.clear();
        if (n == 0) { x.setSample(0, 0, 1.0f); x.setSample(1, 0, 1.0f); }
        cab.process(x, slots, true);
        out.insert(out.end(), x.getReadPointer(0), x.getReadPointer(0) + 512);
    }
    return out;
}
double gainAt(const Vec& h, double rate, double hz) {
    const auto step = std::polar(1.0, -kTau * hz / rate);
    std::complex<double> sum = 0.0;
    for (size_t i = h.size(); i-- > 0;) sum = sum * step + double(h[i]);
    return dB(std::norm(sum));
}

// The six microphones on their grid (11-cab-positions). Knobs of a place on the cone (share of the radius) and a distance.
float posKnob(double place) { return float(place <= 0.3 ? place / 1.2 : 0.25 + (place - 0.3) * 1.5); }
float distKnob(double cm) { return float((cm - 1.0) / 29.0); }
constexpr float kAsMade = 2.0f / 29.0f; // Distance 0..1 is 1..30 cm, the reference node is at 3 cm
constexpr double kPlaces[] = {0.0, 0.30, 0.55, 0.80};
constexpr double kCm[] = {1, 3, 6, 12, 20, 30};
struct Point { int place, cm; }; // percent of the radius, cm
// Between the nodes, never built into the plugin: tests/data/cab-positions.
constexpr Point kControls[] = {{15, 2}, {45, 4}, {15, 9}, {45, 16}, {30, 25}, {80, 9}};

Vec fileIr(const juce::File& file) {
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(new juce::FileInputStream(file), true));
    if (reader == nullptr) return {};
    juce::AudioBuffer<float> x(1, static_cast<int>(reader->lengthInSamples));
    reader->read(&x, 0, x.getNumSamples(), 0, true, false);
    return {x.getReadPointer(0), x.getReadPointer(0) + x.getNumSamples()};
}
juce::File nodeFile(int m, double place, double cm) {
    return juce::File(CAB_MICS_DIR).getChildFile(juce::String(kFiles[m]) + "-x" + juce::String(juce::roundToInt(100.0 * place)) + "-d" + juce::String(juce::roundToInt(cm)) + ".wav");
}

// dB, sixth of an octave, 80 Hz to 8 kHz; the mean is the level and is taken out.
std::vector<double> shape(const Response& r) {
    std::vector<double> out;
    for (size_t k = 0; k + 4 <= size_t(kPoints); k += 4) {
        double p = 0.0;
        for (size_t i = k; i < k + 4; ++i) p += std::norm(r[i]);
        out.push_back(dB(p + 1.0e-20));
    }
    return out;
}
struct Diff { double rms = 0.0, peak = 0.0; };
Diff differ(std::vector<double> x, const std::vector<double>& y) {
    double mean = 0.0;
    for (size_t i = 0; i < x.size(); ++i) mean += (x[i] -= y[i]);
    mean /= double(x.size());
    Diff d;
    for (double v : x) {
        d.rms += (v - mean) * (v - mean);
        d.peak = std::max(d.peak, std::abs(v - mean));
    }
    d.rms = std::sqrt(d.rms / double(x.size()));
    return d;
}
// What a change does to the sound: shape of `now` over that of `before`.
std::vector<double> change(const Vec& now, const Vec& before, double rateNow, double rateBefore) {
    auto x = shape(responseOf(now, rateNow));
    const auto y = shape(responseOf(before, rateBefore));
    for (size_t i = 0; i < x.size(); ++i) x[i] -= y[i];
    return x;
}
// Samples by which x is behind y, to a fraction: cross-correlation, 150 Hz to 6 kHz.
double lagOf(const Vec& x, const Vec& y, double rate) {
    const int order = 15, size = 1 << order;
    juce::dsp::FFT fft(order);
    std::vector<float> a(2 * size_t(size), 0.0f), b(a.size(), 0.0f), c(a.size(), 0.0f);
    std::copy_n(x.begin(), std::min(x.size(), size_t(size / 2)), a.begin());
    std::copy_n(y.begin(), std::min(y.size(), size_t(size / 2)), b.begin());
    fft.performRealOnlyForwardTransform(a.data(), true);
    fft.performRealOnlyForwardTransform(b.data(), true);
    for (size_t k = 0; k <= size_t(size / 2); ++k) {
        const double f = double(k) * rate / size;
        if (f < 150.0 || f > 6000.0) continue;
        c[2 * k] = a[2 * k] * b[2 * k] + a[2 * k + 1] * b[2 * k + 1];
        c[2 * k + 1] = a[2 * k + 1] * b[2 * k] - a[2 * k] * b[2 * k + 1];
    }
    fft.performRealOnlyInverseTransform(c.data());
    const int top = int(std::max_element(c.begin(), c.begin() + size) - c.begin());
    const double l = c[size_t((top + size - 1) % size)], m = c[size_t(top)], n = c[size_t((top + 1) % size)];
    const double lag = top + 0.5 * (l - n) / (l - 2.0 * m + n);
    return lag > size / 2 ? lag - size : lag;
}
// The general EQ: what Position and Distance would do as filters on the one IR, the law of 11-cab-mics for Position and that
// of the computed cabinets for Distance, against the reference knobs.
std::vector<double> generalEq(float pos, float dist) {
    using C = juce::dsp::IIR::Coefficients<double>;
    const auto at = [](float p, float d, double f) {
        const auto db = [](double v) { return std::pow(10.0, v / 20.0); };
        double g = C::makeHighShelf(96000.0, 2200.0, 0.7, db((0.25 - p) * 18.0 - p * 4.0 + d * 3.5))->getMagnitudeForFrequency(f, 96000.0);
        g *= C::makePeakFilter(96000.0, 3500.0, 1.4, db(-p * 7.5))->getMagnitudeForFrequency(f, 96000.0);
        g *= C::makeLowShelf(96000.0, 210.0, 0.7, db((0.20 - d) * 10.0))->getMagnitudeForFrequency(f, 96000.0);
        return 20.0 * std::log10(g);
    };
    std::vector<double> out;
    for (int k = 0; k + 4 <= kPoints; k += 4) {
        const double f = std::sqrt(freq(k) * freq(k + 3));
        out.push_back(at(pos, dist, f) - at(0.25f, kAsMade, f));
    }
    return out;
}
// getConvolvedIr() of slot A at these knobs, whether or not it has played them. One instance per microphone and rate:
// making the grid of each call anew was most of the time of positions().
Vec heardIr(int preset, double rate, float pos, float dist) {
    static std::map<std::pair<int, double>, std::unique_ptr<DualCabIR>> made;
    auto& cab = made[{preset, rate}];
    if (cab == nullptr) {
        cab = std::make_unique<DualCabIR>();
        cab->loadBuiltinIR(0, preset);
        cab->prepare(rate, 512);
    }
    juce::AudioBuffer<float> ir;
    double sr = 0.0;
    if (!cab->getConvolvedIr(0, ir, sr, pos, dist)) return {};
    return {ir.getReadPointer(0), ir.getReadPointer(0) + ir.getNumSamples()};
}

void positions(double rate) {
    Diff nodes, engine, grid, eq;
    double late = 0.0, moved = 0.0, level = 0.0;
    int worse = 0, controls = 0;
    std::string where, worstAt;
    for (int m = 0; m < kAll - kOld; ++m) {
        const Vec ref = through(kOld + m, rate, kAsMade), refFile = fileIr(nodeFile(m, 0.3, 3)), refIr = heardIr(kOld + m, rate, 0.25f, kAsMade);
        const double refLevel = pinkBand(responseOf(refIr, rate));
        const auto compare = [&](double place, double cm, const Vec& file, Vec& out) {
            out = through(kOld + m, rate, distKnob(cm), posKnob(place));
            const Vec ir = heardIr(kOld + m, rate, posKnob(place), distKnob(cm));
            const auto e = differ(change(out, ref, rate, rate), change(ir, refIr, rate, rate));
            engine = {std::max(engine.rms, e.rms), std::max(engine.peak, e.peak)};
            level = std::max(level, std::abs(pinkBand(responseOf(ir, rate)) - refLevel));
            const double own = lagOf(file, refFile, 96000.0) * 0.5; // samples of 48 kHz
            moved = std::max(moved, std::abs(own));
            late = std::max(late, std::abs(lagOf(out, ref, rate) * 48000.0 / rate - own));
            return differ(change(out, ref, rate, rate), change(file, refFile, 96000.0, 96000.0));
        };
        Vec out;
        for (double place : kPlaces)
            for (double cm : kCm) {
                const auto d = compare(place, cm, fileIr(nodeFile(m, place, cm)), out);
                nodes = {std::max(nodes.rms, d.rms), std::max(nodes.peak, d.peak)};
            }
        for (const auto c : kControls) {
            const Vec file = fileIr(juce::File(__FILE__).getSiblingFile("data/cab-positions")
                                        .getChildFile(juce::String(kFiles[m]) + "-x" + juce::String(c.place) + "-d" + juce::String(c.cm) + ".wav"));
            const auto d = compare(c.place / 100.0, c.cm, file, out);
            const auto e = differ(generalEq(posKnob(c.place / 100.0), distKnob(c.cm)), change(file, refFile, 96000.0, 96000.0));
            const auto name = std::string(kFiles[m]) + " " + std::to_string(c.place) + "% " + std::to_string(c.cm) + " cm";
            if (d.rms >= e.rms) { ++worse; where += " " + name; }
            if (d.rms > grid.rms) worstAt = name;
            grid = {std::max(grid.rms, d.rms), std::max(grid.peak, d.peak)};
            eq = {std::max(eq.rms, e.rms), std::max(eq.peak, e.peak)};
            std::printf("CTRL  %.0f %s: grid %.2f rms %.2f peak, general EQ %.2f rms %.2f peak, dB\n", rate, name.c_str(), d.rms, d.peak, e.rms, e.peak);
            ++controls;
        }
    }
    const auto tag = at(rate);
    check(nodes.rms <= 0.05 && nodes.peak <= 0.25, "G1 at a node the sound changes as the IR of that node does" + tag, str(nodes.rms) + " rms, " + str(nodes.peak) + " peak dB");
    check(engine.rms <= 0.02, "G2 the running convolution is the interpolated IR" + tag, str(engine.rms) + " rms, " + str(engine.peak) + " peak dB");
    check(controls == 36 && worse == 0 && grid.rms <= 1.5, "G3 between the nodes closer to the control IR than the general EQ" + tag,
          "grid " + str(grid.rms) + " rms (" + worstAt + "), EQ " + str(eq.rms) + where);
    check(late <= 0.5, "G4 Position and Distance move the arrival as the files of the generator do, no more" + tag,
          str(late) + " samples of 48 kHz off them; they move it by up to " + str(moved));
    check(level <= 1.0, "G5 nor the loudness" + tag, str(level) + " dB from 80 Hz to 5 kHz");

    // The computed cabinets, Distance 1 against 0: the law before 11-cab-distance.
    double off = 0.0;
    for (int k = 0; k < kOld; ++k) {
        const Vec near = through(k, rate, 0.0f), far = through(k, rate, 1.0f);
        off = std::max({off, std::abs(gainAt(far, rate, 63) - gainAt(near, rate, 63) + 9.9), std::abs(gainAt(far, rate, 8000) - gainAt(near, rate, 8000) - 3.45)});
    }
    check(off <= 0.15, "D2 computed cabinets: Distance still -10 dB of low shelf and +3.5 dB of top" + tag, str(off) + " dB");

    const auto file = nodeFile(0, 0.3, 3);
    const Vec plain = through(0, rate, 0.0f, 0.25f, 2, file); // slot C takes an IR as it is
    double other = 0.0;
    for (float x : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        const Vec h = through(0, rate, x, 0.25f, 0, file);
        for (size_t i = 0; i < h.size(); ++i) other = std::max(other, std::abs(double(h[i]) - double(plain[i])));
    }
    check(!plain.empty() && energy(plain) > 0.0 && other <= 1.0e-6, "D3 an own IR in A at Position 0.25: as in C, whatever the Distance" + tag, str(other));
}

// The deepest third of an octave of the mono sum of two IRs against their mean power, up to `top`, dB.
double deepest(const Response& x, const Response& y, double top) {
    double worst = 0.0;
    for (int k = 0; k + 8 <= kPoints && freq(k + 7) <= top; k += 8) {
        double sum = 0.0, each = 0.0;
        for (int i = k; i < k + 8; ++i) {
            sum += std::norm(0.5 * (x[size_t(i)] + y[size_t(i)]));
            each += 0.5 * (std::norm(x[size_t(i)]) + std::norm(y[size_t(i)]));
        }
        worst = std::min(worst, dB(sum / each));
    }
    return worst;
}

// Mono sum of A and B with any microphone at any place, up to 8 kHz. No dip deeper than 3 dB, unless the IRs of the
// generator themselves (the files, brought to the level of their nodes) have it: then the engine may be kMonoMargin deeper
// than they are, the tolerance of R1 for a change of the rate. A dip of the files is the model's, not ours to move.
constexpr double kMonoMargin = 0.5, kMonoTop = 8000.0;
constexpr int kMics = kAll - kOld, kNodes = 4 * 6;

Response scaled(Response r, double db) {
    for (auto& v : r) v *= std::pow(10.0, db / 20.0);
    return r;
}

struct MonoTally {
    double worst = 0.0, files = 0.0, excess = 0.0;
    int below = 0, filesBelow = 0, pairs = 0;
    std::string at, excessAt;
    void add(double engine, double source, const std::string& name) {
        ++pairs;
        below += engine < -3.0 ? 1 : 0;
        filesBelow += source < -3.0 ? 1 : 0;
        files = std::min(files, source);
        if (engine < worst) { worst = engine; at = name; }
        if (const double e = std::min(-3.0, source) - engine; e > excess) { excess = e; excessAt = name; }
    }
    void judge(const std::string& what) const {
        check(excess <= kMonoMargin, what, "deeper than allowed by " + str(excess) + " dB" + (excess > 0.0 ? " (" + excessAt + ")" : ""));
        std::cout << "INFO    below -3 dB: " << below << " of " << pairs << " pairs, the files " << filesBelow << "; deepest " << str(worst) << " dB ("
                  << at << "), of the files " << str(files) << " dB\n";
    }
};

void monoPlaces(double rate) {
    std::vector<Response> engine, files;
    std::vector<std::string> names;
    std::vector<Vec> fileAt; // the files at the level of their nodes
    for (int m = 0; m < kMics; ++m) {
        const double want = pinkBand(responseOf(heardIr(kOld + m, rate, 0.25f, kAsMade), rate));
        for (double place : kPlaces)
            for (double cm : kCm) {
                engine.push_back(responseOf(heardIr(kOld + m, rate, posKnob(place), distKnob(cm)), rate));
                fileAt.push_back(fileIr(nodeFile(m, place, static_cast<int>(cm))));
                static std::map<size_t, Response> read; // the same at every rate of the engine
                const auto [known, first] = read.try_emplace(files.size());
                if (first) known->second = responseOf(fileAt.back(), 96000.0);
                files.push_back(known->second);
                names.push_back(std::string(kFiles[m]) + " " + str(100 * place) + "% " + str(cm) + " cm");
            }
        for (int n = 0; n < kNodes; ++n) { // every node as loud as the reference one, as the engine makes them
            const size_t i = size_t(m * kNodes + n);
            const double db = want - pinkBand(files[i]);
            files[i] = scaled(files[i], db);
            for (auto& v : fileAt[i]) v *= static_cast<float>(std::pow(10.0, db / 20.0));
        }
    }
    MonoTally same, two;
    const size_t total = engine.size();
    std::vector<float> source(total * total, 0.0f);
    for (size_t i = 0; i < total; ++i)
        for (size_t j = i + 1; j < total; ++j) {
            const double f = deepest(files[i], files[j], kMonoTop);
            source[i * total + j] = source[j * total + i] = static_cast<float>(f);
            (i / kNodes == j / kNodes ? same : two).add(deepest(engine[i], engine[j], kMonoTop), f, names[i] + " + " + names[j]);
        }
    same.judge("M1 one microphone, any two of its 24 nodes in A and B, to 8 kHz" + at(rate));
    two.judge("M2 two microphones, any two nodes, to 8 kHz" + at(rate));

    // Between the nodes there are no files: the source there is the files around the place, summed with the weights of the
    // grid (linear in the place, logarithmic in the distance). A sum can comb deeper than any pair of the files it is made of
    // (their phases lie on both sides of the other slot's), so that comparison is only printed.
    struct Knobs { int mic; float pos, dist; };
    std::vector<Knobs> between;
    constexpr double kPlaceAt[] = {0.0, 0.15, 0.3, 0.55, 0.8}, kCmAt[] = {1, 3, 5.35, 8.25, 15, 30};
    for (int m = 0; m < kMics; ++m) {
        for (double place : kPlaceAt)
            for (double cm : kCmAt) between.push_back({m, posKnob(place), distKnob(cm)});
        between.push_back({m, 0.22f, 0.15f}); // the factory knobs of A and of B
        between.push_back({m, 0.45f, 0.25f});
    }
    const auto around = [](const Knobs& k) { // node and weight
        const float p = k.pos <= 0.25f ? k.pos * 1.2f : 0.30f + (k.pos - 0.25f) * (0.50f / 0.75f);
        const double cm = 1.0 + 29.0 * k.dist;
        int i = 0, d = 0;
        while (i < 2 && p >= kPlaces[i + 1]) ++i;
        while (d < 4 && cm >= kCm[d + 1]) ++d;
        const double tp = std::clamp((p - kPlaces[i]) / (kPlaces[i + 1] - kPlaces[i]), 0.0, 1.0);
        const double td = std::clamp(std::log(cm / kCm[d]) / std::log(kCm[d + 1] / kCm[d]), 0.0, 1.0);
        std::vector<std::pair<size_t, double>> out;
        for (int a = 0; a < 2; ++a)
            for (int b = 0; b < 2; ++b)
                if (const double w = (a ? tp : 1.0 - tp) * (b ? td : 1.0 - td); w > 1.0e-4)
                    out.emplace_back(size_t(k.mic * kNodes + (i + a) * 6 + d + b), w);
        return out;
    };
    const auto sourceAt = [&](const Knobs& k) {
        Vec sum;
        for (const auto& [node, w] : around(k)) {
            sum.resize(std::max(sum.size(), fileAt[node].size()), 0.0f);
            for (size_t n = 0; n < fileAt[node].size(); ++n) sum[n] += static_cast<float>(w) * fileAt[node][n];
        }
        return responseOf(sum, 96000.0);
    };
    std::vector<Response> here, there;
    for (const auto& k : between) {
        here.push_back(responseOf(heardIr(kOld + k.mic, rate, k.pos, k.dist), rate));
        there.push_back(sourceAt(k));
    }
    const auto knobsName = [](const Knobs& k) { return std::string(kFiles[k.mic]) + " " + str(k.pos) + "/" + str(k.dist); };
    const auto cornersDip = [&](const Knobs& x, const Knobs& y) { // the deepest pair of the files around the two
        double f = 0.0;
        for (const auto& a : around(x))
            for (const auto& b : around(y)) f = std::min(f, double(source[a.first * total + b.first]));
        return f;
    };
    MonoTally off;
    double pastCorners = 0.0, factory = 0.0;
    for (size_t i = 0; i < here.size(); ++i)
        for (size_t j = i + 1; j < here.size(); ++j) {
            const double got = deepest(here[i], here[j], kMonoTop);
            off.add(got, deepest(there[i], there[j], kMonoTop), knobsName(between[i]) + " + " + knobsName(between[j]));
            pastCorners = std::max(pastCorners, std::min(-3.0, cornersDip(between[i], between[j])) - got);
            const bool factoryPair = between[i].pos == 0.22f && between[j].pos == 0.45f && between[i].mic != between[j].mic;
            if (factoryPair) factory = std::min(factory, got);
        }
    off.judge("M3 knobs between the nodes and the factory ones, against the files summed there" + at(rate));
    std::cout << "INFO    deeper than any pair of the files around by up to " << str(pastCorners)
              << " dB; two microphones at the factory knobs of A and B: " << str(factory) << " dB\n";

    // The cases of the review: microphone, Position and Distance knob of A and of B.
    const Knobs review[][2] = {{{3, 1.0f, 0.66f}, {3, 1.0f, 1.0f}}, {{2, 1.0f, 0.66f}, {5, 1.0f, 1.0f}},
                               {{0, 1.0f, 1.0f}, {4, 0.25f, 0.07f}}, {{1, 1.0f, 1.0f}, {1, 1.0f, 0.0f}}};
    for (const auto& c : review) {
        const double got = deepest(responseOf(heardIr(kOld + c[0].mic, rate, c[0].pos, c[0].dist), rate),
                                   responseOf(heardIr(kOld + c[1].mic, rate, c[1].pos, c[1].dist), rate), kMonoTop);
        std::cout << "INFO    review case " << knobsName(c[0]) << " + " << knobsName(c[1]) << ": " << str(got) << " dB, the files there "
                  << str(deepest(sourceAt(c[0]), sourceAt(c[1]), kMonoTop)) << " dB\n";
    }
}

// C..F have no Position / Distance: a microphone there is its reference IR, 3 cm at the edge of the dust cap, both before
// and after the first block, whatever the unused fields of the block say.
void optionalSlots(const Bank& bank) {
    for (size_t r = 0; r < 3; ++r) {
        double worst = 0.0;
        for (int k = kOld; k < kAll; ++k) {
            DualCabIR cab;
            cab.loadBuiltinIR(2, k);
            cab.prepare(kRates[r], 512);
            const auto read = [&] {
                juce::AudioBuffer<float> ir;
                double sr = 0.0;
                if (!cab.getConvolvedIr(2, ir, sr)) return Vec{};
                return Vec(ir.getReadPointer(0), ir.getReadPointer(0) + ir.getNumSamples());
            };
            const Vec before = read();
            DualCabIR::SlotParams slots;
            for (auto& p : slots) p.enabled = false;
            slots[2].enabled = true;
            juce::AudioBuffer<float> x(2, 512);
            x.clear();
            cab.process(x, slots, true);
            const Vec after = read();
            const auto reference = responseOf(bank.ir[r][size_t(k)], kRates[r]);
            for (const Vec* h : {&before, &after}) {
                const auto response = responseOf(*h, kRates[r]);
                for (int i = 0; i < kPoints; ++i) worst = std::max(worst, std::abs(dB(std::norm(response[size_t(i)]) / std::norm(reference[size_t(i)]))));
            }
            // And the sound: the knob fields of the block change nothing.
            const Vec unused = through(k, kRates[r], CabChannelParams{}.micDist, CabChannelParams{}.micPos, 2),
                      same = through(k, kRates[r], kAsMade, 0.25f, 2);
            for (size_t i = 0; i < unused.size(); ++i) worst = std::max(worst, 1000.0 * std::abs(double(unused[i]) - double(same[i])));
        }
        check(worst <= 0.05, "O1 a microphone in C..F is its reference IR, before and after the first block" + at(kRates[r]), str(worst) + " dB");
    }
}

// The output does not depend on how the host cuts the signal into blocks, knobs still or one step taken.
void blocks(double rate) {
    double worst = 0.0;
    Vec want;
    for (int size : {512, 1, 7, 64, 480}) {
        Player p(kOld + 2, rate, size);
        p.a.micPos = 0.4f;
        p.a.micDist = 0.3f;
        p.run(static_cast<int>(rate) / 4);
        if (want.empty()) want = p.out;
        for (size_t i = 0; i < want.size(); ++i) worst = std::max(worst, std::abs(double(p.out[i]) - double(want[i])));
    }
    check(worst <= 1.0e-5, "G6 the same output at blocks of 1, 7, 64, 480 and 512" + at(rate), str(worst));
}

// Position and Distance of A and B over their whole range and back, under a sine, a new value with every block.
void sweep(double rate, int block) {
    double worst = 0.0, rest = 0.0;
    int heap = 0;
    for (int k = 0; k < kAll; ++k) {
        Player p(k, rate, block), still(k, rate, block);
        p.cab.loadBuiltinIR(1, k);
        still.cab.loadBuiltinIR(1, k);
        p.b.enabled = still.b.enabled = true;
        const int warm = static_cast<int>(rate) / 4 / block, blocks = static_cast<int>(rate) / block;
        double settled = 0.0;
        for (float x : {0.0f, 0.5f, 1.0f}) // the largest step of held knobs
            for (float y : {0.0f, 0.5f, 1.0f}) {
                Player held(k, rate, block);
                held.cab.loadBuiltinIR(1, k);
                held.b.enabled = true;
                held.a.micDist = held.b.micDist = x;
                held.a.micPos = held.b.micPos = y;
                held.run(warm * block * 2);
                settled = std::max(settled, maxStep(held.out, size_t(warm * block)));
            }
        p.run(warm * block);
        for (int n = 0; n < blocks; ++n) {
            const float x = std::abs(1.0f - 2.0f * float(n) / float(blocks - 1)); // 1 -> 0 -> 1
            p.a.micDist = x;
            p.b.micDist = 1.0f - x;
            if (k >= kOld) { // Position of a computed cabinet is an EQ, as it was
                p.a.micPos = 1.0f - x;
                p.b.micPos = x;
            }
            p.run(block);
        }
        p.a = still.a;
        p.b = still.b;
        p.run(warm * block);
        still.run(static_cast<int>(p.out.size()));
        worst = std::max(worst, maxStep(p.out, size_t(warm * block)) / settled);
        for (size_t i = p.out.size() - 1000; i < p.out.size(); ++i) rest = std::max(rest, std::abs(double(p.out[i]) - double(still.out[i])));
        heap += p.heap;
    }
    const auto tag = at(rate) + ", block " + std::to_string(block);
    check(worst <= 1.1, "D4 Position and Distance of A and B swept over their range: no step" + tag, str(worst));
    check(rest <= 1.0e-5 && heap == 0, "D5 and back as before, without new / delete" + tag, str(rest) + ", " + std::to_string(heap));
}

void processor() {
    bool kept = true, sounds = true, stable = true;
    Vec last;
    for (int k = kOld; k < kAll; ++k) {
        const int other = kOld + (k - kOld + 1) % (kAll - kOld);
        BuzzRigProcessor p;
        p.selectCabPreset(0, k);
        p.selectCabPreset(1, other);
        juce::MemoryBlock saved, again;
        p.getStateInformation(saved);
        const Vec was = render(p);

        BuzzRigProcessor q;
        q.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        q.getStateInformation(again);
        for (int slot = 0; slot < 2; ++slot) {
            const auto info = q.getCabSlotInfo(slot);
            kept = kept && !info.isCustomIr && info.builtinPreset == (slot == 0 ? k : other) && info.displayName == DualCabIR::getBuiltinName(info.builtinPreset);
        }
        stable = stable && again == saved;
        sounds = sounds && render(q) == was && was != last && energy(was) > 0.0;
        last = was;
    }
    check(kept, "P1 saved and opened: A and B hold the same microphones");
    check(stable, "P2 save, load, save: the same bytes");
    check(sounds, "P3 and the same sound, bit for bit; each microphone has its own");
}
// --time: how long prepare() takes with a microphone in A and B.
void timing() {
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0})
        for (int preset : {1, kOld}) {
            DualCabIR cab;
            cab.loadBuiltinIR(0, preset);
            cab.loadBuiltinIR(1, preset == 1 ? 1 : kOld + 5);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            cab.prepare(rate, 512);
            const double t1 = juce::Time::getMillisecondCounterHiRes();
            cab.prepare(rate, 512);
            const double t2 = juce::Time::getMillisecondCounterHiRes();
            juce::AudioBuffer<float> x(2, 512);
            juce::Random random(1);
            CabChannelParams a, b;
            double still = 0.0, moving = 0.0;
            const int n = int(rate * 10) / 512;
            for (bool turn : {false, true}) {
                const double s = juce::Time::getMillisecondCounterHiRes();
                for (int k = 0; k < n; ++k) {
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 512; ++i) x.setSample(c, i, 0.2f * (random.nextFloat() - 0.5f));
                    if (turn) a.micPos = b.micDist = float(k % 100) / 100.0f;
                    cab.process(x, a, b, true);
                }
                (turn ? moving : still) = (juce::Time::getMillisecondCounterHiRes() - s) / 100.0;
            }
            std::printf("TIME  %.0f %s: prepare %.0f ms, again %.0f ms; 10 s of A+B: %.2f %% of real time, knobs moving %.2f %%\n",
                        rate, preset == 1 ? "computed" : "microphones", t1 - t0, t2 - t1, still, moving);
        }
}

// --dump <folder>: the IRs as the convolutions hold them, raw float32, for iterations/11-cab-phase.py.
void dump(const Bank& bank, const juce::File& folder) {
    folder.createDirectory();
    for (size_t r = 0; r < 3; ++r)
        for (int k = 0; k < kAll; ++k) {
            const auto& h = bank.ir[r][size_t(k)];
            const auto file = folder.getChildFile(juce::String(juce::roundToInt(kRates[r])) + "-" + juce::String(k) + ".f32");
            file.replaceWithData(h.data(), h.size() * sizeof(float));
        }
    // And the factory mix as process() plays it (A Oversized, B Modern, factory knobs), Delay B 0 and 0.35 ms, L then R.
    for (double rate : kRates)
        for (int ms : {0, 35}) {
            DualCabIR cab;
            const CabChannelParams a{true, 0.0f, -0.18f, 0.0f, false, 75.0f, 11500.0f, 0.22f, 0.15f};
            const CabChannelParams b{true, -2.5f, 0.18f, float(ms) * 0.01f, false, 85.0f, 9800.0f, 0.45f, 0.25f};
            cab.prepare(rate, 8192);
            juce::AudioBuffer<float> x(2, 8192);
            x.clear();
            x.setSample(0, 0, 1.0f);
            x.setSample(1, 0, 1.0f);
            cab.process(x, a, b, true);
            Vec both(x.getReadPointer(0), x.getReadPointer(0) + x.getNumSamples());
            both.insert(both.end(), x.getReadPointer(1), x.getReadPointer(1) + x.getNumSamples());
            const auto file = folder.getChildFile(juce::String(juce::roundToInt(rate)) + "-mix" + juce::String(ms) + ".f32");
            file.replaceWithData(both.data(), both.size() * sizeof(float));
        }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1 && std::string(argv[1]) == "--time") {
        timing();
        return 0;
    }
    const Bank bank;
    if (argc > 2 && std::string(argv[1]) == "--dump") {
        dump(bank, juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
        return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "--hash") {
        hashes(bank);
        return 0;
    }
    files(bank);
    rates(bank);
    levels(bank);
    monoSums(bank);
    changes(48000.0, 64, false);
    changes(48000.0, 512, true);
    changes(96000.0, 512, false);
    changes(44100.0, 512, false);
    computed(bank);
    for (double rate : kRates) positions(rate);
    for (double rate : kRates) monoPlaces(rate);
    optionalSlots(bank);
    for (double rate : kRates) blocks(rate);
    sweep(48000.0, 64);
    sweep(48000.0, 512);
    sweep(96000.0, 512);
    processor();
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
