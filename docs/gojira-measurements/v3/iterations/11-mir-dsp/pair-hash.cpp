// 11-mir-dsp: hashes of what Cab A + Cab B put out, one line per scenario. Uses only the API that existed before the
// card, so the same file builds against the old and the new DualCabIR (pair-hash.sh) and the two lists are compared.
// "switch ..." lines are the exception: there the pair is meant to differ (On / Off now fades).
#include "buzzrig/dsp/DualCabIR.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using buzzrig::CabChannelParams;
using buzzrig::DualCabIR;

namespace {
juce::File writeIr(const juce::File& dir, const juce::String& name, int channels, int length, double sr, int seed) {
    juce::AudioBuffer<float> b(channels, length);
    juce::Random r(seed);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < length; ++i)
            b.setSample(c, i, (i == 0 ? 0.9f : 0.3f * (r.nextFloat() * 2.0f - 1.0f)) * std::exp(-7.0f * float(i) / float(length)));
    const auto f = dir.getChildFile(name);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, static_cast<unsigned>(channels), 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, length); }
    return f;
}

struct Run {
    DualCabIR cab;
    CabChannelParams a, b;
    juce::Random noise{42};
    juce::uint64 hash = 1469598103934665603ull;
    double sum = 0;
    int channels = 2;

    void render(int samples, const std::function<int()>& blockSize) {
        while (samples > 0) {
            const int n = std::min(samples, blockSize());
            juce::AudioBuffer<float> buf(channels, n);
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n; ++i) buf.setSample(c, i, 0.4f * (noise.nextFloat() * 2.0f - 1.0f));
            cab.process(buf, a, b, true);
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n; ++i) {
                    const float v = buf.getSample(c, i) + 0.0f; // -0 and +0 are the same sound
                    juce::uint32 bits;
                    std::memcpy(&bits, &v, 4);
                    hash = (hash ^ bits) * 1099511628211ull;
                    sum += std::abs(v);
                }
            samples -= n;
        }
    }
    void report(const juce::String& name) const {
        std::printf("%-44s %016llx %.6f\n", name.toRawUTF8(), static_cast<unsigned long long>(hash), sum);
    }
};
} // namespace

int main() {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("pair-hash-" + juce::Uuid().toString());
    dir.createDirectory();
    const auto mono = writeIr(dir, "mono.wav", 1, 9600, 48000.0, 1), stereo = writeIr(dir, "stereo.wav", 2, 24000, 44100.0, 2);

    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {64, 512, 4096, 0, -1}) { // 0 = changing sizes, -1 = longer than prepared
            const int prepared = block > 0 ? block : 512;
            juce::Random sizes(7);
            const auto next = [&]() { return block > 0 ? block : block < 0 ? 1300 : 1 + sizes.nextInt(512); };
            const auto tag = juce::String(static_cast<int>(sr)) + "/" + (block > 0 ? juce::String(block) : block == 0 ? juce::String("var") : juce::String("long")) + " ";
            const int second = static_cast<int>(sr);
            const auto run = [&](const juce::String& name, const std::function<void(Run&)>& before, const std::function<void(Run&)>& after = {}) {
                Run r;
                r.a.pan = -0.18f; r.a.hpfHz = 75.0f; r.a.lpfHz = 11500.0f; r.a.micPos = 0.22f;
                r.b.pan = 0.18f; r.b.hpfHz = 85.0f; r.b.lpfHz = 9800.0f; r.b.micPos = 0.45f; r.b.micDist = 0.25f; r.b.delayMs = 0.35f; r.b.levelDb = -2.5f;
                before(r);
                r.cab.prepare(sr, prepared);
                r.render(second / 3, next);
                if (after) { after(r); r.render(second / 3, next); }
                r.report(tag + name);
            };
            for (int k = 0; k < 4; ++k)
                run("built-in " + juce::String(k) + "+" + juce::String((k + 1) % 4), [k](Run& r) { r.cab.loadBuiltinIR(0, k); r.cab.loadBuiltinIR(1, (k + 1) % 4); });
            run("default", [](Run&) {});
            run("mono input", [](Run& r) { r.channels = 1; });
            run("A only", [](Run& r) { r.b.enabled = false; });
            run("B only", [](Run& r) { r.a.enabled = false; });
            run("both off", [](Run& r) { r.a.enabled = r.b.enabled = false; });
            run("files", [&](Run& r) { r.cab.loadCustomIR(0, mono); r.cab.loadCustomIR(1, stereo); });
            run("knobs move", [](Run&) {}, [](Run& r) {
                r.a.levelDb = -9; r.a.pan = 0.7f; r.a.delayMs = 4.2f; r.a.phaseInvert = true; r.a.hpfHz = 200; r.a.lpfHz = 5000;
                r.b.micPos = 0.9f; r.b.micDist = 0.8f; });
            run("IR swap under sound", [&](Run& r) { r.cab.loadCustomIR(0, mono); }, [&](Run& r) { r.cab.loadCustomIR(0, stereo); r.cab.loadBuiltinIR(1, 3); });
            run("IR after prepare", [](Run&) {}, [&](Run& r) { r.cab.prepare(sr, prepared); r.cab.loadCustomIR(1, stereo); });
            run("reset", [](Run&) {}, [](Run& r) { r.cab.reset(); });
            run("other rate and back", [&](Run& r) { r.cab.loadCustomIR(0, mono); }, [&](Run& r) { r.cab.prepare(32000.0, 256); r.cab.prepare(sr, prepared); });
            run("missing file", [&](Run& r) { r.cab.loadCustomIR(0, dir.getChildFile("none.wav")); });
            run("switch B off", [](Run&) {}, [](Run& r) { r.b.enabled = false; });
        }
    dir.deleteRecursively();
    return 0;
}
