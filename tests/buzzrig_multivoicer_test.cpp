// Multivoicer / Harmonizer (v3 stage 20): core + satellite. Optional argument: PNG path for an editor snapshot.
#include "satellite/MultivoicerSatelliteProcessor.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

// Allocation counter for the audio-thread check.
static thread_local bool gCount = false;  // the processBlock thread only: JUCE timer / loader threads may allocate meanwhile
static std::atomic<long> gAllocs{0};
static void* countedAlloc(std::size_t n) {
    if (gCount)
        ++gAllocs;
    if (void* p = std::malloc(n != 0 ? n : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t n) { return countedAlloc(n); }
void* operator new[](std::size_t n) { return countedAlloc(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace buzzrig::multivoice;

static int harmonyNote(int played, int key, Scale scale, Mode mode, int voice) noexcept {
    if (voice >= 2)
        return voice == 2 ? played + 12 : played - 12;
    const int step = voice == 0 ? 2 : 4;
    return mode == Mode::Chordal ? played + scaleSemitones(scale)[static_cast<size_t>(step)]
                                 : diatonicNote(played, key, scale, step);
}
using buzzrig::satellite::MultivoicerSatelliteEditor;
using buzzrig::satellite::MultivoicerSatelliteProcessor;

static int gChecks = 0, gFailed = 0;
static void check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok) {
        ++gFailed;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

static constexpr double kPi = 3.14159265358979323846;
using Buf = std::vector<float>;

static double noteHz(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

static Buf sine(double hz, double sr, int n, float amp = 0.3f) {
    Buf x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t>(i)] = amp * static_cast<float>(std::sin(2.0 * kPi * hz * i / sr));
    return x;
}

static double power(const Buf& y, int from, int n, double hz, double sr) {
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n), a = 2.0 * kPi * hz * i / sr;
        const double v = w * y[static_cast<size_t>(from + i)];
        re += v * std::cos(a);
        im += v * std::sin(a);
    }
    return re * re + im * im;
}
// Amplitude of the component at hz.
static double amplitude(const Buf& y, int from, int n, double hz, double sr) {
    return 4.0 * std::sqrt(power(y, from, n, hz, sr)) / n;
}
// Frequency error in cents of the strongest component within +-60 cents of hz.
static double centsError(const Buf& y, int from, int n, double hz, double sr) {
    double best = 0, bestPower = -1;
    for (double c = -60; c <= 60; c += 4) {
        const double p = power(y, from, n, hz * std::pow(2.0, c / 1200.0), sr);
        if (p > bestPower) {
            bestPower = p;
            best = c;
        }
    }
    double lo = best - 4, hi = best + 4;
    for (int k = 0; k < 24; ++k) {
        const double a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3;
        if (power(y, from, n, hz * std::pow(2.0, a / 1200.0), sr)
            < power(y, from, n, hz * std::pow(2.0, b / 1200.0), sr))
            lo = a;
        else
            hi = b;
    }
    return 0.5 * (lo + hi);
}
static double rms(const Buf& y, int from, int n) {
    double s = 0;
    for (int i = from; i < from + n; ++i)
        s += static_cast<double>(y[static_cast<size_t>(i)]) * y[static_cast<size_t>(i)];
    return std::sqrt(s / n);
}

struct Stereo {
    Buf l, r;
};
static Stereo run(Multivoicer& mv, const Buf& x, int block = 256, int numCh = 2) {
    Stereo out{x, x};
    for (int pos = 0; pos < static_cast<int>(x.size()); pos += block) {
        const int n = std::min(block, static_cast<int>(x.size()) - pos);
        float* io[2] = {out.l.data() + pos, out.r.data() + pos};
        mv.process(io, numCh, n);
    }
    return out;
}
static std::unique_ptr<Multivoicer> make(const Params& p, double sr = 48000.0) {
    auto mv = std::make_unique<Multivoicer>();
    mv->setParams(p);
    mv->prepare(sr);
    return mv;
}
static Params wetOnly() {
    Params p;
    p.voices = 4;
    for (auto& v : p.voice) v.on = true;
    p.detuneCents = 0;
    p.mixPct = 100;
    p.humanize = Humanize::Off;
    return p;
}

// ---- 1. Harmony table against scales written as step patterns ----------------------------------
static std::vector<int> scaleNotes(int key, int scale) {
    static const char* steps[5] = {"2212221", "2122122", "2122212", "1222122", "2212212"};
    std::vector<int> notes;
    int n = key, i = 0;
    while (n < 140) {
        notes.push_back(n);
        n += steps[scale][i % 7] - '0';
        ++i;
    }
    return notes;
}

static void testHarmonyTable() {
    int bad = 0, total = 0;
    for (int key = 0; key < 12; ++key)
        for (int scale = 0; scale < 5; ++scale) {
            const auto notes = scaleNotes(key, scale);
            for (int played = 28; played <= 100; ++played) {
                size_t idx = 0;
                for (size_t i = 0; i < notes.size(); ++i)
                    if (std::abs(notes[i] - played) < std::abs(notes[idx] - played))
                        idx = i; // ascending search: a tie keeps the lower note
                // Fixed tonic-triad intervals, from the scale built on the key.
                size_t tonic = 0;
                while (notes[tonic] != key + 12)
                    ++tonic;
                const int third = notes[tonic + 2] - notes[tonic], fifth = notes[tonic + 4] - notes[tonic];
                const int diatonic[4] = {notes[idx + 2], notes[idx + 4], played + 12, played - 12};
                const int chordal[4] = {played + third, played + fifth, played + 12, played - 12};
                for (int v = 0; v < 4; ++v) {
                    total += 2;
                    const auto s = static_cast<Scale>(scale);
                    bad += harmonyNote(played, key, s, Mode::Diatonic, v) != diatonic[v];
                    bad += harmonyNote(played, key, s, Mode::Chordal, v) != chordal[v];
                }
            }
        }
    check(bad == 0, "harmony table: " + std::to_string(bad) + " wrong of " + std::to_string(total));
    // Spot values: C major, out-of-scale C# goes to C (tie, lower); A minor chordal.
    check(harmonyNote(60, 0, Scale::Major, Mode::Diatonic, 0) == 64, "C major C4 third = E4");
    check(harmonyNote(61, 0, Scale::Major, Mode::Diatonic, 0) == 64, "C# -> C, third E");
    check(harmonyNote(61, 0, Scale::Major, Mode::Diatonic, 1) == 67, "C# -> C, fifth G");
    check(harmonyNote(61, 0, Scale::Major, Mode::Diatonic, 2) == 73, "octave follows the played note");
    check(harmonyNote(71, 0, Scale::Major, Mode::Diatonic, 1) == 77, "B -> diminished fifth F");
    check(harmonyNote(62, 9, Scale::Minor, Mode::Chordal, 0) == 65, "A minor chordal D -> F");
    std::printf("harmony table: %d combinations, %d wrong\n", total, bad);
}

// ---- 2. M8 renders ----------------------------------------------------------------------------
static void testM8Render() {
    const double sr = 48000.0;
    const int n = 28800, from = 9600, len = 19200; // 0.6 s, 0.4 s window
    double worst = 0, minAmp = 10, maxAmp = 0;
    int renders = 0, voicesChecked = 0, badNote = 0, badCents = 0;
    Params p = wetOnly();
    auto mv = make(p, sr);
    for (const Mode mode : {Mode::Diatonic, Mode::Chordal})
        for (int key = 0; key < 12; ++key)
            for (int scale = 0; scale < 5; ++scale) {
                // Diatonic: every degree of the octave from the tonic. Chordal: one out-of-tonic note.
                const auto notes = scaleNotes(key, scale);
                size_t tonic = 0;
                while (notes[tonic] < 52)
                    ++tonic;
                while (notes[tonic] % 12 != key)
                    ++tonic;
                const int degrees = mode == Mode::Diatonic ? 7 : 1;
                for (int d = 0; d < degrees; ++d) {
                    const int played = mode == Mode::Diatonic ? notes[tonic + static_cast<size_t>(d)]
                                                              : notes[tonic + static_cast<size_t>((key + scale) % 7)];
                    p.key = key;
                    p.scale = static_cast<Scale>(scale);
                    p.mode = mode;
                    mv->setParams(p);
                    mv->reset();
                    const auto out = run(*mv, sine(noteHz(played), sr, n), 256, 1);
                    ++renders;
                    badNote += mv->playedNote() != played;
                    for (int v = 0; v < 4; ++v) {
                        const int target = targetNote(played, p, mode, v);
                        badNote += mv->voiceNote(v) != target;
                        const double c = std::abs(centsError(out.l, from, len, noteHz(target), sr));
                        const double a = amplitude(out.l, from, len, noteHz(target) * std::pow(2.0, 0.0), sr);
                        worst = std::max(worst, c);
                        badCents += c > 5.0;
                        minAmp = std::min(minAmp, a);
                        maxAmp = std::max(maxAmp, a);
                        ++voicesChecked;
                    }
                }
            }
    std::printf("M8 render: %d renders, %d voices, worst %.3f cents, voice amplitude %.3f..%.3f (nominal %.3f)\n",
                renders, voicesChecked, worst, minAmp, maxAmp, 0.3 / 2.0);
    check(badNote == 0, "M8: MIDI numbers, wrong " + std::to_string(badNote));
    check(badCents == 0, "M8: +-5 cents, outside " + std::to_string(badCents));
    check(minAmp > 0.3 / 2.0 * 0.8 && maxAmp < 0.3 / 2.0 * 1.25, "M8: every voice present at its level");
}

// ---- 3. MIDI mode and release --------------------------------------------------------------------
static void testMidiAndRelease() {
    const double sr = 48000.0;
    const Buf x = sine(noteHz(57), sr, 48000);
    Params p = wetOnly();
    p.mode = Mode::Midi;

    auto level = [&](const Stereo& o, int note) { return amplitude(o.l, 12000, 24000, noteHz(note), sr); };
    {
        auto mv = make(p, sr);
        check(rms(run(*mv, x).l, 0, 48000) < 1e-6, "MIDI mode without keys is silent");
        mv->reset();
        for (int note : {60, 64, 67, 71, 74}) // five keys: the last four sound
            mv->handleMidi(0x90, note, 100);
        const auto o = run(*mv, x);
        double worst = 0;
        for (int note : {64, 67, 71, 74}) {
            worst = std::max(worst, std::abs(centsError(o.l, 12000, 24000, noteHz(note), sr)));
            check(level(o, note) > 0.1, "MIDI note sounds: " + std::to_string(note));
        }
        check(worst <= 5.0, "MIDI mode within 5 cents");
        check(level(o, 60) < 0.005, "the oldest of five keys is dropped");
        std::printf("MIDI mode: worst %.3f cents\n", worst);
    }

    // Each release way on a sounding chord; the input keeps going.
    enum class How { NoteOff, Sustain, AllNotesOff, AllSoundOff, Transport };
    const char* names[] = {"note-off", "sustain pedal up", "all-notes-off", "all-sound-off", "transport stop"};
    for (int h = 0; h < 5; ++h) {
        const auto how = static_cast<How>(h);
        auto mv = make(p, sr);
        mv->setTransportPlaying(true);
        mv->handleMidi(0x90, 64, 100);
        mv->handleMidi(0x90, 67, 100);
        if (how == How::Sustain)
            mv->handleMidi(0xb0, 64, 127);
        run(*mv, sine(noteHz(57), sr, 24000));
        check(mv->voiceNote(0) >= 0 && mv->voiceNote(1) >= 0, std::string("voices open before ") + names[h]);
        if (how == How::NoteOff || how == How::Sustain) {
            mv->handleMidi(0x80, 64, 0);
            mv->handleMidi(0x90, 67, 0); // velocity 0 = note off
        }
        if (how == How::Sustain) {
            run(*mv, sine(noteHz(57), sr, 9600));
            check(mv->voiceNote(0) >= 0 && mv->voiceNote(1) >= 0, "sustain holds released keys");
            mv->handleMidi(0xb0, 64, 0);
        }
        if (how == How::AllNotesOff)
            mv->handleMidi(0xb0, 123, 0);
        if (how == How::AllSoundOff)
            mv->handleMidi(0xb0, 120, 0);
        if (how == How::Transport)
            mv->setTransportPlaying(false);
        const auto tail = run(*mv, sine(noteHz(57), sr, 24000));
        check(mv->voiceNote(0) < 0 && mv->voiceNote(1) < 0, std::string("voices released: ") + names[h]);
        check(rms(tail.l, 4800, 19200) < 1e-6, std::string("silence after ") + names[h]);
    }

    // Diatonic: all-notes-off / transport stop release too; a new pick opens the voices again.
    for (int h = 0; h < 2; ++h) {
        auto mv = make(wetOnly(), sr);
        mv->setTransportPlaying(true);
        run(*mv, sine(noteHz(57), sr, 24000));
        if (h == 0)
            mv->handleMidi(0xb0, 123, 0);
        else
            mv->setTransportPlaying(false);
        const auto held = run(*mv, sine(noteHz(57), sr, 24000));
        check(rms(held.l, 4800, 19200) < 1e-6, "Diatonic voices stay released while the old note rings");
        Buf again(9600, 0.0f);
        const auto note = sine(noteHz(59), sr, 24000);
        again.insert(again.end(), note.begin(), note.end());
        const auto o = run(*mv, again);
        check(rms(o.l, 24000, 9000) > 0.05 && mv->voiceNote(0) >= 0, "new note opens the voices again");
    }

    // The input note ends: voices close without any MIDI.
    {
        auto mv = make(wetOnly(), sr);
        Buf y = sine(noteHz(57), sr, 24000);
        y.resize(48000, 0.0f);
        const auto o = run(*mv, y);
        check(mv->playedNote() < 0 && mv->voiceNote(0) < 0, "silence closes the voices");
        check(rms(o.l, 36000, 12000) < 1e-5, "no voice tail after silence");
    }

    // Keys held before the mode switch and across a PRE/POST change are kept.
    {
        Params q = p;
        auto mv = make(q, sr);
        mv->handleMidi(0x90, 64, 100);
        Buf a = sine(noteHz(57), sr, 24000), a2 = a;
        for (int pos = 0; pos < 24000; pos += 256) {
            float* io[2] = {a.data() + pos, a2.data() + pos};
            const int n = std::min(256, 24000 - pos);
            mv->processSlot(Position::Pre, io, 2, n, nullptr);
            mv->processSlot(Position::Post, io, 2, n, nullptr);
        }
        q.position = Position::Pre;
        mv->setParams(q);
        Buf b = sine(noteHz(57), sr, 24000), b2 = b;
        for (int pos = 0; pos < 24000; pos += 256) {
            float* io[2] = {b.data() + pos, b2.data() + pos};
            const int n = std::min(256, 24000 - pos);
            mv->processSlot(Position::Pre, io, 2, n, nullptr);
            mv->processSlot(Position::Post, io, 2, n, nullptr);
        }
        check(mv->voiceNote(0) == 64, "held MIDI key survives PRE/POST change");
    }
}

// 20-voice-edit: reset() in the middle of a note. The voices must not sing the forgotten note into what follows.
static void testResetForgetsNote() {
    const double sr = 48000.0;
    for (const Mode mode : {Mode::Diatonic, Mode::Chordal, Mode::Midi}) {
        Params p = wetOnly();
        p.mode = mode;
        auto mv = make(p, sr);
        if (mode == Mode::Midi)
            mv->handleMidi(0x90, 64, 100);
        run(*mv, sine(noteHz(57), sr, 24000));
        check(mv->playedNote() == 57 && mv->voiceNote(0) >= 0, "a note sounds before reset()");
        mv->reset();
        check(mv->playedNote() < 0 && mv->voiceNote(0) < 0, "reset() shows no note at once, mode " + std::to_string(int(mode)));
        if (mode == Mode::Midi)
            mv->handleMidi(0x90, 64, 100);
        const auto o = run(*mv, Buf(24000, 0.0f));
        check(mv->playedNote() < 0 && mv->voiceNote(0) < 0 && rms(o.l, 0, 24000) == 0.0,
              "silence after reset() opens no voice, mode " + std::to_string(int(mode)));
        run(*mv, sine(noteHz(59), sr, 24000));
        check(mv->playedNote() == 59 && mv->voiceNote(0) >= 0, "the next note is heard, mode " + std::to_string(int(mode)));
    }
}

// ---- 4. Detune / spread, humanize, mix, latency ----------------------------------------------------
static void testDetuneHumanize() {
    const double sr = 48000.0;
    const int played = 57;
    const Buf x = sine(noteHz(played), sr, 96000);
    Params p = wetOnly();
    p.voices = 2;
    p.voice[2].on = p.voice[3].on = false;
    p.voice[0].pan = -1.0f;
    p.voice[1].pan = 1.0f;
    p.detuneCents = 50;
    auto mv = make(p, sr);
    const auto o = run(*mv, x);
    const int t3 = harmonyNote(played, p.key, p.scale, p.mode, 0), t5 = harmonyNote(played, p.key, p.scale, p.mode, 1);
    const double c3 = centsError(o.l, 24000, 48000, noteHz(t3) * std::pow(2.0, -50.0 / 1200), sr);
    const double c5 = centsError(o.r, 24000, 48000, noteHz(t5) * std::pow(2.0, 50.0 / 1200), sr);
    check(std::abs(c3) <= 5 && std::abs(c5) <= 5, "detune is symmetric, -50 / +50 cents");
    const double l3 = amplitude(o.l, 24000, 48000, noteHz(t3) * std::pow(2.0, -50.0 / 1200), sr);
    const double r3 = amplitude(o.r, 24000, 48000, noteHz(t3) * std::pow(2.0, -50.0 / 1200), sr);
    check(l3 > 0.2 && r3 < 0.005, "full spread puts the third on the left");
    std::printf("detune 50: third %.3f cents from -50, fifth %.3f cents from +50\n", c3, c5);

    // Humanize: voice 0 is delayed by 0.6 of 5 / 15 ms relative to Off, sample exact.
    Params q = wetOnly();
    q.voices = 1;
    q.voice[1].on = q.voice[2].on = q.voice[3].on = false;
    auto off = make(q, sr);
    const auto base = run(*off, x);
    for (const auto [h, expected] : {std::pair{Humanize::Low, 144}, std::pair{Humanize::High, 432}}) {
        q.humanize = h;
        auto on = make(q, sr);
        const auto d = run(*on, x);
        double err = 0;
        for (int i = 24000; i < 48000; ++i)
            err = std::max(err, std::abs(static_cast<double>(d.l[static_cast<size_t>(i)])
                                         - base.l[static_cast<size_t>(i - expected)]));
        check(err < 1e-5, "humanize delay " + std::to_string(expected) + " samples, err " + std::to_string(err));
    }
}

static void testLatencyAndMix() {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        Params p;
        p.mixPct = 0;
        auto mv = make(p, sr);
        const int lat = mv->getLatencySamples();
        const Buf x = sine(196.0, sr, 24000);
        const auto o = run(*mv, x, 333);
        float err = 0;
        for (int i = 0; i < 24000; ++i)
            err = std::max(err, std::abs(o.l[static_cast<size_t>(i)] - (i >= lat ? x[static_cast<size_t>(i - lat)] : 0.0f)));
        check(err == 0.0f, "Mix 0 = input delayed by the reported latency, sr " + std::to_string(static_cast<int>(sr)));
        // Bypass keeps the same delay with full mix.
        p.mixPct = 100;
        p.bypass = true;
        auto by = make(p, sr);
        const auto b = run(*by, x, 512);
        err = 0;
        for (int i = lat; i < 24000; ++i)
            err = std::max(err, std::abs(b.r[static_cast<size_t>(i)] - x[static_cast<size_t>(i - lat)]));
        check(err == 0.0f, "bypass = delayed dry");
        std::printf("latency at %.0f Hz: %d samples (%.2f ms)\n", sr, lat, 1000.0 * lat / sr);
    }
    // Dry / wet alignment: a level step must reach half way at the same time in both paths.
    const double sr = 48000.0;
    Buf x = sine(noteHz(57), sr, 48000, 0.3f);
    for (int i = 24000; i < 48000; ++i)
        x[static_cast<size_t>(i)] *= 0.25f;
    auto crossing = [&](float mixPct) {
        Params p = wetOnly();
        p.voices = 1;
        p.voice[1].on = p.voice[2].on = p.voice[3].on = false;
        p.mixPct = mixPct;
        auto mv = make(p, sr);
        const auto o = run(*mv, x);
        const double before = rms(o.l, 20000, 2400), after = rms(o.l, 30000, 2400), mid = 0.5 * (before + after);
        for (int i = 22000; i < 28000; ++i)
            if (rms(o.l, i - 240, 480) < mid)
                return i;
        return -1;
    };
    const int dry = crossing(0), wet = crossing(100);
    std::printf("level step: dry at %d, wet at %d (diff %.2f ms)\n", dry, wet, 1000.0 * (wet - dry) / sr);
    check(dry > 0 && wet > 0 && std::abs(wet - dry) < 240, "dry / wet aligned within 5 ms");
}

// ---- 5. PRE / POST, block size, bypass toggle ------------------------------------------------------
static void testPlacement() {
    const double sr = 48000.0;
    const Buf x = sine(noteHz(57), sr, 96000);
    auto chain = [&](Position start, int switchAt, Position next) {
        Params p;
        p.humanize = Humanize::Off;
        p.position = start;
        auto mv = make(p, sr);
        Buf l = x, r = x;
        for (int pos = 0; pos < 96000; pos += 256) {
            if (switchAt >= 0 && pos == switchAt) {
                p.position = next;
                mv->setParams(p);
            }
            const int n = std::min(256, 96000 - pos);
            float* io[2] = {l.data() + pos, r.data() + pos};
            mv->processSlot(Position::Pre, io, 2, n, x.data() + pos);
            mv->processSlot(Position::Post, io, 2, n, x.data() + pos);
        }
        return l;
    };
    const Buf post = chain(Position::Post, -1, Position::Post), pre = chain(Position::Pre, -1, Position::Pre);
    float diff = 0;
    for (size_t i = 0; i < post.size(); ++i)
        diff = std::max(diff, std::abs(post[i] - pre[i]));
    check(diff == 0.0f, "PRE and POST give the same signal when nothing is between them");

    auto plain = [&] {
        Params p;
        p.humanize = Humanize::Off;
        auto mv = make(p, sr);
        return run(*mv, x).l;
    }();
    diff = 0;
    for (size_t i = 0; i < post.size(); ++i)
        diff = std::max(diff, std::abs(post[i] - plain[i]));
    check(diff == 0.0f, "one slot processes once (no doubling)");

    for (const auto [a, b] : {std::pair{Position::Post, Position::Pre}, std::pair{Position::Pre, Position::Post}}) {
        const Buf s = chain(a, 48128, b);
        float peak = 0, ref = 0;
        for (size_t i = 24000; i < s.size(); ++i) {
            peak = std::max(peak, std::abs(s[i]));
            ref = std::max(ref, std::abs(post[i]));
        }
        const double settled = rms(s, 72000, 24000) / rms(post, 72000, 24000);
        check(peak <= ref * 1.15f, "PRE/POST switch has no level jump, peak " + std::to_string(peak / ref));
        check(std::abs(settled - 1.0) < 0.02, "level after the switch is the same, ratio " + std::to_string(settled));
        std::printf("PRE/POST switch: peak ratio %.3f, settled level ratio %.4f\n", peak / ref, settled);
    }
}

static void testBlockSizesAndBypassToggle() {
    const double sr = 48000.0;
    Buf x = sine(noteHz(52), sr, 24000);
    const Buf second = sine(noteHz(55), sr, 24000);
    x.insert(x.end(), second.begin(), second.end());
    Params p;
    auto ref = make(p, sr);
    const auto a = run(*ref, x, 64);
    for (const int block : {1, 137, 1024, 4096}) {
        auto mv = make(p, sr);
        const auto b = run(*mv, x, block);
        double e = 0;
        for (size_t i = 0; i < x.size(); ++i)
            e += std::pow(static_cast<double>(a.l[i]) - b.l[i], 2);
        const double rel = std::sqrt(e / static_cast<double>(x.size())) / rms(a.l, 0, static_cast<int>(x.size()));
        std::printf("block %d vs 64: difference %.1f dB\n", block, 20 * std::log10(rel + 1e-12));
        check(rel < 0.01, "block size independence, " + std::to_string(block));
    }
    // Toggling bypass in a running stream: finite, no spikes, voices come back.
    auto mv = make(p, sr);
    const Buf y = sine(noteHz(57), sr, 96000);
    Buf l = y, r = y;
    float peak = 0;
    for (int pos = 0; pos < 96000; pos += 256) {
        p.bypass = pos >= 24000 && pos < 48000;
        mv->setParams(p);
        float* io[2] = {l.data() + pos, r.data() + pos};
        mv->process(io, 2, std::min(256, 96000 - pos));
    }
    for (float v : l)
        peak = std::max(peak, std::abs(v));
    check(std::isfinite(peak) && peak < 0.6f, "bypass toggle: no spikes, peak " + std::to_string(peak));
    check(mv->voiceNote(0) >= 0, "voices return after bypass");
}

// ---- 6. Satellite processor ---------------------------------------------------------------------
struct Head : juce::AudioPlayHead {
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p;
        p.setIsPlaying(playing);
        return p;
    }
};

static void setValue(MultivoicerSatelliteProcessor& p, const char* id, float physical) {
    auto* hp = p.getValueTreeState().getParameter(id);
    hp->setValueNotifyingHost(hp->convertTo0to1(physical));
}

static void testProcessor(const char* snapshot) {
    MultivoicerSatelliteProcessor proc;
    check(proc.getLatencySamples() == 511, "PDC after construction: " + std::to_string(proc.getLatencySamples()));
    proc.setPlayConfigDetails(2, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    check(proc.acceptsMidi() && proc.getBypassParameter() != nullptr, "MIDI input and bypass parameter");
    const auto defaults = proc.exportPresetJson();
    const auto compact = defaults.removeCharacters(" ");
    check(compact.contains("\"position\":\"POST\"") && compact.contains("\"voices\":3")
              && compact.contains("\"key\":\"G#\"") && compact.contains("\"humanize\":\"Low\""),
          "factory defaults: " + defaults.toStdString());

    using Set = juce::AudioProcessor::BusesLayout;
    auto layout = [](int in, int out) {
        Set s;
        s.inputBuses.add(juce::AudioChannelSet::canonicalChannelSet(in));
        s.outputBuses.add(juce::AudioChannelSet::canonicalChannelSet(out));
        return s;
    };
    check(proc.checkBusesLayoutSupported(layout(1, 1)) && proc.checkBusesLayoutSupported(layout(1, 2))
              && proc.checkBusesLayoutSupported(layout(2, 2)) && !proc.checkBusesLayoutSupported(layout(2, 1)),
          "bus layouts");

    // Sample-accurate MIDI: the same note-on at offset 0 of its own block or inside a long block.
    auto renderMidi = [](int block, int noteAt) {
        MultivoicerSatelliteProcessor m;
        m.setPlayConfigDetails(2, 2, 48000.0, block);
        setValue(m, "mode", 2);
        setValue(m, "mix", 100);
        m.prepareToPlay(48000.0, block);
        const Buf x = sine(noteHz(57), 48000.0, 48000);
        Buf out(48000);
        juce::AudioBuffer<float> buf(2, block);
        for (int pos = 0; pos < 48000; pos += block) {
            const int n = std::min(block, 48000 - pos);
            buf.setSize(2, n, false, false, true);
            for (int c = 0; c < 2; ++c)
                buf.copyFrom(c, 0, x.data() + pos, n);
            juce::MidiBuffer midi;
            if (noteAt >= pos && noteAt < pos + n)
                midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), noteAt - pos);
            m.processBlock(buf, midi);
            std::copy(buf.getReadPointer(0), buf.getReadPointer(0) + n, out.begin() + pos);
        }
        return out;
    };
    const Buf a = renderMidi(64, 24000), b = renderMidi(1000, 24000);
    auto first = [](const Buf& y) {
        for (size_t i = 1000; i < y.size(); ++i)
            if (std::abs(y[i]) > 1e-5f)
                return static_cast<int>(i);
        return -1;
    };
    std::printf("MIDI note-on at 24000: first wet sample %d (block 64), %d (block 1000)\n", first(a), first(b));
    check(first(a) == first(b) && first(a) >= 24000 && first(a) < 24016, "MIDI offset respected");

    // Transport stop through the play head.
    Head head;
    proc.setPlayHead(&head);
    setValue(proc, "mix", 100);
    const Buf x = sine(noteHz(57), 48000.0, 512 * 100);
    juce::AudioBuffer<float> buf(2, 512);
    auto runBlocks = [&](int from, int count, juce::MidiBuffer* first_ = nullptr) {
        double e = 0;
        for (int k = 0; k < count; ++k) {
            for (int c = 0; c < 2; ++c)
                buf.copyFrom(c, 0, x.data() + (from + k) * 512, 512);
            juce::MidiBuffer midi;
            if (first_ != nullptr && k == 0)
                midi = *first_;
            proc.processBlock(buf, midi);
            if (k >= count / 2)
                for (int i = 0; i < 512; ++i)
                    e += std::pow(static_cast<double>(buf.getSample(0, i)), 2);
        }
        return e;
    };
    const double playingEnergy = runBlocks(0, 40);
    head.playing = false;
    const double stopped = runBlocks(40, 40);
    check(playingEnergy > 1.0 && stopped < 1e-9, "transport stop releases the voices");
    proc.setPlayHead(nullptr);

    // Allocations on the audio thread, including parameter changes and MIDI.
    juce::MidiBuffer midi;
    midi.ensureSize(256);
    for (int note : {60, 64, 67})
        midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), note);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 100);
    midi.addEvent(juce::MidiMessage::allNotesOff(1), 400);
    juce::MidiBuffer empty;
    proc.reset();
    long allocations = 0;
    double seconds = 0;
    for (int k = 0; k < 90; ++k) {
        setValue(proc, "mode", static_cast<float>(k / 30));
        setValue(proc, "voices", static_cast<float>(1 + k % 4));
        setValue(proc, "humanize", static_cast<float>((k / 10) % 3));
        setValue(proc, "bypass", k % 37 > 33 ? 1.0f : 0.0f);
        for (int c = 0; c < 2; ++c)
            buf.copyFrom(c, 0, x.data() + (k % 100) * 512, 512);
        gAllocs = 0;
        gCount = true;
        const auto t0 = std::chrono::steady_clock::now();
        proc.processBlock(buf, k % 9 == 0 ? midi : empty);
        seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        gCount = false;
        allocations += gAllocs.load();
    }
    check(allocations == 0, "no allocations in processBlock: " + std::to_string(allocations));
    // CPU with four voices running.
    setValue(proc, "mode", 0);
    setValue(proc, "voices", 4);
    setValue(proc, "bypass", 0);
    double worstBlock = 0;
    seconds = 0;
    for (int k = 0; k < 940; ++k) {
        for (int c = 0; c < 2; ++c)
            buf.copyFrom(c, 0, x.data() + (k % 100) * 512, 512);
        const auto t0 = std::chrono::steady_clock::now();
        proc.processBlock(buf, empty);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        seconds += s;
        worstBlock = std::max(worstBlock, s);
    }
    std::printf("CPU, 4 voices, 48 kHz / 512: mean %.1f %% of real time, worst block %.1f %%\n",
                100.0 * seconds / (940 * 512 / 48000.0), 100.0 * worstBlock / (512 / 48000.0));

    // State and presets.
    setValue(proc, "key", 2);
    setValue(proc, "scale", 3);
    setValue(proc, "position", 0);
    setValue(proc, "detune", 22);
    juce::MemoryBlock state, again;
    proc.getStateInformation(state);
    MultivoicerSatelliteProcessor copy;
    copy.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    copy.getStateInformation(again);
    check(state == again, "state save / restore / save is byte identical");
    check(copy.exportPresetJson() == proc.exportPresetJson(), "restored values match");
    copy.setStateInformation("junk", 4);
    check(copy.exportPresetJson() == proc.exportPresetJson(), "junk state is ignored");

    const auto preset = proc.exportPresetJson();
    MultivoicerSatelliteProcessor imported;
    std::string error;
    check(imported.importPresetJson(preset, error) && imported.exportPresetJson() == preset,
          "preset round trip " + error);
    for (const char* bad : {R"({"schemaVersion":1,"module":"chug","params":{}})",
                            R"({"schemaVersion":1,"module":"multivoicer","params":{"key":"D","voices":9}})",
                            R"({"schemaVersion":1,"module":"multivoicer","params":{"key":"H"}})",
                            R"({"schemaVersion":2,"module":"multivoicer","params":{}})", "not json"})
        check(!imported.importPresetJson(bad, error) && imported.exportPresetJson() == preset,
              std::string("rejected without changes: ") + bad);

    // Editor.
    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    auto* ed = dynamic_cast<MultivoicerSatelliteEditor*>(editor.get());
    check(ed != nullptr, "editor");
    if (ed != nullptr) {
        setValue(proc, "key", 8);
        setValue(proc, "scale", 1);
        setValue(proc, "voices", 3);
        setValue(proc, "detune", 15);
        setValue(proc, "mix", 45);
        setValue(proc, "mode", 1);
        setValue(proc, "humanize", 1);
        setValue(proc, "position", 0);
        ed->refresh();
        check(ed->preShown() && ed->activeVoices() == 3, "editor shows PRE and three voices");
        check(ed->laneText(0) == "+3 st" && ed->laneText(1) == "+7 st", "editor interval names");
        setValue(proc, "position", 1);
        ed->refresh();
        check(ed->postShown(), "editor shows POST");
        check(ed->knobText(0) == "G#" && ed->knobText(2) == "3 VOICES" && ed->knobText(3) == "15 cents",
              "knob texts: " + (ed->knobText(0) + "|" + ed->knobText(2) + "|" + ed->knobText(3)).toStdString());
        proc.prepareToPlay(48000.0, 512);
        setValue(proc, "mode", 0);
        for (int k = 0; k < 30; ++k) {
            for (int c = 0; c < 2; ++c)
                buf.copyFrom(c, 0, x.data() + k * 512, 512);
            proc.processBlock(buf, empty);
        }
        ed->refresh();
        if (snapshot != nullptr && juce::String::fromUTF8(snapshot).endsWithIgnoreCase(".png")) {
            const auto image = ed->createComponentSnapshot(ed->getLocalBounds(), true, 2.0f);
            juce::File file(juce::String::fromUTF8(snapshot));
            file.deleteFile();
            juce::FileOutputStream stream(file);
            juce::PNGImageFormat().writeImageToStream(image, stream);
        }
    }
}

// What a plug-in wrapper (AU/VST3) sees: latency-change notifications from the processor.
struct LatencyCounter : juce::AudioProcessorListener {
    int latencyChanges = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { latencyChanges += d.latencyChanged ? 1 : 0; }
};

// ---- 7. Latency notifications on state restore (listener attached after construction) -----------------------
static void testLatencyNotifications() {
    juce::MemoryBlock blob;
    {
        MultivoicerSatelliteProcessor saved;
        saved.getStateInformation(blob);
    }
    const juce::String junk = "not a state blob";
    const juce::String foreign = "<OTHER_STATE voices=\"2\"/>";
    const juce::MemoryBlock noise(junk.toRawUTF8(), junk.getNumBytesAsUTF8());
    const juce::MemoryBlock other(foreign.toRawUTF8(), foreign.getNumBytesAsUTF8());

    {
        // Restore at the constructor's latency: the value does not change, the host must still hear it once.
        MultivoicerSatelliteProcessor p;
        LatencyCounter l;
        p.addListener(&l);
        p.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        check(l.latencyChanges == 1, "restore at unchanged PDC: one latency notification, got " + std::to_string(l.latencyChanges));
        p.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        check(l.latencyChanges == 2, "second restore: one more notification, got " + std::to_string(l.latencyChanges));
        p.prepareToPlay(48000.0, 512);   // same rate: nothing new to announce
        check(l.latencyChanges == 2, "prepareToPlay at unchanged PDC adds nothing, got " + std::to_string(l.latencyChanges));
        p.prepareToPlay(96000.0, 512);   // new rate: PDC changes, one notification from setLatencySamples
        check(l.latencyChanges == 3, "prepareToPlay at 96 kHz: one notification, got " + std::to_string(l.latencyChanges));
        p.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        check(l.latencyChanges == 4, "restore after 96 kHz prepare: one notification, got " + std::to_string(l.latencyChanges));
        check(p.getLatencySamples() > 0, "PDC still reported after restore");
        p.setStateInformation(noise.getData(), static_cast<int>(noise.getSize()));
        p.setStateInformation(other.getData(), static_cast<int>(other.getSize()));
        p.setStateInformation(nullptr, 0);
        check(l.latencyChanges == 4, "garbage, foreign and empty state: no notification, got " + std::to_string(l.latencyChanges));
        p.removeListener(&l);
    }
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    testHarmonyTable();
    testM8Render();
    testMidiAndRelease();
    testResetForgetsNote();
    testDetuneHumanize();
    testLatencyAndMix();
    testPlacement();
    testBlockSizesAndBypassToggle();
    testProcessor(argc > 1 ? argv[1] : nullptr);
    testLatencyNotifications();
    std::printf("%d/%d checks passed\n", gChecks - gFailed, gChecks);
    return gFailed == 0 ? 0 : 1;
}
