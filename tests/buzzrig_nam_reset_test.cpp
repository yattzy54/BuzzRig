// buzzrig_nam_reset_test — regression test for v3 card 05-nam-reset: NamAmpEngine::reset() must return the NAM core and its
// stream resamplers to the state of a freshly loaded engine. Self-contained: writes small Linear .nam models (direct and FFT
// convolution) into a temp folder, so no user model is needed. Exit code 0 = all checks pass.
#include <juce_core/juce_core.h>

#include "buzzrig/dsp/NamAmpEngine.h"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using buzzrig::AmpChannelParams;
using buzzrig::NamAmpEngine;

namespace {

int gFail = 0, gRun = 0;
void check(bool ok, const std::string& what) {
    ++gRun;
    if (!ok) { ++gFail; std::cout << "FAIL  " << what << "\n"; }
}

// Deterministic pseudo-random decaying impulse response, so every tap carries history that a stale core would leak.
juce::File writeLinearModel(const juce::File& dir, int taps, double modelRate) {
    juce::String w;
    uint32_t s = 12345u;
    for (int i = 0; i < taps; ++i) {
        s = s * 1664525u + 1013904223u;
        const double r = (static_cast<double>(s >> 8) / 16777216.0 - 0.5) * 2.0;
        w += (i ? "," : "") + juce::String(r * 0.15 * std::exp(-4.0 * i / taps), 8);
    }
    const auto f = dir.getChildFile("lin" + juce::String(taps) + ".nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":" + juce::String(taps) +
                      ",\"bias\":false},\"weights\":[" + w + "],\"sample_rate\":" + juce::String(modelRate, 1) + "}");
    return f;
}

// Tiny LSTM (1 layer, 1 input, `hidden` units): not an arbitrary-rate model, so at 44.1/96 kHz the engine runs its stream
// resamplers around the core, and the cell state is real recurrent history (Reset only pre-warms it with zeros).
juce::File writeLstmModel(const juce::File& dir, int hidden, double modelRate) {
    const int in = 1;
    const int count = 4 * hidden * (in + hidden) + 4 * hidden + hidden + hidden + hidden + 1;
    juce::String w;
    uint32_t s = 4242u;
    for (int i = 0; i < count; ++i) {
        s = s * 1664525u + 1013904223u;
        const double r = (static_cast<double>(s >> 8) / 16777216.0 - 0.5) * 2.0;
        w += (i ? "," : "") + juce::String(r * 0.15, 8);
    }
    const auto f = dir.getChildFile("lstm" + juce::String(hidden) + ".nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"LSTM\",\"config\":{\"num_layers\":1,\"input_size\":1,\"hidden_size\":" +
                      juce::String(hidden) + "},\"weights\":[" + w + "],\"sample_rate\":" + juce::String(modelRate, 1) + "}");
    return f;
}

std::vector<float> phrase(int n, double sr, double f0, float amp) {
    std::vector<float> x(static_cast<size_t>(n));
    uint32_t s = 777u;
    for (int i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        const double noise = (static_cast<double>(s >> 8) / 16777216.0 - 0.5);
        x[static_cast<size_t>(i)] = amp * static_cast<float>(std::sin(6.283185307 * f0 * i / sr) * 0.7 + noise * 0.3);
    }
    return x;
}

struct Rig {
    NamAmpEngine eng;
    int block;
    Rig(double sr, int b, const juce::File& model) : block(b) {
        eng.prepare(sr, block);
        const auto err = eng.loadNamModel(0, model);
        if (err.isNotEmpty()) { std::cout << "load error: " << err << "\n"; std::exit(2); }
        juce::AudioBuffer<float> z(2, block); // publishes the pending model, then the fade-in is dropped by reset()
        z.clear();
        eng.process(z, 0, AmpChannelParams{}, true);
        eng.reset();
    }
    std::vector<std::vector<float>> render(const std::vector<float>& L, const std::vector<float>& R, bool stereo) {
        const int n = static_cast<int>(L.size());
        std::vector<std::vector<float>> out(2, std::vector<float>(static_cast<size_t>(n)));
        juce::AudioBuffer<float> buf(2, block);
        for (int off = 0; off < n; off += block) {
            const int m = std::min(block, n - off);
            buf.setSize(2, m, false, false, true);
            std::copy(L.begin() + off, L.begin() + off + m, buf.getWritePointer(0));
            std::copy(R.begin() + off, R.begin() + off + m, buf.getWritePointer(1));
            eng.process(buf, 0, AmpChannelParams{}, stereo);
            std::copy(buf.getReadPointer(0), buf.getReadPointer(0) + m, out[0].begin() + off);
            std::copy(buf.getReadPointer(1), buf.getReadPointer(1) + m, out[1].begin() + off);
        }
        return out;
    }
};

// Linear models: bit-exact. LSTM: NAM Core's Reset only pre-warms the cell with 0.5 s of silence, so its state converges
// instead of being zeroed, and the dominant carry-over in this wrapper is the (float32) filter state that reset() clears
// anyway. The LSTM cases therefore only exercise the host != model rate (stream resampler) path against a coarse
// -60 dBFS bound; strict resampler/WaveNet coverage lives in iterations/05-nam-reset.py with real models.
bool resetOk(bool exact, double after, double /*control*/) { return exact ? after == 0.0 : after <= 1.0e-3; }

double maxDiff(const std::vector<std::vector<float>>& a, const std::vector<std::vector<float>>& b, size_t channels) {
    double m = 0.0;
    for (size_t c = 0; c < channels; ++c)
        for (size_t i = 0; i < a[c].size(); ++i)
            m = std::max(m, static_cast<double>(std::abs(a[c][i] - b[c][i])));
    return m;
}

} // namespace

int main() {
    const auto dir = juce::File(std::filesystem::temp_directory_path().string())
                         .getChildFile("buzzrig_nam_reset_test-" + juce::Uuid().toString());   // unique per process
    if (dir.createDirectory().failed()) return 2;
    const juce::ScopeGuard removeDir { [&dir] { dir.deleteRecursively(); } };

    for (const double hostSr : {48000.0, 44100.0, 96000.0}) {
        // taps > 0: Linear (600 direct, 3000 FFT convolution); taps < 0: LSTM with -taps hidden units
        for (const int taps : {600, 3000, -8, -24}) {
            for (const int block : {64, 512}) {
                const auto model = taps > 0 ? writeLinearModel(dir, taps, 48000.0) : writeLstmModel(dir, -taps, 48000.0);
                const std::string tag = std::to_string(static_cast<int>(hostSr)) + "Hz/" + (taps > 0 ? std::to_string(taps) + "taps" : "lstm" + std::to_string(-taps)) +
                                        "/blk" + std::to_string(block);
                const int n = static_cast<int>(hostSr * 0.6);
                const auto A = phrase(n, hostSr, 110.0, 0.5f);
                const auto B = phrase(n, hostSr, 82.0, 0.2f);
                const std::vector<float> Z(static_cast<size_t>(n), 0.0f);

                const bool exact = taps > 0;
                // the defect: without reset the first samples of B depend on A (controls for R1-R3)
                double ctl1 = 0.0, ctl2 = 0.0, ctl3 = 0.0;
                {
                    Rig a(hostSr, block, model);
                    a.render(A, A, false);
                    const auto stale = a.render(B, B, false);
                    const auto fresh = Rig(hostSr, block, model).render(B, B, false);
                    ctl1 = maxDiff(stale, fresh, 1);
                    check(ctl1 > 0.0, "control: no reset leaks the old phrase " + tag); // test can fail
                    Rig a2(hostSr, block, model);
                    a2.render(A, B, true);
                    ctl2 = maxDiff(a2.render(B, A, true), Rig(hostSr, block, model).render(B, A, true), 2);
                    Rig a3(hostSr, block, model);
                    a3.render(A, A, false);
                    ctl3 = maxDiff(a3.render(Z, Z, false), Rig(hostSr, block, model).render(Z, Z, false), 1);
                }
                // R1 mono
                {
                    Rig a(hostSr, block, model);
                    a.render(A, A, false);
                    a.eng.reset();
                    const auto after = a.render(B, B, false);
                    const auto fresh = Rig(hostSr, block, model).render(B, B, false);
                    check(resetOk(exact, maxDiff(after, fresh, 1), ctl1), "R1 mono reset == fresh " + tag);
                }
                // R2 stereo (second NAM instance)
                {
                    Rig a(hostSr, block, model);
                    a.render(A, B, true);
                    a.eng.reset();
                    const auto after = a.render(B, A, true);
                    const auto fresh = Rig(hostSr, block, model).render(B, A, true);
                    check(resetOk(exact, maxDiff(after, fresh, 2), ctl2), "R2 stereo reset == fresh " + tag);
                }
                // R3 silence after reset: no ringing
                {
                    Rig a(hostSr, block, model);
                    a.render(A, A, false);
                    a.eng.reset();
                    const auto after = a.render(Z, Z, false);
                    const auto fresh = Rig(hostSr, block, model).render(Z, Z, false);
                    check(resetOk(exact, maxDiff(after, fresh, 1), ctl3), "R3 silence reset == fresh " + tag);
                }
                // R4 idempotent; model kept
                {
                    Rig a(hostSr, block, model);
                    const auto before = a.eng.getSlotInfo(0);
                    a.eng.reset();
                    a.eng.reset();
                    const auto after = a.eng.getSlotInfo(0);
                    check(after.hasModel && after.resamplerLatencySamples == before.resamplerLatencySamples,
                          "R4 model and latency kept " + tag);
                    const auto x = a.render(A, A, false);
                    const auto fresh = Rig(hostSr, block, model).render(A, A, false);
                    check(maxDiff(x, fresh, 1) == 0.0, "R4 idempotent == fresh " + tag);
                }
            }
        }
    }
    // 05-nam-validate: a rejected replacement preserves the active model's state,
    // or an already queued valid replacement, even after processing a loud phrase.
    const auto good = writeLinearModel(dir, 600, 48000.0);
    const auto next = writeLstmModel(dir, 8, 48000.0);
    for (const auto* weight : {"1e30", "1e39"}) {
        const auto bad = dir.getChildFile("invalid.nam");
        bad.replaceWithText(juce::String("{\"version\":\"0.5.4\",\"architecture\":\"Linear\","
                                         "\"config\":{\"receptive_field\":1,\"bias\":false},\"weights\":[") +
                            weight + "],\"sample_rate\":48000}");
        for (const double sr : {44100.0, 48000.0, 96000.0}) {
            for (const int block : {64, 512}) {
                for (const bool pending : {false, true}) {
                    Rig tested(sr, block, good), control(sr, block, good);
                    const auto A = phrase(static_cast<int>(sr * 0.1), sr, 55.0, 0.9f);
                    const auto B = phrase(static_cast<int>(sr * 0.1), sr, 41.2, 0.3f);
                    tested.render(A, B, true);
                    control.render(A, B, true);
                    if (pending) {
                        check(tested.eng.loadNamModel(0, next).isEmpty(), "queue valid model");
                        check(control.eng.loadNamModel(0, next).isEmpty(), "queue control model");
                    }
                    const auto before = tested.eng.getSlotInfo(0);
                    const auto error = tested.eng.loadNamModel(0, bad);
                    const auto after = tested.eng.getSlotInfo(0);
                    check(error.isNotEmpty(), "invalid NAM rejected");
                    check(after.hasModel && after.filePath == before.filePath &&
                          after.resamplerLatencySamples == before.resamplerLatencySamples,
                          "invalid NAM preserves slot and PDC");
                    check(tested.render(B, A, true) == control.render(B, A, true),
                          "invalid NAM preserves stereo audio");
                }
            }
        }
    }
    std::cout << (gRun - gFail) << "/" << gRun << " PASS\n";
    return gFail == 0 ? 0 : 1;
}
