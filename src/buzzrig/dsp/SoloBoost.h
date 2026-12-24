#pragma once

// SoloBoost (24-lead): the two parts of BOOST behind the amp, a level and echoes of its own. The third one, more Gain, is a value the
// processor hands to the amp. Nothing here changes a setting of the player: it is added on top while BOOST is on.
//
//   level   behind the Cab, in front of the time effects: what already rings in them keeps its level when BOOST goes off.
//   echoes  a second Delay beside the one of the player, with the same time, tone, tape and Ping-Pong. It adds only the wet part that is
//           missing between Mix and Mix + amount, so the dry sound never gets quieter, and at a Mix of 75 % (wet is full there) it adds
//           nothing. BOOST opens and closes its input: switched off, the last echoes ring out, and then it stops running.
//
// Off, with the echoes gone, neither part touches the buffer. No latency. prepare() allocates, the rest does not.

#include "BuzzRigEffects.h"
#include "WetDucker.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace buzzrig {

class SoloBoost {
public:
    static constexpr double kFadeMs = 20.0;
    static constexpr float kMaxFeedback = 0.5f; // each echo about 6 dB below the one before: gone soon after the solo
    static constexpr float kSilence = 1.0e-5f;  // -100 dBFS: echoes below it have died away

    struct Echo {
        float amount = 0.0f; // 0..1, added to Mix
        float mix = 0.0f;    // 0..1, Mix of the player; 0 while that Delay is off
        float timeMs = 380.0f, feedback = 0.0f, tone = 0.5f, drive = 0.0f, duck = 0.0f; // as TapeDelayPedal::process()
        bool pingPong = false;
    };

    void prepare(double sampleRate, int maxBlockSize) {
        sampleRate_ = std::max(8000.0, sampleRate);
        fade_ = std::max(1, static_cast<int>(std::lround(kFadeMs * 0.001 * sampleRate_)));
        delay_.prepare(sampleRate_);
        ducker_.prepare(sampleRate_);
        wet_.setSize(2, std::max(1, maxBlockSize), false, true, true);
        level_.snap(1.0f);
        gate_.snap(0.0f);
        amount_.snap(0.0f);
        running_ = false;
    }

    // Forgets the echoes. The level stays where it is.
    void reset() noexcept {
        if (running_) delay_.reset();
        running_ = false;
        ducker_.reset();
        gate_.snap(0.0f);
        amount_.snap(0.0f);
    }

    // snap, here and in beginBlock(): playback begins, there is nothing to fade from.
    void processLevel(juce::AudioBuffer<float>& buffer, bool on, float levelDb, bool snap) noexcept {
        const float target = on ? std::pow(10.0f, levelDb * 0.05f) : 1.0f;
        if (snap) level_.snap(target);
        level_.aim(target, fade_);
        if (level_.left == 0 && juce::exactlyEqual(level_.value, 1.0f)) return;
        const int channels = std::min(buffer.getNumChannels(), 2);
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            const float g = level_.next();
            for (int c = 0; c < channels; ++c) buffer.getWritePointer(c)[i] *= g;
        }
    }

    // Longest part render() takes at once.
    int maxPart() const noexcept { return wet_.getNumSamples(); }
    bool isRunning() const noexcept { return running_; }
    // Call it first in every block, with the Delay of the player: true = render() and add() have work.
    bool beginBlock(bool on, const Echo& e, const TapeDelayPedal& players, bool snap) noexcept {
        on_ = on;
        echo_ = e;
        echo_.feedback = std::min(e.feedback, kMaxFeedback);
        const float missing = wetGain(e.mix + std::max(0.0f, e.amount)) - wetGain(e.mix);
        if (!running_) {
            if (!on || missing <= 0.0f) return false;
            running_ = true; // the lines are empty: reset() left them so
            quiet_ = 0;
            delay_.followWobble(players);
            amount_.snap(missing);
            if (snap) gate_.snap(1.0f);
        }
        if (on) amount_.aim(missing, fade_); // off: the echoes that still ring keep their level
        gate_.aim(on ? 1.0f : 0.0f, fade_);
        return true;
    }

    // In front of the Delay of the player: takes its input. add() puts the echoes behind it.
    void render(const float* const* in, int channels, int numSamples) noexcept {
        numIn_ = std::min(channels, 2);
        for (int i = 0; i < numSamples; ++i) {
            const float g = gate_.next();
            for (int c = 0; c < numIn_; ++c) wet_.getWritePointer(c)[i] = in[c][i] * g;
        }
        juce::AudioBuffer<float> view(wet_.getArrayOfWritePointers(), numIn_, numSamples);
        delay_.process(view, true, echo_.timeMs, echo_.feedback, echo_.tone, echo_.drive, 1.0f, echo_.pingPong); // Mix 1: echoes only
        float peak = 0.0f;
        for (int i = 0; i < numSamples; ++i) {
            const float l = in[0][i], r = in[numIn_ - 1][i];
            const float g = amount_.next() * ducker_.process(l, r, echo_.duck);
            for (int c = 0; c < numIn_; ++c) {
                float& w = wet_.getWritePointer(c)[i];
                peak = std::max(peak, std::abs(w));
                w *= g;
            }
        }
        // With Ping-Pong the second side is one time later: silence has to last two of them, or an echo is still on its way.
        quiet_ = !on_ && gate_.left == 0 && peak < kSilence ? quiet_ + numSamples : 0;
        const bool unheard = amount_.left == 0 && amount_.value <= 0.0f;
        done_ = unheard || quiet_ > static_cast<int>((2.0 * std::max(echo_.timeMs, TapeDelayPedal::kMinDelayMs) + 50.0) * 0.001 * sampleRate_);
    }
    void add(float* const* out, int numSamples) noexcept {
        for (int c = 0; c < numIn_; ++c)
            juce::FloatVectorOperations::add(out[c], wet_.getReadPointer(c), numSamples);
    }
    void endBlock() noexcept {
        if (running_ && done_) reset();
        done_ = false;
    }

private:
    // The wet part of TapeDelayPedal at a Mix of m: full from 75 % on.
    static float wetGain(float m) noexcept { return std::min(1.0f, std::clamp(m, 0.0f, 1.0f) / 0.75f); }

    struct Ramp { // straight to the target in a fixed number of samples, whatever the blocks are
        float value = 0.0f, target = 0.0f, step = 0.0f;
        int left = 0;
        void snap(float v) noexcept { value = target = v; left = 0; }
        void aim(float t, int samples) noexcept {
            if (juce::exactlyEqual(t, target)) return;
            target = t;
            left = samples;
            step = (t - value) / static_cast<float>(samples);
        }
        float next() noexcept {
            if (left > 0) value = --left == 0 ? target : value + step;
            return value;
        }
    };

    double sampleRate_ = 48000.0;
    int fade_ = 960;
    Ramp level_, gate_, amount_;
    TapeDelayPedal delay_;
    WetDucker ducker_;
    juce::AudioBuffer<float> wet_;
    Echo echo_;
    bool on_ = false, running_ = false, done_ = false;
    int numIn_ = 0, quiet_ = 0;
};

} // namespace buzzrig
