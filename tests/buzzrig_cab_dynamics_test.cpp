#include "buzzrig/BuzzRigProcessor.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* name) {
    std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
    if (!ok) ++failures;
}

// Exact integer cycles in the last 100 ms.
double line(const juce::AudioBuffer<float>& signal, int rate, int hz) {
    double real = 0, imag = 0;
    for (int i = signal.getNumSamples() - rate / 10; i < signal.getNumSamples(); ++i) {
        const double phase = juce::MathConstants<double>::twoPi * hz * i / rate;
        real += signal.getSample(0, i) * std::cos(phase);
        imag += signal.getSample(0, i) * std::sin(phase);
    }
    return std::hypot(real, imag) * 20.0 / rate;
}

void probe(int rate) {
    std::cout << rate << " Hz\n";
    buzzrig::CabDynamics dsp;
    const int n = rate / 2;
    dsp.prepare(rate, n);
    juce::AudioBuffer<float> input(2, n), mono(1, n);
    for (int i = 0; i < n; ++i) {
        const float x = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200 * i / rate));
        input.setSample(0, i, x * (i < n / 4 ? 0.005f : 0.2f));
        input.setSample(1, i, 0.0f);
        mono.setSample(0, i, input.getSample(0, i));
    }
    const auto same = [&](const auto& a, const auto& b, int start, int count) {
        return std::memcmp(a.getReadPointer(0, start), b.getReadPointer(0, start), sizeof(float) * static_cast<size_t>(count)) == 0;
    };
    // As DualCabIR does: the load from the drive, then the sound. Here they are the same signal.
    const auto run = [&dsp](juce::AudioBuffer<float>& b, int channels, int count, float amount) {
        dsp.excite(b, 0, channels, count);
        dsp.process(b, channels, count, amount);
    };
    auto stereo = input;
    run(stereo, 2, n, 0);
    check(same(stereo, input, 0, n), "zero is bit transparent");
    dsp.reset(); // DualCabIR does not excite a speaker at 0 %
    run(stereo, 2, n, 1);
    check(same(stereo, input, 0, n / 4), "quiet playing stays open");
    check(juce::exactlyEqual(stereo.getMagnitude(1, 0, n), 0.0f), "no channel leakage");
    const float ratio = stereo.getRMSLevel(0, n / 2, n / 2) / input.getRMSLevel(0, n / 2, n / 2);
    std::cout << "steady gain " << juce::Decibels::gainToDecibels(ratio) << " dB\n";
    check(ratio < 0.96f && ratio > 0.65f, "loud note compresses");
    // Also probe below heavy saturation: H2 can have a null as both
    // half-cycles approach the symmetric limits of tanh.
    auto medium = input;
    medium.applyGain(0.5f);
    dsp.reset();
    run(medium, 2, n, 1);
    const double fundamental = line(medium, rate, 200);
    const auto relative = [&](int hz) { return 20 * std::log10(line(medium, rate, hz) / fundamental); };
    std::cout << "0.1 peak H2 " << relative(400) << " H3 " << relative(600) << " DC " << relative(0) - 6.02 << " dBc\n";
    check(relative(400) > -75 && relative(600) > -55 && relative(0) < -65, "even and odd breakup with DC rejection");
    dsp.reset();
    for (int i = 0; i < n;) {
        const int count = std::min(n - i, 1 + i % 127);
        juce::AudioBuffer<float> part(mono.getArrayOfWritePointers(), 1, i, count);
        run(part, 1, count, 1);
        i += count;
    }
    check(same(stereo, mono, 0, n), "mono, reset and variable blocks match");
    auto fade = input;
    run(fade, 2, n, 0);
    check(same(fade, input, rate / 100, n - rate / 100), "automation returns to exact bypass");
    fade.clear();
    fade.setSample(0, 0, 10.0f);
    fade.setSample(1, n / 2, -10.0f);
    run(fade, 2, n, 1);
    bool finite = true;
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) finite &= std::isfinite(fade.getSample(c, i));
    check(finite, "+20 dBFS impulses");
    dsp.reset();
    fade.clear();
    run(fade, 2, n, 1);
    check(juce::exactlyEqual(fade.getMagnitude(0, n), 0.0f), "silence after reset");
    if (rate <= 48000) {
        for (int i = 0; i < n; ++i) {
            fade.setSample(0, i, 0.2f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 9000 * i / rate)));
            fade.setSample(1, i, 0.005f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200 * i / rate)));
        }
        const float before = fade.getRMSLevel(1, n / 2, n / 2);
        run(fade, 2, n, 1);
        check(fade.getRMSLevel(1, n / 2, n / 2) < 0.98f * before, "linked detector attenuates the quiet channel");
        const double fold = 20 * std::log10(line(fade, rate, rate - 27000) / line(fade, rate, 9000));
        std::cout << "9 kHz folded H3 " << fold << " dBc\n";
        check(fold < -55, "2x suppresses folded third harmonic");
    }
}
// A loud note on the left and a quiet tone on the right: the detector is linked and the waveshaper leaves the quiet
// side alone, so the level change of the right channel against 0 % is the load, seen only at the output (11-cab-load).
double loadSeenAtOutput(const buzzrig::CabChannelParams& knobs, int copies = 1) {
    constexpr int rate = 48000, block = 64, n = rate / 2 / block * block;
    double rms[2]{};
    for (int on = 0; on < 2; ++on) {
        buzzrig::DualCabIR cab;
        cab.prepare(rate, block);
        buzzrig::DualCabIR::SlotParams slots;
        for (int i = 0; i < buzzrig::DualCabIR::kNumSlots; ++i) slots[static_cast<size_t>(i)].enabled = false;
        for (int i = 0; i < copies; ++i) {
            cab.loadBuiltinIR(i, 2);
            slots[static_cast<size_t>(i)] = knobs;
        }
        cab.setDynamics(static_cast<float>(on));
        juce::AudioBuffer<float> out(2, n);
        for (int i = 0; i < n; ++i) {
            const auto x = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200 * i / rate));
            out.setSample(0, i, 0.4f * x);
            out.setSample(1, i, 0.001f * x);
        }
        for (int at = 0; at < n; at += block) {
            juce::AudioBuffer<float> part(out.getArrayOfWritePointers(), 2, at, block);
            cab.process(part, slots, true);
        }
        rms[on] = out.getRMSLevel(1, n / 2, n / 2);
    }
    return juce::Decibels::gainToDecibels(rms[1] / rms[0]);
}

void micIndependence() {
    buzzrig::CabChannelParams base;
    const double reference = loadSeenAtOutput(base);
    std::cout << "load at output, default knobs " << reference << " dB\n";
    check(reference < -0.3, "the loud note loads the quiet channel");
    const auto same = [&](const char* name, buzzrig::CabChannelParams knobs, int copies = 1) {
        const double seen = loadSeenAtOutput(knobs, copies);
        std::cout << name << " " << seen << " dB\n";
        check(std::abs(seen - reference) < 0.01, name);
    };
    auto k = base; k.levelDb = -12.0f; same("load ignores Level -12", k);
    k = base; k.levelDb = 6.0f; same("load ignores Level +6", k);
    k = base; k.pan = -0.5f; same("load ignores Pan", k);
    k = base; k.hpfHz = 180.0f; k.lpfHz = 3000.0f; same("load ignores HPF and LPF", k);
    k = base; k.micPos = 1.0f; k.micDist = 1.0f; same("load ignores Position and Distance", k);
    k = base; k.delayMs = 2.5f; same("load ignores Phase delay", k);
    k = base; k.phaseInvert = true; same("load ignores polarity", k);
    same("load ignores six copies", base, 6);
}
constexpr int kRate = 48000, kLength = 48000;

buzzrig::DualCabIR::SlotParams copiesOf(const buzzrig::CabChannelParams& knobs, int copies) {
    buzzrig::DualCabIR::SlotParams slots;
    for (int i = 0; i < buzzrig::DualCabIR::kNumSlots; ++i) {
        slots[static_cast<size_t>(i)] = knobs;
        slots[static_cast<size_t>(i)].enabled = i < copies && knobs.enabled;
    }
    return slots;
}

// Bursts and pauses, so that attack, release and the slow average all move.
juce::AudioBuffer<float> playing() {
    juce::AudioBuffer<float> x(2, kLength);
    for (int i = 0; i < kLength; ++i) {
        const float level = (i / 6000) % 2 == 0 ? 0.4f : 0.02f;
        const auto s = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200 * i / kRate));
        x.setSample(0, i, level * s);
        x.setSample(1, i, 0.3f * level * s);
    }
    return x;
}

struct Cab {
    buzzrig::DualCabIR dsp;
    Cab() {
        dsp.prepare(kRate, 512);
        for (int i = 0; i < buzzrig::DualCabIR::kNumSlots; ++i) dsp.loadBuiltinIR(i, 2);
        dsp.prepare(kRate, 512); // installed, no crossfade
    }
    // In place from `from` to `to`; the load after every block goes to `trace`.
    void run(juce::AudioBuffer<float>& b, const buzzrig::DualCabIR::SlotParams& slots, int from, int to, int block,
             std::vector<float>* trace = nullptr, bool sectionOn = true) {
        for (int at = from; at < to; at += block) {
            juce::AudioBuffer<float> part(b.getArrayOfWritePointers(), 2, at, std::min(block, to - at));
            dsp.process(part, slots, sectionOn);
            if (trace != nullptr) trace->push_back(dsp.dynamicsLoad());
        }
    }
};

bool identical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from = 0, int count = kLength) {
    for (int c = 0; c < 2; ++c)
        if (std::memcmp(a.getReadPointer(c, from), b.getReadPointer(c, from), sizeof(float) * static_cast<size_t>(count)) != 0) return false;
    return true;
}

void loadAndSwitching() {
    using Knobs = buzzrig::CabChannelParams;
    const Knobs knobs;
    const auto trace = [](const buzzrig::DualCabIR::SlotParams& slots) {
        Cab cab;
        cab.dsp.setDynamics(1.0f);
        auto x = playing();
        std::vector<float> out;
        cab.run(x, slots, 0, kLength, 64, &out);
        return out;
    };
    const auto reference = trace(copiesOf(knobs, 1));
    check(*std::max_element(reference.begin(), reference.end()) > 0.3f, "the load moves");
    const auto same = [&](const char* name, const buzzrig::DualCabIR::SlotParams& slots) { check(trace(slots) == reference, name); };
    Knobs k;
    k.levelDb = -12.0f; k.pan = 1.0f; k.hpfHz = 400.0f; k.lpfHz = 2500.0f; k.micPos = 1.0f; k.micDist = 1.0f; k.delayMs = 7.0f;
    same("same load with every knob moved", copiesOf(k, 1));
    same("same load with two copies", copiesOf(knobs, 2));
    same("same load with six copies", copiesOf(knobs, 6));
    auto cancel = copiesOf(knobs, 2);
    cancel[1].phaseInvert = true;
    same("same load when two copies cancel", cancel);
    auto muted = copiesOf(knobs, 2);
    muted[0].mute = muted[1].mute = true;
    same("same load with every slot muted", muted);
    {
        Cab cab;
        cab.dsp.setDynamics(1.0f);
        auto x = playing();
        cab.run(x, cancel, 0, kLength, 64);
        check(x.getMagnitude(0, kLength) < 1.0e-6f, "cancelling copies stay silent under load");
    }

    const auto slots = copiesOf(knobs, 2);
    // 0 % is the effect taken out, to the bit, from the start and after it has been on.
    auto plain = playing();
    { Cab cab; cab.run(plain, slots, 0, kLength, 64); }
    {
        Cab cab;
        cab.dsp.setDynamics(0.0f);
        auto x = playing();
        std::vector<float> loads;
        cab.run(x, slots, 0, kLength, 64, &loads);
        check(identical(x, plain) && *std::max_element(loads.begin(), loads.end()) == 0.0f, "0 % is bit exact and idle");
        cab.dsp.reset();
        cab.dsp.setDynamics(1.0f);
        x = playing();
        cab.run(x, slots, 0, kLength / 2, 64);
        check(!identical(x, plain, 0, kLength / 2), "100 % changes the sound");
        cab.dsp.setDynamics(0.0f);
        cab.run(x, slots, kLength / 2, kLength, 64);
        check(identical(x, plain, kLength / 2 + 1024, kLength / 2 - 1024), "back at 0 % bit exact");
    }
    // reset() and a section switched off and on: the speaker starts again from rest.
    {
        Cab cab;
        cab.dsp.setDynamics(1.0f);
        auto first = playing();
        std::vector<float> loads;
        cab.run(first, slots, 0, kLength, 64, &loads);
        cab.dsp.reset();
        auto again = playing();
        std::vector<float> after;
        cab.run(again, slots, 0, kLength, 64, &after);
        check(identical(first, again) && after == loads, "reset repeats the first run");
        auto off = playing();
        std::vector<float> bypassed;
        cab.run(off, slots, 0, 4096, 64, &bypassed, false);
        check(identical(off, playing()) && *std::max_element(bypassed.begin(), bypassed.end()) == 0.0f, "section off passes, no load");
        after.clear();
        again = playing();
        cab.run(again, slots, 0, kLength, 64, &after);
        check(after == loads, "section on again starts from rest");
        const auto none = copiesOf(knobs, 0);
        for (int i = 0; i < 4; ++i) { again = playing(); cab.run(again, none, 0, kLength, 64); }
        check(identical(again, playing()) && cab.dsp.dynamicsLoad() == 0.0f, "no slot on: input untouched, no load");
        after.clear();
        again = playing();
        cab.run(again, slots, 0, kLength, 64, &after);
        check(after == loads, "slots on again start from rest");
    }
    // Short blocks: the same sound as long ones, and no step when the knob moves.
    const auto switched = [&](int block, float amount) {
        Cab cab;
        auto x = playing();
        for (int part = 0; part < 8; ++part) {
            cab.dsp.setDynamics(part % 2 != 0 ? amount : 0.0f);
            cab.run(x, slots, part * 6000 + 100 * (part != 0), std::min(kLength, (part + 1) * 6000 + 100), block);
        }
        return x;
    };
    const auto step = [](const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
        float worst = 0.0f, before = 0.0f;
        for (int i = 0; i < kLength; ++i) {
            const float d = a.getSample(0, i) - b.getSample(0, i);
            worst = std::max(worst, std::abs(d - before));
            before = d;
        }
        return worst;
    };
    const auto off = switched(64, 0.0f), big = switched(512, 1.0f);
    for (int block : {1, 7, 64}) {
        const auto on = switched(block, 1.0f);
        float differs = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kLength; ++i) differs = std::max(differs, std::abs(on.getSample(c, i) - big.getSample(c, i)));
        Cab steady;
        steady.dsp.setDynamics(1.0f);
        auto held = playing();
        steady.run(held, slots, 0, kLength, block);
        std::cout << "block " << block << ": vs 512 " << differs << ", step switched " << step(on, off) << " held " << step(held, off) << '\n';
        check(differs < 1.0e-5f, "short blocks sound like long ones");
        check(step(on, off) < 1.1f * step(held, off), "no click when Dynamics switches");
    }
}
// The reference scale: more drive is more load, all the way to saturation, and more distortion from the speaker.
void loadScale() {
    std::cout << "peak dBFS -> load, H2 H3 dBc at 100 %\n";
    float before = -1.0f, first = 0.0f, last = 0.0f;
    bool rising = true;
    for (int level = -42; level <= 18; level += 6) {
        buzzrig::CabDynamics dsp;
        const int n = kRate / 2;
        dsp.prepare(kRate, n);
        juce::AudioBuffer<float> x(1, n);
        for (int i = 0; i < n; ++i)
            x.setSample(0, i, juce::Decibels::decibelsToGain(static_cast<float>(level))
                                  * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200 * i / kRate)));
        dsp.excite(x, 0, 1, n);
        const float load = dsp.speakerLoad();
        dsp.process(x, 1, n, 1.0f);
        const double f = line(x, kRate, 200);
        std::cout << level << " " << load << " " << 20 * std::log10(line(x, kRate, 400) / f) << " "
                  << 20 * std::log10(line(x, kRate, 600) / f) << '\n';
        rising = rising && load >= before && load < 1.0f;
        if (level == -42) first = load;
        before = last = load;
    }
    check(rising && juce::exactlyEqual(first, 0.0f) && last > 0.8f, "load rises with the drive up to saturation");
}

// A NAM model of one gain: the same sound at any loudness written into the file.
juce::File gainModel(const juce::String& name, const juce::String& metadata) {
    auto file = juce::File::getCurrentWorkingDirectory().getChildFile(name);
    file.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":1,\"bias\":false},"
                         "\"weights\":[2.0],\"sample_rate\":48000" + metadata + "}");
    return file;
}

struct Played { std::vector<float> loads, sound; };

void set(buzzrig::BuzzRigProcessor& p, const char* id, float value) {
    auto* param = p.getAPVTS().getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

void load(buzzrig::BuzzRigProcessor& p, const juce::File& file, const char* gear) {
    p.loadNamFileAsync(2, file, {}, 0, 0, gear, {}, false);
    for (int i = 0; i < 1000 && p.isNamLoadPending(2); ++i) juce::Thread::sleep(5);
}

Played play(buzzrig::BuzzRigProcessor& p, bool norm, float dynamics, bool cab = true) {
    set(p, buzzrig::param::kAmpNormNam, norm ? 1.0f : 0.0f);
    set(p, buzzrig::param::kCabDynamics, dynamics);
    set(p, buzzrig::param::kCabSecOn, cab ? 1.0f : 0.0f);
    constexpr int block = 256;
    p.prepareToPlay(kRate, block);
    Played out;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> x(2, block);
    for (int at = 0; at < kRate / 2; at += block) {
        for (int i = 0; i < block; ++i)
            for (int c = 0; c < 2; ++c)
                x.setSample(c, i, 0.1f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200 * (at + i) / kRate)));
        p.processBlock(x, midi);
        out.loads.push_back(p.getCabDynamicsLoad());
        out.sound.insert(out.sound.end(), x.getReadPointer(0), x.getReadPointer(0) + block);
    }
    return out;
}

float apart(const Played& a, const Played& b) {
    float worst = 0.0f;
    for (size_t i = 0; i < a.loads.size(); ++i) worst = std::max(worst, std::abs(a.loads[i] - b.loads[i]));
    return worst;
}
float peakLoad(const Played& a) { return *std::max_element(a.loads.begin(), a.loads.end()); }

void sources() {
    const auto loud = gainModel("cab_cal_loud.nam", ",\"metadata\":{\"loudness\":-6.0}");
    const auto quiet = gainModel("cab_cal_quiet.nam", ",\"metadata\":{\"loudness\":-36.0}");
    const auto bare = gainModel("cab_cal_bare.nam", "");
    buzzrig::BuzzRigProcessor p;
    const auto builtIn = play(p, true, 100.0f);
    check(peakLoad(builtIn) > 0.1f, "built-in amp loads the speaker");
    check(apart(builtIn, play(p, false, 100.0f)) == 0.0f, "NORM does nothing to a built-in amp");
    for (const auto& file : {loud, quiet}) {
        load(p, file, "amp");
        const auto on = play(p, true, 100.0f), off = play(p, false, 100.0f);
        float level = 0.0f;
        for (size_t i = 0; i < on.sound.size(); ++i) level = std::max(level, std::abs(on.sound[i] - off.sound[i]));
        std::cout << file.getFileName() << ": load NORM on " << peakLoad(on) << ", off " << peakLoad(off) << '\n';
        check(level > 0.01f, "NORM changes the sound");
        check(peakLoad(on) > 0.05f && apart(on, off) < 1.0e-5f, "NORM does not change the load");
    }
    load(p, bare, "amp");
    const auto raw = play(p, true, 100.0f);
    check(peakLoad(raw) > 0.05f && apart(raw, play(p, false, 100.0f)) == 0.0f, "no loudness: the level of the model as it is");

    load(p, loud, "amp");
    const auto normOff = play(p, false, 100.0f);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    {
        buzzrig::BuzzRigProcessor again;
        again.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        for (int i = 0; i < 1000 && again.isNamLoadPending(2); ++i) juce::Thread::sleep(5);
        check(apart(normOff, play(again, false, 100.0f)) < 1.0e-5f, "a restored project has the same load");
    }

    load(p, loud, "amp-cab");
    const auto captured = play(p, true, 100.0f);
    check(peakLoad(captured) == 0.0f && captured.sound == play(p, true, 0.0f).sound, "Amp+Cab capture: no second speaker");
    p.clearNamSlot(2);
    check(apart(builtIn, play(p, true, 100.0f)) == 0.0f, "cleared slot: the built-in load again");
    set(p, buzzrig::param::kAmpUseNam, 0.0f);
    load(p, loud, "amp-cab");
    check(apart(builtIn, play(p, true, 100.0f)) == 0.0f, "model not in use: the built-in load");
    set(p, buzzrig::param::kAmpUseNam, 1.0f);
    load(p, loud, "amp");
    const auto cabOff = play(p, false, 100.0f, false);
    check(peakLoad(cabOff) == 0.0f && cabOff.sound == play(p, false, 0.0f, false).sound, "CAB off: nothing added");
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    for (int rate : {44100, 48000, 88200, 96000, 192000}) probe(rate);
    micIndependence();
    loadAndSwitching();
    loadScale();
    sources();
    buzzrig::BuzzRigProcessor p;
    const auto id = buzzrig::param::kCabDynamics;
    auto* param = p.getAPVTS().getParameter(id);
    check(param && param->getVersionHint() == 11 && juce::exactlyEqual(param->getValue(), 0.0f), "default off, hint 11");
    if (!param) return 1;
    param->setValueNotifyingHost(0.6f);
    juce::MemoryBlock saved, old;
    p.getStateInformation(saved);
    param->setValueNotifyingHost(0);
    p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(std::abs(param->getValue() - 0.6f) < 0.001f, "restore amount");
    auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    if (!xml || !xml->getChildByAttribute("id", id)) return 1;
    xml->removeChildElement(xml->getChildByAttribute("id", id), true);
    juce::AudioProcessor::copyXmlToBinary(*xml, old);
    p.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    check(juce::exactlyEqual(param->getValue(), 0.0f), "old state clears live amount");
    param->setValueNotifyingHost(1);
    p.setCurrentProgram(1);
    check(juce::exactlyEqual(param->getValue(), 0.0f), "factory preset resets amount");
    return failures ? 1 : 0;
}
