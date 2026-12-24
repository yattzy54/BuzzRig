// buzzrig_live_screen_test - 16-creative-live: the data of the live CREATIVE screens (LiveScreen) and the cores with its probe.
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
#include <vector>

#include "buzzrig/dsp/BitcrusherStage.h"
#include "buzzrig/dsp/GlitchCore.h"
#include "buzzrig/dsp/GrainCloudStage.h"
#include "buzzrig/dsp/LiveScreen.h"
#include "buzzrig/dsp/RadioLoFi.h"
#include "buzzrig/dsp/TranceGate.h"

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

// The five devices, tapped as the processor is to tap them (step 2 of the card). `screen` may be null.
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
    int split = 0;  // 1: Gate and Glitch are called in two parts, as at a tempo change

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
    }

    void process(float* l, float* r, int n, long long at, LiveScreen* screen = nullptr, std::uint32_t nowMs = 0, int latency = 0) {
        const bool live = screen != nullptr && screen->begin(device, l, r, n, sr, nowMs, latency, LiveScreen::kEffectOn);
        const int first = split != 0 && n > 1 ? n / 3 + 1 : n;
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
            } else {
                cloud.process(pl, pr, m, kp);
            }
        }
        if (live) {
            if (device == Device::grainCloud) screen->grains(cloud.core());
            screen->end(l, r);
        }
    }
};

constexpr Device kDevices[] = {Device::tranceGate, Device::glitch, Device::bitcrusher, Device::radio, Device::grainCloud};
const char* name(Device d) {
    static const char* n[] = {"none", "trancegate", "glitch", "bitcrusher", "radio", "graincloud"};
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
                        }
                        live.split = variant == 1;
                        plain.split = live.split;
                        for (int at = 0, k = 0; at < n; ++k) {
                            const int m = std::min(blockLength(block, k), n - at);
                            const auto now = static_cast<std::uint32_t>(1000.0 * at / sr) + 1000u;
                            // the screen goes on and off under sound, and another device is opened in between
                            if (k % 37 == 0) screen->select(d);
                            if (k % 37 == 19) screen->select(k % 2 ? Device::none : (d == Device::radio ? Device::glitch : Device::radio));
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

Run capture(Fx& fx, int n, int block, bool stereo, std::vector<float> l, std::vector<float> r) {
    Run run;
    run.inL = l;
    run.inR = stereo ? r : l;
    auto screen = std::make_unique<LiveScreen>();
    screen->select(fx.device);
    for (int at = 0, k = 0; at < n; ++k) {
        const int m = std::min(blockLength(block, k), n - at);
        const auto now = static_cast<std::uint32_t>(1000.0 * at / fx.sr) + 1000u;
        fx.process(l.data() + at, stereo ? r.data() + at : nullptr, m, at, screen.get(), now, 0);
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
                    const Run run = capture(fx, n, block, stereo, signal(sr, n, 1), signal(sr, n, 2));
                    long long expected = 0, wrong = 0;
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
                            wrong += f.points[static_cast<size_t>(k)].inPeak != in || f.points[static_cast<size_t>(k)].outPeak != out;
                        }
                        const bool samples = d == Device::bitcrusher || d == Device::radio;
                        wrong += f.numSamples != (samples ? f.numPoints * f.samplesPerPoint : 0);
                        for (int i = 0; i < f.numSamples; ++i) {
                            const auto s = static_cast<size_t>(pointStart(f, 0) + i);
                            wrong += f.in[static_cast<size_t>(i)] != run.inL[s] || f.out[static_cast<size_t>(i)] != run.outL[s];
                        }
                    }
                    const std::string what = std::string(name(d)) + " sr " + std::to_string(static_cast<int>(sr)) + " block " + std::to_string(block);
                    check(wrong == 0, "peaks / samples / continuity: " + what + " wrong " + std::to_string(wrong));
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
    curveTest();
    freshnessTest();
    allocationTest();
    threadTest();
    std::printf("%d checks, %d failed\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
