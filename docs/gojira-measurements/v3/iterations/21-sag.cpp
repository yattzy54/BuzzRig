// 21-sag: what the sag stage of the built-in amp does to a quiet tone after a loud burst. Measurement only.
// Not a CMake target: 21-sag.py builds it twice against NamAmpEngine.cpp,
//   base  - the file from the repository, untouched (render hashes only);
//   probe - a scratch copy in which 0.35f, 0.004f and 0.0003f are the variables of sag21 and sagEnv is logged (-DSAG_PROBE).
// With k = 0.35 the probe must render bit for bit what base renders. k = 0 is the control without sag.
#include <juce_audio_formats/juce_audio_formats.h>

#include "buzzrig/dsp/NamAmpEngine.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using buzzrig::AmpChannelParams;
using buzzrig::NamAmpEngine;
using Signal = std::vector<float>;

namespace sag21 {
float k = 0.35f, up = 0.004f, down = 0.0003f;
float* log = nullptr;
} // namespace sag21

namespace {
constexpr double kTau = 6.283185307179586;
const char* const kName[] = {"CLEAN", "RUST", "HOT", "BUZZ"};

struct Case {
    int ch = 0;
    double sr = 48000;
    int block = 512;
    double freq = 220, quiet = -60, burst = -6, gain = 5, master = 5, len = 0.3;
};
constexpr int kBursts = 3;
constexpr double kLead = 1.0, kRest = 0.7;

double lin(double db) { return std::pow(10.0, db / 20); }
double dB(double x) { return 20 * std::log10(std::max(x, 1e-12)); }
int at(const Case& c, double sec) { return static_cast<int>(std::lround(sec * c.sr)); }
int burstStart(const Case& c, int i) { return at(c, kLead + i * (c.len + kRest)); }

// Phase-continuous sine at the quiet level, three passages at the burst level (or none: the control).
// silentAfter: after passage number silentAfter (or its place in the control) there is silence instead of the quiet tone.
Signal stimulus(const Case& c, bool withBurst, int silentAfter = -1) {
    Signal x(static_cast<size_t>(burstStart(c, kBursts)));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(lin(c.quiet) * std::sin(kTau * c.freq * static_cast<double>(i) / c.sr));
    if (withBurst)
        for (int b = 0; b < kBursts; ++b)
            for (int i = burstStart(c, b); i < burstStart(c, b) + at(c, c.len); ++i)
                x[static_cast<size_t>(i)] = static_cast<float>(lin(c.burst) * std::sin(kTau * c.freq * i / c.sr));
    if (silentAfter >= 0)
        std::fill(x.begin() + burstStart(c, silentAfter) + at(c, c.len), x.end(), 0.0f);
    return x;
}

Signal render(const Case& c, const Signal& in, float k, Signal* env = nullptr, const char* model = nullptr) {
    sag21::k = k;
    NamAmpEngine amp;
    if (model != nullptr) {
        const auto error = amp.loadNamModel(c.ch, juce::File(model));
        if (error.isNotEmpty()) { std::fprintf(stderr, "%s\n", error.toRawUTF8()); std::exit(1); }
    }
    amp.prepare(c.sr, c.block);
    AmpChannelParams p;
    p.gain = static_cast<float>(c.gain);
    p.master = static_cast<float>(c.master);
    p.useNam = model != nullptr;
    if (env != nullptr) { env->assign(in.size(), 0.0f); sag21::log = env->data(); }
    Signal out(in.size());
    juce::AudioBuffer<float> buf(2, c.block);
    for (size_t pos = 0; pos < in.size(); pos += static_cast<size_t>(c.block)) {
        const int n = static_cast<int>(std::min(in.size() - pos, static_cast<size_t>(c.block)));
        juce::AudioBuffer<float> part(buf.getArrayOfWritePointers(), 2, n);
        part.copyFrom(0, 0, in.data() + pos, n);
        part.copyFrom(1, 0, in.data() + pos, n);
        amp.process(part, c.ch, p, false);
        std::copy_n(part.getReadPointer(0), n, out.begin() + static_cast<std::ptrdiff_t>(pos));
    }
    sag21::log = nullptr;
    return out;
}

uint64_t hash(const Signal& x) {
    uint64_t h = 1469598103934665603ull;
    for (float v : x) {
        uint32_t u;
        std::memcpy(&u, &v, 4);
        h = (h ^ u) * 1099511628211ull;
    }
    return h;
}

// Amplitude of the fundamental in one period starting at sample s: least squares over sin, cos and a constant,
// so that a slow DC movement after the burst is not taken for a change of the tone.
double tone(const Signal& x, int s, double sr, double freq) {
    const int n = static_cast<int>(std::lround(sr / freq));
    double m[3][4] = {};
    for (int i = 0; i < n; ++i) {
        const double w = kTau * freq * (s + i) / sr, r[4] = {std::sin(w), std::cos(w), 1.0, x[static_cast<size_t>(s + i)]};
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 4; ++b) m[a][b] += r[a] * r[b];
    }
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b)
            if (b != a) {
                const double f = m[b][a] / m[a][a];
                for (int j = a; j < 4; ++j) m[b][j] -= f * m[a][j];
            }
    return std::hypot(m[0][3] / m[0][0], m[1][3] / m[1][1]);
}

// Dip of the quiet tone against the control without a burst, dB, every 0.25 ms; [0] is the first period after the burst.
std::vector<double> dip(const Case& c, const Signal& burst, const Signal& control, int b) {
    std::vector<double> d;
    const int from = burstStart(c, b) + at(c, c.len), to = burstStart(c, b + 1) - at(c, 1.2 / c.freq);
    for (int i = 0; from + at(c, i * 0.00025) < to; ++i) {
        const int s = from + at(c, i * 0.00025);
        d.push_back(dB(tone(burst, s, c.sr, c.freq) / tone(control, s, c.sr, c.freq)));
    }
    return d;
}

// Milliseconds from the end of the burst (to the middle of the window) after which d stays above level. 0: never below.
// bothWays: the time until it is within +-level.
double recovery(const Case& c, const std::vector<double>& d, double level, bool bothWays = false) {
    for (int i = static_cast<int>(d.size()) - 1; i >= 0; --i)
        if (d[static_cast<size_t>(i)] < level || (bothWays && d[static_cast<size_t>(i)] > -level))
            return i == static_cast<int>(d.size()) - 1 ? -1.0 : i * 0.25 + 500 / c.freq;
    return 0.0;
}

// How much quieter the amp passes the quiet tone after burst b, without the tail of the burst itself: the filters ring
// on (18 Hz DC blocker, coupling high-passes) and cover the quiet tone for tens of ms. The same render with silence
// instead of the tone after the burst is subtracted; the control is treated in the same way.
template <typename Render>
std::vector<double> gainDip(const Case& c, int b, Render render) {
    const auto shortened = [&](Signal x) { x.resize(static_cast<size_t>(burstStart(c, b + 1))); return x; };
    const auto difference = [&](bool withBurst) {
        Signal x = render(shortened(stimulus(c, withBurst)));
        const Signal y = render(shortened(stimulus(c, withBurst, b)));
        for (size_t i = 0; i < x.size(); ++i) x[i] -= y[i];
        return x;
    };
    return dip(c, difference(true), difference(false), b);
}

double span(const std::vector<double>& v) {
    return *std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end());
}

void header() {
    std::printf("set\tch\tsr\tblock\tfreq\tquiet\tburst\tgain\tmaster\tlen_ms\traw_on_1db_ms\traw_off_1db_ms\tgain_on_db\tgain_off_db\t"
                "sag_db\tsag_spread_db\tgain_off_30ms_db\tsag_30ms_db\tgain_on_1db_ms\tgain_off_1db_ms\tsag_1db_ms\tsag_half_ms\tsag_1e_ms\tenv_plateau\t"
                "env_t63_ms\tenv_t90_ms\tenv_rel_1e_ms\tburst_sag_db\n");
}

void row(const char* set, const Case& c) {
#ifdef SAG_PROBE
    const Signal in = stimulus(c, true), quiet = stimulus(c, false);
    Signal env, envQuiet;
    const Signal onB = render(c, in, 0.35f, &env), onC = render(c, quiet, 0.35f, &envQuiet);
    const Signal offB = render(c, in, 0.0f), offC = render(c, quiet, 0.0f);

    const auto rawOn = dip(c, onB, onC, 0), rawOff = dip(c, offB, offC, 0);
    std::vector<double> first, total, nosag, sag;
    for (int b = 0; b < kBursts; ++b) {
        const auto t = gainDip(c, b, [&](const Signal& x) { return render(c, x, 0.35f); });
        const auto n = gainDip(c, b, [&](const Signal& x) { return render(c, x, 0.0f); });
        std::vector<double> s(t.size());
        for (size_t i = 0; i < t.size(); ++i) s[i] = t[i] - n[i];
        first.push_back(s[0]);
        if (b == 0) { total = t; nosag = n; sag = s; }
    }
    // The window with its middle 30 ms after the burst: by then the stages of the loud channels have let the tone through again.
    const auto late = static_cast<size_t>(std::lround((30 - 500 / c.freq) / 0.25));
    // Detector during the first burst and after it.
    const int s0 = burstStart(c, 0), s1 = s0 + at(c, c.len), per = at(c, 1 / c.freq);
    double top = 0;
    for (int i = s1 - per; i < s1; ++i) top += env[static_cast<size_t>(i)] / per;
    const auto up = [&](double part) {
        for (int i = s0; i < s1; ++i)
            if (env[static_cast<size_t>(i)] >= part * top) return (i - s0) * 1000.0 / c.sr;
        return -1.0;
    };
    double rel = -1;
    const double e1 = env[static_cast<size_t>(s1)], e0 = envQuiet[static_cast<size_t>(s1)];
    for (int i = s1; i < static_cast<int>(env.size()); ++i)
        if (env[static_cast<size_t>(i)] - e0 <= (e1 - e0) / std::exp(1.0)) { rel = (i - s1) * 1000.0 / c.sr; break; }
    const int last = s1 - 2 * per;
    std::printf("%s\t%s\t%g\t%d\t%g\t%g\t%g\t%g\t%g\t%.1f\t%.2f\t%.2f\t%.3f\t%.3f\t%.3f\t%.4f\t%.3f\t%.3f\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%.4f\t"
                "%.2f\t%.2f\t%.2f\t%.3f\n",
                set, kName[c.ch], c.sr, c.block, c.freq, c.quiet, c.burst, c.gain, c.master, c.len * 1000,
                recovery(c, rawOn, -1, true), recovery(c, rawOff, -1, true), total[0], nosag[0], sag[0], span(first),
                nosag[late], sag[late],
                recovery(c, total, -1), recovery(c, nosag, -1), recovery(c, sag, -1), recovery(c, sag, sag[0] / 2),
                recovery(c, sag, sag[0] / std::exp(1.0)), top, up(0.632), up(0.9), rel,
                dB(tone(onB, last, c.sr, c.freq) / tone(offB, last, c.sr, c.freq)));
#else
    (void) set; (void) c;
#endif
}

template <typename F>
void core(F f) {
    for (int ch = 0; ch < 4; ++ch)
        for (double sr : {44100., 48000., 96000.})
            for (int block : {64, 512})
                for (double burst : {-36., -24., -12., -6.}) {
                    Case c;
                    c.ch = ch; c.sr = sr; c.block = block; c.burst = burst;
                    f(c);
                }
}

void grid() {
    header();
    core([](const Case& c) { if (c.block == 512) row("core", c); }); // 64 renders the same samples, see "hash"
    for (int ch = 0; ch < 4; ++ch) {
        Case c;
        c.ch = ch;
        for (double v : {0., 6., 12.}) { auto d = c; d.burst = v; row("hot-input", d); }
        for (double g : {0., 2.5, 5., 7.5, 10.}) { auto d = c; d.gain = g; row("gain", d); }
        for (double g : {0., 10.}) for (double m : {0., 5., 10.}) { auto d = c; d.gain = g; d.master = m; row("master", d); }
        for (double q : {-80., -48., -36.}) { auto d = c; d.quiet = q; row("quiet", d); }
        for (double f : {82.41, 1000.}) { auto d = c; d.freq = f; row("freq", d); }
        for (int periods : {1, 2, 4, 8, 16, 32, 110}) { auto d = c; d.freq = 1000; d.quiet = -80; d.len = periods * 0.001; row("length", d); }
    }
}

// Three fresh engines per case. Printed by both binaries and compared by 21-sag.py.
void hashes() {
    core([](const Case& c) {
        for (bool burst : {true, false}) {
            const auto in = stimulus(c, burst);
            for (int r = 0; r < 3; ++r)
                std::printf("%s\t%g\t%d\t%g\t%d\t%016llx\n", kName[c.ch], c.sr, c.block, c.burst, burst,
                            static_cast<unsigned long long>(hash(render(c, in, 0.35f))));
        }
    });
}

Signal readWav(const char* path, double& sr) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(juce::File(path)));
    if (r == nullptr) { std::fprintf(stderr, "cannot read %s\n", path); std::exit(1); }
    sr = r->sampleRate;
    juce::AudioBuffer<float> b(static_cast<int>(r->numChannels), static_cast<int>(r->lengthInSamples));
    r->read(&b, 0, b.getNumSamples(), 0, true, true);
    return Signal(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
}

// RMS with a Hann window of n samples around sample mid.
double level(const Signal& x, int mid, int n) {
    double sum = 0, weight = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kTau * (i + 0.5) / n), v = x[static_cast<size_t>(mid - n / 2 + i)];
        sum += w * v * v; weight += w;
    }
    return dB(std::sqrt(sum / weight));
}

// 220 Hz steps of S3.wav (1 s of tone, 0.5 s pause; ten levels per frequency, 220 Hz is the third one).
// Output level inside a step against its last part, two periods per window. A sag shows as a positive number that decays.
void steps(const char* tag, const Signal& x) {
    const double levels[] = {-60, -48, -36, -30, -24, -18, -12, -9, -6, -3};
    for (int s = 6; s < 10; ++s) {
        const int start = 48000 + (20 + s) * 72000;
        const double end = level(x, start + 40000, 9600);
        std::printf("%s\t%g\t%.2f", tag, levels[s], end);
        for (double ms : {8., 12., 20., 30., 50., 100., 200., 400.})
            std::printf("\t%.3f", level(x, start + static_cast<int>(ms * 48), 436) - end);
        std::printf("\n");
    }
}

double percentile(std::vector<double> v, double p) {
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[static_cast<size_t>(p * (static_cast<double>(v.size()) - 1))];
}
} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "hash") hashes();
    else if (mode == "grid") grid();
    else if (mode == "input" && argc == 5) { // input SR BURST OUT.f32
        Case c;
        c.sr = std::atof(argv[2]); c.burst = std::atof(argv[3]);
        const auto x = stimulus(c, true);
        std::FILE* f = std::fopen(argv[4], "wb");
        std::fwrite(x.data(), 4, x.size(), f);
        std::fclose(f);
    } else if (mode == "ref" && argc == 4) { // ref TAG RECORDED_S3.wav
        double sr;
        steps(argv[2], readWav(argv[3], sr));
    } else if (mode == "s3" && argc == 3) { // our amp on the same S3.wav, with and without sag
        Case c;
        const auto in = readWav(argv[2], c.sr);
        for (int ch = 0; ch < 3; ++ch)
            for (double gain : {2.5, 5., 10.})
                for (float k : {0.35f, 0.0f}) {
                    c.ch = ch; c.gain = gain;
                    steps((std::string(kName[ch]) + " G" + std::to_string(gain).substr(0, 4) + (k > 0 ? " sag" : " nosag")).c_str(),
                          render(c, in, k));
                }
    } else if (mode == "di") { // di FILE...: how much of the sag is left in the output on a real DI
        for (int a = 2; a < argc; ++a)
            for (double boost : {0., 12.}) {
                Case c;
                auto in = readWav(argv[a], c.sr);
                float peak = 0;
                for (float& v : in) { v *= static_cast<float>(lin(boost)); peak = std::max(peak, std::abs(v)); }
                for (int ch = 0; ch < 4; ++ch) {
                    c.ch = ch;
                    Signal env;
                    const auto on = render(c, in, 0.35f, &env), off = render(c, in, 0.0f);
                    // The same DI at 48 kHz with the sag times it would have at 96 kHz.
                    sag21::up = 1 - std::pow(1 - 0.004f, 2.0f); sag21::down = 1 - std::pow(1 - 0.0003f, 2.0f);
                    const auto fast = render(c, in, 0.35f);
                    sag21::up = 0.004f; sag21::down = 0.0003f;
                    std::vector<double> stage, out, rate;
                    const int win = static_cast<int>(c.sr * 0.02);
                    for (int m = win; m + win < static_cast<int>(in.size()); m += win / 2) {
                        if (level(in, m, win) < -50) continue;
                        stage.push_back(dB(1 / (1 + 0.35 * env[static_cast<size_t>(m)])));
                        out.push_back(level(on, m, win) - level(off, m, win));
                        rate.push_back(std::abs(level(fast, m, win) - level(on, m, win)));
                    }
                    std::printf("%s\t%g\t%.1f\t%s\t%zu\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\n", juce::File(argv[a]).getFileName().toRawUTF8(), boost,
                                dB(peak), kName[ch], out.size(), percentile(stage, 0.5), percentile(stage, 0.05), percentile(out, 0.5), percentile(out, 0.05),
                                percentile(rate, 0.95), percentile(rate, 1));
                }
            }
    } else if (mode == "nam" && argc == 3) { // nam MODEL: the same burst through a captured amp, no control without sag
        for (double quiet : {-60., -48.})
            for (double burst : {-24., -12., -6.}) {
                Case c;
                c.quiet = quiet; c.burst = burst;
                const auto d = gainDip(c, 0, [&](const Signal& x) { return render(c, x, 0.35f, nullptr, argv[2]); });
                std::printf("%s\t%g\t%g", juce::File(argv[2]).getFileNameWithoutExtension().toRawUTF8(), quiet, burst);
                for (double ms : {0., 5., 10., 20., 50., 100., 150., 200., 400.}) std::printf("\t%.2f", d[static_cast<size_t>(ms * 4)]);
                std::printf("\t%.1f\n", recovery(c, d, -1));
            }
    } else return 2;
    return 0;
}
