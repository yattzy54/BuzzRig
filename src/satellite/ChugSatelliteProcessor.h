// ChugSatelliteProcessor — standalone Chug module shell (v3 stage 04-sub-c).
//
// Same DSP entry point as BuzzRig's Advanced engine: ChugShaper::processModule() with the card values of
// chugModuleDesc(). Parameter IDs are the card IDs without a prefix (chug, low_cut, focus_freq, out_trim, mode,
// bypass, sub_mix). New instances use the Advanced topology with Chug 50 %, Sub Mix 0 %.
// Packaged as the BuzzRigChug plugin (CMakeLists.txt, src/satellite/ChugSatellitePlugin.cpp) with the compact editor
// from ChugSatelliteEditor.h. Preset exchange goes through the shared card JSON adapter (exportPresetJson /
// importPresetJson), state through the APVTS XML.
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
    juce::AudioProcessorEditor* createEditor() override; // defined in ChugSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Preset exchange: {"schemaVersion":1,"module":"chug","params":{...},"assets":[]}. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::chugModuleDesc();
        const auto opt = card::chugRegisterOptions("", 1);
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i],
                                                   raw(desc.params[i].id.c_str()));
        return card::serializeCard(c, desc);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::chugModuleDesc();
        const auto r = card::parseCard(json, desc);
        if (! r.ok) { error = r.error; return false; }
        std::vector<juce::RangedAudioParameter*> hosts;
        for (const auto& pd : desc.params) {
            auto* hp = apvts_.getParameter(pd.id);
            if (hp == nullptr) { error = "missing host parameter '" + pd.id + "'"; return false; }
            hosts.push_back(hp);
        }
        for (size_t i = 0; i < hosts.size(); ++i) {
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
            if (xml->hasTagName(apvts_.state.getType())) {
                apvts_.replaceState(juce::ValueTree::fromXml(*xml));
                // The latency never changes with the state, so setLatencySamples() stays silent. AU hosts register
                // their latency listener after construction and kept showing PDC 0 after reopening a project
                // (same fix as BuzzRig, 01-host).
                updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withLatencyChanged(true));
            }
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

// Editor definition (provides ChugSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/ChugSatelliteEditor.h"
