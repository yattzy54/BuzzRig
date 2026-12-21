#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <utility>
#include <vector>

namespace buzzrig {

// MIDI Learn (16-tabs): CC -> parameter map with an audio-thread value override.
//
// The audio thread must not notify the host, so a learned CC writes an override that the DSP reads at once
// (value()), and the message thread later publishes it to the parameter (publish()) and drops the override.
// Everything processBlock touches is a preallocated atomic. CC values are applied per block (last one wins),
// the same granularity as host automation in this processor.
class MidiLearn {
public:
    static constexpr int kNumCc = 128;

    // CC1 / CC11 stay the hard-wired WOW expression pedal; CC0/32 are bank select, CC120..127 channel mode.
    static bool isProtected(int cc) noexcept {
        return cc < 0 || cc >= kNumCc || cc == 0 || cc == 1 || cc == 11 || cc == 32 || cc >= 120;
    }

    // Construction-time only (not real-time safe).
    void attach(juce::AudioProcessorValueTreeState& apvts) {
        for (auto* p : apvts.processor.getParameters()) {
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p)) {
                const int index = static_cast<int>(params_.size());
                params_.push_back(rp);
                lookup_.push_back({apvts.getRawParameterValue(rp->getParameterID()), index});
            }
        }
        std::sort(lookup_.begin(), lookup_.end());
        slots_ = std::make_unique<Slot[]>(params_.size());
        for (auto& m : map_) m.store(-1, std::memory_order_relaxed);
    }

    // ---- audio thread ----
    void handleController(int cc, int value7) noexcept {
        if (isProtected(cc)) return;
        const int armed = armed_.load(std::memory_order_acquire) >= 0 ? armed_.exchange(-1, std::memory_order_acq_rel) : -1;
        if (armed >= 0) assign(cc, armed);
        const int index = map_[static_cast<std::size_t>(cc)].load(std::memory_order_relaxed);
        if (index < 0) return;
        auto& s = slots_[static_cast<std::size_t>(index)];
        const float norm = static_cast<float>(std::clamp(value7, 0, 127)) / 127.0f;
        s.value.store(params_[static_cast<std::size_t>(index)]->convertFrom0to1(norm), std::memory_order_relaxed);
        s.sequence.fetch_add(1, std::memory_order_release);
        activate(s);
    }

    // Current value of the parameter behind `raw`: the pending CC value if there is one, else `fallback`.
    float value(const std::atomic<float>* raw, float fallback) const noexcept {
        if (activeCount_.load(std::memory_order_acquire) == 0) return fallback;
        const auto it = std::lower_bound(lookup_.begin(), lookup_.end(), raw,
                                         [](const auto& a, const std::atomic<float>* key) { return a.first < key; });
        if (it == lookup_.end() || it->first != raw) return fallback;
        const auto& s = slots_[static_cast<std::size_t>(it->second)];
        return s.active.load(std::memory_order_acquire) ? s.value.load(std::memory_order_relaxed) : fallback;
    }

    // ---- message thread ----
    void publish() {
        if (activeCount_.load(std::memory_order_acquire) == 0) return;
        for (std::size_t i = 0; i < params_.size(); ++i) {
            auto& s = slots_[i];
            if (!s.active.load(std::memory_order_acquire)) continue;
            const auto seq = s.sequence.load(std::memory_order_acquire);
            auto* p = params_[i];
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(s.value.load(std::memory_order_relaxed)));
            p->endChangeGesture();
            if (s.sequence.load(std::memory_order_acquire) == seq) {
                deactivate(s);
                if (s.sequence.load(std::memory_order_acquire) != seq) activate(s); // a CC arrived in between
            }
        }
    }

    // A restored state / preset is authoritative over CC values that were not published yet.
    void dropPendingValues() noexcept {
        for (std::size_t i = 0; i < params_.size(); ++i) deactivate(slots_[i]);
    }

    bool arm(const juce::String& paramId) noexcept {
        const int index = indexOf(paramId);
        armed_.store(index, std::memory_order_release);
        return index >= 0;
    }
    void disarm() noexcept { armed_.store(-1, std::memory_order_release); }
    juce::String armedParam() const { return idOf(armed_.load(std::memory_order_acquire)); }

    // Programmatic assignment (state restore). Protected CCs and unknown ids are refused.
    bool set(int cc, const juce::String& paramId) noexcept {
        const int index = indexOf(paramId);
        if (index < 0 || isProtected(cc)) return false;
        assign(cc, index);
        return true;
    }
    void forget(const juce::String& paramId) noexcept {
        const int index = indexOf(paramId);
        if (index < 0) return;
        for (auto& m : map_)
            if (m.load(std::memory_order_relaxed) == index) {
                m.store(-1, std::memory_order_relaxed);
                changed_.store(true, std::memory_order_release);
            }
    }
    void clear() noexcept {
        for (auto& m : map_) m.store(-1, std::memory_order_relaxed);
        disarm();
        dropPendingValues();
    }
    int ccFor(const juce::String& paramId) const noexcept {
        const int index = indexOf(paramId);
        for (int cc = 0; index >= 0 && cc < kNumCc; ++cc)
            if (map_[static_cast<std::size_t>(cc)].load(std::memory_order_relaxed) == index) return cc;
        return -1;
    }
    std::vector<std::pair<int, juce::String>> mappings() const {
        std::vector<std::pair<int, juce::String>> out;
        for (int cc = 0; cc < kNumCc; ++cc) {
            const int index = map_[static_cast<std::size_t>(cc)].load(std::memory_order_relaxed);
            if (index >= 0) out.push_back({cc, idOf(index)});
        }
        return out;
    }
    // True once after the map changed (learn or forget), so the host can be told the project is modified.
    bool takeMapChanged() noexcept { return changed_.exchange(false, std::memory_order_acq_rel); }

private:
    struct Slot {
        std::atomic<float> value{0.0f};
        std::atomic<unsigned> sequence{0};
        std::atomic<bool> active{false};
    };

    void activate(Slot& s) noexcept {
        if (!s.active.exchange(true, std::memory_order_acq_rel)) activeCount_.fetch_add(1, std::memory_order_acq_rel);
    }
    void deactivate(Slot& s) noexcept {
        if (s.active.exchange(false, std::memory_order_acq_rel)) activeCount_.fetch_sub(1, std::memory_order_acq_rel);
    }
    // One CC drives one parameter and one parameter has one CC.
    void assign(int cc, int index) noexcept {
        for (auto& m : map_)
            if (m.load(std::memory_order_relaxed) == index) m.store(-1, std::memory_order_relaxed);
        map_[static_cast<std::size_t>(cc)].store(index, std::memory_order_relaxed);
        changed_.store(true, std::memory_order_release);
    }
    int indexOf(const juce::String& id) const noexcept {
        for (std::size_t i = 0; i < params_.size(); ++i)
            if (params_[i]->paramID == id) return static_cast<int>(i);
        return -1;
    }
    juce::String idOf(int index) const {
        return index >= 0 && index < static_cast<int>(params_.size()) ? params_[static_cast<std::size_t>(index)]->paramID
                                                                      : juce::String();
    }

    std::vector<juce::RangedAudioParameter*> params_;
    std::vector<std::pair<const std::atomic<float>*, int>> lookup_;
    std::unique_ptr<Slot[]> slots_;
    std::array<std::atomic<int>, kNumCc> map_{};
    std::atomic<int> armed_{-1};
    std::atomic<int> activeCount_{0};
    std::atomic<bool> changed_{false};
};

} // namespace buzzrig
