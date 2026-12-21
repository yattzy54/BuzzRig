// RadioSatelliteProcessor — Radio / Lo-Fi satellite shell (v3 stage 15).
//
// The DSP is the shared RadioLoFi core (buzzrig/dsp/RadioLoFi.h); this class only maps the card parameters of
// card/modules/RadioDesc.h onto it. Zero latency: the PDC is 0 in every state, bypass included. Preset exchange goes
// through the shared card JSON adapter, state through the APVTS XML. Header-only; link buzzrig_card_params.
#pragma once

#include "buzzrig/dsp/RadioLoFi.h"
#include "card/modules/RadioDesc.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace buzzrig::satellite {

class RadioSatelliteProcessor : public juce::AudioProcessor {
public:
    // What the filters really do at the current settings (for the visible high-cut limit indication).
    struct Band {
        float lowCutHz = 0.0f, requestedHighHz = 0.0f, effectiveHighHz = 0.0f;
        bool limited = false;   // effective high cut raised to 1.1 x low cut
    };

    RadioSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "RADIO_SATELLITE", createLayout()) {
        const auto desc = card::radioModuleDesc();
        for (size_t i = 0; i < kNumParams; ++i)
            raw_[i] = apvts_.getRawParameterValue(desc.params[i].id);
        core_.setParameters(snapshot());
        core_.prepare(48000.0);
        setLatencySamples(core_.latencySamples());
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, card::radioModuleDesc(), card::radioRegisterOptions("", 1), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }

    const juce::String getName() const override { return "Radio Lo-Fi"; }
    void prepareToPlay(double sampleRate, int) override {
        core_.setParameters(snapshot());   // targets first: prepare() snaps the smoothers to them
        core_.prepare(sampleRate);
        setLatencySamples(core_.latencySamples());
    }
    void releaseResources() override {}
    void reset() override {
        core_.setParameters(snapshot());
        core_.reset();
    }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        return in == layouts.getMainOutputChannelSet()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int channels = buffer.getNumChannels();
        if (channels < 1) return;
        core_.setParameters(snapshot());
        core_.process(buffer.getWritePointer(0), channels > 1 ? buffer.getWritePointer(1) : nullptr,
                      buffer.getNumSamples());
    }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override;   // defined in RadioSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Message thread. Runs a private core so that the 1.1 x low-cut rule is not restated here and the audio-thread
    // instance is never read from another thread.
    Band effectiveBand() const {
        const auto p = snapshot();
        RadioLoFi probe;
        probe.prepare(getSampleRate() > 0.0 ? getSampleRate() : 48000.0);
        probe.setParameters(p);
        return {p.lowCutHz, p.highCutHz, probe.effectiveHighCutHz(), probe.highCutLimited()};
    }

    // Preset exchange: {"schemaVersion":1,"module":"radio","params":{...},"assets":[]}. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::radioModuleDesc();
        const auto opt = card::radioRegisterOptions("", 1);
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i],
                                                   raw_[i]->load(std::memory_order_relaxed));
        return card::serializeCard(c, desc);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::radioModuleDesc();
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
    static constexpr size_t kNumParams = 8;

    // Order == radioModuleDesc(). Lock-free, no allocation: used on the audio thread.
    RadioLoFi::Parameters snapshot() const noexcept {
        const auto v = [this](size_t i) { return raw_[i]->load(std::memory_order_relaxed); };
        const auto choice = [&v](size_t i) { return juce::jlimit(0, 2, juce::roundToInt(v(i))); };
        // Float parameters have a host step of 1; the skewed mapping can leave the raw value a few ULP off the
        // integer (420 -> 419.99997), so the DSP gets the snapped card value.
        const auto whole = [&v](size_t i) { return std::round(v(i)); };
        RadioLoFi::Parameters p;
        p.lowCutHz = whole(0);
        p.highCutHz = whole(1);
        p.drivePercent = whole(2);
        p.mode = static_cast<RadioLoFi::Mode>(choice(3));
        p.mono = v(4) >= 0.5f;
        p.noise = static_cast<RadioLoFi::Noise>(choice(5));
        p.mixPercent = whole(6);
        p.bypass = v(7) >= 0.5f;
        return p;
    }

    juce::AudioProcessorValueTreeState apvts_;
    std::array<std::atomic<float>*, kNumParams> raw_{};
    RadioLoFi core_;
};

} // namespace buzzrig::satellite

// Editor definition (provides RadioSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/RadioSatelliteEditor.h"
