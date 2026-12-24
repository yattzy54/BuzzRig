// 11-amp-voices: time of the built-in amp in process(), stereo, Gain 8. Built and run by 11-amp-voices-cpu.py.
// Prints rate, block, channel, law, median and p99 of the load in % of the block time.
#include "NamAmpEngine.h"

#include <chrono>
#include <cmath>
#include <cstdio>

int main() {
    using Engine = buzzrig::NamAmpEngine;
    for (const double sr : {48000.0, 96000.0})
        for (const int block : {64, 512})
            for (int channel = 0; channel < 4; ++channel)
                for (int fresh = 0; fresh < 2; ++fresh) {
#ifdef HAS_LAWS
                    if (fresh == 1 && channel < 2) continue;
#else
                    if (fresh == 1) continue;
#endif
                    Engine e;
#ifdef HAS_LAWS
                    e.setBuzzLaw(fresh ? Engine::BuzzLaw::mzero : Engine::BuzzLaw::legacy);
                    e.setLeadLaw(fresh ? Engine::LeadLaw::singing : Engine::LeadLaw::legacy);
#endif
                    e.prepare(sr, block);
                    buzzrig::AmpChannelParams p;
                    p.gain = 8.0f;
                    juce::AudioBuffer<float> b(2, block);
                    std::vector<double> t;
                    long pos = 0;
                    for (int k = 0; k < static_cast<int>(6.0 * sr) / block; ++k) {
                        for (int i = 0; i < block; ++i, ++pos)
                            for (int c = 0; c < 2; ++c)
                                b.setSample(c, i, static_cast<float>(0.2 * std::sin(0.0144 * static_cast<double>(pos)) + 0.05 * std::sin(0.131 * static_cast<double>(pos))));
                        const auto from = std::chrono::steady_clock::now();
                        e.process(b, channel, p, true);
                        t.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count() * sr / block * 100.0);
                    }
                    std::sort(t.begin(), t.end());
                    std::printf("%.0f\t%d\t%d\t%s\t%.3f\t%.3f\n", sr, block, channel, fresh ? "new" : "old", t[t.size() / 2], t[t.size() * 99 / 100]);
                }
}
