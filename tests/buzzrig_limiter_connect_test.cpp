// buzzrig_limiter_connect_test — v3 card 24-limiter: the OutputLimiter core inside the real BuzzRigProcessor and editor.
//
// Acceptance bounds, fixed before the first run:
//   * off (whatever the ceiling): bit-identical; on: output = core(output with the limiter off), bit for bit, i.e. it stands
//     after the Output Gain, and below -1.01 dBFS nothing follows it (the safety clipper is the identity there);
//   * constant ceiling: peak <= ceiling + 0.01 dB; meter within 0.1 dB of the gain found from the samples of the window;
//   * switching: largest sample step <= 1.25 x the larger steady one; latency unchanged; no operator new in processBlock.
// Sample peak only: true peak is not measured. Optional argv[1]: directory for a PNG snapshot.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/OutputLimiter.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using buzzrig::OutputLimiter;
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


// Every other stage off: the output without the limiter is the delayed input times the Output Gain.
struct Rig {
    double sr;
    int prepared;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out[2];
    std::vector<int> sizes;
    std::vector<OutputLimiter::Params> used;
    std::function<float(long long, int)> in;

    Rig(double rate = 48000.0, int block = 512, bool mono = false) : sr(rate), prepared(block) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        for (auto* id : {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kDoublerOn})
            set(p, id, 0.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        in = [rate](long long i, int c) { // plucks up to 0.8, louder on the left
            const double t = static_cast<double>(i % 9000) / rate;
            return static_cast<float>((c ? 0.35 : 0.6) * std::exp(-t * 5.0) * (std::sin(516.0 * t) + 0.33 * std::sin(2070.0 * t)));
        };
        p.setRateAndBufferSizeDetails(sr, prepared);
        p.prepareToPlay(sr, prepared);
    }
    void limiter(bool on, float ceiling) { set(p, P::kLimOn, on ? 1.0f : 0.0f); set(p, P::kLimCeiling, ceiling); }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i) buf.setSample(c, i, in(pos + i, c));
        sizes.push_back(n);
        used.push_back({get(p, P::kLimOn) >= 0.5f, get(p, P::kLimCeiling)});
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
// The core over the output without the limiter, with the parameters `on` had in each block.
bool equalsCore(const Rig& on, const Rig& off) {
    OutputLimiter core;
    core.prepare(on.sr);
    auto l = off.out[0], r = off.out[1];
    size_t at = 0;
    for (size_t b = 0; b < on.sizes.size(); ++b) {
        core.process(l.data() + at, r.empty() ? nullptr : r.data() + at, on.sizes[b], on.used[b]);
        at += static_cast<size_t>(on.sizes[b]);
    }
    return l == on.out[0] && r == on.out[1];
}
double peakDb(const std::vector<float>& v, size_t from = 0) {
    float peak = 1.0e-9f;
    for (size_t i = from; i < v.size(); ++i) peak = std::max(peak, std::abs(v[i]));
    return 20.0 * std::log10(static_cast<double>(peak));
}
double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* d = byId(*child, id)) return d;
    }
    return nullptr;
}
void tick(BuzzRigEditor& e) { ((juce::Timer*) &e)->timerCallback(); } // private base
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        auto idAt = [&](int i) { auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); return w ? w->paramID : juce::String(); };
        int first = 0;
        while (first < all.size() && idAt(first) != P::kLimOn) ++first;
        const bool there = first + 2 <= all.size() && idAt(first - 1) == P::kSecModOn && idAt(first + 1) == P::kLimCeiling;
        check(there && all[first]->getVersionHint() == 7 && all[first + 1]->getVersionHint() == 7, "P1 limOn, limCeiling follow the section switches, version hint 7");
        const auto range = p.getAPVTS().getParameterRange(P::kLimCeiling);
        check(get(p, P::kLimOn) == 0.0f && std::abs(get(p, P::kLimCeiling) + 1.0f) < 1.0e-5f && range.start == -24.0f && range.end == 0.0f, "P2 off, -1 dBFS, range -24..0");
        check(p.getAPVTS().getParameter(P::kLimCeiling)->getLabel() == "dBFS", "P3 the unit is dBFS");
    }

    { // ---------------- place and transparency
        struct Case { double sr; int prepared, block; bool mono; };
        for (const auto& cs : {Case{48000, 512, 512, false}, Case{48000, 64, 64, false}, Case{44100, 512, 0, false}, Case{96000, 4096, 4096, false},
                               Case{48000, 256, 0, true}, Case{48000, 1, 1, false}}) {
            Rig off(cs.sr, cs.prepared, cs.mono), idle(cs.sr, cs.prepared, cs.mono), on(cs.sr, cs.prepared, cs.mono), below(cs.sr, cs.prepared, cs.mono);
            idle.limiter(false, -24.0f);
            on.limiter(true, -12.0f);
            below.limiter(true, 0.0f);
            const int total = cs.block == 1 ? 9000 : 48000;
            for (Rig* r : {&off, &idle, &on, &below}) {
                if (cs.block != 1) r->render(total / 2, cs.block);
                set(r->p, P::kOutputGain, -3.0f); // ramps over the next block: the limiter must see the ramp
                r->render(total / 2, cs.block);
            }
            const auto name = juce::String(cs.sr / 1000.0) + " kHz block " + (cs.block ? juce::String(cs.block) : juce::String("uneven")) + (cs.mono ? " mono" : "");
            check(same(off, idle), "C1 off is bit-identical at any ceiling, " + name);
            check(equalsCore(on, off) && !same(on, off), "C2 on: core after the Output Gain, bit for bit, " + name);
            check(same(off, below), "C3 on and never reached: bit-identical, " + name);
            check(off.p.getLatencySamples() == on.p.getLatencySamples(), "C4 latency unchanged, " + name, juce::String(on.p.getLatencySamples()));
        }
    }

    { // ---------------- ceiling, clipper, meter
        double over = -100.0;
        for (const float ceiling : {-0.1f, -1.0f, -6.0f, -24.0f}) {
            Rig r;
            r.limiter(true, ceiling);
            set(r.p, P::kOutputGain, 24.0f);
            r.render(96000, 512);
            over = std::max({over, peakDb(r.out[0]) - ceiling, peakDb(r.out[1]) - ceiling});
        }
        check(over <= 0.01, "D1 +24 dB of Output Gain: sample peak never above the ceiling (-0.1 / -1 / -6 / -24)", "worst " + juce::String(over, 4) + " dB");

        // The meter shows the largest reduction since it was last at rest: one growing series of windows after another.
        double worst = 0.0;
        int windows = 0;
        for (int series = 0; series < 12; ++series) {
            Rig off, on;
            on.limiter(true, -10.0f - static_cast<float>(series));
            double want = 0.0;
            for (int w = 0; w < 10; ++w) {
                const size_t from = on.out[0].size();
                for (Rig* r : {&off, &on}) {
                    set(r->p, P::kOutputGain, static_cast<float>(w) - 9.0f);
                    for (int k = 0; k <= w % 5; ++k) r->run(256);
                }
                on.p.performHousekeeping();
                for (int c = 0; c < 2; ++c)
                    for (size_t i = from; i < on.out[0].size(); ++i)
                        if (std::abs(off.out[c][i]) > 1.0e-3f) want = std::max(want, -20.0 * std::log10(static_cast<double>(on.out[c][i]) / off.out[c][i]));
                worst = std::max(worst, std::abs(want - on.p.getLimiterReductionDb()));
                windows += want > 1.0;
            }
            if (series > 0) continue;
            set(on.p, P::kOutputGain, 12.0f); // enough reduction to watch it fall
            on.render(9600, 512);
            on.limiter(false, -10.0f);
            on.render(4800, 512);
            on.p.performHousekeeping(); // takes what the fade has left and may start the hold again
            const float held = on.p.getLimiterReductionDb();
            // The fall goes by the clock: a hundred calls (editors and the processor's timer) are not faster than a few.
            const auto start = juce::Time::getMillisecondCounter();
            for (int i = 0; i < 100; ++i) on.p.performHousekeeping();
            const bool holds = juce::Time::getMillisecondCounter() - start > 400 || on.p.getLimiterReductionDb() == held;
            juce::Thread::sleep(560);
            on.p.performHousekeeping();
            const float before = on.p.getLimiterReductionDb();
            const auto from = juce::Time::getMillisecondCounter();
            for (int i = 0; i < 100; ++i) on.p.performHousekeeping();
            juce::Thread::sleep(50);
            for (int i = 0; i < 100; ++i) on.p.performHousekeeping();
            const float fallen = before - on.p.getLimiterReductionDb(), ms = static_cast<float>(juce::Time::getMillisecondCounter() - from);
            check(held > 3.0f && holds && before > 0.0f && fallen > 0.0f && fallen <= 0.03f * (ms + 1.0f) + 1.0e-3f,
                  "D4 held 0.5 s, then falls 30 dB/s however often it is polled", juce::String(fallen, 2) + " dB in " + juce::String(ms) + " ms");
            juce::Thread::sleep(1000);
            on.p.performHousekeeping();
            check(on.p.getLimiterReductionDb() == 0.0f, "D3 meter 0 after the limiter was switched off");
        }
        check(worst <= 0.1 && windows > 40, "D2 meter = largest reduction found from the samples", "error " + juce::String(worst, 5) + " dB, " + juce::String(windows) + " limiting windows");
    }

    { // ---------------- automation
        Rig off, on;
        for (int b = 0; b < 400; ++b) {
            on.limiter(b / 23 % 2 == 0, -8.0f - 6.0f * static_cast<float>(std::sin(0.11 * b)));
            for (Rig* r : {&off, &on}) r->run(b % 7 == 0 ? 700 : 128);
        }
        check(equalsCore(on, off) && !same(on, off), "A1 switch and ceiling automated: the core with the values of each block");

        double worst = 0.0;
        for (int phase = 0; phase < 12; ++phase) {
            Rig r(48000.0, 64);
            r.in = [](long long i, int) { return 0.6f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 197.0 * static_cast<double>(i) / 48000.0)); };
            r.limiter(true, -12.0f);
            r.render(24000 + 64 * phase, 64);
            const size_t a = r.out[0].size();
            r.limiter(false, -12.0f);
            r.render(24000, 64);
            const size_t b = r.out[0].size();
            r.limiter(true, -12.0f);
            r.render(24000, 64);
            const double steady = maxStep(r.out[0], b - 9600, b);
            worst = std::max({worst, maxStep(r.out[0], a, b) / steady, maxStep(r.out[0], b, r.out[0].size()) / steady});
        }
        check(worst <= 1.25, "A2 off and on without a click", "step " + juce::String(worst, 3) + " x steady");
    }

    { // ---------------- state, presets, restart
        BuzzRigProcessor a, b;
        set(a, P::kLimOn, 1.0f);
        set(a, P::kLimCeiling, -7.3f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(stateOf(b) == saved && get(b, P::kLimOn) == 1.0f && std::abs(get(b, P::kLimCeiling) + 7.3f) < 1.0e-4f, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("lim")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        check(removed == 2 && get(b, P::kLimOn) == 0.0f && std::abs(get(b, P::kLimCeiling) + 1.0f) < 1.0e-5f, "Z2 an old project over an instance with the limiter on: off, -1 dBFS",
              juce::String(removed) + " / " + juce::String(get(b, P::kLimCeiling), 7));
        bool off = true;
        set(a, P::kLimCeiling, -7.0f);
        const float ceiling = get(a, P::kLimCeiling);
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kLimOn, 1.0f);
            a.setCurrentProgram(i);
            off = off && get(a, P::kLimOn) == 1.0f && get(a, P::kLimCeiling) == ceiling;
        }
        check(off, "Z3 the limiter is the user's: no factory preset touches it (24-presets, R29)");

        Rig used, fresh;
        used.limiter(true, -20.0f);
        fresh.limiter(true, -20.0f);
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* r : {&used, &fresh}) r->render(24000, 512);
        check(same(used, fresh), "Z4 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- real time
        Rig r;
        r.limiter(true, -10.0f);
        r.render(4800, 512);
        g_allocs = 0;
        for (int b = 0; b < 300; ++b) { r.limiter(b % 40 < 30, -10.0f - static_cast<float>(b % 9)); r.run(b % 5 ? 64 : 900); }
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
    }

    { // ---------------- editor
        Rig r;
        r.limiter(true, -14.0f);
        r.render(24000, 512);
        r.p.performHousekeeping(); // the 20 Hz timer of the processor, also without a window
        r.in = [](long long, int) { return 0.0f; };
        r.render(48000, 512);
        r.p.performHousekeeping();
        juce::Thread::sleep(1100); // the hold and the fall
        r.p.performHousekeeping();
        const auto before = stateOf(r.p);
        auto editor = std::make_unique<BuzzRigEditor>(r.p);
        editor->setVisible(true);
        auto* on = dynamic_cast<juce::Button*>(byId(*editor, P::kLimOn));
        auto* ceiling = dynamic_cast<juce::Slider*>(byId(*editor, P::kLimCeiling));
        auto* meter = dynamic_cast<buzzrig::LimiterMeter*>(byId(*editor, "limMeter"));
        check(on && ceiling && meter && on->isShowing() == meter->isShowing() && on->isVisible() && ceiling->isVisible() && meter->isVisible(), "E1 switch, ceiling and meter in the top bar");
        if (on && ceiling && meter) {
            r.run(512);
            tick(*editor);
            check(meter->shownDb() == 0.0f, "E2 what happened before the window opened is not shown", juce::String(meter->shownDb()));
            check(stateOf(r.p) == before, "E3 opening the window leaves the state byte-identical");
            check(on->getTooltip().contains("sample peak") && ceiling->getTooltip().contains("dBFS"), "E4 the tooltips name the unit: dBFS, sample peak");
            r.in = [](long long i, int) { return 0.7f * static_cast<float>(std::sin(0.02 * static_cast<double>(i))); };
            r.render(9600, 512);
            r.p.performHousekeeping();
            BuzzRigEditor second(r.p); // two views of one instance
            for (int i = 0; i < 3; ++i) { tick(second); tick(*editor); }
            const float shownThere = dynamic_cast<buzzrig::LimiterMeter*>(byId(second, "limMeter"))->shownDb();
            const float want = static_cast<float>(20.0 * std::log10(0.7)) + 14.0f;
            check(std::abs(meter->shownDb() - want) <= 0.1f && shownThere == meter->shownDb(), "E5 the reduction is shown, the same in two editors of one instance", juce::String(meter->shownDb(), 2) + " / " + juce::String(want, 2));
            if (argc > 1) {
                const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getChildFile("limiter.png");
                file.deleteFile();
                juce::FileOutputStream stream(file);
                juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds(), true, 2.0f), stream);
            }
            on->setToggleState(false, juce::sendNotificationSync);
            ceiling->setValue(-3.0, juce::sendNotificationSync);
            check(get(r.p, P::kLimOn) == 0.0f && std::abs(get(r.p, P::kLimCeiling) + 3.0f) < 1.0e-4f, "E6 the controls write the parameters");
            r.render(9600, 512);
            r.p.performHousekeeping();
            juce::Thread::sleep(1100);
            r.p.performHousekeeping();
            tick(*editor);
            check(meter->shownDb() == 0.0f, "E7 the meter returns to 0");
        }
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
