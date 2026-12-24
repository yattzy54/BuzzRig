// 21-presence-shape: the built-in amp alone, float32 mono from stdin to stdout. Measurement only, not a CMake target:
// 21-presence-shape.py links it like buzzrig_nam_probe.
// amp CHANNEL(0..3) new BLOCK GAIN PRESENCE DEPTH MASTER RATE            render
// amp CHANNEL cpu BLOCK GAIN PRESENCE DEPTH MASTER RATE                  ns per sample, best of 7 passes over 20 s
#include <juce_audio_basics/juce_audio_basics.h>

#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

int main(int argc, char** argv) {
    if (argc != 9) return 2;
    const int channel = std::atoi(argv[1]), block = std::atoi(argv[3]), rate = std::atoi(argv[8]);
    buzzrig::NamAmpEngine amp;
    amp.prepare(rate, block);
    buzzrig::AmpChannelParams p;
    p.gain = std::strtof(argv[4], nullptr);
    p.presence = std::strtof(argv[5], nullptr);
    p.depth = std::strtof(argv[6], nullptr);
    p.master = std::strtof(argv[7], nullptr);
    p.useNam = false;
    juce::AudioBuffer<float> buf(2, block);
    const auto run = [&](int n) {
        juce::AudioBuffer<float> part(buf.getArrayOfWritePointers(), 2, n);
        part.copyFrom(1, 0, part, 0, 0, n);
        amp.process(part, channel, p, false);
    };
    for (int i = 0; i < 2 * rate / block; ++i) { buf.clear(); run(block); }
    if (std::string(argv[2]) == "cpu") {
        double best = 1e9;
        const int blocks = 20 * rate / block;
        for (int pass = 0; pass < 7; ++pass) {
            const auto start = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b) {
                for (int i = 0; i < block; ++i) buf.setSample(0, i, 0.2f * static_cast<float>((i * 37 + b * 11) % 200 - 100) * 0.01f);
                run(block);
            }
            best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / (double(blocks) * block));
        }
        std::printf("%.2f\n", best);
        return 0;
    }
    for (;;) {
        const auto n = std::fread(buf.getWritePointer(0), 4, static_cast<size_t>(block), stdin);
        if (n == 0) break;
        run(static_cast<int>(n));
        std::fwrite(buf.getReadPointer(0), 4, n, stdout);
    }
    return std::ferror(stdout) != 0;
}
