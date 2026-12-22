// 11-mir-dsp: six slots of DualCabIR under ThreadSanitizer. process() with On / Mute / Solo changing, a loader thread per
// slot pair (files, built-in IRs, clear, a restored missing file), housekeeping. Build and run:
//   sh ../11-conv-race/tsan.sh <build dir> 300 "" "$PWD/stress.cpp"
#include "buzzrig/dsp/DualCabIR.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

using buzzrig::DualCabIR;

int main(int argc, char** argv) {
    const int loads = argc > 1 ? std::atoi(argv[1]) : 300;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("mir-stress-" + juce::Uuid().toString());
    dir.createDirectory();
    std::vector<juce::File> irs;
    for (int k = 0; k < 3; ++k) {
        juce::AudioBuffer<float> b(1, 2048);
        juce::Random r(k);
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample(0, i, (i == 0 ? 1.0f : 0.3f * (r.nextFloat() * 2.0f - 1.0f)) * std::exp(-7.0f * float(i) / 2048.0f));
        irs.push_back(dir.getChildFile(juce::String(k) + ".wav"));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os(irs.back().createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), 48000.0, 1, 24, {}, 0));
        if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()); }
    }
    int bad = 0;
    for (int block : {64, 512}) {
        DualCabIR cab;
        cab.prepare(48000.0, block);
        std::atomic<bool> stop{false};
        std::atomic<long> blocks{0}, nonFinite{0};
        std::thread audio([&] {
            juce::AudioBuffer<float> buf(2, block);
            DualCabIR::SlotParams p;
            juce::Random rnd(1);
            while (!stop.load(std::memory_order_relaxed)) {
                if (rnd.nextInt(8) == 0) {
                    auto& s = p[static_cast<size_t>(rnd.nextInt(DualCabIR::kNumSlots))];
                    bool* what[] = {&s.enabled, &s.mute, &s.solo};
                    bool& b = *what[rnd.nextInt(3)];
                    b = !b;
                }
                for (int i = 0; i < block; ++i)
                    for (int c = 0; c < 2; ++c) buf.setSample(c, i, 0.2f * (rnd.nextFloat() * 2.0f - 1.0f));
                cab.process(buf, p, true);
                for (int i = 0; i < block; ++i)
                    if (!std::isfinite(buf.getSample(0, i))) nonFinite.fetch_add(1, std::memory_order_relaxed);
                blocks.fetch_add(1, std::memory_order_relaxed);
            }
        });
        std::thread housekeeping([&] {
            while (!stop.load(std::memory_order_relaxed)) {
                cab.collectGarbage();
                juce::Thread::sleep(3);
            }
        });
        std::vector<std::thread> loaders;
        for (int t = 0; t < 3; ++t)
            loaders.emplace_back([&, t] {
                for (int k = 0; k < loads; ++k) {
                    const int slot = t + 3 * (k & 1);
                    switch (k % 6) {
                        case 3: cab.loadBuiltinIR(slot, k % 4); break;
                        case 4: cab.clearCustomIR(slot); break;
                        case 5: cab.completeRequest(cab.requestCustomIR(slot, dir.getChildFile("gone.wav"), {}, 0, 0, true)); break;
                        default: cab.loadCustomIR(slot, irs[static_cast<size_t>(k % 3)]);
                    }
                    cab.getSlotInfo(slot);
                    juce::Thread::sleep(1);
                }
                for (int slot : {t, t + 3}) cab.loadCustomIR(slot, irs[static_cast<size_t>(t)]);
            });
        for (auto& t : loaders) t.join();
        juce::Thread::sleep(300);
        stop = true;
        audio.join();
        housekeeping.join();
        bool won = true;
        for (int i = 0; i < DualCabIR::kNumSlots; ++i) {
            const auto info = cab.getSlotInfo(i);
            won = won && !info.isEmpty && info.filePath == irs[static_cast<size_t>(i % 3)].getFullPathName();
        }
        std::printf("block %d: %d loads, %ld blocks, %ld non-finite samples, last picks %s\n", block, 3 * loads + 6,
                    blocks.load(), nonFinite.load(), won ? "win" : "LOST");
        bad += nonFinite.load() != 0 || !won;
    }
    dir.deleteRecursively();
    return bad;
}
