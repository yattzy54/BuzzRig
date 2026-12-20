#include "dsp/SplicePitchEngine.h"

#include <chrono>
#include <map>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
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
            } else if (audioFormat == 1 && bitsPerSample == 32) {
                int32_t s = 0;
                std::memcpy(&s, ptr, 4);
                sample = static_cast<float>(s) / 2147483648.0f;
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

// Usage: splice_cli <in.wav> <out.wav> <semitones> [key=value ...]
//   dmin, jmin, jmax, win, xmax, xmin, xfrac (ms / fraction), accept, bias, onset=0|1,
//   mix=0..100, raw=1 (keep the reported latency, default trims it like pitch_cli), block=N
int main(int argc, char** argv) {
    if (argc < 4) {
        std::printf("Usage: splice_cli <in.wav> <out.wav> <semitones> [dmin=1.2 jmin=2.5 jmax=25 win=7 xmax=12 xmin=1 xfrac=0.75 accept=0.92 bias=0.06 onset=1 mix=100 raw=0 block=256]\n");
        return 1;
    }
    std::map<std::string, double> kv;
    for (int i = 4; i < argc; ++i) {
        std::string a = argv[i];
        const auto eq = a.find('=');
        if (eq == std::string::npos) { std::fprintf(stderr, "bad arg %s\n", argv[i]); return 1; }
        kv[a.substr(0, eq)] = std::stod(a.substr(eq + 1));
    }
    auto get = [&](const char* k, double d) { auto it = kv.find(k); return it == kv.end() ? d : it->second; };

    WavData inWav;
    if (!readWav(argv[1], inWav)) { std::fprintf(stderr, "Error: cannot read %s\n", argv[1]); return 1; }
    const int numCh = std::min(inWav.numChannels, 2);
    const int frames = static_cast<int>(inWav.channels[0].size());

    polypitch::SplicePitchEngine::Config cfg;
    cfg.minDelayMs = get("dmin", cfg.minDelayMs);
    cfg.minJumpMs = get("jmin", cfg.minJumpMs);
    cfg.maxJumpMs = get("jmax", cfg.maxJumpMs);
    cfg.corrWindowMs = get("win", cfg.corrWindowMs);
    cfg.maxXfadeMs = get("xmax", cfg.maxXfadeMs);
    cfg.minXfadeMs = get("xmin", cfg.minXfadeMs);
    cfg.xfadeFraction = get("xfrac", cfg.xfadeFraction);
    cfg.acceptCorr = get("accept", cfg.acceptCorr);
    cfg.lagBias = get("bias", cfg.lagBias);
    cfg.onsetTracking = get("onset", 1) != 0;
    cfg.onsetHighpass = get("onsethf", 1) != 0;
    cfg.onsetInterruptsXfade = get("onsetxf", 1) != 0;
    cfg.onsetRatio = get("onsetr", cfg.onsetRatio);
    cfg.softOnsetMinLagMs = get("softlag", cfg.softOnsetMinLagMs);
    cfg.accRel = get("accrel", cfg.accRel);
    cfg.accFloor = get("accfloor", cfg.accFloor);
    cfg.accMinLagMs = get("acclag", cfg.accMinLagMs);
    cfg.accResidMs = get("accres", cfg.accResidMs);
    cfg.novDrop = get("nov", cfg.novDrop);
    cfg.novRise = get("novrise", cfg.novRise);
    cfg.novWinMs = get("novwin", cfg.novWinMs);
    cfg.novBackMs = get("novback", cfg.novBackMs);
    cfg.decayDrop = get("ddrop", cfg.decayDrop);
    cfg.upEnvRatio = get("upenv", cfg.upEnvRatio);
    cfg.upEnvGate = get("upgate", cfg.upEnvGate);
    cfg.decayPeakMs = get("dpeak", cfg.decayPeakMs);
    cfg.decayJumpFrac = get("djump", cfg.decayJumpFrac);

    polypitch::SplicePitchEngine eng;
    eng.prepare(inWav.sampleRate, numCh, cfg);
    eng.setSemitones(std::stof(argv[3]));
    eng.setMix(static_cast<float>(get("mix", 100) * 0.01));
    eng.reset();

    const bool raw = get("raw", 0) != 0;
    const int lat = eng.getLatencySamples();
    const int total = frames + (raw ? 0 : lat);
    std::vector<std::vector<float>> in(numCh, std::vector<float>(total, 0.0f)), out(numCh, std::vector<float>(total, 0.0f));
    for (int c = 0; c < numCh; ++c) std::copy(inWav.channels[c].begin(), inWav.channels[c].end(), in[c].begin());

    const int block = static_cast<int>(get("block", 256));
    const char* traceP = std::getenv("SPLICE_TRACE");
    const bool trace = traceP != nullptr;
    std::vector<float> tr;
    const auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < total; pos += block) {
        const int n = std::min(block, total - pos);
        const float* ip[2] = {in[0].data() + pos, numCh > 1 ? in[1].data() + pos : nullptr};
        float* op[2] = {out[0].data() + pos, numCh > 1 ? out[1].data() + pos : nullptr};
        if (trace) {
            for (int k = 0; k < n; ++k) {
                const float* ip1[2] = {ip[0] + k, numCh > 1 ? ip[1] + k : nullptr};
                float* op1[2] = {op[0] + k, numCh > 1 ? op[1] + k : nullptr};
                eng.process(ip1, op1, numCh, 1);
                tr.push_back(static_cast<float>(eng.getCurrentDelaySamples()));
            }
        } else
            eng.process(ip, op, numCh, n);
    }
    if (trace) { std::ofstream tf(traceP, std::ios::binary); tf.write(reinterpret_cast<const char*>(tr.data()), static_cast<std::streamsize>(tr.size() * 4)); }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    WavData o; o.sampleRate = inWav.sampleRate; o.numChannels = numCh; o.channels.resize(numCh);
    for (int c = 0; c < numCh; ++c) o.channels[c].assign(out[c].begin() + (raw ? 0 : lat), out[c].begin() + (raw ? 0 : lat) + frames);
    if (!writeWavFloat32(argv[2], o)) { std::fprintf(stderr, "Error: cannot write %s\n", argv[2]); return 1; }
    std::printf("splice_cli: %.2f st, latency %d smp (%.3f ms)%s, splices %lld, realtime x%.0f\n", std::stof(argv[3]), lat,
                eng.getLatencyMs(), raw ? "" : " trimmed", static_cast<long long>(eng.getSpliceCount()),
                (frames / static_cast<double>(inWav.sampleRate)) / std::max(sec, 1e-9));
    return 0;
}
