// buzzrig_rig_ab_test — v3 card 24-rig-ab: two sides of the whole rig in the real processor.
//
// Acceptance bounds, fixed before the first run:
//   * equal sides: opened on A = opened on B, and 20 switches = no switch, bit for bit;
//   * a refused switch (file missing, broken, or broken after it was checked) leaves the state of both sides as it was; when the
//     file is missing or broken from the start the playing side goes on bit for bit;
//   * a side opened from the project on B = the same rig saved from an instance that never had two sides, bit for bit;
//   * 20 switches between sides of different latency: around each switch (20 ms before .. 500 ms after) the largest sample step
//     is <= 1.25 x the larger one of the two steady renders in the same window, + 1e-4;
//   * the gap (output exactly 0) of a switch without files: <= 120 ms, with Transpose HQ on either side <= 250 ms;
//   * nothing of the old side gets into the echo of the new one: <= -80 dBFS after the switch on silence;
//   * no operator new in processBlock. argv[1]: DI WAV (48 kHz mono or stereo) for the switches; without it plucks are used.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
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
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }

bool pump(BuzzRigProcessor& p, const std::function<bool()>& done, int timeoutMs = 20000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
    }
    return true;
}
void pumpFor(BuzzRigProcessor& p, int ms) {
    const auto t0 = juce::Time::getMillisecondCounter();
    pump(p, [&] { return juce::Time::getMillisecondCounter() - t0 >= static_cast<juce::uint32>(ms); });
}
void settle(BuzzRigProcessor& p) { // files in, switch over (no audio needed)
    pump(p, [&] {
        bool busy = p.getAbStatus().busy || p.isPedalNamLoadPending();
        for (int i = 0; i < 4; ++i) busy = busy || p.isNamLoadPending(i);
        for (int i = 0; i < 2; ++i) busy = busy || p.isCabIrLoadPending(i);
        return !busy;
    });
    pumpFor(p, 30); // completions
}
void select(BuzzRigProcessor& p, int side) { p.selectAbSide(side); settle(p); }

std::vector<float> g_di; // 48 kHz mono, empty = plucks
float input(long long i, double sr) {
    if (!g_di.empty()) return g_di[static_cast<size_t>(i) % g_di.size()];
    const double t = static_cast<double>(i % 9000) / sr;
    return static_cast<float>(0.4 * std::exp(-t * 6.0) * (std::sin(690.0 * t) + 0.4 * std::sin(2070.0 * t)));
}
float sine(long long i, double sr) { return 0.2f * static_cast<float>(std::sin(6.283185307179586 * 197.0 * static_cast<double>(i) / sr)); }

using Out = std::vector<float>;
struct Player {
    BuzzRigProcessor& p;
    double sr;
    int prepared;
    long long pos = 0;
    std::function<float(long long, double)> in = input;
    Out out;
    Player(BuzzRigProcessor& proc, double rate, int block) : p(proc), sr(rate), prepared(block) {
        p.setRateAndBufferSizeDetails(sr, prepared);
        p.prepareToPlay(sr, prepared);
    }
    void run(int n) {
        juce::AudioBuffer<float> buf(2, n);
        juce::MidiBuffer midi;
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c) buf.setSample(c, i, in(pos + i, sr));
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + n);
        pos += n;
    }
    void render(int total, int block, bool housekeeping = true) { // block 0: uneven lengths, some longer than prepared
        static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
        for (int done = 0, k = 0; done < total; ++k) {
            const int n = std::min(block > 0 ? block : kUneven[k % 7], total - done);
            run(n);
            if (housekeeping) {
                CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, true);
                p.performHousekeeping();
            }
            done += n;
        }
    }
};
double maxStep(const Out& v, long long from, long long to) {
    double worst = 0.0;
    for (long long i = std::max<long long>(from, 1); i < std::min<long long>(to, static_cast<long long>(v.size())); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[static_cast<size_t>(i)] - v[static_cast<size_t>(i - 1)])));
    return worst;
}
double peak(const Out& v, size_t from) {
    double worst = 0.0;
    for (size_t i = from; i < v.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(v[i])));
    return worst;
}
Out fresh(const juce::MemoryBlock& state, double sr, int block, int n) {
    BuzzRigProcessor p;
    load(p, state);
    settle(p);
    Player player(p, sr, block);
    player.render(n, block);
    return player.out;
}

juce::File g_temp;
juce::File writeIr(const juce::String& name, float decay) {
    juce::AudioBuffer<float> b(1, 1024);
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample(0, i, std::exp(-decay * static_cast<float>(i)) * (i % 3 ? -0.3f : 0.6f));
    const auto file = g_temp.getChildFile(name);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(file.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()); }
    return file;
}
juce::File model(const char* source, const char* name) {
    const auto to = g_temp.getChildFile(name);
    juce::File(BUZZRIG_NAM_MODELS).getChildFile(source).copyFileTo(to);
    return to;
}

// Side A: built-in Hot, Drive, IR 1. Side B: a WaveNet capture on RUST, another as the pedal, IR 2, WOW, Delay, EQ at the end, Radio, more latency.
void fillA(BuzzRigProcessor& p, const juce::File& ir) {
    set(p, P::kOdOn, 1.0f);
    set(p, P::kAmpGain, 6.0f);
    p.loadCabIrFileAsync(0, ir, "IR one");
    settle(p);
}
void fillB(BuzzRigProcessor& p, const juce::File& amp, const juce::File& pedal, const juce::File& ir) {
    p.loadNamFileAsync(1, amp, "Amp two", 7, 8);
    p.loadPedalNamFileAsync(pedal, "Pedal two");
    p.loadCabIrFileAsync(0, ir, "IR two");
    p.loadCabIrFileAsync(1, ir, "IR two");
    settle(p);
    set(p, P::kAmpChannel, 1.0f);
    set(p, P::kOdOn, 0.0f);
    set(p, P::kAmpGain, 3.5f);
    set(p, P::kWowOn, 1.0f);
    set(p, P::kWowPedal, 20.0f);
    set(p, P::kDlyOn, 1.0f);
    set(p, P::kTranspose, -2.0f);
    set(p, P::kEqPosition, 1.0f); // 12-eq-position: A has it before the Cab
    set(p, P::kEqBand[3], 5.0f);
    set(p, P::kRadioBypass, 0.0f); // 15-radio-int, half mixed so that the rest of the side is still heard
    set(p, P::kRadioMix, 50.0f);
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    g_temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("rig-ab-test");
    g_temp.deleteRecursively();
    g_temp.createDirectory();
    if (argc > 1) {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
        if (std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(file)); r != nullptr) {
            juce::AudioBuffer<float> b(static_cast<int>(r->numChannels), static_cast<int>(std::min<juce::int64>(r->lengthInSamples, 48000 * 30)));
            r->read(&b, 0, b.getNumSamples(), 0, true, true);
            const auto* d = b.getReadPointer(0); // from the first note on
            const auto* note = std::find_if(d, d + b.getNumSamples(), [](float v) { return std::abs(v) > 0.05f; });
            g_di.assign(note - std::min<std::ptrdiff_t>(note - d, 2400), d + b.getNumSamples());
        }
        check(!g_di.empty(), "DI read", juce::String(static_cast<int>(g_di.size())));
    }
    const auto ampModel = model("wavenet_a1_standard.nam", "amp.nam"), pedalModel = model("lstm.nam", "pedal.nam");
    const auto ir1 = writeIr("one.wav", 0.02f), ir2 = writeIr("two.wav", 0.006f);

    // ---------------- S: an empty side and equal sides
    {
        BuzzRigProcessor p;
        const auto before = stateOf(p);
        auto ab = p.getAbStatus();
        check(ab.active == 0 && ab.otherEmpty && !ab.busy && xmlOf(p)->getChildByName("AB_SIDES") == nullptr,
              "S1 a new instance plays A, B is empty and the state says nothing about sides");
        p.copyAbSide(1);
        check(p.getAbStatus().error.isNotEmpty() && stateOf(p) == before, "S2 copying the empty side is refused, nothing changes", p.getAbStatus().error);
        p.selectAbSide(1);
        ab = p.getAbStatus();
        check(ab.active == 1 && !ab.otherEmpty && !ab.busy && ab.error.isEmpty(), "S3 the empty side starts as a copy, at once");
        const auto onB = stateOf(p);
        p.selectAbSide(0);
        const auto onA = stateOf(p);
        for (int block : {64, 512})
            check(fresh(onA, 48000.0, block, 24000) == fresh(onB, 48000.0, block, 24000) && fresh(before, 48000.0, block, 24000) == fresh(onB, 48000.0, block, 24000),
                  "S4 equal sides sound the same, block " + juce::String(block));
    }
    {
        Out got[2];
        for (int k = 0; k < 2; ++k) {
            BuzzRigProcessor p;
            fillA(p, ir1);
            set(p, P::kDlyOn, 1.0f);
            Player player(p, 48000.0, 256);
            for (int i = 0; i < 21; ++i) {
                player.render(4096, 256);
                if (k == 1 && i < 20) p.selectAbSide(1 - p.getAbStatus().active);
            }
            got[k] = player.out;
        }
        check(got[0] == got[1] && peak(got[0], 0) > 0.01, "S5 20 switches between equal sides under sound: not a sample changes");
    }

    // ---------------- D: different sides
    juce::MemoryBlock onA, onB; // the project with both sides
    {
        BuzzRigProcessor p;
        fillA(p, ir1);
        p.getMidiLearn().set(40, P::kAmpBass);
        p.setUiScalePercent(150);
        p.setCurrentProgram(p.getCurrentProgram());
        fillA(p, ir1);
        const auto aloneA = xmlOf(p);
        p.selectAbSide(1);
        settle(p);
        fillB(p, ampModel, pedalModel, ir2);
        set(p, P::kInputGain, 3.0f);
        set(p, P::kLimOn, 1.0f);
        set(p, P::kGateThresh, -61.0f);
        select(p, 0); // the stored side also holds the common values, as they were when it was left: bring both up to date
        select(p, 1);
        onB = stateOf(p);
        const int latencyB = [&] { BuzzRigProcessor q; load(q, onB); settle(q); return q.getLatencySamples(); }();
        const int program = p.getCurrentProgram();
        select(p, 0);
        onA = stateOf(p);
        check(p.getAbStatus().active == 0 && p.getAbStatus().error.isEmpty(), "D1 back on A", p.getAbStatus().error);
        check(std::abs(get(p, P::kInputGain) - 3.0f) < 0.01f && get(p, P::kLimOn) == 1.0f && std::abs(get(p, P::kGateThresh) + 61.0f) < 0.01f,
              "D2 input, gate and limiter are common to both sides");
        check(p.getMidiLearn().ccFor(P::kAmpBass) == 40 && p.getUiScalePercent() == 150 && p.getCurrentProgram() == program,
              "D3 MIDI Learn, scale and program are kept");
        bool shared = true, own = true;
        const auto nowA = xmlOf(p);
        for (auto* e : aloneA->getChildWithTagNameIterator("PARAM")) {
            const auto id = e->getStringAttribute("id");
            const bool common = std::any_of(std::begin(buzzrig::kAbSharedParams), std::end(buzzrig::kAbSharedParams), [&](const char* s) { return id == s; });
            const bool same = nowA->getChildByAttribute("id", id)->getStringAttribute("value") == e->getStringAttribute("value");
            if (!common) own = own && same;
        }
        for (const char* id : buzzrig::kAbSharedParams) shared = shared && p.getAPVTS().getParameter(id) != nullptr;
        check(own && shared, "D4 every other parameter of A is as it was left; every id of the common list exists");
        check(nowA->getChildByName("CAB_SLOTS")->isEquivalentTo(aloneA->getChildByName("CAB_SLOTS"), true) && !p.getNamSlotInfo(1).hasModel
                  && !p.getPedalNamInfo().hasModel && p.getNamSlotInfo(1).filePath.isEmpty(), "D5 slots of A: its IR, no model of B left");
        select(p, 1);
        check(stateOf(p) == onB, "D6 A and B again: the project is byte for byte the same");
        check(p.getLatencySamples() == latencyB, "D7 latency of B", juce::String(p.getLatencySamples()) + " / " + juce::String(latencyB));
        check(p.getNamSlotInfo(1).displayName == "Amp two" && p.getPedalNamInfo().displayName == "Pedal two" && p.getCabSlotInfo(0).displayName == "IR two",
              "D8 models and IR of B");

        set(p, P::kAmpGain, 9.0f); // as automation would
        select(p, 0);
        check(std::abs(get(p, P::kAmpGain) - 6.0f) < 0.01f, "D9 a change made on B does not reach A");
        select(p, 1);
        check(std::abs(get(p, P::kAmpGain) - 9.0f) < 0.01f, "D10 and is there again on B");
        load(p, onB); // undo of the host restores a whole state
        settle(p);
        check(stateOf(p) == onB && p.getAbStatus().active == 1, "D11 a restored state brings back both sides and the active one");
        load(p, onA);
        settle(p);
        check(stateOf(p) == onA && !p.getNamSlotInfo(1).hasModel, "D12 undo of the switch itself: A without the models of B");
    }
    // ---------------- O: save and open
    for (int side = 0; side < 2; ++side) {
        const auto& state = side == 0 ? onA : onB;
        const juce::String name = side == 0 ? "A" : "B";
        BuzzRigProcessor p;
        load(p, state);
        settle(p);
        check(stateOf(p) == state && p.getAbStatus().active == side && !p.getAbStatus().otherEmpty, "O1 save, open, save on " + name);
        select(p, 1 - side);
        check(stateOf(p) == (side == 0 ? onB : onA), "O2 the other side comes out of the project opened on " + name);
        // the same rig without a second side
        auto single = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
        single->deleteAllChildElementsWithTagName("AB_SIDES");
        juce::MemoryBlock alone;
        juce::AudioProcessor::copyXmlToBinary(*single, alone);
        for (double sr : {44100.0, 48000.0, 96000.0})
            check(fresh(state, sr, 256, 24000) == fresh(alone, sr, 256, 24000), "O3 side " + name + " sounds as the rig alone, " + juce::String(sr));
        load(p, alone);
        settle(p);
        check(p.getAbStatus().active == 0 && p.getAbStatus().otherEmpty && stateOf(p) == alone, "O4 a project without sides opens with an empty B and saves as before");
    }
    check(fresh(onA, 48000.0, 256, 24000) != fresh(onB, 48000.0, 256, 24000), "O5 (control) the sides sound different");

    // ---------------- E: files that are gone or broken
    for (int kind = 0; kind < 4; ++kind) {
        static const char* kKinds[] = {"missing model", "broken model", "missing IR", "broken IR"};
        const auto& file = kind < 2 ? ampModel : ir2;
        const auto keep = g_temp.getChildFile("keep");
        file.copyFileTo(keep);
        Out got[2];
        juce::String error;
        bool untouched = false;
        for (int k = 0; k < 2; ++k) {
            BuzzRigProcessor p;
            load(p, onA);
            settle(p);
            if (k == 1) {
                if (kind % 2 == 0) file.deleteFile(); else file.replaceWithText("{ \"not\": \"a model\"");
            }
            Player player(p, 48000.0, 256);
            player.render(9600, 256);
            if (k == 1) p.selectAbSide(1);
            for (int i = 0; i < 60; ++i) {
                player.render(480, 256);
                if (k == 1) pumpFor(p, p.getAbStatus().busy ? 40 : 2); // a broken IR is refused after it was read
            }
            got[k] = player.out;
            if (k == 1) {
                error = p.getAbStatus().error;
                untouched = !p.getAbStatus().busy && p.getAbStatus().active == 0 && stateOf(p) == onA;
            }
        }
        check(got[0] == got[1], juce::String("E1 ") + kKinds[kind] + ": the playing side goes on bit for bit");
        check(untouched && error.isNotEmpty(), juce::String("E2 ") + kKinds[kind] + ": reported, both sides kept", error);
        file.deleteFile();
        keep.moveFileTo(file);
    }
    for (bool gone : {false, true}) { // the file fails after it was checked: the switch is on its way back in silence
        const auto keep = g_temp.getChildFile("keep");
        ampModel.copyFileTo(keep);
        BuzzRigProcessor p;
        load(p, onA);
        settle(p);
        Player player(p, 48000.0, 256);
        player.render(9600, 256);
        p.selectAbSide(1);
        bool cut = false;
        for (int i = 0; i < 4000 && p.getAbStatus().busy; ++i) {
            player.run(256);
            if (!cut && player.out.back() == 0.0f) { // faded out, not yet exchanged
                if (gone) ampModel.deleteFile(); else ampModel.replaceWithText("{ }");
                cut = true;
            }
            pumpFor(p, 1);
        }
        player.render(24000, 256);
        const auto ab = p.getAbStatus();
        check(cut && !ab.busy && ab.active == 0 && ab.error.isNotEmpty() && stateOf(p) == onA,
              juce::String("E3 file ") + (gone ? "deleted" : "broken") + " during the switch: back on A, both sides kept", ab.error);
        check(peak(player.out, player.out.size() - 12000) > 0.001, "E4 and A sounds again");
        ampModel.deleteFile();
        keep.moveFileTo(ampModel);
    }

    // ---------------- C: 20 switches under sound
    // `splice`: WOW and OCT on B. Where their engine cuts depends on what it has heard since it was started, so on a DI even two
    // instances that never switched differ by more than the 1.25. A step above the bound is then held against ONE matching restart
    // of the same side alone (selected from 72 starts 64 samples apart by lowest waveform RMSE on the sounding window, independent
    // of the candidate spike), never against the maximum across all 72 starts (09-ab-click).
    struct Case { const char* name; double sr; int block; bool hq, sineIn, files; bool splice = true; };
    for (const Case& c : {Case{"live", 48000.0, 512, false, false, false}, {"live", 48000.0, 64, false, false, false}, {"live", 44100.0, 0, false, false, false},
                          {"live", 96000.0, 512, false, false, false}, {"HQ on B", 48000.0, 512, true, false, false}, {"HQ on B, tone", 48000.0, 256, true, true, false},
                          {"tone", 48000.0, 64, false, true, false}, {"no splice", 48000.0, 512, false, false, false, false}, {"no splice", 48000.0, 64, false, false, false, false},
                          {"no splice", 44100.0, 0, false, false, false, false}, {"no splice", 96000.0, 512, false, false, false, false},
                          {"no splice, HQ on B", 48000.0, 512, true, false, false, false}, {"NAM and IR", 48000.0, 512, false, false, true}, {"NAM and IR", 44100.0, 256, false, false, true},
                          {"NAM and IR, tone", 48000.0, 256, false, true, true}}) {
        BuzzRigProcessor p;
        if (c.files) {
            load(p, onA);
        } else {
            set(p, P::kGateThresh, -96.0f);
            set(p, P::kAmpChannel, 0.0f);
            p.selectAbSide(1);
            set(p, P::kAmpChannel, 2.0f);
            set(p, P::kWowOn, c.splice ? 1.0f : 0.0f);
            set(p, P::kOctOn, c.splice ? 1.0f : 0.0f);
            set(p, P::kPitchHq, c.hq ? 1.0f : 0.0f);
            set(p, P::kChugAdvEngine, 1.0f);
            set(p, P::kDlyOn, 1.0f);
            set(p, P::kRevOn, 1.0f);
            p.loadBuiltinCab(0, 1);
            p.selectAbSide(0);
        }
        settle(p);
        const auto state = stateOf(p);
        const int every = static_cast<int>(c.sr * (c.files ? 1.2 : 0.7));
        const auto in = c.sineIn ? sine : input;
        auto alone = [&](int side, long long from, long long to) { // never switched while it plays
            BuzzRigProcessor q;
            load(q, state);
            settle(q);
            select(q, side);
            Player player(q, c.sr, c.block > 0 ? c.block : 512);
            player.in = in;
            player.pos = from;
            player.render(static_cast<int>(to - from), c.block);
            player.out.insert(player.out.begin(), static_cast<size_t>(from), 0.0f);
            return std::move(player.out);
        };
        const Out steady[2] = {alone(0, 0, 21LL * every), alone(1, 0, 21LL * every)};
        Player player(p, c.sr, c.block > 0 ? c.block : 512);
        player.in = in;
        std::vector<long long> at;
        int done = 0;
        g_allocs = 0;
        for (int i = 0; i < 21; ++i) {
            const auto until = static_cast<long long>(i + 1) * every;
            while (player.pos < until) {
                player.render(static_cast<int>(std::min<long long>(c.block > 0 ? c.block : 900, until - player.pos)), c.block);
                if (c.files && p.getAbStatus().busy) pumpFor(p, 3); // files are read in real time
            }
            if (p.getAbStatus().active == i % 2 && !p.getAbStatus().busy) ++done;
            if (i < 20) { at.push_back(player.pos); p.selectAbSide(1 - p.getAbStatus().active); }
        }
        std::map<std::pair<size_t, int>, std::vector<Out>> runCache;
        auto selectBestRun = [&](size_t k, int s, long long on, int side, long long to,
                                 const Out& sig, long long wFrom, long long wTo) -> const Out* {
            auto key = std::make_pair(k, s);
            auto it = runCache.find(key);
            if (it == runCache.end()) {
                std::vector<Out> vec;
                vec.reserve(72);
                for (int n = 0; n < 72; ++n)
                    vec.push_back(alone(side, on + 64 * n, to));
                it = runCache.emplace(key, std::move(vec)).first;
            }
            double bestRmse = 1e30;
            const Out* best = nullptr;
            for (const auto& r : it->second) {
                double sse = 0.0;
                long long cnt = 0;
                for (long long j = wFrom; j < wTo; j += 4) {
                    const double d = static_cast<double>(sig[static_cast<size_t>(j)] - r[static_cast<size_t>(j)]);
                    sse += d * d;
                    ++cnt;
                }
                const double rmse = cnt > 0 ? std::sqrt(sse / cnt) : 1e30;
                if (rmse < bestRmse) {
                    bestRmse = rmse;
                    best = &r;
                }
            }
            return best;
        };
        auto evalC2 = [&](const Out& sig, int* outRestarted = nullptr, long long* outMaxPos = nullptr) {
            double worstVal = 0.0;
            int restarted = 0;
            long long worstPos = -1;
            const auto near = static_cast<long long>(0.01 * c.sr);
            for (size_t k = 0; k < at.size(); ++k) {
                const auto t = at[k];
                const auto from = t - static_cast<long long>(0.02 * c.sr), to = t + static_cast<long long>(0.5 * c.sr);
                const double bound = 1.25 * std::max(maxStep(steady[0], from, to), maxStep(steady[1], from, to)) + 1e-4;
                auto silent = t; // up to here the old side is heard
                while (silent < to && sig[static_cast<size_t>(silent)] != 0.0f) ++silent;
                const Out* bestRun[2] = {nullptr, nullptr}; // the side that was left, the side that was switched to
                bool searched[2] = {false, false};
                for (auto i = from; i < to; ++i) {
                    const double step = maxStep(sig, i, i + 1);
                    double limit = bound;
                    if (step > bound && c.splice && !c.files) {
                        const int s = i >= silent ? 1 : 0;
                        if (!searched[s]) {
                            searched[s] = true;
                            ++restarted;
                            const long long on = s == 1 ? t : k > 0 ? at[k - 1] : 0;
                            const int side = static_cast<int>(s == 1 ? (k + 1) % 2 : k % 2);
                            const long long wFrom = s == 1 ? std::min(to, silent + static_cast<long long>(0.09 * c.sr)) : from;
                            const long long wTo = s == 1 ? to : std::min(to, t);
                            bestRun[s] = selectBestRun(k, s, on, side, to, sig, wFrom, wTo);
                        }
                        if (bestRun[s] != nullptr)
                            limit = std::max(limit, 1.25 * maxStep(*bestRun[s], i - near, i + near) + 1e-4);
                    }
                    const double ratio = step / limit;
                    if (ratio > worstVal) {
                        worstVal = ratio;
                        worstPos = i;
                    }
                }
            }
            if (outRestarted != nullptr) *outRestarted = restarted;
            if (outMaxPos != nullptr) *outMaxPos = worstPos;
            return worstVal;
        };
        int restarted = 0;
        const double worst = evalC2(player.out, &restarted);
        double gap = 0.0, intoB = 1e9;
        for (size_t k = 0; k < at.size(); ++k) {
            const auto t = at[k];
            const auto from = t - static_cast<long long>(0.02 * c.sr);
            long long zeros = 0;
            for (auto i = from; i < t + every && i < static_cast<long long>(player.out.size()); ++i)
                if (player.out[static_cast<size_t>(i)] == 0.0f) ++zeros;
            const double ms = 1000.0 * static_cast<double>(zeros) / c.sr;
            gap = std::max(gap, ms);
            if (k % 2 == 0) intoB = std::min(intoB, ms);
        }
        const juce::String name = juce::String(c.name) + ", " + juce::String(c.sr) + " Hz, block " + (c.block > 0 ? juce::String(c.block) : "uneven");
        check(done == 21, "C1 20 switches done: " + name, juce::String(done));
        check(worst <= 1.0, "C2 no click: " + name, "largest step / bound " + juce::String(worst, 3)
                  + (restarted > 0 ? ", held against restarts of the side: " + juce::String(restarted) + " of 20" : juce::String()));
        // Pinned sensitivity controls on the canonical Splice mode (09-ab-click).
        if (c.splice && !c.files && !c.hq && !c.sineIn && c.sr == 48000.0 && c.block == 512 && !g_di.empty()) {
            Out largeClick = player.out;
            largeClick[static_cast<size_t>(at[0] + 4300)] += 0.8f;
            const double largeRatio = evalC2(largeClick);
            check(largeRatio > 1.0, "C2a (control) large click (+0.8 at[0]+4300) caught: " + name,
                  "largest step / bound " + juce::String(largeRatio, 3));

            // Small click (0.006) at the active Splice splice-peak on switch k=10 (independent of minor sample shifts).
            const auto t10 = at[10];
            const auto from10 = t10 - static_cast<long long>(0.02 * c.sr), to10 = t10 + static_cast<long long>(0.5 * c.sr);
            const double bound10 = 1.25 * std::max(maxStep(steady[0], from10, to10), maxStep(steady[1], from10, to10)) + 1e-4;
            long long spikePos = t10 + 9473;
            double bestSpike = 0.0;
            for (long long i = t10 + 9000; i < t10 + 10000 && i < to10; ++i) {
                const double s = maxStep(player.out, i, i + 1);
                if (s > bound10 && s > bestSpike) { bestSpike = s; spikePos = i; }
            }
            Out smallClick = player.out;
            const float delta = (smallClick[static_cast<size_t>(spikePos)] >= smallClick[static_cast<size_t>(spikePos - 1)]) ? 0.006f : -0.006f;
            smallClick[static_cast<size_t>(spikePos)] += delta;
            const double smallRatio = evalC2(smallClick);
            check(smallRatio > 1.0, "C2b (control) small click (0.006 on k=10 splice peak) caught: " + name,
                  "at[10]+" + juce::String(spikePos - t10) + ", step / bound " + juce::String(smallRatio, 3));
        }
        if (c.files) std::cout << "      longest gap " << gap << " ms of audio (files are read meanwhile, not to scale)\n";
        else check(gap <= (c.hq ? 250.0 : 120.0), "C3 gap: " + name, juce::String(gap, 1) + " ms");
        if (c.hq) check(intoB >= 150.0, "C3b Transpose HQ of the new side is given time to fill: " + name, juce::String(intoB, 1) + " ms");
        check(g_allocs == 0, "C4 no allocation in processBlock: " + name, juce::String(g_allocs.load()));
    }
    { // the old side does not get into the echo of the new one
        BuzzRigProcessor p;
        for (auto* id : {P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kDoublerOn}) set(p, id, 0.0f);
        set(p, P::kGateThresh, -96.0f);
        p.selectAbSide(1);
        for (auto* id : {P::kDlyOn, P::kRevOn, P::kRdlOn}) set(p, id, 1.0f);
        set(p, P::kDlyMix, 100.0f);
        set(p, P::kDlyFb, 60.0f);
        p.selectAbSide(0);
        settle(p);
        Player player(p, 48000.0, 128);
        player.in = [](long long i, double sr) { return i < 48000 ? sine(i, sr) : 0.0f; };
        player.render(47900, 128);
        const double before = peak(player.out, 0);
        p.selectAbSide(1);
        const auto from = player.out.size() + 480 + 128 * 3;
        player.render(48000 * 3, 128);
        const double after = juce::Decibels::gainToDecibels(peak(player.out, from), -200.0);
        check(before > 0.1 && p.getAbStatus().active == 1 && after <= -80.0, "C5 no echo of the old side", juce::String(after, 1) + " dBFS");
    }

    // ---------------- K: copies, presets, interruptions
    {
        BuzzRigProcessor p;
        load(p, onA);
        settle(p);
        p.copyAbSide(1); // B > A while A plays
        settle(p);
        const auto a = xmlOf(p);
        const auto* b = a->getChildByName("AB_SIDES")->getFirstChildElement();
        check(p.getAbStatus().active == 0 && p.getNamSlotInfo(1).displayName == "Amp two" && std::abs(get(p, P::kAmpGain) - 3.5f) < 0.01f
                  && b->getChildByName("CAB_SLOTS")->isEquivalentTo(a->getChildByName("CAB_SLOTS"), true),
              "K1 B > A while A plays: A becomes B, stays active");
        set(p, P::kAmpGain, 1.0f);
        p.copyAbSide(0); // A > B
        set(p, P::kAmpGain, 2.0f);
        select(p, 1);
        check(std::abs(get(p, P::kAmpGain) - 1.0f) < 0.01f, "K2 A > B stores what plays, later turns of A do not follow");

        { // 16-ui-rig-safe: a plan is good for the rigs it was made for
            load(p, onA);
            settle(p);
            const auto stale = p.planAbCopy(0);
            select(p, 1);
            const auto swapped = stateOf(p);
            const bool late = p.copyAbSide(stale), kept = stateOf(p) == swapped && p.getAbStatus().error.isEmpty();
            select(p, 0);
            const bool again = p.copyAbSide(stale); // the same two sides are back, but the rig has been loaded anew
            p.selectAbSide(1);
            const auto during = p.planAbCopy(0);
            const bool busy = p.getAbStatus().busy && !p.copyAbSide(during);
            settle(p);
            const bool arrived = p.getAbStatus().active == 1 && p.getAbStatus().error.isEmpty() && stateOf(p) == swapped;
            const auto fresh = p.planAbCopy(1);
            const bool copied = fresh.replaces && p.copyAbSide(fresh);
            settle(p);
            const auto both = xmlOf(p);
            check(stale.replaces && !late && kept && !again && busy && arrived && copied
                      && both->getChildByName("AB_SIDES")->getFirstChildElement()->getChildByName("NAM_SLOTS")->isEquivalentTo(both->getChildByName("NAM_SLOTS"), true),
                  "K2a a copy agreed for other rigs, or during a switch, is refused; a fresh one goes through");
            BuzzRigProcessor single;
            check(!single.planAbCopy(0).replaces && !single.planAbCopy(1).replaces, "K2b nothing to lose while one side is empty");
        }

        load(p, onA);
        settle(p);
        const auto file = g_temp.getChildFile("side.buzzpreset");
        check(p.saveUserPreset(file).isEmpty() && !file.loadFileAsString().contains("AB_SIDES"), "K3 a preset holds the playing side only");
        const auto other = xmlOf(p)->getChildByName("AB_SIDES")->toString();
        set(p, P::kAmpGain, 0.5f);
        check(p.loadUserPreset(file).isEmpty() && std::abs(get(p, P::kAmpGain) - 6.0f) < 0.01f
                  && xmlOf(p)->getChildByName("AB_SIDES")->toString() == other, "K4 a preset loads into the playing side, the other one stays");
        settle(p);

        p.selectAbSide(1); // files to read, so it is under way
        const bool busy = p.getAbStatus().busy;
        p.selectAbSide(0);
        settle(p);
        check(busy && stateOf(p) == onA, "K5 clicked back before the exchange: nothing changed");

        Player player(p, 48000.0, 256);
        player.render(4800, 256);
        p.selectAbSide(1);
        for (int i = 0; i < 4000 && peak(player.out, player.out.size() - 256) > 0.0; ++i) { player.run(256); pumpFor(p, 1); }
        BuzzRigProcessor plain;
        const auto old = stateOf(plain);
        load(p, old); // the host opens another state in the middle of the switch
        settle(p);
        player.render(24000, 256);
        check(p.getAbStatus().active == 0 && p.getAbStatus().otherEmpty && !p.getAbStatus().busy && peak(player.out, player.out.size() - 9600) > 0.001,
              "K6 a project opened during a switch wins and sounds");

        load(p, onA);
        settle(p);
        p.selectAbSide(1);
        p.releaseResources(); // the host stops and starts again in the middle
        Player again(p, 48000.0, 256);
        for (int i = 0; i < 4000 && p.getAbStatus().busy; ++i) { again.run(256); pumpFor(p, 1); }
        again.render(24000, 256);
        check(stateOf(p) == onB && peak(again.out, again.out.size() - 9600) > 0.001, "K7 prepareToPlay during a switch");

        load(p, onA);
        settle(p);
        p.loadNamFileAsync(2, pedalModel, "late pick"); // still being read when the side is left
        p.selectAbSide(1);
        settle(p);
        const bool onSideB = p.getAbStatus().active == 1 && !p.getNamSlotInfo(2).hasModel;
        select(p, 0);
        check(onSideB && p.getNamSlotInfo(2).displayName == "late pick", "K8 a file picked just before the switch belongs to the side that was left");

        // a side saved by an older build: parameters it did not know get their defaults, an old version is migrated
        auto x = juce::AudioProcessor::getXmlFromBinary(onA.getData(), static_cast<int>(onA.getSize()));
        auto* rig = x->getChildByName("AB_SIDES")->getFirstChildElement();
        rig->removeChildElement(rig->getChildByAttribute("id", P::kSubLevel), true);
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary(*x, m);
        load(p, m);
        settle(p);
        set(p, P::kSubLevel, 40.0f);
        select(p, 1);
        check(get(p, P::kSubLevel) == 0.0f, "K9 a parameter missing in the stored side takes its default, not the value of the other side");
    }
    g_temp.deleteRecursively();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
