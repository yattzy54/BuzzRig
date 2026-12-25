#pragma once

// MultivoicerStage - the Multivoicer (Multivoicer.h) as BuzzRig uses it (v3 20-multi-int). No BuzzRigProcessor.
//
// Every block, on the audio thread:
//   capture(di, midi, ...)                 where the DI is still clean;
//   process(Position::Pre, ...)            after OCT, in front of the drive;
//   process(Position::Post, ...)           behind Radio.
// Both places are called every block; the core runs at one of them, never at both.
//
// Off: the buffer is not touched and the core is not run. On: the signal is latencySamples() late, at either place.
// Switching on lets the delay line fill unheard, then fades in over 10 ms. Moving PRE/POST is off, then on at the other
// place: for about 35 ms the guitar is heard without the voices and without the delay of this effect.
//
// The notes are read from the DI, before Transpose. The audio at the place of processing is `delay` samples later, so the DI
// and the MIDI events are held back by that much. Transpose: the interval of a sounding note p + t in the key K is that of the
// played note p in the key K - t, and a MIDI note n is n - t for the core. A Transpose change releases held MIDI notes.
//
// Place PRE in the mono mode of BuzzRig: the amp reads the left channel only, so the voices are summed instead of spread.

#include "Multivoicer.h"
#include "card/MultivoicerCard.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace buzzrig {

class MultivoicerStage {
public:
    using Params = multivoice::Params; // bypass = off
    using Position = multivoice::Position;
    static constexpr int kVoices = multivoice::kVoices;
    struct Notes { // MIDI numbers as they sound, -1 = none
        int played = -1;
        std::array<int, kVoices> voice{-1, -1, -1, -1};
        std::array<float, kVoices> level{}; // linear peak, see Multivoicer::voiceLevel()
    };

    // Registers the parameters of the card; bypassed by default.
    static bool append(card::ParamList& list, const std::string& prefix, int versionHint, std::string& error) {
        auto desc = card::multivoicerModuleDesc();
        auto options = card::multivoicerRegisterOptions(prefix, versionHint);
        for (std::size_t i = desc.params.size(); i-- > 0;) {
            if (desc.params[i].id == "voices") {
                desc.params.erase(desc.params.begin() + static_cast<std::ptrdiff_t>(i));
                options.info.erase(options.info.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            options.info[i].name = "MULTIVOICER " + options.info[i].name;
            if (desc.params[i].id == "bypass") desc.params[i].def = 1;
        }
        return card::appendModuleParams(list, desc, options, error);
    }

    // The parameters of the four voices (20-voice-edit): a separate call, for the end of the layout with a hint of their own.
    static bool appendVoices(card::ParamList& list, const std::string& prefix, int versionHint, std::string& error) {
        auto options = card::multivoicerVoicesOptions(prefix, versionHint);
        for (auto& info : options.info) info.name = "MULTIVOICER " + info.name;
        return card::appendModuleParams(list, card::multivoicerVoicesDesc(), options, error);
    }

    static multivoice::VoiceParams voiceFromRaw(float on, float degree, float semitones, float level, float pan,
                                               float detune, float delay) noexcept {
        return {on >= 0.5f, static_cast<int>(std::lround(degree)) - multivoice::kMaxDegree, static_cast<int>(std::lround(semitones)),
                std::round(level * 100.0f) / 100.0f, // the step of the parameter, without the rounding error of its range
                pan / 100.0f, std::round(detune), std::round(delay * 10.0f) / 10.0f};
    }

    // For the parameters registered by appendVoices() with the prefix "mv_".
    template <typename Read>
    static void readVoices(Params& p, Read&& read) noexcept {
        static constexpr const char* ids[kVoices][card::kVoiceFields] = {
            {"mv_v1_on", "mv_v1_degree", "mv_v1_semitones", "mv_v1_level", "mv_v1_pan", "mv_v1_detune", "mv_v1_delay"},
            {"mv_v2_on", "mv_v2_degree", "mv_v2_semitones", "mv_v2_level", "mv_v2_pan", "mv_v2_detune", "mv_v2_delay"},
            {"mv_v3_on", "mv_v3_degree", "mv_v3_semitones", "mv_v3_level", "mv_v3_pan", "mv_v3_detune", "mv_v3_delay"},
            {"mv_v4_on", "mv_v4_degree", "mv_v4_semitones", "mv_v4_level", "mv_v4_pan", "mv_v4_detune", "mv_v4_delay"}};
        for (std::size_t k = 0; k < p.voice.size(); ++k)
            p.voice[k] = voiceFromRaw(read(ids[k][0]), read(ids[k][1]), read(ids[k][2]), read(ids[k][3]), read(ids[k][4]),
                                      read(ids[k][5]), read(ids[k][6]));
    }

    // Raw value of field `field` of a voice, for writing converted voices (multivoice::toOwnVoices) to the parameters.
    static float rawOf(const multivoice::VoiceParams& v, int field) noexcept {
        switch (field) {
            case card::kVoiceOn:        return v.on ? 1.0f : 0.0f;
            case card::kVoiceDegree:    return static_cast<float>(v.degree + multivoice::kMaxDegree);
            case card::kVoiceSemitones: return static_cast<float>(v.semitones);
            case card::kVoiceLevel:     return v.levelDb;
            case card::kVoicePan:       return v.pan * 100.0f;
            case card::kVoiceDetune:    return v.detuneCents;
            case card::kVoiceDelay:     return v.delayMs;
            default:                    return 0.0f;
        }
    }

    // read(id) gives the raw value of a parameter registered with the prefix "mv_".
    template <typename Read>
    static Params snapshot(Read&& read) noexcept {
        const auto whole = [&read](const char* id) { return static_cast<int>(std::lround(read(id))); };
        Params p;
        p.key = whole("mv_key");
        p.scale = static_cast<multivoice::Scale>(whole("mv_scale"));
        p.detuneCents = read("mv_detune");
        p.mixPct = read("mv_mix");
        p.mode = static_cast<multivoice::Mode>(whole("mv_mode"));
        p.humanize = static_cast<multivoice::Humanize>(whole("mv_humanize"));
        p.bypass = read("mv_bypass") >= 0.5f;
        p.position = static_cast<Position>(whole("mv_position"));
        return p;
    }

    static constexpr double tailSeconds() noexcept { return 0.10; } // release 30 ms + Humanize 15 ms + voice delay 50 ms
    int latencySamples() const noexcept { return core_->getLatencySamples(); }
    // Delay this effect puts into the path at that place in this block (valid after its process() call).
    int delayAt(Position place) const noexcept { return running_ && slot_ == place ? latencySamples() : 0; }

    void prepare(double sampleRate, int maxBlock) {
        core_->setParams({});
        core_->prepare(sampleRate);
        maxDelay_ = static_cast<int>(0.25 * sampleRate);
        const auto want = static_cast<std::size_t>(maxDelay_ + std::max(maxBlock, static_cast<int>(sampleRate)));
        std::size_t size = 1;
        while (size < want) size <<= 1;
        di_.assign(size, 0.0f);
        step_ = static_cast<float>(1.0 / (0.010 * sampleRate));
        drainLength_ = static_cast<int>(0.012 * sampleRate); // longer than the bypass fade of the core (10 ms)
        reset();
    }

    // Forgets audio and notes. An effect that is on is simply on in the next block, without a fade.
    void reset() noexcept {
        std::fill(di_.begin(), di_.end(), 0.0f);
        events_ = 0;
        running_ = false;
        first_ = true;
        gain_ = 0.0f;
        showNotes(false);
    }

    // Any thread. The voices fade out in the next block and stay silent until the next note (project load).
    void requestRelease() noexcept { release_.store(true, std::memory_order_release); }

    void capture(const float* left, const float* right, int n, const juce::MidiBuffer& midi, const Params& params,
                 int transpose, bool playing) noexcept {
        params_ = params;
        blockStart_ += blockLength_;
        blockLength_ = n;
        ++block_;
        if (std::exchange(first_, false)) {
            startClean();
            transpose_ = transpose;
        }

        readable_ = static_cast<std::size_t>(n) + static_cast<std::size_t>(maxDelay_) <= di_.size();
        for (int i = 0; readable_ && i < n; ++i)
            di_[wrap(blockStart_ + i)] = 0.5f * (left[i] + right[i]);

        bool drop = release_.exchange(false, std::memory_order_acq_rel);
        if (transpose_ != transpose) {
            transpose_ = transpose;
            drop = drop || params.mode == multivoice::Mode::Midi;
        }
        shownTranspose_.store(transpose_, std::memory_order_relaxed);
        drop = drop || (playing_ && !playing); // without a play head it never plays, so it never stops
        playing_ = playing;
        if (drop)
            releaseAll();

        const bool idle = params.bypass && !running_;
        if (idle) // keys and pedals stay known; nothing is heard
            applyEvents(blockStart_ + n + maxDelay_, 0);
        for (const auto m : midi) {
            const auto* d = m.data;
            if (m.numBytes != 3 || ((d[1] | d[2]) & 0x80) != 0)
                continue;
            const int type = d[0] & 0xf0;
            const bool note = type == 0x80 || type == 0x90;
            if (!note && !(type == 0xb0 && (d[1] == 64 || d[1] == 120 || d[1] == 121 || d[1] == 123)))
                continue; // CC1 / CC11 and learned controllers are none of its business
            const Event e{blockStart_ + std::clamp(m.samplePosition, 0, n), d[0],
                          static_cast<std::uint8_t>(note ? forCore(d[1], transpose_) : d[1]), d[2]};
            if (idle)
                core_->handleMidi(e.status, e.data1, e.data2);
            else if (events_ < static_cast<int>(queue_.size()))
                queue_[static_cast<std::size_t>(events_++)] = e;
            else
                releaseAll(); // a lost note-off would hang
        }
    }

    // `delay`: how much later than the DI the audio is at this place. `monoSum`: see PRE above.
    void process(Position place, float* const* io, int channels, int n, int delay, bool monoSum) noexcept {
        channels = std::clamp(channels, 1, 2);
        const int wanted = place == Position::Pre && monoSum ? 1 : channels;
        const bool here = !params_.bypass && params_.position == place;
        if (!running_) {
            if (!here || stopped_ == block_) // the place it has just left was served in this block
                return;
            running_ = true;
            slot_ = place;
            width_ = wanted;
            gain_ = block_ == startBlock_ ? 1.0f : 0.0f;
            warmup_ = gain_ > 0.0f ? 0 : latencySamples();
        }
        if (slot_ != place)
            return;

        const bool live = here && wanted == width_;
        auto p = params_;
        p.bypass = !live;
        p.key = ((p.key - transpose_) % 12 + 12) % 12;
        core_->setParams(p);
        if (live)
            drain_ = drainLength_;
        delay = std::clamp(delay, 0, maxDelay_);

        for (int pos = 0; pos < n && running_;) {
            const auto now = blockStart_ + pos;
            applyEvents(now, delay);
            int len = std::min(n - pos, kChunk);
            if (events_ > 0)
                len = static_cast<int>(std::min<std::int64_t>(len, queue_[0].time + delay - now));
            if (!live)
                len = std::min(len, drain_);

            float* wet[2] = {io[0] + pos, io[channels - 1] + pos};
            for (int c = 0; c < channels; ++c)
                std::copy(wet[c], wet[c] + len, dry_[static_cast<std::size_t>(c)].begin());
            for (int i = 0; readable_ && i < len; ++i)
                analysis_[static_cast<std::size_t>(i)] = di_[wrap(now + i - delay)];
            core_->process(wet, width_, len, readable_ ? analysis_.data() : nullptr);
            if (width_ < channels)
                std::copy(wet[0], wet[0] + len, wet[1]);
            for (int i = 0; i < len; ++i) {
                if (warmup_ > 0)
                    --warmup_;
                else
                    gain_ = live ? std::min(1.0f, gain_ + step_) : std::max(0.0f, gain_ - step_);
                if (gain_ >= 1.0f)
                    continue;
                for (int c = 0; c < channels; ++c) {
                    const float dry = dry_[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)];
                    wet[c][i] = gain_ > 0.0f ? dry + gain_ * (wet[c][i] - dry) : dry;
                }
            }
            pos += len;
            if (!live && (drain_ -= len) <= 0) {
                running_ = false;
                stopped_ = block_;
            }
        }
        if (running_)
            applyEvents(blockStart_ + n, delay);
        showNotes(running_);
    }

    // Any thread: is this MIDI key held (down or under the pedal)? Known in every mode, also while off.
    bool isKeyHeld(int note) const noexcept {
        note = forCore(note, shownTranspose_.load(std::memory_order_relaxed));
        return ((core_->heldKeys()[static_cast<std::size_t>(note >> 6)] >> (note & 63)) & 1u) != 0;
    }

    Notes notes() const noexcept { // any thread
        Notes n;
        n.played = shownPlayed_.load(std::memory_order_relaxed);
        for (std::size_t k = 0; k < n.voice.size(); ++k)
            n.voice[k] = shownVoice_[k].load(std::memory_order_relaxed);
        for (std::size_t k = 0; k < n.level.size(); ++k)
            n.level[k] = shownLevel_[k].load(std::memory_order_relaxed);
        return n;
    }

private:
    static constexpr int kChunk = multivoice::Multivoicer::kChunk;
    struct Event {
        std::int64_t time = 0;
        std::uint8_t status = 0, data1 = 0, data2 = 0;
    };

    std::size_t wrap(std::int64_t i) const noexcept { return static_cast<std::size_t>(i) & (di_.size() - 1); }

    // The number stays in 0..127; the core folds the interval by octaves anyway. Transpose is constant while a note is held.
    static int forCore(int note, int transpose) noexcept {
        note -= transpose;
        while (note < 0) note += 12;
        while (note > 127) note -= 12;
        return note;
    }

    // The silent block dates from the time when reset() of the core kept the note; it stays so that no render changes.
    void startClean() noexcept {
        auto p = params_;
        p.bypass = true;
        core_->setParams(p);
        core_->reset();
        analysis_.fill(0.0f);
        float* silence[1] = {analysis_.data()};
        core_->process(silence, 1, kChunk);
        if (!params_.bypass) {
            p.bypass = false;
            core_->setParams(p);
            core_->reset();
        }
        startBlock_ = block_;
    }

    void releaseAll() noexcept {
        events_ = 0;
        core_->releaseAll();
    }

    void applyEvents(std::int64_t now, int delay) noexcept {
        int done = 0;
        for (; done < events_ && queue_[static_cast<std::size_t>(done)].time + delay <= now; ++done) {
            const auto& e = queue_[static_cast<std::size_t>(done)];
            core_->handleMidi(e.status, e.data1, e.data2);
        }
        if (done > 0) {
            std::copy(queue_.begin() + done, queue_.begin() + events_, queue_.begin());
            events_ -= done;
        }
    }

    void showNotes(bool on) noexcept {
        const auto sounding = [&](int note) { return on && note >= 0 ? note + transpose_ : -1; };
        shownPlayed_.store(sounding(core_->playedNote()), std::memory_order_relaxed);
        for (int k = 0; k < kVoices; ++k) {
            shownVoice_[static_cast<std::size_t>(k)].store(sounding(core_->voiceNote(k)), std::memory_order_relaxed);
            shownLevel_[static_cast<std::size_t>(k)].store(on ? core_->voiceLevel(k) : 0.0f, std::memory_order_relaxed);
        }
    }

    std::unique_ptr<multivoice::Multivoicer> core_ = std::make_unique<multivoice::Multivoicer>(); // ~100 KB
    Params params_;
    std::vector<float> di_;
    std::array<float, kChunk> analysis_{};
    std::array<std::array<float, kChunk>, 2> dry_{};
    std::array<Event, 512> queue_{};
    int events_ = 0;
    std::int64_t blockStart_ = 0, block_ = 0, stopped_ = -1, startBlock_ = -1;
    int blockLength_ = 0, maxDelay_ = 0, transpose_ = 0;
    bool readable_ = false, first_ = true, playing_ = false, running_ = false;
    Position slot_ = Position::Post;
    int width_ = 2, warmup_ = 0, drain_ = 0, drainLength_ = 0;
    float gain_ = 0.0f, step_ = 1.0f;
    std::atomic<bool> release_{false};
    std::atomic<int> shownPlayed_{-1}, shownTranspose_{0};
    std::array<std::atomic<int>, kVoices> shownVoice_{};
    std::array<std::atomic<float>, kVoices> shownLevel_{};
};

} // namespace buzzrig
