// 16-creative-live: CPU of the whole chain (processBlock only) with the five CREATIVE devices on, 48 kHz stereo, best of 7
// runs of 10 s. Built as a temporary target like buzzrig_live_screen_connect_test, in the base tree and, with
// -DHAS_LIVE, in the candidate.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <chrono>
#include <cmath>
#include <cstdio>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

static void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

static double cost(int block, int device) {
    double best = 1.0e9;
    for (int repeat = 0; repeat < 7; ++repeat) {
        BuzzRigProcessor p;
        for (auto* id : {P::kTgOn, P::kCrushOn, P::kCloudOn}) set(p, id, 1.0f);
        set(p, P::kGlitchBypass, 0.0f);
        set(p, P::kRadioBypass, 0.0f);
        p.setRateAndBufferSizeDetails(48000.0, block);
        p.prepareToPlay(48000.0, block);
        p.performHousekeeping();
#if defined(HAS_LIVE)
        p.liveScreen().select(static_cast<buzzrig::LiveScreen::Device>(device));
#else
        juce::ignoreUnused(device);
#endif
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
#if defined(HAS_LIVE)
            if (k % (2048 / block) == 0)
                p.liveScreen().read(juce::Time::getMillisecondCounter() + 100, [](const buzzrig::LiveScreen::Frame&) {});
#endif
        }
        best = std::min(best, total);
    }
    return best / 10.0 * 100.0;
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
#if defined(HAS_LIVE)
    const int devices = 6;
#else
    const int devices = 1;
#endif
    static const char* const names[] = {"closed", "trancegate", "glitch", "bitcrusher", "radio", "graincloud"};
    for (const int block : {64, 512})
        for (int d = 0; d < devices; ++d) std::printf("block %d %s: %.4f %% of real time\n", block, names[d], cost(block, d));
}
