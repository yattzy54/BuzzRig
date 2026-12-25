// buzzrig_transpose_parity_test — stage 09: satellite output == BuzzRig Transpose stage (everything else off),
// bit for bit up to the constant delay of the DRIVE chain, Live and HQ, several block sizes, including a Live<->HQ switch. Optional argv[1] = DI WAV.
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/TransposeSatelliteProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::satellite::TransposeSatelliteProcessor;
namespace P = buzzrig::param;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { std::cout << "missing parameter " << id << "\n"; ++g_fail; return; }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
// Same set as buzzrig_render --all-off.
static void allOff(juce::AudioProcessorValueTreeState& a) {
    const std::pair<const char*, double> offs[] = {
        {P::kSecPreFxOn, 0}, {P::kSecPitchOn, 0}, {P::kSecDriveOn, 0}, {P::kSecModOn, 0}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0},
        {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
        {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
    };
    for (const auto& [id, v] : offs) setPlain(a, id, v);
}
static void prepare(juce::AudioProcessor& p, double sr, int block) {
    p.setPlayConfigDetails(2, 2, sr, block);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block);
}

static juce::AudioBuffer<float> makeInput(double sr) {
    const int n = static_cast<int>(sr * 3.0);
    juce::AudioBuffer<float> b(2, n);
    b.clear();
    const double notes[] = {61.74, 55.0, 82.41, 110.0, 146.83};
    for (int k = 0; k < 5; ++k)
        for (int i = 0, start = static_cast<int>(sr * (0.1 + 0.55 * k)); i < static_cast<int>(sr * 0.5) && start + i < n; ++i) {
            const double t = i / sr, env = std::exp(-t * 7.0) * std::min(1.0, i / (0.002 * sr));
            double v = 0;
            for (int h = 1; h <= 6; ++h) v += std::sin(2.0 * juce::MathConstants<double>::pi * notes[k] * h * t) / h;
            for (int c = 0; c < 2; ++c) b.setSample(c, start + i, static_cast<float>(0.2 * env * v));
        }
    return b;
}

struct Result { int diff = 0; double maxAbs = 0, energy = 0; };

// switchQuality: toggle Live/HQ every 0.7 s (at a block boundary) in both processors.
static Result compare(const juce::AudioBuffer<float>& in, double sr, int block, int st, bool hq, bool switchQuality) {
    BuzzRigProcessor bz;
    TransposeSatelliteProcessor sat;
    auto& a = bz.getAPVTS();
    auto& s = sat.getValueTreeState();
    allOff(a);
    setPlain(a, P::kTranspose, st);
    setPlain(a, P::kPitchHq, hq);
    setPlain(s, "semitones", st);
    setPlain(s, "quality", hq);
    prepare(bz, sr, block);
    prepare(sat, sr, block);
    Result r;
    juce::MidiBuffer midi;
    constexpr int late = BuzzRigProcessor::kDriveLatency; // the chain stands behind Transpose, also with every pedal off
    std::vector<float> want[2] = {std::vector<float>(late, 0.0f), std::vector<float>(late, 0.0f)};
    const int period = static_cast<int>(sr * 0.7);
    bool cur = hq;
    for (int pos = 0; pos < in.getNumSamples(); pos += block) {
        const int n = std::min(block, in.getNumSamples() - pos);
        if (switchQuality) {
            const bool want = hq != (((pos / period) & 1) != 0);
            if (want != cur) { cur = want; setPlain(a, P::kPitchHq, cur); setPlain(s, "quality", cur); }
        }
        juce::AudioBuffer<float> x(2, n), y(2, n);
        for (int c = 0; c < 2; ++c) { x.copyFrom(c, 0, in, c, pos, n); y.copyFrom(c, 0, in, c, pos, n); }
        bz.processBlock(x, midi);
        sat.processBlock(y, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) {
                want[c].push_back(y.getSample(c, i));
                const float u = x.getSample(c, i), v = want[c][static_cast<size_t>(pos + i)];
                if (u != v) { ++r.diff; r.maxAbs = std::max(r.maxAbs, std::abs(static_cast<double>(u) - v)); }
                r.energy += static_cast<double>(u) * u;
            }
    }
    return r;
}

static void series(const juce::AudioBuffer<float>& in, double sr, const std::string& tag) {
    for (const bool hq : {false, true})
        for (const int st : {-12, -4, -2, 0, 5, 12})
            for (const int block : {32, 64, 512, 2048}) {
                const auto r = compare(in, sr, block, st, hq, false);
                check(r.diff == 0 && r.energy > 1.0, tag + (hq ? " HQ " : " Live ") + std::to_string(st) + " st, block "
                          + std::to_string(block), "diff " + std::to_string(r.diff) + " max " + std::to_string(r.maxAbs));
            }
    for (const int block : {64, 512}) {
        const auto r = compare(in, sr, block, -4, false, true);
        check(r.diff == 0 && r.energy > 1.0, tag + " Live<->HQ switching, -4 st, block " + std::to_string(block),
              "diff " + std::to_string(r.diff) + " max " + std::to_string(r.maxAbs));
    }
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    series(makeInput(48000.0), 48000.0, "synth 48k");
    series(makeInput(44100.0), 44100.0, "synth 44.1k");
    series(makeInput(96000.0), 96000.0, "synth 96k");
    if (argc > 1) {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(juce::File(argv[1])));
        if (!r) { std::cout << "cannot read " << argv[1] << "\n"; return 2; }
        const int n = std::min<int>(static_cast<int>(r->lengthInSamples), static_cast<int>(r->sampleRate * 10));
        juce::AudioBuffer<float> raw(static_cast<int>(r->numChannels), n), in(2, n);
        r->read(&raw, 0, n, 0, true, true);
        in.copyFrom(0, 0, raw, 0, 0, n);
        in.copyFrom(1, 0, raw, 0, 0, n);
        series(in, r->sampleRate, "DI");
    }
    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
