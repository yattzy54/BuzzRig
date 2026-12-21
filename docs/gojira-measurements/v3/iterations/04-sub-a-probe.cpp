// Standalone probe, compiled directly against the shared Splice implementation.
#include "dsp/SplicePitchEngine.h"
#ifdef SUB_CANDIDATE
#include "buzzrig/dsp/ChugSubVoice.h"
#endif
#include <chrono>
#include <cstdlib>
#include <new>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <vector>

namespace {
thread_local bool processing = false;
thread_local size_t allocations = 0;
}
void* operator new(size_t size) {
    if (processing) ++allocations;
    if (auto* p = std::malloc(std::max<size_t>(size, 1))) return p;
    throw std::bad_alloc();
}
void* operator new[](size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

int main(int argc, char** argv) {
    if (argc != 7) return 2;
    const double sr = std::stod(argv[1]);
    const int block = std::stoi(argv[2]), channels = std::stoi(argv[3]);
    const double cutoff = std::stod(argv[4]);
    if (block < 1 || channels < 1 || channels > 2) return 2;
    std::ifstream input(argv[5], std::ios::binary | std::ios::ate);
    if (!input) return 2;
    const size_t count = static_cast<size_t>(input.tellg()) / sizeof(float);
    input.seekg(0);
    std::vector<float> raw(count);
    input.read(reinterpret_cast<char*>(raw.data()), count * sizeof(float));
    std::vector<float> in[2], out[2];
    const size_t frames = count / channels;
    for (int c = 0; c < channels; ++c) {
        in[c].resize(frames); out[c].resize(frames);
        for (size_t i = 0; i < frames; ++i) in[c][i] = raw[i * channels + c];
    }
#ifdef SUB_CANDIDATE
    buzzrig::ChugSubVoice voice;
    voice.prepare(sr, channels, cutoff);
#else
    polypitch::SplicePitchEngine voice;
    voice.prepare(sr, channels);
    voice.setSemitones(-12.0f);
    voice.setMix(1.0f);
    voice.reset();
#endif
    std::vector<double> times;
    times.reserve(frames / block + 1);
    for (size_t pos = 0; pos < frames; pos += block) {
        const int n = static_cast<int>(std::min<size_t>(block, frames - pos));
        const float* src[2] = {in[0].data() + pos, channels == 2 ? in[1].data() + pos : nullptr};
        float* dst[2] = {out[0].data() + pos, channels == 2 ? out[1].data() + pos : nullptr};
        const auto start = std::chrono::steady_clock::now();
        processing = true;
        voice.process(src, dst, channels, n);
        processing = false;
        times.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    }
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) {
            if (!std::isfinite(out[c][i])) return 1;
            raw[i * channels + c] = out[c][i];
        }
    std::ofstream output(argv[6], std::ios::binary);
    output.write(reinterpret_cast<const char*>(raw.data()), count * sizeof(float));
    std::sort(times.begin(), times.end());
    double total = 0;
    for (double t : times) total += t;
    std::cout << "latency=" << voice.getLatencySamples() << " total_us=" << total
              << " p99_us=" << times[static_cast<size_t>(0.99 * (times.size()-1))]
              << " max_us=" << times.back() << " new_calls=" << allocations << '\n';
    voice.reset();
    float zeros[2][127] {}, result[2][127] {};
    const float* src[2] = {zeros[0], zeros[1]};
    float* dst[2] = {result[0], result[1]};
    voice.process(src, dst, channels, 127);
    for (int c = 0; c < channels; ++c)
        for (float v : result[c]) if (v != 0.0f) return 1;
    return output && allocations == 0 ? 0 : 2;
}
