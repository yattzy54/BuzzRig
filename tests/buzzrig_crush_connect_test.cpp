// buzzrig_crush_connect_test — v3 card 26-crush: the Bitcrusher inside the real BuzzRigProcessor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * the four parameters stand in one run, version hint 16, off by default;
//   * on: the output is BitcrusherStage on the output of the same rig without it, bit for bit (44.1 / 48 / 96 kHz, blocks 1 / 64 /
//     512 / 4096 / uneven, mono and stereo); off with the knobs moved: the rig that never heard of it; latency never changes;
//   * place: behind Glitch, in front of Radio, whatever the POST-FX switch says;
//   * on / off, Bits, Rate, Mix on a held note: largest step <= 1.25 x the largest steady one of the settings passed;
//   * save, load, save identical; an old project switches it off; programs 1..18 leave it off; it belongs to a side of the rig;
//   * a learned CC moves it; no operator new in processBlock.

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

enum class Input { Notes, Noise, Held, Silence };
using Setup = std::function<void(BuzzRigProcessor&)>;
struct Rig {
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
    }
    float sample(long long i, int c) {
        if (input == Input::Silence) return 0.0f;
        if (input == Input::Noise) return 0.2f * (random.nextFloat() * 2.0f - 1.0f);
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
        sizes.push_back(n);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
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


const char* const kIds[4] = {P::kCrushOn, P::kCrushBits, P::kCrushRate, P::kCrushMix};
void crushOn(BuzzRigProcessor& p, float bits, float rate, float mix, bool on = true) {
    const float v[4] = {on ? 1.0f : 0.0f, bits, rate, mix};
    for (int i = 0; i < 4; ++i) set(p, kIds[i], v[i]);
}
// The effect itself on the output of `dry`, block by block.
std::vector<std::vector<float>> stageOn(const Rig& dry, const buzzrig::BitcrusherStage::Params& k) {
    std::vector<std::vector<float>> y{dry.out[0]};
    if (!dry.out[1].empty()) y.push_back(dry.out[1]);
    buzzrig::BitcrusherStage s;
    s.prepare(dry.sr);
    size_t at = 0;
    for (int m : dry.sizes) {
        s.process(y[0].data() + at, y.size() > 1 ? y[1].data() + at : nullptr, m, k);
        at += static_cast<size_t>(m);
    }
    return y;
}
bool equals(const Rig& r, const std::vector<std::vector<float>>& y) { return r.out[0] == y[0] && (y.size() < 2 || r.out[1] == y[1]); }
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    {
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        juce::StringArray wrong;
        for (int i = 0; i < 4; ++i) {
            auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[p.getAPVTS().getParameter(kIds[0])->getParameterIndex() + i]);
            if (prm->paramID != kIds[i] || prm->getVersionHint() != 16 || !prm->getName(99).startsWith("CRUSH ")) wrong.add(prm->paramID);
        }
        check(wrong.isEmpty() && get(p, P::kCrushOn) == 0.0f, "P1 the four parameters stand in one run, version hint 16, off by default", wrong.joinIntoString(" "));
    }

    const Setup full = [](BuzzRigProcessor& p) {
        for (auto* id : {P::kTremOn, P::kDlyOn, P::kRevOn, P::kShimmerOn}) set(p, id, 1.0f);
        set(p, P::kAmpOutput, -18.0f);
    };
    struct Format { const char* name; double sr; int prepared, block; bool mono; };
    const Format formats[] = {{"48 kHz block 512", 48000, 512, 512, false}, {"44.1 kHz block 64", 44100, 64, 64, false},
                              {"96 kHz block 4096", 96000, 4096, 4096, false}, {"48 kHz uneven", 48000, 512, 0, false},
                              {"48 kHz uneven mono", 48000, 256, 0, true}, {"48 kHz block 1", 48000, 1, 1, false}};
    for (const auto& f : formats) {
        juce::StringArray wrong;
        for (const bool whole : {false, true}) {
            const int total = f.block == 1 ? 6000 : static_cast<int>(0.4 * f.sr);
            auto rig = [&](const Setup& more) {
                auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) { if (whole) full(p); if (more) more(p); }, f.sr, f.prepared, f.mono, !whole);
                r->render(total, f.block);
                return r;
            };
            auto plain = rig({});
            auto off = rig([](BuzzRigProcessor& p) { crushOn(p, 4.5f, 900.0f, 70.0f, false); });
            if (!same(*plain, *off)) wrong.add("off changes the sound");
            for (const auto& [bits, rate, mix] : {std::tuple{8.0f, 12000.0f, 100.0f}, std::tuple{5.3f, 3000.0f, 64.0f}}) {
                auto on = rig([&, b = bits, r = rate, m = mix](BuzzRigProcessor& p) { crushOn(p, b, r, m); });
                const juce::String name = juce::String(whole ? "whole rig " : "bare ") + juce::String(bits);
                if (!equals(*on, stageOn(*plain, {true, bits, rate, mix})) || same(*on, *plain) || peak(on->out[0]) > 0.85f) wrong.add(name + " peak " + juce::String(peak(on->out[0])));
                if (on->p.getLatencySamples() != plain->p.getLatencySamples()) wrong.add(name + " latency");
            }
        }
        check(wrong.isEmpty(), juce::String("C1 on = the stage, off = untouched, bit for bit, ") + f.name, wrong.joinIntoString("; "));
    }

    { // ---------------- place in the chain
        auto rig = [&](bool crush, bool radio, bool postFx) {
            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                full(p);
                set(p, P::kPostFxSecOn, postFx ? 1.0f : 0.0f);
                set(p, P::kEqSecOn, 0.0f);
                set(p, P::kGlitchBypass, 0.0f);
                if (crush) crushOn(p, 5.0f, 4000.0f, 100.0f);
                if (radio) set(p, P::kRadioBypass, 0.0f);
            }, 48000.0, 512, false, false);
            r->render(48000, 512);
            return r;
        };
        auto all = rig(true, true, true), before = rig(false, false, true);
        auto y = stageOn(*before, {true, 5.0f, 4000.0f, 100.0f});
        buzzrig::RadioLoFi radio;
        radio.prepare(48000.0);
        const auto rp = all->p.readRadioParameters();
        radio.setParameters(rp);
        radio.reset();
        for (size_t at = 0; at < 48000; at += 512) {
            radio.setParameters(rp);
            radio.process(y[0].data() + at, y[1].data() + at, static_cast<int>(std::min<size_t>(512, 48000 - at)));
        }
        check(equals(*all, y), "C2 Glitch -> Bitcrusher -> Radio, bit for bit");
        auto on = rig(true, false, false), off = rig(false, false, false);
        check(equals(*on, stageOn(*off, {true, 5.0f, 4000.0f, 100.0f})) && !same(*on, *off), "C3 the POST-FX switch does not touch it");
    }

    { // ---------------- switching on a held note
        const struct { const char* id; float a, b; const char* name; } switches[] = {
            {P::kCrushOn, 1, 0, "on / off"}, {P::kCrushBits, 16, 4, "Bits 16 to 4"}, {P::kCrushRate, 48000, 500, "Rate 48000 to 500"}, {P::kCrushMix, 100, 0, "Mix 100 to 0"}};
        for (const auto& s : switches) {
            double worst = 0.0, limit = 0.0;
            auto rig = [&](float v, int phase) {
                auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) { crushOn(p, 6.0f, 6000.0f, 100.0f); set(p, s.id, v); }, 48000.0, 64);
                r->input = Input::Held;
                r->render(14400 + 17 * phase, 64);
                return r;
            };
            // Bits: every step of the knob. The largest step of a held note jumps with Bits, 4.1 has half as much again as 4.0.
            const int points = juce::String(s.id) == P::kCrushBits ? 120 : 8;
            for (int k = 0; k <= points; ++k) {
                const float t = static_cast<float>(k) / static_cast<float>(points);
                const auto r = rig(juce::String(s.id) == P::kCrushRate ? s.a * std::pow(s.b / s.a, t) : s.a + t * (s.b - s.a), 0);
                limit = std::max(limit, maxStep(r->out[0], 4800, r->out[0].size()));
            }
            for (int phase = 0; phase < 6; ++phase) {
                auto r = rig(s.a, phase);
                const size_t from = r->out[0].size();
                for (const float v : {s.b, s.a, s.b}) { set(r->p, s.id, v); r->render(v == s.a ? 320 : 9600, 64); } // back in the middle of the fade
                worst = std::max(worst, maxStep(r->out[0], from, r->out[0].size()) / limit);
            }
            check(worst <= 1.25, juce::String("S1 no click: ") + s.name, juce::String(worst, 3) + " x steady");
        }
        const Setup on = [](BuzzRigProcessor& p) { crushOn(p, 5.0f, 3000.0f, 80.0f); };
        Rig used(on), fresh(on);
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* q : {&used, &fresh}) q->render(24000, 512);
        check(same(used, fresh), "S2 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- state, programs, sides, MIDI
        BuzzRigProcessor a, b;
        crushOn(a, 5.3f, 2345.0f, 44.0f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        const auto read = b.readCrushParameters();
        check(read.on && read.bits == 5.3f && read.rateHz == 2345.0f && read.mix == 44.0f && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("crush_")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        const auto d = b.readCrushParameters();
        check(removed == 4 && !d.on && d.bits == 8.0f && d.rateHz == 12000.0f && d.mix == 100.0f, "Z2 an old project over an instance with it on: off, defaults");
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            crushOn(a, 4.0f, 500.0f, 10.0f);
            a.setCurrentProgram(i);
            const auto r = a.readCrushParameters();
            const bool wantOn = (i == 30); // 24-bank: Lo-Fi Bitcrush Tape
            off = off && (r.on == wantOn) && (wantOn || r.bits == 8.0f);
        }
        check(off && a.getNumPrograms() == 34, "Z3 factory programs match expected Crush state (30 enabled)");
        BuzzRigProcessor p;
        p.selectAbSide(1);
        crushOn(p, 4.4f, 2000.0f, 90.0f);
        p.selectAbSide(0);
        const bool onA = !p.readCrushParameters().on && p.readCrushParameters().bits == 8.0f;
        p.selectAbSide(1);
        check(onA && p.readCrushParameters().on && p.readCrushParameters().bits == 4.4f, "Z4 it belongs to a side of the rig");

        Rig r([](BuzzRigProcessor& q) { crushOn(q, 16.0f, 48000.0f, 100.0f); });
        r.p.getMidiLearn().set(20, P::kCrushBits);
        r.render(4800, 512);
        juce::AudioBuffer<float> buf(2, 512);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 0), 0);
        r.p.processBlock(buf, midi);
        r.p.performHousekeeping();
        check(r.p.readCrushParameters().bits == 4.0f && get(r.p, P::kCrushRate) > 47999.0f, "Z5 a learned CC moves BITS only");
    }

    { // ---------------- real time, wild automation
        Rig r({}, 48000.0, 512, false, false);
        r.render(4800, 512);
        g_allocs = 0;
        juce::Random random(3);
        for (int b = 0; b < 800; ++b) {
            for (auto* id : kIds) if (random.nextInt(4) == 0) r.p.getAPVTS().getParameter(id)->setValueNotifyingHost(random.nextFloat());
            set(r.p, P::kCrushOn, b % 50 < 40 ? 1.0f : 0.0f);
            set(r.p, P::kTunerMute, b % 110 > 100 ? 1.0f : 0.0f);
            r.run(b == 250 ? 30000 : b % 5 ? 64 : 900);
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
