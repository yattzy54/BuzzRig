// GateSatelliteProcessor — Gate / Key-Input satellite (v3 stage 08-gate-satellite).
//
// Same DSP as BuzzRig's Studio Gate: buzzrig/dsp/KeyGate.h. The Main input is the signal to be gated; the detector
// listens either to Main ("Internal") or to the optional Key bus ("Key-Input (DI)"). Key selected but no Key bus
// routed by the host -> Main drives the detector (the editor says so). A routed, silent Key stays silence.
// The gain is applied to the current sample: no latency, no tail.
#pragma once

#include "buzzrig/KeyStatus.h"
#include "buzzrig/dsp/KeyGate.h"
#include "card/modules/GateDesc.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cmath>
#include <cstdint>

namespace buzzrig::satellite {

class GateSatelliteProcessor : public juce::AudioProcessor {
public:
    GateSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withInput("Key", juce::AudioChannelSet::stereo(), false)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "GATE_SATELLITE", createLayout()) {
        const auto desc = card::gateModuleDesc();
        for (size_t i = 0; i < kParams; ++i)
            raw_[i] = apvts_.getRawParameterValue(desc.params[i].id);
        setLatencySamples(KeyGate::latencySamples());
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, card::gateModuleDesc(), card::gateRegisterOptions("", 1), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }

    const juce::String getName() const override { return "Gate"; }
    void prepareToPlay(double sampleRate, int) override {
        gate_.setParameters(parameters()); // before prepare: it resets, so smoothers start at the current values
        gate_.prepare(sampleRate);
        keyPeak_.store(0.0f);
        gain_.store(1.0f);
        setLatencySamples(KeyGate::latencySamples());
    }
    void releaseResources() override {}
    void reset() override { gate_.reset(); }

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        const auto& out = layouts.getMainOutputChannelSet();
        const auto monoOrStereo = [](const juce::AudioChannelSet& s) {
            return s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo();
        };
        if (!monoOrStereo(in) || !monoOrStereo(out) || in.size() > out.size())
            return false;
        if (layouts.inputBuses.size() > 1) {
            const auto& key = layouts.getChannelSet(true, 1);
            if (!key.isDisabled() && !monoOrStereo(key))
                return false;
        }
        return true;
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        const int mainIn = getMainBusNumInputChannels();
        const int mainOut = getMainBusNumOutputChannels();
        if (n <= 0 || mainIn <= 0 || mainOut <= 0 || buffer.getNumChannels() < juce::jmax(mainIn, mainOut))
            return;

        const auto p = parameters();
        gate_.setParameters(p);

        // Key pointers. They may share buffer channels with Main outputs (mono Main in, stereo out), so every
        // sample is read before it is written.
        const float* keyL = nullptr;
        const float* keyR = nullptr;
        if (auto* bus = getBus(true, 1); bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0) {
            const int first = getChannelIndexInProcessBlockBuffer(true, 1, 0);
            const int count = bus->getNumberOfChannels();
            if (buffer.getNumChannels() >= first + count) {
                keyL = buffer.getReadPointer(first);
                keyR = count > 1 ? buffer.getReadPointer(first + 1) : keyL;
                const float peak = juce::jmax(buffer.getMagnitude(first, 0, n), buffer.getMagnitude(first + count - 1, 0, n));
                if (peak > keyPeak_.load(std::memory_order_relaxed))
                    keyPeak_.store(peak, std::memory_order_relaxed);
            }
        }
        const bool useKey = keyL != nullptr && raw(kDetector) >= 0.5f;

        const float* inL = buffer.getReadPointer(0);
        const float* inR = mainIn > 1 ? buffer.getReadPointer(1) : inL;
        const float* detL = useKey ? keyL : inL;
        const float* detR = useKey ? keyR : inR;
        float* outL = buffer.getWritePointer(0);
        float* outR = mainOut > 1 ? buffer.getWritePointer(1) : nullptr;
        float g = 1.0f;
        for (int i = 0; i < n; ++i) {
            g = gate_.detect(detL[i], detR[i]);
            const float l = inL[i], r = inR[i];
            outL[i] = KeyGate::applyGain(l, g);
            if (outR != nullptr)
                outR[i] = KeyGate::applyGain(r, g);
        }
        gain_.store(g, std::memory_order_relaxed);
        blocks_.fetch_add(1, std::memory_order_relaxed);
    }

    // Host bypass goes through the gate's own 15 ms crossfade to unity.
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }

    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override; // defined in GateSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // ---- Editor telemetry (message thread) ----------------------------------------------------------------------
    bool isKeyBusConnected() const {
        const auto* bus = getBus(true, 1);
        return bus != nullptr && bus->isEnabled();
    }
    float takeKeyPeak() noexcept { return keyPeak_.exchange(0.0f); }
    float lastGain() const noexcept { return gain_.load(); }
    std::uint32_t processedBlocks() const noexcept { return blocks_.load(); }
    KeyStatus keyStatus(float keyPeak) const {
        return classifyKeyStatus(true, raw(kDetector) >= 0.5f, isKeyBusConnected(), keyPeak);
    }

    // Preset exchange: {"schemaVersion":1,"module":"gate","params":{...},"assets":[]}. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::gateModuleDesc();
        const auto opt = card::gateRegisterOptions("", 1);
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i], raw(i));
        return card::serializeCard(c, desc);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::gateModuleDesc();
        const auto r = card::parseCard(json, desc);
        if (!r.ok) { error = r.error; return false; }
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
    // Order of card::gateModuleDesc().params.
    enum Index : size_t { kThreshold, kRelease, kHold, kRange, kHpf, kDetector, kBypass, kMode, kParams };

    float raw(size_t i) const noexcept { return raw_[i]->load(std::memory_order_relaxed); }
    KeyGate::Parameters parameters() const noexcept {
        KeyGate::Parameters p;
        p.thresholdDb = raw(kThreshold);
        p.releaseMs = raw(kRelease);
        p.holdMs = raw(kHold);
        p.rangeDb = raw(kRange);
        p.hpfHz = raw(kHpf);
        p.bypass = raw(kBypass) >= 0.5f;
        p.expander = raw(kMode) >= 0.5f;
        return p;
    }

    juce::AudioProcessorValueTreeState apvts_;
    std::array<std::atomic<float>*, kParams> raw_{};
    KeyGate gate_;
    std::atomic<float> keyPeak_{0.0f}, gain_{1.0f};
    std::atomic<std::uint32_t> blocks_{0};
};

} // namespace buzzrig::satellite

// Editor definition (provides GateSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/GateSatelliteEditor.h"
