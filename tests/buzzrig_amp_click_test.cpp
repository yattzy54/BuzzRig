// buzzrig_amp_click_test — the built-in amp is silent on silence from the very first sample (v3 card 05-amp-click).
//
// Biased tube stages put out a constant level at zero input. The filters between them used to start from zero, so a
// fresh engine played their settling as a click (HOT and BUZZ about -22 dBFS after 6 ms). Criteria:
//   * zero input: peak <= -90 dBFS from sample 0 for every channel, 44.1 / 48 / 96 kHz, extreme knobs, Bright, mono and
//     stereo, blocks 1 / 64 / 512 / 4096; the same after reset(), a prepare() with another rate, a channel change (also
//     with other knobs), the amp section switched on (first time and again), mono -> stereo, NAM -> built-in;
//   * a note from sample 0 sounds as after a long silence: no fade-in, no missing energy in the first 5 ms;
//   * reset() while playing gives the samples of a fresh engine; a channel change under a sine makes no step;
//   * nothing is allocated in process();
//   * built-in -> NAM and back (05-nam-switch-click) is as silent: models of 44.1 and 48 kHz with and without a constant
//     output of their own, normalised or not, also together with a channel change, a load into the playing channel, a
//     clear, and mono / stereo changes in between. After a reset() NAM starts as in a fresh engine;
//   * the full processor with its default settings is silent as well.
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <vector>

thread_local bool g_count = false;
thread_local int g_news = 0;

void* operator new(std::size_t n) {
    if (g_count) ++g_news;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using buzzrig::AmpChannelParams;
using buzzrig::BuzzRigProcessor;
using buzzrig::NamAmpEngine;

constexpr double kSilenceDb = -90.0;
constexpr double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr const char* kNames[] = {"CLEAN", "RUST", "HOT", "BUZZ"};

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
std::string fmt(double v, int digits = 1) { return juce::String(v, digits).toStdString(); }
double toDb(double x) { return 20.0 * std::log10(std::max(x, 1.0e-15)); }

AmpChannelParams knobs(float gain, float bass, float master, bool bright) {
    AmpChannelParams p;
    p.gain = gain;
    p.bass = bass;
    p.master = master;
    p.bright = bright;
    return p;
}

struct Eng {
    NamAmpEngine e;
    double sr;
    int block;
    bool stereo = false;
    int allocs = 0;
    juce::int64 pos = 0;
    Eng(double s, int b) : sr(s), block(b) { e.prepare(sr, block); }

    // amp = 0: silence, otherwise a 110 Hz cosine (its attack is at sample 0). Returns L then R.
    std::vector<float> run(int n, int ch, const AmpChannelParams& p, double amp) {
        std::vector<float> out(static_cast<size_t>(2 * n));
        juce::AudioBuffer<float> buf(2, block);
        for (int off = 0; off < n; off += block) {
            const int m = std::min(block, n - off);
            juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, m);
            for (int i = 0; i < m; ++i) {
                const auto v = static_cast<float>(amp * std::cos(6.283185307179586 * 110.0 * double(pos++) / sr));
                view.setSample(0, i, v);
                view.setSample(1, i, v);
            }
            g_news = 0;
            g_count = true;
            e.process(view, ch, p, stereo);
            g_count = false;
            allocs += g_news;
            for (int c = 0; c < 2; ++c)
                std::copy(view.getReadPointer(c), view.getReadPointer(c) + m, out.begin() + c * n + off);
        }
        return out;
    }
    std::vector<float> silence(double ms, int ch, const AmpChannelParams& p) {
        return run(static_cast<int>(sr * ms / 1000.0), ch, p, 0.0);
    }
};

double peak(const std::vector<float>& a) {
    double m = 0;
    for (float v : a) m = std::isfinite(v) ? std::max(m, std::abs(double(v))) : 1.0e9;
    return m;
}
double maxStep(const std::vector<float>& a, float before) { // left channel
    double m = 0;
    for (size_t i = 0; i < a.size() / 2; ++i) {
        m = std::max(m, std::abs(double(a[i]) - double(before)));
        before = a[i];
    }
    return m;
}
double energy(const std::vector<float>& a, int n) {
    double e = 0;
    for (int i = 0; i < n; ++i) e += double(a[size_t(i)]) * a[size_t(i)];
    return e;
}

void quiet(const std::string& what, double worst) { check(toDb(worst) <= kSilenceDb, what, "peak " + fmt(toDb(worst)) + " dBFS"); }

void silentStart(double sr, int ch) {
    const auto at = std::string(kNames[ch]) + " " + fmt(sr / 1000.0) + "k ";
    for (bool stereo : {false, true}) {
        double worst = 0;
        for (float gain : {0.0f, 5.0f, 10.0f})
            for (float bass : {0.0f, 5.0f, 10.0f})
                for (float master : {0.0f, 5.0f, 10.0f})
                    for (bool bright : {false, true}) {
                        Eng e(sr, 512);
                        e.stereo = stereo;
                        worst = std::max(worst, peak(e.silence(150.0, ch, knobs(gain, bass, master, bright))));
                    }
        quiet(at + (stereo ? "stereo" : "mono") + ": fresh engine, 54 knob settings", worst);
    }
    auto loud = knobs(10.0f, 10.0f, 10.0f, true);
    loud.outputDb = 12.0f;
    loud.mid = loud.treble = loud.presence = loud.depth = 10.0f;
    int allocs = 0;
    for (int block : {1, 64, 512, 4096}) {
        Eng e(sr, block);
        quiet(at + "block " + std::to_string(block) + ": every knob and Amp Output at maximum", peak(e.silence(1000.0, ch, loud)));
        allocs += e.allocs;
    }
    check(allocs == 0, at + "no allocations", std::to_string(allocs));
}

void silentChanges(double sr, int ch, const juce::File& tap) {
    const auto at = std::string(kNames[ch]) + " " + fmt(sr / 1000.0) + "k ";
    const AmpChannelParams p;
    const auto q = knobs(9.0f, 8.0f, 7.0f, true);
    {
        Eng e(sr, 64);
        e.run(static_cast<int>(sr * 0.3), ch, p, 0.2);
        e.e.reset();
        quiet(at + "reset() while playing, then silence", peak(e.silence(150.0, ch, p)));
        e.run(static_cast<int>(sr * 0.3), ch, p, 0.2);
        const double other = sr == 48000.0 ? 96000.0 : 48000.0;
        e.e.prepare(other, 64);
        e.sr = other;
        quiet(at + "prepare() with another rate, then silence", peak(e.silence(150.0, ch, p)));
    }
    double same = 0, knobsToo = 0;
    for (int to = 0; to < 4; ++to) {
        if (to == ch) continue;
        for (bool change : {false, true}) {
            Eng e(sr, 64);
            e.silence(500.0, ch, p);
            const auto there = e.silence(500.0, to, change ? q : p);
            const auto back = e.silence(500.0, ch, p);
            (change ? knobsToo : same) = std::max(change ? knobsToo : same, std::max(peak(there), peak(back)));
        }
    }
    quiet(at + "channel changes there and back", same);
    quiet(at + "channel changes there and back with other knobs", knobsToo);
    {
        Eng e(sr, 64);
        e.e.skipped();
        double worst = peak(e.silence(300.0, ch, p));
        quiet(at + "amp switched on for the first time during playback", worst);
        for (int i = 0; i < 100; ++i) e.e.skipped();
        worst = peak(e.silence(300.0, ch, p));
        quiet(at + "amp switched off and on again", worst);
        e.stereo = true;
        quiet(at + "mono -> stereo", peak(e.silence(300.0, ch, p)));
        e.stereo = false;
        e.silence(300.0, ch, q);
        e.stereo = true;
        quiet(at + "stereo -> mono -> stereo with other knobs", peak(e.silence(300.0, ch, q)));
    }
    {
        Eng e(sr, 64);
        check(e.e.loadNamModel(ch, tap).isEmpty(), at + "fixture loads");
        e.silence(300.0, ch, p);
        auto builtin = p;
        builtin.useNam = false;
        const double first = peak(e.silence(300.0, ch, builtin));
        e.silence(300.0, ch, p);
        quiet(at + "NAM -> built-in, twice", std::max(first, peak(e.silence(300.0, ch, builtin))));
    }
}

// One LSTM cell with a short memory plus a constant output. Unlike a Linear model it runs at its own rate only, so another
// host rate brings in the stream converters. Loudness -12 dB: the normalisation halves the output.
juce::File writeBiased(const juce::File& dir, int rate, double bias) {
    const auto f = dir.getChildFile("biased" + juce::String(rate) + (bias != 0.0 ? "b" : "z") + ".nam");
    // Gate rows (input weight, state weight) x 4, gate biases, initial state h and c, head weight, head bias.
    f.replaceWithText("{\"version\":\"0.5.4\",\"metadata\":{\"loudness\":-12.0},\"architecture\":\"LSTM\","
                      "\"config\":{\"num_layers\":1,\"input_size\":1,\"hidden_size\":1},"
                      "\"weights\":[0,0,0,0,1,0,0,0, 2,-3,0,2, 0,0, 0.5," + juce::String(bias, 4)
                      + "],\"sample_rate\":" + juce::String(rate) + "}");
    return f;
}

void silentNamSwitches(double sr, int ch, const juce::File& dir) {
    const auto at = std::string(kNames[ch]) + " " + fmt(sr / 1000.0) + "k ";
    AmpChannelParams builtin;
    builtin.useNam = false;
    const AmpChannelParams nam;
    for (int rate : {44100, 48000})
        for (double bias : {0.0, 0.05}) {
            const auto model = writeBiased(dir, rate, bias);
            const auto what = at + "NAM " + std::to_string(rate) + (bias != 0.0 ? " with a constant output: " : ": ");
            int allocs = 0;
            double worst = 0;
            for (int block : {1, 64, 512})
                for (bool stereo : {false, true})
                    for (bool normalise : {false, true}) {
                        auto p = nam;
                        p.normalizeNam = normalise;
                        Eng e(sr, block);
                        e.stereo = stereo;
                        check(e.e.loadNamModel(ch, model).isEmpty(), what + "fixture loads");
                        e.silence(100.0, ch, builtin);
                        for (int i = 0; i < 2; ++i) {
                            worst = std::max(worst, peak(e.silence(100.0, ch, p)));
                            worst = std::max(worst, peak(e.silence(100.0, ch, builtin)));
                        }
                        allocs += e.allocs;
                    }
            quiet(what + "built-in -> NAM -> built-in, twice", worst);
            check(allocs == 0, what + "no allocations", std::to_string(allocs));

            {
                Eng e(sr, 64);
                e.e.loadNamModel(ch, model);
                e.silence(300.0, ch, builtin);
                worst = peak(e.silence(300.0, ch, knobs(9.0f, 8.0f, 7.0f, true)));
                quiet(what + "together with other knobs", worst);
            }

            worst = 0;
            for (int to = 0; to < 4; ++to) {
                if (to == ch) continue;
                Eng e(sr, 64);
                e.stereo = true;
                e.e.loadNamModel(to, model); // only the other channel has a model
                e.silence(300.0, ch, nam);
                worst = std::max(worst, peak(e.silence(300.0, to, nam)));
                worst = std::max(worst, peak(e.silence(300.0, ch, nam)));
            }
            quiet(what + "together with a channel change, there and back", worst);
            {
                Eng e(sr, 64);
                e.silence(300.0, ch, nam);
                e.e.loadNamModel(ch, model);
                worst = peak(e.silence(300.0, ch, nam));
                e.e.clearNamModel(ch);
                quiet(what + "loaded into the playing channel, then cleared", std::max(worst, peak(e.silence(300.0, ch, nam))));
            }
            for (bool monoBuiltin : {false, true}) { // the right channel sleeps in between, first as NAM, then as built-in
                Eng e(sr, 64);
                e.e.loadNamModel(ch, model);
                e.stereo = true;
                e.silence(100.0, ch, builtin);
                e.stereo = false;
                worst = peak(e.silence(100.0, ch, monoBuiltin ? builtin : nam));
                e.stereo = true;
                worst = std::max(worst, peak(e.silence(300.0, ch, nam)));
                quiet(what + (monoBuiltin ? "stereo built-in -> mono built-in -> stereo NAM" : "stereo built-in -> mono NAM -> stereo NAM"), worst);
            }
            for (bool prepare : {false, true}) {
                Eng fresh(sr, 64), used(sr, 64);
                fresh.stereo = used.stereo = true;
                fresh.e.loadNamModel(ch, model);
                used.e.loadNamModel(ch, model);
                used.run(static_cast<int>(sr * 0.2), ch, builtin, 0.2);
                if (prepare) used.e.prepare(sr, 64);
                else used.e.reset();
                used.pos = 0;
                const int n = static_cast<int>(sr * 0.1);
                check(used.run(n, ch, nam, 0.2) == fresh.run(n, ch, nam, 0.2),
                      what + (prepare ? "prepare()" : "reset()") + " after the built-in amp: NAM starts as in a fresh engine");
            }
        }
}

void notes(double sr, int ch) {
    const auto at = std::string(kNames[ch]) + " " + fmt(sr / 1000.0) + "k ";
    const int n = static_cast<int>(sr * 0.1), ms5 = static_cast<int>(sr * 0.005);
    double lo = 1.0e9, hi = 0, diff = 0;
    bool resetSame = true;
    for (float gain : {0.0f, 5.0f, 10.0f}) {
        const auto p = knobs(gain, 5.0f, 5.0f, false);
        Eng fresh(sr, 64), warm(sr, 64), again(sr, 64);
        const auto a = fresh.run(n, ch, p, 0.2);
        warm.silence(3000.0, ch, p);
        warm.pos = 0;
        const auto b = warm.run(n, ch, p, 0.2);
        again.run(3 * n, ch, p, 0.2);
        again.e.reset();
        again.pos = 0;
        resetSame = resetSame && again.run(n, ch, p, 0.2) == a;
        const double ratio = energy(a, ms5) / energy(b, ms5);
        lo = std::min(lo, ratio);
        hi = std::max(hi, ratio);
        for (size_t i = 0; i < a.size(); ++i) diff = std::max(diff, std::abs(double(a[i]) - double(b[i])));
    }
    check(lo > 0.999 && hi < 1.001, at + "first 5 ms of a note: energy as after 3 s of silence", fmt(lo, 6) + " .. " + fmt(hi, 6));
    check(diff <= 1.0e-6, at + "first 100 ms of a note: the samples as after 3 s of silence", "max diff " + fmt(diff, 9));
    check(resetSame, at + "a note after reset() while playing: the samples of a fresh engine");

    // The change starts from a faded-out signal, so apart from its first sample no step may exceed the steady ones.
    double worst = 0;
    for (int to = 0; to < 4; ++to) {
        if (to == ch) continue;
        const AmpChannelParams p;
        Eng e(sr, 64), steady(sr, 64);
        const int second = static_cast<int>(sr);
        const auto ref = steady.run(second, to, p, 0.2);
        e.run(second / 2, ch, p, 0.2);
        const auto sw = e.run(second / 2, to, p, 0.2);
        worst = std::max(worst, maxStep(sw, sw[0]) / maxStep(ref, ref[0]));
    }
    check(worst <= 1.2, at + "channel change under a sine makes no step after its start", "worst / steady " + fmt(worst, 3));
}

void processorStart(double sr, int ch, bool stereo) {
    BuzzRigProcessor p;
    p.setNonRealtime(true);
    auto set = [&](const char* id, float value) {
        auto* par = p.getAPVTS().getParameter(id);
        if (par == nullptr) { check(false, std::string("parameter ") + id); return; }
        par->setValueNotifyingHost(par->convertTo0to1(value));
    };
    set(buzzrig::param::kAmpChannel, float(ch));
    set(buzzrig::param::kStereoIn, stereo ? 1.0f : 0.0f);
    double worst = 0;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int pass = 0; pass < 2; ++pass) { // a new instance, then a repeated prepareToPlay()
        p.setRateAndBufferSizeDetails(sr, 512);
        p.prepareToPlay(sr, 512);
        for (int i = 0; i < static_cast<int>(sr * 0.5) / 512; ++i) {
            buf.clear();
            p.processBlock(buf, midi);
            for (int c = 0; c < 2; ++c) worst = std::max(worst, double(buf.getMagnitude(c, 0, 512)));
        }
    }
    quiet(std::string("processor ") + kNames[ch] + " " + fmt(sr / 1000.0) + "k " + (stereo ? "stereo" : "mono"), worst);
}

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    const auto dir = juce::File::createTempFile("ampclick");
    dir.createDirectory();
    for (double sr : kRates) {
        const auto tap = dir.getChildFile("tap" + juce::String(int(sr)) + ".nam"); // y = 0.5 x, no state of its own
        tap.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":1,\"bias\":false},"
                            "\"weights\":[0.5],\"sample_rate\":" + juce::String(int(sr)) + "}");
        for (int ch = 0; ch < 4; ++ch) {
            silentStart(sr, ch);
            silentChanges(sr, ch, tap);
            silentNamSwitches(sr, ch, dir);
            notes(sr, ch);
            for (bool stereo : {false, true}) processorStart(sr, ch, stereo);
        }
    }
    dir.deleteRecursively();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
