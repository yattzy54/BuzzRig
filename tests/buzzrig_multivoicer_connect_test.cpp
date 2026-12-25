// buzzrig_multivoicer_connect_test - v3 card 20-multi-int: the Multivoicer inside the real BuzzRigProcessor, headless.
//   buzzrig_multivoicer_connect_test [DI.wav]     the DI adds the parity on a recording
//   buzzrig_multivoicer_connect_test --cpu        only the load of the voices, on a quiet machine
//
// Acceptance bounds, fixed before the first run:
//   * POST: the output is that of the core fed with the rig without it, notes read from the DI delayed to that place, bit for bit;
//     in a rig that passes the DI through it is the satellite's output, bit for bit;
//   * PRE: the output is that of the rig fed with the harmonised DI, bit for bit;
//   * Mix 0 %: the whole rig, SUB, Studio Gate, Trance Gate, Tremolo and Glitch on, is later by the added latency and otherwise the same: 1e-3 of full scale;
//   * PDC: + 511 / 511 / 1023 only while on, equal at PRE and POST; an impulse comes out there, +-1;
//   * a held note: largest step at on / off / PRE / POST <= 1.25 x the steady one;
//   * CC1 and MIDI Learn work with it on; notes move nothing else;
//   * save, load, save identical; a file without it, a program, a user preset and the other side of the rig decide about it, each voice
//     with its own settings (20-voice-edit, 20-voice-time); no voice after a load;
//   * no operator new in processBlock.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/MultivoicerSatelliteProcessor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::satellite::MultivoicerSatelliteProcessor;
namespace mvc = buzzrig::multivoice;
namespace P = buzzrig::param;

namespace {
std::atomic<long long> g_allocs{0};
thread_local bool g_armed = false;
}
void* operator new(std::size_t n) {
    if (g_armed) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
float get(BuzzRigProcessor& p, const juce::String& id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(juce::AudioProcessorValueTreeState& s, const juce::String& id, float v) {
    auto* prm = s.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
void set(BuzzRigProcessor& p, const juce::String& id, float v) { set(p.getAPVTS(), id, v); }
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
float peak(const std::vector<float>& v, size_t from = 0) {
    float p = 0.0f;
    for (size_t i = from; i < v.size(); ++i) p = std::max(p, std::abs(v[i]));
    return p;
}

using buzzrig::HostTransport;
std::vector<float> g_di;
enum class Input { Notes, Noise, Held, Silence, Di, Tone, Impulse, Custom };
using Setup = std::function<void(BuzzRigProcessor&)>;
struct Head : juce::AudioPlayHead {
    HostTransport t; // at the first sample of the next block
    bool straight = false; // offline render: reports the loop, plays through it
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo i;
        i.setIsPlaying(t.playing);
        i.setIsLooping(t.looping);
        if (t.hasBpm) i.setBpm(t.bpm);
        if (t.hasPpq) i.setPpqPosition(t.ppq);
        if (t.loopEnd > t.loopStart) i.setLoopPoints(LoopPoints{t.loopStart, t.loopEnd});
        return i;
    }
    void advance(int n, double sr) {
        if (!t.playing) return;
        t.ppq += n * t.bpm / (60.0 * sr);
        if (t.looping && !straight && t.ppq >= t.loopEnd - 1.0e-9) t.ppq = t.loopStart + std::fmod(t.ppq - t.loopEnd, t.loopEnd - t.loopStart);
    }
};
HostTransport song(double bpm, double ppq = 0.0) {
    HostTransport t;
    t.playing = t.hasPpq = t.hasBpm = true;
    t.bpm = bpm;
    t.ppq = ppq;
    return t;
}
using Events = std::function<void(Head&, long long)>; // before the block that starts at this sample
struct Rig {
    Head head;
    Events events;
    std::vector<HostTransport> seen;
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out[2];
    std::vector<int> sizes;
    Input input = Input::Notes;
    juce::Random random{17};
    std::vector<float> custom[2]; // Input::Custom
    std::vector<std::pair<long long, juce::MidiMessage>> midiIn;

    Rig(const Setup& setup, double rate = 48000.0, int block = 512, bool mono = false, bool bare = true) : sr(rate) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        set(p, P::kDoublerOn, 0.0f);
        if (bare)
            for (auto* id : {P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn}) set(p, id, 0.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        if (setup) setup(p);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
        p.setPlayHead(&head);
    }
    ~Rig() { p.setPlayHead(nullptr); }
    float sample(long long i, int c) {
        if (input == Input::Silence) return 0.0f;
        if (input == Input::Impulse) return i == 4800 ? 0.4f : 0.0f;
        if (input == Input::Custom) return custom[c][static_cast<size_t>(i)];
        if (input == Input::Tone) return static_cast<float>(0.2 * std::sin(2.0 * juce::MathConstants<double>::pi * 164.81 * static_cast<double>(i) / sr));
        if (input == Input::Noise) return 0.2f * (random.nextFloat() * 2.0f - 1.0f);
        if (input == Input::Di) return g_di[static_cast<size_t>(i) % g_di.size()] * (c ? 0.7f : 1.0f);
        const double t0 = static_cast<double>(i) / sr;
        if (input == Input::Held) return static_cast<float>(0.2 * std::sin(2.0 * juce::MathConstants<double>::pi * 659.26 * t0));
        const double t = std::fmod(t0, 0.25), w = 2.0 * juce::MathConstants<double>::pi * (std::fmod(t0, 0.5) < 0.25 ? 110.0 : 82.41);
        return (c ? 0.7f : 1.0f) * static_cast<float>(0.2 * std::min(1.0, t * 500.0) * std::exp(-t * 9.0) * (std::sin(w * t) + 0.4 * std::sin(5.0 * w * t) + 0.3 * std::sin(21.0 * w * t)));
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < chans; ++c) buf.setSample(c, i, sample(pos + i, c));
        if (events) events(head, pos);
        for (const auto& [at, m] : midiIn) if (at >= pos && at < pos + n) midi.addEvent(m, static_cast<int>(at - pos));
        sizes.push_back(n);
        seen.push_back(head.t);
        if (p.isNonRealtime()) seen.back().looping = false;
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
        head.advance(n, sr);
    }
    void render(int total, int block) { // block 0: uneven lengths, some longer than prepared
        static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
        for (int done = 0, k = 0; done < total; ++k) {
            const int n = std::min(block > 0 ? block : kUneven[k % 7], total - done);
            run(n);
            done += n;
        }
    }
};

juce::String voiceId(int k, const char* field) { return "mv_v" + juce::String(k + 1) + "_" + field; }
const juce::StringArray& allIds() { // the nine and the 28
    static const juce::StringArray ids = [] {
        juce::StringArray a;
        for (const auto& p : buzzrig::card::multivoicerFullDesc().params)
            if (p.id != "voices") a.add("mv_" + juce::String(p.id));
        return a;
    }();
    return ids;
}
std::vector<float> valuesOf(BuzzRigProcessor& p) {
    std::vector<float> v;
    for (const auto& id : allIds()) v.push_back(get(p, id));
    return v;
}
bool same(const std::vector<float>& a, const std::vector<float>& b) { // the text of a state rounds
    bool ok = a.size() == b.size();
    for (size_t i = 0; ok && i < a.size(); ++i) ok = std::abs(a[i] - b[i]) < 1.0e-3f;
    return ok;
}
// Every field of every voice off its default.
void ownVoices(BuzzRigProcessor& p) {
    static constexpr float v[4][7] = {{1, 4, -5, -4.5f, 60, 12, 7.5f}, {0, 13, 9, 3, -80, -21, 0.3f}, {1, 7, -12, -12.3f, 15, 50, 50}, {1, 10, 4, 1.7f, -100, -50, 22.2f}};
    static constexpr const char* fields[] = {"on", "degree", "semitones", "level", "pan", "detune", "delay"};
    for (int k = 0; k < 4; ++k) for (int f = 0; f < 7; ++f) set(p, voiceId(k, fields[f]), v[k][f]);
}
struct Voices { float key = 8, scale = 1, voices = 3, detune = 15, mix = 45, mode = 0, humanize = 1, position = 1; };
void voicesOn(BuzzRigProcessor& p, const Voices& v = {}) {
    for (const auto& [id, x] : {std::pair{P::kMvKey, v.key}, std::pair{P::kMvScale, v.scale}, std::pair{P::kMvDetune, v.detune},
                                std::pair{P::kMvMix, v.mix}, std::pair{P::kMvMode, v.mode}, std::pair{P::kMvHumanize, v.humanize}, std::pair{P::kMvPosition, v.position}})
        set(p, id, x);
    for (int k = 0; k < 4; ++k) set(p, voiceId(k, "on"), static_cast<float>(k) < v.voices ? 1.0f : 0.0f);
    set(p, P::kMvBypass, 0.0f);
}
using Pair = std::array<std::vector<float>, 2>;
Pair dryOf(Rig& r, size_t n) {
    Pair x;
    for (int c = 0; c < 2; ++c) for (size_t i = 0; i < n; ++i) x[size_t(c)].push_back(r.sample(static_cast<long long>(i), c));
    return x;
}

// The core alone on x, notes from `di` (nullptr: from x itself, as the satellite).
Pair core(const mvc::Params& p, double sr, Pair x, const std::vector<float>* di) {
    auto m = std::make_unique<mvc::Multivoicer>();
    auto q = p;
    q.bypass = false;
    m->setParams(q);
    m->prepare(sr);
    for (size_t at = 0; at < x[0].size(); at += 512) {
        float* io[2] = {x[0].data() + at, x[1].data() + at};
        m->process(io, 2, static_cast<int>(std::min<size_t>(512, x[0].size() - at)), di != nullptr ? di->data() + at : nullptr);
    }
    return x;
}
std::vector<float> lateMono(const Pair& x, int d) {
    std::vector<float> y(x[0].size(), 0.0f);
    for (size_t i = static_cast<size_t>(d); i < y.size(); ++i) y[i] = 0.5f * (x[0][i - size_t(d)] + x[1][i - size_t(d)]);
    return y;
}
// What a rig with `d` samples in front of the place PRE makes of x, without that delay: the note analysis counts its frames from the
// start of the stream, so the reference has to start with the same d samples of silence.
Pair harmonise(const mvc::Params& p, double sr, const Pair& x, int d) {
    Pair y;
    for (int c = 0; c < 2; ++c) {
        y[size_t(c)].assign(size_t(d), 0.0f);
        y[size_t(c)].insert(y[size_t(c)].end(), x[size_t(c)].begin(), x[size_t(c)].end());
    }
    const auto di = lateMono(y, 0);
    y = core(p, sr, y, &di);
    for (auto& c : y) c.erase(c.begin(), c.begin() + d);
    return y;
}
double difference(const std::vector<float>& a, const std::vector<float>& b, size_t from, int shift) { // a[i + shift] - b[i]
    double worst = 0.0;
    for (size_t i = from; i + size_t(shift) < a.size() && i < b.size(); ++i) worst = std::max(worst, std::abs(double(a[i + size_t(shift)]) - b[i]));
    return worst;
}
const Setup kFull = [](BuzzRigProcessor& p) {
    for (auto* id : {P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kOdOn, P::kDlyOn, P::kRevOn}) set(p, id, 1.0f);
    set(p, P::kAmpOutput, -18.0f);
};
Setup both(Setup a, Setup b) { return [=](BuzzRigProcessor& p) { a(p); b(p); }; }

void cpu() {
    juce::Random random(3);
    for (const double sr : {48000.0, 96000.0})
        for (const float voices : {0.0f, 1.0f, 2.0f, 3.0f, 4.0f}) {
            Rig r([&](BuzzRigProcessor& p) { if (voices > 0) voicesOn(p, {8, 1, voices}); }, sr, 512);
            juce::AudioBuffer<float> b(2, 512);
            juce::MidiBuffer midi;
            std::vector<double> t;
            for (int k = 0; k < static_cast<int>(8.0 * sr / 512); ++k) {
                for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) b.setSample(c, i, r.sample(k * 512LL + i, c));
                const auto start = juce::Time::getHighResolutionTicks();
                r.p.processBlock(b, midi);
                t.push_back(100.0 * juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start) * sr / 512.0);
            }
            double sum = 0.0;
            for (double v : t) sum += v;
            std::sort(t.begin(), t.end());
            std::cout << sr << " Hz, block 512, voices " << voices << ": mean " << sum / double(t.size()) << " %, median " << t[t.size() / 2] << " %, p99 " << t[t.size() * 99 / 100] << " % of real time\n";
        }
}
} // namespace

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI juce;
    if (argc > 1 && juce::String(argv[1]) == "--cpu") { cpu(); return 0; }
    if (argc > 1) {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])));
        if (reader == nullptr || reader->sampleRate != 48000.0) { std::cout << "cannot read " << argv[1] << " at 48 kHz\n"; return 1; }
        juce::AudioBuffer<float> b(1, static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 48000 * 20)));
        reader->read(&b, 0, b.getNumSamples(), 0, true, false);
        g_di.assign(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
    }

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        const auto desc = buzzrig::card::multivoicerModuleDesc();
        juce::StringArray wrong;
        int first = 0; // later tasks stand behind the eight (mv_voices removed by 24-legacy-remove)
        while (first < all.size() - 8 && dynamic_cast<juce::RangedAudioParameter*>(all[first])->getParameterID() != P::kMvKey) ++first;
        int idx = 0;
        for (const auto& d : desc.params) {
            if (d.id == "voices") continue;
            auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[first + idx++]);
            if (prm->paramID != "mv_" + juce::String(d.id) || prm->getVersionHint() != 13
                || std::abs(prm->convertFrom0to1(prm->getDefaultValue()) - (d.id == "bypass" ? 1.0 : d.def)) > 1.0e-4) wrong.add(prm->paramID);
        }
        check(idx == 8 && wrong.isEmpty(), "P1 eight parameters in a row (mv_voices removed), bypassed by default", wrong.joinIntoString(" "));

        const auto voices = buzzrig::card::multivoicerVoicesDesc();
        int at = 0, highest = 0;
        while (at < all.size() && dynamic_cast<juce::RangedAudioParameter*>(all[at])->getParameterID() != voiceId(0, "on")) ++at;
        for (int i = 0; i < at; ++i) highest = std::max(highest, all[i]->getVersionHint());
        for (int i = 0; i < 28 && at + 28 <= all.size(); ++i) {
            auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[at + i]);
            const auto& d = voices.params[size_t(i)];
            if (prm->paramID != "mv_" + juce::String(d.id) || prm->getVersionHint() != highest + 1 || std::abs(prm->convertFrom0to1(prm->getDefaultValue()) - d.def) > 1.0e-4) wrong.add(prm->paramID);
        }
        check(voices.params.size() == 28 && at + 28 <= all.size() && highest == 18 && wrong.isEmpty(), "P2 28 parameters of the voices in a row behind the others, hint 19, defaults of the card",
              juce::String(all.size()) + " " + wrong.joinIntoString(" "));

        ownVoices(p);
        const auto q = p.readMultivoicerParameters();
        const auto is = [](const mvc::VoiceParams& v, bool on, int degree, int st, float db, float pan, float ct, float ms) {
            return v.on == on && v.degree == degree && v.semitones == st && std::abs(v.levelDb - db) < 1e-3f && std::abs(v.pan - pan) < 1e-3f && std::abs(v.detuneCents - ct) < 1e-3f && std::abs(v.delayMs - ms) < 1e-3f;
        };
        check(q.ownVoices && is(q.voice[0], true, -3, -5, -4.5f, 0.6f, 12, 7.5f) && is(q.voice[1], false, 6, 9, 3, -0.8f, -21, 0.3f)
                  && is(q.voice[2], true, 0, -12, -12.3f, 0.15f, 50, 50) && is(q.voice[3], true, 3, 4, 1.7f, -1, -50, 22.2f), "P3 the core gets each field of each voice");
    }

    // ---------------- parity
    struct Format { const char* name; double sr; int prepared, block; };
    for (const auto& f : {Format{"48 kHz block 512", 48000, 512, 512}, Format{"44.1 kHz block 64", 44100, 64, 64}, Format{"96 kHz block 4096", 96000, 4096, 4096},
                          Format{"48 kHz uneven", 48000, 512, 0}, Format{"48 kHz block 1", 48000, 1, 1}}) {
        const int n = static_cast<int>(f.sr * 1.5);
        for (const bool full : {false, true}) {
            const Setup base = full ? kFull : Setup([](BuzzRigProcessor&) {});
            Rig off(base, f.sr, f.prepared), post(both(base, [](BuzzRigProcessor& p) { voicesOn(p); }), f.sr, f.prepared);
            Rig pre(both(base, [](BuzzRigProcessor& p) { voicesOn(p, {8, 1, 3, 15, 45, 0, 1, 0}); }), f.sr, f.prepared);
            for (auto* r : {&off, &post, &pre}) r->render(n, f.block);
            const int d = off.p.getLatencySamples(), extra = post.p.getLatencySamples() - d;
            const auto x = dryOf(off, size_t(n));
            const auto params = post.p.readMultivoicerParameters();
            const auto di = lateMono(x, d);
            const Pair clean{off.out[0], off.out[1]};
            const auto want = core(params, f.sr, clean, &di);
            auto wetOnly = params; // the voices must really sound, or the comparison says nothing about them
            wetOnly.mixPct = 100.0f;
            const auto voices = core(wetOnly, f.sr, clean, &di);
            const float sung = peak(voices[0]) / peak(clean[0]);
            const juce::String tag = juce::String(f.name) + (full ? ", full rig" : ", bare rig");
            check(post.out[0] == want[0] && post.out[1] == want[1] && sung > 0.2f, "A1 POST = core behind the rig: " + tag,
                  juce::String(difference(post.out[0], want[0], 0, 0)) + ", voices / guitar " + juce::String(sung, 2));
            if (!full) {
                MultivoicerSatelliteProcessor s;
                s.prepareToPlay(f.sr, 512);
                Pair y = clean;
                for (size_t at = 0; at < y[0].size(); at += 512) {
                    float* io[2] = {y[0].data() + at, y[1].data() + at};
                    juce::AudioBuffer<float> b(io, 2, static_cast<int>(std::min<size_t>(512, y[0].size() - at)));
                    juce::MidiBuffer none;
                    s.processBlock(b, none);
                }
                check(post.out[0] == y[0] && post.out[1] == y[1], "A2 POST = satellite: " + tag);
            }
            Rig fed(base, f.sr, f.prepared);
            fed.input = Input::Custom;
            const auto harmonised = harmonise(params, f.sr, x, d - BuzzRigProcessor::kDriveLatency); // DRIVE stands behind the place PRE
            for (int c = 0; c < 2; ++c) fed.custom[c] = harmonised[size_t(c)];
            fed.render(n, f.block);
            check(difference(pre.out[0], fed.out[0], 0, 0) == 0.0 && difference(pre.out[1], fed.out[1], 0, 0) == 0.0,
                  "A3 PRE = rig fed with the harmonised DI: " + tag, juce::String(difference(pre.out[0], fed.out[0], 0, 0)));
            check(extra == (f.sr > 90000 ? 1023 : 511) && pre.p.getLatencySamples() == d + extra, "L1 PDC " + juce::String(d) + " + " + juce::String(extra) + ", equal at PRE and POST: " + tag);
        }
    }
    if (!g_di.empty())
        for (const float place : {0.0f, 1.0f}) {
            const int n = static_cast<int>(g_di.size());
            Rig off(kFull), on(both(kFull, [&](BuzzRigProcessor& p) { voicesOn(p, {8, 1, 4, 15, 45, 0, 1, place}); }));
            off.input = on.input = Input::Di;
            on.render(n, 512);
            const auto x = dryOf(off, size_t(n));
            const auto params = on.p.readMultivoicerParameters();
            if (place > 0.5f) {
                off.render(n, 512);
                const auto di = lateMono(x, off.p.getLatencySamples());
                const auto want = core(params, 48000.0, {off.out[0], off.out[1]}, &di);
                check(on.out[0] == want[0] && on.out[1] == want[1], "A4 DI, POST, 4 voices, full rig, bit for bit");
            } else {
                const auto h = harmonise(params, 48000.0, x, off.p.getLatencySamples() - BuzzRigProcessor::kDriveLatency);
                off.input = Input::Custom;
                for (int c = 0; c < 2; ++c) off.custom[c] = h[size_t(c)];
                off.render(n, 512);
                check(on.out[0] == off.out[0] && on.out[1] == off.out[1], "A4 DI, PRE, 4 voices, full rig, bit for bit", juce::String(difference(on.out[0], off.out[0], 0, 0)) + ", harmonised DI peak " + juce::String(std::max(peak(h[0]), peak(h[1]))));
            }
        }

    // ---------------- latency: everything that is aligned by hand stays aligned
    for (const float place : {0.0f, 1.0f}) {
        const juce::String at = place > 0.5f ? "POST" : "PRE";
        for (const double sr : {44100.0, 48000.0, 96000.0}) {
            Rig off({}, sr), on([&](BuzzRigProcessor& p) { voicesOn(p, {8, 1, 3, 15, 45, 0, 1, place}); }, sr);
            for (auto* r : {&off, &on}) { r->input = Input::Impulse; r->render(12000, 512); }
            const auto where = [](const Rig& r) { return static_cast<int>(std::max_element(r.out[0].begin(), r.out[0].end()) - r.out[0].begin()) - 4800; };
            check(where(on) == on.p.getLatencySamples() && where(off) == off.p.getLatencySamples(), "L2 impulse " + at + " " + juce::String(sr), juce::String(where(on)));
            set(on.p, P::kMvBypass, 1.0f);
            on.p.performHousekeeping();
            check(on.p.getLatencySamples() == off.p.getLatencySamples(), "L3 off: the PDC goes back " + at + " " + juce::String(sr));
        }
        const std::pair<const char*, Setup> rigs[] = {
            {"SUB", [](BuzzRigProcessor& p) { set(p, P::kSubLevel, 80.0f); }},
            {"Studio Gate and SUB", [](BuzzRigProcessor& p) { set(p, P::kSubLevel, 80.0f); set(p, P::kKgOn, 1.0f); set(p, P::kKgThresh, -24.0f); }},
            {"AIR", [](BuzzRigProcessor& p) { set(p, P::kAirMix, 80.0f); }},
            {"Studio Gate and AIR", [](BuzzRigProcessor& p) { set(p, P::kAirMix, 80.0f); set(p, P::kKgOn, 1.0f); set(p, P::kKgThresh, -24.0f); }},
            {"Tremolo, host sync", [](BuzzRigProcessor& p) { set(p, P::kPostFxSecOn, 1.0f); set(p, P::kTremOn, 1.0f); set(p, P::kTremSync, 1.0f); set(p, P::kTremDepth, 90.0f); }},
            {"Glitch", [](BuzzRigProcessor& p) { set(p, P::kGlitchBypass, 0.0f); set(p, P::kGlitchChaos, 60.0f); }},
            {"Trance Gate", [](BuzzRigProcessor& p) { set(p, P::kTgOn, 1.0f); for (int k = 1; k < 32; k += 2) set(p, P::kTgStep[k], 0.0f); }},
            {"WOW, OCT, Chug Advanced, Transpose HQ, SUB", [](BuzzRigProcessor& p) { for (auto* id : {P::kWowOn, P::kOctOn, P::kChugAdvEngine, P::kPitchHq}) set(p, id, 1.0f); set(p, P::kSubLevel, 80.0f); }}};
        for (const auto& [name, own] : rigs) {
            // SUB and AIR cannot wait for a main path that is earlier than their own voice; OCT makes that path late enough also without PRE.
            const bool sub = juce::String(name).contains("SUB") || juce::String(name).contains("AIR");
            const Setup setup = both(own, [sub](BuzzRigProcessor& p) { if (sub) set(p, P::kOctOn, 1.0f); });
            Rig off(setup), on(both(setup, [&](BuzzRigProcessor& p) { voicesOn(p, {8, 1, 3, 15, 0, 0, 1, place}); }));
            for (auto* r : {&off, &on}) { r->head.t = song(120.0); r->render(120000, 512); }
            const int extra = on.p.getLatencySamples() - off.p.getLatencySamples();
            const double err = difference(on.out[0], off.out[0], 24000, extra), wrongShift = difference(on.out[0], off.out[0], 24000, 0);
            check(err < 1.0e-3 && wrongShift > 1.0e-2, "L4 " + at + ", Mix 0: the rig only comes later: " + name, juce::String(err, 6));
        }
    }

    { // ---------------- switching on a held note
        double worst = 0.0;
        juce::StringArray clicks;
        for (const int block : {64, 512, 4096})
            for (const int kind : {0, 1, 2, 3}) { // off-on-off, PRE-POST-PRE, mix and voices, the settings of the voices
                Rig r([&](BuzzRigProcessor& p) { voicesOn(p); if (kind == 0) set(p, P::kMvBypass, 1.0f); if (kind == 1) set(p, P::kMvPosition, 0.0f); }, 48000.0, block);
                r.input = Input::Tone;
                const int seg = 61440; // the detuned voices beat with the guitar over 0.6 s: the steady step needs more than that
                r.render(seg, block);
                if (kind == 3) ownVoices(r.p);
                else set(r.p, kind == 0 ? P::kMvBypass : kind == 1 ? P::kMvPosition : P::kMvMix, kind == 0 ? 0.0f : kind == 1 ? 1.0f : 90.0f);
                r.render(seg, block);
                if (kind >= 2) voicesOn(r.p, {8, 1, kind == 2 ? 1.0f : 4.0f, 15, kind == 2 ? 90.0f : 45.0f});
                else set(r.p, kind == 0 ? P::kMvBypass : P::kMvPosition, kind == 0 ? 1.0f : 0.0f);
                r.render(seg, block);
                for (const auto& o : r.out) {
                    const size_t s = size_t(seg);
                    const double steady = std::max({maxStep(o, 16384, s), maxStep(o, s + 16384, 2 * s), maxStep(o, 2 * s + 16384, 3 * s)});
                    const double ratio = maxStep(o, s - 8000, 3 * s) / steady;
                    worst = std::max(worst, ratio);
                    if (ratio > 1.25) clicks.add(juce::String(kind) + "/" + juce::String(block) + " " + juce::String(ratio));
                }
            }
        check(clicks.isEmpty(), "S1 no click: on, off, PRE, POST, Mix, voices off and on, all settings of all voices at once", "worst " + juce::String(worst, 3) + " " + clicks.joinIntoString("; "));

        { // the other side of the rig sets the voices differently
            Rig r([](BuzzRigProcessor& p) { voicesOn(p); });
            r.input = Input::Tone;
            r.p.copyAbSide(0);
            r.render(61440, 64);
            const auto toSide = [&](int side) {
                r.p.selectAbSide(side);
                for (int i = 0; i < 960; ++i) { // 1.28 s
                    r.run(64);
                    if (i % 8 == 0) r.p.performHousekeeping();
                }
            };
            toSide(1);
            ownVoices(r.p);
            r.render(61440, 64);
            const size_t from = r.out[0].size();
            toSide(0);
            const bool a = r.p.getAbStatus().active == 0 && !r.p.getAbStatus().busy && get(r.p, voiceId(1, "on")) == 1.0f;
            toSide(1);
            const bool b = r.p.getAbStatus().active == 1 && !r.p.getAbStatus().busy && get(r.p, voiceId(1, "on")) == 0.0f;
            double ratio = 0.0;
            for (const auto& o : r.out) ratio = std::max(ratio, maxStep(o, from, o.size()) / std::max(maxStep(o, 16384, 61440), maxStep(o, from - 45000, from)));
            check(a && b && ratio <= 1.25, "S1b no click: the other side of the rig and back", juce::String(ratio, 3));
        }

        Rig r(both(kFull, [](BuzzRigProcessor& p) { voicesOn(p); set(p, P::kDlyOn, 0.0f); set(p, P::kRevOn, 0.0f); }));
        r.input = Input::Tone;
        r.render(24576, 512);
        set(r.p, P::kTunerMute, 1.0f);
        r.render(4096, 512);
        r.input = Input::Silence;
        r.render(24576, 512);
        const size_t from = r.out[0].size();
        set(r.p, P::kTunerMute, 0.0f);
        r.render(24576, 512);
        check(peak(r.out[0], from) < 1.0e-4f, "S2 nothing old after the tuner mute", juce::String(peak(r.out[0], from)));
    }

    { // ---------------- mono rig, PRE: both hard-panned voices reach the amp
        // CLEAN at Gain 0: the level of the voice is measured behind the amp, and LEAD and BUZZ of 11-amp-voices are 9 to 18 dB quieter there.
        const auto play = [](float voices, float detune, float mono) {
            auto r = std::make_unique<Rig>(both(kFull, [=](BuzzRigProcessor& p) { set(p, P::kAmpChannel, 0.0f); set(p, P::kStereoIn, mono > 0 ? 0.0f : 1.0f); voicesOn(p, {8, 1, voices, detune, 100, 1, 0, 0}); set(p, voiceId(0, "pan"), -100.0f); set(p, voiceId(1, "pan"), 100.0f); set(p, P::kDlyOn, 0.0f); set(p, P::kRevOn, 0.0f); set(p, P::kAmpGain, 0.0f); }));
            r->input = Input::Tone;
            r->render(48000, 512);
            return r;
        };
        const auto r = play(2, 50, 1);
        double c = 0, s = 0;
        const double w = 2.0 * juce::MathConstants<double>::pi * 164.81 * std::pow(2.0, 7.5 / 12.0) / 48000.0; // the fifth, +50 ct: the right voice
        for (int i = 24000; i < 48000; ++i) { c += r->out[0][size_t(i)] * std::cos(w * i); s += r->out[0][size_t(i)] * std::sin(w * i); }
        const double level = std::hypot(c, s) / 12000.0;
        check(level > 1.0e-3 && level > 0.02 * peak(r->out[0], 24000), "M1 PRE, mono: the voice panned right is heard", juce::String(level, 5));
    }

    { // ---------------- MIDI: BEND, MIDI Learn and the voices side by side
        const auto rig = [](bool notes, bool on) {
            auto r = std::make_unique<Rig>([=](BuzzRigProcessor& p) { set(p, P::kWowOn, 1.0f); if (on) voicesOn(p, {8, 1, 3, 15, 45, 2, 1, 1}); });
            r->input = Input::Tone;
            if (notes)
                for (int k = 0; k < 12; ++k) { r->midiIn.push_back({2000 * k, juce::MidiMessage::noteOn(1, 60 + k, 0.8f)}); r->midiIn.push_back({2000 * k + 1500, juce::MidiMessage::noteOff(1, 60 + k)}); }
            r->midiIn.push_back({12000, juce::MidiMessage::controllerEvent(1, 1, 90)});
            r->render(30000, 512);
            r->p.performHousekeeping();
            return r;
        };
        const auto plain = rig(false, false), withNotes = rig(true, false), singing = rig(true, true);
        check(plain->out[0] == withNotes->out[0], "N1 off: notes change nothing");
        check(std::abs(get(singing->p, P::kWowPedal) - 90.0f / 127.0f * 100.0f) < 0.6f && get(singing->p, P::kWowPedal) == get(plain->p, P::kWowPedal), "N2 CC1 moves BEND with the voices on", juce::String(get(singing->p, P::kWowPedal)));

        Rig r([](BuzzRigProcessor& p) { voicesOn(p, {8, 1, 3, 15, 45, 2, 1, 1}); });
        r.p.getMidiLearn().set(20, P::kMvMix);
        r.midiIn = {{1000, juce::MidiMessage::noteOn(1, 64, 0.8f)}, {4000, juce::MidiMessage::controllerEvent(1, 20, 127)}};
        r.input = Input::Tone;
        r.render(24000, 512);
        r.p.performHousekeeping();
        check(std::abs(get(r.p, P::kMvMix) - 100.0f) < 0.1f && r.p.getMultivoicerNotes().voice[0] == 64, "N3 a learned CC moves MIX while a key sounds");
        r.p.getMidiLearn().set(21, "mv_v1_level");
        r.midiIn = {{r.pos + 100, juce::MidiMessage::controllerEvent(1, 21, 0)}};
        r.render(4800, 512);
        const bool heard = r.p.readMultivoicerParameters().voice[0].levelDb == -60.0f; // before the parameter itself follows
        r.midiIn = {{r.pos + 100, juce::MidiMessage::controllerEvent(1, 21, 127)}};
        r.render(4800, 512);
        r.p.performHousekeeping();
        check(heard && std::abs(get(r.p, "mv_v1_level") - 6.0f) < 0.1f && r.p.isMultivoicerKeyHeld(64), "N3b a learned CC moves the level of voice 1");
        const auto silentNow = [&](const juce::String& name) {
            r.render(9600, 512);
            const size_t from = r.out[0].size();
            r.render(9600, 512);
            check(r.p.getMultivoicerNotes().voice[0] < 0 && peak(r.out[0], from) < 1.0e-5f, name, juce::String(peak(r.out[0], from)));
        };
        r.head.t.playing = true;
        r.render(4800, 512);
        r.head.t.playing = false;
        silentNow("N4 stop silences the voices (Mix 100 %)");
        r.midiIn.push_back({r.pos + 100, juce::MidiMessage::noteOn(1, 67, 0.8f)});
        r.render(9600, 512);
        const bool again = r.p.getMultivoicerNotes().voice[0] == 67;
        const auto state = stateOf(r.p);
        r.p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        silentNow(juce::String("N5 loading a project silences the voices") + (again ? "" : " (no voice before)"));
        check(again, "N6 the next key sounds again");
    }

    { // ---------------- state, programs, sides of the rig
        BuzzRigProcessor a, b;
        voicesOn(a, {3, 2, 4, 33, 71, 1, 2, 0});
        ownVoices(a);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(get(b, P::kMvBypass) == 0.0f && get(b, P::kMvPosition) == 0.0f && same(valuesOf(a), valuesOf(b)) && stateOf(b) == saved && b.getLatencySamples() == 58 + BuzzRigProcessor::kDriveLatency + 511,
              "Z1 save, load, save: identical, PDC at once", juce::String(stateOf(b) == saved ? 1 : 0) + " " + juce::String(b.getLatencySamples()) + " " + juce::String(a.getLatencySamples()));
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("mv_")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor plain;
        const bool defaults = same(valuesOf(b), valuesOf(plain));
        juce::String values;
        for (auto* id : {P::kMvKey, P::kMvDetune, P::kMvMix}) values << get(b, id) - get(plain, id) << " ";
        check(removed == 36 && defaults && get(b, P::kMvBypass) == 1.0f && b.getLatencySamples() == plain.getLatencySamples(), "Z2 a file without it over an instance with it on: off, defaults, PDC of a new instance", juce::String(removed) + " " + values + juce::String(b.getLatencySamples()) + " " + juce::String(plain.getLatencySamples()));
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kMvBypass, 0.0f);
            ownVoices(a);
            a.setCurrentProgram(i);
            off = off && same(valuesOf(a), valuesOf(plain));
        }
        check(off, "Z3 every factory program switches it off and resets the voices");
        BuzzRigProcessor p;
        p.selectAbSide(1);
        voicesOn(p, {3, 2, 4, 33, 71, 1, 2, 0});
        ownVoices(p);
        const auto own = valuesOf(p);
        p.selectAbSide(0);
        const bool onA = p.getAbStatus().active == 0 && same(valuesOf(p), valuesOf(plain));
        p.selectAbSide(1);
        check(onA && same(valuesOf(p), own) && !same(own, valuesOf(plain)), "Z4 it belongs to a side of the rig");
        const auto sides = stateOf(p);
        BuzzRigProcessor q;
        q.setStateInformation(sides.getData(), static_cast<int>(sides.getSize()));
        const bool identical = stateOf(q) == sides, onB = same(valuesOf(q), own);
        q.selectAbSide(0);
        check(identical && onB && same(valuesOf(q), valuesOf(plain)), "Z5 a project keeps both sides: save, load, save identical");
        set(q, voiceId(2, "delay"), 33.3f);
        const auto edited = valuesOf(q);
        q.copyAbSide(0);
        set(q, voiceId(2, "delay"), 0.0f);
        q.selectAbSide(1);
        check(q.getAbStatus().active == 1 && same(valuesOf(q), edited), "Z6 A copied to B: B has the voices of A and later edits of A do not reach it");

        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("voices", ".xml");
        const auto error = p.saveUserPreset(file);
        BuzzRigProcessor loaded;
        const auto error2 = loaded.loadUserPreset(file);
        const bool all = same(valuesOf(loaded), own) && !loaded.getUserPresetStatus().modified;
        set(loaded, voiceId(3, "pan"), 12.0f);
        check(error.isEmpty() && error2.isEmpty() && all && loaded.getUserPresetStatus().modified, "Z7 a user preset keeps every setting, and a moved one marks it as modified", error + error2);
        file.deleteFile();
    }

    { // ---------------- real time, wild automation, everything else on
        Rig r({}, 48000.0, 512, false, false);
        r.render(4800, 512);
        g_allocs = 0;
        juce::Random random(3);
        auto ids = allIds();
        ids.removeString(P::kMvBypass);
        ids.add(P::kTranspose);
        for (int b = 0; b < 700; ++b) {
            for (const auto& id : ids) if (random.nextInt(8) == 0) r.p.getAPVTS().getParameter(id)->setValueNotifyingHost(random.nextFloat());
            set(r.p, P::kMvBypass, b % 50 < 40 ? 0.0f : 1.0f);
            set(r.p, P::kTunerMute, b % 110 > 100 ? 1.0f : 0.0f);
            r.midiIn = {{r.pos + 5, juce::MidiMessage::noteOn(1, random.nextInt(128), 0.7f)}, {r.pos + 9, juce::MidiMessage::noteOff(1, random.nextInt(128))}};
            if (b % 90 == 89) r.midiIn.push_back({r.pos + 11, juce::MidiMessage::createSysExMessage("0123456789abcdef", 16)});
            r.run(b == 250 ? 30000 : b % 5 ? 64 : 900);
            if (b % 7 == 0) r.p.performHousekeeping();
        }
        bool finite = true;
        for (const auto& ch : r.out) for (float v : ch) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
