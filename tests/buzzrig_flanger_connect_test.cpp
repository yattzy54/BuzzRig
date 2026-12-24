// buzzrig_flanger_connect_test — v3 card 25-flanger: FlangerStage inside the real BuzzRigProcessor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * on: the output is Chorus(FlangerStage(output of the same rig without it)), bit for bit, Phaser in front: 44.1 / 48 / 96 kHz,
//     blocks 1 / 64 / 512 / 4096 / uneven, mono and stereo; latency unchanged;
//   * off (other values set), and MOD off: bit-identical to a rig that never heard of it;
//   * switching (its button, MOD, a jump of each knob) on a held note: largest step <= 1.25 x the larger steady one;
//   * nothing old after a pause of the section; the state survives, an old project and every program switch it off;
//   * no operator new in processBlock.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/FlangerStage.h"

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
using buzzrig::FlangerStage;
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
            for (auto* id : {P::kOdOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn}) set(p, id, 0.0f);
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


struct Knobs { float rate = 0.3f, depth = 60, feedback = 40, mix = 70; };
void turn(BuzzRigProcessor& p, const Knobs& k) {
    set(p, P::kFlangerRate, k.rate);
    set(p, P::kFlangerDepth, k.depth);
    set(p, P::kFlangerFeedback, k.feedback);
    set(p, P::kFlangerMix, k.mix);
}
void flangerOn(BuzzRigProcessor& p, const Knobs& k = {}) {
    turn(p, k);
    set(p, P::kFlangerOn, 1.0f);
}
constexpr const char* kIds[] = {P::kFlangerOn, P::kFlangerRate, P::kFlangerDepth, P::kFlangerFeedback, P::kFlangerMix};
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        juce::StringArray own, wrong;
        const int first = p.getAPVTS().getParameter(kIds[0])->getParameterIndex();
        for (int i = 0; i < all.size(); ++i) {
            auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
            if (i >= first && i < first + 5) own.add(prm->paramID);
            if (i < first ? prm->getVersionHint() >= 16 : i < first + 5 && prm->getVersionHint() != 16) wrong.add(prm->paramID);
        }
        check(own.joinIntoString(" ") == "flanger_on flanger_rate flanger_depth flanger_feedback flanger_mix" && wrong.isEmpty() && get(p, P::kFlangerOn) == 0.0f,
              "P1 five parameters in one run, version hint 16 behind every older one, off by default", wrong.joinIntoString(" "));
    }

    struct Format { const char* name; double sr; int prepared, block; bool mono; };
    const Format formats[] = {{"48 kHz block 512", 48000, 512, 512, false}, {"44.1 kHz block 64", 44100, 64, 64, false}, {"96 kHz block 4096", 96000, 4096, 4096, false},
                              {"48 kHz uneven", 48000, 512, 0, false}, {"48 kHz uneven mono", 48000, 256, 0, true}, {"48 kHz block 1", 48000, 1, 1, false}};
    for (const auto& f : formats) {
        juce::StringArray wrong, off;
        for (const auto& k : {Knobs{}, Knobs{0.05f, 100, 100, 100}, Knobs{5, 0, 0, 50}})
            for (const bool around : {false, true}) { // Phaser in front and Chorus behind
                auto rig = [&](int mode, bool chorus) { // 0: never heard of it, 1: on, 2: off with the knobs moved, 3: on, MOD off
                    auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                        if (around) { set(p, P::kPhsrOn, 1.0f); set(p, P::kPhsrFb, 6.0f); }
                        if (chorus) { set(p, P::kChrOn, 1.0f); set(p, P::kChrFb, 5.0f); }
                        if (mode == 1 || mode == 3) flangerOn(p, k);
                        if (mode == 2) turn(p, k);
                        if (mode >= 3) set(p, P::kSecModOn, 0.0f); // 4: MOD off without it
                    }, f.sr, f.prepared, f.mono);
                    r->render(f.block == 1 ? 6000 : static_cast<int>(0.8 * f.sr), f.block);
                    return r;
                };
                auto on = rig(1, around), dry = rig(0, false), plain = rig(0, around), idle = rig(2, around);
                auto y = std::array{dry->out[0], dry->out[1]};
                FlangerStage st;
                buzzrig::ChorusPedal chorus;
                st.prepare(f.sr);
                chorus.prepare(f.sr);
                const auto params = FlangerStage::snapshot([&](const char* id) { return get(on->p, id); });
                size_t at = 0;
                for (int m : on->sizes) {
                    // the processor cuts a long host block into prepared ones; the stage does not care, the pedal neither
                    float* io[2] = {y[0].data() + at, y[1].empty() ? nullptr : y[1].data() + at};
                    st.process(io[0], io[1], m, params);
                    juce::AudioBuffer<float> view(io, f.mono ? 1 : 2, m);
                    if (around) chorus.process(view, true, get(on->p, P::kChrRate), get(on->p, P::kChrDepth) * 0.1f, get(on->p, P::kChrFb) * 0.070f, get(on->p, P::kChrMix) * 0.1f);
                    at += static_cast<size_t>(m);
                }
                const auto tag = juce::String(k.feedback) + (around ? "+" : "");
                if (on->out[0] != y[0] || on->out[1] != y[1] || same(*on, *plain)) wrong.add(tag);
                if (on->p.getLatencySamples() != plain->p.getLatencySamples()) wrong.add(tag + " latency");
                if (!same(*idle, *plain) || !same(*rig(3, around), *rig(4, around))) off.add(tag);
            }
        check(wrong.isEmpty(), juce::String("C1 Phaser -> Flanger -> Chorus, bit for bit, ") + f.name, wrong.joinIntoString(" "));
        check(off.isEmpty(), juce::String("C2 off, and MOD off: as without it, ") + f.name, off.joinIntoString(" "));
    }

    { // ---------------- switching on a held note
        const struct { const char* id; float a, b; } switches[] = {{P::kFlangerOn, 1, 0}, {P::kSecModOn, 1, 0}, {P::kFlangerFeedback, 0, 100},
                                                                   {P::kFlangerMix, 100, 0}, {P::kFlangerDepth, 0, 100}, {P::kFlangerRate, 0.05f, 5}};
        for (const auto& s : switches) {
            double worst = 0.0;
            for (int phase = 0; phase < 4; ++phase) {
                auto rig = [&](float v) {
                    auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) { flangerOn(p, {0.3f, 60, 100, 100}); set(p, s.id, v); }, 48000.0, 64);
                    r->input = Input::Held;
                    return r;
                };
                const int first = 24000 + 17 * phase, total = 48000 * 4;
                double steady = 0.0;
                for (float v : {s.a, s.b}) {
                    auto r = rig(v);
                    r->render(total, 512);
                    steady = std::max(steady, maxStep(r->out[0], 12000, r->out[0].size()));
                }
                auto r = rig(s.a);
                r->render(first, 64);
                set(r->p, s.id, s.b);
                r->render(48000, 64);
                set(r->p, s.id, s.a);
                r->render(48000, 64);
                set(r->p, s.id, s.b);
                r->render(320, 64); // back in the middle of the fade
                set(r->p, s.id, s.a);
                r->render(48000, 64);
                worst = std::max(worst, maxStep(r->out[0], static_cast<size_t>(first), r->out[0].size()) / steady);
            }
            check(worst <= 1.25, juce::String("S1 no click: ") + s.id, juce::String(worst, 3) + " x steady");
        }
        juce::StringArray old;
        for (const char* id : {P::kSecModOn, P::kPreFxSecOn, P::kFlangerOn}) {
            Rig r([](BuzzRigProcessor& p) { flangerOn(p, {0.05f, 100, 100, 100}); });
            r.input = Input::Held;
            r.render(24000 - 64, 512);
            set(r.p, id, 0.0f);
            r.render(2048, 512);
            r.input = Input::Silence;
            r.render(24000, 512);
            const size_t from = r.out[0].size();
            set(r.p, id, 1.0f);
            r.render(24000, 512);
            if (peak(r.out[0], from) >= 1.0e-6f) old.add(juce::String(id) + " " + juce::String(peak(r.out[0], from)));
        }
        check(old.isEmpty(), "S2 nothing old when it returns on silence", old.joinIntoString(" "));

        const Setup on = [](BuzzRigProcessor& p) { flangerOn(p); };
        Rig used(on), fresh(on);
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* q : {&used, &fresh}) q->render(24000, 512);
        check(same(used, fresh), "S3 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- state, programs, sides of the rig
        BuzzRigProcessor a, b;
        flangerOn(a, {1.25f, 33, 71, 44});
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(get(b, P::kFlangerOn) == 1.0f && std::abs(get(b, P::kFlangerRate) - 1.25f) < 1e-4f && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("flanger_")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor plain;
        bool defaults = true;
        for (auto* id : kIds) defaults = defaults && std::abs(get(b, id) - get(plain, id)) < 1.0e-4f;
        check(removed == 5 && defaults, "Z2 an old project over an instance with the Flanger on: off, defaults", juce::String(removed));
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kFlangerOn, 1.0f);
            a.setCurrentProgram(i);
            off = off && get(a, P::kFlangerOn) == 0.0f;
        }
        check(off, "Z3 every factory program switches it off", juce::String(a.getNumPrograms()));
        BuzzRigProcessor p;
        p.selectAbSide(1); // B starts as a copy of A
        flangerOn(p, {1.25f, 33, 71, 44});
        p.selectAbSide(0);
        const bool onA = p.getAbStatus().active == 0 && get(p, P::kFlangerOn) == 0.0f && get(p, P::kFlangerDepth) == 60.0f;
        p.selectAbSide(1);
        check(onA && get(p, P::kFlangerOn) == 1.0f && get(p, P::kFlangerDepth) == 33.0f, "Z4 the Flanger belongs to a side of the rig");
    }

    { // ---------------- real time, wild automation
        Rig r({}, 48000.0, 512, false, false);
        r.render(4800, 512);
        g_allocs = 0;
        juce::Random random(3);
        for (int b = 0; b < 800; ++b) {
            for (auto* id : kIds) if (random.nextInt(4) == 0) r.p.getAPVTS().getParameter(id)->setValueNotifyingHost(random.nextFloat());
            set(r.p, P::kSecModOn, b % 60 < 45 ? 1.0f : 0.0f);
            set(r.p, P::kPreFxSecOn, b % 170 < 160 ? 1.0f : 0.0f);
            set(r.p, P::kTunerMute, b % 110 > 100 ? 1.0f : 0.0f);
            r.run(b == 250 ? 30000 : b % 5 ? 64 : 900);
        }
        bool finite = true;
        for (const auto& ch : r.out)
            for (float v : ch) finite = finite && std::isfinite(v);
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
