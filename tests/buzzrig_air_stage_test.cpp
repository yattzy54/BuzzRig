// buzzrig_air_stage_test — v3 card 25-air: the parameter, the stage and the card of Air Mix, without the processor.
//
// Acceptance bounds, fixed before the first run:
//   * airMix: 0..100 %, step 1, 0 by default;
//   * 0 % or the section off: the buffer stays bit-identical and nothing runs;
//   * on: bit for bit the AirBlock core with the same alignment and gains; the result does not depend on the block size
//     (1/64/512/4096/uneven), 44.1/48/96 kHz, mono and stereo;
//   * switches and jumps of the knob on a held note: largest step <= 1.5 x the steady one; off within 15 ms;
//   * nothing old after forget(); the main impulse stays on its sample; no operator new outside prepare().
#include "buzzrig/dsp/AirStage.h"
#include "buzzrig/ui/AirCard.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <numbers>
#include <vector>

using buzzrig::AirBlock;
using buzzrig::AirCard;
using buzzrig::AirStage;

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
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
using Vec = std::vector<float>;
constexpr int kMain = 700, kGate = 300; // any latencies longer than nothing: the alignment is the core's own test

Vec notes(double sr, double sec, double f) { // two notes a second
    Vec v(static_cast<size_t>(sr * sec));
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = std::fmod(static_cast<double>(i) / sr, 0.5), w = 2.0 * std::numbers::pi * f * t;
        v[i] = static_cast<float>(0.2 * std::min(1.0, t * 500.0) * std::exp(-t * 6.0) * (std::sin(w) + 0.4 * std::sin(2.0 * w) + 0.3 * std::sin(5.0 * w)));
    }
    return v;
}
Vec held(double sr, double sec) {
    Vec v(static_cast<size_t>(sr * sec));
    for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<float>(0.2 * std::sin(2.0 * std::numbers::pi * 220.0 * static_cast<double>(i) / sr));
    return v;
}
double maxStep(const Vec& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i) worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
int blockAt(int block, int k) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    return block > 0 ? block : kUneven[k % 7];
}
// `out` starts as the main signal; at(sample) gives the knob, the section and a tuner mute.
struct Now { float mix = 100.0f; bool section = true, forget = false; };
template <class At>
void run(AirStage& s, const Vec* in, Vec* out, int chans, const Vec& gains, int block, At at, bool snap = true) {
    const int total = static_cast<int>(in[0].size());
    for (int pos = 0, k = 0; pos < total; ++k) {
        const int n = std::min(blockAt(block, k), total - pos);
        const float* i[2] = {in[0].data() + pos, in[chans - 1].data() + pos};
        float* o[2] = {out[0].data() + pos, out[chans - 1].data() + pos};
        const Now now = at(pos);
        g_armed = true;
        if (now.forget) s.forget();
        s.begin(now.mix, now.section, snap && pos == 0);
        s.capture(i, chans, n, kMain, kGate, gains.data() + pos);
        s.mix(o, chans, n);
        g_armed = false;
        pos += n;
    }
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameter
        buzzrig::card::ParamList list;
        std::string error;
        const bool ok = buzzrig::card::appendModuleParams(list, buzzrig::card::airModuleDesc(), buzzrig::card::airRegisterOptions(buzzrig::card::kAirPrefix, 16), error);
        auto* p = list.size() == 1 ? dynamic_cast<juce::AudioParameterFloat*>(list[0].get()) : nullptr;
        check(ok && p != nullptr && p->getParameterID() == "airMix" && p->getName(64) == "AIR Mix" && p->getLabel() == "%", "P1 one parameter, airMix");
        check(p != nullptr && p->range.start == 0.0f && p->range.end == 100.0f && p->range.interval == 1.0f && p->get() == 0.0f, "P2 0..100 %, step 1, 0 by default");
    }

    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const juce::String at = ", " + juce::String(sr, 0) + " Hz";
        const Vec in[2] = {notes(sr, 1.2, 110.0), notes(sr, 1.2, 146.8)};
        const size_t total = in[0].size();
        Vec gains(total);
        for (size_t i = 0; i < total; ++i) gains[i] = std::fmod(static_cast<double>(i) / sr, 0.5) < 0.35 ? 1.0f : 0.0f;
        for (const int chans : {1, 2}) {
            const juce::String where = at + (chans == 1 ? ", mono" : ", stereo");
            Vec core[2] = {in[0], in[1]};
            {
                AirBlock c;
                c.setParameters({true, 80.0f});
                c.prepare(sr, 4096);
                c.setAlignment(kMain, kGate);
                for (size_t pos = 0; pos < total; pos += 512) {
                    const int n = static_cast<int>(std::min<size_t>(512, total - pos));
                    const float* i[2] = {in[0].data() + pos, in[1].data() + pos};
                    float* o[2] = {core[0].data() + pos, core[1].data() + pos};
                    c.capture(i, chans, n, gains.data() + pos);
                    c.mix(o, chans, n);
                }
            }
            bool equal = true, untouched = true, idle = true;
            for (const int block : {1, 64, 512, 4096, 0}) {
                AirStage on, zero, off;
                for (auto* s : {&on, &zero, &off}) s->prepare(sr, 4096);
                Vec a[2] = {in[0], in[1]}, b[2] = {in[0], in[1]}, c[2] = {in[0], in[1]};
                run(on, in, a, chans, gains, block, [](int) { return Now{80.0f}; });
                run(zero, in, b, chans, gains, block, [](int) { return Now{0.0f}; });
                run(off, in, c, chans, gains, block, [](int) { return Now{80.0f, false}; });
                equal = equal && a[0] == core[0] && a[1] == core[1];
                untouched = untouched && b[0] == in[0] && b[1] == in[1] && c[0] == in[0] && c[1] == in[1];
                idle = idle && on.runs() && !zero.runs() && !off.runs();
            }
            check(equal && core[0] != in[0], "S1 the core bit for bit, blocks 1/64/512/4096/uneven" + where);
            check(untouched && idle, "S2 0 % and section off: buffer untouched, nothing runs" + where);
        }

        // ---------------- switching: only the added octave is looked at
        const Vec tone[2] = {held(sr, 1.5), held(sr, 1.5)};
        const Vec open(tone[0].size(), 1.0f);
        const int a = static_cast<int>(0.5 * sr), b = static_cast<int>(1.0 * sr);
        const struct { const char* name; Now other; bool silent; } switches[] = {
            {"AIR 100 to 0", {0.0f}, true}, {"AIR 100 to 20", {20.0f}, false}, {"the section switch", {100.0f, false}, true}};
        for (const auto& s : switches) {
            double worst = 0.0;
            float after = 0.0f;
            for (int phase = 0; phase < 8; ++phase) {
                AirStage stage;
                stage.prepare(sr, 64);
                Vec y[2] = {Vec(tone[0].size()), Vec(tone[0].size())};
                const int from = a + 64 * phase, to = b + 64 * phase;
                int first = -1, second = -1;
                run(stage, tone, y, 2, open, 64, [&](int pos) {
                    if (pos >= from && first < 0) first = pos;
                    if (pos >= to && second < 0) second = pos;
                    return pos >= from && pos < to ? s.other : Now{};
                });
                const double steady = maxStep(y[0], static_cast<size_t>(0.3 * sr), static_cast<size_t>(first));
                worst = std::max(worst, maxStep(y[0], static_cast<size_t>(first), y[0].size()) / steady);
                for (int i = first + static_cast<int>(0.015 * sr) + 2; s.silent && i < second; ++i) after = std::max(after, std::abs(y[0][static_cast<size_t>(i)]));
            }
            check(worst <= 1.5 && after == 0.0f, juce::String("S3 no click: ") + s.name + at, juce::String(worst, 3) + " x steady");
        }
        { // switched on in the middle of a low note, and again behind the silence Transpose gives after a mute
            double worst = 0.0;
            for (const double f : {82.41, 110.0, 146.83, 196.0})
                for (int phase = 0; phase < 12; ++phase)
                    for (const int lead : {0, kGate}) {
                        AirStage stage;
                        stage.prepare(sr, 64);
                        Vec x[2] = {Vec(static_cast<size_t>(sr)), Vec(static_cast<size_t>(sr))}, y[2] = {x[0], x[1]};
                        for (size_t i = static_cast<size_t>(lead); i < x[0].size(); ++i)
                            x[0][i] = x[1][i] = static_cast<float>(0.2 * std::sin(2.0 * std::numbers::pi * (f * static_cast<double>(i) / sr + phase / 12.0)));
                        run(stage, x, y, 2, Vec(x[0].size(), 1.0f), 64, [&](int pos) { return Now{100.0f, true, pos == 0}; }, false);
                        worst = std::max(worst, maxStep(y[0], 1, static_cast<size_t>(0.3 * sr)) / maxStep(y[0], static_cast<size_t>(0.7 * sr), y[0].size()));
                    }
            check(worst <= 1.5, "S3b no click: switched on in a low note, 82 to 196 Hz, 12 phases" + at, juce::String(worst, 3) + " x steady");
        }
        {
            AirStage stage;
            stage.prepare(sr, 64);
            Vec x[2] = {tone[0], tone[1]}, y[2] = {Vec(tone[0].size()), Vec(tone[0].size())};
            const auto cut = static_cast<size_t>(a / 64 * 64);
            for (auto& c : x) std::fill(c.begin() + static_cast<long>(cut), c.end(), 0.0f);
            run(stage, x, y, 2, open, 64, [&](int pos) { return Now{100.0f, true, pos == static_cast<int>(cut)}; });
            check(maxStep(y[0], 1, cut) > 0.0 && std::all_of(y[0].begin() + static_cast<long>(cut), y[0].end(), [](float v) { return v == 0.0f; }),
                  "S4 forget(): nothing old is heard" + at);
        }
        {
            AirStage stage;
            stage.prepare(sr, 512);
            Vec x[2] = {Vec(8192), Vec(8192)};
            x[0][1000] = x[1][1000] = 0.5f;
            Vec y[2] = {x[0], x[1]};
            run(stage, x, y, 2, Vec(8192, 1.0f), 512, [](int) { return Now{}; });
            check(AirStage::latencySamples() == 0 && y[0][1000] == 0.5f && std::all_of(y[0].begin(), y[0].begin() + 1000, [](float v) { return v == 0.0f; }),
                  "S5 latency 0: the main impulse stays on its sample" + at);
        }
    }
    check(g_allocs.load() == 0, "S6 no operator new outside prepare()", juce::String(g_allocs.load()));

    { // ---------------- card
        buzzrig::EffectCard card(AirCard::spec());
        card.setBox({0, 0, AirCard::kBoxW, AirCard::kBoxH});
        card.setState(buzzrig::EffectCard::State::Off);
        auto* knob = dynamic_cast<juce::Slider*>(card.control("airMix"));
        check(card.spec().controls.size() == 1 && knob != nullptr && knob->getMinimum() == 0.0 && knob->getMaximum() == 100.0 && knob->getInterval() == 1.0
                  && knob->getValue() == 0.0 && knob->getTextValueSuffix() == " %", "U1 one knob with the range of the parameter");
        const auto b = AirCard::knobBounds();
        check(b.getY() - 16 >= buzzrig::EffectCard::kContentTop && b.getBottom() <= AirCard::kBoxH - buzzrig::EffectCard::kPlateZone && b.getWidth() >= 44 && b.getHeight() >= 44,
              "U2 the knob stands clear of the title window and the plate", b.toString());
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
