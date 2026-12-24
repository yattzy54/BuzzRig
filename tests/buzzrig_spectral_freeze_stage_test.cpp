// 25-freeze: Chord Hold around the Spectral Freeze core: parameters, SpectralFreezeStage and the card, without the processor.
// The sound of the core itself is checked by buzzrig_spectral_freeze_test.
//
// Bounds, fixed before the first run:
//   * five parameters, prefix sfreeze_, off by default, a raw default read by the stage equals the default of the core;
//   * off: the buffer bit for bit as it was, 44.1 / 48 / 96 kHz, blocks 1 / 64 / 512 / 4096 / uneven, mono and stereo;
//   * on: = the core with the same settings, and the same result for every block size, bit for bit (presses on common block edges);
//   * the dry sound is never delayed: up to onsetDelaySamples() after a press the output is the input, bit for bit;
//   * stop lets go within the Release (exact zero behind it), no stop without a running transport, a new press holds again;
//   * reset and a Hold that is pressed from the start: exact silence until a new press;
//   * held for 120 s: every 1 s window within 1 dB of the first, peak at most +3 dB (the bounds of the core for 60 s);
//   * press, let go, stop on a held note: largest step <= 1.25 x the largest steady one;
//   * no operator new in process().

#include "buzzrig/dsp/SpectralFreezeStage.h"
#include "buzzrig/ui/SpectralFreezeCard.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <vector>

using Stage = buzzrig::SpectralFreezeStage;
using Buf = std::vector<float>;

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
constexpr double kTwoPi = 6.283185307179586;
double db(double x) { return 20.0 * std::log10(std::max(x, 1.0e-30)); }
double rms(const Buf& b, size_t from, size_t to) {
    double s = 0.0;
    for (size_t i = from; i < to; ++i) s += static_cast<double>(b[i]) * b[i];
    return std::sqrt(s / static_cast<double>(to - from));
}
double peak(const Buf& b, size_t from, size_t to) {
    double p = 0.0;
    for (size_t i = from; i < to; ++i) p = std::max(p, static_cast<double>(std::abs(b[i])));
    return p;
}
double step(const Buf& b, size_t from, size_t to) {
    double p = 0.0;
    for (size_t i = std::max<size_t>(1, from); i < to; ++i) p = std::max(p, static_cast<double>(std::abs(b[i] - b[i - 1])));
    return p;
}

struct Event { int at; Stage::Params p; bool playing = false; };
struct Run {
    Buf in[2], out[2];
    int holdingAtEnd = 0;
};
// Every event has to be on a block edge. block 0: uneven lengths, cut at the events.
Run play(double sr, int channels, int total, int block, const std::vector<Event>& events, const std::function<float(int, int)>& input) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333, 4096};
    Stage stage;
    stage.prepare(sr);
    Run r;
    for (int c = 0; c < channels; ++c) {
        r.in[c].resize(static_cast<size_t>(total));
        for (int i = 0; i < total; ++i) r.in[c][static_cast<size_t>(i)] = input(i, c);
        r.out[c] = r.in[c];
    }
    size_t e = 0;
    Stage::Params p;
    bool playing = false;
    for (int at = 0, k = 0; at < total; ++k) {
        while (e < events.size() && events[e].at <= at) { p = events[e].p; playing = events[e].playing; ++e; }
        int n = std::min(block > 0 ? block : kUneven[k % 8], total - at);
        if (block == 0 && e < events.size()) n = std::min(n, events[e].at - at);
        float* io[2] = {r.out[0].data() + at, channels > 1 ? r.out[1].data() + at : nullptr};
        g_armed = true;
        stage.process(io, channels, n, p, playing);
        g_armed = false;
        at += n;
    }
    r.holdingAtEnd = stage.holding() ? 1 : 0;
    return r;
}
float chord(double sr, int i, int c) {
    float y = 0.0f;
    for (double f : {82.41, 123.47, 164.81, 207.65}) y += static_cast<float>(0.07 * std::sin(kTwoPi * f * i / sr + f + 0.4 * c));
    return y;
}
const Stage::Params kOff{}, kReady{true, false, 100.0f, 50.0f, 200.0f}, kHold{true, true, 100.0f, 50.0f, 200.0f};
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    { // ---------------- parameters
        const auto desc = buzzrig::card::spectralFreezeModuleDesc();
        const auto options = buzzrig::card::spectralFreezeRegisterOptions("sfreeze_", 16);
        buzzrig::card::ParamList list;
        std::string error;
        const bool ok = buzzrig::card::appendModuleParams(list, desc, options, error);
        juce::StringArray ids, wrong;
        for (const auto& p : list) {
            ids.add(p->paramID);
            if (p->getVersionHint() != 16 || !p->getName(99).startsWith("CHORD HOLD ") || p->getName(99).containsIgnoreCase("freeze")) wrong.add(p->paramID);
            for (float v = 0.0f; v <= 1.0f; v += 0.05f) // a value survives host -> plugin -> host
                if (std::abs(p->convertTo0to1(p->convertFrom0to1(p->convertTo0to1(p->convertFrom0to1(v)))) - p->convertTo0to1(p->convertFrom0to1(v))) > 1.0e-5f)
                    wrong.addIfNotAlreadyThere(p->paramID + " range");
        }
        check(ok && ids.joinIntoString(" ") == "sfreeze_on sfreeze_hold sfreeze_level sfreeze_attack sfreeze_release" && wrong.isEmpty(),
              "P1 five parameters with the prefix, no name says Freeze", juce::String(error) + ids.joinIntoString(" ") + " " + wrong.joinIntoString(" "));
        const auto raw = [&](float (*pick)(const juce::RangedAudioParameter&)) {
            return Stage::read([&](const char* id) {
                for (const auto& p : list) if (p->paramID == "sfreeze_" + juce::String(id)) return pick(*p);
                return -1.0f;
            });
        };
        const auto def = raw([](const juce::RangedAudioParameter& p) { return p.convertFrom0to1(p.getDefaultValue()); });
        const buzzrig::SpectralFreeze::Parameters core;
        check(!def.on && !def.hold && std::abs(def.levelPercent - core.levelPercent) < 1.0e-3f && def.attackMs == core.attackMs && def.releaseMs == core.releaseMs,
              "P2 off by default, the defaults of the core", juce::String(def.levelPercent) + " " + juce::String(def.attackMs) + " " + juce::String(def.releaseMs));
        const auto top = raw([](const juce::RangedAudioParameter& p) { return p.convertFrom0to1(1.0f); });
        const auto low = raw([](const juce::RangedAudioParameter& p) { return p.convertFrom0to1(0.0f); });
        check(top.on && top.hold && top.levelPercent == 100.0f && top.attackMs == 2000.0f && top.releaseMs == 5000.0f && low.levelPercent == 0.0f
                  && low.attackMs == 5.0f && low.releaseMs == 20.0f, "P3 the ends of the ranges are those of the core");
        check(Stage::endless({true, true}) && !Stage::endless({false, true}) && !Stage::endless({true, false}) && Stage::tailSeconds({true, true, 50, 50, 5000}) == 5.0
                  && Stage::tailSeconds({}) == 0.0 && Stage::latencySamples() == 0, "P4 tail and latency from the parameters");
    }

    { // ---------------- off, block sizes, the core
        juce::StringArray touched, uneven, notCore, late;
        for (const double sr : {44100.0, 48000.0, 96000.0})
            for (const int channels : {1, 2}) {
                const int total = 4096 * (sr > 50000 ? 32 : 16); // press and release on edges of every block size
                const auto in = [&](int i, int c) { return chord(sr, i, c); };
                const int press = total / 2, up = press + total / 4;
                const std::vector<Event> off{{0, kOff}, {press, {false, true, 100, 5, 20}}, {up, kOff}}, on{{0, kReady}, {press, kHold}, {up, kReady}};
                Run first;
                for (const int block : {512, 1, 64, 4096, 0}) {
                    const auto name = juce::String(sr) + "/" + juce::String(channels) + "/" + juce::String(block);
                    const auto idle = play(sr, channels, total, block, off, in);
                    if (idle.out[0] != idle.in[0] || idle.out[1] != idle.in[1]) touched.add(name);
                    auto r = play(sr, channels, total, block, on, in);
                    if (block == 512) {
                        first = r;
                        buzzrig::SpectralFreeze core;
                        core.prepare(sr);
                        Buf y[2] = {r.in[0], r.in[1]};
                        for (int at = 0; at < total; at += 512) {
                            core.setParameters({true, at >= press && at < up, 100.0f, 50.0f, 200.0f});
                            float* io[2] = {y[0].data() + at, channels > 1 ? y[1].data() + at : nullptr};
                            core.process(io, channels, 512);
                        }
                        if (y[0] != r.out[0] || y[1] != r.out[1] || r.out[0] == r.in[0]) notCore.add(name);
                        Stage s;
                        s.prepare(sr);
                        const auto end = r.in[0].begin() + press + s.onsetDelaySamples();
                        if (!std::equal(r.in[0].begin(), end, r.out[0].begin()) || s.onsetDelaySamples() > 0.020 * sr) late.add(name);
                    } else if (r.out[0] != first.out[0] || r.out[1] != first.out[1]) uneven.add(name);
                }
            }
        check(touched.isEmpty(), "S1 off, also with HOLD pressed: the buffer is not touched, 3 rates, 5 block sizes, mono and stereo", touched.joinIntoString(" "));
        check(notCore.isEmpty(), "S2 on: the core, bit for bit", notCore.joinIntoString(" "));
        check(uneven.isEmpty(), "S3 on: every block size gives the same result", uneven.joinIntoString(" "));
        check(late.isEmpty(), "S4 dry sound without delay, the held one starts within 20 ms", late.joinIntoString(" "));
    }

    { // ---------------- stop, reset, project
        const double sr = 48000.0;
        const int kPress = 512 * 60, kStop = 512 * 150, kTotal = 512 * 400;
        const auto note = [&](int i, int c) { return i < kPress + 4096 ? chord(sr, i, c) : 0.0f; };
        const auto at = [](int i) { return static_cast<size_t>(i); };
        for (const int block : {64, 512}) {
            const auto s = " (block " + juce::String(block) + ")";
            const auto stopped = play(sr, 2, kTotal, block, {{0, kReady, true}, {kPress, kHold, true}, {kStop, kHold, false}}, note);
            const int silent = kStop + static_cast<int>(0.200 * sr);
            check(rms(stopped.out[0], at(kStop - 9600), at(kStop)) > 0.02 && peak(stopped.out[0], at(silent), at(kTotal)) == 0.0 && stopped.holdingAtEnd == 0,
                  "H1 stop lets go within the Release" + s, juce::String(peak(stopped.out[0], at(silent), at(kTotal))));
            const auto live = play(sr, 2, kTotal, block, {{0, kReady}, {kPress, kHold}}, note);
            check(rms(live.out[0], at(kTotal - 9600), at(kTotal)) > 0.02 && live.holdingAtEnd == 1, "H2 no transport running: nothing is let go" + s);
            const auto started = play(sr, 2, kTotal, block, {{0, kReady}, {kPress, kHold}, {kStop, kHold, true}}, note);
            check(started.out[0] == live.out[0], "H3 starting the transport changes nothing" + s);
        }
        const auto steady = [&](int i, int c) { return chord(sr, i, c); };
        const auto again = play(sr, 2, kTotal, 512, {{0, kReady, true}, {kPress, kHold, true}, {kStop, kHold, false}, {kStop + 512 * 60, kReady}, {kStop + 512 * 61, kHold}}, steady);
        check(again.holdingAtEnd == 1, "H4 pressed again after a stop: it holds again");

        Stage stage;
        stage.prepare(sr);
        auto feed = [&](const Stage::Params& p, int blocks, bool loud, bool playing = false) {
            double worst = 0.0;
            for (int b = 0; b < blocks; ++b) {
                Buf l(512), r(512);
                for (int i = 0; i < 512; ++i) { l[at(i)] = loud ? chord(sr, b * 512 + i, 0) : 0.0f; r[at(i)] = loud ? chord(sr, b * 512 + i, 1) : 0.0f; }
                const Buf dry = l;
                float* io[2] = {l.data(), r.data()};
                stage.process(io, 2, 512, p, playing);
                for (int i = 0; i < 512; ++i) worst = std::max(worst, static_cast<double>(std::abs(l[at(i)] - dry[at(i)])));
            }
            return worst;
        };
        check(feed(kHold, 100, true) == 0.0 && !stage.holding(), "H5 HOLD pressed when the project opens: silent, nothing is held");
        check(feed(kReady, 1, true) == 0.0 && feed(kHold, 60, true) > 0.05 && stage.holding(), "H6 and it holds at the next press");
        stage.reset();
        check(!stage.holding() && feed(kHold, 60, false) == 0.0 && feed(kReady, 1, false) == 0.0 && feed(kHold, 60, false) == 0.0 && !stage.holding(),
              "H7 reset: nothing old comes back, also not into a new capture");
        feed(kReady, 60, true);
        feed(kHold, 60, true);
        const Stage::Params offHeld{false, true, 100, 50, 200};
        feed(offHeld, 2, false); // the 15 ms fade and one block edge
        check(feed(offHeld, 60, false) == 0.0 && !stage.holding(), "H8 switched off while holding: exact silence after the fade");
        feed(offHeld, 60, true);
        check(feed(kHold, 60, false) > 0.05 && stage.holding(), "H9 switched on with HOLD pressed: it takes what was just played");
    }

    { // ---------------- long hold, clicks
        const double sr = 48000.0;
        for (const int block : {64, 512}) {
            const int kPress = 512 * 60, kTotal = kPress + 48000 * 121;
            const auto r = play(sr, 2, kTotal, block, {{0, kReady}, {kPress, kHold}}, [&](int i, int c) { return i < kPress ? chord(sr, i, c) : 0.0f; });
            const size_t from = static_cast<size_t>(kPress) + 9600;
            const double first = rms(r.out[0], from, from + 48000), top = peak(r.out[0], from, from + 48000);
            double worst = 0.0, rise = -100.0;
            for (size_t k = from; k + 48000 <= r.out[0].size(); k += 48000) {
                worst = std::max(worst, std::abs(db(rms(r.out[0], k, k + 48000) / first)));
                rise = std::max(rise, db(peak(r.out[0], k, k + 48000) / top));
            }
            check(worst <= 1.0 && rise <= 3.0 && first > 0.02, "L1 held for two minutes (block " + juce::String(block) + ")",
                  "level within " + juce::String(worst, 2) + " dB, peak " + juce::String(rise, 2) + " dB");
        }
        double worst = 0.0;
        for (int phase = 0; phase < 8; ++phase) {
            const int press = 64 * (600 + phase * 7), up = press + 64 * 750, stop = up + 64 * 1500, end = stop + 48000;
            auto tone = [&](int i, int) { return static_cast<float>(0.2 * std::sin(kTwoPi * 659.26 * i / sr)); };
            const Stage::Params quick{true, true, 100, 5, 20}, ready{true, false, 100, 5, 20};
            const auto r = play(sr, 2, end, 64, {{0, ready, true}, {press, quick, true}, {up, ready, true}, {up + 64 * 700, quick, true}, {stop, quick, false}}, tone);
            const auto a = static_cast<size_t>(press), u = static_cast<size_t>(up);
            const double calm = std::max(step(r.out[0], a - 9600, a), step(r.out[0], u - 9600, u));
            worst = std::max(worst, step(r.out[0], a, r.out[0].size()) / calm);
        }
        check(worst <= 1.25, "L2 no click at press, letting go and stop, shortest times", juce::String(worst, 3) + " x steady");
    }

    { // ---------------- card
        buzzrig::EffectCard card(buzzrig::spectralFreezeCardSpec());
        card.setBox({0, 0, 352, 480});
        juce::StringArray wrong;
        for (const auto& p : buzzrig::card::spectralFreezeModuleDesc().params)
            if (card.control(p.id) == nullptr) wrong.add(p.id);
        for (const auto& a : card.spec().controls) {
            if (!juce::Rectangle<int>(0, 0, 352, 480 - 34).contains(a.bounds)) wrong.add(a.id + " outside");
            for (const auto& b : card.spec().controls)
                if (&a != &b && a.bounds.intersects(b.bounds)) wrong.add(a.id + "/" + b.id);
        }
        check(wrong.isEmpty(), "U1 one control for every parameter, inside the card, none on another", wrong.joinIntoString(" "));
        using H = buzzrig::HoldStatus;
        auto* status = dynamic_cast<H*>(card.control("status"));
        check(status != nullptr && H::stateOf(false, true, false) == H::State::Off && H::stateOf(true, false, false) == H::State::Ready
                  && H::stateOf(true, true, true) == H::State::Holding && H::stateOf(true, true, false) == H::State::Empty, "U2 states of the read-out");
        juce::StringArray cut;
        for (const auto s : {H::State::Off, H::State::Ready, H::State::Holding, H::State::Empty}) {
            if (status == nullptr) break;
            status->setState(s);
            if (juce::GlyphArrangement::getStringWidth(buzzrig::tokens::typography::monoFont(10.0f, true), status->hint()) > static_cast<float>(status->getWidth() - 16)) cut.add(status->hint());
        }
        check(cut.isEmpty(), "U3 the hints fit", cut.joinIntoString("; "));
    }
    check(g_allocs.load() == 0, "R1 no operator new in process()", juce::String(g_allocs.load()));

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
