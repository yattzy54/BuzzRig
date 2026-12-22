// Feed interleaved stereo float32 through the production PreEq at settled settings.
#include "buzzrig/dsp/PreEq.h"
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc != 11) return 2;
    buzzrig::PreEq eq;
    buzzrig::PreEq::Parameters params;
    for (int i = 0; i < 3; ++i) {
        auto value = [&](int k) { return std::strtof(argv[2 + 3*i + k], nullptr); };
        params.band[i] = {value(0), value(1), value(2)};
    }
    eq.setParameters(params);
    eq.prepare(std::atof(argv[1]));
    float pair[2];
    float* channels[] = {pair, pair + 1};
    while (std::fread(pair, sizeof(pair), 1, stdin)) {
        eq.process(channels, 2, 1);
        if (!std::fwrite(pair, sizeof(pair), 1, stdout)) return 1;
    }
    return std::ferror(stdin) ? 1 : 0;
}
