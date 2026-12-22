// Feed interleaved stereo float32 on stdin. Write both output channels per block.
#include "buzzrig/dsp/ChugSubVoice.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

int main(int argc, char** argv) {
    if (argc != 3) return 1;
    const int sr = std::atoi(argv[1]);
    const bool sub = std::string_view(argv[2]) == "sub";
    const bool pedal = std::string_view(argv[2]) == "pedal";
    const int block = pedal ? 64 : 511;
    const int halfCycle = sr * 150 / 1000;
    polypitch::SplicePitchEngine pitch;
    buzzrig::ChugSubVoice voice;
    if (sub) {
        voice.prepare(sr, 2);
    } else {
        pitch.prepare(sr, 2);
        pitch.setSemitones(std::atoi(argv[2]));
        pitch.setMix(1.0f);
        pitch.reset();
    }

    float stereo[1022], left[511], right[511];
    int pos = 0;
    while (int n = std::fread(stereo, 2 * sizeof(float), block, stdin)) {
        for (int i = 0; i < n; ++i) {
            left[i] = stereo[2*i];
            right[i] = stereo[2*i+1];
        }
        float* audio[] = { left, right };
        if (sub) {
            voice.process(audio, audio, 2, n);
        } else {
            if (pedal) {
                const int t = pos % (2 * halfCycle);
                pitch.setSemitones(12.0f * std::min(t, 2 * halfCycle - t) / halfCycle);
            }
            pitch.process(audio, audio, 2, n);
        }
        for (auto channel : audio)
            if (std::fwrite(channel, sizeof(float), n, stdout) != static_cast<size_t>(n)) return 2;
        pos += n;
    }
    return pos == 0 || std::ferror(stdin) || std::fflush(stdout);
}
