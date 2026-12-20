#include "dsp/PolyPitchEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace polypitch;

namespace {

struct WavData {
    int sampleRate = 48000;
    int numChannels = 1;
    std::vector<std::vector<float>> channels;
};

bool readWav(const std::string& path, WavData& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;

    char riff[4];
    uint32_t fileSize = 0;
    char wave[4];
    f.read(riff, 4);
    f.read(reinterpret_cast<char*>(&fileSize), 4);
    f.read(wave, 4);
    if (std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(wave, "WAVE", 4) != 0)
        return false;

    uint16_t audioFormat = 0, numChannels = 0, bitsPerSample = 0;
    uint32_t sampleRate = 0;
    std::vector<uint8_t> rawData;

    while (f) {
        char chunkId[4];
        uint32_t chunkSize = 0;
        f.read(chunkId, 4);
        f.read(reinterpret_cast<char*>(&chunkSize), 4);
        if (!f) break;

        if (std::memcmp(chunkId, "fmt ", 4) == 0 && chunkSize >= 16) {
            uint32_t byteRate = 0;
            uint16_t blockAlign = 0;
            f.read(reinterpret_cast<char*>(&audioFormat), 2);
            f.read(reinterpret_cast<char*>(&numChannels), 2);
            f.read(reinterpret_cast<char*>(&sampleRate), 4);
            f.read(reinterpret_cast<char*>(&byteRate), 4);
            f.read(reinterpret_cast<char*>(&blockAlign), 2);
            f.read(reinterpret_cast<char*>(&bitsPerSample), 2);
            if (chunkSize > 16)
                f.seekg(static_cast<std::streamoff>(chunkSize - 16), std::ios::cur);
        } else if (std::memcmp(chunkId, "data", 4) == 0) {
            rawData.resize(chunkSize);
            f.read(reinterpret_cast<char*>(rawData.data()), static_cast<std::streamsize>(chunkSize));
        } else {
            f.seekg(static_cast<std::streamoff>(chunkSize), std::ios::cur);
        }
    }

    if (rawData.empty() || numChannels == 0 || sampleRate == 0)
        return false;

    const int bytesPerSample = bitsPerSample / 8;
    const int numFrames = static_cast<int>(rawData.size()) / (numChannels * bytesPerSample);
    out.sampleRate = static_cast<int>(sampleRate);
    out.numChannels = static_cast<int>(numChannels);
    out.channels.assign(numChannels, std::vector<float>(static_cast<size_t>(numFrames), 0.0f));

    const uint8_t* ptr = rawData.data();
    for (int i = 0; i < numFrames; ++i) {
        for (int ch = 0; ch < numChannels; ++ch) {
            float sample = 0.0f;
            if (audioFormat == 3 && bitsPerSample == 32) {
                std::memcpy(&sample, ptr, 4);
            } else if (audioFormat == 1 && bitsPerSample == 16) {
                int16_t s = 0;
                std::memcpy(&s, ptr, 2);
                sample = static_cast<float>(s) / 32768.0f;
            } else if (audioFormat == 1 && bitsPerSample == 24) {
                int32_t s = (static_cast<int32_t>(ptr[0])) | (static_cast<int32_t>(ptr[1]) << 8) | (static_cast<int32_t>(ptr[2]) << 16);
                if (s & 0x800000) s |= ~0xFFFFFF;
                sample = static_cast<float>(s) / 8388608.0f;
            } else {
                return false;
            }
            ptr += bytesPerSample;
            out.channels[static_cast<size_t>(ch)][static_cast<size_t>(i)] = sample;
        }
    }
    return true;
}

bool writeWavFloat32(const std::string& path, const WavData& wav) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;

    const uint16_t numCh = static_cast<uint16_t>(wav.numChannels);
    const uint32_t sr = static_cast<uint32_t>(wav.sampleRate);
    const uint32_t numFrames = static_cast<uint32_t>(wav.channels[0].size());
    const uint16_t bitsPerSample = 32;
    const uint16_t audioFormat = 3; // IEEE float
    const uint16_t blockAlign = numCh * 4;
    const uint32_t byteRate = sr * blockAlign;
    const uint32_t dataSize = numFrames * blockAlign;
    const uint32_t riffSize = 36 + dataSize;

    f.write("RIFF", 4);
    f.write(reinterpret_cast<const char*>(&riffSize), 4);
    f.write("WAVE", 4);
    f.write("fmt ", 4);
    uint32_t fmtSize = 16;
    f.write(reinterpret_cast<const char*>(&fmtSize), 4);
    f.write(reinterpret_cast<const char*>(&audioFormat), 2);
    f.write(reinterpret_cast<const char*>(&numCh), 2);
    f.write(reinterpret_cast<const char*>(&sr), 4);
    f.write(reinterpret_cast<const char*>(&byteRate), 4);
    f.write(reinterpret_cast<const char*>(&blockAlign), 2);
    f.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
    f.write("data", 4);
    f.write(reinterpret_cast<const char*>(&dataSize), 4);

    for (uint32_t i = 0; i < numFrames; ++i) {
        for (uint16_t ch = 0; ch < numCh; ++ch) {
            float s = wav.channels[ch][i];
            f.write(reinterpret_cast<const char*>(&s), 4);
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::printf("Usage: pitch_cli <input.wav> <output.wav> <semitones> [mode: tight|balanced|ultra] [formant 0..100] [mix 0..100] [chug: 0|1]\n");
        std::printf("Example: pitch_cli guitar_di.wav guitar_drop_b.wav -5 balanced 65 100 1\n");
        return 1;
    }

    const std::string inPath = argv[1];
    const std::string outPath = argv[2];
    const float semitones = std::stof(argv[3]);
    QualityMode mode = QualityMode::Balanced;
    if (argc >= 5) {
        std::string m = argv[4];
        if (m == "tight") mode = QualityMode::Tight;
        else if (m == "ultra") mode = QualityMode::Ultra;
    }
    const float formant = (argc >= 6) ? (std::stof(argv[5]) * 0.01f) : 0.65f;
    const float mix = (argc >= 7) ? (std::stof(argv[6]) * 0.01f) : 1.0f;
    bool chug = false;
    if (argc >= 8) {
        std::string c = argv[7];
        chug = (c == "1" || c == "true" || c == "chug" || c == "on");
    }

    WavData inWav;
    if (!readWav(inPath, inWav)) {
        std::fprintf(stderr, "Error: Failed to read WAV file '%s' (supported: 16/24-bit PCM or 32-bit float)\n", inPath.c_str());
        return 1;
    }

    const int numCh = std::min(inWav.numChannels, 2);
    const int origFrames = static_cast<int>(inWav.channels[0].size());

    PolyPitchEngine engine;
    engine.prepare(static_cast<double>(inWav.sampleRate), numCh, mode);
    EngineParams params;
    params.semitones = semitones;
    params.formantPreserve = formant;
    params.mix = mix;
    params.mode = mode;
    params.chugMode = chug;
    engine.setParams(params);

    const int latency = engine.getLatencySamples();
    const int paddedFrames = origFrames + latency;

    std::vector<std::vector<float>> paddedIn(static_cast<size_t>(numCh), std::vector<float>(static_cast<size_t>(paddedFrames), 0.0f));
    std::vector<std::vector<float>> paddedOut(static_cast<size_t>(numCh), std::vector<float>(static_cast<size_t>(paddedFrames), 0.0f));
    for (int ch = 0; ch < numCh; ++ch) {
        std::copy(inWav.channels[static_cast<size_t>(ch)].begin(),
                  inWav.channels[static_cast<size_t>(ch)].end(),
                  paddedIn[static_cast<size_t>(ch)].begin());
    }

    constexpr int blockSize = 256;
    for (int pos = 0; pos < paddedFrames; pos += blockSize) {
        const int n = std::min(blockSize, paddedFrames - pos);
        const float* inPtrs[2] = {paddedIn[0].data() + pos, numCh > 1 ? paddedIn[1].data() + pos : nullptr};
        float* outPtrs[2] = {paddedOut[0].data() + pos, numCh > 1 ? paddedOut[1].data() + pos : nullptr};
        engine.process(inPtrs, outPtrs, numCh, n);
    }

    // Trim leading algorithmic latency so output is 100% sample-aligned with input
    WavData outWav;
    outWav.sampleRate = inWav.sampleRate;
    outWav.numChannels = numCh;
    outWav.channels.resize(static_cast<size_t>(numCh));
    for (int ch = 0; ch < numCh; ++ch) {
        outWav.channels[static_cast<size_t>(ch)].assign(
            paddedOut[static_cast<size_t>(ch)].begin() + latency,
            paddedOut[static_cast<size_t>(ch)].begin() + latency + origFrames);
    }

    if (!writeWavFloat32(outPath, outWav)) {
        std::fprintf(stderr, "Error: Failed to write output WAV '%s'\n", outPath.c_str());
        return 1;
    }

    std::printf("Processed '%s' -> '%s' (%.2f st, %d Hz, %d ch, chug=%s, latency=%.2f ms compensated)\n",
                inPath.c_str(), outPath.c_str(), semitones, inWav.sampleRate, numCh, chug ? "ON" : "OFF", engine.getLatencyMs());
    return 0;
}
