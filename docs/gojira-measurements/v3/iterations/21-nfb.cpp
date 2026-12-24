// 21-nfb: the built-in amp alone, float32 mono from stdin to stdout. Measurement only, not a CMake target: see 21-nfb.py.
// amp CHANNEL(0..3) LAW(new|legacy) BLOCK GAIN PRESENCE DEPTH MASTER
#include <juce_audio_basics/juce_audio_basics.h>

#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using buzzrig::NamAmpEngine;
    if (argc != 8) return 2;
    const int channel = std::atoi(argv[1]), block = std::atoi(argv[3]);
    NamAmpEngine amp;
    if (std::string(argv[2]) == "legacy") {
        amp.setBuzzLaw(NamAmpEngine::BuzzLaw::legacy);
        amp.setLeadLaw(NamAmpEngine::LeadLaw::legacy);
    }
    amp.prepare(48000, block);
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
    for (int i = 0; i < 2 * 48000 / block; ++i) { buf.clear(); run(block); } // the same 2 s of silence as in 11-cln-auhost.mm
    for (;;) {
        const auto n = std::fread(buf.getWritePointer(0), 4, static_cast<size_t>(block), stdin);
        if (n == 0) break;
        run(static_cast<int>(n));
        std::fwrite(buf.getReadPointer(0), 4, n, stdout);
    }
    return std::ferror(stdout) != 0;
}
