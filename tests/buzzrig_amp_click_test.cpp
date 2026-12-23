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
//   * NAM that comes back after a pause of 0.5 s does not play the rest of its last note (05-nam-stale): built-in amp, amp
//     section off, another NAM channel and mono in between, the Pedal NAM switched off or its section off; live with the
//     housekeeping, and rendered with or without it to the same samples. A return before the pause counts as one stays as it
//     was, a return while the core is being cleaned is silent and does not wait. `--stress` runs only the threads, for TSan;
//   * NAM is silent from its first sample as well (05-nam-start-click): after prepare() and reset(), on the first change to
//     its channel, after a model swap, mono -> stereo and in the Pedal NAM. A note from sample 0 is not weakened;
//   * the built-in amp that comes back after the amp section was off, or its right channel after mono, does not play the
//     rest of its last note (05-amp-stale), however short the pause: silence stays silent and a note sounds as after a long
//     silence. Without a pause nothing starts over;
//   * the full processor with its default settings is silent as well.
// Exit code 0 = all PASS, 1 = one or more FAIL.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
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

// The engine's wall clock. It stands still while a test renders and follows the audio while a test plays "live".
std::atomic<double> g_nowMs{0.0};

struct Eng {
    NamAmpEngine e;
    double sr;
    int block;
    bool stereo = false;
    int allocs = 0;
    juce::int64 pos = 0;
    // Playing live: the clock runs, and housekeeping comes every 50 ms (serve).
    bool live = false, serve = true;
    double nextServiceMs = 0;
    void elapsed(int samples) {
        if (!live) return;
        const double now = g_nowMs.load() + samples * 1000.0 / sr;
        g_nowMs.store(now);
        if (serve && now >= nextServiceMs) {
            e.collectGarbage();
            nextServiceMs = now + 50.0;
        }
    }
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
            elapsed(m);
        }
        return out;
    }
    // The amp section is off.
    void skip(double ms) {
        for (int n = static_cast<int>(sr * ms / 1000.0); n > 0; n -= block) {
            e.skipped();
            elapsed(block);
        }
    }
    // The Pedal NAM as the processor runs it, in front of an amp section that is off. on = false: it fades out and is no
    // longer called; section = false: it is not called at all.
    std::vector<float> pedal(double ms, bool on, bool section, double amp) {
        const int n = static_cast<int>(sr * ms / 1000.0);
        std::vector<float> out;
        juce::AudioBuffer<float> buf(2, block);
        for (int off = 0; off < n; off += block) {
            for (int i = 0; i < block; ++i) {
                const auto v = static_cast<float>(amp * std::cos(6.283185307179586 * 110.0 * double(pos++) / sr));
                buf.setSample(0, i, v);
                buf.setSample(1, i, v);
            }
            g_news = 0;
            g_count = true;
            if (section && (on || e.isPedalFading())) e.processPedal(buf, 0.0f, 0.0f, false, stereo, on);
            e.skipped();
            g_count = false;
            allocs += g_news;
            for (int c = 0; c < 2; ++c) out.insert(out.end(), buf.getReadPointer(c), buf.getReadPointer(c) + block);
            elapsed(block);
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
    const auto f = dir.getChildFile("biased" + juce::String(rate) + "_" + juce::String(juce::roundToInt(bias * 100.0)) + ".nam");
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

// A long memory: 2000 taps that sum up to about 0.5, so 40 ms of the last note come back if it is not cleaned.
juce::File writeLong(const juce::File& dir, double sr) {
    const auto f = dir.getChildFile("long" + juce::String(int(sr)) + ".nam");
    juce::StringArray w;
    for (int i = 0; i < 2000; ++i) w.add(i % 50 == 0 ? "0.0125" : "0");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":2000,\"bias\":false},"
                      "\"weights\":[" + w.joinIntoString(",") + "],\"sample_rate\":" + juce::String(int(sr)) + "}");
    return f;
}

void silentNamStarts(double sr, const juce::File& dir) {
    constexpr int ch = 2;
    const int n5 = static_cast<int>(sr * 0.005), n20 = static_cast<int>(sr * 0.02);
    for (int rate : {44100, 48000}) {
        const auto model = writeBiased(dir, rate, 0.05), other = writeBiased(dir, rate, -0.03);
        const auto at = "NAM start " + fmt(sr / 1000.0) + "k, model " + std::to_string(rate) + ": ";
        double start = 0, swap = 0, channel = 0, wide = 0, pedal = 0, lo = 1.0e9, hi = 0, fade = 1.0e9;
        int allocs = 0;
        for (int block : {1, 64, 512})
            for (bool stereo : {false, true})
                for (bool normalise : {false, true}) {
                    AmpChannelParams p;
                    p.normalizeNam = normalise;
                    Eng e(sr, block);
                    e.stereo = stereo;
                    e.e.loadNamModel(ch, model);
                    e.e.loadNamModel(0, other);
                    start = std::max(start, peak(e.silence(100.0, ch, p)));
                    e.run(static_cast<int>(sr * 0.1), ch, p, 0.5);
                    e.e.reset();
                    start = std::max(start, peak(e.silence(100.0, ch, p)));
                    e.e.prepare(sr, block);
                    start = std::max(start, peak(e.silence(100.0, ch, p)));
                    e.e.loadNamModel(ch, other);
                    swap = std::max(swap, peak(e.silence(100.0, ch, p)));
                    e.e.loadNamModel(ch, model);
                    e.silence(100.0, ch, p);
                    channel = std::max(channel, peak(e.silence(100.0, 0, p)));
                    if (!stereo) {
                        e.stereo = true;
                        wide = std::max(wide, peak(e.silence(100.0, 0, p)));
                    }
                    allocs += e.allocs;

                    Eng fresh(sr, block), warm(sr, block);
                    fresh.stereo = warm.stereo = stereo;
                    fresh.e.loadNamModel(ch, model);
                    warm.e.loadNamModel(ch, model);
                    warm.silence(3000.0, ch, p);
                    warm.pos = 0;
                    const auto a = fresh.run(2 * n20, ch, p, 0.3), b = warm.run(2 * n20, ch, p, 0.3);
                    for (int n : {n5, n20}) {
                        lo = std::min(lo, energy(a, n) / energy(b, n));
                        hi = std::max(hi, energy(a, n) / energy(b, n));
                    }
                    fade = std::min(fade, double(*std::max_element(a.begin(), a.begin() + n5)) / *std::max_element(b.begin(), b.begin() + n5));

                    Eng pe(sr, block);
                    pe.stereo = stereo;
                    pe.e.loadPedalModel(model);
                    const auto out = pe.pedal(300.0, true, true, 0.0);
                    pedal = std::max(pedal, peak(out) - std::abs(double(out.back())));
                    allocs += fresh.allocs + pe.allocs;
                }
        quiet(at + "after prepare() and reset()", start);
        quiet(at + "model swapped while playing", swap);
        quiet(at + "first change to another NAM channel", channel);
        quiet(at + "mono -> stereo", wide);
        quiet(at + "pedal, above the constant output of its model", pedal);
        check(lo > 0.99 && hi < 1.01, at + "first 5 and 20 ms of a note: energy as after 3 s of silence", fmt(lo, 4) + " .. " + fmt(hi, 4));
        check(fade > 0.99, at + "no fade-in", fmt(fade, 4));
        check(allocs == 0, at + "no allocations", std::to_string(allocs));
    }
}

enum class Mode { Live, Render, RenderServed }; // served: the housekeeping of a host that renders while its window is open
void setMode(Eng& e, Mode m) {
    e.live = m == Mode::Live;
    e.serve = m != Mode::Render;
}

void silentReturns(double sr, const juce::File& dir) {
    const auto at = "return after 0.5 s, " + fmt(sr / 1000.0) + "k ";
    constexpr int ch = 2, other = 0;
    const AmpChannelParams nam;
    AmpChannelParams builtin;
    builtin.useNam = false;
    const std::pair<const char*, juce::File> models[] = {{"LSTM 44.1", writeBiased(dir, 44100, 0.05)},
                                                         {"LSTM 48", writeBiased(dir, 48000, 0.05)},
                                                         {"long", writeLong(dir, sr)}};
    const auto otherModel = writeBiased(dir, 48000, 0.0);
    enum Pause { Builtin, SectionOff, OtherNam, Mono, kPauses };
    constexpr const char* pauses[] = {"built-in amp", "amp section off", "another NAM channel", "mono"};
    for (const auto& [name, file] : models)
        for (int pause = 0; pause < kPauses; ++pause)
            for (int block : {1, 64, 512}) {
                double worst = 0;
                int allocs = 0;
                bool same = true;
                for (bool stereo : {false, true}) {
                    if (pause == Mono && !stereo) continue;
                    std::vector<float> ref;
                    for (Mode mode : {Mode::Live, Mode::Render, Mode::RenderServed}) {
                        Eng e(sr, block);
                        setMode(e, mode);
                        e.stereo = stereo;
                        e.e.loadNamModel(ch, file);
                        e.e.loadNamModel(other, otherModel);
                        std::vector<float> all;
                        for (int i = 0; i < 2; ++i) {
                            e.run(static_cast<int>(sr * 0.2), ch, nam, 0.5);
                            if (pause == Builtin) e.silence(500.0, ch, builtin);
                            if (pause == SectionOff) e.skip(500.0);
                            if (pause == OtherNam) e.silence(500.0, other, nam);
                            if (pause == Mono) { e.stereo = false; e.silence(500.0, ch, nam); e.stereo = true; }
                            if (mode == Mode::RenderServed) e.e.collectGarbage();
                            const auto back = e.silence(150.0, ch, nam);
                            worst = std::max(worst, peak(back));
                            const auto note = e.run(static_cast<int>(sr * 0.05), ch, nam, 0.5);
                            all.insert(all.end(), back.begin(), back.end());
                            all.insert(all.end(), note.begin(), note.end());
                        }
                        allocs += e.allocs;
                        if (ref.empty()) ref = all;
                        same = same && ref == all;
                    }
                }
                const auto what = at + name + ", block " + std::to_string(block) + ", " + pauses[pause];
                quiet(what, worst);
                check(same, what + ": live, rendered, rendered with housekeeping give the same samples");
                check(allocs == 0, what + ": no allocations", std::to_string(allocs));
            }

    // Pedal NAM lets the constant output of its model through, as ever: the limit counts from there.
    for (const auto& [name, file] : models)
        for (bool section : {true, false})
            for (int block : {1, 64, 512}) {
                double worst = 0;
                int allocs = 0;
                bool same = true;
                for (bool stereo : {false, true}) {
                    std::vector<float> ref;
                    for (Mode mode : {Mode::Live, Mode::Render, Mode::RenderServed}) {
                        Eng e(sr, block);
                        setMode(e, mode);
                        e.stereo = stereo;
                        e.e.loadPedalModel(file);
                        const auto settled = e.pedal(1000.0, true, true, 0.0);
                        const double level = std::abs(double(settled.back()));
                        std::vector<float> all;
                        for (int i = 0; i < 2; ++i) {
                            e.pedal(200.0, true, true, 0.5);
                            e.pedal(520.0, false, section, 0.0);
                            if (mode == Mode::RenderServed) e.e.collectGarbage();
                            const auto back = e.pedal(150.0, true, true, 0.0);
                            worst = std::max(worst, peak(back) - level);
                            all.insert(all.end(), back.begin(), back.end());
                        }
                        allocs += e.allocs;
                        if (ref.empty()) ref = all;
                        same = same && ref == all;
                    }
                }
                const auto what = at + name + ", block " + std::to_string(block) + ", pedal " + (section ? "switched off" : "section off");
                quiet(what, worst);
                check(same, what + ": live, rendered, rendered with housekeeping give the same samples");
                check(allocs == 0, what + ": no allocations", std::to_string(allocs));
            }

    // Back too early: nothing is cleaned, so switching back and forth costs nothing, and the samples stay what they were.
    for (bool pedal : {false, true}) {
        std::vector<float> out[2];
        for (bool serve : {false, true}) {
            Eng e(sr, 64);
            e.live = true;
            e.serve = serve;
            pedal ? e.e.loadPedalModel(models[2].second) : e.e.loadNamModel(ch, models[2].second);
            for (int i = 0; i < 5; ++i) {
                if (pedal) { e.pedal(100.0, true, true, 0.5); e.pedal(200.0, false, i % 2 == 0, 0.0); }
                else { e.run(static_cast<int>(sr * 0.1), ch, nam, 0.5); e.silence(200.0, ch, builtin); }
                const auto back = pedal ? e.pedal(100.0, true, true, 0.0) : e.silence(100.0, ch, nam);
                out[serve].insert(out[serve].end(), back.begin(), back.end());
            }
        }
        check(out[0] == out[1] && peak(out[0]) > 0.01, "return after 0.2 s, " + fmt(sr / 1000.0) + "k " + (pedal ? "pedal" : "amp")
              + ": the housekeeping changes nothing", "peak " + fmt(toDb(peak(out[0]))) + " dBFS");
    }
}

// The user comes back at the very moment the housekeeping cleans the core. A big LSTM makes that moment long.
void returnWhileCleaning(const juce::File& dir) {
    constexpr int hidden = 64;
    juce::StringArray w; // every cell as in writeBiased()
    for (const char* gate : {"0", "0", "1", "0"})
        for (int i = 0; i < hidden * (1 + hidden); ++i) w.add(i % (1 + hidden) == 0 ? gate : "0");
    for (const char* bias : {"2", "-3", "0", "2"})
        for (int i = 0; i < hidden; ++i) w.add(bias);
    for (int i = 0; i < 2 * hidden; ++i) w.add("0");
    for (int i = 0; i < hidden; ++i) w.add(juce::String(1.0 / hidden, 6));
    w.add("0.05");
    const auto f = dir.getChildFile("big.nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"LSTM\",\"config\":{\"num_layers\":1,\"input_size\":1,\"hidden_size\":"
                      + juce::String(hidden) + "},\"weights\":[" + w.joinIntoString(",") + "],\"sample_rate\":48000}");
    AmpChannelParams builtin;
    builtin.useNam = false;
    const AmpChannelParams nam;
    using Clock = std::chrono::steady_clock;
    const auto msSince = [](Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); };
    for (bool pedal : {false, true})
        for (double amp : {0.0, 0.3}) {
            // A thread that waits does so in every attempt, a busy machine that suspends it does not: the best attempt counts.
            double worst = 0, step = 0, steady = 0, bestWait = 1.0e9, bestSlowest = 0, bestCleaning = 0;
            int mutedBlocks = 0, allocs = 0;
            for (int attempt = 0; attempt < 10 && (attempt < 3 || mutedBlocks < 3 || bestWait >= 0.5); ++attempt) {
                double slowest = 0, cleaning = 0;
                bool met = false;
                Eng e(48000.0, 64);
                e.live = true;
                e.serve = false;
                check((pedal ? e.e.loadPedalModel(f) : e.e.loadNamModel(2, f)).isEmpty(), "big LSTM loads");
                double level = 0;
                if (pedal) {
                    level = std::abs(double(e.pedal(1000.0, true, true, 0.0).back()));
                    e.pedal(200.0, true, true, 0.3);
                    e.pedal(400.0, false, amp == 0.0, 0.0); // under the sine it was the section: the pedal had no time to fade out
                } else {
                    e.run(9600, 2, nam, 0.3);
                    e.silence(400.0, 2, builtin);
                }
                std::atomic<bool> done{false};
                const auto t0 = Clock::now();
                std::thread keeper([&] { e.e.collectGarbage(); cleaning = msSince(t0); done.store(true); });
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                double stepNow = 0, steadyNow = 0;
                std::vector<float> left;
                size_t back = 0; // where the core is there again
                for (int after = 0; after < 300;) {
                    const bool wasDone = done.load();
                    const auto t = Clock::now();
                    const auto out = pedal ? e.pedal(64.0 / 48.0, true, true, amp) : e.run(64, 2, nam, amp);
                    if (!wasDone) slowest = std::max(slowest, msSince(t)); // one that waits ends after the cleaning
                    if (!wasDone && !done.load()) {
                        ++mutedBlocks;
                        met = true;
                        back = left.size() + 64;
                    }
                    if (amp == 0.0) worst = std::max(worst, peak(out) - level);
                    left.insert(left.end(), out.begin(), out.begin() + static_cast<long>(out.size() / 2));
                    after += wasDone;
                }
                keeper.join();
                for (size_t i = std::max<size_t>(back, 1); i < left.size(); ++i) {
                    const double d = std::abs(double(left[i]) - double(left[i - 1]));
                    auto& top = i < left.size() - 4800 ? stepNow : steadyNow;
                    top = std::max(top, d);
                }
                if (met && stepNow > step) { step = stepNow; steady = steadyNow; }
                if (slowest > 0 && slowest / cleaning < bestWait) {
                    bestWait = slowest / cleaning;
                    bestSlowest = slowest;
                    bestCleaning = cleaning;
                }
                allocs += e.allocs;
            }
            const std::string what = std::string(pedal ? "pedal" : "amp") + " back while its core is cleaned, " + (amp > 0.0 ? "sine" : "silence");
            check(mutedBlocks >= 3, what + ": the moment was met", std::to_string(mutedBlocks) + " blocks");
            if (amp == 0.0) quiet(what, worst);
            else check(step <= 1.5 * std::max(steady, 0.0044), what + ": fades in without a step", fmt(step, 4) + ", steady " + fmt(steady, 4));
            check(bestWait < 0.5, what + ": the audio thread does not wait",
                  "slowest block " + fmt(bestSlowest, 3) + " ms, cleaning took " + fmt(bestCleaning, 2) + " ms");
            check(allocs == 0, what + ": no allocations", std::to_string(allocs));
        }

    // A render does not depend on housekeeping that runs at the same moment.
    std::vector<float> renders[2];
    for (bool served : {false, true}) {
        Eng e(48000.0, 64);
        e.e.loadNamModel(2, f);
        e.run(9600, 2, nam, 0.3);
        e.silence(400.0, 2, builtin);
        std::thread keeper([&] { if (served) e.e.collectGarbage(); });
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        renders[served] = e.run(9600, 2, nam, 0.3);
        keeper.join();
    }
    check(renders[0] == renders[1], "render: housekeeping at the moment of the return changes nothing");
}

// One audio thread, the housekeeping on two threads, a loader, and a control thread that stops the audio for prepare() and
// reset() but not the others. The clock runs 40 times too fast, so cores go idle all the time.
void stress(const juce::File& dir, double seconds) {
    static const auto t0 = std::chrono::steady_clock::now();
    const auto clock = NamAmpEngine::wallClockMs;
    NamAmpEngine::wallClockMs = []() noexcept {
        return 40.0 * std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    };
    const juce::File files[] = {writeBiased(dir, 44100, 0.05), writeBiased(dir, 48000, 0.0), writeLong(dir, 48000.0)};
    {
        NamAmpEngine e;
        e.prepare(48000.0, 64);
        std::atomic<bool> stop{false};
        std::atomic<int> blocks{0}, bad{0}, allocs{0};
        std::mutex audioRuns; // the host's promise that prepare() / reset() never overlap processBlock()
        std::thread audio([&] {
            juce::Random rnd(7);
            juce::AudioBuffer<float> buf(2, 64);
            int ch = 0, left = 0;
            bool section = true, pedalOn = true, stereo = true;
            AmpChannelParams p;
            while (!stop.load()) {
                {
                    const std::lock_guard<std::mutex> lock(audioRuns);
                    if (--left < 0) {
                        left = rnd.nextInt(12);
                        ch = rnd.nextInt(4);
                        p.useNam = rnd.nextInt(3) != 0;
                        section = rnd.nextInt(4) != 0;
                        pedalOn = rnd.nextBool();
                        stereo = rnd.nextBool();
                    }
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 64; ++i) buf.setSample(c, i, rnd.nextFloat() - 0.5f);
                    g_news = 0;
                    g_count = true;
                    if (pedalOn || e.isPedalFading()) e.processPedal(buf, 0.0f, 0.0f, false, stereo, pedalOn);
                    if (section) e.process(buf, ch, p, stereo);
                    else e.skipped(64);
                    g_count = false;
                    allocs += g_news;
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 64; ++i) bad += !std::isfinite(buf.getSample(c, i));
                }
                ++blocks;
                if (rnd.nextInt(4) == 0) std::this_thread::sleep_for(std::chrono::microseconds(300));
            }
        });
        auto keeper = [&] {
            while (!stop.load()) {
                e.collectGarbage();
                std::this_thread::sleep_for(std::chrono::microseconds(500));
            }
        };
        std::thread keeper1(keeper), keeper2(keeper);
        std::thread loader([&] {
            juce::Random rnd(9);
            while (!stop.load()) {
                const int slot = rnd.nextInt(5);
                const auto& file = files[rnd.nextInt(3)];
                if (rnd.nextInt(5) == 0) slot < 4 ? e.clearNamModel(slot) : e.clearPedalModel();
                else if (slot < 4) e.loadNamModel(slot, file);
                else e.loadPedalModel(file);
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
            }
        });
        juce::Random rnd(11);
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            const std::lock_guard<std::mutex> lock(audioRuns);
            if (rnd.nextInt(4) == 0) e.prepare(rnd.nextBool() ? 48000.0 : 44100.0, 64);
            else e.reset();
        }
        stop.store(true);
        for (auto* t : {&audio, &keeper1, &keeper2, &loader}) t->join();
        check(bad == 0 && blocks > 100, "threads: finite output", std::to_string(blocks) + " blocks");
        check(allocs == 0, "threads: no allocations on the audio thread", std::to_string(allocs));
    }
    NamAmpEngine::wallClockMs = clock;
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

// The switches of the real processor, live with its own housekeeping: everything after the amp is off.
void processorReturns(double sr, bool stereo, const juce::File& dir) {
    namespace id = buzzrig::param;
    struct Case { const char* what; const char* param; float away, back; bool pedal; };
    const Case cases[] = {{"NAM off and on", id::kAmpUseNam, 0, 1, false},  {"AMP section off and on", id::kAmpSecOn, 0, 1, false},
                          {"channel there and back", id::kAmpChannel, 0, 2, false}, {"Pedal NAM off and on", id::kPedalNamOn, 0, 1, true},
                          {"DRIVE off and on", id::kSecDriveOn, 0, 1, true}, {"PRE-FX pair off and on", id::kPreFxSecOn, 0, 1, true}};
    for (const auto& c : cases) {
        BuzzRigProcessor p;
        auto set = [&](const char* name, float value) {
            auto* par = p.getAPVTS().getParameter(name);
            par->setValueNotifyingHost(par->convertTo0to1(value));
        };
        for (const char* off : {id::kEqSecOn, id::kCabSecOn, id::kPostFxSecOn, id::kPitchSecOn}) set(off, 0.0f);
        set(id::kOdOn, 0.0f); // OD keeps old sound of its own while PRE-FX is off
        set(id::kStereoIn, stereo ? 1.0f : 0.0f);
        set(id::kAmpChannel, 2.0f);
        const auto file = writeLong(dir, sr);
        if (c.pedal) {
            p.loadPedalNamFileAsync(file, {}, 0, 0);
            set(id::kAmpSecOn, 0.0f);
        } else {
            for (int ch : {0, 2}) p.loadNamFileAsync(ch, file, {}, 0, 0, "amp");
        }
        for (int i = 0; i < 2000 && (p.isNamLoadPending(0) || p.isNamLoadPending(2) || p.isPedalNamLoadPending()); ++i)
            juce::Thread::sleep(2);
        juce::Thread::sleep(20); // the loader's own finish: it switches the model on
        p.performHousekeeping();
        set(c.param, c.back);
        p.setRateAndBufferSizeDetails(sr, 256);
        p.prepareToPlay(sr, 256);
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        juce::int64 pos = 0;
        double sinceService = 0;
        const auto run = [&](double ms, double amp) {
            double top = 0;
            for (int n = static_cast<int>(sr * ms / 1000.0); n > 0; n -= 256) {
                for (int i = 0; i < 256; ++i) {
                    const auto v = static_cast<float>(amp * std::sin(6.283185307179586 * 110.0 * double(pos++) / sr));
                    buf.setSample(0, i, v);
                    buf.setSample(1, i, v);
                }
                p.processBlock(buf, midi);
                for (int k = 0; k < 2; ++k) top = std::max(top, double(buf.getMagnitude(k, 0, 256)));
                const double blockMs = 256000.0 / sr;
                g_nowMs.store(g_nowMs.load() + blockMs);
                if ((sinceService += blockMs) >= 50.0) { p.performHousekeeping(); sinceService = 0; }
            }
            return top;
        };
        const double note = run(500.0, 0.5);
        set(c.param, c.away);
        run(600.0, 0.0);
        set(c.param, c.back);
        const double back = run(200.0, 0.0);
        const auto what = std::string("processor ") + fmt(sr / 1000.0) + "k " + (stereo ? "stereo " : "mono ") + c.what;
        check(note > 0.001, what + ": the note sounds", fmt(toDb(note)) + " dBFS");
        quiet(what, back);
    }
}

// The built-in amp comes back from a pause (05-amp-stale): one block, 50 ms, 0.5 s and 2 s without the amp section, also
// with other knobs afterwards; the right channel after mono; all of it after NAM.
void builtinReturns(double sr, int ch, const juce::File& tap) {
    const auto at = std::string(kNames[ch]) + " " + fmt(sr / 1000.0) + "k ";
    auto low = knobs(0.0f, 0.0f, 0.0f, false), high = knobs(10.0f, 10.0f, 10.0f, true);
    low.mid = low.treble = low.presence = low.depth = 0.0f;
    high.mid = high.treble = high.presence = high.depth = 10.0f;
    const AmpChannelParams mid;
    const std::pair<AmpChannelParams, AmpChannelParams> settings[] = {{mid, mid}, {low, low}, {high, high}, {low, high}, {high, low}};
    const int note = static_cast<int>(sr * 0.05);
    int allocs = 0;
    for (double ms : {0.0, 50.0, 500.0, 2000.0}) { // 0: one block
        double worst = 0, diff = 0;
        for (int block : {1, 64, 512})
            for (bool stereo : {false, true})
                for (const auto& [before, after] : settings) {
                    Eng e(sr, block), fresh(sr, block);
                    e.stereo = fresh.stereo = stereo;
                    for (int i = 0; i < 2; ++i) { // silence, then a note right after the pause
                        e.run(static_cast<int>(sr * 0.1), ch, before, 0.5);
                        ms == 0.0 ? e.e.skipped(block) : e.skip(ms);
                        if (i == 0) worst = std::max(worst, peak(e.silence(150.0, ch, after)));
                    }
                    e.e.reset(); // clears the glide of the Master knob, which goes on after a pause as ever
                    e.run(static_cast<int>(sr * 0.1), ch, after, 0.5);
                    ms == 0.0 ? e.e.skipped(block) : e.skip(ms);
                    e.pos = 0;
                    const auto a = e.run(note, ch, after, 0.5), b = fresh.run(note, ch, after, 0.5);
                    for (size_t i = 0; i < a.size(); ++i) diff = std::max(diff, std::abs(double(a[i]) - double(b[i])));
                    allocs += e.allocs;
                }
        const auto what = at + "built-in amp after " + (ms == 0.0 ? "one block" : fmt(ms, 0) + " ms") + " without the amp section";
        quiet(what, worst);
        check(diff <= 1.0e-6, what + ": a note as in a fresh engine", "max diff " + fmt(diff, 9));
    }
    double wide = 0;
    for (int block : {1, 64, 512})
        for (const auto& [before, after] : settings) {
            Eng e(sr, block);
            e.stereo = true;
            e.run(static_cast<int>(sr * 0.1), ch, before, 0.5);
            e.stereo = false;
            e.silence(500.0, ch, after);
            e.stereo = true;
            wide = std::max(wide, peak(e.silence(150.0, ch, after)));
            allocs += e.allocs;
        }
    quiet(at + "built-in amp, stereo -> mono -> stereo after a note", wide);
    double afterNam = 0;
    for (const auto& [before, after] : settings) {
        Eng e(sr, 64);
        e.stereo = true;
        e.e.loadNamModel(ch, tap);
        auto was = before, is = after;
        was.useNam = is.useNam = false;
        e.run(static_cast<int>(sr * 0.1), ch, was, 0.5);
        e.silence(500.0, ch, before);
        afterNam = std::max(afterNam, peak(e.silence(300.0, ch, is)));
        allocs += e.allocs;
    }
    quiet(at + "built-in amp after a note and 0.5 s of NAM", afterNam);
    {
        Eng small(sr, 64), big(sr, 512);
        const auto a = small.run(4096, ch, mid, 0.5), b = big.run(4096, ch, mid, 0.5);
        double off = 0;
        for (size_t i = 0; i < a.size(); ++i) off = std::max(off, std::abs(double(a[i]) - double(b[i])));
        check(off <= 1.0e-6, at + "built-in amp without a pause: nothing starts over at a block", "max diff " + fmt(off, 9));
    }
    check(allocs == 0, at + "built-in amp after a pause: no allocations", std::to_string(allocs));

    // ampSecOn of the real processor, its cabinet and effects off, in front of an amp without any model.
    for (int block : {1, 64, 512})
        for (double ms : {0.0, 50.0, 500.0, 2000.0}) {
            if (block == 1 && ms > 500.0) continue; // the engine has that case above
            BuzzRigProcessor p;
            const auto set = [&](const char* name, float value) {
                auto* par = p.getAPVTS().getParameter(name);
                par->setValueNotifyingHost(par->convertTo0to1(value));
            };
            namespace id = buzzrig::param;
            for (const char* off : {id::kEqSecOn, id::kCabSecOn, id::kPostFxSecOn, id::kPitchSecOn, id::kPreFxSecOn}) set(off, 0.0f);
            set(id::kStereoIn, 1.0f);
            set(id::kAmpChannel, float(ch));
            p.setRateAndBufferSizeDetails(sr, block);
            p.prepareToPlay(sr, block);
            juce::AudioBuffer<float> buf(2, block);
            juce::MidiBuffer midi;
            juce::int64 pos = 0;
            const auto run = [&](double length, double amp) {
                double top = 0;
                for (int n = std::max(1, static_cast<int>(sr * length / 1000.0)); n > 0; n -= block) {
                    for (int i = 0; i < block; ++i) {
                        const auto v = static_cast<float>(amp * std::sin(6.283185307179586 * 110.0 * double(pos++) / sr));
                        buf.setSample(0, i, v);
                        buf.setSample(1, i, v);
                    }
                    p.processBlock(buf, midi);
                    for (int k = 0; k < 2; ++k) top = std::max(top, double(buf.getMagnitude(k, 0, block)));
                }
                return top;
            };
            const double sound = run(300.0, 0.5);
            set(id::kAmpSecOn, 0.0f);
            const double rest = run(ms, 0.0); // what is left of the note in front of the amp
            set(id::kAmpSecOn, 1.0f);
            const double back = run(200.0, 0.0);
            const auto what = "processor " + at + "block " + std::to_string(block) + ", AMP section off for " + (ms == 0.0 ? "one block" : fmt(ms, 0) + " ms");
            check(sound > 0.001, what + ": the note sounds", fmt(toDb(sound)) + " dBFS");
            if (ms >= 50.0) quiet(what, back);
            else std::cout << "      " << what << ": " << fmt(toDb(back)) << " dBFS, in front of the amp " << fmt(toDb(rest)) << "\n";
        }
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    NamAmpEngine::wallClockMs = []() noexcept { return g_nowMs.load(std::memory_order_relaxed); };
    const auto dir = juce::File::createTempFile("ampclick");
    dir.createDirectory();
    if (argc > 1 && std::string(argv[1]) == "--stress") {
        stress(dir, 20.0);
        dir.deleteRecursively();
        std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
        return g_fail == 0 ? 0 : 1;
    }
    stress(dir, 2.0);
    returnWhileCleaning(dir);
    for (double sr : kRates) {
        silentNamStarts(sr, dir);
        silentReturns(sr, dir);
        for (bool stereo : {false, true}) processorReturns(sr, stereo, dir);
        const auto tap = dir.getChildFile("tap" + juce::String(int(sr)) + ".nam"); // y = 0.5 x, no state of its own
        tap.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":1,\"bias\":false},"
                            "\"weights\":[0.5],\"sample_rate\":" + juce::String(int(sr)) + "}");
        for (int ch = 0; ch < 4; ++ch) {
            silentStart(sr, ch);
            silentChanges(sr, ch, tap);
            silentNamSwitches(sr, ch, dir);
            notes(sr, ch);
            for (bool stereo : {false, true}) processorStart(sr, ch, stereo);
            builtinReturns(sr, ch, tap);
        }
    }
    dir.deleteRecursively();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
