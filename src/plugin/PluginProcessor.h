#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/PolyPitchEngine.h"

#include <array>
#include <atomic>
#include <mutex>

class PolyShiftAudioProcessor : public juce::AudioProcessor,
                                private juce::Timer {
public:
    static constexpr const char* kParamTranspose = "transpose";
    static constexpr const char* kParamFine      = "fine";
    static constexpr const char* kParamMix       = "mix";
    static constexpr const char* kParamFormant   = "formant";
    static constexpr const char* kParamAttack    = "attack";
    static constexpr const char* kParamMode      = "mode";
    static constexpr const char* kParamSnap      = "snap";
    static constexpr const char* kParamStereoLnk = "stereoLink";
    static constexpr const char* kParamChug      = "chug";
    static constexpr const char* kParamInGain    = "inputGain";
    static constexpr const char* kParamOutGain   = "outputGain";

    struct FactoryPreset {
        const char* name;
        float transpose;
        float fine;
        float mix;
        float formant;
        float attack;
        int mode; // 0=Tight, 1=Balanced, 2=Ultra
        bool snap;
        bool chug;
    };

    PolyShiftAudioProcessor();
    ~PolyShiftAudioProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    // Reports the latency of the selected mode to the host. Message thread only (timer, prepareToPlay):
    // setLatencySamples() notifies the host, which may lock and allocate.
    void publishLatency();

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram_; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts_; }

    // UI Telemetry (atomic / lock-free read)
    float getInputLevelDb() const noexcept { return uiInputDb_.load(std::memory_order_relaxed); }
    float getOutputLevelDb() const noexcept { return uiOutputDb_.load(std::memory_order_relaxed); }
    float getTransientActivity() const noexcept { return uiTransient_.load(std::memory_order_relaxed); }
    float getChugActivity() const noexcept { return uiChugActivity_.load(std::memory_order_relaxed); }
    double getCurrentLatencyMs() const noexcept { return uiLatencyMs_.load(std::memory_order_relaxed); }
    void copySpectrum(float* dest, int numPoints) const noexcept;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static const std::array<FactoryPreset, 11>& getFactoryPresets() noexcept;

private:
    int requestedModeIndex() const noexcept;
    void syncParamsToEngine(polypitch::QualityMode mode);
    void publishLatencyLocked(double sampleRate, int modeIdx);
    void timerCallback() override { publishLatency(); }

    juce::AudioProcessorValueTreeState apvts_;
    polypitch::PolyPitchEngine engine_;

    // Serializes prepareToPlay / releaseResources / publishLatency (never locked on audio thread).
    std::mutex latencyMutex_;
    std::atomic<double> preparedSampleRate_{0.0};
    // Mode whose latency has already been published via setLatencySamples().
    // processBlock() only applies this mode so PDC always matches actual latency.
    std::atomic<int> committedMode_{1};

    // Cached raw parameter pointers for zero-overhead audio thread reads
    std::atomic<float>* pTranspose_ = nullptr;
    std::atomic<float>* pFine_      = nullptr;
    std::atomic<float>* pMix_       = nullptr;
    std::atomic<float>* pFormant_   = nullptr;
    std::atomic<float>* pAttack_    = nullptr;
    std::atomic<float>* pMode_      = nullptr;
    std::atomic<float>* pSnap_      = nullptr;
    std::atomic<float>* pStereoLnk_ = nullptr;
    std::atomic<float>* pChug_      = nullptr;
    std::atomic<float>* pInGain_    = nullptr;
    std::atomic<float>* pOutGain_   = nullptr;

    int currentProgram_ = 0;

    // Telemetry snapshots
    std::atomic<float> uiInputDb_{-96.0f};
    std::atomic<float> uiOutputDb_{-96.0f};
    std::atomic<float> uiTransient_{0.0f};
    std::atomic<float> uiChugActivity_{0.0f};
    std::atomic<double> uiLatencyMs_{16.0};
    static constexpr int kSpecPoints = 64;
    std::array<std::atomic<float>, kSpecPoints> uiSpectrum_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PolyShiftAudioProcessor)
};
