// Guitar Synth // Overlord (v3 stage 19): core, satellite processor, editor and audio Poly evaluation.
// Usage: buzzrig_synth_test [editor-snapshot.png]
#include "note_tracker_synth.h"
#include "satellite/SynthSatelliteProcessor.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <random>
#include <set>

static thread_local bool gCount = false;  // the processBlock thread only: JUCE timer / loader threads may allocate meanwhile
static std::atomic<long> gAllocs{0};
void* operator new(std::size_t n) {
    if (gCount)
        ++gAllocs;
    if (void* p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using buzzrig::ChordAnalyzer;
using buzzrig::GuitarSynth;
using buzzrig::satellite::SynthSatelliteProcessor;

static int gFailed = 0, gChecks = 0;
static void check(bool ok, const char* what) {
    ++gChecks;
    if (!ok) {
        ++gFailed;
        std::printf("FAIL: %s\n", what);
    }
}

// ---------------------------------------------------------------- core runner
struct Ev {
    long at;
    int status, d1, d2;
};
struct Run {
    std::vector<float> out;
    std::vector<std::pair<long, int>> starts; // (sample, note), observed once per block
};
static Run run(GuitarSynth& s, const GuitarSynth::Params& p, const std::vector<float>& in, std::vector<Ev> events,
               int block, double sr = 48000.0, bool transport = false, double bpm = 120.0, long stopAt = -1) {
    Run r;
    r.out = in;
    int lastNote = 0;
    bool lastGate = false;
    std::array<GuitarSynth::MidiEvent, 64> midi{};
    size_t next = 0;
    for (long pos = 0; pos < static_cast<long>(in.size()); pos += block) {
        const int n = static_cast<int>(std::min<long>(block, static_cast<long>(in.size()) - pos));
        int count = 0;
        while (next < events.size() && events[next].at < pos + n) {
            const auto& e = events[next++];
            midi[static_cast<size_t>(count++)] = {static_cast<int>(e.at - pos), static_cast<std::uint8_t>(e.status),
                                                  static_cast<std::uint8_t>(e.d1), static_cast<std::uint8_t>(e.d2)};
        }
        GuitarSynth::Transport t;
        t.available = transport;
        t.playing = transport && (stopAt < 0 || pos < stopAt);
        t.bpm = bpm;
        t.ppq = static_cast<double>(pos) * bpm / (60.0 * sr);
        s.setParams(p);
        s.process(r.out.data() + pos, nullptr, n, midi.data(), count, t);
        const auto v = s.voice(0);
        if (v.gate && (!lastGate || v.midiNote != lastNote))
            r.starts.push_back({pos, v.midiNote});
        lastGate = v.gate;
        lastNote = v.midiNote;
    }
    return r;
}
static GuitarSynth::Params plain() {
    GuitarSynth::Params p;
    p.wave = buzzrig::BandlimitedOsc::Sine;
    p.cutoffHz = 12000.0f;
    p.resonance = 0.0f;
    p.envMod = 0.0f;
    p.sustain = 100.0f;
    p.mix = 100.0f;
    return p;
}
static std::unique_ptr<GuitarSynth> makeSynth(const GuitarSynth::Params& p, double sr = 48000.0) {
    auto s = std::make_unique<GuitarSynth>();
    s->setParams(p);
    s->prepare(sr);
    return s;
}
static float peakOf(const std::vector<float>& v, long a, long b) {
    float m = 0;
    for (long i = std::max(0L, a); i < std::min<long>(b, static_cast<long>(v.size())); ++i)
        m = std::max(m, std::abs(v[static_cast<size_t>(i)]));
    return m;
}

// ---------------------------------------------------------------- oscillators / filter
// Level of the strongest non-harmonic component relative to the fundamental (dB), Blackman-Harris DFT.
static double aliasDb(int wave, double f0, double sr) {
    const int n = 8192;
    buzzrig::BandlimitedOsc osc;
    std::vector<double> x(n);
    const float dt = static_cast<float>(f0 / sr);
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * notesynth::kPi * i / n;
        x[static_cast<size_t>(i)] = osc.tick(wave, dt)
            * (0.35875 - 0.48829 * std::cos(a) + 0.14128 * std::cos(2 * a) - 0.01168 * std::cos(3 * a));
    }
    double fund = 0, alias = 0;
    for (int k = 4; k < n / 2; ++k) {
        double re = 0, im = 0;
        for (int i = 0; i < n; ++i) {
            const double a = 2.0 * notesynth::kPi * k * i / n;
            re += x[static_cast<size_t>(i)] * std::cos(a);
            im += x[static_cast<size_t>(i)] * std::sin(a);
        }
        const double mag = std::sqrt(re * re + im * im), hz = k * sr / n;
        const double h = std::round(hz / f0);
        if (h >= 1 && std::abs(hz - h * f0) < 6.0 * sr / n) {
            if (h == 1)
                fund = std::max(fund, mag);
        } else if (hz < 16000.0) {
            alias = std::max(alias, mag);
        }
    }
    return 20.0 * std::log10(alias / fund);
}
static double filterDb(bool slope24, double hz) {
    buzzrig::SvfLowPass a, b;
    const double sr = 48000.0;
    const float g = static_cast<float>(std::tan(notesynth::kPi * 1000.0 / sr));
    double peak = 0;
    for (int i = 0; i < 48000; ++i) {
        float y = static_cast<float>(std::sin(2 * notesynth::kPi * hz * i / sr));
        y = a.tick(y, g, slope24 ? 1.8478f : 1.4142f);
        if (slope24)
            y = b.tick(y, g, 1.0f / 1.3066f);
        if (i > 24000)
            peak = std::max(peak, static_cast<double>(std::abs(y)));
    }
    return 20.0 * std::log10(peak);
}

static void testDsp() {
    const char* names[] = {"sine", "tri", "saw", "square", "sawsub"};
    for (int w = 0; w < 5; ++w) {
        const double f = w == 4 ? 2 * 1244.5 : 1244.5; // sub at half the frequency is harmonic of f/2
        const double db = aliasDb(w, f, 48000.0);
        if (w != 4) {
            std::printf("alias %-6s 1244.5 Hz @48k: %.1f dB\n", names[w], db);
            check(db < -55.0, "oscillator aliasing below -55 dB");
        }
    }
    const double s12 = filterDb(false, 4000.0) - filterDb(false, 8000.0);
    const double s24 = filterDb(true, 4000.0) - filterDb(true, 8000.0);
    std::printf("filter slope 4k->8k (fc 1k): 12 dB mode %.1f dB, 24 dB mode %.1f dB\n", s12, s24);
    check(s12 > 11.0 && s12 < 15.0, "12 dB/oct slope");
    check(s24 > 23.0 && s24 < 29.0, "24 dB/oct slope");
}

// ---------------------------------------------------------------- envelope, MIDI, arp
static void testEnvelope() {
    auto p = plain();
    p.source = GuitarSynth::Source::Midi;
    p.attackMs = 50;
    p.decayMs = 100;
    p.sustain = 50;
    p.releaseMs = 200;
    auto s = makeSynth(p);
    std::vector<float> in(48000, 0.0f);
    const Run r = run(*s, p, in, {{4800, 0x90, 69, 127}, {24000, 0x80, 69, 0}}, 1);
    check(peakOf(r.out, 0, 4800) == 0.0f, "silent before note on, sample accurate");
    check(peakOf(r.out, 4801, 4900) > 0.0f, "starts at the event offset");
    const float top = peakOf(r.out, 4800 + 2300, 4800 + 2600), sus = peakOf(r.out, 18000, 24000),
                attackHalf = peakOf(r.out, 4800 + 1100, 4800 + 1300);
    std::printf("ADSR: attack-half/peak %.2f, sustain/peak %.2f\n", attackHalf / top, sus / top);
    check(std::abs(attackHalf / top - 0.52f) < 0.08f, "linear attack");
    check(std::abs(sus / top - 0.5f) < 0.05f, "sustain level");
    check(peakOf(r.out, 24000 + 4700, 24000 + 4900) < 0.08f * sus && peakOf(r.out, 24000 + 4700, 24000 + 4900) > 0.0f,
          "release time (-30 dB at half time)");
    check(peakOf(r.out, 24000 + 9700, 48000) == 0.0f && s->soundingVoices() == 0, "release ends in silence");
}

static void testMidi() {
    std::vector<float> in(48000, 0.0f);
    for (auto mode : {GuitarSynth::Mode::Mono, GuitarSynth::Mode::Poly}) {
        auto p = plain();
        p.source = GuitarSynth::Source::Midi;
        p.mode = mode;
        p.releaseMs = 20;
        const bool poly = mode == GuitarSynth::Mode::Poly;
        {
            auto s = makeSynth(p);
            run(*s, p, in, {{0, 0x90, 60, 100}, {10, 0x90, 64, 100}, {20, 0x90, 67, 100}}, 256);
            check(s->gatedVoices() == (poly ? 3 : 1), poly ? "MIDI poly: three voices" : "MIDI mono: one voice");
        }
        {
            auto s = makeSynth(p);
            run(*s, p, in, {{0, 0x90, 60, 100}, {10, 0x90, 64, 100}, {100, 0x80, 60, 0}, {110, 0x90, 64, 0}}, 256);
            check(s->soundingVoices() == 0, "note off (both forms) releases");
        }
        {
            auto s = makeSynth(p);
            run(*s, p, in, {{0, 0x90, 60, 100}, {100, 0xb0, 64, 127}, {200, 0x80, 60, 0}}, 256);
            check(s->gatedVoices() == 1, "sustain pedal holds");
            run(*s, p, in, {{0, 0xb0, 64, 0}}, 256);
            check(s->soundingVoices() == 0, "pedal up releases");
        }
        for (int cc : {120, 123, 121}) {
            auto s = makeSynth(p);
            std::vector<Ev> e{{0, 0xb0, 64, 127}, {1, 0x90, 60, 100}, {2, 0x90, 64, 100}, {100, 0x80, 60, 0},
                              {101, 0x80, 64, 0}, {200, 0xb0, cc, 0}};
            run(*s, p, in, e, 256);
            check(s->soundingVoices() == 0, "CC 120/123/121 leaves no voice");
        }
        {
            auto s = makeSynth(p);
            run(*s, p, in, {{0, 0x90, 60, 100}, {10, 0x90, 64, 100}}, 256, 48000.0, true, 120.0, 12000);
            check(s->soundingVoices() == 0, "transport stop releases");
        }
        { // bypass, then re-enable: nothing comes back and a release during bypass is honoured
            auto s = makeSynth(p);
            run(*s, p, in, {{0, 0x90, 60, 100}}, 256);
            auto b = p;
            b.bypass = true;
            const Run r = run(*s, b, in, {{100, 0x80, 60, 0}}, 256);
            check(s->soundingVoices() == 0 && peakOf(r.out, 4800, 48000) == 0.0f, "bypass releases");
            run(*s, p, in, {}, 256);
            check(s->soundingVoices() == 0, "no stuck note after bypass");
        }
        { // random MIDI, then everything off
            auto s = makeSynth(p);
            std::mt19937 rng(7);
            std::vector<Ev> e;
            std::set<std::pair<int, int>> down;
            for (long at = 0; at < 40000; at += 37) {
                const int ch = static_cast<int>(rng() % 2), note = 40 + static_cast<int>(rng() % 12);
                const int what = static_cast<int>(rng() % 10);
                if (what < 4) {
                    e.push_back({at, 0x90 | ch, note, 90});
                    down.insert({ch, note});
                } else if (what < 8) {
                    e.push_back({at, 0x80 | ch, note, 0});
                    down.erase({ch, note});
                } else {
                    e.push_back({at, 0xb0 | ch, 64, what == 8 ? 127 : 0});
                }
            }
            for (const auto& d : down)
                e.push_back({41000, 0x80 | d.first, d.second, 0});
            e.push_back({41001, 0xb0, 64, 0});
            e.push_back({41001, 0xb1, 64, 0});
            run(*s, p, in, e, 128);
            check(s->soundingVoices() == 0, "random MIDI leaves no hanging voice");
        }
    }
    { // audio sources never listen to MIDI
        for (auto mode : {GuitarSynth::Mode::Mono, GuitarSynth::Mode::Poly}) {
            auto p = plain();
            p.mode = mode;
            auto s = makeSynth(p);
            const Run r = run(*s, p, in, {{0, 0x90, 60, 100}, {1, 0x90, 64, 100}}, 256);
            check(peakOf(r.out, 0, 48000) == 0.0f && s->soundingVoices() == 0, "audio Mono/Poly ignore MIDI");
        }
    }
}

static void testArp() {
    auto p = plain();
    p.mode = GuitarSynth::Mode::Arp;
    p.releaseMs = 10;
    p.attackMs = 1;
    std::vector<float> in(96000, 0.0f);
    const std::vector<Ev> chord{{0, 0x90, 67, 100}, {0, 0x90, 60, 100}, {0, 0x90, 64, 100}};
    auto s = makeSynth(p);
    const Run r = run(*s, p, in, chord, 1, 48000.0, true, 120.0); // 1/8 = 12000 samples
    bool timing = r.starts.size() == 8, order = timing;
    const int up[] = {60, 64, 67};
    for (size_t i = 0; i < r.starts.size() && i < 8; ++i) {
        timing = timing && std::abs(r.starts[i].first - static_cast<long>(i) * 12000) <= 1;
        order = order && r.starts[i].second == up[i % 3];
    }
    check(timing, "arp: a step every 1/8 on the grid (<= 1 sample)");
    check(order, "arp: upwards order");
    for (int block : {64, 333, 1024}) {
        auto s2 = makeSynth(p);
        const Run r2 = run(*s2, p, in, chord, block, 48000.0, true, 120.0);
        float diff = 0;
        for (size_t i = 0; i < in.size(); ++i)
            diff = std::max(diff, std::abs(r2.out[i] - r.out[i]));
        check(diff < 1.0e-4f, "arp: independent of block size");
    }
    {
        auto s2 = makeSynth(p);
        const Run r2 = run(*s2, p, in, chord, 256, 48000.0, true, 120.0, 0); // stopped transport
        check(r2.starts.empty() && peakOf(r2.out, 0, 96000) == 0.0f, "arp silent while the transport is stopped");
    }
    {
        auto s2 = makeSynth(p);
        const Run r2 = run(*s2, p, in, chord, 256, 48000.0, true, 120.0, 30000);
        check(s2->soundingVoices() == 0 && peakOf(r2.out, 36000, 96000) == 0.0f, "arp: stop releases");
    }
    {
        auto s2 = makeSynth(p);
        const Run r2 = run(*s2, p, in, chord, 256); // no host transport: free run
        check(r2.starts.size() == 8, "arp free-runs without a host transport");
    }
    {
        auto s2 = makeSynth(p);
        auto e = chord;
        for (int n : {60, 64, 67})
            e.push_back({40000, 0x80, n, 0});
        run(*s2, p, in, e, 256, 48000.0, true);
        check(s2->soundingVoices() == 0, "arp: key release stops it");
    }
}

// ---------------------------------------------------------------- audio Mono (M8)
static void testMono() {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        std::vector<double> delays;
        long good = 0, total = 0;
        for (const auto& timbre : notesynth::kTimbres)
            for (int midi : {33, 35}) { // A1, B1
                auto p = plain();
                p.releaseMs = 30;
                auto s = makeSynth(p, sr);
                const std::vector<notesynth::Note> notes{{0.2, 1.2, static_cast<double>(midi)}};
                auto in = notesynth::render(notes, timbre, sr, 1.6);
                bool started = false;
                const int block = 32;
                for (long pos = 0; pos + block <= static_cast<long>(in.size()); pos += block) {
                    s->setParams(p);
                    s->process(in.data() + pos, nullptr, block, nullptr, 0, {});
                    const auto v = s->voice(0);
                    const double t = static_cast<double>(pos + block) / sr;
                    if (!started && v.gate) {
                        delays.push_back((t - 0.2) * 1000.0);
                        started = true;
                    }
                    if (t > 0.3 && t < 1.15) {
                        ++total;
                        good += v.gate && std::abs(1200.0 * std::log2(v.frequencyHz / notesynth::hz(midi))) <= 35.0;
                    }
                }
                check(started, "audio Mono starts on A1/B1");
                check(s->soundingVoices() == 0, "audio Mono releases after the note");
            }
        std::sort(delays.begin(), delays.end());
        const double p95 = delays.empty() ? 1e9 : delays.back();
        const double pct = 100.0 * static_cast<double>(good) / static_cast<double>(total);
        std::printf("audio Mono %.0f Hz: A1/B1 stable frames in +-35 c %.2f %%, onset max %.1f ms\n", sr, pct, p95);
        check(pct >= 95.0, "M8 Mono >= 95 % stable frames");
        check(p95 <= 60.0, "M8 Mono onset <= 60 ms");
    }
}

// ---------------------------------------------------------------- audio Poly (M8)
struct Stim {
    std::vector<int> notes;
    std::vector<float> audio;
};
// Karplus-Strong string with a random pick position: a second, structurally different guitar model.
static std::vector<float> pluck(double hz, double sr, double seconds, std::mt19937& rng) {
    const double period = sr / hz - 0.5;
    const int n = static_cast<int>(period);
    const double frac = period - n;
    std::vector<double> line(static_cast<size_t>(n + 2), 0.0), excite(static_cast<size_t>(n + 2), 0.0);
    std::uniform_real_distribution<double> white(-1.0, 1.0);
    double low = 0;
    for (auto& v : excite) {
        low += 0.45 * (white(rng) - low);
        v = low;
    }
    const int pickAt = std::max(1, static_cast<int>(n * std::uniform_real_distribution<double>(0.12, 0.3)(rng)));
    for (size_t i = 0; i < line.size(); ++i)
        line[i] = excite[i] - excite[(i + line.size() - static_cast<size_t>(pickAt)) % line.size()];
    std::vector<float> out(static_cast<size_t>(seconds * sr), 0.0f);
    std::vector<double> buf(static_cast<size_t>(n + 2), 0.0);
    double prev = 0, peak = 1e-9;
    for (size_t i = 0; i < out.size(); ++i) {
        const size_t len = buf.size();
        const double a = buf[(i + len - static_cast<size_t>(n)) % len], b = buf[(i + len - static_cast<size_t>(n) - 1) % len];
        const double d = a + frac * (b - a);
        const double y = (i < line.size() ? line[i] : 0.0) + 0.997 * 0.5 * (d + prev);
        prev = d;
        buf[i % len] = y;
        out[i] = static_cast<float>(y);
        peak = std::max(peak, std::abs(y));
    }
    for (auto& v : out)
        v = static_cast<float>(v / peak * 0.3);
    return out;
}

static std::vector<Stim> makeChords(const std::vector<std::vector<int>>& shapes, int lowRoot, int highRoot,
                                    int count, double sr, uint32_t seed, bool karplus) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    std::vector<Stim> all;
    for (int c = 0; c < count; ++c) {
        const auto& shape = shapes[static_cast<size_t>(c) % shapes.size()];
        const int root = lowRoot + static_cast<int>(rng() % static_cast<unsigned>(highRoot - lowRoot + 1));
        Stim st;
        st.audio.assign(static_cast<size_t>(1.4 * sr), 0.0f);
        const auto& timbre = notesynth::kTimbres[rng() % 4];
        for (size_t k = 0; k < shape.size(); ++k) {
            const int midi = root + shape[k];
            st.notes.push_back(midi);
            const double detune = (unit(rng) - 0.5) * 0.16, start = 0.1 + unit(rng) * 0.012,
                         gain = 0.6 + 0.4 * unit(rng);
            std::vector<float> one;
            if (karplus) {
                one = pluck(notesynth::hz(midi + detune), sr, 1.4 - start, rng);
                one.insert(one.begin(), static_cast<size_t>(start * sr), 0.0f);
            } else {
                one = notesynth::render({{start, 1.3, midi + detune}}, timbre, sr, 1.4, 0.3, 0.0003,
                                        static_cast<uint32_t>(rng()));
            }
            for (size_t i = 0; i < std::min(one.size(), st.audio.size()); ++i)
                st.audio[i] += static_cast<float>(gain) * one[i] / static_cast<float>(shape.size()) * 1.5f;
        }
        all.push_back(std::move(st));
    }
    return all;
}

struct Score {
    double precision = 0, recall = 0, exact = 0, p95ms = 0;
};
static Score evaluate(const std::vector<Stim>& set, double sr) {
    auto an = std::make_unique<ChordAnalyzer>();
    long tp = 0, predicted = 0, truth = 0, frames = 0, exact = 0;
    std::vector<double> first;
    for (const auto& st : set) {
        an->prepare(sr);
        const long frame = static_cast<long>(sr * 0.01);
        bool found = false;
        for (long i = 0; i < static_cast<long>(st.audio.size()); ++i) {
            an->push(st.audio[static_cast<size_t>(i)]);
            const double t = static_cast<double>(i) / sr;
            if (!found && an->chord().count == static_cast<int>(st.notes.size())) {
                std::set<int> got;
                for (int k = 0; k < an->chord().count; ++k)
                    got.insert(an->chord().notes[static_cast<size_t>(k)].midiNote);
                if (got == std::set<int>(st.notes.begin(), st.notes.end())) {
                    found = true;
                    first.push_back((t - 0.1) * 1000.0);
                }
            }
            if (i % frame == 0 && t >= 0.35 && t < 1.25) { // stable part: 250 ms after the attack
                const auto& c = an->chord();
                int hit = 0;
                for (int k = 0; k < c.count; ++k)
                    hit += std::find(st.notes.begin(), st.notes.end(), c.notes[static_cast<size_t>(k)].midiNote)
                           != st.notes.end();
                tp += hit;
                predicted += c.count;
                truth += static_cast<long>(st.notes.size());
                ++frames;
                exact += hit == c.count && c.count == static_cast<int>(st.notes.size());
            }
        }
    }
    std::sort(first.begin(), first.end());
    Score s;
    s.precision = 100.0 * static_cast<double>(tp) / static_cast<double>(std::max(1L, predicted));
    s.recall = 100.0 * static_cast<double>(tp) / static_cast<double>(std::max(1L, truth));
    s.exact = 100.0 * static_cast<double>(exact) / static_cast<double>(std::max(1L, frames));
    s.p95ms = first.empty() ? -1 : first[static_cast<size_t>(0.95 * static_cast<double>(first.size() - 1))];
    return s;
}
static Score report(const char* name, const std::vector<Stim>& set, double sr) {
    const Score s = evaluate(set, sr);
    std::printf("  %-34s P %5.1f  R %5.1f  exact frames %5.1f %%  first-correct p95 %.0f ms\n", name, s.precision,
                s.recall, s.exact, s.p95ms);
    return s;
}

static void testPoly() {
    const std::vector<std::vector<int>> dyads{{0, 3}, {0, 4}, {0, 5}, {0, 7}, {0, 8}, {0, 9}};
    const std::vector<std::vector<int>> triads{{0, 4, 7}, {0, 3, 7}, {0, 3, 6}, {0, 5, 7}, {0, 2, 7}, {0, 3, 8}, {0, 5, 9}};
    std::printf("audio Poly (synthetic; P = note precision, R = note recall):\n");
    // Tuning set (seed 1) was used to set the constants; hold-out sets use other seeds / another string model.
    report("tune dyads E2..E4", makeChords(dyads, 40, 64, 60, 48000, 1, false), 48000);
    report("tune triads E2..E4", makeChords(triads, 40, 64, 70, 48000, 1, false), 48000);
    std::vector<Score> hold;
    hold.push_back(report("hold-out dyads E2..E4", makeChords(dyads, 40, 64, 120, 48000, 1001, false), 48000));
    hold.push_back(report("hold-out triads E2..E4", makeChords(triads, 40, 64, 140, 48000, 2002, false), 48000));
    hold.push_back(report("hold-out KS dyads E2..E4", makeChords(dyads, 40, 64, 120, 48000, 3003, true), 48000));
    hold.push_back(report("hold-out KS triads E2..E4", makeChords(triads, 40, 64, 140, 48000, 4004, true), 48000));
    report("hold-out dyads A1..D#2", makeChords(dyads, 33, 39, 60, 48000, 5005, false), 48000);
    report("hold-out triads A1..D#2", makeChords(triads, 33, 39, 70, 48000, 6006, false), 48000);
    report("hold-out octave dyads E2..E4", makeChords({{0, 12}}, 40, 64, 40, 48000, 7007, false), 48000);
    report("hold-out single notes E2..E5", makeChords({{0}}, 40, 76, 60, 48000, 8008, false), 48000);
    report("hold-out triads 44.1 kHz", makeChords(triads, 40, 64, 70, 44100, 2002, false), 44100);
    report("hold-out triads 96 kHz", makeChords(triads, 40, 64, 70, 96000, 2002, false), 96000);
    // Stress sets, added after tuning and never used for it (report only).
    std::printf("  stress (not used for tuning):\n");
    for (int kind = 0; kind < 4; ++kind) {
        std::mt19937 rng(static_cast<uint32_t>(900 + kind));
        std::uniform_real_distribution<double> white(-1.0, 1.0);
        std::vector<Stim> set;
        for (int c = 0; c < 70; ++c) {
            const auto& shape = c % 2 ? triads[rng() % triads.size()] : dyads[rng() % dyads.size()];
            const int root = 40 + static_cast<int>(rng() % 25);
            Stim st;
            st.audio.assign(67200, 0.0f);
            for (size_t k = 0; k < shape.size(); ++k) {
                st.notes.push_back(root + shape[k]);
                const double detune = kind == 2 ? white(rng) * 0.25 : 0.0;
                const double start = 0.1 + (kind == 0 ? 0.025 * static_cast<double>(k) : 0.0); // 25 ms strum
                const double gain = kind == 1 && k == shape.size() - 1 ? 0.25 : 1.0;          // one note -12 dB
                auto one = pluck(notesynth::hz(root + shape[k] + detune), 48000, 1.4 - start, rng);
                one.insert(one.begin(), static_cast<size_t>(start * 48000), 0.0f);
                for (size_t i = 0; i < std::min(one.size(), st.audio.size()); ++i)
                    st.audio[i] += static_cast<float>(gain * 0.5) * one[i];
            }
            if (kind == 3)
                for (auto& v : st.audio)
                    v += static_cast<float>(0.008 * white(rng)); // about -42 dBFS noise
            set.push_back(std::move(st));
        }
        const char* names[] = {"25 ms strum", "one note -12 dB", "detune +-25 cents", "noise -42 dBFS"};
        report(names[kind], set, 48000);
    }
    double worstP = 100, worstR = 100;
    for (const auto& s : hold) {
        worstP = std::min(worstP, s.precision);
        worstR = std::min(worstR, s.recall);
    }
    // The goal is reported, not asserted: the status of the card depends on it.
    std::printf("M8 audio Poly goal >= 90 %% (hold-out E2..E4 worst P %.1f, R %.1f): %s\n", worstP, worstR,
                worstP >= 90.0 && worstR >= 90.0 ? "MET on synthetics" : "NOT MET");
    check(worstP > 60.0 && worstR > 60.0, "audio Poly regression floor");

    auto p = plain();
    p.mode = GuitarSynth::Mode::Poly;
    p.releaseMs = 30;
    auto s = makeSynth(p);
    auto st = makeChords({{0, 4, 7}}, 48, 48, 1, 48000, 11, false)[0];
    st.audio.resize(96000, 0.0f);
    std::vector<float> head(st.audio.begin(), st.audio.begin() + 48000);
    run(*s, p, head, {}, 256);
    check(s->gatedVoices() == 3, "audio Poly drives three voices for a C major triad");
    run(*s, p, std::vector<float>(48000, 0.0f), {}, 256);
    check(s->soundingVoices() == 0, "audio Poly releases on silence");
}

// ---------------------------------------------------------------- processor, state, editor
struct Head : juce::AudioPlayHead {
    double ppq = 0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo i;
        i.setPpqPosition(ppq);
        i.setBpm(120.0);
        i.setIsPlaying(playing);
        return i;
    }
};

static void set(SynthSatelliteProcessor& proc, const char* id, float value) {
    auto* p = proc.getValueTreeState().getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

static void testProcessor(const char* snapshot) {
    auto proc = std::make_unique<SynthSatelliteProcessor>();
    check(proc->getLatencySamples() == 0 && proc->acceptsMidi(), "zero latency, accepts MIDI");
    check(proc->getValueTreeState().getParameter("mix") != nullptr
              && proc->getParameters().size() == 13 && proc->getBypassParameter() != nullptr,
          "13 parameters and a host bypass parameter");
    for (auto* p : proc->getParameters())
        check(dynamic_cast<juce::AudioProcessorParameterWithID*>(p)->getVersionHint() == 1, "versionHint 1");

    proc->setPlayConfigDetails(2, 2, 48000, 512);
    proc->prepareToPlay(48000, 512);
    Head head;
    proc->setPlayHead(&head);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    midi.ensureSize(4096);
    auto fill = [&buf] {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                buf.setSample(ch, i, 0.1f * std::sin(0.03f * static_cast<float>(i) + static_cast<float>(ch)));
    };
    auto unchanged = [&buf] {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                if (buf.getSample(ch, i) != 0.1f * std::sin(0.03f * static_cast<float>(i) + static_cast<float>(ch)))
                    return false;
        return true;
    };
    set(*proc, "mix", 0);
    proc->prepareToPlay(48000, 512);
    fill();
    proc->processBlock(buf, midi);
    check(unchanged(), "mix 0 is bit exact dry");
    set(*proc, "mix", 100);
    set(*proc, "bypass", 1);
    proc->prepareToPlay(48000, 512);
    fill();
    proc->processBlock(buf, midi);
    check(unchanged(), "bypass is bit exact dry");
    set(*proc, "bypass", 0);

    // Allocations and callback time over every mode/source, with MIDI and an audio signal.
    auto sig = makeChords({{0, 4, 7}}, 45, 45, 1, 48000, 3, false)[0].audio;
    gAllocs = 0;
    double worstMs = 0;
    for (int mode = 0; mode < 3; ++mode)
        for (int source = 0; source < 2; ++source) {
            set(*proc, "mode", static_cast<float>(mode));
            set(*proc, "source", static_cast<float>(source));
            for (size_t pos = 0; pos + 512 <= sig.size(); pos += 512) {
                buf.copyFrom(0, 0, sig.data() + pos, 512);
                buf.copyFrom(1, 0, sig.data() + pos, 512);
                midi.clear();
                if (pos % 4096 == 0) {
                    midi.addEvent(juce::MidiMessage::noteOn(1, 40 + static_cast<int>(pos / 4096) % 12, 0.8f), 7);
                    midi.addEvent(juce::MidiMessage::noteOff(1, 40 + static_cast<int>(pos / 4096 + 9) % 12), 300);
                }
                head.ppq = static_cast<double>(pos) / 24000.0;
                gCount = true;
                const auto a = std::chrono::steady_clock::now();
                proc->processBlock(buf, midi);
                const auto b = std::chrono::steady_clock::now();
                gCount = false;
                worstMs = std::max(worstMs, std::chrono::duration<double, std::milli>(b - a).count());
                check(std::isfinite(buf.getMagnitude(0, 512)) && buf.getMagnitude(0, 512) < 4.0f, "finite output");
            }
        }
    std::printf("processBlock 512 @48k: allocations %ld, worst %.3f ms (block 10.67 ms)\n", gAllocs.load(), worstMs);
    check(gAllocs.load() == 0, "no allocations on the audio thread");
    head.playing = false;
    midi.clear();
    for (int i = 0; i < 200; ++i) {
        buf.clear();
        proc->processBlock(buf, midi);
    }
    check(proc->synth().soundingVoices() == 0, "transport stop + silence: no voices");
    proc->setPlayHead(nullptr);

    // Presets.
    for (const auto& f : buzzrig::satellite::synthFactoryPresets()) {
        std::string err;
        check(proc->importPresetJson(f.json, err), "factory preset loads");
    }
    std::string err;
    set(*proc, "cutoff", 2345);
    set(*proc, "mode", 1);
    set(*proc, "source", 1);
    const auto json = proc->exportPresetJson();
    auto other = std::make_unique<SynthSatelliteProcessor>();
    check(other->importPresetJson(json, err) && other->exportPresetJson() == json, "preset round trip");
    for (const char* bad : {R"({"schemaVersion":1,"module":"chug","params":{}})",
                            R"({"schemaVersion":1,"module":"synth","params":{"mix":10,"cutoff":50000}})",
                            R"({"schemaVersion":1,"module":"synth","params":{"mix":10,"mode":"Chord"}})",
                            R"({"schemaVersion":2,"module":"synth","params":{}})", "not json"})
        check(!other->importPresetJson(bad, err) && other->exportPresetJson() == json, "bad preset rejected whole");
    juce::MemoryBlock a, b;
    proc->getStateInformation(a);
    auto restored = std::make_unique<SynthSatelliteProcessor>();
    restored->setStateInformation(a.getData(), static_cast<int>(a.getSize()));
    restored->getStateInformation(b);
    check(a == b && restored->exportPresetJson() == json, "state round trip");
    restored->setStateInformation("junk", 4);
    check(restored->exportPresetJson() == json, "junk state ignored");

    // Editor.
    proc->importPresetJson(buzzrig::satellite::synthFactoryPresets()[0].json, err);
    std::unique_ptr<juce::AudioProcessorEditor> editor(proc->createEditor());
    check(editor != nullptr && editor->getWidth() == 760, "editor is created");
    if (snapshot != nullptr && juce::String::fromUTF8(snapshot).endsWithIgnoreCase(".png")) {
        const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 2.0f);
        juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(snapshot));
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(image, stream);
    }
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    testDsp();
    testEnvelope();
    testMidi();
    testArp();
    testMono();
    testPoly();
    testProcessor(argc > 1 ? argv[1] : nullptr);
    std::printf("%d/%d checks passed\n", gChecks - gFailed, gChecks);
    return gFailed == 0 ? 0 : 1;
}
