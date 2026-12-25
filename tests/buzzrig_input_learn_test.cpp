// buzzrig_input_learn_test — v3 card 23-autogain: LEARN in the real BuzzRigProcessor and editor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * after an applied LEARN the DI after inputGain peaks within kTolDb of the target (10 ms window peaks, 99th
//     percentile computed here, and the processor's own input meter);
//   * output while measuring is bit-identical to an instance that does not measure;
//   * exactly one begin/end gesture on inputGain per applied result, none otherwise;
//   * cancel, closed editor, state / preset load, too quiet input: inputGain untouched;
//   * no operator new in processBlock while measuring.
// Optional argv[1]: directory for PNG snapshots. Exit code 0 = all PASS.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <thread>
#include <vector>

using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;
using Kind = BuzzRigProcessor::InputLearnOutcome::Kind;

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
constexpr double kTolDb = 0.5;
constexpr double kPi = 3.141592653589793;

int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
float amp(double db) { return static_cast<float>(std::pow(10.0, db / 20.0)); }

// A test signal: sample index, sample rate, channel.
using Gen = std::function<float(long long, double, int)>;
Gen sine(double dbL, double dbR, double hz = 110.0) {
    return [=](long long n, double sr, int ch) { return amp(ch == 0 ? dbL : dbR) * static_cast<float>(std::sin(2.0 * kPi * hz * static_cast<double>(n) / sr)); };
}
Gen sine(double db) { return sine(db, db); }
// 80 ms of 220 Hz every 250 ms over a -60 dBFS floor: what a chugged riff looks like to the meter.
Gen bursts(double db) {
    return [=](long long n, double sr, int) {
        const double t = std::fmod(static_cast<double>(n) / sr, 0.25);
        return amp(t < 0.08 ? db : -60.0) * static_cast<float>(std::sin(2.0 * kPi * 220.0 * static_cast<double>(n) / sr));
    };
}

float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
float gain(BuzzRigProcessor& p) { return get(p, P::kInputGain); }

struct Gestures : juce::AudioProcessorParameter::Listener {
    explicit Gestures(BuzzRigProcessor& p) : prm(*p.getAPVTS().getParameter(P::kInputGain)) { prm.addListener(this); }
    ~Gestures() override { prm.removeListener(this); }
    void parameterValueChanged(int, float) override { ++values; }
    void parameterGestureChanged(int, bool starting) override { starting ? ++begins : ++ends; }
    bool none() const { return begins == 0 && ends == 0 && values == 0; }
    juce::String text() const { return juce::String(begins) + " begin / " + juce::String(ends) + " end / " + juce::String(values) + " value"; }
    juce::RangedAudioParameter& prm;
    int begins = 0, ends = 0, values = 0;
};

std::unique_ptr<BuzzRigProcessor> make(double sr = 48000.0, int block = 512, bool stereo = false) {
    auto p = std::make_unique<BuzzRigProcessor>();
    p->setNonRealtime(true);
    if (stereo) set(*p, P::kStereoIn, 1.0f);
    p->setRateAndBufferSizeDetails(sr, block);
    p->prepareToPlay(sr, block);
    return p;
}

// Feeds `count` samples from `start`; collects the output and the highest input-meter reading.
struct Feed {
    std::vector<float> out;
    double meterDb = -200.0;
    long long next = 0;
    void run(BuzzRigProcessor& p, const Gen& gen, double sr, int block, long long count, bool keep = false, bool countAllocs = false) {
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        for (long long done = 0; done < count;) {
            const int len = static_cast<int>(std::min<long long>(block, count - done));
            juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, len);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < len; ++i) view.setSample(ch, i, gen(next + i, sr, ch));
            g_armed = countAllocs;
            p.processBlock(view, midi);
            g_armed = false;
            meterDb = std::max(meterDb, static_cast<double>(p.getInputLevelDb()));
            if (keep)
                for (int ch = 0; ch < 2; ++ch) out.insert(out.end(), view.getReadPointer(ch), view.getReadPointer(ch) + len);
            next += len;
            done += len;
        }
    }
};
long long secs(double s, double sr) { return static_cast<long long>(std::llround(s * sr)); }

// Independent estimate: exact nearest-rank 99th percentile of 10 ms window peaks above -50 dBFS over 4 s of the DI
// the processor is documented to measure.
double referencePeakDb(const Gen& gen, double sr, bool stereo) {
    const int win = static_cast<int>(std::lround(sr * 0.01));
    std::vector<double> peaks;
    for (int w = 0; w < 400; ++w) {
        double peak = 0.0;
        for (int i = 0; i < win; ++i) {
            const long long n = static_cast<long long>(w) * win + i;
            const float l = gen(n, sr, 0), r = gen(n, sr, 1);
            peak = std::max<double>(peak, stereo ? std::max(std::abs(l), std::abs(r)) : std::abs(0.5f * (l + r)));
        }
        const double db = 20.0 * std::log10(std::max(peak, 1.0e-12));
        if (db > -50.0) peaks.push_back(db);
    }
    if (peaks.empty()) return -200.0;
    std::sort(peaks.begin(), peaks.end());
    return peaks[(peaks.size() * 99 + 99) / 100 - 1];
}

// One full LEARN; returns the error of the peak after inputGain against the target, in dB.
void accuracy(const juce::String& name, const Gen& gen, double sr, int prepared, int block, bool stereo, int target = -12) {
    auto p = make(sr, prepared, stereo);
    set(*p, P::kInputGain, 7.0f); // the result is absolute: what was there before must not matter
    p->setInputLearnTarget(target);
    Gestures g(*p);
    Feed f;
    p->startInputLearn();
    f.run(*p, gen, sr, block, secs(4.05, sr));
    const bool untouched = g.none() && std::abs(gain(*p) - 7.0f) < 1.0e-4f;
    p->performHousekeeping();
    p->performHousekeeping();
    const double afterRef = referencePeakDb(gen, sr, stereo) + gain(*p);
    Feed after;
    after.run(*p, gen, sr, block, secs(0.5, sr)); // first blocks ramp from the old gain
    after.meterDb = -200.0;
    after.run(*p, gen, sr, block, secs(1.0, sr));
    const bool ok = untouched && p->getInputLearnOutcome().kind == Kind::Applied && !p->isInputLearning()
                    && std::abs(afterRef - target) <= kTolDb && std::abs(after.meterDb - target) <= kTolDb
                    && g.begins == 1 && g.ends == 1;
    check(ok, name, "gain " + juce::String(gain(*p), 2) + " dB, error ref " + juce::String(afterRef - target, 3)
                        + " / meter " + juce::String(after.meterDb - target, 3) + " dB, " + g.text()
                        + (untouched ? "" : ", CHANGED during measurement"));
}

juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }
juce::String textOf(const juce::MemoryBlock& m) {
    return m.getSize() > 9 ? juce::String::fromUTF8(static_cast<const char*>(m.getData()) + 8, static_cast<int>(m.getSize()) - 9)
                           : juce::String();
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* child : c.getChildren()) {
        if (child->getComponentID() == id) return child;
        if (auto* d = byId(*child, id)) return d;
    }
    return nullptr;
}
juce::Slider* inputKnob(juce::Component& c) {
    for (auto* child : c.getChildren()) {
        if (auto* s = dynamic_cast<juce::Slider*>(child))
            if (s->onDragStart != nullptr && std::abs(s->getMaximum() - 24.0) < 0.01) return s;
        if (auto* d = inputKnob(*child)) return d;
    }
    return nullptr;
}
void writePng(juce::Component& c, const juce::File& f) {
    const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File();
    if (argc > 1) shots.createDirectory();
    const Gen quiet = sine(-20.0);

    // ---------------- accuracy: rates, blocks, mono / stereo ----------------
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {1, 64, 512, 4096}) {
            const juce::String where = " " + juce::String(sr / 1000.0, 1) + "k/" + juce::String(block);
            const bool burst = block == 64 || block == 4096;
            accuracy("A mono" + where + (burst ? " bursts" : " sine"), burst ? bursts(-6.0) : sine(-20.0), sr, block, block, false);
        }
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        const juce::String where = " " + juce::String(sr / 1000.0, 1) + "k";
        accuracy("A stereo, louder R" + where, sine(-24.0, -10.0), sr, 512, 512, true);
        accuracy("A mono, (L+R)/2" + where, sine(-14.0, -4.5), sr, 512, 512, false);
        accuracy("A stereo, L = -R" + where,
                 [](long long n, double r, int ch) { return (ch == 0 ? 0.1f : -0.1f) * static_cast<float>(std::sin(2.0 * kPi * 110.0 * static_cast<double>(n) / r)); },
                 sr, 64, 64, true);
    }
    accuracy("A target -18", quiet, 48000.0, 512, 512, false, -18);
    accuracy("A target -6", quiet, 48000.0, 512, 512, false, -6);
    accuracy("A block 10000 > prepared 512, mono", bursts(-9.0), 48000.0, 512, 10000, false);
    accuracy("A block 10000 > prepared 512, stereo", sine(-30.0, -16.0), 48000.0, 512, 10000, true);
    accuracy("A block 1500 > prepared 64, stereo", sine(-16.0, -30.0), 96000.0, 64, 1500, true);

    // ---------------- the audio path ----------------
    for (bool stereo : {false, true}) {
        const juce::String mode = stereo ? " stereo" : " mono";
        auto a = make(48000.0, 512, stereo), b = make(48000.0, 512, stereo);
        const Gen gen = sine(-20.0, -14.0);
        Feed fa, fb;
        fa.run(*a, gen, 48000.0, 512, secs(0.5, 48000.0), true);
        fb.run(*b, gen, 48000.0, 512, secs(0.5, 48000.0), true);
        b->startInputLearn();
        g_allocs = 0;
        fb.run(*b, gen, 48000.0, 512, secs(4.5, 48000.0), true, true);
        const auto allocs = g_allocs.load();
        fa.run(*a, gen, 48000.0, 512, secs(4.5, 48000.0), true);
        check(fa.out == fb.out, "B output is bit-identical while measuring" + mode, juce::String(static_cast<int>(fa.out.size())) + " samples");
        check(allocs == 0, "B no operator new in processBlock while measuring" + mode, juce::String(allocs));
        check(b->getInputLearnProgress() >= 1.0f && b->isInputLearning(), "B finished, waiting for the message thread" + mode);
    }

    // ---------------- too quiet, limit, clip ----------------
    {
        auto p = make();
        set(*p, P::kInputGain, 3.5f);
        Gestures g(*p);
        Feed f;
        p->startInputLearn();
        f.run(*p, sine(-60.0), 48000.0, 512, secs(4.05, 48000.0));
        p->performHousekeeping();
        check(p->getInputLearnOutcome().kind == Kind::TooQuiet && !p->isInputLearning() && g.none() && std::abs(gain(*p) - 3.5f) < 1.0e-4f,
              "C too quiet: inputGain unchanged", g.text());
    }
    {
        auto p = make();
        Gestures g(*p);
        Feed f;
        p->startInputLearn();
        f.run(*p, sine(-45.0), 48000.0, 512, secs(4.05, 48000.0));
        p->performHousekeeping();
        const auto o = p->getInputLearnOutcome();
        check(o.kind == Kind::Applied && o.limited && std::abs(gain(*p) - 24.0f) < 1.0e-4f && g.begins == 1 && g.ends == 1,
              "C +33 dB wanted: +24 dB and said so", juce::String(gain(*p), 2));
        p->setInputLearnTarget(-18);
        p->startInputLearn();
        f.run(*p, sine(8.0), 48000.0, 512, secs(4.05, 48000.0));
        p->performHousekeeping();
        const auto c = p->getInputLearnOutcome();
        check(c.kind == Kind::Applied && c.limited && c.clipped && std::abs(gain(*p) + 24.0f) < 1.0e-4f,
              "C clipped input at +8 dBFS: -24 dB, limit and clip reported", juce::String(gain(*p), 2));
    }

    // ---------------- cancel, restart, no audio, prepareToPlay ----------------
    {
        auto p = make();
        set(*p, P::kInputGain, -4.0f);
        Gestures g(*p);
        Feed f;
        p->startInputLearn();
        f.run(*p, quiet, 48000.0, 512, secs(2.0, 48000.0));
        p->performHousekeeping();
        check(p->isInputLearning() && std::abs(p->getInputLearnProgress() - 0.5f) < 0.02f && g.none(),
              "D half way: progress, nothing written", juce::String(p->getInputLearnProgress(), 3));
        p->cancelInputLearn();
        f.run(*p, quiet, 48000.0, 512, secs(3.0, 48000.0));
        p->performHousekeeping();
        check(p->getInputLearnOutcome().kind == Kind::Cancelled && !p->isInputLearning() && g.none() && std::abs(gain(*p) + 4.0f) < 1.0e-4f,
              "D cancel: previous value stays", g.text());
        p->startInputLearn();
        f.run(*p, quiet, 48000.0, 512, secs(4.05, 48000.0));
        p->cancelInputLearn(); // complete but not applied yet
        p->performHousekeeping();
        check(g.none(), "D cancel after the last window, before the write: nothing written", g.text());
        p->startInputLearn();
        for (int i = 0; i < 20; ++i) p->performHousekeeping();
        check(p->isInputLearning() && juce::exactlyEqual(p->getInputLearnProgress(), 0.0f) && g.none(), "D no audio: no progress, no write");
        f.run(*p, quiet, 48000.0, 512, secs(1.0, 48000.0));
        p->setRateAndBufferSizeDetails(96000.0, 256);
        p->prepareToPlay(96000.0, 256);
        Feed f96;
        f96.run(*p, quiet, 96000.0, 256, secs(4.05, 96000.0));
        p->performHousekeeping();
        check(p->getInputLearnOutcome().kind == Kind::Applied && std::abs(-20.0f + gain(*p) + 12.0f) <= kTolDb && g.begins == 1,
              "D sample rate changed mid-way: restarts and stays accurate", juce::String(gain(*p), 2));
    }

    // ---------------- state and presets mid-way ----------------
    {
        auto source = make();
        set(*source, P::kInputGain, 2.5f);
        const auto saved = stateOf(*source);
        for (bool otherThread : {false, true}) {
            auto p = make();
            Gestures g(*p);
            Feed f;
            p->startInputLearn();
            f.run(*p, quiet, 48000.0, 512, secs(2.0, 48000.0));
            if (otherThread) std::thread([&] { load(*p, saved); }).join();
            else load(*p, saved);
            const bool stopped = !p->isInputLearning();
            const int begins = g.begins;
            f.run(*p, quiet, 48000.0, 512, secs(3.0, 48000.0));
            p->performHousekeeping();
            check(stopped && p->getInputLearnOutcome().kind == Kind::Cancelled && g.begins == begins && std::abs(gain(*p) - 2.5f) < 1.0e-4f,
                  juce::String("E state restore mid-way cancels") + (otherThread ? " (other thread)" : ""), juce::String(gain(*p), 2));
        }
        auto p = make();
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("learn.buzzpreset");
        p->setInputLearnTarget(-6);
        check(p->saveUserPreset(file).isEmpty() && !file.loadFileAsString().contains("inputLearnTarget"),
              "E a preset file carries no LEARN target");
        Feed f;
        for (bool factory : {false, true}) {
            Gestures g(*p);
            p->startInputLearn();
            f.run(*p, quiet, 48000.0, 512, secs(4.05, 48000.0)); // complete, not applied yet
            if (factory) p->setCurrentProgram(1);
            else check(p->loadUserPreset(file).isEmpty(), "E preset loads");
            p->performHousekeeping();
            check(!p->isInputLearning() && p->getInputLearnOutcome().kind == Kind::Cancelled && g.begins == 0
                      && std::abs(gain(*p)) < 1.0e-4f && p->getInputLearnTarget() == -6,
                  juce::String(factory ? "E factory" : "E user") + " preset cancels, the project keeps its target", g.text());
        }
        file.deleteFile();
    }

    // ---------------- target in the state ----------------
    {
        auto a = make();
        const auto old = stateOf(*a);
        check(a->getInputLearnTarget() == -12 && !textOf(old).contains("inputLearnTarget"), "F default -12 writes nothing");
        for (int target : {-18, -6}) {
            a->setInputLearnTarget(target);
            const auto saved = stateOf(*a);
            auto b = make();
            load(*b, saved);
            check(b->getInputLearnTarget() == target && stateOf(*b) == saved, "F save -> load -> save identical, " + juce::String(target));
            load(*b, old);
            check(b->getInputLearnTarget() == -12 && !textOf(stateOf(*b)).contains("inputLearnTarget"),
                  "F old session over " + juce::String(target) + " gives -12");
        }
    }

    // ---------------- nothing else starts a measurement ----------------
    {
        auto p = make();
        const auto saved = stateOf(*p);
        for (auto* prm : p->getParameters()) {
            prm->setValueNotifyingHost(1.0f);
            prm->setValueNotifyingHost(prm->getDefaultValue());
        }
        load(*p, saved);
        p->setCurrentProgram(0);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int cc = 0; cc < 128; ++cc) midi.addEvent(juce::MidiMessage::controllerEvent(1, cc, 127), cc);
        buf.clear();
        p->processBlock(buf, midi);
        Feed f;
        f.run(*p, quiet, 48000.0, 512, secs(5.0, 48000.0));
        p->performHousekeeping();
        check(!p->isInputLearning() && p->getInputLearnOutcome().serial == 0 && juce::exactlyEqual(p->getInputLearnProgress(), 0.0f),
              "G automation, MIDI, state and presets never start LEARN");
    }

    // ---------------- editor ----------------
    {
        auto p = make();
        auto editor = std::make_unique<BuzzRigEditor>(*p);
        auto* learn = dynamic_cast<juce::TextButton*>(byId(*editor, "inputLearn"));
        auto* target = dynamic_cast<juce::TextButton*>(byId(*editor, "inputLearnTarget"));
        auto* panel = dynamic_cast<buzzrig::InputLearnPanel*>(byId(*editor, "inputLearnPanel"));
        auto* knob = inputKnob(*editor);
        check(learn && target && panel && knob, "H LEARN, target, panel and INPUT knob present");
        if (!(learn && target && panel && knob)) return 1;
        check(learn->getButtonText() == "LEARN" && target->getButtonText() == "-12 dB" && !panel->isVisible() && learn->getTooltip().isNotEmpty()
                  && target->getTooltip().isNotEmpty(), "H idle: LEARN, -12 dB, no panel");
        for (const char* expected : {"-6 dB", "-18 dB", "-12 dB"}) {
            target->onClick();
            check(target->getButtonText() == expected, juce::String("H target cycles to ") + expected, target->getButtonText());
        }
        if (argc > 1) writePng(*editor, shots.getChildFile("learn-idle.png"));

        Feed f;
        set(*p, P::kInputGain, 1.0f);
        Gestures g(*p);
        learn->onClick();
        f.run(*p, quiet, 48000.0, 512, secs(1.0, 48000.0));
        editor->refreshInputLearnUI();
        check(p->isInputLearning() && learn->getButtonText() == "CANCEL" && !target->isEnabled() && panel->isVisible()
                  && panel->title() == "Play palm mutes and chords" && std::abs(panel->progress() - 0.25f) < 0.02f,
              "H measuring: CANCEL, hint, progress", panel->detail());
        check(editor->getLocalBounds().contains(editor->getLocalArea(panel, panel->getLocalBounds())), "H panel inside the window");
        for (auto* other : {static_cast<juce::Component*>(learn), static_cast<juce::Component*>(target)})
            check(!editor->getLocalArea(other, other->getLocalBounds()).intersects(editor->getLocalArea(knob, knob->getLocalBounds()))
                      && !editor->getLocalArea(panel, panel->getLocalBounds()).intersects(editor->getLocalArea(other, other->getLocalBounds())),
                  "H " + other->getComponentID() + " clear of the INPUT knob and the panel");
        if (argc > 1) writePng(*editor, shots.getChildFile("learn-measuring.png"));
        for (int i = 0; i < 60; ++i) editor->refreshInputLearnUI();
        check(panel->detail().startsWith("Waiting for audio"), "H stalled audio is said", panel->detail());
        learn->onClick();
        check(!p->isInputLearning() && learn->getButtonText() == "LEARN" && target->isEnabled() && panel->title() == "LEARN cancelled"
                  && g.none() && std::abs(gain(*p) - 1.0f) < 1.0e-4f, "H same button cancels", panel->title());
        panel->onDismiss();
        check(!panel->isVisible(), "H a click dismisses the message");

        // the knob turned during the measurement and still held when it ends
        learn->onClick();
        f.run(*p, quiet, 48000.0, 512, secs(1.0, 48000.0));
        knob->onDragStart();
        set(*p, P::kInputGain, -20.0f);
        f.run(*p, quiet, 48000.0, 512, secs(3.1, 48000.0));
        p->performHousekeeping();
        editor->refreshInputLearnUI();
        check(p->isInputLearning() && std::abs(gain(*p) + 20.0f) < 1.0e-4f && g.begins == 0 && panel->detail().contains("release"),
              "H result waits while INPUT is held", panel->detail());
        knob->onDragEnd();
        p->performHousekeeping();
        editor->refreshInputLearnUI();
        check(g.begins == 1 && g.ends == 1 && std::abs(gain(*p) - 8.0f) <= static_cast<float>(kTolDb) && panel->title() == "INPUT set to +" + juce::String(gain(*p), 1) + " dB",
              "H after release the absolute result is written once", panel->title() + " / " + panel->detail());
        check(std::abs(knob->getValue() - gain(*p)) < 0.01, "H the knob follows");
        if (argc > 1) writePng(*editor, shots.getChildFile("learn-done.png"));
        for (int i = 0; i < 301; ++i) editor->refreshInputLearnUI();
        check(!panel->isVisible(), "H the message goes away by itself");

        learn->onClick();
        f.run(*p, sine(-70.0), 48000.0, 512, secs(4.05, 48000.0));
        p->performHousekeeping();
        editor->refreshInputLearnUI();
        check(panel->title().startsWith("Too quiet") && g.begins == 1, "H too quiet is explained", panel->detail());
        if (argc > 1) writePng(*editor, shots.getChildFile("learn-quiet.png"));
        learn->onClick();
        f.run(*p, sine(3.0), 48000.0, 512, secs(4.05, 48000.0));
        p->performHousekeeping();
        editor->refreshInputLearnUI();
        check(panel->detail().startsWith("Input clipped"), "H clipping is warned", panel->detail());
        learn->onClick();
        f.run(*p, sine(-45.0), 48000.0, 512, secs(4.05, 48000.0));
        p->performHousekeeping();
        editor->refreshInputLearnUI();
        check(panel->detail().startsWith("Limit of 24 dB"), "H the limit is said", panel->detail());
        if (argc > 1) writePng(*editor, shots.getChildFile("learn-limit.png"));

        // closing the window
        const float before = gain(*p);
        const int begins = g.begins;
        learn->onClick();
        f.run(*p, quiet, 48000.0, 512, secs(2.0, 48000.0));
        knob->onDragStart();
        editor.reset();
        check(!p->isInputLearning() && p->getInputLearnOutcome().kind == Kind::Cancelled, "H closing the editor cancels");
        f.run(*p, quiet, 48000.0, 512, secs(3.0, 48000.0));
        p->performHousekeeping();
        check(g.begins == begins && juce::exactlyEqual(gain(*p), before), "H nothing is written after the window closed", g.text());
        editor = std::make_unique<BuzzRigEditor>(*p);
        panel = dynamic_cast<buzzrig::InputLearnPanel*>(byId(*editor, "inputLearnPanel"));
        check(panel != nullptr && !panel->isVisible(), "H a new window shows no old message");
        p->startInputLearn(); // the hold of the closed window is released
        f.run(*p, quiet, 48000.0, 512, secs(4.05, 48000.0));
        p->performHousekeeping();
        check(p->getInputLearnOutcome().kind == Kind::Applied, "H a LEARN after reopening completes");
    }

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
