// buzzrig_presets_test — v3 card 24-presets: factory programs in the real processor.
//   Written before the first run:
//   N   numbers and names of the first nine programs as released; 18 in all, each in a section of the list
//   P   a program after any other state (every parameter moved, or another program) gives the parameters and the cabinets of the
//       same program in a new instance, to the bit, and leaves every parameter of kAbSharedParams alone; the same for its sound
//   U   a NAM model and IRs of the user stay in their slots or remembered; only 7 and 8 play them
//   S   chosen under a steady tone: no step above 1.25 x the larger step of the two programs playing + 1e-4 (as RIG A/B);
//       pause at most 120 ms (250 ms with Transpose HQ); chosen on a ringing note and then silence: at most -70 dBFS RMS from 0.5 s on
//   T   chosen from another thread while audio runs: finite, no step above 1.25 x the largest of the programs playing + 1e-4, no
//       operator new; chosen in the middle of a block (added after the first run): that block is silent but for the release
//   A   RIG A/B: a program goes into the playing side, the other side stays; a saved project gives back the same sound
//   R   24-program-state: the number of the program comes back with a project, a side, a user preset and an undo of the host, and
//       restoring it applies nothing
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <thread>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::ProgramGroup;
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
int g_pass = 0, g_fail = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s%s\n", ok ? "PASS" : "FAIL", name.toRawUTF8(), detail.isEmpty() ? "" : ("  [" + detail + "]").toRawUTF8());
    std::fflush(stdout);
}
constexpr int kCount = 34;
constexpr double kPi = juce::MathConstants<double>::pi;

float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const juce::String& id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
bool shared(const juce::String& id) {
    return std::any_of(std::begin(buzzrig::kAbSharedParams), std::end(buzzrig::kAbSharedParams), [&](const char* s) { return id == s; });
}
std::vector<std::pair<juce::String, float>> values(BuzzRigProcessor& p, bool ofUser) {
    std::vector<std::pair<juce::String, float>> v;
    for (auto* base : p.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(base))
            if (shared(r->getParameterID()) == ofUser) v.push_back({r->getParameterID(), get(p, r->getParameterID().toRawUTF8())});
    if (!ofUser)
        for (int c = 0; c < 2; ++c) {
            const auto i = p.getCabSlotInfo(c);
            v.push_back({"cab" + juce::String(c), i.isCustomIr ? 100.0f : static_cast<float>(i.builtinPreset)});
        }
    return v;
}
void disturb(BuzzRigProcessor& p) {
    for (auto* prm : p.getParameters()) prm->setValueNotifyingHost(prm->getDefaultValue() < 0.5f ? 0.9f : 0.1f);
}
void start(BuzzRigProcessor& p, double sr = 48000.0, int block = 512) {
    p.setNonRealtime(true);
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);
    p.performHousekeeping();
}
using Input = std::function<float(long long)>;
struct Player {
    BuzzRigProcessor& p;
    double sr = 48000.0;
    int block = 512;
    long long pos = 0;
    std::vector<float> out[2];
    void run(double seconds, const Input& in) {
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        for (int left = static_cast<int>(std::ceil(seconds * sr / block)); left > 0; --left) {
            for (int i = 0; i < block; ++i)
                for (int c = 0; c < 2; ++c) buf.setSample(c, i, in(pos + i));
            g_armed = true;
            p.processBlock(buf, midi);
            g_armed = false;
            for (int c = 0; c < 2; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + block);
            pos += block;
        }
    }
    std::size_t size() const { return out[0].size(); }
    double step(std::size_t from, std::size_t to) const {
        double m = 0.0;
        for (const auto& y : out)
            for (std::size_t i = std::max<std::size_t>(from, 1); i < std::min(to, y.size()); ++i)
                m = std::isfinite(y[i]) ? std::max(m, static_cast<double>(std::abs(y[i] - y[i - 1]))) : 1.0e9;
        return m;
    }
    double rmsDb(std::size_t from, std::size_t to) const {
        double e = 0.0;
        for (std::size_t i = from; i < to; ++i) e += 0.5 * (out[0][i] * out[0][i] + out[1][i] * out[1][i]);
        return 10.0 * std::log10(std::max(e / static_cast<double>(to - from), 1.0e-30));
    }
};
Input tone(double sr) { return [sr](long long n) { return static_cast<float>(0.2 * std::sin(2.0 * kPi * 197.0 * static_cast<double>(n) / sr)); }; }
float quiet(long long) { return 0.0f; }
void pump(const std::function<bool()>& done) {
    for (int i = 0; i < 4000 && !done(); ++i) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
}

void names() {
    const juce::StringArray released{"Modern Rhythm (High-Gain)", "Crunch Rhythm (Tight)", "Frozen Shimmer (Ambient Clean)",
        "Octave Dive (Bend +2 Oct)", "Drop C Chug (-4 st + Doubler)", "Octave Doom Wall (OCT Sub)", "Soaring Tape Lead (DLY/REV)",
        "Neutral Rig (Noon EQ)", "BuzzOuter Signature (Custom IR)"};
    BuzzRigProcessor p;
    juce::StringArray all;
    int groups[9] = {};
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        all.addIfNotAlreadyThere(p.getProgramName(i));
        ++groups[static_cast<int>(BuzzRigProcessor::getProgramGroup(i))];
    }
    bool same = p.getNumPrograms() >= 9;
    for (int i = 0; same && i < 9; ++i) same = p.getProgramName(i) == released[i];
    check(same, "N1 the first nine keep their numbers and names (four renamed by 24-names)");
    check(p.getNumPrograms() == kCount && all.size() == kCount && p.getProgramName(kCount).isEmpty(), "N2 number of programs, names differ", juce::String(all.size()));
    check(groups[0] >= 3 && groups[1] >= 3 && groups[2] >= 3 && groups[3] >= 2 && groups[4] >= 2 && groups[5] == 4
          && groups[6] >= 2 && groups[7] >= 3 && groups[8] >= 3, "N3 every section is filled");
}

void parameters() {
    int badValue = 0, badUser = 0, pairs = 0, badPairs = 0;
    juce::StringArray which;
    BuzzRigProcessor walk;
    const auto userDefaults = values(walk, true);
    std::vector<std::vector<std::pair<juce::String, float>>> fresh;
    for (int i = 0; i < kCount; ++i) {
        BuzzRigProcessor a, b;
        a.setCurrentProgram(i);
        fresh.push_back(values(a, false));
        disturb(b);
        const auto user = values(b, true);
        b.setCurrentProgram(i);
        const auto got = values(b, false);
        for (std::size_t k = 0; k < got.size(); ++k)
            if (got[k] != fresh.back()[k]) { ++badValue; which.addIfNotAlreadyThere(got[k].first); }
        badUser += values(b, true) != user || values(a, true) != userDefaults;
    }
    check(badValue == 0, "P1 every parameter moved before: the program sets all of them but the user's", which.joinIntoString(" "));
    check(badUser == 0, "P2 input, output, both gates, tuner and limiter stay as they were");
    for (int q = 0; q < kCount; ++q)
        for (int i = 0; i < kCount; ++i) {
            walk.setCurrentProgram(q);
            walk.setCurrentProgram(i);
            ++pairs;
            badPairs += values(walk, false) != fresh[static_cast<std::size_t>(i)];
        }
    check(badPairs == 0 && pairs == kCount * kCount, "P3 every program after every other", juce::String(badPairs) + " of " + juce::String(pairs));
    bool ampOn = true;
    for (int i = 0; i < kCount; ++i) {
        walk.setCurrentProgram(i);
        ampOn = ampOn && (get(walk, P::kAmpUseNam) > 0.5f) == BuzzRigProcessor::isProgramUserModel(i) && get(walk, P::kPedalNamOn) < 0.5f
                && get(walk, P::kAmpSecOn) > 0.5f && get(walk, P::kCabSecOn) > 0.5f;
    }
    check(ampOn, "P4 the built-in amp in all but UserModel (7, 8, 32, 33), amp and cab switched on");
}

std::vector<float> sound(BuzzRigProcessor& p, int program) {
    p.setCurrentProgram(program);
    p.performHousekeeping();
    start(p);
    Player r{p};
    r.run(0.4, tone(48000.0));
    auto y = r.out[0];
    y.insert(y.end(), r.out[1].begin(), r.out[1].end());
    return y;
}

void userModels(const juce::File& dir) {
    const auto model = dir.getChildFile("user.nam"), ir = dir.getChildFile("user.wav");
    juce::File(BUZZRIG_NAM_EXAMPLE_MODEL).copyFileTo(model);
    {
        juce::AudioBuffer<float> b(1, 512);
        for (int i = 0; i < 512; ++i) b.setSample(0, i, std::exp(-0.05f * static_cast<float>(i)) * (i % 2 ? -0.5f : 0.5f));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os(ir.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
        if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, 512); }
    }
    BuzzRigProcessor p;
    int done = 0;
    auto onDone = [&](const juce::String& e) { if (e.isEmpty()) ++done; };
    for (int c = 0; c < 4; ++c) p.loadNamFileAsync(c, model, {}, 0, 0, "amp", onDone);
    p.loadPedalNamFileAsync(model, {}, 0, 0, onDone);
    for (int c = 0; c < 2; ++c) p.loadCabIrFileAsync(c, ir, {}, 0, 0, onDone);
    pump([&] { return done == 7; });
    p.performHousekeeping();
    check(done == 7, "U0 fixture: four models, a pedal and two IRs loaded", juce::String(done));
    auto kept = [&] {
        bool ok = p.getPedalNamInfo().hasModel;
        for (int c = 0; c < 4; ++c) ok = ok && p.getNamSlotInfo(c).filePath == model.getFullPathName();
        for (int c = 0; c < 2; ++c) ok = ok && p.getCabSlotInfo(c).lastCustomIrPath == ir.getFullPathName();
        return ok;
    };
    juce::StringArray lost, changed, builtin;
    for (int i = 0; i < kCount; ++i) {
        BuzzRigProcessor plain;
        const auto want = sound(plain, i);
        p.releaseResources();
        p.setCurrentProgram(i);
        const bool mine = BuzzRigProcessor::isProgramUserModel(i);
        if (mine) {
            pump([&] { return p.getCabSlotInfo(0).isCustomIr && p.getCabSlotInfo(1).isCustomIr && !p.isCabIrLoadPending(0) && !p.isCabIrLoadPending(1); });
            if (!p.getCabSlotInfo(0).isCustomIr || !p.getCabSlotInfo(1).isCustomIr) builtin.add(juce::String(i));
        } else if (p.getCabSlotInfo(0).isCustomIr || p.getCabSlotInfo(1).isCustomIr) {
            builtin.add(juce::String(i));
        }
        if (!kept()) lost.add(juce::String(i));
        if ((sound(p, i) == want) == mine) changed.add(juce::String(i));
    }
    check(lost.isEmpty(), "U1 models stay in their slots, IRs stay remembered", lost.joinIntoString(" "));
    check(builtin.isEmpty(), "U2 the IRs of the user play in UserModel programs only", builtin.joinIntoString(" "));
    check(changed.isEmpty(), "U3 with files of the user in every slot: the sound of a new instance, except UserModel", changed.joinIntoString(" "));
}

void switching(double sr, int block) {
    juce::StringArray clicks, late, tails;
    double worst = 0.0, longest = 0.0, loudest = -300.0;
    std::vector<double> own(kCount);
    for (int i = 0; i < kCount; ++i) {
        BuzzRigProcessor p;
        p.setCurrentProgram(i);
        start(p, sr, block);
        Player r{p, sr, block};
        r.run(1.6, tone(sr));
        own[static_cast<std::size_t>(i)] = r.step(static_cast<std::size_t>(0.1 * sr), r.size());
    }
    for (int q = 0; q < kCount; ++q)
        for (int k : {1, 5, 8, 13}) {
            const int i = (q + k) % kCount;
            BuzzRigProcessor p;
            p.setCurrentProgram(q);
            start(p, sr, block);
            Player r{p, sr, block};
            r.run(0.6, tone(sr));
            const auto at = r.size();
            p.setCurrentProgram(i);
            r.run(0.7, tone(sr));
            const auto name = juce::String(q) + ">" + juce::String(i);
            const double limit = 1.25 * std::max(own[static_cast<std::size_t>(q)], own[static_cast<std::size_t>(i)]) + 1.0e-4;
            const double step = r.step(at, r.size()) / limit;
            worst = std::max(worst, step);
            if (step > 1.0) clicks.add(name + " " + juce::String(step, 2));
            std::size_t first = r.size();
            for (std::size_t n = at + static_cast<std::size_t>(0.012 * sr); n < r.size(); ++n)
                if (std::abs(r.out[0][n]) > 1.0e-3f) { first = n; break; }
            const double ms = 1000.0 * static_cast<double>(first - at) / sr;
            longest = std::max(longest, ms);
            if (ms > 120.0) late.add(name + " " + juce::String(ms, 0));

            r.run(0.1, tone(sr)); // the note still rings
            p.setCurrentProgram(q);
            const auto stop = r.size();
            r.run(2.0, quiet);
            const double tail = r.rmsDb(stop + static_cast<std::size_t>(0.5 * sr), r.size());
            loudest = std::max(loudest, tail);
            if (tail > -70.0) tails.add(juce::String(i) + ">" + juce::String(q) + " " + juce::String(tail, 1));
        }
    const auto at = juce::String(sr / 1000.0, 1) + " kHz, " + juce::String(block);
    check(clicks.isEmpty(), "S1 no click, " + at, "worst " + juce::String(worst, 2) + " of the limit; " + clicks.joinIntoString(", "));
    check(late.isEmpty(), "S2 pause, " + at, "longest " + juce::String(longest, 0) + " ms " + late.joinIntoString(", "));
    check(tails.isEmpty(), "S3 nothing of the note before is left after 0.5 s, " + at, "loudest " + juce::String(loudest, 1) + " dBFS " + tails.joinIntoString(", "));
}

void otherThread() {
    BuzzRigProcessor p;
    p.setCurrentProgram(0);
    start(p, 48000.0, 64);
    Player r{p, 48000.0, 64};
    double limit = 0.0;
    for (int i = 0; i < kCount; ++i) {
        BuzzRigProcessor one;
        one.setCurrentProgram(i);
        start(one, 48000.0, 64);
        Player y{one, 48000.0, 64};
        y.run(1.0, tone(48000.0));
        limit = std::max(limit, y.step(4800, y.size()));
    }
    r.run(0.3, tone(48000.0));
    const auto from = r.size();
    g_allocs = 0;
    std::atomic<bool> stop{false};
    std::thread host([&] {
        for (int i = 1; !stop; ++i) {
            p.setCurrentProgram(i % kCount);
            juce::Thread::sleep(23 + 7 * (i % 13));
        }
    });
    r.run(20.0, tone(48000.0));
    stop = true;
    host.join();
    check(r.step(from, r.size()) <= 1.25 * limit + 1.0e-4, "T1 programs chosen from another thread at any moment: no click",
          juce::String(r.step(from, r.size()), 4) + " against " + juce::String(limit, 4));
    check(g_allocs.load() == 0, "T2 no operator new in processBlock", juce::String(g_allocs.load()));
}

// The play head is asked in the middle of processBlock(): a program chosen there lands in a block that has read half of the old one.
void insideBlock() {
    struct Head : juce::AudioPlayHead {
        std::function<void()> once;
        juce::Optional<PositionInfo> getPosition() const override {
            if (auto f = std::exchange(const_cast<Head*>(this)->once, nullptr)) f();
            return {};
        }
    } head;
    juce::StringArray bad;
    for (int q = 0; q < kCount; ++q) {
        BuzzRigProcessor p;
        p.setPlayHead(&head);
        p.setCurrentProgram(q);
        start(p, 48000.0, 512);
        Player r{p, 48000.0, 512};
        r.run(0.6, tone(48000.0));
        const auto at = r.size();
        const double limit = 1.25 * r.step(at - 9600, at) + 1.0e-4;
        head.once = [&] { p.setCurrentProgram((q + 5) % kCount); };
        r.run(0.01, tone(48000.0)); // one block: 480 samples of release, then nothing
        float left = 0.0f;
        for (std::size_t n = at + 480; n < r.size(); ++n) left = std::max({left, std::abs(r.out[0][n]), std::abs(r.out[1][n])});
        if (r.size() != at + 512 || left > 0.0f || r.step(at, r.size()) > limit) bad.add(juce::String(q));
        p.setPlayHead(nullptr);
    }
    check(bad.isEmpty(), "T3 chosen in the middle of a block: the mixture of two programs is not played", bad.joinIntoString(" "));
}

void sides(const juce::File& dir) {
    BuzzRigProcessor p;
    p.setCurrentProgram(4);
    p.selectAbSide(1); // B starts as a copy of A
    pump([&] { p.performHousekeeping(); return !p.getAbStatus().busy; });
    p.setCurrentProgram(9);
    const auto b = values(p, false);
    p.selectAbSide(0);
    pump([&] { p.performHousekeeping(); return !p.getAbStatus().busy; });
    BuzzRigProcessor four;
    four.setCurrentProgram(4);
    const bool a4 = p.getAbStatus().active == 0 && values(p, false) == values(four, false);
    p.selectAbSide(1);
    pump([&] { p.performHousekeeping(); return !p.getAbStatus().busy; });
    check(a4 && p.getAbStatus().active == 1 && values(p, false) == b, "A1 a program goes into the playing side, the other one keeps its own");

    juce::StringArray differ, presets;
    const auto file = dir.getChildFile("program.buzzpreset");
    for (int i = 0; i < kCount; ++i) {
        BuzzRigProcessor from, project, preset;
        const auto want = sound(from, i);
        juce::MemoryBlock state;
        from.getStateInformation(state);
        for (auto* to : {&project, &preset}) to->setCurrentProgram((i + 7) % kCount);
        project.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        const bool ok = from.saveUserPreset(file).isEmpty() && preset.loadUserPreset(file).isEmpty();
        auto play = [](BuzzRigProcessor& x) {
            start(x);
            Player r{x};
            r.run(0.4, tone(48000.0));
            auto y = r.out[0];
            y.insert(y.end(), r.out[1].begin(), r.out[1].end());
            return y;
        };
        if (play(project) != want) differ.add(juce::String(i));
        if (!ok || play(preset) != want) presets.add(juce::String(i));
    }
    file.deleteFile();
    check(differ.isEmpty(), "A2 a project saved with a program sounds the same when it is opened over another program", differ.joinIntoString(" "));
    check(presets.isEmpty(), "A3 the same through SAVE and LOAD", presets.joinIntoString(" "));
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }

void restored() {
    juce::StringArray wrong, applied, resaved;
    for (int i = 0; i < kCount; ++i) {
        BuzzRigProcessor from, to;
        from.setCurrentProgram(i);
        set(from, P::kAmpGain, 9.7f);
        const auto want = values(from, false);
        const auto state = stateOf(from);
        to.setCurrentProgram((i + 7) % kCount);
        load(to, state);
        if (to.getCurrentProgram() != i) wrong.add(juce::String(i));
        // What the VST3 wrapper does next: the number goes to the host as a value of 0..1 and comes back as "choose this program"
        // unless it is the current one.
        const double v = static_cast<double>(to.getCurrentProgram()) / (kCount - 1);
        const int again = std::min(kCount - 1, static_cast<int>(v * kCount));
        if (again != to.getCurrentProgram()) to.setCurrentProgram(again);
        if (values(to, false) != want) applied.add(juce::String(i));
        if (stateOf(to) != state) resaved.add(juce::String(i));
    }
    check(wrong.isEmpty(), "R1 the number of the program is in the project", wrong.joinIntoString(" "));
    check(applied.isEmpty(), "R2 opening applies nothing: a changed knob stays changed, also after the VST3 round trip", applied.joinIntoString(" "));
    check(resaved.isEmpty(), "R3 save, load, save: the same bytes", resaved.joinIntoString(" "));

    auto is = [](BuzzRigProcessor& p, int index, bool modified) {
        const auto s = p.getProgramStatus();
        return s.index == index && s.modified == modified;
    };
    juce::StringArray fresh, turned, back, userOnly;
    for (int i = 0; i < kCount; ++i) {
        BuzzRigProcessor from, to;
        from.setCurrentProgram(i);
        for (const char* id : {P::kInputGain, P::kOutputGain}) set(from, id, 3.0f);
        set(from, P::kTunerMute, 1.0f);
        if (!is(from, i, false)) userOnly.add(juce::String(i));
        load(to, stateOf(from));
        if (!is(to, i, false)) fresh.add(juce::String(i));
        const float gain = get(from, P::kAmpGain);
        set(from, P::kAmpGain, gain > 5.0f ? gain - 0.1f : gain + 0.1f);
        load(to, stateOf(from));
        if (!is(from, i, true) || !is(to, i, true)) turned.add(juce::String(i));
        set(to, P::kAmpGain, gain);
        if (!is(to, i, false)) back.add(juce::String(i));
    }
    check(userOnly.isEmpty(), "R4 INPUT, OUTPUT and the tuner do not mark a program as changed", userOnly.joinIntoString(" "));
    check(fresh.isEmpty(), "R5 opened as saved: not marked", fresh.joinIntoString(" "));
    check(turned.isEmpty(), "R6 one knob turned by 0.1: marked, also after opening", turned.joinIntoString(" "));
    check(back.isEmpty(), "R7 turned back: the mark goes", back.joinIntoString(" "));
    {
        BuzzRigProcessor p;
        p.setCurrentProgram(3);
        p.selectCabPreset(0, 0);
        pump([&] { return !p.isCabIrLoadPending(0); });
        check(is(p, 3, true), "R8 another built-in cabinet: marked");
    }

    // Old projects carry no number. The bytes of a new instance are those of the build before this card.
    BuzzRigProcessor blank, old;
    const auto none = stateOf(blank);
    old.setCurrentProgram(5);
    load(old, none);
    check(is(blank, -1, false) && is(old, -1, false) && old.getCurrentProgram() == 0 && stateOf(old) == none,
          "R9 a project without a number: no program, the wrappers get 0, saved again to the same bytes");
    auto withNumber = [&](const juce::String& text) {
        BuzzRigProcessor p;
        const auto xml = juce::AudioProcessor::getXmlFromBinary(none.getData(), static_cast<int>(none.getSize()));
        xml->setAttribute("program", text);
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary(*xml, m);
        load(p, m);
        return p.getProgramStatus().index;
    };
    check(withNumber(juce::String(kCount - 1)) == kCount - 1 && withNumber(juce::String(kCount)) == -1 && withNumber("-1") == -1
              && withNumber("x") == -1 && withNumber("4294967299") == -1
              && withNumber("") == -1, "R10 a number this build does not have, or no number at all: no program");

    { // sides
        BuzzRigProcessor p, q;
        auto side = [](BuzzRigProcessor& x, int s) {
            x.selectAbSide(s);
            pump([&] { x.performHousekeeping(); return !x.getAbStatus().busy; });
        };
        p.setCurrentProgram(4);
        side(p, 1);
        const bool copied = is(p, 4, false);
        p.setCurrentProgram(9);
        set(p, P::kAmpGain, 9.7f);
        side(p, 0);
        const bool a = is(p, 4, false);
        load(q, stateOf(p)); // saved while A plays
        const bool qa = is(q, 4, false);
        side(q, 1);
        side(p, 1);
        check(copied && a && is(p, 9, true) && qa && is(q, 9, true), "R11 each side keeps its program, also in a saved project");
        p.copyAbSide(0);
        pump([&] { p.performHousekeeping(); return !p.getAbStatus().busy; });
        check(p.getAbStatus().active == 1 && is(p, 4, false), "R12 A copied onto B: B is that program too");
        // The same rig without a number on the other side: an exchange without a gap still changes the name.
        BuzzRigProcessor r;
        r.setCurrentProgram(6);
        side(r, 1);
        const auto xml = juce::AudioProcessor::getXmlFromBinary(stateOf(r).getData(), static_cast<int>(stateOf(r).getSize()));
        xml->getChildByName("AB_SIDES")->getFirstChildElement()->removeAttribute("program");
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary(*xml, m);
        load(r, m);
        side(r, 0);
        const bool nameless = is(r, -1, false);
        side(r, 1);
        check(nameless && is(r, 6, false), "R13 equal sides, one without a number");
    }
    { // user presets and undo of the host (it restores a whole state)
        const auto file = juce::File::createTempFile(".buzzpreset");
        BuzzRigProcessor p, q;
        p.setCurrentProgram(11);
        const auto before = stateOf(p);
        set(p, P::kAmpGain, 9.7f);
        const bool ok = p.saveUserPreset(file).isEmpty() && q.loadUserPreset(file).isEmpty();
        check(ok && is(q, 11, true), "R14 SAVE and LOAD");
        p.setCurrentProgram(2);
        load(p, before);
        check(is(p, 11, false), "R15 undo of the host: the program before, not marked");
        file.replaceWithText(file.loadFileAsString().replace("version", "x").replace("value=\"", "value=\"nan"));
        check(p.loadUserPreset(file).isNotEmpty() && is(p, 11, false), "R16 a refused preset leaves the program alone");
        file.deleteFile();
    }
}
} // namespace

void bankSearchAndFavorites(const juce::File& dir) {
    const auto settings = dir.getChildFile("bank-settings.json");
    {
        BuzzRigProcessor p(settings);
        check(p.getNumPrograms() == kCount, "B1 bank has 34 programs (30..40)");
        check(!p.filterPrograms("synth").empty(), "B2 search finds synth programs");
        check(p.filterPrograms("cab c+d").size() == 1 && p.filterPrograms("cab c+d")[0] == 20, "B3 search finds Tight Modern Blend (Cab C+D)");
        check(p.filterPrograms("", static_cast<int>(ProgramGroup::Sub)).size() >= 2, "B4 filter by SUB category");
        check(p.filterPrograms("", static_cast<int>(ProgramGroup::Creative)).size() >= 3, "B5 filter by Creative category");
        check(p.filterPrograms("external nam").size() == 2, "B6 search finds external NAM placeholders");
        check(p.setProgramFavorite(26, true) && p.setProgramFavorite(0, true), "B7 save favorites");
        check(p.isProgramFavorite(26) && p.isProgramFavorite(0) && !p.isProgramFavorite(1), "B8 favorites query");
        check(p.filterPrograms("", -1, true).size() == 2, "B9 filter favoritesOnly returns 2");
        check(p.setProgramFavorite(0, false) && !p.isProgramFavorite(0), "B10 unfavorite removes program");
    }
    {
        BuzzRigProcessor q(settings);
        check(q.isProgramFavorite(26) && !q.isProgramFavorite(0) && q.getFavoritePrograms().size() == 1,
              "B11 favorites persist across instances");
        // save -> load -> save on a new Synth program (26)
        q.setCurrentProgram(26);
        juce::MemoryBlock s1, s2;
        q.getStateInformation(s1);
        BuzzRigProcessor r(settings);
        r.setStateInformation(s1.getData(), static_cast<int>(s1.getSize()));
        r.getStateInformation(s2);
        check(r.getProgramStatus().index == 26 && s1.getSize() > 0 && s2.getSize() > 0, "B12 save -> load -> save preserves new program 26");
    }
    // Corrupt settings file must not crash or throw
    const auto corrupt = dir.getChildFile("corrupt-settings.json");
    corrupt.replaceWithText("{not valid json[[[");
    BuzzRigProcessor c(corrupt);
    check(c.getFavoritePrograms().empty() && !c.isProgramFavorite(0), "B13 corrupt settings file handled safely");
}

// 24-amp-levels. A loud guitar, peak -6 dBFS: a low chord struck every 0.4 s. What goes into the output protection stays below its
// knee (0.89) in every program, with BOOST and without it. Measured at Output -18 dB, where the protection is not reached. The
// loudness of the programs on real guitars: iterations/24-amp-levels.py.
void hotGuitar() {
    const double sr = 48000.0;
    const auto chord = [sr](long long n) {
        const double t = static_cast<double>(n % 19200) / sr, w = 2.0 * kPi * static_cast<double>(n) / sr;
        double y = 0.0;
        for (const double f : {82.41, 123.47, 164.81})
            y += std::sin(w * f) + 0.5 * std::sin(w * 3.0 * f) + 0.25 * std::sin(w * 7.0 * f);
        return y * std::exp(-t * 5.0) * std::min(1.0, t / 0.002);
    };
    double top = 0.0;
    for (long long n = 0; n < 192000; ++n) top = std::max(top, std::abs(chord(n)));
    const Input loud = [chord, top](long long n) { return static_cast<float>(0.501187 / top * chord(n)); };
    juce::StringArray over;
    double worst = -200.0;
    for (const bool boost : {false, true}) {
        for (int i = 0; i < kCount; ++i) {
            BuzzRigProcessor p;
            set(p, P::kOutputGain, -18.0f);
            set(p, P::kBoostOn, boost ? 1.0f : 0.0f);
            p.setCurrentProgram(i);
            p.performHousekeeping();
            start(p);
            Player r{p};
            r.run(4.0, loud);
            float peak = 0.0f;
            for (const auto& y : r.out)
                for (float x : y) peak = std::max(peak, std::abs(x));
            const double db = 20.0 * std::log10(static_cast<double>(peak) + 1.0e-12) + 18.0;
            worst = std::max(worst, db);
            if (db > 20.0 * std::log10(0.89) || !std::isfinite(peak))
                over.add(juce::String(i) + (boost ? " BOOST " : " ") + juce::String(db, 2));
        }
    }
    check(over.isEmpty(), "H1 a hot guitar, BOOST off and on: every program stays below the knee of the output protection",
          over.isEmpty() ? "highest " + juce::String(worst, 2) + " dBFS" : over.joinIntoString(", "));
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-presets-test-" + juce::Uuid().toString());
    dir.createDirectory();
    names();
    restored();
    parameters();
    userModels(dir);
    bankSearchAndFavorites(dir);
    switching(48000.0, 512);
    switching(44100.0, 64);
    otherThread();
    insideBlock();
    sides(dir);
    hotGuitar();
    dir.deleteRecursively();
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
