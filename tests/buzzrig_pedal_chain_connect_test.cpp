// buzzrig_pedal_chain_connect_test - v3 card 05-nam-pedal-chain, step 2: the four NAM pedals in the real BuzzRigProcessor. The engine
// is measured by buzzrig_pedal_chain_test; here: parameters, order, saved state, files, sides, presets, latency.
//
// Acceptance, fixed before the first run:
//   C1 pedals switched on without a model change no bit; C2 save, load, save: the same text, the same sound; C3 pedals moved = their
//   models and knobs in other places, bit for bit; C4 a damaged or empty state leaves nothing of the pedals before; C5 a file that is
//   gone keeps its place, FIND IN FOLDER puts it back there; C6 sides; C7 presets and their mark; C8 a move is told to the host and comes
//   back with an older state; C9 reported latency = measured within 1 sample; C10 no step above 1.25 x steady under a note (before, after, or the input of the pedal while its model changes); C11 a project
//   with five models opened under a note: no gap above 60 ms, then the sound of that project; everywhere no operator new in processBlock.
//   R93: any .nam is taken, with a hint.
//   --bench MODEL.nam   load of the whole chain, no verdict. BUZZRIG_PEDAL_BASE builds only that, for the code before the card.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
std::atomic<long> gAllocs{0};
thread_local bool gArmed = false;
}
void* operator new(std::size_t n) {
    if (gArmed) ++gAllocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int gFail = 0, gRun = 0;
void check(bool ok, const juce::String& what, const juce::String& detail = {}) {
    ++gRun;
    if (!ok) ++gFail;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
}
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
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
void pump() { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true); }
juce::File model(const char* name) { return juce::File(BUZZRIG_NAM_MODELS).getChildFile(name); }

// A player: a soft tone, one that goes on through everything done to the processor.
struct Rig {
    BuzzRigProcessor p;
    double sr;
    int block;
    long long pos = 0;
    double hz = 110.0;
    long heap = 0;
    std::vector<float> out, right;
    juce::AudioBuffer<float> buf;
    juce::MidiBuffer midi;

    explicit Rig(double rate = 48000.0, int n = 64) : sr(rate), block(n), buf(2, n) {}
    void start() {
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
        pos = 0;
        out.clear();
        right.clear();
    }
    void play(double seconds) {
        for (const auto end = pos + static_cast<long long>(seconds * sr); pos < end; pos += block) {
            for (int i = 0; i < block; ++i) {
                const auto x = static_cast<float>(0.1 * std::sin(juce::MathConstants<double>::twoPi * hz * static_cast<double>(pos + i) / sr));
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
            }
            const long before = gAllocs;
            gArmed = true;
            p.processBlock(buf, midi);
            gArmed = false;
            heap += gAllocs - before;
            out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + block);
            right.insert(right.end(), buf.getReadPointer(1), buf.getReadPointer(1) + block);
        }
    }
    bool busy() {
        bool b = p.getAbStatus().busy;
#ifdef BUZZRIG_PEDAL_BASE
        b = b || p.isPedalNamLoadPending();
#else
        for (int k = 0; k < 4; ++k) b = b || p.isPedalNamLoadPending(k);
#endif
        for (int i = 0; i < 4; ++i) b = b || p.isNamLoadPending(i);
        for (int i = 0; i < 2; ++i) b = b || p.isCabIrLoadPending(i);
        return b;
    }
    void settle(bool playing = false) { // until every load is in and has been reported
        const auto t0 = juce::Time::getMillisecondCounter();
        for (int quiet = 0; quiet < 10 && juce::Time::getMillisecondCounter() - t0 < 20000u; quiet = busy() ? 0 : quiet + 1) {
            if (playing) play(static_cast<double>(block) / sr);
            pump();
            p.performHousekeeping();
        }
    }
    void load(const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }
};
void plain(BuzzRigProcessor& p) { // nothing but the pedals and what cannot be switched off
    for (const char* id : {P::kAmpSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kEqSecOn, P::kOdOn, P::kDoublerOn}) set(p, id, 0.0f);
    set(p, P::kGateThresh, -90.0f);
}

#ifndef BUZZRIG_PEDAL_BASE
using Order = buzzrig::NamAmpEngine::PedalOrder;
juce::File gDir;
juce::File copyOf(const char* name, const char* as) {
    const auto f = gDir.getChildFile(as);
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    model(name).copyFileTo(f);
    return f;
}
const char* kModels[] = {"lstm.nam", "wavenet_a1_standard.nam", "A2.nam", "wavenet.nam"};
constexpr float kIn[] = {3.0f, -2.0f, 1.5f, 0.0f}, kOut[] = {-1.0f, 2.5f, 0.0f, -4.0f};
// what[k]: model and knobs number what[k] go into pedal k.
void fill(Rig& r, const Order& what = {0, 1, 2, 3}, const std::vector<juce::File>& files = {}) {
    for (int k = 0; k < 4; ++k) {
        const auto w = static_cast<size_t>(what[static_cast<size_t>(k)]);
        const auto& id = P::kPedalNam[static_cast<size_t>(k)];
        r.p.loadPedalNamFileAsync(k, files.empty() ? model(kModels[w]) : files[w], "Model " + juce::String(static_cast<int>(w)), 10 + static_cast<int>(w), 20);
        set(r.p, id.in, kIn[w]);
        set(r.p, id.out, kOut[w]);
    }
    r.settle();
}
std::vector<float> render(const juce::MemoryBlock& state, long& heap) { // a new start of the plug-in
    Rig r;
    r.load(state);
    r.settle();
    r.start();
    r.play(0.5);
    heap += r.heap;
    return r.out;
}
bool empty(BuzzRigProcessor& p) {
    for (int k = 0; k < 4; ++k)
        if (p.getPedalNamInfo(k).hasModel) return false;
    return p.getPedalNamOrder() == Order{0, 1, 2, 3};
}
juce::String names(BuzzRigProcessor& p) {
    juce::StringArray s;
    for (int k : p.getPedalNamOrder()) s.add(p.getPedalNamInfo(k).displayName);
    return s.joinIntoString(", ");
}

void sound() {
    {
        Rig a, b;
        for (const auto& id : P::kPedalNam) set(b.p, id.on, 1.0f);
        a.start(); b.start();
        a.play(0.3); b.play(0.3);
        check(a.out == b.out && a.right == b.right, "C1 on without a model: not a bit");
        check(a.p.getLatencySamples() == b.p.getLatencySamples(), "C1 and no latency");
    }
    Rig a, b;
    fill(a);
    for (int k = 0; k < 4; ++k) check(get(a.p, P::kPedalNam[static_cast<size_t>(k)].on) > 0.5f, "a load switches pedal " + juce::String(k + 1) + " on");
    check(a.p.setPedalNamOrder({2, 0, 3, 1}), "C3 order");
    fill(b, {2, 0, 3, 1});
    long heap = 0;
    const auto first = stateOf(a.p), other = stateOf(b.p);
    const auto x = render(first, heap), y = render(other, heap);
    check(x == y, "C3 pedals moved = models and knobs in other places, bit for bit");
    a.p.setPedalNamOrder({0, 1, 2, 3});
    check(render(stateOf(a.p), heap) != x, "C3 the order is heard");
    a.p.setPedalNamOrder({2, 0, 3, 1});

    Rig c;
    c.load(first);
    c.settle();
    const auto second = stateOf(c.p);
    check(xmlOf(first)->toString() == xmlOf(second)->toString(), "C2 save, load, save: the same text");
    check(render(second, heap) == x, "C2 and the same sound");
    check(names(c.p) == "Model 2, Model 0, Model 3, Model 1", "C2 names in the order of the chain", names(c.p));
    check(c.p.movePedalNam(0, 3) && c.p.getPedalNamOrder() == Order{0, 3, 1, 2}, "move the first to the end");
    check(c.p.movePedalNam(2, 0) && c.p.getPedalNamOrder() == Order{1, 0, 3, 2}, "move the third to the front");
    check(!c.p.movePedalNam(0, 4) && !c.p.setPedalNamOrder({0, 0, 1, 2}) && c.p.getPedalNamOrder() == Order{1, 0, 3, 2}, "a wrong move is refused");
    check(heap == 0, "0 allocations in processBlock", juce::String(heap));

    // R93
    auto json = model("lstm.nam").loadFileAsString();
    const auto marked = [&](const char* name, const char* type) {
        const auto f = gDir.getChildFile(name);
        auto v = juce::JSON::parse(json);
        auto* meta = new juce::DynamicObject();
        meta->setProperty("gear_type", type);
        v.getDynamicObject()->setProperty("metadata", juce::var(meta));
        f.replaceWithText(juce::JSON::toString(v));
        return f;
    };
    Rig h;
    h.p.loadPedalNamFileAsync(0, marked("amp.nam", "amp_cab"));
    h.p.loadPedalNamFileAsync(1, marked("pedal.nam", "pedal"));
    h.p.loadPedalNamFileAsync(2, marked("none.nam", ""));
    h.settle();
    check(h.p.getPedalNamInfo(0).hasModel && h.p.getPedalNamHint(0) == "This file is marked as AMP CAB, not as a pedal", "R93 an amp is taken, with a hint", h.p.getPedalNamHint(0));
    check(h.p.getPedalNamInfo(1).hasModel && h.p.getPedalNamHint(1).isEmpty() && h.p.getPedalNamHint(2).isEmpty() && h.p.getPedalNamHint(3).isEmpty()
              && h.p.getPedalNamHint(7).isEmpty(), "R93 no hint for a pedal, an unmarked file, an empty slot");
}

void damaged() {
    Rig full;
    fill(full);
    full.p.setPedalNamOrder({3, 1, 0, 2});
    const auto good = stateOf(full.p);
    const auto open = [&](const juce::String& what, const std::function<void(juce::XmlElement&)>& change, const std::function<bool(BuzzRigProcessor&)>& right) {
        Rig r;
        r.load(good);
        r.settle();
        auto xml = xmlOf(good);
        change(*xml);
        r.load(blockOf(*xml));
        r.settle();
        r.start();
        r.play(0.05);
        check(right(r.p) && r.heap == 0, "C4 " + what, names(r.p));
    };
    const auto chain = [](juce::XmlElement& x) { return x.getChildByName("PEDAL_CHAIN"); };
    open("nothing about pedals: none is left", [&](juce::XmlElement& x) {
        x.deleteAllChildElementsWithTagName("PEDAL_CHAIN");
        x.deleteAllChildElementsWithTagName("PEDAL_NAM");
        for (const auto& id : P::kPedalNam)
            for (const char* one : {id.on, id.in, id.out})
                while (auto* e = x.getChildByAttribute("id", one)) x.removeChildElement(e, true);
    }, [](BuzzRigProcessor& p) {
        bool off = true;
        for (const auto& id : P::kPedalNam) off = off && get(p, id.on) < 0.5f && std::abs(get(p, id.in)) < 1.0e-5f && std::abs(get(p, id.out)) < 1.0e-5f;
        return empty(p) && off;
    });
    open("a new instance: none is left", [](juce::XmlElement& x) { BuzzRigProcessor fresh; x = *xmlOf(stateOf(fresh)); }, empty);
    for (const char* bad : {"", "0,1,2", "0,0,1,2", "4,1,2,3", "a,b,c,d", "-1,1,2,3", "3,1,0,2,2"})
        open("order \"" + juce::String(bad) + "\"", [&](juce::XmlElement& x) { chain(x)->setAttribute("order", bad); },
             [](BuzzRigProcessor& p) { return p.getPedalNamOrder() == Order{0, 1, 2, 3} && p.getPedalNamInfo(3).hasModel; });
    open("slots without a number, a path or with a strange number", [&](juce::XmlElement& x) {
        chain(x)->getChildElement(0)->removeAttribute("index");
        chain(x)->getChildElement(1)->removeAttribute("filePath");
        chain(x)->getChildElement(2)->setAttribute("index", 9);
    }, [](BuzzRigProcessor& p) {
        return p.getPedalNamInfo(0).hasModel && !p.getPedalNamInfo(1).hasModel && !p.getPedalNamInfo(2).hasModel && !p.getPedalNamInfo(3).hasModel;
    });
}

void files() {
    std::vector<juce::File> f;
    for (const char* name : kModels) f.push_back(copyOf(name, (juce::String("one/") + name).toRawUTF8()));
    Rig r;
    fill(r, {0, 1, 2, 3}, f);
    r.p.setPedalNamOrder({1, 2, 3, 0});
    const auto state = stateOf(r.p);
    long heap = 0;
    const auto before = render(state, heap);
    const auto away = gDir.getChildFile("two");
    f[2].moveFileTo((away.createDirectory(), away.getChildFile(f[2].getFileName())));

    Rig m;
    m.load(state);
    m.settle();
    auto lost = m.p.getMissingFiles();
    check(lost.size() == 1 && lost[0].places.joinIntoString(";") == "PEDAL 3" && !m.p.getPedalNamInfo(2).hasModel && m.p.getPedalNamInfo(3).hasModel
              && m.p.getPedalNamOrder() == Order{1, 2, 3, 0}, "C5 pedal 3 is missing, the others play");
    const auto again = stateOf(m.p);
    Rig n;
    n.load(again);
    n.settle();
    lost = n.p.getMissingFiles();
    check(lost.size() == 1 && xmlOf(again)->toString() == xmlOf(stateOf(n.p))->toString(), "C5 saved without it: still in the list");
    n.p.startRelink(away, lost);
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!n.p.getMissingFiles().empty() && juce::Time::getMillisecondCounter() - t0 < 20000u) { pump(); n.p.performHousekeeping(); }
    n.settle();
    check(n.p.getPedalNamInfo(2).hasModel && n.p.getPedalNamInfo(2).displayName == "Model 2" && n.p.getMissingFiles().empty(), "C5 FIND IN FOLDER: back in pedal 3");
    check(render(stateOf(n.p), heap) == before, "C5 and the sound from before");
    m.p.clearPedalNam(2);
    check(m.p.getMissingFiles().empty(), "C5 CLEAR drops it from the list");

    // C7
    const auto preset = gDir.getChildFile("four.buzzpreset");
    check(n.p.saveUserPreset(preset).isEmpty() && !n.p.getUserPresetStatus().modified, "C7 preset saved, no mark");
    n.p.movePedalNam(0, 1);
    check(n.p.getUserPresetStatus().modified, "C7 another order: mark");
    n.p.movePedalNam(0, 1);
    check(!n.p.getUserPresetStatus().modified, "C7 moved back: no mark");
    n.p.clearPedalNam(3);
    check(n.p.getUserPresetStatus().modified, "C7 a pedal without its model: mark");
    n.p.setPedalNamOrder({3, 2, 1, 0});
    check(n.p.loadUserPreset(preset).isEmpty(), "C7 preset loaded");
    n.settle();
    check(names(n.p) == "Model 1, Model 2, Model 3, Model 0" && !n.p.getUserPresetStatus().modified, "C7 models and order are back, no mark", names(n.p));
    f[1].deleteFile();
    const auto held = xmlOf(stateOf(n.p))->toString();
    check(n.p.loadUserPreset(preset).startsWith("Missing model") && xmlOf(stateOf(n.p))->toString() == held, "C7 a preset without its file changes nothing");
    n.p.setCurrentProgram(0);
    bool off = true;
    for (const auto& id : P::kPedalNam) off = off && get(n.p, id.on) < 0.5f;
    check(off, "C7 a factory program switches the pedals off");
    check(heap == 0, "0 allocations in processBlock", juce::String(heap));
}

struct Listener : juce::AudioProcessorListener {
    int told = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { told += d.nonParameterStateChanged ? 1 : 0; }
};
void sides() {
    Rig r;
    r.start();
    fill(r);
    r.p.setPedalNamOrder({3, 2, 1, 0});
    r.p.copyAbSide(0);
    r.settle(true);
    r.p.selectAbSide(1);
    r.settle(true);
    for (int k : {0, 1, 3}) r.p.clearPedalNam(k);
    r.p.setPedalNamOrder({1, 0, 2, 3});
    r.play(0.1);
    r.p.selectAbSide(0);
    r.settle(true);
    check(r.p.getAbStatus().active == 0 && names(r.p) == "Model 3, Model 2, Model 1, Model 0", "C6 side A", names(r.p));
    r.p.selectAbSide(1);
    r.settle(true);
    check(r.p.getAbStatus().active == 1 && r.p.getPedalNamOrder() == Order{1, 0, 2, 3} && r.p.getPedalNamInfo(2).hasModel
              && !r.p.getPedalNamInfo(0).hasModel && !r.p.getPedalNamInfo(1).hasModel && !r.p.getPedalNamInfo(3).hasModel, "C6 side B", names(r.p));
    Rig q;
    q.load(stateOf(r.p));
    q.settle();
    q.p.selectAbSide(0);
    q.settle();
    check(names(q.p) == "Model 3, Model 2, Model 1, Model 0", "C6 side A after a new start", names(q.p));
    check(r.heap == 0, "0 allocations in processBlock", juce::String(r.heap));

    Listener l;
    const auto before = stateOf(q.p);
    q.p.addListener(&l);
    q.p.movePedalNam(0, 2);
    check(l.told == 1, "C8 the host is told of a move", juce::String(l.told));
    q.p.setPedalNamOrder(q.p.getPedalNamOrder());
    check(l.told == 1, "C8 not of one that moves nothing");
    q.p.removeListener(&l);
    q.load(before); // UNDO in the host
    q.settle();
    check(names(q.p) == "Model 3, Model 2, Model 1, Model 0", "C8 the state from before brings the order back", names(q.p));
}

double phaseOf(const Rig& r) { // of the tone in the last 0.2 s
    std::complex<double> sum;
    const auto n = static_cast<size_t>(0.2 * r.sr);
    for (size_t i = r.out.size() - n; i < r.out.size(); ++i)
        sum += static_cast<double>(r.out[i]) * std::polar(1.0, -juce::MathConstants<double>::twoPi * r.hz * static_cast<double>(i) / r.sr);
    return std::arg(sum);
}
void latency() {
    const auto delay = [](double sr, int& reported) { // seconds the pedals add
        double phase[2];
        for (int on : {0, 1}) {
            Rig r(sr);
            r.hz = 300.0;
            plain(r.p);
            for (int k = 0; k < 4; ++k) r.p.loadPedalNamFileAsync(k, model(k % 2 ? "A2.nam" : "lstm.nam"));
            r.settle();
            for (int k = 0; k < 4; ++k) set(r.p, P::kPedalNam[static_cast<size_t>(k)].on, on == 1 && k != 2 ? 1.0f : 0.0f); // three of four
            r.start();
            r.play(0.8);
            phase[on] = phaseOf(r);
            reported = r.p.getLatencySamples() - (on == 1 ? reported : 0);
        }
        return std::remainder(phase[0] - phase[1], juce::MathConstants<double>::twoPi) / (juce::MathConstants<double>::twoPi * 300.0);
    };
    int none = 0;
    const double own = delay(48000.0, none); // what the models do at their own rate
    check(none == 0, "C9 48 kHz: no latency", juce::String(none));
    for (const double sr : {44100.0, 96000.0}) {
        int reported = 0;
        const double period = sr / 300.0;
        const double wrapped = std::remainder(delay(sr, reported) - own, 1.0 / 300.0) * sr;
        const double measured = reported + std::remainder(wrapped - reported, period);
        check(std::abs(measured - reported) <= 1.0 && reported > 0, "C9 " + juce::String(sr) + ": reported " + juce::String(reported), "measured " + juce::String(measured, 2));
    }
}

double step(const Rig& r, size_t from) {
    double m = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < r.out.size(); ++i)
        m = std::max(m, std::isfinite(r.out[i]) ? std::abs(static_cast<double>(r.out[i]) - static_cast<double>(r.out[i - 1])) : 1.0e9);
    return m;
}
void clicks() {
    const int last = 3;
    const auto& id = P::kPedalNam[static_cast<size_t>(last)];
    const std::vector<std::pair<const char*, std::function<void(Rig&)>>> changes = {
        {"order", [](Rig& r) { r.p.setPedalNamOrder({3, 2, 1, 0}); }},
        {"order and back at once", [](Rig& r) { r.p.setPedalNamOrder({3, 2, 1, 0}); r.play(0.01); r.p.setPedalNamOrder({0, 1, 2, 3}); }},
        {"off", [&](Rig& r) { set(r.p, id.on, 0.0f); }},
        {"another model", [](Rig& r) { r.p.loadPedalNamFileAsync(3, model("A2.nam")); }},
        {"clear", [](Rig& r) { r.p.clearPedalNam(3); }},
        {"DRIVE off", [](Rig& r) { set(r.p, P::kSecDriveOn, 0.0f); }},
    };
    double dry = 0.0; // with the last pedal off: it passes through its input when its model changes, as Pedal NAM always has
    {
        Rig r;
        plain(r.p);
        fill(r);
        set(r.p, id.on, 0.0f);
        r.start();
        r.play(0.5);
        dry = step(r, r.out.size() - 12000);
    }
    for (const int block : {64, 512})
        for (const auto& [name, change] : changes) {
            Rig r(48000.0, block);
            plain(r.p);
            fill(r);
            r.start();
            r.play(0.5);
            const auto from = r.out.size();
            const double before = step(r, from - 24000 / 2);
            change(r);
            r.settle(true);
            r.play(0.3);
            const double worst = step(r, from);
            r.play(0.3);
            const double after = step(r, r.out.size() - 12000);
            const double limit = 1.25 * std::max({before, after, juce::String(name) == "another model" ? dry : 0.0, 0.1 * juce::MathConstants<double>::twoPi * 110.0 / 48000.0});
            check(worst <= limit && r.heap == 0, "C10 " + juce::String(name) + " @ " + juce::String(block), juce::String(worst / limit * 1.25, 3) + " x steady");
        }
}

void projectUnderSound() {
    Rig five;
    fill(five);
    five.p.loadNamFileAsync(2, model("wavenet_a1_standard.nam"));
    set(five.p, P::kAmpChannel, 2.0f);
    five.settle();
    five.p.setPedalNamOrder({1, 0, 3, 2});
    const auto state = stateOf(five.p);
    Rig other;
    fill(other, {3, 2, 1, 0});
    other.p.loadNamFileAsync(2, model("A2.nam"));
    other.settle();
    other.start();
    other.play(0.5);
    const auto from = other.out.size();
    other.load(state);
    other.settle(true);
    other.play(1.0);
    size_t gap = 0, run = 0;
    for (size_t i = from; i < other.out.size(); ++i) {
        run = std::abs(other.out[i]) < 1.0e-4f ? run + 1 : 0;
        gap = std::max(gap, run);
    }
    Rig ref;
    ref.load(state);
    ref.settle();
    ref.start();
    while (ref.pos < other.pos) ref.play(0.001);
    double d = 0.0, peak = 0.0;
    for (size_t i = 1; i <= 4800; ++i) {
        d = std::max(d, std::abs(static_cast<double>(ref.out[ref.out.size() - i]) - static_cast<double>(other.out[other.out.size() - i])));
        peak = std::max(peak, std::abs(static_cast<double>(ref.out[ref.out.size() - i])));
    }
    check(static_cast<double>(gap) / 48.0 <= 60.0, "C11 five other models under a note: the longest gap", juce::String(static_cast<double>(gap) / 48.0, 1) + " ms");
    check(peak > 1.0e-3 && d <= 0.01 * peak, "C11 a second later the sound of the project", "difference " + juce::String(20.0 * std::log10(d / peak), 1) + " dB");
    check(other.heap == 0, "0 allocations in processBlock", juce::String(other.heap));
}
#endif

// Load of a new instance with a NAM amp and `pedals` NAM pedals: percent of the time of a block. `open`: also while the project is opened again.
void bench(const juce::File& file, int pedals, bool stereo, double sr, int block) {
    Rig r(sr, block);
    r.p.loadNamFileAsync(2, file);
    set(r.p, P::kAmpChannel, 2.0f);
    set(r.p, P::kStereoIn, stereo ? 1.0f : 0.0f);
    for (int k = 0; k < pedals; ++k)
#ifdef BUZZRIG_PEDAL_BASE
        r.p.loadPedalNamFileAsync(file);
#else
        r.p.loadPedalNamFileAsync(k, file);
#endif
    r.settle();
    r.start();
    r.play(1.0);
    std::vector<double> t;
    const double length = static_cast<double>(block) / sr;
    const auto run = [&] {
        const auto t0 = std::chrono::steady_clock::now();
        r.play(length);
        t.push_back(100.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / length);
    };
    const auto report = [&](const char* what) {
        std::sort(t.begin(), t.end());
        std::cout << sr / 1000.0 << " kHz / " << block << (stereo ? " stereo " : " mono ") << pedals << " pedals + amp, " << what << ": median "
                  << juce::String(t[t.size() / 2], 1) << "  p99 " << juce::String(t[t.size() * 99 / 100], 1) << "  max " << juce::String(t.back(), 1) << std::endl;
        t.clear();
    };
    r.out.reserve(static_cast<size_t>(20.0 * sr));
    r.right.reserve(static_cast<size_t>(20.0 * sr));
    for (int i = 0; i < static_cast<int>(4.0 / length); ++i) run();
    report("steady");
    const auto state = stateOf(r.p);
    r.load(state); // all models again, under sound; the loads run on their own thread
    while (r.busy()) { run(); pump(); }
    for (int i = 0; i < static_cast<int>(0.2 / length); ++i) run();
    std::sort(t.begin(), t.end());
    std::cout << "    project opened: blocks above 100 %: " << std::count_if(t.begin(), t.end(), [](double x) { return x > 100.0; }) << " of " << t.size()
              << ", max " << juce::String(t.back(), 1) << std::endl;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 2 && juce::String(argv[1]) == "--bench") {
        const juce::File file{juce::String(argv[2])};
#ifdef BUZZRIG_PEDAL_BASE
        const std::vector<int> counts{0, 1};
#else
        const std::vector<int> counts{0, 1, 4};
#endif
        for (const bool stereo : {false, true})
            for (const auto& [sr, block] : {std::pair<double, int>{48000.0, 64}, {96000.0, 64}})
                for (const int pedals : counts) bench(file, pedals, stereo, sr, block);
        return 0;
    }
#ifndef BUZZRIG_PEDAL_BASE
    gDir = juce::File::createTempFile("pedal_chain_connect");
    gDir.createDirectory();
    sound();
    damaged();
    files();
    sides();
    latency();
    clicks();
    projectUnderSound();
    gDir.deleteRecursively();
#endif
    std::cout << gRun - gFail << " / " << gRun << std::endl;
    return gFail == 0 ? 0 : 1;
}
