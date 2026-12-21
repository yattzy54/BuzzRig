// buzzrig_drt_filter_test — regression suite for the DRT Filter law (v3 card 07-drt-filter).
//
// The reference (Gojira X DRT) is a pure 1st-order RC low-pass whose cutoff follows 1/(2*pi*fc) = tau0 + tauPot*x^p.
// Checks (DSP only, no processor): small-signal gain vs the analytic RC curve at 44.1/48/96 kHz and 9 knob positions,
// legacy (pre-07) 2nd-order law kept and different, block-size invariance, reset on disable, finite and click-free
// knob sweeps, smoothing of a knob jump. Exit code 0 = all PASS.
//
// Low-frequency law (v3 card 07-drt-lf): at Dist 0 the reference is flat down to 55 Hz (only a ~10 Hz 1st-order cut), the input
// high-pass is 1st order 10 Hz, RAT network 1 corner 115 Hz, legacy keeps the 80 Hz 2nd-order input high-pass and 60.5 Hz corner,
// and the H2 control (even_h2_max_dbc <= -90 dBc) holds, which a 2nd-order float biquad at 20-30 Hz breaks (~ -82 dBc).
#include <juce_audio_basics/juce_audio_basics.h>

#include "buzzrig/dsp/BuzzRigEffects.h"

#include <cmath>
#include <complex>
#include <iostream>
#include <string>
#include <vector>

using buzzrig::DistortionPedal;
static int gFail = 0, gPass = 0;
static void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? gPass : gFail)++;
    if (!ok) std::cout << "[FAIL] " << what << (detail.empty() ? "" : "  " + detail) << "\n";
}

// steady-state RMS gain of the pedal for a sine (Dist 0 + tiny level: the clipper is linear), after settling
static double gainAt(double sr, double hz, float filter, bool legacy, int block = 512) {
    DistortionPedal d; d.prepare(sr);
    const int n = static_cast<int>(sr * 0.6);
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) x[static_cast<size_t>(i)] = 0.002f * static_cast<float>(std::sin(2.0 * M_PI * hz * i / sr));
    double e = 0.0, ei = 0.0; int cnt = 0;
    for (int pos = 0; pos < n; pos += block) {
        const int len = std::min(block, n - pos);
        juce::AudioBuffer<float> b(2, len);
        for (int c = 0; c < 2; ++c) std::copy(x.begin() + pos, x.begin() + pos + len, b.getWritePointer(c));
        d.process(b, true, 0.0f, filter, 1.0f, legacy);
        if (pos >= n / 2) for (int i = 0; i < len; ++i) { const double y = b.getSample(0, i); e += y * y; ei += static_cast<double>(x[static_cast<size_t>(pos + i)]) * x[static_cast<size_t>(pos + i)]; ++cnt; }
    }
    return std::sqrt(e / std::max(1e-30, ei));
}
static double db(double g) { return 20.0 * std::log10(std::max(g, 1e-12)); }

// steady-state gain at Dist `dist`, small amplitude (linear clipper), Filter fully open
static double lfGain(double sr, double hz, float dist, bool legacy, float amp = 0.0003f) {
    DistortionPedal d; d.prepare(sr);
    const int n = static_cast<int>(sr * 1.0);
    double e = 0.0, ei = 0.0;
    for (int pos = 0; pos < n; pos += 512) {
        const int len = std::min(512, n - pos);
        juce::AudioBuffer<float> b(2, len);
        for (int i = 0; i < len; ++i) { const float v = amp * static_cast<float>(std::sin(2.0 * M_PI * hz * (pos + i) / sr)); b.setSample(0, i, v); b.setSample(1, i, v); }
        d.process(b, true, dist, 0.0f, 1.0f, legacy);
        if (pos >= n / 2) for (int i = 0; i < len; ++i) { const double y = b.getSample(0, i), x = amp * std::sin(2.0 * M_PI * hz * (pos + i) / sr); e += y * y; ei += x * x; }
    }
    return std::sqrt(e / ei);
}
// analytic RAT network 1 + R (Y1 + Y2) at f, R = 100 k * dist
static double ratGain(double hz, double dist, double f1) {
    const double R = 100000.0 * dist;
    const std::complex<double> j1(0.0, hz / f1), j2(0.0, hz / 1539.0);
    return std::abs(1.0 + (R / 560.0) * j1 / (1.0 + j1) + (R / 150.0) * j2 / (1.0 + j2));
}
static double hpf1Db(double hz, double fc) { return -10.0 * std::log10(1.0 + (fc / hz) * (fc / hz)); }
// amplitude of the harmonic h of f0 over the last 0.5 s (integer number of cycles), Goertzel, relative to the fundamental, dB
static double harmDb(const std::vector<float>& y, double sr, double f0, int h) {
    const int n = static_cast<int>(sr / 2), off = static_cast<int>(y.size()) - n;
    auto amp = [&](double f) { double re = 0, im = 0; for (int i = 0; i < n; ++i) { const double w = 2.0 * M_PI * f * i / sr; re += y[static_cast<size_t>(off + i)] * std::cos(w); im += y[static_cast<size_t>(off + i)] * std::sin(w); } return std::hypot(re, im) * 2.0 / n; };
    return db(amp(f0 * h) / amp(f0));
}

int main() {
    // 1. analytic 1st-order RC, gain at f relative to 1 kHz (HPF/network flat there), 3 sample rates x 9 positions
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int k = 0; k <= 8; ++k) {
            const float x = static_cast<float>(k) / 8.0f;
            const double fc = DistortionPedal::filterCutoffHz(x);
            const double ref = db(gainAt(sr, 1000.0, x, false));
            for (double f : {250.0, 2500.0, 5000.0, 8000.0}) {
                const double want = -10.0 * std::log10(1.0 + (f / fc) * (f / fc)) + 10.0 * std::log10(1.0 + (1000.0 / fc) * (1000.0 / fc));
                const double got = db(gainAt(sr, f, x, false)) - ref;
                // the 4x half-band keeps the passband flat well past 8 kHz; allow 0.35 dB (250 Hz carries the 80 Hz pre-HPF)
                check(std::abs(got - want) < (f < 300.0 ? 0.6 : 0.35), "RC curve", "sr=" + std::to_string(sr) + " x=" + std::to_string(x) + " f=" + std::to_string(f) + " got=" + std::to_string(got) + " want=" + std::to_string(want));
            }
        }
    // 2. law anchors from the measured reference (fc 24.5k/10.3k/2.57k/0.97k/0.47k at 0/.25/.5/.75/1, +-3 %; 0% is loosely measured)
    const double anchors[5][2] = {{0.0, 24549}, {0.25, 10328}, {0.5, 2565}, {0.75, 966}, {1.0, 472}};
    for (auto& a : anchors) { const double fc = DistortionPedal::filterCutoffHz(a[0]); check(std::abs(fc / a[1] - 1.0) < (a[0] == 0.0 ? 0.03 : 0.025), "fc anchor", "x=" + std::to_string(a[0]) + " fc=" + std::to_string(fc)); }
    check(DistortionPedal::filterCutoffHz(0.2) > DistortionPedal::filterCutoffHz(0.3), "fc monotonic falling");

    // 3. legacy law is still the 2nd-order 1200..9000 Hz filter and differs clearly from the RC at Filter 50 % / 8 kHz
    {
        const double fcOld = 1200.0 * std::pow(7.5, 0.5);   // Filter 50 %: 3286 Hz, Q 0.8 biquad low-pass
        auto oldDb = [&](double f) {   // RBJ low-pass, Q 0.8, 48 kHz (what SimpleBiquad::setLPF builds)
            const double w0 = 2.0 * M_PI * fcOld / 48000.0, al = std::sin(w0) / (2.0 * 0.8), c = std::cos(w0), w = 2.0 * M_PI * f / 48000.0;
            const std::complex<double> z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2.0 * w);
            const std::complex<double> num = (1 - c) / 2 * (1.0 + 2.0 * z1 + z2), den = (1 + al) - 2 * c * z1 + (1 - al) * z2;
            return 20.0 * std::log10(std::abs(num / den));
        };
        const double want = oldDb(8000.0) - oldDb(1000.0);
        const double got = db(gainAt(48000.0, 8000.0, 0.5f, true)) - db(gainAt(48000.0, 1000.0, 0.5f, true));
        check(std::abs(got - want) < 0.3, "legacy keeps the 2nd-order filter", "got=" + std::to_string(got) + " want=" + std::to_string(want));
        const double rc = db(gainAt(48000.0, 8000.0, 0.5f, false)) - db(gainAt(48000.0, 1000.0, 0.5f, false));
        check(std::abs(rc - got) > 3.0, "RC and legacy laws differ at 8 kHz", "rc=" + std::to_string(rc) + " legacy=" + std::to_string(got));
    }
    // 4. block-size invariance, reset on disable, finite and bounded knob sweep
    {
        for (bool legacy : {false, true}) {
            const double a = gainAt(48000.0, 3000.0, 0.7f, legacy, 64), b = gainAt(48000.0, 3000.0, 0.7f, legacy, 1024);
            check(std::abs(db(a) - db(b)) < 1e-3, "block invariance", std::string(legacy ? "legacy " : "rc ") + std::to_string(db(a)) + " vs " + std::to_string(db(b)));
        }
        DistortionPedal d1, d2; d1.prepare(48000.0); d2.prepare(48000.0);
        juce::AudioBuffer<float> w(2, 512), z(2, 512), a(2, 512), b(2, 512);
        for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) { w.setSample(c, i, 0.3f * std::sin(0.05f * i)); a.setSample(c, i, 0.1f * std::sin(0.11f * i)); }
        b.makeCopyOf(a); z.clear();
        d1.process(w, true, 1.0f, 0.8f, 0.5f);       // excite, then bypass, then the same block as a fresh instance sees
        d1.process(z, false, 1.0f, 0.8f, 0.5f);
        d1.process(a, true, 0.0f, 0.4f, 1.0f);
        d2.process(b, true, 0.0f, 0.4f, 1.0f);
        bool same = true; for (int i = 0; i < 512; ++i) same = same && a.getSample(0, i) == b.getSample(0, i);
        check(same, "disable resets the RC filter state (re-enable = fresh instance)");
        DistortionPedal d; d.prepare(96000.0);
        double maxStep = 0.0, prev = 0.0; bool finite = true; long n = 0;
        for (int blk = 0; blk < 600; ++blk) {
            juce::AudioBuffer<float> s(2, 256);
            for (int i = 0; i < 256; ++i) for (int c = 0; c < 2; ++c) s.setSample(c, i, 0.05f * std::sin(2.0f * 3.14159265f * 200.0f * static_cast<float>(n + i) / 96000.0f));
            d.process(s, true, 0.5f, static_cast<float>(blk % 100) / 100.0f, 0.5f);   // sawtooth knob 0..1 every 100 blocks (jump back at the wrap)
            for (int i = 0; i < 256; ++i) { const double y = s.getSample(0, i); finite = finite && std::isfinite(y); maxStep = std::max(maxStep, std::abs(y - prev)); prev = y; }
            n += 256;
        }
        check(finite, "knob sweep finite");
        check(maxStep < 0.05, "knob sweep has no click (max sample step)", std::to_string(maxStep));
    }
    // 5. low-frequency law (07-drt-lf)
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        // Dist 0: gain(f)/gain(1 kHz) = a 10 Hz 1st-order high-pass only (reference flat to 55 Hz)
        for (double hz : {30.0, 55.0, 110.0, 220.0}) {
            const double got = db(lfGain(sr, hz, 0.0f, false) / lfGain(sr, 1000.0, 0.0f, false)), want = hpf1Db(hz, 10.0) - hpf1Db(1000.0, 10.0);
            check(std::abs(got - want) < 0.06, "Dist 0 LF = 10 Hz 1st-order", std::to_string(sr) + " Hz sr, " + std::to_string(hz) + " Hz: " + std::to_string(got) + " vs " + std::to_string(want));
        }
        // Dist 50 %: network corner 115 Hz (plus the 10 Hz high-pass), relative to 220 Hz (far below the 1.5 kHz corner, where
        // the one-pole discretisation of network 2 is not exact)
        for (double hz : {55.0, 110.0}) {
            const double got = db(lfGain(sr, hz, 0.5f, false) / lfGain(sr, 220.0, 0.5f, false));
            const double want = db(ratGain(hz, 0.5, 115.0) / ratGain(220.0, 0.5, 115.0)) + hpf1Db(hz, 10.0) - hpf1Db(220.0, 10.0);
            check(std::abs(got - want) < 0.12, "Dist 50% LF = RAT network 115 Hz", std::to_string(sr) + " Hz sr, " + std::to_string(hz) + " Hz: " + std::to_string(got) + " vs " + std::to_string(want));
        }
    }
    // legacy keeps the 80 Hz 2nd-order high-pass: 55 Hz is ~7 dB down at Dist 0 and the new law is far above it
    {
        const double leg = db(lfGain(48000.0, 55.0, 0.0f, true) / lfGain(48000.0, 1000.0, 0.0f, true));
        const double neu = db(lfGain(48000.0, 55.0, 0.0f, false) / lfGain(48000.0, 1000.0, 0.0f, false));
        check(leg < -6.0 && leg > -8.5, "legacy keeps 80 Hz 2nd-order input high-pass", std::to_string(leg));
        check(neu - leg > 5.0, "new law differs from legacy at 55 Hz, Dist 0", std::to_string(neu) + " vs " + std::to_string(leg));
    }
    // H2 control: strong 220 Hz and 1 kHz tones at Dist 0, even harmonic <= -100 dBc (criterion of the archive check is -90)
    for (double hz : {220.0, 1000.0})
        for (float amp : {0.25f, 0.7f}) {
            DistortionPedal d; d.prepare(48000.0);
            std::vector<float> y;
            for (int pos = 0; pos < 48000; pos += 512) {
                juce::AudioBuffer<float> b(2, 512);
                for (int i = 0; i < 512; ++i) { const float v = amp * static_cast<float>(std::sin(2.0 * M_PI * hz * (pos + i) / 48000.0)); b.setSample(0, i, v); b.setSample(1, i, v); }
                d.process(b, true, 0.0f, 0.5f, 0.5f);
                for (int i = 0; i < 512; ++i) y.push_back(b.getSample(0, i));
            }
            const double h2 = harmDb(y, 48000.0, hz, 2);
            check(h2 < -100.0, "even harmonic H2 <= -100 dBc at Dist 0", std::to_string(hz) + " Hz amp " + std::to_string(amp) + ": " + std::to_string(h2));
        }
    // law switch mid-stream restarts cleanly (no NaN, no burst) and returns to the same sound
    {
        DistortionPedal d; d.prepare(48000.0);
        bool finite = true; double peak = 0.0;
        for (int blk = 0; blk < 200; ++blk) {
            juce::AudioBuffer<float> b(2, 256);
            for (int i = 0; i < 256; ++i) for (int c = 0; c < 2; ++c) b.setSample(c, i, 0.1f * std::sin(2.0f * 3.14159265f * 110.0f * static_cast<float>(blk * 256 + i) / 48000.0f));
            d.process(b, true, 0.5f, 0.5f, 0.5f, (blk / 50) % 2 == 1);
            for (int i = 0; i < 256; ++i) { const double v = b.getSample(0, i); finite = finite && std::isfinite(v); peak = std::max(peak, std::abs(v)); }
        }
        check(finite && peak < 1.0, "law switch mid-stream finite and bounded", std::to_string(peak));
    }
    std::cout << "drt_filter: " << gPass << " PASS, " << gFail << " FAIL\n";
    return gFail == 0 ? 0 : 1;
}
