// ParamGesture - how a control writes parameters so that the host records the movement (16-gestures).
// A press is setAsGesture(): one whole gesture of each parameter. A drag is a ParamDrag: one gesture from the press to the release.
// Message thread only, and only for what the user does: host automation, a project and a program write without gestures.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace buzzrig {

struct ParamValue {
    juce::RangedAudioParameter* param;
    float value; // normalised
};

// The gestures are open together: one step for the undo of the host. A parameter that has its value already is left alone.
inline void setAsGesture(std::vector<ParamValue> values) {
    std::erase_if(values, [](const ParamValue& v) { return v.param == nullptr || juce::exactlyEqual(v.param->getValue(), v.value); });
    for (const auto& v : values) v.param->beginChangeGesture();
    for (const auto& v : values) v.param->setValueNotifyingHost(v.value);
    for (const auto& v : values) v.param->endChangeGesture();
}

class ParamDrag {
public:
    ParamDrag() = default;
    ~ParamDrag() { end(); }

    void begin(std::vector<juce::RangedAudioParameter*> params) {
        end();
        params_ = std::move(params);
        for (auto* p : params_) p->beginChangeGesture();
    }
    // One more parameter for the running drag: a control that moves several opens the gesture of each when it first moves.
    void join(juce::RangedAudioParameter* param) {
        if (std::find(params_.begin(), params_.end(), param) != params_.end()) return;
        params_.push_back(param);
        param->beginChangeGesture();
    }
    // Parameters of begin(). Without a drag (wheel, double click) this is a press.
    void set(const std::vector<ParamValue>& values) {
        if (params_.empty()) setAsGesture(values);
        else for (const auto& v : values) v.param->setValueNotifyingHost(v.value);
    }
    void end() { // also when the window closes under the hand
        for (auto* p : std::exchange(params_, {})) p->endChangeGesture();
    }

private:
    std::vector<juce::RangedAudioParameter*> params_;
    JUCE_DECLARE_NON_COPYABLE(ParamDrag)
};

} // namespace buzzrig
