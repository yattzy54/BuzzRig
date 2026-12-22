#!/bin/sh
# From repo root, pass the same 96 kHz WAV as for --bench.
# Count pairs on the baseline, without the upstream processor delay.
set -eu
d=$(mktemp -d)
echo "Results: $d"
ffmpeg -loglevel error -i "$1" -af 'pan=mono|c0=c0' -ar 96000 -f f32le "$d/input"
git show 4a9392e:src/dsp/SplicePitchEngine.cpp | sed -e '1i\
extern int counts[5];
' -e '/float SplicePitchEngine::corrFull.*{/a\
counts[stride] += (W+stride-1)/stride;
' -e '/float SplicePitchEngine::corrDec.*{/a\
counts[0] += Wd;
' -e '/void SplicePitchEngine::searchJump.*{/a\
counts[3]++;
' -e '/float v = corrFull(pr, endFor(J), Wf, 2)/a\
counts[4] += (Wf+1)/2;
' > "$d/profile.cpp"
cat > "$d/test.cpp" <<'CPP'
#include "buzzrig/dsp/ChugSubVoice.h"
#include <cstdio>

int counts[5];
int main() {
    buzzrig::ChugSubVoice voice;
    voice.prepare(96000, 2);
    float x[511], y[511], z[511];
    const float* in[] = { x, x };
    float* out[] = { y, z };
    for (int i = 0; int n = std::fread(x, sizeof(float), 511, stdin); ++i) {
        for (int& c : counts) c = 0;
        voice.process(in, out, 2, n);
        std::fwrite(y, sizeof(float), n, stdout);
        std::fwrite(z, sizeof(float), n, stdout);
        std::fprintf(stderr, "%d %d %d %d %d %d %d\n", counts[0]+counts[1]+counts[2],
                     i, counts[0], counts[1], counts[2], counts[3], counts[4]);
    }
}
CPP
clang++ -O3 -std=c++20 -Isrc -Isrc/dsp "$d/test.cpp" "$d/profile.cpp" -o "$d/base"
"$d/base" < "$d/input" > "$d/base.raw" 2> "$d/counts"
echo 'pairs block dec full1 full2 searches periodic_full2'
sort -rn "$d/counts" | head
clang++ -O3 -std=c++20 -Isrc "$d/test.cpp" src/dsp/SplicePitchEngine.cpp -o "$d/new"
"$d/new" < "$d/input" > "$d/new.raw" 2>/dev/null
cmp "$d/base.raw" "$d/new.raw"
