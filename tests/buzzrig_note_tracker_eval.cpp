// Stage 18: NoteTracker against the existing ChromaticTuner, on synthetic notes and local DI.
// Usage: buzzrig_note_tracker_eval [di.wav ...]
//        buzzrig_note_tracker_eval --labels labels.tsv [--only 1,2,4] a.wav b.wav ...
//          Hand-checked labels (18-di-labels): wav number k is excerpt k. New notes, repeats and slurs apart.
//          NT_LIST=1 prints every note, NT_DRAFT=1 takes labels not yet checked by the owner. File names are never printed.
// DI has no hand labels: the reference is an offline, centred 80 ms YIN (pseudo-labels).
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/NoteTracker.h"
#include "note_tracker_synth.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

using buzzrig::NoteTracker;
using buzzrig::ChromaticTuner;
using namespace notesynth;

static constexpr double kStep = 0.005;

// What each analyser reports every 5 ms (midi < 0: nothing), plus note starts.
struct Track {
    std::vector<double> midi;
    std::vector<std::pair<double, int>> ons; // time, note
};

static void tune(NoteTracker::Config& cfg) {
    auto env = [](const char* n, float& v) { if (const char* e = std::getenv(n)) v = float(std::atof(e)); };
    env("NT_SOFT", cfg.softPickRatio);
    env("NT_DIP", cfg.softPickDip);
    env("NT_MIN", cfg.minAttackMs);
    env("NT_PERIODS", cfg.attackPeriods);
    env("NT_SAME", cfg.sameNote);
    env("NT_SCONF", cfg.sameConfidence);
    env("NT_RESTART", cfg.restartRatio);
    env("NT_AFTER", cfg.restartAfterMs);
    env("NT_MINHZ", cfg.minHz);
    env("NT_DROP", cfg.softPickDrop);
    env("NT_SOFTMS", cfg.softPickMs);
    env("NT_CONF", cfg.onConfidence);
}

static Track runTracker(const std::vector<float>& x, double sr) {
    auto t = std::make_unique<NoteTracker>();
    NoteTracker::Config cfg;
    if (const char* v = std::getenv("NT_DYAD")) cfg.dyadFloor = float(std::atof(v));
    if (const char* v = std::getenv("NT_PER")) cfg.dyadPeriods = std::atoi(v);
    if (const char* v = std::getenv("NT_ATT")) cfg.attackRatio = float(std::atof(v));
    if (const char* v = std::getenv("NT_PICK")) cfg.pickRatio = float(std::atof(v));
    tune(cfg);
    t->prepare(sr, cfg);
    Track out;
    const int step = static_cast<int>(std::lround(kStep * sr));
    for (size_t pos = 0; pos + static_cast<size_t>(step) <= x.size(); pos += static_cast<size_t>(step)) {
        t->process(x.data() + pos, step, [&](const NoteTracker::Event& e) {
            if (e.type == NoteTracker::EventType::NoteOn)
                out.ons.push_back({ (static_cast<double>(pos) + e.sampleOffset) / sr, e.midiNote });
        });
        const auto s = t->getState();
        out.midi.push_back(s.active ? 69.0 + 12.0 * std::log2(s.frequencyHz / 440.0) : -1.0);
    }
    return out;
}

static Track runTuner(const std::vector<float>& x, double sr) {
    auto t = std::make_unique<ChromaticTuner>();
    t->prepare(sr);
    Track out;
    int last = -1;
    const int step = static_cast<int>(std::lround(kStep * sr));
    for (size_t pos = 0; pos + static_cast<size_t>(step) <= x.size(); pos += static_cast<size_t>(step)) {
        t->pushSamples(x.data() + pos, step);
        const auto r = t->getReading();
        out.midi.push_back(r.valid ? 69.0 + 12.0 * std::log2(r.freqHz / 440.0) : -1.0);
        const int note = r.valid ? r.midiNote : -1;
        if (note >= 0 && note != last)
            out.ons.push_back({ static_cast<double>(pos + static_cast<size_t>(step)) / sr, note });
        last = note;
    }
    return out;
}

struct Stats {
    long long frames = 0, good = 0, silent = 0, octave = 0, other = 0, attacks = 0, missed = 0, held = 0;
    std::vector<double> latency;
    void frame(double got, double ref) {
        ++frames;
        if (got < 0) { ++silent; return; }
        const double c = std::abs(got - ref) * 100.0;
        if (c <= 35.0) ++good;
        else if (std::abs(c - 1200) < 70 || std::abs(c - 1902) < 70 || std::abs(c - 2400) < 70) ++octave;
        else ++other;
    }
    void add(const Stats& o) {
        frames += o.frames; good += o.good; silent += o.silent; octave += o.octave; other += o.other;
        attacks += o.attacks; missed += o.missed; held += o.held;
        latency.insert(latency.end(), o.latency.begin(), o.latency.end());
    }
    double q(double p) const {
        if (latency.empty()) return -1;
        auto v = latency; std::sort(v.begin(), v.end());
        return v[static_cast<size_t>(std::ceil(p * v.size())) - 1] * 1000.0;
    }
    void print(const char* name) const {
        const double n = frames ? frames / 100.0 : 1.0;
        std::printf("  %-22s within35c %6.2f%% silent %5.2f%% octave %5.2f%% other %5.2f%% (frames %lld) | onset p50/p95 %6.1f/%6.1f ms, missed %lld/%lld (of them held by the sounding voice %lld)\n",
                    name, good / n, silent / n, octave / n, other / n, frames, q(0.5), q(0.95), missed, attacks, held);
    }
};

static void onset(Stats& s, const Track& t, double at, double note, double window) {
    ++s.attacks;
    for (const auto& on : t.ons)
        if (on.first >= at && on.first < at + window && std::abs(on.second - note) < 0.6) {
            s.latency.push_back(on.first - at);
            return;
        }
    ++s.missed;
    const size_t i = static_cast<size_t>((at + 0.08) / kStep);
    if (i < t.midi.size() && t.midi[i] >= 0 && std::abs(t.midi[i] - note) < 0.6)
        ++s.held;
}

static void synthetic() {
    std::printf("Synthetic, 48 kHz, 4 timbres x 8 notes x 2 levels\n");
    for (int midi : { 32, 33, 35, 40 }) {
        Stats a, b;
        for (const auto& timbre : kTimbres)
            for (double peak : { 0.3, 0.06 }) {
                std::vector<Note> notes;
                for (int i = 0; i < 8; ++i) {
                    const double start = 0.2 + i * 0.7 + i * 0.0029;
                    notes.push_back({ start, start + 0.5, double(midi) });
                }
                const auto x = render(notes, timbre, 48000.0, 6.0, peak);
                const auto tr = runTracker(x, 48000.0), tu = runTuner(x, 48000.0);
                for (const auto& n : notes) {
                    onset(a, tr, n.start, midi, 0.4);
                    onset(b, tu, n.start, midi, 0.4);
                    for (double t = n.start + 0.06; t < n.end - 0.01; t += kStep) {
                        const size_t i = static_cast<size_t>(t / kStep);
                        a.frame(tr.midi[i], midi);
                        b.frame(tu.midi[i], midi);
                    }
                }
            }
        std::printf(" midi %d%s\n", midi, midi == 32 ? " (G#1)" : "");
        a.print("NoteTracker");
        b.print("ChromaticTuner");
    }
}

// Offline reference pitch at sample `centre`: full-rate YIN, centred window, no filtering.
static double reference(const std::vector<float>& x, double sr, long centre) {
    const int window = static_cast<int>(0.06 * sr);
    const int maxLag = static_cast<int>(sr / 45.0), minLag = static_cast<int>(sr / 1400.0);
    const long begin = centre - (window + maxLag) / 2;
    if (begin < 0 || begin + window + maxLag >= static_cast<long>(x.size())) return -1;
    double energy = 0;
    for (int j = 0; j < window; ++j) energy += double(x[size_t(begin + j)]) * x[size_t(begin + j)];
    if (energy / window < 0.004 * 0.004) return -1;
    std::vector<double> d(static_cast<size_t>(maxLag + 1), 1.0);
    double sum = 0;
    int best = -1;
    for (int tau = 1; tau <= maxLag; ++tau) {
        const float* p = x.data() + begin;
        float diff = 0;
        for (int j = 0; j < window; j += 2) { const float v = p[j] - p[j + tau]; diff += v * v; }
        sum += diff;
        d[size_t(tau)] = sum > 0 ? diff * tau / sum : 1.0;
        if (tau > minLag + 1) {
            const int c = tau - 1;
            if (d[size_t(c)] < 0.1 && d[size_t(c)] <= d[size_t(c - 1)] && d[size_t(c)] <= d[size_t(tau)]) { best = c; break; }
        }
    }
    if (best < 0) return -1;
    const double y0 = d[size_t(best - 1)], y1 = d[size_t(best)], y2 = d[size_t(best + 1)];
    const double den = y0 - 2 * y1 + y2;
    const double lag = best + (std::abs(den) > 1e-12 ? std::clamp(0.5 * (y0 - y2) / den, -0.5, 0.5) : 0.0);
    return 69.0 + 12.0 * std::log2(sr / lag / 440.0);
}

// A root+fifth dyad repeats an octave below its root, so YIN reports a pitch with no energy at it
// (nor at its 5th and 7th partials). The reference then takes the root.
static double dyadRoot(const std::vector<float>& x, double sr, long centre, double midi) {
    const double f = hz(midi);
    if (midi < 0 || f >= 160.0) return midi;
    const long n = std::lround(8.0 * sr / f), begin = centre - n / 2;
    if (begin < 0 || begin + n >= static_cast<long>(x.size())) return midi;
    double p[10] = {}, total = 1e-20;
    for (int k = 1; k <= 9; ++k) {
        double re = 0, im = 0;
        for (long j = 0; j < n; ++j) {
            const double w = 0.5 - 0.5 * std::cos(2 * kPi * j / n), ph = 2 * kPi * f * k * j / sr;
            re += w * x[size_t(begin + j)] * std::cos(ph);
            im += w * x[size_t(begin + j)] * std::sin(ph);
        }
        total += p[k] = re * re + im * im;
    }
    const bool dyad = p[1] + p[5] + p[7] < 0.001 * total && p[2] > 0.05 * total && p[3] > 0.02 * total;
    return dyad ? midi + 12.0 : midi;
}

static Stats gSharpA, gSharpB; // DI frames at G#1

static void di(const juce::File& file, Stats& totalA, Stats& totalB, Stats& lowA, Stats& lowB, double& seconds) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    if (reader == nullptr) { std::printf("cannot read %s\n", file.getFullPathName().toRawUTF8()); return; }
    const double sr = reader->sampleRate;
    juce::AudioBuffer<float> buf(int(reader->numChannels), int(reader->lengthInSamples));
    reader->read(&buf, 0, buf.getNumSamples(), 0, true, true);
    const std::vector<float> x(buf.getReadPointer(0), buf.getReadPointer(0) + buf.getNumSamples());
    seconds += x.size() / sr;
    const auto tr = runTracker(x, sr), tu = runTuner(x, sr);

    std::vector<double> ref;
    long voicedRef = 0, dyadFrames = 0;
    for (size_t i = 0; i < tr.midi.size(); ++i)
    {
        const long at = static_cast<long>(i * kStep * sr);
        const double raw = reference(x, sr, at);
        const double fixed = dyadRoot(x, sr, at, raw);
        if (raw >= 0) ++voicedRef;
        if (fixed != raw) ++dyadFrames;
        ref.push_back(std::getenv("NT_RAWREF") ? raw : fixed);
    }
    // Stable: reference holds within 40 cents over +-40 ms.
    auto stable = [&](size_t i) {
        if (i < 8 || i + 8 >= ref.size() || ref[i] < 0) return false;
        for (size_t k = i - 8; k <= i + 8; ++k)
            if (ref[k] < 0 || std::abs(ref[k] - ref[i]) > 0.4) return false;
        return true;
    };
    Stats a, b;
    for (size_t i = 0; i < ref.size(); ++i)
        if (stable(i)) {
            a.frame(tr.midi[i], ref[i]);
            b.frame(tu.midi[i], ref[i]);
            if (std::abs(ref[i] - 32.0) < 0.5) { gSharpA.frame(tr.midi[i], ref[i]); gSharpB.frame(tu.midi[i], ref[i]); }
            if (ref[i] < 35.5) { lowA.frame(tr.midi[i], ref[i]); lowB.frame(tu.midi[i], ref[i]); }
        }

    // Reference attacks: 2 ms RMS jumps 12 dB above the quietest of the previous 40 ms.
    const int hop = static_cast<int>(0.002 * sr);
    std::vector<double> rms;
    for (size_t p = 0; p + size_t(hop) <= x.size(); p += size_t(hop)) {
        double e = 0;
        for (int j = 0; j < hop; ++j) e += double(x[p + size_t(j)]) * x[p + size_t(j)];
        rms.push_back(std::sqrt(e / hop));
    }
    double lastAttack = -1;
    for (size_t i = 20; i < rms.size(); ++i) {
        const double floor = *std::min_element(rms.begin() + long(i) - 20, rms.begin() + long(i));
        const double t = double(i * size_t(hop)) / sr;
        if (rms[i] < 0.01 || rms[i] < 4.0 * floor || t - lastAttack < 0.1) continue;
        lastAttack = t;
        // Count the attack only if a stable reference note follows within 60..120 ms.
        for (size_t k = size_t((t + 0.06) / kStep); k < size_t((t + 0.12) / kStep) && k < ref.size(); ++k)
            if (stable(k)) {
                onset(a, tr, t, ref[k], 0.25);
                onset(b, tu, t, ref[k], 0.25);
                break;
            }
    }

    // Note-on events that no reference pitch nearby supports.
    int checked = 0, octave = 0, other = 0;
    for (const auto& on : tr.ons) {
        double nearest = 1000;
        for (double back = -0.03; back <= 0.06; back += kStep) {
            const long k = std::lround((on.first - back) / kStep);
            if (k >= 0 && k < long(ref.size()) && ref[size_t(k)] >= 0 && std::abs(ref[size_t(k)] - on.second) < std::abs(nearest))
                nearest = ref[size_t(k)] - on.second;
        }
        if (nearest > 999) continue;
        ++checked;
        const double d = std::abs(nearest);
        if (d > 0.8) { if (std::abs(d - 12) < 0.8 || std::abs(d - 19) < 0.8 || std::abs(d - 24) < 0.8) ++octave; else ++other; }
    }
    std::printf("%s (%.0f Hz, %.1f s): tracker NoteOn %zu, checkable %d, octave/harmonic %d, other mismatch %d\n",
                file.getFileName().toRawUTF8(), sr, x.size() / sr, tr.ons.size(), checked, octave, other);
    std::printf("    reference frames with pitch %ld, of them root+fifth dyads %ld\n", voicedRef, dyadFrames);
    a.print("NoteTracker");
    b.print("ChromaticTuner");
    totalA.add(a);
    totalB.add(b);
}

// Share of one core for the tracker on 60 s of notes.
static void cpu() {
    for (double sr : { 48000.0, 96000.0, 192000.0 }) {
        std::vector<Note> notes;
        for (int i = 0; i < 120; ++i) notes.push_back({ i * 0.5, i * 0.5 + 0.45, 33.0 + i % 12 });
        const auto x = render(notes, kTimbres[0], sr, 60.0);
        auto t = std::make_unique<NoteTracker>();
        t->prepare(sr);
        int events = 0;
        double worst = 0;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (size_t p = 0; p + 64 <= x.size(); p += 64) {
            const double a = juce::Time::getMillisecondCounterHiRes();
            t->process(x.data() + p, 64, [&](const NoteTracker::Event&) { ++events; });
            worst = std::max(worst, juce::Time::getMillisecondCounterHiRes() - a);
        }
        std::printf("CPU %.0f Hz: %.2f %% of one core, worst 64-sample block %.3f ms (deadline %.3f ms)\n",
                    sr, (juce::Time::getMillisecondCounterHiRes() - t0) / 600.0, worst, 64000.0 / sr);
    }
}

// ---- Hand-checked labels ----
struct Label { std::string source, type; double start = 0, end = 0; int midi = 0; };
struct Onsets {
    int n = 0, missed = 0;
    std::vector<double> ms;
    void add(const Onsets& o) { n += o.n; missed += o.missed; ms.insert(ms.end(), o.ms.begin(), o.ms.end()); }
    // Quantile over ALL notes: a missed one counts as infinitely late (-1 = the quantile is a miss).
    double all(double p) const {
        auto v = ms; std::sort(v.begin(), v.end());
        const size_t k = size_t(std::max(1.0, std::ceil(p * n))) - 1;
        return k < v.size() ? v[k] : -1.0;
    }
    double caught(double p) const {
        if (ms.empty()) return -1;
        auto v = ms; std::sort(v.begin(), v.end());
        return v[size_t(std::max(1.0, std::ceil(p * v.size()))) - 1];
    }
    int within(double limit) const { return int(std::count_if(ms.begin(), ms.end(), [&](double v) { return v <= limit; })); }
};
struct LabelScore {
    Onsets type[4]; // new, repeat, legato, unsure
    int ons = 0, extraSame = 0, extraOctave = 0, extraOther = 0;
    Stats frames, low, loose; // loose: every frame against the label, no reference pitch
    double seconds = 0;
    void add(const LabelScore& o) {
        for (int i = 0; i < 4; ++i) type[i].add(o.type[i]);
        ons += o.ons; extraSame += o.extraSame; extraOctave += o.extraOctave; extraOther += o.extraOther;
        frames.add(o.frames); loose.add(o.loose); low.add(o.low); seconds += o.seconds;
    }
    void print(const char* name) const {
        static const char* kNames[] = { "new", "repeat", "legato", "unsure" };
        std::printf("%s (%.1f s)\n", name, seconds);
        Onsets picks = type[0];
        picks.add(type[1]);
        auto row = [](const char* what, const Onsets& o) {
            if (o.n > 0)
                std::printf("  %-10s n %3d missed %3d within60 %3d | p50/p95 of all %6.1f/%6.1f | of caught %6.1f/%6.1f ms\n",
                            what, o.n, o.missed, o.within(60.0), o.all(0.5), o.all(0.95), o.caught(0.5), o.caught(0.95));
        };
        for (int i = 0; i < 4; ++i) row(kNames[i], type[i]);
        row("new+repeat", picks);
        std::printf("  NoteOn %d, unlabelled: same pitch %d, octave/twelfth %d, other %d\n", ons, extraSame, extraOctave, extraOther);
        auto f = [](const char* what, const Stats& s) {
            const double n = s.frames ? s.frames / 100.0 : 1.0;
            std::printf("  %-10s n %5lld within35c %6.2f%% silent %5.2f%% octave %5.2f%% other %5.2f%%\n",
                        what, s.frames, s.good / n, s.silent / n, s.octave / n, s.other / n);
        };
        f("frames", frames);
        f("A1+B1", low);
        f("raw label", loose); // +-70 cents
    }
};

static LabelScore labelled(const juce::File& file, const std::vector<Label>& notes, int number) {
    LabelScore out;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    if (reader == nullptr || notes.empty()) { std::printf("excerpt %d: cannot read\n", number); return out; }
    const double sr = reader->sampleRate;
    const double t0 = std::max(0.0, notes.front().start - 1.0); // 1 s of the recording before the first label
    const auto from = juce::int64(t0 * sr);
    const int count = int(std::min<juce::int64>(juce::int64((notes.back().end - t0 + 0.3) * sr), reader->lengthInSamples - from));
    juce::AudioBuffer<float> buf(int(reader->numChannels), count);
    reader->read(&buf, 0, count, from, true, true);
    const std::vector<float> x(buf.getReadPointer(0), buf.getReadPointer(0) + count);
    const auto tr = runTracker(x, sr);
    const bool list = std::getenv("NT_LIST") != nullptr;
    out.seconds = notes.back().end - notes.front().start;

    // Each label takes the first unused NoteOn of its pitch between itself (-10 ms) and the next label.
    std::vector<char> used(tr.ons.size(), 0);
    for (size_t i = 0; i < notes.size(); ++i) {
        const auto& l = notes[i];
        const int k = l.type == "new" ? 0 : l.type == "repeat" ? 1 : l.type == "legato" ? 2 : 3;
        const double a = l.start - t0;
        double stop = l.end - t0;
        if (i + 1 < notes.size()) stop = std::min(stop + 0.03, notes[i + 1].start - t0); // a slurred-in tail
        double ms = -1;
        for (size_t e = 0; e < tr.ons.size(); ++e)
            if (!used[e] && tr.ons[e].first >= a - 0.01 && tr.ons[e].first < stop && tr.ons[e].second == l.midi) {
                used[e] = 1;
                ms = (tr.ons[e].first - a) * 1000.0;
                break;
            }
        ++out.type[k].n;
        if (ms > -900 && ms != -1) out.type[k].ms.push_back(ms); else ++out.type[k].missed;
        if (list) std::printf("    %d %8.3f %3d %-7s %s%.1f\n", number, l.start, l.midi, l.type.c_str(), ms == -1 ? "MISSED " : "", ms);

        // Frames from 60 ms after the label. The label gives the octave, offline YIN the exact pitch.
        for (double t = a + 0.06; t < l.end - t0 - 0.01; t += kStep) {
            const size_t f = size_t(t / kStep);
            const double mid = f * kStep;
            if (f < tr.midi.size()) // 70 cents scaled to the 35 of Stats::frame
                out.loose.frame(tr.midi[f] < 0 ? -1.0
                                : std::abs(tr.midi[f] - l.midi) <= 0.7 ? double(l.midi) : tr.midi[f], l.midi);
            double ref = 0;
            bool steady = true;
            for (double d : { -0.02, 0.02, 0.0 }) {
                const double y = reference(x, sr, long((mid + d) * sr));
                ref = y < 0 ? -1 : y + 12.0 * std::round((l.midi - y) / 12.0);
                if (ref < 0 || std::abs(ref - l.midi) > 0.7) { steady = false; break; }
            }
            if (!steady || f >= tr.midi.size()) continue;
            out.frames.frame(tr.midi[f], ref);
            if (l.midi == 33 || l.midi == 35) out.low.frame(tr.midi[f], ref);
        }
    }
    for (size_t e = 0; e < tr.ons.size(); ++e) {
        const double t = tr.ons[e].first + t0;
        if (t < notes.front().start || t >= notes.back().end) continue;
        ++out.ons;
        if (used[e]) continue;
        // Compared with the label at this time and, just after a change, with the one before.
        double d = 1000;
        for (const auto& l : notes)
            if (t >= l.start && t < l.end + 0.04 && std::abs(tr.ons[e].second - l.midi) < d)
                d = std::abs(tr.ons[e].second - l.midi);
        const bool octave = d == 12 || d == 19 || d == 24;
        ++(d == 0 ? out.extraSame : octave ? out.extraOctave : out.extraOther);
        if (list) std::printf("    %d %8.3f %3d EXTRA (%s)\n", number, t, tr.ons[e].second, d == 0 ? "same" : octave ? "octave" : "other");
    }
    return out;
}

static int runLabels(int argc, char** argv) {
    juce::StringArray lines;
    juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]).readLines(lines);
    std::vector<Label> all;
    for (int i = 1; i < lines.size(); ++i) {
        const auto c = juce::StringArray::fromTokens(lines[i], "\t", "");
        if (c.size() >= 6 && (c[5].trim() == "1" || std::getenv("NT_DRAFT")))
            all.push_back({ c[0].toStdString(), c[4].toStdString(), c[1].getDoubleValue(), c[2].getDoubleValue(), c[3].getIntValue() });
    }
    int first = 3;
    juce::StringArray only;
    if (argc > 4 && juce::String(argv[3]) == "--only") { only = juce::StringArray::fromTokens(argv[4], ",", ""); first = 5; }
    LabelScore total;
    for (int i = first; i < argc; ++i) {
        const int number = i - first + 1;
        if (!only.isEmpty() && !only.contains(juce::String(number))) continue;
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(argv[i]);
        std::vector<Label> notes;
        for (const auto& l : all)
            if (file.getFileName() == juce::String(l.source)) notes.push_back(l);
        // A recording given twice holds two excerpts: the k-th mention takes the k-th run of labels (gap over 5 s).
        for (int skip = int(std::count_if(argv + first, argv + i, [&](const char* a) { return juce::String(a) == argv[i]; })); ; --skip) {
            size_t end = 1;
            while (end < notes.size() && notes[end].start - notes[end - 1].end < 5.0) ++end;
            if (skip == 0) { notes.resize(std::min(end, notes.size())); break; }
            notes.erase(notes.begin(), notes.begin() + long(std::min(end, notes.size())));
        }
        const auto s = labelled(file, notes, number);
        s.print(("excerpt " + std::to_string(number)).c_str());
        total.add(s);
    }
    total.print("TOTAL");
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 3 && juce::String(argv[1]) == "--labels")
        return runLabels(argc, argv);
    cpu();
    synthetic();
    Stats a, b, lowA, lowB;
    double seconds = 0;
    for (int i = 1; i < argc; ++i)
        di(juce::File::getCurrentWorkingDirectory().getChildFile(argv[i]), a, b, lowA, lowB, seconds);
    if (argc > 1) {
        std::printf("ALL DI (%.0f s)\n", seconds);
        a.print("NoteTracker");
        b.print("ChromaticTuner");
        std::printf("DI frames at B1 and below\n");
        lowA.print("NoteTracker");
        lowB.print("ChromaticTuner");
        std::printf("DI frames at G#1\n");
        gSharpA.print("NoteTracker");
        gSharpB.print("ChromaticTuner");
    }
}
