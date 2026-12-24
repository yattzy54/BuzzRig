// buzzrig_amp_swap_test — regression test for v3 card 05-amp-swap: another NAM model, or none, in the amp channel that is
// sounding. Engine only, models from the NAM Core examples. argv: [DI.wav] [--bench [model.nam ...]] [--models dir].
// S1 12 ordered pairs of 4 models under a tone: no step above 1.25 x the larger of the two models playing steadily; the old model
//    plays on bit for bit while the new one settles; afterwards the new one plays as if it had always been there.
// S2 the same under a DI. S3 picks and removals during a change. S4 models of 44.1 / 48 / 96 kHz. S5 to the built-in amp and back.
// S6 silence stays silent. S7 channel change, amp off, reset(), prepare() and mono during a change. S8 a model that is not heard
//    (another channel, NAM switched off) changes nothing. Everywhere: 0 allocations and frees on the audio thread, no leaks.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <new>
#include <string>
#include <vector>

static thread_local bool gArmed = false;
static std::atomic<long> gAllocs{0}, gLive{0};
static void* take(std::size_t n) { if (gArmed) ++gAllocs; ++gLive; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
static void give(void* p) noexcept { if (p == nullptr) return; if (gArmed) ++gAllocs; --gLive; std::free(p); }
void* operator new(std::size_t n) { return take(n); }
void* operator new[](std::size_t n) { return take(n); }
void operator delete(void* p) noexcept { give(p); }
void operator delete[](void* p) noexcept { give(p); }
void operator delete(void* p, std::size_t) noexcept { give(p); }
void operator delete[](void* p, std::size_t) noexcept { give(p); }

using buzzrig::AmpChannelParams;
using buzzrig::NamAmpEngine;
using Signal = std::vector<float>;

namespace {
int gFail = 0, gRun = 0;
void check(bool ok, const std::string& what) {
    ++gRun;
    if (!ok) { ++gFail; std::cout << "FAIL  " << what << "\n"; }
}

const juce::File kNone; // the built-in amp
std::string nameOf(const juce::File& f) { return f == kNone ? "built-in" : f.getFileNameWithoutExtension().toStdString(); }

juce::File example(const char* name) { return juce::File(BUZZRIG_NAM_MODELS).getChildFile(name); }

// Tiny LSTM: runs at its own rate only.
juce::File writeLstm(const juce::File& dir, double rate) {
    const int hidden = 6, count = 4 * hidden * (1 + hidden) + 4 * hidden + 3 * hidden + 1;
    juce::String w;
    uint32_t s = static_cast<uint32_t>(rate);
    for (int i = 0; i < count; ++i) {
        s = s * 1664525u + 1013904223u;
        w += (i ? "," : "") + juce::String((static_cast<double>(s >> 8) / 16777216.0 - 0.5) * 1.2, 8);
    }
    const auto f = dir.getChildFile("lstm" + juce::String(juce::roundToInt(rate)) + ".nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"LSTM\",\"config\":{\"num_layers\":1,\"input_size\":1,\"hidden_size\":"
                      + juce::String(hidden) + "},\"weights\":[" + w + "],\"sample_rate\":" + juce::String(rate, 1) + "}");
    return f;
}

Signal tone(double sr, double seconds, double phase = 0.0) {
    Signal x(static_cast<size_t>(sr * seconds));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = 0.25f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * (110.0 * static_cast<double>(i) / sr + phase)));
    return x;
}

struct Rig {
    NamAmpEngine e;
    AmpChannelParams p;
    double sr;
    int channel = 0;
    bool stereo = true;
    Signal out;     // left
    size_t in = 0;  // samples played
    long heap = 0;
    juce::AudioBuffer<float> buf;

    Rig(double rate, int block, const juce::File& model = kNone, int ch = 0) : sr(rate), channel(ch), buf(2, block) {
        e.prepare(rate, block);
        pick(model);
    }
    void pick(const juce::File& m) { pick(channel, m); }
    void pick(int ch, const juce::File& m) {
        if (m == kNone) e.clearNamModel(ch);
        else check(e.loadNamModel(ch, m).isEmpty(), "load " + nameOf(m));
    }
    void block(const Signal& x, int n) {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                buf.setSample(c, i, x[(in + static_cast<size_t>(i)) % x.size()]);
        juce::AudioBuffer<float> b(buf.getArrayOfWritePointers(), 2, n);
        gAllocs = 0;
        gArmed = true;
        e.process(b, channel, p, stereo);
        gArmed = false;
        heap += gAllocs.load();
        out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + n);
        in += static_cast<size_t>(n);
    }
    void play(const Signal& x, double seconds) { // whole blocks
        for (const auto end = in + static_cast<size_t>(seconds * sr); in < end;)
            block(x, buf.getNumSamples());
        e.collectGarbage();
    }
};

float stepIn(const Signal& y, size_t from, size_t to) {
    float s = 0.0f;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, y.size()); ++i)
        s = std::max(s, std::isfinite(y[i]) ? std::abs(y[i] - y[i - 1]) : 1.0e9f);
    return s;
}
float peakIn(const Signal& y, size_t from, size_t to) {
    float s = 0.0f;
    for (size_t i = from; i < std::min(to, y.size()); ++i) s = std::max(s, std::isfinite(y[i]) ? std::abs(y[i]) : 1.0e9f);
    return s;
}

struct Worst {
    float ratio = 0.0f;
    std::string where;
    int over = 0, count = 0;
    void add(float r, const std::string& w) { ++count; over += r > 1.25f; if (r > ratio) { ratio = r; where = w; } }
    void print(const char* what) const {
        std::cout << what << ": worst " << ratio << " x steady (" << where << "), above 1.25: " << over << " of " << count << "\n";
    }
};

// Largest step of the model playing the tone steadily.
float steadyStep(const juce::File& m, double sr, int channel = 0) {
    static std::map<std::string, float> cache;
    const auto key = m.getFullPathName().toStdString() + "@" + std::to_string(sr) + "/" + std::to_string(channel);
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    Rig r(sr, 512, m, channel);
    r.play(tone(sr, 1.0), 0.5);
    return cache[key] = stepIn(r.out, static_cast<size_t>(0.3 * sr), r.out.size());
}

// Every ordered pair once.
std::vector<juce::File> tour(const std::vector<juce::File>& m) {
    std::vector<juce::File> t{m[0]};
    for (size_t i = 0; i < m.size(); ++i)
        for (size_t j = i + 1; j < m.size(); ++j) {
            if (t.back() != m[i]) t.push_back(m[i]);
            t.push_back(m[j]);
            t.push_back(m[i]);
        }
    return t;
}

std::string at(double sr, int block) { return " @ " + std::to_string(static_cast<int>(sr)) + "/" + std::to_string(block); }

void walk(const std::vector<juce::File>& route, double sr, int block, double phase, Worst& worst, const char* id, int channel = 0) {
    const auto x = tone(sr, 1.0, phase); // whole periods: the signal wraps around
    Rig r(sr, block, route[0], channel);
    r.play(x, 0.25);
    for (size_t k = 1; k < route.size(); ++k) {
        const auto from = r.out.size();
        r.pick(route[k]);
        r.play(x, 0.13);
        const float steady = std::max(steadyStep(route[k - 1], sr, channel), steadyStep(route[k], sr, channel));
        const auto what = nameOf(route[k - 1]) + " -> " + nameOf(route[k]) + at(sr, block);
        const float ratio = stepIn(r.out, from, r.out.size()) / steady;
        worst.add(ratio, what);
        check(ratio <= 1.25f, std::string(id) + " " + what + ": step " + std::to_string(ratio) + " x steady");
    }
    check(r.heap == 0, std::string(id) + " heap on the audio thread" + at(sr, block));
}

void continuity(const std::vector<juce::File>& models, const Signal& x, double sr, int block, const char* id) {
    // The old model plays on bit for bit for 30 ms, the new one is in after 45 ms (+ one block).
    for (size_t k = 0; k < models.size(); ++k) {
        const auto &a = models[k], &b = models[(k + 1) % models.size()];
        const auto what = std::string(id) + " " + nameOf(a) + " -> " + nameOf(b) + at(sr, block);
        Rig swapped(sr, block, a), control(sr, block, a), fresh(sr, block, b);
        for (auto* r : {&swapped, &control, &fresh}) r->play(x, 0.25);
        const auto from = swapped.out.size();
        swapped.pick(b);
        for (auto* r : {&swapped, &control, &fresh}) r->play(x, 0.5);
        const auto settle = static_cast<size_t>(0.030 * sr) - 1;
        check(std::equal(swapped.out.begin(), swapped.out.begin() + static_cast<std::ptrdiff_t>(from + settle), control.out.begin()),
              what + ": the old model plays on while the new one settles");
        float diff = 0.0f;
        for (size_t i = swapped.out.size() - static_cast<size_t>(0.1 * sr); i < swapped.out.size(); ++i)
            diff = std::max(diff, std::abs(swapped.out[i] - fresh.out[i]));
        const float peak = peakIn(fresh.out, fresh.out.size() - static_cast<size_t>(0.1 * sr), fresh.out.size());
        check(diff <= 0.02f * peak + 1.0e-4f, what + ": the new model plays (" + std::to_string(diff / peak) + ")");
    }
}

void underDi(const std::vector<juce::File>& models, const Signal& di, double sr, int block, Worst& worst) {
    const auto route = tour(models);
    std::map<std::string, Signal> steady;
    const double gap = 0.2, total = gap * static_cast<double>(route.size() + 1);
    for (const auto& m : models) {
        Rig r(sr, block, m);
        r.play(di, total + 0.2);
        steady[nameOf(m)] = r.out;
    }
    Rig r(sr, block, route[0]);
    r.play(di, gap);
    for (size_t k = 1; k < route.size(); ++k) {
        const auto from = r.out.size(), to = from + static_cast<size_t>(0.13 * sr);
        r.pick(route[k]);
        r.play(di, gap);
        const float s = std::max({stepIn(steady[nameOf(route[k - 1])], from, to), stepIn(steady[nameOf(route[k])], from, to)});
        const auto what = nameOf(route[k - 1]) + " -> " + nameOf(route[k]) + " at " + std::to_string(static_cast<double>(from) / sr) + " s" + at(sr, block);
        const float ratio = stepIn(r.out, from, to) / s;
        worst.add(ratio, what);
        check(ratio <= 1.25f, "S2 " + what + ": step " + std::to_string(ratio) + " x steady");
    }
    check(r.heap == 0, "S2 heap" + at(sr, block));
}

void quick(const std::vector<juce::File>& models, double sr, int block) {
    float steady = 0.0f;
    for (const auto& m : models) steady = std::max(steady, steadyStep(m, sr));
    const auto x = tone(sr, 1.0);
    for (const double gapMs : {1.0, 6.0, 17.0, 23.0, 38.0, 50.0}) {
        Rig r(sr, block, models[0]);
        r.play(x, 0.25);
        const auto from = r.out.size();
        for (int i = 1; i <= 24; ++i) {
            r.pick(models[static_cast<size_t>(i * 7 % 5) % models.size()]);
            r.play(x, gapMs * 0.001);
        }
        const auto last = models[1];
        r.pick(last);
        r.play(x, 0.6);
        const auto what = "S3 24 picks " + std::to_string(static_cast<int>(gapMs)) + " ms apart" + at(sr, block);
        const float ratio = stepIn(r.out, from, r.out.size()) / steady;
        check(ratio <= 1.25f, what + ": step " + std::to_string(ratio) + " x steady");
        Rig ref(sr, block, last);
        while (ref.in < r.in) ref.block(x, block);
        float diff = 0.0f;
        for (size_t i = r.out.size() - static_cast<size_t>(0.1 * sr); i < r.out.size(); ++i) diff = std::max(diff, std::abs(r.out[i] - ref.out[i]));
        check(diff <= 0.02f * peakIn(ref.out, ref.out.size() / 2, ref.out.size()) + 1.0e-4f, what + ": the last pick plays");
        check(r.heap == 0, what + ": heap");
    }
}

void silence(const std::vector<juce::File>& models, double sr, int block) {
    const Signal x(1024, 0.0f);
    Rig r(sr, block, models[0]);
    r.play(x, 0.2);
    const auto from = r.out.size();
    for (const auto& m : tour(models)) { r.pick(m); r.play(x, 0.1); }
    const float before = peakIn(r.out, 0, from), after = peakIn(r.out, from, r.out.size());
    check(after <= std::max(before, 1.0e-4f), "S6 a change in silence is silent: " + std::to_string(after) + at(sr, block));
}

// Something else happens while the new model settles or fades in; the pick must be there afterwards.
void interrupted(const std::vector<juce::File>& models, double sr, int block) {
    const auto x = tone(sr, 1.0);
    for (const double after : {0.004, 0.033})
        for (const auto& pair : {std::pair{models[0], models[1]}, std::pair{models[0], kNone}, std::pair{kNone, models[1]}})
            for (int kind = 0; kind < 7; ++kind) {
                Rig r(sr, block, pair.first);
                r.play(x, 0.2);
                r.pick(pair.second);
                r.play(x, after);
                switch (kind) {
                    case 0: r.channel = 1; r.play(x, 0.1); r.channel = 0; break;
                    case 1: for (int i = 0; i < 20; ++i) r.e.skipped(block); break;
                    case 2: r.e.reset(); break;
                    case 3: r.e.prepare(sr, block); break;
                    case 4: r.stereo = false; r.play(x, 0.1); r.stereo = true; break;
                    case 5: r.p.useNam = false; r.play(x, 0.1); r.p.useNam = true; break;
                    default: r.e.collectGarbage(); r.e.collectGarbage(); break;
                }
                r.play(x, 1.0);
                Rig ref(sr, block, pair.second);
                while (ref.in < r.in) ref.block(x, block);
                float diff = 0.0f;
                for (size_t i = r.out.size() - static_cast<size_t>(0.1 * sr); i < r.out.size(); ++i) diff = std::max(diff, std::abs(r.out[i] - ref.out[i]));
                const float peak = peakIn(ref.out, ref.out.size() / 2, ref.out.size());
                check(diff <= 0.02f * peak + 1.0e-4f, "S7 case " + std::to_string(kind) + ", " + nameOf(pair.first) + " -> " + nameOf(pair.second)
                      + ", " + std::to_string(after) + " s: the pick plays (" + std::to_string(diff / peak) + ")" + at(sr, block));
                check(r.heap == 0, "S7 heap" + at(sr, block));
            }
}

// The amp off, or reset(), ends a change at once: nothing of the old model is heard afterwards.
void endedEarly(const std::vector<juce::File>& models, double sr, int block) {
    const auto x = tone(sr, 1.0);
    for (const double after : {0.004, 0.033}) {
        Rig off(sr, block, models[0]), reset(sr, block, models[0]), fresh(sr, block, models[1]);
        for (auto* r : {&off, &reset}) { r->play(x, 0.2); r->pick(models[1]); r->play(x, after); }
        const auto what = " " + std::to_string(after) + " s into a change" + at(sr, block);
        reset.e.reset();
        reset.in = 0;
        reset.out.clear();
        for (auto* r : {&reset, &fresh}) r->play(x, 0.2);
        check(reset.out == fresh.out, "S7 after reset()" + what + ": as a new engine with the pick");
        off.e.skipped(block);
        const auto from = off.out.size();
        off.play(x, 0.2);
        const auto fade = static_cast<size_t>(0.015 * sr);
        bool ok = off.out[from] == 0.0f;
        for (size_t i = 0; i < fade; ++i) // linear from zero; the filters start in the middle of a note, hence the factor
            ok = ok && std::abs(off.out[from + i]) <= 10.0f * peakIn(fresh.out, 0, fresh.out.size()) * static_cast<float>(i) / static_cast<float>(fade) + 1.0e-6f;
        check(ok, "S7 the amp off and on" + what + ": the pick fades in");
    }
}

void notHeard(const std::vector<juce::File>& models, double sr, int block) {
    const auto x = tone(sr, 1.0);
    for (const bool off : {false, true}) {
        Rig r(sr, block, models[0]), control(sr, block, models[0]);
        for (auto* e : {&r, &control}) { e->p.useNam = !off; e->play(x, 0.2); }
        r.pick(off ? 0 : 1, models[1]);
        for (auto* e : {&r, &control}) e->play(x, 0.2);
        r.pick(off ? 0 : 1, kNone);
        for (auto* e : {&r, &control}) e->play(x, 0.2);
        check(r.out == control.out, std::string("S8 not heard: ") + (off ? "NAM switched off" : "another channel") + at(sr, block));
    }
}

void bench(const std::vector<juce::File>& models) {
    std::cout << "model pair, rate/block, stereo: block time as % of its budget: steady median / p99, change median / p99 / max\n";
    for (const double sr : {48000.0, 96000.0})
        for (const int block : {32, 64, 512})
            for (size_t k = 0; k < models.size(); ++k) {
                const auto &a = models[k], &b = models[(k + 1) % models.size()];
                const auto x = tone(sr, 1.0);
                Rig r(sr, block, a);
                r.play(x, 0.3);
                std::vector<double> steady, change;
                const auto run = [&](double seconds, std::vector<double>& to) {
                    for (const auto end = r.in + static_cast<size_t>(seconds * sr); r.in < end;) {
                        const auto t = std::chrono::steady_clock::now();
                        r.block(x, block);
                        to.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() * sr / block * 100.0);
                    }
                };
                for (int i = 0; i < 20; ++i) {
                    r.pick(i % 2 == 0 ? b : a);
                    run(0.043, change);
                    run(0.05, steady);
                    r.e.collectGarbage();
                }
                std::sort(steady.begin(), steady.end());
                std::sort(change.begin(), change.end());
                const auto q = [](const std::vector<double>& v, double p) { return v[static_cast<size_t>(p * static_cast<double>(v.size() - 1))]; };
                std::cout << nameOf(a) << " <-> " << nameOf(b) << at(sr, block) << ": " << q(steady, 0.5) << " / " << q(steady, 0.99) << ", "
                          << q(change, 0.5) << " / " << q(change, 0.99) << " / " << change.back() << "\n";
            }
}
} // namespace

int main(int argc, char** argv) {
    std::vector<juce::File> models{example("A2.nam"), example("wavenet.nam"), example("lstm.nam"), example("wavenet_a1_standard.nam")};
    juce::File diFile, extra;
    std::vector<juce::File> benchModels;
    bool benching = false;
    for (int i = 1; i < argc; ++i) {
        const juce::String a(argv[i]);
        if (a == "--bench") benching = true;
        else if (a == "--models" && i + 1 < argc) extra = juce::File(juce::String(argv[++i]));
        else if (a.endsWith(".nam")) benchModels.push_back(juce::File(a));
        else diFile = juce::File(a);
    }
    if (benching) {
        bench(benchModels.size() > 1 ? benchModels : std::vector<juce::File>{models[3], models[0]});
        return 0;
    }
    const auto dir = juce::File::createTempFile("amp_swap");
    dir.createDirectory();
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<double> rates{44100.0, 48000.0, 96000.0};
    steadyStep(models[0], 48000.0); // one-off allocations of the libraries come before the count
    { std::vector<juce::File> warm{models}; for (const auto& m : warm) Rig(48000.0, 64, m); }
    Worst s1, s2, s4, s5, owner;

    if (extra != kNone) { // the user's captures, never part of the repository
        auto found = extra.findChildFiles(juce::File::findFiles, true, "*.nam");
        found.sort();
        std::vector<juce::File> some;
        for (int i = 0; i < 5 && i < found.size(); ++i) some.push_back(found[i * found.size() / std::min(5, found.size())]);
        for (const double sr : rates) for (const int block : {64, 512}) walk(tour(some), sr, block, 0.0, owner, "own");
        owner.print("own models, tone");
        std::cout << gRun - gFail << " / " << gRun << "\n";
        dir.deleteRecursively();
        return gFail == 0 ? 0 : 1;
    }

    const auto route = tour(models);
    for (const double sr : rates) {
        for (const int block : {1, 64, 512, 4096}) walk(route, sr, block, 0.0, s1, "S1");
        continuity(models, tone(sr, 1.0), sr, 64, "S1");
    }
    for (int k = 1; k < 8; ++k) walk(route, 48000.0, 64, k / 8.0, s1, "S1");
    s1.print("S1 tone");

    if (diFile != kNone) {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(diFile));
        check(reader != nullptr, "S2 read the DI");
        if (reader != nullptr) {
            juce::AudioBuffer<float> b(static_cast<int>(reader->numChannels), static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 480000)));
            reader->read(&b, 0, b.getNumSamples(), 0, true, true);
            const Signal di(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
            for (const double sr : rates) for (const int block : {64, 512}) underDi(models, di, sr, block, s2);
            continuity(models, di, 48000.0, 512, "S2");
            s2.print("S2 DI");
        }
    }

    const std::vector<juce::File> mixed{models[0], models[1], kNone, models[3], models[2]};
    for (const double sr : rates) {
        quick(models, sr, 64);
        quick(mixed, sr, 64);
        walk(tour({writeLstm(dir, 44100.0), writeLstm(dir, 48000.0), writeLstm(dir, 96000.0), models[0]}), sr, 64, 0.0, s4, "S4");
        for (int ch = 0; ch < 4; ++ch)
            walk({models[0], kNone, models[1], kNone, models[3], kNone, models[2], kNone}, sr, ch % 2 ? 64 : 512, 0.0, s5, "S5", ch);
        silence(mixed, sr, 64);
        notHeard(models, sr, 64);
    }
    quick(mixed, 48000.0, 1);
    s4.print("S4 rates");
    s5.print("S5 built-in");
    interrupted(models, 48000.0, 64);
    endedEarly(models, 48000.0, 64);
    endedEarly(models, 96000.0, 512);
    interrupted(models, 44100.0, 512);

    { // an engine nobody has prepared
        NamAmpEngine e;
        AmpChannelParams p;
        juce::AudioBuffer<float> b(2, 64);
        b.clear();
        e.process(b, 0, p, true);
        check(e.loadNamModel(0, models[0]).isEmpty(), "S9 load");
        e.process(b, 0, p, true);
        e.process(b, 0, p, true);
        check(std::isfinite(b.getMagnitude(0, 64)), "S9 without prepare()");
    }
    { // everything is freed, also when the engine goes in the middle of a change
        const long before = gLive;
        {
            Rig r(48000.0, 64, models[0]);
            const auto x = tone(48000.0, 1.0);
            r.play(x, 0.1);
            r.pick(models[1]);
            r.play(x, 0.01);
            r.pick(models[2]);
        }
        const long left = gLive - before;
        check(left == 0, "S9 leak: " + std::to_string(left));
    }
    dir.deleteRecursively();
    std::cout << gRun - gFail << " / " << gRun << " in " << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s\n";
    return gFail == 0 ? 0 : 1;
}
