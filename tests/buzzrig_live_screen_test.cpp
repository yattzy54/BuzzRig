// buzzrig_live_screen_test - 16-creative-live, 16-post-live: the data of the live screens (LiveScreen) and the cores with its probe.
//   --bench   CPU of the audio thread without a screen, with no device open and with the device open.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "buzzrig/dsp/BitcrusherStage.h"
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/GlitchCore.h"
#include "buzzrig/dsp/GrainCloudStage.h"
#include "buzzrig/dsp/LiveScreen.h"
#include "buzzrig/dsp/RadioLoFi.h"
#include "buzzrig/dsp/ReverbEngine.h"
#include "buzzrig/dsp/ReverseDelay.h"
#include "buzzrig/dsp/SpectralFreezeStage.h"
#include "buzzrig/dsp/TranceGate.h"
#include "buzzrig/dsp/Tremolo.h"

static std::atomic<long> gAllocations{0};
static thread_local bool gCounting = false;
void* operator new(std::size_t n) {
    if (gCounting) ++gAllocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace buzzrig;
using Device = LiveScreen::Device;

namespace {

int gFailures = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
    ++gChecks;
    if (!ok && ++gFailures <= 20) std::printf("FAIL: %s\n", what.c_str());
}

std::vector<float> signal(double sr, int n, std::uint32_t seed) {
    std::vector<float> x(static_cast<size_t>(n));
    std::uint32_t r = seed;
    for (int i = 0; i < n; ++i) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const double t = i / sr, env = std::exp(-6.0 * (t - std::floor(t * 3.0) / 3.0));
        x[static_cast<size_t>(i)] = static_cast<float>(0.7 * env * std::sin(6.283185307179586 * 110.0 * t)
                                                       + 0.2 * (static_cast<double>(r) / 4294967296.0 - 0.5));
    }
    return x;
}

HostTransport hostAt(double sr, long long at) {
    HostTransport t;
    t.playing = t.hasPpq = t.hasBpm = true;
    t.bpm = 120.0;
    t.ppq = static_cast<double>(at) * t.bpm / (60.0 * sr);
    return t;
}

// The devices, tapped as the processor does it (POST-FX: is to do it, step 2 of 16-post-live). `screen` may be null.
struct Fx {
    Device device;
    TranceGate gate;
    GlitchCore glitch;
    BitcrusherStage crush;
    RadioLoFi radio;
    GrainCloudStage cloud;
    double sr = 48000.0;
    TranceGate::Params gp;
    GlitchCore::Params lp;
    BitcrusherStage::Params cp;
    RadioLoFi::Parameters rp;
    GrainCloudStage::Params kp;
    // POST-FX
    SpectralFreezeStage hold;
    Tremolo trem;
    TapeDelayPedal delay;
    ReverseDelay reverse;
    FdnShimmerReverb reverb;  // also the Shimmer
    bool on = true, pressed = false;  // pressed: HOLD, FREEZE
    TailLaw law = TailLaw::ring;
    SpectralFreezeStage::Params hp{true, false, 60.0f, 40.0f, 200.0f};
    Tremolo::Params tp;
    ReverseDelay::Params vp;
    float mix = 0.6f, duck = 0.5f, delayMs = 130.0f, feedback = 0.4f, decay = 0.2f;
    bool pingPong = false;
    FdnShimmerReverb::Mode room = FdnShimmerReverb::Mode::Legacy;

    int split = 0;  // 1: Gate, Glitch, Tremolo and Delay are called in two parts, as at a tempo change

    Fx(Device d, double rate) : device(d), sr(rate) {
        gp.on = true;
        gp.swing = 30.0f;
        lp.chaos = 80.0f;
        cp.on = true;
        cp.bits = 5.0f;
        cp.rateHz = 6000.0f;
        rp.noise = RadioLoFi::Noise::low;
        kp.on = true;
        kp.spread = 66.0f;
        gate.prepare(sr);
        glitch.prepare(sr);
        crush.prepare(sr);
        radio.prepare(sr);
        radio.setParameters(rp);
        radio.reset();
        cloud.prepare(sr);
        vp.timeMs = 150.0f;
        vp.mix = 60.0f;
        if (d == Device::chordHold) hold.prepare(sr);
        if (d == Device::tremolo) trem.prepare(sr);
        if (d == Device::delay) delay.prepare(sr);
        if (d == Device::reverseDelay) reverse.prepare(sr);
        if (d == Device::reverb || d == Device::shimmer) reverb.prepare(sr);
    }

    bool isRinging() const { return delay.isRinging() || reverse.isRinging() || reverb.isRinging(); }

    void post(float* l, float* r, int n, int pos, const HostTransport& t, LiveScreen* live) {
        float* io[2] = {l, r};
        juce::AudioBuffer<float> view(io, r != nullptr ? 2 : 1, n);
        const int channels = r != nullptr ? 2 : 1;
        if (device == Device::chordHold) {
            hp.on = on;
            hp.hold = pressed;
            if (live) hold.process(io, channels, n, hp, true, live->probe(pos));
            else hold.process(io, channels, n, hp, true);
        } else if (device == Device::tremolo) {
            tp.on = on;
            if (live) trem.process(l, r, n, tp, t, live->probe(pos));
            else trem.process(l, r, n, tp, t);
        } else if (device == Device::delay) {
            delay.setTailLaw(law);
            if (live) delay.process(*live, pos, view, on, delayMs, feedback, 0.5f, 0.3f, mix, pingPong, duck);
            else delay.process(view, on, delayMs, feedback, 0.5f, 0.3f, mix, pingPong, duck);
        } else if (device == Device::reverseDelay) {
            vp.on = on;
            reverse.setTailLaw(law);
            if (live) reverse.process(l, r, n, vp, live->probe(pos));
            else reverse.process(l, r, n, vp);
        } else {
            const bool shimmer = device == Device::shimmer;
            const auto mode = shimmer ? FdnShimmerReverb::Mode::Shimmer : room;
            reverb.setTailLaw(law);
            if (live) reverb.process(*live, view, on, decay, mix, 0.0f, false, 40.0f, 9000.0f, mode, duck, 2.0f, shimmer && pressed);
            else reverb.process(view, on, decay, mix, 0.0f, false, 40.0f, 9000.0f, mode, duck, 2.0f, shimmer && pressed);
        }
    }

    void process(float* l, float* r, int n, long long at, LiveScreen* screen = nullptr, std::uint32_t nowMs = 0, int latency = 0) {
        const bool live = screen != nullptr && screen->begin(device, l, r, n, sr, nowMs, latency, LiveScreen::kEffectOn);
        const int first = split != 0 && n > 1 && device < Device::reverseDelay && device != Device::chordHold ? n / 3 + 1 : n;
        for (int pos = 0; pos < n; pos += pos == 0 ? first : n) {
            const int m = pos == 0 ? std::min(first, n) : n - pos;
            float* const pl = l + pos;
            float* const pr = r != nullptr ? r + pos : nullptr;
            const auto t = hostAt(sr, at + pos);
            if (device == Device::tranceGate) {
                if (live) gate.process(pl, pr, nullptr, m, gp, t, screen->probe(pos));
                else gate.process(pl, pr, nullptr, m, gp, t);
            } else if (device == Device::glitch) {
                const GlitchCore::Transport gt{t.playing, t.hasPpq, t.ppq, t.hasBpm, t.bpm, false, 0.0, 0.0};
                if (live) glitch.process(pl, pr, m, lp, gt, screen->probe(pos));
                else glitch.process(pl, pr, m, lp, gt);
            } else if (device == Device::bitcrusher) {
                crush.process(pl, pr, m, cp);
            } else if (device == Device::radio) {
                radio.setParameters(rp);
                radio.process(pl, pr, m);
            } else if (device == Device::grainCloud) {
                cloud.process(pl, pr, m, kp);
            } else {
                post(pl, pr, m, pos, t, live ? screen : nullptr);
            }
        }
        if (live) {
            if (device == Device::grainCloud) screen->grains(cloud.core());
            screen->end(l, r);
        }
    }
};

constexpr Device kDevices[] = {Device::tranceGate, Device::glitch, Device::bitcrusher, Device::radio, Device::grainCloud,
                                Device::chordHold, Device::tremolo, Device::delay, Device::reverseDelay, Device::reverb, Device::shimmer};
const char* name(Device d) {
    static const char* n[] = {"none", "trancegate", "glitch", "bitcrusher", "radio", "graincloud",
                              "chordhold", "tremolo", "delay", "reversedelay", "reverb", "shimmer"};
    return n[static_cast<int>(d)];
}

int blockLength(int mode, int k) {
    static constexpr int irregular[] = {1, 511, 64, 7, 4096, 33, 1024, 2, 300};
    return mode == 0 ? irregular[k % 9] : mode;
}

// ---- 1. the sound is the same -------------------------------------------------------------------
void soundTest() {
    auto screen = std::make_unique<LiveScreen>();
    long long compared = 0, frames = 0;
    for (const Device d : kDevices)
        for (int variant = 0; variant < 3; ++variant)
            for (const double sr : {44100.0, 48000.0, 96000.0})
                for (const int block : {1, 64, 512, 4096, 0})
                    for (const bool stereo : {false, true}) {
                        const int n = static_cast<int>(sr * (block == 1 ? 0.3 : 0.8));
                        auto plainL = signal(sr, n, 1), plainR = signal(sr, n, 2);
                        auto liveL = plainL, liveR = plainR;
                        Fx plain(d, sr), live(d, sr);
                        for (Fx* f : {&plain, &live}) {
                            f->lp.mode = variant;
                            f->gp.rate = variant + 1;
                            f->gp.trigger = variant == 2;
                            f->rp.mode = static_cast<RadioLoFi::Mode>(variant);
                            f->cp.mix = variant == 2 ? 50.0f : 100.0f;
                            f->kp.density = 10.0f + 35.0f * variant;
                            f->tp.mode = static_cast<Tremolo::Mode>(variant);
                            f->tp.shape = static_cast<Tremolo::Shape>(variant);
                            f->tp.hostSync = variant == 1;
                            f->mix = 0.35f + 0.3f * variant; // the last one is above 75 %: the dry sound goes down
                            f->vp.mix = 100.0f * f->mix;
                            f->pingPong = variant == 1;
                            f->law = variant == 0 ? TailLaw::cut : TailLaw::ring;
                            f->room = static_cast<FdnShimmerReverb::Mode>(variant);
                        }
                        live.split = variant == 1;
                        plain.split = live.split;
                        for (int at = 0, k = 0; at < n; ++k) {
                            const int m = std::min(blockLength(block, k), n - at);
                            const auto now = static_cast<std::uint32_t>(1000.0 * at / sr) + 1000u;
                            // the screen goes on and off under sound, and another device is opened in between
                            if (k % 37 == 0) screen->select(d);
                            if (k % 37 == 19) screen->select(k % 2 ? Device::none : (d == Device::radio ? Device::glitch : Device::radio));
                            for (Fx* f : {&plain, &live}) { // switched and pressed under sound
                                const double s = at / sr;
                                f->on = !(s > 0.25 && s < 0.4) && s < 0.7;
                                f->pressed = (s > 0.1 && s < 0.2) || s > 0.45;
                            }
                            plain.process(plainL.data() + at, stereo ? plainR.data() + at : nullptr, m, at);
                            live.process(liveL.data() + at, stereo ? liveR.data() + at : nullptr, m, at, screen.get(), now, 100);
                            frames += screen->read(now, [](const LiveScreen::Frame&) {});
                            at += m;
                        }
                        check(std::memcmp(plainL.data(), liveL.data(), plainL.size() * 4) == 0
                                  && std::memcmp(plainR.data(), liveR.data(), plainR.size() * 4) == 0,
                              std::string("output changed: ") + name(d) + " v" + std::to_string(variant) + " sr "
                                  + std::to_string(static_cast<int>(sr)) + " block " + std::to_string(block));
                        compared += n * (stereo ? 2 : 1);
                    }
    check(frames > 1000, "no frames in the sound test");
    std::printf("sound: %lld samples compared, %lld frames read\n", compared, frames);
}

// ---- 2. the data --------------------------------------------------------------------------------
struct Run {
    std::vector<float> inL, inR, outL, outR;
    std::vector<LiveScreen::Frame> frames;
};

// `before`: called with the position in front of every block, `after` behind it.
Run capture(Fx& fx, int n, int block, bool stereo, std::vector<float> l, std::vector<float> r,
            const std::function<void(long long)>& before = {}, const std::function<void(long long)>& after = {}) {
    Run run;
    run.inL = l;
    run.inR = stereo ? r : l;
    auto screen = std::make_unique<LiveScreen>();
    screen->select(fx.device);
    for (int at = 0, k = 0; at < n; ++k) {
        const int m = std::min(blockLength(block, k), n - at);
        const auto now = static_cast<std::uint32_t>(1000.0 * at / fx.sr) + 1000u;
        if (before) before(at);
        fx.process(l.data() + at, stereo ? r.data() + at : nullptr, m, at, screen.get(), now, 0);
        if (after) after(at + m);
        screen->read(now + 200, [&](const LiveScreen::Frame& f) { run.frames.push_back(f); });
        at += m;
    }
    run.outL = l;
    run.outR = stereo ? r : l;
    return run;
}

// The first sample of point k.
long long pointStart(const LiveScreen::Frame& f, int k) { return f.sampleEnd - static_cast<long long>(f.numPoints - k) * f.samplesPerPoint; }

void peaksTest() {
    for (const Device d : kDevices)
        for (const double sr : {44100.0, 48000.0, 96000.0})
            for (const int block : {64, 512, 4096, 0})
                for (const bool stereo : {false, true}) {
                    const int n = static_cast<int>(sr);
                    Fx fx(d, sr);
                    const Run run = capture(fx, n, block, stereo, signal(sr, n, 1), signal(sr, n, 2),
                                            [&](long long at) { fx.pressed = at > n / 2; });
                    long long expected = 0, wrong = 0;
                    float heard = 0.0f;
                    for (const auto& f : run.frames) {
                        wrong += f.device != d || pointStart(f, 0) != expected || f.numPoints < 1;
                        expected = f.sampleEnd;
                        for (int k = 0; k < f.numPoints; ++k) {
                            float in = 0.0f, out = 0.0f;
                            for (long long i = pointStart(f, k); i < pointStart(f, k) + f.samplesPerPoint; ++i) {
                                const auto s = static_cast<size_t>(i);
                                in = std::max({in, std::abs(run.inL[s]), std::abs(run.inR[s])});
                                out = std::max({out, std::abs(run.outL[s]), std::abs(run.outR[s])});
                            }
                            if (LiveScreen::isPostFx(d)) { // Mix is below 75 %: the dry sound is untouched, the rest is the effect
                                float own[2] = {};
                                const float dry = d == Device::tremolo ? 0.0f : 1.0f;
                                for (long long i = pointStart(f, k); i < pointStart(f, k) + f.samplesPerPoint; ++i) {
                                    const auto s = static_cast<size_t>(i);
                                    own[0] = std::max(own[0], std::abs(run.outL[s] - dry * run.inL[s]));
                                    own[1] = std::max(own[1], std::abs(run.outR[s] - dry * run.inR[s]));
                                }
                                const auto& p = f.points[static_cast<size_t>(k)];
                                wrong += std::abs(p.ownPeak[0] - own[0]) > 1.0e-6f || std::abs(p.ownPeak[1] - own[1]) > 1.0e-6f;
                                heard = std::max({heard, p.ownPeak[0], p.ownPeak[1]});
                            }
                            wrong += f.points[static_cast<size_t>(k)].inPeak != in || f.points[static_cast<size_t>(k)].outPeak != out;
                        }
                        const bool samples = d == Device::bitcrusher || d == Device::radio || d == Device::chordHold
                                             || d == Device::reverb || d == Device::shimmer;
                        wrong += f.numSamples != (samples ? f.numPoints * f.samplesPerPoint : 0);
                        for (int i = 0; i < f.numSamples; ++i) {
                            const auto s = static_cast<size_t>(pointStart(f, 0) + i);
                            wrong += f.in[static_cast<size_t>(i)] != run.inL[s];
                            wrong += LiveScreen::isPostFx(d) ? std::abs(f.out[static_cast<size_t>(i)] - (run.outL[s] - run.inL[s])) > 1.0e-6f
                                                             : f.out[static_cast<size_t>(i)] != run.outL[s];
                        }
                    }
                    const std::string what = std::string(name(d)) + " sr " + std::to_string(static_cast<int>(sr)) + " block " + std::to_string(block);
                    check(wrong == 0, "peaks / samples / continuity: " + what + " wrong " + std::to_string(wrong));
                    if (LiveScreen::isPostFx(d)) check(heard > 0.01f, "the effect was not heard: " + what);
                    check(n - expected < 0.02 * sr + 1, "frames missing at the end: " + what);
                }
}

void gateTest() {
    const double sr = 48000.0;
    for (const float swing : {0.0f, 50.0f})
        for (const int block : {64, 512, 0}) {
            Fx fx(Device::tranceGate, sr);
            fx.gp.swing = swing;
            fx.gp.attackMs = 20.0f;
            fx.gp.releaseMs = 40.0f;
            fx.gp.mix = 80.0f;
            fx.split = 1;
            const int n = static_cast<int>(3 * sr);
            const std::vector<float> dc(static_cast<size_t>(n), 0.5f);
            const Run run = capture(fx, n, block, false, dc, dc);
            double worstGain = 0.0, worstPos = 0.0, lowest = 1.0;
            for (const auto& f : run.frames)
                for (int k = 0; k < f.numPoints; ++k) {
                    const auto& p = f.points[static_cast<size_t>(k)];
                    const long long i = pointStart(f, k) + f.samplesPerPoint - 1;
                    worstGain = std::max(worstGain, std::abs(run.outL[static_cast<size_t>(i)] / 0.5 - p.gain));
                    lowest = std::min<double>(lowest, p.gain);
                    // the place in the pattern from the grid alone: 1/16 = 0.25 beats, the odd step late by the swing
                    const double step = 0.25, ppq = static_cast<double>(i) * 120.0 / (60.0 * sr) + 1.0e-9;
                    const double pair = std::floor(ppq / (2 * step)), odd = step * (1.0 + 0.005 * swing), within = ppq - pair * 2 * step;
                    const bool isOdd = within >= odd;
                    const double index = 2 * pair + (isOdd ? 1 : 0);
                    const double share = isOdd ? (within - odd) / (2 * step - odd) : within / odd;
                    worstPos = std::max(worstPos, std::abs(std::fmod(index, 16.0) + share - p.stepPos));
                }
            check(worstGain <= 1.0e-6, "gate gain differs by " + std::to_string(worstGain));
            check(worstPos <= 1.0e-4, "gate step position differs by " + std::to_string(worstPos));
            check(lowest < 0.5, "gate never closed: " + std::to_string(lowest));
        }
}

void glitchTest() {
    const double sr = 48000.0;
    const int fade = 144, stepLen = 6000, grain = 2160;  // 3 ms; 1/16 at 120 BPM; 45 ms
    for (const int mode : {0, 1})
        for (const float chaos : {0.0f, 100.0f})
            for (const int block : {64, 512, 0}) {
                Fx fx(Device::glitch, sr);
                fx.lp.mode = mode;
                fx.lp.chaos = chaos;
                fx.lp.seed = 7;
                fx.split = 1;
                const int n = static_cast<int>(6 * sr);
                const Run run = capture(fx, n, block, false, signal(sr, n, 3), signal(sr, n, 3));
                long long identity = 0, wrongSound = 0, wrongState = 0, reversed = 0, repeated = 0;
                for (const auto& f : run.frames)
                    for (int k = 0; k < f.numPoints; ++k) {
                        const auto& p = f.points[static_cast<size_t>(k)];
                        const long long i = pointStart(f, k) + f.samplesPerPoint - 1;
                        const long long step = i / stepLen, sinceStep = i - step * stepLen;
                        wrongState += p.step != step;
                        wrongState += p.action != static_cast<int>(GlitchCore::stepAction(mode, 7, chaos, step));
                        if (mode == 0) {
                            const long long captureStart = (step / 4) * 4 * stepLen;
                            wrongState += std::llabs(i - p.captureBack - captureStart) > 1 || p.captureLength != grain;
                        }
                        // away from the crossfade of a step and of a cycle, the output is the input `back` samples ago
                        const long long inCycle = sinceStep % grain;
                        if (inCycle >= fade && p.length == grain) {
                            ++identity;
                            wrongSound += p.back < 0 || i - p.back < 0
                                          || std::abs(run.outL[static_cast<size_t>(i)] - run.inL[static_cast<size_t>(i - p.back)]) > 1.0e-7f;
                        }
                        reversed += p.dir < 0;
                        repeated += p.back > 0;
                    }
                const std::string what = "glitch mode " + std::to_string(mode) + " chaos " + std::to_string(static_cast<int>(chaos));
                check(wrongState == 0, what + ": state wrong at " + std::to_string(wrongState));
                check(wrongSound == 0 && identity > 500, what + ": slice wrong at " + std::to_string(wrongSound) + " of " + std::to_string(identity));
                check(repeated > 100, what + ": nothing repeated");
                if (chaos > 0.0f) check(reversed > 20, what + ": nothing reversed");
            }

    Fx fx(Device::glitch, sr);  // Laser: the speed of the reader falls by the pitch drop
    fx.lp.mode = 2;
    fx.lp.chaos = 0.0f;
    fx.lp.pitchDrop = -12.0f;
    const Run run = capture(fx, 48000, 512, false, signal(sr, 48000, 3), signal(sr, 48000, 3));
    int wrong = 0, points = 0;
    for (const auto& f : run.frames)
        for (int k = 0; k < f.numPoints; ++k) {
            const long long i = pointStart(f, k) + f.samplesPerPoint - 1;
            const double t = static_cast<double>(std::min<long long>(i % stepLen, grain));
            wrong += std::abs(f.points[static_cast<size_t>(k)].ratio - std::exp2(-t / grain)) > 1.0e-5;
            ++points;
        }
    check(wrong == 0 && points > 400, "laser speed wrong at " + std::to_string(wrong));
}

void cloudTest() {
    const double sr = 48000.0;
    for (const int block : {64, 512, 0}) {
        Fx fx(Device::grainCloud, sr);
        fx.kp.density = 2.0f;  // one grain at a time, so that each can be followed
        fx.kp.sizeMs = 100.0f;
        fx.kp.spread = 66.0f;
        fx.kp.mix = 100.0f;
        const int n = static_cast<int>(8 * sr);
        const Run run = capture(fx, n, block, true, signal(sr, n, 4), signal(sr, n, 5));
        long long sounding = 0, silent = 0, wrong = 0;
        for (const auto& f : run.frames) {
            const long long i = f.grainsAt - 1;  // the last sample of the block the grains were read after
            if (i >= n || i != f.sampleEnd - 1) continue;  // only where the block ends with the frame
            const auto s = static_cast<size_t>(i);
            if (f.numGrains == 0) {
                ++silent;
                continue;
            }
            if (f.numGrains != 1) continue;
            const auto& g = f.grains[0];
            const double w = std::pow(std::sin(3.141592653589793 * (g.elapsed - 1) / g.length), 2);
            const auto from = static_cast<size_t>(i - g.delay);
            wrong += g.length != 4800 || std::abs(run.outL[s] - w * g.panL * run.inL[from]) > 1.0e-4
                     || std::abs(run.outR[s] - w * g.panR * run.inR[from]) > 1.0e-4;
            ++sounding;
        }
        check(wrong == 0, "cloud grain differs at " + std::to_string(wrong) + " (block " + std::to_string(block) + ")");
        if (block != 0) check(sounding > 20 && silent > 20, "cloud: too few frames to compare: " + std::to_string(sounding));
    }
}

// ---- POST-FX (16-post-live) ---------------------------------------------------------------------
template <class Fn>
void eachPoint(const Run& run, Fn&& fn) { // fn(point, its last sample, its first sample)
    for (const auto& f : run.frames)
        for (int k = 0; k < f.numPoints; ++k)
            fn(f.points[static_cast<size_t>(k)], pointStart(f, k) + f.samplesPerPoint - 1, pointStart(f, k));
}

void tremoloTest() {
    const double sr = 48000.0;
    const int n = static_cast<int>(3 * sr);
    const std::vector<float> dc(static_cast<size_t>(n), 0.5f);
    for (const auto mode : {Tremolo::Standard, Tremolo::Harmonic, Tremolo::Stereo})
        for (const bool sync : {false, true})
            for (const int block : {64, 512, 0}) {
                Fx fx(Device::tremolo, sr);
                fx.split = 1;
                fx.tp.mode = mode;
                fx.tp.hostSync = sync;
                fx.tp.rateHz = 5.0f;
                fx.tp.noteBeats = 0.5f;
                fx.tp.depth = 80.0f;
                fx.tp.phaseDeg = 90.0f;
                const Run run = capture(fx, n, block, true, dc, dc, [&](long long at) { fx.on = at < 2 * sr; });
                double worstPhase = 0.0, worstGain = 0.0, lowest = 1.0;
                long long rest = 0, notAtRest = 0;
                eachPoint(run, [&](const LiveScreen::Point& p, long long i, long long) {
                    const auto s = static_cast<size_t>(i);
                    if (i > 2.1 * sr) {
                        ++rest;
                        notAtRest += p.phase != -1.0f || p.gain != 1.0f || p.gain2 != 1.0f;
                    }
                    if (i >= 2 * sr || i < 0.1 * sr) return;
                    const double cycles = static_cast<double>(i) * (sync ? 4.0 : 5.0) / sr; // 1/8 at 120 BPM: 4 Hz
                    double off = std::abs(p.phase - (cycles - std::floor(cycles)));
                    worstPhase = std::max(worstPhase, std::min(off, 1.0 - off));
                    if (mode == Tremolo::Harmonic) { // a constant is all below 700 Hz
                        worstGain = std::max({worstGain, std::abs(run.outL[s] / 0.5 - p.gain), std::abs(p.gain + p.gain2 - 1.2)});
                        worstGain = std::max<double>(worstGain, p.ownPeak[1]);
                    } else {
                        worstGain = std::max({worstGain, std::abs(run.outL[s] / 0.5 - p.gain), std::abs(run.outR[s] / 0.5 - p.gain2)});
                    }
                    lowest = std::min<double>(lowest, p.gain);
                });
                const std::string what = "tremolo mode " + std::to_string(mode) + " sync " + std::to_string(sync);
                check(worstPhase <= 1.0e-4, what + ": phase off by " + std::to_string(worstPhase));
                check(worstGain <= 1.0e-6, what + ": gain off by " + std::to_string(worstGain));
                check(lowest < 0.21, what + ": never quiet");
                check(rest > 100 && notAtRest == 0, what + ": not at rest after OFF");
            }
}

// What Duck takes away against a ducker of its own; the tail after OFF against isRinging() of the core.
void tailTest() {
    const double sr = 48000.0;
    const int n = static_cast<int>(6 * sr);
    for (const Device d : {Device::delay, Device::reverseDelay, Device::reverb, Device::shimmer})
        for (const TailLaw law : {TailLaw::ring, TailLaw::cut})
            for (const int block : {64, 512, 0}) {
                Fx fx(d, sr);
                fx.law = law;
                fx.decay = d == Device::shimmer ? 0.0f : 0.05f;
                std::vector<std::pair<long long, bool>> truth;
                long long off = 0;
                const Run run = capture(fx, n, block, true, signal(sr, n, 1), signal(sr, n, 2),
                                        [&](long long at) {
                                            fx.on = at < sr;
                                            if (!fx.on && off == 0) off = at; // the start of a block
                                        }, [&](long long end) { truth.emplace_back(end, fx.isRinging()); });
                WetDucker ducker;
                ducker.prepare(sr);
                long long next = 0, wrongDuck = 0, wrongRing = 0, compared = 0, rang = 0, after = 0;
                size_t t = 0;
                eachPoint(run, [&](const LiveScreen::Point& p, long long i, long long) {
                    const bool ducks = d != Device::reverseDelay;
                    for (; next <= i; ++next) ducker.process(run.inL[static_cast<size_t>(next)], run.inR[static_cast<size_t>(next)], fx.duck);
                    if (i < off || p.ringing) wrongDuck += p.duckDb != (ducks ? ducker.reductionDb() : 0.0f);
                    while (t < truth.size() && truth[t].first <= i) ++t;
                    if (t < truth.size() && truth[t].first == i + 1) {
                        ++compared;
                        wrongRing += p.ringing != truth[t].second;
                    }
                    rang += p.ringing;
                    if (p.ringing) wrongRing += i < off;
                    if (i > off + 96 && !p.ringing && law == TailLaw::ring) {
                        ++after;
                        wrongRing += p.ownPeak[0] > 1.0e-4f;
                    }
                });
                const std::string what = std::string(name(d)) + (law == TailLaw::ring ? " rings" : " cut") + ", block " + std::to_string(block);
                check(wrongDuck == 0, what + ": Duck differs at " + std::to_string(wrongDuck));
                check(wrongRing == 0 && compared > (block == 0 ? 3 : 20), what + ": the tail after OFF differs at " + std::to_string(wrongRing) + " of " + std::to_string(compared));
                check(law == TailLaw::ring ? rang > 100 && after > 100 : rang == 0, what + ": points with a tail " + std::to_string(rang));
            }
}

// One sample is heard where a head reads it, and only there; the tape holds what was played.
void reverseTest() {
    const double sr = 48000.0;
    const int n = static_cast<int>(3 * sr), at = 60000, hop = 3600; // 150 ms
    for (const int block : {64, 512, 0}) {
        std::vector<float> x(static_cast<size_t>(n));
        x[static_cast<size_t>(at)] = 1.0f;
        Fx fx(Device::reverseDelay, sr);
        fx.vp.feedback = 0.0f;
        fx.vp.lowCutHz = 20.0f;
        fx.vp.highCutHz = 16000.0f;
        const Run run = capture(fx, n, block, true, x, x);
        int loud = 0, wrong = 0, wrongHead = 0, taped = 0;
        eachPoint(run, [&](const LiveScreen::Point& p, long long i, long long from) {
            wrongHead += p.headHop != hop || p.headAge[0] != i % hop || p.headAge[1] != p.headAge[0] + hop;
            taped += p.tapePeak == 1.0f;
            wrongHead += p.tapePeak != p.inPeak;
            if (p.ownPeak[0] < 0.02f) return; // the rest is the filters settling
            ++loud;
            const long long length = i - from + 1;
            bool read = false;
            for (const int age : p.headAge) {
                const long long now = i - (2LL * age + 1); // read at the end of the point; two samples back per sample
                read = read || (now <= at + 1 && now + 2 * length >= at - 1);
            }
            wrong += !read;
        });
        check(wrongHead == 0 && taped == 1, "reverse: heads or tape wrong at " + std::to_string(wrongHead));
        check(wrong == 0 && loud >= 1, "reverse: heard where no head is, " + std::to_string(wrong) + " of " + std::to_string(loud));
    }
}

using Hold = LiveScreen::Hold;
std::vector<std::pair<Hold, int>> statesOf(const Run& run) { // in order, with the number of points
    std::vector<std::pair<Hold, int>> out;
    eachPoint(run, [&](const LiveScreen::Point& p, long long, long long) {
        if (out.empty() || out.back().first != p.hold) out.emplace_back(p.hold, 0);
        ++out.back().second;
    });
    return out;
}
std::string text(const std::vector<std::pair<Hold, int>>& s) {
    std::string t;
    for (const auto& [h, k] : s) t += std::to_string(static_cast<int>(h)) + "x" + std::to_string(k) + " ";
    return t;
}
bool order(const std::vector<std::pair<Hold, int>>& s, std::initializer_list<Hold> want) {
    return std::equal(s.begin(), s.end(), want.begin(), want.end(), [](const auto& a, Hold b) { return a.first == b; });
}

void holdTest() {
    const double sr = 48000.0;
    const int n = static_cast<int>(4 * sr);
    for (const int block : {64, 512, 0}) {
        auto x = signal(sr, n, 1);
        Fx fx(Device::chordHold, sr);
        long long press = -1;
        const Run run = capture(fx, n, block, true, x, x, [&](long long at) {
            const bool now = at > sr && at < 3 * sr;
            if (now && !fx.pressed) press = at;
            fx.pressed = now;
        });
        const auto states = statesOf(run);
        check(order(states, {Hold::none, Hold::catching, Hold::held, Hold::lettingGo, Hold::none}), "chord hold: states " + text(states));
        long long wrong = 0, held = 0;
        Hold last = Hold::none;
        eachPoint(run, [&](const LiveScreen::Point& p, long long i, long long) {
            const Hold before = std::exchange(last, p.hold); // the point in which the sound ends still has its peak
            if (p.hold == Hold::none) { wrong += p.captureBack != -1 || p.gain != 0.0f || (before == Hold::none && p.ownPeak[0] != 0.0f); return; }
            wrong += p.captureLength != 16384 || p.captureBack != i - press + 16384;
            if (p.hold == Hold::held && i > press + sr) { ++held; wrong += p.gain != fx.hp.levelPercent * 0.01f || p.ownPeak[0] < 1.0e-3f; }
        });
        check(wrong == 0 && held > 100, "chord hold: place, gain or sound wrong at " + std::to_string(wrong));
        const int onset = states.size() > 1 ? states[1].second : 0;
        check(std::abs(onset * 96 - fx.hold.onsetDelaySamples()) <= 96, "chord hold: catching lasts " + std::to_string(onset) + " points");

        const std::vector<float> nothing(static_cast<size_t>(n));
        Fx empty(Device::chordHold, sr);
        const auto e = statesOf(capture(empty, n, block, true, nothing, nothing, [&](long long at) { empty.pressed = at > sr && at < 2 * sr; }));
        check(order(e, {Hold::none, Hold::catching, Hold::empty, Hold::none}), "chord hold on silence: states " + text(e));
    }
}

void freezeTest() {
    const double sr = 48000.0;
    const int n = static_cast<int>(5 * sr);
    for (const int block : {64, 512, 0}) {
        auto x = signal(sr, n, 1);
        std::fill_n(x.begin(), static_cast<int>(sr), 0.0f); // the first note comes after a second
        Fx fx(Device::shimmer, sr);
        fx.decay = 0.0f + (2.0f - 0.2f) / 14.8f; // 2 s: the tail builds up for 0.5 s
        const Run run = capture(fx, n, block, true, x, x, [&](long long at) { fx.pressed = at < 3 * sr; });
        const auto states = statesOf(run);
        check(order(states, {Hold::waiting, Hold::catching, Hold::held, Hold::lettingGo, Hold::none}), "freeze: states " + text(states));
        const int points = states.size() > 1 ? states[1].second : 0;
        check(std::abs(points - 250) <= 1, "freeze: the tail builds up for " + std::to_string(points) + " points");
        long long wrong = 0;
        eachPoint(run, [&](const LiveScreen::Point& p, long long i, long long) {
            if (p.hold == Hold::waiting || p.hold == Hold::catching || p.hold == Hold::none) wrong += p.freezeAmount != 0.0f;
            if (p.hold == Hold::held && i > 2.5 * sr) wrong += p.freezeAmount != 1.0f || p.ownPeak[0] < 1.0e-4f;
        });
        check(wrong == 0, "freeze: amount wrong at " + std::to_string(wrong));

        Fx off(Device::shimmer, sr); // OFF lets go of the held tail, FREEZE may stay pressed
        off.pressed = true;
        off.decay = fx.decay;
        const Run tail = capture(off, n, block, true, x, x, [&](long long at) { off.on = at < 3 * sr; });
        long long held = 0, rings = 0;
        eachPoint(tail, [&](const LiveScreen::Point& p, long long i, long long) {
            if (i < 3.1 * sr) return;
            held += p.hold == Hold::held || p.hold == Hold::waiting || p.hold == Hold::catching;
            rings += p.ringing;
        });
        check(held == 0 && rings > 100, "freeze: held after OFF at " + std::to_string(held) + ", ringing " + std::to_string(rings));
    }
}

// Seconds for 60 dB from the backward integral of one band of the impulse response, -5 .. -35 dB.
double measuredDecay(const std::vector<float>& h, double hz, double sr) {
    std::vector<double> y(h.begin(), h.end());
    const double w = 6.283185307179586 * hz / sr, alpha = std::sin(w) / (2.0 * 2.0), a0 = 1.0 + alpha;
    for (int pass = 0; pass < 2; ++pass) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& v : y) {
            const double o = (alpha * v - alpha * x2 + 2.0 * std::cos(w) * y1 - (1.0 - alpha) * y2) / a0;
            x2 = x1; x1 = v; y2 = y1; y1 = o;
            v = o;
        }
    }
    double sum = 0.0;
    for (size_t i = y.size(); i-- > 0;) y[i] = sum += y[i] * y[i];
    size_t a = 0, b = 0;
    while (a < y.size() && y[a] > y[0] * std::pow(10.0, -0.5)) ++a;
    while (b < y.size() && y[b] > y[0] * std::pow(10.0, -3.5)) ++b;
    return 2.0 * static_cast<double>(b - a) / sr;
}
void decayTest() {
    using Mode = FdnShimmerReverb::Mode;
    double worst[3] = {};
    for (const double sr : {48000.0, 96000.0})
        for (const Mode mode : {Mode::Legacy, Mode::Room, Mode::Hall, Mode::Plate})
            for (const float decay : {0.2f, 0.7f}) {
                FdnShimmerReverb core;
                core.prepare(sr);
                std::vector<float> l(static_cast<size_t>(sr * 14)), r = l;
                l[0] = r[0] = 1.0f;
                for (size_t at = 0; at < l.size(); at += 512) {
                    const int m = static_cast<int>(std::min<size_t>(512, l.size() - at));
                    float* io[2] = {l.data() + at, r.data() + at};
                    juce::AudioBuffer<float> view(io, 2, m);
                    core.process(view, true, decay, 1.0f, 0.0f, false, 20.0f, 20000.0f, mode);
                }
                const double hz[3] = {125.0, 1000.0, 5000.0};
                for (int k = 0; k < 3; ++k) {
                    const double got = measuredDecay(l, hz[k], sr), drawn = FdnShimmerReverb::decayTime(hz[k], mode, decay, 0.0f, false, sr);
                    const double off = 100.0 * (drawn / got - 1.0);
                    worst[k] = std::max(worst[k], std::abs(off));
                    check(std::abs(off) <= (k < 2 ? 10.0 : 15.0), "decay time, mode " + std::to_string(static_cast<int>(mode)) + ", decay "
                              + std::to_string(decay) + ", " + std::to_string(hz[k]) + " Hz: " + std::to_string(drawn) + " s drawn, " + std::to_string(got) + " heard");
                }
            }
    std::printf("decay time against the impulse: up to %.1f / %.1f / %.1f %% off at 125 / 1000 / 5000 Hz\n", worst[0], worst[1], worst[2]);
}

// The helpers the screens draw from the knobs, against the core.
void curveTest() {
    const double sr = 48000.0;
    for (const double hz : {100.0, 420.0, 1000.0, 2800.0, 6000.0}) {
        RadioLoFi core;
        RadioLoFi::Parameters p;
        p.drivePercent = 0.0f;
        core.prepare(sr);
        core.setParameters(p);
        core.reset();
        std::vector<float> x(48000);
        for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(0.5 * std::sin(6.283185307179586 * hz * static_cast<double>(i) / sr));
        core.process(x.data(), nullptr, static_cast<int>(x.size()));
        double e = 0.0;
        for (size_t i = 24000; i < x.size(); ++i) e += static_cast<double>(x[i]) * x[i];
        const double measured = std::sqrt(e / 24000.0) / (0.5 / std::sqrt(2.0));
        const double drawn = RadioLoFi::bandMagnitude(hz, p.lowCutHz, p.highCutHz, sr);
        // the half-band oversampler is all-pass in this range
        check(std::abs(20.0 * std::log10(measured / drawn)) < 0.1, "radio response at " + std::to_string(hz) + ": "
                                                                       + std::to_string(measured) + " / " + std::to_string(drawn));
    }
    check(RadioLoFi::saturationCurve(RadioLoFi::Mode::tube, 0.0f, 0.3) == 0.3, "no drive must be a straight line");
}

// ---- 3. freshness -------------------------------------------------------------------------------
void freshnessTest() {
    auto screen = std::make_unique<LiveScreen>();
    std::vector<float> x(512, 0.25f);
    std::uint32_t now = 5000;
    auto block = [&](int n, double sr = 48000.0, int latency = 0, Device d = Device::radio) {
        if (screen->begin(d, x.data(), nullptr, n, sr, now, latency, 0)) screen->end(x.data(), nullptr);
    };
    auto read = [&](std::uint32_t at) {
        std::vector<LiveScreen::Frame> out;
        screen->read(at, [&](const LiveScreen::Frame& f) { out.push_back(f); });
        return out;
    };

    block(512);
    block(512);
    check(read(now + 100).empty() && !screen->fresh(now), "no device: something read");
    screen->select(Device::glitch);
    block(512);
    block(512);
    check(read(now + 100).empty(), "another device open: something read");

    screen->select(Device::radio);
    block(512, 48000.0, 4800);  // 100 ms behind the device
    block(512, 48000.0, 4800);
    check(read(now + 100).empty(), "a frame before it is heard");
    auto got = read(now + 150);
    check(got.size() == 1 && got[0].dueMs == now + 105 && got[0].sampleEnd == 768, "latency in dueMs");
    check(screen->fresh(now + 150) && !screen->fresh(now + 400), "fresh by time");

    screen->invalidate();
    check(!screen->fresh(now + 150), "fresh after invalidate");
    check(screen->selected() == Device::radio, "invalidate must keep the device");
    now += 1000;
    block(512);
    block(512);
    screen->invalidate();  // published, then no longer true
    check(read(now + 50).empty(), "a frame of before invalidate");
    block(512);
    block(512);
    got = read(now + 50);
    check(got.size() == 1 && got[0].sampleEnd == 768, "positions restart after invalidate");
    block(512, 96000.0);
    block(512, 96000.0);
    block(512, 96000.0);
    block(512, 96000.0);
    got = read(now + 50);
    check(got.size() == 1 && got[0].sampleRate == 96000.0f && got[0].sampleEnd == 1536, "new sample rate");

    block(300);
    check(read(now + 2000).empty(), "an old frame handed out");

    now += 3000;  // the processing stood still: the unfinished frame is dropped, not continued
    block(512);
    block(512);
    got = read(now + 100);
    check(got.size() == 1 && got[0].sampleEnd == 768, "half a frame of before a pause");

    screen->select(Device::radio);  // nobody reads: the ring keeps the first kSlots frames and drops the rest
    for (int i = 0; i < 500; ++i) block(512);
    got = read(now + 100);
    check(got.size() == static_cast<size_t>(LiveScreen::kSlots), "full ring: " + std::to_string(got.size()));
    const std::uint32_t last = got.empty() ? 0 : got.back().sequence;
    for (int i = 0; i < 4; ++i) block(512);
    got = read(now + 100);
    check(!got.empty() && got[0].sequence > last + 1, "dropped frames must show as a gap");

    std::vector<float> huge(static_cast<size_t>(LiveScreen::kMaxBlock) + 1);
    check(!screen->begin(Device::radio, huge.data(), nullptr, static_cast<int>(huge.size()), 48000.0, now, 0, 0), "block above kMaxBlock");
}

void allocationTest() {
    auto screen = std::make_unique<LiveScreen>();
    for (const Device d : kDevices) {
        Fx fx(d, 96000.0);
        auto l = signal(96000.0, 96000, 1), r = l;
        screen->select(d);
        gCounting = true;
        const long before = gAllocations;
        for (int at = 0, k = 0; at < 96000; ++k) {
            fx.on = at < 40000 || at > 60000;
            fx.pressed = at > 20000;
            const int m = std::min(blockLength(0, k), 96000 - at);
            fx.process(l.data() + at, r.data() + at, m, at, screen.get(), 1000, 0);
            screen->read(5, [](const LiveScreen::Frame&) {});
            at += m;
        }
        gCounting = false;
        check(gAllocations == before, std::string("allocations on the audio thread: ") + name(d));
    }
}

// ---- 4. two threads -----------------------------------------------------------------------------
void threadTest() {
    auto screen = std::make_unique<LiveScreen>();
    const auto start = std::chrono::steady_clock::now();
    auto clock = [&] {
        return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()) + 1000u;
    };
    std::atomic<bool> stop{false};
    screen->select(Device::radio);
    std::thread writer([&] {
        std::vector<float> in(4096), out(4096);
        long long pos = 0;
        std::uint32_t r = 1;
        while (!stop) {
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            const int n = 1 + static_cast<int>(r % 1500);
            for (int i = 0; i < n; ++i) {
                in[static_cast<size_t>(i)] = static_cast<float>((pos + i) % 1000000);
                out[static_cast<size_t>(i)] = in[static_cast<size_t>(i)] * 2.0f;
            }
            const double sr = (pos / 500000) % 2 ? 96000.0 : 48000.0;
            if (screen->begin(Device::radio, in.data(), nullptr, n, sr, clock(), 0, 0)) screen->end(out.data(), nullptr);
            pos += n;
            std::this_thread::sleep_for(std::chrono::microseconds(r % 3000));
        }
    });
    long long frames = 0, torn = 0;
    auto verify = [&](const LiveScreen::Frame& f) {
        ++frames;
        for (int i = 0; i < f.numSamples; ++i) {
            const auto s = static_cast<size_t>(i);
            torn += f.out[s] != 2.0f * f.in[s];
            if (i > 0) torn += f.in[s] != f.in[s - 1] + 1.0f && f.in[s] != 0.0f;
        }
        for (int k = 0; k < f.numPoints; ++k) {
            const int last = (k + 1) * f.samplesPerPoint - 1;
            const float peak = f.points[static_cast<size_t>(k)].inPeak;
            torn += f.in[static_cast<size_t>(last)] > static_cast<float>(f.samplesPerPoint) && peak != f.in[static_cast<size_t>(last)];
        }
        torn += f.numSamples != f.numPoints * f.samplesPerPoint;
    };
    const auto run = [&](int ms, int everyMs, bool meddle) {
        const auto end = clock() + static_cast<std::uint32_t>(ms);
        for (int k = 0; static_cast<std::int32_t>(end - clock()) > 0; ++k) {
            screen->read(clock(), verify);
            screen->fresh(clock());
            if (meddle && k % 7 == 0) screen->invalidate();
            if (meddle && k % 31 == 0) screen->select(Device::none);
            if (meddle && k % 31 == 3) screen->select(Device::radio);
            std::this_thread::sleep_for(std::chrono::milliseconds(everyMs));
        }
    };
    run(1500, 1, false);   // fast
    run(1500, 120, false); // very slow
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // gone, the ring fills
    run(1500, 16, false);  // back
    run(1500, 5, true);    // opens, closes and invalidates under sound
    screen->select(Device::radio);
    std::thread other([&] {  // prepare / state load from a third thread
        while (!stop) {
            screen->invalidate();
            std::this_thread::sleep_for(std::chrono::milliseconds(23));
        }
    });
    run(1000, 16, false);
    stop = true;
    writer.join();
    other.join();
    check(torn == 0, "frames with inconsistent content: " + std::to_string(torn));
    check(frames > 100, "too few frames from two threads: " + std::to_string(frames));
    std::printf("threads: %lld frames, %lld inconsistencies\n", frames, torn);
}

// The real POST-FX cores on the audio thread, another device opened again and again: the points must fit the samples of their frame.
void postThreadTest() {
    auto screen = std::make_unique<LiveScreen>();
    std::vector<std::unique_ptr<Fx>> fx;
    for (const Device d : kDevices)
        if (LiveScreen::isPostFx(d)) fx.push_back(std::make_unique<Fx>(d, 48000.0));
    const auto start = std::chrono::steady_clock::now();
    auto clock = [&] {
        return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()) + 1000u;
    };
    std::atomic<bool> stop{false};
    std::thread writer([&] {
        const auto x = signal(48000.0, 48000, 1);
        std::vector<float> l(512), r(512);
        for (long long k = 0; !stop; ++k) {
            const auto at = static_cast<size_t>(k * 512 % 47000);
            for (auto& f : fx) {
                std::copy_n(x.begin() + static_cast<std::ptrdiff_t>(at), 512, l.begin());
                r = l;
                f->on = k % 50 < 40;
                f->pressed = k % 70 < 35;
                f->process(l.data(), r.data(), 512, k * 512, screen.get(), clock(), 0);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    long long torn = 0, frames[6] = {};
    for (int k = 0; k < 300; ++k) {
        const auto d = static_cast<Device>(static_cast<std::uint32_t>(Device::chordHold) + static_cast<std::uint32_t>(k / 10 % 6));
        if (k % 10 == 0) screen->select(d);
        screen->read(clock(), [&](const LiveScreen::Frame& f) {
            torn += f.device != d;
            ++frames[k / 10 % 6];
            if (f.numSamples == 0) return;
            for (int p = 0; p < f.numPoints; ++p) {
                float in = 0.0f, own = 0.0f;
                for (int i = p * f.samplesPerPoint; i < (p + 1) * f.samplesPerPoint; ++i) {
                    in = std::max(in, std::abs(f.in[static_cast<size_t>(i)]));
                    own = std::max(own, std::abs(f.out[static_cast<size_t>(i)]));
                }
                torn += f.points[static_cast<size_t>(p)].inPeak != in || f.points[static_cast<size_t>(p)].ownPeak[0] != own;
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(12));
    }
    stop = true;
    writer.join();
    check(torn == 0, "POST-FX frames with inconsistent content: " + std::to_string(torn));
    check(*std::min_element(std::begin(frames), std::end(frames)) > 10, "POST-FX: a device without frames from two threads");
}

// ---- CPU ----------------------------------------------------------------------------------------
// Time of the audio thread per block, the reader left out. `mode`: 0 no screen, 1 no device open, 2 the device open.
double cost(Device d, int block, int mode) {
    const double sr = 48000.0;
    const int n = static_cast<int>(sr * 20);
    const auto src = signal(sr, n, 1);
    double best = 1.0e9;
    for (int repeat = 0; repeat < 7; ++repeat) {
        auto screen = std::make_unique<LiveScreen>();
        if (mode == 2) screen->select(d);
        Fx fx(d, sr);
        auto l = src, r = src;
        double total = 0.0;
        for (int at = 0; at < n; at += 4096) {
            const int end = std::min(at + 4096, n);
            const auto a = std::chrono::steady_clock::now();
            for (int i = at; i < end; i += block)
                fx.process(l.data() + i, r.data() + i, std::min(block, end - i), i, mode ? screen.get() : nullptr, 1000, 0);
            total += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
            screen->read(2000 - 900, [](const LiveScreen::Frame&) {});
        }
        best = std::min(best, total);
    }
    return best / 20.0 * 100.0;
}

void bench() {
    std::printf("CPU, %% of real time at 48 kHz stereo, best of 7 runs of 20 s\n");
    std::printf("%-11s %5s %9s %9s %9s %12s\n", "device", "block", "no screen", "closed", "open", "open - none");
    for (const Device d : kDevices)
        for (const int block : {64, 512}) {
            const double a = cost(d, block, 0), b = cost(d, block, 1), c = cost(d, block, 2);
            std::printf("%-11s %5d %9.4f %9.4f %9.4f %12.4f\n", name(d), block, a, b, c, c - a);
        }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--bench") {
        bench();
        return 0;
    }
    soundTest();
    peaksTest();
    gateTest();
    glitchTest();
    cloudTest();
    tremoloTest();
    tailTest();
    reverseTest();
    holdTest();
    freezeTest();
    decayTest();
    curveTest();
    freshnessTest();
    allocationTest();
    threadTest();
    postThreadTest();
    std::printf("%d checks, %d failed\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
