// buzzrig_live_screen_connect_test - 16-creative-live: the screen data inside the real BuzzRigProcessor, headless. The ring
// and the cores have their own test, buzzrig_live_screen_test.
//
// Acceptance limits, fixed before the first run:
//   * a device open (each of the five, and changing under sound) = none open, bit for bit: 44.1 / 48 / 96 kHz, blocks
//     64 / 512 / uneven, mono and stereo; the latency is the same; no operator new in processBlock;
//   * a frame is due at the time of its block + its place in it + what lies behind the device, within 5 ms;
//   * after reset, prepareToPlay, releaseResources, a bypassed block, the tuner mute, a program and a loaded project nothing
//     captured before is handed out; then capture goes on;
//   * the saved state does not know about the screens.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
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

constexpr Device kDevices[] = {Device::tranceGate, Device::glitch, Device::bitcrusher, Device::radio, Device::grainCloud};
const char* const kNames[] = {"none", "trancegate", "glitch", "bitcrusher", "radio", "graincloud"};

using Setup = std::function<void(BuzzRigProcessor&)>;
void allOn(BuzzRigProcessor& p) {
    for (auto* id : {P::kTgOn, P::kCrushOn, P::kCloudOn}) set(p, id, 1.0f);
    set(p, P::kGlitchBypass, 0.0f);
    set(p, P::kGlitchChaos, 80.0f);
    set(p, P::kRadioBypass, 0.0f);
}

struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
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
                buf.setSample(c, i, static_cast<float>(0.2 * std::min(1.0, k * 500.0) * std::exp(-k * 9.0)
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
                const int total = static_cast<int>(sr * 1.5);
                Rig closed(allOn, sr, block ? block : 512, mono), open(allOn, sr, block ? block : 512, mono);
                static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
                int frames[6] = {};
                for (int done = 0, k = 0; done < total; ++k) {
                    const int n = std::min(block ? block : kUneven[k % 7], total - done);
                    // one device after another under sound, then none, twice over
                    const int turn = static_cast<int>(12.0 * done / total) % 6;
                    const auto want = turn < 5 ? kDevices[turn] : Device::none;
                    if (open.p.liveScreen().selected() != want) open.p.liveScreen().select(want);
                    closed.run(n);
                    open.run(n);
                    for (const auto& f : open.read(nowMs() + 100)) frames[static_cast<int>(f.device)]++;
                    done += n;
                }
                const juce::String what = juce::String(sr) + " block " + juce::String(block) + (mono ? " mono" : " stereo");
                const bool same = closed.out[0] == open.out[0] && closed.out[1] == open.out[1];
                check(same, "open = closed, " + what);
                check(closed.p.getLatencySamples() == open.p.getLatencySamples(), "latency unchanged, " + what);
                bool all = true;
                for (int d = 1; d <= 5; ++d) all = all && frames[d] > 3;
                check(all, "every device gave frames, " + what,
                      juce::String(frames[1]) + " " + juce::String(frames[2]) + " " + juce::String(frames[3]) + " "
                          + juce::String(frames[4]) + " " + juce::String(frames[5]));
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
            const int multivoicer = total - plainLatency;
            // the gate is in front of both places, the four others are behind PRE and in front of POST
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
        set(p, P::kPreFxSecOn, 0.0f);
        set(p, P::kPitchSecOn, 0.0f);
    };
    const int on = LiveScreen::kEffectOn | LiveScreen::kStereo;
    for (const Device d : kDevices)
        check(flagsOf(d, allOn) == on, juce::String("flags when on, ") + kNames[static_cast<int>(d)], juce::String(flagsOf(d, allOn)));
    check(flagsOf(Device::tranceGate, noPreFx) == (LiveScreen::kSectionOff | LiveScreen::kStereo), "gate with its section off",
          juce::String(flagsOf(Device::tranceGate, noPreFx)));
    check(flagsOf(Device::tranceGate, {}) == LiveScreen::kStereo, "gate off");
    check(flagsOf(Device::bitcrusher, {}) == LiveScreen::kStereo, "crusher off");
    check(flagsOf(Device::grainCloud, {}) == LiveScreen::kStereo, "cloud off");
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
    staleTest();
    std::cout << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
