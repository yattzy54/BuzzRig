// ChugSatelliteProcessor — standalone Chug module shell (v3 stage 04-sub-c).
//
// Same DSP entry point as BuzzRig's Advanced engine: ChugShaper::processModule() with the card values of
// chugModuleDesc(). Parameter IDs are the card IDs without a prefix (chug, low_cut, focus_freq, out_trim, mode,
// bypass, sub_mix). New instances use the Advanced topology with Chug 50 %, Sub Mix 0 %. No editor beyond the
// generic host one: product packaging (plugin codes, formats, UI) belongs to the satellite delivery stage.
// Header-only; the target that includes it must also compile buzzrig/dsp/ChugShaper.cpp and link buzzrig_card_params.
#pragma once

#include "buzzrig/dsp/ChugShaper.h"
#include "card/ModuleParams.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace buzzrig::satellite {

class ChugSatelliteProcessor : public juce::AudioProcessor {
public:
    ChugSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "CHUG_SATELLITE", createLayout()) {
        // Hosts read the PDC right after construction / state restore, before prepareToPlay.
        shaper_.prepare(48000.0, ChugShaper::Topology::Advanced);
        setLatencySamples(shaper_.latencySamples());
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, card::chugModuleDesc(), card::chugRegisterOptions("", 1), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }

    const juce::String getName() const override { return "Chug"; }
    void prepareToPlay(double sampleRate, int) override {
        shaper_.prepare(std::max(8000.0, sampleRate), ChugShaper::Topology::Advanced);
        setLatencySamples(shaper_.latencySamples());
    }
    void releaseResources() override {}
    void reset() override { shaper_.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        return in == layouts.getMainOutputChannelSet()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        ChugShaper::ModuleValues v;
        v.chugPct = raw("chug");
        v.lowCutHz = raw("low_cut");
        v.focusHz = raw("focus_freq");
        v.trimDb = raw("out_trim");
        v.mode = raw("mode") >= 0.5f ? 1 : 0;
        v.bypass = raw("bypass") >= 0.5f;
        v.subMixPct = raw("sub_mix");
        shaper_.processModule(buffer, v, true);
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    bool hasEditor() const override { return true; }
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
    float raw(const char* id) const noexcept {
        if (auto* v = apvts_.getRawParameterValue(id))
            return v->load(std::memory_order_relaxed);
        return 0.0f;
    }
    juce::AudioProcessorValueTreeState apvts_;
    ChugShaper shaper_;
};

} // namespace buzzrig::satellite
