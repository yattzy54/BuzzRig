// buzzrig_cab_slots_connect_test - v3 card 11-mir-dsp: cab slots A..F in the real processor. The slots themselves are covered by
// buzzrig_cab_slots_test (DualCabIR alone).
//
// Acceptance, fixed before the first run. "Cab chain" = every other section off, so that the block size may matter only in the Cab.
//   * the 40 parameters stand at the end, in the order of the report, with hint 12 and off; empty slots switched on change no bit (P);
//   * six files: the output is k(N) * sum of the slots alone, k = 1/sqrt(N), within 1e-5; blocks 1/64/512/4096 within 1e-5 of each
//     other; saved and opened again: the same bytes of state and the same output bit for bit, 44.1/48/96 kHz (S);
//   * a missing or broken file: that slot is silent, the others play as with it switched off, bit for bit; the reason, the link and the
//     entry in MISSING FILES are there, and the file is taken again when it is back (M);
//   * pick, clear, On, Mute, Solo at 12 points of a 110 Hz sine: largest sample step <= 1.1 x the largest one of the steady renders before and
//     after; no operator new or delete in processBlock; afterwards within 1e-6 of an instance that always was like that (C);
//   * a slot that is off or muted runs no convolution once it has rung out (C);
//   * sides A/B, an older session over a playing instance, a factory program: nothing of C..F is left where it does not belong (R).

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
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::DualCabIR;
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
void operator delete(void* p) noexcept {
    if (g_armed && p != nullptr) g_allocs.fetch_add(1);
    std::free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
using Out = std::vector<float>;
constexpr int kSlots = DualCabIR::kNumSlots;
juce::File g_temp;

float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
const auto& slot(int i) { return P::kCabSlots[static_cast<size_t>(i)]; }
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
juce::MemoryBlock blockOf(const juce::XmlElement& xml) {
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(xml, m);
    return m;
}
bool pump(BuzzRigProcessor& p, const std::function<bool()>& done, int timeoutMs = 20000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
    }
    return true;
}
bool cabPending(BuzzRigProcessor& p) {
    for (int i = 0; i < kSlots; ++i)
        if (p.isCabIrLoadPending(i)) return true;
    return false;
}
void settle(BuzzRigProcessor& p) {
    pump(p, [&] { return !p.getAbStatus().busy && !cabPending(p); });
    const auto t0 = juce::Time::getMillisecondCounter();
    pump(p, [&] { return juce::Time::getMillisecondCounter() - t0 >= 30; }); // completions
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) {
    p.setStateInformation(m.getData(), static_cast<int>(m.getSize()));
    settle(p);
}
void cabChain(BuzzRigProcessor& p) {
    for (const char* id : {P::kAmpSecOn, P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kEqSecOn, P::kPostFxSecOn}) set(p, id, 0.0f);
    set(p, P::kGateThresh, -96.0f);
}

using Signal = float (*)(long long, double);
float plucks(long long i, double sr) {
    const double t = static_cast<double>(i % 9000) / sr;
    return static_cast<float>(0.2 * std::exp(-t * 6.0) * (std::sin(690.0 * t) + 0.4 * std::sin(2070.0 * t)));
}
float sine(long long i, double sr) { return 0.1f * static_cast<float>(std::sin(6.283185307179586 * 110.0 * static_cast<double>(i) / sr)); }

struct Player {
    BuzzRigProcessor& p;
    double sr;
    int block;
    Signal in;
    long long pos = 0;
    Out out; // left, right, left, ...
    Player(BuzzRigProcessor& proc, double rate, int blockSize, Signal signal = plucks) : p(proc), sr(rate), block(blockSize), in(signal) {
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
    }
    void run(int total) {
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        for (int done = 0; done < total;) {
            const int n = std::min(block, total - done);
            buf.setSize(2, n, false, false, true);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c) buf.setSample(c, i, in(pos + i, sr));
            g_armed = true;
            p.processBlock(buf, midi);
            g_armed = false;
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c) out.push_back(buf.getSample(c, i));
            pos += n;
            done += n;
        }
    }
    void runUntilLoaded() { // files arrive while it plays
        for (int guard = 0; guard < 4000; ++guard) {
            run(block);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
            p.performHousekeeping();
            if (!cabPending(p)) break;
        }
    }
};
Out render(const juce::MemoryBlock& state, double sr = 48000.0, int block = 512, int total = 24000, Signal in = plucks) { // a new start of the plugin
    BuzzRigProcessor p;
    load(p, state);
    Player player(p, sr, block, in);
    player.run(total);
    return player.out;
}
double maxDiff(const Out& a, const Out& b, size_t from = 0) {
    if (a.size() != b.size()) return 1.0e9;
    double d = 0.0;
    for (size_t i = from; i < a.size(); ++i) d = std::max(d, std::abs(static_cast<double>(a[i]) - b[i]));
    return d;
}
double peak(const Out& v) {
    double m = 0.0;
    for (float x : v) m = std::max(m, std::abs(static_cast<double>(x)));
    return m;
}
double maxStep(const Out& v, size_t from, size_t to) {
    double m = 0.0;
    for (size_t i = std::max<size_t>(from, 2); i < std::min(to, v.size()); ++i) m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 2]));
    return m;
}

juce::File irFile(int i, const juce::String& dir = "six") { return g_temp.getChildFile(dir).getChildFile("ir " + DualCabIR::getSlotName(i) + ".wav"); }
void writeIr(const juce::File& file, int seed, int length = 2400) { // stereo, decaying noise behind a click
    file.getParentDirectory().createDirectory();
    juce::AudioBuffer<float> ir(2, length);
    juce::Random random(1000 + seed);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            ir.setSample(c, i, (i == 0 ? 0.7f : 0.0f) + 0.25f * (random.nextFloat() * 2.0f - 1.0f) * std::exp(-6.0f * static_cast<float>(i) / static_cast<float>(length)));
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), 48000.0, 2, 24, {}, 0));
    writer->writeFromAudioSampleBuffer(ir, 0, length);
}
void pick(BuzzRigProcessor& p, int i, const juce::File& file) { p.loadCabIrFileAsync(i, file, "IR " + DualCabIR::getSlotName(i), 100 + i, 200 + i); }

// Six files, every knob of a slot away from its default and different from slot to slot.
juce::MemoryBlock sixSlots() {
    BuzzRigProcessor p;
    cabChain(p);
    for (int i = 0; i < kSlots; ++i) {
        writeIr(irFile(i), i);
        pick(p, i, irFile(i));
        const auto k = static_cast<float>(i);
        set(p, slot(i).level, -1.0f - k);
        set(p, slot(i).pan, -0.5f + 0.2f * k);
        set(p, slot(i).delay, 0.37f * k);
        set(p, slot(i).phase, i % 2 == 0 ? 0.0f : 1.0f);
        set(p, slot(i).hpf, 40.0f + 10.0f * k);
        set(p, slot(i).lpf, 9000.0f + 1000.0f * k);
    }
    settle(p);
    return stateOf(p);
}
juce::MemoryBlock with(const juce::MemoryBlock& state, std::initializer_list<std::pair<const char*, float>> values) {
    BuzzRigProcessor p;
    load(p, state);
    for (const auto& [id, v] : values) set(p, id, v);
    return stateOf(p);
}

// ---------------- P: parameters
void parameters() {
    BuzzRigProcessor p;
    juce::StringArray want{"cabAMute", "cabASolo", "cabBMute", "cabBSolo"}, got, wrong;
    for (const char* s : {"C", "D", "E", "F"})
        for (const char* what : {"On", "Level", "Pan", "Delay", "Phase", "Hpf", "Lpf", "Mute", "Solo"}) want.add(juce::String("cab") + s + what);
    int highest = 0, first = 0;
    const auto& all = p.getParameters();
    while (first < all.size() && dynamic_cast<juce::RangedAudioParameter*>(all[first])->getParameterID() != slot(0).mute) ++first;
    for (int i = 0; i < all.size(); ++i) {
        const auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        if (i >= first + 40) break; // later tasks stand behind them
        if (i >= first) {
            got.add(prm->getParameterID());
            if (prm->getVersionHint() != 12) wrong.add(prm->getParameterID());
        } else
            highest = std::max(highest, prm->getVersionHint());
    }
    check(got == want && wrong.isEmpty() && highest == 11, "P1 40 parameters in the order of the report, hint 12 behind 11", got.joinIntoString(" "));
    for (int i = 2; i < kSlots; ++i)
        for (const auto& [own, a] : {std::pair{slot(i).level, slot(0).level}, std::pair{slot(i).pan, slot(0).pan},
                                     std::pair{slot(i).hpf, slot(0).hpf}, std::pair{slot(i).lpf, slot(0).lpf}}) {
            const auto x = p.getAPVTS().getParameterRange(own), y = p.getAPVTS().getParameterRange(a);
            if (!juce::exactlyEqual(x.start, y.start) || !juce::exactlyEqual(x.end, y.end) || !juce::exactlyEqual(x.interval, y.interval)
                || !juce::exactlyEqual(x.skew, y.skew)) wrong.add(own);
        }
    const auto delay = p.getAPVTS().getParameterRange(slot(5).delay);
    check(wrong.isEmpty() && juce::approximatelyEqual(delay.end, 10.0f) && juce::approximatelyEqual(delay.interval, 0.01f),
          "P2 Level, Pan, HPF and LPF of C..F have the ranges of A, Delay 0..10 ms in steps of 0.01", wrong.joinIntoString(" "));
    bool off = true;
    for (int i = 0; i < kSlots; ++i) off = off && get(p, slot(i).mute) < 0.5f && get(p, slot(i).solo) < 0.5f && (i < 2 || get(p, slot(i).on) < 0.5f);
    check(off && p.getCabSlotInfo(2).isEmpty && p.getCabSlotError(2).isEmpty(), "P3 a new instance: C..F off and empty, nobody muted or solo");
    const auto cabs = xmlOf(stateOf(p));
    check(cabs->getChildByName("CAB_SLOTS")->getNumChildElements() == 2, "P4 and its state names A and B only");

    auto play = [](bool on) {
        BuzzRigProcessor q;
        if (on)
            for (int i = 2; i < kSlots; ++i) { set(q, slot(i).on, 1.0f); set(q, slot(i).solo, 1.0f); }
        Player player(q, 48000.0, 512);
        player.run(24000);
        return player.out;
    };
    const auto plain = play(false);
    check(peak(plain) > 0.01 && play(true) == plain, "P5 empty slots switched on and solo change no bit of the full chain");
}

// ---------------- S: six files
void sixFiles(const juce::MemoryBlock& state) {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const auto tag = " (" + juce::String(sr / 1000.0, 1) + " kHz)";
        const int total = 24576;
        const auto all = render(state, sr, 512, total);
        Out sum(all.size(), 0.0f);
        bool distinct = true;
        for (int only = 0; only < kSlots; ++only) {
            BuzzRigProcessor p;
            load(p, state);
            for (int i = 0; i < kSlots; ++i) set(p, slot(i).on, i == only ? 1.0f : 0.0f);
            Player player(p, sr, 512);
            player.run(total);
            distinct = distinct && peak(player.out) > 0.001;
            for (size_t k = 0; k < sum.size(); ++k) sum[k] += player.out[k] / std::sqrt(6.0f);
        }
        const double off = maxDiff(all, sum);
        check(distinct && off <= 1.0e-5, "S1 six slots = 1/sqrt(6) x the sum of the slots alone" + tag, juce::String(off, 9));

        double worst = 0.0;
        for (const int block : {1, 64, 4096}) worst = std::max(worst, maxDiff(all, render(state, sr, block, total)));
        check(worst <= 1.0e-5, "S2 blocks 1, 64 and 4096 as 512" + tag, juce::String(worst, 9));

        bool same = true;
        for (const int block : {1, 64, 512, 4096}) {
            BuzzRigProcessor p; // never saved: the files picked one by one
            cabChain(p);
            for (int i = 0; i < kSlots; ++i) pick(p, i, irFile(i));
            settle(p);
            const auto xml = xmlOf(state);
            for (auto* e : xml->getChildWithTagNameIterator("PARAM")) set(p, e->getStringAttribute("id").toRawUTF8(), static_cast<float>(e->getDoubleAttribute("value")));
            Player player(p, sr, block);
            player.run(8192);
            const auto opened = render(state, sr, block, 8192);
            same = same && maxDiff(player.out, opened) <= 1.0e-5;
            same = same && render(state, sr, block, 8192) == opened;
        }
        check(same, "S3 opened from the project = picked by hand, and two openings are bit-identical, blocks 1/64/512/4096" + tag);
    }
    BuzzRigProcessor p;
    load(p, state);
    juce::StringArray wrong;
    for (int i = 0; i < kSlots; ++i) {
        const auto info = p.getCabSlotInfo(i);
        if (!info.isCustomIr || info.isEmpty || info.filePath != irFile(i).getFullPathName() || info.displayName != "IR " + DualCabIR::getSlotName(i)
            || info.toneId != 100 + i || info.modelId != 200 + i || p.getCabSlotError(i).isNotEmpty() || get(p, slot(i).on) < 0.5f)
            wrong.add(DualCabIR::getSlotName(i));
    }
    check(wrong.isEmpty(), "S4 every slot has its file, name and numbers", wrong.joinIntoString(" "));
    check(stateOf(p) == state && p.getMissingFiles().empty(), "S5 save, open, save: the same bytes");
    int hashed = 0;
    const auto saved = xmlOf(state);
    for (auto* e : saved->getChildByName("CAB_SLOTS")->getChildIterator())
        hashed += e->getStringAttribute("sha256").length() == 64 && e->getStringAttribute("fileSize").getLargeIntValue() == irFile(e->getIntAttribute("index")).getSize() ? 1 : 0;
    check(hashed == 6, "S6 SHA-256 and size of all six are in the project", juce::String(hashed));
}

// ---------------- M: files that are not there
void missing(const juce::MemoryBlock& state) {
    const auto before = render(state);
    const auto withoutD = render(with(state, {{"cabDOn", 0.0f}}));
    const auto file = irFile(3), away = g_temp.getChildFile("moved/elsewhere/other name.wav");
    away.getParentDirectory().createDirectory();
    file.moveFileTo(away);
    juce::MemoryBlock saved;
    {
        BuzzRigProcessor p;
        load(p, state);
        const auto info = p.getCabSlotInfo(3);
        check(info.isEmpty && info.isCustomIr && info.filePath == file.getFullPathName() && p.getCabSlotError(3).contains(file.getFullPathName()),
              "M1 the slot is empty, names its file and says why", p.getCabSlotError(3));
        const auto list = p.getMissingFiles();
        check(list.size() == 1 && list[0].places.joinIntoString("+") == "CAB D" && list[0].fingerprint.known(), "M2 MISSING FILES has it, at CAB D",
              list.empty() ? juce::String() : list[0].places.joinIntoString("+"));
        Player player(p, 48000.0, 512);
        player.run(24000);
        check(player.out == withoutD && withoutD != before, "M3 the other five play as with D switched off, bit for bit");
        check(get(p, "cabDOn") > 0.5f, "M4 and D stays switched on");
        saved = stateOf(p);
        // MISSING FILES -> FIND IN FOLDER, while it plays
        p.startRelink(g_temp.getChildFile("moved"), p.getMissingFiles());
        pump(p, [&] { return !p.getRelinkStatus().searching; });
        settle(p);
        check(p.getMissingFiles().empty() && p.getCabSlotError(3).isEmpty() && p.getCabSlotInfo(3).filePath == away.getFullPathName(),
              "M5 found by its content under another name", p.getRelinkStatus().message);
        check(render(stateOf(p)) == before, "M6 and the project saved then sounds as before the move, bit for bit");
    }
    {
        const auto a = xmlOf(saved), b = xmlOf(state);
        auto* d = a->getChildByName("CAB_SLOTS")->getChildByAttribute("index", "3");
        auto* was = b->getChildByName("CAB_SLOTS")->getChildByAttribute("index", "3");
        if (d != nullptr) d->removeAttribute("missing");
        check(d != nullptr && d->isEquivalentTo(was, true), "M7 saved without the file: the link, its name and its content are kept");
    }
    {   // over a rig that plays something else in D
        BuzzRigProcessor p;
        cabChain(p);
        pick(p, 3, irFile(4));
        settle(p);
        Player player(p, 48000.0, 512);
        player.run(4096);
        load(p, state);
        player.run(48000);
        Player again(p, 48000.0, 512);
        again.run(24000);
        check(again.out == withoutD, "M8 over a playing rig: nothing of its IR is left in D");
    }
    away.copyFileTo(file);
    check(render(saved) == before, "M9 the file is back: the project saved without it sounds as before, bit for bit");
    {
        BuzzRigProcessor p; // it comes back while the project is open
        file.deleteFile();
        load(p, state);
        away.copyFileTo(file);
        Player player(p, 48000.0, 512);
        player.run(24000);
        check(player.out == before && p.getMissingFiles().empty() && p.getCabSlotError(3).isEmpty(), "M10 the same at the next prepareToPlay()");
    }
    file.replaceWithText("not a sound");
    {
        BuzzRigProcessor p;
        load(p, state);
        const auto again = xmlOf(stateOf(p));
        const auto* d = again->getChildByName("CAB_SLOTS")->getChildByAttribute("index", "3");
        Player player(p, 48000.0, 512);
        player.run(24000);
        check(p.getCabSlotInfo(3).isEmpty && p.getCabSlotError(3).isNotEmpty() && player.out == withoutD && p.getMissingFiles().size() == 1
                  && d != nullptr && d->getStringAttribute("filePath") == file.getFullPathName(),
              "M11 a broken file: silent, named, listed, the link is saved, the others play", p.getCabSlotError(3));
    }
    {   // the user picks a broken one: nothing changes
        writeIr(file, 3);
        const auto bad = g_temp.getChildFile("bad.wav");
        bad.replaceWithText("not a sound");
        BuzzRigProcessor p;
        load(p, state);
        const auto was = stateOf(p);
        juce::String told;
        p.loadCabIrFileAsync(4, bad, "Bad", 0, 0, [&told](const juce::String& e) { told = e; });
        settle(p);
        check(told.isNotEmpty() && p.getCabSlotError(4) == told && p.getLastStatusMessage().startsWith("Cab E: ") && stateOf(p) == was,
              "M12 a failed pick: the slot keeps its IR, the error is kept by slot", p.getLastStatusMessage());
        pick(p, 4, irFile(0));
        settle(p);
        check(p.getCabSlotError(4).isEmpty() && p.getCabSlotInfo(4).filePath == irFile(0).getFullPathName(), "M13 the next good pick clears it");
        p.loadModelRoutedAsync(buzzrig::ModelKind::IR, 5, irFile(1), "Routed", 0, 0, {}, true);
        settle(p);
        check(p.getCabSlotInfo(5).displayName == "Routed" && p.getCabSlotInfo(1).displayName == "IR B", "M14 a routed load reaches slot F");
        p.loadCabIrFileAsync(99, irFile(1));
        p.clearCustomCabIr(99);
        settle(p);
        check(p.getCabSlotError(99).isEmpty() && p.getCabSlotInfo(5).displayName == "Routed", "M15 a slot that does not exist is refused");
    }
}

// ---------------- C: changes under sound
void changes(const juce::MemoryBlock& state) {
    writeIr(g_temp.getChildFile("new.wav"), 77);
    const auto fresh = g_temp.getChildFile("new.wav");
    struct Case { const char* name; std::function<void(BuzzRigProcessor&)> before, act; };
    const std::vector<Case> cases{
        {"another file into C", {}, [&](BuzzRigProcessor& p) { pick(p, 2, fresh); }},
        {"another file into A", {}, [&](BuzzRigProcessor& p) { pick(p, 0, fresh); }},
        {"C cleared", {}, [](BuzzRigProcessor& p) { p.clearCustomCabIr(2); }},
        {"a file into the empty F", [](BuzzRigProcessor& p) { p.clearCustomCabIr(5); }, [&](BuzzRigProcessor& p) { pick(p, 5, fresh); }},
        {"D off", {}, [](BuzzRigProcessor& p) { set(p, "cabDOn", 0.0f); }},
        {"D on", [](BuzzRigProcessor& p) { set(p, "cabDOn", 0.0f); }, [](BuzzRigProcessor& p) { set(p, "cabDOn", 1.0f); }},
        {"A mute", {}, [](BuzzRigProcessor& p) { set(p, "cabAMute", 1.0f); }},
        {"E solo", {}, [](BuzzRigProcessor& p) { set(p, "cabESolo", 1.0f); }},
        {"E solo off", [](BuzzRigProcessor& p) { set(p, "cabESolo", 1.0f); }, [](BuzzRigProcessor& p) { set(p, "cabESolo", 0.0f); }},
    };
    for (const int block : {64, 512}) {
        double worst = 0.0, worstRest = 0.0;
        juce::String where;
        for (const auto& c : cases) {
            auto steady = [&](bool after) {
                BuzzRigProcessor p;
                load(p, state);
                if (c.before) c.before(p);
                if (after) c.act(p);
                settle(p);
                Player player(p, 48000.0, block, sine);
                player.run(96000);
                return player.out;
            };
            const auto from = steady(false), to = steady(true);
            const double limit = std::max(maxStep(from, 48000, from.size()), maxStep(to, 48000, to.size()));
            // The new sound starts with the block after act(), and the size of a step depends on the sine there: the file is in before
            // that block, however long it took to load, and the block starts at 12 points of half a period (the other half is its mirror).
            for (int point = 0; point < 12; ++point) {
                BuzzRigProcessor p;
                load(p, state);
                if (c.before) c.before(p);
                settle(p);
                Player player(p, 48000.0, block, sine);
                const int at = 26368 + juce::roundToInt(point * 48000.0 / 110.0 / 24.0);
                player.run(at);
                c.act(p);
                if (!pump(p, [&] { return !cabPending(p); })) check(false, "C0 the file is in", c.name);
                player.run(point == 0 ? 96000 - at : 14400);
                const auto step = maxStep(player.out, 24000, player.out.size()) / limit;
                if (step > worst) { worst = step; where = juce::String(c.name) + ", point " + juce::String(point); }
                if (point == 0) worstRest = std::max(worstRest, maxDiff(player.out, to, 2 * 84000));
            }
        }
        const auto tag = ", block " + juce::String(block);
        check(worst <= 1.1, "C1 nine changes at 12 points of a sine: no click" + tag, juce::String(worst, 4) + " " + where);
        check(worstRest <= 1.0e-6, "C2 and then as an instance that always was like that" + tag, juce::String(worstRest, 9));
    }
    {   // many picks, in every slot, while it plays
        BuzzRigProcessor p;
        load(p, state);
        Player player(p, 48000.0, 64, plucks);
        juce::Random random(5);
        for (int n = 0; n < 300; ++n) {
            const int i = random.nextInt(kSlots);
            if (n % 7 == 3) p.clearCustomCabIr(i);
            else if (n % 11 == 5) p.loadBuiltinCab(i, n % 4);
            else pick(p, i, irFile(random.nextInt(kSlots)));
            set(p, slot(random.nextInt(kSlots)).mute, random.nextBool() ? 1.0f : 0.0f);
            player.run(64 * 5);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, true);
            if (n % 3 == 0) p.performHousekeeping();
        }
        for (int i = 0; i < kSlots; ++i) pick(p, i, irFile(i));
        player.runUntilLoaded();
        settle(p);
        player.run(48000);
        load(p, state);
        player.run(48000);
        Player again(p, 48000.0, 512);
        again.run(24000);
        check(again.out == render(state), "C3 300 picks, clears and mutes under sound, then the project again: bit for bit as a new start");
        check(p.getNumCabConvolutions() <= 2 * kSlots, "C4 and the replaced convolutions are freed", juce::String(p.getNumCabConvolutions()));
    }
    {
        BuzzRigProcessor p;
        load(p, state);
        Player player(p, 48000.0, 512);
        auto runs = [&] { const auto was = p.getCabConvolutionRuns(); player.run(5120); return static_cast<int>(p.getCabConvolutionRuns() - was); };
        const int six = runs();
        for (const char* id : {"cabCOn", "cabDOn"}) set(p, id, 0.0f);
        set(p, "cabEMute", 1.0f);
        p.clearCustomCabIr(5);
        player.run(48000);
        const int two = runs();
        set(p, "cabASolo", 1.0f);
        player.run(48000);
        const int one = runs();
        set(p, P::kCabSecOn, 0.0f);
        player.run(48000);
        const int none = runs();
        check(six == 60 && two == 20 && one == 10 && none == 0, "C5 convolution calls in 10 blocks: six slots, off / muted / cleared, solo, section off",
              juce::String(six) + " " + juce::String(two) + " " + juce::String(one) + " " + juce::String(none));
    }
    check(g_allocs.load() == 0, "C6 no operator new or delete in processBlock, in the whole test", juce::String(g_allocs.load()));
}

// ---------------- mute and solo, sides, older sessions, programs
void rigs(const juce::MemoryBlock& state) {
    check(render(with(state, {{"cabCMute", 1.0f}, {"cabBMute", 1.0f}})) == render(with(state, {{"cabCOn", 0.0f}, {"cabBOn", 0.0f}})), "R1 muted = off, bit for bit");
    check(render(with(state, {{"cabASolo", 1.0f}, {"cabFSolo", 1.0f}}))
              == render(with(state, {{"cabBOn", 0.0f}, {"cabCOn", 0.0f}, {"cabDOn", 0.0f}, {"cabEOn", 0.0f}})), "R2 A and F solo = the other four off");
    check(peak(render(with(state, {{"cabCSolo", 1.0f}, {"cabCMute", 1.0f}}))) < 1.0e-6, "R3 mute wins over solo: silence");

    BuzzRigProcessor other; // side B of the project: E only, with another file, and an empty C
    load(other, state);
    other.copyAbSide(0);
    other.selectAbSide(1);
    settle(other);
    for (int i = 2; i < kSlots; ++i) other.clearCustomCabIr(i);
    pick(other, 4, irFile(1));
    set(other, "cabEPan", 0.9f);
    set(other, "cabBSolo", 1.0f);
    set(other, "cabESolo", 1.0f);
    settle(other);
    const auto onB = stateOf(other);
    const auto soundB = render(onB);
    other.selectAbSide(0);
    settle(other);
    const auto onA = stateOf(other);
    check(render(onA) == render(state), "R4 side A of a project with two sides sounds as the project before", {});
    check(other.getCabSlotInfo(2).filePath == irFile(2).getFullPathName() && get(other, "cabBSolo") < 0.5f, "R5 and has its files and switches back");
    {
        BuzzRigProcessor p;
        load(p, onA);
        Player player(p, 48000.0, 512);
        player.run(9600);
        p.selectAbSide(1);
        for (int guard = 0; guard < 4000 && p.getAbStatus().busy; ++guard) {
            player.run(512);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
            p.performHousekeeping();
        }
        check(p.getAbStatus().active == 1 && p.getAbStatus().error.isEmpty() && stateOf(p) == onB, "R6 switched to B under sound: the state is the one saved on B",
              p.getAbStatus().error);
        check(p.getCabSlotInfo(2).isEmpty && p.getCabSlotInfo(3).isEmpty && p.getCabSlotInfo(5).isEmpty, "R7 the slots empty on B are empty");
        Player again(p, 48000.0, 512);
        again.run(24000);
        check(again.out == soundB && soundB != render(state), "R8 and sounds like it, bit for bit");
        p.selectAbSide(0);
        settle(p);
        check(stateOf(p) == onA, "R9 and back");
    }
    {   // a file that only the stored side needs
        const auto file = irFile(3), away = g_temp.getChildFile("side.wav");
        file.moveFileTo(away);
        BuzzRigProcessor p;
        load(p, onB);
        check(p.getMissingFiles().size() == 1 && p.getMissingFiles()[0].places.joinIntoString("+") == "RIG A CAB D", "R10 missing on the side that is not playing: listed");
        const auto was = stateOf(p);
        p.selectAbSide(0);
        settle(p);
        check(p.getAbStatus().active == 1 && p.getAbStatus().error.contains("IR D") && stateOf(p) == was, "R11 the switch is refused, nothing changes", p.getAbStatus().error);
        BuzzRigProcessor q; // left without it: may come back
        load(q, onA);
        const auto leftA = stateOf(q);
        q.selectAbSide(1);
        settle(q);
        q.selectAbSide(0);
        settle(q);
        check(q.getAbStatus().active == 0 && q.getAbStatus().error.isEmpty() && stateOf(q) == leftA && q.getCabSlotInfo(3).isEmpty && q.getCabSlotError(3).isNotEmpty(),
              "R12 a side left without a file comes back without it", q.getAbStatus().error);
        away.moveFileTo(file);
    }

    // An older session: no parameter and no slot of this card.
    auto older = [](const juce::MemoryBlock& from) {
        auto xml = xmlOf(from);
        for (size_t i = 0; i < P::kCabSlots.size(); ++i)
            for (const char* id : {P::kCabSlots[i].on, P::kCabSlots[i].level, P::kCabSlots[i].pan, P::kCabSlots[i].delay, P::kCabSlots[i].phase,
                                   P::kCabSlots[i].hpf, P::kCabSlots[i].lpf, P::kCabSlots[i].mute, P::kCabSlots[i].solo})
                if (i >= 2 || id == P::kCabSlots[i].mute || id == P::kCabSlots[i].solo)
                    if (auto* e = xml->getChildByAttribute("id", id)) xml->removeChildElement(e, true);
        return blockOf(*xml);
    };
    juce::MemoryBlock old;
    {
        BuzzRigProcessor p;
        cabChain(p);
        set(p, "cabALevel", -3.0f);
        old = older(stateOf(p));
    }
    const auto oldSound = render(old);
    // JUCE puts a knob that was moved back to its default with one rounding step (cabAPan, cabALpf), with or without this card. So
    // bit for bit where A and B were not moved, and 1e-6 where all six were.
    for (const bool allMoved : {false, true}) {
        BuzzRigProcessor p;
        if (allMoved)
            load(p, state);
        else {
            cabChain(p);
            for (int i = 0; i < kSlots; ++i) pick(p, i, irFile(i));
            for (int i = 2; i < kSlots; ++i) { set(p, slot(i).pan, -0.7f); set(p, slot(i).delay, 3.0f); set(p, slot(i).level, 4.0f); }
            settle(p);
        }
        set(p, "cabASolo", 1.0f);
        set(p, "cabCMute", 1.0f);
        Player player(p, 48000.0, 512);
        player.run(9600);
        load(p, old);
        BuzzRigProcessor q;
        load(q, old);
        const juce::String tag = allMoved ? ", all six moved" : ", A and B not moved";
        check(stateOf(p) == stateOf(q), "R13 an older session over six playing slots: the state of a new instance with it" + tag);
        bool empty = true;
        for (int i = 2; i < kSlots; ++i) empty = empty && p.getCabSlotInfo(i).isEmpty && !p.getCabSlotInfo(i).isCustomIr && get(p, slot(i).on) < 0.5f;
        player.run(48000);
        Player again(p, 48000.0, 512);
        again.run(24000);
        const double d = maxDiff(again.out, oldSound);
        check(empty && d <= (allMoved ? 1.0e-6 : 0.0), "R14 C..F are off and empty, and it sounds as in a new instance" + tag, juce::String(d, 9));
    }
    {
        BuzzRigProcessor p, q;
        load(p, with(state, {{"cabASolo", 1.0f}, {"cabDMute", 1.0f}}));
        p.setCurrentProgram(1);
        set(q, P::kGateThresh, -96.0f); // shared, not part of a program: as in p
        q.setCurrentProgram(1);
        settle(p);
        bool off = true;
        for (int i = 0; i < kSlots; ++i) off = off && get(p, slot(i).mute) < 0.5f && get(p, slot(i).solo) < 0.5f && (i < 2 || get(p, slot(i).on) < 0.5f);
        check(off && !p.getProgramStatus().modified && p.getCabSlotInfo(2).filePath == irFile(2).getFullPathName(),
              "R15 a factory program: C..F off, nobody muted or solo, the files stay in their slots, not marked as changed");
        auto play = [](BuzzRigProcessor& r) {
            r.releaseResources();
            Player player(r, 48000.0, 512);
            player.run(24000);
            return player.out;
        };
        const auto a = play(p), b = play(q);
        const double d = maxDiff(a, b);
        check(d <= 1.0e-6, "R16 and it sounds as in a new instance", juce::String(d, 9));
        set(p, "cabCOn", 1.0f);
        check(p.getProgramStatus().modified, "R17 switching C on marks it as changed");
        const auto preset = g_temp.getChildFile("six.xml");
        BuzzRigProcessor r, s;
        load(r, state);
        check(r.saveUserPreset(preset).isEmpty() && s.loadUserPreset(preset).isEmpty(), "R18 a user preset with six files is saved and loaded");
        settle(s);
        check(stateOf(s) == state, "R19 and is the same rig");
    }
}
// AudioProcessor::reset(): the host wants the tails gone. The cabinet alone here, so that nothing else can ring.
void hostReset(const juce::MemoryBlock& state) {
    BuzzRigProcessor p;
    load(p, state);
    cabChain(p);
    constexpr int block = 256;
    p.prepareToPlay(48000.0, block);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> x(2, block);
    const auto run = [&](int blocks, bool sound) {
        float top = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            juce::Random random(b + 1);
            for (int i = 0; i < block; ++i) {
                const float v = sound ? 0.5f * (random.nextFloat() - 0.5f) : 0.0f;
                for (int c = 0; c < 2; ++c) x.setSample(c, i, v);
            }
            g_armed = true;
            p.processBlock(x, midi);
            g_armed = false;
            top = std::max(top, x.getMagnitude(0, block));
        }
        return top;
    };
    check(run(50, true) > 0.01f, "R the cabinet sounds");
    // One silent block empties the latency lines in front of the cabinet (reset() leaves them); its own tail goes on.
    run(1, false);
    p.reset();
    g_allocs = 0;
    const float after = run(20, false);
    check(after < 1.0e-6f && g_allocs.load() == 0, "R reset(): no tail of the cabinet, no allocation", juce::String(after, 8));
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    g_temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-cab-slots-" + juce::String(juce::Time::currentTimeMillis()));
    g_temp.createDirectory();
    parameters();
    const auto state = sixSlots();
    sixFiles(state);
    missing(state);
    rigs(state);
    changes(state);
    hostReset(state);
    g_temp.deleteRecursively();
    std::cout << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
