// buzzrig_live_screen_connect_test - 16-creative-live, 16-post-live: the screen data inside the real BuzzRigProcessor, headless. The ring
// and the cores have their own test, buzzrig_live_screen_test.
//
// Acceptance limits, fixed before the first run:
//   * a device open (each of the eleven, and changing under sound) = none open, bit for bit: 44.1 / 48 / 96 kHz, blocks
//     64 / 512 / uneven, mono and stereo; the latency is the same; no operator new in processBlock;
//   * a frame is due at the time of its block + its place in it + what lies behind the device, within 5 ms;
//   * after reset, prepareToPlay, releaseResources, a bypassed block, the tuner mute, a program and a loaded project nothing
//     captured before is handed out; then capture goes on;
//   * the saved state does not know about the screens;
//   * POST-FX (16-post-live): what lies behind a device is what the sound needs from there to the output, within a point (2 ms);
//     a tail after OFF of the device or of its section is told as getRingingFx() tells it, block by block, and is silent after its
//     end; FREEZE pressed in silence waits, holds the first note and lets go; HOLD is held, let go, and empty on silence;
//   * two threads: no frame of another device, none with peaks that are not those of its samples.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <thread>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::LiveScreen;
using Device = LiveScreen::Device;
namespace P = buzzrig::param;

namespace {
std::atomic<long long> g_allocs{0};
thread_local bool g_armed = false;
}
void* operator new(std::size_t n) {
    if (g_armed) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}

constexpr Device kDevices[] = {Device::tranceGate, Device::glitch, Device::bitcrusher, Device::radio, Device::grainCloud,
                                Device::chordHold, Device::tremolo, Device::delay, Device::reverseDelay, Device::reverb, Device::shimmer};
constexpr int kNumDevices = static_cast<int>(std::size(kDevices));
const char* const kNames[] = {"none", "trancegate", "glitch", "bitcrusher", "radio", "graincloud",
                              "chordhold", "tremolo", "delay", "reversedelay", "reverb", "shimmer"};
const char* const kPostSwitches[] = {P::kSfreezeOn, P::kTremOn, P::kDlyOn, P::kRdlOn, P::kRevOn, P::kShimmerOn};  // as the devices
const char* name(Device d) { return kNames[static_cast<int>(d)]; }

using Setup = std::function<void(BuzzRigProcessor&)>;
void allOn(BuzzRigProcessor& p) {
    for (auto* id : {P::kTgOn, P::kCrushOn, P::kCloudOn}) set(p, id, 1.0f);
    set(p, P::kGlitchBypass, 0.0f);
    set(p, P::kGlitchChaos, 80.0f);
    set(p, P::kRadioBypass, 0.0f);
    set(p, P::kPostFxSecOn, 1.0f);
    for (auto* id : kPostSwitches) set(p, id, 1.0f);
}

struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    float level = 1.0f;  // of the input
    std::vector<float> out[2];

    explicit Rig(const Setup& setup = allOn, double rate = 48000.0, int block = 512, bool mono = false) : sr(rate) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        set(p, P::kStereoIn, 1.0f);
        if (setup) setup(p);
        start(block);
    }
    void start(int block) {
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    void run(int n, bool bypassed = false) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < chans; ++c) {
                const double t = static_cast<double>(pos + i) / sr, w = 6.283185307179586 * (c ? 110.0 : 82.41);
                const double k = std::fmod(t, 0.25);
                buf.setSample(c, i, level * static_cast<float>(0.2 * std::min(1.0, k * 500.0) * std::exp(-k * 9.0)
                                                       * (std::sin(w * t) + 0.4 * std::sin(5.0 * w * t) + 0.3 * std::sin(21.0 * w * t))));
            }
        juce::MidiBuffer midi;
        g_armed = true;
        if (bypassed) p.processBlockBypassed(buf, midi);
        else p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
    }
    std::vector<LiveScreen::Frame> read(juce::uint32 now) {
        std::vector<LiveScreen::Frame> frames;
        p.liveScreen().read(now, [&](const LiveScreen::Frame& f) { frames.push_back(f); });
        return frames;
    }
};

juce::uint32 nowMs() { return juce::Time::getMillisecondCounter(); }

// ---- the sound --------------------------------------------------------------------------------
void soundTest() {
    long long compared = 0;
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const int block : {64, 512, 0})
            for (const bool mono : {false, true}) {
                const int total = static_cast<int>(sr * 2.4);
                Rig closed(allOn, sr, block ? block : 512, mono), open(allOn, sr, block ? block : 512, mono);
                static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
                int frames[kNumDevices + 1] = {};
                for (int done = 0, k = 0; done < total; ++k) {
                    const int n = std::min(block ? block : kUneven[k % 7], total - done);
                    // one device after another under sound, then none, twice over
                    const int turn = static_cast<int>(2.0 * (kNumDevices + 1) * done / total) % (kNumDevices + 1);
                    const auto want = turn < kNumDevices ? kDevices[turn] : Device::none;
                    if (open.p.liveScreen().selected() != want) open.p.liveScreen().select(want);
                    const double at = static_cast<double>(done) / total;
                    for (auto* rig : {&closed, &open}) { // held chords and tails, the section off and on again
                        set(rig->p, P::kSfreezeHold, at > 0.2 && at < 0.85 ? 1.0f : 0.0f);
                        set(rig->p, P::kShimmerFreeze, at > 0.3 && at < 0.9 ? 1.0f : 0.0f);
                        set(rig->p, P::kPostFxSecOn, at > 0.62 && at < 0.75 ? 0.0f : 1.0f);
                        set(rig->p, P::kBoostDelay, 40.0f); // its echoes cut a block longer than announced into parts
                        set(rig->p, P::kBoostOn, at > 0.1 && at < 0.8 ? 1.0f : 0.0f);
                        rig->run(n);
                    }
                    for (const auto& f : open.read(nowMs() + 100)) frames[static_cast<int>(f.device)]++;
                    done += n;
                }
                const juce::String what = juce::String(sr) + " block " + juce::String(block) + (mono ? " mono" : " stereo");
                const bool same = closed.out[0] == open.out[0] && closed.out[1] == open.out[1];
                check(same, "open = closed, " + what);
                check(closed.p.getLatencySamples() == open.p.getLatencySamples(), "latency unchanged, " + what);
                bool all = true;
                juce::String counts;
                for (int d = 1; d <= kNumDevices; ++d) {
                    all = all && frames[d] > 3;
                    counts << frames[d] << " ";
                }
                check(all, "every device gave frames, " + what, counts);
                compared += total * (mono ? 1 : 2);
            }
    std::cout << "samples compared: " << compared << std::endl;
    check(g_allocs == 0, "no operator new in processBlock", juce::String(g_allocs.load()));
}

// ---- when a frame is due ------------------------------------------------------------------------
void latencyTest() {
    int plainLatency = 0;
    for (const int mv : {0, 1, 2}) {  // off, PRE, POST
        const Setup setup = [mv](BuzzRigProcessor& p) {
            allOn(p);
            set(p, P::kMvBypass, mv == 0 ? 1.0f : 0.0f);
            set(p, P::kMvPosition, mv == 1 ? 0.0f : 1.0f);
        };
        for (const Device d : kDevices) {
            Rig rig(setup, 48000.0, 4096);
            rig.p.liveScreen().select(d);
            const auto before = nowMs();
            rig.run(4096);
            const auto after = nowMs();
            const int total = rig.p.getLatencySamples();
            if (mv == 0) plainLatency = total;
            if (mv == 0) check(total == 80, "reported latency at 48 kHz", juce::String(total));
            const int multivoicer = total - plainLatency;
            // the gate is in front of both places, the others are behind PRE and in front of POST
            const int behind = d == Device::tranceGate || mv == 2 ? multivoicer : 0;
            const auto frames = rig.read(before + 230);
            double worst = frames.empty() ? 1.0e9 : 0.0;
            for (const auto& f : frames) {
                const double expected = (static_cast<double>(f.sampleEnd) + behind) / 48.0;
                // signed: on a busy machine the block may end after its frame is due
                const double early = static_cast<std::int32_t>(f.dueMs - before), late = static_cast<std::int32_t>(f.dueMs - after);
                worst = std::max({worst, expected - early, late - expected});
            }
            check(worst <= 5.0 && (mv == 0 || multivoicer > 0),
                  juce::String("due time, ") + kNames[static_cast<int>(d)] + " multivoicer " + juce::String(mv),
                  "behind " + juce::String(behind) + " worst " + juce::String(worst) + " ms, frames " + juce::String(static_cast<int>(frames.size())));
        }
    }
}

// The same from the sound: a burst passes the device, then comes out of the plug-in.
void behindTest() {
    for (const int mv : {0, 1, 2})
        for (const Device d : kDevices) {
            if (!LiveScreen::isPostFx(d)) continue;
            Rig rig([mv](BuzzRigProcessor& p) {
                set(p, P::kPostFxSecOn, 1.0f);
                for (auto* id : kPostSwitches) set(p, id, 0.0f);
                set(p, P::kAmpSecOn, 0.0f);
                set(p, P::kCabSecOn, 0.0f);
                set(p, P::kMvBypass, mv == 0 ? 1.0f : 0.0f);
                set(p, P::kMvPosition, mv == 1 ? 0.0f : 1.0f);
                set(p, P::kMvMix, 0.0f); // the dry sound at its full level, only late
            }, 48000.0, 512);
            rig.level = 0.0f;
            rig.p.liveScreen().select(d);
            rig.p.liveScreen().read(nowMs(), [](const LiveScreen::Frame&) {});
            int plugin = 0;
            {
                Rig off([](BuzzRigProcessor&) {});
                plugin = rig.p.getLatencySamples() - off.p.getLatencySamples();
            }
            long long seen = -1;
            const float limit = 0.02f;
            for (int k = 0; k < 40; ++k) {
                if (k == 20) rig.level = 1.0f;
                rig.run(512);
                for (const auto& f : rig.read(nowMs() + 100))
                    for (int i = 0; i < f.numPoints && seen < 0; ++i)
                        if (f.points[static_cast<size_t>(i)].inPeak > limit) seen = f.sampleEnd - (f.numPoints - i) * f.samplesPerPoint;
            }
            const auto& out = rig.out[0];
            const auto heard = std::find_if(out.begin(), out.end(), [&](float v) { return std::abs(v) > limit; }) - out.begin();
            const int behind = mv == 2 ? plugin : 0;
            const auto measured = static_cast<long long>(heard) - seen;  // `seen` is the start of a point of 96 samples
            check(seen > 0 && measured >= behind - 96 && measured < behind + 96, juce::String("behind by the sound, ") + name(d) + " multivoicer " + juce::String(mv),
                  "expected " + juce::String(behind) + " measured " + juce::String(measured));
        }
}

// ---- POST-FX: tails and held chords ----------------------------------------------------------------
// Blocks of one frame, so that the last point of a frame is the state at the end of the block.
constexpr int kFrame = 768;
Setup only(Device d) {
    return [d](BuzzRigProcessor& p) {
        set(p, P::kPostFxSecOn, 1.0f);
        for (int i = 0; i < 6; ++i) set(p, kPostSwitches[i], static_cast<int>(d) - static_cast<int>(Device::chordHold) == i ? 1.0f : 0.0f);
        set(p, P::kDlyTime, 150.0f);
        set(p, P::kRdlTime, 200.0f);
        set(p, P::kRevDecay, 1.0f);
        set(p, P::kShimmerDecay, 0.5f);
        set(p, P::kShimmerMix, 50.0f);
        set(p, P::kSfreezeRelease, 200.0f);
    };
}
LiveScreen::Frame next(Rig& rig) {
    rig.run(kFrame);
    const auto frames = rig.read(nowMs() + 100);
    return frames.size() == 1 && frames[0].numPoints == 8 ? frames[0] : LiveScreen::Frame{};
}

void tailTest() {
    const int bits[] = {0, 0, BuzzRigProcessor::kDelayRings, BuzzRigProcessor::kReverseDelayRings, BuzzRigProcessor::kReverbRings, BuzzRigProcessor::kShimmerRings};
    for (const bool section : {false, true})
        for (int i = 0; i < 6; ++i) {
            const auto d = static_cast<Device>(static_cast<int>(Device::chordHold) + i);
            const juce::String what = juce::String(name(d)) + (section ? ", section off" : ", switched off");
            Rig rig(only(d), 48000.0, kFrame);
            rig.p.liveScreen().select(d);
            bool on = true;
            for (int k = 0; k < 60; ++k) {
                const auto f = next(rig);
                on = on && f.device == d && f.flags == (LiveScreen::kEffectOn | LiveScreen::kStereo) && !f.points[7].ringing;
            }
            check(on, "on and not ringing, " + what);
            set(rig.p, section ? P::kPostFxSecOn : kPostSwitches[i], 0.0f);
            rig.level = 0.0f;
            const auto flags = static_cast<std::uint32_t>(LiveScreen::kStereo) | (section ? static_cast<std::uint32_t>(LiveScreen::kSectionOff) : 0u);
            int ringing = 0, wrong = 0, sounding = 0, last = -1;
            bool flagsRight = true, silentAfter = true;
            for (int k = 0; k < 1000; ++k) {
                const auto f = next(rig);
                const bool rings = f.points[7].ringing;
                flagsRight = flagsRight && f.device == d && f.flags == flags;
                wrong += rings != ((rig.p.getRingingFx() & bits[i]) != 0);
                const float own = std::max(f.points[7].ownPeak[0], f.points[7].ownPeak[1]);
                if (rings) {
                    ++ringing;
                    last = k;
                    sounding += own > 0.0f;
                } else if (i >= 2 && last >= 0 && k > last + 1) {
                    silentAfter = silentAfter && own == 0.0f;
                }
            }
            check(flagsRight, "flags, " + what);
            check(wrong == 0, "ringing as getRingingFx(), " + what, juce::String(wrong) + " blocks differ");
            check(i < 2 ? ringing == 0 : ringing > 5 && last < 999 && silentAfter && sounding > ringing / 4, "the tail and its end, " + what,
                  juce::String(ringing) + " blocks, sound in " + juce::String(sounding));
        }
}

void holdTest() {
    using Hold = LiveScreen::Hold;
    auto run = [](Rig& rig, int blocks, Hold expected) { // the state in the last frame; -1: it was not reached
        LiveScreen::Frame f;
        for (int k = 0; k < blocks; ++k) f = next(rig);
        return f.device != Device::none && f.points[7].hold == expected;
    };
    auto reaches = [](Rig& rig, int blocks, Hold expected) {
        for (int k = 0; k < blocks; ++k)
            if (const auto f = next(rig); f.device != Device::none)
                for (const auto& p : f.points)
                    if (p.hold == expected) return true;
        return false;
    };
    {
        Rig rig(only(Device::shimmer), 48000.0, kFrame);
        rig.level = 0.0f;
        rig.p.liveScreen().select(Device::shimmer);
        check(run(rig, 20, Hold::none), "FREEZE not pressed");
        set(rig.p, P::kShimmerFreeze, 1.0f);
        check(run(rig, 60, Hold::waiting), "FREEZE pressed in silence waits");
        rig.level = 1.0f;
        check(reaches(rig, 60, Hold::held), "FREEZE holds the first note");
        rig.level = 0.0f;
        const auto f = next(rig);
        check(f.points[7].hold == Hold::held && f.points[7].freezeAmount > 0.0f && f.points[7].ownPeak[0] > 0.0f, "FREEZE sounds");
        const auto project = stateOf(rig.p);
        set(rig.p, P::kShimmerFreeze, 0.0f);
        check(reaches(rig, 5, Hold::lettingGo), "FREEZE lets go");
        rig.p.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        rig.p.performHousekeeping();
        check(run(rig, 60, Hold::waiting), "FREEZE of a loaded project waits");
        rig.level = 1.0f;
        check(reaches(rig, 60, Hold::held), "and holds");
        rig.level = 0.0f;
        set(rig.p, P::kTunerMute, 1.0f);
        rig.run(kFrame);
        set(rig.p, P::kTunerMute, 0.0f);
        check(run(rig, 60, Hold::waiting), "FREEZE after the tuner mute waits");
    }
    {
        Rig rig(only(Device::chordHold), 48000.0, kFrame);
        rig.p.liveScreen().select(Device::chordHold);
        check(run(rig, 40, Hold::none), "HOLD not pressed");
        set(rig.p, P::kSfreezeHold, 1.0f);
        check(reaches(rig, 10, Hold::held), "HOLD holds");
        const auto f = next(rig);
        check(f.points[7].captureBack > 0 && f.points[7].captureLength > 0 && f.numSamples == kFrame, "HOLD says what it caught");
        const auto project = stateOf(rig.p);
        set(rig.p, P::kSfreezeHold, 0.0f);
        check(reaches(rig, 3, Hold::lettingGo), "HOLD lets go");
        check(run(rig, 100, Hold::none), "HOLD is over");
        rig.p.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        rig.p.performHousekeeping();
        check(run(rig, 40, Hold::empty), "HOLD of a loaded project is empty");
        set(rig.p, P::kSfreezeHold, 0.0f);
        rig.level = 0.0f;
        run(rig, 300, Hold::none);
        set(rig.p, P::kSfreezeHold, 1.0f);
        check(run(rig, 20, Hold::empty), "HOLD on silence is empty");
    }
}

// ---- two threads -----------------------------------------------------------------------------------
void threadTest() {
    Rig rig;
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        while (!stop) {
            rig.run(512);
            for (auto& o : rig.out) o.clear();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    int torn = 0, frames[kNumDevices] = {};
    for (int k = 0; k < 40 * kNumDevices; ++k) {
        const int at = k / 20 % kNumDevices;
        const Device d = kDevices[at];
        if (k % 20 == 0) rig.p.liveScreen().select(d);
        for (const auto& f : rig.read(nowMs())) {
            torn += f.device != d;
            ++frames[at];
            for (int p = 0; f.numSamples > 0 && LiveScreen::isPostFx(d) && p < f.numPoints; ++p) {
                float own = 0.0f;
                for (int i = p * f.samplesPerPoint; i < (p + 1) * f.samplesPerPoint; ++i) own = std::max(own, std::abs(f.out[static_cast<size_t>(i)]));
                torn += f.points[static_cast<size_t>(p)].ownPeak[0] != own;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(12));
    }
    stop = true;
    audio.join();
    check(torn == 0, "two threads: consistent frames", juce::String(torn));
    check(*std::min_element(std::begin(frames), std::end(frames)) > 3, "two threads: every device gave frames");
}

// ---- flags, staleness, state ----------------------------------------------------------------------
void staleTest() {
    Rig rig;
    auto& live = rig.p.liveScreen();
    live.select(Device::tranceGate);
    auto fill = [&] {
        for (int i = 0; i < 4; ++i) rig.run(512);
    };
    // Frames are published and not yet read, then `what` happens: none of them may come out.
    auto dropped = [&](const juce::String& name, const std::function<void()>& what) {
        fill();
        check(!rig.read(nowMs() + 100).empty() && live.fresh(nowMs() + 100), "capture runs before " + name);
        fill();
        what();
        check(rig.read(nowMs() + 100).empty() && !live.fresh(nowMs() + 100), "nothing old after " + name);
        fill();
        check(!rig.read(nowMs() + 100).empty(), "capture goes on after " + name);
    };
    const auto project = stateOf(rig.p);
    dropped("reset", [&] { rig.p.reset(); });
    dropped("prepareToPlay", [&] { rig.start(512); });
    dropped("releaseResources", [&] {
        rig.p.releaseResources();
        rig.start(512);
    });
    dropped("a loaded project", [&] {
        rig.p.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        rig.p.performHousekeeping();
    });

    // a bypassed block passes the input as the base class does and leaves nothing on the screen
    fill();
    const size_t at = rig.out[0].size();
    Rig silent(allOn);
    silent.pos = rig.pos;
    rig.run(512, true);
    juce::AudioBuffer<float> expected(2, 512);
    check(rig.read(nowMs() + 100).empty() && !live.fresh(nowMs() + 100), "nothing old after a bypassed block");
    float error = 0.0f;
    for (int i = 0; i < 512; ++i) {
        const double t = static_cast<double>(rig.pos - 512 + i) / 48000.0, w = 6.283185307179586 * 82.41, k = std::fmod(t, 0.25);
        const auto in = static_cast<float>(0.2 * std::min(1.0, k * 500.0) * std::exp(-k * 9.0)
                                           * (std::sin(w * t) + 0.4 * std::sin(5.0 * w * t) + 0.3 * std::sin(21.0 * w * t)));
        error = std::max(error, std::abs(rig.out[0][at + static_cast<size_t>(i)] - in));
    }
    check(error == 0.0f, "a bypassed block is the input", juce::String(error));
    fill();
    check(!rig.read(nowMs() + 100).empty(), "capture goes on after a bypassed block");

    // the host stops calling: stale by time
    fill();
    rig.read(nowMs() + 100);
    check(live.fresh(nowMs() + 100) && !live.fresh(nowMs() + 500), "stale when the processing stops");

    fill();
    set(rig.p, P::kTunerMute, 1.0f);
    fill();
    check(rig.read(nowMs() + 100).empty() && !live.fresh(nowMs() + 100), "nothing under the tuner mute");
    set(rig.p, P::kTunerMute, 0.0f);
    fill();
    check(!rig.read(nowMs() + 100).empty(), "capture goes on after the tuner mute");

    fill();
    rig.p.setCurrentProgram(0);
    check(rig.read(nowMs() + 100).empty() && !live.fresh(nowMs() + 100), "nothing old after a program");

    // the switches
    auto flagsOf = [](Device d, const Setup& setup) {
        Rig r(setup);
        r.p.liveScreen().select(d);
        for (int i = 0; i < 6; ++i) r.run(512);
        const auto frames = r.read(nowMs() + 100);
        return frames.empty() ? -1 : static_cast<int>(frames.back().flags);
    };
    const Setup noPreFx = [](BuzzRigProcessor& p) {
        allOn(p);
        set(p, P::kSecDriveOn, 0.0f); set(p, P::kSecModOn, 0.0f);
        set(p, P::kSecPreFxOn, 0.0f); set(p, P::kSecPitchOn, 0.0f);
    };
    const int on = LiveScreen::kEffectOn | LiveScreen::kStereo;
    for (const Device d : kDevices)
        check(flagsOf(d, allOn) == on, juce::String("flags when on, ") + kNames[static_cast<int>(d)], juce::String(flagsOf(d, allOn)));
    check(flagsOf(Device::tranceGate, noPreFx) == (LiveScreen::kSectionOff | LiveScreen::kStereo), "gate with its section off",
          juce::String(flagsOf(Device::tranceGate, noPreFx)));
    check(flagsOf(Device::tranceGate, {}) == LiveScreen::kStereo, "gate off");
    check(flagsOf(Device::bitcrusher, {}) == LiveScreen::kStereo, "crusher off");
    check(flagsOf(Device::grainCloud, {}) == LiveScreen::kStereo, "cloud off");
    for (int i = 0; i < 6; ++i) {
        const auto d = static_cast<Device>(static_cast<int>(Device::chordHold) + i);
        check(flagsOf(d, [i](BuzzRigProcessor& p) { set(p, P::kPostFxSecOn, 1.0f); set(p, kPostSwitches[i], 0.0f); }) == LiveScreen::kStereo,
              juce::String("off, ") + name(d));
    }
    const Setup bypassed = [](BuzzRigProcessor& p) {
        set(p, P::kGlitchBypass, 1.0f);
        set(p, P::kRadioBypass, 1.0f);
    };
    check(flagsOf(Device::glitch, bypassed) == -1 && flagsOf(Device::radio, bypassed) == -1, "glitch and radio off: no frames");

    Rig a, b;
    b.p.liveScreen().select(Device::radio);
    for (int i = 0; i < 4; ++i) {
        a.run(512);
        b.run(512);
    }
    check(stateOf(a.p) == stateOf(b.p), "the state does not depend on the open device");
}
}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    soundTest();
    latencyTest();
    behindTest();
    tailTest();
    holdTest();
    threadTest();
    staleTest();
    std::cout << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
