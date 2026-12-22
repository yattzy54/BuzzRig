// 24-presets probe: factory programs switched inside ONE BuzzRigProcessor instance. buzzrig_render applies a single
// --program to a new instance, so it cannot show what the previous program leaves behind. Measurement tool only.
//
// Build without touching CMakeLists.txt: 24-presets-probe-cmake.txt (see its header).
//
// Usage: buzzrig_presets_probe [--in in.wav --out out.wav] --seq Q,P [options]
//   --seq LIST       programs applied one after another, e.g. "3,0"; "-" = none (constructor state)
//   --hot            the programs before the last one each play the whole input, the last one is applied between two
//                    blocks without any reset, then the input (or --silence) is rendered.
//                    Default (settled): all programs applied at rest, 1 s silent warm-up, reset, render.
//   --silence        after a --hot switch feed silence instead of the input (length of the input)
//   --cold           no warm-up and no reset before the render
//   --late           apply the programs after prepareToPlay instead of before it (settled mode)
//   --dirty          before the programs move every parameter away from its default (0.9 or 0.1 normalised)
//   --nam CH=FILE    load a NAM file into an amp slot before the programs (as a user would)
//   --ir A|B=FILE    load an IR file into a cab slot before the programs
//   --set id=value   plain units, applied after the programs
//   --tail-sec S     silence appended to the input
//   --state FILE     write "id<TAB>plain value" of every parameter plus the amp / cab slots after the programs
//   --block N        default 512
//   --gr             print the largest getLimiterReductionDb() of the render (performHousekeeping() after every block)
#include "buzzrig/BuzzRigProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using buzzrig::BuzzRigProcessor;

namespace {
template <typename Pred> bool waitFor(Pred pred) {
    for (int i = 0; i < 6000; ++i) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

void writeState(BuzzRigProcessor& p, const std::string& file) {
    std::ofstream f(file);
    f << std::setprecision(9);
    for (auto* base : p.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(base))
            f << r->getParameterID() << '\t' << r->convertFrom0to1(r->getValue()) << '\n';
    for (int c = 0; c < 4; ++c) {
        const auto i = p.getNamSlotInfo(c);
        f << "slot:nam" << c << '\t' << (i.hasModel ? i.filePath : juce::String("none")) << '\n';
    }
    for (int c = 0; c < 2; ++c) {
        const auto i = p.getCabSlotInfo(c);
        f << "slot:cab" << (c ? 'B' : 'A') << '\t'
          << (i.isCustomIr ? i.filePath : "builtin " + juce::String(i.builtinPreset)) << '\n';
    }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::String in, out, seqText = "-";
    std::string stateFile;
    bool hot = false, silence = false, cold = false, late = false, dirty = false, gr = false;
    double tailSec = 0.0;
    int block = 512;
    std::vector<std::pair<juce::String, juce::String>> sets, nams, irs;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&] { if (i + 1 >= argc) { std::cerr << "missing value: " << a << "\n"; std::exit(2); } return juce::String(juce::CharPointer_UTF8(argv[++i])); };
        auto kv = [&] { const auto s = next(); return std::pair{s.upToFirstOccurrenceOf("=", false, false), s.fromFirstOccurrenceOf("=", false, false)}; };
        if (a == "--in") in = next();
        else if (a == "--out") out = next();
        else if (a == "--seq") seqText = next();
        else if (a == "--state") stateFile = next().toStdString();
        else if (a == "--hot") hot = true;
        else if (a == "--silence") silence = true;
        else if (a == "--cold") cold = true;
        else if (a == "--late") late = true;
        else if (a == "--dirty") dirty = true;
        else if (a == "--gr") gr = true;
        else if (a == "--tail-sec") tailSec = next().getDoubleValue();
        else if (a == "--block") block = next().getIntValue();
        else if (a == "--set") sets.push_back(kv());
        else if (a == "--nam") nams.push_back(kv());
        else if (a == "--ir") irs.push_back(kv());
        else { std::cerr << "unknown option " << a << "\n"; return 2; }
    }
    std::vector<int> seq;
    if (seqText != "-")
        for (const auto& t : juce::StringArray::fromTokens(seqText, ",", "")) seq.push_back(t.getIntValue());

    BuzzRigProcessor proc;
    auto& apvts = proc.getAPVTS();
    for (int s : seq)
        if (s < 0 || s >= proc.getNumPrograms()) { std::cerr << "program out of range\n"; return 2; }

    double sr = 48000.0;
    juce::AudioBuffer<float> input(2, 0);
    if (in.isNotEmpty()) {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(juce::File(in)));
        if (!r) { std::cerr << "cannot read " << in << "\n"; return 2; }
        sr = r->sampleRate;
        const int n = static_cast<int>(r->lengthInSamples);
        input.setSize(2, n + static_cast<int>(std::lround(tailSec * sr)));
        input.clear();
        r->read(&input, 0, n, 0, true, true); // mono files fill both channels
        if (r->numChannels == 1) input.copyFrom(1, 0, input, 0, 0, n);
    }
    const int total = input.getNumSamples();

    if (dirty)
        for (auto* p : proc.getParameters()) p->setValueNotifyingHost(p->getDefaultValue() < 0.5f ? 0.9f : 0.1f);

    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.setNonRealtime(true);
    auto apply = [&](int program) { proc.setCurrentProgram(program); proc.performHousekeeping(); };

    const bool slotsNeedPrepare = !nams.empty() || !irs.empty();
    if (hot || late || slotsNeedPrepare) proc.prepareToPlay(sr, block);
    for (const auto& [ch, path] : nams) {
        const int c = ch.getIntValue();
        proc.loadNamFileAsync(c, juce::File(path), {}, 0, 0, "amp");
        if (!waitFor([&] { return proc.getNamSlotInfo(c).hasModel && !proc.isNamLoadPending(c); })) { std::cerr << "NAM load failed\n"; return 1; }
    }
    for (const auto& [slot, path] : irs) {
        const int c = slot == "B" ? 1 : 0;
        proc.loadCabIrFileAsync(c, juce::File(path));
        if (!waitFor([&] { return proc.getCabSlotInfo(c).isCustomIr && !proc.isCabIrLoadPending(c); })) { std::cerr << "IR load failed\n"; return 1; }
    }
    if (slotsNeedPrepare) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        proc.performHousekeeping(); // loader side effects first, then the programs
    }

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> outBuf(2, total);
    float maxGr = 0.0f;
    auto run = [&](bool feedInput) {
        juce::AudioBuffer<float> w(2, block);
        for (int pos = 0; pos < total; pos += block) {
            const int n = std::min(block, total - pos);
            juce::AudioBuffer<float> v(w.getArrayOfWritePointers(), 2, n);
            v.clear();
            if (feedInput) for (int c = 0; c < 2; ++c) v.copyFrom(c, 0, input, c, pos, n);
            proc.processBlock(v, midi);
            midi.clear();
            for (int c = 0; c < 2; ++c) outBuf.copyFrom(c, pos, v, c, 0, n);
            if (gr) { proc.performHousekeeping(); maxGr = std::max(maxGr, proc.getLimiterReductionDb()); }
        }
    };
    auto warm = [&] {
        juce::AudioBuffer<float> w(2, block);
        for (int b = 0; b < static_cast<int>(std::ceil(sr / block)); ++b) {
            w.clear();
            proc.processBlock(w, midi);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        proc.releaseResources();
    };
    auto applySets = [&] {
        for (const auto& [id, v] : sets) {
            auto* p = apvts.getParameter(id);
            if (p == nullptr) { std::cerr << "unknown parameter " << id << "\n"; std::exit(2); }
            p->setValueNotifyingHost(p->convertTo0to1(v.getFloatValue()));
        }
    };

    if (hot) {
        for (size_t i = 0; i + 1 < seq.size(); ++i) {
            apply(seq[i]);
            if (i == 0) warm();
            run(true);
        }
        if (!seq.empty()) apply(seq.back());
        applySets();
        if (seq.size() < 2) warm();
    } else {
        for (int s : seq) apply(s);
        applySets();
        if (!late && !slotsNeedPrepare) proc.prepareToPlay(sr, block);
        if (!cold && total > 0) warm();
    }
    if (!stateFile.empty()) writeState(proc, stateFile);
    if (total == 0) return 0;
    maxGr = 0.0f;
    run(!silence);
    if (gr) std::cout << "limiter_gr_db\t" << maxGr << "\n";
    proc.releaseResources();

    juce::File f(out);
    f.deleteFile();
    juce::WavAudioFormat wav;
    auto os = f.createOutputStream();
    if (!os) { std::cerr << "cannot write " << out << "\n"; return 1; }
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, 2, 32, {}, 0));
    if (!w) return 1;
    os.release();
    return w->writeFromAudioSampleBuffer(outBuf, 0, total) ? 0 : 1;
}
