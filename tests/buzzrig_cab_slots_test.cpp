// buzzrig_cab_slots_test - the six IR slots of DualCabIR (v3 card 11-mir-dsp). Criteria, written before the code:
//   * the sum is 1/sqrt(N) over the N slots that sound; a muted, un-soloed or empty slot is the same as one that is off;
//   * On / Off, Mute, Solo and an IR arriving in an empty slot make no step on a sine (<= 1.1 of the settled one) and
//     leave less than -40 dB above 2 kHz;
//   * a slot that is off makes no convolution call once it has rung out, and comes back without its old tail;
//   * a missing or broken file is reported, the other slots play on, bit for bit;
//   * no new / delete inside process(); 44.1 / 48 / 96 kHz, any block size, mono and stereo.
// The pair A + B against the code before the card: iterations/11-mir-dsp/pair-hash.sh. Exit code 0 = all PASS.

#include "buzzrig/dsp/DualCabIR.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <string>
#include <thread>
#include <vector>

thread_local bool g_count = false;
thread_local int g_heap = 0;

void* operator new(std::size_t n) {
    if (g_count) ++g_heap;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept {
    if (g_count && p != nullptr) ++g_heap;
    std::free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

namespace {

using buzzrig::CabChannelParams;
using buzzrig::DualCabIR;
using Vec = std::vector<float>;
constexpr int kSlots = DualCabIR::kNumSlots;
constexpr double kStepMargin = 1.1, kHighDb = -40.0;

int g_fail = 0, g_pass = 0;
void check(bool ok, const std::string& what, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
std::string str(double v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.3g", v);
    return text;
}

juce::File g_dir;
std::vector<juce::File> g_irs; // one per slot, all different; 1, 3, 5 are stereo

juce::File writeIr(const juce::String& name, int channels, int length, double decay, int seed, double sr = 48000.0) {
    juce::AudioBuffer<float> b(channels, length);
    juce::Random r(seed);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < length; ++i)
            b.setSample(c, i, (i == 0 ? 0.9f : 0.2f * (r.nextFloat() * 2.0f - 1.0f)) * static_cast<float>(std::exp(-decay * i / length)));
    const auto f = g_dir.getChildFile(name);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, static_cast<unsigned>(channels), 24, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, length); }
    return f;
}

struct Rig {
    DualCabIR cab;
    DualCabIR::SlotParams p;
    double sr;
    int block, heap = 0, channels = 2;
    juce::int64 pos = 0;
    bool noise = false, silent = false;

    // `loaded` slots get their file and are on.
    explicit Rig(std::vector<int> loaded = {}, double rate = 48000.0, int blockSize = 512, DualCabIR::LevelLaw law = DualCabIR::LevelLaw::rate) : sr(rate), block(blockSize) {
        cab.setLevelLaw(law);
        for (int i = 0; i < kSlots; ++i) {
            auto& s = p[static_cast<size_t>(i)];
            s.enabled = false;
            s.levelDb = -1.5f * static_cast<float>(i);
            s.pan = i % 2 == 0 ? -0.3f : 0.4f;
            s.delayMs = 1.7f * static_cast<float>(i);
            s.phaseInvert = i == 3;
            s.hpfHz = 60.0f + 10.0f * static_cast<float>(i);
        }
        for (int i : loaded) {
            cab.loadCustomIR(i, g_irs[static_cast<size_t>(i)]);
            on(i);
        }
        cab.prepare(sr, block);
    }
    static Vec tail(const Vec& v) { return {v.end() - 8192, v.end()}; }
    CabChannelParams& slot(int i) { return p[static_cast<size_t>(i)]; }
    void on(int i, bool v = true) { slot(i).enabled = v; }

    float input(juce::int64 at) const {
        if (silent) return 0.0f;
        if (noise) return 0.25f * (juce::Random(at * 7919 + 13).nextFloat() * 2.0f - 1.0f);
        return static_cast<float>(0.25 * std::sin(6.283185307179586 * 110.0 * double(at) / sr));
    }
    // Interleaved L R (or mono) of n samples.
    Vec run(int n, const std::function<int()>& size = {}) {
        Vec out;
        out.reserve(static_cast<size_t>(n * channels));
        for (int left = n; left > 0;) {
            const int m = std::min(left, size ? size() : block);
            juce::AudioBuffer<float> b(channels, m);
            for (int i = 0; i < m; ++i, ++pos)
                for (int c = 0; c < channels; ++c) b.setSample(c, i, input(pos));
            g_heap = 0;
            g_count = true;
            cab.process(b, p, true);
            g_count = false;
            heap += g_heap;
            for (int i = 0; i < m; ++i)
                for (int c = 0; c < channels; ++c) out.push_back(b.getSample(c, i));
            left -= m;
        }
        return out;
    }
};

double maxDiff(const Vec& a, const Vec& b) {
    double m = a.size() == b.size() ? 0.0 : 1.0e9;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) m = std::max(m, std::abs(double(a[i]) - double(b[i])));
    return m;
}
double peak(const Vec& a) {
    double m = 0;
    for (float v : a) m = std::max(m, std::abs(double(v)));
    return m;
}
bool finite(const Vec& a) { return std::all_of(a.begin(), a.end(), [](float v) { return std::isfinite(v); }); }

double maxStep(const Vec& stereo) {
    double m = 0;
    for (size_t i = 2; i < stereo.size(); ++i) m = std::max(m, std::abs(double(stereo[i]) - double(stereo[i - 2])));
    return m;
}
// Peak above 2 kHz (8th order) re. the peak of the signal, dB. The first 1000 frames settle the filter.
double highDb(const Vec& stereo, double sr) {
    double worst = 0;
    for (size_t c = 0; c < 2; ++c) {
        std::vector<double> x;
        for (size_t i = c; i < stereo.size(); i += 2) x.push_back(stereo[i]);
        const double w = 6.283185307179586 * 2000.0 / sr, cw = std::cos(w);
        for (double q : {0.5098, 0.6013, 0.9000, 2.5629}) {
            const double al = std::sin(w) / (2 * q), a0 = 1 + al;
            double z1 = 0, z2 = 0;
            for (auto& v : x) {
                const double y = (1 + cw) / 2 / a0 * v + z1;
                z1 = -(1 + cw) / a0 * v + 2 * cw / a0 * y + z2;
                z2 = (1 + cw) / 2 / a0 * v - (1 - al) / a0 * y;
                v = y;
            }
        }
        for (size_t i = 1000; i < x.size(); ++i) worst = std::max(worst, std::abs(x[i]));
    }
    return 20.0 * std::log10(std::max(worst, 1.0e-12) / std::max(peak(stereo), 1.0e-9));
}

// ---- The sum and who is in it ----------------------------------------------------------------------------------------
void sumCases() {
    std::cout << "== The sum\n";
    std::vector<Vec> alone;
    for (int i = 0; i < kSlots; ++i) {
        Rig r({i});
        r.noise = true;
        alone.push_back(r.run(12000));
    }
    const auto expect = [&](const std::vector<int>& who, double k) {
        Vec v(alone[0].size(), 0.0f);
        for (size_t i = 0; i < v.size(); ++i) {
            double s = 0;
            for (int w : who) s += alone[static_cast<size_t>(w)][i];
            v[i] = static_cast<float>(k * s);
        }
        return v;
    };
    for (int n = 1; n <= kSlots; ++n) {
        std::vector<int> who;
        for (int i = 0; i < n; ++i) who.push_back(kSlots - 1 - i); // F first: no slot is special
        Rig r(who);
        r.noise = true;
        const double d = maxDiff(r.run(12000), expect(who, 1.0 / std::sqrt(double(n))));
        check(d <= 1.0e-6 && peak(alone[static_cast<size_t>(n - 1)]) > 0.01, std::to_string(n) + " slots: sum / sqrt(N)", str(d));
    }

    struct Case { const char* name; std::function<void(Rig&)> set; std::vector<int> who; };
    const std::vector<Case> cases{
        {"Mute one of three = off", [](Rig& r) { r.slot(2).mute = true; }, {0, 4}},
        {"Solo one", [](Rig& r) { r.slot(4).solo = true; }, {4}},
        {"Solo two", [](Rig& r) { r.slot(0).solo = r.slot(4).solo = true; }, {0, 4}},
        {"Solo on a slot that is off does nothing", [](Rig& r) { r.on(2, false); r.slot(2).solo = true; }, {0, 4}},
        {"Solo and On on an empty slot do nothing", [](Rig& r) { r.on(5); r.slot(5).solo = true; }, {0, 2, 4}},
        {"Mute wins over Solo: silence", [](Rig& r) { r.slot(2).solo = r.slot(2).mute = true; }, {}},
        {"all muted: silence, not the dry input", [](Rig& r) { for (int i : {0, 2, 4}) r.slot(i).mute = true; }, {}},
    };
    for (const auto& c : cases) {
        Rig r({0, 2, 4});
        r.noise = true;
        c.set(r);
        const auto got = r.run(12000);
        const double d = maxDiff(got, expect(c.who, c.who.empty() ? 0.0 : 1.0 / std::sqrt(double(c.who.size()))));
        check(d <= 1.0e-6, c.name, str(d));
    }
    {
        Rig r;
        r.noise = true;
        r.on(3); // empty
        const auto got = r.run(4096);
        double d = 0;
        for (size_t i = 0; i < got.size(); ++i) d = std::max(d, std::abs(double(got[i]) - double(r.input(static_cast<juce::int64>(i / 2)))));
        check(d == 0.0, "nothing on (an empty slot does not count): the input passes untouched", str(d));
    }
    {
        Rig six({0, 1});
        Rig pair({0, 1});
        six.noise = pair.noise = true;
        const auto a = six.run(12000);
        Vec b;
        for (int at = 0; at < 12000; at += 500) {
            juce::AudioBuffer<float> buf(2, 500);
            for (int i = 0; i < 500; ++i) for (int c = 0; c < 2; ++c) buf.setSample(c, i, pair.input(at + i));
            pair.cab.process(buf, pair.p[0], pair.p[1], true);
            for (int i = 0; i < 500; ++i) for (int c = 0; c < 2; ++c) b.push_back(buf.getSample(c, i));
        }
        check(maxDiff(a, b) <= 1.0e-6, "the two-cab process() is the same engine", str(maxDiff(a, b)));
    }
}

// ---- Switching under sound ---------------------------------------------------------------------------------------------
void switchCases(double sr, int block) {
    const auto at = std::to_string(static_cast<int>(sr)) + "/" + std::to_string(block) + " ";
    const int settle = static_cast<int>(sr / 2), n = static_cast<int>(sr / 4);
    struct Case { const char* name; std::function<void(Rig&)> before, change; };
    const std::vector<Case> cases{
        {"B on", [](Rig& r) { r.on(1, false); }, [](Rig& r) { r.on(1); }},
        {"B off", {}, [](Rig& r) { r.on(1, false); }},
        {"F on, 10 ms Delay", [](Rig& r) { r.on(5, false); r.slot(5).delayMs = 10; }, [](Rig& r) { r.on(5); }},
        {"F off, 10 ms Delay", [](Rig& r) { r.slot(5).delayMs = 10; }, [](Rig& r) { r.on(5, false); }},
        {"Mute", {}, [](Rig& r) { r.slot(2).mute = true; }},
        {"un-Mute", [](Rig& r) { r.slot(2).mute = true; }, [](Rig& r) { r.slot(2).mute = false; }},
        {"Solo", {}, [](Rig& r) { r.slot(5).solo = true; }},
        {"un-Solo", [](Rig& r) { r.slot(5).solo = true; }, [](Rig& r) { r.slot(5).solo = false; }},
        {"Solo moves", [](Rig& r) { r.slot(5).solo = true; }, [](Rig& r) { r.slot(5).solo = false; r.slot(1).solo = true; }},
        {"all off", {}, [](Rig& r) { for (auto& s : r.p) s.enabled = false; }},
        {"all on", [](Rig& r) { for (auto& s : r.p) s.enabled = false; }, [](Rig& r) { for (int i : {0, 1, 2, 5}) r.on(i); }},
        {"C loses its IR", {}, [](Rig& r) { r.cab.clearCustomIR(2); }},
        {"D gets an IR", [](Rig& r) { r.on(3); }, [](Rig& r) { r.cab.loadCustomIR(3, g_irs[3]); }},
    };
    double worstStep = 0, worstHigh = -300;
    std::string stepAt, highAt;
    int heap = 0;
    for (const auto& c : cases) {
        const auto make = [&] {
            auto r = std::make_unique<Rig>(std::vector<int>{0, 1, 2, 5}, sr, block);
            if (c.before) c.before(*r);
            return r;
        };
        const auto a = make(), b = make(), live = make();
        a->run(settle);
        c.change(*b);
        b->run(settle);
        const double still = std::max(maxStep(a->run(n)), maxStep(b->run(n)));
        for (int k = 0; k < 4; ++k) { // at four points of the sine
            auto r = make();
            r->run(settle + k * static_cast<int>(sr / 110.0 / 4.0));
            auto got = r->run(static_cast<int>(sr / 16));
            c.change(*r);
            const auto rest = r->run(n);
            got.insert(got.end(), rest.begin(), rest.end());
            heap += r->heap;
            if (maxStep(got) / still > worstStep) { worstStep = maxStep(got) / still; stepAt = c.name; }
            if (highDb(got, sr) > worstHigh) { worstHigh = highDb(got, sr); highAt = c.name; }
        }
    }
    check(worstStep <= kStepMargin, at + "13 changes: no step", str(worstStep) + " of the settled one, " + stepAt);
    check(worstHigh <= kHighDb, at + "13 changes: nothing above 2 kHz", str(worstHigh) + " dB, " + highAt);
    check(heap == 0, at + "13 changes: no new / delete in process()", std::to_string(heap));

    // Faster than the fade, back and forth
    Rig r({0, 1, 2, 5}, sr, block);
    r.run(settle);
    const double still = std::max({maxStep(r.run(n)), maxStep(Rig({0}, sr, block).run(settle)), maxStep(Rig({5}, sr, block).run(settle))});
    Vec all;
    juce::Random rnd(3);
    for (int k = 0; k < 200; ++k) {
        auto& s = r.slot(std::array{0, 1, 2, 5}[static_cast<size_t>(rnd.nextInt(4))]);
        bool& what = std::array<bool*, 3>{&s.enabled, &s.mute, &s.solo}[static_cast<size_t>(rnd.nextInt(3))][0];
        what = !what;
        const auto part = r.run(1 + rnd.nextInt(static_cast<int>(sr * 0.03)));
        all.insert(all.end(), part.begin(), part.end());
    }
    // A lone slot and the dry input are louder than the mix: compare with the largest of them.
    const double limit = kStepMargin * std::max(still, 0.25 * 6.283185307179586 * 110.0 / sr);
    check(finite(all) && maxStep(all) <= limit, at + "200 quick random switches: no step", str(maxStep(all)) + " <= " + str(limit));
}

// ---- What a slot that is off costs, and how it comes back ---------------------------------------------------------------
void idleCases() {
    std::cout << "== Slots that are off\n";
    for (int block : {64, 512}) {
        const auto at = std::to_string(block) + " ";
        Rig r({0, 2, 5}, 48000.0, block);
        r.noise = true;
        const auto runs = [&](int blocks) {
            const auto before = r.cab.convolutionRuns();
            r.run(blocks * block);
            return static_cast<int>(r.cab.convolutionRuns() - before);
        };
        check(runs(10) == 30, at + "three slots on: three convolutions per block");
        r.on(2, false);
        r.run(24000); // the IR is 100 ms
        const int one = runs(10);
        r.slot(0).mute = true;
        r.run(24000);
        const int two = runs(10);
        r.slot(5).mute = true;
        r.run(24000);
        const int three = runs(10);
        check(one == 20 && two == 10 && three == 0, at + "off or muted: no convolution",
              std::to_string(one) + " " + std::to_string(two) + " " + std::to_string(three));

        // Back on: as if it had never played. `fresh` plays its first signal at the same moment.
        Rig fresh({0, 2, 5}, 48000.0, block);
        fresh.noise = true;
        for (int i : {0, 2, 5}) fresh.on(i, false);
        fresh.pos = r.pos - 20 * block;
        fresh.run(20 * block);
        for (Rig* x : {&r, &fresh}) { x->on(0, false); x->on(2); x->on(5, false); x->slot(0).mute = x->slot(5).mute = false; }
        // the dry input fades out in `fresh` only: leave the first 20 ms out
        const auto a = r.run(12000), b = fresh.run(12000);
        const double d = maxDiff(Vec(a.begin() + 2 * 960, a.end()), Vec(b.begin() + 2 * 960, b.end()));
        check(d <= 1.0e-6, at + "a slot comes back without its old tail", str(d));
    }
    {
        // The IR is changed while the slot is off: from its first sample back it is the new one.
        Rig r({0, 2}), want({0, 2});
        want.cab.loadCustomIR(2, g_irs[4]);
        want.cab.prepare(48000.0, 512);
        for (Rig* x : {&r, &want}) { x->noise = true; x->on(2, false); x->run(24064); }
        r.cab.loadCustomIR(2, g_irs[4]);
        r.on(2);
        want.on(2);
        const double d = maxDiff(r.run(12000), want.run(12000));
        check(d <= 1.0e-6, "an IR picked while the slot is off is there at once", str(d));
        r.cab.collectGarbage();
        check(r.cab.liveConvolutions() == 3, "the replaced convolution is freed", std::to_string(r.cab.liveConvolutions()));
    }
    {
        Rig r;
        check(r.cab.liveConvolutions() == 2, "empty slots hold no convolution", std::to_string(r.cab.liveConvolutions()));
    }
}

// ---- Files -----------------------------------------------------------------------------------------------------------
void fileCases() {
    std::cout << "== Files\n";
    const auto missing = g_dir.getChildFile("gone.wav"), broken = g_dir.getChildFile("broken.wav");
    broken.replaceWithText("RIFFxxxxWAVEnope");

    // A restored project: B, C and E are there, D is gone, F is broken.
    for (bool before : {true, false}) {
        const std::string at = before ? "restore before prepare(): " : "restore under sound: ";
        Rig r, want({1, 2, 4});
        want.noise = r.noise = true;
        if (!before) {
            r.cab.loadCustomIR(3, g_irs[0]); // D and F play the previous project
            r.cab.loadCustomIR(5, g_irs[0]);
            for (int i = 1; i < kSlots; ++i) r.on(i);
            r.run(2048);
        }
        juce::StringArray errors;
        for (int i = 1; i < kSlots; ++i) {
            const auto f = i == 3 ? missing : i == 5 ? broken : g_irs[static_cast<size_t>(i)];
            r.on(i);
            const auto ticket = r.cab.requestCustomIR(i, f, "IR " + juce::String(i), 0, 0, true);
            if (before) continue; // prepare() reads it, as in a host that restores first
            errors.add(r.cab.completeRequest(ticket));
        }
        if (before) r.cab.prepare(48000.0, 512);
        else check(errors[0].isEmpty() && errors[1].isEmpty() && errors[3].isEmpty()
                       && errors[2].contains(missing.getFullPathName()) && errors[4].isNotEmpty(),
                   at + "the two bad files are reported", (errors[2] + " | " + errors[4]).toStdString());
        if (!before) r.run(48128);
        want.pos = r.pos;
        const auto a = r.run(48000), b = want.run(48000);
        const double d = maxDiff(Vec(a.end() - 24000, a.end()), Vec(b.end() - 24000, b.end()));
        check(d <= 1.0e-6, at + "the other three play as if D and F were off", str(d));
        const auto dInfo = r.cab.getSlotInfo(3), fInfo = r.cab.getSlotInfo(5), cInfo = r.cab.getSlotInfo(2);
        check(dInfo.isEmpty && dInfo.isCustomIr && dInfo.filePath == missing.getFullPathName() && dInfo.displayName == "IR 3"
                  && dInfo.error.contains("gone.wav") && fInfo.isEmpty && fInfo.error.isNotEmpty()
                  && !cInfo.isEmpty && cInfo.error.isEmpty(),
              at + "the slot names the lost file", dInfo.error.toStdString());
    }
    {
        // The user picks a bad file: the slot goes on with what it had.
        Rig r({0, 2}), want({0, 2});
        r.noise = want.noise = true;
        const auto e1 = r.cab.loadCustomIR(2, missing), e2 = r.cab.loadCustomIR(2, broken);
        check(e1.isNotEmpty() && e2.isNotEmpty() && maxDiff(r.run(8192), want.run(8192)) == 0.0
                  && r.cab.getSlotInfo(2).filePath == g_irs[2].getFullPathName(),
              "a bad pick changes nothing");
        check(r.cab.loadCustomIR(kSlots, g_irs[0]).isNotEmpty() && r.cab.loadCustomIR(-1, g_irs[0]).isNotEmpty(), "slot index out of range");
    }
    {
        // Found again at the next prepare(); and a file deleted while loaded does not silence C..F.
        const auto f = g_dir.getChildFile("comes and goes.wav");
        Rig r;
        r.on(3);
        r.cab.requestCustomIR(3, f, {}, 0, 0, true);
        const bool was = r.cab.getSlotInfo(3).isEmpty;
        g_irs[3].copyFileTo(f);
        r.cab.prepare(48000.0, 512);
        Rig want({3});
        r.noise = want.noise = true;
        const double back = maxDiff(r.run(8192), want.run(8192));
        check(was && !r.cab.getSlotInfo(3).isEmpty && r.cab.getSlotInfo(3).error.isEmpty() && back == 0.0, "a file that is back is loaded by prepare()", str(back));
        f.deleteFile();
        r.cab.prepare(48000.0, 512);
        want.cab.prepare(48000.0, 512);
        want.pos = r.pos;
        check(maxDiff(r.run(8192), want.run(8192)) == 0.0, "a file deleted while loaded keeps playing");
    }
    {
        Rig r({0, 2});
        juce::AudioBuffer<float> ir;
        double sr = 0;
        const bool had = r.cab.getConvolvedIr(2, ir, sr);
        r.cab.clearCustomIR(2);
        const auto info = r.cab.getSlotInfo(2);
        check(had && !r.cab.getConvolvedIr(2, ir, sr) && info.isEmpty && info.filePath.isEmpty() && info.lastCustomIrPath.isEmpty(), "clear empties C..F");
        r.cab.loadBuiltinIR(2, 0);
        r.run(48000);
        Rig want({0});
        want.cab.loadBuiltinIR(2, 0);
        want.on(2);
        want.run(48000 - 4096);
        want.pos = r.pos;
        want.run(24064);
        r.run(24064);
        const double d = maxDiff(r.run(4096), want.run(4096));
        check(d <= 1.0e-5 && !r.cab.getSlotInfo(2).isEmpty, "a built-in IR in C", str(d));
    }
}

// Picks on all six slots from three threads, with switching, under sound.
// The law of the built-in Clean cabinet (11-cln-cab) is one for A..F.
void cleanLawCase() {
    using Law = DualCabIR::CleanLaw;
    const auto same = [](Rig& r, int i) {
        for (int k = 0; k < kSlots; ++k) r.on(k, k == i);
        r.slot(i) = r.slot(0); // the settings of A, on
        r.slot(i).enabled = true;
        r.cab.prepare(r.sr, r.block);
        return r.run(8192);
    };
    std::array<std::vector<Vec>, 2> out;
    for (const auto law : {Law::legacy, Law::fit}) {
        auto& all = out[law == Law::fit ? 1 : 0];
        for (int i = 0; i < kSlots; ++i) {
            Rig r;
            r.noise = true;
            r.cab.setCleanLaw(law);
            r.cab.loadBuiltinIR(i, 0);
            all.push_back(same(r, i));
        }
        // C..F have no mic EQ, so they are compared with each other; the IR of all six is compared below.
        check(all[1] == all[0] && std::all_of(all.begin() + 2, all.end(), [&all](const Vec& v) { return v == all[2]; }),
              "one law: Clean gives the same samples in A and B, and in C..F");
    }
    check(out[0][0] != out[1][0], "the laws differ");

    Rig r({1}); // B a file, D empty, the others Clean
    for (int i : {0, 2, 4, 5}) r.cab.loadBuiltinIR(i, 0);
    std::array<juce::uint32, kSlots> before{};
    for (int i = 0; i < kSlots; ++i) before[static_cast<size_t>(i)] = r.cab.getIrRevision(i);
    r.cab.setCleanLaw(Law::legacy);
    r.cab.applyLaws();
    r.cab.applyLaws(); // nothing left to do
    bool counts = true;
    for (int i = 0; i < kSlots; ++i)
        counts = counts && r.cab.getIrRevision(i) - before[static_cast<size_t>(i)] == (i == 1 || i == 3 ? 0u : 1u);
    check(counts && r.cab.getSlotInfo(1).isCustomIr && r.cab.getSlotInfo(3).isEmpty, "applyLaws() exchanges every Clean slot once, no file and no empty slot");

    Rig fast;
    fast.cab.setCleanLaw(Law::fit);
    for (int i = 0; i < kSlots; ++i) fast.cab.loadBuiltinIR(i, 0);
    std::vector<juce::AudioBuffer<float>> irs(static_cast<size_t>(kSlots));
    double rate = 0.0;
    fast.cab.setCleanLaw(Law::legacy);
    fast.cab.applyLaws();
    bool equal = true;
    for (int i = 0; i < kSlots; ++i) {
        auto& ir = irs[static_cast<size_t>(i)];
        equal = equal && fast.cab.getConvolvedIr(i, ir, rate) && ir.getNumSamples() == irs[0].getNumSamples()
             && std::equal(ir.getReadPointer(0), ir.getReadPointer(0) + ir.getNumSamples(), irs[0].getReadPointer(0));
    }
    check(equal, "after a change of the law in a prepared engine all six slots hold the same IR");
}

// The law of the level (11-cab-96k) changes under a tone: built-in A, files in the others, then all files. Each slot is
// exchanged once above 48 kHz, none below, without a click, an allocation or a lost pick.
void levelLawCase(double sr) {
    using Law = DualCabIR::LevelLaw;
    const bool matters = sr > 48000.0;
    for (const bool builtin : {true, false}) {
        const std::string at = std::to_string(static_cast<int>(sr)) + (builtin ? " A built-in" : " six files") + ": ";
        Rig r({0, 1, 2, 3, 4, 5}, sr, 512, Law::legacy);
        if (builtin) r.cab.loadBuiltinIR(0, 2);
        r.run(static_cast<int>(sr));
        r.cab.collectGarbage();
        const auto waiting = r.cab.requestCustomIR(4, g_irs[1], "waiting", 0, 0, false);
        const auto revision = [&r] { std::array<juce::uint32, kSlots> v{}; for (int i = 0; i < kSlots; ++i) v[static_cast<size_t>(i)] = r.cab.getIrRevision(i); return v; };
        const auto before = revision();
        const Vec steadyOld = r.run(static_cast<int>(0.1 * sr));
        r.cab.setLevelLaw(Law::rate);
        r.cab.applyLaws();
        r.cab.applyLaws(); // nothing left to do
        const auto after = revision();
        bool once = r.cab.isLoadPending(4);
        for (size_t i = 0; i < after.size(); ++i) once = once && after[i] - before[i] == (matters ? 1u : 0u);
        check(once, at + "every slot exchanged " + (matters ? "once" : "never") + ", the queued pick still waits");
        Vec change{steadyOld.end() - 2, steadyOld.end()};
        const Vec rest = r.run(static_cast<int>(0.5 * sr));
        change.insert(change.end(), rest.begin(), rest.end());
        const Vec steadyNew = r.run(static_cast<int>(0.1 * sr));
        const auto step = [](const Vec& v) { double m = 0; for (size_t i = 2; i < v.size(); ++i) m = std::max(m, std::abs(double(v[i]) - v[i - 2])); return m; };
        const double limit = 1.25 * std::max(step(steadyOld), step(steadyNew));
        check(step(change) <= limit && r.heap == 0, at + "no click, no allocation", str(step(change)) + " <= " + str(limit));
        Rig fresh({0, 1, 2, 3, 4, 5}, sr, 512, Law::rate);
        if (builtin) fresh.cab.loadBuiltinIR(0, 2);
        fresh.pos = r.pos - static_cast<int>(0.6 * sr);
        fresh.run(static_cast<int>(0.5 * sr));
        const double d = maxDiff(steadyNew, fresh.run(static_cast<int>(0.1 * sr)));
        check(d <= 1.0e-6, at + "then as in an engine that never had the old law", str(d));
        check(r.cab.completeRequest(waiting).isEmpty() && r.cab.getSlotInfo(4).displayName == "waiting", at + "the queued pick arrives");
    }
}

// The file is gone and the law has changed at 48 kHz, where nothing is exchanged: the IR in memory follows at 96 kHz.
void levelLawWithoutFile() {
    const auto lost = writeIr("lost.wav", 1, 2400, 6.0, 77);
    Rig r({}, 48000.0, 512, DualCabIR::LevelLaw::legacy), want({}, 96000.0);
    for (auto* rig : {&r, &want}) { rig->cab.loadCustomIR(2, lost); rig->on(2); }
    r.run(4096);
    check(lost.deleteFile(), "the file is deleted");
    r.cab.setLevelLaw(DualCabIR::LevelLaw::rate);
    r.cab.applyLaws();
    r.sr = 96000.0;
    r.cab.prepare(r.sr, r.block);
    want.run(24000);
    r.run(24000);
    r.pos = want.pos;
    const double d = maxDiff(Rig::tail(want.run(24000)), Rig::tail(r.run(24000)));
    check(d <= 1.0e-6, "an IR whose file is gone follows the law at the next rate", str(d));
}

void raceCase(int block) {
    Rig r({0, 1, 2, 3, 4, 5}, 48000.0, block);
    r.noise = true;
    std::atomic<int> left{3};
    std::atomic<int> most{0};
    std::vector<std::thread> loaders;
    for (int t = 0; t < 3; ++t)
        loaders.emplace_back([&, t] {
            for (int k = 0; k < 150; ++k) {
                const int slot = t + 3 * (k & 1);
                if (k % 5 == 4) r.cab.loadBuiltinIR(slot, k % 4);
                else if (k % 7 == 6 && slot >= 2) r.cab.clearCustomIR(slot);
                else r.cab.loadCustomIR(slot, g_irs[static_cast<size_t>((slot + k) % kSlots)]);
                most = std::max(most.load(), r.cab.liveConvolutions());
            }
            for (int slot : {t, t + 3}) r.cab.loadCustomIR(slot, g_irs[static_cast<size_t>(slot)]);
            --left;
        });
    juce::Random rnd(5);
    bool ok = true;
    while (left > 0) {
        auto& s = r.slot(rnd.nextInt(kSlots));
        s.enabled = !s.enabled;
        ok = finite(r.run(4 * block)) && ok;
    }
    for (auto& t : loaders) t.join();
    for (int i = 0; i < kSlots; ++i) r.on(i);
    for (int k = 0; k < 8; ++k) { // the last pick may wait for room to retire the old one: the housekeeping of the plugin makes it
        r.cab.collectGarbage();
        r.run(6000);
    }
    Rig want({0, 1, 2, 3, 4, 5}, 48000.0, block);
    want.noise = true;
    want.pos = r.pos;
    const auto a = r.run(24000), b = want.run(24000);
    const double d = maxDiff(Vec(a.end() - 24000, a.end()), Vec(b.end() - 24000, b.end()));
    check(ok && r.heap == 0, std::to_string(block) + " 456 picks from three threads under sound: finite, no new / delete", std::to_string(r.heap));
    check(d <= 1.0e-5, std::to_string(block) + " the last picks win in all six slots", str(d));
    // Per slot: playing, fading, waiting, two to collect; and one being built by each thread.
    check(most <= 5 * kSlots + 3, std::to_string(block) + " replaced convolutions do not pile up", std::to_string(most));
}

// ---- Rates, blocks, channels ----------------------------------------------------------------------------------------
// Under both laws of the level (11-cab-96k): the new one is quieter above 48 kHz, by sqrt(48000 / rate).
void formatCases(double sr, DualCabIR::LevelLaw law) {
    const bool rate = law == DualCabIR::LevelLaw::rate;
    const auto at = std::to_string(static_cast<int>(sr)) + (rate ? " " : " old level ");
    const double least = rate && sr > 48000.0 ? 0.01 * std::sqrt(48000.0 / sr) : 0.01;
    const std::vector<int> all{0, 1, 2, 3, 4, 5};
    const int n = static_cast<int>(sr / 4);
    const auto render = [&](int prepared, const std::function<int()>& size, int channels = 2) {
        Rig r(all, sr, prepared, law);
        r.noise = true;
        r.channels = channels;
        return r.run(n, size);
    };
    const auto ref = render(512, {});
    juce::Random rnd(11);
    double worst = 0;
    for (int block : {1, 64, 4096}) worst = std::max(worst, maxDiff(ref, render(block, {})));
    worst = std::max(worst, maxDiff(ref, render(512, [&] { return 1 + rnd.nextInt(512); })));
    worst = std::max(worst, maxDiff(ref, render(256, [&] { return 1 + rnd.nextInt(3000); })));
    check(worst <= 1.0e-5 && peak(ref) > least, at + "six slots: blocks 1 / 64 / 512 / 4096 / changing / longer than prepared", str(worst));
    const auto mono = render(512, {}, 1);
    double d = 0;
    for (size_t i = 0; i < mono.size(); ++i) d = std::max(d, std::abs(double(mono[i]) - double(ref[2 * i])));
    check(d == 0.0, at + "mono is the left channel", str(d));

    Rig r(all, sr == 48000.0 ? 96000.0 : 48000.0, 128, law);
    r.run(1000);
    r.cab.prepare(sr, 512);
    r.block = 512;
    r.sr = sr;
    r.pos = 0;
    r.noise = true;
    check(maxDiff(ref, r.run(n)) == 0.0, at + "another rate before: the same as fresh");
    r.cab.reset();
    r.pos = 0;
    check(maxDiff(ref, r.run(n)) <= 1.0e-6, at + "reset(): the same as fresh");
}

// A cabinet that was bypassed starts from silence: what it held belongs to the time before.
void bypassCase(double sr) {
    const auto at = std::to_string(static_cast<int>(sr)) + " bypass: ";
    Rig r({0, 1}, sr, 256);
    r.noise = true;
    r.run(4096);
    juce::AudioBuffer<float> b(2, 256);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 256; ++i) b.setSample(c, i, 0.5f);
    g_heap = 0;
    g_count = true;
    r.cab.process(b, r.p, false);
    g_count = false;
    check(juce::exactlyEqual(b.getMagnitude(0, 256), 0.5f) && g_heap == 0, at + "passes the input, no allocation");
    r.silent = true;
    const auto rest = r.run(4096);
    check(peak(rest) == 0.0 && r.heap == 0, at + "nothing of the old sound comes back", str(peak(rest)));
    r.silent = false;
    Rig fresh({0, 1}, sr, 256);
    fresh.noise = true;
    r.cab.process(b, r.p, false);
    r.pos = 0;
    check(maxDiff(fresh.run(8192), r.run(8192)) <= 1.0e-6, at + "then as fresh");
}

} // namespace

int main() {
    g_dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-cab-slots-" + juce::Uuid().toString());
    g_dir.createDirectory();
    const juce::ScopeGuard removeDir{[] { g_dir.deleteRecursively(); }};
    for (int i = 0; i < kSlots; ++i)
        g_irs.push_back(writeIr("ir" + juce::String(i) + ".wav", 1 + i % 2, 2400 + 480 * i, 5.0 + i, 100 + i));

    sumCases();
    for (double sr : {48000.0, 96000.0}) bypassCase(sr);
    std::cout << "== Switching\n";
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int block : {64, 512}) switchCases(sr, block);
    switchCases(48000.0, 4096);
    idleCases();
    fileCases();
    std::cout << "== Clean law\n";
    cleanLawCase();
    std::cout << "== Level law\n";
    for (double sr : {44100.0, 48000.0, 96000.0}) levelLawCase(sr);
    levelLawWithoutFile();
    std::cout << "== Threads\n";
    raceCase(64);
    raceCase(512);
    std::cout << "== Rates and blocks\n";
    for (double sr : {44100.0, 48000.0, 96000.0}) for (auto law : {DualCabIR::LevelLaw::legacy, DualCabIR::LevelLaw::rate}) formatCases(sr, law);

    std::cout << "\n" << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
