// buzzrig_multivoicer_int_test - v3 card 20-multi-int: MultivoicerStage against the BuzzRig Multivoicer satellite, headless.
//
// Acceptance bounds, fixed before the first run:
//   * off: the buffer is untouched bit for bit, whatever notes and MIDI arrive;
//   * on from the first block: the satellite's output bit for bit at PRE and at POST, 44.1 / 48 / 96 kHz, blocks 1 / 64 / 512 / 4096 /
//     uneven, stereo and mono; with the audio D samples behind the DI and the MIDI: the satellite fed with the late audio;
//   * delay: an impulse comes out latencySamples() later, +-0;
//   * switching on / off and PRE <-> POST: a constant input stays constant within 1e-4 (no gap, no doubling); on a held sine the
//     largest step is <= 1.25 x the steady one;
//   * Transpose t: the voices sing the harmony of the note that sounds, exactly;
//   * note-off, sustain, all-notes-off, stop, project load and switching off silence the voices; reset() leaves no note;
//   * no operator new in capture() and process(); output finite.

#include "buzzrig/dsp/MultivoicerStage.h"
#include "satellite/MultivoicerSatelliteProcessor.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <mutex>
#include <new>
#include <string>

namespace {
thread_local bool g_armed = false;
std::atomic<long> g_allocs{0};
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
using buzzrig::MultivoicerStage;
using buzzrig::satellite::MultivoicerSatelliteProcessor;
namespace mvc = buzzrig::multivoice;
using Position = mvc::Position;
using Buf = std::vector<float>;

std::mutex g_print;
int g_pass = 0, g_fail = 0;
void check(bool ok, const std::string& name, const std::string& detail = {}) {
    const std::lock_guard<std::mutex> lock(g_print);
    std::printf("%s  %s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : ("  [" + detail + "]").c_str());
    ok ? ++g_pass : ++g_fail;
}

constexpr double kPi = 3.14159265358979323846;
double hz(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

Buf sine(double f, double sr, int n, float amp = 0.3f) {
    Buf x(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) x[static_cast<std::size_t>(i)] = amp * static_cast<float>(std::sin(2.0 * kPi * f * i / sr));
    return x;
}
// Plucked notes of 0.35 s with harmonics.
Buf line(double sr, int n, std::initializer_list<int> notes = {52, 55, 59, 64}) {
    Buf x(static_cast<std::size_t>(n));
    const int len = static_cast<int>(0.35 * sr);
    for (int i = 0; i < n; ++i) {
        const double t = (i % len) / sr, w = 2.0 * kPi * hz(std::data(notes)[static_cast<std::size_t>(i / len) % notes.size()]) * t;
        x[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::min(1.0, t * 400.0) * std::exp(-3.0 * t)
                                                            * (std::sin(w) + 0.5 * std::sin(2.0 * w) + 0.25 * std::sin(3.0 * w)));
    }
    return x;
}
Buf late(const Buf& x, int d) {
    Buf y(x.size(), 0.0f);
    std::copy(x.begin(), x.end() - d, y.begin() + d);
    return y;
}
double maxStep(const Buf& v, int from, int to) {
    double worst = 0.0;
    for (int i = std::max(1, from); i < to; ++i)
        worst = std::max(worst, std::abs(static_cast<double>(v[static_cast<std::size_t>(i)]) - v[static_cast<std::size_t>(i - 1)]));
    return worst;
}

mvc::Params on(Position place = Position::Post) {
    mvc::Params p;
    p.position = place;
    return p;
}
struct Midi { int at, status, d1, d2; };

struct Host {
    MultivoicerStage stage;
    mvc::Params params = on();
    int transpose = 0, delay = 0;
    bool playing = false, mono = false;
    int channels = 2;
    std::vector<Midi> midi;
    Buf di, out[2]; // di and out[] of equal length; out[] holds the audio at the place of processing
    int pos = 0;
    std::function<void(Host&)> middle; // between the two places

    Host(double sr, int block, const mvc::Params& p) : params(p) { stage.prepare(sr, block); }
    void feed(const Buf& clean, const Buf& audio) { di = clean; out[0] = out[1] = audio; pos = 0; }
    void block(int n) {
        juce::MidiBuffer events;
        for (const auto& m : midi)
            if (m.at >= pos && m.at < pos + n) events.addEvent(juce::MidiMessage(m.status, m.d1, m.d2), m.at - pos);
        float* io[2] = {out[0].data() + pos, out[channels > 1 ? 1 : 0].data() + pos};
        g_armed = true;
        stage.capture(di.data() + pos, di.data() + pos, n, events, params, transpose, playing);
        stage.process(Position::Pre, io, channels, n, delay, mono);
        g_armed = false;
        if (middle) middle(*this);
        g_armed = true;
        stage.process(Position::Post, io, channels, n, delay, mono);
        g_armed = false;
        pos += n;
    }
    void run(int until, int size) { // size 0: uneven
        static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
        for (int k = 0; pos < until; ++k) block(std::min(size > 0 ? size : kUneven[k % 7], until - pos));
    }
};

// 20-voice-edit: a state without voiceLaw, as older versions wrote it: VOICES counts the voices.
void useOldVoiceLaw(MultivoicerSatelliteProcessor& s) {
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary(juce::XmlElement("MULTIVOICER_SATELLITE"), state);
    s.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
}

void satellite(const mvc::Params& p, double sr, const Buf& x, const std::vector<Midi>& midi, bool mono, Buf (&y)[2]) {
    MultivoicerSatelliteProcessor s;
    useOldVoiceLaw(s);
    if (mono) {
        auto layout = s.getBusesLayout();
        layout.getChannelSet(true, 0) = layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
        s.setBusesLayout(layout);
    }
    const std::pair<const char*, float> values[] = {
        {"key", p.key}, {"scale", int(p.scale)}, {"voices", p.voices}, {"detune", p.detuneCents}, {"mix", p.mixPct},
        {"mode", int(p.mode)}, {"humanize", int(p.humanize)}, {"bypass", 0.0f}};
    for (const auto& [id, v] : values) {
        auto* prm = s.getValueTreeState().getParameter(id);
        prm->setValueNotifyingHost(prm->convertTo0to1(v));
    }
    s.setRateAndBufferSizeDetails(sr, 512);
    s.prepareToPlay(sr, 512);
    const int chans = mono ? 1 : 2;
    for (auto& c : y) c.clear();
    for (int pos = 0; pos < static_cast<int>(x.size()); pos += 512) {
        const int n = std::min(512, static_cast<int>(x.size()) - pos);
        juce::AudioBuffer<float> b(chans, n);
        juce::MidiBuffer events;
        for (int c = 0; c < chans; ++c) b.copyFrom(c, 0, x.data() + pos, n);
        for (const auto& m : midi)
            if (m.at >= pos && m.at < pos + n) events.addEvent(juce::MidiMessage(m.status, m.d1, m.d2), m.at - pos);
        s.processBlock(b, events);
        for (int c = 0; c < chans; ++c) y[c].insert(y[c].end(), b.getReadPointer(c), b.getReadPointer(c) + n);
    }
}

void parameters() {
    buzzrig::card::ParamList list;
    std::string error;
    const bool ok = MultivoicerStage::append(list, "mv_", 7, error);
    const char* ids[] = {"mv_key", "mv_scale", "mv_voices", "mv_detune", "mv_mix", "mv_mode", "mv_humanize", "mv_bypass", "mv_position"};
    const float defaults[] = {8, 1, 3, 15, 45, 0, 1, 1, 1};
    std::string wrong;
    for (std::size_t i = 0; i < std::min<std::size_t>(9, list.size()); ++i) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(list[i].get());
        if (p == nullptr || p->paramID != ids[i] || p->getVersionHint() != 7 || !p->getName(99).startsWith("MULTIVOICER ")
            || std::abs(p->convertFrom0to1(p->getDefaultValue()) - defaults[i]) > 1.0e-4f)
            wrong += std::string(ids[i]) + " ";
    }
    check(ok && error.empty() && list.size() == 9 && wrong.empty(), "P1 nine parameters, prefix, names, defaults, bypassed", error + wrong);
    const float raw[] = {3, 2, 4, 21.5f, 63, 2, 2, 0, 0};
    const auto p = MultivoicerStage::snapshot([&](const char* id) {
        for (int i = 0; i < 9; ++i) if (std::string(id) == ids[i]) return raw[i];
        return -1.0f;
    });
    check(p.key == 3 && p.scale == mvc::Scale::Dorian && p.voices == 4 && p.detuneCents == 21.5f && p.mixPct == 63.0f
              && p.mode == mvc::Mode::Midi && p.humanize == mvc::Humanize::High && !p.bypass && p.position == Position::Pre,
          "P2 snapshot() reads each of them");
}

void parity(double sr) {
    const int n = static_cast<int>(1.0 * sr), d = static_cast<int>(0.0243 * sr);
    const auto di = line(sr, n);
    const std::string rate = std::to_string(static_cast<int>(sr));
    std::string wrong, touched;
    int cases = 0;
    double heard = 0.0;
    for (const bool midiMode : {false, true}) {
        mvc::Params p = on();
        p.voices = 4;
        std::vector<Midi> midi, midiLate;
        if (midiMode) {
            p.mode = mvc::Mode::Midi;
            p.humanize = mvc::Humanize::High;
            p.detuneCents = 40;
            midi = {{1000, 0x90, 64, 90}, {1777, 0x90, 67, 90}, {n / 3 + 5, 0xb0, 64, 127}, {n / 3 + 9, 0x80, 64, 0},
                    {n / 2, 0x90, 71, 90}, {n / 2 + 900, 0xb0, 64, 0}, {n * 3 / 4, 0xb0, 123, 0}};
        }
        for (auto m : midi) { m.at += d; midiLate.push_back(m); }
        for (const bool mono : {false, true})
            for (const int delay : {0, d}) {
                Buf want[2];
                satellite(p, sr, late(di, delay), delay > 0 ? midiLate : midi, mono, want);
                for (int i = 0; i < n; ++i) heard = std::max(heard, std::abs(double(want[0][size_t(i)]) - di[size_t(i)]));
                for (const int block : {1, 64, 512, 4096, 0})
                    for (const auto place : {Position::Pre, Position::Post}) {
                        if (block == 1 && (mono || place == Position::Pre)) continue; // slow; the others cover it
                        Host h(sr, 4096, p);
                        h.params.position = place;
                        h.midi = midi;
                        h.delay = delay;
                        h.channels = mono ? 1 : 2;
                        h.feed(di, late(di, delay));
                        h.run(n, block);
                        ++cases;
                        if (h.out[0] != want[0] || (!mono && h.out[1] != want[1]))
                            wrong += std::to_string(block) + (mono ? "m" : "s") + (midiMode ? "M" : "D") + std::to_string(int(place)) + " ";
                    }
            }
        for (const int block : {1, 64, 512, 4096}) {
            Host h(sr, 4096, p);
            h.params.bypass = true;
            h.midi = midi;
            h.feed(di, di);
            h.run(n, block);
            if (h.out[0] != di || h.out[1] != di) touched += std::to_string(block) + " ";
        }
    }
    check(wrong.empty() && heard > 0.05, "A1 " + rate + ": " + std::to_string(cases) + " cases equal to the satellite bit for bit", wrong);
    check(touched.empty(), "A2 " + rate + ": off leaves the buffer alone", touched);

    { // PRE of a mono rig: the voices are summed, both channels equal, as the satellite on a mono bus
        mvc::Params p = on(Position::Pre);
        p.voices = 2;
        p.detuneCents = 50;
        Buf want[2];
        satellite(p, sr, di, {}, true, want);
        Host h(sr, 512, p);
        h.mono = true;
        h.feed(di, di);
        h.run(n, 512);
        check(h.out[0] == want[0] && h.out[1] == want[0], "A3 " + rate + ": PRE in mono mode loses no voice");
    }
    { // delay
        std::string bad;
        for (const auto place : {Position::Pre, Position::Post}) {
            mvc::Params p = on(place);
            p.mixPct = 0;
            Host h(sr, 512, p);
            Buf x(8192, 0.0f);
            x[1000] = 0.5f;
            h.feed(Buf(8192, 0.0f), x);
            h.run(8192, 512);
            const auto at = std::max_element(h.out[0].begin(), h.out[0].end()) - h.out[0].begin() - 1000;
            if (at != h.stage.latencySamples() || h.stage.delayAt(place) != at || h.stage.delayAt(place == Position::Pre ? Position::Post : Position::Pre) != 0)
                bad += std::to_string(at) + " ";
            if (place == Position::Post) check(bad.empty(), "A4 " + rate + ": delay = reported, " + std::to_string(at) + " samples", bad);
        }
    }
}

void switching(double sr) {
    const std::string rate = std::to_string(static_cast<int>(sr));
    const int n = static_cast<int>(1.2 * sr), a = n / 3, b = 2 * n / 3;
    struct Move { const char* name; bool onA, onB; Position A, B; };
    const Move moves[] = {{"off-on", false, true, Position::Post, Position::Post}, {"on-off", true, false, Position::Post, Position::Post},
                          {"PRE-POST", true, true, Position::Pre, Position::Post}, {"POST-PRE", true, true, Position::Post, Position::Pre}};
    std::string constant, clicks;
    double worstDc = 0.0, worstClick = 0.0;
    for (const auto& m : moves)
        for (const int block : {1, 64, 512, 4096}) {
            const auto play = [&](const Buf& x, float mix) {
                auto h = std::make_unique<Host>(sr, 4096, on(m.A));
                h->params.mixPct = mix;
                h->params.bypass = !m.onA;
                h->feed(x, x);
                h->run(a, block);
                h->params.bypass = !m.onB;
                h->params.position = m.B;
                h->run(b, block);
                h->params.bypass = !m.onA;
                h->params.position = m.A;
                h->run(n, block);
                return h;
            };
            const auto dc = play(Buf(static_cast<std::size_t>(n), 0.2f), 45.0f); // no note in it: the dry share of 55 % while on
            const float lo = 0.2f * 0.55f;
            for (int i = 4096; i < n; ++i) {
                const float v = dc->out[0][static_cast<std::size_t>(i)];
                const double err = std::max({0.0, double(lo) - v, double(v) - 0.2});
                worstDc = std::max(worstDc, err);
                if (err > 1.0e-4) { constant += std::string(m.name) + "/" + std::to_string(block) + "@" + std::to_string(i) + " "; break; }
            }
            const auto dry = play(Buf(static_cast<std::size_t>(n), 0.2f), 0.0f);
            for (int i = 4096; i < n; ++i)
                if (std::abs(dry->out[0][static_cast<std::size_t>(i)] - 0.2f) > 1.0e-4f) { constant += std::string(m.name) + "/dry "; break; }
            const auto s = play(sine(hz(64), sr, n, 0.2f), 45.0f);
            for (const auto& out : s->out) {
                const int edge = static_cast<int>(0.15 * sr);
                const double steady = std::max(maxStep(out, a - edge, a), maxStep(out, b - edge, b));
                const double ratio = maxStep(out, a - edge, n) / steady;
                worstClick = std::max(worstClick, ratio);
                if (ratio > 1.25) clicks += std::string(m.name) + "/" + std::to_string(block) + " " + std::to_string(ratio) + " ";
            }
        }
    check(constant.empty(), "S1 " + rate + ": a constant input shows no gap and no doubling", "worst " + std::to_string(worstDc) + " " + constant);
    check(clicks.empty(), "S2 " + rate + ": no click on a held note", "worst " + std::to_string(worstClick) + " " + clicks);

    // nothing old after a pause, also when it was switched off while a note was sounding
    Host h(sr, 512, on());
    Buf x = sine(hz(52), sr, n);
    std::fill(x.begin() + a + 2000, x.end(), 0.0f);
    h.feed(x, x);
    h.run(a, 512);
    h.params.bypass = true;
    h.run(b, 512);
    h.params.bypass = false;
    h.run(n, 512);
    float left = 0.0f;
    for (int i = b; i < n; ++i) left = std::max(left, std::abs(h.out[0][static_cast<std::size_t>(i)]));
    check(left == 0.0f, "S3 " + rate + ": switched on again on silence: silence", std::to_string(left));
}

void transpose() {
    const double sr = 48000.0;
    const int n = 14400;
    std::string wrong;
    int cases = 0;
    for (const int t : {-12, -5, -1, 3, 7})
        for (const int key : {0, 8})
            for (const int played : {52, 57, 61}) {
                mvc::Params p = on();
                p.key = key;
                p.voices = 4;
                Host h(sr, 512, p);
                h.transpose = t;
                h.feed(sine(hz(played), sr, n), sine(hz(played + t), sr, n));
                h.run(n, 512);
                const auto notes = h.stage.notes();
                ++cases;
                bool ok = notes.played == played + t;
                for (int k = 0; k < 4; ++k)
                    ok = ok && notes.voice[size_t(k)] == mvc::harmonyNote(played + t, key, p.scale, p.mode, k);
                if (!ok) wrong += std::to_string(t) + "/" + std::to_string(key) + "/" + std::to_string(played) + " ";
            }
    check(wrong.empty(), "T1 Diatonic under Transpose: " + std::to_string(cases) + " cases, harmony of the sounding note", wrong);

    mvc::Params p = on();
    p.mode = mvc::Mode::Midi;
    p.mixPct = 100;
    p.detuneCents = 0;
    p.humanize = mvc::Humanize::Off;
    p.voices = 1;
    Host h(sr, 512, p);
    h.transpose = -5;
    h.midi = {{100, 0x90, 60, 90}};
    h.feed(sine(hz(57), sr, 48000), sine(hz(52), sr, 48000));
    h.run(48000, 512);
    double re[3] = {}, im[3] = {};
    for (int i = 24000; i < 48000; ++i)
        for (int k = 0; k < 3; ++k) {
            const double w = 2.0 * kPi * hz(59 + k) * i / sr;
            re[k] += h.out[0][size_t(i)] * std::cos(w);
            im[k] += h.out[0][size_t(i)] * std::sin(w);
        }
    const auto mag = [&](int k) { return std::hypot(re[k], im[k]) / 12000.0; };
    check(h.stage.notes().voice[0] == 60 && mag(1) > 0.2 && mag(1) > 20.0 * std::max(mag(0), mag(2)),
          "T2 MIDI under Transpose -5: the note of the key sounds", std::to_string(mag(1)));
}

void release() {
    const double sr = 48000.0;
    const int n = 48000, half = 24000;
    const auto x = sine(hz(52), sr, n);
    const auto silentAfter = [&](const std::string& name, mvc::Mode mode, std::vector<Midi> midi, const std::function<void(Host&)>& act, bool silent = true) {
        mvc::Params p = on();
        p.mode = mode;
        p.mixPct = 100; // the voices alone
        Host h(sr, 512, p);
        h.playing = true;
        h.delay = 1000;
        h.midi = std::move(midi);
        h.feed(x, x);
        h.run(half, 512);
        const bool before = h.stage.notes().voice[0] >= 0;
        if (act) act(h);
        h.run(n, 512);
        float left = 0.0f;
        for (int i = half + 1000 + 512 + 4800; i < n; ++i) left = std::max(left, std::abs(h.out[0][size_t(i)]));
        const bool quiet = left < 1.0e-6f && h.stage.notes().voice[0] < 0;
        check(before && quiet == silent, name, std::to_string(left));
    };
    using M = mvc::Mode;
    const Midi key{100, 0x90, 64, 90};
    silentAfter("R1 note-off", M::Midi, {key, {half, 0x80, 64, 0}}, {});
    silentAfter("R2 note-off under the sustain pedal holds", M::Midi, {key, {half - 50, 0xb0, 64, 127}, {half, 0x80, 64, 0}}, {}, false);
    silentAfter("R3 pedal up releases", M::Midi, {key, {half - 50, 0xb0, 64, 127}, {half - 40, 0x80, 64, 0}, {half, 0xb0, 64, 0}}, {});
    silentAfter("R4 all notes off", M::Midi, {key, {half, 0xb0, 123, 0}}, {});
    silentAfter("R5 CC1 and CC11 change nothing", M::Midi, {key, {half, 0xb0, 1, 0}, {half, 0xb0, 11, 0}}, {}, false);
    silentAfter("R6 stop, MIDI", M::Midi, {key}, [](Host& h) { h.playing = false; });
    silentAfter("R7 stop, Diatonic", M::Diatonic, {}, [](Host& h) { h.playing = false; });
    silentAfter("R8 project load", M::Diatonic, {}, [](Host& h) { h.stage.requestRelease(); });
    silentAfter("R9 Transpose change with held keys", M::Midi, {key}, [](Host& h) { h.transpose = 2; });

    // reset() in the middle of a note, then only noise below the tracker: no voice of the old note
    Host h(sr, 512, on());
    h.feed(x, x);
    h.run(half, 512);
    const bool sang = h.stage.notes().voice[0] >= 0;
    h.stage.reset();
    const bool cleared = h.stage.notes().played < 0;
    std::fill(h.di.begin() + half, h.di.end(), 0.0f);
    h.params.mixPct = 100;
    h.run(n, 512);
    float left = 0.0f;
    for (int i = half; i < n; ++i) left = std::max(left, std::abs(h.out[0][size_t(i)]));
    check(sang && cleared && left == 0.0f, "R10 reset() forgets the note", std::to_string(left));

    // keys pressed while off are known when it comes on
    mvc::Params p = on();
    p.mode = mvc::Mode::Midi;
    p.bypass = true;
    Host k(sr, 512, p);
    k.midi = {key};
    k.feed(x, x);
    k.run(half, 512);
    k.params.bypass = false;
    k.run(n, 512);
    check(k.stage.notes().voice[0] == 64, "R11 a key held while off sounds after switching on");
}

void realTime() {
    const int n = 48000 * 6;
    Host h(48000.0, 512, on());
    const auto x = line(48000.0, n);
    h.feed(x, x);
    juce::Random random(5);
    for (int i = 0; i < 3000; ++i) h.midi.push_back({random.nextInt(n), random.nextBool() ? 0x90 : 0x80, random.nextInt(128), 90});
    std::sort(h.midi.begin(), h.midi.end(), [](const Midi& a, const Midi& b) { return a.at < b.at; });
    g_allocs = 0;
    for (int k = 0; h.pos < n; ++k) {
        h.params.key = random.nextInt(12);
        h.params.mode = static_cast<mvc::Mode>(random.nextInt(3));
        h.params.voices = 1 + random.nextInt(4);
        if (k % 9 == 0) h.params.position = static_cast<Position>(random.nextInt(2));
        if (k % 13 == 0) h.params.bypass = random.nextInt(4) == 0;
        if (k % 31 == 0) h.transpose = random.nextInt(25) - 12;
        if (k % 37 == 0) h.mono = !h.mono;
        h.delay = random.nextInt(3000);
        if (k % 101 == 100) h.stage.reset();
        h.block(std::min(n - h.pos, k == 60 ? 60000 : k % 5 ? 64 : 900)); // one block far longer than prepared
    }
    bool finite = true;
    for (const auto& c : h.out) for (float v : c) finite = finite && std::isfinite(v) && std::abs(v) < 4.0f;
    check(g_allocs.load() == 0, "X1 no operator new, 3000 MIDI events, wild automation", std::to_string(g_allocs.load()));
    check(finite, "X2 output finite");

    // more events in one block than the queue holds: nothing hangs
    mvc::Params p = on();
    p.mode = mvc::Mode::Midi;
    p.mixPct = 100;
    Host f(48000.0, 512, p);
    f.delay = 2000;
    for (int i = 0; i < 700; ++i) f.midi.push_back({100 + i / 4, 0x90, 30 + i % 60, 90});
    for (int i = 0; i < 60; ++i) f.midi.push_back({24000, 0x80, 30 + i, 0});
    const auto s = sine(hz(52), 48000.0, 48000);
    f.feed(s, s);
    f.run(48000, 512);
    check(f.stage.notes().voice[0] < 0, "X3 a flood of MIDI leaves no hanging note");
}
} // namespace

int main() {
    const juce::ScopedJuceInitialiser_GUI juce; // the satellite is an AudioProcessor
    parameters();
    std::vector<std::future<void>> jobs;
    for (const double sr : {44100.0, 48000.0, 96000.0}) jobs.push_back(std::async(std::launch::async, [sr] { parity(sr); }));
    for (auto& j : jobs) j.get();
    jobs.clear();
    for (const double sr : {44100.0, 48000.0, 96000.0}) jobs.push_back(std::async(std::launch::async, [sr] { switching(sr); }));
    jobs.push_back(std::async(std::launch::async, [] { transpose(); release(); }));
    for (auto& j : jobs) j.get();
    realTime(); // alone: the allocation counter is global
    std::printf("%d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
