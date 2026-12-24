// parity.cpp - the Multivoicer satellite of one build. "save DIR": states of the build; "run DIR [wav]": one hash per case.
// Built twice: against the sources of 505829d and against the candidate. Same states, same input: the hashes must be equal.
#include "satellite/MultivoicerSatelliteProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>
#include <future>
#include <map>
#include <mutex>
using Proc = buzzrig::satellite::MultivoicerSatelliteProcessor;
struct Config { int mode, voices, detune, human, key, scale, position; };
static std::vector<Config> configs() {
    std::vector<Config> c;
    for (int mode = 0; mode < 3; ++mode) for (int v = 1; v <= 4; ++v) for (int d : {0, 15, 50}) for (int h = 0; h < 3; ++h)
        c.push_back({mode, v, d, h, (int) (c.size() * 5 % 12), (int) (c.size() % 5), (int) (c.size() & 1)});
    return c;
}
static void set(Proc& p, const char* id, float v) { auto* q = p.getValueTreeState().getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static std::vector<float> line(double sr, int n) {
    std::vector<float> x((size_t) n); const int notes[] = {52, 57, 61, 64}; const int len = (int) (0.3 * sr);
    for (int i = 0; i < n; ++i) { const double t = (i % len) / sr, w = 2 * juce::MathConstants<double>::pi * 440.0 * std::pow(2.0, (notes[(i / len) % 4] - 69) / 12.0) * t;
        x[(size_t) i] = (float) (0.25 * std::min(1.0, t * 400) * std::exp(-3 * t) * (std::sin(w) + 0.5 * std::sin(2 * w) + 0.25 * std::sin(3 * w))); }
    return x;
}
int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI gui;
    const std::string what = argv[1]; const juce::File dir(juce::String::fromUTF8(argv[2])); const auto all = configs();
    auto file = [&](size_t i) { return dir.getChildFile("s" + juce::String((int) i) + ".bin"); };
    if (what == "save") {
        for (size_t i = 0; i < all.size(); ++i) { Proc p; const auto& c = all[i];
            set(p, "mode", c.mode); set(p, "voices", c.voices); set(p, "detune", c.detune); set(p, "humanize", c.human); set(p, "key", c.key); set(p, "scale", c.scale); set(p, "position", c.position);
            juce::MemoryBlock m; p.getStateInformation(m); file(i).replaceWithData(m.getData(), m.getSize());
            if (i == 0) dir.getChildFile("preset.json").replaceWithText(p.exportPresetJson()); }
        return 0;
    }
    std::vector<float> di;
    if (argc > 3) { juce::WavAudioFormat f; std::unique_ptr<juce::AudioFormatReader> r(f.createReaderFor(new juce::FileInputStream(juce::File(juce::String::fromUTF8(argv[3]))), true));
        juce::AudioBuffer<float> b(1, 48000 * 3); r->read(&b, 0, 48000 * 3, 48000 * (argc > 4 ? std::atoi(argv[4]) : 0), true, false); di.assign(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples()); }
    std::map<std::string, std::string> out; std::mutex lock; std::atomic<size_t> next{0}; std::atomic<int> silent{0};
    auto work = [&] {
        for (size_t i; (i = next++) < all.size();) {
            const auto& c = all[i];
            for (double sr : {44100.0, 48000.0, 96000.0}) for (int mono = 0; mono < 2; ++mono) for (int block : {1, 64, 512, 0}) {
                if (!di.empty() && (sr != 48000.0 || block == 1)) continue;
                const auto x = di.empty() ? line(sr, (int) (0.9 * sr)) : di; const int n = (int) x.size();
                Proc p; if (mono) { auto l = p.getBusesLayout(); l.getChannelSet(true, 0) = l.getChannelSet(false, 0) = juce::AudioChannelSet::mono(); p.setBusesLayout(l); }
                juce::MemoryBlock m; file(i).loadFileAsData(m); p.setStateInformation(m.getData(), (int) m.getSize());
                p.setRateAndBufferSizeDetails(sr, 1024); p.prepareToPlay(sr, 1024);
                std::vector<std::array<int, 4>> midi; if (c.mode == 2) midi = {{100, 0x90, 64, 90}, {177, 0x90, 67, 90}, {n / 5, 0x90, 57, 90}, {n / 3, 0xb0, 64, 127}, {n / 3 + 9, 0x80, 64, 0}, {n / 2, 0x90, 71, 90}, {n / 2 + 900, 0xb0, 64, 0}};
                const int turn = n * 11 / 20, back = n * 4 / 5; static const int uneven[] = {37, 512, 1, 200, 700, 64, 333};
                uint64_t h = 1469598103934665603ull; double heard = 0;
                for (int pos = 0, k = 0; pos < n; ++k) {
                    int len = std::min(block ? block : uneven[k % 7], n - pos);
                    for (int edge : {turn, back}) if (pos < edge && pos + len > edge) len = edge - pos;
                    if (pos == turn) { set(p, "voices", (float) (1 + c.voices % 4)); } // automation of VOICES and DETUNE
                    if (pos == back) { set(p, "voices", (float) c.voices); set(p, "detune", (float) (50 - c.detune)); }
                    juce::AudioBuffer<float> b(mono ? 1 : 2, len); juce::MidiBuffer ev;
                    for (int ch = 0; ch < b.getNumChannels(); ++ch) b.copyFrom(ch, 0, x.data() + pos, len);
                    for (auto& e : midi) if (e[0] >= pos && e[0] < pos + len) ev.addEvent(juce::MidiMessage(e[1], e[2], e[3]), e[0] - pos);
                    p.processBlock(b, ev);
                    for (int ch = 0; ch < b.getNumChannels(); ++ch) for (int s = 0; s < len; ++s) { uint32_t u; const float v = b.getSample(ch, s); std::memcpy(&u, &v, 4); h = (h ^ u) * 1099511628211ull; heard += std::abs(v - x[(size_t) (pos + s)]); }
                    pos += len;
                }
                if (heard / n < 1e-4) ++silent;
                char key[96], val[32]; std::snprintf(key, sizeof key, "%03d m%d v%d d%d h%d k%d s%d %.0f %s b%d", (int) i, c.mode, c.voices, c.detune, c.human, c.key, c.scale, sr, mono ? "mono" : "stereo", block);
                std::snprintf(val, sizeof val, "%016llx", (unsigned long long) h); const std::lock_guard<std::mutex> g(lock); out[key] = val;
            }
        }
    };
    std::vector<std::future<void>> jobs; for (int j = 0; j < 5; ++j) jobs.push_back(std::async(std::launch::async, work)); for (auto& j : jobs) j.get();
    for (auto& [k, v] : out) std::printf("%s %s\n", k.c_str(), v.c_str());
    std::fprintf(stderr, "%zu cases, %d without voices\n", out.size(), silent.load());
}
