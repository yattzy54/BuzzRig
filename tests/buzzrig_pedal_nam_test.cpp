// buzzrig_pedal_nam_test — regression test for v3 card 05-pedal-nam: the Pedal NAM slot of NamAmpEngine (no tone stack,
// input calibration + output trim, independent of the four amp slots). Self-contained (synthetic Linear/LSTM models).
// P12 (05-pedal-dc): the constant level a model puts out at zero input is taken off, and nothing else is.
#include <juce_core/juce_core.h>

#include "buzzrig/dsp/NamAmpEngine.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <new>
#include <string>
#include <vector>

static thread_local bool gArmed = false;  // the processBlock thread only: JUCE timer / loader threads may allocate meanwhile
static std::atomic<long> gAllocs{0};
void* operator new(std::size_t n) { if (gArmed) ++gAllocs; if (void* p = std::malloc(n)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { if (gArmed) ++gAllocs; if (void* p = std::malloc(n)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using buzzrig::AmpChannelParams;
using buzzrig::NamAmpEngine;

namespace {
int gFail = 0, gRun = 0;
void check(bool ok, const std::string& what) {
    ++gRun;
    if (!ok) { ++gFail; std::cout << "FAIL  " << what << "\n"; }
}

// Output = gain * input, nothing else.
juce::File writeGainModel(const juce::File& dir, double gain) {
    const auto f = dir.getChildFile("gain.nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":1,\"bias\":false},\"weights\":[" +
                      juce::String(gain, 4) + "],\"sample_rate\":48000.0}");
    return f;
}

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

// y = 0.8 x + 0.35 x[-1] + bias, with a loudness tag: `normalize` scales it by -6 dB.
juce::File writeBiasModel(const juce::File& dir, double bias) {
    const auto f = dir.getChildFile("bias" + juce::String(juce::roundToInt(bias * 1000.0)) + ".nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"metadata\":{\"loudness\":-12.0},"
                      "\"config\":{\"receptive_field\":2,\"bias\":true},\"weights\":[0.8,0.35," + juce::String(bias, 6)
                      + "],\"sample_rate\":48000.0}");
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


using Buf = juce::AudioBuffer<float>;

// Runs `x` through the pedal in blocks of `block`; both channels carry the signal (stereo input).
std::vector<float> runPedal(NamAmpEngine& e, const std::vector<float>& x, int block, float inDb, float outDb, bool enabled = true) {
    std::vector<float> y(x.size());
    for (size_t off = 0; off < x.size(); off += static_cast<size_t>(block)) {
        const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), x.size() - off));
        Buf b(2, n);
        for (int c = 0; c < 2; ++c) std::copy(x.begin() + off, x.begin() + off + n, b.getWritePointer(c));
        e.processPedal(b, inDb, outDb, false, true, enabled);
        std::copy(b.getReadPointer(0), b.getReadPointer(0) + n, y.begin() + off);
    }
    return y;
}

std::vector<float> runAmp(NamAmpEngine& e, const std::vector<float>& x, int block) {
    std::vector<float> y(x.size());
    AmpChannelParams p;
    for (size_t off = 0; off < x.size(); off += static_cast<size_t>(block)) {
        const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), x.size() - off));
        Buf b(2, n);
        for (int c = 0; c < 2; ++c) std::copy(x.begin() + off, x.begin() + off + n, b.getWritePointer(c));
        e.process(b, 0, p, true);
        std::copy(b.getReadPointer(0), b.getReadPointer(0) + n, y.begin() + off);
    }
    return y;
}

// Host blocks of the given sizes in turn, two different channels.
// Returns L followed by R. Allocations of the calls are added to `allocs`.
std::vector<float> runSizes(NamAmpEngine& e, const std::vector<float>& l, const std::vector<float>& r, const std::vector<int>& sizes,
                            bool stereo, long& allocs) {
    const size_t n = l.size();
    std::vector<float> y(2 * n);
    size_t off = 0;
    for (size_t k = 0; off < n; ++k) {
        const int len = static_cast<int>(std::min<size_t>(static_cast<size_t>(sizes[k % sizes.size()]), n - off));
        Buf b(2, len);
        std::copy_n(l.begin() + off, len, b.getWritePointer(0));
        std::copy_n(r.begin() + off, len, b.getWritePointer(1));
        const long before = gAllocs;
        gArmed = true;
        e.processPedal(b, 3.0f, -2.0f, false, stereo);
        gArmed = false;
        allocs += gAllocs - before;
        std::copy_n(b.getReadPointer(0), len, y.begin() + off);
        std::copy_n(b.getReadPointer(1), len, y.begin() + n + off);
        off += static_cast<size_t>(len);
    }
    return y;
}

double rms(const std::vector<float>& v, size_t from) {
    double s = 0; for (size_t i = from; i < v.size(); ++i) s += double(v[i]) * v[i];
    return std::sqrt(s / double(v.size() - from));
}
double maxDiff(const std::vector<float>& a, const std::vector<float>& b) {
    double m = 0; for (size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(double(a[i]) - b[i])); return m;
}

// The pedal as the processor runs it in front of an amp section that is off. Returns L then R.
struct Player {
    NamAmpEngine e;
    double sr;
    int block;
    bool stereo, normalize;
    float outDb;
    long allocs = 0;
    Player(double s, int b, bool st, bool norm, float out) : sr(s), block(b), stereo(st), normalize(norm), outDb(out) { e.prepare(s, b); }
    std::vector<float> run(double ms, double amp, bool on = true) {
        const int n = juce::roundToInt(ms * 0.001 * sr);
        std::vector<float> y(static_cast<size_t>(2 * n));
        for (int off = 0; off < n; off += block) {
            const int len = std::min(block, n - off);
            Buf b(2, len);
            for (int i = 0; i < len; ++i)
                for (int c = 0; c < 2; ++c)
                    b.setSample(c, i, static_cast<float>(amp * std::sin(6.283185307179586 * 110.0 * (off + i) / sr)));
            const long before = gAllocs;
            gArmed = true;
            if (on || e.isPedalFading()) e.processPedal(b, 0.0f, outDb, normalize, stereo, on);
            e.skipped(len);
            gArmed = false;
            allocs += gAllocs - before;
            for (int c = 0; c < 2; ++c) std::copy_n(b.getReadPointer(c), len, y.begin() + c * n + off);
        }
        return y;
    }
};
double peakDb(const std::vector<float>& v) {
    double m = 1.0e-15; for (float x : v) m = std::max(m, std::abs(double(x)));
    return 20.0 * std::log10(m);
}

void constantLevel(const juce::File& dir) {
    const auto biased = writeBiasModel(dir, 0.05), other = writeBiasModel(dir, -0.2), clean = writeBiasModel(dir, 0.0);
    const auto lstm = writeLstmModel(dir, 8, 48000.0);
    const auto quiet = [](const std::vector<float>& y, const std::string& what) {
        check(peakDb(y) <= -90.0, "P12 " + what + " (" + std::to_string(peakDb(y)) + " dBFS)");
    };
    for (double sr : {44100.0, 48000.0, 96000.0})
    for (int block : {1, 64, 512})
    for (bool stereo : {true, false})
    for (bool normalize : {false, true}) {
        const std::string tag = " sr=" + std::to_string(int(sr)) + " blk=" + std::to_string(block)
                              + (stereo ? " stereo" : " mono") + (normalize ? " normalized" : "");
        for (const auto& model : {biased, lstm})
        for (float outDb : {0.0f, 12.0f}) {
            const std::string at = tag + " " + model.getFileName().toStdString() + " out " + std::to_string(int(outDb));
            Player p(sr, block, stereo, normalize, outDb);
            check(p.e.loadPedalModel(model).isEmpty(), "P12 load" + at);
            quiet(p.run(100.0, 0.0), "silent from the first sample" + at);
            quiet(p.run(40.0, 0.0, false), "silent while it is switched off" + at);
            quiet(p.run(40.0, 0.0), "silent when switched on again" + at);
            const double heard = peakDb(p.run(100.0, 0.3)); // the small LSTM is a quiet one
            check(heard > -80.0, "P12 the pedal is heard (" + std::to_string(heard) + " dBFS)" + at);
            p.run(20.0, 0.0, false);
            p.run(500.0, 0.0, false);
            quiet(p.run(100.0, 0.0), "silent after a pause" + at);
            check(p.e.loadPedalModel(other).isEmpty(), "P12 load the other model" + at);
            quiet(p.run(100.0, 0.0), "silent after a model swap" + at);
            p.e.resetPedal();
            quiet(p.run(40.0, 0.0), "silent after a reset" + at);
            check(p.allocs == 0, "P12 zero allocations (" + std::to_string(p.allocs) + ")" + at);
        }
        // Only the constant goes: the notes, the lows among them, are those of the model without it.
        Player a(sr, block, stereo, normalize, 0.0f), b(sr, block, stereo, normalize, 0.0f);
        check(a.e.loadPedalModel(biased).isEmpty() && b.e.loadPedalModel(clean).isEmpty(), "P12 load the pair" + tag);
        for (const char* part : {"first note", "second note"}) {
            const double d = maxDiff(a.run(150.0, 0.3), b.run(150.0, 0.3));
            check(d < 1.0e-6, std::string("P12 ") + part + " as without the constant (" + std::to_string(d) + ")" + tag);
            const double off = maxDiff(a.run(30.0, 0.3, false), b.run(30.0, 0.3, false));
            check(off < 1.0e-6, std::string("P12 switch-off after the ") + part + " (" + std::to_string(off) + ")" + tag);
        }
    }
}
} // namespace

int main() {
    // Unique per process: parallel runs must not share (and delete) each other's fixtures.
    const auto dir = juce::File(juce::String(std::filesystem::temp_directory_path().string()))
                         .getChildFile("buzzrig-pedal-nam-test-" + juce::Uuid().toString());
    dir.createDirectory();
    const juce::ScopeGuard removeDir { [&dir] { dir.deleteRecursively(); } };
    const auto linA = writeLinearModel(dir, 600, 48000.0);
    const auto linB = writeLinearModel(dir, 3000, 48000.0);
    const auto lstm = writeLstmModel(dir, 8, 48000.0);
    const auto bad = dir.getChildFile("bad.nam"); bad.replaceWithText("{not a model");
    const auto huge = dir.getChildFile("huge.nam");
    huge.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":2,\"bias\":false},\"weights\":[1e30,1e30],\"sample_rate\":48000.0}");

    for (double sr : {44100.0, 48000.0, 96000.0})
    for (int block : {64, 512}) {
        const std::string tag = " sr=" + std::to_string(int(sr)) + " blk=" + std::to_string(block);
        const auto x = phrase(int(sr), sr, 110.0, 0.3f);

        // P1: nothing loaded -> bit-identical passthrough, also with calibration set
        { NamAmpEngine e; e.prepare(sr, block);
          check(maxDiff(runPedal(e, x, block, 6.0f, -3.0f), x) == 0.0, "P1 empty pedal is transparent" + tag); }

        for (const auto& model : {linA, lstm}) {
            const std::string t2 = tag + " " + model.getFileName().toStdString();
            NamAmpEngine e; e.prepare(sr, block);
            check(e.loadPedalModel(model).isEmpty(), "P2 load" + t2);
            const auto warm = runPedal(e, x, block, 0.0f, 0.0f);          // publishes + fades in
            const auto y0 = runPedal(e, x, block, 0.0f, 0.0f);
            check(rms(y0, x.size() / 2) > 1e-4, "P2 model audible" + t2);

            // P3: output trim is a pure gain after the model (+6.0206 dB = x2)
            e.resetPedal(); runPedal(e, x, block, 0.0f, 0.0f);
            const auto yRef = runPedal(e, x, block, 0.0f, 0.0f);
            e.resetPedal(); runPedal(e, x, block, 0.0f, 6.0206f);
            const auto yOut = runPedal(e, x, block, 0.0f, 6.0206f);
            double worst = 0; for (size_t i = x.size() / 2; i < x.size(); ++i) worst = std::max(worst, std::abs(yOut[i] - 2.0 * yRef[i]));
            check(worst < 2e-3, "P3 output trim = pure gain after the model (err " + std::to_string(worst) + ")" + t2);

            // P4: input calibration scales a Linear model's output (LSTM is nonlinear: only requires a change)
            e.resetPedal(); runPedal(e, x, block, 6.0206f, 0.0f);
            const auto yIn = runPedal(e, x, block, 6.0206f, 0.0f);
            if (model == linA) {
                worst = 0; for (size_t i = x.size() / 2; i < x.size(); ++i) worst = std::max(worst, std::abs(yIn[i] - 2.0 * yRef[i]));
                check(worst < 2e-3, "P4 input calibration (linear) (err " + std::to_string(worst) + ")" + t2);
            } else check(maxDiff(yIn, yRef) > 1e-6, "P4 input calibration changes a nonlinear model" + t2);

            // P5: reset returns to the fresh state (two resets, then two identical renders)
            e.resetPedal(); const auto r1 = runPedal(e, x, block, 0.0f, 0.0f);
            e.resetPedal(); const auto r2 = runPedal(e, x, block, 0.0f, 0.0f);
            check(maxDiff(r1, r2) == 0.0, "P5 reset is repeatable" + t2);

            // P6: failed loads keep the previous model, bit for bit
            e.resetPedal(); runPedal(e, x, block, 0.0f, 0.0f);
            const auto before = runPedal(e, x, block, 0.0f, 0.0f);
            check(e.loadPedalModel(bad).isNotEmpty(), "P6 corrupt file refused" + t2);
            check(e.loadPedalModel(huge).isNotEmpty(), "P6 1e30 weights refused" + t2);
            check(e.loadPedalModel(dir.getChildFile("missing.nam")).isNotEmpty(), "P6 missing file refused" + t2);
            check(e.getPedalInfo().displayName == model.getFileNameWithoutExtension(), "P6 slot info kept" + t2);
            e.resetPedal(); runPedal(e, x, block, 0.0f, 0.0f);
            check(maxDiff(runPedal(e, x, block, 0.0f, 0.0f), before) == 0.0, "P6 sound unchanged after failed loads" + t2);

            // P7: disabled -> fades to the dry signal and stays there; clear -> same
            runPedal(e, x, block, 0.0f, 0.0f, false);
            check(maxDiff(runPedal(e, x, block, 0.0f, 0.0f, false), x) == 0.0, "P7 disabled pedal returns to dry" + t2);
            runPedal(e, x, block, 0.0f, 0.0f);
            e.clearPedalModel();
            runPedal(e, x, block, 0.0f, 0.0f);
            check(maxDiff(runPedal(e, x, block, 3.0f, 3.0f), x) == 0.0, "P7 cleared pedal returns to dry" + t2);
            check(!e.getPedalInfo().hasModel, "P7 cleared info" + t2);
        }

        // P8: pedal and amp hold different models and run together without influencing each other
        {
            NamAmpEngine alone, both;
            alone.prepare(sr, block); both.prepare(sr, block);
            check(alone.loadNamModel(0, linB).isEmpty() && both.loadNamModel(0, linB).isEmpty(), "P8 amp load" + tag);
            check(both.loadPedalModel(lstm).isEmpty(), "P8 pedal load" + tag);
            runAmp(alone, x, block); runAmp(both, x, block);
            runPedal(both, x, block, 0.0f, 0.0f);
            const auto a0 = runAmp(alone, x, block);
            const auto a1 = runAmp(both, x, block);
            check(maxDiff(a0, a1) == 0.0, "P8 amp output unaffected by the pedal slot" + tag);
            NamAmpEngine solo; solo.prepare(sr, block); solo.loadPedalModel(lstm);
            runPedal(solo, x, block, 0.0f, 0.0f); solo.resetPedal(); runPedal(solo, x, block, 0.0f, 0.0f);
            const auto p0 = runPedal(solo, x, block, 0.0f, 0.0f);
            both.resetPedal(); runPedal(both, x, block, 0.0f, 0.0f);
            const auto p1 = runPedal(both, x, block, 0.0f, 0.0f);
            check(maxDiff(p0, p1) == 0.0, "P8 pedal output unaffected by the amp slot" + tag);
            check(maxDiff(a1, p1) > 1e-3, "P8 slots hold different models" + tag);
        }

        // P9: block size invariance of the pedal path (same samples regardless of host block size)
        {
            NamAmpEngine e1, e2; e1.prepare(sr, 512); e2.prepare(sr, 512);
            e1.loadPedalModel(lstm); e2.loadPedalModel(lstm);
            const auto a = runPedal(e1, x, 512, 1.0f, -2.0f), b = runPedal(e2, x, 64, 1.0f, -2.0f);
            check(maxDiff(a, b) < 1e-4, "P9 block-size invariance (" + std::to_string(maxDiff(a, b)) + ")" + tag);
        }

        // P10: zero allocations in processPedal, including the lock-free model swap
        {
            NamAmpEngine e; e.prepare(sr, block); e.loadPedalModel(lstm);
            Buf b(2, block); b.clear();
            gAllocs = 0; gArmed = true;
            for (int i = 0; i < 40; ++i) {
                if (i == 10) { gArmed = false; e.loadPedalModel(linA); gArmed = true; } // load itself runs on a worker
                e.processPedal(b, 2.0f, -1.0f, false, true, i < 30);
            }
            gArmed = false;
            check(gAllocs == 0, "P10 zero allocations (" + std::to_string(gAllocs.load()) + ")" + tag);
        }
    }

    // P11 (05-pedal-block): host blocks above the prepared 64. Control: an engine prepared for the largest of them.
    const auto gain = writeGainModel(dir, 1.7);
    for (double sr : {44100.0, 48000.0, 96000.0})
    for (const auto& model : {gain, linA, lstm})
    for (bool stereo : {true, false}) {
        const int n = int(sr) / 2;
        const auto l = phrase(n, sr, 110.0, 0.3f), r = phrase(n, sr, 233.0, 0.2f);
        const std::vector<std::vector<int>> plans{{512}, {65}, {1}, {512, 65, 1}, {64, 4096, 1, 37, 129, 1000}};
        for (size_t p = 0; p < plans.size(); ++p) {
            const std::string tag = " sr=" + std::to_string(int(sr)) + " " + model.getFileName().toStdString()
                                  + (stereo ? " stereo" : " mono") + " plan " + std::to_string(p);
            NamAmpEngine e, control;
            e.prepare(sr, 64); control.prepare(sr, 4096);
            check(e.loadPedalModel(model).isEmpty() && control.loadPedalModel(model).isEmpty(), "P11 load" + tag);
            long allocs = 0, controlAllocs = 0;
            const auto y = runSizes(e, l, r, plans[p], stereo, allocs), c = runSizes(control, l, r, plans[p], stereo, controlAllocs);
            check(maxDiff(y, c) <= 1e-6, "P11 same as the engine prepared for the block (" + std::to_string(maxDiff(y, c)) + ")" + tag);
            std::vector<float> dry(l); dry.insert(dry.end(), r.begin(), r.end());
            check(maxDiff(y, dry) > 1e-2, "P11 the pedal is heard" + tag);
            check(allocs == 0, "P11 zero allocations (" + std::to_string(allocs) + ")" + tag);
            if (model == gain && sr == 48000.0) { // no converter: after the 15 ms fade-in the output is the known gain
                const double g = 1.7 * std::pow(10.0, 1.0 / 20.0);
                double worst = 0;
                for (int i = int(0.02 * sr); i < n; ++i) worst = std::max(worst, std::abs(y[size_t(i)] - g * l[size_t(i)]));
                check(worst < 1e-5, "P11 known gain (" + std::to_string(worst) + ")" + tag);
            }
            // Switch-off: the fade to dry ends at the same sample, whatever the chunks are.
            Buf b1(2, 2000), b2(2, 2000);
            for (auto* b : {&b1, &b2}) { b->copyFrom(0, 0, l.data(), 2000); b->copyFrom(1, 0, l.data(), 2000); }
            e.processPedal(b1, 3.0f, -2.0f, false, stereo, false);
            control.processPedal(b2, 3.0f, -2.0f, false, stereo, false);
            double off = 0; for (int i = 0; i < 2000; ++i) off = std::max(off, std::abs(double(b1.getSample(0, i)) - b2.getSample(0, i)));
            check(off <= 1e-6 && e.isPedalFading() == control.isPedalFading(), "P11 switch-off fade (" + std::to_string(off) + ")" + tag);
        }
    }

    constantLevel(dir);

    std::cout << (gRun - gFail) << "/" << gRun << " checks passed\n";
    return gFail == 0 ? 0 : 1;
}
