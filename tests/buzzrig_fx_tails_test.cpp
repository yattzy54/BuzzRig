// buzzrig_fx_tails_test — v3 card 13-fx-tails: the tail after OFF of Delay, Reverse Delay, Reverb and Shimmer (cores, no host).
// Bounds written down before the first run:
//   * the tail after OFF = that of the effect left on, whose input closes in the same ramp and stays silent: <= 1e-6 (-120 dBFS),
//     whatever is played after OFF; the same for ON again while it rings; what is dropped at its end is below tail::kSilence;
//   * OFF and ON at any moment: no sample step above 1.25 x (the largest of the effect left on + that of the dry sound);
//   * nothing above -80 dBFS later than tail::kMaxSeconds after OFF, and not run any more 3 s after that, at any setting;
//   * once it is over the buffer is not touched, and ON starts empty;
//   * the default law is the old one: 10 or 15 ms after OFF the buffer is not touched;
//   * no operator new while processing.
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/ReverbEngine.h"
#include "buzzrig/dsp/ReverseDelay.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <vector>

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
using namespace buzzrig;
using Buf = juce::AudioBuffer<float>;
constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
double toDb(double v) { return 20.0 * std::log10(v + 1.0e-12); }
juce::String dbText(double v) { return juce::String(toDb(v), 1) + " dBFS"; }

struct Set { // what is not named here stays at a value of the middle
    bool on = true, freeze = false, pingPong = false;
    float time = 0.4f, feedback = 0.5f, mix = 0.75f, duck = 0.0f; // time: s of the Delays; decay 0..1 of the Reverbs is `feedback`
    int mode = 0;
};
struct Fx {
    virtual ~Fx() = default;
    virtual void prepare(double sr) = 0;
    virtual void reset() = 0;
    virtual void law(TailLaw) = 0;
    virtual bool ringing() const = 0;
    virtual void process(Buf&, const Set&) = 0;
    bool sendAfterStep = true; // the input takes the ramp after its step of this sample, or before it
    double fadeMs = 10.0;
};
struct DelayFx : Fx {
    TapeDelayPedal core;
    DelayFx() { sendAfterStep = false; }
    void prepare(double sr) override { core.prepare(sr); }
    void reset() override { core.reset(); }
    void law(TailLaw l) override { core.setTailLaw(l); }
    bool ringing() const override { return core.isRinging(); }
    void process(Buf& b, const Set& s) override { core.process(b, s.on, s.time * 1000.0f, s.feedback, 0.6f, 0.3f, s.mix, s.pingPong, s.duck); }
};
struct ReverseFx : Fx {
    ReverseDelay core;
    ReverseFx() { fadeMs = 15.0; }
    void prepare(double sr) override { core.prepare(sr); }
    void reset() override { core.reset(); }
    void law(TailLaw l) override { core.setTailLaw(l); }
    bool ringing() const override { return core.isRinging(); }
    void process(Buf& b, const Set& s) override {
        ReverseDelay::Params p;
        p.on = s.on; p.timeMs = s.time * 1000.0f; p.feedback = s.feedback * 100.0f; p.mix = s.mix * 100.0f;
        core.process(b.getWritePointer(0), b.getNumChannels() > 1 ? b.getWritePointer(1) : nullptr, b.getNumSamples(), p);
    }
};
struct ReverbFx : Fx {
    FdnShimmerReverb core;
    void prepare(double sr) override { core.prepare(sr, 1024); }
    void reset() override { core.reset(); }
    void law(TailLaw l) override { core.setTailLaw(l); }
    bool ringing() const override { return core.isRinging(); }
    void process(Buf& b, const Set& s) override {
        core.process(b, s.on, s.feedback, s.mix, 0.35f, false, 80.0f, 9000.0f, static_cast<FdnShimmerReverb::Mode>(s.mode), s.duck);
    }
};
struct ShimmerFx : ReverbFx {
    void process(Buf& b, const Set& s) override {
        core.process(b, s.on, s.feedback, s.mix, 0.0f, false, 40.0f, 6500.0f, FdnShimmerReverb::Mode::Shimmer, s.duck, 2.0f, s.freeze);
    }
};
struct Kind {
    const char* name;
    std::function<std::unique_ptr<Fx>()> make;
    Set set;
};
template <typename T> std::unique_ptr<Fx> make() { return std::make_unique<T>(); }
const std::vector<Kind>& kinds() {
    static const std::vector<Kind> k = [] {
        std::vector<Kind> v{{"Delay", make<DelayFx>, {}}, {"Delay, Ping-Pong", make<DelayFx>, {}}, {"Reverse Delay", make<ReverseFx>, {}}};
        v[1].set.pingPong = true;
        static const char* const modes[] = {"Reverb Legacy", "Reverb Room", "Reverb Hall", "Reverb Plate"};
        for (int m = 0; m < 4; ++m) { v.push_back({modes[m], make<ReverbFx>, {}}); v.back().set.mode = m; }
        v.push_back({"Shimmer", make<ShimmerFx>, {}});
        return v;
    }();
    return k;
}

// A phrase that never repeats itself, two different sides.
float note(double t, int channel) {
    const double beat = std::fmod(t, 0.31);
    const double hz = 110.0 * (1.0 + 0.5 * std::floor(std::fmod(t, 2.48) / 0.31));
    const double edge = std::min(1.0, beat / 0.003) * std::min(1.0, (0.31 - beat) / 0.003);
    return static_cast<float>(0.3 * edge * std::exp(-5.0 * beat) * std::sin(6.283185307179586 * hz * t + 0.6 * channel));
}
using Input = std::function<float(int, int)>; // sample, channel
struct Out { Buf in, out; std::vector<int> ringingUntil; };
Out play(Fx& fx, double sr, double seconds, int block, int channels, const Input& input, const std::function<Set(int)>& set) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    const int total = static_cast<int>(seconds * sr);
    Out o{Buf(channels, total), Buf(channels, total), {}};
    int last = 0;
    for (int pos = 0, i = 0; pos < total; ++i) {
        const int n = std::min(block > 0 ? block : kUneven[i % 7], total - pos);
        for (int c = 0; c < channels; ++c)
            for (int s = 0; s < n; ++s) {
                const float v = input(pos + s, c);
                o.in.setSample(c, pos + s, v);
                o.out.setSample(c, pos + s, v);
            }
        float* io[2] = {o.out.getWritePointer(0) + pos, o.out.getWritePointer(channels - 1) + pos};
        Buf view(io, channels, n);
        const Set s = set(pos);
        g_armed = true;
        fx.process(view, s);
        g_armed = false;
        pos += n;
        if (fx.ringing()) last = pos;
    }
    o.ringingUntil.push_back(last);
    return o;
}
double peakWet(const Out& o, int from, int to) { // out - in
    double p = 0.0;
    for (int c = 0; c < o.in.getNumChannels(); ++c)
        for (int i = std::max(0, from); i < std::min(to, o.in.getNumSamples()); ++i)
            p = std::max(p, std::abs(static_cast<double>(o.out.getSample(c, i)) - o.in.getSample(c, i)));
    return p;
}
double difference(const Out& a, const Out& b, int from, int to) { // of the wet sound
    double p = 0.0;
    for (int c = 0; c < a.in.getNumChannels(); ++c)
        for (int i = from; i < std::min(to, a.in.getNumSamples()); ++i)
            p = std::max(p, std::abs((static_cast<double>(a.out.getSample(c, i)) - a.in.getSample(c, i))
                                     - (static_cast<double>(b.out.getSample(c, i)) - b.in.getSample(c, i))));
    return p;
}
double maxStep(const Buf& b, int from, int to) {
    double p = 0.0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = std::max(1, from); i < std::min(to, b.getNumSamples()); ++i)
            p = std::max(p, std::abs(static_cast<double>(b.getSample(c, i)) - b.getSample(c, i - 1)));
    return p;
}
bool finite(const Buf& b, int from = 0) {
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = from; i < b.getNumSamples(); ++i)
            if (!std::isfinite(b.getSample(c, i))) return false;
    return true;
}
bool untouched(const Out& o, int from, int to) { return peakWet(o, from, to) == 0.0; }
int blockStart(int sample, int block) { return block > 0 ? (sample + block - 1) / block * block : sample; }

// The gain of the input while the switch follows `on`, as the cores ramp it.
std::vector<float> inputGain(const Fx& fx, double sr, int total, const std::function<bool(int)>& on) {
    std::vector<float> g(static_cast<size_t>(total));
    const float step = fx.fadeMs > 12.0 ? static_cast<float>(1.0 / (0.015 * sr)) : 1.0f / static_cast<float>(sr * 0.010);
    float e = 1.0f;
    for (int i = 0; i < total; ++i) {
        const float before = e, target = on(i) ? 1.0f : 0.0f;
        e = e < target ? std::min(target, e + step) : std::max(target, e - step);
        g[static_cast<size_t>(i)] = fx.sendAfterStep ? e : before;
    }
    return g;
}

void equalTails() {
    std::cout << "== the tail after OFF = the tail after silence" << std::endl;
    for (const auto& kind : kinds()) {
        double worst = 0.0, heard = 1.0, worstAgain = 0.0, dropped = 0.0;
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (int block : {1, 64, 512, 0})
                for (int channels : {1, 2}) {
                    if (sr > 48000.0 && block == 1) continue; // same path as 48 kHz, long
                    const double seconds = block == 1 ? 4.0 : 8.0;
                    const int total = static_cast<int>(seconds * sr), off = blockStart(static_cast<int>(1.3 * sr), block > 0 ? block : 1);
                    const int again = blockStart(static_cast<int>(2.1 * sr), block > 0 ? block : 1);
                    for (bool back : {false, true}) {
                        auto fx = kind.make(), ref = kind.make();
                        for (auto* f : {fx.get(), ref.get()}) { f->prepare(sr); f->law(TailLaw::ring); }
                        // Uneven blocks: the switch moves at the first block that starts behind the moment.
                        int offAt = -1, onAt = -1;
                        const auto a = play(*fx, sr, seconds, block, channels, [&](int i, int c) { return note(i / sr, c); }, [&](int pos) {
                            Set s = kind.set;
                            if (offAt < 0 && pos >= off) offAt = pos;
                            if (back && onAt < 0 && pos >= again) onAt = pos;
                            s.on = offAt < 0 || (back && onAt >= 0);
                            return s;
                        });
                        const auto gain = inputGain(*fx, sr, total, [&](int i) { return i < offAt || (onAt >= 0 && i >= onAt); });
                        const auto b = play(*ref, sr, seconds, block, channels,
                                            [&](int i, int c) { return note(i / sr, c) * gain[static_cast<size_t>(i)]; }, [&](int) { return kind.set; });
                        double& w = back ? worstAgain : worst;
                        const int end = back || a.ringingUntil[0] == total ? total : a.ringingUntil[0];
                        w = std::max(w, difference(a, b, 0, end));
                        dropped = std::max(dropped, difference(a, b, end, total));
                        if (!back) heard = std::min(heard, peakWet(a, offAt + static_cast<int>(0.1 * sr), offAt + static_cast<int>(1.0 * sr)));
                    }
                }
        check(worst <= 1.0e-6 && heard > 1.0e-3 && dropped <= tail::kSilence, juce::String("T1 ") + kind.name + ": OFF while playing on",
              "difference " + dbText(worst) + ", dropped at the end " + dbText(dropped) + ", the quietest tail " + dbText(heard));
        check(worstAgain <= 1.0e-6, juce::String("T2 ") + kind.name + ": ON again while it rings", "difference " + dbText(worstAgain));
    }
}

void duck() {
    std::cout << "== DUCK" << std::endl;
    const double sr = 48000.0;
    const int off = blockStart(static_cast<int>(1.3 * sr), 64), total = static_cast<int>(4.0 * sr);
    for (const auto& kind : kinds()) {
        if (juce::String(kind.name) == "Reverse Delay") continue; // it has none
        Set set = kind.set;
        set.duck = 1.0f;
        const auto steady = [&](int i, int c) { return 0.3f * std::sin(0.03f * static_cast<float>(i) + 0.5f * static_cast<float>(c)); };
        std::vector<Out> r;
        for (int k = 0; k < 4; ++k) { // 0, 1: silence from OFF on, switched off or left on; 2, 3: playing on, with and without DUCK
            auto fx = kind.make();
            fx->prepare(sr);
            fx->law(TailLaw::ring);
            r.push_back(play(*fx, sr, 4.0, 64, 2, [&](int i, int c) { return k < 2 && i >= off ? 0.0f : steady(i, c); }, [&](int pos) {
                Set s = set;
                if (k == 3) s.duck = 0.0f;
                s.on = k == 1 || pos < off;
                return s;
            }));
        }
        const double same = difference(r[0], r[1], 0, total);
        const int a = off + static_cast<int>(0.05 * sr), b = off + static_cast<int>(0.6 * sr);
        const double held = toDb(peakWet(r[2], a, b)) - toDb(peakWet(r[3], a, b));
        check(same <= 1.0e-6 && held < -14.0, juce::String("T3 ") + kind.name + ": the tail comes back in the pause and gives way to what is played on",
              "difference " + dbText(same) + ", " + juce::String(held, 1) + " dB while playing");
    }
}

void clicks() {
    std::cout << "== OFF and ON at any moment, moves of the knobs while it rings" << std::endl;
    const double sr = 48000.0;
    const auto sine = [&](int i, int c) { return 0.25f * static_cast<float>(std::sin(6.283185307179586 * 220.0 * i / sr + 0.4 * c)); };
    for (const auto& kind : kinds())
        for (float mix : {0.35f, 1.0f}) {
            Set set = kind.set;
            set.mix = mix;
            auto left = kind.make();
            left->prepare(sr);
            const auto steady = play(*left, sr, 6.0, 64, 2, sine, [&](int) { return set; });
            const double bound = 1.25 * (maxStep(steady.out, 0, 1 << 30) + maxStep(steady.in, 0, 1 << 30));
            double worst = 0.0;
            bool ok = true;
            for (unsigned seed = 1; seed <= 6; ++seed) {
                std::mt19937 rng(seed);
                std::uniform_real_distribution<double> u(0.0, 1.0);
                auto fx = kind.make();
                fx->prepare(sr);
                fx->law(TailLaw::ring);
                Set s = set;
                int next = static_cast<int>(sr * 0.3);
                const auto o = play(*fx, sr, 6.0, seed % 2 ? 64 : 0, 2, sine, [&](int pos) {
                    if (pos >= next) {
                        s.on = !s.on;
                        next = pos + static_cast<int>(sr * (u(rng) < 0.3 ? 0.012 * u(rng) : u(rng)));
                    }
                    return s;
                });
                worst = std::max(worst, maxStep(o.out, 0, 1 << 30));
                ok = ok && finite(o.out);
            }
            check(ok && worst <= bound, juce::String("T4 ") + kind.name + ", MIX " + juce::String(mix * 100.0f, 0) + " %",
                  "largest step " + juce::String(worst, 4) + ", allowed " + juce::String(bound, 4));
        }
    for (const auto& kind : kinds()) { // the same moves with the effect left on are the measure
        const auto moves = [&](bool leftOn) {
            auto fx = kind.make();
            fx->prepare(sr);
            fx->law(TailLaw::ring);
            return play(*fx, sr, 5.0, 64, 2, [&](int i, int c) { return i < sr ? sine(i, c) * std::min(1.0f, static_cast<float>(sr - i) / 480.0f) : 0.0f; }, [&](int pos) {
                Set s = kind.set;
                const double t = pos / sr;
                s.on = leftOn || t < 1.0;
                if (t > 1.5) { s.time = 0.23f; s.feedback = 0.7f; }
                if (t > 2.0) s.mix = 0.5f;
                if (t > 2.5) { s.pingPong = !s.pingPong; s.mode = (s.mode + 1) % 4; }
                return s;
            });
        };
        const auto off = moves(false), on = moves(true);
        const double a = maxStep(off.out, static_cast<int>(1.2 * sr), 1 << 30), b = maxStep(on.out, static_cast<int>(1.2 * sr), 1 << 30);
        check(finite(off.out) && a <= 1.25 * b + 1.0e-4, juce::String("T5 ") + kind.name + ": time, feedback, mix and mode move under the tail",
              "largest step " + juce::String(a, 5) + ", left on " + juce::String(b, 5));
    }
}

void ends() {
    std::cout << "== the end of the tail" << std::endl;
    struct Case { int kind; const char* name; float time, feedback; double sr; };
    const Case cases[] = {
        {0, "Delay 400 ms, FEEDBACK 50 %", 0.4f, 0.5f, 48000}, {0, "Delay 400 ms, FEEDBACK 100 %", 0.4f, 1.0f, 48000}, {0, "Delay 20 ms, FEEDBACK 100 %", 0.02f, 1.0f, 48000},
        {0, "Delay 4 s, FEEDBACK 100 %", 4.0f, 1.0f, 48000}, {1, "Ping-Pong 4 s, FEEDBACK 100 %", 4.0f, 1.0f, 48000}, {1, "Ping-Pong 1 s, FEEDBACK 100 %", 1.0f, 1.0f, 44100},
        {2, "Reverse 500 ms, FEEDBACK 30 %", 0.5f, 0.3f, 48000}, {2, "Reverse 100 ms, FEEDBACK 95 %", 0.1f, 0.95f, 48000}, {2, "Reverse 2 s, FEEDBACK 95 %", 2.0f, 0.95f, 44100},
        {3, "Reverb Legacy, DECAY 100 %", 0.4f, 1.0f, 48000}, {3, "Reverb Legacy, DECAY 100 %, 96 kHz", 0.4f, 1.0f, 96000}, {4, "Reverb Room, DECAY 0", 0.4f, 0.0f, 48000},
        {5, "Reverb Hall, DECAY 100 %", 0.4f, 1.0f, 48000}, {7, "Shimmer, DECAY 0.2 s", 0.4f, 0.0f, 48000}, {7, "Shimmer, DECAY 15 s", 0.4f, 1.0f, 48000}};
    for (const auto& k : cases) {
        const auto& kind = kinds()[static_cast<size_t>(k.kind)];
        const double sr = k.sr, start = 6.0;
        const int off = blockStart(static_cast<int>(start * sr), 512);
        Set set = kind.set;
        set.time = k.time;
        set.feedback = k.feedback;
        auto fx = kind.make();
        fx->prepare(sr);
        fx->law(TailLaw::ring);
        const auto o = play(*fx, sr, start + 36.0, 512, 2, [&](int i, int c) { return i < off ? note(i / sr, c) : 0.0f; },
                            [&](int pos) { Set s = set; s.on = pos < off; return s; });
        int audible = off;
        for (int i = o.out.getNumSamples() - 1; i > off && audible == off; --i)
            if (std::max(std::abs(o.out.getSample(0, i)), std::abs(o.out.getSample(1, i))) > 1.0e-4f) audible = i;
        const int idle = o.ringingUntil[0];
        const auto after = play(*fx, sr, 1.0, 512, 2, [&](int i, int c) { return note(i / sr, c); }, [&](int) { Set s = set; s.on = false; return s; });
        const auto again = play(*fx, sr, 5.0, 512, 2, [](int, int) { return 0.0f; }, [&](int) { return set; });
        const double heard = (audible - off) / sr, run = (idle - off) / sr;
        check(finite(o.out) && heard <= tail::kMaxSeconds && run <= tail::kMaxSeconds + 3.0 && !fx->ringing() && untouched(o, idle + 512, 1 << 30)
                  && untouched(after, 0, 1 << 30) && untouched(again, 0, 1 << 30),
              juce::String("T6 ") + k.name, "above -80 dBFS for " + juce::String(heard, 2) + " s, idle after " + juce::String(run, 2) + " s");
    }
    { // 20 s are free: with the highest feedback too
        const double sr = 44100.0;
        const int off = blockStart(static_cast<int>(2.0 * sr), 512);
        for (int k : {0, 2, 3, 7}) {
            const auto& kind = kinds()[static_cast<size_t>(k)];
            Set set = kind.set;
            set.feedback = 1.0f;
            Out r[2];
            for (int left = 0; left < 2; ++left) {
                auto fx = kind.make();
                fx->prepare(sr);
                fx->law(TailLaw::ring);
                r[left] = play(*fx, sr, 24.0, 512, 2, [&](int i, int c) { return i < off ? note(i / sr, c) : 0.0f; }, [&](int pos) { Set s = set; s.on = left == 1 || pos < off; return s; });
            }
            const double before = difference(r[0], r[1], 0, off + static_cast<int>(19.9 * sr)), after = difference(r[0], r[1], off + static_cast<int>(20.5 * sr), 1 << 30);
            check(before <= 1.0e-6 && after > 1.0e-6, juce::String("T7 ") + kind.name + ", highest feedback: 20 s are its own, then it is let go",
                  "difference before " + dbText(before) + ", after " + dbText(after));
        }
    }
    for (const auto& kind : kinds()) {
        auto fx = kind.make();
        fx->prepare(48000.0);
        fx->law(TailLaw::ring);
        const auto o = play(*fx, 48000.0, 2.0, 64, 2, [](int i, int c) { return note(i / 48000.0, c); }, [&](int pos) { Set s = kind.set; s.mix = 0.0f; s.on = pos < 48000; return s; });
        check(o.ringingUntil[0] < 48000 + 960, juce::String("T8 ") + kind.name + ", MIX 0: nothing to hear, not run", juce::String((o.ringingUntil[0] - 48000) / 48.0, 1) + " ms");
    }
}

void freeze() {
    std::cout << "== FREEZE" << std::endl;
    const double sr = 48000.0;
    const auto& kind = kinds().back();
    const auto burst = [&](int i, int c) { return i < sr || (i > 9 * sr && i < 10 * sr) ? note(i / sr, c) : 0.0f; };
    const auto run = [&](double seconds, float decay, const std::function<void(double, Set&)>& at) {
        auto fx = kind.make();
        fx->prepare(sr);
        fx->law(TailLaw::ring);
        return play(*fx, sr, seconds, 64, 2, burst, [&](int pos) { Set s = kind.set; s.feedback = decay; at(pos / sr, s); return s; });
    };
    const auto level = [&](const Out& o, double t) { return peakWet(o, static_cast<int>(t * sr), static_cast<int>((t + 0.5) * sr)); };
    const float decay = (4.5f - 0.2f) / 14.8f;
    {
        const auto off = run(24.0, decay, [](double t, Set& s) { s.freeze = t > 1.0; s.on = t < 4.0; });
        const auto released = run(24.0, decay, [](double t, Set& s) { s.freeze = t > 1.0 && t < 4.0; s.on = t < 9.0 - 1.0; });
        const double diff = difference(off, released, 0, static_cast<int>(8.0 * sr));
        const double idle = off.ringingUntil[0] / sr;
        check(level(off, 3.4) > 1.0e-3 && diff <= 1.0e-6 && idle < 24.0, "F1 OFF lets go of the held tail, it fades with DECAY as if FREEZE was released",
              "difference " + dbText(diff) + ", idle " + juce::String(idle - 4.0, 1) + " s after OFF");
    }
    {
        const auto o = run(8.0, decay, [](double t, Set& s) { s.freeze = t > 1.0; s.on = t < 3.0 || t > 3.3; });
        check(level(o, 7.4) > 0.5 * level(o, 4.0) && level(o, 4.0) > 0.25 * level(o, 2.4), "F2 ON again at once: the tail is held again",
              dbText(level(o, 2.4)) + " -> " + dbText(level(o, 4.0)) + " -> " + dbText(level(o, 7.4)));
    }
    {
        const auto o = run(18.0, decay, [](double t, Set& s) { s.freeze = t > 1.0; s.on = t < 2.0 || t > 7.0; });
        const double before = level(o, 8.4), then = level(o, 11.5), later = level(o, 17.4);
        check(before < 1.0e-3 && then > 3.0e-3 && later > 0.7 * then, "F3 ON again with a tail almost gone: FREEZE waits for the next note",
              dbText(before) + " -> " + dbText(then) + " -> " + dbText(later));
    }
}

void broken() {
    std::cout << "== NaN, infinity, subnormal numbers, the switch of the law" << std::endl;
    const double sr = 48000.0;
    const int off = blockStart(48000, 64);
    for (const auto& kind : kinds()) {
        for (float bad : {kNaN, std::numeric_limits<float>::infinity()}) {
            auto fx = kind.make();
            fx->prepare(sr);
            fx->law(TailLaw::ring);
            const auto o = play(*fx, sr, 6.0, 64, 2, [&](int i, int c) { return i == 30000 ? bad : note(i / sr, c); }, [&](int pos) { Set s = kind.set; s.on = pos < off || pos > 2 * off; return s; });
            const double sounding = peakWet(o, 4 * off, 1 << 30);
            check(finite(o.out, off + 1024) && sounding > 1.0e-3, juce::String("N1 ") + kind.name + (std::isnan(bad) ? ": NaN" : ": infinity") + " while on: OFF and ON heal it", dbText(sounding));
        }
        auto fx = kind.make(), clean = kind.make();
        Out r[2];
        for (int k = 0; k < 2; ++k) {
            auto& f = k == 0 ? *fx : *clean;
            f.prepare(sr);
            f.law(TailLaw::ring);
            r[k] = play(f, sr, 5.0, 64, 2, [&](int i, int c) { return k == 0 && i > off + 4800 && i < off + 9600 ? kNaN : i < off ? note(i / sr, c) : 0.0f; }, [&](int pos) { Set s = kind.set; s.on = pos < off; return s; });
        }
        double diff = 0.0;
        for (int i = off + 9700; i < r[0].out.getNumSamples(); ++i) diff = std::max(diff, std::abs(static_cast<double>(r[0].out.getSample(0, i)) - r[1].out.getSample(0, i)));
        check(diff == 0.0, juce::String("N2 ") + kind.name + ": NaN after OFF does not get into the tail");
        // The host's thread flushes them, this one does not: between two echoes the filters of the Delay fade into them also while it is on.
        int subnormal[2] = {}, late = 0, idle = 0;
        bool over = false;
        for (int left = 0; left < 2; ++left) {
            auto quiet = kind.make();
            quiet->prepare(sr);
            quiet->law(TailLaw::ring);
            const auto o = play(*quiet, sr, 30.0, 512, 2, [&](int i, int c) { return i < 480 ? note(0.02 + i / sr, c) : 0.0f; }, [&](int pos) { Set s = kind.set; s.on = left == 1 || pos < 48000; return s; });
            if (left == 0) { idle = o.ringingUntil[0]; over = !quiet->ringing(); }
            for (int i = 0; i < o.out.getNumSamples(); ++i) {
                const bool hit = std::fpclassify(o.out.getSample(0, i)) == FP_SUBNORMAL;
                subnormal[left] += hit ? 1 : 0;
                late += hit && left == 0 && i > idle + 512 ? 1 : 0;
            }
        }
        check(over && late == 0 && subnormal[0] <= subnormal[1], juce::String("N3 ") + kind.name + ": the tail ends, with it all subnormal numbers",
              "idle at " + juce::String(idle / sr, 1) + " s, " + juce::String(subnormal[0]) + " of them, left on " + juce::String(subnormal[1]));
    }
    for (const auto& kind : kinds()) {
        const auto run = [&](const std::function<void(Fx&, int)>& law) {
            auto fx = kind.make();
            fx->prepare(sr);
            return play(*fx, sr, 4.0, 64, 2, [&](int i, int c) { return note(i / sr, c); }, [&](int pos) { law(*fx, pos); Set s = kind.set; s.on = pos < off; return s; });
        };
        const auto old = run([](Fx&, int) {});
        const auto ring = run([](Fx& f, int) { f.law(TailLaw::ring); });
        const auto late = run([&](Fx& f, int pos) { f.law(pos < off + 9600 ? TailLaw::ring : TailLaw::cut); });
        const auto early = run([&](Fx& f, int pos) { f.law(pos < off + 64 ? TailLaw::cut : TailLaw::ring); });
        check(old.ringingUntil[0] == 0 && untouched(old, off + 1024, 1 << 30) && peakWet(old, 0, off) > 1.0e-3 && difference(old, ring, 0, off) == 0.0,
              juce::String("L1 ") + kind.name + ": without a law OFF cuts as before; while on both laws are one bit for bit");
        check(difference(late, ring, 0, 1 << 30) == 0.0 && difference(early, old, 0, 1 << 30) == 0.0, juce::String("L2 ") + kind.name + ": a tail ends by the law it began with");
        auto fx = kind.make();
        fx->prepare(sr);
        fx->law(TailLaw::ring);
        play(*fx, sr, 1.5, 64, 2, [&](int i, int c) { return note(i / sr, c); }, [&](int pos) { Set s = kind.set; s.on = pos < off; return s; });
        const bool rang = fx->ringing();
        fx->reset();
        const auto o = play(*fx, sr, 1.0, 64, 2, [](int, int) { return 0.0f; }, [&](int pos) { Set s = kind.set; s.on = pos > 4800; return s; });
        check(rang && untouched(o, 0, 1 << 30), juce::String("L3 ") + kind.name + ": reset() forgets the tail");
    }
}
} // namespace

int main() {
    equalTails();
    duck();
    clicks();
    ends();
    freeze();
    broken();
    check(g_allocs.load() == 0, "no operator new while processing", juce::String(g_allocs.load()));
    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
