// Shared by buzzrig_buzz_mzero_test and buzzrig_amp_voices_test: a fixed riff, figures of the built-in amps and the checks
// every new law has to pass (engine and state marker). No files of the owner, no host.
#pragma once

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <CoreFoundation/CoreFoundation.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <vector>

namespace amplaw {
inline std::atomic<int> allocs{0};
inline thread_local bool armed = false;
}
void* operator new(std::size_t n) {
    if (amplaw::armed) ++amplaw::allocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace amplaw {
using buzzrig::AmpChannelParams;
using buzzrig::BuzzRigProcessor;
using Engine = buzzrig::NamAmpEngine;
namespace P = buzzrig::param;
using Out = std::vector<float>;
constexpr double kPi = 3.14159265358979323846;
enum { CLEAN, RHYTHM, LEAD, BUZZ };

inline int passed = 0, failed = 0;
inline void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    ++(ok ? passed : failed);
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
}
inline juce::String num(double v, int digits = 2) { return juce::String(v, digits); }
inline double toDb(double v) { return 20.0 * std::log10(std::max(v, 1.0e-12)); }

struct Laws {
    Engine::BuzzLaw buzz = Engine::BuzzLaw::mzero;
    Engine::LeadLaw lead = Engine::kNewLeadLaw;
};

// ---- signals ---------------------------------------------------------------------------------------------------------
// 4.2 s of plucked fifths, single notes and a palm mute at -14 dBFS: ten partials, the high ones die first.
inline Out riff(double sr) {
    struct Hit { double start, length, damping; std::vector<double> notes; };
    static const std::vector<Hit> hits{{0.0, 0.6, 1.5, {82.41, 123.47, 164.81}}, {0.6, 0.4, 14.0, {82.41, 123.47}}, {1.0, 0.6, 1.5, {98.0, 146.83, 196.0}},
        {1.6, 0.6, 1.5, {329.63}}, {2.2, 0.6, 1.5, {440.0}}, {2.8, 0.6, 1.5, {110.0, 164.81, 220.0}}, {3.4, 0.8, 1.5, {246.94, 311.13}}};
    Out x(static_cast<size_t>(4.2 * sr), 0.0f);
    for (const auto& h : hits)
        for (int i = 0; i < static_cast<int>(h.length * sr); ++i) {
            const double t = i / sr, edge = std::min({1.0, t / 0.002, (h.length - t) / 0.004});
            double s = 0.0;
            for (const double f : h.notes)
                for (int k = 1; k <= 10; ++k) s += std::sin(2.0 * kPi * f * k * t + k) / k * std::exp(-t * (h.damping + 0.8 * k));
            x[static_cast<size_t>(std::lround(h.start * sr)) + static_cast<size_t>(i)] += static_cast<float>(0.1 * edge * s / std::sqrt(static_cast<double>(h.notes.size())));
        }
    return x;
}
inline Out sine(double hz, double dbfs, double seconds, double sr = 48000.0) {
    Out x(static_cast<size_t>(seconds * sr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(std::pow(10.0, dbfs / 20.0) * std::sin(2.0 * kPi * hz * static_cast<double>(i) / sr));
    return x;
}

// ---- engine ----------------------------------------------------------------------------------------------------------
struct Amp {
    Engine e;
    double sr;
    Amp(Laws laws, double rate = 48000.0, int maxBlock = 4096) : sr(rate) {
        e.setBuzzLaw(laws.buzz);
        e.setLeadLaw(laws.lead);
        e.prepare(sr, maxBlock);
    }
    void play(Out& out, const Out& x, int channel, float gain, const std::vector<int>& blocks) {
        AmpChannelParams p;
        p.gain = gain;
        size_t pos = 0;
        juce::AudioBuffer<float> b(2, *std::max_element(blocks.begin(), blocks.end()));
        for (size_t k = 0; pos < x.size(); ++k) {
            const int n = static_cast<int>(std::min(x.size() - pos, static_cast<size_t>(blocks[k % blocks.size()])));
            juce::AudioBuffer<float> view(b.getArrayOfWritePointers(), 2, n);
            for (int c = 0; c < 2; ++c) view.copyFrom(c, 0, x.data() + pos, n);
            armed = true;
            e.process(view, channel, p, true);
            armed = false;
            out.insert(out.end(), view.getReadPointer(1), view.getReadPointer(1) + n);
            pos += static_cast<size_t>(n);
        }
    }
};
inline Out amp(const Out& x, int channel, float gain, Laws laws = {}, double sr = 48000.0, const std::vector<int>& blocks = {512}) {
    Amp a(laws, sr);
    Out out;
    a.play(out, x, channel, gain, blocks);
    return out;
}

// ---- figures ---------------------------------------------------------------------------------------------------------
constexpr int kThirds = 21; // 80 Hz .. 8 kHz
using Thirds = std::array<double, kThirds>;
inline double third(int i) { return 1000.0 * std::pow(2.0, (i - 11) / 3.0); }
// Power in thirds of an octave, dB, without the mean of the bands: the tone at any loudness.
inline Thirds thirds(const Out& y, double sr = 48000.0) {
    const int order = sr > 50000.0 ? 14 : 13, n = 1 << order;
    juce::dsp::FFT fft(order);
    std::vector<double> power(static_cast<size_t>(n / 2 + 1), 0.0);
    std::vector<float> f(static_cast<size_t>(2 * n));
    for (size_t at = 0; at + static_cast<size_t>(n) <= y.size(); at += static_cast<size_t>(n / 2)) {
        std::fill(f.begin(), f.end(), 0.0f);
        for (int i = 0; i < n; ++i) f[static_cast<size_t>(i)] = y[at + static_cast<size_t>(i)] * static_cast<float>(0.5 - 0.5 * std::cos(2.0 * kPi * i / n));
        fft.performFrequencyOnlyForwardTransform(f.data());
        for (size_t k = 0; k < power.size(); ++k) power[k] += static_cast<double>(f[k]) * f[k];
    }
    Thirds t{};
    double mean = 0.0;
    for (int i = 0; i < kThirds; ++i) {
        double sum = 1.0e-20;
        for (size_t k = 0; k < power.size(); ++k) {
            const double hz = static_cast<double>(k) * sr / n;
            if (hz >= third(i) * std::pow(2.0, -1.0 / 6.0) && hz < third(i) * std::pow(2.0, 1.0 / 6.0)) sum += power[k];
        }
        mean += t[static_cast<size_t>(i)] = 10.0 * std::log10(sum);
    }
    for (auto& v : t) v -= mean / kThirds;
    return t;
}
inline double distance(const Thirds& a, const Thirds& b) {
    double s = 0.0;
    for (size_t i = 0; i < a.size(); ++i) s += (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(s / kThirds);
}
inline double share(const Thirds& t, double from, double to) { // of a band in the whole spectrum, dB
    double in = 0.0, all = 0.0;
    for (int i = 0; i < kThirds; ++i) {
        const double p = std::pow(10.0, t[static_cast<size_t>(i)] / 10.0);
        all += p;
        if (third(i) >= from && third(i) <= to) in += p;
    }
    return 10.0 * std::log10(in / all);
}
inline double rmsDb(const Out& y, size_t from, size_t to) {
    double s = 0.0;
    for (size_t i = from; i < to; ++i) s += static_cast<double>(y[i]) * y[i];
    return 10.0 * std::log10(s / static_cast<double>(to - from) + 1.0e-20);
}
inline double peakOf(const Out& y, size_t from = 0) {
    double m = 0.0;
    for (size_t i = from; i < y.size(); ++i) m = std::max(m, static_cast<double>(std::abs(y[i])));
    return m;
}
inline double maxStep(const Out& v, size_t from, size_t to) {
    double m = 0.0;
    for (size_t i = from + 1; i < std::min(to, v.size()); ++i) m = std::max(m, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return m;
}
inline double componentDb(const Out& y, size_t from, size_t count, double hz, double sr) { // Hann
    double re = 0.0, im = 0.0, w = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(count)), a = 2.0 * kPi * hz * static_cast<double>(i) / sr;
        re += h * y[from + i] * std::cos(a);
        im -= h * y[from + i] * std::sin(a);
        w += h;
    }
    return toDb(2.0 * std::hypot(re, im) / w);
}
// Steady output level of a tone, dB, and the level of its harmonic h against the fundamental.
inline double toneLevel(int channel, float gain, double hz, double dbfs, Laws laws = {}) {
    const auto y = amp(sine(hz, dbfs, 0.5), channel, gain, laws);
    return rmsDb(y, 12000, 24000);
}
inline double harmonic(int channel, float gain, double hz, double dbfs, int h, Laws laws = {}) {
    const auto y = amp(sine(hz, dbfs, 0.5), channel, gain, laws);
    return componentDb(y, 12000, 12000, hz * h, 48000.0) - componentDb(y, 12000, 12000, hz, 48000.0);
}
// Everything below 16 kHz that is not a harmonic of the tone against the whole, dB. FFT with 1 Hz bins.
inline double aliasing(int channel, float gain, double hz, Laws laws, double sr) {
    const int n = static_cast<int>(sr);
    const auto y = amp(sine(hz, -12.0, 1.5, sr), channel, gain, laws, sr);
    double all = 0.0, own = 0.0;
    std::vector<double> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) all += std::pow(x[static_cast<size_t>(i)] = y[y.size() - static_cast<size_t>(n) + static_cast<size_t>(i)], 2.0) * 2.0 / n;
    // A whole second and a whole number of Hz: the harmonics are orthogonal, what is left is aliasing.
    for (int h = 0; h * hz < sr / 2; ++h) {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < n; ++i) {
            const double a = 2.0 * kPi * std::fmod(static_cast<double>(i) * h * hz / sr, 1.0);
            re += x[static_cast<size_t>(i)] * std::cos(a);
            im += x[static_cast<size_t>(i)] * std::sin(a);
        }
        own += (h == 0 ? 0.5 : 1.0) * 4.0 * (re * re + im * im) / (static_cast<double>(n) * n);
    }
    return 10.0 * std::log10(std::max(all - own, 1.0e-16) / all);
}

// ---- processor -------------------------------------------------------------------------------------------------------
constexpr double kSr = 48000.0;
constexpr int kBlock = 256;
inline void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
inline juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
inline std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) { return juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize())); }
inline juce::MemoryBlock blockOf(const juce::XmlElement& x) {
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(x, m);
    return m;
}
inline void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }
inline juce::String markerOf(BuzzRigProcessor& p, const char* marker) { return xmlOf(stateOf(p))->getStringAttribute(marker, "none"); }
inline juce::MemoryBlock withMarker(const juce::MemoryBlock& m, const char* marker, const char* value) {
    auto x = xmlOf(m);
    x->removeAttribute(marker);
    if (value != nullptr) x->setAttribute(marker, value);
    return blockOf(*x);
}
inline void ampOnly(BuzzRigProcessor& p, int channel) {
    for (const char* id : {P::kPitchSecOn, P::kPreFxSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kDoublerOn, P::kWowOn, P::kOctOn, P::kOdOn,
                           P::kDrtOn, P::kPhsrOn, P::kChrOn, P::kDlyOn, P::kRevOn, P::kTranspose, P::kChug, P::kAmpUseNam})
        set(p, id, 0.0f);
    set(p, P::kGateThresh, -96.0f);
    set(p, P::kAmpSecOn, 1.0f);
    set(p, P::kAmpChannel, static_cast<float>(channel));
    for (const char* id : {P::kAmpGain, P::kAmpBass, P::kAmpMid, P::kAmpTreble, P::kAmpPresence, P::kAmpDepth, P::kAmpMaster}) set(p, id, 5.0f);
}
inline void run(BuzzRigProcessor& p, Out& out, const Out& x) {
    juce::AudioBuffer<float> b(2, kBlock);
    juce::MidiBuffer midi;
    for (size_t pos = 0; pos + kBlock <= x.size(); pos += kBlock) {
        for (int c = 0; c < 2; ++c) b.copyFrom(c, 0, x.data() + pos, kBlock);
        armed = true;
        p.processBlock(b, midi);
        armed = false;
        out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + kBlock);
    }
}
inline Out render(BuzzRigProcessor& p, const Out& x) {
    p.setPlayConfigDetails(2, 2, kSr, kBlock);
    p.setNonRealtime(true);
    p.prepareToPlay(kSr, kBlock);
    Out out;
    run(p, out, x);
    return out;
}
inline bool pump(BuzzRigProcessor& p, const std::function<bool()>& done) {
    for (int i = 0; i < 5000; ++i) {
        if (done()) return true;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
    }
    return false;
}
inline bool select(BuzzRigProcessor& p, int side) {
    p.selectAbSide(side);
    return pump(p, [&] { return !p.getAbStatus().busy; }) && p.getAbStatus().active == side;
}

// ---- checks for every new law ----------------------------------------------------------------------------------------
struct Law {
    const char* name;
    int channel;
    Laws fresh, old;
    const char *marker, *value;
    Thirds golden;           // of the old sound, daa4842, riff at Gain 5
    double goldenLevel;      // its RMS, dBFS
    Thirds goldenFresh;      // of the new law, the same way
    double goldenFreshLevel;
    std::vector<int> programs;
};

inline void checkEngine(const Law& law) {
    const juce::String n = law.name;
    const auto x = riff(48000.0);
    const auto was = amp(x, law.channel, 5.0f, law.old), now = amp(x, law.channel, 5.0f, law.fresh);
    const auto pinned = [&](const Out& y, const Thirds& golden, double level, const char* what) {
        const auto t = thirds(y);
        double worst = std::abs(rmsDb(y, 0, y.size()) - level);
        juce::StringArray figures;
        for (size_t i = 0; i < t.size(); ++i) {
            worst = std::max(worst, std::abs(t[i] - golden[i]));
            figures.add(num(t[i], 3));
        }
        check(worst <= 0.01, n + what, num(worst, 4) + " dB off; " + num(rmsDb(y, 0, y.size()), 3) + "; " + figures.joinIntoString(", "));
    };
    pinned(was, law.golden, law.goldenLevel, " the old law is the sound of daa4842");
    pinned(now, law.goldenFresh, law.goldenFreshLevel, " the new law is as fitted");

    for (int channel = 0; channel < 4; ++channel)
        if (channel != law.channel)
            check(amp(x, channel, 5.0f, law.old) == amp(x, channel, 5.0f, law.fresh), n + " channel " + juce::String(channel) + " does not depend on the law");

    for (const std::vector<int>& blocks : {std::vector<int>{1}, {64}, {4096}, {1, 700, 33, 512, 7, 4096}})
        check(amp(x, law.channel, 5.0f, law.fresh, 48000.0, blocks) == now, n + " same samples in blocks of " + juce::String(blocks.size() > 1 ? -1 : blocks[0]));

    for (const double sr : {44100.0, 96000.0}) {
        const double d = distance(thirds(amp(riff(sr), law.channel, 5.0f, law.fresh, sr), sr), thirds(now));
        check(d <= 1.0, n + " tone at " + num(sr, 0) + " Hz against 48 kHz", num(d) + " dB");
    }

    { // Gain: a quiet tone gets louder at every step
        double last = -300.0, first = 0.0;
        bool grows = true;
        for (int g = 0; g <= 10; ++g) {
            const double level = toneLevel(law.channel, static_cast<float>(g), 440.0, -110.0, law.fresh);
            if (g == 0) first = level;
            grows = grows && level > last + 0.5;
            last = level;
        }
        check(grows && last - first >= 20.0, n + " Gain 0..10 raises a quiet tone at every step", num(last - first, 1) + " dB in all");
    }
    {
        const double d = distance(thirds(amp(x, law.channel, 8.0f, law.fresh)), thirds(now));
        check(d <= 1.0, n + " tone at Gain 8 against 5", num(d) + " dB");
    }
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const float gain : {5.0f, 10.0f})
            for (const double hz : {997.0, 3109.0}) {
                const double old = aliasing(law.channel, gain, hz, law.old, sr), fresh = aliasing(law.channel, gain, hz, law.fresh, sr);
                check(fresh <= std::max(old, -90.0) + 0.5, n + " aliasing, " + num(hz, 0) + " Hz, Gain " + num(gain, 0) + ", " + num(sr, 0) + " Hz", num(old, 1) + " -> " + num(fresh, 1) + " dB");
            }

    // Silence (05-amp-click), a change of the law and of the channel under silence and under a tone.
    double loudest = 0.0;
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const float gain : {0.0f, 5.0f, 10.0f}) {
            Amp a(law.old, sr);
            const Out quiet(8192, 0.0f);
            Out out;
            const auto laws = [&](const Laws& l) { a.e.setBuzzLaw(l.buzz); a.e.setLeadLaw(l.lead); };
            a.play(out, quiet, law.channel, gain, {512});
            laws(law.fresh);
            a.play(out, quiet, law.channel, gain, {512});
            a.play(out, quiet, RHYTHM, gain, {64});
            a.play(out, quiet, law.channel, gain, {64});
            a.e.reset();
            a.play(out, quiet, law.channel, gain, {512});
            a.e.skipped(512);
            a.play(out, quiet, law.channel, gain, {512});
            Amp b(law.fresh, sr);
            b.play(out, quiet, law.channel, gain, {1});
            loudest = std::max(loudest, peakOf(out));
        }
    check(toDb(loudest) <= -90.0, n + " silent on silence: start, reset, law, channel, section off and on", num(toDb(loudest), 1) + " dBFS");
    {
        // A note from the first sample = the same note after a second of silence.
        const auto note = sine(110.0, -14.0, 0.2);
        Amp a(law.fresh), b(law.fresh);
        Out cold, warm;
        a.play(cold, note, law.channel, 5.0f, {512});
        b.play(warm, Out(48000, 0.0f), law.channel, 5.0f, {512});
        b.play(warm, note, law.channel, 5.0f, {512});
        double diff = 0.0;
        for (size_t i = 0; i < cold.size(); ++i) diff = std::max(diff, static_cast<double>(std::abs(cold[i] - warm[i + 48000])));
        check(diff <= 1.0e-6, n + " a note from the first sample is whole", num(diff, 9));
    }
    {
        const auto tone = sine(110.0, -14.0, 0.4096); // continues in phase only roughly: a step of its own is part of both cases
        bool fades = true;
        const auto change = [&](bool byLaw) {
            Amp a(byLaw ? law.old : law.fresh);
            Out out;
            a.play(out, tone, byLaw ? law.channel : RHYTHM, 5.0f, {64});
            const auto at = out.size();
            a.e.setBuzzLaw(law.fresh.buzz);
            a.e.setLeadLaw(law.fresh.lead);
            a.play(out, tone, law.channel, 5.0f, {64});
            fades = fades && peakOf({out.begin() + static_cast<std::ptrdiff_t>(at), out.begin() + static_cast<std::ptrdiff_t>(at) + 48}) <= 0.1 * peakOf(out, at + 9600);
            return std::pair(maxStep(out, at, at + 9600), maxStep(out, at + 9600, out.size()));
        };
        const auto [step, steady] = change(true);
        const auto [step2, steady2] = change(false);
        check(step <= 1.25 * steady && step2 <= 1.25 * steady2, n + " after a change of the law or of the channel no step above the steady ones",
              num(step, 4) + " / " + num(steady, 4) + ", " + num(step2, 4) + " / " + num(steady2, 4));
        check(fades, n + " the new law and the new channel fade in");
    }
    { // garbage in, sound out
        auto wild = riff(48000.0);
        for (auto& v : wild) v *= 200.0f;
        const auto y = amp(wild, law.channel, 10.0f, law.fresh);
        check(std::all_of(y.begin(), y.end(), [](float v) { return std::isfinite(v); }) && peakOf(y) < 4.0, n + " stays finite at +26 dBFS", num(peakOf(y)));
    }
}

inline void checkState(const Law& law) {
    const juce::String n = law.name;
    const auto x = [] { auto r = riff(kSr); r.resize(96 * kBlock); return r; }();
    const auto fresh = [&] { BuzzRigProcessor p; ampOnly(p, law.channel); return stateOf(p); }();
    const auto old = withMarker(fresh, law.marker, nullptr);
    const auto sound = [&](const juce::MemoryBlock& m) { BuzzRigProcessor p; load(p, m); return render(p, x); };
    const auto isNew = sound(fresh), isOld = sound(old);
    { BuzzRigProcessor p; check(markerOf(p, law.marker) == law.value, n + " a new instance saves the marker", markerOf(p, law.marker)); }
    check(isNew != isOld, n + " the marker decides the sound");
    {
        // Against the engine: the old project plays the old law, whatever the processor adds is linear and quiet here.
        const double d = distance(thirds(isOld), thirds(amp(x, law.channel, 5.0f, law.old))), e = distance(thirds(isNew), thirds(amp(x, law.channel, 5.0f, law.fresh)));
        check(d < 0.1 && e < 0.1, n + " without it the old law plays, with it the new one", num(d, 3) + ", " + num(e, 3) + " dB");
    }
    for (const bool f : {false, true}) {
        const auto& m = f ? fresh : old;
        BuzzRigProcessor p, q;
        load(p, m);
        const auto once = stateOf(p);
        load(q, once);
        check(markerOf(p, law.marker) == (f ? law.value : "none") && stateOf(q) == once && sound(once) == (f ? isNew : isOld), n + (f ? " new" : " old") + " project: save, load, save");
        BuzzRigProcessor live;
        load(live, f ? old : fresh);
        render(live, x);
        load(live, m);
        check(render(live, x) == (f ? isNew : isOld), n + (f ? " new" : " old") + " state over a live instance with the other law");
        const juce::TemporaryFile file(".xml");
        const auto saved = p.saveUserPreset(file.getFile());
        BuzzRigProcessor r;
        load(r, f ? old : fresh);
        const auto loaded = r.loadUserPreset(file.getFile());
        check(saved.isEmpty() && loaded.isEmpty() && render(r, x) == (f ? isNew : isOld), n + (f ? " new" : " old") + " user preset over a project with the other law", loaded);
    }
    check(sound(withMarker(fresh, law.marker, "something else")) == isOld, n + " an unknown law is the old one");
    {
        auto both = xmlOf(old);
        auto* ab = both->createNewChildElement("AB_SIDES");
        ab->setAttribute("active", 0);
        ab->addChildElement(xmlOf(fresh).release());
        BuzzRigProcessor p;
        load(p, blockOf(*both));
        check(render(p, x) == isOld && select(p, 1) && render(p, x) == isNew && select(p, 0) && render(p, x) == isOld, n + " A/B sides that differ only in the law");
        BuzzRigProcessor c;
        load(c, old);
        c.copyAbSide(0);
        check(select(c, 1) && render(c, x) == isOld, n + " a copy of an old side is old");
    }
    for (const int program : law.programs) {
        BuzzRigProcessor p, q, r;
        load(p, fresh);
        p.setCurrentProgram(program);
        load(q, old);
        q.setCurrentProgram(program);
        const auto want = render(p, x);
        check(render(q, x) == want && markerOf(q, law.marker) == law.value && !q.getProgramStatus().modified, n + " program " + juce::String(program) + " in an old project = in a new one");
        load(r, withMarker(stateOf(p), law.marker, nullptr));
        const bool marked = r.getProgramStatus().modified;
        r.setCurrentProgram(program);
        check(marked && !r.getProgramStatus().modified && render(r, x) == want, n + " program " + juce::String(program) + " saved with the old amp: modified until selected again");
    }
}
inline int finish() {
    check(allocs.load() == 0, "no allocation while playing", juce::String(allocs.load()));
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
} // namespace amplaw
