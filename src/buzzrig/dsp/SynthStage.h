#pragma once

#include "GuitarSynth.h"
#include "card/modules/SynthDesc.h"

namespace buzzrig {

class SynthStage {
public:
    using Params = GuitarSynth::Params;
    using Transport = GuitarSynth::Transport;
    using Notes = std::array<int, GuitarSynth::kVoices>;

    static bool append(card::ParamList& list, const char* prefix, int hint, std::string& error) {
        auto desc = card::synthModuleDesc();
        auto options = card::synthRegisterOptions();
        options.idPrefix = prefix;
        options.versionHint = hint;
        for (auto& info : options.info) info.name = "Synth " + info.name;
        for (auto& p : desc.params)
            if (p.id == "bypass") p.def = 1;
        return card::appendModuleParams(list, desc, options, error);
    }

    template<class Read>
    static Params snapshot(Read read) noexcept {
        Params p;
        p.bypass = read("synth_bypass") >= 0.5f;
        p.wave = juce::roundToInt(read("synth_osc_wave"));
        p.cutoffHz = read("synth_cutoff");
        p.resonance = read("synth_resonance");
        p.envMod = read("synth_env_mod");
        p.attackMs = read("synth_attack");
        p.decayMs = read("synth_decay");
        p.sustain = read("synth_sustain");
        p.releaseMs = read("synth_release");
        p.mode = static_cast<GuitarSynth::Mode>(juce::roundToInt(read("synth_mode")));
        p.source = static_cast<GuitarSynth::Source>(juce::roundToInt(read("synth_source")));
        p.mix = read("synth_mix");
        p.slope24 = read("synth_slope") >= 0.5f;
        return p;
    }

    static constexpr int latencySamples() noexcept { return 0; }
    static constexpr double tailSeconds() noexcept { return 1.5; }

    void prepare(double rate, int maxBlock, int maxDelay) {
        rate_ = rate;
        wet_.resize(static_cast<size_t>(std::max(maxBlock, static_cast<int>(rate))));
        history_.resize(static_cast<size_t>(maxDelay + 1));
        step_ = static_cast<float>(1.0 / (0.012 * rate));
        core_.prepare(rate);
        reset();
    }

    void reset() noexcept {
        core_.reset();
        position_ = filled_ = count_ = 0;
        active_ = mix_ = 0;
        first_ = true;
        off_ = true;
        for (auto& n : notes_) n.store(0, std::memory_order_relaxed);
        level_.store(0.0f, std::memory_order_relaxed);
    }

    Notes notes() const noexcept {
        Notes result{};
        for (size_t i = 0; i < result.size(); ++i) result[i] = notes_[i].load(std::memory_order_relaxed);
        return result;
    }

    // 16-ui-synth-controls: the loudest envelope of the voices, 0..1, a released one too; written once per block.
    float level() const noexcept { return level_.load(std::memory_order_relaxed); }

    // Render only the synth from clean DI. The dry path will be different by the time we mix.
    void capture(const juce::AudioBuffer<float>& di, const juce::MidiBuffer& midi,
                 Params p, Transport t) noexcept {
        count_ = 0;
        const int n = di.getNumSamples();
        if (n <= 0) return;
        if (static_cast<size_t>(n) > wet_.size()) { reset(); return; }
        if (p.bypass && off_ && active_ == 0) { first_ = false; return; }
        count_ = n;
        target_ = p.mix * 0.01f;
        p.mix = 100;
        const bool bypass = p.bypass;
        p.bypass = false;
        core_.setParams(p);
        if (off_ && !bypass) {
            core_.reset();
            mix_ = target_;
            if (first_) active_ = 1;
        }
        first_ = false;
        off_ = bypass;
        const float* l = di.getReadPointer(0);
        const float* r = di.getReadPointer(di.getNumChannels() - 1);
        for (int i = 0; i < n; ++i) wet_[size_t(i)] = (l[i] + r[i]) * 0.5f;

        // Split at note boundaries instead of truncating dense MIDI or constructing SysEx messages.
        int pos = 0;
        const double start = t.ppq;
        auto run = [&](int end, const GuitarSynth::MidiEvent* event) {
            t.ppq = start + pos * (t.bpm / (60.0 * rate_));
            core_.process(wet_.data() + pos, nullptr, end - pos, event, event ? 1 : 0, t);
            pos = end;
        };
        if (!off_) {
            for (const auto m : midi) {
                const auto* d = m.data;
                if (m.numBytes < 3 || ((d[1] | d[2]) & 128)) continue;
                const int type = d[0] & 240;
                if (type != 128 && type != 144 &&
                    !(type == 176 && (d[1] == 64 || d[1] == 120 || d[1] == 121 || d[1] == 123))) continue;
                const int at = std::clamp(m.samplePosition, pos, n - 1);
                const GuitarSynth::MidiEvent event{at - pos, d[0], d[1], d[2]};
                run(at, &event); // the core applies events at end after the last sample
            }
        }
        run(n, nullptr);
        float loudest = 0.0f;
        for (int i = 0; i < GuitarSynth::kVoices; ++i) {
            const auto v = core_.voice(i);
            notes_[size_t(i)].store(!off_ && v.gate ? v.midiNote : 0, std::memory_order_relaxed);
            loudest = std::max(loudest, v.envelope);
        }
        level_.store(off_ ? 0.0f : loudest, std::memory_order_relaxed);
    }

    // Delay the generated voice including its envelope, never the main signal.
    void process(juce::AudioBuffer<float>& dry, int delay) noexcept {
        const int size = static_cast<int>(history_.size());
        delay = std::clamp(delay, 0, size - 1);
        for (int i = 0; i < count_; ++i) {
            history_[size_t(position_)] = wet_[size_t(i)];
            const float voice = filled_ < delay ? 0 : history_[size_t((position_ + size - delay) % size)];
            position_ = (position_ + 1) % size;
            filled_ = std::min(size, filled_ + 1);
            active_ = std::clamp(active_ + (off_ ? -step_ : step_), 0.0f, 1.0f);
            mix_ += std::clamp(target_ - mix_, -step_, step_);
            if (off_ && active_ == 0) { reset(); first_ = false; break; }
            for (int c = 0; c < dry.getNumChannels(); ++c) {
                auto& x = dry.getWritePointer(c)[i];
                x += (mix_ * active_) * (voice - x);
            }
        }
        count_ = 0;
    }

private:
    GuitarSynth core_;
    std::array<std::atomic<int>, GuitarSynth::kVoices> notes_{};
    std::atomic<float> level_{0.0f};
    std::vector<float> wet_, history_;
    double rate_ = 48000;
    int position_ = 0, filled_ = 0, count_ = 0;
    float active_ = 0, step_ = 0, target_ = 0, mix_ = 0;
    bool first_ = true, off_ = true;
};

} // namespace buzzrig
