// buzzrig_pre_eq_connect_test — v3 card 10-eq-connect: the PreEq core inside the real BuzzRigProcessor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * off (other values set) and flat: bit-identical to a rig without it;
//   * 10-eq-bypass, R55: a new project follows its own button only, the switches of MOD and of the pair change nothing of it;
//     a state without preEqLaw="own" keeps the link: off with MOD, by either switch, bit-identical to a rig without it;
//   * on: output = core(output of the same rig without it), bit for bit, also with Phaser and Chorus on, i.e. it is the last
//     stage of the section; the values of each block are used, so automation is included;
//   * switching (its button, in an old project the MOD switch) and moving a band: largest sample step <= 1.25 x the larger steady one;
//   * nothing old is heard after a pause; latency unchanged; no operator new in processBlock.
// The place before the Amp is checked by iterations/10-eq-connect/check.py.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/PreEq.h"

#include <CoreFoundation/CoreFoundation.h>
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
using buzzrig::PreEq;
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
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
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
std::unique_ptr<juce::XmlElement> xmlOf(BuzzRigProcessor& p) {
    const auto m = stateOf(p);
    return juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
constexpr const char* kLaw = "preEqLaw"; // absent = before 10-eq-bypass
juce::String lawOf(BuzzRigProcessor& p) { return xmlOf(p)->getStringAttribute(kLaw); }
void makeOld(BuzzRigProcessor& p) { // the same rig, saved by an older build
    auto xml = xmlOf(p);
    xml->removeAttribute(kLaw);
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(*xml, m);
    p.setStateInformation(m.getData(), static_cast<int>(m.getSize()));
}
bool settle(BuzzRigProcessor& p) { // a change of side, without audio
    const auto t0 = juce::Time::getMillisecondCounter();
    while (p.getAbStatus().busy) {
        if (juce::Time::getMillisecondCounter() - t0 > 20000u) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
        p.performHousekeeping();
    }
    return true;
}

constexpr const char* kIds[] = {P::kPreEqOn, "preEq1Freq", "preEq1Q", "preEq1Gain", "preEq2Freq", "preEq2Q", "preEq2Gain",
                                "preEq3Freq", "preEq3Q", "preEq3Gain"};
void bands(BuzzRigProcessor& p, std::array<PreEq::Band, 3> b) {
    for (int i = 0; i < 3; ++i) {
        set(p, P::kPreEqFreq[i], b[static_cast<size_t>(i)].freqHz);
        set(p, P::kPreEqQ[i], b[static_cast<size_t>(i)].q);
        set(p, P::kPreEqGain[i], b[static_cast<size_t>(i)].gainDb);
    }
}
const std::array<PreEq::Band, 3> kLoud = {{{120.0f, 0.7f, 6.0f}, {900.0f, 3.0f, -11.0f}, {5200.0f, 1.4f, 9.0f}}};
const std::array<PreEq::Band, 3> kFlat = {{{90.0f, 5.0f, 0.0f}, {700.0f, 0.4f, 0.0f}, {9000.0f, 7.0f, 0.0f}}};

struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out[2];
    std::vector<int> sizes;
    std::vector<PreEq::Parameters> used;
    std::function<float(long long, int)> in;

    Rig(double rate = 48000.0, int block = 512, bool mono = false, bool old = false) : sr(rate) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        for (auto* id : {P::kPitchSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kDoublerOn, P::kOdOn})
            set(p, id, 0.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        in = [rate](long long i, int c) {
            const double t = static_cast<double>(i % 9000) / rate;
            return static_cast<float>(0.15 * std::exp(-t * 5.0) * (std::sin((c ? 770.0 : 740.0) * t) + 0.5 * std::sin(5600.0 * t) + 0.3 * std::sin(33000.0 * t)));
        };
        if (old) makeOld(p);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i) buf.setSample(c, i, in(pos + i, c));
        sizes.push_back(n);
        PreEq::Parameters e;
        for (int i = 0; i < 3; ++i) e.band[i] = {get(p, P::kPreEqFreq[i]), get(p, P::kPreEqQ[i]), std::abs(get(p, P::kPreEqGain[i])) < 0.01f ? 0.0f : get(p, P::kPreEqGain[i])};
        used.push_back(e);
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
bool equalsCore(const Rig& on, const Rig& off) {
    PreEq core;
    auto l = off.out[0], r = off.out[1];
    size_t at = 0;
    for (size_t b = 0; b < on.sizes.size(); ++b) {
        core.setParameters(on.used[b]);
        if (b == 0) core.prepare(on.sr);
        float* io[2] = {l.data() + at, r.empty() ? nullptr : r.data() + at};
        core.process(io, r.empty() ? 1 : 2, on.sizes[b]);
        at += static_cast<size_t>(on.sizes[b]);
    }
    return l == on.out[0] && r == on.out[1];
}
double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        auto idAt = [&](int i) { auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); return w ? w->paramID : juce::String(); };
        int first = 0;
        while (first < all.size() && idAt(first) != kIds[0]) ++first;
        bool ok = first + 10 <= all.size() && idAt(first - 1) == P::kLimCeiling;
        for (int i = 0; ok && i < 10; ++i) ok = idAt(first + i) == kIds[i] && all[first + i]->getVersionHint() == 7;
        check(ok, "P1 ten ids in card order after the limiter, version hint 7");
        const float freq[] = {200.0f, 1500.0f, 4500.0f};
        bool def = get(p, P::kPreEqOn) == 0.0f, range = true;
        for (int i = 0; i < 3; ++i) {
            def = def && std::abs(get(p, P::kPreEqFreq[i]) - freq[i]) < 0.01f && std::abs(get(p, P::kPreEqQ[i]) - 1.0f) < 1.0e-4f && std::abs(get(p, P::kPreEqGain[i])) < 1.0e-6f;
            const auto f = p.getAPVTS().getParameterRange(P::kPreEqFreq[i]), q = p.getAPVTS().getParameterRange(P::kPreEqQ[i]), g = p.getAPVTS().getParameterRange(P::kPreEqGain[i]);
            range = range && f.start == 40.0f && f.end == 16000.0f && q.start == 0.3f && q.end == 8.0f && g.start == -12.0f && g.end == 12.0f
                 && std::abs(f.convertFrom0to1(0.5f) - 800.0f) <= 1.0f && std::abs(g.convertFrom0to1(0.5f)) < 1.0e-6f;
        }
        check(def, "P2 defaults: off, 200 / 1500 / 4500 Hz, Q 1, 0 dB");
        check(range, "P3 ranges; 800 Hz and 0 dB in the middle of the travel");
    }

    { // ---------------- place and transparency
        struct Case { double sr; int prepared, block; bool mono; };
        for (const auto& cs : {Case{48000, 512, 512, false}, Case{48000, 64, 64, false}, Case{44100, 512, 0, false}, Case{96000, 4096, 4096, false},
                               Case{48000, 256, 0, true}, Case{48000, 1, 1, false}})
            for (const int variant : {0, 1, 2, 3}) {
                const bool pedals = (variant & 1) != 0, old = variant >= 2;
                std::unique_ptr<Rig> r[7]; // none, off, flat, on, own section off, pair off, pair off without the EQ
                for (auto& x : r) {
                    x = std::make_unique<Rig>(cs.sr, cs.prepared, cs.mono, old);
                    if (pedals) for (auto* id : {P::kGrindOn, P::kOdOn, P::kDrtOn, P::kPhsrOn, P::kChrOn}) set(x->p, id, 1.0f);
                }
                for (int i : {1, 3, 4, 5}) bands(r[i]->p, kLoud);
                bands(r[2]->p, kFlat);
                for (int i : {2, 3, 4, 5}) set(r[i]->p, P::kPreEqOn, 1.0f);
                set(r[4]->p, P::kSecModOn, 0.0f);
                set(r[5]->p, P::kPreFxSecOn, 0.0f);
                set(r[6]->p, P::kPreFxSecOn, 0.0f);
                Rig modOff(cs.sr, cs.prepared, cs.mono, old);
                if (pedals) for (auto* id : {P::kGrindOn, P::kOdOn, P::kDrtOn}) set(modOff.p, id, 1.0f);
                for (auto& x : r) x->render(cs.block == 1 ? 6000 : 24000, cs.block);
                modOff.render(cs.block == 1 ? 6000 : 24000, cs.block);
                const auto name = juce::String(cs.sr / 1000.0) + " kHz block " + (cs.block ? juce::String(cs.block) : juce::String("uneven"))
                                + (cs.mono ? " mono" : "") + (pedals ? ", all pedals" : "") + (old ? ", old project" : "");
                check(same(*r[0], *r[1]) && same(*r[0], *r[2]), "C1 off and flat are bit-identical, " + name);
                check(equalsCore(*r[3], *r[0]) && !same(*r[3], *r[0]), "C2 on: the core after the Chorus, bit for bit, " + name);
                if (old) check(same(*r[4], modOff) && same(*r[5], *r[6]), "C3 MOD off, by either switch: not heard, " + name);
                else check(equalsCore(*r[4], modOff) && equalsCore(*r[5], *r[6]) && !same(*r[4], modOff), "C3 MOD off, by either switch: the core goes on, bit for bit, " + name);
                check(r[3]->p.getLatencySamples() == r[0]->p.getLatencySamples(), "C4 latency unchanged, " + name);
            }
    }

    { // ---------------- automation of the bands
        Rig off, on;
        set(on.p, P::kPreEqOn, 1.0f);
        for (int b = 0; b < 300; ++b) {
            const float x = static_cast<float>(std::sin(0.07 * b));
            bands(on.p, {{{200.0f + 150.0f * x, 1.0f, 10.0f * x}, {1500.0f, 4.0f + 3.0f * x, -8.0f}, {4500.0f + 3000.0f * x, 1.0f, b % 50 < 25 ? 0.0f : 6.0f}}});
            for (Rig* r : {&off, &on}) r->run(b % 7 == 0 ? 700 : 128);
        }
        check(equalsCore(on, off) && !same(on, off), "A1 bands automated: the core with the values of each block");
    }

    { // ---------------- switching and pauses
        const struct { const char* id; const char* name; } switches[] = {{P::kPreEqOn, "its button"}, {P::kSecModOn, "the MOD switch"}, {P::kPreEqGain[0], "gain of a band"}};
        for (const auto& s : switches) {
            double worst = 0.0;
            for (int phase = 0; phase < 12; ++phase) {
                Rig r(48000.0, 64, false, s.id == P::kSecModOn);
                r.in = [](long long i, int) { return 0.2f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 197.0 * static_cast<double>(i) / 48000.0)); };
                bands(r.p, {{{197.0f, 1.0f, 10.0f}, {1500.0f, 1.0f, 0.0f}, {4500.0f, 1.0f, 0.0f}}});
                set(r.p, P::kPreEqOn, 1.0f);
                r.render(24000 + 64 * phase, 64);
                const size_t a = r.out[0].size();
                set(r.p, s.id, 0.0f);
                r.render(24000, 64);
                const size_t b = r.out[0].size();
                set(r.p, s.id, s.id == P::kPreEqGain[0] ? 10.0f : 1.0f);
                r.render(24000, 64);
                const auto& y = r.out[0];
                const double steady = std::max(maxStep(y, a - 9600, a), maxStep(y, b - 9600, b));
                worst = std::max({worst, maxStep(y, a, b) / steady, maxStep(y, b, y.size()) / steady});
            }
            check(worst <= 1.25, juce::String("S1 no click: ") + s.name, "step " + juce::String(worst, 3) + " x steady");
        }
        { // the switches of MOD and of the pair under a sounding Pre-EQ of a new project
            Rig still, moved;
            for (Rig* r : {&still, &moved}) { bands(r->p, kLoud); set(r->p, P::kPreEqOn, 1.0f); }
            for (int b = 0; b < 400; ++b) {
                set(moved.p, P::kSecModOn, b % 34 < 17 ? 1.0f : 0.0f);
                set(moved.p, P::kPreFxSecOn, b % 58 < 29 ? 1.0f : 0.0f);
                for (Rig* r : {&still, &moved}) r->run(b % 7 == 0 ? 700 : 128);
            }
            check(same(still, moved), "S4 MOD and the pair automated: not one sample of the Pre-EQ changes");
        }
        for (auto* id : {P::kPreEqOn, P::kSecModOn, P::kPreFxSecOn}) {
            Rig r(48000.0, 512, false, id != P::kPreEqOn);
            bands(r.p, {{{45.0f, 8.0f, 12.0f}, {60.0f, 8.0f, 12.0f}, {80.0f, 8.0f, 12.0f}}}); // the longest ringing there is
            set(r.p, P::kPreEqOn, 1.0f);
            r.render(24000 - 64, 512);
            set(r.p, id, 0.0f);
            r.in = [](long long, int) { return 0.0f; };
            r.render(48000, 512);
            const size_t from = r.out[0].size();
            set(r.p, id, 1.0f);
            r.render(24000, 512);
            float peak = 0.0f;
            for (size_t i = from; i < r.out[0].size(); ++i) peak = std::max(peak, std::abs(r.out[0][i]));
            check(peak == 0.0f, juce::String("S2 no old ringing after a pause by ") + id, juce::String(peak));
        }
        Rig used, fresh;
        for (Rig* r : {&used, &fresh}) { bands(r->p, kLoud); set(r->p, P::kPreEqOn, 1.0f); }
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* r : {&used, &fresh}) r->render(24000, 512);
        check(same(used, fresh), "S3 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- state and presets
        BuzzRigProcessor a, b;
        bands(a, kLoud);
        set(a, P::kPreEqOn, 1.0f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        bool equal = true;
        for (auto* id : kIds) equal = equal && get(a, id) == get(b, id);
        check(equal && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("preEq")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor clean;
        bool defaults = true;
        for (auto* id : kIds) defaults = defaults && std::abs(get(b, id) - get(clean, id)) < 0.01f;
        check(removed == 10 && defaults, "Z2 an old project over an instance with the Pre-EQ on: off, all ten defaults");
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kPreEqOn, 1.0f);
            a.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            off = off && get(a, P::kPreEqOn) == get(fresh, P::kPreEqOn) && (i >= 9 || get(a, P::kPreEqOn) == 0.0f);
        }
        check(off, "Z3 every factory preset decides about the Pre-EQ itself, the first nine turn it off");
    }

    { // ---------------- 10-eq-bypass: which law a rig has
        const auto file = juce::File::createTempFile(".buzzpreset"), oldFile = juce::File::createTempFile(".buzzpreset");
        BuzzRigProcessor fresh, old;
        for (auto* p : {&fresh, &old}) { bands(*p, kLoud); set(*p, P::kPreEqOn, 1.0f); set(*p, P::kSecModOn, 0.0f); }
        makeOld(old);
        const auto saved = stateOf(old), savedNew = stateOf(fresh);
        check(lawOf(fresh) == "own" && lawOf(old).isEmpty(), "L1 a new project is marked, an old one stays unmarked when saved", lawOf(fresh) + " / " + lawOf(old));
        BuzzRigProcessor again;
        again.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        const bool oldSame = stateOf(again) == saved;
        again.setStateInformation(savedNew.getData(), static_cast<int>(savedNew.getSize()));
        check(oldSame && stateOf(again) == savedNew, "L2 save, load, save: both kinds byte for byte, one after the other");

        const bool files = fresh.saveUserPreset(file).isEmpty() && old.saveUserPreset(oldFile).isEmpty();
        BuzzRigProcessor p;
        const bool l1 = p.loadUserPreset(oldFile).isEmpty();
        const auto a = lawOf(p);
        const bool l2 = p.loadUserPreset(file).isEmpty();
        const auto b = lawOf(p);
        check(files && l1 && l2 && a.isEmpty() && b == "own", "L3 a preset file brings its law");
        const bool clean = !p.getUserPresetStatus().modified;
        makeOld(p);
        check(clean && lawOf(p).isEmpty(), "L4 a preset as loaded is not marked as changed");

        bool sides = true; // A old, B new, equal knobs
        p.loadUserPreset(oldFile);
        p.selectAbSide(1);
        sides = settle(p) && lawOf(p).isEmpty(); // an empty side starts as a copy
        p.loadUserPreset(file);
        sides = sides && lawOf(p) == "own";
        const auto both = stateOf(p);
        p.selectAbSide(0);
        sides = sides && settle(p) && lawOf(p).isEmpty() && p.getUserPresetStatus().name == oldFile.getFileNameWithoutExtension() && !p.getUserPresetStatus().modified;
        p.selectAbSide(1);
        sides = sides && settle(p) && lawOf(p) == "own" && !p.getUserPresetStatus().modified;
        BuzzRigProcessor q;
        q.setStateInformation(both.getData(), static_cast<int>(both.getSize()));
        q.selectAbSide(0);
        sides = sides && settle(q) && lawOf(q).isEmpty();
        q.selectAbSide(1);
        sides = sides && settle(q) && lawOf(q) == "own";
        check(sides, "L5 each side has its own law, through switching, saving and opening");
        q.selectAbSide(0);
        const bool there = settle(q);
        const auto plan = q.planAbCopy(0);
        const bool copied = there && q.copyAbSide(plan) && settle(q);
        q.selectAbSide(1);
        check(copied && settle(q) && lawOf(q).isEmpty(), "L6 a copy takes the law along");

        bool programs = true, starred = false;
        for (int i = 0; i < old.getNumPrograms(); ++i) {
            makeOld(old);
            old.setCurrentProgram(i);
            programs = programs && lawOf(old) == "own" && get(old, P::kSecModOn) >= 0.5f && get(old, P::kPreFxSecOn) >= 0.5f;
            starred = starred || old.getProgramStatus().modified;
        }
        check(programs && !starred, "L7 every factory program has the new law and both switches of MOD on, none is marked as changed");
        for (int i = 0; i < 2; ++i) { // program 10, "Low Tight Rhythm (Pre-EQ)", from an old project; MOD off
            Rig with(48000.0, 512, false, true), without(48000.0, 512, false, true), linked(48000.0, 512, false, true);
            for (Rig* r : {&with, &without, &linked}) {
                r->p.setCurrentProgram(10);
                if (r == &linked) makeOld(r->p);
                else { const auto now = stateOf(r->p); r->p.setStateInformation(now.getData(), static_cast<int>(now.getSize())); } // opened alike: the start is the same bit for bit
                set(r->p, i ? P::kPreFxSecOn : P::kSecModOn, 0.0f);
                r->p.performHousekeeping();
            }
            set(without.p, P::kPreEqOn, 0.0f);
            for (Rig* r : {&with, &without, &linked}) { r->render(48000, 512); r->out[0].erase(r->out[0].begin(), r->out[0].begin() + 24000); }
            double diff = 0.0;
            for (size_t k = 0; k < with.out[0].size(); ++k) diff = std::max(diff, static_cast<double>(std::abs(with.out[0][k] - without.out[0][k])));
            check(diff > 1.0e-2 && linked.out[0] == without.out[0], juce::String("L8 program 10, ") + (i ? "the pair" : "MOD") + " off: its Pre-EQ is heard, saved as an old project it is not", juce::String(diff, 4));
        }
        for (const bool legacy : {false, true}) { // AMP OFF
            Rig on(48000.0, 512, false, legacy), off(48000.0, 512, false, legacy);
            for (Rig* r : {&on, &off}) { set(r->p, P::kAmpSecOn, 0.0f); bands(r->p, kLoud); }
            set(on.p, P::kPreEqOn, 1.0f);
            for (Rig* r : {&on, &off}) r->render(12000, 512);
            check(equalsCore(on, off) && !same(on, off), juce::String("L9 AMP off: the Pre-EQ goes on") + (legacy ? ", old project" : ""));
        }
        for (const auto& f : {file, oldFile}) f.deleteFile();
    }

    for (const bool old : {false, true}) { // ---------------- real time
        Rig r(48000.0, 512, false, old);
        r.render(4800, 512);
        g_allocs = 0;
        for (int b = 0; b < 400; ++b) {
            set(r.p, P::kPreEqOn, b % 60 < 40 ? 1.0f : 0.0f);
            set(r.p, P::kSecModOn, b % 90 < 70 ? 1.0f : 0.0f);
            set(r.p, P::kPreFxSecOn, b % 130 < 110 ? 1.0f : 0.0f);
            bands(r.p, b % 2 ? kLoud : kFlat);
            r.run(b % 5 ? 64 : 900);
        }
        bool finite = true;
        for (float v : r.out[0]) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, juce::String("R1 no operator new in processBlock") + (old ? ", old project" : ""), juce::String(g_allocs.load()));
        check(finite, juce::String("R2 output finite") + (old ? ", old project" : ""));
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
