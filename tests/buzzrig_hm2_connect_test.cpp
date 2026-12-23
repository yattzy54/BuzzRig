// buzzrig_hm2_connect_test — v3 card 21-hm2: the Hm2Drive core as the fifth mode of the Studio Drive in the real processor, headless.
//
// Acceptance bounds, fixed before the first run:
//   * hm2On off (other values set), and hm2On on in the Legacy layout: bit-identical to a rig without it;
//   * on: the core with the constant gain, within 1e-5 (the bound of 07-studio-drive), whatever pedal is selected; block size does
//     not change a bit; latency: Studio as before, 4 samples more than Legacy;
//   * off again: the selected pedal is back, RMS within 0.5 dB of a run that never had HM-2;
//   * switching against each pedal, its section switch and knob jumps on a held note: largest step <= 1.5 x the larger steady one;
//   * no operator new in processBlock.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/Hm2Drive.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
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
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << "\n";
    ok ? ++g_pass : ++g_fail;
}
float get(BuzzRigProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}



constexpr const char* kIds[] = {P::kHm2On, P::kHm2Drive, P::kHm2Bass, P::kHm2Treble, P::kHm2Level};
constexpr const char* kPedals[] = {P::kOdOn, P::kDrtOn, P::kGrindOn, P::kFuzzOn};

struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> in[2], out[2];

    Rig(double rate = 48000.0, int block = 512, bool mono = false, bool studio = true) : sr(rate) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        for (auto* id : {P::kPitchSecOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kDoublerOn}) set(p, id, 0.0f);
        for (auto* id : kPedals) set(p, id, 1.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        set(p, P::kDriveLayout, studio ? 1.0f : 0.0f);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
    }
    void run(int n, bool held = false) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(held ? pos + i : (pos + i) % 9000) / sr;
                const double v = held ? 0.1 * std::sin(2.0 * 3.141592653589793 * 220.0 * t)
                                      : 0.15 * std::exp(-t * 5.0) * (std::sin((c ? 770.0 : 740.0) * t) + 0.5 * std::sin(5600.0 * t));
                buf.setSample(c, i, static_cast<float>(v));
                in[c].push_back(static_cast<float>(v));
            }
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
    }
    void render(int total, int block, bool held = false) { // block 0: uneven lengths, some longer than prepared
        static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
        for (int done = 0, k = 0; done < total; ++k) {
            const int n = std::min(block > 0 ? block : kUneven[k % 7], total - done);
            run(n, held);
            done += n;
        }
    }
};
bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }
void knobs(BuzzRigProcessor& p, float drive, float bass, float treble, float level) {
    set(p, P::kHm2Drive, drive); set(p, P::kHm2Bass, bass); set(p, P::kHm2Treble, treble); set(p, P::kHm2Level, level);
}
double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
double rmsDb(const std::vector<float>& v, size_t from) {
    double e = 0.0;
    for (size_t i = from; i < v.size(); ++i) e += static_cast<double>(v[i]) * v[i];
    return 10.0 * std::log10(e / static_cast<double>(v.size() - from) + 1.0e-30);
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        auto idAt = [&](int i) { auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); return w ? w->paramID : juce::String(); };
        int first = 0;
        while (first < all.size() && idAt(first) != kIds[0]) ++first;
        bool ok = first + 5 <= all.size() && idAt(first - 1) == P::kPreEqGain[2];
        for (int i = 0; ok && i < 5; ++i) ok = idAt(first + i) == kIds[i] && all[first + i]->getVersionHint() == 8;
        check(ok, "P1 five ids after the Pre-EQ, version hint 8");
        bool def = get(p, P::kHm2On) == 0.0f;
        for (int i = 1; i < 5; ++i) {
            const auto r = p.getAPVTS().getParameterRange(kIds[i]);
            def = def && std::abs(get(p, kIds[i]) - 50.0f) < 1.0e-4f && r.start == 0.0f && r.end == 100.0f && std::abs(r.interval - 0.1f) < 1.0e-6f;
        }
        check(def, "P2 off by default; four knobs 0..100 %, step 0.1, at 50");
        auto* sel = dynamic_cast<juce::AudioParameterChoice*>(p.getAPVTS().getParameter(P::kDriveSel));
        check(sel != nullptr && sel->choices.size() == 4, "P3 driveSel keeps its four choices");
    }

    // ---------------- transparency, the core in place, formats
    struct Case { double sr; int prepared, block; bool mono; };
    for (const auto& cs : {Case{48000, 512, 512, false}, Case{48000, 64, 64, false}, Case{44100, 512, 0, false}, Case{96000, 4096, 4096, false},
                           Case{48000, 256, 0, true}, Case{48000, 1, 1, false}}) {
        const int total = cs.block == 1 ? 6000 : 24000;
        const auto name = juce::String(cs.sr / 1000.0) + " kHz block " + (cs.block ? juce::String(cs.block) : juce::String("uneven")) + (cs.mono ? " mono" : "");
        for (const bool studio : {false, true}) {
            Rig plain(cs.sr, cs.prepared, cs.mono, studio), off(cs.sr, cs.prepared, cs.mono, studio);
            knobs(off.p, 80.0f, 20.0f, 90.0f, 70.0f);
            if (!studio) set(off.p, P::kHm2On, 1.0f);
            for (Rig* r : {&plain, &off}) r->render(total, cs.block);
            check(same(plain, off), (studio ? "C1 off: Studio bit-identical, " : "C1 on in the Legacy layout: bit-identical, ") + name);
        }
        double worst = 0.0;
        bool selFree = true;
        std::unique_ptr<Rig> before;
        for (int sel = 0; sel < 4; ++sel) {
            auto r = std::make_unique<Rig>(cs.sr, cs.prepared, cs.mono);
            set(r->p, P::kDriveSel, static_cast<float>(sel));
            set(r->p, P::kHm2On, 1.0f);
            knobs(r->p, 65.0f, 40.0f, 60.0f, 45.0f);
            r->render(total, cs.block);
            if (before) selFree = selFree && same(*before, *r);
            before = std::move(r);
        }
        buzzrig::Hm2Drive core;
        core.setParameters({get(before->p, P::kHm2Drive) * 0.01f, get(before->p, P::kHm2Bass) * 0.01f, get(before->p, P::kHm2Treble) * 0.01f,
                            get(before->p, P::kHm2Level) * 0.01f, false});
        core.prepare(cs.sr);
        auto l = before->in[0], rr = before->in[1];
        float* io[2] = {l.data(), rr.empty() ? nullptr : rr.data()};
        core.process(io, cs.mono ? 1 : 2, total);
        before->p.performHousekeeping();
        const int late = before->p.getLatencySamples() - 4; // the wet of HM-2 carries its own 4 samples
        const float gain = std::pow(10.0f, BuzzRigProcessor::kHm2MakeupDb / 20.0f);
        for (int c = 0; c < (cs.mono ? 1 : 2); ++c)
            for (int i = static_cast<int>(0.05 * cs.sr); i < total; ++i) {
                const float want = gain * (c ? rr : l)[static_cast<size_t>(i - late)];
                if (std::abs(want) < 0.88f) worst = std::max(worst, static_cast<double>(std::abs(before->out[c][static_cast<size_t>(i)] - want)));
            }
        check(worst <= 1.0e-5 && rmsDb(before->out[0], static_cast<size_t>(total / 2)) > -60.0, "C2 on: the core at the reported latency, " + name, juce::String(worst));
        check(selFree, "C3 on: the selected pedal does not matter, " + name);
    }
    {
        std::vector<float> first;
        bool equal = true;
        for (int block : {64, 1, 512, 0, 4096}) {
            Rig r(48000.0, block > 0 ? block : 512);
            set(r.p, P::kHm2On, 1.0f);
            r.render(20000, block);
            if (first.empty()) first = r.out[0]; else equal = equal && first == r.out[0];
        }
        check(equal, "C4 blocks 64 / 1 / 512 / uneven / 4096: the same samples");
        Rig legacy(48000.0, 512, false, false), studio, hm2;
        set(hm2.p, P::kHm2On, 1.0f);
        for (Rig* r : {&legacy, &studio, &hm2}) r->p.performHousekeeping();
        check(studio.p.getLatencySamples() == legacy.p.getLatencySamples() + 4 && hm2.p.getLatencySamples() == studio.p.getLatencySamples(),
              "C5 latency: Studio + 4, HM-2 changes nothing", juce::String(hm2.p.getLatencySamples()));
    }

    { // ---------------- switching on a held note
        double worst = 0.0, back = 0.0;
        juce::String at;
        for (const double sr : {44100.0, 48000.0, 96000.0})
            for (int sel = 0; sel < 4; ++sel)
                for (int phase = 0; phase < 4; ++phase) {
                    Rig r(sr, 64), never(sr, 64);
                    for (Rig* x : {&r, &never}) { set(x->p, P::kDriveSel, static_cast<float>(sel)); x->render(static_cast<int>(0.4 * sr) / 64 * 64 + 64 * phase, 64, true); }
                    const size_t a = r.out[0].size(), w = static_cast<size_t>(0.1 * sr);
                    const int half = static_cast<int>(0.5 * sr) / 64 * 64;
                    set(r.p, P::kHm2On, 1.0f);
                    r.render(half, 64, true);
                    const size_t b = r.out[0].size();
                    set(r.p, P::kHm2On, 0.0f);
                    r.render(half, 64, true);
                    never.render(2 * half, 64, true);
                    const auto& y = r.out[0];
                    const double pedal = maxStep(y, a - w, a), hm2 = maxStep(y, b - w, b), late = maxStep(y, y.size() - w, y.size());
                    const double now = std::max(maxStep(y, a, b) / std::max(pedal, hm2), maxStep(y, b, y.size()) / std::max(hm2, late));
                    if (now > worst) { worst = now; at = juce::String(kPedals[sel]) + " " + juce::String(sr); }
                    back = std::max(back, std::abs(rmsDb(y, y.size() - w) - rmsDb(never.out[0], never.out[0].size() - w)));
                }
        check(worst <= 1.5, "S1 HM-2 in and out against each pedal: no click", juce::String(worst, 3) + " x steady, " + at);
        check(back <= 0.5, "S2 off again: the selected pedal is back", juce::String(back, 4) + " dB");
        const struct { const char* id; float to; } jumps[] = {{P::kSecDriveOn, 0.0f}, {P::kHm2Drive, 100.0f}, {P::kHm2Drive, 0.0f}, {P::kHm2Bass, 100.0f},
                                                             {P::kHm2Treble, 100.0f}, {P::kHm2Level, 0.0f}, {P::kHm2Level, 80.0f}};
        for (const auto& j : jumps) {
            double most = 0.0;
            for (int phase = 0; phase < 4; ++phase) {
                Rig r(48000.0, 64);
                set(r.p, P::kHm2On, 1.0f);
                r.render(19200 + 64 * phase, 64, true);
                const float was = get(r.p, j.id);
                const size_t a = r.out[0].size();
                set(r.p, j.id, j.to);
                r.render(19200, 64, true);
                const size_t b = r.out[0].size();
                set(r.p, j.id, was);
                r.render(19200, 64, true);
                const auto& y = r.out[0];
                const double steady = std::max(maxStep(y, a - 4800, a), maxStep(y, b - 4800, b));
                most = std::max(most, maxStep(y, a, y.size()) / steady);
            }
            check(most <= 1.5, juce::String("S3 no click: ") + j.id + " to " + juce::String(j.to), juce::String(most, 3) + " x steady");
        }
        Rig used, fresh;
        for (Rig* r : {&used, &fresh}) set(r->p, P::kHm2On, 1.0f);
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* r : {&used, &fresh}) r->render(24000, 512);
        check(same(used, fresh), "S4 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- state and presets
        BuzzRigProcessor a, b;
        knobs(a, 70.0f, 30.0f, 85.0f, 60.0f);
        set(a, P::kHm2On, 1.0f);
        set(a, P::kDriveSel, 2.0f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        bool equal = get(b, P::kDriveSel) == 2.0f;
        for (auto* id : kIds) equal = equal && get(a, id) == get(b, id);
        check(equal && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("hm2")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        bool defaults = get(b, P::kHm2On) == 0.0f && get(b, P::kDriveSel) == 2.0f;
        for (int i = 1; i < 5; ++i) defaults = defaults && std::abs(get(b, kIds[i]) - 50.0f) < 0.01f;
        check(removed == 5 && defaults, "Z2 an old project over an instance with HM-2 on: off, defaults, its pedal kept");
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kHm2On, 1.0f);
            a.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            off = off && get(a, P::kHm2On) == get(fresh, P::kHm2On) && (i >= 9 || get(a, P::kHm2On) == 0.0f);
        }
        check(off, "Z3 every factory preset decides about HM-2 itself, the first nine turn it off");
        set(a, P::kDriveLayout, 1.0f);
        set(a, P::kHm2On, 1.0f);
        check(a.describeOversampling(BuzzRigProcessor::Area::Drive).contains("HM-2 4x") && !a.describeOversampling(BuzzRigProcessor::Area::Drive).contains("OD"),
              "Z4 oversampling readout names HM-2 only", a.describeOversampling(BuzzRigProcessor::Area::Drive));
    }

    { // ---------------- real time
        Rig r;
        r.render(4800, 512);
        g_allocs = 0;
        for (int b = 0; b < 600; ++b) {
            set(r.p, P::kHm2On, b % 60 < 40 ? 1.0f : 0.0f);
            set(r.p, P::kDriveSel, static_cast<float>(b / 17 % 4));
            set(r.p, P::kSecDriveOn, b % 90 < 70 ? 1.0f : 0.0f);
            set(r.p, P::kDriveLayout, b % 200 < 180 ? 1.0f : 0.0f);
            knobs(r.p, static_cast<float>(b % 101), static_cast<float>(b * 7 % 101), static_cast<float>(b * 13 % 101), static_cast<float>(b * 3 % 101));
            r.run(b % 5 ? 64 : 900);
        }
        bool finite = true;
        for (float v : r.out[0]) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
