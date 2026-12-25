// buzzrig_drive_chain_test — v3 card 07-drive-chain (R99): GRIT -> OD -> DIRT -> FUZZ -> SAW in the processor, each with its own switch.
//
// Acceptance bounds, fixed before the first run:
//   * every one of the 32 combinations equals the bare pedals in this order with whole-sample delays for those that are off (1e-5);
//   * one reported latency for all of them, with the section off too; what is off passes the signal bit for bit at that latency;
//   * a switch on a held note, alone and among the other four: largest step <= 1.5 x the larger steady one; off = plain signal after 15 ms;
//   * block size changes nothing; no operator new in processBlock; save, load, save identical.
#include "buzzrig/BuzzRigProcessor.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <new>
#include <string>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

static std::atomic<long> g_allocs{0};
static thread_local bool g_count = false;   // only the audio-calling thread is counted (timers / message thread may allocate)
void* operator new(std::size_t n) { if (g_count) g_allocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { if (g_count) g_allocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int g_pass = 0, g_fail = 0, g_dirty = 0; // g_dirty: blocks that allocated
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n" << std::flush;
}
using Buf = juce::AudioBuffer<float>;
static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { std::cout << "missing parameter " << id << "\n"; ++g_fail; return; }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static double getPlain(juce::AudioProcessorValueTreeState& a, const char* id) {
    auto* p = a.getParameter(id);
    return p ? static_cast<double>(p->convertFrom0to1(p->getValue())) : -1e9;
}
constexpr const char* kOn[5] = {P::kGrindOn, P::kOdOn, P::kDrtOn, P::kFuzzOn, P::kHm2On};
constexpr const char* kName[5] = {"GRIT", "OD", "DIRT", "FUZZ", "SAW"};
static std::string names(int mask) {
    std::string s;
    for (int k = 0; k < 5; ++k) if (mask >> k & 1) s += (s.empty() ? "" : "+") + std::string(kName[k]);
    return s.empty() ? "none" : s;
}
static std::string hz(double sr) { return " @" + std::to_string(static_cast<int>(sr)); }
static void only(BuzzRigProcessor& p, int mask) { // nothing but DRIVE; GRIT in its saturating mode
    auto& a = p.getAPVTS();
    for (auto* id : {P::kPitchSecOn, P::kAmpSecOn, P::kEqSecOn, P::kCabSecOn, P::kPostFxSecOn, P::kDoublerOn}) setPlain(a, id, 0);
    setPlain(a, P::kGateThresh, -96.0);
    setPlain(a, P::kStereoIn, 1);
    setPlain(a, P::kGrindMode, 1);
    for (int k = 0; k < 5; ++k) setPlain(a, kOn[k], mask >> k & 1);
}
static Buf note(int n, double sr, double amp = 0.1) {
    Buf b(2, n);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) b.setSample(c, i, static_cast<float>(amp * std::sin(2.0 * M_PI * (c ? 330.0 : 220.0) * i / sr)));
    return b;
}
// `hook(position)` is called before every block; block 0 = uneven, some longer than prepared.
template <class Hook>
static Buf render(BuzzRigProcessor& p, const Buf& in, double sr, int block, Hook hook) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 534};
    p.setPlayConfigDetails(2, 2, sr, block ? block : 512);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block ? block : 512);
    Buf out(2, in.getNumSamples());
    juce::MidiBuffer midi;
    for (int pos = 0, k = 0; pos < in.getNumSamples(); ++k) {
        const int n = std::min(block ? block : kUneven[k % 7], in.getNumSamples() - pos);
        hook(pos);
        Buf w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, n);
        const long before = g_allocs.load();
        g_count = true;
        p.processBlock(w, midi);
        g_count = false;
        if (g_allocs.load() != before && pos > 0) ++g_dirty;
        for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, w, c, 0, n);
        pos += n;
    }
    return out;
}
static Buf render(BuzzRigProcessor& p, const Buf& in, double sr, int block = 512) { return render(p, in, sr, block, [](int) {}); }
static bool identical(const Buf& a, const Buf& b, int from = 0) {
    for (int c = 0; c < 2; ++c)
        if (std::memcmp(a.getReadPointer(c) + from, b.getReadPointer(c) + from, sizeof(float) * static_cast<size_t>(a.getNumSamples() - from)) != 0) return false;
    return true;
}
static Buf late(const Buf& x, int d) {
    Buf y(2, x.getNumSamples());
    y.clear();
    for (int c = 0; c < 2; ++c) y.copyFrom(c, d, x, c, 0, x.getNumSamples() - d);
    return y;
}
static double maxStep(const Buf& b, int from, int to) {
    double m = 0.0;
    for (int i = std::max(from, 1); i < std::min(to, b.getNumSamples()); ++i) m = std::max(m, static_cast<double>(std::abs(b.getSample(0, i) - b.getSample(0, i - 1))));
    return m;
}
// The bare pedals on their default knobs, one after another.
static Buf bare(const Buf& in, double sr, int mask) {
    constexpr auto d = BuzzRigProcessor::kDriveDelay;
    static BuzzRigProcessor knobs;
    auto k = [](const char* id) { return static_cast<float>(getPlain(knobs.getAPVTS(), id)); };
    Buf x(in);
    const int n = x.getNumSamples();
    if (mask & 1) {
        buzzrig::GrindPedal core;
        core.prepare(sr, d[0]);
        buzzrig::GrindPedal::Parameters g;
        g.on = true; g.mode = 1; g.boostPct = k(P::kGrindBoost); g.trimDb = k(P::kGrindTrim);
        core.process(x.getArrayOfWritePointers(), 2, n, g);
    } else x = late(x, d[0]);
    if (mask & 2) {
        buzzrig::OverdrivePedal core;
        core.prepare(sr);
        core.process(x, true, k(P::kOdDrive) * 0.1f, k(P::kOdTone) * 0.1f, k(P::kOdLevel) * 0.1f, buzzrig::OverdrivePedal::Law::feedback);
    } else x = late(x, d[1]);
    if (mask & 4) {
        buzzrig::DistortionPedal core;
        core.prepare(sr);
        core.process(x, true, k(P::kDrtDist) * 0.1f, k(P::kDrtFilter) * 0.1f, k(P::kDrtLevel) * 0.1f);
    } else x = late(x, d[2]);
    if (mask & 8) {
        buzzrig::FuzzVintage core;
        core.prepare(sr);
        core.process(x.getWritePointer(0), x.getWritePointer(1), n);
    } else x = late(x, d[3]);
    if (mask & 16) {
        buzzrig::Hm2Drive core;
        core.prepare(sr);
        core.process(x.getArrayOfWritePointers(), 2, n);
        x.applyGain(std::pow(10.0f, BuzzRigProcessor::kHm2MakeupDb / 20.0f));
    } else x = late(x, d[4]);
    return x;
}
static juce::MemoryBlock stateOf(BuzzRigProcessor& p) { juce::MemoryBlock m; p.getStateInformation(m); return m; }

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    constexpr int kL = BuzzRigProcessor::kDriveLatency;
    const double rates[] = {44100.0, 48000.0, 96000.0};

    { // ---------------- parameters and programs
        BuzzRigProcessor p; auto& a = p.getAPVTS();
        auto isOn = [&](const char* id) { return getPlain(a, id) > 0.5; };
        check(a.getParameter("driveLayout") == nullptr && a.getParameter("driveSel") == nullptr, "P1 no layout and no pedal selector");
        check(isOn(P::kOdOn) && !isOn(P::kGrindOn) && !isOn(P::kDrtOn) && !isOn(P::kFuzzOn) && !isOn(P::kHm2On), "P2 a new instance plays OD only");
        std::string wrong;
        for (int i = 0; i < p.getNumPrograms(); ++i) {
            for (auto* id : kOn) setPlain(a, id, 1);
            p.setCurrentProgram(i);
            const bool saw = p.getProgramName(i).startsWith("Saw");
            if (isOn(P::kFuzzOn) || isOn(P::kGrindOn) || isOn(P::kHm2On) != saw || (saw && (isOn(P::kOdOn) || isOn(P::kDrtOn)))) wrong += " " + std::to_string(i);
        }
        check(wrong.empty() && p.getNumPrograms() == 18, "P3 18 programs: FUZZ and GRIT off, SAW only in Saw Rhythm and alone there", wrong);
    }

    { // Host text must round-trip every automation step without changing the saved range.
        BuzzRigProcessor p;
        for (auto id : {P::kFuzzBass, P::kFuzzTreble}) {
            auto* param = p.getAPVTS().getParameter(id);
            bool ok = true;
            for (int i = 0; i <= 240; ++i) {
                const float v = static_cast<float>(i) / 240.0f;
                const auto text = param->getText(v, 0);
                ok &= text.endsWithChar('%') && std::abs(text.getFloatValue() - 100.0f * v) < 0.051f
                    && std::abs(param->getValueForText(text) - v) < 1e-5f
                    && std::abs(param->convertFrom0to1(v) - (24.0f * v - 12.0f)) < 1e-5f;
            }
            check(ok, std::string("FUZZ percent automation: ") + id);
        }
    }

    // ---------------- 32 combinations against the bare pedals, latency
    for (const double sr : rates) {
        const int len = static_cast<int>(0.4 * sr);
        const auto in = note(len, sr, 0.15);
        double worst = 0.0; std::string at, latency;
        int front = 0;
        for (int mask = 0; mask < 32; ++mask) {
            BuzzRigProcessor p; only(p, mask);
            const auto out = render(p, in, sr, mask % 3 == 0 ? 0 : mask % 3 == 1 ? 64 : 512);
            p.performHousekeeping();
            if (mask == 0) {
                front = p.getLatencySamples() - kL; // Transpose
                check(identical(out, late(in, p.getLatencySamples())), "C1 all off: the input at the reported latency, bit for bit" + hz(sr), std::to_string(p.getLatencySamples()));
            }
            if (p.getLatencySamples() != front + kL) latency += " " + names(mask);
            const auto want = bare(late(in, front), sr, mask);
            double d = 0.0;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < len; ++i)
                if (std::abs(want.getSample(c, i)) < 0.88f) // above: the output clipper
                    d = std::max(d, static_cast<double>(std::abs(out.getSample(c, i) - want.getSample(c, i))));
            if (d >= worst) { worst = d; at = names(mask); }
        }
        check(worst <= 1e-5, "C2 32 combinations = the bare pedals in the order of the section" + hz(sr), std::to_string(worst) + " " + at);
        check(latency.empty(), "C3 the reported latency does not depend on what is on" + hz(sr), latency);
    }
    for (double sr : rates) {
        for (int mode : {0, 1}) {
            BuzzRigProcessor p;
            only(p, 8 | 16);
            auto& a = p.getAPVTS();
            setPlain(a, P::kFuzzMode, mode);
            setPlain(a, P::kFuzzBass, 12);
            setPlain(a, P::kFuzzTreble, 12);
            setPlain(a, P::kFuzzLevel, 18);
            auto in = note(static_cast<int>(sr / 2), sr, 0.3);
            in.clear(0, 0, in.getNumSamples()); // peak on the right, before SAW and the output clipper
            render(p, in, sr, 0);
            const auto peak = p.consumeFuzzPeak();
            auto x = late(in, p.getLatencySamples() - BuzzRigProcessor::kDriveDelay[4]
                              - BuzzRigProcessor::kDriveDelay[3]);
            buzzrig::FuzzVintage core;
            buzzrig::FuzzVintage::Parameters knobs;
            knobs.mode = static_cast<buzzrig::FuzzVintage::Mode>(mode);
            knobs.bassDb = knobs.trebleDb = 12;
            knobs.levelDb = 18;
            core.prepare(sr);
            core.setParameters(knobs);
            core.reset();
            core.process(x.getWritePointer(0), x.getWritePointer(1), x.getNumSamples());
            check(peak > 1.0f && std::abs(peak - x.getMagnitude(0, x.getNumSamples())) < 1e-5f
                      && p.consumeFuzzPeak() == 0.0f,
                  "FUZZ peak before SAW, read once" + hz(sr), std::to_string(peak));
            only(p, 16);
            render(p, in, sr);
            check(p.consumeFuzzPeak() == 0.0f, "FUZZ off: no peak" + hz(sr));
        }
    }
    { // GRIT: only the oversampled voicings bring the delay themselves
        std::string wrong;
        for (int mode = 0; mode < 3; ++mode)
            for (const bool sat : {false, true}) {
                buzzrig::GrindPedal plain, aligned;
                plain.prepare(48000.0); aligned.prepare(48000.0, 4);
                buzzrig::GrindPedal::Parameters g; g.on = true; g.mode = mode; g.saturation = sat;
                auto x = note(9600, 48000.0), y = x;
                plain.process(x.getArrayOfWritePointers(), 2, 9600, g);
                aligned.process(y.getArrayOfWritePointers(), 2, 9600, g);
                if (!identical(late(x, mode > 0 && sat ? 0 : 4), y, 4800)) wrong += " " + std::to_string(mode) + (sat ? " sat" : " clean");
            }
        check(wrong.empty(), "C4 GRIT aligned: every voicing as before, only later", wrong);
    }

    // ---------------- the switches of the section
    for (const char* id : {P::kSecDriveOn, P::kPreFxSecOn}) {
        const bool hard = id == P::kPreFxSecOn;
        const double sr = 48000.0; const int len = 48000, off = 16384, on = 32768;
        const auto in = note(len, sr);
        BuzzRigProcessor p; only(p, 31);
        const auto out = render(p, in, sr, 64, [&](int pos) { if (pos == off) setPlain(p.getAPVTS(), id, 0); if (pos == on) setPlain(p.getAPVTS(), id, 1); });
        const auto dry = late(in, p.getLatencySamples());
        bool plain = true;
        for (int i = off + (hard ? 0 : 720 + kL + 2); i < on; ++i) plain = plain && juce::exactlyEqual(out.getSample(0, i), dry.getSample(0, i));
        setPlain(p.getAPVTS(), id, 0); p.performHousekeeping();
        const int latency = p.getLatencySamples();
        setPlain(p.getAPVTS(), id, 1); p.performHousekeeping();
        const double steady = std::max(maxStep(out, off - 4800, off), maxStep(out, on - 4800, on)), back = maxStep(out, on - 2, len);
        check(plain && latency == p.getLatencySamples(), std::string("X1 ") + id + " off: the input, at the same latency" + (hard ? ", from the first sample" : ", after 15 ms"));
        check(back <= 1.5 * steady, std::string("X2 ") + id + " returns without a click or a hole", std::to_string(back / steady) + " x steady");
    }

    // ---------------- each switch on a held note, alone and with the other four on
    for (const bool among : {false, true}) {
        double worst = 0.0, settled = 0.0; std::string at; bool dryAfter = true, blocks = true;
        for (const double sr : rates)
            for (int k = 0; k < 5; ++k)
                for (int phase = 0; phase < 4; ++phase) {
                    const int half = static_cast<int>(0.5 * sr) / 64 * 64, a = half + 64 * phase, b = a + half, len = b + half, w = static_cast<int>(0.1 * sr);
                    const auto in = note(len, sr);
                    BuzzRigProcessor p; only(p, among ? 31 : 1 << k);
                    auto hook = [&](int pos) { if (pos == a) setPlain(p.getAPVTS(), kOn[k], 0); if (pos == b) setPlain(p.getAPVTS(), kOn[k], 1); };
                    const auto out = render(p, in, sr, 64, hook);
                    const double before = maxStep(out, a - w, a), without = maxStep(out, b - w, b), after = maxStep(out, len - w, len);
                    const double now = std::max(maxStep(out, a, b) / std::max(before, without), maxStep(out, b, len) / std::max(without, after));
                    if (now > worst) { worst = now; at = kName[k] + hz(sr); }
                    settled = std::max(settled, std::abs(20.0 * std::log10(after / before)));
                    if (!among) {
                        const auto dry = late(in, p.getLatencySamples());
                        for (int i = a + static_cast<int>(0.015 * sr) + kL + 2; i < b; ++i) dryAfter = dryAfter && juce::exactlyEqual(out.getSample(0, i), dry.getSample(0, i));
                    }
                    if (phase == 0) blocks = blocks && identical(out, render(p, in, sr, 32, hook)); // the hook left the pedal on
                }
        const std::string how = among ? " among the others" : " alone";
        check(worst <= 1.5, "S1 on and off, each pedal" + how + ": no click", std::to_string(worst) + " x steady, " + at);
        check(settled <= 0.5, "S2 the same sound when it is back," + how, std::to_string(settled) + " dB");
        check(blocks, "S3 blocks of 64 and of 32: the same samples," + how);
        if (!among) check(dryAfter, "S4 off: the plain signal 15 ms later, bit for bit");
    }

    { // ---------------- state, a new start
        BuzzRigProcessor a, b;
        only(a, 31);
        for (const auto& [id, v] : {std::pair{P::kFuzzMode, 1.0}, {P::kFuzzAmount, 77.0}, {P::kFuzzBass, 3.5}, {P::kHm2Treble, 70.0}}) setPlain(a.getAPVTS(), id, v);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        const bool equal = stateOf(b) == saved;
        const auto in = note(24000, 48000.0);
        const auto x = render(a, in, 48000.0);
        check(equal && identical(x, render(b, in, 48000.0)), "Z1 save, load, save: identical, the same sound");
        check(identical(x, render(a, in, 48000.0)), "Z2 prepareToPlay again: the first run");
        auto xml = BuzzRigProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        int removed = 0;
        for (auto* id : {P::kGrindOn, P::kFuzzOn, P::kHm2On})
            if (auto* e = xml->getChildByAttribute("id", id)) { xml->removeChildElement(e, true); ++removed; }
        juce::MemoryBlock cut;
        juce::AudioProcessor::copyXmlToBinary(*xml, cut);
        b.setStateInformation(cut.getData(), static_cast<int>(cut.getSize()));
        bool off = removed == 3;
        for (auto* id : {P::kGrindOn, P::kFuzzOn, P::kHm2On}) off = off && getPlain(b.getAPVTS(), id) < 0.5;
        check(off, "Z3 a file without the switches: GRIT, FUZZ and SAW off");
    }

    { // ---------------- real time: everything moves
        g_dirty = 0;
        bool finite = true;
        for (const int block : {0, 64, 512}) {
            BuzzRigProcessor p; only(p, 31);
            auto& a = p.getAPVTS();
            int step = 0;
            const auto out = render(p, note(96000, 48000.0, 0.5), 48000.0, block, [&](int) {
                ++step;
                setPlain(a, kOn[step % 5], step / 5 % 2);
                if (step % 11 == 0) setPlain(a, P::kGrindMode, step / 11 % 3);
                if (step % 13 == 0) setPlain(a, P::kFuzzMode, step / 13 % 2);
                if (step % 29 == 0) setPlain(a, P::kSecDriveOn, step / 29 % 2);
                if (step % 47 == 0) setPlain(a, P::kPreFxSecOn, step / 47 % 2);
            });
            for (int i = 0; i < out.getNumSamples(); ++i) finite = finite && std::isfinite(out.getSample(0, i)) && std::abs(out.getSample(0, i)) <= 1.0f;
        }
        check(g_dirty == 0, "R1 no operator new in processBlock", std::to_string(g_dirty) + " blocks");
        check(finite, "R2 output finite");
    }
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
