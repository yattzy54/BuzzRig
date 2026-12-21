#include "buzzrig/dsp/KeyGate.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>

using buzzrig::KeyGate;

static void check(bool result, const char* message) {
    if (!result) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static float db(float gain) { return 20.0f * std::log10(gain); }

static void measure(double sr) {
    KeyGate gate;
    KeyGate::Parameters p;
    gate.prepare(sr);
    gate.setParameters(p);
    gate.reset();
    const float floor = gate.detect(0, 0);
    check(std::abs(db(floor) - p.rangeDb) <= 1, "range");
    int t10 = -1, t90 = -1;
    for (int i = 0; i < sr / 100; ++i) {
        const float k = i % 2 ? 0.1f : -0.1f;
        const float g = gate.detect(k, -k);
        if (t10 < 0 && g >= floor + .1f * (1 - floor)) t10 = i;
        if (t90 < 0 && g >= floor + .9f * (1 - floor)) t90 = i;
    }
    const double attack = 1000 * (t90 - t10) / sr;
    check(attack >= .2 && attack <= .5, "attack");
    // Alternating key leaves negligible DC in the detector. Measure from
    // the last above-threshold sample, then look for the first gain decrease.
    int hold = 0;
    while (gate.detect(0, 0) > .99999f && hold < sr) ++hold;
    const double holdMs = 1000 * hold / sr;
    check(std::abs(holdMs - p.holdMs) <= 1, "hold");
    int release = 0;
    while (gate.detect(0, 0) > floor + 1e-6f && release < sr) ++release;
    check(std::abs(1000 * release / sr - p.releaseMs) <= 1, "release");

    // Thresholds measured using a constant-amplitude alternating key.
    auto reachesOpen = [&](float level, bool fromOpen) {
        gate.reset();
        if (fromOpen) for (int i = 0; i < sr / 20; ++i) gate.detect(i % 2 ? .1f : -.1f, 0);
        float g = 0;
        const float amp = std::pow(10.0f, level / 20);
        for (int i = 0; i < sr / 10; ++i) g = gate.detect(i % 2 ? amp : -amp, 0);
        return g > .99f;
    };
    auto threshold = [&](bool fromOpen) {
        float lo = -60, hi = -25;
        for (int i = 0; i < 16; ++i) {
            float mid = (lo + hi) / 2;
            if (reachesOpen(mid, fromOpen)) hi = mid; else lo = mid;
        }
        return hi;
    };
    const float up = threshold(false), down = threshold(true);
    check(std::abs(up - p.thresholdDb) < .1f && up - down >= 4 && up - down <= 5, "hysteresis");
    std::printf("sr=%.0f attack=%.4f ms hold=%.4f ms release=%.4f ms up=%.3f down=%.3f range=%.3f dB\n",
                sr, attack, holdMs, 1000 * release / sr, up, down, db(floor));

    for (float cutoff : {55.0f, 120.0f, 400.0f}) {
        p.hpfHz = cutoff;
        gate.setParameters(p);
        gate.reset();
        // Binary search the input amplitude required to open at cutoff.
        float lo = -60, hi = -25;
        for (int iteration = 0; iteration < 16; ++iteration) {
            gate.reset();
            float mid = (lo + hi) / 2, maxGain = 0;
            for (int i = 0; i < sr / 2; ++i) {
                const float k = std::pow(10.f, mid / 20) * std::sin(2 * std::numbers::pi * cutoff * i / sr);
                float gain = gate.detect(0, k);
                if (i > sr / 4) maxGain = std::max(maxGain, gain);
            }
            if (maxGain > .99f) hi = mid; else lo = mid;
        }
        check(std::abs(hi - p.thresholdDb - 3.01f) < .15f, "detector cutoff -3 dB");
        std::printf("  HPF %.0f Hz opening %.3f dBFS (%.3f dB shift)\n", cutoff, hi, hi - p.thresholdDb);
    }
    p.hpfHz = 120;
    gate.setParameters(p);
    gate.reset();
    for (float hz : {51.913f, 55.f, 61.735f}) {
        gate.reset();
        float minGain = 1;
        for (int i = 0; i < sr / 2; ++i) {
            float key = .0316228f * std::sin(2 * std::numbers::pi * hz * i / sr);
            float g = gate.detect(key, -key);
            if (i > sr / 10) minGain = std::min(minGain, g);
        }
        check(minGain > .999f, "low note sustain -30 dBFS");
        std::printf("  low %.3f Hz sustain min %.6f\n", hz, minGain);
    }
    p.bypass = true;
    gate.setParameters(p);
    for (int i = 0; i < sr / 10; ++i) gate.detect(0, 0);
    check(gate.detect(0, 0) == 1, "bypass unity");
    p.bypass = false;
    gate.setParameters(p);
    for (int i = 0; i < sr / 10; ++i) gate.detect(0, 0);
    check(std::abs(db(gate.detect(0, 0)) + 60) < .01f, "return from bypass on silent key");
    check(KeyGate::latencySamples() == 0, "latency");
}

// Optional raw float32 mono files produced from the same Main and Key inputs
// used for the processor baseline. The test writes the candidate Main output.
static void render(const char* mainPath, const char* keyPath, const char* outPath) {
    std::ifstream main(mainPath, std::ios::binary), key(keyPath, std::ios::binary);
    std::ofstream out(outPath, std::ios::binary);
    check(main.good() && key.good() && out.good(), "render files");
    KeyGate gate;
    gate.prepare(48000);
    float x, k;
    while (main.read(reinterpret_cast<char*>(&x), sizeof(x))) {
        check(bool(key.read(reinterpret_cast<char*>(&k), sizeof(k))), "key length");
        float y = KeyGate::applyGain(x, gate.detect(k, k));
        check(std::isfinite(y), "finite output");
        out.write(reinterpret_cast<char*>(&y), sizeof(y));
    }
}

int main(int argc, char** argv) {
    if (argc == 4) { render(argv[1], argv[2], argv[3]); return 0; }
    for (double sr : {44100., 48000., 96000.}) measure(sr);
    // With a static snapshot the sample stream is independent of host block
    // grouping. Swapping the two independently filtered key channels is exact.
    KeyGate first, second;
    first.prepare(48000);
    second.prepare(48000);
    KeyGate::Parameters snapshot;
    for (int i = 0; i < 48000; ++i) {
        if (i % 64 == 0) first.setParameters(snapshot);
        if (i % 1024 == 0) second.setParameters(snapshot);
        const float left = .1f * std::sin(i * .02f);
        const float right = i % 900 < 100 ? .02f : 0.0f;
        check(first.detect(left, right) == second.detect(right, left), "block size and stereo permutation");
    }
    KeyGate gate;
    gate.prepare(48000);
    const auto start = std::chrono::steady_clock::now();
    float sum = 0;
    for (int i = 0; i < 4800000; ++i) {
        if (i % 512 == 0) {
            KeyGate::Parameters p;
            p.hpfHz = 20 + i % 380;
            p.thresholdDb = -80 + i % 80;
            p.holdMs = i % 101;
            p.releaseMs = 5 + i % 496;
            p.rangeDb = -90 + i % 81;
            p.bypass = i % 1024 == 0;
            gate.setParameters(p);
        }
        const float key = i % 600 < 300 ? .1f : 0;
        const float g = gate.detect(key, -key);
        check(g >= 0 && g <= 1 && std::isfinite(g), "automation gain bounds");
        sum += KeyGate::applyGain(.1f, g);
    }
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("automation 100s: %.3f s CPU wall, %.3f%% realtime, checksum %.4f\n", elapsed, elapsed, sum);
}
