// 04-sub-c-tails probe: offline renders of the full BuzzRig processor or of the Chug satellite shell with
// 1 or 2 channels and parameter changes between blocks (hot engine switch). Measurement tool only, no DSP.
//
// Build (not part of the product targets): append to CMakeLists.txt of a measurement worktree
//     add_executable(buzzrig_tails_probe docs/gojira-measurements/v3/iterations/04-sub-c-tails-probe.cpp)
//     target_include_directories(buzzrig_tails_probe PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
//     target_compile_definitions(buzzrig_tails_probe PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
//     target_link_libraries(buzzrig_tails_probe PRIVATE BuzzRig buzzrig_card_params)
// and `cmake --build build --target buzzrig_tails_probe`.
//
// Usage:
//   buzzrig_tails_probe --shell buzz|sat --in in.wav --out out.wav --block N
//        [--set id=value]... [--all-off] [--toggle id=a,b --at s1,s2,...] [--tail N] [--time times.csv]
//   in.wav: 1 or 2 channels (processor is configured with the same number of main channels). Sample rate from the file.
//   --toggle: the parameter is set to a before the first block, then alternates b, a, b ... at the first block
//             boundary at or after each sample position of --at (between processBlock calls, like host automation).
//   --time: write one line per processBlock call (block start sample, microseconds of the call) for CPU spike analysis.
//   stdout: key<TAB>value lines (latency_start, latency_end, channels, nonfinite, peak).
#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/ChugSatelliteProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::satellite::ChugSatelliteProcessor;
namespace P = buzzrig::param;

static void setPlain(juce::AudioProcessorValueTreeState& a, const std::string& id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { std::cerr << "missing parameter " << id << "\n"; std::exit(3); }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}

static void allOff(juce::AudioProcessorValueTreeState& a) {
    const std::pair<const char*, double> offs[] = {
        {P::kPitchSecOn, 0}, {P::kPreFxSecOn, 0}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0},
        {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
        {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
    };
    for (const auto& [id, v] : offs) setPlain(a, id, v);
}

static std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    for (std::string t; std::getline(ss, t, c);) out.push_back(t);
    return out;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::string shell = "buzz", in, out, toggleId, timeFile;
    int block = 512, tail = 0;
    bool off = false;
    std::vector<std::pair<std::string, double>> sets;
    double ta = 0, tb = 0;
    std::vector<long> at;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&] { return std::string(argv[++i]); };
        if (a == "--shell") shell = next();
        else if (a == "--in") in = next();
        else if (a == "--out") out = next();
        else if (a == "--block") block = std::stoi(next());
        else if (a == "--tail") tail = std::stoi(next());
        else if (a == "--all-off") off = true;
        else if (a == "--time") timeFile = next();
        else if (a == "--set") { auto kv = split(next(), '='); sets.emplace_back(kv[0], std::stod(kv[1])); }
        else if (a == "--toggle") { auto kv = split(next(), '='); toggleId = kv[0]; auto v = split(kv[1], ','); ta = std::stod(v[0]); tb = std::stod(v[1]); }
        else if (a == "--at") for (auto& s : split(next(), ',')) at.push_back(std::stol(s));
    }
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(juce::File(in)));
    if (!r) { std::cerr << "cannot read " << in << "\n"; return 2; }
    const int ch = static_cast<int>(r->numChannels);
    const int n = static_cast<int>(r->lengthInSamples);
    const double sr = r->sampleRate;
    juce::AudioBuffer<float> inBuf(ch, n + tail);
    inBuf.clear();
    r->read(&inBuf, 0, n, 0, true, true);
    const int total = n + tail;

    std::unique_ptr<juce::AudioProcessor> proc;
    juce::AudioProcessorValueTreeState* apvts = nullptr;
    BuzzRigProcessor* bz = nullptr;
    if (shell == "buzz") {
        auto p = std::make_unique<BuzzRigProcessor>();
        bz = p.get(); apvts = &p->getAPVTS();
        proc = std::move(p);
    } else {
        auto p = std::make_unique<ChugSatelliteProcessor>();
        apvts = &p->getValueTreeState();
        proc = std::move(p);
    }
    proc->setPlayConfigDetails(ch, ch, sr, block);
    proc->setNonRealtime(true);
    proc->prepareToPlay(sr, block);
    if (bz && off) allOff(*apvts);
    for (auto& [id, v] : sets) setPlain(*apvts, id, v);
    if (!toggleId.empty()) setPlain(*apvts, toggleId, ta);
    if (bz) bz->performHousekeeping();
    std::cout << "channels\t" << proc->getTotalNumInputChannels() << "\n";
    std::cout << "sr\t" << sr << "\nblock\t" << block << "\n";
    std::cout << "latency_start\t" << proc->getLatencySamples() << "\n";

    juce::AudioBuffer<float> outBuf(ch, total);
    juce::MidiBuffer midi;
    size_t nextAt = 0;
    int toggles = 0;
    long nonfinite = 0;
    double peak = 0;
    std::vector<int> toggleBlocks;
    std::vector<std::pair<int, double>> times;
    for (int pos = 0; pos < total; pos += block) {
        const int len = std::min(block, total - pos);
        if (!toggleId.empty() && nextAt < at.size() && pos >= at[nextAt]) {
            while (nextAt < at.size() && pos >= at[nextAt]) ++nextAt;
            ++toggles;
            setPlain(*apvts, toggleId, (toggles % 2) ? tb : ta);
            if (bz) bz->performHousekeeping();
            toggleBlocks.push_back(pos);
        }
        juce::AudioBuffer<float> w(ch, len);
        for (int c = 0; c < ch; ++c) w.copyFrom(c, 0, inBuf, c, pos, len);
        const auto t0 = std::chrono::steady_clock::now();
        proc->processBlock(w, midi);
        if (!timeFile.empty()) times.emplace_back(pos, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
        for (int c = 0; c < ch; ++c) {
            outBuf.copyFrom(c, pos, w, c, 0, len);
            for (int i = 0; i < len; ++i) {
                const float v = w.getSample(c, i);
                if (!std::isfinite(v)) ++nonfinite; else peak = std::max(peak, static_cast<double>(std::abs(v)));
            }
        }
    }
    std::cout << "latency_end\t" << proc->getLatencySamples() << "\n";
    std::cout << "nonfinite\t" << nonfinite << "\npeak\t" << peak << "\n";
    std::cout << "toggle_blocks\t";
    for (size_t i = 0; i < toggleBlocks.size(); ++i) std::cout << (i ? "," : "") << toggleBlocks[i];
    std::cout << "\n";

    if (!timeFile.empty()) { std::ofstream tf(timeFile); for (auto& [p, us] : times) tf << p << ',' << us << '\n'; }
    juce::File f(out);
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, static_cast<unsigned>(ch), 32, {}, 0));
    if (!w) { std::cerr << "cannot write " << out << "\n"; return 2; }
    os.release();
    w->writeFromAudioSampleBuffer(outBuf, 0, total);
    return 0;
}
