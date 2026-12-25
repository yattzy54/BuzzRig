// buzzrig_grain_cloud_connect_test - 25-cloud: Grain Cloud inside the real BuzzRigProcessor, headless. The stage has
// its own test, buzzrig_grain_cloud_stage_test.
//
// Acceptance limits, fixed before the first run:
//   * on = GrainCloudStage behind the same rig without it, bit for bit: 44.1 / 48 / 96 kHz, blocks 1 / 64 / 512 / 4096 / uneven, mono and
//     stereo; off = a rig that never heard of it, bit for bit; the latency never changes;
//   * place: Glitch -> Radio -> Grain Cloud (behind the MONO of Radio), whatever the POST-FX switch says;
//   * switching and turning, by the host and by a learned CC, on a held note: largest step <= 1.25 x the larger steady one;
//   * nothing old after off, after the tuner mute, after a program, after the other side of the rig and after a new start;
//   * no operator new in processBlock; the state survives, an old project switches it off, programs too, sides A and B keep their own.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::GrainCloudStage;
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
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i) worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
float peak(const std::vector<float>& v, size_t from = 0) {
    float p = 0.0f;
    for (size_t i = from; i < v.size(); ++i) p = std::max(p, std::abs(v[i]));
    return p;
}

const char* const kIds[5] = {P::kCloudOn, P::kCloudDensity, P::kCloudSize, P::kCloudSpread, P::kCloudMix};
struct Knobs { float density = 20, size = 120, spread = 50, mix = 35; };
void turn(BuzzRigProcessor& p, const Knobs& k, bool on) {
    const float v[5] = {on ? 1.0f : 0.0f, k.density, k.size, k.spread, k.mix};
    for (int i = 0; i < 5; ++i) set(p, kIds[i], v[i]);
}
using Setup = std::function<void(BuzzRigProcessor&)>;
void full(BuzzRigProcessor& p) {
    for (auto* id : {P::kTremOn, P::kDlyOn, P::kRdlOn, P::kRevOn, P::kShimmerOn}) set(p, id, 1.0f);
    set(p, P::kAmpOutput, -18.0f); // below the knee of the output clipper
}

struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out[2];
    bool silent = false, held = false;
    juce::MidiBuffer midi; // for the next block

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
        start(block);
    }
    void start(int block) {
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    float sample(long long i, int c) const {
        if (silent) return 0.0f;
        const double t0 = static_cast<double>(i) / sr, two = 2.0 * juce::MathConstants<double>::pi;
        if (held) return static_cast<float>(0.2 * std::sin(two * 659.26 * t0));
        const double t = std::fmod(t0, 0.25), w = two * (c ? 110.0 : 82.41);
        return static_cast<float>(0.2 * std::min(1.0, t * 500.0) * std::exp(-t * 9.0) * (std::sin(w * t) + 0.4 * std::sin(5.0 * w * t) + 0.3 * std::sin(21.0 * w * t)));
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < chans; ++c) buf.setSample(c, i, sample(pos + i, c));
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        midi.clear();
        for (int c = 0; c < chans; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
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
Audio cloudBehind(const Rig& dry, const Knobs& k) {
    Audio y{dry.out[0]};
    if (!dry.out[1].empty()) y.push_back(dry.out[1]);
    GrainCloudStage s;
    s.prepare(dry.sr);
    s.process(y[0].data(), y.size() > 1 ? y[1].data() : nullptr, static_cast<int>(y[0].size()), {true, k.density, k.size, k.spread, k.mix, 1});
    return y;
}
bool equals(const Rig& r, const Audio& y) { return r.out[0] == y[0] && (y.size() < 2 || r.out[1] == y[1]); }
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        juce::StringArray wrong;
        const float def[5] = {0, 20, 120, 50, 35};
        int highest = 0;
        const int first = p.getAPVTS().getParameter(kIds[0])->getParameterIndex();
        for (int i = 0; i < first + 5; ++i) {
            auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
            const int k = i - first;
            if (k < 0) { highest = std::max(highest, prm->getVersionHint()); continue; }
            if (prm->paramID != kIds[k] || prm->getVersionHint() != 16 || highest != 16 || std::abs(prm->convertFrom0to1(prm->getDefaultValue()) - def[k]) > 0.01f) wrong.add(prm->paramID);
        }
        check(wrong.isEmpty(), "P1 five parameters in one run, version hint 16, none before them has a higher one, off by default", wrong.joinIntoString(" "));
    }

    { // ---------------- the stage, in its place
        struct Format { const char* name; double sr; int prepared, block; bool mono; };
        const Format formats[] = {{"48 kHz block 512", 48000, 512, 512, false}, {"44.1 kHz block 64", 44100, 64, 64, false},
                                  {"96 kHz block 4096", 96000, 4096, 4096, false}, {"48 kHz uneven", 48000, 512, 0, false},
                                  {"48 kHz uneven mono", 48000, 256, 0, true}, {"48 kHz block 1", 48000, 1, 1, false}};
        const Knobs sets[] = {{}, {80, 300, 100, 100}, {3, 40, 0, 50}, {12.3f, 77, 13, 64}};
        for (const auto& f : formats) {
            juce::StringArray wrong;
            int cases = 0;
            for (const auto& k : sets) {
                const bool whole = cases++ % 2 == 1;
                const int total = f.block == 1 ? 40000 : static_cast<int>(f.sr * 1.5);
                auto rig = [&](int kind) { // 0: never touched, 1: knobs moved, off, 2: on
                    auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) { if (whole) full(p); if (kind > 0) turn(p, k, kind == 2); }, f.sr, f.prepared, f.mono, !whole);
                    r->render(total, f.block);
                    return r;
                };
                auto never = rig(0), off = rig(1), on = rig(2);
                const auto name = juce::String(cases);
                if (!same(*never, *off)) wrong.add(name + " off is heard");
                if (!equals(*on, cloudBehind(*off, k)) || same(*on, *off)) wrong.add(name + " is not the stage");
                if (on->p.getLatencySamples() != off->p.getLatencySamples()) wrong.add(name + " latency");
            }
            check(wrong.isEmpty(), juce::String("C1 on = the stage, off = nothing, bit for bit, ") + f.name, wrong.joinIntoString("; "));
        }
        auto rig = [&](bool cloud, bool glitch, bool radio, bool postFx) {
            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                full(p);
                set(p, P::kPostFxSecOn, postFx ? 1.0f : 0.0f);
                set(p, P::kGlitchBypass, glitch ? 0.0f : 1.0f);
                set(p, P::kRadioBypass, radio ? 0.0f : 1.0f);
                turn(p, {}, cloud);
            }, 48000.0, 512, false, false);
            r->render(48000, 512);
            return r;
        };
        auto all = rig(true, true, true, true), before = rig(false, true, false, true);
        Audio y{before->out[0], before->out[1]};
        buzzrig::RadioLoFi radio;
        radio.prepare(48000.0);
        const auto rp = all->p.readRadioParameters();
        radio.setParameters(rp);
        radio.reset();
        for (size_t at = 0; at < 48000; at += 512) {
            radio.setParameters(rp);
            radio.process(y[0].data() + at, y[1].data() + at, static_cast<int>(std::min<size_t>(512, 48000 - at)));
        }
        GrainCloudStage behind;
        behind.prepare(48000.0);
        const Knobs k{};
        behind.process(y[0].data(), y[1].data(), 48000, {true, k.density, k.size, k.spread, k.mix, 1});
        check(equals(*all, y) && all->out[0] != all->out[1], "C2 Glitch -> Radio -> Grain Cloud, bit for bit; wide behind the MONO of Radio");
        auto on = rig(true, false, false, false), off = rig(false, false, false, false);
        check(equals(*on, cloudBehind(*off, {})) && !same(*on, *off), "C3 the POST-FX switch does not touch it");
    }

    { // ---------------- switching and turning on a held note
        const struct { const char* id; float a, b; const char* name; } moves[] = {
            {P::kCloudOn, 1, 0, "on / off"}, {P::kCloudMix, 100, 0, "Mix"}, {P::kCloudDensity, 1, 80, "Density"},
            {P::kCloudSize, 20, 300, "Size"}, {P::kCloudSpread, 0, 100, "Spread"}};
        for (const auto& m : moves) {
            double worst = 0.0;
            for (int phase = 0; phase < 6; ++phase) {
                Rig r([&](BuzzRigProcessor& p) { turn(p, {}, true); set(p, m.id, m.a); }, 48000.0, 64);
                r.held = true;
                r.render(96000 + 17 * phase, 64);
                const size_t a = r.out[0].size();
                set(r.p, m.id, m.b);
                r.render(96000, 64);
                const size_t b = r.out[0].size();
                set(r.p, m.id, m.a);
                r.render(24000, 64);
                set(r.p, m.id, m.b);
                r.render(320, 64); // back in the middle of the fade
                set(r.p, m.id, m.a);
                r.render(48000, 64);
                const auto& y = r.out[0];
                worst = std::max(worst, maxStep(y, a, y.size()) / std::max(maxStep(y, a - 72000, a), maxStep(y, b - 72000, b)));
            }
            check(worst <= 1.25, juce::String("S1 no click: ") + m.name, juce::String(worst, 3) + " x steady");
        }

        Rig cc([](BuzzRigProcessor& p) { turn(p, {}, true); p.getMidiLearn().set(20, P::kCloudMix); p.getMidiLearn().set(21, P::kCloudOn); }, 48000.0, 64);
        cc.held = true;
        cc.render(96000, 64);
        for (int i = 0; i < 400; ++i) { // MIDI Learn: Mix swept, the switch pressed now and then
            cc.midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, (i * 9) % 254 < 127 ? (i * 9) % 254 : 253 - (i * 9) % 254), 0);
            if (i % 50 == 0) cc.midi.addEvent(juce::MidiMessage::controllerEvent(1, 21, i % 100 == 0 ? 0 : 127), 0);
            cc.render(320, 64);
        }
        const double steady = maxStep(cc.out[0], 24000, 96000), moved = maxStep(cc.out[0], 96000, cc.out[0].size());
        cc.midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 127), 0);
        cc.midi.addEvent(juce::MidiMessage::controllerEvent(1, 21, 127), 0);
        cc.render(512, 64);
        const auto heard = cc.p.readCloudParameters();
        cc.p.performHousekeeping();
        check(heard.on && heard.mix == 100.0f && moved <= 1.25 * steady, "S2 MIDI Learn: a CC turns Mix and the switch, without clicks", juce::String(moved / steady, 3) + " x steady");
    }

    { // ---------------- old sound
        juce::StringArray wrong;
        const Knobs k{80, 300, 100, 100};
        const auto cloudy = [&](BuzzRigProcessor& p) { turn(p, k, true); };
        {
            Rig r(cloudy);
            r.render(48000, 512);
            set(r.p, P::kCloudOn, 0.0f);
            r.silent = true;
            r.render(24000, 512);
            const size_t from = r.out[0].size();
            set(r.p, P::kCloudOn, 1.0f);
            r.render(72000, 512);
            if (peak(r.out[0], from) > 1.0e-6f) wrong.add("off and on " + juce::String(peak(r.out[0], from)));
        }
        {
            Rig r(cloudy);
            r.render(48000, 512);
            set(r.p, P::kTunerMute, 1.0f);
            r.silent = true;
            r.render(24000, 512);
            const size_t from = r.out[0].size();
            set(r.p, P::kTunerMute, 0.0f);
            r.render(72000, 512);
            if (peak(r.out[0], from) > 1.0e-6f) wrong.add("tuner mute " + juce::String(peak(r.out[0], from)));
        }
        {
            Rig r(cloudy);
            const auto change = [&](int side) {
                r.p.selectAbSide(side);
                for (int i = 0; i < 300 && (r.p.getAbStatus().busy || i < 100); ++i) { r.run(512); r.p.performHousekeeping(); }
                return r.p.getAbStatus().active == side && !r.p.getAbStatus().busy;
            };
            const bool there = change(1); // a copy
            set(r.p, P::kCloudDensity, 60.0f); // now the sides differ
            r.render(48000, 512);
            r.silent = true;
            r.p.selectAbSide(0);
            int blocks = 0;
            for (; blocks < 60 && (r.p.getAbStatus().busy || blocks < 4); ++blocks) { r.run(512); r.p.performHousekeeping(); }
            const size_t from = r.out[0].size();
            r.render(48000, 512);
            if (!there || r.p.getAbStatus().active != 0 || peak(r.out[0], from) > 1.0e-6f) wrong.add("other side " + juce::String(peak(r.out[0], from)) + " after " + juce::String(blocks) + " blocks");
        }
        {
            Rig used(cloudy), fresh(cloudy);
            used.render(48000, 512);
            used.p.releaseResources();
            used.start(512);
            for (auto& ch : used.out) ch.clear();
            used.pos = 0;
            for (Rig* q : {&used, &fresh}) q->render(48000, 512);
            if (!same(used, fresh)) wrong.add("a new start is not a new instance");
        }
        check(wrong.isEmpty(), "S3 nothing old after off, tuner mute, the other side of the rig and a new start", wrong.joinIntoString("; "));
        Rig r(cloudy);
        r.render(96000, 512);
        const size_t stop = r.out[0].size();
        r.silent = true;
        r.render(static_cast<int>(GrainCloudStage::tailSeconds() * 48000.0) + 4096, 512);
        check(peak(r.out[0], stop) > 1.0e-3f && peak(r.out[0], r.out[0].size() - 2048) < 1.0e-6f && r.p.getTailLengthSeconds() >= GrainCloudStage::tailSeconds(), "S4 it rings on after the input and is silent after its tail");
    }

    { // ---------------- state, programs, sides of the rig
        BuzzRigProcessor a, b;
        const Knobs k{33.3f, 222, 11, 77};
        turn(a, k, true);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        const auto got = b.readCloudParameters();
        check(got.on && got.density == 33.3f && got.sizeMs == 222.0f && got.spread == 11.0f && got.mix == 77.0f && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("cloud_")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor plain;
        bool defaults = true;
        for (auto* id : kIds) defaults = defaults && std::abs(get(b, id) - get(plain, id)) < 1.0e-3f;
        check(removed == 5 && defaults && get(b, P::kCloudOn) == 0.0f, "Z2 an old project over an instance with the cloud on: off, defaults");
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            turn(a, k, true);
            a.setCurrentProgram(i);
            const float wantCloud = (i == 31) ? 1.0f : 0.0f; // 24-bank: Frozen Cloud Pad
            off = off && get(a, P::kCloudOn) == wantCloud && !a.getProgramStatus().modified;
        }
        check(off, "Z3 factory programs match expected Cloud state (31 enabled) and are unmodified");
        BuzzRigProcessor p;
        p.selectAbSide(1); // B starts as a copy of A
        turn(p, k, true);
        p.selectAbSide(0);
        const bool onA = p.getAbStatus().active == 0 && get(p, P::kCloudOn) == 0.0f && std::abs(get(p, P::kCloudSize) - 120.0f) < 0.01f;
        p.selectAbSide(1);
        check(onA && get(p, P::kCloudOn) == 1.0f && std::abs(get(p, P::kCloudSize) - 222.0f) < 0.01f, "Z4 it belongs to a side of the rig");
    }

    { // ---------------- real time under wild automation
        Rig r({}, 48000.0, 512, false, false);
        r.render(4800, 512);
        g_allocs = 0;
        juce::Random random(3);
        for (int i = 0; i < 800; ++i) {
            for (int k = 1; k < 5; ++k) if (random.nextInt(4) == 0) r.p.getAPVTS().getParameter(kIds[k])->setValueNotifyingHost(random.nextFloat());
            set(r.p, P::kCloudOn, i % 50 < 40 ? 1.0f : 0.0f);
            set(r.p, P::kTunerMute, i % 110 > 100 ? 1.0f : 0.0f);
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
