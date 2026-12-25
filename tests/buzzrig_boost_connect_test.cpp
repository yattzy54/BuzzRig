// buzzrig_boost_connect_test - v3 card 24-lead: BOOST (more level, gain and echoes for a solo) in the real processor.
//   buzzrig_boost_connect_test                          the rules
//   buzzrig_boost_connect_test --headroom g.wav ..      what the defaults do to every factory program on real guitars
//
// Acceptance, fixed before the first run:
//   * the 4 parameters stand together with hint 17, behind every parameter with a lower one and in front of every later one; off by default; while BOOST is off its three
//     knobs change no bit (P);
//   * law (L), 44.1/48/96 kHz, blocks 1/64/512/4096: Volume = the output without it times 10^(dB/20), 1e-6; Gain = the same rig with
//     GAIN turned up as far, to the bit, with the built-in amp and with NAM, and nothing more at 10; Delay over a Delay that is on = the
//     same rig with Mix turned up as far, 1e-5, with Ping-Pong on and off and with Duck; nothing at all from a Mix of 75 % on; over a
//     Delay that is off = the same rig with it on at that Mix, 1e-5; also with POST-FX off;
//   * on and off under a 197 Hz sine (C), built-in amps and NAM: largest sample step <= 1.1 x the largest of the steady renders before and
//     after; the level (one period windows) stays between the two steady ones within 0.5 dB, i.e. no dip and no bump, and 60 ms after the
//     press it has arrived within 0.1 dB; blocks do not change the sound, 1e-6;
//   * Off -> On -> Off (B), Delay on and off: 8 s later, still playing, within 1e-5 of an instance that was never boosted; BOOST pressed
//     60 times is the same as pressed once or not at all, 1e-5;
//   * echoes after BOOST off (T): those of the last note are those of an instance that stays boosted, 1e-5, and then they end: silence;
//   * BOOST off 4096 samples after the last note (24-boost-tails), 44.1/48/96 kHz, block 512, Delay on and off:
//     with the amp off nothing new reaches the Delays, and what is recorded there rings out as if BOOST had stayed on, 1e-5 (T4);
//     with the built-in amp still ringing BOOST no longer echoes that rest: the two differ by no more than 2 x its peak (echoes of
//     feedback 0.5 at most sum to twice their input) (T5), no sample step above 1.1 x the larger of the steady renders (T6), and
//     it ends, 1e-5 (T7);
//   * LIMIT holds its ceiling + 0.01 dB with BOOST at its maximum; a closed STUDIO GATE stays silent; tuner mute forgets the echoes (E);
//   * latency never changes, no operator new or delete in processBlock (everywhere);
//   * CC and automation do the same as the parameter, to the bit; a program and RIG A / B leave BOOST as it is and it never marks a
//     program as changed; save, open, save: the same bytes; an old project over a boosted instance: off, defaults (R).

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::TapeDelayPedal;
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
void operator delete(void* p) noexcept {
    if (g_armed && p != nullptr) g_allocs.fetch_add(1);
    std::free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
using Out = std::vector<float>; // left, right, left, ...
using Values = std::vector<std::pair<const char*, float>>;
constexpr std::array<const char*, 4> kFour{P::kBoostOn, P::kBoostLevel, P::kBoostGain, P::kBoostDelay};
juce::File g_temp;
bool g_latencyMoved = false;

float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
void set(BuzzRigProcessor& p, const Values& values) { for (const auto& [id, v] : values) set(p, id, v); }
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }
bool pump(BuzzRigProcessor& p, const std::function<bool()>& done, int timeoutMs = 20000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
    }
    return true;
}
Values operator+(Values a, const Values& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

using Signal = std::function<float(long long, double)>;
const Signal plucks = [](long long i, double sr) {
    const double t = static_cast<double>(i % 9000) / sr;
    return static_cast<float>(0.2 * std::exp(-t * 6.0) * (std::sin(690.0 * t) + 0.4 * std::sin(2070.0 * t)));
};
const Signal sine = [](long long i, double sr) { return 0.1f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 197.0 * static_cast<double>(i) / sr)); };

// A model with a memory and a bend: what comes out depends on how hard it is driven.
juce::File namFile() {
    const auto f = g_temp.getChildFile("bend.nam");
    if (!f.existsAsFile())
        f.replaceWithText("{\"version\":\"0.5.4\",\"metadata\":{\"loudness\":-12.0},\"architecture\":\"LSTM\","
                          "\"config\":{\"num_layers\":1,\"input_size\":1,\"hidden_size\":1},"
                          "\"weights\":[0,0,0,0,1,0,0,0, 2,-3,0,2, 0,0, 0.5,0.05],\"sample_rate\":48000}");
    return f;
}
// No cabinet: its convolution comes from a background thread, and nothing of BOOST depends on it. Quiet: the clipper at the end is straight.
const Values kBare{{P::kCabSecOn, 0.0f}, {P::kGateThresh, -96.0f}, {P::kOutputGain, -18.0f}, {P::kOdOn, 0.0f}};
const Values kDelayOn{{P::kDlyOn, 1.0f}, {P::kDlyTime, 180.0f}, {P::kDlyFb, 40.0f}, {P::kDlyMix, 20.0f}};

struct Rig {
    BuzzRigProcessor p;
    double sr;
    int block;
    Signal in = plucks;
    long long pos = 0;
    Out out;
    int latency = 0;
    std::function<void(Rig&)> before; // each block
    juce::MidiBuffer midi;

    Rig(const Values& values, double rate = 48000.0, int blockSize = 512, bool nam = false, bool mono = false) : sr(rate), block(blockSize) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        midi.ensureSize(256);
        set(p, kBare);
        set(p, P::kAmpUseNam, 0.0f);
        if (nam) {
            bool done = false;
            const int channel = static_cast<int>(get(p, P::kAmpChannel));
            p.loadNamFileAsync(channel, namFile(), "bend", 0, 0, "amp", [&](const juce::String& e) { done = true; if (e.isNotEmpty()) check(false, "the model loads", e); });
            pump(p, [&] { return done; });
            set(p, P::kAmpUseNam, 1.0f);
        }
        set(p, values);
        p.performHousekeeping();
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        latency = p.getLatencySamples();
    }
    void run(long long total) {
        const int channels = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(channels, block);
        for (long long done = 0; done < total;) {
            const int n = static_cast<int>(std::min<long long>(block, total - done));
            buf.setSize(channels, n, false, false, true);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < channels; ++c) buf.setSample(c, i, in(pos + i, sr));
            if (before) before(*this);
            g_armed = true;
            p.processBlock(buf, midi);
            g_armed = false;
            midi.clear();
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c) out.push_back(buf.getSample(std::min(c, channels - 1), i));
            pos += n;
            done += n;
        }
        p.performHousekeeping();
        g_latencyMoved = g_latencyMoved || p.getLatencySamples() != latency;
    }
    void boost(bool on) { set(p, P::kBoostOn, on ? 1.0f : 0.0f); }
};
Values boosted(float level, float gain, float delay, bool on = true) {
    return {{P::kBoostOn, on ? 1.0f : 0.0f}, {P::kBoostLevel, level}, {P::kBoostGain, gain}, {P::kBoostDelay, delay}};
}
Out render(const Values& v, double sr = 48000.0, int block = 512, long long total = 48000, bool nam = false, bool mono = false, const Signal& in = plucks) {
    Rig r(v, sr, block, nam, mono);
    r.in = in;
    r.run(total);
    return r.out;
}
double maxDiff(const Out& a, const Out& b, size_t from = 0, double scale = 1.0) {
    if (a.size() != b.size()) return 1.0e9;
    double d = 0.0;
    for (size_t i = from; i < a.size(); ++i) d = std::max(d, std::abs(static_cast<double>(a[i]) - scale * b[i]));
    return d;
}
double peak(const Out& v, size_t from = 0) {
    double m = 0.0;
    for (size_t i = from; i < v.size(); ++i) m = std::max(m, std::abs(static_cast<double>(v[i])));
    return m;
}
double maxStep(const Out& v, size_t from) {
    double m = 0.0;
    for (size_t i = std::max<size_t>(from, 2); i < v.size(); ++i) m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 2]));
    return m;
}
juce::String num(double v) { return juce::String(v, 9); }

// ---------------- P
void parameters() {
    BuzzRigProcessor p;
    const auto& all = p.getParameters();
    int first = 0, highest = 0, lowestAfter = 1000;
    while (first < all.size() && dynamic_cast<juce::RangedAudioParameter*>(all[first])->getParameterID() != kFour[0]) ++first;
    bool good = first + 4 <= all.size();
    for (int i = 0; i < all.size(); ++i) {
        const auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        if (i < first) highest = std::max(highest, prm->getVersionHint());
        else if (i >= first + 4) lowestAfter = std::min(lowestAfter, prm->getVersionHint());
        else good = good && prm->getParameterID() == kFour[static_cast<size_t>(i - first)] && prm->getVersionHint() == 17;
    }
    check(good && highest < 17 && lowestAfter > 17, "P1 the four parameters together, hint 17 behind lower ones and in front of later ones",
          juce::String(highest) + " " + juce::String(lowestAfter));
    check(get(p, P::kBoostOn) == 0.0f, "P2 off by default", juce::String(get(p, P::kBoostLevel)) + " dB, " + juce::String(get(p, P::kBoostGain)) + ", " + juce::String(get(p, P::kBoostDelay)) + " %");
    for (const bool delay : {false, true}) {
        const auto base = delay ? kDelayOn : Values{};
        check(render(base) == render(base + boosted(12.0f, 5.0f, 100.0f, false)), juce::String("P3 switched off, its knobs change no bit, Delay ") + (delay ? "on" : "off"));
    }
}

// ---------------- L
void law() {
    const std::array<std::pair<double, int>, 7> grid{{{44100.0, 512}, {48000.0, 64}, {48000.0, 512}, {48000.0, 4096}, {96000.0, 64}, {96000.0, 512}, {48000.0, 1}}};
    double volume = 0.0, over = 0.0, own = 0.0, noPostFx = 0.0;
    bool gain = true, atTen = true, full = true;
    for (const auto& [sr, block] : grid) {
        const long long total = block == 1 ? 24000 : static_cast<long long>(sr);
        for (const bool mono : {false, true}) {
            if (mono && block != 512) continue;
            const auto go = [&, rate = sr, size = block](const Values& v, bool nam = false) { return render(v, rate, size, total, nam, mono); };
            const auto plain = go({});
            if (peak(plain) < 0.001) check(false, "the rig sounds");
            volume = std::max(volume, maxDiff(go(boosted(6.0f, 0.0f, 0.0f)), plain, 0, std::pow(10.0, 0.3)));
            for (const float channel : {0.0f, 1.0f, 2.0f, 3.0f}) {
                if (block == 1 && channel > 0.0f) continue;
                const Values amp{{P::kAmpChannel, channel}, {P::kAmpGain, 5.0f}};
                for (const bool nam : {false, true}) {
                    const auto less = go(amp, nam), more = go(amp + Values{{P::kAmpGain, 7.0f}}, nam), with = go(amp + boosted(0.0f, 2.0f, 0.0f), nam);
                    gain = gain && with == more && with != less;
                    const Values ten = amp + Values{{P::kAmpGain, 10.0f}}, nine = amp + Values{{P::kAmpGain, 9.0f}};
                    atTen = atTen && go(ten + boosted(0.0f, 5.0f, 0.0f), nam) == go(ten, nam) && go(nine + boosted(0.0f, 5.0f, 0.0f), nam) == go(ten, nam);
                }
            }
            for (const Values& extra : {Values{}, Values{{P::kDlyPingPong, 0.0f}}, Values{{P::kDlyDuck, 60.0f}}}) {
                const auto base = kDelayOn + extra;
                over = std::max(over, maxDiff(go(base + boosted(0.0f, 0.0f, 30.0f)), go(base + Values{{P::kDlyMix, 50.0f}})));
                for (const float mix : {75.0f, 100.0f}) full = full && go(base + Values{{P::kDlyMix, mix}} + boosted(0.0f, 0.0f, 100.0f)) == go(base + Values{{P::kDlyMix, mix}});
                const auto alone = go(base + Values{{P::kDlyMix, 30.0f}});
                own = std::max(own, maxDiff(go(base + Values{{P::kDlyOn, 0.0f}} + boosted(0.0f, 0.0f, 30.0f)), alone));
                noPostFx = std::max(noPostFx, maxDiff(go(base + Values{{P::kPostFxSecOn, 0.0f}} + boosted(0.0f, 0.0f, 30.0f)), alone));
            }
        }
    }
    check(volume <= 1.0e-6, "L1 Volume: the sound without it, louder by so many dB", num(volume));
    check(gain, "L2 Gain: the bits of the same rig with GAIN so much higher, four amps and NAM");
    check(atTen, "L3 and never more than GAIN 10");
    check(over <= 1.0e-5, "L4 Delay over a Delay that is on: the same as more Mix, also Ping-Pong off and Duck", num(over));
    check(full, "L5 a Mix of 75 or 100 %: nothing is added, not a bit");
    check(own <= 1.0e-5, "L6 Delay is off: sounds as if it were on at this Mix", num(own));
    check(noPostFx <= 1.0e-5, "L7 the same with POST-FX off", num(noPostFx));
    { // pressed while the Delay has been running: the tapes of the two wobble together, or their echoes would beat
        Rig r(kDelayOn + boosted(0.0f, 0.0f, 30.0f, false));
        r.run(76800);
        r.boost(true);
        r.run(480000 - r.pos);
        const double d = maxDiff(r.out, render(kDelayOn + Values{{P::kDlyMix, 50.0f}}, 48000.0, 512, 480000), 2 * 384000);
        check(d <= 1.0e-5, "L8 L4 also when pressed later: 6 s on, the same as more Mix", num(d));
    }
}

// ---------------- C
std::vector<double> levels(const Out& v, size_t from, double sr) { // RMS of two periods of 197 Hz, both sides, dB
    std::vector<double> out;
    const auto n = 2 * static_cast<size_t>(std::lround(2.0 * sr / 197.0));
    for (size_t i = from; i + n <= v.size(); i += n / 4 / 2 * 2) {
        double e = 0.0;
        for (size_t k = 0; k < n; ++k) e += static_cast<double>(v[i + k]) * v[i + k];
        out.push_back(10.0 * std::log10(e / static_cast<double>(n) + 1.0e-30));
    }
    return out;
}
void changes() {
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const int block : {64, 512}) {
            double click = 0.0, outside = 0.0, late = 0.0;
            juce::String where, whereLevel;
            for (int amp = 0; amp < 5; ++amp) // four built-in ones and NAM
                for (const bool delay : {false, true})
                    for (const bool echo : {false, true}) {
                        std::array<Out, 2> still; // steadily off, steadily on
                        for (const bool to : {true, false}) {
                            const auto name = juce::String(amp) + (delay ? " delay" : "") + (echo ? " echo" : "") + (to ? " on" : " off");
                            const auto base = (delay ? kDelayOn : Values{}) + Values{{P::kAmpChannel, static_cast<float>(amp % 4)}, {P::kAmpGain, 4.0f}} + boosted(6.0f, 3.0f, echo ? 40.0f : 0.0f);
                            const long long at = static_cast<long long>(1.2 * sr) / 512 * 512, total = 2 * at;
                            auto go = [&](bool first, bool then) {
                                Rig r(base + Values{{P::kBoostOn, first ? 1.0f : 0.0f}}, sr, block, amp == 4);
                                r.in = sine;
                                r.run(at);
                                if (first != then) r.boost(then);
                                r.run(total - at);
                                return r.out;
                            };
                            if (to) still = {go(false, false), go(true, true)};
                            const auto &from = still[!to], &steady = still[to];
                            const auto y = go(!to, to);
                            const auto settled = static_cast<size_t>(at);
                            const double limit = std::max(maxStep(from, settled), maxStep(steady, settled));
                            if (const double s = maxStep(y, settled) / limit; s > click) { click = s; where = name; }
                            if (echo || delay) continue; // echoes of a sine meet the sine: its level says nothing about the press
                            const auto a = levels(from, settled * 2 - 2048, sr), b = levels(steady, settled * 2 - 2048, sr), l = levels(y, settled * 2 - 2048, sr);
                            const auto arrived = static_cast<size_t>((2048 + 2 * 0.060 * sr) / static_cast<double>(2 * std::lround(2.0 * sr / 197.0) / 4 / 2 * 2)) + 1;
                            for (size_t i = 0; i < l.size(); ++i) {
                                const double e = std::max(std::min(a[i], b[i]) - l[i], l[i] - std::max(a[i], b[i]));
                                if (e > outside) { outside = e; whereLevel = name; }
                                if (i >= arrived) late = std::max(late, std::abs(l[i] - b[i]));
                            }
                        }
                    }
            const auto tag = ", " + juce::String(sr / 1000.0, 1) + " kHz, block " + juce::String(block);
            check(click <= 1.1, "C1 40 presses under a sine, five amps, Delay on and off: no click" + tag, juce::String(click, 4) + " " + where);
            check(outside <= 0.5, "C2 the level goes from one to the other, no dip and no bump" + tag, juce::String(outside, 3) + " dB " + whereLevel);
            check(late <= 0.1, "C3 and is there 60 ms later" + tag, juce::String(late, 4) + " dB");
        }
    std::vector<Out> outs;
    for (const int block : {1, 64, 512, 4096}) { // pressed at the same samples
        Rig r(kDelayOn + boosted(6.0f, 3.0f, 40.0f, false), 48000.0, block);
        for (const bool on : {false, true, false, true}) {
            r.boost(on);
            r.run(16384);
        }
        outs.push_back(r.out);
    }
    double d = 0.0;
    for (const auto& o : outs) d = std::max(d, maxDiff(o, outs[2]));
    check(d <= 1.0e-6, "C4 blocks 1, 64, 512 and 4096: the same sound", num(d));
}

// ---------------- B, T
void back() {
    for (const bool nam : {false, true})
        for (const bool delay : {false, true}) {
            const auto base = (delay ? kDelayOn : Values{}) + boosted(6.0f, 3.0f, 60.0f, false);
            const auto name = juce::String(nam ? ", NAM" : ", built-in amp") + (delay ? ", Delay on" : ", Delay off");
            const auto never = render(base, 48000.0, 512, 48000 * 12, nam);
            Rig r(base, 48000.0, 512, nam);
            r.run(48000);
            r.boost(true);
            r.run(48000 * 2);
            const bool differs = maxDiff(r.out, Out(never.begin(), never.begin() + static_cast<std::ptrdiff_t>(r.out.size()))) > 0.001;
            r.boost(false);
            r.run(48000 * 9);
            const double d = maxDiff(r.out, never, 2 * 48000 * 11);
            check(differs && d <= 1.0e-5, "B1 off, on, off: the sound is back" + name, num(d));

            const auto often = [&](bool last) {
                Rig q(base, 48000.0, 512, nam);
                juce::Random random(7);
                for (int i = 0; i < 60; ++i) {
                    q.boost(i % 2 == 0);
                    q.run(512 * (1 + random.nextInt(6))); // faster than the fades, too
                }
                q.boost(last);
                q.run(48000 * 12 - q.pos);
                return q.out;
            };
            const double off = maxDiff(often(false), never, 2 * 48000 * 11);
            const double on = maxDiff(often(true), render(base + Values{{P::kBoostOn, 1.0f}}, 48000.0, 512, 48000 * 12, nam), 2 * 48000 * 11);
            check(off <= 1.0e-5 && on <= 1.0e-5, "B2 pressed 60 times: nothing piles up" + name, num(off) + " off, " + num(on) + " on");
        }
}
void tails() {
    for (const bool delay : {false, true})
        for (const double sr : {44100.0, 48000.0, 96000.0}) {
            const auto base = (delay ? kDelayOn : Values{{P::kDlyTime, 180.0f}, {P::kDlyFb, 90.0f}}) + boosted(0.0f, 0.0f, 50.0f);
            const long long stop = static_cast<long long>(sr) / 512 * 512, total = 12 * stop;
            Out got[2];
            for (const bool keeps : {false, true}) {
                Rig r(base, sr, 512);
                r.in = [&](long long i, double rate) { return i < stop ? plucks(i, rate) : 0.0f; };
                r.run(stop + static_cast<long long>(sr) / 10); // the built-in amp has finished ringing by then
                r.boost(keeps);
                r.run(total - r.pos);
                got[keeps] = r.out;
            }
            const auto from = 2 * static_cast<size_t>(stop + static_cast<long long>(sr) / 10);
            const double echo = [&] { Out first(got[0].begin() + static_cast<std::ptrdiff_t>(from), got[0].begin() + static_cast<std::ptrdiff_t>(from + static_cast<size_t>(sr))); return peak(first); }();
            const double d = maxDiff(got[0], got[1], from), end = peak(got[0], 2 * static_cast<size_t>(11 * stop));
            const auto tag = juce::String(delay ? ", Delay on" : ", Delay off") + ", " + juce::String(sr / 1000.0, 1) + " kHz";
            check(echo > 0.001 && d <= 1.0e-5, "T1 the last echoes ring out as if BOOST had stayed on" + tag, "echo " + juce::String(echo, 4) + ", " + num(d));
            check(end <= 1.0e-5, "T2 and end" + tag, num(end));
        }
    // 24-boost-tails: BOOST goes off 4096 samples after the last note, while the amp still rings
    for (const bool delay : {false, true})
        for (const double sr : {44100.0, 48000.0, 96000.0}) {
            const auto delays = delay ? kDelayOn : Values{{P::kDlyTime, 180.0f}, {P::kDlyFb, 90.0f}};
            const long long stop = static_cast<long long>(sr) / 512 * 512, at = stop + 4096, total = 12 * stop;
            const auto from = 2 * static_cast<size_t>(at), window = from + 2 * static_cast<size_t>(sr / 5);
            const auto run = [&](const Values& values, int release) { // release: 0 never pressed, 1 let go at `at`, 2 held
                Rig r(values + Values{{P::kBoostOn, release == 0 ? 0.0f : 1.0f}}, sr, 512);
                r.in = [stop](long long i, double rate) { return i < stop ? plucks(i, rate) : 0.0f; };
                r.run(at);
                if (release == 1) r.boost(false);
                r.run(total - r.pos);
                return r.out;
            };
            const auto tag = juce::String(delay ? ", Delay on" : ", Delay off") + ", " + juce::String(sr / 1000.0, 1) + " kHz";
            { // nothing new for the Delays: what they hold already
                const auto base = delays + boosted(6.0f, 3.0f, 50.0f, false) + Values{{P::kAmpSecOn, 0.0f}};
                const auto drop = run(base, 1), keep = run(base, 2);
                const double echo = peak(Out(drop.begin() + static_cast<std::ptrdiff_t>(from), drop.begin() + static_cast<std::ptrdiff_t>(from + 2 * static_cast<size_t>(sr / 2)))), d = maxDiff(drop, keep, from);
                check(echo > 0.001 && d <= 1.0e-5, "T4 recorded echoes do not change when BOOST goes off" + tag, "echo " + juce::String(echo, 4) + ", " + num(d));
            }
            { // the rest of the amp, measured in front of the Delays: the same rig without any
                const auto base = delays + boosted(0.0f, 0.0f, 50.0f, false);
                const double rest = peak(run(boosted(0.0f, 0.0f, 0.0f, false), 2), from);
                const double d = maxDiff(run(base, 1), run(base, 2), from);
                check(d <= 2.0 * rest, "T5 BOOST off under the ringing amp: only that rest is not echoed" + tag, "rest " + num(rest) + ", " + num(d));
            }
            { // the same with Volume and Gain
                const auto base = delays + boosted(6.0f, 3.0f, 50.0f, false);
                const auto drop = run(base, 1), keep = run(base, 2), never = run(base, 0);
                const auto step = [&](const Out& v) {
                    double m = 0.0;
                    for (size_t i = from; i < window; ++i) m = std::max(m, static_cast<double>(std::abs(v[i] - v[i - 2])));
                    return m;
                };
                const double ratio = step(drop) / std::max(step(keep), step(never));
                check(ratio <= 1.1, "T6 no click when it goes off under the ringing amp" + tag, juce::String(ratio, 4));
                const double end = peak(drop, 2 * static_cast<size_t>(11 * stop));
                check(end <= 1.0e-5, "T7 and it ends" + tag, num(end));
            }
        }
    // Volume does not reach back: what rings in the Delay of the player keeps its level
    const auto ring = [](bool press) {
        Rig r(kDelayOn + boosted(12.0f, 0.0f, 0.0f));
        r.in = [](long long i, double rate) { return i < 24000 ? plucks(i, rate) : 0.0f; };
        r.run(24064);
        r.run(8192);
        if (press) r.boost(false);
        r.run(24000);
        return r.out;
    };
    const double d = maxDiff(ring(true), ring(false), 2 * 32256);
    check(d <= 1.0e-5, "T3 BOOST off: the echoes of the solo do not jump down", num(d));
}

// ---------------- E
void edges() {
    double over = -200.0;
    for (const float ceiling : {-1.0f, -6.0f, -12.0f}) {
        Rig r(kDelayOn + boosted(12.0f, 5.0f, 100.0f) + Values{{P::kOutputGain, 12.0f}, {P::kLimOn, 1.0f}, {P::kLimCeiling, ceiling}});
        r.run(4096);
        r.boost(false);
        r.run(20480);
        r.boost(true);
        r.run(48000);
        over = std::max(over, 20.0 * std::log10(peak(r.out, 4096)) - ceiling);
    }
    check(over <= 0.01, "E1 LIMIT keeps its ceiling, BOOST at its maximum and pressed under sound", juce::String(over, 5) + " dB over");
    {
        // open for the first half second, then the guitar only hums, far below the threshold
        const Values gate{{P::kKgOn, 1.0f}, {P::kKgThresh, -30.0f}, {P::kKgRange, -90.0f}, {P::kKgRelease, 20.0f}, {P::kKgHold, 0.0f}};
        const Signal hum = [](long long i, double rate) { return (i < 24000 ? 1.0f : 0.005f) * sine(i, rate); };
        const auto shut = 2 * static_cast<size_t>(44 * 1024);
        const auto quiet = render(gate, 48000.0, 512, 96000, false, false, hum), loud = render(gate + boosted(12.0f, 5.0f, 0.0f), 48000.0, 512, 96000, false, false, hum);
        check(peak(quiet, 0) > 0.01 && 20.0 * std::log10(peak(loud, shut) + 1e-12) <= -80.0, "E2 a closed STUDIO GATE is closed for BOOST as well",
              juce::String(20.0 * std::log10(peak(quiet, shut) + 1e-12), 1) + " dBFS, with BOOST " + juce::String(20.0 * std::log10(peak(loud, shut) + 1e-12), 1));
    }
    {
        Rig r(boosted(6.0f, 2.0f, 60.0f) + Values{{P::kDlyTime, 400.0f}});
        r.in = [](long long i, double rate) { return i < 24000 ? plucks(i, rate) : 0.0f; };
        r.run(24064);
        set(r.p, P::kTunerMute, 1.0f);
        r.run(4096);
        set(r.p, P::kTunerMute, 0.0f);
        r.run(48000);
        check(peak(r.out, 2 * 24576) <= 1.0e-5, "E3 the tuner mute forgets the echoes, as those of the Delay", num(peak(r.out, 2 * 24576)));
    }
    { // blocks longer than prepared for
        const auto base = kDelayOn + boosted(6.0f, 2.0f, 40.0f);
        Rig r(base, 48000.0, 64);
        r.block = 1500;
        r.run(48000);
        const double d = maxDiff(r.out, render(base, 48000.0, 1500));
        check(d <= 1.0e-5, "E4 blocks longer than announced", num(d));
    }
}

// ---------------- R
void state() {
    { // a pedal through MIDI Learn against the parameter, and the parameter as the host writes it
        const auto base = kDelayOn + boosted(6.0f, 2.0f, 40.0f, false);
        const auto press = [](long long pos) { return pos == 8192 || pos == 24576 || pos == 32768; };
        Rig byHand(base), byFoot(base), byHost(base);
        byFoot.p.getMidiLearn().set(64, P::kBoostOn);
        bool on = false, foot = false, host = false;
        byHand.before = [&](Rig& r) { if (press(r.pos)) r.boost(on = !on); };
        byFoot.before = [&](Rig& r) { if (press(r.pos)) { foot = !foot; r.midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, foot ? 127 : 0), 0); } };
        byHost.before = [&](Rig& r) { if (press(r.pos)) { // as the wrappers of JUCE do it
            host = !host;
            auto* prm = r.p.getAPVTS().getParameter(P::kBoostOn);
            prm->setValue(host ? 1.0f : 0.0f);
            prm->sendValueChangedMessageToListeners(host ? 1.0f : 0.0f);
        } };
        for (auto* r : {&byHand, &byFoot, &byHost}) r->run(49152);
        check(byFoot.out == byHand.out, "R1 a learned pedal does the same, in the same block");
        check(byHost.out == byHand.out, "R2 automation does the same");
        check(get(byFoot.p, P::kBoostOn) == 1.0f, "R3 and the host sees where the pedal has put it");
    }
    {
        BuzzRigProcessor p;
        p.setCurrentProgram(6);
        set(p, boosted(4.5f, 2.5f, 35.0f));
        const auto is = [&](BuzzRigProcessor& q) { return get(q, P::kBoostOn) == 1.0f && std::abs(get(q, P::kBoostLevel) - 4.5f) < 1e-4f && std::abs(get(q, P::kBoostGain) - 2.5f) < 1e-4f && std::abs(get(q, P::kBoostDelay) - 35.0f) < 1e-4f; };
        check(p.getProgramStatus().index == 6 && !p.getProgramStatus().modified, "R4 BOOST does not mark the program as changed");
        const float gain = get(p, P::kAmpGain), mix = get(p, P::kDlyMix), out = get(p, P::kOutputGain);
        bool kept = true;
        for (int i = 0; i < p.getNumPrograms(); ++i) {
            p.setCurrentProgram(i);
            kept = kept && is(p) && !p.getProgramStatus().modified;
        }
        check(kept, "R5 no program touches it");
        p.setCurrentProgram(6);
        check(get(p, P::kAmpGain) == gain && get(p, P::kDlyMix) == mix && get(p, P::kOutputGain) == out, "R6 the knobs of the player stay where they are");
        p.selectAbSide(1); // a copy of A
        set(p, P::kAmpGain, 3.0f);
        set(p, P::kBoostOn, 0.0f);
        p.selectAbSide(0);
        pump(p, [&] { return !p.getAbStatus().busy; });
        check(p.getAbStatus().active == 0 && get(p, P::kBoostOn) == 0.0f && std::abs(get(p, P::kAmpGain) - gain) < 1e-5f, "R7 a switch of the side leaves BOOST as the foot left it: off");
        set(p, P::kBoostOn, 1.0f);
        p.selectAbSide(1);
        pump(p, [&] { return !p.getAbStatus().busy; });
        check(p.getAbStatus().active == 1 && is(p), "R8 and on");
        const auto saved = stateOf(p);
        BuzzRigProcessor q;
        load(q, saved);
        pump(q, [&] { return !q.getAbStatus().busy; });
        check(stateOf(q) == saved && is(q), "R9 save, open, save: the same bytes");

        BuzzRigProcessor fresh;
        const auto plain = stateOf(fresh);
        auto old = juce::AudioProcessor::getXmlFromBinary(plain.getData(), static_cast<int>(plain.getSize()));
        int removed = 0;
        for (const char* id : kFour)
            if (auto* e = old->getChildByAttribute("id", id)) { old->removeChildElement(e, true); ++removed; }
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary(*old, m);
        load(q, m);
        BuzzRigProcessor other; // the same project in an instance that knows nothing of BOOST (what is missing is added at the end of the list)
        load(other, m);
        check(removed == 4 && stateOf(q) == stateOf(other) && get(q, P::kBoostOn) == 0.0f && get(q, P::kBoostLevel) == get(fresh, P::kBoostLevel)
                  && get(q, P::kBoostGain) == get(fresh, P::kBoostGain) && get(q, P::kBoostDelay) == get(fresh, P::kBoostDelay), "R10 an old project over a boosted instance: BOOST off, defaults", juce::String(removed));

    }
    { // a program and a side chosen under sound with BOOST on: as in an instance opened with it
        Rig r(boosted(6.0f, 2.0f, 40.0f));
        r.run(24064);
        r.p.setCurrentProgram(1);
        set(r.p, kBare);
        r.run(48128);
        set(r.p, P::kBoostOn, 0.0f);
        r.run(48128);
        check(peak(r.out, 2 * 60000) > 0.001 && std::isfinite(peak(r.out)), "R11 a program under sound with BOOST on plays on");
    }
}

// ---------------- the end of the echoes clears two lines of 5 s: how long is that block?
void cost() {
    for (const double sr : {48000.0, 96000.0}) for (const bool on : {false, true}) {
        Rig r(boosted(6.0f, 2.0f, 40.0f, on) + Values{{P::kDlyTime, 60.0f}}, sr, 64);
        r.in = [&](long long i, double rate) { return i < static_cast<long long>(rate) ? plucks(i, rate) : 0.0f; };
        double usual = 0.0, worst = 0.0;
        juce::AudioBuffer<float> buf(2, 64);
        std::vector<double> us;
        for (int b = 0; b < static_cast<int>(4 * sr) / 64; ++b) {
            for (int i = 0; i < 64; ++i)
                for (int c = 0; c < 2; ++c) buf.setSample(c, i, r.in(r.pos + i, sr));
            if (on && b == static_cast<int>(sr) / 64) r.boost(false);
            const auto t = std::chrono::steady_clock::now();
            r.p.processBlock(buf, r.midi);
            us.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count());
            r.pos += 64;
        }
        std::sort(us.begin(), us.end());
        usual = us[us.size() / 2];
        worst = us.back();
        std::cout << "INFO  " << sr / 1000.0 << " kHz, block 64 (" << 64.0e6 / sr << " us), BOOST " << (on ? "on, off, echoes end" : "never on") << ": median " << usual << " us, slowest " << worst << " us\n";
    }
}

// ---------------- --headroom: loudness and sample peak of the programs with BOOST at its defaults
bool readWav(const juce::File& f, juce::AudioBuffer<float>& b, double& sr) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> r(wav.createReaderFor(new juce::FileInputStream(f), true));
    if (r == nullptr) return false;
    sr = r->sampleRate;
    b.setSize(2, static_cast<int>(std::min<juce::int64>(r->lengthInSamples, static_cast<juce::int64>(30.0 * sr))));
    r->read(&b, 0, b.getNumSamples(), 0, true, true);
    return true;
}
double rmsDb(const Out& v) {
    double e = 0.0;
    for (float x : v) e += static_cast<double>(x) * x;
    return 10.0 * std::log10(e / static_cast<double>(v.size()) + 1e-30);
}
void headroom(const juce::File& file) {
    juce::AudioBuffer<float> di;
    double sr = 0.0;
    if (!readWav(file, di, sr)) { check(false, "read " + file.getFileName()); return; }
    std::cout << file.getFileName() << "  program: RMS dBFS / peak dBFS off -> on\n";
    for (int program = 0; program < 18; ++program) {
        Out got[2];
        for (const bool on : {false, true}) {
            BuzzRigProcessor p;
            p.setCurrentProgram(program);
            set(p, P::kBoostOn, on ? 1.0f : 0.0f);
            pump(p, [&] { return !p.isCabIrLoadPending(0) && !p.isCabIrLoadPending(1); });
            p.setRateAndBufferSizeDetails(sr, 512);
            p.prepareToPlay(sr, 512);
            juce::MidiBuffer none;
            juce::AudioBuffer<float> buf(2, 512);
            for (int at = 0; at + 512 <= di.getNumSamples(); at += 512) {
                for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, di, c, at, 512);
                p.processBlock(buf, none);
                for (int i = 0; i < 512; ++i)
                    for (int c = 0; c < 2; ++c) got[on].push_back(buf.getSample(c, i));
            }
        }
        const auto db = [](double x) { return juce::String(20.0 * std::log10(x + 1e-12), 1); };
        std::cout << "  " << program << "  " << juce::String(rmsDb(got[0]), 1) << " / " << db(peak(got[0])) << "  ->  " << juce::String(rmsDb(got[1]), 1) << " / " << db(peak(got[1]))
                  << "   +" << juce::String(rmsDb(got[1]) - rmsDb(got[0]), 1) << " dB\n";
    }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    g_temp = juce::File::createTempFile("boost");
    g_temp.createDirectory();
    if (argc > 2 && juce::String(argv[1]) == "--headroom") {
        for (int i = 2; i < argc; ++i) headroom(juce::File::getCurrentWorkingDirectory().getChildFile(argv[i]));
        g_temp.deleteRecursively();
        return g_fail != 0;
    }
    const juce::String only = argc > 1 ? argv[1] : ""; // letters of the groups to run, for work on one of them
    const std::pair<char, void (*)()> groups[] = {{'P', parameters}, {'L', law}, {'C', changes}, {'B', back}, {'T', tails}, {'E', edges}, {'R', state}, {'I', cost}};
    for (const auto& [letter, run] : groups)
        if (only.isEmpty() || only.containsChar(static_cast<juce::juce_wchar>(letter))) run();
    check(!g_latencyMoved, "Z1 the latency has never changed");
    check(g_allocs.load() == 0, "Z2 no operator new or delete in processBlock", juce::String(g_allocs.load()));
    g_temp.deleteRecursively();
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail != 0;
}
