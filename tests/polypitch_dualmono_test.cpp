// polypitch_dualmono_test (v3 09-hq-cpu): PolyPitchEngine computes a hop once while both inputs have been
// bit-identical over the whole analysis frame. Two engines in one binary, the shortcut on and off, must give the
// same bits for dual mono, true stereo and every switch between them; the shortcut must engage exactly when the
// frame is dual mono.
#include "dsp/PolyPitchEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using polypitch::EngineParams;
using polypitch::PolyPitchEngine;
using polypitch::QualityMode;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

bool sameBits(const float* a, const float* b, int n) {
    return std::memcmp(a, b, static_cast<size_t>(n) * sizeof(float)) == 0;
}

struct Rng {
    uint32_t s;
    float next() noexcept {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return static_cast<float>(s >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }
};

EngineParams hqParams(QualityMode mode) {
    EngineParams p;
    p.semitones = -5.0f;
    p.formantPreserve = 0.35f;
    p.transientPreserve = 0.88f;
    p.mode = mode;
    return p;
}

std::unique_ptr<PolyPitchEngine> makeEngine(double sr, QualityMode mode, bool shortcut) {
    auto e = std::make_unique<PolyPitchEngine>();
    e->setDualMonoShortcut(shortcut);
    e->prepare(sr, 2, mode);
    e->setParams(hqParams(mode));
    e->reset();
    return e;
}

// 24 segments of a third of the longest frame each: plucked bursts with noise, dual mono unless stated.
void compareRun(double sr, QualityMode mode, int block) {
    const std::string name = "sr " + std::to_string(static_cast<int>(sr)) + " mode "
                             + std::to_string(static_cast<int>(mode)) + " block " + std::to_string(block);
    const int seg = static_cast<int>(sr * 0.12);
    constexpr int kSegments = 24;
    const int total = seg * kSegments;
    std::vector<float> left(static_cast<size_t>(total)), right(static_cast<size_t>(total));
    std::vector<int> channels(kSegments, 2);
    Rng rng{0x2468ace1u};
    for (int i = 0; i < total; ++i) {
        const int s = i / seg;
        const double t = i / sr;
        const float env = (i % (seg * 2 / 3)) < seg / 4 ? 1.0f : 0.25f;
        float a = env * static_cast<float>(0.25 * std::sin(6.283185307 * 82.41 * t) + 0.15 * std::sin(6.283185307 * 196.3 * t)
                                           + 0.08 * std::sin(6.283185307 * 1234.5 * t))
                  + 0.02f * env * rng.next();
        float b = a;
        if (s == 3 && i % seg == seg / 2) b = std::nextafter(a, 2.0f); // one sample, one ulp
        if (s == 7 || s == 8) b = 0.6f * static_cast<float>(std::sin(6.283185307 * 311.1 * t)) + 0.01f * rng.next();
        if (s == 11) a = b = 0.0f;
        if (s == 12) { a = 0.0f; b = -0.0f; }                          // different bits, same value
        if (s == 15) b = a * 0.5f;
        if (s == 18) a = b = 1.0e-41f * rng.next();                     // denormals
        if (s == 20 && i % seg < 16) b = a + 0.3f;
        left[static_cast<size_t>(i)] = a;
        right[static_cast<size_t>(i)] = b;
    }
    channels[5] = 1; // mono calls: ring 1 goes stale
    channels[16] = 1;

    auto fast = makeEngine(sr, mode, true);
    auto full = makeEngine(sr, mode, false);
    std::vector<float> fl(static_cast<size_t>(total)), fr(fl), gl(fl), gr(fl);
    const float shifts[] = {-5, -12, 7, 0, 12, -5};
    Rng blocks{77u};
    int lastStep = -1;
    bool telemetrySame = true;
    for (int pos = 0; pos < total;) {
        const int step = pos / (seg * 3 / 2);
        if (step != lastStep) {
            lastStep = step;
            auto p = hqParams(mode);
            p.semitones = shifts[step % 6];
            p.formantPreserve = step % 5 == 2 ? 0.0f : 0.35f;
            p.mix = step % 7 == 4 ? 0.5f : 1.0f;
            p.chugMode = step % 4 == 3;
            p.stereoLink = step % 6 != 5;
            if (step == 9) p.mode = mode == QualityMode::Ultra ? QualityMode::Tight : QualityMode::Ultra;
            for (auto* e : {fast.get(), full.get()}) {
                e->setParams(p);
                if (step == 11) e->reset();
                if (step == 13) e->prepare(sr, 2, p.mode);
            }
        }
        int n = block > 0 ? block : 1 + static_cast<int>((blocks.next() * 0.5f + 0.5f) * 1500.0f);
        n = std::min(n, (pos / seg + 1) * seg - pos);
        const int ch = channels[static_cast<size_t>(pos / seg)];
        const float* in[2] = {left.data() + pos, right.data() + pos};
        float* outFast[2] = {fl.data() + pos, fr.data() + pos};
        float* outFull[2] = {gl.data() + pos, gr.data() + pos};
        fast->process(in, outFast, ch, n);
        full->process(in, outFull, ch, n);
        float specFast[64], specFull[64];
        fast->copyDisplaySpectrum(specFast, 64);
        full->copyDisplaySpectrum(specFull, 64);
        const float a = fast->getLastTransientActivity(), b = full->getLastTransientActivity();
        telemetrySame = telemetrySame && sameBits(&a, &b, 1) && sameBits(specFast, specFull, 64);
        pos += n;
    }
    check(sameBits(fl.data(), gl.data(), total), name + ": left output differs");
    check(sameBits(fr.data(), gr.data(), total), name + ": right output differs");
    check(telemetrySame, name + ": telemetry differs");
    check(fast->getSharedHopCount() > 0, name + ": the shortcut never engaged");
    check(full->getSharedHopCount() == 0, name + ": the shortcut ran although off");
}

// Every call is exactly one hop, so the hops allowed to share are known: all whose frame excludes `odd`.
void checkBoundary(double sr, QualityMode mode) {
    auto engine = makeEngine(sr, mode, true);
    auto full = makeEngine(sr, mode, false);
    const int hop = (engine->getLatencySamples() + 1) / 4;
    const int frame = (mode == QualityMode::Ultra ? 8192 : 4096) * (sr > 60000.0 ? 2 : 1);
    const int hops = 3 * frame / hop;
    const int odd = frame + 7; // the only sample where the channels differ
    std::vector<float> l(static_cast<size_t>(hop)), r(l), a(l), b(l), c(l), d(l);
    Rng rng{99u};
    int wrong = 0, different = 0;
    for (int h = 0; h < hops; ++h) {
        for (int i = 0; i < hop; ++i) {
            const int pos = h * hop + i;
            l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = 0.3f * rng.next();
            if (pos == odd) r[static_cast<size_t>(i)] += 0.25f;
        }
        const float* in[2] = {l.data(), r.data()};
        float* out[2] = {a.data(), b.data()};
        float* ref[2] = {c.data(), d.data()};
        const auto before = engine->getSharedHopCount();
        engine->process(in, out, 2, hop);
        full->process(in, ref, 2, hop);
        const int end = (h + 1) * hop; // frame = [end - frame, end)
        const bool expected = odd >= end || odd < end - frame;
        if ((engine->getSharedHopCount() - before == 1) != expected) ++wrong;
        if (!sameBits(a.data(), c.data(), hop) || !sameBits(b.data(), d.data(), hop)) ++different;
    }
    const std::string name = "boundary sr " + std::to_string(static_cast<int>(sr)) + " mode "
                             + std::to_string(static_cast<int>(mode));
    check(wrong == 0, name + ": " + std::to_string(wrong) + " hops shared or not shared wrongly");
    check(different == 0, name + ": " + std::to_string(different) + " hops with different output");
}

} // namespace

int main() {
    int runs = 0;
    for (double sr : {48000.0, 96000.0})
        for (auto mode : {QualityMode::Tight, QualityMode::Balanced, QualityMode::Ultra}) {
            compareRun(sr, mode, 64);
            compareRun(sr, mode, 0); // variable block sizes
            checkBoundary(sr, mode);
            runs += 2;
        }
    compareRun(44100.0, QualityMode::Ultra, 4096);
    ++runs;
    std::printf("%s: %d compared runs, 6 boundary runs, %d failures\n", failures == 0 ? "OK" : "FAILED", runs, failures);
    return failures == 0 ? 0 : 1;
}
