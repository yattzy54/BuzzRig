// buzzrig_cab_align_connect_test — v3 cards 11-cab-align and 11-mir-align6: ALIGN of the playing cab slots inside the real
// BuzzRigProcessor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * Delay parameters (R23): every value of the old 0.05 ms grid is the same float as before, from the host and from a saved
//     project; every 0.01 ms value can be set; the old automation moves by at most 0.025 ms;
//   * files with shifts of 0 / 1 / 37 / 400 samples, both orders and polarities, at 44.1 / 48 / 96 kHz: the shift left in the
//     AUDIO after APPLY is at most 1 sample, the polarity is right, the mono sum is louder than before;
//   * measuring changes no parameter, no state and not a sample of the output;
//   * noise: nothing is changed, and the reason is reported;
//   * UNDO puts back the exact floats and the exact saved state; gestures are complete and overlap;
//   * a suggestion ends with another IR, side, project or program, UNDO also with any later change of the four parameters
//     (since 11-mir-align6 a turned DELAY or PHASE ends the suggestion too, by the order of the owner's task);
//   * an IR that arrives while measuring never leads to a suggestion for the old one;
//   * APPLY and UNDO on a held note: largest step <= 1.25 x the larger steady one; no operator new in processBlock.
// 11-mir-align6, fixed before its first run:
//   * 2..6 slots with known shifts and polarities, 44.1 / 48 / 96 kHz: after APPLY every slot is within 1 sample of the
//     reference in the AUDIO, polarity right; equal tone knobs: the worst dip of the mono sum against the in-phase sum of the
//     slots, 80..8000 Hz, is <= -12 dB before (six slots) and >= -2 dB after;
//   * empty, switched off, muted and un-soloed slots are neither compared nor changed;
//   * a slot that needs more than its DELAY (A, B 20 ms, C..F 10 ms) or is unlike the reference keeps its exact values, says why,
//     and the others are aligned;
//   * every slot can be the reference; one that does not play is refused;
//   * APPLY and UNDO: one group of gestures over all slots, UNDO gives back the exact state.
// Exit code 0 = all PASS.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <CoreFoundation/CoreFoundation.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/CabLoudness.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <thread>
#include <vector>

using buzzrig::BuzzRigProcessor;
using Align = BuzzRigProcessor::CabAlign;
using S = Align::State;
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
bool sameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }
constexpr std::array<const char*, 4> kFour{P::kCabADelay, P::kCabBDelay, P::kCabAPhase, P::kCabBPhase};
std::array<float, 4> four(BuzzRigProcessor& p) {
    std::array<float, 4> v{};
    for (size_t i = 0; i < 4; ++i) v[i] = get(p, kFour[i]);
    return v;
}
bool sameBits(const std::array<float, 4>& a, const std::array<float, 4>& b) { return std::memcmp(a.data(), b.data(), sizeof a) == 0; }

using Vec = std::vector<float>;
// A cabinet-like IR from a formula, starting `at` samples into the file. The tick in front keeps JUCE from trimming the start.
Vec makeIr(double sr, double at, double gain = 1.0, bool other = false) {
    static constexpr double kA[5][4] = {{105.0, 9.0, 0.35, 0.3}, {420.0, 3.0, 0.4, 1.1}, {1300.0, 1.2, 0.8, 0.2}, {2600.0, 0.6, 1.5, 0.0}, {4300.0, 0.3, 1.2, 0.4}};
    static constexpr double kB[5][4] = {{90.0, 11.0, 0.3, 0.9}, {510.0, 2.4, 0.5, 0.4}, {1050.0, 1.0, 0.7, 0.6}, {2900.0, 0.5, 1.6, 0.2}, {3900.0, 0.35, 1.0, 0.1}};
    Vec out(static_cast<size_t>(sr * 0.06), 0.0f);
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = (static_cast<double>(i) - at) / sr;
        if (t < 0.0) continue;
        double y = 0.0;
        for (const auto& m : other ? kB : kA) y += m[2] * std::exp(-t * 1000.0 / m[1]) * std::sin(2.0 * juce::MathConstants<double>::pi * m[0] * t + m[3]);
        out[i] = static_cast<float>(gain * 0.3 * (1.0 - std::exp(-t * 20000.0)) * y);
    }
    out[0] = 0.001f;
    return out;
}
Vec noiseIr(double sr, int seed) {
    juce::Random r(seed);
    Vec v(static_cast<size_t>(sr * 0.06));
    for (auto& x : v) x = 0.2f * (r.nextFloat() * 2.0f - 1.0f);
    return v;
}
juce::File g_dir;
juce::File write(const juce::String& name, const Vec& ir, double sr) {
    const auto file = g_dir.getChildFile(name + ".wav");
    file.deleteFile();
    juce::AudioBuffer<float> buffer(1, static_cast<int>(ir.size()));
    buffer.copyFrom(0, 0, ir.data(), buffer.getNumSamples());
    juce::WavAudioFormat wav;
    auto os = std::make_unique<juce::FileOutputStream>(file);
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, 1, 32, {}, 0));
    if (w == nullptr) return {};
    os.release();
    w->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
    return file;
}

struct Rig {
    double sr;
    BuzzRigProcessor p;
    // sameTone: Position, Distance, HPF, LPF, Level and Pan of B as in A. Their filters turn the phase, ALIGN looks at the IRs only.
    explicit Rig(double rate = 48000.0, bool sameTone = true) : sr(rate) {
        for (auto* id : {P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kDoublerOn}) set(p, id, 0.0f);
        set(p, P::kCabSecOn, 1.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        if (sameTone)
            for (const auto& [from, to] : {std::pair{P::kCabAMicPos, P::kCabBMicPos}, std::pair{P::kCabAMicDist, P::kCabBMicDist}, std::pair{P::kCabAHpf, P::kCabBHpf},
                                           std::pair{P::kCabALpf, P::kCabBLpf}, std::pair{P::kCabALevel, P::kCabBLevel}, std::pair{P::kCabAPan, P::kCabBPan}})
                set(p, to, get(p, from));
        p.setRateAndBufferSizeDetails(sr, 512);
        p.prepareToPlay(sr, 512);
        p.performHousekeeping();
    }
    void load(int cab, const juce::File& f, bool wait = true) {
        p.loadCabIrFileAsync(cab, f, f.getFileNameWithoutExtension());
        if (wait) settle();
    }
    void settle() { // files in, published to the parameters
        for (int i = 0; i < 400; ++i) {
            juce::Thread::sleep(5);
            p.performHousekeeping();
            bool pending = false;
            for (int k = 0; k < 6; ++k) pending = pending || p.isCabIrLoadPending(k);
            if (!pending && i > 3) break;
        }
        for (int i = 0; i < 4; ++i) {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, false);
            p.performHousekeeping();
        }
    }
    Vec render(int samples, const std::function<float(int)>& in, const std::function<void(int)>& at = {}, int channel = -1) {
        Vec out;
        juce::MidiBuffer midi;
        for (int pos = 0; pos < samples; pos += 512) {
            if (at) at(pos);
            juce::AudioBuffer<float> b(2, 512);
            for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) b.setSample(c, i, in(pos + i));
            g_armed = true;
            p.processBlock(b, midi);
            g_armed = false;
            for (int i = 0; i < 512; ++i) out.push_back(channel >= 0 ? b.getSample(channel, i) : 0.5f * (b.getSample(0, i) + b.getSample(1, i)));
        }
        return out;
    }
    void quiet() { render(static_cast<int>(sr * 0.4), [](int) { return 0.0f; }); } // fades and smoothers at rest
    double sumDb() {
        juce::Random r(11);
        quiet();
        const auto out = render(static_cast<int>(sr * 0.5), [&r](int) { return 0.05f * (r.nextFloat() * 2.0f - 1.0f); });
        double e = 0.0;
        for (float v : out) e += static_cast<double>(v) * v;
        return 10.0 * std::log10(e + 1.0e-30);
    }
    // The response of one cab alone, with the delay and phase it has now.
    Vec impulse(const char* on, const char* off) {
        set(p, off, 0.0f);
        set(p, on, 1.0f);
        quiet();
        auto out = render(static_cast<int>(sr * 0.15), [](int i) { return i == 0 ? 0.5f : 0.0f; });
        set(p, off, 1.0f);
        quiet();
        return out;
    }
};

// How much later b arrives than a, in samples (parabola through the peak), and the sign.
std::pair<double, bool> lagOf(const Vec& a, const Vec& b, int range) {
    std::vector<double> c(static_cast<size_t>(2 * range + 1));
    for (int k = -range; k <= range; ++k) {
        double s = 0.0;
        for (int i = std::max(0, -k); i < static_cast<int>(a.size()) && i + k < static_cast<int>(b.size()); ++i) s += static_cast<double>(a[static_cast<size_t>(i)]) * b[static_cast<size_t>(i + k)];
        c[static_cast<size_t>(k + range)] = s;
    }
    size_t best = 1;
    for (size_t i = 1; i + 1 < c.size(); ++i) if (std::abs(c[i]) > std::abs(c[best])) best = i;
    const double l = std::abs(c[best - 1]), m = std::abs(c[best]), r = std::abs(c[best + 1]);
    return {static_cast<double>(best) - range + 0.5 * (l - r) / (l - 2.0 * m + r), c[best] < 0.0};
}

struct Host : juce::AudioProcessorListener {
    std::vector<int> events; // +n begin, -n end, 1000 + n value (n = index + 1)
    void audioProcessorParameterChanged(juce::AudioProcessor*, int i, float) override { events.push_back(1001 + i); }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int i) override { events.push_back(i + 1); }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int i) override { events.push_back(-i - 1); }
};
// The pair A + B as the first ALIGN showed it: the texts can be compared with those of the build before 11-mir-align6.
bool flipped(const Align& a) { return a.slots[0].fits() && a.slots[1].fits() && a.slots[0].inverted != a.slots[1].inverted; }
float delayOf(const Align& a, size_t i) { return a.slots[i].fits() ? a.slots[i].delayMs : 0.0f; }
float matchOf(const Align& a) { return a.slots[1].fits() ? a.slots[1].match : 0.0f; }
juce::String text(const Align& a) {
    return "state " + juce::String(static_cast<int>(a.state)) + " A " + juce::String(delayOf(a, 0), 2) + " B " + juce::String(delayOf(a, 1), 2) + (flipped(a) ? " flipped" : "")
         + " match " + juce::String(matchOf(a), 2) + (a.canUndo ? " undo" : "");
}

void delayGrid() {
    BuzzRigProcessor p;
    const juce::NormalisableRange<float> old(0.0f, 20.0f, 0.05f);
    int same = 0, fine = 0, texts = 0;
    float worst = 0.0f;
    for (const char* id : {P::kCabADelay, P::kCabBDelay}) {
        auto* prm = p.getAPVTS().getParameter(id);
        for (int k = 0; k <= 400; ++k) {
            const float was = old.snapToLegalValue(static_cast<float>(k) * 0.05f);
            prm->setValueNotifyingHost(old.convertTo0to1(was));
            const float now = get(p, id);
            // what the old build made of it, and once more from its own normalised value
            same += sameBits(now, old.snapToLegalValue(old.convertFrom0to1(old.convertTo0to1(was)))) && sameBits(prm->getValue(), old.convertTo0to1(was)) ? 1 : 0;
        }
        for (int k = 0; k <= 2000; ++k) {
            set(p, id, static_cast<float>(k) * 0.01f);
            fine += std::abs(get(p, id) - static_cast<float>(k) * 0.01f) < 1.0e-4f ? 1 : 0;
            texts += std::abs(prm->getCurrentValueAsText().getFloatValue() - static_cast<float>(k) * 0.01f) < 1.0e-4f ? 1 : 0;
        }
        for (int k = 0; k <= 40000; ++k) {
            const float n = static_cast<float>(k) / 40000.0f;
            worst = std::max(worst, std::abs(prm->convertFrom0to1(n) - old.snapToLegalValue(old.convertFrom0to1(n))));
        }
    }
    check(same == 802, "R23 the 401 old values of both cabs are the very same floats", juce::String(same));
    check(fine == 4002 && texts == 4002, "R23 every 0.01 ms can be set and is shown", juce::String(fine) + " / " + juce::String(texts));
    check(worst <= 0.0251f, "R23 old automation between the old steps moves by at most 0.025 ms", juce::String(worst, 4));
    BuzzRigProcessor fresh;
    check(sameBits(get(fresh, P::kCabADelay), 0.0f) && sameBits(get(fresh, P::kCabBDelay), 0.35f), "R23 defaults");
}

void knownShifts(double rate) {
    const juce::String at = " @" + juce::String(static_cast<int>(rate));
    Rig rig(rate);
    juce::StringArray bad;
    double worst = 0.0, leastGain = 1.0e9;
    for (int shift : {0, 1, 37, 400})
        for (bool late : {true, false})
            for (double polarity : {1.0, -1.0})
                for (bool phaseA : {false, true}) {
                    if (shift == 0 && !late) continue;
                    if (phaseA && shift != 37) continue;
                    const auto name = juce::String(late ? "B +" : "A +") + juce::String(shift) + (polarity < 0 ? " inverted" : "") + (phaseA ? ", A flipped" : "");
                    rig.load(0, write("a", makeIr(rate, 20.0 + (late ? 0 : shift)), rate));
                    rig.load(1, write("b", makeIr(rate, 20.0 + (late ? shift : 0), 0.8 * polarity), rate));
                    set(rig.p, P::kCabAPhase, phaseA ? 1.0f : 0.0f);
                    set(rig.p, P::kCabBPhase, phaseA ? 1.0f : 0.0f); // the pair as it is in the files
                    set(rig.p, P::kCabADelay, 0.0f);
                    set(rig.p, P::kCabBDelay, 0.0f);
                    const double before = rig.sumDb();
                    rig.p.measureCabAlignment();
                    const auto a = rig.p.getCabAlignment();
                    if (a.state != S::Suggested) { bad.add(name + ": " + text(a)); continue; }
                    rig.p.applyCabAlignment();
                    const double after = rig.sumDb();
                    const auto [lag, inverted] = lagOf(rig.impulse(P::kCabAOn, P::kCabBOn), rig.impulse(P::kCabBOn, P::kCabAOn), static_cast<int>(rate * 0.012));
                    worst = std::max(worst, std::abs(lag));
                    const bool changed = shift != 0 || polarity < 0;
                    if (changed) leastGain = std::min(leastGain, after - before);
                    if (std::abs(lag) > 1.0 || inverted || flipped(a) != (polarity < 0) || (changed ? after <= before : std::abs(after - before) > 0.05)
                        || (get(rig.p, P::kCabAPhase) >= 0.5f) != phaseA || std::min(delayOf(a, 0), delayOf(a, 1)) != 0.0f)
                        bad.add(name + ": " + text(a) + ", left " + juce::String(lag, 2) + (inverted ? " flipped" : "") + ", " + juce::String(after - before, 2) + " dB");
                }
    check(bad.isEmpty(), "known shifts: at most 1 sample left in the audio, right polarity, louder mono sum" + at,
          "worst " + juce::String(worst, 3) + " samples, least gain " + juce::String(leastGain, 2) + " dB; " + bad.joinIntoString("; "));
}

// What the different default tone knobs of the two cabs leave behind: not part of the alignment, for the report.
void defaultTone(double rate) {
    Rig rig(rate, false);
    rig.load(0, write("a", makeIr(rate, 20.0), rate));
    rig.load(1, write("b", makeIr(rate, 20.0), rate));
    set(rig.p, P::kCabBDelay, 0.0f);
    const auto lag = lagOf(rig.impulse(P::kCabAOn, P::kCabBOn), rig.impulse(P::kCabBOn, P::kCabAOn), static_cast<int>(rate * 0.012)).first;
    std::cout << "NOTE  equal IRs, default tone knobs @" << rate << ": B later by " << lag << " samples = " << 1000.0 * lag / rate << " ms\n";
}

void unlike(double rate) {
    Rig rig(rate);
    rig.load(0, write("a", makeIr(rate, 20.0), rate));
    rig.load(1, write("b", makeIr(rate, 57.0, -0.7, true), rate));
    set(rig.p, P::kCabBDelay, 0.0f);
    const double before = rig.sumDb();
    rig.p.measureCabAlignment();
    const auto a = rig.p.getCabAlignment();
    rig.p.applyCabAlignment();
    const double after = rig.sumDb();
    check(a.state == S::Suggested && after > before, "two different cabinets: the mono sum is louder @" + juce::String(static_cast<int>(rate)),
          text(a) + ", " + juce::String(before, 2) + " -> " + juce::String(after, 2) + " dB");
}

void silentMeasure() {
    auto play = [](bool measure) {
        Rig rig;
        rig.load(0, write("a", makeIr(48000, 20.0), 48000));
        rig.load(1, write("b", makeIr(48000, 57.0, -1.0), 48000));
        rig.quiet();
        juce::Random r(5);
        const auto state = stateOf(rig.p);
        const auto out = rig.render(48000, [&r](int) { return 0.1f * (r.nextFloat() - 0.5f); },
                                    [&](int pos) { if (measure && pos % 8192 == 0) rig.p.measureCabAlignment(); });
        return std::tuple{out, state == stateOf(rig.p), rig.p.getCabAlignment().state};
    };
    const auto [a, keptA, idle] = play(false);
    const auto [b, keptB, suggested] = play(true);
    check(a == b && keptB && idle == S::Idle && suggested == S::Suggested, "measuring while audio runs: the output, the parameters and the state stay as they are");
}

void unsureAndUndo() {
    Rig rig;
    Host host;
    const auto a = write("a", makeIr(48000, 20.0), 48000), b = write("b", makeIr(48000, 57.0, -1.0), 48000);
    // the old value of a project, one of the new grid, and the untouched default
    for (float oldB : {0.35f, 7.15f, 0.37f, -1.0f}) {
        Rig r;
        r.load(0, a);
        r.load(1, b);
        if (oldB >= 0.0f) set(r.p, P::kCabBDelay, oldB);
        set(r.p, P::kCabADelay, oldB > 1.0f ? 0.15f : 0.0f);
        const auto was = four(r.p);
        const auto saved = stateOf(r.p);
        r.p.addListener(&host);
        host.events.clear();
        r.p.measureCabAlignment();
        const bool still = sameBits(four(r.p), was) && host.events.empty();
        r.p.applyCabAlignment();
        const auto applied = r.p.getCabAlignment();
        const auto events = host.events;
        const auto set1 = four(r.p);
        r.p.undoCabAlignment();
        const auto undone = r.p.getCabAlignment();
        r.p.removeListener(&host);
        // begin, begin, ..., value, value, ..., end, end, ...
        int phase = 0, open = 0, begun = 0;
        bool order = true;
        for (int e : events) {
            const int kind = e > 1000 ? 1 : e > 0 ? 0 : 2;
            order = order && kind >= phase;
            phase = kind;
            open += kind == 0 ? 1 : kind == 2 ? -1 : 0;
            begun += kind == 0 ? 1 : 0;
        }
        check(still && applied.state == S::Applied && applied.canUndo && !sameBits(set1, was) && sameBits(four(r.p), was) && stateOf(r.p) == saved
                  && undone.state == S::Undone && !undone.canUndo && order && open == 0 && begun >= 2,
              "UNDO: the exact values and the exact saved state, one group of gestures, B was " + juce::String(oldB, 2), text(applied) + ", " + juce::String(begun) + " parameters");
    }

    rig.load(0, a);
    rig.load(1, b);
    rig.p.measureCabAlignment();
    rig.p.applyCabAlignment();
    const auto good = four(rig.p);
    rig.p.measureCabAlignment();
    const auto again = rig.p.getCabAlignment();
    check(again.state == S::Suggested && again.canUndo && again.alreadySet && sameBits(delayOf(again, 0), good[0]) && sameBits(delayOf(again, 1), good[1]),
          "measured again: the same answer, UNDO still possible", text(again));
    for (int seed : {1, 2, 3}) {
        rig.load(0, write("n" + juce::String(seed), noiseIr(48000, seed), 48000));
        rig.load(1, write("m" + juce::String(seed), noiseIr(48000, seed + 50), 48000));
        const auto was = four(rig.p);
        const auto saved = stateOf(rig.p);
        rig.p.measureCabAlignment();
        const auto unsure = rig.p.getCabAlignment();
        rig.p.applyCabAlignment(); // nothing to apply
        check(unsure.state == S::Unsure && !unsure.canUndo && sameBits(four(rig.p), was) && stateOf(rig.p) == saved && rig.p.getCabAlignment().state == S::Unsure,
              "noise " + juce::String(seed) + ": not sure, nothing changed", text(unsure));
    }
}

void endings() {
    const auto a = write("a", makeIr(48000, 20.0), 48000), b = write("b", makeIr(48000, 57.0, -1.0), 48000), c = write("c", makeIr(48000, 420.0), 48000);
    struct Case { const char* name; std::function<void(Rig&)> act; bool endsSuggestion, endsUndo; };
    juce::MemoryBlock project;
    { Rig r; r.load(0, a); r.load(1, b); project = stateOf(r.p); }
    const Case cases[] = {
        {"another IR in A", [&](Rig& r) { r.load(0, c); }, true, true},
        {"another IR in B", [&](Rig& r) { r.load(1, c); }, true, true},
        {"a built-in cabinet", [&](Rig& r) { r.p.selectCabPreset(1, 0); }, true, true},
        {"the IR removed", [&](Rig& r) { r.p.clearCustomCabIr(1); }, true, true},
        {"undo of the host (a whole state)", [&](Rig& r) { r.p.setStateInformation(project.getData(), static_cast<int>(project.getSize())); r.settle(); }, true, true},
        {"a factory program", [&](Rig& r) { r.p.setCurrentProgram(3); }, true, true},
        {"a turned DELAY", [&](Rig& r) { set(r.p, P::kCabBDelay, 3.0f); }, true, true},
        {"a switched PHASE of A", [&](Rig& r) { set(r.p, P::kCabAPhase, 1.0f - get(r.p, P::kCabAPhase)); }, true, true},
        {"a muted B", [&](Rig& r) { set(r.p, P::kCabSlots[1].mute, 1.0f); }, true, false},
        {"a Solo on A", [&](Rig& r) { set(r.p, P::kCabSlots[0].solo, 1.0f); }, true, false},
        {"an IR in C", [&](Rig& r) { r.load(2, c); }, true, false},
        {"another reference", [&](Rig& r) { r.p.setCabAlignReference(1); }, true, false},
        {"MIC LEVEL", [&](Rig& r) { set(r.p, P::kCabBLevel, -3.0f); }, false, false},
        {"prepareToPlay at the same rate", [&](Rig& r) { r.p.prepareToPlay(48000.0, 512); }, false, false},
        {"rig B, an equal copy", [&](Rig& r) { r.p.selectAbSide(1); }, true, true},
        {"A copied to B, A plays on", [&](Rig& r) { r.p.copyAbSide(0); }, false, false},
    };
    for (const auto& k : cases) {
        juce::String seen;
        bool ok = true;
        for (bool applied : {false, true}) {
            Rig r;
            r.load(0, a);
            r.load(1, b);
            r.p.measureCabAlignment();
            if (applied) r.p.applyCabAlignment();
            const auto start = r.p.getCabAlignment();
            k.act(r);
            r.p.performHousekeeping();
            const auto now = r.p.getCabAlignment();
            const auto was = four(r.p);
            if (applied) {
                ok = ok && start.canUndo && now.canUndo == !k.endsUndo;
                r.p.undoCabAlignment();
                ok = ok && sameBits(four(r.p), was) == k.endsUndo;
            } else {
                ok = ok && start.state == S::Suggested && now.state == (k.endsSuggestion ? S::Outdated : S::Suggested);
                r.p.applyCabAlignment();
                ok = ok && (!k.endsSuggestion || sameBits(four(r.p), was));
            }
            seen << text(now) << "; ";
        }
        check(ok, juce::String("after ") + k.name + ": suggestion " + (k.endsSuggestion ? "ends" : "stays") + ", undo " + (k.endsUndo ? "ends" : "stays"), seen);
    }

    // Two different sides: each keeps its own values
    Rig r;
    r.load(0, a);
    r.load(1, b);
    r.p.selectAbSide(1); // a copy of A
    r.p.performHousekeeping();
    const auto sideA = four(r.p);
    r.p.measureCabAlignment();
    r.p.applyCabAlignment();
    const auto sideB = four(r.p);
    auto go = [&](int side) {
        juce::Thread::sleep(260); // no audio for a while: exchanged without a fade
        r.p.selectAbSide(side);
        r.settle();
    };
    go(0);
    r.p.undoCabAlignment();
    const bool keptA = sameBits(four(r.p), sideA) && !r.p.getCabAlignment().canUndo;
    go(1);
    check(keptA && !sameBits(sideA, sideB) && sameBits(four(r.p), sideB) && !r.p.getCabAlignment().canUndo, "rig A keeps its own values, UNDO does not reach the other side");
}

void loading() {
    const auto a = write("a", makeIr(48000, 20.0), 48000), b = write("b", makeIr(48000, 57.0, -1.0), 48000);
    {
        Rig r;
        r.load(0, a);
        const auto was = four(r.p);
        r.load(1, b, false);
        int busy = 0, other = 0;
        for (int i = 0; i < 1000 && r.p.isCabIrLoadPending(1); ++i) {
            r.p.measureCabAlignment();
            const auto s = r.p.getCabAlignment().state;
            if (s == S::Busy) ++busy;
            else if (r.p.isCabIrLoadPending(1)) ++other;
        }
        check(other == 0 && sameBits(four(r.p), was), "while a file is being read: no suggestion", juce::String(busy) + " times busy");
        r.settle();
        r.p.measureCabAlignment();
        check(r.p.getCabAlignment().state == S::Suggested, "and one as soon as it is in", text(r.p.getCabAlignment()));
        set(r.p, P::kCabBOn, 0.0f);
        r.p.measureCabAlignment();
        const auto off = r.p.getCabAlignment();
        r.p.applyCabAlignment();
        check(off.state == S::TooFew && sameBits(four(r.p), was), "a cab that is off: says so, changes nothing");
    }
    {
        BuzzRigProcessor cold; // no prepareToPlay yet
        cold.measureCabAlignment();
        const auto s = cold.getCabAlignment().state;
        check(s == S::Busy, "before the host starts: nothing", juce::String(static_cast<int>(s)));
    }
    // Another thread exchanges the IR of B all the time: files of +37 and +400 samples.
    Rig r;
    r.load(0, a);
    const auto b1 = write("b1", makeIr(48000, 57.0), 48000), b2 = write("b2", makeIr(48000, 420.0), 48000);
    int suggested = 0, stale = 0, wrong = 0;
    for (int round = 0; round < 40; ++round) {
        r.p.loadCabIrFileAsync(1, round % 2 ? b1 : b2, "x");
        juce::Thread::sleep(round % 7);
        r.p.measureCabAlignment();
        const auto now = r.p.getCabAlignment();
        const bool pending = r.p.isCabIrLoadPending(1);
        if (now.state == S::Suggested && !pending) {
            ++suggested;
            const float want = (round % 2 ? 37.0f : 400.0f) / 48.0f;
            if (std::abs(delayOf(now, 0) - want) > 0.03f && r.p.getCabAlignment().state == S::Suggested) ++wrong;
        } else
            ++stale;
        r.settle();
    }
    check(wrong == 0, "an IR that arrives while measuring: never a suggestion for the old one", juce::String(suggested) + " suggested, " + juce::String(stale) + " refused, " + juce::String(wrong) + " wrong");

    // A host thread puts another built-in cabinet into A in the middle of a measurement.
    suggested = stale = wrong = 0;
    r.p.loadBuiltinCab(1, 1);
    for (int round = 0; round < 300; ++round) {
        std::thread other([&r, round] {
            juce::Thread::sleep(0);
            const double until = juce::Time::getMillisecondCounterHiRes() + 0.02 * (round % 150);
            while (juce::Time::getMillisecondCounterHiRes() < until) {}
            r.p.loadBuiltinCab(0, round % 2 ? 0 : 2);
        });
        r.p.measureCabAlignment();
        other.join();
        const auto now = r.p.getCabAlignment();
        if (now.state != S::Suggested) { ++stale; continue; }
        ++suggested;
        r.p.measureCabAlignment();
        if (!sameBits(matchOf(r.p.getCabAlignment()), matchOf(now))) ++wrong; // it was one for the IR that is gone
    }
    r.p.measureCabAlignment();
    check(wrong == 0 && stale > 0 && r.p.getCabAlignment().state == S::Suggested, "an exchange from another thread at any moment: the same", juce::String(suggested) + " suggested, " + juce::String(stale) + " refused, " + juce::String(wrong) + " wrong");
}

void clicks() {
    juce::StringArray bad;
    double worst = 0.0;
    for (double rate : {44100.0, 48000.0, 96000.0})
        for (int start = 0; start < 6; ++start) {
            Rig rig(rate);
            rig.load(0, write("a", makeIr(rate, 20.0), rate));
            rig.load(1, write("b", makeIr(rate, 57.0, -1.0), rate));
            rig.p.measureCabAlignment();
            const double w = 2.0 * juce::MathConstants<double>::pi * 659.26 / rate, phase = start * 0.5;
            const int on = 512 * static_cast<int>(rate * 0.5 / 512), off = 2 * on;
            const auto out = rig.render(3 * on, [&](int i) { return static_cast<float>(0.2 * std::sin(w * i + phase)); }, [&](int pos) {
                g_armed = false;
                if (pos == on) rig.p.applyCabAlignment();
                if (pos == off) rig.p.undoCabAlignment();
            }, 0);
            auto step = [&](int from, int to) {
                double m = 0.0;
                for (int i = from + 1; i < to; ++i) m = std::max(m, static_cast<double>(std::abs(out[static_cast<size_t>(i)] - out[static_cast<size_t>(i - 1)])));
                return m;
            };
            const int tail = static_cast<int>(rate * 0.2);
            const double steady = std::max({step(on - tail, on), step(off - tail, off), step(3 * on - tail, 3 * on)});
            const double most = std::max(step(on, on + tail), step(off, off + tail)) / steady;
            worst = std::max(worst, most);
            if (!(most <= 1.25) || !(steady > 0.0)) bad.add(juce::String(rate) + " " + juce::String(most, 2));
        }
    check(bad.isEmpty(), "APPLY and UNDO on a held note without a click", "worst " + juce::String(worst, 2) + "; " + bad.joinIntoString("; "));
    check(g_allocs.load() == 0, "no operator new in processBlock", juce::String(g_allocs.load()));
}

// ---- 11-mir-align6 ----
const auto& slot(size_t i) { return P::kCabSlots[i]; }
constexpr size_t kSlots = 6;
using AllValues = std::array<std::array<float, 2>, kSlots>;
AllValues all(BuzzRigProcessor& p) {
    AllValues v{};
    for (size_t i = 0; i < kSlots; ++i) v[i] = {get(p, slot(i).delay), get(p, slot(i).phase)};
    return v;
}
bool sameSlot(const AllValues& a, const AllValues& b, size_t i) { return sameBits(a[i][0], b[i][0]) && sameBits(a[i][1], b[i][1]); }
juce::String list(const Align& a) {
    juce::StringArray out;
    for (size_t i = 0; i < kSlots; ++i)
        if (const auto& s = a.slots[i]; s.compared)
            out.add(juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)) + (s.fits() ? juce::String(s.delayMs, 2) + (s.inverted ? "-" : "+") : "!" + juce::String(static_cast<int>(s.reason))));
    return "state " + juce::String(static_cast<int>(a.state)) + " " + out.joinIntoString(" ");
}
// As little tone as A and B allow: C..F have open filters and no mic knobs.
void openTone(Rig& r) {
    for (auto* id : {P::kCabAHpf, P::kCabBHpf}) set(r.p, id, 20.0f);
    for (auto* id : {P::kCabALpf, P::kCabBLpf}) set(r.p, id, 20000.0f);
    set(r.p, P::kCabBPan, get(r.p, P::kCabAPan));
}
// Response of the chosen slots only, by their Mute.
Vec heard(Rig& r, const std::vector<size_t>& who) {
    std::array<float, kSlots> was{};
    for (size_t i = 0; i < kSlots; ++i) {
        was[i] = get(r.p, slot(i).mute);
        set(r.p, slot(i).mute, std::find(who.begin(), who.end(), i) != who.end() ? was[i] : 1.0f);
    }
    r.quiet();
    r.quiet();
    auto out = r.render(static_cast<int>(r.sr * 0.15), [](int i) { return i == 0 ? 0.5f : 0.0f; });
    for (size_t i = 0; i < kSlots; ++i) set(r.p, slot(i).mute, was[i]);
    return out;
}
// Worst level of the sum against the slots in phase, 80..8000 Hz on 200 steps of equal ratio. Both without the 1/sqrt(N) of the mix.
double worstDip(Rig& r, const std::vector<size_t>& who) {
    std::vector<Vec> parts{heard(r, who)};
    for (size_t i : who) parts.push_back(heard(r, {i}));
    double worst = 0.0;
    for (int k = 0; k <= 200; ++k) {
        const double w = 2.0 * juce::MathConstants<double>::pi * 80.0 * std::pow(100.0, k / 200.0) / r.sr;
        std::vector<double> mag;
        for (const auto& x : parts) {
            double re = 0.0, im = 0.0;
            for (size_t n = 0; n < x.size(); ++n) { re += x[n] * std::cos(w * static_cast<double>(n)); im += x[n] * std::sin(w * static_cast<double>(n)); }
            mag.push_back(std::hypot(re, im));
        }
        double inPhase = 0.0;
        for (size_t i = 1; i < mag.size(); ++i) inPhase += mag[i];
        worst = std::min(worst, 20.0 * std::log10(std::max(1.0e-12, mag[0] * std::sqrt(static_cast<double>(who.size())) / inPhase)));
    }
    return worst;
}
juce::File shifted(double rate, double ms, double gain, const char* tag = "s") {
    return write(juce::String(tag) + juce::String(juce::roundToInt(ms * 1000.0)) + (gain < 0 ? "n" : "p"), makeIr(rate, 20.0 + std::round(ms * 0.001 * rate), gain), rate);
}

void manySlots(double rate) {
    const juce::String at = " @" + juce::String(static_cast<int>(rate));
    const std::array<double, kSlots> late{0.0, 0.5, 1.0, 9.0, 0.25, 3.0}, gain{1.0, -0.8, 0.5, -1.0, 0.7, 0.9};
    juce::StringArray bad, dips;
    double worst = 0.0;
    for (const std::vector<size_t>& who : {std::vector<size_t>{0, 1}, {0, 3}, {2, 4, 5}, {0, 2, 3, 5}, {1, 2, 3, 4, 5}, {0, 1, 2, 3, 4, 5}}) {
        Rig r(rate);
        openTone(r);
        set(r.p, P::kCabBDelay, 0.0f);
        for (size_t i = 0; i < kSlots; ++i) {
            const bool in = std::find(who.begin(), who.end(), i) != who.end();
            if (in) r.load(static_cast<int>(i), shifted(rate, late[i], gain[i]), false);
            else set(r.p, slot(i).on, 0.0f);
        }
        r.settle();
        const double before = worstDip(r, who);
        r.p.measureCabAlignment();
        const auto a = r.p.getCabAlignment();
        r.p.applyCabAlignment();
        const double after = worstDip(r, who);
        juce::String name;
        for (size_t i : who) name += juce::String::charToString(static_cast<juce::juce_wchar>('A' + i));
        dips.add(name + " " + juce::String(before, 1) + " -> " + juce::String(after, 2));
        const auto ref = heard(r, {who[0]});
        for (size_t i : who) {
            const auto [lag, inverted] = lagOf(ref, heard(r, {i}), static_cast<int>(rate * 0.012));
            worst = std::max(worst, std::abs(lag));
            if (std::abs(lag) > 1.0 || inverted) bad.add(name + ": slot " + juce::String(static_cast<int>(i)) + " left " + juce::String(lag, 2) + (inverted ? " inverted" : ""));
        }
        if (a.state != S::Suggested || a.reference != static_cast<int>(who[0]) || after < -2.0 || (who.size() == kSlots && before > -12.0)) bad.add(name + ": " + list(a) + ", " + dips[dips.size() - 1]);
    }
    check(bad.isEmpty(), "2 to 6 slots: within 1 sample in the audio, right polarity, no dip left in the mono sum" + at,
          "worst " + juce::String(worst, 3) + " samples; dips, dB: " + dips.joinIntoString(", ") + "; " + bad.joinIntoString("; "));
}

void whoIsCompared() {
    Rig r;
    for (int i = 0; i < 5; ++i) r.load(i, shifted(48000, 0.5 * i, i % 2 ? -1.0 : 1.0), false); // F stays empty
    r.settle();
    set(r.p, slot(1).on, 0.0f);
    set(r.p, slot(3).mute, 1.0f);
    set(r.p, slot(5).on, 1.0f);
    for (size_t i : {1u, 3u, 5u}) { set(r.p, slot(i).delay, 1.23f); set(r.p, slot(i).phase, 1.0f); }
    const auto was = all(r.p);
    r.p.measureCabAlignment();
    const auto a = r.p.getCabAlignment();
    const bool still = std::memcmp(was.data(), all(r.p).data(), sizeof was) == 0;
    r.p.applyCabAlignment();
    const auto now = all(r.p);
    check(still && a.state == S::Suggested && a.slots[0].fits() && a.slots[2].fits() && a.slots[4].fits() && !a.slots[1].compared && !a.slots[3].compared && !a.slots[5].compared
              && sameSlot(was, now, 1) && sameSlot(was, now, 3) && sameSlot(was, now, 5) && now[0][0] == 2.0f && now[2][0] == 1.0f && now[4][0] == 0.0f,
          "a slot that is off, muted or empty is not compared and not changed", list(a));
    r.p.undoCabAlignment();
    set(r.p, slot(2).solo, 1.0f);
    r.p.measureCabAlignment();
    const auto one = r.p.getCabAlignment();
    set(r.p, slot(4).solo, 1.0f);
    r.p.measureCabAlignment();
    const auto two = r.p.getCabAlignment();
    check(one.state == S::TooFew && two.state == S::Suggested && two.reference == 2 && !two.slots[0].compared && two.slots[2].fits() && two.slots[4].fits(), "Solo: only such slots", list(one) + "; " + list(two));
    set(r.p, slot(2).solo, 0.0f);
    set(r.p, slot(4).solo, 0.0f);
    set(r.p, P::kCabSecOn, 0.0f);
    r.p.measureCabAlignment();
    check(r.p.getCabAlignment().state == S::Suggested, "the CAB section switched off does not matter", list(r.p.getCabAlignment()));
}

void references() {
    Rig r;
    const std::array<double, kSlots> late{2.0, 0.0, 1.0, 4.0, 0.5, 3.0};
    for (size_t i = 0; i < kSlots; ++i) r.load(static_cast<int>(i), shifted(48000, late[i], i % 2 ? -1.0 : 1.0), false);
    r.settle();
    juce::StringArray bad;
    for (int ref = -1; ref < 6; ++ref)
        for (float refPhase : {0.0f, 1.0f}) {
            const auto k = static_cast<size_t>(std::max(0, ref));
            for (size_t i = 0; i < kSlots; ++i) set(r.p, slot(i).phase, i == k ? refPhase : 0.0f);
            r.p.setCabAlignReference(ref);
            r.p.measureCabAlignment();
            const auto a = r.p.getCabAlignment();
            r.p.applyCabAlignment();
            const auto now = all(r.p);
            bool ok = a.state == S::Suggested && a.reference == std::max(0, ref) && now[k][1] == refPhase;
            for (size_t i = 0; i < kSlots; ++i) ok = ok && std::abs(now[i][0] - (4.0 - late[i])) < 0.011 && (now[i][1] >= 0.5f) == ((i % 2 != k % 2) != (refPhase >= 0.5f));
            if (!ok) bad.add(juce::String(ref) + ": " + list(a));
        }
    check(bad.isEmpty(), "every slot as the reference: the same delays, its PHASE stays, the others follow it", bad.joinIntoString("; "));
    set(r.p, slot(3).mute, 1.0f);
    r.p.setCabAlignReference(3);
    const auto was = all(r.p);
    r.p.measureCabAlignment();
    const auto off = r.p.getCabAlignment();
    r.p.applyCabAlignment();
    check(off.state == S::ReferenceOff && std::memcmp(was.data(), all(r.p).data(), sizeof was) == 0, "a reference that does not play: says so, changes nothing", list(off));
}

void tooLong() {
    using R = buzzrig::IrMulti::Reason;
    { // B the latest, D 4, A 8 and C 16 ms before it: compared with A all are in reach, but C has only 10 ms
        for (const bool longSlot : {false, true}) {
            Rig r;
            const double c = longSlot ? 8.0 : 0.0, a = longSlot ? 0.0 : 8.0; // the earliest is C, or A with 20 ms
            r.load(0, shifted(48000, a, 1.0), false);
            r.load(1, shifted(48000, 16.0, 1.0), false);
            r.load(2, shifted(48000, c, 1.0), false);
            if (!longSlot) r.load(3, shifted(48000, 12.0, 1.0), false); // without it A + C would be as many as A + B
            r.settle();
            set(r.p, slot(2).delay, 1.23f);
            r.p.setCabAlignReference(longSlot ? 2 : 0); // the one in the middle reaches both
            const auto was = all(r.p);
            r.p.measureCabAlignment();
            const auto s = r.p.getCabAlignment();
            r.p.applyCabAlignment();
            const auto now = all(r.p);
            if (longSlot) check(s.slots[0].fits() && s.slots[1].fits() && s.slots[2].fits() && now[0][0] == 16.0f && now[1][0] == 0.0f && now[2][0] == 8.0f, "A gets 16 ms: its DELAY goes to 20", list(s));
            else check(s.state == S::Suggested && s.slots[2].reason == R::exceedsSpan && sameSlot(was, now, 2) && s.slots[0].fits() && s.slots[1].fits() && now[0][0] == 8.0f && now[1][0] == 0.0f && now[3][0] == 4.0f,
                       "C would need 16 ms and has 10: kept as it is and told, A, B and D are aligned", list(s));
        }
    }
    Rig r;
    r.load(0, shifted(48000, 1.0, 1.0), false);
    r.load(1, shifted(48000, 0.0, -1.0), false);
    r.load(2, write("hiss", noiseIr(48000, 9), 48000), false);
    r.load(3, shifted(48000, 15.0, 1.0), false);
    r.load(4, shifted(48000, 2.0, 0.5), false);
    r.settle();
    set(r.p, slot(2).delay, 3.21f);
    set(r.p, slot(3).phase, 1.0f);
    const auto was = all(r.p);
    r.p.measureCabAlignment();
    const auto a = r.p.getCabAlignment();
    r.p.applyCabAlignment();
    const auto now = all(r.p);
    check(a.state == S::Suggested && !a.slots[2].fits() && !a.slots[3].fits() && sameSlot(was, now, 2) && sameSlot(was, now, 3) && now[0][0] == 1.0f && now[1][0] == 2.0f && now[1][1] == 1.0f && now[4][0] == 0.0f,
          "noise in C and a file 14 ms away in D: both keep their exact values, the others are aligned", list(a));
}

void allSlotsUndo() {
    Rig r;
    Host host;
    for (size_t i = 0; i < kSlots; ++i) r.load(static_cast<int>(i), shifted(48000, 0.5 + 0.7 * static_cast<double>(i % 5), i % 2 ? -1.0 : 1.0), false);
    r.settle();
    for (size_t i = 0; i < kSlots; ++i) set(r.p, slot(i).delay, 0.37f + 0.9f * static_cast<float>(i));
    const auto was = all(r.p);
    const auto saved = stateOf(r.p);
    r.p.addListener(&host);
    r.p.measureCabAlignment();
    const bool quiet = host.events.empty() && stateOf(r.p) == saved;
    r.p.applyCabAlignment();
    const auto applied = host.events;
    host.events.clear();
    r.p.undoCabAlignment();
    const auto undone = host.events;
    r.p.removeListener(&host);
    const auto oneStep = [](const std::vector<int>& events) { // begins, values, ends
        int phase = 0, open = 0, begun = 0;
        bool order = true;
        for (int e : events) {
            const int kind = e > 1000 ? 1 : e > 0 ? 0 : 2;
            order = order && kind >= phase;
            phase = kind;
            open += kind == 0 ? 1 : kind == 2 ? -1 : 0;
            begun += kind == 0 ? 1 : 0;
        }
        return order && open == 0 ? begun : -1;
    };
    check(quiet && oneStep(applied) >= 9 && oneStep(undone) == oneStep(applied) && std::memcmp(was.data(), all(r.p).data(), sizeof was) == 0 && stateOf(r.p) == saved,
          "six slots: ALIGN writes nothing, APPLY and UNDO are one group of gestures, the exact state is back", juce::String(oneStep(applied)) + " parameters");

    // what ends it when it belongs to C..F
    juce::StringArray bad;
    const auto other = shifted(48000, 6.0, 1.0, "o");
    struct Case { const char* name; std::function<void()> act; bool endsSuggestion, endsUndo; };
    for (const auto& k : {Case{"IR of E", [&] { r.load(4, other); }, true, true}, Case{"DELAY of F", [&] { set(r.p, slot(5).delay, 5.55f); }, true, true},
                          Case{"PHASE of D", [&] { set(r.p, slot(3).phase, 1.0f - get(r.p, slot(3).phase)); }, true, true}, Case{"C off", [&] { set(r.p, slot(2).on, 0.0f); }, true, false},
                          Case{"C on", [&] { set(r.p, slot(2).on, 1.0f); }, true, false}, Case{"LPF of D", [&] { set(r.p, slot(3).lpf, 5000.0f); }, false, false},
                          Case{"side B", [&] { juce::Thread::sleep(260); r.p.selectAbSide(1); r.settle(); }, true, true}})
        for (bool apply : {false, true}) {
            for (size_t i = 0; i < kSlots; ++i) set(r.p, slot(i).delay, 0.11f);
            r.p.measureCabAlignment();
            const auto start = r.p.getCabAlignment();
            if (apply) r.p.applyCabAlignment();
            k.act();
            r.p.performHousekeeping();
            const auto now = r.p.getCabAlignment();
            const auto kept = all(r.p);
            if (!apply) r.p.applyCabAlignment(); // an outdated suggestion writes nothing
            if (start.state != S::Suggested || (apply ? now.canUndo == k.endsUndo : (now.state == S::Outdated) != k.endsSuggestion)
                || (!apply && k.endsSuggestion && std::memcmp(kept.data(), all(r.p).data(), sizeof kept) != 0))
                bad.add(juce::String(k.name) + (apply ? " undo " : " ") + list(now));
            if (!apply && (juce::String(k.name) == "C off" || juce::String(k.name) == "C on")) set(r.p, slot(2).on, juce::String(k.name) == "C off" ? 1.0f : 0.0f);
            if (juce::String(k.name) == "side B") { juce::Thread::sleep(260); r.p.selectAbSide(0); r.settle(); }
        }
    check(bad.isEmpty(), "another IR, DELAY or PHASE of C to F, a slot that joins or leaves, the other side: the old suggestion is gone", bad.joinIntoString("; "));
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    r.p.measureCabAlignment();
    std::cout << "NOTE  ALIGN of the slots that play took " << juce::Time::getMillisecondCounterHiRes() - t0 << " ms, " << list(r.p.getCabAlignment()) << "\n";
}

// ---- 11-mir-level ----
// Bounds, fixed before the first run:
//   * six unlike slots, each with its own HPF, LPF, Position and Distance, 44.1 / 48 / 96 kHz, both references: after MATCH LEVELS
//     every slot, heard alone through the plug-in, is within 0.2 dB of the reference (LEVEL has steps of 0.1 dB), K-weighted: on the
//     noise that was played before, and on the mean guitar if nothing was. The noise that was played is its own spectrum, not
//     that of the process which made it: a few seconds of it are up to some 0.35 dB away from that (11-cab-distance);
//   * only LEVEL of playing slots is written, one group of gestures, UNDO restores the state to the byte; pressed again: nothing;
//   * the reference keeps its LEVEL while all fit -24..+6 dB, otherwise all move by the same amount and one stands at the end;
//   * UNDO takes the newer of APPLY and MATCH LEVELS first, then the other, whatever the order;
//   * MATCH LEVELS and UNDO on a held note: largest step <= 1.25 x the larger steady one, no operator new in processBlock.
using Levels = std::array<float, kSlots>;
Levels levelsOf(BuzzRigProcessor& p) { Levels v{}; for (size_t i = 0; i < kSlots; ++i) v[i] = get(p, slot(i).level); return v; }
bool sameLevels(const Levels& a, const Levels& b) { return std::memcmp(a.data(), b.data(), sizeof a) == 0; }
juce::String say(const Levels& v) { juce::StringArray s; for (float x : v) s.add(juce::String(x, 1)); return s.joinIntoString(" "); }

// A noise with a tilt: far from the mean guitar, so an estimate that ignores what was played is wrong here. The same in both channels.
std::function<float(int)> tilted(float dark) {
    return [r = juce::Random(3), y = 0.0f, at = -1, dark](int i) mutable { if (i != at) { at = i; y += dark * (0.5f * (r.nextFloat() - 0.5f) - y); } return 1.2f * y; };
}
// The spectrum of the first `samples` of such a noise behind K: Welch, Hann, half overlap, every sample at the full rate.
// Independent of CabTap, which keeps fewer samples and fewer seconds.
buzzrig::cabloudness::Weight spectrumOf(std::function<float(int)> noise, int samples, double rate) {
    constexpr int kOrder = 14, kSize = 1 << kOrder;
    Vec all(static_cast<size_t>(samples));
    for (int i = 0; i < samples; ++i) all[static_cast<size_t>(i)] = noise(i);
    juce::dsp::FFT fft(kOrder);
    std::vector<double> power(kSize / 2 + 1);
    std::vector<float> work(2 * kSize);
    for (int at = 0; at + kSize <= samples; at += kSize / 2) {
        std::fill(work.begin(), work.end(), 0.0f);
        for (int i = 0; i < kSize; ++i)
            work[static_cast<size_t>(i)] = all[static_cast<size_t>(at + i)] * static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / kSize));
        fft.performFrequencyOnlyForwardTransform(work.data(), true);
        for (size_t k = 0; k < power.size(); ++k) power[k] += static_cast<double>(work[k]) * work[k];
    }
    return [power = std::move(power), rate](double hz) {
        const double at = hz * kSize / rate;
        const auto i = static_cast<size_t>(at);
        if (hz >= 0.45 * rate || i + 1 >= power.size()) return 0.0;
        return buzzrig::cabloudness::kGain(hz) * (power[i] + (at - static_cast<double>(i)) * (power[i + 1] - power[i]));
    };
}
// Six slots that differ in the file and in the knobs.
void unlikeSlots(Rig& r) {
    const auto ir = [&](const char* name, double hz, double ms, double top) {
        Vec v(static_cast<size_t>(r.sr * 0.06));
        for (size_t i = 0; i < v.size(); ++i) {
            const double t = static_cast<double>(i) / r.sr;
            v[i] = static_cast<float>(0.2 * std::exp(-t * 1000.0 / ms) * std::sin(2.0 * juce::MathConstants<double>::pi * hz * t + 0.5) + top * std::exp(-t * 4000.0) * std::sin(2.0 * juce::MathConstants<double>::pi * 2700.0 * t + 0.3));
        }
        return write(name, v, r.sr);
    };
    const juce::File files[] = {ir("lo", 110.0, 9.0, 0.1), ir("mid", 420.0, 4.0, 0.2), ir("hi", 1400.0, 1.0, 0.3), ir("top", 2900.0, 0.5, 0.0), ir("box", 250.0, 6.0, 0.05), ir("wide", 700.0, 2.0, 0.4)};
    for (size_t i = 0; i < kSlots; ++i) r.load(static_cast<int>(i), files[i], false);
    r.settle();
    const float hpf[] = {90.0f, 20.0f, 140.0f, 20.0f, 300.0f, 60.0f}, lpf[] = {4000.0f, 12000.0f, 20000.0f, 3000.0f, 9000.0f, 6000.0f};
    for (size_t i = 0; i < kSlots; ++i) { set(r.p, slot(i).hpf, hpf[i]); set(r.p, slot(i).lpf, lpf[i]); set(r.p, slot(i).delay, 0.1f * static_cast<float>(i)); set(r.p, slot(i).pan, 0.0f); }
    set(r.p, P::kCabAMicPos, 0.9f); set(r.p, P::kCabAMicDist, 0.7f); set(r.p, P::kCabBMicPos, 0.05f); set(r.p, P::kCabBMicDist, 0.0f);
}
// Loudness of each slot alone: its response through the plug-in under a spectrum.
std::array<double, kSlots> aloneDb(Rig& r, const buzzrig::cabloudness::Weight& weight) {
    std::array<double, kSlots> out{};
    for (size_t i = 0; i < kSlots; ++i) {
        const auto h = heard(r, {i});
        const int order = 15;
        juce::AudioBuffer<float> b(1, static_cast<int>(h.size()));
        b.copyFrom(0, 0, h.data(), b.getNumSamples());
        out[i] = buzzrig::cabloudness::loudnessDb(buzzrig::cabloudness::powerSpectrum(b, order), [](size_t) { return 1.0; }, weight, r.sr);
    }
    return out;
}
int oneGroup(const std::vector<int>& events) { // begins, values, ends: how many parameters; -1: not one group
    int phase = 0, open = 0, begun = 0;
    for (int e : events) {
        const int kind = e > 1000 ? 1 : e > 0 ? 0 : 2;
        if (kind < phase) return -1;
        phase = kind;
        open += kind == 0 ? 1 : kind == 2 ? -1 : 0;
        begun += kind == 0 ? 1 : 0;
    }
    return open == 0 ? begun : -1;
}

void levelsMatch(double rate) {
    const juce::String at = " @" + juce::String(static_cast<int>(rate));
    const float dark = static_cast<float>(1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * 300.0 / rate));
    const auto played = spectrumOf(tilted(dark), static_cast<int>(6.0 * rate), rate);
    for (const bool play : {true, false}) {
        Rig r(rate);
        unlikeSlots(r);
        juce::StringArray seen;
        double worst = 0.0, before = 0.0;
        bool ok = true;
        const auto own = levelsOf(r.p);
        for (const int ref : {-1, 4}) {
            for (size_t i = 0; i < kSlots; ++i) set(r.p, slot(i).level, own[i]);
            if (!play) r.p.prepareToPlay(rate, 512); // forgets what was played
            r.p.setCabAlignReference(ref);
            const auto weight = play ? played : buzzrig::cabloudness::Weight(buzzrig::cabloudness::meanGuitar);
            const auto old = aloneDb(r, weight);
            if (play) r.render(static_cast<int>(6.0 * rate), tilted(dark));
            else r.p.prepareToPlay(rate, 512);
            r.p.matchCabLevels();
            const auto v = r.p.getCabLevels();
            const size_t k = static_cast<size_t>(std::max(0, ref));
            ok = ok && v.state == S::Applied && v.heard == play && v.reference == static_cast<int>(k);
            const auto now = aloneDb(r, weight);
            for (size_t i = 0; i < kSlots; ++i) { before = std::max(before, std::abs(old[i] - old[k])); worst = std::max(worst, std::abs(now[i] - now[k])); }
            seen.add(say(levelsOf(r.p)));
        }
        check(ok && worst <= 0.2 && before > 3.0, juce::String("MATCH LEVELS, six unlike slots with their own tone knobs, ") + (play ? "on what was played" : "nothing played: on the mean guitar") + at,
              "off by " + juce::String(before, 1) + " -> " + juce::String(worst, 3) + " dB, LEVEL " + seen.joinIntoString(" | "));
    }
}

// 11-cab-positions review: Position and Distance of a microphone cabinet are its IR.
constexpr int kSm57 = buzzrig::DualCabIR::kNumComputedPresets, kRe20 = kSm57 + 3, kU87 = kSm57 + 4;

void microphoneKnobsNow() {
    // MATCH LEVELS takes the knobs as they are, whether or not a block has been processed since they were turned.
    struct Knobs { float pos, dist; };
    for (const int mic : {kSm57, kRe20, kU87}) {
        const auto match = [mic](int blocksBefore, bool turnedAfter) {
            Rig r;
            for (int k : {0, 1, 2}) r.p.selectCabPreset(k, mic);
            set(r.p, slot(2).on, 1.0f);
            const auto turn = [&r] {
                set(r.p, P::kCabAMicPos, 0.0f); set(r.p, P::kCabAMicDist, 0.0f);
                set(r.p, P::kCabBMicPos, 1.0f); set(r.p, P::kCabBMicDist, 1.0f);
            };
            if (!turnedAfter) turn();
            r.p.performHousekeeping();
            if (blocksBefore > 0) r.render(512 * blocksBefore, [](int) { return 0.0f; });
            if (turnedAfter) turn();
            r.p.matchCabLevels();
            return levelsOf(r.p);
        };
        const auto cold = match(0, false), warm = match(1, false), turned = match(1, true);
        check(sameLevels(cold, warm) && sameLevels(turned, warm), "MATCH LEVELS of microphone " + juce::String(mic) + ": the knobs of now, before the first block and after it",
              "no block " + say(cold) + " | after one " + say(warm) + " | turned since " + say(turned));
    }
}

void microphoneKnobsEndAlignment() {
    juce::StringArray bad;
    struct Case { const char* name; int slotIndex, preset; const char* knob; bool ends; };
    for (const auto& k : {Case{"Position of a microphone in A", 0, kSm57, P::kCabAMicPos, true}, Case{"Distance of a microphone in B", 1, kU87, P::kCabBMicDist, true},
                          Case{"Position of a computed cabinet in A", 0, 1, P::kCabAMicPos, false}})
        for (bool apply : {false, true}) {
            Rig r;
            r.p.selectCabPreset(0, kSm57);
            r.p.selectCabPreset(1, kSm57);
            r.p.selectCabPreset(k.slotIndex, k.preset);
            r.p.performHousekeeping();
            r.quiet();
            const float was = get(r.p, k.knob);
            r.p.measureCabAlignment();
            const auto start = r.p.getCabAlignment();
            if (apply) r.p.applyCabAlignment();
            const bool aligned = r.p.areCabSlotsAligned();
            set(r.p, k.knob, was < 0.5f ? 0.9f : 0.1f);
            r.p.performHousekeeping();
            const auto now = r.p.getCabAlignment();
            const auto kept = all(r.p);
            bool ok = start.state == S::Suggested || start.state == S::Applied;
            if (apply) ok = ok && aligned && now.canUndo != k.ends && r.p.areCabSlotsAligned() != k.ends;
            else {
                ok = ok && (now.state == S::Outdated) == k.ends;
                r.p.applyCabAlignment();
                if (k.ends) ok = ok && std::memcmp(kept.data(), all(r.p).data(), sizeof kept) == 0;
            }
            if (!ok) bad.add(juce::String(k.name) + (apply ? ", applied " : ", suggested ") + list(now));
        }
    check(bad.isEmpty(), "Position / Distance of a microphone are its IR: ALIGN suggestion and UNDO end with them", bad.joinIntoString("; "));
}

void levelsRange() {
    Rig r;
    unlikeSlots(r);
    for (size_t i = 0; i < kSlots; ++i) set(r.p, slot(i).level, -6.0f);
    const float own = get(r.p, slot(0).level);
    r.p.matchCabLevels();
    const auto free = levelsOf(r.p);
    check(sameBits(free[0], own) && r.p.getCabLevels().groupDb == 0.0f, "all fit: the reference keeps its LEVEL", say(free));
    juce::StringArray bad, seen;
    for (const float at : {6.0f, -24.0f}) {
        set(r.p, slot(0).level, at);
        r.p.matchCabLevels();
        const auto v = r.p.getCabLevels();
        const auto now = levelsOf(r.p);
        const float end = at > 0.0f ? *std::max_element(now.begin(), now.end()) : *std::min_element(now.begin(), now.end());
        bool apart = std::abs(v.groupDb) > 0.0f && std::abs(end - at) < 0.001f;
        for (size_t i = 0; i < kSlots; ++i) apart = apart && std::abs((now[i] - now[0]) - (free[i] - free[0])) <= 0.1001f && now[i] >= -24.0f && now[i] <= 6.0f;
        seen.add(say(now) + " moved " + juce::String(v.groupDb, 2));
        if (!apart || v.state != S::Applied) bad.add(juce::String(at));
    }
    check(bad.isEmpty(), "at both ends of the knob all slots move together, the differences stay", seen.joinIntoString(" | "));
}

void levelsUndo() {
    Rig r;
    Host host;
    unlikeSlots(r);
    set(r.p, slot(3).mute, 1.0f);
    set(r.p, slot(5).on, 0.0f);
    const auto saved = stateOf(r.p);
    const auto was = levelsOf(r.p);
    const auto times = all(r.p);
    r.p.addListener(&host);
    r.p.matchCabLevels();
    const int wrote = oneGroup(host.events);
    const auto now = levelsOf(r.p);
    const bool only = std::memcmp(times.data(), all(r.p).data(), sizeof times) == 0 && sameBits(now[3], was[3]) && sameBits(now[5], was[5]) && sameBits(now[0], was[0]);
    host.events.clear();
    r.p.matchCabLevels();
    const auto again = r.p.getCabLevels();
    const bool nothing = host.events.empty() && again.alreadySet && r.p.getCabAlignment().canUndo && r.p.getCabAlignment().undoLevels;
    r.p.undoCabAlignment();
    const int back = oneGroup(host.events);
    r.p.removeListener(&host);
    check(wrote >= 2 && wrote <= 3 && only, "one group of gestures for LEVEL of the slots that play, nothing else", juce::String(wrote) + " parameters, " + say(was) + " -> " + say(now));
    check(nothing, "pressed again: equally loud, nothing written, UNDO stays");
    check(back == wrote && stateOf(r.p) == saved && r.p.getCabLevels().state == S::Undone && !r.p.getCabAlignment().canUndo, "UNDO: one group, the exact saved state");

    // together with APPLY
    juce::StringArray bad;
    Rig q;
    for (size_t i = 0; i < kSlots; ++i) q.load(static_cast<int>(i), shifted(48000, 0.5 + 0.7 * static_cast<double>(i % 5), i % 2 ? -1.0 : 1.0), false);
    q.settle();
    for (size_t i = 0; i < kSlots; ++i) set(q.p, slot(i).lpf, 3000.0f + 2500.0f * static_cast<float>(i));
    const auto start = stateOf(q.p);
    for (const bool levelsLast : {true, false}) {
        const auto match = [&] { q.p.matchCabLevels(); if (q.p.getCabLevels().state != S::Applied) bad.add("match"); };
        const auto align = [&] { q.p.measureCabAlignment(); q.p.applyCabAlignment(); if (q.p.getCabAlignment().state != S::Applied) bad.add("align"); };
        levelsLast ? align() : match();
        const auto middle = stateOf(q.p);
        levelsLast ? match() : align();
        const bool both = stateOf(q.p) != middle && middle != start && q.p.getCabAlignment().undoLevels == levelsLast;
        const bool aligned = q.p.areCabSlotsAligned();
        q.p.undoCabAlignment();
        const bool first = stateOf(q.p) == middle && q.p.getCabAlignment().canUndo && q.p.getCabAlignment().undoLevels != levelsLast;
        q.p.undoCabAlignment();
        if (!both || !aligned || !first || stateOf(q.p) != start || q.p.getCabAlignment().canUndo) bad.add(levelsLast ? "ALIGN, LEVELS" : "LEVELS, ALIGN");
    }
    q.p.measureCabAlignment();
    q.p.matchCabLevels(); // between ALIGN and APPLY: the suggestion stays
    const bool kept = q.p.getCabAlignment().state == S::Suggested;
    q.p.applyCabAlignment();
    if (!kept || q.p.getCabAlignment().state != S::Applied) bad.add("between ALIGN and APPLY");
    set(q.p, slot(2).level, -9.0f); // ends UNDO of the levels only
    q.p.undoCabAlignment();
    if (q.p.getCabAlignment().canUndo || get(q.p, slot(2).level) != -9.0f || q.p.getCabAlignment().state != S::Undone) bad.add("LEVEL turned");
    check(bad.isEmpty(), "UNDO after APPLY and MATCH LEVELS in both orders: step by step to the exact start", bad.joinIntoString("; "));

    // what ends it
    const auto other = shifted(48000, 6.0, 1.0, "o");
    const auto project = stateOf(q.p);
    struct Case { const char* name; std::function<void()> act; bool endsShown, endsUndo; };
    for (const auto& k : {Case{"LEVEL", [&] { set(q.p, slot(1).level, -7.7f); }, true, true}, Case{"an IR", [&] { q.load(4, other); }, true, true}, Case{"a project", [&] { q.p.setStateInformation(project.getData(), static_cast<int>(project.getSize())); q.settle(); }, true, true},
                          Case{"a program", [&] { q.p.setCurrentProgram(3); }, true, true}, Case{"side B", [&] { juce::Thread::sleep(260); q.p.selectAbSide(1); q.settle(); }, true, true}, Case{"LPF", [&] { set(q.p, slot(1).lpf, 4321.0f); }, true, false},
                          Case{"Mute", [&] { set(q.p, slot(1).mute, 1.0f); }, true, false}, Case{"DELAY", [&] { set(q.p, slot(1).delay, 3.3f); }, false, false}, Case{"PAN", [&] { set(q.p, slot(1).pan, 0.5f); }, false, false}}) {
        q.p.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        q.settle();
        for (size_t i = 0; i < kSlots; ++i) set(q.p, slot(i).level, -3.0f);
        q.p.matchCabLevels();
        const bool ready = q.p.getCabLevels().state == S::Applied && q.p.getCabAlignment().canUndo;
        k.act();
        q.p.performHousekeeping();
        const auto keep = levelsOf(q.p);
        const bool shown = q.p.getCabLevels().state == S::Applied, undo = q.p.getCabAlignment().canUndo;
        q.p.undoCabAlignment();
        if (!ready || shown == k.endsShown || undo == k.endsUndo || sameLevels(keep, levelsOf(q.p)) != k.endsUndo) bad.add(k.name);
    }
    check(bad.isEmpty(), "LEVEL, an IR, a project, a program and the other side end UNDO; tone knobs, Mute, DELAY and PAN do not", bad.joinIntoString("; "));
}

void levelsRefuse() {
    Rig r;
    unlikeSlots(r);
    juce::StringArray bad;
    const auto expect = [&](const char* name, S want) {
        const auto was = stateOf(r.p);
        r.p.matchCabLevels();
        const auto s = r.p.getCabLevels().state;
        if (s != want || stateOf(r.p) != was) bad.add(juce::String(name) + " " + juce::String(static_cast<int>(s)));
    };
    for (size_t i = 1; i < kSlots; ++i) set(r.p, slot(i).mute, 1.0f);
    expect("one slot", S::TooFew);
    set(r.p, slot(1).mute, 0.0f);
    r.p.setCabAlignReference(3);
    expect("reference muted", S::ReferenceOff);
    r.p.setCabAlignReference(-1);
    r.load(1, write("zero", Vec(3000, 0.0f), 48000));
    expect("a silent IR", S::Unsure);
    // An IR that lands before the answer is read takes "Busy" back, rightly: only an answer read while it still loads counts.
    // A long IR of another rate takes a while to load.
    Vec slow(65536, 0.0f);
    for (size_t i = 0; i < slow.size(); ++i) slow[i] = 0.5f * std::exp(-static_cast<float>(i) / 9000.0f) * (i % 7 < 3 ? 1.0f : -1.0f);
    const auto slowIr = write("slow", slow, 44100);
    bool seen = false;
    for (int k = 0; k < 50 && !seen; ++k) {
        r.load(1, slowIr, false);
        const auto was = stateOf(r.p);
        r.p.matchCabLevels();
        const auto s = r.p.getCabLevels().state;
        const bool same = stateOf(r.p) == was;
        if (r.p.isCabIrLoadPending(1)) {
            seen = true;
            if (s != S::Busy || !same) bad.add("loading " + juce::String(static_cast<int>(s)));
        }
        r.settle();
    }
    if (!seen) bad.add("never seen loading");
    BuzzRigProcessor cold;
    cold.matchCabLevels();
    if (cold.getCabLevels().state != S::Busy) bad.add("cold");
    check(bad.isEmpty(), "one slot, a muted reference, a silent IR, loading, before the host starts: says so, changes nothing", bad.joinIntoString("; "));
}

void levelsClick() {
    juce::StringArray bad;
    double worst = 0.0;
    const auto before = g_allocs.load();
    for (double rate : {44100.0, 48000.0, 96000.0})
        for (int start = 0; start < 4; ++start) {
            Rig rig(rate);
            unlikeSlots(rig);
            const double w = 2.0 * juce::MathConstants<double>::pi * 659.26 / rate;
            const int on = 512 * static_cast<int>(rate * 0.5 / 512), off = 2 * on;
            const auto out = rig.render(3 * on, [&](int i) { return static_cast<float>(0.2 * std::sin(w * i + 0.5 * start)); }, [&](int pos) {
                g_armed = false;
                if (pos == on) rig.p.matchCabLevels();
                if (pos == off) rig.p.undoCabAlignment();
            }, 0);
            const auto step = [&](int from, int to) { double m = 0.0; for (int i = from + 1; i < to; ++i) m = std::max(m, static_cast<double>(std::abs(out[static_cast<size_t>(i)] - out[static_cast<size_t>(i - 1)]))); return m; };
            const int tail = static_cast<int>(rate * 0.2);
            const double steady = std::max({step(on - tail, on), step(off - tail, off), step(3 * on - tail, 3 * on)});
            const double most = std::max(step(on, on + tail), step(off, off + tail)) / steady;
            worst = std::max(worst, most);
            if (!(most <= 1.25) || !(steady > 0.0)) bad.add(juce::String(rate) + " " + juce::String(most, 2));
        }
    check(bad.isEmpty() && g_allocs.load() == before, "MATCH LEVELS and UNDO on a held note: no click, no operator new", "worst " + juce::String(worst, 2) + "; " + bad.joinIntoString("; "));
    Rig r;
    unlikeSlots(r);
    r.render(300000, tilted(0.04f));
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    r.p.matchCabLevels();
    std::cout << "NOTE  MATCH LEVELS of six slots took " << juce::Time::getMillisecondCounterHiRes() - t0 << " ms\n";
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    g_dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-align-" + juce::Uuid().toString());
    g_dir.createDirectory();
    const juce::ScopeGuard cleanup{[] { g_dir.deleteRecursively(); }};
    delayGrid();
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        knownShifts(rate);
        unlike(rate);
        defaultTone(rate);
    }
    silentMeasure();
    unsureAndUndo();
    endings();
    loading();
    for (double rate : {44100.0, 48000.0, 96000.0}) manySlots(rate);
    whoIsCompared();
    references();
    tooLong();
    allSlotsUndo();
    clicks();
    for (double rate : {44100.0, 48000.0, 96000.0}) levelsMatch(rate);
    levelsRange();
    levelsUndo();
    levelsRefuse();
    levelsClick();
    microphoneKnobsNow();
    microphoneKnobsEndAlignment();
    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
