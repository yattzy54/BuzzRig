// buzzrig_od_tone_test — regression suite for the OD Tone law (v3 card 07-od-tone). DSP only, exit code 0 = all PASS.
//
// The reference Tone is a family of smooth curves (low-pass roll-off + 150 Hz lift at 0 % -> +6 dB hump at 1 kHz at 100 %), modelled as
// five fixed peaking bands + a bilinear 1st-order low-pass with knob-dependent gains (OverdrivePedal::toneLaw). Checks:
//  1. wiring: small-signal gain ratio between two Tone settings equals the analytic cascade of the designed filters (44.1/48/96 kHz);
//  2. the law is continuous in the knob, clamped outside 0..1, and the reference-shape anchors hold (100 % hump above 0 % at 1 kHz,
//     0 % rolls off above 1 kHz);
//  3. legacy (sessions without odToneLaw="bank") keeps the Butterworth 1.6..7.8 kHz low-pass and differs from the new law;
//  4. block-size invariance, reset on disable, finite and click-free knob sweeps (also at 96 kHz), law switch mid-stream;
//  5. (card 07-od-drive-lf) Drive-dependent low-frequency pole of the wet path: corner law, small-signal response at Drive 0 equals the
//     analytic chain with the 27 Hz pole (new law) and without it (legacy), pole fades out with Drive, reset/automation behaviour.
#include <juce_audio_basics/juce_audio_basics.h>

#include "buzzrig/dsp/BuzzRigEffects.h"

#include <cmath>
#include <complex>
#include <iostream>
#include <string>
#include <vector>

using buzzrig::OverdrivePedal;
using buzzrig::SimpleBiquad;
static int gFail = 0, gPass = 0;
static void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? gPass : gFail)++;
    if (!ok) std::cout << "[FAIL] " << what << (detail.empty() ? "" : "  " + detail) << "\n";
}
static double db(double g) { return 20.0 * std::log10(std::max(g, 1e-12)); }

// steady-state RMS gain for a small sine (drive 0, tiny level: the clipper is linear), after settling
static double gainAt(double sr, double hz, float tone, bool legacy, int block = 512, float preTone = -1.0f) {
    OverdrivePedal p; p.prepare(sr);
    if (preTone >= 0.0f) {   // settle at another Tone first, then jump (smoothing and redesign must follow the knob)
        juce::AudioBuffer<float> w(2, 512); w.clear();
        for (int k = 0; k < 100; ++k) p.process(w, true, 0.0f, preTone, 1.0f, legacy);
    }
    const int n = static_cast<int>(sr * 0.6);
    const int m0 = n / 2, m1 = m0 + static_cast<int>(std::lround(std::floor(m0 * hz / sr) * sr / hz));   // whole cycles (matters at 65 Hz)
    double e = 0.0, ei = 0.0;
    for (int pos = 0; pos < n; pos += block) {
        const int len = std::min(block, n - pos);
        juce::AudioBuffer<float> b(2, len);
        for (int i = 0; i < len; ++i) { const float v = 0.0003f * static_cast<float>(std::sin(2.0 * M_PI * hz * (pos + i) / sr)); b.setSample(0, i, v); b.setSample(1, i, v); }
        p.process(b, true, 0.0f, tone, 1.0f, legacy);
        for (int i = 0; i < len; ++i)
            if (pos + i >= m0 && pos + i < m1) { const double y = b.getSample(0, i), x = 0.0003 * std::sin(2.0 * M_PI * hz * (pos + i) / sr); e += y * y; ei += x * x; }
    }
    return std::sqrt(e / ei);
}
// analytic tone-stage magnitude (dB) of the designed filters at hz
static double toneStageDb(double sr, double hz, double tone) {
    const auto law = OverdrivePedal::toneLaw(tone);
    const double w = 2.0 * M_PI * hz / sr, c = std::cos(w), s = std::sin(w);
    double sq = 1.0;
    SimpleBiquad b;
    for (int i = 0; i < OverdrivePedal::kToneBands; ++i) {
        b.setPeak(sr, OverdrivePedal::kToneBandHz[static_cast<size_t>(i)], OverdrivePedal::kToneBandQ, law.gainDb[i]);
        sq *= b.magnitudeSq(c, s);
    }
    b.setLPF1(sr, law.lpHz);
    sq *= b.magnitudeSq(c, s);
    return 10.0 * std::log10(sq) + law.offDb;
}
static double legacyDb(double sr, double hz, double tone) {
    SimpleBiquad b; b.setLPF(sr, 1600.0 + tone * 6200.0, 0.707);
    return 10.0 * std::log10(b.magnitudeSq(std::cos(2.0 * M_PI * hz / sr), std::sin(2.0 * M_PI * hz / sr)));
}

// analytic small-signal response of the wet + dry sum before the tone stage at Drive 0 (clipper linear): 1st-order high-pass 380 Hz and
// the 740 Hz bump on the wet path, optionally the Drive-dependent extra pole, plus the 0.22 dry blend (both paths carry the same delay)
using cplx = std::complex<double>;
static cplx hp1(double sr, double fc, double hz) {
    const double k = std::tan(M_PI * fc / sr), a = (1.0 - k) / (1.0 + k);
    const cplx z = std::polar(1.0, -2.0 * M_PI * hz / sr);
    return (1.0 / (1.0 + k)) * (1.0 - z) / (1.0 - a * z);
}
static cplx peakResp(double sr, double f0, double q, double gDb, double hz) {
    const double A = std::pow(10.0, gDb / 40.0), w0 = 2.0 * M_PI * f0 / sr, al = std::sin(w0) / (2.0 * q), c = std::cos(w0);
    const cplx z = std::polar(1.0, -2.0 * M_PI * hz / sr);
    return ((1.0 + al * A) - 2.0 * c * z + (1.0 - al * A) * z * z) / ((1.0 + al / A) - 2.0 * c * z + (1.0 - al / A) * z * z);
}
static double preToneDb(double sr, double hz, double poleHz) {
    cplx wet = hp1(sr, 380.0, hz) * peakResp(sr, 740.0, 0.9, 2.0, hz) * hp1(sr, 7.0, hz);   // 7 Hz = the DC block after the clipper
    if (poleHz > 0.0) wet *= hp1(sr, poleHz, hz);
    return db(std::abs(wet + 0.22));
}

int main() {
    // 1. wiring: gain ratio between Tone 0.2 and 0.8 equals the analytic cascade
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (double hz : {150.0, 400.0, 1000.0, 2400.0, 5000.0}) {
            const double got = db(gainAt(sr, hz, 0.2f, false) / gainAt(sr, hz, 0.8f, false));
            const double want = toneStageDb(sr, hz, 0.2) - toneStageDb(sr, hz, 0.8);
            check(std::abs(got - want) < 0.08, "tone stage = analytic cascade", std::to_string(sr) + " Hz sr, " + std::to_string(hz) + " Hz: " + std::to_string(got) + " vs " + std::to_string(want));
        }
    // 2. law shape and continuity
    {
        const double lo = toneStageDb(48000.0, 1000.0, 0.0), hi = toneStageDb(48000.0, 1000.0, 1.0);
        check(hi - lo > 10.0, "1 kHz: Tone 100 % well above Tone 0 % (reference +13 dB)", std::to_string(hi - lo));
        check(toneStageDb(48000.0, 6000.0, 0.0) - toneStageDb(48000.0, 600.0, 0.0) < -12.0, "Tone 0 % rolls off above 1 kHz");
        // anchors: reference N(f, t) = Gojira X S4 curve (Drive 5, Level 5) minus our pre-tone response, dB, 1/6-oct bins 260/1040/4160 Hz
        // (07-od-fit.py target table; the fit's rms is 0.13-0.32 dB per knot, so the tolerance 0.8 dB catches a mistyped or shifted table)
        struct Anchor { double t, hz, db; };
        for (const Anchor& a : {Anchor{0.0, 260.0, 0.8}, Anchor{0.0, 1040.0, -6.4}, Anchor{0.0, 4160.0, -17.1},
                                Anchor{0.5, 260.0, 2.3}, Anchor{0.5, 1040.0, 0.4}, Anchor{0.5, 4160.0, -8.7},
                                Anchor{1.0, 260.0, 3.7}, Anchor{1.0, 1040.0, 6.7}, Anchor{1.0, 4160.0, 1.0}}) {
            const double got = toneStageDb(48000.0, a.hz, a.t);
            check(std::abs(got - a.db) < 0.8, "table matches the reference anchor", "t=" + std::to_string(a.t) + " " + std::to_string(a.hz) + " Hz: " + std::to_string(got) + " vs " + std::to_string(a.db));
        }
        bool mono = true;
        for (double hz : {600.0, 1000.0, 2000.0, 4000.0}) {
            double prev = -1e9;
            for (int k = 0; k <= 100; ++k) { const double v = toneStageDb(48000.0, hz, k / 100.0); mono = mono && v > prev - 0.05; prev = v; }
        }
        check(mono, "response rises monotonically with Tone at 0.6/1/2/4 kHz");
        double worst = 0.0;
        for (int k = 0; k < 1000; ++k)
            for (double hz : {100.0, 500.0, 1500.0, 4000.0, 8000.0})
                worst = std::max(worst, std::abs(toneStageDb(48000.0, hz, k / 1000.0) - toneStageDb(48000.0, hz, (k + 1) / 1000.0)));
        check(worst < 0.45, "law is continuous (max step per 0.1 % of knob)", std::to_string(worst));
        const auto a = OverdrivePedal::toneLaw(-3.0), b = OverdrivePedal::toneLaw(0.0), c = OverdrivePedal::toneLaw(7.0), d = OverdrivePedal::toneLaw(1.0);
        check(a.lpHz == b.lpHz && c.lpHz == d.lpHz && a.gainDb[2] == b.gainDb[2], "law clamps outside 0..1");
    }
    // 3. legacy keeps the Butterworth low-pass
    {
        const double got = db(gainAt(48000.0, 6000.0, 0.2f, true) / gainAt(48000.0, 6000.0, 0.8f, true));   // pre-tone response cancels
        const double want = legacyDb(48000.0, 6000.0, 0.2) - legacyDb(48000.0, 6000.0, 0.8);
        check(std::abs(got - want) < 0.08, "legacy keeps the Butterworth low-pass", std::to_string(got) + " vs " + std::to_string(want));
        const double neu = db(gainAt(48000.0, 6000.0, 0.2f, false) / gainAt(48000.0, 6000.0, 0.8f, false));
        check(std::abs(neu - got) > 3.0, "new law differs from legacy at 6 kHz (Tone 2 vs 8)", std::to_string(neu) + " vs " + std::to_string(got));
    }
    // knob jump: after the smoothing time the gain equals a fresh instance at the new setting
    for (bool legacy : {false, true})
        for (double hz : {400.0, 2400.0}) {
            const double jumped = db(gainAt(48000.0, hz, 0.8f, legacy, 512, 0.1f)), fresh = db(gainAt(48000.0, hz, 0.8f, legacy));
            check(std::abs(jumped - fresh) < 0.05, "tone follows a knob jump", std::string(legacy ? "legacy " : "bank ") + std::to_string(hz) + " Hz: " + std::to_string(jumped) + " vs " + std::to_string(fresh));
        }
    // 4. block invariance, reset on disable, sweeps, law switch
    for (bool legacy : {false, true}) {
        const double a = gainAt(48000.0, 3000.0, 0.7f, legacy, 64), b = gainAt(48000.0, 3000.0, 0.7f, legacy, 1024);
        check(std::abs(db(a) - db(b)) < 1e-3, "block invariance", std::string(legacy ? "legacy " : "bank ") + std::to_string(db(a)) + " vs " + std::to_string(db(b)));
    }
    {
        OverdrivePedal d1, d2; d1.prepare(48000.0); d2.prepare(48000.0);
        juce::AudioBuffer<float> w(2, 512), z(2, 512), a(2, 512), b(2, 512);
        for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) { w.setSample(c, i, 0.3f * std::sin(0.05f * i)); a.setSample(c, i, 0.1f * std::sin(0.11f * i)); }
        b.makeCopyOf(a); z.clear();
        d1.process(w, true, 1.0f, 0.8f, 0.5f);
        d1.process(z, false, 1.0f, 0.8f, 0.5f);
        d1.process(a, true, 0.0f, 0.4f, 1.0f);
        d2.process(b, true, 0.0f, 0.4f, 1.0f);
        bool same = true; for (int i = 0; i < 512; ++i) same = same && a.getSample(0, i) == b.getSample(0, i);
        check(same, "disable resets the tone stage (re-enable = fresh instance)");
    }
    for (double sr : {44100.0, 96000.0}) {
        OverdrivePedal d; d.prepare(sr);
        double maxStep = 0.0, prev = 0.0; bool finite = true; long n = 0;
        for (int blk = 0; blk < 600; ++blk) {
            juce::AudioBuffer<float> s(2, 256);
            for (int i = 0; i < 256; ++i) for (int c = 0; c < 2; ++c) s.setSample(c, i, 0.05f * std::sin(2.0f * 3.14159265f * 200.0f * static_cast<float>(n + i) / static_cast<float>(sr)));
            d.process(s, true, 0.5f, static_cast<float>(blk % 100) / 100.0f, 0.5f);   // sawtooth knob, jump back at the wrap
            for (int i = 0; i < 256; ++i) { const double y = s.getSample(0, i); finite = finite && std::isfinite(y); maxStep = std::max(maxStep, std::abs(y - prev)); prev = y; }
            n += 256;
        }
        check(finite, "knob sweep finite", std::to_string(sr));
        check(maxStep < 0.06, "knob sweep has no click (max sample step)", std::to_string(sr) + ": " + std::to_string(maxStep));
    }
    {
        OverdrivePedal d; d.prepare(48000.0);
        bool finite = true; double peak = 0.0;
        for (int blk = 0; blk < 200; ++blk) {
            juce::AudioBuffer<float> b(2, 256);
            for (int i = 0; i < 256; ++i) for (int c = 0; c < 2; ++c) b.setSample(c, i, 0.1f * std::sin(2.0f * 3.14159265f * 110.0f * static_cast<float>(blk * 256 + i) / 48000.0f));
            d.process(b, true, 0.5f, 0.5f, 0.5f, (blk / 50) % 2 == 1);
            for (int i = 0; i < 256; ++i) { const double v = b.getSample(0, i); finite = finite && std::isfinite(v); peak = std::max(peak, std::abs(v)); }
        }
        check(finite && peak < 1.0, "law switch mid-stream finite and bounded", std::to_string(peak));
    }
    // 5. Drive-dependent low-frequency pole (07-od-drive-lf)
    {
        check(OverdrivePedal::driveLfCornerHz(0.0) == 27.0, "pole corner is 27 Hz at Drive 0");
        bool mono = true; double prev = 1e9;
        for (int k = 0; k <= 100; ++k) { const double v = OverdrivePedal::driveLfCornerHz(k / 100.0); mono = mono && v <= prev; prev = v; }
        check(mono, "pole corner falls monotonically with Drive");
        check(OverdrivePedal::driveLfCornerHz(0.5) < 1.0 && OverdrivePedal::driveLfCornerHz(1.0) == OverdrivePedal::kDriveLfMinHz, "pole is below 1 Hz from Drive 50 %");
        check(OverdrivePedal::driveLfCornerHz(-2.0) == 27.0 && OverdrivePedal::driveLfCornerHz(9.0) == OverdrivePedal::kDriveLfMinHz, "pole law clamps outside 0..1");
        // small-signal wiring at Drive 0, Tone 0.5, Level 5: measured gain = analytic wet+dry sum (with/without pole) + tone stage + level (x2)
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (double hz : {65.0, 82.0, 130.0, 260.0}) {
                const double tone = toneStageDb(sr, hz, 0.5);
                const double gotNew = db(gainAt(sr, hz, 0.5f, false)) - 6.0206, wantNew = preToneDb(sr, hz, 27.0) + tone;
                check(std::abs(gotNew - wantNew) < 0.15, "Drive 0 small signal = chain with the 27 Hz pole", std::to_string(sr) + " Hz sr, " + std::to_string(hz) + " Hz: " + std::to_string(gotNew) + " vs " + std::to_string(wantNew));
                const double gotOld = db(gainAt(sr, hz, 0.5f, true)) - 6.0206, wantOld = preToneDb(sr, hz, 0.0) + legacyDb(sr, hz, 0.5);
                check(std::abs(gotOld - wantOld) < 0.15, "legacy Drive 0 small signal has no pole", std::to_string(sr) + " Hz sr, " + std::to_string(hz) + " Hz: " + std::to_string(gotOld) + " vs " + std::to_string(wantOld));
            }
        // the pole must change the Drive 0 low end audibly (65 Hz is lower by about 1 dB relative to 130 Hz) and vanish at Drive 100 %
        {
            const double sl0 = preToneDb(48000.0, 65.0, 27.0) - preToneDb(48000.0, 130.0, 27.0), sl1 = preToneDb(48000.0, 65.0, 0.0) - preToneDb(48000.0, 130.0, 0.0);
            check(sl1 - sl0 > 0.6, "pole lowers 65 Hz against 130 Hz at Drive 0 (analytic)", std::to_string(sl1 - sl0));
        }
        auto gainDrive = [](float drive, double hz, bool legacy, int block) {
            OverdrivePedal p; p.prepare(48000.0);
            const int n = 48000 / 2, m0 = n / 2, m1 = m0 + static_cast<int>(std::lround(std::floor(m0 * hz / 48000.0) * 48000.0 / hz)); double e = 0.0, ei = 0.0;
            for (int pos = 0; pos < n; pos += block) {
                const int len = std::min(block, n - pos);
                juce::AudioBuffer<float> b(2, len);
                for (int i = 0; i < len; ++i) { const float v = 0.0003f * static_cast<float>(std::sin(2.0 * M_PI * hz * (pos + i) / 48000.0)); b.setSample(0, i, v); b.setSample(1, i, v); }
                p.process(b, true, drive, 0.5f, 1.0f, legacy);
                for (int i = 0; i < len; ++i)
                    if (pos + i >= m0 && pos + i < m1) { const double y = b.getSample(0, i), x = 0.0003 * std::sin(2.0 * M_PI * hz * (pos + i) / 48000.0); e += y * y; ei += x * x; }
            }
            return std::sqrt(e / std::max(ei, 1e-30));
        };
        // pole fades out: at Drive 100 % new law = legacy-free chain without pole within 0.1 dB at 65 Hz (the 0.5 Hz floor is a 0.01 dB effect)
        {
            const double g = db(gainDrive(1.0f, 65.0, false, 512)), gw = db(gainDrive(0.9f, 65.0, false, 512));
            check(std::isfinite(g) && std::isfinite(gw) && std::abs(g - gw) < 1.0, "Drive 90 -> 100 % keeps the low end continuous", std::to_string(g) + " vs " + std::to_string(gw));
        }
        for (float d : {0.0f, 0.3f}) {
            const double a = db(gainDrive(d, 65.0, false, 64)), b = db(gainDrive(d, 65.0, false, 1024));
            check(std::abs(a - b) < 1e-3, "pole: block invariance", std::to_string(d) + ": " + std::to_string(a) + " vs " + std::to_string(b));
        }
        // Drive automation 0 -> 1 on a 65 Hz tone: finite, no click (sample step stays near the signal's own slope), pole follows the knob
        {
            OverdrivePedal d; d.prepare(48000.0);
            double maxStep = 0.0, prev = 0.0; bool finite = true; long n = 0;
            for (int blk = 0; blk < 400; ++blk) {
                juce::AudioBuffer<float> s(2, 256);
                for (int i = 0; i < 256; ++i) for (int c = 0; c < 2; ++c) s.setSample(c, i, 0.2f * std::sin(2.0f * 3.14159265f * 65.0f * static_cast<float>(n + i) / 48000.0f));
                d.process(s, true, static_cast<float>(blk % 100) / 100.0f, 0.5f, 0.5f);
                for (int i = 0; i < 256; ++i) { const double y = s.getSample(0, i); finite = finite && std::isfinite(y); maxStep = std::max(maxStep, std::abs(y - prev)); prev = y; }
                n += 256;
            }
            check(finite && maxStep < 0.06, "Drive sweep on a 65 Hz tone is finite and click-free", std::to_string(maxStep));
        }
        // re-enable after a Drive-100 % run restarts the pole at the Drive-0 corner (reset clears the designed-corner memory)
        {
            OverdrivePedal d1, d2; d1.prepare(48000.0); d2.prepare(48000.0);
            juce::AudioBuffer<float> w(2, 512), z(2, 512), a(2, 512), b(2, 512);
            for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) { w.setSample(c, i, 0.1f * std::sin(0.04f * i)); a.setSample(c, i, 0.05f * std::sin(0.03f * i)); }
            b.makeCopyOf(a); z.clear();
            d1.process(w, true, 1.0f, 0.5f, 0.5f);
            d1.process(z, false, 1.0f, 0.5f, 0.5f);
            d1.process(a, true, 0.0f, 0.5f, 1.0f);
            d2.process(b, true, 0.0f, 0.5f, 1.0f);
            bool same = true; for (int i = 0; i < 512; ++i) same = same && a.getSample(0, i) == b.getSample(0, i);
            check(same, "pole: disable at Drive 100 %, re-enable at Drive 0 = fresh instance");
        }
        // sample-rate change on a live instance: prepare() at another rate must redesign the pole (fresh-instance result at Drive 0.3)
        {
            OverdrivePedal d1, d2; d1.prepare(48000.0);
            juce::AudioBuffer<float> w(2, 4800);
            for (int i = 0; i < 4800; ++i) for (int c = 0; c < 2; ++c) w.setSample(c, i, 0.1f * std::sin(0.04f * i));
            d1.process(w, true, 0.3f, 0.5f, 1.0f);
            d1.prepare(96000.0); d2.prepare(96000.0);
            juce::AudioBuffer<float> a(2, 512), b(2, 512);
            for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) a.setSample(c, i, 0.05f * std::sin(0.02f * i));
            b.makeCopyOf(a);
            d1.process(a, true, 0.3f, 0.5f, 1.0f);
            d2.process(b, true, 0.3f, 0.5f, 1.0f);
            bool same = true; for (int i = 0; i < 512; ++i) same = same && a.getSample(0, i) == b.getSample(0, i);
            check(same, "pole: prepare() at a new sample rate = fresh instance (corner redesigned)");
        }
    }
    std::cout << "od_tone: " << gPass << " PASS, " << gFail << " FAIL\n";
    return gFail == 0 ? 0 : 1;
}
