// GrindSatelliteProcessor — standalone BOOST // GRIND module shell (v3 stage 07).
//
// Same DSP class as BuzzRig's Grind pedal (buzzrig/dsp/GrindPedal.h). Parameter IDs are the card IDs of
// grindModuleDesc(). Reported latency is 0, as in BuzzRig (the 4x oversampler of the Clip path has a few samples of
// group delay that neither shell reports). Bypass is the host bypass parameter: exact input after a 15 ms fade.
// Header-only; the including target links buzzrig_card_params and juce_audio_utils.
#pragma once

#include "buzzrig/dsp/GrindPedal.h"
#include "card/modules/GrindDesc.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace buzzrig::satellite {

class GrindSatelliteProcessor : public juce::AudioProcessor {
public:
    GrindSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "GRIND_SATELLITE", createLayout()) {
        pedal_.prepare(48000.0);
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, card::grindModuleDesc(), card::grindRegisterOptions("", 1), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }

    // Card mode index (Grind, Tight Mid, Pre-EQ) -> DSP mode.
    static int dspMode(int cardMode) noexcept {
        return cardMode == 1 ? GrindPedal::TightMid : cardMode == 2 ? GrindPedal::PreEq : GrindPedal::Grind;
    }

    const juce::String getName() const override { return "Grind"; }
    void prepareToPlay(double sampleRate, int) override { pedal_.prepare(sampleRate); }
    void releaseResources() override {}
    void reset() override { pedal_.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        return in == layouts.getMainOutputChannelSet()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        GrindPedal::Parameters p;
        p.on = raw("bypass") < 0.5f;
        p.mode = dspMode(juce::roundToInt(raw("mode")));
        p.boostPct = raw("grind");
        p.saturation = raw("clip") >= 0.5f;
        p.trimDb = raw("out_trim");
        p.lowCutHz = raw("low_cut");
        p.midBoostDb = std::round(raw("mid_boost") * 10.0f) / 10.0f;   // 0.1 dB grid: the raw value of 6 dB is 6.000001
        pedal_.process(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples(), p);
    }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override; // defined in GrindSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Preset exchange: {"schemaVersion":1,"module":"grind","params":{...},"assets":[]}. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::grindModuleDesc();
        const auto opt = card::grindRegisterOptions("", 1);
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i],
                                                   raw(desc.params[i].id.c_str()));
        return card::serializeCard(c, desc);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::grindModuleDesc();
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
    GrindPedal pedal_;
};

} // namespace buzzrig::satellite

// Editor definition (provides GrindSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/GrindSatelliteEditor.h"
