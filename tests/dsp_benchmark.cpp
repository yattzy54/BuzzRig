#include "dsp/PolyPitchEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

using namespace polypitch;

namespace {
constexpr double kTwoPi = 6.28318530717958647692;

// Measure dominant frequency via parabolic-interpolated Blackman-Harris FFT
double measurePeakFrequency(const std::vector<float>& sig, double sr, int startIdx, int len,
                            double searchMinHz, double searchMaxHz, double* outPeakDb = nullptr) {
    int fftSize = 1;
    while (fftSize < len) fftSize <<= 1;
    if (fftSize > 32768) fftSize = 32768;
    const int useLen = std::min(len, fftSize);

    RealFFT fft(fftSize);
    std::vector<float> buf(static_cast<size_t>(fftSize), 0.0f);
    for (int i = 0; i < useLen; ++i) {
        double a = kTwoPi * i / (useLen - 1);
        double w = 0.35875 - 0.48829 * std::cos(a) + 0.14128 * std::cos(2.0 * a) - 0.01168 * std::cos(3.0 * a);
        buf[static_cast<size_t>(i)] = sig[static_cast<size_t>(startIdx + i)] * static_cast<float>(w);
    }

    std::vector<float> re(static_cast<size_t>(fft.numBins()));
    std::vector<float> im(static_cast<size_t>(fft.numBins()));
    fft.forward(buf.data(), re.data(), im.data());

    const double binHz = sr / static_cast<double>(fftSize);
    const int kMin = std::max(1, static_cast<int>(std::floor(searchMinHz / binHz)));
    const int kMax = std::min(fft.numBins() - 2, static_cast<int>(std::ceil(searchMaxHz / binHz)));

    int bestK = kMin;
    double bestMag = -1.0;
    for (int k = kMin; k <= kMax; ++k) {
        double m = std::hypot(re[static_cast<size_t>(k)], im[static_cast<size_t>(k)]);
        if (m > bestMag) {
            bestMag = m;
            bestK = k;
        }
    }

    auto magAt = [&](int k) {
        return std::hypot(static_cast<double>(re[static_cast<size_t>(k)]),
                          static_cast<double>(im[static_cast<size_t>(k)]));
    };
    double lL = std::log(magAt(bestK - 1) + 1e-12);
    double lC = std::log(magAt(bestK) + 1e-12);
    double lR = std::log(magAt(bestK + 1) + 1e-12);
    double denom = lL - 2.0 * lC + lR;
    double delta = (std::abs(denom) > 1e-12) ? (0.5 * (lL - lR) / denom) : 0.0;
    delta = std::clamp(delta, -0.5, 0.5);

    if (outPeakDb) {
        *outPeakDb = 20.0 * std::log10(std::max(bestMag / (0.18 * useLen), 1e-12));
    }
    return (static_cast<double>(bestK) + delta) * binHz;
}

// Measure true spectral SNR & SFDR (spurious-free dynamic range) of a shifted pure tone
void measureTonePurity(const std::vector<float>& sig, double sr, double expectedHz,
                       double& outMeasuredHz, double& outSnrDb, double& outSfdrDb) {
    const int N = 32768;
    RealFFT fft(N);
    std::vector<float> buf(static_cast<size_t>(N));
    for (int i = 0; i < N; ++i) {
        double a = kTwoPi * i / (N - 1);
        double w = 0.35875 - 0.48829 * std::cos(a) + 0.14128 * std::cos(2.0 * a) - 0.01168 * std::cos(3.0 * a);
        buf[static_cast<size_t>(i)] = sig[static_cast<size_t>(16384 + i)] * static_cast<float>(w);
    }
    std::vector<float> re(static_cast<size_t>(fft.numBins()));
    std::vector<float> im(static_cast<size_t>(fft.numBins()));
    fft.forward(buf.data(), re.data(), im.data());

    const double binHz = sr / static_cast<double>(N);
    const int targetBin = static_cast<int>(std::round(expectedHz / binHz));

    int bestK = std::clamp(targetBin, 2, N / 2 - 2);
    double bestM = 0.0;
    for (int k = std::max(2, targetBin - 8); k <= std::min(N / 2 - 2, targetBin + 8); ++k) {
        double m = std::hypot(re[static_cast<size_t>(k)], im[static_cast<size_t>(k)]);
        if (m > bestM) {
            bestM = m;
            bestK = k;
        }
    }
    auto magAt = [&](int k) {
        return std::hypot(static_cast<double>(re[static_cast<size_t>(k)]),
                          static_cast<double>(im[static_cast<size_t>(k)]));
    };
    double lL = std::log(magAt(bestK - 1) + 1e-12);
    double lC = std::log(magAt(bestK) + 1e-12);
    double lR = std::log(magAt(bestK + 1) + 1e-12);
    double denom = lL - 2.0 * lC + lR;
    double delta = (std::abs(denom) > 1e-12) ? std::clamp(0.5 * (lL - lR) / denom, -0.5, 0.5) : 0.0;
    outMeasuredHz = (static_cast<double>(bestK) + delta) * binHz;

    double sigE = 0.0, noiseE = 0.0, maxSpurE = 0.0;
    for (int k = 2; k < N / 2 - 2; ++k) {
        double e = static_cast<double>(re[static_cast<size_t>(k)]) * re[static_cast<size_t>(k)]
                 + static_cast<double>(im[static_cast<size_t>(k)]) * im[static_cast<size_t>(k)];
        if (std::abs(k - bestK) <= 6) {
            sigE += e;
        } else {
            noiseE += e;
            maxSpurE = std::max(maxSpurE, e);
        }
    }
    outSnrDb = 10.0 * std::log10(sigE / std::max(noiseE, 1e-24));
    outSfdrDb = 10.0 * std::log10(sigE / std::max(maxSpurE, 1e-24));
}

// Synthesize a realistic plucked guitar chord (harmonics + pickup resonance + pick transient)
std::vector<float> synthGuitarChord(const std::vector<double>& freqs, double sr, double seconds,
                                    double pickAttackTime = 0.05) {
    const int N = static_cast<int>(sr * seconds);
    std::vector<float> out(static_cast<size_t>(N), 0.0f);
    const int attackSample = static_cast<int>(sr * pickAttackTime);

    uint32_t rng = 0xCAFEBABEu;
    auto randFloat = [&]() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (static_cast<float>(rng & 0xFFFFu) / 32768.0f) - 1.0f;
    };

    for (int n = attackSample; n < N; ++n) {
        const double t = static_cast<double>(n - attackSample) / sr;
        double sample = 0.0;

        if (t < 0.008) {
            double env = std::exp(-t / 0.0018);
            sample += 0.35 * env * randFloat();
        }

        for (double f0 : freqs) {
            for (int h = 1; h <= 16; ++h) {
                double fh = f0 * h;
                if (fh > 0.42 * sr) break;
                double decay = std::exp(-t * (1.1 + 0.0006 * fh));
                double pickup = 1.0 / (1.0 + std::pow(fh / 4200.0, 3.0));
                pickup *= (1.0 + 0.8 * std::exp(-std::pow((fh - 3000.0) / 900.0, 2.0)));
                double amp = (1.0 / std::pow(static_cast<double>(h), 0.85)) * pickup * decay;
                sample += amp * std::sin(kTwoPi * fh * t);
            }
        }
        out[static_cast<size_t>(n)] = static_cast<float>(sample * 0.22 / std::sqrt(static_cast<double>(freqs.size())));
    }
    return out;
}

void processMono(PolyPitchEngine& engine, const std::vector<float>& in, std::vector<float>& out, int blockSize = 128) {
    out.assign(in.size(), 0.0f);
    const int N = static_cast<int>(in.size());
    for (int pos = 0; pos < N; pos += blockSize) {
        int n = std::min(blockSize, N - pos);
        const float* inPtrs[1] = {in.data() + pos};
        float* outPtrs[1] = {out.data() + pos};
        engine.process(inPtrs, outPtrs, 1, n);
    }
}
} // namespace

int main() {
    constexpr double sr = 48000.0;
    int failures = 0;

    std::printf("=== PolyPitchEngine Objective DSP Verification Suite ===\n\n");

    // -------------------------------------------------------------------------
    // TEST 1: RealFFT exact round-trip & DFT phase accuracy
    // -------------------------------------------------------------------------
    {
        RealFFT fft(4096);
        std::vector<float> x(4096), re(2049), im(2049), y(4096);
        for (int n = 0; n < 4096; ++n)
            x[static_cast<size_t>(n)] = std::cos(static_cast<float>(kTwoPi * 73.0 * n / 4096.0 + 0.75));
        fft.forward(x.data(), re.data(), im.data());
        fft.inverse(re.data(), im.data(), y.data());

        double maxErr = 0.0;
        for (int n = 0; n < 4096; ++n)
            maxErr = std::max(maxErr, std::abs(static_cast<double>(x[static_cast<size_t>(n)] - y[static_cast<size_t>(n)])));
        double phaseErr = std::abs(std::atan2(im[73], re[73]) - 0.75);
        std::printf("[Test 1] RealFFT 4096 round-trip max err: %.2e, DFT phase err: %.2e rad\n", maxErr, phaseErr);
        if (maxErr > 1e-5 || phaseErr > 1e-4) {
            std::printf("  FAIL!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // TEST 2: Exact COLA & Identity Reconstruction at 0 Semitones (All 3 Modes)
    // -------------------------------------------------------------------------
    const QualityMode modes[3] = {QualityMode::Tight, QualityMode::Balanced, QualityMode::Ultra};
    const char* modeNames[3] = {"Tight", "Balanced", "Ultra"};
    for (int m = 0; m < 3; ++m) {
        PolyPitchEngine eng;
        eng.prepare(sr, 1, modes[m]);
        EngineParams p;
        p.mode = modes[m];
        p.semitones = 0.0f;
        p.mix = 1.0f;
        eng.setParams(p);

        auto chord = synthGuitarChord({82.41, 123.47, 164.81, 207.65}, sr, 0.6);
        std::vector<float> out;
        processMono(eng, chord, out, 128);

        const int lat = eng.getLatencySamples();
        double errEnergy = 0.0, sigEnergy = 0.0;
        for (size_t i = static_cast<size_t>(lat) + 4096; i < chord.size(); ++i) {
            double ref = chord[i - static_cast<size_t>(lat)];
            double diff = out[i] - ref;
            errEnergy += diff * diff;
            sigEnergy += ref * ref;
        }
        double snrDb = 10.0 * std::log10(sigEnergy / std::max(errEnergy, 1e-24));
        std::printf("[Test 2] Identity COLA (%-8s, latency=%4d smp / %5.2f ms): SNR = %.1f dB\n",
                    modeNames[m], lat, eng.getLatencyMs(), snrDb);
        if (snrDb < 100.0) {
            std::printf("  FAIL: Expected >100 dB identity SNR!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // TEST 3: Pitch Accuracy, Spectral SNR & SFDR across -12..+12 Semitones
    // -------------------------------------------------------------------------
    {
        const float shifts[] = {-12.0f, -7.0f, -5.0f, -2.0f, -1.0f, +1.0f, +3.0f, +5.0f, +7.0f, +12.0f};
        double maxCentErr = 0.0;
        double minSnrLow = 1e9, minSnrMid = 1e9;

        std::printf("\n[Test 3] Spectral Purity & Pitch Accuracy Sweep (Balanced mode, 16 ms latency):\n");
        for (float st : shifts) {
            for (double f0 : {110.0, 440.0}) {
                PolyPitchEngine eng;
                eng.prepare(sr, 1, QualityMode::Balanced);
                EngineParams p;
                p.semitones = st;
                p.formantPreserve = 0.0f;
                eng.setParams(p);

                const double expectedF = f0 * std::pow(2.0, st / 12.0);
                std::vector<float> in(static_cast<size_t>(sr * 1.2));
                for (size_t i = 0; i < in.size(); ++i)
                    in[i] = 0.5f * std::sin(static_cast<float>(kTwoPi * f0 * i / sr));

                std::vector<float> out;
                processMono(eng, in, out, 128);

                double measF = 0.0, snrDb = 0.0, sfdrDb = 0.0;
                measureTonePurity(out, sr, expectedF, measF, snrDb, sfdrDb);
                double centErr = std::abs(1200.0 * std::log2(measF / expectedF));
                maxCentErr = std::max(maxCentErr, centErr);
                if (f0 < 200.0) minSnrLow = std::min(minSnrLow, snrDb);
                else minSnrMid = std::min(minSnrMid, snrDb);

                if (f0 == 110.0) {
                    std::printf("  Shift %+5.1f st | 110Hz->%6.2fHz (err=%.2fc, SNR=%4.1fdB, SFDR=%4.1fdB)",
                                st, measF, centErr, snrDb, sfdrDb);
                } else {
                    std::printf(" | 440Hz->%7.2fHz (err=%.2fc, SNR=%4.1fdB, SFDR=%4.1fdB)\n",
                                measF, centErr, snrDb, sfdrDb);
                }
            }
        }
        std::printf("[Test 3] Summary: max err=%.2f cents, min SNR @110Hz=%.1f dB, min SNR @440Hz=%.1f dB\n",
                    maxCentErr, minSnrLow, minSnrMid);
        if (maxCentErr > 2.0 || minSnrLow < 40.0 || minSnrMid < 55.0) {
            std::printf("  FAIL: Spectral purity or pitch accuracy below studio target!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // TEST 4: Polyphonic Guitar Chords (Power Chord, Open Em, Major7)
    // -------------------------------------------------------------------------
    {
        double ratio = std::pow(2.0, -5.0 / 12.0);

        // 4a: Metal Power Chord (E2 + B2 + E3 -> B1 + F#2 + B2, -5 st) in Tight mode (10.6 ms!)
        {
            const std::vector<double> power = {82.41, 123.47, 164.81};
            auto sig = synthGuitarChord(power, sr, 1.2, 0.05);
            PolyPitchEngine eng;
            eng.prepare(sr, 1, QualityMode::Tight);
            EngineParams p;
            p.mode = QualityMode::Tight;
            p.semitones = -5.0f;
            p.formantPreserve = 0.65f;
            p.transientPreserve = 0.85f;
            eng.setParams(p);

            std::vector<float> out;
            processMono(eng, sig, out, 128);
            double maxErr = 0.0;
            std::printf("\n[Test 4a] Metal Power Chord E5 shifted -5 st -> B5 (Tight, 10.6 ms):\n");
            for (double f0 : power) {
                double target = f0 * ratio;
                double peakDb = -120.0;
                double meas = measurePeakFrequency(out, sr, 12000, 32768, target * 0.95, target * 1.05, &peakDb);
                double errCents = std::abs(1200.0 * std::log2(meas / target));
                maxErr = std::max(maxErr, errCents);
                std::printf("  String %6.2f Hz -> target %6.2f Hz, meas %6.2f Hz (err=%4.2f cents, lvl=%5.1f dB)\n",
                            f0, target, meas, errCents, peakDb);
            }
            if (maxErr > 12.0) {
                std::printf("  FAIL: Power chord error > 12 cents in Tight (10.6 ms) mode!\n");
                ++failures;
            }
        }

        // 4b: 6-String Open Em Guitar Chord (E2, B2, E3, G3, B3, E4 -> B minor, -5 st) in Ultra mode (21 ms)
        {
            const std::vector<double> openEm = {82.41, 123.47, 164.81, 196.00, 246.94, 329.63};
            auto chord = synthGuitarChord(openEm, sr, 1.2, 0.05);
            PolyPitchEngine eng;
            eng.prepare(sr, 1, QualityMode::Ultra);
            EngineParams p;
            p.mode = QualityMode::Ultra;
            p.semitones = -5.0f;
            p.formantPreserve = 0.65f;
            p.transientPreserve = 0.85f;
            eng.setParams(p);

            std::vector<float> out;
            processMono(eng, chord, out, 128);
            double maxErr = 0.0;
            std::printf("[Test 4b] 6-String Open Em Chord shifted -5 st (Ultra, 21 ms):\n");
            for (double f0 : openEm) {
                double target = f0 * ratio;
                double peakDb = -120.0;
                double meas = measurePeakFrequency(out, sr, 12000, 32768, target * 0.95, target * 1.05, &peakDb);
                double errCents = std::abs(1200.0 * std::log2(meas / target));
                maxErr = std::max(maxErr, errCents);
                std::printf("  String %6.2f Hz -> target %6.2f Hz, meas %6.2f Hz (err=%4.2f cents, lvl=%5.1f dB)\n",
                            f0, target, meas, errCents, peakDb);
            }
            if (maxErr > 7.0) {
                std::printf("  FAIL: 6-string Open Em chord error > 7 cents in Ultra mode!\n");
                ++failures;
            }
        }

        // 4c: Jazz A Major7 Chord (A2=110, E3=164.81, G#3=207.65, C#4=277.18, E4=329.63) shifted -3 st (Balanced, 16 ms)
        {
            const std::vector<double> amaj7 = {110.00, 164.81, 207.65, 277.18, 329.63};
            auto chord = synthGuitarChord(amaj7, sr, 1.2, 0.05);
            PolyPitchEngine eng;
            eng.prepare(sr, 1, QualityMode::Balanced);
            EngineParams p;
            p.mode = QualityMode::Balanced;
            p.semitones = -3.0f;
            p.formantPreserve = 0.65f;
            p.transientPreserve = 0.85f;
            eng.setParams(p);

            std::vector<float> out;
            processMono(eng, chord, out, 128);
            double r3 = std::pow(2.0, -3.0 / 12.0);
            double maxErr = 0.0;
            std::printf("[Test 4c] 5-Voice Amaj7 Chord shifted -3 st (Balanced, 16 ms):\n");
            for (double f0 : amaj7) {
                double target = f0 * r3;
                double peakDb = -120.0;
                double meas = measurePeakFrequency(out, sr, 12000, 32768, target * 0.95, target * 1.05, &peakDb);
                double errCents = std::abs(1200.0 * std::log2(meas / target));
                maxErr = std::max(maxErr, errCents);
                std::printf("  Voice  %6.2f Hz -> target %6.2f Hz, meas %6.2f Hz (err=%4.2f cents, lvl=%5.1f dB)\n",
                            f0, target, meas, errCents, peakDb);
            }
            if (maxErr > 6.0) {
                std::printf("  FAIL: Amaj7 chord error > 6 cents in Balanced mode!\n");
                ++failures;
            }
        }
    }

    // -------------------------------------------------------------------------
    // TEST 5: Transient Pre-Echo & Attack Tightness (Palm-Mute Pick Attack)
    // -------------------------------------------------------------------------
    {
        auto chug = synthGuitarChord({82.41, 123.47}, sr, 0.4, 0.15);
        PolyPitchEngine eng;
        eng.prepare(sr, 1, QualityMode::Tight);
        EngineParams p;
        p.mode = QualityMode::Tight;
        p.semitones = -4.0f;
        p.transientPreserve = 0.9f;
        eng.setParams(p);

        std::vector<float> out;
        processMono(eng, chug, out, 128);

        const int onsetIdx = static_cast<int>(0.15 * sr) + eng.getLatencySamples();
        double preEnergy = 0.0, postEnergy = 0.0;
        const int span = static_cast<int>(0.015 * sr);
        for (int i = 0; i < span; ++i) {
            double sPre = out[static_cast<size_t>(onsetIdx - span + i)];
            double sPost = out[static_cast<size_t>(onsetIdx + i)];
            preEnergy += sPre * sPre;
            postEnergy += sPost * sPost;
        }
        double preEchoDb = 10.0 * std::log10(std::max(preEnergy, 1e-18) / std::max(postEnergy, 1e-18));
        std::printf("\n[Test 5] Palm-Mute Transient Pre-Echo (-4 st, Tight 10.6 ms): %.1f dB\n", preEchoDb);
        if (preEchoDb > -20.0) {
            std::printf("  FAIL: Pre-echo too high!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // TEST 6: Stereo Phase Coherence (Double-Tracked Wide Guitar)
    // -------------------------------------------------------------------------
    {
        auto left = synthGuitarChord({110.0, 164.81, 220.0}, sr, 0.8, 0.05);
        std::vector<float> right(left.size(), 0.0f);
        for (size_t i = 12; i < left.size(); ++i)
            right[i] = 0.9f * left[i - 12];

        PolyPitchEngine eng;
        eng.prepare(sr, 2, QualityMode::Balanced);
        EngineParams p;
        p.semitones = -3.0f;
        p.stereoLink = true;
        eng.setParams(p);

        std::vector<float> outL(left.size()), outR(right.size());
        for (size_t pos = 0; pos < left.size(); pos += 128) {
            int n = static_cast<int>(std::min<size_t>(128, left.size() - pos));
            const float* inP[2] = {left.data() + pos, right.data() + pos};
            float* outP[2] = {outL.data() + pos, outR.data() + pos};
            eng.process(inP, outP, 2, n);
        }

        double num = 0.0, denL = 0.0, denR = 0.0;
        for (size_t i = 12000; i < 32000; ++i) {
            double l = outL[i];
            double r = outR[i + 12];
            num += l * r;
            denL += l * l;
            denR += r * r;
        }
        double corr = num / std::sqrt(denL * denR + 1e-18);
        std::printf("[Test 6] Stereo-Linked Phase Coherence (-3 st): cross-corr = %.4f\n", corr);
        if (corr < 0.92) {
            std::printf("  FAIL: Stereo coherence degraded!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // TEST 7: Real-Time CPU Performance Benchmark (Stereo @ 48 kHz, 128-sample blocks)
    // -------------------------------------------------------------------------
    for (int m = 0; m < 3; ++m) {
        PolyPitchEngine eng;
        eng.prepare(sr, 2, modes[m]);
        EngineParams p;
        p.mode = modes[m];
        p.semitones = -5.0f;
        p.formantPreserve = 0.7f;
        p.transientPreserve = 0.85f;
        eng.setParams(p);

        auto sig = synthGuitarChord({82.41, 123.47, 164.81, 246.94}, sr, 2.0);
        std::vector<float> outL(sig.size()), outR(sig.size());

        auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos < sig.size(); pos += 128) {
            int n = static_cast<int>(std::min<size_t>(128, sig.size() - pos));
            const float* inP[2] = {sig.data() + pos, sig.data() + pos};
            float* outP[2] = {outL.data() + pos, outR.data() + pos};
            eng.process(inP, outP, 2, n);
        }
        auto t1 = std::chrono::steady_clock::now();
        double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        double cpuPct = (elapsedMs / 2000.0) * 100.0;
        std::printf("[Test 7] Stereo CPU Benchmark (%-8s @ 48 kHz): %5.2f ms for 2.0s audio (%.2f%% real-time CPU)\n",
                    modeNames[m], elapsedMs, cpuPct);
    }

    // -------------------------------------------------------------------------
    // TEST 8: Rapid Pitch-Pedal Automation Stress Test (-12 -> +12 -> 0 st)
    // -------------------------------------------------------------------------
    {
        auto sig = synthGuitarChord({82.41, 123.47, 164.81}, sr, 1.0, 0.02);
        PolyPitchEngine eng;
        eng.prepare(sr, 2, QualityMode::Balanced);
        EngineParams p;
        p.formantPreserve = 0.65f;
        p.transientPreserve = 0.85f;

        bool finiteOk = true;
        float maxAbs = 0.0f;
        std::vector<float> outL(128), outR(128);
        for (size_t pos = 0; pos + 128 <= sig.size(); pos += 128) {
            float progress = static_cast<float>(pos) / static_cast<float>(sig.size());
            p.semitones = -12.0f + 24.0f * std::sin(progress * 3.14159265f);
            eng.setParams(p);
            const float* inP[2] = {sig.data() + pos, sig.data() + pos};
            float* outP[2] = {outL.data(), outR.data()};
            eng.process(inP, outP, 2, 128);
            for (int i = 0; i < 128; ++i) {
                if (!std::isfinite(outL[i]) || !std::isfinite(outR[i]))
                    finiteOk = false;
                maxAbs = std::max(maxAbs, std::max(std::abs(outL[i]), std::abs(outR[i])));
            }
        }
        std::printf("[Test 8] Pitch-Pedal Automation Sweep (-12..+12 st): finite=%s, peak=%.3f\n",
                    finiteOk ? "YES" : "NO", maxAbs);
        if (!finiteOk || maxAbs > 4.0f) {
            std::printf("  FAIL: Non-finite or unstable output during pitch glide!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // TEST 9: CHUG Mode (Sub-Bass Tightening, Dynamic Palm-Mute Control & Clickless Toggle)
    // -------------------------------------------------------------------------
    {
        auto measureRmsDb = [](const std::vector<float>& v, size_t start, size_t end) {
            double e = 0.0;
            for (size_t i = start; i < end; ++i)
                e += static_cast<double>(v[i]) * v[i];
            return 10.0 * std::log10(e / static_cast<double>(std::max<size_t>(1, end - start)) + 1e-18);
        };

        auto runTone = [&](double freqHz, bool chug) {
            std::vector<float> in(static_cast<size_t>(sr * 0.5));
            for (size_t i = 0; i < in.size(); ++i)
                in[i] = 0.4f * std::sin(static_cast<float>(kTwoPi * freqHz * i / sr));
            PolyPitchEngine eng;
            eng.prepare(sr, 1, QualityMode::Balanced);
            EngineParams p;
            p.semitones = 0.0f;
            p.chugMode = chug;
            eng.setParams(p);
            std::vector<float> out;
            processMono(eng, in, out, 128);
            return std::pair<double, float>{measureRmsDb(out, static_cast<size_t>(sr * 0.2), out.size()),
                                            eng.getLastChugActivity()};
        };

        const auto [subOffDb, subOffAct] = runTone(40.0, false);
        const auto [subOnDb,  subOnAct]  = runTone(40.0, true);
        const auto [boomOffDb, boomOffAct] = runTone(185.0, false);
        const auto [boomOnDb,  boomOnAct]  = runTone(185.0, true);
        const auto [biteOffDb, biteOffAct] = runTone(1750.0, false);
        const auto [biteOnDb,  biteOnAct]  = runTone(1750.0, true);

        const double subDeltaDb  = subOnDb - subOffDb;
        const double boomDeltaDb = boomOnDb - boomOffDb;
        const double biteDeltaDb = biteOnDb - biteOffDb;

        // Clickless mid-stream CHUG toggle stability test
        auto riff = synthGuitarChord({82.41, 123.47, 164.81}, sr, 0.8, 0.05);
        PolyPitchEngine eng;
        eng.prepare(sr, 2, QualityMode::Tight);
        EngineParams p;
        p.mode = QualityMode::Tight;
        p.semitones = -5.0f;
        p.chugMode = false;
        bool finiteOk = true;
        float maxStep = 0.0f;
        float prevSample = 0.0f;
        std::vector<float> outL(128), outR(128);
        for (size_t pos = 0; pos + 128 <= riff.size(); pos += 128) {
            p.chugMode = ((pos / 4096) % 2 == 1);
            eng.setParams(p);
            const float* inP[2] = {riff.data() + pos, riff.data() + pos};
            float* outP[2] = {outL.data(), outR.data()};
            eng.process(inP, outP, 2, 128);
            for (int i = 0; i < 128; ++i) {
                if (!std::isfinite(outL[i]) || !std::isfinite(outR[i]))
                    finiteOk = false;
                maxStep = std::max(maxStep, std::abs(outL[i] - prevSample));
                prevSample = outL[i];
            }
        }

        std::printf("[Test 9] CHUG Shaper: 40Hz=%.1f dB, 185Hz(boom)=%.1f dB (act=%.2f), 1.75kHz(bite)=%+.1f dB | toggle finite=%s\n",
                    subDeltaDb, boomDeltaDb, boomOnAct, biteDeltaDb, finiteOk ? "YES" : "NO");
        (void)subOffAct; (void)subOnAct; (void)boomOffAct; (void)biteOffAct; (void)biteOnAct;
        if (subDeltaDb > -6.0 || boomDeltaDb > -3.0 || boomOnAct < 0.25f || biteDeltaDb < 1.0 || !finiteOk || maxStep > 1.5f) {
            std::printf("  FAIL: CHUG response or toggle stability out of spec!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // Test 10: HQ hard-stop tail (09-hq-stop). After a 3 ms hard stop the shifted frames must not keep ringing:
    // the support gate in PolyPitchEngine has to cut the smeared note. Level 30-60 ms after the stop relative
    // to the last 0.3 s of the (decaying) note. Pre-gate engine: -26.6 / -38.2 / -45.0 dB; with gate -33.4 / -45.0 / -61.0 dB.
    // -------------------------------------------------------------------------
    {
        struct StopCase { double f0; float st; double limitDb; };
        const StopCase cases[] = {{82.4, -12.0f, -31.0}, {110.0, -5.0f, -42.0}, {196.0, 7.0f, -52.0}};
        bool allOk = true;
        double worst = -200.0;
        for (const auto& c : cases) {
            const int noteN = static_cast<int>(sr * 1.0), stopN = static_cast<int>(sr * 0.003);
            const size_t total = static_cast<size_t>(sr * 2.0);
            std::vector<float> in(total, 0.0f);
            uint32_t rng = 12345u;
            double ph[12];
            for (double& v : ph) { rng = rng * 1664525u + 1013904223u; v = 6.2831853 * (rng >> 8) / 16777216.0; }
            double pk = 1e-9;
            for (int i = 0; i < noteN; ++i) {
                double t = i / sr, v = 0.0;
                for (int k = 1; k < 12; ++k)
                    v += (1.0 / k) * std::sin(6.2831853 * c.f0 * k * t + ph[k]) * std::exp(-t * (1.0 + 0.5 * k) / 0.6);
                in[static_cast<size_t>(i)] = static_cast<float>(v);
                pk = std::max(pk, std::fabs(v));
            }
            for (int i = 0; i < noteN + stopN; ++i) {
                double g = i < noteN ? 1.0 : 1.0 - double(i - noteN) / stopN;
                in[static_cast<size_t>(i)] = static_cast<float>(in[static_cast<size_t>(i)] * 0.3 / pk * g);
            }
            PolyPitchEngine eng;
            eng.prepare(sr, 1, QualityMode::Balanced);
            EngineParams p;
            p.semitones = c.st;
            p.formantPreserve = 0.65f;
            p.mix = 1.0f;
            eng.setParams(p);
            const int lat = eng.getLatencySamples();
            std::vector<float> in2(in);
            in2.resize(total + static_cast<size_t>(lat), 0.0f);
            std::vector<float> out(in2.size(), 0.0f);
            for (size_t pos = 0; pos < in2.size(); pos += 256) {
                int n = static_cast<int>(std::min<size_t>(256, in2.size() - pos));
                const float* inP[1] = {in2.data() + pos};
                float* outP[1] = {out.data() + pos};
                eng.process(inP, outP, 1, n);
            }
            auto meanPow = [&](double a, double b) {
                size_t i0 = static_cast<size_t>(a * sr) + static_cast<size_t>(lat), i1 = static_cast<size_t>(b * sr) + static_cast<size_t>(lat);
                double e = 0.0;
                for (size_t i = i0; i < i1; ++i) e += double(out[i]) * out[i];
                return 10.0 * std::log10(e / double(i1 - i0) + 1e-20);
            };
            const double tail = meanPow(1.030, 1.060) - meanPow(0.7, 0.99);
            worst = std::max(worst, tail - c.limitDb);
            std::printf("[Test 10] HQ hard-stop tail 30-60 ms (%.1f Hz, %+.0f st): %.1f dB (limit %.1f)\n", c.f0, c.st, tail, c.limitDb);
            if (tail > c.limitDb) allOk = false;
        }
        if (!allOk) {
            std::printf("  FAIL: HQ rings after hard stop!\n");
            ++failures;
        }
    }

    // -------------------------------------------------------------------------
    // Test 11: HQ stop tail against the real input (09-hq-stop-di). On real DI the note is still in the long
    // analysis window after a stop, the instantaneous support gate of Test 10 sees ratio ~0 dB and does nothing, and
    // the shifted wet path stays 2-10 dB above the delay-aligned input for 15-60 ms. Synthetic: 3-note chord
    // (55/82.5/110 Hz, 11 harmonics, -38 dBFS), 3 ms stop, -66 dBFS noise residual, -12 st. The output power 30-60 ms
    // after the stop must stay within +3 dB of the aligned input (tail limiter in PolyPitchEngine).
    // Before the limiter: +6.1 dB (this build), after: about -0.5 dB. Control: held note and slow natural decay keep
    // their out/in power spread (50 ms windows, 0.5-2.5 s) within 1.5 dB; baseline without the limiter 1.09 / 1.11 dB.
    // -------------------------------------------------------------------------
    {
        bool allOk = true;
        {
            const double notes[3] = {55.0, 82.5, 110.0};
            const int noteN = static_cast<int>(sr * 1.0), stopN = static_cast<int>(sr * 0.003);
            const size_t total = static_cast<size_t>(sr * 2.0);
            std::vector<float> in(total, 0.0f);
            uint32_t rng = 5u;
            double ph[3][12];
            for (auto& row : ph)
                for (double& v : row) { rng = rng * 1664525u + 1013904223u; v = 6.2831853 * (rng >> 8) / 16777216.0; }
            const double noiseRms = 5.0e-4;  // -66 dBFS residual, as on the real DI
            for (size_t i = 0; i < total; ++i) {
                double t = i / sr, v = 0.0;
                for (int j = 0; j < 3; ++j)
                    for (int k = 1; k < 12; ++k)
                        v += (1.0 / k) * std::sin(6.2831853 * notes[j] * k * t + ph[j][k]);
                double g = 0.0;
                if (static_cast<int>(i) < noteN) g = 1.0;
                else if (static_cast<int>(i) < noteN + stopN) g = 1.0 - double(static_cast<int>(i) - noteN) / stopN;
                rng = rng * 1664525u + 1013904223u;
                const double nz = ((rng >> 8) / 16777216.0 - 0.5) * 3.4641016 * noiseRms;
                in[i] = static_cast<float>(0.02 * v * g / 3.0 + nz);
            }
            PolyPitchEngine eng;
            eng.prepare(sr, 1, QualityMode::Balanced);
            EngineParams p;
            p.semitones = -12.0f;
            p.formantPreserve = 0.65f;
            p.mix = 1.0f;
            eng.setParams(p);
            const int lat = eng.getLatencySamples();
            std::vector<float> in2(in);
            in2.resize(total + static_cast<size_t>(lat), 0.0f);
            std::vector<float> out(in2.size(), 0.0f);
            for (size_t pos = 0; pos < in2.size(); pos += 256) {
                int n = static_cast<int>(std::min<size_t>(256, in2.size() - pos));
                const float* inP[1] = {in2.data() + pos};
                float* outP[1] = {out.data() + pos};
                eng.process(inP, outP, 1, n);
            }
            auto powDb = [&](const std::vector<float>& x, double a, double b, size_t shift) {
                size_t i0 = static_cast<size_t>(a * sr) + shift, i1 = static_cast<size_t>(b * sr) + shift;
                double e = 0.0;
                for (size_t i = i0; i < i1; ++i) e += double(x[i]) * x[i];
                return 10.0 * std::log10(e / double(i1 - i0) + 1e-20);
            };
            const double tail = powDb(out, 1.030, 1.060, static_cast<size_t>(lat)) - powDb(in, 1.030, 1.060, 0);
            std::printf("[Test 11] HQ stop tail vs aligned input 30-60 ms (chord, -12 st): %+.1f dB (limit +3.0)\n", tail);
            if (tail > 3.0) allOk = false;
        }
        if (!allOk) {
            std::printf("  FAIL: HQ stop tail exceeds the aligned input!\n");
            ++failures;
        }

        // Control: held note (no decay) and slow natural decay; 50 ms out/in power spread over 0.5-2.5 s must stay within 1.5 dB
        // (the limiter must not touch sustained material; engine baseline without it is 1.09 / 1.11 dB).
        bool ctlOk = true;
        for (int mode = 0; mode < 2; ++mode) {
            const size_t total = static_cast<size_t>(sr * 3.0);
            std::vector<float> in(total, 0.0f);
            for (size_t i = 0; i < total; ++i) {
                double t = i / sr, v = 0.0;
                for (int k = 1; k < 12; ++k)
                    v += (1.0 / k) * std::sin(6.2831853 * 82.4 * k * t + 0.3 * k);
                in[i] = static_cast<float>(0.03 * v * (mode == 0 ? 1.0 : std::exp(-t / 1.5)) / 2.0);
            }
            PolyPitchEngine eng;
            eng.prepare(sr, 1, QualityMode::Balanced);
            EngineParams p;
            p.semitones = -12.0f;
            p.formantPreserve = 0.65f;
            p.mix = 1.0f;
            eng.setParams(p);
            std::vector<float> out;
            processMono(eng, in, out, 256);
            const size_t W = static_cast<size_t>(sr * 0.05);
            double lo = 1e9, hi = -1e9;
            for (size_t a = static_cast<size_t>(sr * 0.5); a + W < static_cast<size_t>(sr * 2.5); a += W) {
                double e = 0.0, ei = 0.0;
                for (size_t i = a; i < a + W; ++i) { e += double(out[i]) * out[i]; ei += double(in[i]) * in[i]; }
                const double d = 10.0 * std::log10(e / (ei + 1e-20) + 1e-20);
                lo = std::min(lo, d);
                hi = std::max(hi, d);
            }
            std::printf("[Test 11] control %s: out/in 50 ms power spread %.2f dB (limit 1.5)\n", mode == 0 ? "held note" : "natural decay", hi - lo);
            if (hi - lo > 1.5) ctlOk = false;
        }
        if (!ctlOk) {
            std::printf("  FAIL: HQ tail limiter modulates sustained material!\n");
            ++failures;
        }
    }

    // Test 12: Ultra attack lookahead. A stop followed by a rise in pickup noise
    // must not reopen the wet envelope limiter too early. The tail window ends
    // at the beginning of the noise rise, so it contains no new attack.
    {
        constexpr double noiseRms = 0.0005011872336; // -66 dBFS
        std::vector<float> in(static_cast<size_t>(2 * sr));
        uint32_t rng = 137u;
        for (size_t i = 0; i < in.size(); ++i) {
            const double t = i / sr;
            double chord = 0.0;
            for (double f : {41.2, 61.8, 82.4})
                for (int k = 1; k < 12; ++k)
                    chord += std::sin(kTwoPi * f * k * t + 0.3 * k) / k;
            const double gain = std::clamp((1.003 - t) / 0.003, 0.0, 1.0);
            rng = rng * 1664525u + 1013904223u;
            const double noise = ((rng >> 8) / 16777216.0 - 0.5) * std::sqrt(12.0) * noiseRms;
            const double noiseRise = 1.0 + 3.0 * std::clamp((t - 1.050) / 0.005, 0.0, 1.0);
            in[i] = static_cast<float>(0.04 * chord / 9.0 * gain + noise * noiseRise);
        }
        PolyPitchEngine eng;
        eng.prepare(sr, 1, QualityMode::Ultra);
        EngineParams p;
        p.mode = QualityMode::Ultra;
        p.semitones = 7.0f;
        p.formantPreserve = 0.65f;
        p.mix = 1.0f;
        eng.setParams(p);
        std::vector<float> out;
        processMono(eng, in, out, 256);
        const size_t a = static_cast<size_t>(1.015 * sr), b = static_cast<size_t>(1.050 * sr);
        const size_t latency = static_cast<size_t>(eng.getLatencySamples());
        double dryEnergy = 0.0, wetEnergy = 0.0;
        for (size_t i = a; i < b; ++i) {
            dryEnergy += double(in[i]) * in[i];
            const size_t j = i + latency;
            wetEnergy += double(out[j]) * out[j];
        }
        const double excess = 10.0 * std::log10(wetEnergy / dryEnergy);
        std::printf("[Test 12] Ultra stop before residual noise rise: %+.2f dB (limit +6.0)\n", excess);
        if (excess > 6.0) {
            std::printf("  FAIL: Ultra attack hold reopens before the noise rise!\n");
            ++failures;
        }
    }

    std::printf("\n=== Finished with %d failure(s) ===\n", failures);
    return failures;
}
