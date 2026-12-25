#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

const std::array<PolyShiftAudioProcessor::FactoryPreset, 11>& PolyShiftAudioProcessor::getFactoryPresets() noexcept {
    static const std::array<FactoryPreset, 11> kPresets{{
        {"Init (0 st - Transparent)",     0.0f,   0.0f, 100.0f, 65.0f, 85.0f, 1, true,  false},
        {"Drop -1 st (Eb Standard)",     -1.0f,   0.0f, 100.0f, 65.0f, 88.0f, 1, true,  false},
        {"Drop -2 st (D Standard)",      -2.0f,   0.0f, 100.0f, 68.0f, 88.0f, 1, true,  false},
        {"Drop -4 st (C Standard)",      -4.0f,   0.0f, 100.0f, 70.0f, 90.0f, 1, true,  true},
        {"Drop -5 st (B Baritone)",      -5.0f,   0.0f, 100.0f, 72.0f, 90.0f, 1, true,  true},
        {"Drop -7 st (A 7-String)",      -7.0f,   0.0f, 100.0f, 75.0f, 90.0f, 2, true,  true},
        {"Sub Octave (-12 st Bass)",    -12.0f,   0.0f, 100.0f, 70.0f, 85.0f, 2, true,  false},
        {"Octave Blend (-12)",      -12.0f,   0.0f,  45.0f, 55.0f, 80.0f, 1, true,  false},
        {"12-String Shimmer (+12)",      12.0f,   4.0f,  35.0f, 60.0f, 80.0f, 1, true,  false},
        {"Fifth Harmonizer (+7)",         7.0f,   0.0f,  45.0f, 65.0f, 85.0f, 1, true,  false},
        {"432 Hz Concert (-32c)",         0.0f, -32.0f, 100.0f, 50.0f, 85.0f, 1, true,  false}
    }};
    return kPresets;
}

juce::AudioProcessorValueTreeState::ParameterLayout PolyShiftAudioProcessor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{kParamTranspose, 1}, "Transpose",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.01f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("st")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{kParamFine, 1}, "Fine",
        juce::NormalisableRange<float>(-100.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("cents")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{kParamMix, 1}, "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{kParamFormant, 1}, "Formant",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 65.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{kParamAttack, 1}, "Attack",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 85.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{kParamMode, 1}, "Tracking Mode",
        juce::StringArray{"Tight (10.6 ms)", "Balanced (16.0 ms)", "Ultra (21.3 ms)"}, 1));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{kParamSnap, 1}, "Snap Semitones", true));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{kParamStereoLnk, 1}, "Stereo Link", true));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{kParamChug, 1}, "Chug", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{kParamInGain, 1}, "Input Gain",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{kParamOutGain, 1}, "Output Gain",
        juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    return {params.begin(), params.end()};
}

PolyShiftAudioProcessor::PolyShiftAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    pTranspose_ = apvts_.getRawParameterValue(kParamTranspose);
    pFine_      = apvts_.getRawParameterValue(kParamFine);
    pMix_       = apvts_.getRawParameterValue(kParamMix);
    pFormant_   = apvts_.getRawParameterValue(kParamFormant);
    pAttack_    = apvts_.getRawParameterValue(kParamAttack);
    pMode_      = apvts_.getRawParameterValue(kParamMode);
    pSnap_      = apvts_.getRawParameterValue(kParamSnap);
    pStereoLnk_ = apvts_.getRawParameterValue(kParamStereoLnk);
    pChug_      = apvts_.getRawParameterValue(kParamChug);
    pInGain_    = apvts_.getRawParameterValue(kParamInGain);
    pOutGain_   = apvts_.getRawParameterValue(kParamOutGain);

    for (auto& s : uiSpectrum_)
        s.store(0.0f, std::memory_order_relaxed);

    committedMode_.store(requestedModeIndex(), std::memory_order_relaxed);
    startTimerHz(30);
}

int PolyShiftAudioProcessor::requestedModeIndex() const noexcept {
    return std::clamp(static_cast<int>(std::lround(pMode_->load(std::memory_order_relaxed))), 0, 2);
}

void PolyShiftAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    std::lock_guard<std::mutex> lock(latencyMutex_);
    const int modeIdx = requestedModeIndex();
    const auto mode = static_cast<polypitch::QualityMode>(modeIdx);
    const int numCh = std::max(1, std::min(2, getTotalNumInputChannels()));

    preparedSampleRate_.store(sampleRate, std::memory_order_release);
    engine_.prepare(sampleRate, numCh, mode);
    syncParamsToEngine(mode);
    engine_.reset(); // start on the restored values: no ramp from the previous ones in the first block

    publishLatencyLocked(sampleRate, modeIdx);
}

void PolyShiftAudioProcessor::releaseResources() {
    std::lock_guard<std::mutex> lock(latencyMutex_);
    preparedSampleRate_.store(0.0, std::memory_order_release);
    engine_.reset();
}

bool PolyShiftAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& outSet = layouts.getMainOutputChannelSet();
    const auto& inSet = layouts.getMainInputChannelSet();

    if (outSet != juce::AudioChannelSet::mono() && outSet != juce::AudioChannelSet::stereo())
        return false;
    if (inSet != juce::AudioChannelSet::mono() && inSet != juce::AudioChannelSet::stereo())
        return false;
    // Allow Mono->Mono, Stereo->Stereo, and Mono->Stereo (common for guitar tracks in DAWs)
    if (inSet == juce::AudioChannelSet::stereo() && outSet == juce::AudioChannelSet::mono())
        return false;

    return true;
}

void PolyShiftAudioProcessor::syncParamsToEngine(polypitch::QualityMode mode) {
    polypitch::EngineParams p;
    const float rawTrans = pTranspose_->load(std::memory_order_relaxed);
    const bool snap = pSnap_->load(std::memory_order_relaxed) >= 0.5f;
    p.semitones = snap ? std::round(rawTrans) : rawTrans;
    p.fineCents = pFine_->load(std::memory_order_relaxed);
    p.mix = pMix_->load(std::memory_order_relaxed) * 0.01f;
    p.formantPreserve = pFormant_->load(std::memory_order_relaxed) * 0.01f;
    p.transientPreserve = pAttack_->load(std::memory_order_relaxed) * 0.01f;
    p.inputGainDb = pInGain_->load(std::memory_order_relaxed);
    p.outputGainDb = pOutGain_->load(std::memory_order_relaxed);
    p.stereoLink = pStereoLnk_->load(std::memory_order_relaxed) >= 0.5f;
    p.chugMode = pChug_->load(std::memory_order_relaxed) >= 0.5f;
    p.mode = mode;

    engine_.setParams(p);
}

void PolyShiftAudioProcessor::publishLatencyLocked(double sampleRate, int modeIdx) {
    const int latency = polypitch::PolyPitchEngine::latencySamplesFor(
        sampleRate, static_cast<polypitch::QualityMode>(modeIdx));
    setLatencySamples(latency); // no notification while the value is unchanged
    committedMode_.store(modeIdx, std::memory_order_release);
    uiLatencyMs_.store(1000.0 * latency / sampleRate, std::memory_order_relaxed);
}

void PolyShiftAudioProcessor::publishLatency() {
    std::lock_guard<std::mutex> lock(latencyMutex_);
    const double sampleRate = preparedSampleRate_.load(std::memory_order_acquire);
    if (sampleRate <= 0.0)
        return; // prepareToPlay() publishes

    publishLatencyLocked(sampleRate, requestedModeIndex());
}

void PolyShiftAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& /*midiMessages*/) {
    juce::ScopedNoDenormals noDenormals;

    const int totalIn = getTotalNumInputChannels();
    const int totalOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int ch = totalIn; ch < totalOut; ++ch)
        buffer.clear(ch, 0, numSamples);

    if (numSamples <= 0 || totalIn <= 0)
        return;

    const auto activeMode = static_cast<polypitch::QualityMode>(committedMode_.load(std::memory_order_acquire));
    syncParamsToEngine(activeMode);

    const int procChannels = std::min(totalIn, 2);
    const float* inPtrs[2] = {nullptr, nullptr};
    float* outPtrs[2] = {nullptr, nullptr};
    for (int ch = 0; ch < procChannels; ++ch) {
        inPtrs[ch] = buffer.getReadPointer(ch);
        outPtrs[ch] = buffer.getWritePointer(ch);
    }

    engine_.process(inPtrs, outPtrs, procChannels, numSamples);

    // Mono-in -> Stereo-out bus: mirror processed channel 0 to channel 1
    if (totalIn == 1 && totalOut >= 2) {
        buffer.copyFrom(1, 0, buffer, 0, 0, numSamples);
    }

    // Publish lock-free UI telemetry
    uiInputDb_.store(engine_.getLastInputLevelDb(), std::memory_order_relaxed);
    uiOutputDb_.store(engine_.getLastOutputLevelDb(), std::memory_order_relaxed);
    uiTransient_.store(engine_.getLastTransientActivity(), std::memory_order_relaxed);
    uiChugActivity_.store(engine_.getLastChugActivity(), std::memory_order_relaxed);

    float specTmp[kSpecPoints];
    engine_.copyDisplaySpectrum(specTmp, kSpecPoints);
    for (int i = 0; i < kSpecPoints; ++i)
        uiSpectrum_[static_cast<size_t>(i)].store(specTmp[i], std::memory_order_relaxed);
}

void PolyShiftAudioProcessor::copySpectrum(float* dest, int numPoints) const noexcept {
    if (!dest || numPoints <= 0)
        return;
    for (int i = 0; i < numPoints; ++i) {
        const int idx = std::clamp((i * kSpecPoints) / numPoints, 0, kSpecPoints - 1);
        dest[i] = uiSpectrum_[static_cast<size_t>(idx)].load(std::memory_order_relaxed);
    }
}

int PolyShiftAudioProcessor::getNumPrograms() {
    return static_cast<int>(getFactoryPresets().size());
}

void PolyShiftAudioProcessor::setCurrentProgram(int index) {
    const auto& presets = getFactoryPresets();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return;

    currentProgram_ = index;
    const auto& pr = presets[static_cast<size_t>(index)];

    auto setParam = [&](const char* id, float val) {
        if (auto* param = apvts_.getParameter(id)) {
            param->setValueNotifyingHost(param->convertTo0to1(val));
        }
    };

    setParam(kParamTranspose, pr.transpose);
    setParam(kParamFine, pr.fine);
    setParam(kParamMix, pr.mix);
    setParam(kParamFormant, pr.formant);
    setParam(kParamAttack, pr.attack);
    setParam(kParamMode, static_cast<float>(pr.mode));
    setParam(kParamSnap, pr.snap ? 1.0f : 0.0f);
    setParam(kParamChug, pr.chug ? 1.0f : 0.0f);
}

const juce::String PolyShiftAudioProcessor::getProgramName(int index) {
    const auto& presets = getFactoryPresets();
    if (index >= 0 && index < static_cast<int>(presets.size()))
        return presets[static_cast<size_t>(index)].name;
    return {};
}

void PolyShiftAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts_.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void PolyShiftAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts_.state.getType())) {
        apvts_.replaceState(juce::ValueTree::fromXml(*xmlState));
        publishLatency();
    }
}

juce::AudioProcessorEditor* PolyShiftAudioProcessor::createEditor() {
    return new PolyShiftAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new PolyShiftAudioProcessor();
}
