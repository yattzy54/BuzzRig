// ShimmerSatelliteProcessor — Shimmer & Freeze as a plugin (v3 stage 14, satellite).
//
// DSP is the shared FdnShimmerReverb in Mode::Shimmer, called with the same argument mapping as BuzzRig's
// shimmerPedal_ (BuzzRigProcessor::processBlock), so both shells give identical samples. Zero latency.
// Mix 100 % carries no direct signal (AUX use). Bypass fades to dry in 10 ms and drops the network, exactly as
// BuzzRig's Shimmer On = off: a frozen texture does not survive Bypass, reset(), prepareToPlay or a state load.
// Header-only; the target that includes it also compiles buzzrig/dsp/ReverbEngine.cpp and links buzzrig_card_params.
#pragma once

#include "buzzrig/dsp/ReverbEngine.h"
#include "card/modules/ShimmerDesc.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <atomic>
#include <limits>

namespace buzzrig::satellite {

class ShimmerSatelliteProcessor : public juce::AudioProcessor {
public:
    ShimmerSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "SHIMMER_SATELLITE", createLayout()) {}

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, card::shimmerModuleDesc(), card::shimmerRegisterOptions("", 1), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }

    const juce::String getName() const override { return "Shimmer & Freeze"; }
    void prepareToPlay(double sampleRate, int blockSize) override {
        engine_.prepare(sampleRate, blockSize);
        setLatencySamples(0);
    }
    void releaseResources() override {}
    void reset() override { engine_.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        return in == layouts.getMainOutputChannelSet()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (pendingReset_.exchange(false, std::memory_order_acquire))
            engine_.reset();
        const auto pitch = static_cast<size_t>(std::clamp(static_cast<int>(raw("pitch")), 0,
                                                          static_cast<int>(card::kShimmerPitchRatios.size()) - 1));
        engine_.process(buffer, raw("bypass") < 0.5f,
                        (raw("decay") - 0.2f) / 14.8f,
                        raw("mix") * 0.01f, 0.0f, false, 40.0f,
                        raw("damping"), FdnShimmerReverb::Mode::Shimmer,
                        raw("duck") * 0.01f,
                        card::kShimmerPitchRatios[pitch],
                        raw("freeze") >= 0.5f);
    }

    // Infinite while frozen. Otherwise measured: the wet level is below -60 dB (re. its loudest 100 ms) well
    // within this time for every interval, Damping and Decay (buzzrig_shimmer_satellite_test, section "tail").
    static double finiteTailSeconds(double decaySeconds) noexcept { return 1.0 + 1.5 * decaySeconds; }
    double getTailLengthSeconds() const override {
        if (raw("bypass") >= 0.5f)
            return 0.01; // the 10 ms fade to dry
        if (raw("freeze") >= 0.5f)
            return std::numeric_limits<double>::infinity();
        return finiteTailSeconds(static_cast<double>(raw("decay")));
    }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override; // defined in ShimmerSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Preset exchange: {"schemaVersion":1,"module":"shimmer","params":{...},"assets":[]}. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::shimmerModuleDesc();
        const auto opt = card::shimmerRegisterOptions("", 1);
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i], raw(desc.params[i].id.c_str()));
        return card::serializeCard(c, desc);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::shimmerModuleDesc();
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
                pendingReset_.store(true, std::memory_order_release); // no old tail under a new state
            }
    }

private:
    float raw(const char* id) const noexcept {
        if (auto* v = apvts_.getRawParameterValue(id))
            return v->load(std::memory_order_relaxed);
        return 0.0f;
    }
    juce::AudioProcessorValueTreeState apvts_;
    FdnShimmerReverb engine_;
    std::atomic<bool> pendingReset_{false};
};

} // namespace buzzrig::satellite

// Editor definition (provides ShimmerSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/ShimmerSatelliteEditor.h"
