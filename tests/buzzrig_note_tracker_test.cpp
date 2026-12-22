// Stage 18 note tracker: synthetic M8 metrics and regression checks. No JUCE.
#include "buzzrig/dsp/NoteTracker.h"
#include "note_tracker_synth.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>

static thread_local long long gAllocations = 0;  // per thread: only the calling (audio path) thread is compared
void* operator new(std::size_t n) { ++gAllocations; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using buzzrig::NoteTracker;
using namespace notesynth;
using Type = NoteTracker::EventType;

static int gFailures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++gFailures; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

struct Ev { long long at; NoteTracker::Event e; };

static std::vector<Ev> run(NoteTracker& tracker, const std::vector<float>& x, int block) {
    std::vector<Ev> events;
    events.reserve(x.size() / 64 + 64);
    std::mt19937 rng(7);
    for (size_t pos = 0; pos < x.size();) {
        int n = block > 0 ? block : 1 + static_cast<int>(rng() % 1500);
        n = static_cast<int>(std::min<size_t>(static_cast<size_t>(n), x.size() - pos));
        int last = 0;
        const long long before = gAllocations;
        tracker.process(x.data() + pos, n, [&](const NoteTracker::Event& e) {
            CHECK(e.sampleOffset >= last && e.sampleOffset < n, "offset %d outside block %d", e.sampleOffset, n);
            last = e.sampleOffset;
            events.push_back({ static_cast<long long>(pos) + e.sampleOffset, e });
        });
        CHECK(gAllocations == before, "allocation on the audio path");
        pos += static_cast<size_t>(n);
    }
    return events;
}

static void checkPairs(const std::vector<Ev>& events, bool mustEndOff, const char* what) {
    int active = -1;
    for (const auto& v : events) {
        if (v.e.type == Type::NoteOn) { CHECK(active < 0, "%s: NoteOn while active", what); active = v.e.midiNote; }
        else if (v.e.type == Type::NoteOff) { CHECK(active == v.e.midiNote, "%s: unmatched NoteOff", what); active = -1; }
        else CHECK(active == v.e.midiNote, "%s: Pitch without voice", what);
    }
    if (mustEndOff) CHECK(active < 0, "%s: hanging note %d", what, active);
}

struct Score {
    long long frames = 0, good = 0, voiced = 0, octave = 0, wrongOn = 0, ons = 0;
    std::vector<double> latencyMs;
    int missed = 0;
    void add(const Score& o) {
        frames += o.frames; good += o.good; voiced += o.voiced; octave += o.octave; wrongOn += o.wrongOn;
        ons += o.ons; missed += o.missed;
        latencyMs.insert(latencyMs.end(), o.latencyMs.begin(), o.latencyMs.end());
    }
    double pct() const { return frames ? 100.0 * good / frames : 0.0; }
    double p(double q) const {
        if (latencyMs.empty()) return -1;
        auto v = latencyMs; std::sort(v.begin(), v.end());
        return v[static_cast<size_t>(std::ceil(q * v.size())) - 1];
    }
    void print(const char* label) const {
        std::printf("%-26s frames %6.2f%% (n=%lld) onset p50/p95/max %5.1f/%5.1f/%5.1f ms missed %d octave %lld wrongOn %lld/%lld\n",
                    label, pct(), frames, p(0.5), p(0.95), p(1.0), missed, octave, wrongOn, ons);
    }
};

// Stable frames (every 5 ms): 60 ms after a note start until 10 ms before its end, outside slides.
static Score score(const std::vector<Note>& notes, const std::vector<Ev>& events, double sr, double seconds) {
    Score s;
    for (const auto& n : notes) {
        bool found = false;
        for (const auto& v : events) {
            const double t = v.at / sr;
            if (v.e.type == Type::NoteOn && t >= n.start && t < n.end
                && std::abs(v.e.midiNote - midiAt(n, t)) < 0.71) {
                s.latencyMs.push_back((t - n.start) * 1000.0);
                found = true;
                break;
            }
        }
        if (!found) ++s.missed;
    }
    for (const auto& v : events) {
        if (v.e.type != Type::NoteOn) continue;
        ++s.ons;
        const double t = v.at / sr;
        // The analysis lags by about a period, so allow the pitch of the last 30 ms.
        bool ok = false;
        for (const auto& n : notes)
            for (double back = 0.0; back <= 0.031; back += 0.005)
                if (t - back >= n.start && t - back < n.end && std::abs(v.e.midiNote - midiAt(n, t - back)) < 0.71)
                    ok = true;
        if (!ok) ++s.wrongOn;
    }
    size_t next = 0;
    bool active = false;
    double freq = 0;
    for (double t = 0; t < seconds; t += 0.005) {
        while (next < events.size() && events[next].at / sr <= t) {
            const auto& e = events[next++].e;
            if (e.type == Type::NoteOff) active = false;
            else { active = true; freq = e.frequencyHz; }
        }
        for (const auto& n : notes) {
            if (t < n.start + 0.06 || t > n.end - 0.01) continue;
            const double u = (t - n.start) / (n.end - n.start);
            if (n.slideTo > 0 && u > 0.3 && u < 0.75) continue;
            ++s.frames;
            if (!active) continue;
            ++s.voiced;
            const double cents = 1200.0 * std::log2(freq / hz(midiAt(n, t - 0.012)));
            if (std::abs(cents) <= 35.0) ++s.good;
            if (std::abs(std::abs(cents) - 1200.0) < 70 || std::abs(std::abs(cents) - 1902.0) < 70
                || std::abs(std::abs(cents) - 2400.0) < 70) ++s.octave;
        }
    }
    return s;
}

static Score evaluate(const std::vector<Note>& notes, const Timbre& timbre, double sr, double seconds,
                      double peak = 0.3, double noise = 0.0003, uint32_t seed = 1) {
    auto tracker = std::make_unique<NoteTracker>();
    tracker->prepare(sr);
    const auto x = render(notes, timbre, sr, seconds, peak, noise, seed);
    const auto events = run(*tracker, x, 512);
    checkPairs(events, true, timbre.name);
    return score(notes, events, sr, seconds);
}

int main() {
    // 1. Single picked notes, several timbres, sample rates and levels.
    for (int midi : { 32, 33, 35, 40, 45, 52, 64, 76, 86 }) {
        Score all;
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (const auto& timbre : kTimbres)
                for (double peak : { 0.6, 0.06 }) {
                    std::vector<Note> notes;
                    for (int i = 0; i < 4; ++i) {
                        const double start = 0.2 + i * 0.7 + i * 0.0013;
                        notes.push_back({ start, start + 0.5, double(midi), 0, 0, true });
                    }
                    all.add(evaluate(notes, timbre, sr, 3.2, peak));
                }
        const std::string label = "note midi " + std::to_string(midi) + (midi == 32 ? " (G#1)" : "");
        all.print(label.c_str());
        CHECK(all.octave == 0 && all.wrongOn == 0, "%s: octave/wrong notes", label.c_str());
        CHECK(all.pct() >= 95.0, "%s: stable frames", label.c_str());
        CHECK(all.missed == 0 && all.p(0.95) <= 60.0, "%s: onset", label.c_str());
    }

    // 2. A1/B1 riffs: scale, palm-mute repeats, legato, slides, vibrato, pauses.
    struct Scenario { const char* name; std::vector<Note> notes; double seconds; };
    std::vector<Scenario> scenarios;
    {
        std::vector<Note> v;
        const int scale[] = { 33, 35, 36, 38, 40, 41, 43, 45 };
        for (int i = 0; i < 8; ++i) v.push_back({ 0.1 + i * 0.25, 0.1 + i * 0.25 + 0.24, double(scale[i]) });
        scenarios.push_back({ "scale A1..A2", v, 2.4 });
        v.clear();
        for (int i = 0; i < 16; ++i) v.push_back({ 0.1 + i * 0.1875, 0.1 + i * 0.1875 + 0.12, i < 8 ? 33.0 : 35.0 });
        scenarios.push_back({ "palm-mute eighths", v, 3.4 });
        v = { { 0.1, 0.5, 33 }, { 0.5, 0.9, 35, 0, 0, false }, { 0.9, 1.3, 36, 0, 0, false },
              { 1.3, 1.7, 35, 0, 0, false }, { 1.7, 2.2, 47, 0, 0, false } };
        scenarios.push_back({ "legato + octave hammer", v, 2.5 });
        v = { { 0.1, 1.3, 33, 38 }, { 1.6, 2.8, 47, 35 } };
        scenarios.push_back({ "slides", v, 3.1 });
        v = { { 0.1, 1.5, 33, 0, 40 }, { 1.8, 3.2, 35, 0, 50 }, { 3.5, 4.9, 57, 0, 50 } };
        scenarios.push_back({ "vibrato", v, 5.2 });
    }
    Score riffs;
    for (const auto& sc : scenarios) {
        Score s;
        for (const auto& timbre : kTimbres)
            s.add(evaluate(sc.notes, timbre, 48000.0, sc.seconds));
        s.print(sc.name);
        CHECK(s.pct() >= 95.0, "%s: stable frames %.2f", sc.name, s.pct());
        CHECK(s.octave == 0 && s.wrongOn == 0, "%s: octave/wrong notes", sc.name);
        riffs.add(s);
    }
    riffs.print("all riffs");

    // 3. Noise robustness on A1/B1.
    for (double noise : { 0.003, 0.01, 0.03 }) {
        Score s;
        for (const auto& timbre : kTimbres)
            for (uint32_t seed = 1; seed <= 4; ++seed)
                s.add(evaluate({ { 0.2, 1.0, 33 }, { 1.2, 2.0, 35 } }, timbre, 48000.0, 2.3, 0.3, noise, seed));
        const std::string label = "A1/B1 noise " + std::to_string(noise).substr(0, 5);
        s.print(label.c_str());
        CHECK(s.octave == 0 && s.wrongOn == 0, "%s: a random note", label.c_str());
    }

    auto tracker = std::make_unique<NoteTracker>();
    tracker->prepare(48000.0);

    // 4. Silence, loud white noise, mains hum below range, NaN: no notes.
    {
        std::vector<float> x(48000 * 3, 0.0f);
        std::mt19937 rng(3);
        std::uniform_real_distribution<float> white(-0.3f, 0.3f);
        for (size_t i = 48000; i < 96000; ++i) x[i] = white(rng);
        x[100000] = std::nanf("");
        for (size_t i = 110000; i < x.size(); ++i) x[i] = 0.0015f * std::sin(2.0f * 3.14159265f * 50.0f * i / 48000.0f);
        const auto events = run(*tracker, x, 512);
        int ons = 0;
        for (const auto& v : events) ons += v.e.type == Type::NoteOn;
        std::printf("silence/noise/hum: NoteOn %d\n", ons);
        CHECK(ons == 0, "notes from noise");
    }

    // 5. A chord may give nothing or some note, but never a hanging one.
    {
        std::vector<float> a = render({ { 0.1, 1.0, 40 } }, kTimbres[0], 48000.0, 1.5, 0.2);
        const auto b = render({ { 0.1, 1.0, 44 } }, kTimbres[0], 48000.0, 1.5, 0.2, 0.0, 2);
        const auto c = render({ { 0.1, 1.0, 47 } }, kTimbres[0], 48000.0, 1.5, 0.2, 0.0, 3);
        for (size_t i = 0; i < a.size(); ++i) a[i] += b[i] + c[i];
        tracker->reset();
        const auto events = run(*tracker, a, 512);
        checkPairs(events, true, "chord");
    }

    // 5b. Power chords (root + fifth, with and without the octave) report the root, not root - 12.
    for (int root : { 44, 45, 52 })
        for (bool octave : { false, true }) {
            std::vector<float> a = render({ { 0.1, 1.0, double(root) } }, kTimbres[0], 48000.0, 1.3, 0.2);
            const auto b = render({ { 0.1, 1.0, root + 7.02 } }, kTimbres[0], 48000.0, 1.3, 0.2, 0.0, 2);
            const auto c = render({ { 0.1, 1.0, root + 12.0 } }, kTimbres[0], 48000.0, 1.3, octave ? 0.15 : 0.0, 0.0, 3);
            for (size_t i = 0; i < a.size(); ++i) a[i] += b[i] + c[i];
            tracker->reset();
            const auto events = run(*tracker, a, 512);
            int notes = 0;
            for (const auto& v : events)
                if (v.e.type == Type::NoteOn) {
                    ++notes;
                    CHECK(v.e.midiNote == root, "power chord %d%s gave %d", root, octave ? "+8ve" : "", v.e.midiNote);
                }
            CHECK(notes > 0, "power chord %d: no note", root);
        }

    // 5c. One long note is one voice; re-picks of the same ringing note re-trigger it.
    for (const auto& timbre : kTimbres)
        for (int midi : { 33, 40, 57 }) {
            int ons = 0;
            tracker->reset();
            for (const auto& v : run(*tracker, render({ { 0.1, 3.1, double(midi), 0, 30 } }, timbre, 48000.0, 3.4, 0.3, 0.003), 512))
                ons += v.e.type == Type::NoteOn;
            CHECK(ons == 1, "sustain %s midi %d: %d NoteOn", timbre.name, midi, ons);

            std::vector<Note> picks; // 8 picks, no gap between them
            for (int i = 0; i < 8; ++i) picks.push_back({ 0.1 + i * 0.1875, 0.1 + (i + 1) * 0.1875, double(midi) });
            auto x = render(picks, timbre, 48000.0, 1.8);
            tracker->reset();
            ons = 0;
            for (const auto& v : run(*tracker, x, 512))
                ons += v.e.type == Type::NoteOn;
            CHECK(ons == 8, "re-picks %s midi %d: %d NoteOn of 8", timbre.name, midi, ons);
        }

    // 6. Block-size invariance, including random lengths and one huge block.
    {
        const auto x = render(scenarios[2].notes, kTimbres[1], 48000.0, scenarios[2].seconds);
        tracker->reset();
        const auto ref = run(*tracker, x, 512);
        CHECK(!ref.empty(), "no events");
        for (int block : { 1, 64, 1024, 0, 1 << 20 }) {
            tracker->reset();
            const auto got = run(*tracker, x, block);
            bool same = got.size() == ref.size();
            for (size_t i = 0; same && i < got.size(); ++i)
                same = got[i].at == ref[i].at && got[i].e.type == ref[i].e.type
                    && got[i].e.midiNote == ref[i].e.midiNote && got[i].e.frequencyHz == ref[i].e.frequencyHz;
            CHECK(same, "block %d differs", block);
        }
    }

    // 7. Event fields: NoteOn onsetAge matches the attack; release after the string stops.
    {
        tracker->reset();
        const auto x = render({ { 0.5, 1.0, 33 } }, kTimbres[0], 48000.0, 1.5);
        const auto events = run(*tracker, x, 512);
        CHECK(!events.empty() && events.front().e.type == Type::NoteOn, "no NoteOn");
        if (!events.empty()) {
            const auto& on = events.front();
            const double attack = (on.at - on.e.onsetAge) / 48000.0;
            std::printf("attack time %.4f s (truth 0.5000), NoteOn +%.1f ms, confidence %.3f\n",
                        attack, on.e.onsetAge / 48.0, on.e.confidence);
            CHECK(std::abs(attack - 0.5) < 0.005, "attack time");
            const double off = events.back().at / 48000.0;
            std::printf("NoteOff %.1f ms after the note stops\n", (off - 1.0) * 1000.0);
            CHECK(events.back().e.type == Type::NoteOff && off - 1.0 < 0.08, "late release");
        }
    }

    std::printf(gFailures ? "\n%d FAILURES\n" : "\nALL PASS\n", gFailures);
    return gFailures ? 1 : 0;
}
