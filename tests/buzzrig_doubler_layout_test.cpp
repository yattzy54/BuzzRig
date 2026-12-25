// buzzrig_doubler_layout_test - v3 card 12-doubler: Doubler position (doublerLayout Legacy = after Cab, Studio = last stage after Delay/Reverb).
// Criteria D1..D10 are fixed in iterations/12-doubler.md before the measurements. Exit 0 = all PASS.
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/BuzzRigEffects.h"
#include "buzzrig/dsp/DualCabIR.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <string>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

static std::atomic<long> g_allocs{0};
static thread_local bool g_count = false;
void* operator new(std::size_t n) { if (g_count) g_allocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { if (g_count) g_allocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int g_pass = 0, g_fail = 0;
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
// Everything off except EQ / Amp / Cab / Post-FX sections; Delay + Reverb + Doubler as requested.
static void setup(juce::AudioProcessorValueTreeState& a, int eqMode, bool dbl, bool fx, bool stereoIn, bool layoutStudio) {
    const std::pair<const char*, double> v[] = {
        {P::kSecPreFxOn, 0}, {P::kSecPitchOn, 0}, {P::kSecDriveOn, 0}, {P::kSecModOn, 0}, {P::kAmpSecOn, 1}, {P::kEqSecOn, 1}, {P::kCabSecOn, 1}, {P::kPostFxSecOn, 1},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0}, {P::kGrindOn, 0},
        {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
        {P::kEqMode, static_cast<double>(eqMode)}, {P::kDlyOn, fx ? 1 : 0}, {P::kRevOn, fx ? 1 : 0},
        {P::kDoublerOn, dbl ? 1 : 0}, {P::kDoublerSprd, 11.5}, {P::kStereoIn, stereoIn ? 1 : 0},
        {P::kDoublerLayout, layoutStudio ? 1 : 0},
    };
    for (const auto& [id, x] : v) setPlain(a, id, x);
}
// Plucked 110 Hz + harmonics, decaying bursts every 0.5 s for 2 s, then 2 s of silence (Delay/Reverb tail). Level kept low so that the
// output stays below the softclip knee (0.89): the exact comparison against an offline StereoDoubler needs a linear output stage.
static Buf pluck(double sr, bool stereoDecorrelated) {
    const int n = static_cast<int>(4.0 * sr);
    Buf b(2, n); b.clear();
    for (int i = 0; i < static_cast<int>(2.0 * sr); ++i) {
        const double t = std::fmod(i / sr, 0.5);
        const double env = std::exp(-t * 6.0);
        double s = 0.0;
        for (int h = 1; h <= 6; ++h) s += std::sin(2.0 * M_PI * 110.0 * h * i / sr + 0.7 * h) / h;
        const float v = static_cast<float>(0.05 * env * s);
        b.setSample(0, i, v);
        b.setSample(1, i, stereoDecorrelated ? 0.6f * static_cast<float>(0.05 * env * std::sin(2.0 * M_PI * 165.0 * i / sr)) : v);
    }
    return b;
}
static Buf note(int n, double sr) {
    Buf b(2, n);
    for (int i = 0; i < n; ++i) { const float v = 0.05f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * i / sr)); b.setSample(0, i, v); b.setSample(1, i, v); }
    return b;
}
template <class Hook>
static Buf render(BuzzRigProcessor& p, const Buf& in, double sr, int block, Hook hook) {
    p.setPlayConfigDetails(2, 2, sr, block);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block);
    Buf out(2, in.getNumSamples());
    juce::MidiBuffer midi;
    {   // Same recipe as buzzrig_render: the cab IR convolution installs asynchronously, so run silent blocks with short sleeps
        // (wall clock) and then reset all DSP state - otherwise two renders differ by the loader timing.
        Buf wz(2, block);
        for (int b = 0; b < 40; ++b) { wz.clear(); p.processBlock(wz, midi); midi.clear(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        p.releaseResources();
    }
    for (int pos = 0; pos < in.getNumSamples(); pos += block) {
        const int n = std::min(block, in.getNumSamples() - pos);
        hook(pos);
        Buf w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, n);
        p.processBlock(w, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, w, c, 0, n);
    }
    return out;
}
static Buf renderPlain(BuzzRigProcessor& p, const Buf& in, double sr, int block) { return render(p, in, sr, block, [](int) {}); }
static bool identical(const Buf& a, const Buf& b) {
    return a.getNumSamples() == b.getNumSamples()
        && std::memcmp(a.getReadPointer(0), b.getReadPointer(0), sizeof(float) * static_cast<size_t>(a.getNumSamples())) == 0
        && std::memcmp(a.getReadPointer(1), b.getReadPointer(1), sizeof(float) * static_cast<size_t>(a.getNumSamples())) == 0;
}
// D6 tolerance (11-amp-double, before it 11-cab-double and 16-test-debt). The block size changes the rounding of the partitioned FFT convolution
// of the Cab (about -135 dB); without the Cab the chain is bit-exact (D6b, D6c). Worst measured difference of the full chain (4 EQ x 3 rates):
// RMS -132.9 dB re. the signal, max sample 4.5e-7 of the peak. Limits keep ~12 dB margin; with the Delay and Reverb filters in float it was
// -93.9 dB, with the Cab filters in float too -76.9 dB.
static constexpr double kD6MaxRmsDb = -120.0;
static constexpr double kD6MaxSampleRel = 2.0e-6;   // of the reference peak
static constexpr double kCabNoiseMaxDb = -120.0;    // D6d, criterion of the card 11-cab-double
static constexpr double kFilterNoiseMaxDb = -120.0; // D6e, criterion of the card 11-amp-double
struct Diff { double rmsRelDb, maxRel, maxAbs; };
static Diff diffOf(const Buf& a, const Buf& ref) {
    double e = 0.0, r = 0.0, m = 0.0, pk = 0.0;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < ref.getNumSamples(); ++i) {
        const double x = ref.getSample(c, i), d = std::abs(static_cast<double>(a.getSample(c, i)) - x);
        m = std::max(m, d); pk = std::max(pk, std::abs(x)); e += d * d; r += x * x;
    }
    return {10.0 * std::log10(e / (r + 1e-30) + 1e-30), m / (pk + 1e-30), m};
}
static double maxStep(const Buf& b, int ch, int from, int to) {
    double m = 0.0;
    from = std::max(from, 1);
    for (int i = from; i < std::min(to, b.getNumSamples()); ++i) m = std::max(m, static_cast<double>(std::abs(b.getSample(ch, i) - b.getSample(ch, i - 1))));
    return m;
}
static double peakOf(const Buf& b) {
    double pk = 0.0;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) {
        const float v = b.getSample(c, i);
        if (!std::isfinite(v)) return 1e9;
        pk = std::max(pk, static_cast<double>(std::abs(v)));
    }
    return pk;
}
static double rmsDb(const Buf& b, int ch, int from, int to) {
    double s = 0.0; int n = 0;
    for (int i = from; i < std::min(to, b.getNumSamples()); ++i, ++n) s += static_cast<double>(b.getSample(ch, i)) * b.getSample(ch, i);
    return 10.0 * std::log10(s / std::max(1, n) + 1e-30);
}
static Buf offlineDoubler(const Buf& legOff, double sr) {
    Buf ref(legOff);
    buzzrig::StereoDoubler dbl; dbl.prepare(sr);
    for (int pos = 0; pos < ref.getNumSamples(); pos += 512) {
        const int n = std::min(512, ref.getNumSamples() - pos);
        Buf w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, ref, c, pos, n);
        dbl.process(w, true, 11.5f, false);
        for (int c = 0; c < 2; ++c) ref.copyFrom(c, pos, w, c, 0, n);
    }
    return ref;
}
static std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return BuzzRigProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}

// D6d (11-cab-double): noise of the Cab filters. A one-sample IR leaves only the filters and the rounding of the FFT convolution; the
// reference is the same filter chain (RBJ, the formulas of DualCabIR.cpp) with coefficients and state in double.
struct RefBiquad {
    double b0, b1, b2, a1, a2, z1 = 0.0, z2 = 0.0;
    enum Type { Hpf, Lpf, LowShelf, HighShelf, Peak };
    RefBiquad(Type type, double sr, double freq, double q, double gainDb = 0.0) {
        const double w = 2.0 * M_PI * freq / sr, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        const double A = std::pow(10.0, gainDb / 40.0), k = 2.0 * std::sqrt(A) * al;
        double a0 = 1.0 + al; a1 = -2.0 * c; a2 = 1.0 - al;
        if (type == Hpf) { b0 = b2 = (1.0 + c) / 2.0; b1 = -(1.0 + c); }
        else if (type == Lpf) { b0 = b2 = (1.0 - c) / 2.0; b1 = 1.0 - c; }
        else if (type == Peak) { b0 = 1.0 + al * A; b1 = -2.0 * c; b2 = 1.0 - al * A; a0 = 1.0 + al / A; a2 = 1.0 - al / A; }
        else {
            const double m = type == LowShelf ? 1.0 : -1.0;   // the high shelf mirrors the signs of the cosine
            b0 = A * ((A + 1.0) - m * (A - 1.0) * c + k); b1 = m * 2.0 * A * ((A - 1.0) - m * (A + 1.0) * c); b2 = A * ((A + 1.0) - m * (A - 1.0) * c - k);
            a0 = (A + 1.0) + m * (A - 1.0) * c + k; a1 = -m * 2.0 * ((A - 1.0) + m * (A + 1.0) * c); a2 = (A + 1.0) + m * (A - 1.0) * c - k;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
    double process(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
// position: Mic Position of the slot. computed: the law of the computed cabinets (all three mic filters work), not that of a
// file of the user; the unit IR stays.
static double cabNoiseDb(const juce::File& unitIr, const Buf& in, double sr, int block, double hpfHz, double position, bool computed) {
    buzzrig::DualCabIR cab;
    const auto error = cab.loadCustomIR(0, unitIr);
    if (error.isNotEmpty()) { std::cout << "INFO  D6d " << error << "\n"; return 0.0; }
    cab.prepare(sr, block);
    buzzrig::CabChannelParams a, b;
    a.hpfHz = static_cast<float>(hpfHz);
    a.micPos = static_cast<float>(position);
    b.enabled = false;
    if (computed) {
        buzzrig::DualCabIR cabinet; // slot A of a new instance holds a computed cabinet
        cab.voiceAs(0, cabinet, 0);
    }
    // The laws of 11-cab-distance: a file of the user has no Distance and Position leaves it as it is at 0.25; a computed
    // cabinet has a high shelf and a low shelf that follow Distance.
    const double pos = a.micPos, dist = a.micDist, own = computed ? 0.0 : 1.0;
    RefBiquad chain[] = {{RefBiquad::Hpf, sr, a.hpfHz, 0.707}, {RefBiquad::Lpf, sr, a.lpfHz, 0.707},
                         {RefBiquad::HighShelf, sr, 2200.0, 0.70, (0.25 - pos) * 18.0 - pos * 4.0 + own + (1.0 - own) * dist * 3.5},
                         {RefBiquad::Peak, sr, 3500.0, 1.4, -pos * 7.5 + own * 1.875},
                         {RefBiquad::LowShelf, sr, 210.0, 0.70, (1.0 - own) * (0.20 - dist) * 10.0}};
    const double gain = 0.125 * static_cast<double>(std::cos(0.25f * 3.14159265f) * 1.41421356f);   // Normalise::yes, centre pan
    double noise = 0.0, signal = 0.0;
    for (int pos0 = 0; pos0 < in.getNumSamples(); pos0 += block) {
        const int n = std::min(block, in.getNumSamples() - pos0);
        Buf w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos0, n);
        cab.process(w, a, b, true);
        for (int i = 0; i < n; ++i) {
            double y = static_cast<double>(in.getSample(0, pos0 + i));
            for (auto& f : chain) y = f.process(y);
            y *= gain;
            const double d = static_cast<double>(w.getSample(0, i)) - y;
            noise += d * d; signal += y * y;
        }
    }
    return 10.0 * std::log10(noise / (signal + 1e-30) + 1e-30);
}

// D6e (11-amp-double): noise of the Amp, OD, DRT, Delay and Reverb filters.
// Amp: an identity NAM model leaves the filters before and after the core, compared with the same chain in double. The tube stages of the
// built-in channels use the same Biquad type.
static double ampNoiseDb(const Buf& in, double sr, int block) {
    const auto model = juce::File::createTempFile(".nam");
    model.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":1,\"bias\":false},\"weights\":[1.0],\"sample_rate\":"
                          + juce::String(sr, 1) + "}");
    buzzrig::NamAmpEngine amp;
    amp.prepare(sr, block);
    const auto error = amp.loadNamModel(2, model);
    model.deleteFile();
    if (error.isNotEmpty()) { std::cout << "INFO  D6e " << error << "\n"; return 0.0; }
    buzzrig::AmpChannelParams a;
    a.normalizeNam = false;
    a.bass = 10.0f; a.mid = 3.0f; a.treble = 7.0f; a.presence = 6.0f; a.depth = 10.0f;
    RefBiquad chain[] = {{RefBiquad::Hpf, sr, 14.0, 0.707}, {RefBiquad::Hpf, sr, 18.0, 0.707}, {RefBiquad::LowShelf, sr, 115.0, 0.75, 6.5},
                         {RefBiquad::Peak, sr, 850.0, 0.85, -2.2}, {RefBiquad::HighShelf, sr, 3200.0, 0.75, 2.6}, {RefBiquad::Peak, sr, 4100.0, 0.9, 1.3},
                         {RefBiquad::LowShelf, sr, 92.0, 0.8, 6.0}, {RefBiquad::Lpf, sr, std::min(19500.0, sr * 0.48), 0.707}};
    double noise = 0.0, signal = 0.0;
    for (int pos = 0; pos < in.getNumSamples(); pos += block) {
        const int n = std::min(block, in.getNumSamples() - pos);
        Buf w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, n);
        amp.process(w, 2, a, false);
        for (int i = 0; i < n; ++i) {
            double y = static_cast<double>(in.getSample(0, pos + i));
            for (auto& f : chain) y = f.process(y);
            const double d = static_cast<double>(w.getSample(0, i)) - y;
            noise += d * d; signal += y * y;
        }
    }
    return 10.0 * std::log10(noise / (signal + 1e-30) + 1e-30);
}
// Delay and Reverb: for a linear block f(x) and f(0.7 x) / 0.7 differ only by roundoff (two uncorrelated noises, so 3 dB above one). No
// second FDN is needed as a reference. The Delay runs at -72 dB, far below its tanh ceiling.
template <class Make>
static double scalingNoiseDb(const Buf& in, float level, Make make) {
    const auto run = [&](float gain) {
        auto fx = make();
        Buf out(2, in.getNumSamples());
        for (int pos = 0; pos < in.getNumSamples(); pos += 512) {
            const int n = std::min(512, in.getNumSamples() - pos);
            Buf w(2, n);
            for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in.getReadPointer(c, pos), n, gain);
            fx(w);
            for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, w, c, 0, n);
        }
        return out;
    };
    const auto a = run(level), b = run(level * 0.7f);
    double noise = 0.0, signal = 0.0;
    for (int i = 0; i < in.getNumSamples(); ++i) {
        const double x = a.getSample(0, i), d = static_cast<double>(b.getSample(0, i)) / static_cast<double>(0.7f) - x;
        noise += d * d; signal += x * x;
    }
    return 10.0 * std::log10(noise / (signal + 1e-30) + 1e-30);
}
// OD, DRT and Delay share SimpleBiquad: every low-frequency design they use, on its own.
template <typename Sample>
static double simpleBiquadNoiseDb(const Buf& in, double sr) {
    struct Design { RefBiquad::Type type; double freq, q, gainDb; };
    const Design designs[] = {{RefBiquad::Hpf, 80.0, 0.707, 0.0},      // DRT, legacy input high-pass
                              {RefBiquad::Hpf, 100.0, 0.7071, 0.0},    // Delay, Tone 0
                              {RefBiquad::Peak, 150.0, 1.0, 6.0},      // OD tone band
                              {RefBiquad::Peak, 218.7, 2.999, 1.0}};   // OD feedback law, bell before the clipper
    double worst = -300.0;
    for (const auto& d : designs) {
        buzzrig::SimpleBiquadOf<Sample> f;
        if (d.type == RefBiquad::Hpf) f.setHPF(sr, d.freq, d.q); else f.setPeak(sr, d.freq, d.q, d.gainDb);
        RefBiquad ref(d.type, sr, d.freq, d.q, d.gainDb);
        double noise = 0.0, signal = 0.0;
        for (int i = 0; i < in.getNumSamples(); ++i) {
            const double y = ref.process(static_cast<double>(in.getSample(0, i))), e = static_cast<double>(f.process(static_cast<Sample>(in.getSample(0, i)))) - y;
            noise += e * e; signal += y * y;
        }
        worst = std::max(worst, 10.0 * std::log10(noise / (signal + 1e-30) + 1e-30));
    }
    return worst;
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const double rates[] = {44100.0, 48000.0, 96000.0};
    const int blocks[] = {64, 512, 1024};
    const char* eqNames[] = {"Classic", "API", "SSL", "NEVE"};

    {   // D8a: defaults, choices, id order
        BuzzRigProcessor p; auto& a = p.getAPVTS();
        check(getPlain(a, P::kDoublerLayout) == 0, "D8 default doublerLayout = Legacy");
        auto* c = dynamic_cast<juce::AudioParameterChoice*>(a.getParameter(P::kDoublerLayout));
        check(c && c->choices == juce::StringArray{"Legacy", "Studio"}, "D8 choice order {Legacy, Studio}");
        const auto& all = p.getParameters();
        int idxNew = -1, idxFuzz = -1, idxKg = -1;
        for (int i = 0; i < all.size(); ++i)
            if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i])) {
                if (w->paramID == P::kDoublerLayout) idxNew = i;
                if (w->paramID == P::kFuzzLevel) idxFuzz = i;
                if (w->paramID == P::kKgMode) idxKg = i;
            }
        check(idxNew > idxFuzz && idxFuzz > idxKg && idxKg > 0, "D8 doublerLayout is appended after the previous tail (kgMode ... fuzzLevel)",
              "idx " + std::to_string(idxNew) + " fuzzLevel " + std::to_string(idxFuzz));
        auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[idxNew]);
        check(w && w->getVersionHint() == 2, "D8 version hint 2");
    }

    // D2 / D3 / D4 / D5 / D6
    {
        int d2Total = 0, d2Ok = 0, d3Total = 0, d3Ok = 0, d3Moved = 0, d4Total = 0, d4Ok = 0, d5Total = 0, d5Ok = 0, d6Total = 0, d6Ok = 0, d3Lin = 0;
        const char* pairNames[] = {"64/512", "64/1024", "512/1024"};
        double d6Max[3] = {0, 0, 0}, d6Rel[3] = {0, 0, 0}, d6Rms[3] = {-300, -300, -300};
        std::string d3Fail;
        double maxPeak = 0.0;
        for (double sr : rates) {
            const auto in = pluck(sr, false);
            const auto inSt = pluck(sr, true);
            for (int eq = 0; eq < 4; ++eq) {
                // D2: doubler off - layout does not matter (all blocks)
                for (int blk : blocks) {
                    BuzzRigProcessor L; setup(L.getAPVTS(), eq, false, true, false, false);
                    BuzzRigProcessor S; setup(S.getAPVTS(), eq, false, true, false, true);
                    ++d2Total; if (identical(renderPlain(L, in, sr, blk), renderPlain(S, in, sr, blk))) ++d2Ok;
                }
                // D3: Studio doubler on == offline StereoDoubler applied to the Legacy doubler-off output
                BuzzRigProcessor Loff; setup(Loff.getAPVTS(), eq, false, true, false, false);
                const Buf legOff = renderPlain(Loff, in, sr, 512);
                maxPeak = std::max(maxPeak, peakOf(legOff));
                const Buf ref = offlineDoubler(legOff, sr);
                maxPeak = std::max(maxPeak, peakOf(ref));
                BuzzRigProcessor Son; setup(Son.getAPVTS(), eq, true, true, false, true);
                const Buf studio = renderPlain(Son, in, sr, 512);
                ++d3Total;
                if (identical(studio, ref)) ++d3Ok; else d3Fail += std::string(eqNames[eq]) + "@" + std::to_string(static_cast<int>(sr)) + " ";
                BuzzRigProcessor Lon; setup(Lon.getAPVTS(), eq, true, true, false, false);
                const Buf legacyOn = renderPlain(Lon, in, sr, 512);
                if (!identical(legacyOn, studio) && !identical(legacyOn, legOff)) ++d3Moved;   // the position really changes the sound
                // D6: block independence in Studio
                BuzzRigProcessor q64; setup(q64.getAPVTS(), eq, true, true, false, true);
                const Buf s64 = renderPlain(q64, in, sr, 64);
                BuzzRigProcessor q1024; setup(q1024.getAPVTS(), eq, true, true, false, true);
                const Buf s1024 = renderPlain(q1024, in, sr, 1024);
                const std::pair<const Buf*, const Buf*> pairs[] = {{&s64, &studio}, {&s64, &s1024}, {&studio, &s1024}};
                for (int k = 0; k < 3; ++k) {
                    const Diff d = diffOf(*pairs[k].first, *pairs[k].second);
                    d6Max[k] = std::max(d6Max[k], d.maxAbs); d6Rel[k] = std::max(d6Rel[k], d.maxRel); d6Rms[k] = std::max(d6Rms[k], d.rmsRelDb);
                    ++d6Total; if (d.rmsRelDb <= kD6MaxRmsDb && d.maxRel <= kD6MaxSampleRel) ++d6Ok;
                }
                // D4: no Delay/Reverb -> position irrelevant
                { BuzzRigProcessor L; setup(L.getAPVTS(), eq, true, false, false, false);
                  BuzzRigProcessor S; setup(S.getAPVTS(), eq, true, false, false, true);
                  ++d4Total; if (identical(renderPlain(L, in, sr, 512), renderPlain(S, in, sr, 512))) ++d4Ok; }
                // D5: Stereo mode - doubler bypassed in both layouts
                { BuzzRigProcessor L; setup(L.getAPVTS(), eq, true, true, true, false);
                  BuzzRigProcessor S; setup(S.getAPVTS(), eq, true, true, true, true);
                  ++d5Total; if (identical(renderPlain(L, inSt, sr, 512), renderPlain(S, inSt, sr, 512))) ++d5Ok; }
            }
        }
        (void) d3Lin;
        check(d2Ok == d2Total, "D2 Studio, doubler off == Legacy (4 EQ modes x 3 rates x blocks 64/512/1024)", std::to_string(d2Ok) + "/" + std::to_string(d2Total));
        check(d3Ok == d3Total, "D3 Studio doubler on == StereoDoubler(Legacy doubler-off output), bit-exact (4 EQ x 3 rates)",
              std::to_string(d3Ok) + "/" + std::to_string(d3Total) + (d3Fail.empty() ? "" : " failed: " + d3Fail));
        check(maxPeak < 0.89, "D3 precondition: reference and output stay below the softclip knee", "peak " + std::to_string(maxPeak));
        check(d3Moved == d3Total, "D3 control: the position changes the sound (Legacy-on differs from Studio-on and from doubler-off)", std::to_string(d3Moved) + "/" + std::to_string(d3Total));
        check(d4Ok == d4Total, "D4 Delay/Reverb off: Studio == Legacy (4 EQ x 3 rates)", std::to_string(d4Ok) + "/" + std::to_string(d4Total));
        check(d5Ok == d5Total, "D5 Stereo mode: doubler bypassed, Studio == Legacy (4 EQ x 3 rates)", std::to_string(d5Ok) + "/" + std::to_string(d5Total));
        for (int k = 0; k < 3; ++k)
            std::cout << "INFO  D6 worst " << pairNames[k] << ": max |diff| " << d6Max[k] << " (" << d6Rel[k] << " of peak), RMS " << d6Rms[k] << " dB re. signal\n";
        check(d6Ok == d6Total, "D6 Studio blocks 64/512/1024, full chain: difference within the roundoff tolerance (RMS <= -120 dB, max <= 2e-6 of peak; 4 EQ x 3 rates)",
              std::to_string(d6Ok) + "/" + std::to_string(d6Total));
    }

    // D6b (added after the D6 result, see the report): the Cab is not bit-exact across block sizes (see kD6MaxRmsDb), so isolate the
    // Doubler position: (a) Amp+Cab off -> Studio is bit-identical for blocks 64/512/1024; (b) full chain -> at every block
    // Studio == offline StereoDoubler(Legacy doubler-off output of the same block). D6c: with only the Cab off (Amp on) still bit-identical.
    {
        int aTotal = 0, aOk = 0, bTotal = 0, bOk = 0, cTotal = 0, cOk = 0;
        for (double sr : rates) {
            const auto in = pluck(sr, false);
            for (int eq = 0; eq < 4; ++eq) {
                Buf first;
                for (int bi = 0; bi < 3; ++bi) {
                    BuzzRigProcessor q; setup(q.getAPVTS(), eq, true, true, false, true);
                    setPlain(q.getAPVTS(), P::kAmpSecOn, 0); setPlain(q.getAPVTS(), P::kCabSecOn, 0);
                    const auto o = renderPlain(q, in, sr, blocks[bi]);
                    if (bi == 0) first = o; else { ++aTotal; if (identical(first, o)) ++aOk; }
                }
                for (int bi = 0; bi < 3; ++bi) {
                    BuzzRigProcessor q; setup(q.getAPVTS(), eq, true, true, false, true);
                    setPlain(q.getAPVTS(), P::kCabSecOn, 0);
                    const auto o = renderPlain(q, in, sr, blocks[bi]);
                    if (bi == 0) first = o; else { ++cTotal; if (identical(first, o)) ++cOk; }
                }
                for (int bi : {0, 2}) {
                    BuzzRigProcessor L; setup(L.getAPVTS(), eq, false, true, false, false);
                    BuzzRigProcessor S; setup(S.getAPVTS(), eq, true, true, false, true);
                    ++bTotal; if (identical(renderPlain(S, in, sr, blocks[bi]), offlineDoubler(renderPlain(L, in, sr, blocks[bi]), sr))) ++bOk;
                }
            }
        }
        check(aOk == aTotal, "D6b Amp+Cab off: Studio blocks 64/512/1024 bit-identical (4 EQ x 3 rates)", std::to_string(aOk) + "/" + std::to_string(aTotal));
        check(cOk == cTotal, "D6c Cab off, Amp on: Studio blocks 64/512/1024 bit-identical (4 EQ x 3 rates)", std::to_string(cOk) + "/" + std::to_string(cTotal));
        check(bOk == bTotal, "D6b full chain: Studio == offline StereoDoubler(Legacy doubler-off, same block), blocks 64 and 1024", std::to_string(bOk) + "/" + std::to_string(bTotal));
    }

    // D6d: noise of the Cab filters against the same filters in double
    {
        for (double sr : rates) {
            const auto file = juce::File::createTempFile(".wav");
            {
                Buf one(1, 1); one.setSample(0, 0, 1.0f);
                juce::WavAudioFormat wav;
                auto os = std::make_unique<juce::FileOutputStream>(file);
                std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(os.get(), sr, 1, 32, {}, 0));   // at the host rate: no resampling
                if (writer != nullptr) { os.release(); writer->writeFromAudioSampleBuffer(one, 0, 1); }
            }
            const auto in = pluck(sr, false);
            double worst = -300.0; std::string all;
            for (double position : {0.25, 0.8}) for (bool computed : {false, true})
                for (double hpf : {75.0, 20.0}) for (int block : blocks) {
                    const double db = cabNoiseDb(file, in, sr, block, hpf, position, computed);
                    worst = std::max(worst, db); all += " " + std::to_string(db);
                }
            check(worst <= kCabNoiseMaxDb, "D6d Cab filter noise <= -120 dB re. the signal @" + std::to_string(static_cast<int>(sr)) + " (HPF 75 and 20 Hz x blocks 64/512/1024 x Position 0.25/0.8 x law of a file/computed)", "dB:" + all);
            file.deleteFile();
        }
    }

    // D6e: noise of the Amp, OD, DRT, Delay and Reverb filters
    for (double sr : rates) {
        const auto in = pluck(sr, false);
        const std::string at = " @" + std::to_string(static_cast<int>(sr));
        const double amp = std::max(ampNoiseDb(in, sr, 64), ampNoiseDb(in, sr, 512));
        check(amp <= kFilterNoiseMaxDb, "D6e Amp filter noise <= -120 dB re. the signal" + at, "dB: " + std::to_string(amp));
        const double pedal = simpleBiquadNoiseDb<decltype(buzzrig::SimpleBiquad::z1)>(in, sr), control = simpleBiquadNoiseDb<float>(in, sr);
        check(pedal <= kFilterNoiseMaxDb && control > -100.0, "D6e OD / DRT / Delay filter noise <= -120 dB, the float control is above -100 dB" + at,
              "dB: " + std::to_string(pedal) + ", float " + std::to_string(control));
        const double delay = scalingNoiseDb(in, 1.0f / 4096.0f, [&] {
            auto fx = std::make_shared<buzzrig::TapeDelayPedal>(); fx->prepare(sr);
            return [fx](Buf& b) { fx->process(b, true, 380.0f, 0.5f, 0.0f, 0.0f, 1.0f, false); };
        });
        check(delay <= kFilterNoiseMaxDb, "D6e Delay block noise <= -120 dB" + at, "dB: " + std::to_string(delay));
        const double reverb = scalingNoiseDb(in, 1.0f, [&] {
            auto fx = std::make_shared<buzzrig::FdnShimmerReverb>(); fx->prepare(sr, 512);
            return [fx](Buf& b) { fx->process(b, true, 0.5f, 1.0f, 0.0f, false, 20.0f, 10000.0f); };
        });
        check(reverb <= kFilterNoiseMaxDb, "D6e Reverb block noise <= -120 dB (Low Cut 20 Hz)" + at, "dB: " + std::to_string(reverb));
    }

    // D7: switching the layout on a held note (doubler on, Delay + Reverb on)
    {
        int total = 0, ok = 0; double worst = 0; std::string wn;
        for (double sr : rates) for (int dir = 0; dir < 2; ++dir) for (int bi = 0; bi < 3; ++bi) {
            const int len = static_cast<int>(2.0 * sr), sw = (static_cast<int>(sr) / 1024) * 1024;
            const auto in = note(len, sr);
            BuzzRigProcessor p; auto& a = p.getAPVTS(); setup(a, 0, true, true, false, dir == 1);
            const auto out = render(p, in, sr, blocks[bi], [&](int pos) { if (pos == sw) setPlain(a, P::kDoublerLayout, dir == 0 ? 1 : 0); });
            for (int ch = 0; ch < 2; ++ch) {
                const double sA = maxStep(out, ch, sw - static_cast<int>(0.1 * sr), sw), sB = maxStep(out, ch, sw + static_cast<int>(0.3 * sr), sw + static_cast<int>(0.4 * sr));
                const double sT = maxStep(out, ch, sw - static_cast<int>(0.01 * sr), sw + static_cast<int>(0.04 * sr));
                const double ratio = sT / std::max({sA, sB, 1e-9});
                ++total; if (ratio <= 1.5) ++ok;
                if (ratio > worst) { worst = ratio; wn = std::string(dir == 0 ? "L->S" : "S->L") + (ch ? " R" : " L") + "@" + std::to_string(static_cast<int>(sr)) + "/" + std::to_string(blocks[bi]); }
            }
        }
        check(ok == total, "D7 layout switch on a held note: max step <= 1.5x steady (3 rates x 2 directions x 3 blocks x L/R)",
              std::to_string(ok) + "/" + std::to_string(total) + " worst " + std::to_string(worst) + " " + wn);
    }

    // D8b: state round trip and old session
    {
        BuzzRigProcessor p; auto& a = p.getAPVTS(); setup(a, 2, true, true, false, true);
        p.performHousekeeping();
        juce::MemoryBlock s1; p.getStateInformation(s1);
        BuzzRigProcessor q; q.setStateInformation(s1.getData(), static_cast<int>(s1.getSize()));
        juce::MemoryBlock s2; q.getStateInformation(s2);
        BuzzRigProcessor r; r.setStateInformation(s2.getData(), static_cast<int>(s2.getSize()));
        juce::MemoryBlock s3; r.getStateInformation(s3);
        const auto in = pluck(48000.0, false);
        check(s2.getSize() == s3.getSize() && std::memcmp(s2.getData(), s3.getData(), s2.getSize()) == 0 && getPlain(q.getAPVTS(), P::kDoublerLayout) == 1 &&
              identical(renderPlain(p, in, 48000.0, 256), renderPlain(q, in, 48000.0, 256)),
              "D8 state round trip: Studio kept, byte-stable re-save, same sound");
        // old session (no doublerLayout) over a live Studio instance
        BuzzRigProcessor src; setup(src.getAPVTS(), 0, true, true, false, false); src.performHousekeeping();
        juce::MemoryBlock b; src.getStateInformation(b);
        auto xml = xmlOf(b); int removed = 0;
        for (auto* e : xml->getChildIterator())
            if (e->hasTagName("PARAM") && e->getStringAttribute("id") == P::kDoublerLayout) { xml->removeChildElement(e, true); ++removed; break; }
        juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*xml, old);
        BuzzRigProcessor live; setup(live.getAPVTS(), 0, true, true, false, true);
        live.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        BuzzRigProcessor ref; ref.setStateInformation(b.getData(), static_cast<int>(b.getSize()));
        check(removed == 1 && getPlain(live.getAPVTS(), P::kDoublerLayout) == 0 && identical(renderPlain(live, in, 48000.0, 256), renderPlain(ref, in, 48000.0, 256)),
              "D8 old session over a live Studio instance -> Legacy, renders like the same session with the new id at default", "removed " + std::to_string(removed));
    }

    // D9: latency and re-prepare
    {
        BuzzRigProcessor p; auto& a = p.getAPVTS(); setup(a, 0, true, true, false, false); p.performHousekeeping();
        const int leg = p.getLatencySamples();
        setPlain(a, P::kDoublerLayout, 1); p.performHousekeeping();
        check(p.getLatencySamples() == leg, "D9 reported latency identical in Legacy and Studio", std::to_string(leg) + " / " + std::to_string(p.getLatencySamples()));
        const auto in = pluck(48000.0, false);
        const auto r1 = renderPlain(p, in, 48000.0, 512);
        const auto r2 = renderPlain(p, in, 48000.0, 512);   // prepareToPlay again
        check(identical(r1, r2), "D9 re-prepareToPlay reproduces the first Studio run bit-exactly");
    }

    // D10: allocations
    {
        long total = 0;
        for (int bi = 0; bi < 3; ++bi) for (int dir = 0; dir < 2; ++dir) {
            const double sr = 48000.0; const int len = static_cast<int>(sr), sw = (static_cast<int>(sr) / 1024) * 1024 / 2;
            const auto in = note(len, sr);
            BuzzRigProcessor p; auto& a = p.getAPVTS(); setup(a, 0, true, true, false, dir == 1);
            p.setPlayConfigDetails(2, 2, sr, blocks[bi]); p.setNonRealtime(true); p.prepareToPlay(sr, blocks[bi]);
            juce::MidiBuffer midi;
            for (int pos = 0; pos < len; pos += blocks[bi]) {
                const int n = std::min(blocks[bi], len - pos);
                if (pos >= sw && pos < sw + blocks[bi]) setPlain(a, P::kDoublerLayout, dir == 0 ? 1 : 0);
                Buf w(2, n);
                for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, n);
                g_allocs = 0; g_count = true; p.processBlock(w, midi); g_count = false;
                total += g_allocs.load();
            }
        }
        check(total == 0, "D10 0 allocations in processBlock across layout switches (blocks 64/512/1024)", std::to_string(total));
    }

    // I1 (information, no verdict): level of L/R on the tail, Legacy vs Studio
    {
        const double sr = 48000.0; const auto in = pluck(sr, false);
        for (int lay = 0; lay < 2; ++lay) {
            BuzzRigProcessor p; setup(p.getAPVTS(), 0, true, true, false, lay == 1);
            const auto out = renderPlain(p, in, sr, 512);
            std::cout << "INFO  I1 " << (lay ? "Studio" : "Legacy") << " tail(2.5-4 s) L " << rmsDb(out, 0, 120000, 192000) << " dB, R " << rmsDb(out, 1, 120000, 192000) << " dB\n";
        }
    }

    std::cout << "\n" << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
