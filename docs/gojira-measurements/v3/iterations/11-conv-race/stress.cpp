// 11-conv-race: DualCabIR alone, IR picks from one thread while another runs process(). Build and run: tsan.sh.
// Picks are paced with sleeps and counted with relaxed atomics only, so the harness adds no happens-before edge
// between the two threads that could hide a race from ThreadSanitizer.
#include "buzzrig/dsp/DualCabIR.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>

namespace {
juce::File writeIr(const juce::File& dir, const juce::String& name, float decay) {
    juce::AudioBuffer<float> b(1, 2048);
    juce::Random r(name.hashCode());
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample(0, i, (i == 0 ? 1.0f : 0.3f * (r.nextFloat() * 2.0f - 1.0f)) * std::exp(-decay * float(i) / 2048.0f));
    const auto f = dir.getChildFile(name);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()); }
    return f;
}
// The plugin's housekeeping timer (absent before the fix).
const auto collect = [](auto& c) {
    if constexpr (requires { c.collectGarbage(); }) c.collectGarbage();
};
} // namespace

int main(int argc, char** argv) {
    const int loads = argc > 1 ? std::atoi(argv[1]) : 1000;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("conv-race-" + juce::Uuid().toString());
    dir.createDirectory();
    const auto irA = writeIr(dir, "a.wav", 6.0f), irB = writeIr(dir, "b.wav", 9.0f);
    int bad = 0;

    for (int block : {64, 512}) {
        buzzrig::DualCabIR cab;
        cab.prepare(48000.0, block);
        std::atomic<bool> stop{false};
        std::atomic<long> blocks{0}, nonFinite{0};
        std::thread audio([&] {
            juce::AudioBuffer<float> buf(2, block);
            buzzrig::CabChannelParams a, b;
            long pos = 0;
            while (!stop.load(std::memory_order_relaxed)) {
                for (int i = 0; i < block; ++i, ++pos) {
                    const float v = 0.2f * std::sin(0.0144f * float(pos % 48000));
                    buf.setSample(0, i, v);
                    buf.setSample(1, i, v);
                }
                cab.process(buf, a, b, true);
                for (int i = 0; i < block; ++i)
                    if (!std::isfinite(buf.getSample(0, i))) nonFinite.fetch_add(1, std::memory_order_relaxed);
                blocks.fetch_add(1, std::memory_order_relaxed);
            }
        });
        std::thread housekeeping([&] {
            while (!stop.load(std::memory_order_relaxed)) {
                collect(cab);
                juce::Thread::sleep(3);
            }
        });
        for (int k = 0; k < loads; ++k) {
            const int slot = k & 1;
            if (k % 4 < 2) cab.loadCustomIR(slot, (k & 4) != 0 ? irA : irB);
            else           cab.loadBuiltinIR(slot, (k / 4) % 4);
            juce::Thread::sleep(1);
        }
        cab.loadCustomIR(0, irA);
        cab.loadBuiltinIR(1, 0);
        juce::Thread::sleep(500);
        stop = true;
        audio.join();
        housekeeping.join();
        const bool won = cab.getSlotInfo(0).filePath == irA.getFullPathName() && cab.getSlotInfo(1).builtinPreset == 0;
        std::printf("block %d: %d loads, %ld blocks, %ld non-finite samples, last pick %s\n",
                    block, loads + 2, blocks.load(), nonFinite.load(), won ? "wins" : "LOST");
        bad += nonFinite.load() != 0 || !won;
    }
    // No audio: a loader per cab (they share the loader queue) against reset() (releaseResources()).
    {
        buzzrig::DualCabIR cab;
        cab.prepare(48000.0, 512);
        std::atomic<int> left{2};
        auto loader = [&](int slot) {
            for (int k = 0; k < loads / 2; ++k) {
                if (k % 2 == 0) cab.loadCustomIR(slot, irA);
                else            cab.loadBuiltinIR(slot, k % 4);
            }
            left.fetch_sub(1, std::memory_order_relaxed);
        };
        std::thread one(loader, 0), two(loader, 1);
        int resets = 0;
        for (; left.load(std::memory_order_relaxed) > 0; ++resets) {
            cab.reset();
            collect(cab);
            juce::Thread::sleep(1);
        }
        one.join();
        two.join();
        std::printf("two loaders: %d loads, %d resets\n", loads / 2 * 2, resets);
    }
    dir.deleteRecursively();
    return bad;
}
