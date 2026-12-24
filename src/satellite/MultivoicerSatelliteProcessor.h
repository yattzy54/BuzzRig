// MultivoicerSatelliteProcessor — the Multivoicer module as a plugin (v3 stage 20).
//
// DSP: buzzrig/dsp/Multivoicer.h; the note analysis listens to the plugin input. Parameter IDs are the card
// IDs without a prefix (card/MultivoicerCard.h). `position` (PRE/POST) is stored and shown: the satellite has
// no drive around it, so it selects nothing here; BuzzRig will use Multivoicer::processSlot().
// MIDI input is sample accurate. State: APVTS XML. Preset exchange: card JSON.
// Voice law (20-voice-edit): a new instance has own voices (interval, level, panorama, switch); a state or a preset
// without voiceLaw="own" sounds as before and VOICES counts its voices. editVoices() converts on the user's request.
// Header-only; the target must link polypitch_dsp and buzzrig_card_params.
#pragma once

#include "buzzrig/dsp/MultivoicerStage.h"
#include "card/MultivoicerCard.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace buzzrig::satellite {

class MultivoicerSatelliteProcessor : public juce::AudioProcessor {
public:
    MultivoicerSatelliteProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          apvts_(*this, nullptr, "MULTIVOICER_SATELLITE", createLayout()) {
        const auto desc = card::multivoicerModuleDesc();
        for (size_t i = 0; i < raw_.size(); ++i)
            raw_[i] = apvts_.getRawParameterValue(desc.params[i].id);
        const auto voices = card::multivoicerVoicesDesc();
        for (size_t i = 0; i < voiceRaw_.size(); ++i)
            voiceRaw_[i] = apvts_.getRawParameterValue(voices.params[i].id);
        // Hosts read the PDC right after construction / state restore, before prepareToPlay.
        core_->setParams(readParams(false));
        core_->prepare(48000.0);
        setLatencySamples(core_->getLatencySamples());
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
        card::ParamList list;
        std::string error;
        // Hint 2: after the parameters of the installed versions.
        const bool ok = card::appendModuleParams(list, card::multivoicerModuleDesc(),
                                                 card::multivoicerRegisterOptions("", 1), error)
                        && card::appendModuleParams(list, card::multivoicerVoicesDesc(),
                                                    card::multivoicerVoicesOptions("", 2), error);
        jassert(ok && error.empty());
        juce::ignoreUnused(ok);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (auto& p : list)
            layout.add(std::move(p));
        return layout;
    }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts_; }
    const multivoice::Multivoicer& core() const noexcept { return *core_; }

    multivoice::Params currentParams() const noexcept { return readParams(false); }
    bool hasOwnVoices() const noexcept { return ownVoices_.load(std::memory_order_acquire); }
    // Message thread. An old state gets own voices that sound the same; VOICES no longer acts from here on.
    void editVoices() {
        if (hasOwnVoices())
            return;
        const auto desc = card::multivoicerVoicesDesc();
        const auto voices = multivoice::toOwnVoices(readParams(false));
        for (size_t i = 0; i < desc.params.size(); ++i) {
            const auto field = static_cast<int>(i % card::kVoiceFields);
            writeParameter(desc.params[i].id, MultivoicerStage::rawOf(voices[i / card::kVoiceFields], field));
        }
        ownVoices_.store(true, std::memory_order_release);
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    }

    const juce::String getName() const override { return "Multivoicer"; }
    void prepareToPlay(double sampleRate, int) override {
        core_->setParams(readParams(false));
        core_->prepare(sampleRate);
        setLatencySamples(core_->getLatencySamples());
    }
    void releaseResources() override {}
    void reset() override { core_->reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        const auto in = layouts.getMainInputChannelSet();
        const auto out = layouts.getMainOutputChannelSet();
        const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
        return (out == mono && in == mono) || (out == stereo && (in == mono || in == stereo));
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        run(buffer, midi, false);
    }
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        run(buffer, midi, true); // keeps the reported latency
    }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts_.getParameter("bypass"); }
    double getTailLengthSeconds() const override { return MultivoicerStage::tailSeconds(); }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override; // defined in MultivoicerSatelliteEditor.h
    bool hasEditor() const override { return true; }

    // Preset exchange: {"schemaVersion":1,"module":"multivoicer","params":{...},"assets":[],"voiceLaw":"own"}, without
    // voiceLaw for the old law. Message thread only.
    juce::String exportPresetJson() const {
        const auto desc = card::multivoicerFullDesc();
        auto info = card::multivoicerRegisterOptions("", 1).info;
        for (auto& i : card::multivoicerVoicesOptions("", 2).info) info.push_back(std::move(i));
        card::Card c = card::defaultCard(desc);
        for (size_t i = 0; i < desc.params.size(); ++i)
            c.values[i] = card::hostRawToCardValue(desc.params[i], info[i],
                                                   (i < raw_.size() ? raw_[i] : voiceRaw_[i - raw_.size()])->load());
        const auto json = card::serializeCard(c, desc);
        if (!hasOwnVoices())
            return json;
        const auto root = juce::JSON::parse(json);
        root.getDynamicObject()->setProperty(card::kVoiceLaw, card::kVoiceLawOwn);
        return juce::JSON::toString(root, true);
    }
    // Validates the whole card first; on any error nothing is applied and `error` is filled.
    bool importPresetJson(const juce::String& json, std::string& error) {
        const auto desc = card::multivoicerFullDesc();
        const auto r = card::parseCard(json, desc);
        if (! r.ok) { error = r.error; return false; }
        const auto law = juce::JSON::parse(json).getProperty(card::kVoiceLaw, juce::var());
        if (! law.isVoid() && ! (law.isString() && law.toString() == card::kVoiceLawOwn)) {
            error = "unknown voiceLaw";
            return false;
        }
        for (size_t i = 0; i < desc.params.size(); ++i)
            writeParameter(desc.params[i].id, static_cast<float>(r.card.values[i]));
        ownVoices_.store(! law.isVoid(), std::memory_order_release);
        error.clear();
        return true;
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& dest) override {
        if (auto xml = apvts_.copyState().createXml()) {
            if (hasOwnVoices())
                xml->setAttribute(card::kVoiceLaw, card::kVoiceLawOwn);
            copyXmlToBinary(*xml, dest);
        }
    }
    void setStateInformation(const void* data, int size) override {
        if (auto xml = getXmlFromBinary(data, size))
            if (xml->hasTagName(apvts_.state.getType())) {
                const bool own = xml->getStringAttribute(card::kVoiceLaw) == card::kVoiceLawOwn;
                xml->removeAttribute(card::kVoiceLaw);
                auto tree = juce::ValueTree::fromXml(*xml);
                // APVTS may retain a live value when an older XML has no node for it.
                for (const auto& field : card::multivoicerVoicesDesc().params)
                    if ((field.id.ends_with("_detune") || field.id.ends_with("_delay"))
                        && !tree.getChildWithProperty("id", juce::String(field.id)).isValid())
                        tree.appendChild(juce::ValueTree("PARAM", {{"id", juce::String(field.id)}, {"value", 0.0f}}), nullptr);
                apvts_.replaceState(tree);
                ownVoices_.store(own, std::memory_order_release);
                loaded_.store(true, std::memory_order_release);
                // setLatencySamples() announces only a change. The PDC does not depend on the state, so an unchanged
                // value is announced here: AU hosts register their latency listener after construction (as Chug).
                const int before = getLatencySamples();
                setLatencySamples(core_->getLatencySamples());
                if (getLatencySamples() == before)
                    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withLatencyChanged(true));
            }
    }

private:
    void writeParameter(const std::string& id, float value) {
        auto* p = apvts_.getParameter(id);
        p->beginChangeGesture();
        p->setValueNotifyingHost(card::cardValueToNormalised(*p, value));
        p->endChangeGesture();
    }

    multivoice::Params readParams(bool hostBypass) const noexcept {
        auto v = [this](size_t i) { return raw_[i]->load(std::memory_order_relaxed); };
        auto n = [&v](size_t i) { return juce::roundToInt(v(i)); };
        multivoice::Params p; // order of card::multivoicerModuleDesc()
        p.key = n(0);
        p.scale = static_cast<multivoice::Scale>(n(1));
        p.voices = n(2);
        p.detuneCents = v(3);
        p.mixPct = v(4);
        p.mode = static_cast<multivoice::Mode>(n(5));
        p.humanize = static_cast<multivoice::Humanize>(n(6));
        p.bypass = hostBypass || v(7) >= 0.5f;
        p.position = static_cast<multivoice::Position>(n(8));
        p.ownVoices = ownVoices_.load(std::memory_order_acquire);
        for (size_t k = 0; k < p.voice.size(); ++k) {
            auto f = [this, k](size_t field) { return voiceRaw_[k * card::kVoiceFields + field]->load(std::memory_order_relaxed); };
            p.voice[k] = MultivoicerStage::voiceFromRaw(f(0), f(1), f(2), f(3), f(4), f(5), f(6));
        }
        return p;
    }

    void run(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool hostBypass) noexcept {
        juce::ScopedNoDenormals noDenormals;
        const int total = buffer.getNumSamples();
        const int numOut = juce::jmin(2, getMainBusNumOutputChannels(), buffer.getNumChannels());
        if (total <= 0 || numOut <= 0)
            return;
        if (getMainBusNumInputChannels() == 1 && numOut == 2)
            buffer.copyFrom(1, 0, buffer, 0, 0, total);

        if (loaded_.exchange(false, std::memory_order_acq_rel))
            core_->discardVoiceDelays();
        core_->setParams(readParams(hostBypass));
        if (auto* head = getPlayHead())
            if (const auto position = head->getPosition())
                core_->setTransportPlaying(position->getIsPlaying());

        int done = 0;
        auto renderTo = [&](int end) {
            if (end <= done)
                return;
            float* io[2] = {buffer.getWritePointer(0) + done,
                            buffer.getWritePointer(numOut > 1 ? 1 : 0) + done};
            core_->process(io, numOut, end - done);
            done = end;
        };
        for (const auto metadata : midi) {
            renderTo(juce::jlimit(0, total, metadata.samplePosition));
            if (metadata.numBytes >= 2 && metadata.numBytes <= 3)
                core_->handleMidi(metadata.data[0], metadata.data[1], metadata.numBytes > 2 ? metadata.data[2] : 0);
        }
        renderTo(total);
    }

    juce::AudioProcessorValueTreeState apvts_;
    std::array<std::atomic<float>*, 9> raw_{};
    std::array<std::atomic<float>*, card::kVoiceCount * card::kVoiceFields> voiceRaw_{};
    std::atomic<bool> loaded_{false};
    std::atomic<bool> ownVoices_{true};
    std::unique_ptr<multivoice::Multivoicer> core_ = std::make_unique<multivoice::Multivoicer>();
};

} // namespace buzzrig::satellite

// Editor definition (provides MultivoicerSatelliteProcessor::createEditor); must follow the class above.
#include "satellite/MultivoicerSatelliteEditor.h"
