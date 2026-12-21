// GlitchSatelliteProcessor — standalone Glitch / Stutter / Laser module (v3 stage 17).
// DSP: buzzrig/dsp/GlitchCore.h; parameters: card/GlitchCard.h (IDs without prefix). Preset exchange is the shared
// card JSON, state is the APVTS XML. Header-only; link buzzrig_card_params.
#pragma once

#include "buzzrig/dsp/GlitchCore.h"
#include "card/GlitchCard.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

namespace buzzrig::satellite {

class GlitchSatelliteProcessor : public juce::AudioProcessor {
public:
    GlitchSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "GLITCH_SATELLITE", createLayout()) {
        const auto desc = card::glitchModuleDesc();
        for (size_t i = 0; i < kNumParams; ++i) {
            raw_[i] = apvts_.getRawParameterValue(desc.params[i].id);
            jassert(raw_[i] != nullptr);
        }
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, card::glitchModuleDesc(), card::glitchRegisterOptions("", 1), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }
    const GlitchCore& core() const noexcept { return core_; }

    GlitchCore::Params currentParams() const noexcept {
        const auto v = [this](size_t i) { return raw_[i]->load(std::memory_order_relaxed); };
        GlitchCore::Params p; // order == glitchModuleDesc()
        p.mode = juce::roundToInt(v(0));
        p.rate = juce::roundToInt(v(1));
        p.grainMs = v(2);
        p.pitchDrop = v(3);
        p.chaos = v(4);
        p.filter = v(5);
        p.mix = v(6);
        p.syncDaw = v(7) >= 0.5f;
        p.bypass = v(8) >= 0.5f;
        p.freeBpm = v(9);
        p.smoothMs = v(10);
        p.seed = static_cast<uint32_t>(juce::roundToInt(v(11)));
        return p;
    }

    const juce::String getName() const override { return "Glitch"; }
    void prepareToPlay(double sampleRate, int) override { core_.prepare(sampleRate); }
    void releaseResources() override {}
    void reset() override { core_.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        return in == layouts.getMainOutputChannelSet()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (buffer.getNumChannels() < 1) return;
        GlitchCore::Transport t;
        if (auto* head = getPlayHead()) {
            if (const auto pos = head->getPosition()) {
                t.playing = pos->getIsPlaying() || pos->getIsRecording();
                if (const auto ppq = pos->getPpqPosition()) { t.hasPpq = true; t.ppq = *ppq; }
                if (const auto bpm = pos->getBpm()) { t.hasBpm = true; t.bpm = *bpm; }
                if (const auto loop = pos->getLoopPoints()) {
                    // An offline render with Repeat on reports the loop but plays straight through it.
                    t.looping = pos->getIsLooping() && ! isNonRealtime();
                    t.loopStart = loop->ppqStart;
                    t.loopEnd = loop->ppqEnd;
                }
            }
        }
        core_.process(buffer.getWritePointer(0),
                      buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr,
                      buffer.getNumSamples(), currentParams(), t);
    }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }
    double getTailLengthSeconds() const override { return core_.tailSeconds(); }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override; // defined in GlitchSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Preset exchange: {"schemaVersion":1,"module":"glitch","params":{...},"assets":[]}. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::glitchModuleDesc();
        const auto opt = card::glitchRegisterOptions("", 1);
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < kNumParams; ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i], raw_[i]->load());
        return card::serializeCard(c, desc);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::glitchModuleDesc();
        const auto r = card::parseCard(json, desc);
        if (! r.ok) { error = r.error; return false; }
        std::array<juce::RangedAudioParameter*, kNumParams> hosts{};
        for (size_t i = 0; i < kNumParams; ++i) {
            hosts[i] = apvts_.getParameter(desc.params[i].id);
            if (hosts[i] == nullptr) { error = "missing host parameter '" + desc.params[i].id + "'"; return false; }
        }
        for (size_t i = 0; i < kNumParams; ++i) {
            hosts[i]->beginChangeGesture();
            hosts[i]->setValueNotifyingHost(card::cardValueToNormalised(*hosts[i], r.card.values[i]));
            hosts[i]->endChangeGesture();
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
    static constexpr size_t kNumParams = 12;
    juce::AudioProcessorValueTreeState apvts_;
    std::array<std::atomic<float>*, kNumParams> raw_{};
    GlitchCore core_;
};

} // namespace buzzrig::satellite

// Editor definition (provides GlitchSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/GlitchSatelliteEditor.h"
