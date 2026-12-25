// buzzrig_eq_position_test — v3 card 12-eq-position: the EQ before the Cab or at the end of the chain (R1), headless.
//
// Acceptance bounds, fixed before the first run. Models: Classic, API, SSL, Neve, each flat, with one boost and with one cut.
//   * Pre-Cab: the model class itself on the signal in front of the Cab, bit for bit (old projects: 24-sections-compare.py);
//   * End with Cab, Delay, Reverb and Shimmer off: bit-identical to Pre-Cab, 44.1 / 48 / 96 kHz;
//   * End in a full rig: the model class applied to the output of the same rig with the EQ section off, bit for bit; the Doubler in
//     its Studio position comes after it, in its Legacy position before it;
//   * a switch on a held note, 12 phases, both ways and back within the fade: largest step <= 1.25 x the larger steady one x
//     (1 + g)^2 / 4g, g = gain of the EQ at the note. The second factor is the most two half-open equal EQs can differ from one
//     open EQ (1 for a flat EQ), it follows from the linear crossfade and is not an allowance for a click;
//   * the switch does not depend on the block length, nothing old is heard after it, the latency never changes;
//   * EQ section off: the position is not audible; no operator new in processBlock; the state survives, old projects are Pre-Cab.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/BuzzRigEffects.h"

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
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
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

constexpr const char* kModels[4] = {"Classic", "API", "SSL", "Neve"};
constexpr const char* kShapes[3] = {"flat", "boost", "cut"};
constexpr float kNote = 233.08f;
// One band of every model near the held note, so that the switch changes its level as much as it can.
void eqSetup(BuzzRigProcessor& p, int model, int shape) {
    set(p, P::kEqMode, static_cast<float>(model));
    const float sign = shape == 0 ? 0.0f : shape == 1 ? 1.0f : -1.0f;
    if (model == 0) set(p, P::kEqBand[2], 9.0f * sign);
    if (model == 1) { set(p, P::kApiLmfFreq, 3.0f); set(p, P::kApiLmfGain, 9.0f * sign); }
    if (model == 2) { set(p, P::kSslLmfFreq, 233.0f); set(p, P::kSslLmfGain, 9.0f * sign); }
    if (model == 3) { set(p, P::kNeveLfFreq, 3.0f); set(p, P::kNeveLfGain, 16.0f * sign); }
}

double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
double rms(const std::vector<float>& v, size_t from) {
    double s = 0.0;
    for (size_t i = from; i < v.size(); ++i) s += static_cast<double>(v[i]) * v[i];
    return std::sqrt(s / static_cast<double>(std::max<size_t>(1, v.size() - from)));
}
float peak(const std::vector<float>& v, size_t from = 0) {
    float p = 0.0f;
    for (size_t i = from; i < v.size(); ++i) p = std::max(p, std::abs(v[i]));
    return p;
}

using Setup = std::function<void(BuzzRigProcessor&)>;
struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out[2];
    std::vector<int> sizes;
    bool held = false, silent = false;

    Rig(const Setup& setup, double rate = 48000.0, int block = 512, bool mono = false, bool bare = true) : sr(rate) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        set(p, P::kDoublerOn, 0.0f);
        if (bare)
            for (auto* id : {P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kCabSecOn, P::kPostFxSecOn}) set(p, id, 0.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        if (setup) setup(p);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    float sample(long long i, int c) const {
        if (silent) return 0.0f;
        if (held) return static_cast<float>(0.1 * std::sin(2.0 * juce::MathConstants<double>::pi * kNote * static_cast<double>(i) / sr));
        const long long at = i % static_cast<long long>(0.25 * sr);
        const double t = static_cast<double>(at) / sr, w = 2.0 * juce::MathConstants<double>::pi * (c ? 110.0 : 82.41);
        return static_cast<float>(0.12 * std::min(1.0, t * 500.0) * std::exp(-t * 9.0) * (std::sin(w * t) + 0.4 * std::sin(3.0 * w * t) + 0.3 * std::sin(21.0 * w * t)));
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i) buf.setSample(c, i, sample(pos + i, c));
        sizes.push_back(n);
        g_armed = true;
        p.processBlock(buf, midi);
        g_armed = false;
        for (int c = 0; c < chans; ++c) out[c].insert(out[c].end(), buf.getReadPointer(c), buf.getReadPointer(c) + n);
        pos += n;
    }
    void render(int total, int block) { // block 0: uneven lengths, some longer than prepared
        static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
        for (int done = 0, k = 0; done < total; ++k) {
            const int n = std::min(block > 0 ? block : kUneven[k % 7], total - done);
            run(n);
            done += n;
        }
    }
};
bool same(const Rig& a, const Rig& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }

// The model class alone on the output of `dry`, block by block as the host sent them; optionally the Studio Doubler behind it.
bool isClassOn(const Rig& y, Rig& dry, int model, bool doubler = false) {
    std::vector<float> x[2] = {dry.out[0], dry.out[1]};
    const int chans = x[1].empty() ? 1 : 2;
    auto& p = dry.p;
    auto idx = [&](const char* id) { return static_cast<int>(std::lround(get(p, id))); };
    buzzrig::GraphicEQ9 classic; buzzrig::Api550bEQ api; buzzrig::Ssl4000EQ ssl; buzzrig::Neve1073EQ neve;
    buzzrig::StereoDoubler dbl;
    classic.prepare(dry.sr); api.prepare(dry.sr); ssl.prepare(dry.sr); neve.prepare(dry.sr); dbl.prepare(dry.sr);
    std::array<float, 9> gains{};
    for (int b = 0; b < 9; ++b) gains[static_cast<size_t>(b)] = get(p, P::kEqBand[b]);
    buzzrig::Api550bParams ap;
    ap.freqIdx = {idx(P::kApiLfFreq), idx(P::kApiLmfFreq), idx(P::kApiHmfFreq), idx(P::kApiHfFreq)};
    ap.gainDb = {get(p, P::kApiLfGain), get(p, P::kApiLmfGain), get(p, P::kApiHmfGain), get(p, P::kApiHfGain)};
    buzzrig::Ssl4000Params sp;
    sp.isGSeries = idx(P::kSslType) != 0;
    sp.hpfHz = get(p, P::kSslHpf); sp.lpfHz = get(p, P::kSslLpf);
    sp.lfFreqHz = get(p, P::kSslLfFreq); sp.lfGainDb = get(p, P::kSslLfGain);
    sp.lmfFreqHz = get(p, P::kSslLmfFreq); sp.lmfGainDb = get(p, P::kSslLmfGain); sp.lmfQ = get(p, P::kSslLmfQ);
    sp.hmfFreqHz = get(p, P::kSslHmfFreq); sp.hmfGainDb = get(p, P::kSslHmfGain); sp.hmfQ = get(p, P::kSslHmfQ);
    sp.hfFreqHz = get(p, P::kSslHfFreq); sp.hfGainDb = get(p, P::kSslHfGain);
    buzzrig::Neve1073Params np;
    np.hpfIdx = idx(P::kNeveHpf); np.lfIdx = idx(P::kNeveLfFreq); np.lfGainDb = get(p, P::kNeveLfGain);
    np.midIdx = idx(P::kNeveMidFreq); np.midGainDb = get(p, P::kNeveMidGain); np.hfGainDb = get(p, P::kNeveHfGain);
    np.inputDb = get(p, P::kNeveInput); np.outputDb = get(p, P::kNeveOut);
    size_t at = 0;
    for (int m : dry.sizes) {
        float* io[2] = {x[0].data() + at, chans > 1 ? x[1].data() + at : nullptr};
        juce::AudioBuffer<float> view(io, chans, m);
        if (model == 0) classic.process(view, true, gains, get(p, P::kEqHpf), get(p, P::kEqLpf), buzzrig::EqMode::Classic, false);
        if (model == 1) api.process(view, true, ap);
        if (model == 2) ssl.process(view, true, sp);
        if (model == 3) neve.process(view, true, np);
        if (doubler) dbl.process(view, true, get(p, P::kDoublerSprd), false);
        at += static_cast<size_t>(m);
    }
    return x[0] == y.out[0] && x[1] == y.out[1];
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI init;

    { // ---------------- parameter
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        auto idAt = [&](int i) { auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); return w ? w->paramID : juce::String(); };
        int at = 0;
        while (at < all.size() && idAt(at) != P::kEqPosition) ++at;
        auto* choice = at < all.size() ? dynamic_cast<juce::AudioParameterChoice*>(all[at]) : nullptr;
        check(choice != nullptr && idAt(at - 1) == P::kSubLevel && all[at]->getVersionHint() == 9, "P1 eqPosition follows subLevel, version hint 9");
        check(choice != nullptr && choice->choices.joinIntoString("|") == "Pre-Cab|End" && choice->getIndex() == 0, "P2 Pre-Cab | End, Pre-Cab by default");
    }

    // ---------------- both places against the model classes
    struct Format { const char* name; double sr; int prepared, block; bool mono; };
    const Format formats[] = {{"48 kHz block 512", 48000, 512, 512, false}, {"44.1 kHz block 64", 44100, 64, 64, false},
                              {"96 kHz block 4096", 96000, 4096, 4096, false}, {"48 kHz uneven mono", 48000, 256, 0, true},
                              {"48 kHz block 1", 48000, 1, 1, false}};
    // Quiet enough for the output clipper to be linear, all the time effects on.
    const Setup full = [](BuzzRigProcessor& p) {
        for (auto* id : {P::kTremOn, P::kDlyOn, P::kRdlOn, P::kRevOn, P::kShimmerOn}) set(p, id, 1.0f);
        set(p, P::kSubLevel, 30.0f);
        set(p, P::kAmpOutput, -18.0f);
    };
    for (const auto& f : formats) {
        juce::StringArray pre, end, chain, latency;
        for (int model = 0; model < 4; ++model)
            for (int shape = 0; shape < 3; ++shape) {
                const juce::String name = juce::String(kModels[model]) + " " + kShapes[shape];
                const int total = f.block == 1 ? 12000 : static_cast<int>(0.6 * f.sr);
                auto rig = [&](bool complete, bool eqOn, float position) {
                    auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                        eqSetup(p, model, shape);
                        if (complete) full(p);
                        set(p, P::kEqSecOn, eqOn ? 1.0f : 0.0f);
                        set(p, P::kEqPosition, position);
                    }, f.sr, f.prepared, f.mono, !complete);
                    r->render(total, f.block);
                    return r;
                };
                auto dry = rig(false, false, 0.0f), a = rig(false, true, 0.0f), b = rig(false, true, 1.0f);
                if (!isClassOn(*a, *dry, model)) pre.add(name);
                if (!same(*a, *b) || (shape != 0 && same(*a, *dry))) end.add(name);
                auto off = rig(true, false, 1.0f), on = rig(true, true, 1.0f), before = rig(true, true, 0.0f);
                if (!isClassOn(*on, *off, model) || (shape != 0 && (same(*on, *before) || same(*on, *off))) || peak(on->out[0]) > 0.85f)
                    chain.add(name + " peak " + juce::String(peak(on->out[0])));
                if (on->p.getLatencySamples() != before->p.getLatencySamples()) latency.add(name);
            }
        check(pre.isEmpty(), juce::String("C1 Pre-Cab = the model itself, bit for bit, ") + f.name, pre.joinIntoString("; "));
        check(end.isEmpty(), juce::String("C2 End without Cab and time effects = Pre-Cab, bit for bit, ") + f.name, end.joinIntoString("; "));
        check(chain.isEmpty(), juce::String("C3 End = the model on the output of the full rig, bit for bit, ") + f.name, chain.joinIntoString("; "));
        check(latency.isEmpty(), juce::String("C4 same latency, ") + f.name, latency.joinIntoString("; "));
    }
    for (const bool studio : {false, true}) {
        auto rig = [&](bool eqOn, bool doubler) {
            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                eqSetup(p, 1, 1);
                full(p);
                set(p, P::kStereoIn, 0.0f);
                set(p, P::kEqPosition, 1.0f);
                set(p, P::kEqSecOn, eqOn ? 1.0f : 0.0f);
                set(p, P::kDoublerOn, doubler ? 1.0f : 0.0f);
                set(p, P::kDoublerLayout, studio ? 1.0f : 0.0f);
            }, 48000.0, 512, false, false);
            r->render(48000, 512);
            return r;
        };
        auto on = rig(true, true), off = rig(false, !studio);
        check(isClassOn(*on, *off, 1, studio), studio ? "C5 Doubler Studio stands behind the EQ at the end" : "C6 Doubler Legacy stays in front of the EQ at the end");
    }

    // ---------------- switching on a held note
    for (int model = 0; model < 4; ++model)
        for (int shape = 0; shape < 3; ++shape) {
            const juce::String name = juce::String(kModels[model]) + " " + kShapes[shape];
            const Setup setup = [&](BuzzRigProcessor& p) { set(p, P::kCabSecOn, 1.0f); eqSetup(p, model, shape); };
            Rig flat([&](BuzzRigProcessor& p) { setup(p); set(p, P::kEqSecOn, 0.0f); }), wet(setup);
            for (Rig* r : {&flat, &wet}) { r->held = true; r->render(24000, 512); }
            const double g = rms(wet.out[0], 12000) / rms(flat.out[0], 12000), bound = 1.25 * (1.0 + g) * (1.0 + g) / (4.0 * g);
            double worst = 0.0;
            for (int phase = 0; phase < 12; ++phase) {
                Rig r(setup, 48000.0, 64);
                r.held = true;
                r.render(24000 + 17 * phase, 64);
                std::vector<size_t> at;
                auto go = [&](float position, int samples) { at.push_back(r.out[0].size()); set(r.p, P::kEqPosition, position); r.render(samples, 64); };
                go(1.0f, 24000);
                go(0.0f, 24000);
                go(1.0f, 1664); // turned back in the middle of the fade (30 ms unheard, 10 ms fade)
                go(0.0f, 128);
                go(1.0f, 24000);
                const auto& y = r.out[0];
                const double steady = std::max(maxStep(y, at[0] - 9600, at[0]), maxStep(y, at[1] - 9600, at[1]));
                worst = std::max(worst, maxStep(y, at[0], y.size()) / steady);
            }
            check(worst <= bound && (shape == 0 ? std::abs(g - 1.0) < 0.05 : std::abs(20.0 * std::log10(g)) > 6.0),
                  "S1 no click: " + name, juce::String(worst, 3) + " x steady, bound " + juce::String(bound, 3) + ", EQ " + juce::String(20.0 * std::log10(g), 1) + " dB");
        }
    {
        juce::StringArray blocks, old, off;
        for (int model = 0; model < 4; ++model) {
            const Setup setup = [&](BuzzRigProcessor& p) { set(p, P::kCabSecOn, 1.0f); eqSetup(p, model, 1); };
            auto play = [&](int block) { // without the Cab, whose convolution itself differs by 1e-8 between block lengths
                auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) { eqSetup(p, model, 1); }, 48000.0, 4096);
                r->held = true;
                for (int k = 0; k < 3; ++k) {
                    set(r->p, P::kEqPosition, k == 1 ? 1.0f : 0.0f);
                    r->render(4096, block);
                }
                return r;
            };
            auto a = play(4096), b = play(64), c = play(1), d = play(333);
            if (!same(*a, *b) || !same(*a, *c) || !same(*a, *d)) blocks.add(kModels[model]);

            Rig r(setup);
            r.held = true;
            r.render(24000, 512);
            set(r.p, P::kEqPosition, 1.0f);
            r.render(4800, 512);
            r.silent = true;
            r.render(48000, 512);
            const size_t from = r.out[0].size();
            set(r.p, P::kEqPosition, 0.0f);
            r.render(24000, 512);
            if (peak(r.out[0], from) > 1.0e-5f) old.add(juce::String(kModels[model]) + " " + juce::String(peak(r.out[0], from)));

            Rig still([&](BuzzRigProcessor& p) { setup(p); set(p, P::kEqSecOn, 0.0f); }), moved([&](BuzzRigProcessor& p) { setup(p); set(p, P::kEqSecOn, 0.0f); });
            for (int k = 0; k < 40; ++k) {
                set(moved.p, P::kEqPosition, k % 2 ? 1.0f : 0.0f);
                still.run(512);
                moved.run(512);
            }
            if (!same(still, moved)) off.add(kModels[model]);
        }
        check(blocks.isEmpty(), "S2 the switch is the same with blocks of 4096, 333, 64 and 1", blocks.joinIntoString("; "));
        check(old.isEmpty(), "S3 nothing old when the EQ returns on silence", old.joinIntoString("; "));
        check(off.isEmpty(), "S4 EQ section off: the position changes nothing", off.joinIntoString("; "));

        const Setup end = [&](BuzzRigProcessor& p) { eqSetup(p, 2, 1); full(p); set(p, P::kEqPosition, 1.0f); };
        Rig used(end), fresh(end);
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* r : {&used, &fresh}) r->render(24000, 512);
        check(same(used, fresh), "S5 releaseResources + prepareToPlay: sound of a new instance");
    }

    { // ---------------- state, presets, sides of the rig
        BuzzRigProcessor a, b;
        set(a, P::kEqPosition, 1.0f);
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(get(b, P::kEqPosition) == 1.0f && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        auto* own = xml->getChildByAttribute("id", P::kEqPosition);
        const bool stored = own != nullptr;
        if (stored) xml->removeChildElement(own, true);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        check(stored && get(b, P::kEqPosition) == 0.0f, "Z2 an old project over an instance with End: Pre-Cab");
        bool pre = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kEqPosition, 1.0f);
            a.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            pre = pre && get(a, P::kEqPosition) == get(fresh, P::kEqPosition) && (i >= 9 || get(a, P::kEqPosition) == 0.0f);
        }
        check(pre, "Z3 every factory preset places the EQ itself, the first nine before the Cab");

        BuzzRigProcessor p;
        p.selectAbSide(1); // B starts as a copy of A
        set(p, P::kEqPosition, 1.0f);
        p.selectAbSide(0);
        const bool onA = p.getAbStatus().active == 0 && get(p, P::kEqPosition) == 0.0f;
        p.selectAbSide(1);
        check(onA && p.getAbStatus().active == 1 && get(p, P::kEqPosition) == 1.0f, "Z4 the position belongs to a side of the rig");
    }

    { // ---------------- real time
        Rig r({}, 48000.0, 512, false, false);
        r.render(4800, 512);
        g_allocs = 0;
        for (int b = 0; b < 500; ++b) {
            set(r.p, P::kEqPosition, b % 7 < 3 ? 1.0f : 0.0f);
            set(r.p, P::kEqMode, static_cast<float>(b / 25 % 4));
            set(r.p, P::kEqSecOn, b % 90 < 80 ? 1.0f : 0.0f);
            r.run(b == 250 ? 30000 : b % 5 ? 64 : 900);
        }
        bool finite = true;
        for (float v : r.out[0]) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
