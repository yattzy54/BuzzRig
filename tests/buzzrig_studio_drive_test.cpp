// buzzrig_studio_drive_test — v3 card 07-studio-drive: Studio Drive (one of OD / DRT / Grind / Fuzz, 15 ms crossfade) in the processor.
// Criteria S1..S11 are fixed in iterations/07-studio-drive.md before the measurements. Exit 0 = all PASS.
#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/FuzzVintage.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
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
static void allOff(juce::AudioProcessorValueTreeState& a) {
    const std::pair<const char*, double> offs[] = {
        {P::kPitchSecOn, 0}, {P::kPreFxSecOn, 1}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0}, {P::kGrindOn, 0},
        {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
        {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
    };
    for (const auto& [id, v] : offs) setPlain(a, id, v);
    setPlain(a, P::kGrindMode, 1);
}
static void allDriveOn(juce::AudioProcessorValueTreeState& a) {
    for (const char* id : {P::kOdOn, P::kDrtOn, P::kGrindOn, P::kFuzzOn}) setPlain(a, id, 1);
}
static Buf note(int n, double sr) {
    Buf b(2, n);
    for (int i = 0; i < n; ++i) {
        const float v = 0.1f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * i / sr));
        b.setSample(0, i, v); b.setSample(1, i, v);
    }
    return b;
}
// Renders `in`; `hook(sampleIndexAtBlockStart)` is called before every block (parameter changes between blocks).
template <class Hook>
static Buf render(BuzzRigProcessor& p, const Buf& in, double sr, int block, Hook hook) {
    p.setPlayConfigDetails(2, 2, sr, block);
    p.setNonRealtime(true);
    p.prepareToPlay(sr, block);
    Buf out(2, in.getNumSamples());
    juce::MidiBuffer midi;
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
static double maxStep(const Buf& b, int from, int to) {
    double m = 0.0;
    from = std::max(from, 1);
    for (int i = from; i < std::min(to, b.getNumSamples()); ++i) m = std::max(m, static_cast<double>(std::abs(b.getSample(0, i) - b.getSample(0, i - 1))));
    return m;
}
static double rmsDb(const Buf& b, int from, int to) {
    double s = 0.0; int n = 0;
    for (int i = from; i < std::min(to, b.getNumSamples()); ++i, ++n) s += static_cast<double>(b.getSample(0, i)) * b.getSample(0, i);
    return 10.0 * std::log10(s / std::max(1, n) + 1e-30);
}
static bool finite(const Buf& b, double& peak) {
    peak = 0.0;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) {
        const float v = b.getSample(c, i);
        if (!std::isfinite(v)) return false;
        peak = std::max(peak, static_cast<double>(std::abs(v)));
    }
    return true;
}
static std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return BuzzRigProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
static const char* kNewIds[] = {P::kDriveLayout, P::kDriveSel, P::kFuzzOn, P::kFuzzMode, P::kFuzzAmount, P::kFuzzBass, P::kFuzzTreble, P::kFuzzLevel};
static const char* kSel[] = {"OD", "DRT", "Grind", "Fuzz"};

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const double rates[] = {44100.0, 48000.0, 96000.0};
    const int blocks[] = {64, 512, 1024};

    {   // S8a: defaults, choices, id order
        BuzzRigProcessor p; auto& a = p.getAPVTS();
        check(getPlain(a, P::kDriveLayout) == 0 && getPlain(a, P::kDriveSel) == 0 && getPlain(a, P::kFuzzOn) == 0 && getPlain(a, P::kFuzzMode) == 0 &&
              getPlain(a, P::kFuzzAmount) == 50 && std::abs(getPlain(a, P::kFuzzBass)) < 1e-6 && std::abs(getPlain(a, P::kFuzzTreble)) < 1e-6 &&
              std::abs(getPlain(a, P::kFuzzLevel)) < 1e-6, "S8 defaults: Legacy, OD, Fuzz off/Vintage/50 %/0/0/0");
        auto choices = [&](const char* id) { auto* c = dynamic_cast<juce::AudioParameterChoice*>(a.getParameter(id)); return c ? c->choices : juce::StringArray{}; };
        check(choices(P::kDriveLayout) == juce::StringArray{"Legacy", "Studio"} && choices(P::kDriveSel) == juce::StringArray{"OD", "Dirt", "Grit", "Fuzz"} &&
              choices(P::kFuzzMode) == juce::StringArray{"Vintage", "Modern"}, "S8 choice order");
        const auto& all = p.getParameters();
        // The eight new ids directly follow kgMode, in order; later cards append after them (05-pedal-nam, ...).
        int kg = -1;
        for (int i = 0; i < all.size(); ++i)
            if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[i]); w && w->paramID == P::kKgMode) kg = i;
        bool lastOk = kg >= 0 && kg + 8 < all.size();
        for (int i = 0; lastOk && i < 8; ++i) {
            auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(all[kg + 1 + i]);
            lastOk = withId && withId->paramID == kNewIds[i];
        }
        check(lastOk, "S8 the eight new ids directly follow kgMode, in order");
        check(kg >= 0, "S8 previous last parameter is still kgMode");
    }

    // S1 (processor): Legacy ignores driveSel and fuzz*
    for (double sr : {48000.0}) {
        const auto in = note(static_cast<int>(sr), sr);
        BuzzRigProcessor a; allOff(a.getAPVTS()); setPlain(a.getAPVTS(), P::kOdOn, 1); setPlain(a.getAPVTS(), P::kDrtOn, 1); setPlain(a.getAPVTS(), P::kGrindOn, 1);
        BuzzRigProcessor b; allOff(b.getAPVTS()); setPlain(b.getAPVTS(), P::kOdOn, 1); setPlain(b.getAPVTS(), P::kDrtOn, 1); setPlain(b.getAPVTS(), P::kGrindOn, 1);
        setPlain(b.getAPVTS(), P::kDriveSel, 3); setPlain(b.getAPVTS(), P::kFuzzOn, 1); setPlain(b.getAPVTS(), P::kFuzzAmount, 90);
        setPlain(b.getAPVTS(), P::kFuzzMode, 1); setPlain(b.getAPVTS(), P::kFuzzLevel, 6);
        check(identical(renderPlain(a, in, sr, 256), renderPlain(b, in, sr, 256)), "S1 Legacy ignores driveSel/fuzz* (bit-identical)");
    }

    // S2 / S3 / S4: all ordered pairs
    {
        int pairsTotal = 0, pairsOk = 0, nonFinite = 0, blockDiff = 0; double worst = 0.0; std::string worstName;
        double peakAll = 0.0;
        for (double sr : rates) {
            const int total = static_cast<int>(2.0 * sr);
            const int sw = (static_cast<int>(sr) / 1024) * 1024;   // switch on a multiple of every block size
            const auto in = note(total, sr);
            BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); allDriveOn(a); setPlain(a, P::kDriveLayout, 1);
            for (int A = 0; A < 4; ++A) for (int B = 0; B < 4; ++B) {
                if (A == B) continue;
                Buf first;
                for (int bi = 0; bi < 3; ++bi) {
                    setPlain(a, P::kDriveSel, A);
                    const auto out = render(p, in, sr, blocks[bi], [&](int pos) { if (pos == sw) setPlain(a, P::kDriveSel, B); });
                    double pk = 0;
                    if (!finite(out, pk)) ++nonFinite;
                    peakAll = std::max(peakAll, pk);
                    if (bi == 0) first = out; else if (!identical(first, out)) ++blockDiff;
                    if (bi == 0) {
                        const double sA = maxStep(out, sw - static_cast<int>(0.1 * sr), sw), sB = maxStep(out, sw + static_cast<int>(0.3 * sr), sw + static_cast<int>(0.4 * sr));
                        const double sT = maxStep(out, sw - static_cast<int>(0.01 * sr), sw + static_cast<int>(0.04 * sr));
                        const double ratio = sT / std::max({sA, sB, 1e-9});
                        ++pairsTotal; if (ratio <= 1.5) ++pairsOk;
                        if (ratio > worst) { worst = ratio; worstName = std::string(kSel[A]) + "->" + kSel[B] + "@" + std::to_string(static_cast<int>(sr)); }
                    }
                }
            }
        }
        check(pairsOk == pairsTotal, "S2 pair switch on a held note: max step <= 1.5x steady (12 pairs x 3 rates)",
              std::to_string(pairsOk) + "/" + std::to_string(pairsTotal) + " worst " + std::to_string(worst) + " " + worstName);
        check(nonFinite == 0 && peakAll <= 4.0, "S3 finite, peak <= 4.0", "peak " + std::to_string(peakAll));
        check(blockDiff == 0, "S4 blocks 64/512/1024 bit-identical for every pair", std::to_string(blockDiff) + " differences");
    }

    // S2b: On flag of the selected pedal toggled on a held note
    {
        int total = 0, ok = 0; double worst = 0; std::string wn; int nf = 0;
        for (double sr : rates) {
            const int len = static_cast<int>(2.0 * sr), sw = (static_cast<int>(sr) / 1024) * 1024;
            const auto in = note(len, sr);
            BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); allDriveOn(a); setPlain(a, P::kDriveLayout, 1);
            const char* onIds[] = {P::kOdOn, P::kDrtOn, P::kGrindOn, P::kFuzzOn};
            for (int k = 0; k < 4; ++k) for (int dir = 0; dir < 2; ++dir) for (int bi = 0; bi < 3; ++bi) {
                setPlain(a, P::kDriveSel, k); setPlain(a, onIds[k], dir == 0 ? 0 : 1);   // dir 0: on -> off at sw ... start state below
                setPlain(a, onIds[k], dir == 0 ? 1 : 0);
                const auto out = render(p, in, sr, blocks[bi], [&](int pos) { if (pos == sw) setPlain(a, onIds[k], dir == 0 ? 0 : 1); });
                double pk = 0; if (!finite(out, pk) || pk > 4.0) ++nf;
                const double sA = maxStep(out, sw - static_cast<int>(0.1 * sr), sw), sB = maxStep(out, sw + static_cast<int>(0.3 * sr), sw + static_cast<int>(0.4 * sr));
                const double sT = maxStep(out, sw - static_cast<int>(0.01 * sr), sw + static_cast<int>(0.04 * sr));
                const double ratio = sT / std::max({sA, sB, 1e-9});
                ++total; if (ratio <= 1.5) ++ok;
                if (ratio > worst) { worst = ratio; wn = std::string(kSel[k]) + (dir == 0 ? " on->off" : " off->on") + "@" + std::to_string(static_cast<int>(sr)) + "/" + std::to_string(blocks[bi]); }
            }
            setPlain(a, P::kFuzzOn, 1); setPlain(a, P::kOdOn, 1); setPlain(a, P::kDrtOn, 1); setPlain(a, P::kGrindOn, 1);
        }
        check(ok == total && nf == 0, "S2b On toggle on a held note: max step <= 1.5x steady, finite",
              std::to_string(ok) + "/" + std::to_string(total) + " worst " + std::to_string(worst) + " " + wn);
    }

    // S5: settled state after a switch equals a run that started on B
    {
        double worst = 0; std::string wn;
        for (double sr : rates) {
            const int len = static_cast<int>(2.0 * sr), sw = (static_cast<int>(sr) / 1024) * 1024;
            const auto in = note(len, sr);
            BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); allDriveOn(a); setPlain(a, P::kDriveLayout, 1);
            for (int A = 0; A < 4; ++A) for (int B = 0; B < 4; ++B) {
                if (A == B) continue;
                setPlain(a, P::kDriveSel, A);
                const auto sw1 = render(p, in, sr, 512, [&](int pos) { if (pos == sw) setPlain(a, P::kDriveSel, B); });
                setPlain(a, P::kDriveSel, B);
                const auto direct = renderPlain(p, in, sr, 512);
                const double d = std::abs(rmsDb(sw1, len - static_cast<int>(0.1 * sr), len) - rmsDb(direct, len - static_cast<int>(0.1 * sr), len));
                if (d > worst) { worst = d; wn = std::string(kSel[A]) + "->" + kSel[B] + "@" + std::to_string(static_cast<int>(sr)); }
            }
        }
        check(worst <= 0.5, "S5 settled RMS after the switch = run started on B (<= 0.5 dB)", std::to_string(worst) + " dB " + wn);
    }

    // S6: Studio single mode == that pedal alone (shifted by 4 samples)
    {
        for (double sr : rates) {
            const int len = static_cast<int>(0.6 * sr), from = static_cast<int>(0.1 * sr);
            const auto in = note(len, sr);
            const char* onIds[] = {P::kOdOn, P::kDrtOn, P::kGrindOn};
            double worst = 0;
            for (int k = 0; k < 3; ++k) {
                BuzzRigProcessor leg; allOff(leg.getAPVTS()); setPlain(leg.getAPVTS(), onIds[k], 1);
                BuzzRigProcessor stu; allOff(stu.getAPVTS()); allDriveOn(stu.getAPVTS()); setPlain(stu.getAPVTS(), P::kDriveLayout, 1); setPlain(stu.getAPVTS(), P::kDriveSel, k);
                const auto l = renderPlain(leg, in, sr, 512), s = renderPlain(stu, in, sr, 512);
                double d = 0;
                for (int c = 0; c < 2; ++c) for (int i = from; i < len; ++i) d = std::max(d, static_cast<double>(std::abs(s.getSample(c, i) - l.getSample(c, i - 4))));
                worst = std::max(worst, d);
                check(d <= 1e-5, std::string("S6 Studio ") + kSel[k] + " == Legacy " + kSel[k] + " shifted by 4 @" + std::to_string(static_cast<int>(sr)), std::to_string(d));
            }
            // Fuzz against the core
            BuzzRigProcessor stu; allOff(stu.getAPVTS()); allDriveOn(stu.getAPVTS()); setPlain(stu.getAPVTS(), P::kDriveLayout, 1); setPlain(stu.getAPVTS(), P::kDriveSel, 3);
            const auto s = renderPlain(stu, in, sr, 512);
            buzzrig::FuzzVintage core; core.prepare(sr);
            buzzrig::FuzzVintage::Parameters fp; fp.fuzzPercent = 50.0f; fp.bypass = false; core.setParameters(fp); core.reset();
            std::vector<float> l(static_cast<size_t>(len)), r(static_cast<size_t>(len));
            for (int i = 0; i < len; ++i) l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = in.getSample(0, i);
            core.process(l.data(), r.data(), len);
            double d = 0;
            stu.performHousekeeping();
            const int lat = stu.getLatencySamples() - 4;   // Legacy chain latency; the Fuzz wet carries its own 4 samples
            for (int i = from; i < len; ++i) d = std::max(d, static_cast<double>(std::abs(s.getSample(0, i) - l[static_cast<size_t>(i - lat)])));
            check(d <= 1e-5, "S6 Studio Fuzz == FuzzVintage core @" + std::to_string(static_cast<int>(sr)), std::to_string(d));
        }
    }

    // S7: selected pedal Off in Studio = dry delayed by exactly 4 samples
    {
        bool ok = true; std::string det;
        for (double sr : rates) for (int k = 0; k < 4; ++k) {
            const int len = static_cast<int>(0.3 * sr);
            const auto in = note(len, sr);
            BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); setPlain(a, P::kDriveLayout, 1); setPlain(a, P::kDriveSel, k);
            const auto out = renderPlain(p, in, sr, 512);
            p.performHousekeeping();
            const int lat = p.getLatencySamples();   // fixed host latency of the chain (Transpose-matched dry) + 4 of Studio
            for (int c = 0; c < 2 && ok; ++c) for (int i = 0; i < len; ++i) {
                const float want = i >= lat ? in.getSample(c, i - lat) : 0.0f;
                if (std::memcmp(&want, out.getReadPointer(c) + i, sizeof(float)) != 0) { ok = false; det = std::string(kSel[k]) + " @" + std::to_string(static_cast<int>(sr)) + " sample " + std::to_string(i); break; }
            }
        }
        check(ok, "S7 Studio with the selected pedal Off = dry delayed by the reported latency (Legacy + 4), bit-identical", det);
    }

    // S8b: state
    {
        BuzzRigProcessor tmpl; allOff(tmpl.getAPVTS()); allDriveOn(tmpl.getAPVTS());
        for (int k = 0; k < 4; ++k) {
            BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); allDriveOn(a);
            setPlain(a, P::kDriveLayout, 1); setPlain(a, P::kDriveSel, k); setPlain(a, P::kFuzzMode, 1); setPlain(a, P::kFuzzAmount, 77);
            setPlain(a, P::kFuzzBass, 3.5); setPlain(a, P::kFuzzTreble, -2.5); setPlain(a, P::kFuzzLevel, 4.0);
            p.performHousekeeping();
            juce::MemoryBlock s1; p.getStateInformation(s1);
            BuzzRigProcessor q; q.setStateInformation(s1.getData(), static_cast<int>(s1.getSize()));
            juce::MemoryBlock s2; q.getStateInformation(s2);
            BuzzRigProcessor r; r.setStateInformation(s2.getData(), static_cast<int>(s2.getSize()));
            juce::MemoryBlock s3; r.getStateInformation(s3);
            const auto in = note(48000, 48000.0);
            const bool same = s2.getSize() == s3.getSize() && std::memcmp(s2.getData(), s3.getData(), s2.getSize()) == 0 &&
                              identical(renderPlain(p, in, 48000.0, 256), renderPlain(q, in, 48000.0, 256));
            check(same && getPlain(q.getAPVTS(), P::kDriveSel) == k && getPlain(q.getAPVTS(), P::kDriveLayout) == 1 &&
                  std::abs(getPlain(q.getAPVTS(), P::kFuzzAmount) - 77) < 1e-3 && getPlain(q.getAPVTS(), P::kFuzzMode) == 1,
                  std::string("S8 state round trip, byte-stable re-save, same sound: Studio ") + kSel[k]);
        }
        // old session (new ids removed) loaded over a live Studio instance
        BuzzRigProcessor src; allOff(src.getAPVTS()); setPlain(src.getAPVTS(), P::kOdOn, 1); setPlain(src.getAPVTS(), P::kGrindOn, 1);
        src.performHousekeeping();
        juce::MemoryBlock b; src.getStateInformation(b);
        auto xml = xmlOf(b);
        int removed = 0;
        for (const char* id : kNewIds)
            for (auto* e : xml->getChildIterator())
                if (e->hasTagName("PARAM") && e->getStringAttribute("id") == id) { xml->removeChildElement(e, true); ++removed; break; }
        juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*xml, old);
        BuzzRigProcessor live; allOff(live.getAPVTS()); allDriveOn(live.getAPVTS());
        setPlain(live.getAPVTS(), P::kDriveLayout, 1); setPlain(live.getAPVTS(), P::kDriveSel, 3); setPlain(live.getAPVTS(), P::kFuzzAmount, 90);
        live.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
        check(removed == 8 && getPlain(live.getAPVTS(), P::kDriveLayout) == 0 && getPlain(live.getAPVTS(), P::kDriveSel) == 0 &&
              getPlain(live.getAPVTS(), P::kFuzzOn) == 0 && getPlain(live.getAPVTS(), P::kFuzzAmount) == 50,
              "S8 old session over a live Studio instance -> Legacy and default Fuzz", "removed " + std::to_string(removed));
        BuzzRigProcessor ref; ref.setStateInformation(b.getData(), static_cast<int>(b.getSize()));
        const auto in = note(48000, 48000.0);
        check(identical(renderPlain(live, in, 48000.0, 256), renderPlain(ref, in, 48000.0, 256)), "S8 ... and renders bit-identically to the same session with the new ids at default");
    }

    // S9: latency
    {
        BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); p.performHousekeeping();
        const int leg = p.getLatencySamples();
        bool ok = true; std::string det = "legacy " + std::to_string(leg);
        setPlain(a, P::kDriveLayout, 1);
        for (int k = 0; k < 4; ++k) { setPlain(a, P::kDriveSel, k); p.performHousekeeping(); const int l = p.getLatencySamples(); det += " sel" + std::to_string(k) + "=" + std::to_string(l); ok = ok && l == leg + 4; }
        setPlain(a, P::kDriveLayout, 0); p.performHousekeeping();
        check(ok && p.getLatencySamples() == leg, "S9 latency: Legacy unchanged, Studio = Legacy + 4 for every mode", det);
    }

    // S10: allocations while switching
    {
        auto countAllocs = [&](int layout, bool doSwitch, int block, double sr) {
            BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); allDriveOn(a); setPlain(a, P::kDriveLayout, layout);
            const int len = static_cast<int>(1.2 * sr);
            const auto in = note(len, sr);
            p.setPlayConfigDetails(2, 2, sr, block); p.setNonRealtime(true); p.prepareToPlay(sr, block);
            juce::MidiBuffer midi; Buf w(2, block);
            int step = 0; long total = 0;
            for (int pos = 0; pos + block <= len; pos += block) {
                if (doSwitch && (pos / block) % 7 == 3) { setPlain(a, P::kDriveSel, (++step) & 3); setPlain(a, P::kFuzzMode, step & 1); }
                if (doSwitch && (pos / block) % 11 == 5) setPlain(a, P::kGrindOn, step & 1);
                for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, block);
                g_allocs = 0;
                if (pos >= block) g_count = true;
                p.processBlock(w, midi);
                g_count = false;
                total += g_allocs.load();
            }
            return total;
        };
        if (std::getenv("SD_DEBUG"))
            for (int l = 0; l < 2; ++l) for (int sw = 0; sw < 2; ++sw)
                std::cout << "alloc probe layout " << l << " switch " << sw << ": " << countAllocs(l, sw != 0, 512, 48000.0) << "\n";
        long worst = 0, legacyBase = 0;
        for (int bi = 0; bi < 3; ++bi) for (double sr : rates) {
            worst = std::max(worst, countAllocs(1, true, blocks[bi], sr));
            legacyBase = std::max(legacyBase, countAllocs(0, true, blocks[bi], sr));
        }
        check(worst == 0, "S10 0 allocations in processBlock while switching, Studio (3 blocks x 3 rates)", "Studio " + std::to_string(worst) + ", Legacy control " + std::to_string(legacyBase));
    }

    // S11: re-prepare and Pre-FX section off
    {
        const double sr = 48000.0; const auto in = note(static_cast<int>(sr), sr);
        BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); allDriveOn(a); setPlain(a, P::kDriveLayout, 1); setPlain(a, P::kDriveSel, 3);
        const auto r1 = renderPlain(p, in, sr, 256); const auto r2 = renderPlain(p, in, sr, 256);
        check(identical(r1, r2), "S11 prepareToPlay again reproduces the first run bit-identically (Fuzz selected)");
        BuzzRigProcessor s; allOff(s.getAPVTS()); allDriveOn(s.getAPVTS()); setPlain(s.getAPVTS(), P::kDriveLayout, 1); setPlain(s.getAPVTS(), P::kPreFxSecOn, 0);
        BuzzRigProcessor l; allOff(l.getAPVTS()); allDriveOn(l.getAPVTS()); setPlain(l.getAPVTS(), P::kPreFxSecOn, 0);
        check(identical(renderPlain(s, in, sr, 256), renderPlain(l, in, sr, 256)), "S11 Pre-FX section off: Studio bit-identical to Legacy");
        // selection change while running, then reset (releaseResources) and re-run
        const int sw = 24576;
        BuzzRigProcessor q; auto& qa = q.getAPVTS(); allOff(qa); allDriveOn(qa); setPlain(qa, P::kDriveLayout, 1);
        const auto x1 = render(q, in, sr, 256, [&](int pos) { if (pos == sw) setPlain(qa, P::kDriveSel, 2); });
        setPlain(qa, P::kDriveSel, 0);
        const auto x2 = render(q, in, sr, 256, [&](int pos) { if (pos == sw) setPlain(qa, P::kDriveSel, 2); });
        check(identical(x1, x2), "S11 switch run reproduced after re-prepare (reset clears the mode state)");
    }

    if (std::getenv("SD_DEBUG")) {
        const double sr = 48000.0; const auto in = note(4800, sr);
        BuzzRigProcessor p; auto& a = p.getAPVTS(); allOff(a); setPlain(a, P::kDriveLayout, 1); setPlain(a, P::kDriveSel, 0);
        const auto out = renderPlain(p, in, sr, 512);
        for (int i = 0; i < 12; ++i) std::cout << i << " in " << in.getSample(0, i) << " out " << out.getSample(0, i) << "\n";
        for (int i : {1000, 1001, 1002}) std::cout << i << " in4 " << in.getSample(0, i - 4) << " out " << out.getSample(0, i) << "\n";
    }
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
