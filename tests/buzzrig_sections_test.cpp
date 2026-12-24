// buzzrig_sections_test — v3 card 24-sections: PRE-FX, PITCH, DRIVE and MOD each have their own switch, while the two old
// shared switches (pitchSecOn, preFxSecOn) keep switching their pair.
//
// Acceptance bounds, fixed before the first run:
//   * a section off by its own switch = the same rig with only the pedals of that section off, bit for bit (16 combinations);
//   * a pair off by its shared switch = both own switches off, bit for bit, from the start of the audio;
//   * switching on a steady tone: largest sample step <= 1.25 x the larger one of the two steady states;
//   * nothing stale is heard when a section returns; measured latency = reported latency; no operator new in processBlock.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <set>
#include <vector>

using buzzrig::BuzzRigProcessor;
using Area = BuzzRigProcessor::Area;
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

constexpr Area kAreas[4] = {Area::PreFx, Area::Pitch, Area::Drive, Area::Mod};
constexpr const char* kNames[4] = {"PRE-FX", "PITCH", "DRIVE", "MOD"};
constexpr const char* kOwn[4] = {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn};

struct Rig {
    double sr;
    int prepared;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out[2];
    std::function<float(long long, int)> in;
    bool five = false; // DRIVE: FUZZ and SAW too

    Rig(double rate = 48000.0, int block = 512, bool mono = false) : sr(rate), prepared(block) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        for (auto* id : {P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kDoublerOn, P::kOdOn})
            set(p, id, 0.0f);
        set(p, P::kGateThresh, -96.0f);
        in = [rate](long long i, int c) { // decaying plucks, not the same in both channels
            const double t = static_cast<double>(i % 9000) / rate;
            return static_cast<float>(0.4 * std::exp(-t * 6.0) * (std::sin(690.0 * t) + 0.4 * std::sin((c ? 2110.0 : 2070.0) * t)));
        };
    }
    void pedals(int section, bool on) { // WOW and OCT for PITCH; the test pedals of the task card for the rest
        const float v = on ? 1.0f : 0.0f;
        if (section == 0) { set(p, P::kCompOn, v); set(p, P::kCompThresh, -35.0f); set(p, P::kCompMix, 100.0f); set(p, P::kTgOn, v); set(p, P::kTgTrigger, 1.0f); }
        if (section == 1) { set(p, P::kWowOn, v); set(p, P::kWowPedal, 60.0f); set(p, P::kOctOn, v); }
        if (section == 2) for (auto* id : {P::kGrindOn, P::kOdOn, P::kDrtOn, P::kFuzzOn, P::kHm2On}) set(p, id, five || (id != P::kFuzzOn && id != P::kHm2On) ? v : 0.0f);
        if (section == 3) { set(p, P::kPhsrOn, v); set(p, P::kChrOn, v); }
    }
    void start() {
        p.setRateAndBufferSizeDetails(sr, prepared);
        p.prepareToPlay(sr, prepared);
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i) buf.setSample(c, i, in(pos + i, c));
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
        while (first < all.size() && idAt(first) != kOwn[0]) ++first;
        bool ok = first + 4 <= all.size() && idAt(first - 1) == P::kTgStep[31];
        for (int k = 0; ok && k < 4; ++k)
            ok = idAt(first + k) == kOwn[k] && all[first + k]->getDefaultValue() == 1.0f && all[first + k]->getVersionHint() == 7;
        check(ok, "P1 the four switches follow the last released parameter, on by default, version hint 7");
    }

    // ---------------- 16 combinations
    {
        struct Case { double sr; int prepared, block; bool mono, five; };
        const Case cases[] = {{48000, 512, 512, false, false}, {48000, 64, 64, false, false}, {44100, 512, 0, false, false},
                              {96000, 4096, 4096, false, false}, {48000, 256, 0, true, false}, {48000, 512, 512, false, true},
                              {48000, 1, 1, false, false}};
        for (const auto& cs : cases) {
            const int total = cs.block == 1 ? 6000 : 24000;
            int own = 0, latency = 0, pair = 0, pairs = 0;
            std::set<std::vector<float>> different;
            for (int mask = 0; mask < 16; ++mask) {
                Rig a(cs.sr, cs.prepared, cs.mono), b(cs.sr, cs.prepared, cs.mono), c(cs.sr, cs.prepared, cs.mono);
                const bool byPairs = (mask & 3) % 3 == 0 && (mask >> 2) % 3 == 0;
                for (Rig* r : {&a, &b, &c}) {
                    r->five = cs.five;
                    for (int k = 0; k < 4; ++k) r->pedals(k, r != &b || (mask >> k & 1));
                }
                for (int k = 0; k < 4; ++k) set(a.p, kOwn[k], static_cast<float>(mask >> k & 1));
                set(c.p, P::kPitchSecOn, mask & 1 ? 1.0f : 0.0f);
                set(c.p, P::kPreFxSecOn, mask & 4 ? 1.0f : 0.0f);
                for (Rig* r : {&a, &b, &c}) { r->start(); r->render(total, cs.block); }
                own += same(a, b);
                latency += a.p.getLatencySamples() == b.p.getLatencySamples();
                different.insert(a.out[0]);
                if (byPairs) { ++pairs; pair += same(a, c); }
            }
            const auto name = juce::String(cs.sr / 1000.0) + " kHz block " + (cs.block ? juce::String(cs.block) : juce::String("uneven"))
                            + (cs.mono ? " mono" : "") + (cs.five ? " five DRIVE pedals" : "");
            check(own == 16, "M1 own switch off = only the pedals of that section off, " + name, juce::String(own) + " of 16");
            check(latency == 16, "M2 and the same latency, " + name, juce::String(latency) + " of 16");
            check(different.size() == 16, "M3 all 16 outputs differ, " + name, juce::String(static_cast<int>(different.size())));
            check(pair == pairs && pairs > 0, "M4 shared switch off = both own switches off, " + name, juce::String(pair) + " of " + juce::String(pairs));
        }
    }

    { // ---------------- global Transpose does not belong to any section
        Rig off, shared, plain;
        for (Rig* r : {&off, &shared, &plain}) for (int k = 0; k < 4; ++k) r->pedals(k, r != &plain);
        for (int k = 0; k < 4; ++k) set(off.p, kOwn[k], 0.0f);
        set(shared.p, P::kPitchSecOn, 0.0f);
        set(shared.p, P::kPreFxSecOn, 0.0f);
        for (Rig* r : {&off, &shared, &plain}) { set(r->p, P::kTranspose, -5.0f); r->start(); r->render(24000, 512); }
        Rig dry;
        dry.start();
        dry.render(24000, 512);
        check(same(off, plain) && same(shared, plain) && !same(plain, dry), "T1 Transpose works with all four sections off");
    }

    { // ---------------- switching during playback
        for (int k = 0; k < 4; ++k)
            for (const bool five : {false, true}) {
                if (five && k != 2) continue;
                double worst = 0.0;
                bool settles = true;
                for (int phase = 0; phase < 12; ++phase) {
                    Rig r(48000.0, 64);
                    r.in = [](long long i, int) { return 0.25f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 197.0 * static_cast<double>(i) / 48000.0)); };
                    r.five = five;
                    r.pedals(k, true);
                    set(r.p, P::kTgOn, 0.0f); // its own steps are steeper than any switch
                    r.start();
                    r.render(48000 + 64 * phase, 64);
                    const size_t off = r.out[0].size();
                    set(r.p, kOwn[k], 0.0f);
                    r.render(24000, 64);
                    const size_t on = r.out[0].size();
                    set(r.p, kOwn[k], 1.0f);
                    r.render(48000, 64);
                    const auto& y = r.out[0];
                    const double steady = std::max(maxStep(y, off - 24000, off), maxStep(y, on - 12000, on));
                    worst = std::max({worst, maxStep(y, off, on - 12000) / steady, maxStep(y, on, on + 24000) / steady});
                    settles = settles && maxStep(y, on - 12000, on) < maxStep(y, off - 24000, off) * 1.5 + 0.1;
                }
                check(worst <= 1.25 && settles, juce::String("S1 ") + kNames[k] + (five ? ", five pedals," : "") + " off and on without a click",
                      "step " + juce::String(worst, 3) + " x steady");
            }
        { // MOD returns after exactly 30 ms of unheard warm-up, once, also when a block ends right at its end
            for (const int rate : {44100, 48000}) {
                const int warmup = rate * 30 / 1000;
                std::vector<float> first;
                bool ok = true;
                for (const int block : {warmup, warmup / 3, warmup / 9, 1}) {
                    Rig r(rate, warmup), dry(rate, warmup);
                    r.pedals(3, true);
                    set(r.p, P::kSecModOn, 0.0f);
                    for (Rig* x : {&r, &dry}) { x->start(); x->render(4 * warmup, block); }
                    set(r.p, P::kSecModOn, 1.0f);
                    for (Rig* x : {&r, &dry}) x->render(8 * warmup, block);
                    const auto at = static_cast<size_t>(5 * warmup);
                    ok = ok && std::equal(dry.out[0].begin(), dry.out[0].begin() + static_cast<long>(at), r.out[0].begin());
                    int heard = 0; // a second warm-up would be dry again
                    for (size_t i = at; i < at + static_cast<size_t>(warmup); ++i) heard += r.out[0][i] != dry.out[0][i];
                    ok = ok && heard > warmup * 9 / 10;
                    if (first.empty()) first = r.out[0];
                    for (size_t i = 0; i < first.size(); ++i) ok = ok && std::abs(first[i] - r.out[0][i]) < 1.0e-5f;
                }
                check(ok, "S1b MOD warms up once for " + juce::String(warmup) + " samples, whatever the blocks, " + juce::String(rate) + " Hz");
            }
        }
        // nothing old comes back
        for (int k = 0; k < 4; ++k) {
            Rig r;
            auto loud = r.in;
            r.pedals(k, true);
            r.start();
            r.render(24000, 512);
            set(r.p, kOwn[k], 0.0f);
            r.in = [](long long, int) { return 0.0f; };
            r.render(48000, 512);
            const size_t from = r.out[0].size();
            set(r.p, kOwn[k], 1.0f);
            r.render(48000, 512);
            float peak = 0.0f;
            for (size_t i = from; i < r.out[0].size(); ++i) peak = std::max(peak, std::abs(r.out[0][i]));
            check(peak < 1.0e-5f, juce::String("S2 ") + kNames[k] + " returns silent on silence", juce::String(peak));
        }
        { // a section off for good leaves the others bit-exact, also after it was switched during the audio
            Rig a, b;
            for (Rig* r : {&a, &b}) { r->pedals(3, true); r->start(); r->render(9600, 512); }
            set(a.p, P::kSecDriveOn, 0.0f); // no drive pedal is on: nothing to hear
            for (Rig* r : {&a, &b}) r->render(9600, 512);
            set(a.p, P::kSecDriveOn, 1.0f);
            for (Rig* r : {&a, &b}) r->render(9600, 512);
            check(same(a, b), "S3 the switch of a section without active pedals changes no sample");
        }
    }

    { // ---------------- latency: an impulse arrives where it is reported
        for (const bool pair : {true, false}) // no drive pedal: clipping would move the peak, their delay is measured in buzzrig_drive_chain_test
            for (int mask = 0; mask < 16; ++mask) {
                Rig r;
                r.in = [](long long i, int) { return i == 4800 ? 0.5f : 0.0f; };
                set(r.p, P::kPreFxSecOn, pair ? 1.0f : 0.0f);
                set(r.p, P::kWowOn, 1.0f);
                set(r.p, P::kWowMix, 0.0f);
                for (int k = 0; k < 4; ++k) set(r.p, kOwn[k], static_cast<float>(mask >> k & 1));
                r.start();
                r.render(9600, 512);
                const auto peak = std::max_element(r.out[0].begin(), r.out[0].end(), [](float x, float y) { return std::abs(x) < std::abs(y); });
                const int measured = static_cast<int>(peak - r.out[0].begin()) - 4800;
                if (std::abs(measured - r.p.getLatencySamples()) > 1)
                    check(false, "L1 latency", juce::String(mask) + (pair ? " pair on " : " pair off ") + juce::String(measured) + " / " + juce::String(r.p.getLatencySamples()));
                else if (mask == 15 || mask == 11)
                    check(true, juce::String("L1 latency, DRIVE ") + (mask == 15 ? "on" : "off") + (pair ? ", pair on" : ", pair off"), juce::String(measured));
            }
    }

    { // ---------------- what a button does
        BuzzRigProcessor p;
        bool independent = true;
        for (int k = 0; k < 4; ++k)
            for (const bool on : {false, true}) {
                p.setSectionOn(kAreas[k], on);
                for (int j = 0; j < 4; ++j) independent = independent && p.isSectionOn(kAreas[j]) == (j != k || on);
            }
        check(independent && get(p, P::kPitchSecOn) == 1.0f && get(p, P::kPreFxSecOn) == 1.0f, "B1 a button switches its section only and leaves the shared switches on");
        bool pair = true;
        for (int k = 0; k < 4; ++k) {
            BuzzRigProcessor q;
            const auto ids = BuzzRigProcessor::sectionIds(kAreas[k]);
            set(q, ids.shared, 0.0f); // old project or its automation
            for (int j = 0; j < 4; ++j) pair = pair && q.isSectionOn(kAreas[j]) == (j / 2 != k / 2);
            q.setSectionOn(kAreas[k], true);
            for (int j = 0; j < 4; ++j) pair = pair && q.isSectionOn(kAreas[j]) == (j == k || j / 2 != k / 2);
            q.setSectionOn(kAreas[k ^ 1], true);
            for (int j = 0; j < 4; ++j) pair = pair && q.isSectionOn(kAreas[j]);
        }
        check(pair, "B2 shared switch off: both sections off; a click brings back only the clicked one, the next click the other");
    }

    { // ---------------- state
        BuzzRigProcessor a, b;
        set(a, P::kSecPreFxOn, 0.0f);
        set(a, P::kSecModOn, 0.0f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(stateOf(b) == saved && !b.isSectionOn(Area::PreFx) && b.isSectionOn(Area::Pitch) && b.isSectionOn(Area::Drive) && !b.isSectionOn(Area::Mod),
              "Z1 save, load, save: identical");
        // a project from before the switches over an instance that has all four off
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            const auto id = e->getStringAttribute("id");
            if (id.startsWith("sec") && id.endsWith("On")) xml->removeChildElement(e, true);
            else if (id == P::kPitchSecOn) e->setAttribute("value", 0.0);
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        for (auto* id : kOwn) set(b, id, 0.0f);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        bool on = true;
        for (auto* id : kOwn) on = on && get(b, id) == 1.0f;
        check(on && get(b, P::kPitchSecOn) == 0.0f && !b.isSectionOn(Area::PreFx) && !b.isSectionOn(Area::Pitch) && b.isSectionOn(Area::Drive) && b.isSectionOn(Area::Mod),
              "Z2 an old project over an instance with the sections off: own switches on, the shared one decides");
        set(b, P::kSecModOn, 0.0f);
        b.setCurrentProgram(2);
        check(b.isSectionOn(Area::Mod) && b.isSectionOn(Area::PreFx) && b.isSectionOn(Area::Pitch) && b.isSectionOn(Area::Drive),
              "Z3 a factory preset switches its sections on (24-presets, R29)");
    }

    { // ---------------- real time: everything on, all six switches moving
        Rig r(48000.0, 512);
        r.five = true;
        for (int k = 0; k < 4; ++k) r.pedals(k, true);
        r.start();
        r.render(24000, 512);
        g_allocs = 0;
        bool finite = true;
        for (int b = 0; b < 600; ++b) {
            if (b % 3 == 0) set(r.p, kOwn[b / 3 % 4], b / 12 % 2 ? 1.0f : 0.0f);
            if (b % 37 == 0) set(r.p, b % 2 ? P::kPitchSecOn : P::kPreFxSecOn, b / 74 % 2 ? 1.0f : 0.0f);
            if (b % 31 == 0) set(r.p, b % 2 ? P::kFuzzOn : P::kHm2On, b / 62 % 2 ? 1.0f : 0.0f);
            r.run(b % 5 == 0 ? 900 : 64);
        }
        for (float v : r.out[0]) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite and within the clipper");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
