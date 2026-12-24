// 16-post-live: CPU of the whole chain (processBlock only) with the six POST-FX devices on, 48 kHz stereo, best of 7 runs of
// 10 s. Built as a temporary target like buzzrig_live_screen_connect_test in the base tree and in the candidate; in the base
// opening a POST-FX device does nothing.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>

using buzzrig::BuzzRigProcessor;
using Device = buzzrig::LiveScreen::Device;
namespace P = buzzrig::param;

static void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

static double once(int block, Device device) {
    BuzzRigProcessor p;
    for (auto* id : {P::kPostFxSecOn, P::kSfreezeOn, P::kSfreezeHold, P::kTremOn, P::kDlyOn, P::kRdlOn, P::kRevOn, P::kShimmerOn}) set(p, id, 1.0f);
    p.setRateAndBufferSizeDetails(48000.0, block);
    p.prepareToPlay(48000.0, block);
    p.performHousekeeping();
    p.liveScreen().select(device);
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    double total = 0.0;
    for (int pos = 0, k = 0; pos < 480000; pos += block, ++k) {
        for (int i = 0; i < block; ++i) {
            const double t = (pos + i) / 48000.0, e = std::fmod(t, 0.25);
            const auto x = static_cast<float>(0.2 * std::exp(-e * 9.0) * std::sin(517.0 * t));
            buf.setSample(0, i, x);
            buf.setSample(1, i, x);
        }
        const auto a = std::chrono::steady_clock::now();
        p.processBlock(buf, midi);
        total += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
        if (k % (2048 / block) == 0)
            p.liveScreen().read(juce::Time::getMillisecondCounter() + 100, [](const buzzrig::LiveScreen::Frame&) {});
    }
    return total / 10.0 * 100.0;
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    static constexpr std::array devices{Device::none, Device::chordHold, Device::tremolo, Device::delay, Device::reverseDelay, Device::reverb, Device::shimmer};
    static constexpr std::array names{"closed", "chordhold", "tremolo", "delay", "reversedelay", "reverb", "shimmer"};
    for (const int block : {64, 512}) {
        std::array<double, devices.size()> best{};
        best.fill(1.0e9);
        for (int repeat = 0; repeat < 7; ++repeat) // one after another, so that a slow moment hits all of them
            for (std::size_t d = 0; d < devices.size(); ++d) best[d] = std::min(best[d], once(block, devices[d]));
        for (std::size_t d = 0; d < devices.size(); ++d) std::printf("block %d %s: %.4f %% of real time\n", block, names[d], best[d]);
    }
}
