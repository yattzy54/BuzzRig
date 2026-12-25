// buzzrig_spectral_freeze_connect_test — v3 card 25-freeze: CHORD HOLD inside the real BuzzRigProcessor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * on: = SpectralFreezeStage on the output of the same rig without it, bit for bit; blocks 64 and 512 give the same capture;
//   * off (default), also with HOLD pressed and the knobs moved: bit-identical to a rig that never heard of it, same latency;
//   * place (R26): behind the Cab, in front of Delay and Reverb; it goes off with the POST-FX section;
//   * MIDI Learn: a pedal captures in the block of its message and lets go in the block of the next one;
//   * stop, program, side of the rig, tuner mute, project: nothing of the old chord afterwards, exact zero on silence;
//   * press and release on a held note: largest step <= 1.25 x the largest steady one;
//   * no operator new in processBlock; the state survives, an old project switches it off.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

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
void set(BuzzRigProcessor& p, const juce::String& id, float v) {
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
float peak(const std::vector<float>& v, size_t from, size_t to = ~size_t{0}) {
    float p = 0.0f;
    for (size_t i = from; i < std::min(to, v.size()); ++i) p = std::max(p, std::abs(v[i]));
    return p;
}

struct Head : juce::AudioPlayHead {
    bool playing = false;
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo i;
        i.setIsPlaying(playing);
        i.setBpm(120.0);
        i.setPpqPosition(ppq);
        return i;
    }
};

using Setup = std::function<void(BuzzRigProcessor&)>;
struct Rig {
    double sr;
    int block;
    BuzzRigProcessor p;
    Head head;
    bool loud = true;
    float tone = 0.0f; // Hz; 0: a chord
    long long pos = 0;
    std::vector<float> out[2];

    // bare: only the input stage, Transpose and POST-FX; otherwise the whole rig, Amp and Cab included.
    Rig(const Setup& setup, double rate = 48000.0, int size = 512, bool bare = true) : sr(rate), block(size) {
        set(p, P::kDoublerOn, 0.0f);
        if (bare) for (auto* id : {P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn}) set(p, id, 0.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        if (setup) setup(p);
        p.setPlayHead(&head);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    ~Rig() { p.setPlayHead(nullptr); }
    size_t now() const { return out[0].size(); }
    float sample(long long i, int c) const {
        if (!loud) return 0.0f;
        const double t = juce::MathConstants<double>::twoPi * static_cast<double>(i) / sr;
        if (tone > 0.0f) return static_cast<float>(0.2 * std::sin(t * static_cast<double>(tone)));
        double y = 0.0;
        for (double f : {82.41, 123.47, 164.81, 207.65}) y += 0.05 * std::sin(f * t + f + 0.4 * c);
        return static_cast<float>(y);
    }
    void run(int n, int cc = -1, int value = 0) {
        juce::AudioBuffer<float> buf(2, n);
        juce::MidiBuffer midi;
        if (cc >= 0) midi.addEvent(juce::MidiMessage::controllerEvent(1, cc, value), 0);
        for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) buf.setSample(c, i, sample(pos + i, c));
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < 2; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
        if (head.playing) head.ppq += n * 2.0 / sr;
    }
    void render(int total) { for (int done = 0; done < total; done += block) run(std::min(block, total - done)); }
    void hold(bool down) { set(p, P::kSfreezeHold, down ? 1.0f : 0.0f); }
};
bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }
void on(BuzzRigProcessor& p) {
    set(p, P::kSfreezeOn, 1.0f);
    set(p, P::kSfreezeLevel, 100.0f);
    set(p, P::kSfreezeRelease, 100.0f);
}
constexpr int kSome = 512 * 60; // 0.64 s at 48 kHz: longer than the window
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- the stage, off, block sizes
        juce::StringArray wrong, touched, uneven;
        for (const double sr : {44100.0, 48000.0, 96000.0}) {
            std::vector<float> first;
            for (const int block : {512, 64}) {
                const auto name = juce::String(sr) + "/" + juce::String(block);
                const int part = kSome * (sr > 50000 ? 2 : 1);
                auto go = [&](const Setup& s, bool press) {
                    auto r = std::make_unique<Rig>(s, sr, block);
                    r->render(part);
                    if (press) r->hold(true);
                    r->render(part);
                    if (press) r->hold(false);
                    r->render(part);
                    return r;
                };
                const auto plain = go({}, false), held = go(on, true);
                const auto off = go([](BuzzRigProcessor& p) { set(p, P::kSfreezeLevel, 90.0f); set(p, P::kSfreezeAttack, 5.0f); }, true);
                if (!same(*plain, *off) || off->p.getLatencySamples() != plain->p.getLatencySamples()) touched.add(name);
                buzzrig::SpectralFreezeStage stage;
                stage.prepare(sr);
                auto y0 = plain->out[0], y1 = plain->out[1];
                for (int at = 0; at < 3 * part; at += block) {
                    float* io[2] = {y0.data() + at, y1.data() + at};
                    stage.process(io, 2, block, {true, at >= part && at < 2 * part, get(held->p, P::kSfreezeLevel), 50.0f, 100.0f}, false);
                }
                if (y0 != held->out[0] || y1 != held->out[1] || same(*plain, *held) || peak(y0, 0) > 0.85f) wrong.add(name + " peak " + juce::String(peak(y0, 0)));
                if (held->p.getLatencySamples() != plain->p.getLatencySamples()) wrong.add(name + " latency");
                if (block == 512) first = held->out[0];
                else if (first != held->out[0]) uneven.add(name);
            }
        }
        check(wrong.isEmpty(), "C1 on: the stage on the output of the same rig, bit for bit, latency unchanged", wrong.joinIntoString("; "));
        check(touched.isEmpty(), "C2 off with HOLD pressed and moved knobs: nothing changes, bit for bit", touched.joinIntoString("; "));
        check(uneven.isEmpty(), "C3 blocks 64 and 512 hold the same chord, bit for bit", uneven.joinIntoString("; "));
    }

    { // ---------------- place
        auto heldThen = [&](const Setup& s, const std::function<void(Rig&)>& then) {
            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) { on(p); if (s) s(p); }, 48000.0, 512, false);
            r->render(2 * kSome);
            r->hold(true);
            r->render(kSome);
            r->loud = false;
            r->render(48000 * 2); // the Amp and the Cab have rung out
            then(*r);
            return r;
        };
        const auto stay = heldThen({}, [](Rig& r) { r.render(kSome); });
        const auto cab = heldThen({}, [](Rig& r) { set(r.p, P::kCabSecOn, 0.0f); set(r.p, P::kAmpSecOn, 0.0f); r.render(kSome); });
        const size_t from = stay->now() - static_cast<size_t>(kSome);
        double apart = 0.0;
        for (size_t i = from; i < stay->now(); ++i) apart = std::max(apart, static_cast<double>(std::abs(stay->out[0][i] - cab->out[0][i])));
        check(peak(stay->out[0], from) > 0.01f && apart < 1.0e-4 * static_cast<double>(peak(stay->out[0], from)), "C4 behind Amp and Cab: switching them off does not change the held chord",
              juce::String(apart, 8) + " of " + juce::String(peak(stay->out[0], from), 4));
        auto echo = [&](const char* id) {
            const auto r = heldThen([&](BuzzRigProcessor& p) { if (id != nullptr) set(p, id, 1.0f); }, [](Rig& q) { q.hold(false); q.render(kSome); });
            return peak(r->out[0], r->now() - static_cast<size_t>(kSome) + 6000);
        };
        const float dry = echo(nullptr), delay = echo(P::kDlyOn), reverb = echo(P::kRevOn);
        check(dry < 1.0e-5f && delay > 1.0e-3f && reverb > 1.0e-3f, "C5 in front of Delay and Reverb: they ring on after the held chord",
              juce::String(dry, 7) + " / " + juce::String(delay, 4) + " / " + juce::String(reverb, 4));
    }

    { // ---------------- MIDI Learn, a sustain pedal (CC 64)
        juce::StringArray wrong;
        for (const int block : {64, 512}) {
            Rig r(on, 48000.0, block);
            r.p.getMidiLearn().set(64, P::kSfreezeHold);
            r.render(kSome);
            r.loud = false;
            r.run(block, 64, 127);
            if (!r.p.isChordHeld() || get(r.p, P::kSfreezeHold) > 0.5f) wrong.add("not in the same block " + juce::String(block));
            r.render(kSome);
            r.p.performHousekeeping(); // the parameter follows for the host and the window
            if (get(r.p, P::kSfreezeHold) < 0.5f) wrong.add("parameter " + juce::String(block));
            r.render(kSome);
            if (peak(r.out[0], r.now() - 9600) < 0.01f) wrong.add("not held " + juce::String(block));
            r.run(block, 64, 0);
            if (r.p.isChordHeld()) wrong.add("still held " + juce::String(block));
            r.render(kSome);
            if (peak(r.out[0], r.now() - 9600) != 0.0f) wrong.add("not silent " + juce::String(block));
        }
        check(wrong.isEmpty(), "M1 a learned pedal holds and lets go, blocks 64 and 512", wrong.joinIntoString("; "));
        BuzzRigProcessor a, b;
        a.getMidiLearn().set(64, P::kSfreezeHold);
        const auto s = stateOf(a);
        b.setStateInformation(s.getData(), static_cast<int>(s.getSize()));
        check(b.getMidiLearn().ccFor(P::kSfreezeHold) == 64, "M2 the pedal is saved with the project");
    }

    { // ---------------- stop, program, side, tuner, section, project
        auto held = [&](bool playing) {
            auto r = std::make_unique<Rig>(on);
            r->head.playing = playing;
            r->render(kSome);
            r->hold(true);
            r->render(kSome);
            r->loud = false;
            r->render(kSome);
            if (!r->p.isChordHeld() || peak(r->out[0], r->now() - 9600) < 0.01f) check(false, "a chord is held");
            return r;
        };
        auto silentAfter = [](Rig& r, int wait) {
            r.render(wait);
            const size_t from = r.now();
            r.render(kSome);
            return peak(r.out[0], from) == 0.0f && !r.p.isChordHeld();
        };
        {
            auto r = held(true);
            r->head.playing = false;
            check(silentAfter(*r, 512 * 12), "E1 stop lets the chord go");
            auto q = held(true);
            q->head.ppq = 0.0; // the loop jumps back
            q->render(kSome);
            check(q->p.isChordHeld() && peak(q->out[0], q->now() - 9600) > 0.01f, "E2 a jump of the loop does not");
        }
        {
            juce::StringArray wrong;
            for (int i : {0, 2, 6, 14}) {
                auto r = held(false);
                r->p.setCurrentProgram(i);
                r->p.performHousekeeping();
                r->render(48000 / 512 * 512); // the fade of the change
                if (get(r->p, P::kSfreezeHold) != 0.0f || get(r->p, P::kSfreezeOn) != 0.0f || r->p.isChordHeld() || peak(r->out[0], r->now() - 9600) > 1.0e-3f)
                    wrong.add(juce::String(i) + " " + juce::String(peak(r->out[0], r->now() - 9600), 6));
            }
            check(wrong.isEmpty(), "E3 another program: HOLD is off and the old chord is gone", wrong.joinIntoString("; "));
        }
        {
            auto r = held(false);
            set(r->p, P::kTunerMute, 1.0f);
            r->render(4096);
            set(r->p, P::kTunerMute, 0.0f);
            check(silentAfter(*r, 0), "E4 after the tuner mute: silent until the next press");
            r->loud = true;
            r->hold(false);
            r->render(kSome);
            r->hold(true);
            r->render(kSome);
            check(r->p.isChordHeld(), "E5 and it holds again at the next press");
        }
        {
            auto r = held(false);
            set(r->p, P::kPostFxSecOn, 0.0f);
            check(silentAfter(*r, 2048), "E6 the POST-FX switch: silent");
            set(r->p, P::kPostFxSecOn, 1.0f);
            check(silentAfter(*r, 0), "E7 and nothing old when it comes back");
        }
        {
            auto r = held(false);
            const auto saved = stateOf(r->p);
            r->p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
            const bool kept = get(r->p, P::kSfreezeHold) == 1.0f;
            check(kept && silentAfter(*r, 48000 / 512 * 512), "E8 a project saved while holding opens silent, HOLD stays pressed");
            Rig fresh({});
            fresh.p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
            fresh.p.prepareToPlay(48000.0, 512);
            fresh.loud = false;
            check(silentAfter(fresh, 48000 / 512 * 512), "E9 also in a new instance");
        }
        {
            auto r = held(false);
            auto change = [&](int side) {
                r->p.selectAbSide(side);
                for (int i = 0; i < 300 && (r->p.getAbStatus().busy || i < 100); ++i) { r->run(512); r->p.performHousekeeping(); }
                return r->p.getAbStatus().active == side && !r->p.getAbStatus().busy;
            };
            // An empty side starts as a copy. Between equal sides not a sample changes (24-rig-ab), so the chord goes on.
            check(change(1) && r->p.isChordHeld(), "E10 an equal side of the rig: the chord goes on");
            set(r->p, P::kSfreezeLevel, 60.0f);
            check(change(0) && silentAfter(*r, 0) && get(r->p, P::kSfreezeHold) == 1.0f, "E10b a different side: the chord is gone, silent until the next press");
        }
        {
            BuzzRigProcessor p;
            const double base = p.getTailLengthSeconds();
            set(p, P::kSfreezeHold, 1.0f);
            const bool off = p.getTailLengthSeconds() == base;
            set(p, P::kSfreezeOn, 1.0f);
            const bool endless = std::isinf(p.getTailLengthSeconds());
            set(p, P::kSfreezeHold, 0.0f);
            set(p, P::kSfreezeRelease, 5000.0f);
            check(off && endless && std::abs(p.getTailLengthSeconds() - base - 5.0) < 0.01, "E11 tail for the host: endless while held, then the Release");
        }
    }

    { // ---------------- clicks
        double worst = 0.0;
        for (int phase = 0; phase < 8; ++phase) {
            Rig r([](BuzzRigProcessor& p) { on(p); set(p, P::kSfreezeAttack, 5.0f); set(p, P::kSfreezeRelease, 20.0f); }, 48000.0, 64);
            r.tone = 659.26f;
            r.render(kSome + 64 * phase);
            const size_t a = r.now();
            r.hold(true);
            r.render(kSome);
            const double calm = std::max(maxStep(r.out[0], a - 9600, a), maxStep(r.out[0], r.now() - 9600, r.now()));
            r.hold(false);
            r.render(9600);
            r.hold(true);
            r.render(640); // back in the middle of the attack
            r.hold(false);
            r.render(9600);
            worst = std::max(worst, maxStep(r.out[0], a, r.now()) / calm);
        }
        check(worst <= 1.25, "K1 no click at press and release", juce::String(worst, 3) + " x steady");
    }

    { // ---------------- state
        BuzzRigProcessor a, b;
        on(a);
        set(a, P::kSfreezeAttack, 777.0f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(get(b, P::kSfreezeOn) == 1.0f && std::abs(get(b, P::kSfreezeAttack) - 777.0f) < 0.01f && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith(P::kSfreezePrefix)) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        set(b, P::kSfreezeHold, 1.0f);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor plain;
        bool defaults = true;
        for (auto* id : {P::kSfreezeOn, P::kSfreezeHold, P::kSfreezeLevel, P::kSfreezeAttack, P::kSfreezeRelease})
            defaults = defaults && std::abs(get(b, id) - get(plain, id)) < 1.0e-2f;
        check(removed == 5 && defaults && get(b, P::kSfreezeOn) == 0.0f, "Z2 an old project over an instance that holds: off, defaults");
    }

    { // ---------------- real time, wild automation
        Rig r({}, 48000.0, 512, false);
        r.render(4800);
        g_allocs = 0;
        juce::Random random(3);
        for (int b = 0; b < 1500; ++b) {
            for (auto* id : {P::kSfreezeLevel, P::kSfreezeAttack, P::kSfreezeRelease})
                if (random.nextInt(4) == 0) r.p.getAPVTS().getParameter(id)->setValueNotifyingHost(random.nextFloat());
            r.hold(b % 37 < 20);
            set(r.p, P::kSfreezeOn, b % 400 < 350 ? 1.0f : 0.0f);
            set(r.p, P::kTunerMute, b % 310 > 300 ? 1.0f : 0.0f);
            r.head.playing = b % 230 < 180;
            r.run(b == 250 ? 30000 : b % 5 ? 64 : 900);
        }
        bool finite = true;
        for (const auto& ch : r.out) for (float v : ch) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
