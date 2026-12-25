// buzzrig_radio_connect_test — v3 card 15-radio-int: Radio / Lo-Fi inside the real BuzzRigProcessor against the BuzzRig Radio
// satellite, headless. A WAV as argv[1] adds the same parity on a DI.
//
// Acceptance bounds, fixed before the first run:
//   * on: the output is the satellite's output for the same rig without Radio, bit for bit: three colours, Mono on / off, noise
//     off / low / high, limited high cut, 44.1 / 48 / 96 kHz, blocks 1 / 64 / 512 / 4096 / uneven, mono and stereo;
//   * place: behind Shimmer, in front of the EQ at the end of the chain and the Studio Doubler, whatever the POST-FX switch says;
//   * bypass (default): bit-identical to a rig that never heard of Radio, latency never changes;
//   * noise after bypass: exact zero on silence within 16 ms (the 15 ms fade of the core and one block edge);
//   * bypass, colour, Mono, Mix, cuts on a held note, noise off: largest step <= 1.25 x the larger steady one;
//   * no operator new in processBlock; the state survives, an old project switches Radio off.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "satellite/RadioSatelliteProcessor.h"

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
using buzzrig::satellite::RadioSatelliteProcessor;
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
float get(BuzzRigProcessor& p, const juce::String& id) { return p.getAPVTS().getRawParameterValue(id)->load(); }
void set(juce::AudioProcessorValueTreeState& s, const juce::String& id, float v) {
    auto* prm = s.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
void set(BuzzRigProcessor& p, const juce::String& id, float v) { set(p.getAPVTS(), id, v); }
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
double maxStep(const std::vector<float>& v, size_t from, size_t to) {
    double worst = 0.0;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, v.size()); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return worst;
}
float peak(const std::vector<float>& v, size_t from = 0) {
    float p = 0.0f;
    for (size_t i = from; i < v.size(); ++i) p = std::max(p, std::abs(v[i]));
    return p;
}

struct Knobs { float low = 420, high = 2800, drive = 38, mode = 2, mono = 1, noise = 0, mix = 100; };
const char* const kIds[7] = {"low_cut", "high_cut", "drive", "mode", "mono", "noise", "mix"};
void turn(juce::AudioProcessorValueTreeState& s, const juce::String& prefix, const Knobs& k) {
    const float v[7] = {k.low, k.high, k.drive, k.mode, k.mono, k.noise, k.mix};
    for (int i = 0; i < 7; ++i) set(s, prefix + kIds[i], v[i]);
}
void radioOn(BuzzRigProcessor& p, const Knobs& k = {}) {
    turn(p.getAPVTS(), "radio_", k);
    set(p, P::kRadioBypass, 0.0f);
}

std::vector<float> g_di;
enum class Input { Notes, Noise, Held, Silence, Di };
using Setup = std::function<void(BuzzRigProcessor&)>;
struct Rig {
    double sr;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out[2];
    std::vector<int> sizes;
    Input input = Input::Notes;
    juce::Random random{17};

    Rig(const Setup& setup, double rate = 48000.0, int block = 512, bool mono = false, bool bare = true) : sr(rate) {
        if (mono) {
            auto layout = p.getBusesLayout();
            layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
            layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
            if (!p.setBusesLayout(layout)) check(false, "mono bus layout accepted");
        }
        set(p, P::kDoublerOn, 0.0f);
        if (bare)
            for (auto* id : {P::kSecDriveOn, P::kSecModOn, P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kPostFxSecOn}) set(p, id, 0.0f);
        set(p, P::kStereoIn, 1.0f);
        set(p, P::kGateThresh, -96.0f);
        if (setup) setup(p);
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    float sample(long long i, int c) {
        if (input == Input::Silence) return 0.0f;
        if (input == Input::Noise) return 0.2f * (random.nextFloat() * 2.0f - 1.0f);
        if (input == Input::Di) return g_di[static_cast<size_t>(i) % g_di.size()] * (c ? 0.7f : 1.0f);
        const double t0 = static_cast<double>(i) / sr;
        if (input == Input::Held) return static_cast<float>(0.2 * std::sin(2.0 * juce::MathConstants<double>::pi * 659.26 * t0));
        const double t = std::fmod(t0, 0.25), w = 2.0 * juce::MathConstants<double>::pi * (c ? 110.0 : 82.41);
        return static_cast<float>(0.2 * std::min(1.0, t * 500.0) * std::exp(-t * 9.0) * (std::sin(w * t) + 0.4 * std::sin(5.0 * w * t) + 0.3 * std::sin(21.0 * w * t)));
    }
    void run(int n) {
        const int chans = p.getTotalNumOutputChannels();
        juce::AudioBuffer<float> buf(chans, n);
        juce::MidiBuffer midi;
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < chans; ++c) buf.setSample(c, i, sample(pos + i, c));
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

// The satellite on the output of `dry`, block by block.
std::vector<std::vector<float>> satelliteOn(const Rig& dry, const Knobs& k) {
    std::vector<std::vector<float>> y{dry.out[0]};
    if (!dry.out[1].empty()) y.push_back(dry.out[1]);
    RadioSatelliteProcessor s;
    turn(s.getValueTreeState(), {}, k);
    const auto set1 = y.size() == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    s.setBusesLayout({{set1}, {set1}});
    s.prepareToPlay(dry.sr, 512);
    size_t at = 0;
    juce::MidiBuffer midi;
    for (int m : dry.sizes) {
        float* io[2] = {y[0].data() + at, y.size() > 1 ? y[1].data() + at : nullptr};
        juce::AudioBuffer<float> view(io, static_cast<int>(y.size()), m);
        s.processBlock(view, midi);
        at += static_cast<size_t>(m);
    }
    return y;
}
bool equals(const Rig& r, const std::vector<std::vector<float>>& y) { return r.out[0] == y[0] && (y.size() < 2 || r.out[1] == y[1]); }
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1) {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
        if (std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(file)); r != nullptr) {
            juce::AudioBuffer<float> b(static_cast<int>(r->numChannels), static_cast<int>(std::min<juce::int64>(r->lengthInSamples, 48000 * 20)));
            r->read(&b, 0, b.getNumSamples(), 0, true, true);
            g_di.assign(b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
        }
        check(!g_di.empty(), "DI read", juce::String(static_cast<int>(g_di.size())));
        if (g_di.empty()) return 1;
    }

    { // ---------------- parameters
        BuzzRigProcessor p;
        const auto& all = p.getParameters();
        auto withId = [&](int i) { return dynamic_cast<juce::RangedAudioParameter*>(all[i]); };
        int at = 0;
        while (at < all.size() && withId(at)->paramID != P::kEqPosition) ++at;
        const auto desc = buzzrig::card::radioModuleDesc();
        juce::StringArray wrong;
        for (int i = 0; i < 8; ++i) {
            const auto& d = desc.params[static_cast<size_t>(i)];
            if (at + 1 + i >= all.size()) { wrong.add("missing " + d.id); continue; }
            auto* prm = withId(at + 1 + i);
            const double def = d.id == "bypass" ? 1.0 : d.def;
            if (prm->paramID != "radio_" + juce::String(d.id) || prm->getVersionHint() != 9 || !prm->getName(99).startsWith("RADIO ")
                || std::abs(prm->convertFrom0to1(prm->getDefaultValue()) - def) > 0.01)
                wrong.add(prm->paramID);
        }
        check(wrong.isEmpty(), "P1 the eight parameters of the description after eqPosition, version hint 9, bypassed by default", wrong.joinIntoString(" "));
    }

    // ---------------- parity with the satellite
    struct Format { const char* name; double sr; int prepared, block; bool mono; };
    const Format formats[] = {{"48 kHz block 512", 48000, 512, 512, false}, {"44.1 kHz block 64", 44100, 64, 64, false},
                              {"96 kHz block 4096", 96000, 4096, 4096, false}, {"48 kHz uneven", 48000, 512, 0, false},
                              {"48 kHz uneven mono", 48000, 256, 0, true}, {"48 kHz block 1", 48000, 1, 1, false}};
    const Setup full = [](BuzzRigProcessor& p) {
        for (auto* id : {P::kTremOn, P::kDlyOn, P::kRdlOn, P::kRevOn, P::kShimmerOn}) set(p, id, 1.0f);
        set(p, P::kAmpOutput, -18.0f);
    };
    std::vector<Input> inputs{Input::Notes, Input::Noise};
    if (!g_di.empty()) inputs.push_back(Input::Di);
    for (const auto& f : formats) {
        juce::StringArray wrong, bypassed;
        int cases = 0;
        for (const auto input : inputs)
            for (int mode = 0; mode < 3; ++mode)
                for (int mono = 0; mono < 2; ++mono)
                    for (int noise = 0; noise < 3; ++noise) {
                        const Knobs k{noise == 1 ? 1500.0f : 420.0f, noise == 1 ? 1000.0f : 3333.0f, 20.0f + 35.0f * static_cast<float>(noise),
                                      static_cast<float>(mode), static_cast<float>(mono), static_cast<float>(noise), mono ? 100.0f : 63.0f};
                        const bool whole = noise == 2; // the whole rig in front, otherwise only the gate and Transpose
                        const int total = f.block == 1 ? 6000 : static_cast<int>((input == Input::Di ? 3.0 : 0.4) * f.sr);
                        auto rig = [&](bool on) {
                            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                                if (whole) full(p);
                                if (on) radioOn(p, k);
                                else turn(p.getAPVTS(), "radio_", k); // knobs moved, still bypassed
                            }, f.sr, f.prepared, f.mono, !whole);
                            r->input = input;
                            r->render(total, f.block);
                            return r;
                        };
                        auto on = rig(true), off = rig(false);
                        ++cases;
                        const juce::String name = juce::String(static_cast<int>(input)) + "/" + juce::String(mode) + juce::String(mono) + juce::String(noise);
                        if (!equals(*on, satelliteOn(*off, k)) || same(*on, *off) || peak(on->out[0]) > 0.85f) wrong.add(name + " peak " + juce::String(peak(on->out[0])));
                        if (on->p.getLatencySamples() != off->p.getLatencySamples()) wrong.add(name + " latency");
                        if (noise == 2 && mode == 0) {
                            Rig plain([&](BuzzRigProcessor& p) { if (whole) full(p); }, f.sr, f.prepared, f.mono, !whole);
                            plain.input = input;
                            plain.render(total, f.block);
                            if (!same(plain, *off)) bypassed.add(name);
                        }
                    }
        check(wrong.isEmpty(), juce::String("C1 = the satellite, bit for bit, ") + f.name, juce::String(cases) + " cases " + wrong.joinIntoString("; "));
        check(bypassed.isEmpty(), juce::String("C2 bypassed: the knobs change nothing, ") + f.name, bypassed.joinIntoString("; "));
    }

    { // ---------------- place in the chain
        auto rig = [&](bool radio, bool eq, bool doubler, bool postFx) {
            auto r = std::make_unique<Rig>([&](BuzzRigProcessor& p) {
                full(p);
                set(p, P::kStereoIn, 0.0f);
                set(p, P::kPostFxSecOn, postFx ? 1.0f : 0.0f);
                set(p, P::kEqPosition, 1.0f);
                set(p, P::kEqSecOn, eq ? 1.0f : 0.0f);
                set(p, P::kEqBand[4], 6.0f);
                set(p, P::kDoublerLayout, 1.0f);
                set(p, P::kDoublerOn, doubler ? 1.0f : 0.0f);
                if (radio) radioOn(p);
            }, 48000.0, 512, false, false);
            r->render(48000, 512);
            return r;
        };
        auto all = rig(true, true, true, true), before = rig(false, false, false, true);
        auto y = satelliteOn(*before, {});
        buzzrig::GraphicEQ9 eq;
        buzzrig::StereoDoubler doubler;
        eq.prepare(48000.0);
        doubler.prepare(48000.0);
        std::array<float, 9> gains{};
        gains[4] = get(all->p, P::kEqBand[4]);
        for (size_t at = 0; at < 48000; at += 512) {
            const int m = static_cast<int>(std::min<size_t>(512, 48000 - at));
            float* io[2] = {y[0].data() + at, y[1].data() + at};
            juce::AudioBuffer<float> view(io, 2, m);
            eq.process(view, true, gains, get(all->p, P::kEqHpf), get(all->p, P::kEqLpf), buzzrig::EqMode::Classic, false);
            doubler.process(view, true, get(all->p, P::kDoublerSprd), false);
        }
        check(equals(*all, y), "C3 Shimmer -> Radio -> EQ at the end -> Studio Doubler, bit for bit");
        auto on = rig(true, false, false, false), off = rig(false, false, false, false);
        check(equals(*on, satelliteOn(*off, {})) && !same(*on, *off), "C4 the POST-FX switch does not touch Radio");
    }

    { // ---------------- switching on a held note
        const struct { const char* id; float a, b; const char* name; } switches[] = {
            {P::kRadioBypass, 0, 1, "bypass"}, {P::kRadioMode, 2, 0, "Telephone to Tube"}, {P::kRadioMode, 0, 1, "Tube to Transistor"},
            {P::kRadioMono, 1, 0, "Mono"}, {P::kRadioMix, 100, 0, "Mix 100 to 0"}, {P::kRadioLowCut, 80, 1500, "Low Cut 80 to 1500"},
            {P::kRadioHighCut, 8000, 1000, "High Cut 8000 to 1000"}, {P::kRadioDrive, 0, 100, "Drive 0 to 100"}};
        for (const auto& s : switches) {
            double worst = 0.0;
            for (int phase = 0; phase < 12; ++phase) {
                Rig r([&](BuzzRigProcessor& p) { radioOn(p); set(p, s.id, s.a); }, 48000.0, 64);
                r.input = Input::Held;
                r.render(24000 + 17 * phase, 64);
                const size_t a = r.out[0].size();
                set(r.p, s.id, s.b);
                r.render(24000, 64);
                const size_t b = r.out[0].size();
                set(r.p, s.id, s.a);
                r.render(24000, 64);
                set(r.p, s.id, s.b);
                r.render(320, 64); // back in the middle of the fade
                set(r.p, s.id, s.a);
                r.render(24000, 64);
                const auto& y = r.out[0];
                worst = std::max(worst, maxStep(y, a, y.size()) / std::max(maxStep(y, a - 9600, a), maxStep(y, b - 9600, b)));
            }
            check(worst <= 1.25, juce::String("S1 no click: ") + s.name, juce::String(worst, 3) + " x steady");
        }
    }
    { // ---------------- noise, pauses, restart
        juce::StringArray left;
        double latest = 0.0;
        for (const double sr : {44100.0, 48000.0, 96000.0})
            for (const float noise : {1.0f, 2.0f})
                for (const int block : {64, 512}) {
                    Rig r([&](BuzzRigProcessor& p) { Knobs k; k.noise = noise; radioOn(p, k); }, sr, block);
                    r.input = Input::Silence;
                    r.render(static_cast<int>(0.5 * sr), block);
                    const size_t from = r.out[0].size();
                    const bool heard = peak(r.out[0], from - 9600) > 1.0e-4f;
                    set(r.p, P::kRadioBypass, 1.0f);
                    r.render(static_cast<int>(0.5 * sr), block);
                    size_t last = from;
                    for (size_t i = from; i < r.out[0].size(); ++i) if (r.out[0][i] != 0.0f || r.out[1][i] != 0.0f) last = i + 1;
                    const double ms = 1000.0 * static_cast<double>(last - from) / sr;
                    latest = std::max(latest, ms);
                    if (!heard || ms > 16.0) left.add(juce::String(sr) + "/" + juce::String(noise) + " " + juce::String(ms));
                }
        check(left.isEmpty(), "S2 the noise ends in exact zero after bypass", "after " + juce::String(latest, 2) + " ms " + left.joinIntoString("; "));

        Rig r([](BuzzRigProcessor& p) { radioOn(p); });
        r.input = Input::Held;
        r.render(24000 - 64, 512);
        set(r.p, P::kRadioBypass, 1.0f);
        r.render(2048, 512);
        r.input = Input::Silence;
        r.render(24000, 512);
        const size_t from = r.out[0].size();
        set(r.p, P::kRadioBypass, 0.0f);
        r.render(24000, 512);
        check(peak(r.out[0], from) < 1.0e-6f, "S3 nothing old when Radio returns on silence", juce::String(peak(r.out[0], from)));

        const Setup on = [](BuzzRigProcessor& p) { Knobs k; k.noise = 2.0f; radioOn(p, k); };
        Rig used(on), fresh(on);
        used.render(24000, 512);
        used.p.releaseResources();
        used.p.prepareToPlay(48000.0, 512);
        for (auto& ch : used.out) ch.clear();
        used.pos = 0;
        for (Rig* q : {&used, &fresh}) q->render(24000, 512);
        check(same(used, fresh), "S4 releaseResources + prepareToPlay: sound of a new instance, noise included");
    }

    { // ---------------- state, presets, sides of the rig
        BuzzRigProcessor a, b;
        radioOn(a, {500, 1000, 71, 1, 0, 2, 44});
        const auto saved = stateOf(a);
        b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(get(b, P::kRadioBypass) == 0.0f && std::abs(get(b, P::kRadioDrive) - 71.0f) < 0.01f && stateOf(b) == saved, "Z1 save, load, save: identical");
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())));
        int removed = 0;
        for (auto* e = xml->getFirstChildElement(); e != nullptr;) {
            auto* next = e->getNextElement();
            if (e->getStringAttribute("id").startsWith("radio_")) { xml->removeChildElement(e, true); ++removed; }
            e = next;
        }
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary(*xml, old);
        b.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor plain;
        bool defaults = true;
        for (auto* id : kIds) defaults = defaults && std::abs(get(b, juce::String("radio_") + id) - get(plain, juce::String("radio_") + id)) < 1.0e-3f; // 420 / 419.99997
        check(removed == 8 && defaults && get(b, P::kRadioBypass) == 1.0f, "Z2 an old project over an instance with Radio on: bypassed, defaults");
        bool off = true;
        for (int i = 0; i < a.getNumPrograms(); ++i) {
            set(a, P::kRadioBypass, 0.0f);
            a.setCurrentProgram(i);
            BuzzRigProcessor fresh;
            fresh.setCurrentProgram(i);
            off = off && get(a, P::kRadioBypass) == get(fresh, P::kRadioBypass) && (i >= 9 || get(a, P::kRadioBypass) == 1.0f);
        }
        check(off, "Z3 every factory preset decides about Radio itself, the first nine bypass it");
        BuzzRigProcessor p;
        p.selectAbSide(1); // B starts as a copy of A
        radioOn(p, {500, 1000, 71, 1, 0, 2, 44});
        p.selectAbSide(0);
        const bool onA = p.getAbStatus().active == 0 && get(p, P::kRadioBypass) == 1.0f && get(p, P::kRadioMode) == 2.0f;
        p.selectAbSide(1);
        check(onA && get(p, P::kRadioBypass) == 0.0f && get(p, P::kRadioMode) == 1.0f, "Z4 Radio belongs to a side of the rig");
    }

    { // ---------------- real time, wild automation
        Rig r({}, 48000.0, 512, false, false);
        r.render(4800, 512);
        g_allocs = 0;
        juce::Random random(3);
        for (int b = 0; b < 800; ++b) {
            for (auto* id : kIds) if (random.nextInt(4) == 0) r.p.getAPVTS().getParameter(juce::String("radio_") + id)->setValueNotifyingHost(random.nextFloat());
            set(r.p, P::kRadioBypass, b % 50 < 40 ? 0.0f : 1.0f);
            set(r.p, P::kTunerMute, b % 110 > 100 ? 1.0f : 0.0f);
            r.run(b == 250 ? 30000 : b % 5 ? 64 : 900);
        }
        bool finite = true;
        for (const auto& ch : r.out)
            for (float v : ch) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
        check(g_allocs.load() == 0, "R1 no operator new in processBlock", juce::String(g_allocs.load()));
        check(finite, "R2 output finite");
    }

    std::cout << g_pass << " PASS, " << g_fail << " FAIL\n";
    return g_fail == 0 ? 0 : 1;
}
