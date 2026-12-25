// buzzrig_ir_ball_connect_test - v3 card 11-ir-sphere: the IR ball in the real processor. The weights themselves are covered by
// buzzrig_ir_sphere_test, the view by buzzrig_ir_sphere_ui_test.
//   buzzrig_ir_ball_connect_test                                     the rules
//   buzzrig_ir_ball_connect_test --loud ir1.wav .. ir6.wav g.wav ..  loudness on real IRs after ALIGN and APPLY of the plug-in
//
// Acceptance, fixed before the first run. "Cab chain" = every other section off.
//   * the 4 parameters stand together with hint 15, only lower hints in front of them, only higher ones behind, off by default; while the ball is off its three knobs change no bit (P);
//   * on: the output is sqrt(N) * sum(share * slot alone with its own Level, Pan, Phase, Delay, filters) within 1e-5, for 1..6 slots,
//     Mute and Solo, 44.1/48/96 kHz, blocks 1/64/512/4096; FOCUS 0 % is the mix without the ball within 1e-5 (L);
//   * on, off, jumps of angle and FOCUS, 179 -> -179 degrees, Mute, Solo, On with the ball on, under a 110 Hz sine: largest sample step
//     <= 1.1 x the largest one of the steady renders before and after (C);
//   * six equal IRs: while the ball spins 2 turns a second the level stays within 0.1 dB; when slots join or leave it never falls
//     more than 1 dB below the quieter of the two steady levels nor rises more than 1 dB above the louder one (C);
//   * 179 -> -179 degrees: every sample lies between the two steady renders, 1e-6: no way through the front (C). The first version of
//     this bound (a tenth of the difference to rotation 0) also counted the 2 degrees themselves, 0.0012 of 0.0104, and failed on that;
//   * no operator new or delete in processBlock (C);
//   * save, open, save: the same bytes; an older session over a turned ball that is on: off, defaults, sounds as a new instance; a
//     factory program: off; sides A/B keep their own ball; a user preset brings it back; a learned CC turns it (R);
//   * real IRs of one cabinet after APPLY (--loud): loudness at any rotation within 1 dB of the mean over all rotations, any FOCUS and
//     slots. Very different cabinets: within 3 dB, what a linear crossfade of unrelated signals does (LOUD). First run: failed, up to
//     4.4 dB, because the slots alone were up to 6 dB apart: the ball multiplies the LEVELs, it does not even them out. Since then
//     measured against the same bounds with every LEVEL at 0 dB, after MATCH LEVELS of the plug-in (11-mir-level: once this guitar was
//     played, once nothing) and with the slots set exactly equally loud on this guitar.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/IrSphere.h"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
using buzzrig::DualCabIR;
using buzzrig::IrSphere;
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
using Out = std::vector<float>;
constexpr int kSlots = DualCabIR::kNumSlots;
juce::File g_temp;

float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
const auto& slot(int i) { return P::kCabSlots[static_cast<size_t>(i)]; }
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
juce::MemoryBlock blockOf(const juce::XmlElement& xml) {
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(xml, m);
    return m;
}
bool pump(BuzzRigProcessor& p, const std::function<bool()>& done, int timeoutMs = 20000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
    }
    return true;
}
bool cabPending(BuzzRigProcessor& p) {
    for (int i = 0; i < kSlots; ++i)
        if (p.isCabIrLoadPending(i)) return true;
    return false;
}
void settle(BuzzRigProcessor& p) {
    pump(p, [&] { return !p.getAbStatus().busy && !cabPending(p); });
    const auto t0 = juce::Time::getMillisecondCounter();
    pump(p, [&] { return juce::Time::getMillisecondCounter() - t0 >= 30; }); // completions
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) {
    p.setStateInformation(m.getData(), static_cast<int>(m.getSize()));
    settle(p);
}
void cabChain(BuzzRigProcessor& p) {
    for (const char* id : {P::kAmpSecOn, P::kSecPreFxOn, P::kSecPitchOn, P::kSecDriveOn, P::kSecModOn, P::kEqSecOn, P::kPostFxSecOn}) set(p, id, 0.0f);
    set(p, P::kGateThresh, -96.0f);
}

using Signal = float (*)(long long, double);
float plucks(long long i, double sr) {
    const double t = static_cast<double>(i % 9000) / sr;
    return static_cast<float>(0.2 * std::exp(-t * 6.0) * (std::sin(690.0 * t) + 0.4 * std::sin(2070.0 * t)));
}
float sine(long long i, double sr) { return 0.1f * static_cast<float>(std::sin(6.283185307179586 * 110.0 * static_cast<double>(i) / sr)); }

struct Player {
    BuzzRigProcessor& p;
    double sr;
    int block;
    Signal in;
    long long pos = 0;
    Out out; // left, right, left, ...
    Player(BuzzRigProcessor& proc, double rate, int blockSize, Signal signal = plucks) : p(proc), sr(rate), block(blockSize), in(signal) {
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
    }
    void run(int total) {
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        for (int done = 0; done < total;) {
            const int n = std::min(block, total - done);
            buf.setSize(2, n, false, false, true);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c) buf.setSample(c, i, in(pos + i, sr));
            g_armed = true;
            p.processBlock(buf, midi);
            g_armed = false;
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c) out.push_back(buf.getSample(c, i));
            pos += n;
            done += n;
        }
    }
    void runUntilLoaded() { // files arrive while it plays
        for (int guard = 0; guard < 4000; ++guard) {
            run(block);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
            p.performHousekeeping();
            if (!cabPending(p)) break;
        }
    }
};
Out render(const juce::MemoryBlock& state, double sr = 48000.0, int block = 512, int total = 24000, Signal in = plucks) { // a new start of the plugin
    BuzzRigProcessor p;
    load(p, state);
    Player player(p, sr, block, in);
    player.run(total);
    return player.out;
}
double maxDiff(const Out& a, const Out& b, size_t from = 0) {
    if (a.size() != b.size()) return 1.0e9;
    double d = 0.0;
    for (size_t i = from; i < a.size(); ++i) d = std::max(d, std::abs(static_cast<double>(a[i]) - b[i]));
    return d;
}
double peak(const Out& v) {
    double m = 0.0;
    for (float x : v) m = std::max(m, std::abs(static_cast<double>(x)));
    return m;
}
double maxStep(const Out& v, size_t from, size_t to) {
    double m = 0.0;
    for (size_t i = std::max<size_t>(from, 2); i < std::min(to, v.size()); ++i) m = std::max(m, std::abs(static_cast<double>(v[i]) - v[i - 2]));
    return m;
}

juce::File irFile(int i, const juce::String& dir = "six") { return g_temp.getChildFile(dir).getChildFile("ir " + DualCabIR::getSlotName(i) + ".wav"); }
void writeIr(const juce::File& file, int seed, int length = 2400) { // stereo, decaying noise behind a click
    file.getParentDirectory().createDirectory();
    juce::AudioBuffer<float> ir(2, length);
    juce::Random random(1000 + seed);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            ir.setSample(c, i, (i == 0 ? 0.7f : 0.0f) + 0.25f * (random.nextFloat() * 2.0f - 1.0f) * std::exp(-6.0f * static_cast<float>(i) / static_cast<float>(length)));
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), 48000.0, 2, 24, {}, 0));
    writer->writeFromAudioSampleBuffer(ir, 0, length);
}
void pick(BuzzRigProcessor& p, int i, const juce::File& file) { p.loadCabIrFileAsync(i, file, "IR " + DualCabIR::getSlotName(i), 100 + i, 200 + i); }

// Six files, every knob of a slot away from its default and different from slot to slot.
juce::MemoryBlock sixSlots() {
    BuzzRigProcessor p;
    cabChain(p);
    for (int i = 0; i < kSlots; ++i) {
        writeIr(irFile(i), i);
        pick(p, i, irFile(i));
        const auto k = static_cast<float>(i);
        set(p, slot(i).level, -1.0f - k);
        set(p, slot(i).pan, -0.5f + 0.2f * k);
        set(p, slot(i).delay, 0.37f * k);
        set(p, slot(i).phase, i % 2 == 0 ? 0.0f : 1.0f);
        set(p, slot(i).hpf, 40.0f + 10.0f * k);
        set(p, slot(i).lpf, 9000.0f + 1000.0f * k);
    }
    settle(p);
    return stateOf(p);
}
juce::MemoryBlock with(const juce::MemoryBlock& state, std::initializer_list<std::pair<const char*, float>> values) {
    BuzzRigProcessor p;
    load(p, state);
    for (const auto& [id, v] : values) set(p, id, v);
    return stateOf(p);
}


struct Pose { float on = 1.0f, rotation = 0.0f, tilt = 0.0f, focus = 50.0f; };
void turn(BuzzRigProcessor& p, const Pose& b) {
    set(p, P::kIrBallOn, b.on);
    set(p, P::kIrBallRotation, b.rotation);
    set(p, P::kIrBallTilt, b.tilt);
    set(p, P::kIrBallFocus, b.focus);
}
constexpr std::array<const char*, 4> kFour{P::kIrBallOn, P::kIrBallRotation, P::kIrBallTilt, P::kIrBallFocus};

// ---------------- P: parameters
void parameters(const juce::MemoryBlock& state) {
    BuzzRigProcessor p;
    const auto& all = p.getParameters();
    int first = 0, highest = 0, lowest = 99;
    while (first < all.size() && dynamic_cast<juce::RangedAudioParameter*>(all[first])->getParameterID() != kFour[0]) ++first;
    bool good = first + 4 <= all.size();
    for (int i = 0; i < all.size(); ++i) {
        const auto* prm = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        if (i < first) highest = std::max(highest, prm->getVersionHint());
        else if (i >= first + 4) lowest = std::min(lowest, prm->getVersionHint());
        else good = good && prm->getParameterID() == kFour[static_cast<size_t>(i - first)] && prm->getVersionHint() == 15;
    }
    check(good && highest < 15 && lowest > 15, "P1 the four parameters together, hint 15, lower ones before and higher ones after", juce::String(highest) + " / " + juce::String(lowest));
    check(get(p, P::kIrBallOn) < 0.5f && get(p, P::kIrBallRotation) == 0.0f && get(p, P::kIrBallTilt) == 0.0f && get(p, P::kIrBallFocus) == 50.0f, "P2 off, 0, 0, 50 % by default");
    const auto plain = render(state);
    const auto turned = render(with(state, {{P::kIrBallRotation, 77.0f}, {P::kIrBallTilt, -120.0f}, {P::kIrBallFocus, 100.0f}}));
    check(peak(plain) > 0.01 && plain == turned, "P3 switched off, its knobs change no bit");
}

// ---------------- L: the law
void law(const juce::MemoryBlock& state) {
    juce::Random random(3);
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const auto tag = " (" + juce::String(sr / 1000.0, 1) + " kHz)";
        const int total = 12288;
        std::array<Out, kSlots> alone;
        for (int only = 0; only < kSlots; ++only) {
            BuzzRigProcessor p;
            load(p, state);
            for (int i = 0; i < kSlots; ++i) set(p, slot(i).on, i == only ? 1.0f : 0.0f);
            Player player(p, sr, 512);
            player.run(total);
            alone[static_cast<size_t>(only)] = player.out;
        }
        double worst = 0.0, flat = 0.0;
        juce::String where;
        for (int n = 0; n < 14; ++n) {
            const Pose b{1.0f, std::round(random.nextFloat() * 3600.0f - 1800.0f) / 10.0f, std::round(random.nextFloat() * 3600.0f - 1800.0f) / 10.0f, n % 4 == 3 ? 100.0f : 20.0f * static_cast<float>(n % 5)};
            BuzzRigProcessor p;
            load(p, state);
            std::array<bool, 6> plays{};
            const int count = 1 + n % 6; // so many slots, silenced in turn by On, Mute and Solo
            for (int i = 0; i < kSlots; ++i) plays[static_cast<size_t>((i + n) % 6)] = i < count;
            const bool bySolo = n % 3 == 2;
            for (int i = 0; i < kSlots; ++i) {
                const bool on = plays[static_cast<size_t>(i)];
                if (bySolo) set(p, slot(i).solo, on ? 1.0f : 0.0f);
                else if (!on) set(p, n % 3 == 0 ? slot(i).on : slot(i).mute, n % 3 == 0 ? 0.0f : 1.0f);
            }
            turn(p, b);
            const int block = std::array{1, 64, 512, 4096}[static_cast<size_t>(n % 4)];
            Player player(p, sr, block);
            player.run(total);
            const auto w = IrSphere::weights(plays, b.rotation, b.tilt, b.focus * 0.01);
            Out want(player.out.size(), 0.0f);
            for (size_t i = 0; i < 6; ++i)
                for (size_t k = 0; k < want.size(); ++k) want[k] += alone[i][k] * w[i] * std::sqrt(static_cast<float>(count));
            const double d = maxDiff(player.out, want);
            if (d > worst) { worst = d; where = juce::String(count) + " slots, block " + juce::String(block); }
            if (peak(player.out) < 0.001) worst = 1.0;
            if (n < 6) {
                set(p, P::kIrBallFocus, 0.0f);
                Player zero(p, sr, block);
                zero.run(total);
                set(p, P::kIrBallOn, 0.0f);
                Player off(p, sr, block);
                off.run(total);
                flat = std::max(flat, maxDiff(zero.out, off.out));
            }
        }
        check(worst <= 1.0e-5, "L1 sqrt(N) x the shares of the ball x the slots alone, 1 to 6 slots, On / Mute / Solo, blocks 1/64/512/4096" + tag, juce::String(worst, 9) + " " + where);
        check(flat <= 1.0e-5, "L2 FOCUS 0 % = without the ball" + tag, juce::String(flat, 9));
    }
}

// ---------------- C: changes under sound
Out sixEqual(const std::function<void(BuzzRigProcessor&)>& before, const std::function<void(BuzzRigProcessor&, long long)>& at, int block, int total) {
    static juce::MemoryBlock state;
    if (state.getSize() == 0) {
        BuzzRigProcessor p;
        cabChain(p);
        writeIr(g_temp.getChildFile("equal.wav"), 5, 600);
        for (int i = 0; i < kSlots; ++i) pick(p, i, g_temp.getChildFile("equal.wav"));
        for (int i = 0; i < 2; ++i) { set(p, slot(i).pan, 0.0f); set(p, slot(i).hpf, 20.0f); set(p, slot(i).lpf, 20000.0f); set(p, slot(i).delay, 0.0f); }
        settle(p);
        state = stateOf(p);
    }
    BuzzRigProcessor p;
    load(p, state);
    // B takes what is left of A: its microphone knobs as in A, C..F have none. So the slots compared below are C..F and one of the pair.
    set(p, P::kCabBMicPos, get(p, P::kCabAMicPos));
    set(p, P::kCabBMicDist, get(p, P::kCabAMicDist));
    if (before) before(p);
    Player player(p, 48000.0, block, sine);
    while (player.pos < total) {
        if (at) at(p, player.pos);
        player.run(block);
    }
    return player.out;
}
// Level of a 110 Hz sine in windows of one period, dB; from `from` samples on.
std::vector<double> levels(const Out& v, size_t from) {
    std::vector<double> out;
    const size_t n = 4800 / 11 + 1; // 110 Hz at 48 kHz: 436.4 samples
    for (size_t i = from; i + n <= v.size() / 2; i += n / 4) {
        double re = 0.0, im = 0.0;
        for (size_t k = 0; k < n; ++k) {
            const double a = 6.283185307179586 * 110.0 / 48000.0 * static_cast<double>(k), w = 1.0 - std::cos(6.283185307179586 * static_cast<double>(k) / static_cast<double>(n));
            re += w * v[2 * (i + k)] * std::cos(a);
            im += w * v[2 * (i + k)] * std::sin(a);
        }
        out.push_back(10.0 * std::log10(re * re + im * im + 1.0e-30));
    }
    return out;
}

void changes(const juce::MemoryBlock& state) {
    struct Case { const char* name; Pose from, to; std::vector<std::pair<const char*, float>> before, act; };
    const Pose off{0.0f, 40.0f, 25.0f, 90.0f}, a{1.0f, 40.0f, 25.0f, 90.0f}, b{1.0f, -120.0f, 80.0f, 90.0f};
    const std::vector<Case> cases{
        {"on", off, a, {}, {}}, {"off", a, off, {}, {}}, {"another place", a, b, {}, {}},
        {"FOCUS 0 to 100", {1.0f, 40.0f, 25.0f, 0.0f}, {1.0f, 40.0f, 25.0f, 100.0f}, {}, {}},
        {"179 to -179", {1.0f, 179.0f, 10.0f, 80.0f}, {1.0f, -179.0f, 10.0f, 80.0f}, {}, {}},
        {"C mute", a, a, {}, {{"cabCMute", 1.0f}}}, {"E solo", a, a, {}, {{"cabESolo", 1.0f}}}, {"E solo off", a, a, {{"cabESolo", 1.0f}}, {{"cabESolo", 0.0f}}},
        {"D on", b, b, {{"cabDOn", 0.0f}}, {{"cabDOn", 1.0f}}}, {"section off", a, a, {}, {{P::kCabSecOn, 0.0f}}}, {"section on", a, a, {{P::kCabSecOn, 0.0f}}, {{P::kCabSecOn, 1.0f}}},
    };
    const auto put = [](BuzzRigProcessor& p, const std::vector<std::pair<const char*, float>>& v) { for (const auto& [id, x] : v) set(p, id, x); };
    for (const double sr : {44100.0, 48000.0, 96000.0})
        for (const int block : {64, 512}) {
            double worst = 0.0, rest = 0.0;
            juce::String where;
            for (const auto& c : cases) {
                const int half = static_cast<int>(sr) / 2, total = 3 * half;
                auto steady = [&](bool after) {
                    BuzzRigProcessor p;
                    load(p, state);
                    put(p, c.before);
                    turn(p, after ? c.to : c.from);
                    if (after) put(p, c.act);
                    Player player(p, sr, block, sine);
                    player.run(total);
                    return player.out;
                };
                const auto from = steady(false), to = steady(true);
                const double limit = std::max(maxStep(from, static_cast<size_t>(half), from.size()), maxStep(to, static_cast<size_t>(half), to.size()));
                BuzzRigProcessor p;
                load(p, state);
                put(p, c.before);
                turn(p, c.from);
                Player player(p, sr, block, sine);
                player.run(half + 37 * block);
                turn(p, c.to);
                put(p, c.act);
                player.run(total - static_cast<int>(player.pos));
                const auto step = maxStep(player.out, static_cast<size_t>(half), player.out.size()) / limit;
                if (step > worst) { worst = step; where = c.name; }
                rest = std::max(rest, maxDiff(player.out, to, static_cast<size_t>(2 * (total - half / 4))));
            }
            const auto tag = ", " + juce::String(sr / 1000.0, 1) + " kHz, block " + juce::String(block);
            check(worst <= 1.1, "C1 eleven changes under a sine: no click" + tag, juce::String(worst, 4) + " " + where);
            check(rest <= 1.0e-6, "C2 and then as an instance that always was like that" + tag, juce::String(rest, 9));
        }

    // C..F and nobody else: four equal slots
    const auto four = [](BuzzRigProcessor& p) { set(p, P::kCabAOn, 0.0f); set(p, P::kCabBOn, 0.0f); };
    for (const int block : {64, 512}) {
        double off1 = 0.0;
        for (const float focus : {30.0f, 60.0f, 100.0f}) {
            const auto still = levels(sixEqual([&](BuzzRigProcessor& p) { four(p); turn(p, {1.0f, 0.0f, 0.0f, focus}); }, {}, block, 48000), 24000);
            const auto spin = levels(sixEqual([&](BuzzRigProcessor& p) { four(p); turn(p, {1.0f, 0.0f, 0.0f, focus}); }, [&](BuzzRigProcessor& p, long long pos) {
                const double turns = 2.0 * static_cast<double>(pos) / 48000.0; // like the automation of a host, over 180 degrees too
                turn(p, {1.0f, static_cast<float>(std::remainder(turns * 360.0, 360.0)), static_cast<float>(std::remainder(turns * 254.0, 360.0)), focus});
            }, block, 144000), 24000);
            for (const double v : spin) off1 = std::max(off1, std::abs(v - still[0]));
        }
        check(off1 <= 0.1, "C3 equal IRs, two turns a second: the level stands, block " + juce::String(block), juce::String(off1, 4) + " dB");
    }
    double below = 0.0, above = 0.0;
    for (const float focus : {0.0f, 50.0f, 100.0f})
        for (const auto& [id, first] : {std::pair{"cabCMute", 0.0f}, std::pair{"cabCMute", 1.0f}, std::pair{"cabDSolo", 0.0f}, std::pair{"cabDSolo", 1.0f}, std::pair{"cabFOn", 1.0f}, std::pair{"cabFOn", 0.0f}}) {
            const auto level = levels(sixEqual([&, id = id, first = first](BuzzRigProcessor& p) { four(p); turn(p, {1.0f, 10.0f, 20.0f, focus}); set(p, id, first); },
                                               [&, id = id, first = first](BuzzRigProcessor& p, long long pos) { if (pos == 48000 - 48000 % 64) set(p, id, 1.0f - first); }, 64, 96000), 24000);
            const double lo = std::min(level.front(), level.back()), hi = std::max(level.front(), level.back());
            for (const double v : level) { below = std::max(below, lo - v); above = std::max(above, v - hi); }
        }
    check(below <= 1.0 && above <= 1.0, "C4 a slot joins or leaves: no hole and no bump in the level", juce::String(below, 3) + " dB below, " + juce::String(above, 3) + " dB above");

    { // the short way over the back
        const auto at = [&](float first, float then) {
            BuzzRigProcessor p;
            load(p, state);
            turn(p, {1.0f, first, 0.0f, 100.0f});
            Player player(p, 48000.0, 64, sine);
            player.run(24000);
            turn(p, {1.0f, then, 0.0f, 100.0f});
            player.run(24000);
            return player.out;
        };
        const auto jump = at(179.0f, -179.0f), here = at(179.0f, 179.0f), there = at(-179.0f, -179.0f), front = at(0.0f, 0.0f);
        double way = 0.0, wrong = 0.0;
        for (size_t i = 0; i < jump.size(); ++i) {
            const float lo = std::min(here[i], there[i]), hi = std::max(here[i], there[i]);
            way = std::max({way, static_cast<double>(lo - jump[i]), static_cast<double>(jump[i] - hi)});
            if (i > 40000) wrong = std::max({wrong, static_cast<double>(lo - front[i]), static_cast<double>(front[i] - hi)});
        }
        check(way <= 1.0e-6 && wrong > 1.0e-3, "C5 179 to -179 degrees: the short way, not through the front", juce::String(way, 9) + ", the front would be " + juce::String(wrong, 6) + " away");
    }
    check(g_allocs.load() == 0, "C6 no operator new or delete in processBlock, in the whole test", juce::String(g_allocs.load()));
}

// ---------------- R: projects, programs, sides
void rigs(const juce::MemoryBlock& state) {
    const auto turned = with(state, {{P::kIrBallOn, 1.0f}, {P::kIrBallRotation, -123.4f}, {P::kIrBallTilt, 56.7f}, {P::kIrBallFocus, 81.3f}});
    const auto fourOf = [](BuzzRigProcessor& p) { std::array<float, 4> v{}; for (size_t i = 0; i < 4; ++i) v[i] = get(p, kFour[i]); return v; };
    const std::array<float, 4> fresh{0.0f, 0.0f, 0.0f, 50.0f};
    {
        BuzzRigProcessor p;
        load(p, turned);
        const auto v = fourOf(p);
        check(stateOf(p) == turned && v[0] > 0.5f && std::abs(v[1] + 123.4f) < 1.0e-4f && std::abs(v[2] - 56.7f) < 1.0e-4f && std::abs(v[3] - 81.3f) < 1.0e-4f, "R1 save, open, save: the same bytes and values");
        check(render(turned) == render(stateOf(p)) && render(turned) != render(state), "R2 and the same sound");
    }
    {
        auto xml = xmlOf(state);
        for (const char* id : kFour) if (auto* e = xml->getChildByAttribute("id", id)) xml->removeChildElement(e, true);
        const auto old = blockOf(*xml);
        BuzzRigProcessor p, q;
        load(p, turned);
        Player player(p, 48000.0, 512);
        player.run(9600);
        load(p, old);
        load(q, old);
        check(fourOf(p) == fresh && stateOf(p) == stateOf(q), "R3 an older session over a ball that is on: off, the state of a new instance with it");
        player.run(48000);
        Player again(p, 48000.0, 512);
        again.run(24000);
        check(again.out == render(old), "R4 and it sounds as there, bit for bit");
        load(p, turned);
        p.setCurrentProgram(2);
        check(fourOf(p) == fresh && !p.getProgramStatus().modified, "R5 a factory program: off, not marked as changed");
        set(p, P::kIrBallOn, 1.0f);
        check(p.getProgramStatus().modified, "R6 switched on: marked as changed");
    }
    {
        BuzzRigProcessor p;
        load(p, turned);
        p.selectAbSide(1); // a copy
        settle(p);
        turn(p, {0.0f, 10.0f, 20.0f, 30.0f});
        const auto sideB = fourOf(p);
        const auto go = [&](int side) { juce::Thread::sleep(260); p.selectAbSide(side); settle(p); };
        go(0);
        const auto sideA = fourOf(p);
        const bool a = p.getAbStatus().active == 0;
        go(1);
        BuzzRigProcessor q;
        load(q, turned);
        check(a && sideA == fourOf(q) && fourOf(p) == sideB && sideB != sideA, "R7 sides A and B: each its own ball");
        const auto preset = g_temp.getChildFile("ball.xml");
        BuzzRigProcessor r;
        check(q.saveUserPreset(preset).isEmpty() && r.loadUserPreset(preset).isEmpty() && fourOf(r) == sideA, "R8 a user preset brings it back");
    }
    {
        BuzzRigProcessor p;
        load(p, turned);
        p.getMidiLearn().set(20, P::kIrBallRotation);
        p.setRateAndBufferSizeDetails(48000.0, 512);
        p.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::StringArray seen;
        bool good = true;
        for (const auto& [cc, want] : {std::pair{0, -180.0f}, std::pair{127, 180.0f}}) {
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, cc), 0);
            buf.clear();
            p.processBlock(buf, midi);
            p.performHousekeeping();
            good = good && std::abs(get(p, P::kIrBallRotation) - want) < 1.0e-3f;
            seen.add(juce::String(get(p, P::kIrBallRotation), 1));
        }
        check(good, "R9 a learned CC turns the ball from end to end", seen.joinIntoString(" "));
    }
}

// ---------------- LOUD: real IRs
Out kWeighted(const Out& x) { // ITU-R BS.1770 at 48 kHz, mono
    constexpr double c[2][5] = {{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585}, {1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621}};
    Out y = x;
    for (const auto& q : c) {
        double s1 = 0, s2 = 0;
        for (auto& v : y) {
            const double in = v, o = q[0] * in + s1;
            s1 = q[1] * in - q[3] * o + s2;
            s2 = q[2] * in - q[4] * o;
            v = static_cast<float>(o);
        }
    }
    return y;
}
Out g_guitar;
float guitar(long long i, double) { return i < static_cast<long long>(g_guitar.size()) ? g_guitar[static_cast<size_t>(i)] : 0.0f; }
Out monoOf(const Out& stereo) {
    Out m(stereo.size() / 2);
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (stereo[2 * i] + stereo[2 * i + 1]);
    return m;
}
double power(const Out& a, const Out& b) {
    double s = 0.0;
    for (size_t i = 0; i < a.size(); ++i) s += static_cast<double>(a[i]) * b[i];
    return s / static_cast<double>(a.size());
}
int loud(int count, char** paths) {
    if (count < 7) return 2;
    BuzzRigProcessor p;
    cabChain(p);
    for (const auto& [from, to] : {std::pair{P::kCabAPan, P::kCabBPan}, std::pair{P::kCabAMicPos, P::kCabBMicPos}, std::pair{P::kCabAMicDist, P::kCabBMicDist}}) set(p, to, get(p, from));
    for (int i = 0; i < 2; ++i) { set(p, slot(i).level, 0.0f); set(p, slot(i).hpf, 20.0f); set(p, slot(i).lpf, 20000.0f); set(p, slot(i).pan, 0.0f); }
    p.setRateAndBufferSizeDetails(48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    for (int i = 0; i < kSlots; ++i) pick(p, i, juce::File(juce::String::fromUTF8(paths[i])));
    settle(p);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    p.measureCabAlignment();
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    const auto align = p.getCabAlignment();
    p.applyCabAlignment();
    int left = 0;
    bool oneCabinet = true;
    for (size_t i = 0; i < 6; ++i) {
        const auto& s = align.slots[i];
        left += s.fits() ? 0 : 1;
        oneCabinet = oneCabinet && s.match >= 0.9f;
        std::cout << "  " << DualCabIR::getSlotName(static_cast<int>(i)) << " " << juce::File(juce::String::fromUTF8(paths[i])).getFileName() << ": match " << juce::String(s.match, 3) << ", " << juce::String(s.delayMs, 2)
                  << " ms" << (s.inverted ? " inverted" : "") << (s.fits() ? "" : "  LEFT ALONE") << "\n";
    }
    std::cout << "  ALIGN took " << juce::String(ms, 0) << " ms, " << left << " slots left alone\n";
    const auto state = stateOf(p);
    for (int g = 6; g < count; ++g) {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File(juce::String::fromUTF8(paths[g]))));
        if (reader == nullptr) return 2;
        juce::AudioBuffer<float> b(1, static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 20 * 48000)));
        reader->read(&b, 0, b.getNumSamples(), 0, true, false);
        g_guitar.assign(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
        const int total = b.getNumSamples();
        std::array<Out, 6> y;
        for (int only = 0; only < kSlots; ++only) { // every slot alone, through the plug-in
            BuzzRigProcessor q;
            load(q, state);
            for (int i = 0; i < kSlots; ++i) set(q, slot(i).on, i == only ? 1.0f : 0.0f);
            Player player(q, 48000.0, 512, guitar);
            player.run(total);
            y[static_cast<size_t>(only)] = kWeighted(monoOf(player.out));
        }
        std::array<std::array<double, 6>, 6> gram{};
        double least = 1.0;
        for (size_t i = 0; i < 6; ++i) for (size_t j = 0; j < 6; ++j) gram[i][j] = power(y[i], y[j]);
        for (size_t i = 0; i < 6; ++i) for (size_t j = 0; j < 6; ++j) least = std::min(least, gram[i][j] / std::sqrt(gram[i][i] * gram[j][j]));
        juce::StringArray each;
        for (size_t i = 0; i < 6; ++i) each.add(juce::String(10.0 * std::log10(gram[i][i] / gram[0][0]), 1));
        const auto level = [&](const IrSphere::Weights& w, int n) {
            double s = 0.0;
            for (size_t i = 0; i < 6; ++i) for (size_t j = 0; j < 6; ++j) s += static_cast<double>(w[i]) * w[j] * gram[i][j];
            return 10.0 * std::log10(s * n + 1.0e-30);
        };
        std::cout << "  " << juce::File(juce::String::fromUTF8(paths[g])).getFileName() << ": least correlation of two slots " << juce::String(least, 3) << ", slots alone " << each.joinIntoString(" ") << " dB\n";
        const double limit = oneCabinet ? 1.0 : 3.0;
        const auto asPlayed = gram;
        for (const int mode : {0, 1, 2, 3}) { // LEVEL 0 dB; MATCH LEVELS, played and not; exactly
            const bool matched = mode == 3;
            gram = asPlayed;
            juce::String how = matched ? "slots equally loud" : "LEVEL 0 dB";
            if (mode == 1 || mode == 2) {
                BuzzRigProcessor q;
                load(q, state);
                Player player(q, 48000.0, 512, guitar);
                if (mode == 1) player.run(total);
                q.matchCabLevels();
                const auto v = q.getCabLevels();
                std::array<double, 6> gain{};
                juce::StringArray set, left;
                for (size_t i = 0; i < 6; ++i) { gain[i] = std::pow(10.0, 0.05 * get(q, slot(static_cast<int>(i)).level)); set.add(juce::String(get(q, slot(static_cast<int>(i)).level), 1)); }
                for (size_t i = 0; i < 6; ++i) for (size_t j = 0; j < 6; ++j) gram[i][j] *= gain[i] * gain[j];
                for (size_t i = 0; i < 6; ++i) left.add(juce::String(10.0 * std::log10(gram[i][i] / gram[0][0]), 2));
                how = mode == 1 ? "MATCH LEVELS after this guitar" : "MATCH LEVELS, nothing played";
                check(v.state == BuzzRigProcessor::CabAlign::State::Applied && v.heard == (mode == 1), "LOUD " + how, "LEVEL " + set.joinIntoString(" ") + ", then alone " + left.joinIntoString(" ") + " dB");
            }
            if (matched) { // LEVEL of each slot, by hand
                const auto own = gram;
                for (size_t i = 0; i < 6; ++i) for (size_t j = 0; j < 6; ++j) gram[i][j] /= std::sqrt(own[i][i] * own[j][j] / (own[0][0] * own[0][0]));
            }
            double off = 0.0, offSix = 0.0;
            juce::String where;
            for (int bits = 1; bits < 64; ++bits) {
                std::array<bool, 6> m{};
                int n = 0;
                for (size_t i = 0; i < 6; ++i) n += (m[i] = (bits >> i) & 1) ? 1 : 0;
                for (int focus = 0; focus <= 10; ++focus) {
                    double lo = 1e9, hi = -1e9, sum = 0.0, area = 0.0;
                    for (int tilt = -90; tilt <= 90; tilt += 10)
                        for (int rot = 0; rot < 360; rot += 10) {
                            const double db = level(IrSphere::weights(m, rot, tilt, focus / 10.0), n), c = std::cos(tilt * 3.14159265358979 / 180.0) + 1.0e-9;
                            lo = std::min(lo, db); hi = std::max(hi, db); sum += c * std::pow(10.0, db / 10.0); area += c;
                        }
                    const double mean = 10.0 * std::log10(sum / area), d = std::max(hi - mean, mean - lo);
                    if (d > off) { off = d; where = "slots " + juce::String::toHexString(bits) + " FOCUS " + juce::String(focus * 10); }
                    if (bits == 63) offSix = std::max(offSix, d);
                }
            }
            check(off <= limit, juce::String("LOUD any rotation, FOCUS and slots against the mean, ") + how, juce::String(off, 2) + " dB at " + where + ", all six " + juce::String(offSix, 2) + " dB, limit " + juce::String(limit, 0));
            if (mode != 0) continue;
            double model = 0.0; // the calculation against the ball in the plug-in, three places
            for (const Pose& pose : {Pose{1.0f, 0.0f, 0.0f, 50.0f}, Pose{1.0f, 130.0f, -40.0f, 100.0f}, Pose{1.0f, -70.0f, 160.0f, 70.0f}}) {
                BuzzRigProcessor q;
                load(q, state);
                turn(q, pose);
                Player player(q, 48000.0, 512, guitar);
                player.run(total);
                const auto k = kWeighted(monoOf(player.out));
                model = std::max(model, std::abs(10.0 * std::log10(power(k, k)) - level(IrSphere::weights({true, true, true, true, true, true}, pose.rotation, pose.tilt, pose.focus * 0.01), 6)));
            }
            check(model <= 0.05, "LOUD the plug-in plays what is calculated", juce::String(model, 4) + " dB");
        }
    }
    return g_fail == 0 ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1 && juce::String(argv[1]) == "--loud") return loud(argc - 2, argv + 2);
    g_temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-ir-ball-" + juce::String(juce::Time::currentTimeMillis()));
    g_temp.createDirectory();
    const auto state = sixSlots();
    parameters(state);
    law(state);
    changes(state);
    rigs(state);
    g_temp.deleteRecursively();
    std::cout << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
