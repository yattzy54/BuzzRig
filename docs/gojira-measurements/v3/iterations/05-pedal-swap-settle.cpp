#include <juce_core/juce_core.h>
#include "buzzrig/dsp/NamAmpEngine.h"
#include <cmath>
#include <cstdio>
#include <vector>
// The model alone, fed with a tone from any phase: largest step after w ms, against the steady one, when a 15 ms fade starts at w.
int main(int argc, char** argv) {
    for (int m = 1; m < argc; ++m) for (double sr : {44100.0, 48000.0, 96000.0}) {
        printf("%-24s %6.0f ", juce::File(argv[m]).getFileNameWithoutExtension().toRawUTF8(), sr);
        double w4[7] = {}; double steady = 0;
        for (int ph = 0; ph < 8; ++ph) {
            buzzrig::NamAmpEngine e; e.prepare(sr, 64); e.loadPedalModel(juce::File(argv[m]));
            // raw model output: fade is undone by going through mix = known ramp
            std::vector<double> x, y; const int N = int(sr * 0.25) / 64 * 64, F = int(sr * 0.015);
            for (int p = 0; p < N; p += 64) { juce::AudioBuffer<float> b(1, 64);
                for (int i = 0; i < 64; ++i) { double v = 0.25 * std::sin(6.283185307179586 * (110.0 * (p + i) / sr + ph / 8.0)); x.push_back(v); b.setSample(0, i, float(v)); }
                e.processPedal(b, 0, 0, false, true); for (int i = 0; i < 64; ++i) y.push_back(b.getSample(0, i)); }
            std::vector<double> wet(N); for (int i = 0; i < N; ++i) { double mix = std::min(1.0, (i + 1.0) / F); wet[i] = x[i] + (y[i] - x[i]) / mix; }
            for (int i = int(sr * 0.15); i < N; ++i) steady = std::max({steady, std::abs(wet[i] - wet[i-1]), std::abs(x[i] - x[i-1])});
            const double ws[7] = {0, 1, 2, 5, 10, 15, 30};
            for (int k = 0; k < 7; ++k) { int s = int(ws[k] * 0.001 * sr); double prev = s ? x[s-1] : 0; if (!s) prev = x[0];
                for (int i = s; i < N; ++i) { double mix = std::min(1.0, (i - s + 1.0) / F), o = x[i] + mix * (wet[i] - x[i]); w4[k] = std::max(w4[k], std::abs(o - prev)); prev = o; } }
        }
        printf("steady %.4f  x1.25 for 0/1/2/5/10/15/30 ms:", steady); for (double v : w4) printf(" %.2f", v / (1.25 * steady)); printf("\n");
    }
}
