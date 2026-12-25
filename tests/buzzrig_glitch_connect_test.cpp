// buzzrig_glitch_connect_test - v3 card 17-glitch-int: Glitch / Stutter / Laser inside the real BuzzRigProcessor against the BuzzRig
// Glitch satellite, headless. A WAV as argv[1] adds the same parity on a DI.
//
// Acceptance bounds, fixed before the first run:
//   * on: the output is the satellite's for the same rig without Glitch, bit for bit, when the satellite gets the transport the audio
//     has at this place (delayed by the latency in front of it): three modes, 60 / 120 / 180 BPM, five rates, loop, seek, tempo
//     change, stop, no play head, Free BPM, 44.1 / 48 / 96 kHz, blocks 1 / 64 / 512 / 4096 / uneven, mono and stereo;
//   * grid: the rig with Glitch = the satellite in front of the rig, later by the reported latency: a step starts on the note;
//   * a repeated offline render is identical; another seed changes it;
//   * place: behind Shimmer, in front of Radio, whatever the POST-FX switch says;
//   * bypass (default): bit-identical to a rig that never heard of Glitch, latency never changes;
//   * bypass, mode, rate and Mix on a held note: largest step <= 1.25 x the larger steady one;
//   * FILTER: the dry signal is untouched; a low note and an impulse are measured;
//   * no operator new in processBlock; the state survives, an old project switches Glitch off.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/GlitchSatelliteProcessor.h"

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
using buzzrig::satellite::GlitchSatelliteProcessor;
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
struct Knobs { float mode = 0, rate = 2, grain = 45, pitch = -12, chaos = 30, filter = 0, mix = 100, sync = 1, bpm = 120, smooth = 3, seed = 1; };
const char* const kIds[11] = {"mode", "rate", "grain_len", "pitch_drop", "chaos", "filter", "mix", "sync_daw", "free_bpm", "smooth", "seed"};
void turn(juce::AudioProcessorValueTreeState& s, const juce::String& prefix, const Knobs& k) {
    const float v[11] = {k.mode, k.rate, k.grain, k.pitch, k.chaos, k.filter, k.mix, k.sync, k.bpm, k.smooth, k.seed};
    for (int i = 0; i < 11; ++i) set(s, prefix + kIds[i], v[i]);
}
void glitchOn(BuzzRigProcessor& p, const Knobs& k = {}) {
    turn(p.getAPVTS(), "glitch_", k);
    set(p, P::kGlitchBypass, 0.0f);
}

std::vector<float> g_di;
enum class Input { Notes, Noise, Held, Silence, Di };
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
        if (input == Input::Noise) return 0.2f * (random.nextFloat() * 2.0f - 1.0f);
        if (input == Input::Di) return g_di[static_cast<size_t>(i) % g_di.size()] * (c ? 0.7f : 1.0f);
        const double t0 = static_cast<double>(i) / sr;
        if (input == Input::Held) return static_cast<float>(0.2 * std::sin(2.0 * juce::MathConstants<double>::pi * 659.26 * t0));
        const double t = std::fmod(t0, 0.25), w = 2.0 * juce::MathConstants<double>::pi * (c ? 110.0 : 82.41);
        return static_cast<float>(0.2 * std::min(1.0, t * 500.0) * std::exp(-t * 9.0) * (std::sin(w * t) + 0.4 * std::sin(5.0 * w * t) + 0.3 * std::sin(21.0 * w * t)));
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < chans; ++c) buf.setSample(c, i, sample(pos + i, c));
        if (events) events(head, pos);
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
bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }

using Audio = std::vector<std::vector<float>>;
// The satellite on `y`, block by block; with a latency its play head shows what the host showed that many samples ago.
Audio satelliteOn(Audio y, const Rig& of, const Knobs& k, int latency) {
    GlitchSatelliteProcessor s;
    turn(s.getValueTreeState(), {}, k);
    const auto set1 = y.size() == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    s.setBusesLayout({{set1}, {set1}});
    s.prepareToPlay(of.sr, 512);
    Head head;
    s.setPlayHead(&head);
    buzzrig::TransportDelay delay;
    delay.prepare(of.sr);
    juce::MidiBuffer midi;
    int at = 0;
    for (size_t b = 0; b < of.sizes.size(); ++b) {
        delay.forEachPart(of.seen[b], latency, of.sizes[b], [&](const HostTransport& t, int pos, int n) {
            head.t = t;
            float* io[2] = {y[0].data() + at + pos, y.size() > 1 ? y[1].data() + at + pos : nullptr};
            juce::AudioBuffer<float> view(io, static_cast<int>(y.size()), n);
            s.processBlock(view, midi);
        });
        at += of.sizes[b];
    }
    s.setPlayHead(nullptr);
    return y;
}
Audio outOf(const Rig& r) {
    Audio y{r.out[0]};
    if (!r.out[1].empty()) y.push_back(r.out[1]);
    return y;
}
Audio satelliteBehind(const Rig& dry, const Knobs& k) { return satelliteOn(outOf(dry), dry, k, dry.p.getLatencySamples()); }
bool equals(const Rig& r, const Audio& y) { return r.out[0] == y[0] && (y.size() < 2 || r.out[1] == y[1]); }

struct Scene { const char* name; std::function<void(Rig&)> set; };
std::vector<Scene> scenes() {
    std::vector<Scene> s;
    for (const double bpm : {60.0, 120.0, 180.0})
        s.push_back({bpm < 100 ? "60 BPM" : bpm < 150 ? "120 BPM" : "180 BPM", [bpm](Rig& r) { r.head.t = song(bpm, 1.37); }});
    s.push_back({"loop", [](Rig& r) {
        r.head.t = song(173.0, 4.0);
        r.head.t.looping = true;
        r.head.t.loopStart = 4.0;
        r.head.t.loopEnd = 5.0;
    }});
    s.push_back({"seek", [](Rig& r) {
        r.head.t = song(120.0);
        r.events = [sr = r.sr, done = 0](Head& h, long long pos) mutable {
            if (done < 2 && static_cast<double>(pos) >= (done + 1) * 0.31 * sr) h.t.ppq = done++ == 0 ? 17.23 : 2.0;
        };
    }});
    s.push_back({"tempo change", [](Rig& r) {
        r.head.t = song(120.0);
        r.events = [sr = r.sr](Head& h, long long pos) { h.t.bpm = static_cast<double>(pos) < 0.4 * sr ? 120.0 : 173.0; };
    }});
    s.push_back({"stop and start", [](Rig& r) {
        r.head.t = song(140.0, 3.0);
        r.events = [sr = r.sr](Head& h, long long pos) { h.t.playing = static_cast<double>(pos) < 0.3 * sr || static_cast<double>(pos) > 0.6 * sr; };
    }});
    s.push_back({"no transport", [](Rig&) {}});
    return s;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1) {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
        if (std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(file)); r != nullptr) {
            juce::AudioBuffer<float> b(static_cast<int>(r->numChannels), static_cast<int>(std::min<juce::int64>(r->lengthInSamples, 48000 * 20)));
            r->read(&b, 0, b.getNumSamples(), 0, true, true);
            g_di.assign(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
        }
        check(!g_di.empty(), "DI read", juce::String(static_cast<int>(g_di.size())));
        if (g_di.empty()) return 1;
    }

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        const auto desc = buzzrig::card::glitchModuleDesc();
        juce::StringArray wrong;
        int at = 0;
        while (at < all.size() && dynamic_cast<juce::RangedAudioParameter*>(all[at])->paramID != P::kRadioBypass) ++at;
        for (int i = 0; i < 12; ++i) {
            const auto& d = desc.params[static_cast<size_t>(i)];
            if (at + 1 + i >= all.size()) { wrong.add("missing " + d.id); continue; }
            auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[at + 1 + i]);
            const double def = d.id == "bypass" ? 1.0 : d.def;
            if (prm->paramID != "glitch_" + juce::String(d.id) || prm->getVersionHint() != 10 || !prm->getName(99).startsWith("GLITCH ")
                || std::abs(prm->convertFrom0to1(prm->getDefaultValue()) - def) > 0.01)
                wrong.add(prm->paramID);
        }
        check(wrong.isEmpty(), "P1 the twelve parameters of the description after radio_bypass, version hint 10, bypassed by default", wrong.joinIntoString(" "));
    }

    // ---------------- parity with the satellite
    struct Format { const char* name; double sr; int prepared, block; bool mono; };
    const Format formats[] = {{"48 kHz block 512", 48000, 512, 512, false}, {"44.1 kHz block 64", 44100, 64, 64, false},
                              {"96 kHz block 4096", 96000, 4096, 4096, false}, {"48 kHz uneven", 48000, 512, 0, false},
                              {"48 kHz uneven mono", 48000, 256, 0, true}, {"48 kHz block 1", 48000, 1, 1, false}};
    const Setup full = [](BuzzRigProcessor& p) {
        for (auto* id : {P::kTremOn, P::kDlyOn, P::kRdlOn, P::kRevOn, P::kShimmerOn}) set(p, id, 1.0f);
        set(p, P::kAmpOutput, -18.0f);
    };
    for (const auto& f : formats) {
        juce::StringArray wrong, bypassed;
        int cases = 0;
        for (const auto& scene : scenes())
            for (int mode = 0; mode < 3; ++mode) {
                Knobs k;
                k.mode = static_cast<float>(mode);
                k.rate = static_cast<float>((cases * 2 + mode) % 5);
                k.chaos = mode == 1 ? 80.0f : 45.0f;
                k.filter = static_cast<float>((cases % 3 - 1) * 40);
                k.mix = cases % 2 ? 100.0f : 63.0f;
                k.grain = 30.0f + 17.0f * static_cast<float>(cases % 5);
                k.seed = static_cast<float>(1 + 977 * cases);
                k.pitch = cases % 2 ? 7.0f : -19.0f;
                k.sync = juce::String(scene.name) == "120 BPM" && mode == 2 ? 0.0f : 1.0f; // Free BPM
                k.bpm = 151.3f;
                const bool whole = cases % 4 == 3; // the whole rig in front, otherwise only the gate and Transpose
                const bool di = !g_di.empty() && mode != 1;
                const int total = f.block == 1 ? 40000 : static_cast<int>((di ? 2.0 : 1.0) * f.sr);
                auto rig = [&](int kind) { // 0: never touched, 1: knobs moved, bypassed, 2: on
                    auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                        if (whole) full(p);
                        if (kind == 2) glitchOn(p, k);
                        if (kind == 1) turn(p.getAPVTS(), "glitch_", k);
                    }, f.sr, f.prepared, f.mono, !whole);
                    scene.set(*r);
                    r->input = di ? Input::Di : cases % 3 ? Input::Notes : Input::Noise;
                    r->render(total, f.block);
                    return r;
                };
                auto on = rig(2), off = rig(1);
                const juce::String name = juce::String(scene.name) + "/" + juce::String(mode);
                if (!equals(*on, satelliteBehind(*off, k)) || same(*on, *off)) wrong.add(name);
                if (on->p.getLatencySamples() != off->p.getLatencySamples()) wrong.add(name + " latency");
                if (mode == 0 && !same(*rig(0), *off)) bypassed.add(name);
                ++cases;
            }
        check(wrong.isEmpty(), juce::String("C1 = the satellite, bit for bit, ") + f.name, juce::String(cases) + " cases " + wrong.joinIntoString("; "));
        check(bypassed.isEmpty(), juce::String("C2 bypassed: the knobs change nothing, ") + f.name, bypassed.joinIntoString("; "));
    }

    { // ---------------- the grid lies on the notes: independent of the transport delay used above
        juce::StringArray wrong;
        int cases = 0;
        for (const bool hq : {false, true})
            for (const int block : {64, 512, 0})
                for (const auto& scene : scenes()) {
                    const juce::String name(scene.name);
                    if (name == "tempo change" || name == "stop and start" || name == "no transport") continue; // see the report: one tempo per block, internal clock
                    for (int mode = 0; mode < 3; ++mode, ++cases) {
                        Knobs k;
                        k.mode = static_cast<float>(mode);
                        k.rate = static_cast<float>(cases % 5);
                        k.chaos = 60.0f;
                        const Setup base = [hq](BuzzRigProcessor& p) { set(p, P::kPitchHq, hq ? 1.0f : 0.0f); };
                        Rig on([&](BuzzRigProcessor& p) { base(p); glitchOn(p, k); }, 48000.0, 512), off(base, 48000.0, 512);
                        for (auto* r : {&on, &off}) { scene.set(*r); r->render(name == "seek" ? 192000 : 48000, block); }
                        const int late = on.p.getLatencySamples();
                        // the input as the rig without Glitch hands it on, moved back to where it was played
                        Audio early = outOf(off);
                        for (auto& c : early) { c.erase(c.begin(), c.begin() + late); c.resize(c.size() + static_cast<size_t>(late)); }
                        const auto y = satelliteOn(early, on, k, 0);
                        double worst = 0.0;
                        for (size_t c = 0; c < 2; ++c)
                            // after the first complete group of steps; the last seek is at 0.62 s, and what was captured before it is
                            // dropped by the two at notes a latency apart
                            for (size_t i = static_cast<size_t>(late) + (name == "seek" ? 120000 : 24000); i < y[c].size(); ++i)
                                worst = std::max(worst, static_cast<double>(std::abs(on.out[c][i] - y[c][i - static_cast<size_t>(late)])));
                        if (worst > 1.0e-5) wrong.add(name + "/" + juce::String(mode) + (hq ? " HQ " : " ") + juce::String(block) + ": " + juce::String(worst, 6));
                    }
                }
        check(wrong.isEmpty(), "G1 a step starts on the note: = the satellite before the latency, 1e-5", juce::String(cases) + " cases " + wrong.joinIntoString("; "));
    }

    { // ---------------- offline render, seed
        auto render = [&](float seed, int mode, bool offline) {
            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) { Knobs k; k.seed = seed; k.chaos = 80; k.mode = static_cast<float>(mode); full(p); glitchOn(p, k); }, 48000.0, 512, false, false);
            r->p.setNonRealtime(offline);
            r->head.straight = offline;
            r->head.t = song(120.0);
            r->head.t.looping = true; // REAPER: Repeat on
            r->head.t.loopEnd = 1.0;
            r->render(96000, 512);
            return r;
        };
        juce::StringArray wrong;
        for (int mode = 0; mode < 3; ++mode) {
            auto a = render(5, mode, true), b = render(5, mode, true), c = render(6, mode, true);
            if (!same(*a, *b) || same(*a, *c)) wrong.add(juce::String(mode));
        }
        check(wrong.isEmpty(), "F1 a repeated offline render is identical, another seed changes it", wrong.joinIntoString(" "));
        Rig loop([](BuzzRigProcessor& p) { Knobs k; k.chaos = 80; glitchOn(p, k); });
        loop.head.t = song(120.0);
        loop.head.t.looping = true;
        loop.head.t.loopEnd = 4.0; // 96000 samples; the notes of the input repeat every 12000
        loop.render(96000 * 3, 512);
        double worst = 0.0;
        for (size_t i = 96000 + 1000; i < 96000 * 2; ++i) worst = std::max(worst, static_cast<double>(std::abs(loop.out[0][i] - loop.out[0][i + 96000])));
        check(worst < 1.0e-5, "F2 every pass of a loop sounds the same", juce::String(worst, 7));
    }

    { // ---------------- place in the chain
        auto rig = [&](bool glitch, bool radio, bool postFx) {
            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                full(p);
                set(p, P::kPostFxSecOn, postFx ? 1.0f : 0.0f);
                if (radio) set(p, P::kRadioBypass, 0.0f);
                if (glitch) glitchOn(p);
            }, 48000.0, 512, false, false);
            r->head.t = song(120.0);
            r->render(48000, 512);
            return r;
        };
        auto all = rig(true, true, true), before = rig(false, false, true);
        auto y = satelliteBehind(*before, {});
        buzzrig::RadioLoFi radio;
        radio.prepare(48000.0);
        const auto rp = all->p.readRadioParameters();
        radio.setParameters(rp);
        radio.reset();
        for (size_t at = 0; at < 48000; at += 512) {
            radio.setParameters(rp);
            radio.process(y[0].data() + at, y[1].data() + at, static_cast<int>(std::min<size_t>(512, 48000 - at)));
        }
        check(equals(*all, y), "C3 Shimmer -> Glitch -> Radio, bit for bit");
        auto on = rig(true, false, false), off = rig(false, false, false);
        check(equals(*on, satelliteBehind(*off, {})) && !same(*on, *off), "C4 the POST-FX switch does not touch Glitch");
    }

    { // ---------------- switching on a held note
        const struct { const char* id; float a, b; const char* name; } switches[] = {
            {P::kGlitchBypass, 0, 1, "bypass"}, {P::kGlitchMode, 0, 1, "Stutter to Texture"}, {P::kGlitchMode, 1, 2, "Texture to Laser"},
            {P::kGlitchRate, 2, 4, "1/16 to 1/32"}, {P::kGlitchMix, 100, 0, "Mix 100 to 0"}, {P::kGlitchSync, 1, 0, "DAW Sync"}};
        for (const auto& s : switches) {
            double worst = 0.0;
            for (int phase = 0; phase < 12; ++phase) {
                Rig r([&](BuzzRigProcessor& p) { Knobs k; k.pitch = 5; k.smooth = 5; glitchOn(p, k); set(p, s.id, s.a); }, 48000.0, 64);
                r.head.t = song(120.0);
                r.input = Input::Held;
                r.render(48000 + 17 * phase, 64);
                const size_t a = r.out[0].size();
                set(r.p, s.id, s.b);
                r.render(48000, 64);
                const size_t b = r.out[0].size();
                set(r.p, s.id, s.a);
                r.render(24000, 64);
                set(r.p, s.id, s.b);
                r.render(320, 64); // back in the middle of the fade
                set(r.p, s.id, s.a);
                r.render(24000, 64);
                const auto& y = r.out[0];
                worst = std::max(worst, maxStep(y, a, y.size()) / std::max(maxStep(y, a - 24000, a), maxStep(y, b - 24000, b)));
            }
            check(worst <= 1.25, juce::String("S1 no click: ") + s.name, juce::String(worst, 3) + " x steady");
        }
        Rig r([](BuzzRigProcessor& p) { glitchOn(p); });
        r.head.t = song(120.0);
        r.render(24000, 512);
        set(r.p, P::kGlitchBypass, 1.0f);
        r.render(4096, 512);
        r.input = Input::Silence;
        r.render(24000, 512);
        const size_t from = r.out[0].size();
        set(r.p, P::kGlitchBypass, 0.0f);
        r.render(48000, 512);
        check(peak(r.out[0], from) < 1.0e-6f, "S2 nothing old when Glitch returns on silence", juce::String(peak(r.out[0], from)));
        Rig used([](BuzzRigProcessor& p) { glitchOn(p); }), fresh([](BuzzRigProcessor& p) { glitchOn(p); });
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* q : {&used, &fresh}) { q->head.t = song(120.0); q->render(24000, 512); }
        check(same(used, fresh), "S3 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- FILTER: the high-pass of the repeats on a low note and an impulse
        auto level = [](const std::vector<float>& v, size_t from, size_t to, double hz) {
            double re = 0, im = 0;
            for (size_t i = from; i < to; ++i) {
                const double w = 2.0 * juce::MathConstants<double>::pi * hz * static_cast<double>(i) / 48000.0;
                re += v[i] * std::cos(w);
                im += v[i] * std::sin(w);
            }
            return 20.0 * std::log10(2.0 * std::hypot(re, im) / static_cast<double>(to - from) + 1e-12);
        };
        juce::StringArray low;
        double flat = 0.0, filtered = 0.0;
        for (const float filter : {0.0f, 10.0f, 25.0f, 50.0f, 100.0f}) {
            buzzrig::GlitchCore core;
            core.prepare(48000.0);
            buzzrig::GlitchCore::Params gp;
            gp.mode = buzzrig::GlitchCore::Texture;
            gp.chaos = 0.0f;
            gp.filter = filter;
            gp.grainMs = 500.0f;
            gp.rate = 0;
            std::vector<float> v(96000);
            for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 40.0 * static_cast<double>(i) / 48000.0));
            core.process(v.data(), nullptr, 96000, gp, {});
            const double db = level(v, 48000, 96000, 40.0);
            low.add(juce::String(filter, 0) + " %: " + juce::String(db + 6.0206, 1) + " dB");
            if (filter == 0.0f) flat = db;
            if (filter == 100.0f) filtered = db;
        }
        check(std::abs(flat + 6.0206) < 0.1 && filtered < -60.0, "H1 40 Hz: at 0 % the repeats are whole, up the FILTER takes the low end away", low.joinIntoString(", "));
        // dry part of Mix 50 %: the difference of two renders that differ in FILTER only is the wet part, so Mix 0 % must be the input itself
        Rig dry({}, 48000.0, 512), zero([](BuzzRigProcessor& p) { Knobs k; k.mix = 0; k.filter = 100; glitchOn(p, k); }, 48000.0, 512);
        for (auto* q : {&dry, &zero}) { q->head.t = song(120.0); q->render(48000, 512); }
        check(same(dry, zero), "H2 Mix 0 % with FILTER at 100 %: the dry signal, bit for bit");
        buzzrig::GlitchCore core;
        core.prepare(48000.0);
        buzzrig::GlitchCore::Params gp;
        gp.filter = 25.0f;
        std::vector<float> v(48000, 0.0f);
        v[100] = 0.8f;
        core.process(v.data(), nullptr, 48000, gp, {});
        double sum = 0.0;
        for (float x : v) sum += x;
        check(peak(v) <= 0.8f && std::abs(sum) < 0.01, "H3 impulse at FILTER 25 %: no overshoot, no DC left in the repeats", "peak " + juce::String(peak(v), 3) + ", sum " + juce::String(sum, 5));
    }

    { // ---------------- state, programs, sides of the rig
        BuzzRigProcessor a, b;
        const Knobs k{2, 3, 123, 7, 66, -30, 44, 0, 97.5f, 4, 4242};
        glitchOn(a, k);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(get(b, P::kGlitchBypass) == 0.0f && get(b, P::kGlitchSeed) == 4242.0f && get(b, P::kGlitchMode) == 2.0f && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("glitch_")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor plain;
        bool defaults = true;
        for (auto* id : kIds) defaults = defaults && std::abs(get(b, juce::String("glitch_") + id) - get(plain, juce::String("glitch_") + id)) < 1.0e-3f;
        check(removed == 12 && defaults && get(b, P::kGlitchBypass) == 1.0f, "Z2 an old project over an instance with Glitch on: bypassed, defaults");
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            glitchOn(a, k);
            a.setCurrentProgram(i);
            const float wantBypass = (i == 29) ? 0.0f : 1.0f; // 24-bank: Glitch Stutter Machine
            off = off && get(a, P::kGlitchBypass) == wantBypass && !a.getProgramStatus().modified;
        }
        check(off, "Z3 factory programs match expected Glitch bypass state (29 enabled) and are unmodified");
        BuzzRigProcessor p;
        p.selectAbSide(1); // B starts as a copy of A
        glitchOn(p, k);
        p.selectAbSide(0);
        const bool onA = p.getAbStatus().active == 0 && get(p, P::kGlitchBypass) == 1.0f && get(p, P::kGlitchMode) == 0.0f;
        p.selectAbSide(1);
        check(onA && get(p, P::kGlitchBypass) == 0.0f && get(p, P::kGlitchMode) == 2.0f, "Z4 Glitch belongs to a side of the rig");
    }

    { // ---------------- real time, wild automation, transport jumps
        Rig r({}, 48000.0, 512, false, false);
        r.head.t = song(120.0);
        r.render(4800, 512);
        g_allocs = 0;
        juce::Random random(3);
        for (int i = 0; i < 800; ++i) {
            for (auto* id : kIds) if (random.nextInt(4) == 0) r.p.getAPVTS().getParameter(juce::String("glitch_") + id)->setValueNotifyingHost(random.nextFloat());
            set(r.p, P::kGlitchBypass, i % 50 < 40 ? 0.0f : 1.0f);
            set(r.p, P::kTunerMute, i % 110 > 100 ? 1.0f : 0.0f);
            if (random.nextInt(20) == 0) r.head.t.ppq = random.nextDouble() * 100.0 - 4.0;
            if (random.nextInt(20) == 0) r.head.t.bpm = 30.0 + random.nextDouble() * 270.0;
            if (random.nextInt(40) == 0) r.head.t.playing = !r.head.t.playing;
            r.run(i == 250 ? 30000 : i % 5 ? 64 : 900);
        }
        bool finite = true;
        for (const auto& ch : r.out)
            for (float v : ch) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
