#include <juce_core/juce_core.h>

#include "buzzrig/dsp/DualCabIR.h"
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/ChugShaper.h"
#include "buzzrig/dsp/ReverbEngine.h"
#include "buzzrig/dsp/NamAmpEngine.h"
#include "dsp/SplicePitchEngine.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

// Render the exact shared Advanced core for offline measurements on archived DI.
static int renderAdvancedChug(int argc, char** argv) {
    if (argc != 10 && argc != 11)
        return 2;
    juce::WavAudioFormat wav;
    const auto input = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
    const auto output = juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]);
    auto inputStream = input.createInputStream();
    if (!inputStream)
        return 2;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(inputStream.release(), true));
    if (!reader || output.exists() || reader->numChannels > 2 || reader->lengthInSamples > std::numeric_limits<int>::max())
        return 2;
    const int block = std::stoi(argv[9]);
    if (block <= 0)
        return 2;
    buzzrig::ChugShaper chug;
    chug.prepare(reader->sampleRate, buzzrig::ChugShaper::Topology::Advanced);
    chug.setAdvancedParameters({std::stof(argv[5]), std::stof(argv[6]), std::stof(argv[8]), std::stoi(argv[7]) != 0, false, argc == 11 ? std::stof(argv[10]) : 0.0f});
    juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
    if (!reader->read(&audio, 0, audio.getNumSamples(), 0, true, true))
        return 2;
    const float amount = std::stof(argv[4]);
    std::vector<double> callbackUs;
    callbackUs.reserve(audio.getNumSamples() / block + 1);
    const auto start = std::chrono::steady_clock::now();
    for (int pos = 0; pos < audio.getNumSamples(); pos += block) {
        juce::AudioBuffer<float> view(audio.getArrayOfWritePointers(), audio.getNumChannels(), pos,
                                     std::min(block, audio.getNumSamples() - pos));
        const auto callbackStart = std::chrono::steady_clock::now();
        chug.process(view, amount);
        callbackUs.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - callbackStart).count());
    }
    std::cout << "Advanced DSP wall seconds=" << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << '\n';
    std::sort(callbackUs.begin(), callbackUs.end());
    if (!callbackUs.empty())
        std::cout << "PDC=" << chug.latencySamples() << " callback p99 us=" << callbackUs[static_cast<size_t>(0.99 * (callbackUs.size() - 1))]
                  << " max us=" << callbackUs.back() << '\n';
    auto stream = output.createOutputStream();
    if (!stream)
        return 2;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), reader->sampleRate, reader->numChannels, 32, {}, 0));
    if (!writer)
        return 2;
    stream.release();
    return writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()) ? 0 : 2;
}

static bool checkAdvancedChug() {
    using Chug = buzzrig::ChugShaper;
    constexpr double pi = 3.14159265358979323846;
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (float cutoff : {40.0f, 85.0f, 250.0f}) {
            Chug shaper;
            shaper.prepare(rate, Chug::Topology::Advanced);
            shaper.setAdvancedParameters({cutoff, 145.0f, 6.0f, false, false});
            juce::AudioBuffer<float> tone(2, static_cast<int>(rate));
            double inputPower = 0.0, outputPower = 0.0;
            for (int i = 0; i < tone.getNumSamples(); ++i) {
                const float x = 0.1f * static_cast<float>(std::sin(2.0 * pi * cutoff * i / rate));
                tone.setSample(0, i, x);
                tone.setSample(1, i, -x);
                if (i >= tone.getNumSamples() / 2) inputPower += x * x;
            }
            shaper.process(tone, 0.0f);
            for (int i = tone.getNumSamples() / 2; i < tone.getNumSamples(); ++i) {
                const float x = tone.getSample(0, i);
                outputPower += x * x;
                if (!std::isfinite(x) || x != -tone.getSample(1, i)) return false;
            }
            const double db = 10.0 * std::log10(outputPower / inputPower);
            std::cout << "Advanced HPF+Trim sr=" << rate << " cutoff=" << cutoff << " dB=" << db << '\n';
            if (std::abs(db - (6.0 - 3.0103)) > 0.1) return false;
        }
        // A short broadband attack triggers gain reduction. At the selected center
        // the normalized band response has unity amplitude; Wide must attenuate
        // more of the adjacent spectrum while Tight preserves the upper mids.
        const auto reduction = [rate, pi](float toneHz, float focusHz, bool wide) {
            double power[2] = {};
            for (int amount = 0; amount <= 1; ++amount) {
                Chug shaper;
                shaper.prepare(rate, Chug::Topology::Advanced);
                shaper.setAdvancedParameters({40.0f, focusHz, 0.0f, wide, false});
                juce::AudioBuffer<float> signal(1, static_cast<int>(rate * 0.060));
                for (int i = 0; i < signal.getNumSamples(); ++i) {
                    const double time = i / rate;
                    const double burst = time < 0.0025 ? 0.3 * std::sin(2.0 * pi * 2500.0 * time) : 0.0;
                    signal.setSample(0, i, static_cast<float>(burst + 0.04 * std::sin(2.0 * pi * toneHz * time)));
                }
                shaper.process(signal, static_cast<float>(amount));
                for (int i = static_cast<int>(rate * 0.010); i < signal.getNumSamples(); ++i) {
                    const float x = signal.getSample(0, i);
                    power[amount] += x * x;
                }
            }
            return 10.0 * std::log10(power[1] / power[0]);
        };
        for (float focus : {80.0f, 145.0f, 300.0f}) {
            const double center = reduction(focus, focus, false);
            const double upper = reduction(1000.0f, focus, false);
            std::cout << "Advanced Focus sr=" << rate << " Hz=" << focus << " center=" << center << " upper=" << upper << '\n';
            if (!(center < -6.0 && center > -13.0 && std::abs(upper) < 1.0)) return false;
        }
        const double tight = reduction(80.0f, 145.0f, false);
        const double wide = reduction(80.0f, 145.0f, true);
        std::cout << "Advanced Q sr=" << rate << " tight=" << tight << " wide=" << wide << '\n';
        if (!(wide < tight - 0.5 && tight > -3.0)) return false;
        // Variable blocks, all controls changed on a held low tone, then exact bypass.
        Chug shaper;
        shaper.prepare(rate, Chug::Topology::Advanced);
        juce::AudioBuffer<float> buffer(2, 1024);
        int sample = 0;
        float previous = 0.0f, maxStep = 0.0f;
        for (int b = 0; b < 240; ++b) {
            const int n = b % 3 == 0 ? 64 : b % 3 == 1 ? 511 : 1024;
            juce::AudioBuffer<float> view(buffer.getArrayOfWritePointers(), 2, n);
            const bool high = b % 2 == 0;
            const bool bypass = b >= 120;
            shaper.setAdvancedParameters({high ? 40.0f : 250.0f, high ? 80.0f : 300.0f,
                                          high ? -12.0f : 12.0f, high, bypass, 0.5f});
            for (int i = 0; i < n; ++i, ++sample) {
                const float x = 0.1f * static_cast<float>(std::sin(2.0 * pi * 55.0 * sample / rate));
                view.setSample(0, i, x);
                view.setSample(1, i, x);
            }
            shaper.process(view, high ? 0.0f : 1.0f);
            for (int i = 0; i < n; ++i) {
                const float x = view.getSample(0, i);
                if (!std::isfinite(x) || std::abs(x) > 1.0f || x != view.getSample(1, i)) return false;
                maxStep = std::max(maxStep, std::abs(x - previous));
                previous = x;
                if (b >= 140) {
                    const float dry = 0.1f * static_cast<float>(std::sin(2.0 * pi * 55.0 * (sample - n + i - shaper.latencySamples()) / rate));
                    if (x != dry) return false;
                }
            }
        }
        std::cout << "Advanced automation sr=" << rate << " max sample step=" << maxStep << '\n';
        if (maxStep > 0.02f) return false;
        shaper.reset();
        buffer.clear();
        shaper.setAdvancedParameters({});
        shaper.process(buffer, 1.0f);
        if (buffer.getMagnitude(0, buffer.getNumSamples()) != 0.0f) return false;
    }
    Chug legacy;
    legacy.prepare(48000.0);
    return legacy.latencySamples() == 0;
}

// Verify actual parallel sum, sample alignment, constant PDC and ramp on held notes.
static bool checkChugSub() {
    using Chug = buzzrig::ChugShaper;
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        const int length = static_cast<int>(rate * 2);
        const int latency = static_cast<int>(std::lround(rate * 0.0012));
        juce::AudioBuffer<float> input(2, length);
        for (int i = 0; i < length; ++i) {
            const float x = 0.12f * std::sin(2.0 * juce::MathConstants<double>::pi * 200.0 * i / rate);
            input.setSample(0, i, x);
            input.setSample(1, i, -x);
        }
        auto render = [&](float mix, bool bypass, int block, bool automate) {
            Chug shaper;
            shaper.prepare(rate, Chug::Topology::Advanced);
            const bool correctLatency = shaper.latencySamples() == latency;
            juce::AudioBuffer<float> output;
            output.makeCopyOf(input);
            for (int pos = 0; pos < length; pos += block) {
                auto value = automate ? (pos >= length / 4 && pos < length / 2 ? 1.0f : 0.0f) : mix;
                shaper.setAdvancedParameters({85.0f, 145.0f, 0.0f, false, bypass, value});
                juce::AudioBuffer<float> view(output.getArrayOfWritePointers(), 2, pos, std::min(block, length - pos));
                shaper.process(view, 0.0f);
            }
            shaper.reset();
            juce::AudioBuffer<float> zero(2, 1024);
            zero.clear();
            shaper.process(zero, 0.0f);
            if (!correctLatency || zero.getMagnitude(0, 1024) != 0.0f)
                output.setSample(0, 0, std::numeric_limits<float>::quiet_NaN());
            return output;
        };
        Chug pulse;
        pulse.prepare(rate, Chug::Topology::Advanced);
        pulse.setAdvancedParameters({85.0f, 145.0f, 6.0f, false, true, 1.0f});
        juce::AudioBuffer<float> impulse(1, length);
        impulse.clear();
        impulse.setSample(0, 0, 0.5f);
        pulse.process(impulse, 1.0f);
        if (impulse.getSample(0, latency) != 0.5f || impulse.getMagnitude(0, latency) != 0.0f ||
            impulse.getMagnitude(latency + 1, length - latency - 1) != 0.0f) return false;
        pulse.setAdvancedParameters({85.0f, 145.0f, 6.0f, false, false, 1.0f});
        impulse.clear();
        pulse.process(impulse, 1.0f);
        if (impulse.getMagnitude(0, length) > 1e-5f) return false;
        const auto dry = render(0, true, 511, false);
        const auto zero = render(0, false, 511, false);
        const auto half = render(0.5f, false, 64, false);
        const auto full = render(1, false, 1024, false);
        const auto fullOther = render(1, false, 511, false);
        const auto automatic = render(0, false, 64, true);
        double powerHalf = 0, powerFull = 0, line100Re = 0, line100Im = 0;
        float maxStep = 0, zeroDiff = 0, blockDiff = 0;
        for (int i = 0; i < length; ++i) {
            const float expected = i >= latency ? input.getSample(0, i - latency) : 0.0f;
            if (dry.getSample(0, i) != expected || !std::isfinite(full.getSample(0, i)) ||
                full.getSample(0, i) != -full.getSample(1, i)) return false;
            blockDiff = std::max(blockDiff, std::abs(full.getSample(0, i) - fullOther.getSample(0, i)));
            const double a = half.getSample(0, i) - zero.getSample(0, i);
            const double b = full.getSample(0, i) - zero.getSample(0, i);
            if (i >= length / 2) {
                powerHalf += a * a;
                powerFull += b * b;
                const double phase = 2.0 * juce::MathConstants<double>::pi * 100.0 * i / rate;
                line100Re += b * std::cos(phase);
                line100Im += b * std::sin(phase);
            }
            if (i > 0) maxStep = std::max(maxStep, std::abs(automatic.getSample(0, i) - automatic.getSample(0, i-1)));
            if (i >= length * 3 / 4) zeroDiff = std::max(zeroDiff, std::abs(automatic.getSample(0, i) - zero.getSample(0, i)));
        }
        const double ratio = 10.0 * std::log10(powerHalf / powerFull);
        const double line = 2.0 * std::hypot(line100Re, line100Im) / (length / 2);
        std::cout << "Sub sr=" << rate << " PDC=" << latency << " half/full dB=" << ratio
                  << " antiphase 100Hz amplitude=" << line << " max step=" << maxStep
                  << " settled zero diff=" << zeroDiff << " block diff=" << blockDiff << '\n';
        if (std::abs(ratio + 6.0206) > 0.01 || line < 0.07 || maxStep > 0.03f ||
            zeroDiff > 1e-5f || blockDiff > 1e-5f) return false;
    }
    return true;
}

// Verify the detector time constants and the wet-only routing independently of the rest of the rig.
static bool testWetDuck() {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        buzzrig::WetDucker duck;
        duck.prepare(sr);
        float gain = 1.0f;
        for (int i = 0; i < std::lround(sr * 0.005); ++i)
            gain = duck.process(0.0f, -0.5f, 1.0f);
        if (std::abs(-20.0f * std::log10(gain) - 18.0f * (1.0f - std::exp(-1.0f))) > 0.06f)
            return false;
        for (int i = 0; i < sr; ++i)
            gain = duck.process(0.5f, -0.5f, 1.0f);
        if (std::abs(-20.0f * std::log10(gain) - 18.0f) > 0.1f)
            return false;
        for (int i = 0; i < std::lround(sr * 0.2); ++i)
            gain = duck.process(0.0f, 0.0f, 1.0f);
        if (std::abs(-20.0f * std::log10(gain) - 18.0f * std::exp(-1.0f)) > 0.1f)
            return false;
        duck.reset();
        if (duck.process(1.0f, 1.0f, 0.0f) != 1.0f)
            return false;

        for (bool pingPong : {false, true}) {
            buzzrig::TapeDelayPedal reference, candidate, dry;
            reference.prepare(sr);
            candidate.prepare(sr);
            dry.prepare(sr);
            duck.reset();
            // Vary block sizes, depth and input polarity. The wet signal must equal
            // the unmodified delay multiplied by the independent detector gain.
            int pos = 0;
            for (int block = 0; pos < sr * 2; ++block) {
                const int size = block % 2 == 0 ? 64 : 1024;
                juce::AudioBuffer<float> a(2, size), b(2, size), c(2, size);
                const float depth = block % 7 == 0 ? 0.0f : 1.0f;
                std::vector<float> gains(static_cast<size_t>(size));
                for (int i = 0; i < size; ++i) {
                    const float t = static_cast<float>(pos + i) / static_cast<float>(sr);
                    const float x = t < 0.3f || (t > 0.5f && t < 1.0f) ? 0.35f * std::sin(345.5752f * t) : 0.0f;
                    a.setSample(0, i, x);
                    a.setSample(1, i, -0.7f * x);
                    gains[static_cast<size_t>(i)] = duck.process(x, -0.7f * x, depth);
                }
                b.makeCopyOf(a);
                c.makeCopyOf(a);
                reference.process(a, true, 200.0f, 0.8f, 0.5f, 0.0f, 1.0f, pingPong);
                candidate.process(b, true, 200.0f, 0.8f, 0.5f, 0.0f, 1.0f, pingPong, depth);
                dry.process(c, true, 200.0f, 0.8f, 0.5f, 0.0f, 0.0f, pingPong, depth);
                for (int i = 0; i < size; ++i) {
                    const float t = static_cast<float>(pos + i) / static_cast<float>(sr);
                    const float x = t < 0.3f || (t > 0.5f && t < 1.0f) ? 0.35f * std::sin(345.5752f * t) : 0.0f;
                    if (c.getSample(0, i) != x || c.getSample(1, i) != -0.7f * x)
                        return false;
                    for (int ch = 0; ch < 2; ++ch)
                        if (std::abs(b.getSample(ch, i) - a.getSample(ch, i) * gains[static_cast<size_t>(i)]) > 1e-6f)
                            return false;
                }
                pos += size;
            }
        }
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--chug-check")
        return checkAdvancedChug() && checkChugSub() ? 0 : 1;
    if (argc > 1 && std::string(argv[1]) == "--chug-render")
        return renderAdvancedChug(argc, argv);
    if (!testWetDuck()) {
        std::cerr << "[FAIL] Wet Duck detector or routing\n";
        return 1;
    }
    std::cout << "[PASS] Wet Duck detector and routing\n";
    // A separate directory per run also allows sandboxed CI to use its writable temp root.
    const auto tempRoot = juce::SystemStats::getEnvironmentVariable("TMPDIR", {});
    const auto scratch = (tempRoot.isEmpty() ? juce::File::getSpecialLocation(juce::File::tempDirectory)
                                             : juce::File::getCurrentWorkingDirectory().getChildFile(tempRoot))
                             .getChildFile("buzzrig-smoke-" + juce::Uuid().toString());
    if (auto result = scratch.createDirectory(); result.failed()) {
        std::cerr << "[FAIL] Cannot create test directory: " << result.getErrorMessage() << std::endl;
        return 1;
    }
    const juce::ScopeGuard cleanup { [&] { scratch.deleteRecursively(); } };
    const double sr = 48000.0;
    const int blockSize = 256;
    const int numBlocks = 60;

    // 1. Test full BuzzRig DSP Chain (Gate -> Transpose -> OD -> Amp Clean/Rust/Hot -> 9-Band EQ -> Dual Cab IR -> Doubler -> DLY -> REV -> Tuner)
    buzzrig::NoiseGate gate;
    polypitch::SplicePitchEngine transpose;
    buzzrig::ChugShaper chug;
    buzzrig::OverdrivePedal od;
    buzzrig::DistortionPedal drt;
    buzzrig::PhaserPedal phsr;
    buzzrig::ChorusPedal chr;
    buzzrig::NamAmpEngine amp;
    buzzrig::GraphicEQ9 eq9;
    buzzrig::DualCabIR cab;
    buzzrig::StereoDoubler doubler;
    buzzrig::TapeDelayPedal dly;
    buzzrig::FdnShimmerReverb rev;
    buzzrig::ChromaticTuner tuner;

    gate.prepare(sr);
    transpose.prepare(sr, 2);
    chug.prepare(sr);
    od.prepare(sr);
    drt.prepare(sr);
    phsr.prepare(sr);
    chr.prepare(sr);
    amp.prepare(sr, blockSize);
    eq9.prepare(sr);
    cab.prepare(sr, blockSize);
    doubler.prepare(sr);
    dly.prepare(sr);
    rev.prepare(sr, blockSize);
    tuner.prepare(sr);

    // 2. Write a minimal valid Linear .nam file to temp dir and load it into NamAmpEngine (tests NAM Core parser registry & inference!)
    const juce::File tempNam = scratch.getChildFile("buzzrig_test_linear.nam");
    const juce::String linearNamJson = R"({
        "version": "0.5.4",
        "metadata": { "loudness": -18.0 },
        "architecture": "Linear",
        "config": { "receptive_field": 4, "bias": false },
        "weights": [0.85, 0.10, -0.05, 0.02],
        "sample_rate": 48000
    })";
    tempNam.replaceWithText(linearNamJson);

    const auto namErr = amp.loadNamModel(2, tempNam, "SmokeTest Linear NAM", 999, 1, "amp");
    if (namErr.isNotEmpty()) {
        std::cerr << "[FAIL] NAM load failed: " << namErr << std::endl;
        tempNam.deleteFile();
        return 1;
    }
    const auto namErrBuzz = amp.loadNamModel(3, tempNam, "BuzzOuter T3K NAM", 1000, 1, "amp");
    if (namErrBuzz.isNotEmpty()) {
        std::cerr << "[FAIL] BUZZ NAM load failed: " << namErrBuzz << std::endl;
        tempNam.deleteFile();
        return 1;
    }
    std::cout << "[PASS] Loaded NAM model via NeuralAmpModelerCore: " << amp.getSlotInfo(2).displayName
              << " & " << amp.getSlotInfo(3).displayName << std::endl;

    // 3. Process synthetic guitar E2 (82.41 Hz) + harmonics through full chain across all 4 amp channels
    juce::AudioBuffer<float> buf(2, blockSize);
    double phase = 0.0;
    const double f0 = 82.4069; // Low E2 guitar string
    int nonFinite = 0;
    float maxPeak = 0.0f;

    for (int chMode = 0; chMode < 4; ++chMode) {
        double chRmsAcc = 0.0;
        for (int b = 0; b < numBlocks; ++b) {
            for (int i = 0; i < blockSize; ++i) {
                const float s = 0.25f * static_cast<float>(std::sin(phase)
                                + 0.5 * std::sin(2.0 * phase)
                                + 0.25 * std::sin(3.0 * phase));
                phase += 2.0 * 3.14159265358979323846 * f0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }

            tuner.pushSamples(buf.getReadPointer(0), blockSize);
            gate.process(buf, -60.0f);
            {
                transpose.setSemitones(0.0f);
                transpose.setMix(1.0f);
                float* io[2] = {buf.getWritePointer(0), buf.getWritePointer(1)};
                transpose.process(io, io, 2, blockSize);
            }
            chug.process(buf, chMode == 2 ? 0.85f : 0.0f, true);
            od.process(buf, chMode == 2, 0.2f, 0.6f, 0.7f);
            phsr.process(buf, chMode == 0, 0.8f, 0.5f, 0.4f, 0.35f);
            chr.process(buf, chMode == 0, 0.7f, 0.5f, 0.2f, 0.35f);

            buzzrig::AmpChannelParams ap;
            ap.gain = 6.2f;
            ap.useNam = (chMode == 2 || chMode == 3); // Channels 2 & 3 exercise real NAM Core inference!
            amp.process(buf, chMode, ap, false);

            std::array<float, 9> eqG = {-1.0f, -1.5f, 0.0f, 0.5f, 1.5f, 1.5f, 1.0f, 0.0f, -1.0f};
            eq9.process(buf, true, eqG, 70.0f, 14000.0f);

            buzzrig::CabChannelParams cA, cB;
            cA.enabled = true; cA.pan = -0.25f;
            cB.enabled = true; cB.pan =  0.25f; cB.delayMs = 0.4f;
            cab.process(buf, cA, cB, true);

            doubler.process(buf, chMode == 2, 12.0f, false);
            dly.process(buf, chMode == 0, 320.0f, 0.35f, 0.6f, 0.4f, 0.25f, true);
            rev.process(buf, chMode == 0, 0.6f, 0.30f, 0.4f, true, 180.0f, 5000.0f);

            for (int c = 0; c < 2; ++c) {
                const float* ptr = buf.getReadPointer(c);
                for (int i = 0; i < blockSize; ++i) {
                    if (!std::isfinite(ptr[i])) ++nonFinite;
                    maxPeak = std::max(maxPeak, std::abs(ptr[i]));
                    chRmsAcc += static_cast<double>(ptr[i]) * static_cast<double>(ptr[i]);
                }
            }
        }
        const double rmsDb = 20.0 * std::log10(std::sqrt(chRmsAcc / (numBlocks * blockSize * 2)) + 1e-12);
        std::cout << "[PASS] Amp channel " << chMode << " RMS = " << rmsDb << " dBFS" << std::endl;
        if (rmsDb < -55.0) {
            std::cerr << "[FAIL] Output too quiet on channel " << chMode << std::endl;
            tempNam.deleteFile();
            return 1;
        }
    }

    auto tr = tuner.getReading();
    std::cout << "[INFO] Chromatic Tuner reading on 82.41 Hz E2: valid=" << tr.valid
              << " freq=" << tr.freqHz << " Hz midi=" << tr.midiNote
              << " cents=" << tr.cents << std::endl;

    amp.collectGarbage();
    tempNam.deleteFile();

    if (nonFinite > 0) {
        std::cerr << "[FAIL] Non-finite samples detected: " << nonFinite << std::endl;
        return 1;
    }
    if (!tr.valid || std::abs(tr.freqHz - 82.41f) > 2.0f) {
        std::cerr << "[FAIL] Tuner accuracy out of bounds!" << std::endl;
        return 1;
    }

    // 4. Dedicated ChugShaper check: bit-exact bypass at 0.0 and dynamic boom control at 1.0
    {
        buzzrig::ChugShaper chugCheck;
        chugCheck.prepare(sr);
        juce::AudioBuffer<float> dryBuf(2, blockSize);
        juce::AudioBuffer<float> bypassBuf(2, blockSize);
        for (int i = 0; i < blockSize; ++i) {
            const float v = 0.4f * std::sin(2.0f * 3.14159265f * 185.0f * static_cast<float>(i) / static_cast<float>(sr));
            dryBuf.setSample(0, i, v);
            dryBuf.setSample(1, i, v);
            bypassBuf.setSample(0, i, v);
            bypassBuf.setSample(1, i, v);
        }
        chugCheck.process(bypassBuf, 0.0f, true);
        float maxBypassDiff = 0.0f;
        for (int i = 0; i < blockSize; ++i)
            maxBypassDiff = std::max(maxBypassDiff, std::abs(dryBuf.getSample(0, i) - bypassBuf.getSample(0, i)));
        if (maxBypassDiff > 1e-6f) {
            std::cerr << "[FAIL] ChugShaper bypass not transparent: diff=" << maxBypassDiff << std::endl;
            return 1;
        }

        // TC-05: Thall leaves steady low tones at -18 dBFS within rounding of unity.
        // Include intermediate mixes to catch cancellation between dry and filtered audio.
        for (double hz : {41.2, 46.2, 55.0, 65.4, 82.4}) {
            for (float mix : {0.25f, 0.5f, 0.75f, 1.0f}) {
                chugCheck.reset();
                double inEnergy = 0.0, outEnergy = 0.0;
                for (int b = 0; b < 150; ++b) {
                    for (int i = 0; i < blockSize; ++i) {
                        const double phase = juce::MathConstants<double>::twoPi * hz * (b * blockSize + i) / sr;
                        const float x = 0.12589254f * static_cast<float>(std::sin(phase));
                        dryBuf.setSample(0, i, x);
                        dryBuf.setSample(1, i, x);
                        if (b >= 50) inEnergy += x * x;
                    }
                    chugCheck.process(dryBuf, mix, true);
                    if (b >= 50) {
                        for (int i = 0; i < blockSize; ++i) {
                            const float y = dryBuf.getSample(0, i);
                            outEnergy += y * y;
                        }
                    }
                }
                const double deltaDb = 10.0 * std::log10(outEnergy / inEnergy);
                if (!std::isfinite(deltaDb) || std::abs(deltaDb) > 2.0) {
                    std::cerr << "[FAIL] ChugShaper " << hz << " Hz mix=" << mix << " delta=" << deltaDb << " dB\n";
                    return 1;
                }
            }
        }
        chugCheck.reset();
        std::cout << "[PASS] ChugShaper sustained low tones within 2 dB" << std::endl;

        // TC-07: knob positions must not dip below both ends (the former parallel
        // dry/HPF mix gave -4.2 dB at 20 Hz for 60 % against -2.2 dB at 100 %).
        for (double hz : {20.0, 25.96, 30.87}) {
            std::vector<double> gains;
            for (int step = 0; step <= 10; ++step) {
                const float mix = 0.1f * static_cast<float>(step);
                chugCheck.reset();
                double inEnergy = 0.0, outEnergy = 0.0;
                for (int b = 0; b < 200; ++b) {
                    for (int i = 0; i < blockSize; ++i) {
                        const double phase = juce::MathConstants<double>::twoPi * hz * (b * blockSize + i) / sr;
                        const float x = 0.12589254f * static_cast<float>(std::sin(phase));
                        dryBuf.setSample(0, i, x);
                        dryBuf.setSample(1, i, x);
                        if (b >= 100) inEnergy += x * x;
                    }
                    chugCheck.process(dryBuf, mix, true);
                    if (b >= 100)
                        for (int i = 0; i < blockSize; ++i)
                            outEnergy += dryBuf.getSample(0, i) * dryBuf.getSample(0, i);
                }
                gains.push_back(10.0 * std::log10(outEnergy / inEnergy));
            }
            const double ends = std::min(gains.front(), gains.back());
            for (size_t s = 1; s + 1 < gains.size(); ++s) {
                if (!std::isfinite(gains[s]) || gains[s] < ends - 0.5) {
                    std::cerr << "[FAIL] ChugShaper " << hz << " Hz mix=" << 0.1 * s << " gain=" << gains[s]
                              << " dB below both ends (" << ends << " dB)\n";
                    return 1;
                }
            }
        }
        chugCheck.reset();
        std::cout << "[PASS] ChugShaper intermediate positions stay between the ends (20-31 Hz)" << std::endl;

        // Feed 185 Hz palm-mute boom burst at 100% CHUG and confirm dynamic activity triggers & stays finite
        double p185 = 0.0;
        for (int b = 0; b < 20; ++b) {
            for (int i = 0; i < blockSize; ++i) {
                const float v = 0.5f * static_cast<float>(std::sin(p185));
                p185 += 2.0 * 3.14159265358979323846 * 185.0 / sr;
                dryBuf.setSample(0, i, v);
                dryBuf.setSample(1, i, v);
            }
            chugCheck.process(dryBuf, 1.0f, true);
            for (int i = 0; i < blockSize; ++i) {
                if (!std::isfinite(dryBuf.getSample(0, i))) {
                    std::cerr << "[FAIL] ChugShaper produced non-finite sample!" << std::endl;
                    return 1;
                }
            }
        }
        if (chugCheck.getActivity() < 0.1f) {
            std::cerr << "[FAIL] ChugShaper dynamic detector did not engage on 185 Hz boom: act=" << chugCheck.getActivity() << std::endl;
            return 1;
        }
        std::cout << "[PASS] ChugShaper bypass + dynamic 185 Hz boom activity=" << chugCheck.getActivity() << std::endl;
    }

    if (!checkAdvancedChug() || !checkChugSub()) {
        std::cerr << "[FAIL] Advanced Chug response / automation / reset\n";
        return 1;
    }
    std::cout << "[PASS] Advanced Chug response / automation / reset\n";

    // 5. DualCabIR 4th BuzzOuter preset + custom .wav IR load/clear check
    {
        cab.loadBuiltinIR(0, 3);
        const auto bInfo = cab.getSlotInfo(0);
        if (bInfo.isCustomIr || bInfo.builtinPreset != 3) {
            std::cerr << "[FAIL] BuzzOuter 4th cab preset did not activate properly!" << std::endl;
            return 1;
        }
        std::cout << "[PASS] Loaded 4th built-in cab preset: " << bInfo.displayName << std::endl;

        // Write a tiny valid mono WAV impulse response
        const juce::File tempWav = scratch.getChildFile("buzzouter_test_ir.wav");
        tempWav.deleteFile();
        {
            juce::WavAudioFormat wavFmt;
            std::unique_ptr<juce::FileOutputStream> fos(tempWav.createOutputStream());
            if (!fos) {
                std::cerr << "[FAIL] Could not create temp IR wav stream." << std::endl;
                return 1;
            }
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFmt.createWriterFor(fos.get(), sr, 1, 16, {}, 0));
            if (writer) {
                fos.release();
                juce::AudioBuffer<float> ir(1, 512);
                ir.clear();
                ir.setSample(0, 0, 0.9f);
                ir.setSample(0, 4, -0.35f);
                ir.setSample(0, 12, 0.18f);
                writer->writeFromAudioSampleBuffer(ir, 0, ir.getNumSamples());
            }
        }

        const auto irErr = cab.loadCustomIR(0, tempWav, "BuzzOuter Test IR", 123, 456);
        if (irErr.isNotEmpty()) {
            std::cerr << "[FAIL] Custom IR load failed: " << irErr << std::endl;
            tempWav.deleteFile();
            return 1;
        }
        const auto cInfo = cab.getSlotInfo(0);
        if (!cInfo.isCustomIr || cInfo.builtinPreset != 3) {
            std::cerr << "[FAIL] Custom IR slot metadata mismatch!" << std::endl;
            tempWav.deleteFile();
            return 1;
        }
        std::cout << "[PASS] Custom IR loaded into BuzzOuter slot 3: " << cInfo.displayName << std::endl;

        cab.clearCustomIR(0);
        const auto clrInfo = cab.getSlotInfo(0);
        if (clrInfo.isCustomIr || clrInfo.builtinPreset != 3 || clrInfo.lastCustomIrPath.isNotEmpty()) {
            std::cerr << "[FAIL] clearCustomIR did not reset slot!" << std::endl;
            tempWav.deleteFile();
            return 1;
        }
        tempWav.deleteFile();
        std::cout << "[PASS] Custom IR clear reverted cleanly to BuzzOuter 4x12 built-in." << std::endl;
    }

    // 6. Targeted unit check: FdnShimmerReverb darkMode toggle drops HF (>4 kHz) energy by >= 2 dB
    {
        auto measureHfEnergyDb = [&](bool darkMode) -> double {
            buzzrig::FdnShimmerReverb r;
            r.prepare(sr, blockSize);
            const int tailSamples = static_cast<int>(0.5 * sr);
            const int numTailBlocks = (tailSamples + blockSize - 1) / blockSize;
            juce::AudioBuffer<float> b(2, blockSize);

            // Simple 1-pole HPF at 4 kHz to isolate HF (>4 kHz) energy
            const double alpha = std::exp(-2.0 * 3.14159265358979323846 * 4000.0 / sr);
            double prevX = 0.0;
            double prevY = 0.0;
            double hfEnergy = 0.0;

            // Warm up enable ramp (10 ms) so the dry impulse is not blended out at sample 0
            for (int w = 0; w < 4; ++w) {
                b.clear();
                r.process(b, true, 0.7f, 1.0f, 0.35f, darkMode, 180.0f, 12000.0f);
            }

            for (int blk = 0; blk < numTailBlocks; ++blk) {
                b.clear();
                if (blk == 0) {
                    b.setSample(0, 0, 1.0f);
                    b.setSample(1, 0, 1.0f);
                }
                r.process(b, true, 0.7f, 1.0f, 0.35f, darkMode, 180.0f, 12000.0f);
                const float* p = b.getReadPointer(0);
                for (int i = 0; i < blockSize; ++i) {
                    const double x = static_cast<double>(p[i]);
                    const double y = alpha * (prevY + x - prevX);
                    prevX = x;
                    prevY = y;
                    hfEnergy += y * y;
                }
            }
            return 10.0 * std::log10(hfEnergy + 1e-18);
        };

        const double hfBrightDb = measureHfEnergyDb(false);
        const double hfDarkDb = measureHfEnergyDb(true);
        const double dropDb = hfBrightDb - hfDarkDb;
        if (dropDb < 2.0) {
            std::cerr << "[FAIL] FdnShimmerReverb darkMode HF drop too small: bright=" << hfBrightDb
                      << " dB dark=" << hfDarkDb << " dB drop=" << dropDb << " dB" << std::endl;
            return 1;
        }
        std::cout << "[PASS] FdnShimmerReverb darkMode HF drop = " << dropDb << " dB" << std::endl;
    }

    // Reverb geometry changes must preserve AUX dry isolation, clear old tails and reset deterministically.
    {
        using Mode = buzzrig::FdnShimmerReverb::Mode;
        for (double rate : {44100.0, 48000.0, 96000.0}) {
            buzzrig::FdnShimmerReverb reverb;
            reverb.prepare(rate, 64);
            juce::AudioBuffer<float> block(2, 64);
            const auto process = [&](Mode mode, float mix, float duck) {
                reverb.process(block, true, 1.0f, mix, 0.0f, false, 40.0f, 16000.0f, mode, duck);
            };
            for (auto mode : {Mode::Room, Mode::Hall, Mode::Plate, Mode::Legacy}) {
                reverb.reset();
                double energy = 0.0;
                for (int n = 0; n < static_cast<int>(rate / 64); ++n) {
                    block.clear();
                    if (n == 0) {
                        block.setSample(0, 0, 0.5f);
                        block.setSample(1, 0, 0.5f);
                    }
                    process(mode, 1.0f, 0.0f);
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < 64; ++i) {
                            const float v = block.getSample(ch, i);
                            if (!std::isfinite(v) || std::abs(v) > 1.0f) return 1;
                            energy += v * v;
                        }
                }
                if (energy <= 1e-8) return 1;
                const auto next = mode == Mode::Hall ? Mode::Room : Mode::Hall;
                // Continue with silence until old geometry has faded and been cleared.
                for (int n = 0; n < static_cast<int>(rate * 0.05 / 64); ++n) {
                    block.clear();
                    process(next, 1.0f, 1.0f);
                }
                if (block.getMagnitude(0, 64) > 1e-7f) return 1;
                reverb.reset();
                block.clear();
                process(next, 1.0f, 1.0f);
                if (block.getMagnitude(0, 64) != 0.0f) return 1;
                // A fresh AUX impulse must have no direct output before the earliest reflection.
                block.clear();
                block.setSample(0, 0, 0.5f);
                block.setSample(1, 0, 0.5f);
                process(next, 1.0f, 1.0f);
                if (block.getMagnitude(0, 64) != 0.0f) return 1;
            }
        }
        std::cout << "[PASS] Reverb mode switch, AUX, max decay and reset (44.1/48/96 kHz)" << std::endl;
    }

    // 7. Targeted unit check: DistortionPedal RAT Filter direction (filter=1.0 darker than filter=0.0 at 4 kHz)
    {
        auto measureDrt4kRmsDb = [&](float filter) -> double {
            buzzrig::DistortionPedal d;
            d.prepare(sr);
            const double amp24 = std::pow(10.0, -24.0 / 20.0);
            const int nBlocks = 16;
            juce::AudioBuffer<float> b(2, blockSize);
            double ph = 0.0;
            double acc = 0.0;
            int count = 0;
            for (int blk = 0; blk < nBlocks; ++blk) {
                for (int i = 0; i < blockSize; ++i) {
                    const float s = static_cast<float>(amp24 * std::sin(ph));
                    ph += 2.0 * 3.14159265358979323846 * 4000.0 / sr;
                    b.setSample(0, i, s);
                    b.setSample(1, i, s);
                }
                d.process(b, true, 1.0f, filter, 0.5f);
                if (blk >= 4) {
                    const float* p = b.getReadPointer(0);
                    for (int i = 0; i < blockSize; ++i) {
                        acc += static_cast<double>(p[i]) * static_cast<double>(p[i]);
                        ++count;
                    }
                }
            }
            return 20.0 * std::log10(std::sqrt(acc / std::max(1, count)) + 1e-12);
        };

        const double rms0 = measureDrt4kRmsDb(0.0f);
        const double rms1 = measureDrt4kRmsDb(1.0f);
        if (!(rms1 < rms0 - 6.0)) {
            std::cerr << "[FAIL] DistortionPedal RAT Filter direction failed: filter=0 -> " << rms0
                      << " dB, filter=1 -> " << rms1 << " dB" << std::endl;
            return 1;
        }
        std::cout << "[PASS] DistortionPedal RAT Filter: filter=0 -> " << rms0
                  << " dB, filter=1 -> " << rms1 << " dB" << std::endl;
    }

    // 8. Targeted unit check: NamAmpEngine large-block chunking (blockSize=128, process 512 samples)
    {
        const juce::File tempNamChunk = scratch.getChildFile("buzzrig_test_chunk.nam");
        const juce::String chunkNamJson = R"({
            "version": "0.5.4",
            "metadata": { "loudness": -18.0 },
            "architecture": "Linear",
            "config": { "receptive_field": 4, "bias": false },
            "weights": [0.85, 0.10, -0.05, 0.02],
            "sample_rate": 48000
        })";
        tempNamChunk.replaceWithText(chunkNamJson);

        buzzrig::NamAmpEngine chunkAmp;
        chunkAmp.prepare(sr, 128);
        const auto err = chunkAmp.loadNamModel(2, tempNamChunk, "ChunkTest Linear NAM", 998, 1, "amp");
        if (err.isNotEmpty()) {
            std::cerr << "[FAIL] Chunk test NAM load failed: " << err << std::endl;
            tempNamChunk.deleteFile();
            return 1;
        }

        const int bigBlock = 512;
        juce::AudioBuffer<float> bigBuf(2, bigBlock);
        for (int i = 0; i < bigBlock; ++i) {
            const float s = 0.25f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 220.0 * i / sr));
            bigBuf.setSample(0, i, s);
            bigBuf.setSample(1, i, s);
        }

        buzzrig::AmpChannelParams ap;
        ap.gain = 5.0f;
        ap.useNam = true;
        chunkAmp.process(bigBuf, 2, ap, false);

        for (int c = 0; c < 2; ++c) {
            const float* p = bigBuf.getReadPointer(c);
            for (int i = 0; i < bigBlock; ++i) {
                if (!std::isfinite(p[i])) {
                    std::cerr << "[FAIL] NamAmpEngine chunking produced non-finite sample!" << std::endl;
                    tempNamChunk.deleteFile();
                    return 1;
                }
            }
        }
        double tailAcc = 0.0;
        const float* p0 = bigBuf.getReadPointer(0);
        for (int i = 384; i < bigBlock; ++i)
            tailAcc += static_cast<double>(p0[i]) * static_cast<double>(p0[i]);
        const double tailRmsDb = 20.0 * std::log10(std::sqrt(tailAcc / 128.0) + 1e-12);
        chunkAmp.collectGarbage();
        tempNamChunk.deleteFile();
        if (tailRmsDb <= -40.0) {
            std::cerr << "[FAIL] NamAmpEngine large-block tail too quiet: " << tailRmsDb << " dBFS" << std::endl;
            return 1;
        }
        std::cout << "[PASS] NamAmpEngine large-block chunking tail RMS = " << tailRmsDb << " dBFS" << std::endl;
    }

    // 7. GraphicEQ9 Classic / API / SSL — unified Q, response curve, Nyquist, HPF/LPF, analog color & stability
    {
        using buzzrig::EqMode;
        using buzzrig::GraphicEQ9;

        // 7a. getEffectiveQ invariants for all 3 modes
        const double qc0  = GraphicEQ9::getEffectiveQ(4, 0.0, EqMode::Classic);
        const double qc6  = GraphicEQ9::getEffectiveQ(4, 6.0, EqMode::Classic);
        const double qc12 = GraphicEQ9::getEffectiveQ(4, 12.0, EqMode::Classic);
        const double qcm6 = GraphicEQ9::getEffectiveQ(4, -6.0, EqMode::Classic);
        if (std::abs(qc0 - GraphicEQ9::kClassicQ) > 1e-12 ||
            std::abs(qc6 - GraphicEQ9::kClassicQ) > 1e-12 ||
            std::abs(qc12 - GraphicEQ9::kClassicQ) > 1e-12 ||
            std::abs(qcm6 - GraphicEQ9::kClassicQ) > 1e-12) {
            std::cerr << "[FAIL] GraphicEQ9 Classic Q not constant" << std::endl;
            return 1;
        }
        if (std::abs(GraphicEQ9::getEffectiveQ(0, 12.0, EqMode::Classic) - GraphicEQ9::kQ) > 1e-12 ||
            std::abs(GraphicEQ9::getEffectiveQ(8, -12.0, EqMode::Classic) - GraphicEQ9::kQ) > 1e-12) {
            std::cerr << "[FAIL] GraphicEQ9 Classic shelf Q != kQ" << std::endl;
            return 1;
        }

        const double qa2  = GraphicEQ9::getEffectiveQ(4, 2.0, EqMode::Api);
        const double qa6  = GraphicEQ9::getEffectiveQ(4, 6.0, EqMode::Api);
        const double qa12 = GraphicEQ9::getEffectiveQ(4, 12.0, EqMode::Api);
        const double qam6 = GraphicEQ9::getEffectiveQ(4, -6.0, EqMode::Api);
        if (!(qa12 > qa6 && qa6 > qa2) || std::abs(qa6 - qam6) > 1e-12) {
            std::cerr << "[FAIL] GraphicEQ9 API proportional-Q invalid: " << qa2 << " " << qa6 << " " << qa12 << std::endl;
            return 1;
        }

        const double qs2  = GraphicEQ9::getEffectiveQ(4, 2.0, EqMode::Ssl);
        const double qs6  = GraphicEQ9::getEffectiveQ(4, 6.0, EqMode::Ssl);
        const double qs12 = GraphicEQ9::getEffectiveQ(4, 12.0, EqMode::Ssl);
        const double qsm6 = GraphicEQ9::getEffectiveQ(4, -6.0, EqMode::Ssl);
        if (!(qs12 > qs6 && qs6 > qs2) || std::abs(qs6 - qsm6) > 1e-12) {
            std::cerr << "[FAIL] GraphicEQ9 SSL Q invalid: " << qs2 << " " << qs6 << " " << qs12 << std::endl;
            return 1;
        }
        if (!(qs12 > qa12 && qa12 > qc12)) {
            std::cerr << "[FAIL] GraphicEQ9 Q@12dB ordering failed: SSL=" << qs12 << " API=" << qa12 << " Classic=" << qc12 << std::endl;
            return 1;
        }
        if (!(GraphicEQ9::getEffectiveQ(0, 12.0, EqMode::Ssl) > GraphicEQ9::getEffectiveQ(0, 0.0, EqMode::Ssl))) {
            std::cerr << "[FAIL] GraphicEQ9 SSL shelf Q did not rise with gain" << std::endl;
            return 1;
        }

        // 7b. Exact boost/cut cancellation across all 3 modes (+6/-6 and +12/-12)
        const std::array<float, 6> cancelFreqs = {65.0f, 250.0f, 1000.0f, 4000.0f, 8000.0f, 16000.0f};
        for (EqMode m : {EqMode::Classic, EqMode::Api, EqMode::Ssl}) {
            for (float gDb : {6.0f, 12.0f}) {
                std::array<float, 9> gPos{}, gNeg{};
                gPos[4] = gDb; gNeg[4] = -gDb;
                std::array<float, 6> rPos{}, rNeg{};
                GraphicEQ9::evaluateResponseDb(sr, gPos, 20.0f, 20000.0f, cancelFreqs.data(), rPos.data(), 6, m);
                GraphicEQ9::evaluateResponseDb(sr, gNeg, 20.0f, 20000.0f, cancelFreqs.data(), rNeg.data(), 6, m);
                for (size_t i = 0; i < cancelFreqs.size(); ++i) {
                    if (std::abs(rPos[i] + rNeg[i]) > 1e-3f) {
                        std::cerr << "[FAIL] GraphicEQ9 boost/cut did not cancel mode=" << static_cast<int>(m)
                                  << " g=" << gDb << " f=" << cancelFreqs[i]
                                  << ": " << rPos[i] << " + " << rNeg[i] << std::endl;
                        return 1;
                    }
                }
            }
        }

        // Helper: measure steady-state sine RMS gain (dB) through GraphicEQ9::process()
        auto measureSineDb = [&](double testSr,
                                 const std::array<float, 9>& gains,
                                 float hpfHz,
                                 float lpfHz,
                                 double freqHz,
                                 EqMode mode,
                                 bool analog,
                                 float amp = 0.25f) {
            GraphicEQ9 testEq;
            testEq.prepare(testSr);
            juce::AudioBuffer<float> b(2, 256);
            double ph = 0.0;
            const double dPh = 2.0 * 3.14159265358979323846 * freqHz / testSr;
            double inSq = 0.0, outSq = 0.0;
            const int totalBlocks = (freqHz < 200.0) ? 120 : 40;
            const int measBlocks  = (freqHz < 200.0) ? 60 : 10;
            for (int blk = 0; blk < totalBlocks; ++blk) {
                for (int i = 0; i < 256; ++i) {
                    const float x = amp * static_cast<float>(std::sin(ph));
                    ph += dPh;
                    b.setSample(0, i, x);
                    b.setSample(1, i, x);
                    if (blk >= totalBlocks - measBlocks) inSq += static_cast<double>(x) * static_cast<double>(x);
                }
                testEq.process(b, true, gains, hpfHz, lpfHz, mode, analog);
                if (blk >= totalBlocks - measBlocks) {
                    const float* p = b.getReadPointer(0);
                    for (int i = 0; i < 256; ++i)
                        outSq += static_cast<double>(p[i]) * static_cast<double>(p[i]);
                }
            }
            return static_cast<float>(10.0 * std::log10(std::max(1e-18, outSq) / std::max(1e-18, inSq)));
        };

        // 7c. On-center (1 kHz) & off-center (1.5 kHz) curve-to-DSP match for all 3 modes
        std::array<float, 9> gMid{};
        gMid[4] = 6.0f;
        for (EqMode m : {EqMode::Classic, EqMode::Api, EqMode::Ssl}) {
            for (float f : {1000.0f, 1500.0f}) {
                float pred = 0.0f;
                GraphicEQ9::evaluateResponseDb(sr, gMid, 20.0f, 20000.0f, &f, &pred, 1, m);
                const float meas = measureSineDb(sr, gMid, 20.0f, 20000.0f, f, m, false);
                if (std::abs(meas - pred) > 0.15f) {
                    std::cerr << "[FAIL] GraphicEQ9 mode=" << static_cast<int>(m) << " @" << f
                              << "Hz mismatch: pred=" << pred << " meas=" << meas << std::endl;
                    return 1;
                }
            }
        }

        // 7d. High-frequency Nyquist checks (8 kHz and 16 kHz @ 44.1 kHz & 48 kHz)
        for (double testSr : {44100.0, 48000.0}) {
            for (EqMode m : {EqMode::Classic, EqMode::Api, EqMode::Ssl}) {
                for (int bIdx : {7, 8}) {
                    std::array<float, 9> gHf{};
                    gHf[static_cast<size_t>(bIdx)] = 6.0f;
                    const float f = static_cast<float>(GraphicEQ9::kBandFreqs[static_cast<size_t>(bIdx)]);
                    float pred = 0.0f;
                    GraphicEQ9::evaluateResponseDb(testSr, gHf, 20.0f, 20000.0f, &f, &pred, 1, m);
                    const float meas = measureSineDb(testSr, gHf, 20.0f, 20000.0f, f, m, false);
                    if (std::abs(meas - pred) > 0.15f) {
                        std::cerr << "[FAIL] GraphicEQ9 HF sr=" << testSr << " mode=" << static_cast<int>(m)
                                  << " f=" << f << " mismatch: pred=" << pred << " meas=" << meas << std::endl;
                        return 1;
                    }
                }
            }
        }

        // 7e. HPF (12 dB/oct Classic/API vs 18 dB/oct SSL) & LPF match
        std::array<float, 9> gFlat{};
        const float f60 = 60.0f, f8k = 8000.0f;
        float hpfClassic = 0.0f, hpfSsl = 0.0f;
        for (EqMode m : {EqMode::Classic, EqMode::Api, EqMode::Ssl}) {
            float predHp = 0.0f, predLp = 0.0f;
            GraphicEQ9::evaluateResponseDb(sr, gFlat, 120.0f, 20000.0f, &f60, &predHp, 1, m);
            const float measHp = measureSineDb(sr, gFlat, 120.0f, 20000.0f, f60, m, false);
            if (std::abs(measHp - predHp) > 0.15f) {
                std::cerr << "[FAIL] GraphicEQ9 HPF mode=" << static_cast<int>(m)
                          << " mismatch: pred=" << predHp << " meas=" << measHp << std::endl;
                return 1;
            }
            if (m == EqMode::Classic) hpfClassic = measHp;
            if (m == EqMode::Ssl)     hpfSsl = measHp;

            GraphicEQ9::evaluateResponseDb(sr, gFlat, 20.0f, 4000.0f, &f8k, &predLp, 1, m);
            const float measLp = measureSineDb(sr, gFlat, 20.0f, 4000.0f, f8k, m, false);
            if (std::abs(measLp - predLp) > 0.15f) {
                std::cerr << "[FAIL] GraphicEQ9 LPF mode=" << static_cast<int>(m)
                          << " mismatch: pred=" << predLp << " meas=" << measLp << std::endl;
                return 1;
            }
        }
        if (!(hpfSsl < hpfClassic - 4.0f)) {
            std::cerr << "[FAIL] GraphicEQ9 SSL HPF not steeper than Classic: SSL=" << hpfSsl
                      << " Classic=" << hpfClassic << std::endl;
            return 1;
        }

        // 7f. Analog Color: Classic bit-identical; API/SSL linear at -30 dBFS; warm harmonics at -6 dBFS
        {
            GraphicEQ9 eqA, eqB;
            eqA.prepare(sr); eqB.prepare(sr);
            juce::AudioBuffer<float> bA(2, 256), bB(2, 256);
            for (int i = 0; i < 256; ++i) {
                const float x = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 220.0 * i / sr));
                bA.setSample(0, i, x); bA.setSample(1, i, x);
                bB.setSample(0, i, x); bB.setSample(1, i, x);
            }
            eqA.process(bA, true, gMid, 20.0f, 20000.0f, EqMode::Classic, false);
            eqB.process(bB, true, gMid, 20.0f, 20000.0f, EqMode::Classic, true);
            float maxDiff = 0.0f;
            for (int i = 0; i < 256; ++i)
                maxDiff = std::max(maxDiff, std::abs(bA.getSample(0, i) - bB.getSample(0, i)));
            if (maxDiff != 0.0f) {
                std::cerr << "[FAIL] GraphicEQ9 Classic analogColor not bypassed: maxDiff=" << maxDiff << std::endl;
                return 1;
            }

            // Small-signal linearity (-30 dBFS = 0.0316 peak)
            for (EqMode m : {EqMode::Api, EqMode::Ssl}) {
                for (float f : {250.0f, 1000.0f, 8000.0f}) {
                    float pred = 0.0f;
                    GraphicEQ9::evaluateResponseDb(sr, gFlat, 20.0f, 20000.0f, &f, &pred, 1, m);
                    const float meas = measureSineDb(sr, gFlat, 20.0f, 20000.0f, f, m, true, 0.0316f);
                    if (std::abs(meas - pred) > 0.15f) {
                        std::cerr << "[FAIL] GraphicEQ9 analog small-signal mode=" << static_cast<int>(m)
                                  << " @" << f << "Hz: pred=" << pred << " meas=" << meas << std::endl;
                        return 1;
                    }
                }
            }
        }

        // 7g. Extreme stability & live mode switching
        {
            GraphicEQ9 eqStab;
            eqStab.prepare(sr);
            std::array<float, 9> gMax, gMin;
            gMax.fill(12.0f); gMin.fill(-12.0f);
            juce::AudioBuffer<float> b(2, 256);
            float stabPeak = 0.0f;
            const EqMode seq[4] = {EqMode::Classic, EqMode::Api, EqMode::Ssl, EqMode::Classic};
            for (int blk = 0; blk < 24; ++blk) {
                for (int i = 0; i < 256; ++i) {
                    const float x = 0.25f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * (blk * 256 + i) / sr));
                    b.setSample(0, i, x); b.setSample(1, i, x);
                }
                const auto& g = (blk % 2 == 0) ? gMax : gMin;
                eqStab.process(b, true, g, 120.0f, 8000.0f, seq[blk % 4], true);
                for (int i = 0; i < 256; ++i) {
                    const float v = b.getSample(0, i);
                    if (!std::isfinite(v)) {
                        std::cerr << "[FAIL] GraphicEQ9 extreme/switching produced non-finite sample!" << std::endl;
                        return 1;
                    }
                    stabPeak = std::max(stabPeak, std::abs(v));
                }
            }
            if (stabPeak >= 4.0f) {
                std::cerr << "[FAIL] GraphicEQ9 extreme/switching peak too high: " << stabPeak << std::endl;
                return 1;
            }
        }

        std::cout << "[PASS] GraphicEQ9 Classic/API/SSL (HPF@60Hz Classic=" << hpfClassic
                  << " dB, SSL=" << hpfSsl << " dB, Nyquist 44.1/48kHz, Analog & Stability)" << std::endl;
    }

    // 8. Api550bEQ & Ssl4000EQ — proportional-Q, reciprocity, G-292 overshoot, E-mode Bell, /3 x3, HPF 18dB/oct, curve-to-DSP match
    {
        using buzzrig::Api550bEQ;
        using buzzrig::Api550bParams;
        using buzzrig::Ssl4000EQ;
        using buzzrig::Ssl4000Params;

        // 8a. Api550bEQ Proportional-Q monotonicity & boost/cut reciprocity
        if (!(Api550bEQ::getBellQ(12.0) > Api550bEQ::getBellQ(6.0) &&
              Api550bEQ::getBellQ(6.0) > Api550bEQ::getBellQ(2.0))) {
            std::cerr << "[FAIL] Api550bEQ proportional-Q not monotonic" << std::endl;
            return 1;
        }
        {
            Api550bParams pos, neg;
            pos.gainDb = {6.0f, -6.0f, 9.0f, 6.0f};
            neg.gainDb = {-6.0f, 6.0f, -9.0f, -6.0f};
            const std::array<float, 6> fs = {50.0f, 200.0f, 500.0f, 1500.0f, 4000.0f, 12000.0f};
            std::array<float, 6> rp{}, rn{};
            Api550bEQ::evaluateResponseDb(sr, pos, fs.data(), rp.data(), 6);
            Api550bEQ::evaluateResponseDb(sr, neg, fs.data(), rn.data(), 6);
            for (size_t i = 0; i < fs.size(); ++i) {
                if (std::abs(rp[i] + rn[i]) > 1e-3f) {
                    std::cerr << "[FAIL] Api550bEQ boost/cut did not cancel at " << fs[i] << " Hz" << std::endl;
                    return 1;
                }
            }
        }

        auto measureApiSineDb = [&](double testSr, const Api550bParams& ap, double freqHz) {
            Api550bEQ eq;
            eq.prepare(testSr);
            juce::AudioBuffer<float> b(2, 256);
            double ph = 0.0, inSq = 0.0, outSq = 0.0;
            const double dPh = 2.0 * 3.14159265358979323846 * freqHz / testSr;
            const int totalBlocks = (freqHz < 200.0) ? 120 : 40;
            const int measBlocks  = (freqHz < 200.0) ? 60 : 10;
            for (int blk = 0; blk < totalBlocks; ++blk) {
                for (int i = 0; i < 256; ++i) {
                    const float x = 0.0316f * static_cast<float>(std::sin(ph));
                    ph += dPh;
                    b.setSample(0, i, x); b.setSample(1, i, x);
                    if (blk >= totalBlocks - measBlocks) inSq += static_cast<double>(x) * static_cast<double>(x);
                }
                eq.process(b, true, ap);
                if (blk >= totalBlocks - measBlocks) {
                    const float* p = b.getReadPointer(0);
                    for (int i = 0; i < 256; ++i) outSq += static_cast<double>(p[i]) * static_cast<double>(p[i]);
                }
            }
            return static_cast<float>(10.0 * std::log10(std::max(1e-18, outSq) / std::max(1e-18, inSq)));
        };

        {
            Api550bParams ap;
            ap.freqIdx = {3, 3, 2, 3}; // 100, 240, 3k, 10k
            ap.gainDb = {6.0f, 0.0f, -6.0f, 4.0f};
            ap.filterOn = true;
            ap.outputDb = 2.0f;
            for (float f : {40.0f, 100.0f, 1000.0f, 3000.0f, 10000.0f, 16000.0f}) {
                float pred = 0.0f;
                Api550bEQ::evaluateResponseDb(sr, ap, &f, &pred, 1);
                const float meas = measureApiSineDb(sr, ap, f);
                if (std::abs(meas - pred) > 0.15f) {
                    std::cerr << "[FAIL] Api550bEQ @" << f << "Hz mismatch: pred=" << pred << " meas=" << meas << std::endl;
                    return 1;
                }
            }
        }
        std::cout << "[PASS] Api550bEQ (Proportional-Q, reciprocity, filter, output & curve match)" << std::endl;

        // 8b. Ssl4000EQ E-242 vs G-292: overshoot/undershoot, Bell, /3, x3, 18dB/oct HPF, curve match
        {
            Ssl4000Params pE, pG;
            pE.isGSeries = false; pE.lfFreqHz = 200.0f; pE.lfGainDb = 15.0f;
            pG.isGSeries = true;  pG.lfFreqHz = 200.0f; pG.lfGainDb = 15.0f;
            float maxE = -100.0f, minE = 100.0f, maxG = -100.0f, minG = 100.0f;
            for (int i = 0; i < 200; ++i) {
                const float f = 20.0f * std::pow(1000.0f, static_cast<float>(i) / 199.0f);
                float rE = 0.0f, rG = 0.0f;
                Ssl4000EQ::evaluateResponseDb(sr, pE, &f, &rE, 1);
                Ssl4000EQ::evaluateResponseDb(sr, pG, &f, &rG, 1);
                maxE = std::max(maxE, rE); minE = std::min(minE, rE);
                maxG = std::max(maxG, rG); minG = std::min(minG, rG);
            }
            if (maxG < 15.5f || minG > -0.5f) {
                std::cerr << "[FAIL] Ssl4000EQ G-292 shelf missing overshoot/undershoot: maxG=" << maxG << " minG=" << minG << std::endl;
                return 1;
            }
            if (maxE > 15.05f || minE < -0.05f) {
                std::cerr << "[FAIL] Ssl4000EQ E-242 shelf not monotonic: maxE=" << maxE << " minE=" << minE << std::endl;
                return 1;
            }
        }

        auto measureSslSineDb = [&](double testSr, const Ssl4000Params& sp, double freqHz) {
            Ssl4000EQ eq;
            eq.prepare(testSr);
            juce::AudioBuffer<float> b(2, 256);
            double ph = 0.0, inSq = 0.0, outSq = 0.0;
            const double dPh = 2.0 * 3.14159265358979323846 * freqHz / testSr;
            const int totalBlocks = (freqHz < 200.0) ? 120 : 40;
            const int measBlocks  = (freqHz < 200.0) ? 60 : 10;
            for (int blk = 0; blk < totalBlocks; ++blk) {
                for (int i = 0; i < 256; ++i) {
                    const float x = 0.0316f * static_cast<float>(std::sin(ph));
                    ph += dPh;
                    b.setSample(0, i, x); b.setSample(1, i, x);
                    if (blk >= totalBlocks - measBlocks) inSq += static_cast<double>(x) * static_cast<double>(x);
                }
                eq.process(b, true, sp);
                if (blk >= totalBlocks - measBlocks) {
                    const float* p = b.getReadPointer(0);
                    for (int i = 0; i < 256; ++i) outSq += static_cast<double>(p[i]) * static_cast<double>(p[i]);
                }
            }
            return static_cast<float>(10.0 * std::log10(std::max(1e-18, outSq) / std::max(1e-18, inSq)));
        };

        {
            Ssl4000Params sp;
            sp.isGSeries = true;
            sp.hpfHz = 120.0f;
            sp.lpfHz = 8000.0f;
            sp.lmfFreqHz = 600.0f; sp.lmfDiv3 = true; sp.lmfGainDb = 6.0f; sp.lmfQ = 1.5f;
            sp.hmfFreqHz = 2000.0f; sp.hmfMul3 = true; sp.hmfGainDb = -6.0f; sp.hmfQ = 1.5f;
            for (float f : {60.0f, 200.0f, 1000.0f, 6000.0f, 12000.0f}) {
                float pred = 0.0f;
                Ssl4000EQ::evaluateResponseDb(sr, sp, &f, &pred, 1);
                const float meas = measureSslSineDb(sr, sp, f);
                if (std::abs(meas - pred) > 0.15f) {
                    std::cerr << "[FAIL] Ssl4000EQ G-mode @" << f << "Hz mismatch: pred=" << pred << " meas=" << meas << std::endl;
                    return 1;
                }
            }
        }
        std::cout << "[PASS] Ssl4000EQ E-242/G-292 (overshoot, Bell, /3, x3, 18dB/oct HPF & curve match)" << std::endl;
    }

    // 9. Neve1073EQ — stepped bands, reciprocity, 18 dB/oct HPF, curve-to-DSP match, transformer colour
    {
        using buzzrig::Neve1073EQ;
        using buzzrig::Neve1073Params;
        const double nsr = 48000.0;

        auto measureNeve = [&](const Neve1073Params& np, double freqHz, float amp, double* h2Db = nullptr, double* h3Db = nullptr) {
            Neve1073EQ eq;
            eq.prepare(nsr);
            const int blk = 256, totalBlocks = (freqHz < 200.0) ? 160 : 60, measBlocks = (freqHz < 200.0) ? 80 : 30;
            juce::AudioBuffer<float> b(2, blk);
            const double dPh = 2.0 * 3.14159265358979323846 * freqHz / nsr;
            double ph = 0.0, inSq = 0.0, outSq = 0.0, c1 = 0, s1 = 0, c2 = 0, s2 = 0, c3 = 0, s3 = 0;
            long n = 0;
            for (int bi = 0; bi < totalBlocks; ++bi) {
                for (int i = 0; i < blk; ++i) {
                    const float x = amp * static_cast<float>(std::sin(ph));
                    b.setSample(0, i, x); b.setSample(1, i, x);
                    if (bi >= totalBlocks - measBlocks) inSq += static_cast<double>(x) * x;
                    ph += dPh;
                }
                eq.process(b, true, np);
                if (bi >= totalBlocks - measBlocks) {
                    const float* o = b.getReadPointer(0);
                    for (int i = 0; i < blk; ++i, ++n) {
                        const double y = o[i];
                        outSq += y * y;
                        const double t = 2.0 * 3.14159265358979323846 * freqHz / nsr * static_cast<double>(n + (long) (totalBlocks - measBlocks) * blk);
                        c1 += y * std::cos(t);     s1 += y * std::sin(t);
                        c2 += y * std::cos(2 * t); s2 += y * std::sin(2 * t);
                        c3 += y * std::cos(3 * t); s3 += y * std::sin(3 * t);
                    }
                }
            }
            if (h2Db) *h2Db = 10.0 * std::log10(std::max(1e-30, (c2 * c2 + s2 * s2) / std::max(1e-30, c1 * c1 + s1 * s1)));
            if (h3Db) *h3Db = 10.0 * std::log10(std::max(1e-30, (c3 * c3 + s3 * s3) / std::max(1e-30, c1 * c1 + s1 * s1)));
            return static_cast<float>(10.0 * std::log10(std::max(1e-18, outSq) / std::max(1e-18, inSq)));
        };

        // 9a. Curve matches processed sine at low level; boost/cut reciprocity
        Neve1073Params np;
        np.hpfIdx = 2; np.lfIdx = 2; np.lfGainDb = 8.0f; np.midIdx = 3; np.midGainDb = -9.0f; np.hfGainDb = 12.0f;
        for (float f : {40.0f, 110.0f, 600.0f, 3200.0f, 9000.0f, 14000.0f}) {
            float pred = 0.0f;
            Neve1073EQ::evaluateResponseDb(nsr, np, &f, &pred, 1);
            const float meas = measureNeve(np, f, 0.0316f);
            if (std::abs(meas - pred) > 0.35f) {
                std::cerr << "[FAIL] Neve1073EQ @" << f << "Hz mismatch: pred=" << pred << " meas=" << meas << std::endl;
                return 1;
            }
        }
        {
            Neve1073Params up, dn;
            up.midGainDb = 12.0f; up.lfGainDb = 10.0f; up.hfGainDb = 8.0f;
            dn.midGainDb = -12.0f; dn.lfGainDb = -10.0f; dn.hfGainDb = -8.0f;
            for (float f : {50.0f, 300.0f, 1600.0f, 5000.0f, 12000.0f}) {
                float a = 0.0f, b2 = 0.0f;
                Neve1073EQ::evaluateResponseDb(nsr, up, &f, &a, 1);
                Neve1073EQ::evaluateResponseDb(nsr, dn, &f, &b2, 1);
                if (std::abs(a + b2) > 0.02f) {
                    std::cerr << "[FAIL] Neve1073EQ boost/cut not reciprocal at " << f << " Hz: " << a << " / " << b2 << std::endl;
                    return 1;
                }
            }
        }
        // 9b. HPF 80 Hz is 18 dB/oct (about -18 dB at 40 Hz) and -3 dB at the corner
        {
            Neve1073Params hp; hp.hpfIdx = 2;
            float f40 = 40.0f, f80 = 80.0f, r40 = 0.0f, r80 = 0.0f;
            Neve1073EQ::evaluateResponseDb(nsr, hp, &f40, &r40, 1);
            Neve1073EQ::evaluateResponseDb(nsr, hp, &f80, &r80, 1);
            if (!(r40 < -16.0f && r40 > -20.5f && r80 < -2.0f && r80 > -4.5f)) {
                std::cerr << "[FAIL] Neve1073EQ HPF slope: 40Hz=" << r40 << " 80Hz=" << r80 << std::endl;
                return 1;
            }
        }
        // 9c. Flat settings are transparent at low level; transformer colour appears when driven
        {
            Neve1073Params flat;
            const float flatDb = measureNeve(flat, 1000.0, 0.0316f);
            double h2 = 0.0, h3 = 0.0, h2Lo = 0.0, h3Lo = 0.0;
            measureNeve(flat, 1000.0, 0.0316f, &h2Lo, &h3Lo);
            Neve1073Params hot; hot.inputDb = 12.0f; hot.outputDb = -12.0f;
            const float hotDb = measureNeve(hot, 100.0, 0.25f, &h2, &h3);
            if (std::abs(flatDb) > 0.1f || h2Lo > -70.0 || !(h2 > -50.0) || !std::isfinite(hotDb)) {
                std::cerr << "[FAIL] Neve1073EQ colour: flat=" << flatDb << " dB, H2(lo)=" << h2Lo
                          << " dB, H2(hot)=" << h2 << " dB, H3(hot)=" << h3 << " dB" << std::endl;
                return 1;
            }
        }
        // 9d. Bypass resets and passes the buffer untouched; stepping parameters stays finite
        {
            Neve1073EQ eq; eq.prepare(nsr);
            juce::AudioBuffer<float> b(2, 480), ref(2, 480);
            for (int i = 0; i < 480; ++i) { const float x = 0.3f * std::sin(0.05f * static_cast<float>(i)); b.setSample(0, i, x); b.setSample(1, i, x); ref.setSample(0, i, x); ref.setSample(1, i, x); }
            eq.process(b, false, np);
            if (b.getMagnitude(0, 480) != ref.getMagnitude(0, 480) || std::abs(b.getSample(0, 100) - ref.getSample(0, 100)) > 0.0f) {
                std::cerr << "[FAIL] Neve1073EQ bypass altered audio" << std::endl; return 1;
            }
            for (int step = 0; step < 40; ++step) {
                Neve1073Params q; q.hpfIdx = step % 5; q.lfIdx = step % 4; q.midIdx = step % 6;
                q.lfGainDb = (step % 2 ? 16.0f : -16.0f); q.midGainDb = (step % 3 ? 18.0f : -18.0f); q.hfGainDb = (step % 5 ? -16.0f : 16.0f);
                for (int i = 0; i < 480; ++i) { const float x = 0.6f * std::sin(0.07f * static_cast<float>(i + step * 480)); b.setSample(0, i, x); b.setSample(1, i, -x); }
                eq.process(b, true, q);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 480; ++i)
                        if (!std::isfinite(b.getSample(ch, i)) || std::abs(b.getSample(ch, i)) > 8.0f) {
                            std::cerr << "[FAIL] Neve1073EQ unstable at step " << step << std::endl; return 1;
                        }
            }
        }
        std::cout << "[PASS] Neve1073EQ (curve match, reciprocity, 18dB/oct HPF, transformer colour, bypass & stability)" << std::endl;
    }

    std::cout << "[SUCCESS] All BuzzRig DSP + NAM Core + Dual Cab IR + Tuner checks passed! Peak=" << maxPeak << std::endl;
    return 0;
}
