// buzzrig_wow_pedal_test — v3 card 10-wow-fix: fast WOW pedal moves in the real BuzzRigProcessor, headless.
//   * pedal_tri150 (0..100 % in 150 ms and back) on a sine: no sample step above the steepest slope of the highest
//     shifted sine and no level dip below -3 dB while the pedal moves, for the parameter, CC1 and CC11, all five modes, blocks 64..8192;
//   * a pedal at rest renders bit-exactly the same at every block size, and the latency does not move with the pedal.
// The host sets the pedal once per block, as REAPER does. Limits: criteria B1 and C of 10-wow-offline.py.
// Exit code 0 = all PASS.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
int gFail = 0, gPass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++gPass : ++gFail;
}

constexpr double kPi = 3.14159265358979323846;
constexpr double kFreq = 200.0;
constexpr float kAmp = 0.12589254f; // -18 dBFS
constexpr float kModeSt[5] = {24.0f, 12.0f, -12.0f, -24.0f, 7.0f};
const char* const kModeName[5] = {"Blade", "Octave", "Fatso", "Sub", "Fifth"};
constexpr double kSweepStart = 0.5, kSweepEnd = 2.75; // s; 15 strokes, so the pedal stays at the toe

enum class Source { Param, Cc1, Cc11, Rest };

float pedalAt(double t) { // 0..1
    if (t < kSweepStart) return 0.0f;
    const double x = std::min(t, kSweepEnd) - kSweepStart, strokes = x / 0.150;
    const double f = strokes - 2.0 * std::floor(strokes / 2.0);
    return static_cast<float>(f < 1.0 ? f : 2.0 - f);
}

struct Rendered { std::vector<float> y; int latencyBefore = 0, latencyAfter = 0; };

// blocks: cycled through; prepared for the longest
Rendered render(double sr, const std::vector<int>& blocks, int mode, Source source, float rest = 0.5f, int channels = 2) {
    const int maxBlock = *std::max_element(blocks.begin(), blocks.end());
    auto proc = std::make_unique<BuzzRigProcessor>();
    auto set = [&](const char* id, float v) {
        auto* p = proc->getAPVTS().getParameter(id);
        p->setValueNotifyingHost(p->convertTo0to1(v));
    };
    proc->setPlayConfigDetails(channels, channels, sr, maxBlock);
    for (const char* id : {P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kOctOn, P::kInputGain, P::kOutputGain})
        set(id, 0.0f);
    set(P::kGateThresh, -96.0f);
    set(P::kSecPitchOn, 1.0f);
    set(P::kWowOn, 1.0f);
    set(P::kWowMode, static_cast<float>(mode));
    set(P::kWowMix, 100.0f);
    set(P::kWowPedal, source == Source::Rest ? rest * 100.0f : 0.0f);
    proc->prepareToPlay(sr, maxBlock);
    proc->performHousekeeping();

    Rendered out;
    out.latencyBefore = proc->getLatencySamples();
    const int total = static_cast<int>(3.0 * sr);
    out.y.resize(static_cast<size_t>(total));
    juce::AudioBuffer<float> buf(channels, maxBlock);
    juce::MidiBuffer midi;
    size_t k = 0;
    for (int pos = 0; pos < total;) {
        const int n = std::min(blocks[k++ % blocks.size()], total - pos);
        const float v = pedalAt(pos / sr);
        midi.clear();
        if (source == Source::Param) set(P::kWowPedal, v * 100.0f);
        else if (source != Source::Rest)
            midi.addEvent(juce::MidiMessage::controllerEvent(1, source == Source::Cc1 ? 1 : 11, juce::roundToInt(v * 127.0f)), 0);
        juce::AudioBuffer<float> b(buf.getArrayOfWritePointers(), channels, n);
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < n; ++i)
                b.setSample(c, i, kAmp * static_cast<float>(std::sin(2.0 * kPi * kFreq * (pos + i) / sr)));
        proc->processBlock(b, midi);
        std::copy(b.getReadPointer(0), b.getReadPointer(0) + n, out.y.begin() + pos);
        pos += n;
        proc->performHousekeeping();
    }
    out.latencyAfter = proc->getLatencySamples();
    return out;
}

void sweep(double sr, const std::vector<int>& blocks, int mode, Source source, const juce::String& name, int channels = 2) {
    const auto r = render(sr, blocks, mode, source, 0.5f, channels);
    const double up = std::pow(2.0, std::max(0.0f, kModeSt[mode]) / 12.0), down = std::pow(2.0, std::min(0.0f, kModeSt[mode]) / 12.0);
    const double slope = kAmp * 2.0 * kPi * kFreq * up / sr;
    const int from = static_cast<int>(0.4 * sr), to = static_cast<int>(2.9 * sr);
    int steps = 0;
    double worst = 0.0;
    bool finite = true;
    for (int i = from; i < to; ++i) {
        const double d = std::abs(static_cast<double>(r.y[static_cast<size_t>(i)]) - r.y[static_cast<size_t>(i - 1)]);
        finite = finite && std::isfinite(d);
        worst = std::max(worst, d);
        steps += d > 1.15 * slope;
    }
    // 5 ms, but at least half a period of the lowest sine: a shorter window sees the wave, not its level
    const int w = static_cast<int>(sr * std::max(0.005, 0.5 / (kFreq * down)));
    double sum = 0.0, low = 1e9;
    for (int i = from; i < to; ++i) {
        const double a = r.y[static_cast<size_t>(i)], b = r.y[static_cast<size_t>(i - w)];
        if (i == from) for (int j = i - w + 1; j <= i; ++j) sum += static_cast<double>(r.y[static_cast<size_t>(j)]) * r.y[static_cast<size_t>(j)];
        else sum += a * a - b * b;
        low = std::min(low, sum / w);
    }
    const double dip = 10.0 * std::log10(std::max(low, 1e-30) / (0.5 * kAmp * kAmp));
    check(finite && steps == 0 && dip >= -3.0, name,
          "steps " + juce::String(steps) + ", max slope x" + juce::String(worst / slope, 2) + ", min level " + juce::String(dip, 2) + " dB");
    check(r.latencyBefore == r.latencyAfter && r.latencyBefore > 0, name + ": latency constant",
          juce::String(r.latencyBefore) + " -> " + juce::String(r.latencyAfter));
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;

    for (int block : {64, 512, 1024, 4096, 8192})
        for (int mode = 0; mode < 5; ++mode)
            sweep(48000.0, {block}, mode, Source::Param, juce::String("pedal_tri150 ") + kModeName[mode] + " block " + juce::String(block));
    for (int block : {512, 4096}) {
        sweep(48000.0, {block}, 1, Source::Cc1, "pedal_tri150 CC1 block " + juce::String(block));
        sweep(48000.0, {block}, 1, Source::Cc11, "pedal_tri150 CC11 block " + juce::String(block));
    }
    for (double sr : {44100.0, 96000.0})
        sweep(sr, {512}, 1, Source::Param, "pedal_tri150 " + juce::String(sr, 0) + " Hz block 512");
    sweep(48000.0, {512, 1, 937, 64, 33, 2048}, 1, Source::Param, "pedal_tri150 variable blocks");
    sweep(48000.0, {512}, 1, Source::Param, "pedal_tri150 mono", 1);

    for (float rest : {0.0f, 0.37f, 1.0f}) {
        const auto ref = render(48000.0, {512}, 1, Source::Rest, rest).y;
        for (const auto& blocks : std::vector<std::vector<int>>{{1}, {64}, {4096}, {512, 1, 937, 64, 33, 2048}})
            check(render(48000.0, blocks, 1, Source::Rest, rest).y == ref,
                  "pedal at rest " + juce::String(rest * 100.0f, 0) + " %: same samples, first block " + juce::String(blocks[0]) + (blocks.size() > 1 ? ", variable" : ""));
    }

    std::cout << gPass << " passed, " << gFail << " failed\n";
    return gFail == 0 ? 0 : 1;
}
