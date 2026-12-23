#include "buzzrig/BuzzRigProcessor.h"
#include <cmath>
#include <cstring>
#include <iostream>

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
    auto stereo = input;
    dsp.process(stereo, 2, n, 0);
    check(same(stereo, input, 0, n), "zero is bit transparent");
    dsp.process(stereo, 2, n, 1);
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
    dsp.process(medium, 2, n, 1);
    const double fundamental = line(medium, rate, 200);
    const auto relative = [&](int hz) { return 20 * std::log10(line(medium, rate, hz) / fundamental); };
    std::cout << "0.1 peak H2 " << relative(400) << " H3 " << relative(600) << " DC " << relative(0) - 6.02 << " dBc\n";
    check(relative(400) > -75 && relative(600) > -55 && relative(0) < -65, "even and odd breakup with DC rejection");
    dsp.reset();
    for (int i = 0; i < n;) {
        const int count = std::min(n - i, 1 + i % 127);
        juce::AudioBuffer<float> part(mono.getArrayOfWritePointers(), 1, i, count);
        dsp.process(part, 1, count, 1);
        i += count;
    }
    check(same(stereo, mono, 0, n), "mono, reset and variable blocks match");
    auto fade = input;
    dsp.process(fade, 2, n, 0);
    check(same(fade, input, rate / 100, n - rate / 100), "automation returns to exact bypass");
    fade.clear();
    fade.setSample(0, 0, 10.0f);
    fade.setSample(1, n / 2, -10.0f);
    dsp.process(fade, 2, n, 1);
    bool finite = true;
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) finite &= std::isfinite(fade.getSample(c, i));
    check(finite, "+20 dBFS impulses");
    dsp.reset();
    fade.clear();
    dsp.process(fade, 2, n, 1);
    check(juce::exactlyEqual(fade.getMagnitude(0, n), 0.0f), "silence after reset");
    if (rate <= 48000) {
        for (int i = 0; i < n; ++i) {
            fade.setSample(0, i, 0.2f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 9000 * i / rate)));
            fade.setSample(1, i, 0.005f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200 * i / rate)));
        }
        const float before = fade.getRMSLevel(1, n / 2, n / 2);
        dsp.process(fade, 2, n, 1);
        check(fade.getRMSLevel(1, n / 2, n / 2) < 0.98f * before, "linked detector attenuates the quiet channel");
        const double fold = 20 * std::log10(line(fade, rate, rate - 27000) / line(fade, rate, 9000));
        std::cout << "9 kHz folded H3 " << fold << " dBc\n";
        check(fold < -55, "2x suppresses folded third harmonic");
    }
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    for (int rate : {44100, 48000, 88200, 96000, 192000}) probe(rate);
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
