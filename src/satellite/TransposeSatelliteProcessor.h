// TransposeSatelliteProcessor — standalone Transpose module shell (v3 stage 09).
//
// DSP: buzzrig/dsp/TransposeModule.h (polypitch_dsp + PitchStage). Parameter IDs are the card IDs without a prefix
// (semitones, cents, mix, mode, bypass, quality). This is a NEW plugin (BzTr) on the shared core: PolyShift and its
// parameter IDs are untouched.
// PDC follows the quality (Live = Splice latency, HQ = PolyPitch Ultra). As in BuzzRig it is published from the
// message thread (prepare, state restore, 20 Hz timer), never from the audio callback. While audio runs it is that of
// the quality heard, so after a switch it moves once the incoming quality is prepared and faded in (09-switch).
// Header-only; the target links polypitch_dsp and buzzrig_card_params.
#pragma once

#include "buzzrig/dsp/TransposeModule.h"
#include "card/modules/TransposeDesc.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace buzzrig::satellite {

class TransposeSatelliteProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    TransposeSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "TRANSPOSE_SATELLITE", createLayout()) {
        // Hosts read the PDC right after construction / state restore, before prepareToPlay.
        module_.prepare(48000.0, 512);
        updateReportedLatency();
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            startTimerHz(20);
    }
    ~TransposeSatelliteProcessor() override { stopTimer(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        const bool ok = card::appendModuleParams(list, card::transposeModuleDesc(),
                                                 card::transposeRegisterOptions("", 1), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }

    const juce::String getName() const override { return "Transpose"; }
    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        std::lock_guard<std::mutex> lock(latencyMutex_);
        module_.prepare(std::max(8000.0, sampleRate), samplesPerBlock);
        updateReportedLatencyLocked();
    }
    void releaseResources() override {
        std::lock_guard<std::mutex> lock(latencyMutex_);
    }
    void reset() override { module_.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto& in = layouts.getMainInputChannelSet();
        const auto& out = layouts.getMainOutputChannelSet();
        const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
        return (in == mono && (out == mono || out == stereo)) || (in == stereo && out == stereo);
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override { run(buffer, false); }
    // Host bypass keeps the declared latency (same path as the bypass parameter).
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override { run(buffer, true); }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }
    // Message thread. Public for tools without a message loop.
    void updateReportedLatency() {
        std::lock_guard<std::mutex> lock(latencyMutex_);
        updateReportedLatencyLocked();
    }
    void updateReportedLatencyLocked() {
        const int heard = module_.heardQuality();
        setLatencySamples(module_.latencySamples(heard >= 0 ? heard != 0 : raw("quality") >= 0.5f));
    }

    TransposeModule::Values values() const noexcept {
        TransposeModule::Values v;
        // The host's float range snapping leaves e.g. -2.0000002 for -2: put values back on the decimal grid, so that
        // whole semitones are exact (BuzzRig parity) and 0 is exactly 0.
        v.semitones = onGrid("semitones", 100.0);
        v.cents = onGrid("cents", 10.0);
        v.mixPct = onGrid("mix", 10.0);
        v.step = raw("mode") >= 0.5f;
        v.bypass = raw("bypass") >= 0.5f;
        v.hq = raw("quality") >= 0.5f;
        return v;
    }
    double getTailLengthSeconds() const override { return 0.1; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override; // defined in TransposeSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Preset exchange: {"schemaVersion":1,"module":"transpose","params":{...},"assets":[]}. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::transposeModuleDesc();
        const auto opt = card::transposeRegisterOptions("", 1);
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], opt.info[i],
                                                   raw(desc.params[i].id.c_str()));
        return card::serializeCard(c, desc);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::transposeModuleDesc();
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
                // setLatencySamples() announces only a change. An unchanged PDC is announced here: AU hosts register
                // their latency listener after construction and kept PDC 0 otherwise (same as ChugSatelliteProcessor).
                const int before = getLatencySamples();
                updateReportedLatency();
                if (getLatencySamples() == before)
                    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withLatencyChanged(true));
            }
    }

private:
    void timerCallback() override { updateReportedLatency(); }
    void run(juce::AudioBuffer<float>& buffer, bool forceBypass) noexcept {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        const int in = std::min(getTotalNumInputChannels(), buffer.getNumChannels());
        const int out = std::min(getTotalNumOutputChannels(), buffer.getNumChannels());
        if (n <= 0 || in <= 0)
            return;
        auto v = values();
        v.bypass = v.bypass || forceBypass;
        float* io[2] = {buffer.getWritePointer(0), buffer.getWritePointer(std::min(1, in - 1))};
        lastBlockMs_.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
        module_.process(io, std::min(in, 2), n, v);
        for (int c = in; c < out; ++c)
            buffer.copyFrom(c, 0, buffer, 0, 0, n);   // mono in -> stereo out
    }
    float raw(const char* id) const noexcept {
        if (auto* v = apvts_.getRawParameterValue(id))
            return v->load(std::memory_order_relaxed);
        return 0.0f;
    }
    float onGrid(const char* id, double perUnit) const noexcept {
        return static_cast<float>(std::round(static_cast<double>(raw(id)) * perUnit) / perUnit);
    }
    juce::AudioProcessorValueTreeState apvts_;
    TransposeModule module_;
    std::mutex latencyMutex_;
    std::atomic<juce::uint32> lastBlockMs_{0};
};

} // namespace buzzrig::satellite

// Editor definition (provides TransposeSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/TransposeSatelliteEditor.h"
