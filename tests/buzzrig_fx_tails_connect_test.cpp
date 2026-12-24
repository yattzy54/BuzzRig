// buzzrig_fx_tails_connect_test — v3 card 13-fx-tails, step 2: the tails of Delay, Reverse Delay, Reverb and Shimmer after OFF in the
// real BuzzRigProcessor. The cores are measured by buzzrig_fx_tails_test; here: which law a rig has and what the processor makes of it.
//
// Acceptance bounds, fixed before the first run:
//   * new rig: after OFF, by the button or by POST-FX, the tail is that of the same rig left on, within 1e-6; a new note from 50 ms after
//     OFF adds nothing to it (1e-5); ON again: still the same tail; at the end the bits go out and the output is that of a rig without the effect, exactly;
//   * a rig without fxTailLaw="ring": 30 ms after OFF nothing is left (-100 dBFS), also after ON;
//   * a program, a project, the other side, the tuner mute and prepareToPlay end a tail (-100 dBFS);
//   * the mark: saved, loaded, copied and compared as the others; no operator new in processBlock.
//   --boost   how much louder the echoes of the Delay get when it is switched off while BOOST is on, no verdict

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/TailLaw.h"

#include <CoreFoundation/CoreFoundation.h>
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
juce::String db(double v) { return v > 0.0 ? juce::String(20.0 * std::log10(v), 1) + " dB" : "0"; }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }
std::unique_ptr<juce::XmlElement> xmlOf(BuzzRigProcessor& p) {
    const auto m = stateOf(p);
    return juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
constexpr const char* kLaw = "fxTailLaw"; // absent = before 13-fx-tails
juce::String lawOf(BuzzRigProcessor& p) { return xmlOf(p)->getStringAttribute(kLaw); }
void makeOld(BuzzRigProcessor& p) { // the same rig, saved by an older build
    auto xml = xmlOf(p);
    xml->removeAttribute(kLaw);
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(*xml, m);
    load(p, m);
}
bool settle(BuzzRigProcessor& p, const std::function<void()>& audio = [] {}) { // a change of side
    const auto t0 = juce::Time::getMillisecondCounter();
    while (p.getAbStatus().busy) {
        if (juce::Time::getMillisecondCounter() - t0 > 20000u) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
        p.performHousekeeping();
        audio();
    }
    return true;
}

struct Fx { const char* name; const char* on; int bit; std::vector<std::pair<const char*, float>> knobs; };
const std::vector<Fx> kFx = {
    {"Delay", P::kDlyOn, BuzzRigProcessor::kDelayRings, {{P::kDlyFb, 60.0f}, {P::kDlyMix, 50.0f}, {P::kDlyTime, 300.0f}, {P::kDlyDuck, 0.0f}}},
    {"Reverse Delay", P::kRdlOn, BuzzRigProcessor::kReverseDelayRings, {{P::kRdlFb, 60.0f}, {P::kRdlMix, 60.0f}, {P::kRdlTime, 300.0f}}},
    {"Reverb", P::kRevOn, BuzzRigProcessor::kReverbRings, {{P::kRevMix, 60.0f}, {P::kRevDecay, 6.0f}, {P::kRevDuck, 0.0f}}},
    {"Shimmer", P::kShimmerOn, BuzzRigProcessor::kShimmerRings, {{P::kShimmerMix, 60.0f}, {P::kShimmerDecay, 5.0f}, {P::kShimmerDuck, 0.0f}}},
};
constexpr int kAll = 15;

float silence(double) { return 0.0f; }
float note(double t) {
    const double w = juce::MathConstants<double>::twoPi;
    return static_cast<float>(0.3 * std::exp(-2.0 * t) * (std::sin(w * 110.0 * t) + 0.5 * std::sin(w * 987.0 * t)));
}

struct Rig {
    double sr;
    int block;
    BuzzRigProcessor p;
    std::vector<float> out; // interleaved
    long long pos = 0;

    explicit Rig(const std::vector<const Fx*>& on, double rate = 48000.0, int n = 256, bool old = false) : sr(rate), block(n) {
        neutral();
        for (const auto& fx : kFx)
            for (const auto& [id, v] : fx.knobs) set(p, id, v);
        for (const auto* fx : on) set(p, fx->on, 1.0f);
        if (old) makeOld(p);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    void neutral() {
        for (auto* id : {P::kPitchSecOn, P::kPreFxSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kDoublerOn, P::kTremOn, P::kLimOn, P::kDlyOn,
                         P::kRdlOn, P::kRevOn, P::kShimmerOn, P::kBoostOn})
            set(p, id, 0.0f);
        set(p, P::kPostFxSecOn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
    }
    void one(float (*in)(double), double t) {
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        for (int i = 0; i < block; ++i)
            for (int c = 0; c < 2; ++c) buf.setSample(c, i, in(t + i / sr));
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int i = 0; i < block; ++i)
            for (int c = 0; c < 2; ++c) out.push_back(buf.getSample(c, i));
        pos += block;
    }
    void run(double seconds, float (*in)(double)) { // the input starts anew
        const int blocks = static_cast<int>(std::lround(seconds * sr / block));
        for (int k = 0; k < blocks; ++k) one(in, k * static_cast<double>(block) / sr);
    }
    std::size_t at(double seconds) const { return 2 * static_cast<std::size_t>(seconds * sr); }
    double peak(std::size_t from) const {
        double m = 0.0;
        for (auto i = from; i < out.size(); ++i) m = std::isfinite(out[i]) ? std::max(m, static_cast<double>(std::abs(out[i]))) : 1.0e9;
        return m;
    }
    int ringing() const { return p.getRingingFx(); }
};
double apart(const Rig& a, const Rig& b, std::size_t from) {
    double m = a.out.size() == b.out.size() ? 0.0 : 1.0e9;
    for (auto i = from; i < std::min(a.out.size(), b.out.size()); ++i) m = std::max(m, static_cast<double>(std::abs(a.out[i] - b.out[i])));
    return m;
}
double rms(const Rig& r, std::size_t from, std::size_t to) {
    double e = 0.0;
    for (auto i = from; i < to; ++i) e += static_cast<double>(r.out[i]) * r.out[i];
    return std::sqrt(e / static_cast<double>(to - from));
}

void laws() {
    const auto file = juce::File::createTempFile(".buzzpreset"), oldFile = juce::File::createTempFile(".buzzpreset");
    BuzzRigProcessor fresh, old;
    makeOld(old);
    const auto saved = stateOf(old), savedNew = stateOf(fresh);
    check(lawOf(fresh) == "ring" && lawOf(old).isEmpty(), "L1 a new project is marked, an old one stays unmarked when saved");
    BuzzRigProcessor again;
    load(again, saved);
    const bool oldSame = stateOf(again) == saved;
    load(again, savedNew);
    check(oldSame && stateOf(again) == savedNew, "L2 save, load, save: both kinds byte for byte, one after the other");

    const bool files = fresh.saveUserPreset(file).isEmpty() && old.saveUserPreset(oldFile).isEmpty();
    BuzzRigProcessor p;
    const bool l1 = p.loadUserPreset(oldFile).isEmpty() && lawOf(p).isEmpty() && !p.getUserPresetStatus().modified;
    const bool l2 = p.loadUserPreset(file).isEmpty() && lawOf(p) == "ring" && !p.getUserPresetStatus().modified;
    check(files && l1 && l2, "L3 a preset file brings its law and is not marked as changed");
    bool sides = p.loadUserPreset(oldFile).isEmpty(); // A old, B new
    p.selectAbSide(1);
    sides = sides && settle(p) && lawOf(p).isEmpty() && p.loadUserPreset(file).isEmpty() && lawOf(p) == "ring";
    const auto both = stateOf(p);
    p.selectAbSide(0);
    sides = sides && settle(p) && lawOf(p).isEmpty();
    BuzzRigProcessor q;
    load(q, both);
    q.selectAbSide(0);
    sides = sides && settle(q) && lawOf(q).isEmpty();
    q.selectAbSide(1);
    sides = sides && settle(q) && lawOf(q) == "ring";
    check(sides, "L4 each side has its own law, through switching, saving and opening");
    q.selectAbSide(0);
    const bool there = settle(q);
    const auto plan = q.planAbCopy(0);
    const bool copied = there && q.copyAbSide(plan) && settle(q);
    q.selectAbSide(1);
    check(copied && settle(q) && lawOf(q).isEmpty(), "L5 a copy takes the law along");

    bool programs = true, starred = false;
    for (int i = 0; i < old.getNumPrograms(); ++i) {
        makeOld(old);
        old.setCurrentProgram(i);
        programs = programs && lawOf(old) == "ring";
        starred = starred || old.getProgramStatus().modified;
    }
    check(programs && !starred, "L6 every factory program has the new law, none is marked as changed", juce::String(old.getNumPrograms()) + " programs");
    file.deleteFile();
    oldFile.deleteFile();
}

struct Way { juce::String name; std::function<void(Rig&, bool)> turn; };
std::vector<Way> waysOf(const Fx& fx) {
    return {{"button", [&fx](Rig& r, bool on) { set(r.p, fx.on, on ? 1.0f : 0.0f); }},
            {"POST-FX", [](Rig& r, bool on) { set(r.p, P::kPostFxSecOn, on ? 1.0f : 0.0f); }}};
}

void tails() {
    struct Format { double sr; int block; };
    for (const auto& fx : kFx)
        for (const auto& way : waysOf(fx))
            for (const auto [sr, block] : {Format{48000.0, 64}, Format{48000.0, 512}, Format{44100.0, 441}, Format{96000.0, 256}}) {
                const juce::String name = juce::String(fx.name) + ", " + way.name + ", " + juce::String(sr) + "/" + juce::String(block);
                Rig off({&fx}, sr, block), on({&fx}, sr, block), played({&fx}, sr, block), without({}, sr, block), old({&fx}, sr, block, true);
                for (Rig* r : {&off, &on, &played, &without, &old}) { r->run(0.6, note); r->run(0.2, silence); }
                const auto edge = off.out.size();
                for (Rig* r : {&off, &played, &old}) way.turn(*r, false);
                for (Rig* r : {&off, &on, &old}) r->run(0.6, silence);
                for (Rig* r : {&played, &without}) { r->run(0.05, silence); r->run(0.6, note); } // behind the 10 ms in which the input closes
                const bool bits = off.ringing() == fx.bit && on.ringing() == 0 && old.ringing() == 0;
                double added = 0.0;
                for (auto i = edge + off.at(0.05); i < std::min(off.out.size(), played.out.size()); ++i)
                    added = std::max(added, static_cast<double>(std::abs(played.out[i] - without.out[i] - off.out[i])));
                const double heard = off.peak(edge + off.at(0.05)), cut = old.peak(edge + old.at(0.03));
                const auto back = off.out.size();
                for (Rig* r : {&off, &old}) way.turn(*r, true);
                for (Rig* r : {&off, &on, &old}) r->run(0.6, silence);
                const double diff = apart(off, on, edge), oldBack = old.peak(back);
                check(diff < 1.0e-6 && heard > 1.0e-3 && bits && off.ringing() == 0, "T1 " + name + ": OFF, ON, the tail is that of the effect left on",
                      "apart " + db(diff) + ", heard " + db(heard));
                check(added < 1.0e-5, "T2 " + name + ": a new note does not enter", db(added));
                check(cut < 1.0e-5 && oldBack < 1.0e-5, "T3 " + name + ": an old project cuts and stays silent after ON", db(cut) + ", " + db(oldBack));
            }

    std::vector<const Fx*> all;
    for (const auto& fx : kFx) all.push_back(&fx);
    Rig r(all), without({});
    for (Rig* x : {&r, &without}) x->run(0.6, note);
    set(r.p, P::kPostFxSecOn, 0.0f);
    r.run(0.1, silence);
    without.run(0.1, silence);
    const bool four = r.ringing() == kAll;
    double end = 0.1;
    for (; end < 40.0 && r.ringing() != 0; end += 0.5) { r.run(0.5, silence); without.run(0.5, silence); }
    const auto from = r.out.size();
    for (Rig* x : {&r, &without}) x->run(0.6, note);
    check(four && r.ringing() == 0 && apart(r, without, from) == 0.0, "T4 all four behind each other: they end, then the buffer is not touched",
          juce::String(end, 1) + " s");
}

void resets() {
    std::vector<const Fx*> all;
    for (const auto& fx : kFx) all.push_back(&fx);
    auto after = [&](const juce::String& name, bool gone, const std::function<bool(Rig&)>& kick, const std::function<bool(Rig&)>& before = {}) {
        Rig r(all);
        if (before && !before(r)) check(false, name + ": prepared");
        r.run(0.6, note);
        r.run(0.2, silence);
        for (const auto& fx : kFx) set(r.p, fx.on, 0.0f);
        r.run(0.1, silence);
        const bool rang = r.ringing() == kAll, ok = kick(r);
        const auto from = r.out.size();
        r.run(0.6, silence);
        const double peak = r.peak(from);
        check(rang && ok && (gone ? peak < 1.0e-5 && r.ringing() == 0 : peak > 1.0e-3), name, db(peak));
    };
    after("R0 control: left alone the tails are there", false, [](Rig&) { return true; });
    after("R1 a program", true, [](Rig& r) { r.p.setCurrentProgram(1); r.neutral(); r.run(0.03, silence); return true; });
    after("R2 a project", true, [](Rig& r) { load(r.p, stateOf(r.p)); r.run(0.03, silence); return true; });
    after("R3 the other side", true, [](Rig& r) {
        r.p.selectAbSide(1); // everything is on there
        const bool ok = settle(r.p, [&r] { r.one(silence, 0.0); });
        r.run(0.1, silence);
        return ok; }, [](Rig& r) {
        bool ok = true;
        for (int side : {1, 0}) {
            r.p.selectAbSide(side); // an empty side starts as a copy: nothing would change
            ok = ok && settle(r.p, [&r] { r.one(silence, 0.0); });
        }
        return ok; });
    after("R4 the tuner mute", true, [](Rig& r) {
        set(r.p, P::kTunerMute, 1.0f);
        r.run(0.1, silence);
        const bool none = r.ringing() == 0;
        set(r.p, P::kTunerMute, 0.0f);
        return none; });
    after("R5 releaseResources, prepareToPlay", true, [](Rig& r) { r.p.releaseResources(); r.p.prepareToPlay(r.sr, r.block); return true; });
}

void hostTail() {
    std::vector<const Fx*> all;
    for (const auto& fx : kFx) all.push_back(&fx);
    auto seconds = [&](bool old, std::vector<const Fx*> on, std::vector<const char*> off) {
        Rig r(on, 48000.0, 256, old);
        r.run(0.6, note);
        for (auto* id : off) set(r.p, id, 0.0f);
        r.run(0.1, silence);
        return r.p.getTailLengthSeconds();
    };
    const Fx *delay = &kFx[0], *rdl = &kFx[1], *rev = &kFx[2], *shim = &kFx[3];
    auto is = [](double got, double want, const juce::String& name) { check(got == want, name, juce::String(got, 2) + " s"); };
    is(seconds(false, {rdl}, {P::kRdlOn}), 30.0, "H1 the Reverse Delay rings alone");
    is(seconds(false, {rdl, rev}, {P::kRdlOn}), 60.0, "H2 it rings into the Reverb");
    is(seconds(false, {rdl, shim}, {P::kPostFxSecOn}), 60.0, "H3 POST-FX off: it rings, the Shimmer behind it too");
    is(seconds(false, {delay, rev, shim}, {P::kPostFxSecOn}), 30.0, "H4 Delay and reverbs: covered by the 30 s of the plugin");
    is(seconds(true, all, {P::kPostFxSecOn}), 30.0, "H5 an old project: as before");
    is(seconds(false, {rdl, rev}, {P::kRevOn}), seconds(false, {rdl, rev}, {}), "H6 the Reverse Delay on, the Reverb rings: as with the Reverb on");
    Rig r({rdl, rev});
    r.run(0.6, note);
    set(r.p, P::kPostFxSecOn, 0.0f);
    r.run(30.0, silence);
    is(r.p.getTailLengthSeconds(), 30.0, "H7 once they have ended, 30 s again");
}

// The echoes of BOOST make up what is missing between Mix and Mix + amount. With the Delay off that is all of the amount.
void boost() {
    const Fx& delay = kFx[0];
    std::cout << "echoes after OFF against the Delay left on, BOOST on; largest step within 40 ms of OFF against the same time with it on\n";
    for (float mix : {20.0f, 35.0f, 50.0f, 60.0f, 75.0f, 100.0f})
        for (float amount : {0.0f, 10.0f, 25.0f, 50.0f, 100.0f}) {
            std::unique_ptr<Rig> rigs[2];
            double step[2] = {};
            for (int k = 0; k < 2; ++k) {
                rigs[k] = std::make_unique<Rig>(std::vector<const Fx*>{&delay}, 48000.0, 64);
                Rig& r = *rigs[k];
                set(r.p, P::kDlyMix, mix);
                set(r.p, P::kDlyFb, 45.0f); // below the 50 % of BOOST: both repeat alike
                set(r.p, P::kBoostOn, amount > 0.0f ? 1.0f : 0.0f);
                set(r.p, P::kBoostLevel, 0.0f);
                set(r.p, P::kBoostGain, 0.0f);
                set(r.p, P::kBoostDelay, amount);
                r.run(0.3, silence);
                r.run(0.6, note);
                r.run(0.3, silence);
                const auto edge = r.out.size();
                if (k) set(r.p, P::kDlyOn, 0.0f);
                r.run(0.6, silence);
                for (auto i = edge; i < edge + r.at(0.04); ++i) step[k] = std::max(step[k], static_cast<double>(std::abs(r.out[i] - r.out[i - 2])));
            }
            const auto from = rigs[0]->out.size() - rigs[0]->at(0.55);
            const double gain = rms(*rigs[1], from, rigs[1]->out.size()) / rms(*rigs[0], from, rigs[0]->out.size());
            std::cout << "MIX " << mix << " %, BOOST DELAY " << amount << " %: " << juce::String(20.0 * std::log10(gain), 2) << " dB, step " << juce::String(step[1], 5)
                      << " against " << juce::String(step[0], 5) << std::endl;
        }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (argc > 1 && juce::String(argv[1]) == "--boost") { boost(); return 0; }
    laws();
    tails();
    resets();
    hostTail();
    check(g_allocs.load() == 0, "A1 no operator new in processBlock", juce::String(g_allocs.load()));
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
