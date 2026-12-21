// SynthSatelliteProcessor - Guitar Synth // Overlord as a standalone module (v3 stage 19, BuzzRigSynth).
//
// Thin shell over buzzrig::GuitarSynth: host parameters, MIDI with sample offsets, transport, state and JSON
// presets ({"schemaVersion":1,"module":"synth","params":{...},"assets":[]}). Parameter IDs carry no prefix,
// versionHint 1. "slope" and "source" extend the module table: 12/24 dB/oct and Audio/MIDI voice source.
// Header-only; link buzzrig_card_params.
#pragma once

#include "buzzrig/dsp/GuitarSynth.h"
#include "card/ModuleParams.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

namespace buzzrig::satellite {

inline card::ModuleDesc synthModuleDesc() {
    using K = card::ParamKind;
    card::ModuleDesc d;
    d.module = "synth";
    d.schemaVersion = 1;
    d.params = {
        {"osc_wave",  K::Enum,  0,   4,     4,    {"Sine", "Tri", "Saw", "Square", "Saw+Sub"}},
        {"cutoff",    K::Float, 80,  12000, 1400, {}},
        {"resonance", K::Float, 0,   100,   45,   {}},
        {"env_mod",   K::Float, 0,   100,   60,   {}},
        {"attack",    K::Float, 1,   500,   5,    {}},
        {"decay",     K::Float, 10,  1000,  120,  {}},
        {"sustain",   K::Float, 0,   100,   70,   {}},
        {"release",   K::Float, 10,  1500,  200,  {}},
        {"mode",      K::Enum,  0,   2,     0,    {"Mono", "Poly", "Arp"}},
        {"mix",       K::Float, 0,   100,   35,   {}},
        {"bypass",    K::Bool,  0,   1,     0,    {}},
        {"slope",     K::Enum,  0,   1,     0,    {"12 dB", "24 dB"}},
        {"source",    K::Enum,  0,   1,     0,    {"Audio", "MIDI"}},
    };
    return d;
}

inline card::RegisterOptions synthRegisterOptions() {
    card::RegisterOptions o;
    o.versionHint = 1;
    o.info = {
        {"Oscillator", "",   0.0, 1.0},
        {"Cutoff",     "Hz", 1.0, 0.35},
        {"Resonance",  "%",  1.0, 1.0},
        {"Env Mod",    "%",  1.0, 1.0},
        {"Attack",     "ms", 1.0, 0.4},
        {"Decay",      "ms", 1.0, 0.5},
        {"Sustain",    "%",  1.0, 1.0},
        {"Release",    "ms", 1.0, 0.5},
        {"Mode",       "",   0.0, 1.0},
        {"Mix",        "%",  1.0, 1.0},
        {"Bypass",     "",   0.0, 1.0},
        {"Slope",      "",   0.0, 1.0},
        {"Source",     "",   0.0, 1.0},
    };
    return o;
}

struct SynthFactoryPreset {
    const char* name;
    const char* json;
};
inline const std::array<SynthFactoryPreset, 4>& synthFactoryPresets() {
    static const std::array<SynthFactoryPreset, 4> presets{{
        {"Analog Sub-Saw Lead", R"({"schemaVersion":1,"module":"synth","params":{},"assets":[]})"},
        {"Square Bass", R"({"schemaVersion":1,"module":"synth","params":{"osc_wave":"Square","cutoff":500,"resonance":30,"env_mod":45,"decay":180,"sustain":40,"release":90,"mix":55,"slope":"24 dB"},"assets":[]})"},
        {"Soft Sine Pad", R"({"schemaVersion":1,"module":"synth","params":{"osc_wave":"Sine","cutoff":6000,"resonance":0,"env_mod":0,"attack":180,"sustain":100,"release":700,"mode":"Poly","mix":45},"assets":[]})"},
        {"Arp Pluck", R"({"schemaVersion":1,"module":"synth","params":{"osc_wave":"Saw","cutoff":900,"resonance":55,"env_mod":70,"attack":2,"decay":140,"sustain":20,"release":120,"mode":"Arp","mix":50,"slope":"24 dB","source":"MIDI"},"assets":[]})"},
    }};
    return presets;
}

class SynthSatelliteProcessor : public juce::AudioProcessor {
public:
    static constexpr int kMaxMidiPerBlock = 1024;

    SynthSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "SYNTH_SATELLITE", createLayout()) {
        const auto desc = synthModuleDesc();
        for (size_t i = 0; i < desc.params.size(); ++i)
            raw_[i] = apvts_.getRawParameterValue(desc.params[i].id);
        synth_.prepare(48000.0);
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, synthModuleDesc(), synthRegisterOptions(), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }
    const GuitarSynth& synth() const noexcept { return synth_; }
    // UI read-out: MIDI numbers of the gated voices (0 = free).
    int shownNote(int i) const noexcept { return shown_[static_cast<size_t>(i)].load(std::memory_order_relaxed); }

    const juce::String getName() const override { return "BuzzRig Synth"; }
    void prepareToPlay(double sampleRate, int) override {
        synth_.setParams(snapshot());
        synth_.prepare(sampleRate);
        setLatencySamples(0);
    }
    void releaseResources() override {}
    void reset() override { synth_.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        const auto& out = layouts.getMainOutputChannelSet();
        const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
        return (out == mono && in == mono) || (out == stereo && (in == mono || in == stereo));
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override { run(buffer, midi, false); }
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override { run(buffer, midi, true); }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }

    double getTailLengthSeconds() const override { return 1.5; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override; // defined in SynthSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = synthModuleDesc();
        const auto opt = synthRegisterOptions();
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i], raw_[i]->load());
        return card::serializeCard(c, desc);
    }
    // The whole card is validated first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = synthModuleDesc();
        const auto r = card::parseCard(json, desc);
        if (! r.ok) { error = r.error; return false; }
        for (size_t i = 0; i < desc.params.size(); ++i) {
            auto* hp = apvts_.getParameter(desc.params[i].id);
            hp->beginChangeGesture();
            hp->setValueNotifyingHost(card::cardValueToNormalised(*hp, r.card.values[i]));
            hp->endChangeGesture();
        }
        error.clear();
        return true;
    }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& dest) override {
        if (auto xml = apvts_.copyState().createXml())
            copyXmlToBinary(*xml, dest);
    }
    void setStateInformation(const void* data, int size) override {
        if (auto xml = getXmlFromBinary(data, size))
            if (xml->hasTagName(apvts_.state.getType()))
                apvts_.replaceState(juce::ValueTree::fromXml(*xml));
    }

private:
    GuitarSynth::Params snapshot() const noexcept {
        auto v = [this](size_t i) { return raw_[i]->load(std::memory_order_relaxed); };
        auto index = [&v](size_t i) { return static_cast<int>(v(i) + 0.5f); };
        GuitarSynth::Params p;
        p.wave = index(0);
        p.cutoffHz = v(1);
        p.resonance = v(2);
        p.envMod = v(3);
        p.attackMs = v(4);
        p.decayMs = v(5);
        p.sustain = v(6);
        p.releaseMs = v(7);
        p.mode = static_cast<GuitarSynth::Mode>(index(8));
        p.mix = v(9);
        p.bypass = v(10) >= 0.5f;
        p.slope24 = index(11) == 1;
        p.source = static_cast<GuitarSynth::Source>(index(12));
        return p;
    }

    void run(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool hostBypass) noexcept {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        const int ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels();
        if (buffer.getNumChannels() == 0 || outs == 0)
            return;
        if (ins == 1 && outs > 1 && buffer.getNumChannels() > 1)
            buffer.copyFrom(1, 0, buffer, 0, 0, n);

        auto params = snapshot();
        params.bypass = params.bypass || hostBypass;
        synth_.setParams(params);

        int count = 0;
        for (const auto meta : midi) {
            const auto* d = meta.data;
            if (meta.numBytes < 2 || d[0] >= 0xf0)
                continue;
            if (count == kMaxMidiPerBlock) { // flood: keep the releases, drop the rest
                const int type = d[0] & 0xf0;
                if (type == 0x90 && meta.numBytes > 2 && d[2] > 0)
                    continue;
                --count;
            }
            events_[static_cast<size_t>(count++)] = {juce::jlimit(0, std::max(0, n - 1), meta.samplePosition), d[0], d[1],
                                                     static_cast<std::uint8_t>(meta.numBytes > 2 ? d[2] : 0)};
        }

        GuitarSynth::Transport t;
        if (auto* head = getPlayHead())
            if (const auto pos = head->getPosition()) {
                if (const auto ppq = pos->getPpqPosition()) {
                    t.available = true;
                    t.playing = pos->getIsPlaying() || pos->getIsRecording();
                    t.ppq = *ppq;
                    t.bpm = pos->getBpm().orFallback(120.0);
                }
            }

        synth_.process(buffer.getWritePointer(0), outs > 1 && buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr,
                       n, events_.data(), count, t);
        for (int i = 0; i < GuitarSynth::kVoices; ++i) {
            const auto v = synth_.voice(i);
            shown_[static_cast<size_t>(i)].store(v.gate ? v.midiNote : 0, std::memory_order_relaxed);
        }
    }

    juce::AudioProcessorValueTreeState apvts_;
    std::array<std::atomic<float>*, 13> raw_{};
    std::array<GuitarSynth::MidiEvent, kMaxMidiPerBlock> events_{};
    std::array<std::atomic<int>, GuitarSynth::kVoices> shown_{};
    GuitarSynth synth_;
};

} // namespace buzzrig::satellite

// Editor definition (provides createEditor); must follow the class above.
#include "satellite/SynthSatelliteEditor.h"
