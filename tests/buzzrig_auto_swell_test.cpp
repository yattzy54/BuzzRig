// Auto Swell core (v3 25-swell). Limits are those of docs/gojira-measurements/v3/iterations/25-swell.md.
// Synthetic input with known onsets; no DI needed. An argument such as 48000 runs one sample rate only,
// `--cpu-bench` prints ns per stereo sample instead.
#include "buzzrig/dsp/AutoSwell.h"
#include "note_tracker_synth.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <thread>
#include <vector>

using buzzrig::AutoSwell;
using buzzrig::KeyGate;
using notesynth::kPi;
using notesynth::kTimbres;
using notesynth::Note;
using Buf = std::vector<float>;

static thread_local long gAllocs = 0;
static thread_local bool gCount = false;
void* operator new(std::size_t n) {
    if (gCount) ++gAllocs;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static std::atomic<int> gPass{0}, gFail{0};
static void check(bool ok, const std::string& what, double value) {
    ++(ok ? gPass : gFail);
    std::printf("%s: %s (%.6g)\n", ok ? "PASS" : "FAIL", what.c_str(), value);
}
static std::string at(const char* what, double sr) { return std::string(what) + " @" + std::to_string(int(sr)); }
static double db(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }

static AutoSwell::Parameters params(float rise = 300.0f, float retrigger = 6.0f) {
    AutoSwell::Parameters p;
    p.on = true;
    p.riseMs = rise;
    p.retriggerDb = retrigger;
    return p;
}
static AutoSwell make(double sr, const AutoSwell::Parameters& p) {
    AutoSwell s;
    s.prepare(sr);
    s.setParameters(p);
    return s;
}

struct Trace {
    std::vector<double> starts; // seconds
    Buf gain, out;
};
static Trace trace(double sr, const Buf& in, const AutoSwell::Parameters& p) {
    AutoSwell s = make(sr, p);
    Trace t;
    t.out = in;
    t.gain.resize(in.size());
    unsigned seen = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        s.process(&t.out[i], nullptr, 1);
        t.gain[i] = s.currentGain();
        if (s.swellCount() != seen) t.starts.push_back(double(i) / sr);
        seen = s.swellCount();
    }
    return t;
}
static double maxStep(const Buf& v) {
    double m = 0;
    for (size_t i = 1; i < v.size(); ++i) m = std::max(m, std::abs(double(v[i]) - v[i - 1]));
    return m;
}
static double energy(const Buf& v, double sr, double from, double seconds) {
    double e = 0;
    for (size_t i = size_t(from * sr); i < std::min(v.size(), size_t((from + seconds) * sr)); ++i) e += double(v[i]) * v[i];
    return e;
}
static Buf sine(double sr, double hz, double amp, double seconds) {
    Buf v(size_t(seconds * sr));
    for (size_t i = 0; i < v.size(); ++i) v[i] = float(amp * std::sin(2 * kPi * hz * double(i) / sr));
    return v;
}
static void add(Buf& to, const Buf& from) {
    for (size_t i = 0; i < to.size(); ++i) to[i] += from[i];
}

struct Match { int missed = 0, extra = 0; double late = 0; };
static Match match(const std::vector<double>& starts, const std::vector<double>& onsets) {
    Match m;
    size_t used = 0;
    for (double o : onsets) {
        bool hit = false;
        for (double s : starts)
            if (!hit && s >= o - 1e-4 && s <= o + 0.005) {
                hit = true;
                ++used;
                m.late = std::max(m.late, s - o);
            }
        m.missed += !hit;
    }
    m.extra = int(starts.size() - used);
    return m;
}

static void attacks(double sr) {
    Match iso, rep;
    double leakOpen = 0, leakClosed = 0;
    for (const auto& timbre : kTimbres)
        for (double peak : {0.3, 0.03})
            for (double midi : {33.0, 40.0, 52.0, 64.0, 76.0}) {
                // isolated: 0.8 s of silence between the notes closes the gain
                std::vector<Note> notes;
                std::vector<double> on;
                for (int k = 0; k < 4; ++k) {
                    notes.push_back({0.1 + k * 1.4, 0.7 + k * 1.4, midi});
                    on.push_back(notes.back().start);
                }
                Buf in = notesynth::render(notes, timbre, sr, 5.8, peak);
                Trace t = trace(sr, in, params());
                Match m = match(t.starts, on);
                iso.missed += m.missed; iso.extra += m.extra; iso.late = std::max(iso.late, m.late);
                for (double o : on) leakClosed = std::max(leakClosed, energy(t.out, sr, o, 0.02) / energy(in, sr, o, 0.02));

                // the same note picked again while it rings
                for (double gap : {0.25, 0.125}) {
                    notes.clear(); on.clear();
                    for (int k = 0; k < 8; ++k) {
                        notes.push_back({0.1 + k * gap, 0.1 + (k + 1) * gap, midi});
                        on.push_back(notes.back().start);
                    }
                    in = notesynth::render(notes, timbre, sr, 0.1 + 8 * gap, peak);
                    t = trace(sr, in, params(100.0f));
                    m = match(t.starts, on);
                    rep.missed += m.missed; rep.extra += m.extra; rep.late = std::max(rep.late, m.late);
                }
                // leak with the gain fully open before the pick
                notes = {{0.1, 1.1, midi}, {1.1, 2.0, midi}};
                in = notesynth::render(notes, timbre, sr, 2.0, peak);
                t = trace(sr, in, params());
                leakOpen = std::max(leakOpen, energy(t.out, sr, 1.1, 0.02) / energy(in, sr, 1.1, 0.02));
            }
    check(iso.missed == 0, at("S1 isolated attacks missed", sr), iso.missed);
    check(iso.extra == 0, at("S1 extra swells on isolated notes", sr), iso.extra);
    check(iso.late <= 0.005, at("S1 worst trigger delay s", sr), iso.late);
    check(rep.missed == 0, at("S2 repeated picks missed", sr), rep.missed);
    check(rep.extra == 0, at("S2 extra swells on repeated picks", sr), rep.extra);
    check(rep.late <= 0.005, at("S2 worst trigger delay s", sr), rep.late);
    check(leakOpen <= 0.15, at("S8 energy share of first 20 ms, gain open", sr), leakOpen);
    check(leakClosed <= 0.01, at("S8 energy share of first 20 ms, after silence", sr), leakClosed);
}

static void sustained(double sr) {
    enum { kNote, kVibrato, kBeats, kChords, kNoise, kKinds };
    int bad[kKinds][2] = {}; // deviations from the expected swell count at Retrigger 6 and 3 dB
    auto expect = [&](int kind, const Buf& in, int wanted) {
        for (int set = 0; set < 2; ++set)
            bad[kind][set] += std::abs(int(trace(sr, in, params(300.0f, set == 0 ? 6.0f : 3.0f)).starts.size()) - wanted);
    };
    for (const auto& timbre : kTimbres) {
        for (double midi : {33.0, 45.0, 64.0}) {
            expect(kNote, notesynth::render({{0.1, 8.0, midi}}, timbre, sr, 8.0), 1);
            expect(kVibrato, notesynth::render({{0.1, 6.0, midi, 0, 50}}, timbre, sr, 6.0), 1);
        }
        // Two equal strings beating to a full null, decaying below the threshold.
        const Buf still = notesynth::render({{0.1, 8.0, 45.0}}, timbre, sr, 8.0, 0.15);
        for (double beat : {0.5, 1.0, 2.0, 3.5, 6.0, 9.0, 12.0}) {
            const double f = notesynth::hz(45.0);
            Buf in = notesynth::render({{0.1, 8.0, 45.0 + 12.0 * std::log2((f + beat) / f)}}, timbre, sr, 8.0, 0.15, 0.0003, 2);
            add(in, still);
            expect(kBeats, in, 1);
        }
        const std::vector<std::vector<double>> chords = {{40, 47, 52}, {40, 47, 52, 56, 59, 64}, {45, 52, 57, 60, 64}, {33, 34}};
        for (const auto& chord : chords) {
            Buf in(size_t(8.0 * sr), 0.0f);
            uint32_t seed = 1;
            for (double midi : chord) { // slightly out of tune, strummed over a few ms
                add(in, notesynth::render({{0.1 + 0.002 * seed, 8.0, midi + 0.03 * std::sin(seed * 2.1)}}, timbre, sr, 8.0, 0.1, 0.0001, seed));
                ++seed;
            }
            expect(kChords, in, 1);
        }
    }
    for (double level : {0.0005, 0.0033, 0.02, 0.3}) // below, around and above the threshold (0.00316)
        expect(kNoise, notesynth::render({{100.0, 101.0, 40.0}}, kTimbres[0], sr, 8.0, 0.3, level), level < 0.003 ? 0 : 1);

    const char* names[] = {"S3 restarts, long note", "S3 restarts, vibrato", "S3 restarts, full-null beats", "S3 restarts, chords", "S3 restarts, steady noise"};
    for (int k = 0; k < kKinds; ++k) {
        check(bad[k][0] == 0, at(names[k], sr), bad[k][0]);
        std::printf("INFO: %s at Retrigger 3 dB: %d\n", at(names[k], sr).c_str(), bad[k][1]);
    }

    // One legato step per pick: in a longer chain the generator restarts the decay from the previous note, which is a
    // 1.6 dB amplitude step. Without noise nothing masks the partials that move towards the pick band.
    // KNOWN LIMIT: 3 poles lift a partial by up to 7.5 dB on +5 st, so a few upward steps do restart. The criterion
    // (none) is a FAIL in the report; this guards the measured rate from getting worse.
    int legato = 0, small = 0, slides = 0, runs = 0;
    double back = 0;
    for (const auto& timbre : kTimbres)
        for (int midi = 33; midi <= 76; ++midi)
            for (double noise : {0.0, 0.0003}) {
                for (int step = -5; step <= 5; ++step) {
                    if (step == 0) continue;
                    const std::vector<Note> notes = {{0.1, 0.35, double(midi)}, {0.35, 0.6, double(midi + step), 0, 0, false}};
                    const Trace t = trace(sr, notesynth::render(notes, timbre, sr, 0.45, 0.3, noise), params(1000.0f));
                    ++runs;
                    if (t.starts.size() != 1) {
                        ++legato;
                        small += step <= 3;
                        continue;
                    }
                    for (size_t i = size_t(0.12 * sr); i < t.gain.size(); ++i) back = std::max(back, double(t.gain[i - 1]) - t.gain[i]);
                }
                if (midi % 5 == 0)
                    slides += int(trace(sr, notesynth::render({{0.1, 0.8, double(midi), midi + 5.0}}, timbre, sr, 0.75, 0.3, noise), params()).starts.size()) != 1;
            }
    check(small == 0, at("S4 restarts by legato -5..+3 st", sr), small);
    if (legato > 0) std::printf("KNOWN FAIL: %s: %d of %d\n", at("S4 strict criterion, legato +4..+5 st restarts", sr).c_str(), legato, runs);
    check(legato * 100 <= runs, at("S4 guard: all legato restarts <= 1 %", sr), legato);
    check(slides == 0, at("S4 restarts by a slide", sr), slides);
    check(back <= 1e-6, at("S4 gain never falls without a restart", sr), back);
}

// Held-out cases (H1..H4): none of them was used to tune the detector. Other timbres, pitches between the semitones,
// other levels and times, gliding hammer-ons, softer picks and weaker pick noise.
static const notesynth::Timbre kHeldOut[] = {
    { "bright",  { 1.0, 0.75, 0.6, 0.5, 0.45, 0.4, 0.35, 0.3, 0.25, 0.2 }, 0.0 },
    { "odd",     { 1.0, 0.05, 0.6, 0.05, 0.4, 0.04, 0.25, 0.03, 0.18, 0.02 }, 0.0 },
    { "dark",    { 1.0, 0.35, 0.12, 0.05, 0.02, 0.01, 0.005, 0.0, 0.0, 0.0 }, 0.0 },
    { "nasal",   { 0.3, 0.4, 0.5, 0.7, 1.0, 0.8, 0.4, 0.2, 0.1, 0.05 }, 0.00004 },
};

struct Step { double start, midi, velocity, pick; }; // pick: noise of the pick, 0 = legato
// Like notesynth::render, but with a velocity and a pick-noise level per note and a glide time of a legato move.
static Buf phrase(const std::vector<Step>& steps, const notesynth::Timbre& timbre, double sr, double seconds,
                  double peak, double noise, double glideMs) {
    Buf out(size_t(seconds * sr), 0.0f);
    unsigned seed = 12345;
    auto white = [&] { seed = seed * 1103515245u + 12345u; return double(seed >> 8) / double(1u << 23) - 1.0; };
    double sum = 0, phase = 0, struck = 0, velocity = 0;
    for (double h : timbre.harmonic) sum += h;
    size_t cur = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = double(i) / sr;
        while (cur + 1 < steps.size() && t >= steps[cur + 1].start) ++cur;
        const Step& st = steps[cur];
        double v = 0;
        if (t >= steps[0].start) {
            double midi = st.midi;
            const double age = t - st.start;
            if (st.pick > 0) { struck = st.start; velocity = st.velocity; }
            else if (glideMs > 0 && age < glideMs * 0.001)
                midi = steps[cur - 1].midi + (st.midi - steps[cur - 1].midi) * age / (glideMs * 0.001);
            const double f = notesynth::hz(midi), since = t - struck;
            phase += f / sr;
            for (int h = 0; h < 10; ++h) {
                const double k = h + 1, stretch = std::sqrt(1.0 + timbre.inharmonicity * k * k);
                if (f * k * stretch < 0.45 * sr) v += timbre.harmonic[h] * std::sin(2 * kPi * phase * k * stretch);
            }
            v *= velocity * std::min(1.0, since / 0.003) * std::exp(-since / 1.2) * 2.2 / sum;
            if (st.pick > 0 && age < 0.006) v += velocity * st.pick * white() * (1.0 - age / 0.006);
        }
        out[i] = float(peak * v + noise * white());
    }
    return out;
}

static void heldOut(double sr) {
    int near = 0, nearRuns = 0, far = 0, farRuns = 0;
    int n = 0;
    for (const auto& timbre : kHeldOut)
        for (double midi = 33.37; midi < 76.5; midi += 1.0)
            for (int step = 1; step <= 12; ++step, ++n) {
                const double when = (n % 2) ? 0.23 : 0.52, glide = (n % 3) * 3.0, peak = (n % 5) ? 0.12 : 0.7;
                const Buf in = phrase({{0.1, midi, 1.0, 0.5}, {when, midi + step, 1.0, 0.0}}, timbre, sr, when + 0.1,
                                      peak, (n % 4) ? 0.0001 : 0.001, glide);
                const bool extra = trace(sr, in, params(1000.0f)).starts.size() != 1;
                (step <= 5 ? near : far) += extra;
                ++(step <= 5 ? nearRuns : farRuns);
            }
    // KNOWN LIMIT: the criterion of H1, H2 and H3 (none) is a FAIL in the report; these guard the measured rates.
    auto known = [&](int count, int allowed, const std::string& what) {
        if (count > 0) std::printf("KNOWN FAIL: %s: %d\n", what.c_str(), count);
        check(count <= allowed, "guard: " + what, count);
    };
    known(near, 3, at("H1 held-out legato +1..+5 restarts", sr) + " of " + std::to_string(nearRuns));
    known(far, 526, at("H2 held-out legato +6..+12 restarts", sr) + " of " + std::to_string(farRuns));

    // Picks over a ringing note: same pitch and moves up and down.
    for (double pick : {0.5, 0.15, 0.05}) {
        int missed = 0, extra = 0, picks = 0;
        for (const auto& timbre : kHeldOut)
            for (double midi = 33.37; midi < 76.5; midi += 3.0)
                for (int move : {-7, 0, 3, 5, 9, 12})
                    for (double velocity : {1.0, 0.5}) {
                        const double gap = velocity > 0.7 ? 0.17 : 0.33;
                        std::vector<Step> steps = {{0.1, midi, 1.0, 0.5}};
                        std::vector<double> on = {0.1};
                        for (int k = 1; k < 4; ++k) {
                            steps.push_back({0.1 + k * gap, midi + (k % 2) * move, velocity, pick});
                            on.push_back(steps.back().start);
                        }
                        const Match m = match(trace(sr, phrase(steps, timbre, sr, 0.1 + 4 * gap, 0.2, 0.0001, 0), params(100.0f)).starts, on);
                        missed += m.missed;
                        extra += m.extra;
                        picks += int(on.size());
                    }
        const std::string what = at("held-out picks, noise ", sr) + " " + std::to_string(pick) + " of " + std::to_string(picks);
        if (pick == 0.5) {
            known(missed, 54, "H3 missed " + what);
            check(extra == 0, "H3 extra " + what, extra);
        } else
            std::printf("INFO: H4 %s: missed %d, extra %d\n", what.c_str(), missed, extra);
    }
}

static void gated(double sr) {
    const std::vector<double> opens = {0.2, 0.9, 1.7};
    int bad = 0, onClose = 0;
    double late = 0;
    for (const auto& timbre : kTimbres)
        for (int kind = 0; kind < 3; ++kind) {
            Buf in = kind == 2 ? notesynth::render({{100, 101, 40}}, timbre, sr, 2.5, 0.3, 0.1)
                               : notesynth::render({{0.0, 2.5, kind == 0 ? 40.0 : 57.0}}, timbre, sr, 2.5);
            for (size_t i = 0; i < in.size(); ++i) { // hard cut, 0.35 s open
                const double t = double(i) / sr;
                bool open = false;
                for (double o : opens) open |= t >= o && t < o + 0.35;
                if (!open) in[i] = 0.0f;
            }
            const auto starts = trace(sr, in, params()).starts;
            const Match m = match(starts, opens);
            bad += m.missed + m.extra;
            late = std::max(late, m.late);
            for (double o : opens)
                for (double s : starts) onClose += s > o + 0.34 && s < o + 0.45;
        }
    check(bad == 0, at("S5 hard gate: missed + extra swells", sr), bad);
    check(onClose == 0, at("S5 hard gate: swells on closing", sr), onClose);
    check(late <= 0.005, at("S5 hard gate: worst delay s", sr), late);

    // The product's own gate in front: picks with pauses, noise below the gate threshold.
    std::vector<Note> notes;
    std::vector<double> on;
    for (int k = 0; k < 6; ++k) {
        notes.push_back({0.1 + k * 0.5, 0.4 + k * 0.5, 40.0 + 5 * k});
        on.push_back(notes.back().start);
    }
    Buf in = notesynth::render(notes, kTimbres[0], sr, 3.2, 0.3, 0.002);
    KeyGate gate;
    KeyGate::Parameters gp;
    gp.releaseMs = 5.0f;
    gate.setParameters(gp);
    gate.prepare(sr);
    for (float& x : in) x *= gate.detect(x, x);
    const Match m = match(trace(sr, in, params()).starts, on);
    check(m.missed + m.extra == 0, at("S5 KeyGate in front: missed + extra swells", sr), m.missed + m.extra);
}

static void stereo(double sr) {
    const Buf note = notesynth::render({{0.1, 0.9, 45}, {0.9, 2.0, 50}}, kTimbres[0], sr, 2.0);
    for (float ratio : {0.25f, -1.0f}) { // quiet right channel, opposite polarity
        Buf l = note, r = note;
        for (float& x : r) x *= ratio;
        AutoSwell s = make(sr, params());
        s.process(l.data(), r.data(), int(l.size()));
        double worst = 0;
        for (size_t i = 0; i < l.size(); ++i) worst = std::max(worst, std::abs(double(l[i]) * ratio - r[i]));
        check(worst <= 1e-6, at(ratio < 0 ? "S6 balance, opposite polarity" : "S6 balance, right -12 dB", sr), worst);
        check(s.swellCount() == 2, at("S6 swells for two picks", sr), s.swellCount());
    }
    // attacks in the right channel only move both channels
    Buf l = sine(sr, 110, 0.05, 2.0), r = note;
    AutoSwell s = make(sr, params());
    s.process(l.data(), r.data(), int(l.size()));
    check(s.swellCount() == 3, at("S6 left sustain + two right picks", sr), s.swellCount());
    Buf m1 = note, l2 = note, r2 = note;
    AutoSwell a = make(sr, params()), b = make(sr, params());
    a.process(m1.data(), nullptr, int(m1.size()));
    b.process(l2.data(), r2.data(), int(l2.size()));
    check(m1 == l2 && m1 == r2, at("S6 mono equals dual mono, bit-exact", sr), 0);
}

static void clicks(double sr) {
    // Gain trajectory of a real re-pick applied to a clean sine: only the gain can add energy above 2 kHz.
    const Trace t = trace(sr, notesynth::render({{0.1, 1.1, 45}, {1.1, 2.0, 45}}, kTimbres[0], sr, 2.0), params());
    const double step = maxStep(t.gain) * sr;
    check(t.starts.size() == 2 && step <= 480.0, at("S7 fastest gain change per second", sr), step);
    Buf v = sine(sr, 110, 1.0, 2.0);
    for (size_t i = 0; i < v.size(); ++i) v[i] *= t.gain[i];
    for (int pass = 0; pass < 4; ++pass) { // 24 dB/oct one-pole cascade
        double s = 0;
        const double g = std::tan(kPi * 2000 / sr), k = g / (1 + g);
        for (float& x : v) {
            const double w = k * (x - s), low = w + s;
            s = low + w;
            x = float(x - low);
        }
    }
    double hf = 0;
    for (size_t i = size_t(1.05 * sr); i < size_t(1.2 * sr); ++i) hf = std::max(hf, std::abs(double(v[i])));
    check(db(hf) <= -40.0, at("S7 residue above 2 kHz of the drop, dB", sr), db(hf));

    // on / off / automation: steady sine on the left, picks on the right keep the common gain moving
    const float amp = 0.5f;
    const Buf in = sine(sr, 110, amp, 6.0);
    std::vector<Note> picks;
    for (int k = 0; k < 40; ++k) picks.push_back({0.05 + k * 0.147, 0.05 + (k + 1) * 0.147, 45});
    Buf out = in, key = notesynth::render(picks, kTimbres[0], sr, 6.0);
    float lowest = 1.0f;
    AutoSwell s;
    s.prepare(sr);
    AutoSwell::Parameters p = params();
    const int blk = int(sr / 750.0); // the same schedule in time at every rate
    int k = 0;
    for (size_t i = 0; i + blk <= out.size(); i += blk, ++k) {
        p.on = (k / 40) % 3 != 0;
        p.mixPercent = float(k % 7) * 16.0f;
        p.riseMs = (k % 5) ? 20.0f : 3000.0f;
        p.thresholdDb = (k / 90) % 2 ? -20.0f : -60.0f;
        p.retriggerDb = (k % 3) ? 3.0f : 24.0f;
        s.setParameters(p);
        s.process(out.data() + i, key.data() + i, blk);
        lowest = std::min(lowest, s.currentGain());
    }
    check(s.swellCount() >= 10 && lowest < 0.01f, at("S9 automation run really swells", sr), s.swellCount());
    double excess = 0; // per sample, so the steep parts of the sine do not hide anything
    for (size_t i = 1; i < in.size(); ++i)
        excess = std::max(excess, std::abs(double(out[i]) - out[i - 1]) - std::abs(double(in[i]) - in[i - 1]));
    check(excess <= 0.0105 * amp * 48000.0 / sr, at("S9 extra sample step under automation", sr), excess);

    // switched on over a ringing note: untouched until the next pick
    out = in;
    AutoSwell e;
    e.prepare(sr);
    e.setParameters({});
    e.process(out.data(), nullptr, int(sr));
    e.setParameters(params());
    e.process(out.data() + size_t(sr), nullptr, int(sr));
    check(out == in && e.swellCount() == 0, at("S9 switch-on over a ringing note is transparent", sr), e.swellCount());
}

static void common(double sr) {
    const Buf in = notesynth::render({{0.1, 0.5, 45}, {0.5, 0.9, 45}, {1.8, 2.3, 50}}, kTimbres[0], sr, 2.6);
    auto run = [&](auto next) {
        Buf l = in, r = in;
        AutoSwell s = make(sr, params());
        for (size_t i = 0; i < l.size();) {
            const int n = int(std::min<size_t>(next(), l.size() - i));
            s.process(l.data() + i, r.data() + i, n);
            i += size_t(n);
        }
        l.insert(l.end(), r.begin(), r.end());
        return l;
    };
    const Buf ref = run([] { return size_t(512); });
    const auto refEnd = ref.begin() + long(in.size());
    bool same = true;
    for (size_t b : {1, 64, 4096}) same &= run([b] { return b; }) == ref;
    unsigned x = 7;
    same &= run([&] { x = x * 1103515245u + 12345u; return size_t(1 + (x >> 16) % 900); }) == ref;
    check(same, at("S10 block split bit-exact", sr), same);

    AutoSwell::Parameters p = params();
    p.on = false;
    Buf v = in;
    AutoSwell off = make(sr, p);
    off.process(v.data(), nullptr, int(v.size()));
    check(v == in, at("S10 off is bit-exact", sr), 0);
    p.on = true;
    p.mixPercent = 0;
    AutoSwell dry = make(sr, p);
    v = in;
    dry.process(v.data(), nullptr, int(v.size()));
    check(v == in, at("S10 Mix 0 is bit-exact", sr), 0);

    // on -> off -> bit-exact again after the fade
    AutoSwell s = make(sr, params());
    v = in;
    const size_t half = v.size() / 2, fade = size_t(0.016 * sr);
    s.process(v.data(), nullptr, int(half));
    s.setParameters({});
    s.process(v.data() + half, nullptr, int(v.size() - half));
    check(std::equal(v.begin() + long(half + fade), v.end(), in.begin() + long(half + fade)), at("S10 exact after switch-off", sr), 0);

    s.setParameters(params());
    s.reset();
    v = in;
    s.process(v.data(), nullptr, int(v.size()));
    check(std::equal(ref.begin(), refEnd, v.begin()), at("S10 reset restores the initial state", sr), 0);

    // garbage input; the last note must swell as in the clean run
    Buf bad = in;
    bad[100] = std::numeric_limits<float>::quiet_NaN();
    bad[size_t(0.3 * sr)] = std::numeric_limits<float>::infinity();
    bad[size_t(1.2 * sr)] = -std::numeric_limits<float>::infinity();
    bad[size_t(1.3 * sr)] = std::numeric_limits<float>::max();
    AutoSwell g = make(sr, params());
    g.process(bad.data(), nullptr, int(bad.size()));
    bool finite = true;
    for (float y : bad) finite &= std::isfinite(y);
    const size_t late = size_t(1.8 * sr);
    check(finite, at("S10 output finite after NaN/Inf", sr), finite);
    check(std::equal(bad.begin() + long(late), bad.end(), ref.begin() + long(late)), at("S10 detector recovers after NaN/Inf", sr), g.swellCount());
    AutoSwell::Parameters np = params();
    np.riseMs = np.thresholdDb = np.retriggerDb = np.mixPercent = std::numeric_limits<float>::quiet_NaN();
    AutoSwell n = make(sr, np);
    v = in;
    n.process(v.data(), nullptr, int(v.size()));
    check(std::equal(ref.begin(), refEnd, v.begin()), at("S10 NaN parameters give defaults", sr), 0);

    // silence and denormals
    Buf z(size_t(3 * sr), 0.0f);
    s.process(z.data(), nullptr, int(z.size()));
    double peak = 0;
    for (float y : z) peak = std::max(peak, std::abs(double(y)));
    check(peak == 0.0, at("S10 no output after the input stops", sr), peak);
    check(s.currentGain() == 0.0f, at("S10 gain closed after silence", sr), s.currentGain());
    bool denormal = false;
    for (float y : ref) denormal |= std::fpclassify(y) == FP_SUBNORMAL;
    check(!denormal, at("S10 no denormal output", sr), denormal);

    Buf l = in, r = in;
    AutoSwell q = make(sr, params());
    gAllocs = 0;
    gCount = true;
    for (size_t i = 0; i + 256 <= l.size(); i += 256) {
        q.setParameters(params(float(20 + i % 500)));
        q.process(l.data() + i, r.data() + i, 256);
    }
    gCount = false;
    check(gAllocs == 0, at("S10 allocations", sr), double(gAllocs));

    // latency: with the gain open an impulse stays where it was
    Buf imp(size_t(sr), 0.0f);
    AutoSwell o = make(sr, {});
    o.process(imp.data(), nullptr, 64);
    o.setParameters(params());
    imp[200] = 0.5f;
    o.process(imp.data(), nullptr, int(imp.size()));
    check(imp[200] == 0.5f && AutoSwell::latencySamples() == 0, at("S10 latency 0", sr), 0);

    // Rise is the 0 -> 1 time
    const Trace t = trace(sr, notesynth::render({{0.1, 1.5, 45}}, kTimbres[0], sr, 1.5), params(500.0f));
    size_t full = 0;
    while (full < t.gain.size() && t.gain[full] < 1.0f) ++full;
    const double rise = t.starts.empty() ? 0.0 : double(full) / sr - t.starts[0];
    check(std::abs(rise - 0.5) <= 0.001, at("Rise 500 ms measured s", sr), rise);
}

static void bench() {
    for (double sr : {48000.0, 96000.0}) {
        const Buf in = notesynth::render({{0.1, 1, 45}, {1, 2, 45}, {2, 4, 50}}, kTimbres[0], sr, 4.0);
        double best = 1e9;
        for (int rep = 0; rep < 15; ++rep) {
            Buf l = in, r = in;
            AutoSwell s = make(sr, params());
            const auto a = std::chrono::steady_clock::now();
            for (size_t i = 0; i + 64 <= l.size(); i += 64) {
                s.setParameters(params());
                s.process(l.data() + i, r.data() + i, 64);
            }
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count());
        }
        std::printf("bench %d Hz stereo, block 64: %.2f ns/sample, %.4f %% of real time\n", int(sr), best * 1e9 / double(in.size()), best / 4.0 * 100);
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--cpu-bench") == 0) {
        bench();
        return 0;
    }
    const double only = argc > 1 ? std::atof(argv[1]) : 0.0;
    std::vector<std::thread> rates;
    for (double sr : {44100.0, 48000.0, 96000.0})
        if (only == 0.0 || only == sr)
            rates.emplace_back([sr] {
                attacks(sr);
                sustained(sr);
                gated(sr);
                heldOut(sr);
                stereo(sr);
                clicks(sr);
                common(sr);
            });
    for (auto& t : rates) t.join();
    std::printf("%d passed, %d failed\n", gPass.load(), gFail.load());
    return gFail == 0 && gPass > 0 ? 0 : 1;
}
