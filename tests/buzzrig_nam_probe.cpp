// buzzrig_nam_probe — measurement tool for the BuzzRig NAM amp path (v3 card 00e-nam). Not part of the plugin.
//
// Drives buzzrig::NamAmpEngine directly (no processor, no other DSP) and, as ground truth, the NAM Core DSP of the same
// .nam file with the same block size. Writes float32 WAV renders for offline analysis (iterations/00e-nam.py).
//
//   buzzrig_nam_probe run  --model M.nam --in in.wav --out-prefix P [--block 512]
//   buzzrig_nam_probe bad  --model GOOD.nam --bad BAD --in in.wav --out-prefix P [--block 512]
//   buzzrig_nam_probe reset --model M.nam --in in.wav [--block 512]   (v3 card 05-nam-reset: reset() isolation, any host rate)
//
// Results are printed as "key<TAB>value" lines on stdout. Nothing here runs on an audio thread of a host.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using buzzrig::AmpChannelParams;
using buzzrig::NamAmpEngine;

namespace {

struct Audio {
    double sr = 48000.0;
    std::vector<float> ch[2];
    int n = 0;
};

bool readWav(const juce::File& f, Audio& a) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    if (!r) return false;
    a.sr = r->sampleRate;
    a.n = static_cast<int>(r->lengthInSamples);
    juce::AudioBuffer<float> b(static_cast<int>(r->numChannels), a.n);
    r->read(&b, 0, a.n, 0, true, true);
    for (int c = 0; c < 2; ++c) {
        const int src = std::min(c, b.getNumChannels() - 1);
        a.ch[c].assign(b.getReadPointer(src), b.getReadPointer(src) + a.n);
    }
    return true;
}

bool writeWav(const juce::File& f, double sr, const std::vector<std::vector<float>>& chans) {
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> os(f.createOutputStream());
    if (!os) return false;
    std::unique_ptr<juce::AudioFormatWriter> w(
        wav.createWriterFor(os.get(), sr, static_cast<unsigned>(chans.size()), 32, {}, 0));
    if (!w) return false;
    os.release();
    juce::AudioBuffer<float> b(static_cast<int>(chans.size()), static_cast<int>(chans[0].size()));
    for (size_t c = 0; c < chans.size(); ++c)
        std::copy(chans[c].begin(), chans[c].end(), b.getWritePointer(static_cast<int>(c)));
    return w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
}

void kv(const std::string& k, const std::string& v) { std::cout << k << '\t' << v << '\n'; }
void kv(const std::string& k, double v) { std::cout << k << '\t' << v << '\n'; }

// Engine render. The first call after a load publishes the pending model (lock-free swap on the audio thread) and
// starts the 15 ms fade-in; a silent priming block + reset() removes it so the renders are comparable.
struct Rig {
    NamAmpEngine eng;
    double sr;
    int block;
    Rig(double s, int b) : sr(s), block(b) { eng.prepare(sr, block); }

    juce::String load(const juce::File& f) { return eng.loadNamModel(0, f); }

    void prime() {
        juce::AudioBuffer<float> z(2, block);
        z.clear();
        eng.process(z, 0, AmpChannelParams{}, true);
        eng.reset();
    }

    // stereo=false: engine processes channel 0 and mirrors it (as BuzzRigProcessor does for mono input).
    std::vector<std::vector<float>> render(const std::vector<float>& L, const std::vector<float>& R,
                                           const AmpChannelParams& p, bool stereo, std::vector<double>* blockUs = nullptr) {
        const int n = static_cast<int>(L.size());
        std::vector<std::vector<float>> out(2, std::vector<float>(static_cast<size_t>(n)));
        juce::AudioBuffer<float> buf(2, block);
        for (int off = 0; off < n; off += block) {
            const int m = std::min(block, n - off);
            buf.setSize(2, m, false, false, true);
            std::copy(L.begin() + off, L.begin() + off + m, buf.getWritePointer(0));
            std::copy(R.begin() + off, R.begin() + off + m, buf.getWritePointer(1));
            const auto t0 = std::chrono::steady_clock::now();
            eng.process(buf, 0, p, stereo);
            const auto t1 = std::chrono::steady_clock::now();
            if (blockUs) blockUs->push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
            std::copy(buf.getReadPointer(0), buf.getReadPointer(0) + m, out[0].begin() + off);
            std::copy(buf.getReadPointer(1), buf.getReadPointer(1) + m, out[1].begin() + off);
        }
        return out;
    }
};

// Ground truth: NAM Core, one instance, same block size as the engine (and the engine's maxBlock+64 chunk capacity).
std::vector<float> renderRaw(const juce::File& f, double sr, int block, const std::vector<float>& x,
                             std::vector<double>* blockUs = nullptr) {
    auto dsp = nam::get_dsp(std::filesystem::path(f.getFullPathName().toStdString()));
    dsp->Reset(sr, block + 64);
    std::vector<float> y(x.size());
    std::vector<double> in(static_cast<size_t>(block)), out(static_cast<size_t>(block));
    for (size_t off = 0; off < x.size(); off += static_cast<size_t>(block)) {
        const int m = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), x.size() - off));
        for (int i = 0; i < m; ++i) in[static_cast<size_t>(i)] = x[off + static_cast<size_t>(i)];
        double* ip = in.data();
        double* op = out.data();
        const auto t0 = std::chrono::steady_clock::now();
        dsp->process(&ip, &op, m);
        const auto t1 = std::chrono::steady_clock::now();
        if (blockUs) blockUs->push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        for (int i = 0; i < m; ++i) y[off + static_cast<size_t>(i)] = static_cast<float>(out[static_cast<size_t>(i)]);
    }
    return y;
}

double pct(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<size_t>(p * static_cast<double>(v.size())))];
}

void timing(const std::string& tag, std::vector<double> us, double blockUsBudget) {
    if (us.size() > 40) us.erase(us.begin(), us.begin() + static_cast<long>(us.size() / 10)); // drop first 10 %
    kv(tag + "_p50_us", pct(us, 0.50));
    kv(tag + "_p95_us", pct(us, 0.95));
    kv(tag + "_p99_us", pct(us, 0.99));
    kv(tag + "_max_us", pct(us, 1.0));
    kv(tag + "_p99_load_pct", 100.0 * pct(us, 0.99) / blockUsBudget);
}

std::vector<float> shifted(const std::vector<float>& x, int by) {
    std::vector<float> y(x.size());
    const int n = static_cast<int>(x.size());
    for (int i = 0; i < n; ++i) y[static_cast<size_t>(i)] = x[static_cast<size_t>(((i + by) % n + n) % n)];
    return y;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: see header\n"; return 2; }
    std::map<std::string, std::string> o;
    const std::string mode = argv[1];
    for (int i = 2; i + 1 < argc; i += 2) o[argv[i]] = argv[i + 1];
    const int block = o.count("--block") ? std::stoi(o["--block"]) : 512;
    const juce::File model(o["--model"]);
    Audio in;
    if (!readWav(juce::File(o["--in"]), in)) { std::cerr << "cannot read --in\n"; return 2; }
    const std::string P = o["--out-prefix"];
    const double sr = in.sr;
    auto W = [&](const std::string& name, const std::vector<std::vector<float>>& c) {
        if (!writeWav(juce::File(P + name + ".wav"), sr, c)) { std::cerr << "cannot write " << name << "\n"; std::exit(2); }
    };
    const AmpChannelParams neutral; // Gain/Bass/Mid/Treble/Presence/Depth/Master 5, Output 0 dB, normalise + useNam on

    if (mode == "reset") {
        // reset() isolation (05-nam-reset). Reference for every case is a fresh engine (load + silent prime) rendering the
        // same input; "after A" is an engine that rendered A (the whole input, loud) and then reset(). All comparisons are
        // bit-exact (maxDiff == 0). Works at any host rate, so the stream-resampler path (host != model rate) is covered.
        const auto& L = in.ch[0];
        const std::vector<float> Y = shifted(L, static_cast<int>(0.37 * sr));
        const std::vector<float> Z(L.size(), 0.0f);
        auto maxDiff = [](const std::vector<std::vector<float>>& a, const std::vector<std::vector<float>>& b) {
            double m = 0.0;
            for (size_t c = 0; c < a.size(); ++c)
                for (size_t i = 0; i < a[c].size(); ++i)
                    m = std::max(m, static_cast<double>(std::abs(a[c][i] - b[c][i])));
            return m;
        };
        auto freshRig = [&]() {
            auto r = std::make_unique<Rig>(sr, block);
            const auto err = r->load(model);
            if (err.isNotEmpty()) { kv("load_error", err.toStdString()); std::exit(1); }
            r->prime();
            return r;
        };
        auto first = freshRig();
        const auto info0 = first->eng.getSlotInfo(0);
        kv("resampler_latency", info0.resamplerLatencySamples);
        // R1 mono: A, reset, B  vs  fresh B
        {
            auto a = freshRig();
            a->render(L, L, neutral, false);
            a->eng.reset();
            const auto after = a->render(Y, Y, neutral, false);
            const auto fresh = freshRig()->render(Y, Y, neutral, false);
            kv("R1_mono_maxdiff", maxDiff({after[0]}, {fresh[0]}));
            W("r1_after", {after[0]});
            W("r1_fresh", {fresh[0]});
        }
        // R2 stereo (both NAM instances): A, reset, B  vs  fresh B
        {
            auto a = freshRig();
            a->render(L, Y, neutral, true);
            a->eng.reset();
            const auto after = a->render(Y, L, neutral, true);
            const auto fresh = freshRig()->render(Y, L, neutral, true);
            kv("R2_stereo_maxdiff", maxDiff(after, fresh));
        }
        // R3 silence after reset: no ringing of the previous phrase
        {
            auto a = freshRig();
            a->render(L, L, neutral, false);
            a->eng.reset();
            const auto after = a->render(Z, Z, neutral, false);
            const auto fresh = freshRig()->render(Z, Z, neutral, false);
            kv("R3_silence_maxdiff", maxDiff({after[0]}, {fresh[0]}));
            kv("R3_silence_peak_after", maxDiff({after[0]}, {std::vector<float>(after[0].size(), 0.0f)}));
        }
        // R4 reset twice and reset on a fresh engine change nothing
        {
            auto a = freshRig();
            a->eng.reset();
            a->eng.reset();
            const auto x = a->render(L, L, neutral, false);
            const auto fresh = freshRig()->render(L, L, neutral, false);
            kv("R4_idempotent_maxdiff", maxDiff({x[0]}, {fresh[0]}));
            W("neutral_fresh", {fresh[0]}); // base vs candidate: the fresh path must not change
        }
        // R5 reset keeps the loaded model (slot info, level) and the host-visible latency
        {
            auto a = freshRig();
            const auto before = a->eng.getSlotInfo(0);
            a->render(L, L, neutral, false);
            a->eng.reset();
            const auto after = a->eng.getSlotInfo(0);
            kv("R5_model_kept", (after.hasModel && after.filePath == before.filePath &&
                                 after.resamplerLatencySamples == before.resamplerLatencySamples) ? 1 : 0);
        }
        // R7 (diagnostic, added after the first X1 result): a reset engine equals an engine that was loaded and never
        // processed anything, once the 15 ms load fade-in is over. Lead-in of 0.3 s silence, compared after 0.15 s.
        {
            std::vector<float> lead(static_cast<size_t>(0.3 * sr), 0.0f), x(lead);
            x.insert(x.end(), Y.begin(), Y.end());
            Rig u(sr, block);
            if (u.load(model).isNotEmpty()) return 1;
            const auto never = u.render(x, x, neutral, false);
            const auto primed = freshRig()->render(x, x, neutral, false);
            const size_t skip = static_cast<size_t>(0.15 * sr);
            double m = 0.0;
            for (size_t i = skip; i < x.size(); ++i)
                m = std::max(m, static_cast<double>(std::abs(never[0][i] - primed[0][i])));
            kv("R7_never_processed_maxdiff", m);
            if (o.count("--dump-r7")) {
                Rig e1(sr, block); e1.load(model); e1.eng.reset();            // reset before anything was processed
                const auto r1 = e1.render(x, x, neutral, false);
                Rig e3(sr, block); e3.load(model); e3.render(x, x, neutral, false); // same as never: determinism check
                const auto r3 = e3.render(x, x, neutral, false);
                double m1 = 0.0, m3 = 0.0;
                for (size_t i = skip; i < x.size(); ++i) { m1 = std::max(m1, (double)std::abs(never[0][i] - r1[0][i])); }
                kv("R7b_reset_without_prime_vs_never", m1);
                (void)r3; (void)m3; W("r7_never", {never[0]}); W("r7_primed", {primed[0]}); }
        }
        // R8 (diagnostic) NAM Core alone, no engine: Reset(); process one silent block; Reset() again  vs  Reset() only.
        // Same chunking as the engine at this host rate. A non-zero result is a property of NAM Core, not of this wrapper.
        {
            const double modelSr = info0.expectedSampleRate > 0 ? info0.expectedSampleRate : sr;
            const bool rs = std::abs(sr - modelSr) > 1.0;
            const int chunk = rs ? static_cast<int>(std::lround(block * modelSr / sr)) : block;
            const int maxRun = rs ? static_cast<int>(std::ceil(block * (modelSr / sr))) + 64 : block + 64;
            auto make = [&](bool again) {
                auto d = nam::get_dsp(std::filesystem::path(model.getFullPathName().toStdString()));
                d->Reset(rs ? modelSr : sr, maxRun);
                std::vector<double> z(static_cast<size_t>(chunk), 0.0), o(static_cast<size_t>(chunk));
                if (again) {
                    double* ip = z.data(); double* op = o.data();
                    d->process(&ip, &op, chunk);
                    d->Reset(rs ? modelSr : sr, maxRun);
                }
                return d;
            };
            auto a = make(false), b = make(true);
            std::vector<double> xi(static_cast<size_t>(chunk)), oa(static_cast<size_t>(chunk)), ob(static_cast<size_t>(chunk));
            double m = 0.0;
            for (size_t off = 0; off + static_cast<size_t>(chunk) <= L.size(); off += static_cast<size_t>(chunk)) {
                for (int i = 0; i < chunk; ++i) xi[static_cast<size_t>(i)] = L[off + static_cast<size_t>(i)];
                double* ip = xi.data(); double* pa = oa.data(); double* pb = ob.data();
                a->process(&ip, &pa, chunk);
                b->process(&ip, &pb, chunk);
                for (int i = 0; i < chunk; ++i) m = std::max(m, std::abs(oa[static_cast<size_t>(i)] - ob[static_cast<size_t>(i)]));
            }
            kv("R8_core_reset_after_block_maxdiff", m);
        }
        // R6 cost of reset() on the control thread (informative; never called from process())
        {
            auto a = freshRig();
            std::vector<double> ms;
            for (int i = 0; i < 9; ++i) {
                const auto t0 = std::chrono::steady_clock::now();
                a->eng.reset();
                ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            }
            kv("R6_reset_ms_p50", pct(ms, 0.5));
            kv("R6_reset_ms_max", pct(ms, 1.0));
        }
        return 0;
    }

    if (mode == "run") {
        // --- load: cold + warm, host-thread cost ------------------------------------------------------------------
        double loadMs[3];
        for (int i = 0; i < 3; ++i) {
            Rig r(sr, block);
            const auto t0 = std::chrono::steady_clock::now();
            const auto err = r.load(model);
            loadMs[i] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (err.isNotEmpty()) { kv("load_error", err.toStdString()); return 1; }
        }
        kv("load_ms_1", loadMs[0]);
        kv("load_ms_2", loadMs[1]);
        kv("load_ms_3", loadMs[2]);
        kv("file_bytes", static_cast<double>(model.getSize()));

        Rig r(sr, block);
        r.load(model);
        const auto info = r.eng.getSlotInfo(0);
        kv("has_loudness", info.hasLoudness ? 1 : 0);
        kv("loudness_db", info.loudnessDb);
        kv("expected_sr", info.expectedSampleRate);
        kv("resampler_latency", info.resamplerLatencySamples);
        {
            auto d = nam::get_dsp(std::filesystem::path(model.getFullPathName().toStdString()));
            kv("core_has_input_level", d->HasInputLevel() ? 1 : 0);
            kv("core_input_level_dbu", d->HasInputLevel() ? d->GetInputLevel() : 0.0);
            kv("core_has_output_level", d->HasOutputLevel() ? 1 : 0);
            kv("core_output_level_dbu", d->HasOutputLevel() ? d->GetOutputLevel() : 0.0);
            kv("core_expected_sr", d->GetExpectedSampleRate());
            kv("core_prewarm_samples", d->GetPrewarmSamples());
        }
        r.prime();
        const auto& L = in.ch[0];
        const auto& R = in.ch[1];
        const std::vector<float> Y = shifted(L, static_cast<int>(0.37 * sr)); // independent second channel

        const bool sameRate = std::abs(sr - info.expectedSampleRate) <= 1.0;
        if (!sameRate) kv("raw_tests_skipped_sr_mismatch", 1); // host rate != model rate: resampler path, CPU only
        if (sameRate) {
        W("raw", {renderRaw(model, sr, block, L)});
        for (const auto& [tag, g] : std::vector<std::pair<std::string, float>>{{"g0", 0.f}, {"g25", 2.5f}, {"g75", 7.5f}, {"g10", 10.f}}) {
            const float k = std::pow(10.0f, (g - 5.0f) * 2.6f / 20.0f);
            std::vector<float> xs(L);
            for (auto& v : xs) v *= k;
            W("raw" + tag, {renderRaw(model, sr, block, xs)});
        }
        const auto neu = r.render(L, L, neutral, false);
        W("neutral", {neu[0]});
        (void)R;

        auto law = [&](const std::string& name, const std::function<void(AmpChannelParams&)>& f) {
            Rig rr(sr, block);
            rr.load(model);
            rr.prime();
            AmpChannelParams p = neutral;
            f(p);
            W(name, {rr.render(L, L, p, false)[0]});
        };
        law("g0", [](auto& p) { p.gain = 0.0f; });
        law("g25", [](auto& p) { p.gain = 2.5f; });
        law("g75", [](auto& p) { p.gain = 7.5f; });
        law("g10", [](auto& p) { p.gain = 10.0f; });
        law("m0", [](auto& p) { p.master = 0.0f; });
        law("m10", [](auto& p) { p.master = 10.0f; });
        law("ob_m12", [](auto& p) { p.outputDb = -12.0f; });
        law("ob_p6", [](auto& p) { p.outputDb = 6.0f; });
        law("nonorm", [](auto& p) { p.normalizeNam = false; });
        law("bright", [](auto& p) { p.bright = true; }); // channel 0 only; documents that NAM mode ignores/keeps it

        // stereo independence: L=x, R=y in one stereo pass, and y alone in a mono pass
        {
            Rig rs(sr, block);
            rs.load(model);
            rs.prime();
            const auto st = rs.render(L, Y, neutral, true);
            W("stereo", {st[0], st[1]});
            Rig rm(sr, block);
            rm.load(model);
            rm.prime();
            W("monoY", {rm.render(Y, Y, neutral, false)[0]});
            W("yraw", {renderRaw(model, sr, block, Y)});
        }
        // offline reload: second engine, same file, same input -> must be bit-identical to "neutral"
        {
            Rig r2(sr, block);
            r2.load(model);
            r2.prime();
            W("neutral2", {r2.render(L, L, neutral, false)[0]});
        }
        // reset isolation: A, reset(), B on the same engine vs B on a fresh engine
        {
            Rig ra(sr, block);
            ra.load(model);
            ra.prime();
            ra.render(L, L, neutral, false);
            ra.eng.reset();
            W("b_after_a", {ra.render(Y, Y, neutral, false)[0]});
            Rig rf(sr, block);
            rf.load(model);
            rf.prime();
            W("b_fresh", {rf.render(Y, Y, neutral, false)[0]});
        }
        }
        // CPU: ~10 s looped input, engine mono / stereo vs raw core (one instance)
        {
            std::vector<float> long1;
            while (static_cast<double>(long1.size()) < 10.0 * sr)
                long1.insert(long1.end(), L.begin(), L.end());
            const double budget = 1.0e6 * block / sr;
            kv("block_budget_us", budget);
            std::vector<double> us;
            Rig rc(sr, block);
            rc.load(model);
            rc.prime();
            rc.render(long1, long1, neutral, false, &us);
            timing("cpu_engine_mono", us, budget);
            us.clear();
            Rig rd(sr, block);
            rd.load(model);
            rd.prime();
            rd.render(long1, long1, neutral, true, &us);
            timing("cpu_engine_stereo", us, budget);
            us.clear();
            if (std::abs(sr - info.expectedSampleRate) <= 1.0) {
                renderRaw(model, sr, block, long1, &us);
                timing("cpu_core_mono", us, budget);
            }
        }
        return 0;
    }

    if (mode == "rawonly") { // NAM Core only, same block size: writes <prefix>raw.wav
        W("raw", {renderRaw(model, sr, block, in.ch[0])});
        return 0;
    }
    if (mode == "corestate") {
        // Does NAM Core itself depend on history beyond its receptive field? B on a fresh instance vs B after A on the
        // same instance (no Reset) vs B after A + Reset(). Writes cs_fresh/cs_noreset/cs_reset.
        const auto& L = in.ch[0];
        const std::vector<float> Y = shifted(L, static_cast<int>(0.37 * sr));
        const auto path = std::filesystem::path(model.getFullPathName().toStdString());
        auto run = [&](nam::DSP& d, const std::vector<float>& x) {
            std::vector<float> y(x.size());
            std::vector<double> a(static_cast<size_t>(block)), b(static_cast<size_t>(block));
            for (size_t off = 0; off < x.size(); off += static_cast<size_t>(block)) {
                const int m = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), x.size() - off));
                for (int i = 0; i < m; ++i) a[static_cast<size_t>(i)] = x[off + static_cast<size_t>(i)];
                double* ip = a.data();
                double* op = b.data();
                d.process(&ip, &op, m);
                for (int i = 0; i < m; ++i) y[off + static_cast<size_t>(i)] = static_cast<float>(b[static_cast<size_t>(i)]);
            }
            return y;
        };
        auto d1 = nam::get_dsp(path); d1->Reset(sr, block + 64);
        W("cs_fresh", {run(*d1, Y)});
        auto d2 = nam::get_dsp(path); d2->Reset(sr, block + 64);
        run(*d2, L);
        W("cs_noreset", {run(*d2, Y)});
        auto d3 = nam::get_dsp(path); d3->Reset(sr, block + 64);
        run(*d3, L);
        d3->Reset(sr, block + 64);
        W("cs_reset", {run(*d3, Y)});
        return 0;
    }
    if (mode == "bad") {
        // A failed load must leave the previous model sounding exactly as before, and must not throw.
        const juce::File bad(o["--bad"]);
        const auto& L = in.ch[0];
        Rig a(sr, block);
        kv("good_load_error", a.load(model).toStdString());
        const bool pending = o.count("--pending") && o["--pending"] == "1";
        if (!pending) a.prime();
        const auto before = a.eng.getSlotInfo(0);
        juce::String err;
        try {
            err = a.load(bad);
            kv("bad_threw", 0);
        } catch (...) {
            kv("bad_threw", 1);
            err = "<exception>";
        }
        kv("bad_load_error", err.isEmpty() ? std::string("<none: accepted>") : err.toStdString());
        const auto after = a.eng.getSlotInfo(0);
        kv("slot_kept_path", after.filePath == before.filePath && after.hasModel ? 1 : 0);
        if (pending) a.prime();
        W("bad_after", {a.render(L, L, neutral, false)[0]});
        Rig b(sr, block);
        b.load(model);
        b.prime();
        W("good_only", {b.render(L, L, neutral, false)[0]});
        return 0;
    }
    std::cerr << "unknown mode\n";
    return 2;
}
