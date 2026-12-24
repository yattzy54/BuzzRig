// buzzrig_voice_edit_test - v3 card 20-voice-edit: own interval, level, panorama and switch of each Multivoicer voice.
// Core, stage and satellite, headless. The old law (a state without voiceLaw) is covered by buzzrig_multivoicer_test and
// buzzrig_multivoicer_int_test, and bit for bit against the build before the card by iterations/20-voice-edit.md.
//
// Bounds, fixed before the first run:
//   * harmony of every degree in all keys and scales: exactly the note counted on a scale written as steps; rendered +-5 cents;
//   * a new instance = the old law bit for bit (three voices, minor); an old state converted by EDIT VOICES: -80 dB in the core,
//     and 0.01 dB in the satellite, whose level has steps of 0.01 dB;
//   * a voice does not depend on the level, panorama and switch of another: 1e-6;
//   * any change under a held note: the largest step <= 1.25 x the larger steady one before / after;
//   * block sizes 1 / 64 / 512 / 4096 / uneven: bit for bit, also at unison; no operator new; output finite.
#include "satellite/MultivoicerSatelliteProcessor.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <string>

namespace {
thread_local bool g_armed = false;
long g_allocs = 0;
}
void* operator new(std::size_t n) {
    if (g_armed) ++g_allocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
using namespace buzzrig::multivoice;
using buzzrig::MultivoicerStage;
using buzzrig::satellite::MultivoicerSatelliteEditor;
using Satellite = buzzrig::satellite::MultivoicerSatelliteProcessor;
namespace card = buzzrig::card;
using Buf = std::vector<float>;

int g_pass = 0, g_fail = 0;
void check(bool ok, const std::string& name, const std::string& detail = {}) {
    std::printf("%s  %s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : ("  [" + detail + "]").c_str());
    ok ? ++g_pass : ++g_fail;
}
std::string num(double v) { char t[32]; std::snprintf(t, sizeof t, "%.3g", v); return t; }

constexpr double kPi = 3.14159265358979323846;
double hz(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }
Buf sine(double midi, double sr, int n, float amp = 0.3f) {
    Buf x(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) x[std::size_t(i)] = amp * float(std::sin(2.0 * kPi * hz(midi) * i / sr));
    return x;
}
Buf line(double sr, int n) { // plucked notes, one of them (61) outside the scale of the default key
    static constexpr int notes[] = {52, 57, 61, 64};
    Buf x(static_cast<std::size_t>(n));
    const int len = int(0.3 * sr);
    for (int i = 0; i < n; ++i) {
        const double t = (i % len) / sr, w = 2.0 * kPi * hz(notes[(i / len) % 4]) * t;
        x[std::size_t(i)] = float(0.25 * std::min(1.0, t * 400.0) * std::exp(-3.0 * t) * (std::sin(w) + 0.5 * std::sin(2.0 * w)));
    }
    return x;
}
double amplitude(const Buf& y, int from, int n, double f, double sr) {
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i) {
        const double v = (0.5 - 0.5 * std::cos(2.0 * kPi * i / n)) * y[std::size_t(from + i)], a = 2.0 * kPi * f * i / sr;
        re += v * std::cos(a);
        im += v * std::sin(a);
    }
    return 4.0 * std::hypot(re, im) / n;
}
double centsOff(const Buf& y, int from, int n, double f, double sr) {
    double best = 0, top = -1;
    for (double c = -40; c <= 40; c += 1) {
        const double a = amplitude(y, from, n, f * std::pow(2.0, c / 1200.0), sr);
        if (a > top) { top = a; best = c; }
    }
    return best;
}
double maxStep(const Buf& v, int from, int to) {
    double worst = 0;
    for (int i = std::max(1, from); i < to; ++i) worst = std::max(worst, std::abs(double(v[std::size_t(i)]) - v[std::size_t(i - 1)]));
    return worst;
}
double maxDiff(const Buf& a, const Buf& b) {
    double worst = a.size() == b.size() ? 0.0 : 1.0e9;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) worst = std::max(worst, std::abs(double(a[i]) - b[i]));
    return worst;
}
double peakOf(const Buf& a) { return maxDiff(a, Buf(a.size(), 0.0f)); }

struct Stereo { Buf l, r; };
struct Key { int at, status, d1, d2; };
using Change = std::function<void(Params&, int pos)>;
Stereo play(Params p, const Buf& x, double sr, int block = 512, int channels = 2, const std::vector<Key>& keys = {}, const Change& change = {},
            Multivoicer* reuse = nullptr) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    std::unique_ptr<Multivoicer> own;
    if (reuse == nullptr) own = std::make_unique<Multivoicer>();
    auto& mv = reuse != nullptr ? *reuse : *own;
    mv.setParams(p);
    mv.prepare(sr);
    Stereo y{x, x};
    const int n = int(x.size());
    for (int pos = 0, k = 0; pos < n; ++k) {
        int len = std::min(block > 0 ? block : kUneven[k % 7], n - pos);
        if (change) change(p, pos);
        mv.setParams(p);
        for (int end = pos + len; pos < end;) { // sample accurate keys
            int next = end;
            for (const auto& e : keys) {
                if (e.at == pos) mv.handleMidi(e.status, e.d1, e.d2);
                else if (e.at > pos) next = std::min(next, e.at);
            }
            float* io[2] = {y.l.data() + pos, y.r.data() + pos};
            mv.process(io, channels, next - pos);
            pos = next;
        }
    }
    return y;
}
Params own(Mode mode = Mode::Diatonic) {
    Params p;
    p.ownVoices = true;
    p.mode = mode;
    return p;
}
Params single(int degree, int semitones, Mode mode) { // voice 1 alone, only voices
    auto p = own(mode);
    for (auto& v : p.voice) v = {false, 0, 0, 0.0f, 0.0f};
    p.voice[0] = {true, degree, semitones, 0.0f, 0.0f};
    p.mixPct = 100;
    p.detuneCents = 0;
    p.humanize = Humanize::Off;
    return p;
}

std::vector<int> scaleNotes(int key, int scale) { // the scale as tone / semitone steps, not as in the core
    static const char* steps[5] = {"2212221", "2122122", "2122212", "1222122", "2212212"};
    std::vector<int> notes;
    for (int n = key, i = 0; n < 150; n += steps[scale][i++ % 7] - '0') notes.push_back(n);
    return notes;
}

void harmony() {
    int wrong = 0, total = 0;
    for (int key = 0; key < 12; ++key)
        for (int scale = 0; scale < 5; ++scale) {
            const auto notes = scaleNotes(key, scale);
            for (int played = 28; played <= 100; ++played) {
                std::size_t near = 0;
                for (std::size_t i = 0; i < notes.size(); ++i)
                    if (std::abs(notes[i] - played) < std::abs(notes[near] - played)) near = i;
                for (int d = -7; d <= 7; ++d) {
                    const int want = d == 0 ? played : d == 7 ? played + 12 : d == -7 ? played - 12 : notes[near + std::size_t(d + 7) - 7];
                    wrong += diatonicNote(played, key, static_cast<Scale>(scale), d) != want;
                    ++total;
                }
            }
        }
    check(wrong == 0, "H1 every degree, key, scale, played note: " + std::to_string(total), std::to_string(wrong) + " wrong");

    const double sr = 48000.0;
    std::string bad;
    double worst = 0;
    int count = 0;
    const auto one = [&](Mode mode, int degree, int semitones, int scale, int key, int played) {
        auto p = single(degree, semitones, mode);
        p.key = key;
        p.scale = static_cast<Scale>(scale);
        const auto core = std::make_unique<Multivoicer>();
        auto& mv = *core;
        const auto y = play(p, sine(played, sr, 28800), sr, 512, 1, {}, {}, &mv);
        const int want = mode == Mode::Chordal ? played + semitones : diatonicNote(played, key, p.scale, degree);
        const double off = std::abs(centsOff(y.l, 9600, 19200, hz(want), sr));
        worst = std::max(worst, off);
        ++count;
        // One voice at 0 dB: 1 / sqrt(3) of the guitar, and the meter shows it without that factor.
        const double level = amplitude(y.l, 9600, 19200, hz(want), sr) * std::sqrt(3.0) / 0.3;
        if (off > 5 || mv.voiceNote(0) != want || mv.voiceNote(1) != -1 || std::abs(level - 1.0) > 0.2 || std::abs(mv.voiceLevel(0) / 0.3 - 1.0) > 0.25
            || mv.voiceLevel(1) != 0.0f)
            bad += (mode == Mode::Chordal ? "c" + std::to_string(semitones) : "d" + std::to_string(degree)) + ":" + num(off) + "/" + num(level) + "/"
                   + num(mv.voiceLevel(0)) + " ";
    };
    for (int scale = 0; scale < 5; ++scale)
        for (int d = -7; d <= 7; ++d) one(Mode::Diatonic, d, 0, scale, (scale * 5 + d + 12) % 12, 55 + (d + 7) % 7);
    for (int st = -12; st <= 12; ++st) one(Mode::Chordal, 0, st, 1, 8, 57);
    check(bad.empty(), "H2 rendered: " + std::to_string(count) + " voices, note, pitch, level, meter", "worst " + num(worst) + " cents " + bad);
}

void oldLaw() {
    std::string wrong, unequal;
    double worst = 0;
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const Mode mode : {Mode::Diatonic, Mode::Chordal, Mode::Midi}) {
            const auto x = line(sr, int(0.9 * sr));
            const std::vector<Key> keys = {{100, 0x90, 55, 90}, {177, 0x90, 67, 90}, {int(sr / 5), 0x90, 71, 90}, {int(sr / 2), 0x80, 67, 0}};
            for (const int channels : {1, 2}) {
                Params p;
                p.mode = mode;
                const auto a = play(p, x, sr, 512, channels, keys);
                const auto b = play(own(mode), x, sr, 512, channels, keys);
                if (a.l != b.l || a.r != b.r || maxDiff(a.l, x) < 0.05) unequal += num(sr) + "/" + std::to_string(int(mode)) + "/" + std::to_string(channels) + " ";
                for (int voices = 1; voices <= 4; ++voices)
                    for (const float detune : {0.0f, 15.0f, 50.0f}) {
                        p.voices = voices;
                        p.detuneCents = detune;
                        p.scale = static_cast<Scale>(voices); // the fixed third of Chordal depends on it
                        auto q = p;
                        q.ownVoices = true;
                        q.voice = toOwnVoices(p);
                        const auto c = play(p, x, sr, 512, channels, keys), d = play(q, x, sr, 512, channels, keys);
                        const double e = std::max(maxDiff(c.l, d.l), maxDiff(c.r, d.r)) / peakOf(c.l);
                        worst = std::max(worst, e);
                        if (e > 1.0e-4) wrong += num(sr) + "/m" + std::to_string(int(mode)) + "/v" + std::to_string(voices) + "/d" + num(detune) + ":" + num(e) + " ";
                    }
            }
        }
    check(unequal.empty(), "O1 default own voices = default of the old law, bit for bit", unequal);
    check(wrong.empty(), "O2 toOwnVoices(): 1-4 voices, detune 0 / 15 / 50, three modes, mono and stereo", "worst " + num(worst) + " " + wrong);
}

void independence() {
    const double sr = 48000.0;
    const auto x = line(sr, 43200);
    auto p = single(2, 3, Mode::Diatonic);
    p.voice[1] = {true, 4, 7, 0.0f, 0.5f};
    p.voice[0].pan = -0.5f;
    const auto with = [&](bool a, bool b, float levelB, float panB) {
        auto q = p;
        q.voice[0].on = a;
        q.voice[1].on = b;
        q.voice[1].levelDb = levelB;
        q.voice[1].pan = panB;
        return play(q, x, sr);
    };
    const auto alone = with(true, false, 0, 0);
    double worst = 0;
    for (const float level : {kMinLevelDb, -12.0f, 0.0f, 6.0f})
        for (const float pan : {-1.0f, 0.0f, 1.0f}) {
            const auto both = with(true, true, level, pan), other = with(false, true, level, pan);
            for (std::size_t i = 0; i < x.size(); ++i) {
                worst = std::max(worst, std::abs(double(both.l[i]) - other.l[i] - alone.l[i]));
                worst = std::max(worst, std::abs(double(both.r[i]) - other.r[i] - alone.r[i]));
            }
        }
    check(worst <= 1.0e-6 && peakOf(alone.l) > 0.05, "L1 a voice is the same whatever another one does", num(worst));

    const auto note = sine(57, sr, 48000);
    const int want = diatonicNote(57, p.key, p.scale, 2);
    const auto level = [&](const Buf& y) { return amplitude(y, 24000, 24000, hz(want), sr); };
    const auto at = [&](float db, float pan, int channels) {
        auto q = single(2, 3, Mode::Diatonic);
        q.voice[0].levelDb = db;
        q.voice[0].pan = pan;
        return play(q, note, sr, 512, channels);
    };
    const auto centre = at(0, 0, 2), left = at(0, -1, 2), right = at(0, 1, 2), up = at(6, 0, 2), off = at(kMinLevelDb, 0, 2);
    const double c = level(centre.l);
    check(std::abs(20 * std::log10(level(up.l) / c) - 6.0) < 0.01 && peakOf(off.l) == 0.0, "L2 +6 dB, and the lowest level is silence", num(peakOf(off.l)));
    check(peakOf(left.r) < 1.0e-6 && peakOf(right.l) < 1.0e-6 && std::abs(level(left.l) / c - std::sqrt(2.0)) < 0.001
              && std::abs(level(right.r) / c - std::sqrt(2.0)) < 0.001,
          "L3 panorama to both ends, equal power", num(level(left.l) / c));
    check(at(0, -1, 1).l == at(0, 0, 1).l && at(0, 1, 1).l == at(0, 0, 1).l && std::abs(level(at(0, 1, 1).l) / c - 1.0) < 1.0e-6,
          "L4 one channel: the panorama takes nothing away");
}

void clicks() {
    struct Case { const char* name; std::function<void(Params&)> from, to; };
    const auto deg = [](int d) { return [d](Params& p) { p.voice[0].degree = d; }; };
    const auto semi = [](int d) { return [d](Params& p) { p.mode = Mode::Chordal; p.voice[0].semitones = d; }; };
    const auto lev = [](float d) { return [d](Params& p) { p.voice[0].levelDb = d; }; };
    const auto pan = [](float d) { return [d](Params& p) { p.voice[0].pan = d; }; };
    const auto sw = [](bool d) { return [d](Params& p) { p.voice[0].on = d; }; };
    const auto two = [](bool d) { return [d](Params& p) { p.voice[1] = {d, 4, 7, 0.0f, 0.0f}; p.detuneCents = 50; }; };
    const auto unison = [](float cents) { return [cents](Params& p) { p.voice[0].degree = 0; p.voice[1] = {true, 0, 0, kMinLevelDb, 0.0f}; p.detuneCents = cents; }; };
    const auto midi = [](Mode m) { return [m](Params& p) { p.mode = m; }; };
    const Case cases[] = {{"3rd-5th", deg(2), deg(4)}, {"3rd-octave down", deg(2), deg(-7)}, {"3rd-unison", deg(2), deg(0)}, {"unison-octave", deg(0), deg(7)},
                          {"+4-(-5) st", semi(4), semi(-5)}, {"0-12 st", semi(0), semi(12)}, {"level -inf..+6", lev(kMinLevelDb), lev(6)}, {"level 0..-12", lev(0), lev(-12)},
                          {"pan L-R", pan(-1), pan(1)}, {"on-off", sw(true), sw(false)}, {"second voice", two(false), two(true)},
                          {"unison detune", unison(0), unison(15)}, {"Diatonic-Chordal", midi(Mode::Diatonic), midi(Mode::Chordal)}};
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        std::string bad;
        double worst = 0, oldWorst = 0;
        const int n = int(1.5 * sr), a = n / 3, b = 2 * n / 3;
        for (const int played : {52, 64})
            for (const int block : {64, 512, 1024}) {
                const auto ratio = [&](Params p, const std::function<void(Params&)>& from, const std::function<void(Params&)>& to) {
                    from(p);
                    const auto y = play(p, sine(played, sr, n), sr, block, 2, {}, [&](Params& q, int pos) { (pos >= a && pos < b ? to : from)(q); });
                    double r = 0;
                    for (const auto* c : {&y.l, &y.r}) {
                        const int edge = int(0.15 * sr);
                        const double steady = std::max({maxStep(*c, a - edge, a), maxStep(*c, b - edge, b), 1.0e-5});
                        r = std::max(r, maxStep(*c, a - edge, n) / steady);
                    }
                    return r;
                };
                for (const auto& c : cases) {
                    const double r = ratio(single(2, 3, Mode::Diatonic), c.from, c.to);
                    worst = std::max(worst, r);
                    if (r > 1.25) bad += std::string(c.name) + "/" + std::to_string(played) + "/" + std::to_string(block) + ":" + num(r) + " ";
                }
                Params old;
                old.mixPct = 100;
                old.humanize = Humanize::Off;
                old.detuneCents = 0;
                oldWorst = std::max(oldWorst, ratio(old, [](Params& p) { p.voices = 1; }, [](Params& p) { p.voices = 4; }));
            }
        check(bad.empty(), "C1 " + num(sr) + ": no click on a held note", "worst " + num(worst) + "; VOICES 1-4 of the old law " + num(oldWorst) + " " + bad);
    }
}

void blocks() {
    std::string bad;
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const Mode mode : {Mode::Diatonic, Mode::Chordal, Mode::Midi}) {
            auto p = own(mode);
            p.voice[0] = {true, 0, 0, -3.0f, -1.0f}; // unison
            p.voice[1].on = false;
            p.voice[2] = {true, -2, -3, 6.0f, 1.0f};
            p.voice[3] = {true, 5, 9, -20.0f, 0.2f};
            p.detuneCents = mode == Mode::Midi ? 0.0f : 15.0f;
            const auto x = line(sr, int(0.7 * sr));
            // 57 and 52 are played at some time: unison comes and goes
            const std::vector<Key> keys = {{100, 0x90, 57, 90}, {177, 0x90, 52, 90}, {int(sr / 3), 0x90, 71, 90}, {int(sr / 2), 0x80, 57, 0}};
            const auto ref = play(p, x, sr, 64, 2, keys);
            for (const int block : {1, 512, 4096, 0}) {
                const auto y = play(p, x, sr, block, 2, keys);
                if (y.l != ref.l || y.r != ref.r) bad += num(sr) + "/m" + std::to_string(int(mode)) + "/" + std::to_string(block) + " ";
            }
        }
    check(bad.empty(), "B1 block sizes 1 / 64 / 512 / 4096 / uneven", bad);
}

void midi() {
    const double sr = 48000.0;
    auto p = own(Mode::Midi);
    p.voice[0].on = false;
    p.voice[3].on = true;
    p.voice[2].on = false;
    auto mv = std::make_unique<Multivoicer>();
    mv->setParams(p);
    mv->prepare(sr);
    for (const int note : {60, 64, 67}) mv->handleMidi(0x90, note, 90);
    const auto run = [&] {
        auto x = sine(57, sr, 14400);
        auto r = x;
        float* io[2] = {x.data(), r.data()};
        mv->process(io, 2, 14400);
        return std::array<int, 4>{mv->voiceNote(0), mv->voiceNote(1), mv->voiceNote(2), mv->voiceNote(3)};
    };
    const auto keysAre = [&](std::initializer_list<int> notes) {
        std::array<std::uint64_t, 2> want{};
        for (const int note : notes) want[std::size_t(note / 64)] |= std::uint64_t{1} << (note % 64);
        return mv->heldKeys() == want;
    };
    const bool shown = keysAre({60, 64, 67});
    mv->handleMidi(0xb0, 64, 127);
    mv->handleMidi(0x80, 64, 0);
    const bool pedal = keysAre({60, 64, 67});
    mv->handleMidi(0xb0, 64, 0);
    const bool up = keysAre({60, 67});
    mv->handleMidi(0x90, 64, 90);
    mv->handleMidi(0x90, 67, 90);
    check(shown && pedal && up && keysAre({60, 64, 67}), "M0 held keys, pedal, key up");
    const auto a = run();
    check(a[0] == -1 && a[2] == -1 && std::min(a[1], a[3]) == 64 && std::max(a[1], a[3]) == 67, "M1 MIDI: the two voices that are on sing the last two keys");
    p.voice[0].on = true;
    mv->setParams(p);
    const auto b = run();
    check(b[1] == a[1] && b[3] == a[3] && b[0] == 60 && b[2] == -1, "M2 a third voice takes the third key, the others keep theirs");
    for (auto& v : p.voice) v.on = false;
    mv->setParams(p);
    const auto c = run();
    check(*std::max_element(c.begin(), c.end()) == -1 && mv->voiceLevel(0) == 0.0f, "M3 all voices off");
    mv->releaseAll();
    check(keysAre({}), "M4 all notes off: no key held");
}

// ---- satellite and stage ----
juce::RangedAudioParameter* param(Satellite& s, const char* id) { return s.getValueTreeState().getParameter(id); }
void set(Satellite& s, const char* id, float v) { param(s, id)->setValueNotifyingHost(param(s, id)->convertTo0to1(v)); }
juce::MemoryBlock saved(Satellite& s) {
    juce::MemoryBlock m;
    s.getStateInformation(m);
    return m;
}
void load(Satellite& s, const juce::MemoryBlock& m) { s.setStateInformation(m.getData(), int(m.getSize())); }
juce::MemoryBlock blob(const juce::String& xml) {
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(*juce::parseXML(xml), m);
    return m;
}
Stereo render(Satellite& s, const Buf& x, bool mono = false, const std::function<void(int)>& before = {}) {
    if (mono) {
        auto layout = s.getBusesLayout();
        layout.getChannelSet(true, 0) = layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
        s.setBusesLayout(layout);
    }
    s.setRateAndBufferSizeDetails(48000.0, 512);
    s.prepareToPlay(48000.0, 512);
    Stereo y;
    for (int pos = 0; pos < int(x.size()); pos += 512) {
        const int n = std::min(512, int(x.size()) - pos);
        juce::AudioBuffer<float> b(mono ? 1 : 2, n);
        juce::MidiBuffer none;
        for (int c = 0; c < b.getNumChannels(); ++c) b.copyFrom(c, 0, x.data() + pos, n);
        if (before) before(pos);
        g_armed = true;
        s.processBlock(b, none);
        g_armed = false;
        y.l.insert(y.l.end(), b.getReadPointer(0), b.getReadPointer(0) + n);
        y.r.insert(y.r.end(), b.getReadPointer(mono ? 0 : 1), b.getReadPointer(mono ? 0 : 1) + n);
    }
    return y;
}
// A state as the version before the card wrote it: nine parameters, no law.
const char* kOldState = R"(<MULTIVOICER_SATELLITE><PARAM id="bypass" value="0.0"/><PARAM id="detune" value="50.0"/><PARAM id="humanize" value="1.0"/>
<PARAM id="key" value="9.0"/><PARAM id="mix" value="60.0"/><PARAM id="mode" value="0.0"/><PARAM id="position" value="1.0"/>
<PARAM id="scale" value="0.0"/><PARAM id="voices" value="2.0"/></MULTIVOICER_SATELLITE>)";
const char* kOldPreset = R"({"schemaVersion":1,"module":"multivoicer","params":{"key":"A","scale":"Major","voices":2,"detune":50,"mix":60},"assets":[]})";

// 20-voice-time. Bounds fixed before measuring: <=5 ct, exact rounded samples,
// peak step <=1.25 times steady, silence below 1e-6 after the documented releases.
void timing() {
    for (const int sr : {44100, 48000, 96000}) {
        const auto tone = sine(57, sr, sr);
        double cents = 0, worst = 0;
        bool exact = true, present = true;
        std::string bad;
        for (size_t k = 0; k < 4; ++k) {
            auto p = single(4, 7, Mode::Chordal);
            std::swap(p.voice[0], p.voice[k]);
            p.humanize = Humanize::High;
            p.detuneCents = 50;
            // Keep the global spread but isolate this voice for measurement.
            for (size_t j = 0; j < 4; ++j) {
                p.voice[j].on = true;
                if (j != k) p.voice[j].levelDb = kMinLevelDb;
            }
            constexpr int spread[] = {-50, 50, -25, 25};
            for (const int offset : {-50, 50}) {
                p.voice[k].detuneCents = float(offset);
                p.voice[k].delayMs = 0;
                const auto ref = play(p, tone, sr, 0, 1).l;
                const double target = hz(64 + (offset + spread[k]) / 100.0);
                present &= amplitude(ref, sr / 2, sr / 2, target, sr) > 0.1;
                cents = std::max(cents, std::abs(centsOff(ref, sr / 2, sr / 2, target, sr)));
                const double ms = offset > 0 ? 50.0 : 13.7;
                p.voice[k].delayMs = float(ms);
                const auto late = play(p, tone, sr, 0, 1).l;
                const int d = int(std::lround(sr * ms / 1000.0));
                for (int i = 0; i < sr; ++i)
                    exact &= late[size_t(i)] == (i < d ? 0.0f : ref[size_t(i - d)]);
            }

            // Jumps both ways followed by a sweep across the range, also across unison.
            for (int kind : {0, 1, 2}) {
                auto q = single(2, kind == 2 ? 0 : 3, Mode::Chordal);
                std::swap(q.voice[0], q.voice[k]);
                const auto y = play(q, sine(57, sr, sr * 2), sr, 64, 1, {}, [&](Params& a, int pos) {
                    const double t = double(pos) / sr;
                    const float u = t < 0.5 ? 0.0f : t < 1 ? 1.0f : std::clamp(float((t - 1.25) * 2), 0.0f, 1.0f);
                    if (kind == 0) a.voice[k].delayMs = 50 * u;
                    else a.voice[k].detuneCents = std::round(100 * u - 50);
                }).l;
                const double steady = std::max(maxStep(y, sr / 4, sr / 2), maxStep(y, 3 * sr / 4, sr));
                const double ratio = maxStep(y, sr / 2, sr * 2) / steady;
                if (!(ratio <= 1.25)) bad += std::to_string(k) + "/" + std::to_string(kind) + "=" + num(ratio) + " ";
                worst = std::max(worst, ratio);
            }
        }
        check(present && cents <= 5 && exact, "Time1 " + num(sr) + " Hz, summed detune and exact delay", num(cents) + " ct");
        check(bad.empty(), "Time2 " + num(sr) + " Hz, steps and sweeps", num(worst) + " " + bad);

        auto p = single(2, 3, Mode::Midi);
        p.voice[0].delayMs = 50;
        p.voice[0].detuneCents = 25;
        const int at = sr / 2, off = at + sr / 100, d = sr / 20;
        const std::vector<Key> keys{{at, 0x90, 64, 90}, {off, 0x80, 64, 0}};
        const auto y = play(p, tone, sr, 0, 1, keys).l;
        check(peakOf(Buf(y.begin(), y.begin() + at + d)) == 0 && peakOf(y) > 0.05
                  && peakOf(Buf(y.begin() + off + sr * 81 / 1000, y.end())) < 1e-6,
              "Time3 delayed 10 ms MIDI note survives release");
        const auto sustained = play(p, tone, sr, 512, 1, {{0, 0x90, 64, 90}}).l;
        const double f = hz(64.25);
        check(amplitude(sustained, at, at, f, sr) > 0.1 && std::abs(centsOff(sustained, at, at, f, sr)) <= 5,
              "Time4 MIDI detune");
        p.mode = Mode::Diatonic;
        const int latency = sr == 96000 ? 1023 : 511;
        for (bool bypass : {false, true}) {
            p.bypass = bypass;
            p.mixPct = bypass ? 100.0f : 0.0f;
            auto core = std::make_unique<Multivoicer>();
            const auto dry = play(p, tone, sr, 0, 1, {}, {}, core.get()).l;
            check(core->getLatencySamples() == latency && std::equal(dry.begin() + latency, dry.end(), tone.begin()),
                  "Time5 dry and bypass keep PDC", std::to_string(latency));
        }
    }
}

void delayedTail() {
    const auto x = sine(57, 48000, 48000);
    struct Head : juce::AudioPlayHead {
        bool running = true;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setIsPlaying(running);
            return info;
        }
    };
    for (int event = 0; event < 6; ++event) {
        Head head;
        Satellite s;
        s.setPlayHead(&head);
        set(s, "mode", 2);
        set(s, "mix", 100);
        set(s, "v1_delay", 50);
        set(s, "v2_on", 0);
        set(s, "v3_on", 0);
        const auto state = saved(s);
        s.prepareToPlay(48000, 512);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), 0);
        auto y = x;
        juce::AudioBuffer<float> b(2, 512);
        constexpr int cut = 512 * 40, resume = cut + 512 * 8;
        for (int pos = 0; pos + 512 <= 48000; pos += 512) {
            if (pos == cut) {
                if (event == 0) set(s, "v1_on", 0);
                if (event == 1) load(s, state);
                if (event == 2) s.reset();
                if (event == 3) set(s, "bypass", 1);
                if (event == 5) head.running = false;
                if (event == 4) midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
            }
            if (pos == resume) {
                set(s, "bypass", 0);
                set(s, "v1_on", 1);
            }
            for (int c = 0; c < 2; ++c) b.copyFrom(c, 0, x.data() + pos, 512);
            g_armed = true;
            s.processBlock(b, midi);
            g_armed = false;
            midi.clear();
            std::copy_n(b.getReadPointer(0), 512, y.begin() + pos);
        }
        const bool quiet = event == 3 ? std::equal(y.begin() + cut + 2400, y.begin() + resume, x.begin() + cut + 2400 - 511)
                                      : peakOf(Buf(y.begin() + cut + 2400, y.begin() + resume)) < 1e-6;
        check(quiet && peakOf(Buf(y.begin(), y.begin() + cut)) > 0.05 && g_allocs == 0
                  && peakOf(Buf(y.begin() + resume + 512, y.begin() + resume + 2300)) < 1e-6,
              "Time6 mute and no stale delayed voice on resume", std::to_string(event));
    }
}

void satellite() {
    const auto x = line(48000.0, 43200);
    Satellite fresh;
    const auto voices = card::multivoicerVoicesDesc();
    std::string wrong;
    const auto& list = fresh.getParameters();
    for (int i = 0; i < list.size(); ++i) {
        const auto* p = dynamic_cast<juce::RangedAudioParameter*>(list[i]);
        const auto want = i < 9 ? card::multivoicerModuleDesc().params[std::size_t(i)] : voices.params[std::size_t(i - 9)];
        if (p->paramID != juce::String(want.id) || p->getVersionHint() != (i < 9 ? 1 : 2) || std::abs(p->convertFrom0to1(p->getDefaultValue()) - float(want.def)) > 1.0e-4f)
            wrong += want.id + " ";
    }
    check(list.size() == 37 && wrong.empty(), "S1 nine old parameters first with hint 1, twenty-eight new ones with hint 2", wrong);
    {
        const Params p = fresh.currentParams(), core = own();
        bool same = p.ownVoices;
        for (std::size_t k = 0; k < 4; ++k)
            same = same && p.voice[k].on == core.voice[k].on && p.voice[k].degree == core.voice[k].degree && p.voice[k].semitones == core.voice[k].semitones
                   && p.voice[k].levelDb == core.voice[k].levelDb && p.voice[k].pan == core.voice[k].pan;
        Satellite before;
        load(before, blob("<MULTIVOICER_SATELLITE/>"));
        const auto a = render(before, x), b = render(fresh, x);
        check(!before.hasOwnVoices() && a.l == b.l && a.r == b.r && maxDiff(a.l, x) > 0.05, "S2b a new instance sounds as one of the version before, bit for bit");
        check(same && p.voices == 3, "S2 a new instance: own voices with the defaults of the core");
    }

    // The old state: VOICES acts, the voices do not; a saved copy stays old.
    Satellite old, twoVoices;
    set(old, "v1_on", 0); // it lands on an instance that was edited
    set(old, "v3_level", -20);
    load(old, blob(kOldState));
    Params p;
    p.key = 9;
    p.scale = Scale::Major;
    p.voices = 2;
    p.detuneCents = 50;
    p.mixPct = 60;
    const auto want = play(p, x, 48000.0);
    const auto y = render(old, x);
    check(!old.hasOwnVoices() && y.l == want.l && y.r == want.r && maxDiff(y.l, x) > 0.05, "S3 an old state keeps the old law, bit for bit");
    check(param(old, "v1_on")->getValue() == 1.0f && std::abs(param(old, "v3_level")->convertFrom0to1(param(old, "v3_level")->getValue())) < 1.0e-4f,
          "S4 parameters the old state does not know go to their defaults");
    load(twoVoices, saved(old));
    check(!twoVoices.hasOwnVoices() && saved(twoVoices) == saved(old), "S5 saved and loaded again: still old, byte for byte");
    const auto automated = render(old, x, false, [&](int pos) { if (pos == 20480) { set(old, "v1_on", 0); set(old, "v2_level", 6); set(old, "v2_pan", -100); set(old, "v1_degree", 0); } });
    check(automated.l == want.l && automated.r == want.r, "S6 old law: the parameters of the voices do nothing");
    std::string error;
    Satellite preset;
    check(preset.importPresetJson(kOldPreset, error) && !preset.hasOwnVoices() && render(preset, x).l == want.l, "S7 an old preset file: the old law", error);

    // EDIT VOICES
    double worst = 0;
    for (const int mode : {0, 1})
        for (int count = 1; count <= 4; ++count)
            for (const float detune : {0.0f, 15.0f, 37.0f, 50.0f}) {
                Satellite a, b;
                load(a, blob(kOldState));
                set(a, "voices", float(count));
                set(a, "detune", detune);
                set(a, "mode", float(mode));
                load(b, saved(a));
                b.editVoices();
                const auto ya = render(a, x), yb = render(b, x);
                worst = std::max(worst, std::max(maxDiff(ya.l, yb.l), maxDiff(ya.r, yb.r)) / peakOf(ya.l));
                if (!b.hasOwnVoices()) worst = 9;
            }
    check(worst < 0.00115, "S8 EDIT VOICES keeps the sound of 1-4 voices", num(20 * std::log10(1 + worst)) + " dB");

    // The new law: state, preset, automation of VOICES.
    Satellite n;
    set(n, "v1_degree", 0); set(n, "v1_pan", -100); set(n, "v2_on", 0); set(n, "v3_semitones", -7); set(n, "v3_level", -7.35f);
    set(n, "v4_on", 1); set(n, "v4_level", -60); set(n, "v4_pan", 100);
    set(n, "v1_detune", -50); set(n, "v1_delay", 13.7f);
    set(n, "v3_detune", 37); set(n, "v3_delay", 50);
    Satellite m, j;
    load(m, saved(n));
    check(m.hasOwnVoices() && saved(m) == saved(n) && m.exportPresetJson() == n.exportPresetJson(), "S9 state: saved, loaded, saved, byte for byte");
    check(j.importPresetJson(n.exportPresetJson(), error) && j.exportPresetJson() == n.exportPresetJson() && j.hasOwnVoices(), "S10 preset file round trip", error);
    const auto yn = render(n, x), ym = render(m, x), yj = render(j, x);
    check(yn.l == ym.l && yn.r == ym.r && yn.l == yj.l && yn.r == yj.r, "S11 the same sound after both");
    const auto counted = render(m, x, false, [&](int pos) { if (pos == 20480) set(m, "voices", 1); });
    check(counted.l == yn.l && counted.r == yn.r, "S12 own voices: automation of VOICES does nothing");
    const auto before = n.exportPresetJson();
    for (const char* bad : {R"({"schemaVersion":1,"module":"multivoicer","params":{},"voiceLaw":"later"})", R"({"schemaVersion":1,"module":"multivoicer","params":{},"voiceLaw":1})",
                            R"({"schemaVersion":1,"module":"multivoicer","params":{"v1_level":7}})", R"({"schemaVersion":1,"module":"multivoicer","params":{"v1_degree":"0"}})"})
        check(!n.importPresetJson(bad, error) && n.exportPresetJson() == before && n.hasOwnVoices(), std::string("S13 rejected without changes: ") + bad);
    load(n, blob(kOldState));
    check(n.currentParams().voice[0].delayMs == 0 && n.currentParams().voice[2].detuneCents == 0,
          "S14a missing timing fields reset after loading an old project");
    check(!n.hasOwnVoices() && render(n, x).l == want.l, "S14 an old state over an edited instance");
    check(g_allocs == 0, "S15 no operator new in processBlock", std::to_string(g_allocs));

    // Texts, there and back.
    std::string texts;
    for (const auto& [id, value, text] : {std::tuple{"v1_level", -60.0f, "-inf"}, {"v1_level", 0.0f, "0.0"}, {"v1_level", -7.5f, "-7.5"}, {"v1_pan", -30.0f, "L30"}, {"v1_pan", 0.0f, "C"},
                                          {"v1_pan", 100.0f, "R100"}, {"v1_degree", 9.0f, "3rd up"}, {"v1_degree", 7.0f, "Unison"}, {"v1_semitones", -12.0f, "-12"}}) {
        auto* q = param(n, id);
        const float v = q->convertTo0to1(value);
        if (q->getText(v, 0) != text || std::abs(q->getValueForText(q->getText(v, 0)) - v) > 1.0e-4f || std::abs(q->convertFrom0to1(v) - value) > 1.0e-4f)
            texts += std::string(id) + "=" + q->getText(v, 0).toStdString() + " ";
    }
    check(texts.empty(), "S16 host texts", texts);

    // Everything moves at once.
    Satellite wild;
    juce::Random random(7);
    const auto noisy = render(wild, line(48000.0, 48000 * 6), false, [&](int) {
        auto* q = wild.getParameters()[random.nextInt(wild.getParameters().size())];
        q->setValueNotifyingHost(random.nextInt(4) == 0 ? float(random.nextInt(2)) : random.nextFloat());
    });
    bool finite = true;
    for (const auto* c : {&noisy.l, &noisy.r}) for (const float v : *c) finite = finite && std::isfinite(v) && std::abs(v) < 8.0f;
    check(finite && g_allocs == 0, "S17 wild automation: finite, no operator new", num(peakOf(noisy.l)));

    std::unique_ptr<juce::AudioProcessorEditor> window(old.createEditor());
    auto* ed = dynamic_cast<MultivoicerSatelliteEditor*>(window.get());
    const bool oldShown = !ed->voiceControlsShown() && ed->activeVoices() == 2;
    old.editVoices();
    ed->refresh();
    check(oldShown && ed->voiceControlsShown() && ed->laneText(0) == "3rd up" && ed->voiceText(0, 0) == "3rd up" && ed->voiceText(0, 2) == "LEVEL 1.8 dB"
              && ed->voiceText(1, 3) == "PAN R100" && ed->voiceText(0, 4).startsWith("DETUNE ")
              && ed->voiceText(3, 5).startsWith("DELAY "),
          "S18 editor: VOICES of an old state, then the controls of each voice", (ed->laneText(0) + "|" + ed->voiceText(0, 0) + "|" + ed->voiceText(0, 2) + "|" + ed->voiceText(1, 3)).toStdString());
}

void stage() {
    card::ParamList list;
    std::string error;
    const bool ok = MultivoicerStage::append(list, "mv_", 13, error) && list.size() == 9 && MultivoicerStage::appendVoices(list, "mv_", 18, error);
    bool good = ok && list.size() == 37;
    for (std::size_t i = 9; good && i < list.size(); ++i)
        good = list[i]->paramID == "mv_" + juce::String(card::multivoicerVoicesDesc().params[i - 9].id) && list[i]->getVersionHint() == 18
               && list[i]->getName(99).startsWith("MULTIVOICER Voice ");
    check(good, "T1 appendVoices(): a separate call behind the nine", error);
    Params read;
    const auto raw = [&](const char* id) {
        for (auto& p : list) if (p->paramID == id) return p->convertFrom0to1(p->getDefaultValue());
        return -999.0f;
    };
    MultivoicerStage::readVoices(read, raw);
    bool same = !read.ownVoices;
    for (std::size_t k = 0; k < 4; ++k) {
        const auto& a = read.voice[k];
        const auto b = Params{}.voice[k];
        same = same && a.on == b.on && a.degree == b.degree && a.semitones == b.semitones && a.levelDb == b.levelDb && a.pan == b.pan;
        for (int f = 0; f < card::kVoiceFields; ++f)
            same = same && std::abs(MultivoicerStage::rawOf(a, f) - raw(("mv_v" + std::to_string(k + 1) + std::array{"_on", "_degree", "_semitones", "_level", "_pan", "_detune", "_delay"}[std::size_t(f)]).c_str())) < 1.0e-4f;
    }
    check(same, "T2 readVoices() and rawOf()");

    // PRE in mono: voices at both ends are summed, as the satellite on one channel. Transpose: harmony of the sounding note.
    auto p = own();
    p.position = Position::Pre;
    p.voice[0].pan = -1;
    p.voice[1].pan = 1;
    p.voice[3].on = true;
    const auto x = line(48000.0, 43200);
    const auto want = play(p, x, 48000.0, 512, 1);
    const auto through = [&](MultivoicerStage& s, const Buf& di, Buf l, bool mono, int transpose) {
        Buf r = l;
        juce::MidiBuffer none;
        s.prepare(48000.0, 512);
        g_armed = true;
        for (int pos = 0; pos < int(l.size()); pos += 512) {
            const int n = std::min(512, int(l.size()) - pos);
            float* io[2] = {l.data() + pos, r.data() + pos};
            s.capture(di.data() + pos, di.data() + pos, n, none, p, transpose, false);
            s.process(Position::Pre, io, 2, n, 0, mono);
            s.process(Position::Post, io, 2, n, 0, mono);
        }
        g_armed = false;
        return Stereo{l, r};
    };
    MultivoicerStage s;
    const auto y = through(s, x, x, true, 0);
    check(y.l == want.l && y.r == want.l, "T3 PRE in mono keeps the voices at L100 and R100");
    std::string wrong;
    for (const int t : {-12, -5, 3})
        for (const int played : {52, 57, 61}) {
            MultivoicerStage q;
            through(q, sine(played, 48000.0, 14400), sine(played + t, 48000.0, 14400), false, t);
            const auto notes = q.notes();
            for (int k = 0; k < 4; ++k)
                if (notes.voice[std::size_t(k)] != diatonicNote(played + t, p.key, p.scale, p.voice[std::size_t(k)].degree) || notes.level[std::size_t(k)] < 0.1f)
                    wrong += std::to_string(t) + "/" + std::to_string(played) + "/" + std::to_string(k) + " ";
        }
    {
        MultivoicerStage q;
        q.prepare(48000.0, 512);
        auto off = p;
        off.bypass = true;
        juce::MidiBuffer keys;
        keys.addEvent(juce::MidiMessage::noteOn(1, 60, 0.7f), 3);
        const Buf silence(512, 0.0f);
        q.capture(silence.data(), silence.data(), 512, keys, off, -5, false);
        check(q.isKeyHeld(60) && !q.isKeyHeld(65) && !q.isKeyHeld(55), "T5 the key as it was pressed, under Transpose and while off");
    }
    check(wrong.empty() && g_allocs == 0, "T4 Transpose: notes and levels of the voices", wrong);
}
} // namespace

int main() {
    const juce::ScopedJuceInitialiser_GUI juce;
    harmony();
    oldLaw();
    independence();
    clicks();
    blocks();
    midi();
    timing();
    delayedTail();
    satellite();
    stage();
    std::printf("%d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
