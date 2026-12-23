// buzzrig_cab_clean_law_test - v3 card 11-cln-cab: the new built-in Clean cabinet and the state marker cabCleanLaw="fit"
// (processor level, no host). Exit 0 = all PASS. Bounds, fixed before the DSP change:
//   L1 a new instance saves the marker; its Clean cabinet has the 1 kHz dip and the 5 kHz of the variant the owner heard (+-1 dB);
//   L2 a state without the marker keeps the old Clean (golden band levels of 9aec572, +-0.02 dB) and is saved without it, byte-stable;
//   L3 a state with it is byte-stable and sounds the same after reopening;
//   L4 Cab A and Cab B with the same settings give the same samples under both laws, also after changes in a live instance;
//   L5 a state loaded over an instance with the other law = the same state in a new instance, although the preset stays Clean;
//   L6 Rust, Hot and BuzzOuter are bit-identical under both laws;
//   L7 a program brings the new cabinet into an old project and touches no other law; the modified mark is honest about it;
//   L8 user presets with and without the marker; L9 A/B sides that differ only in the law, and a copied side;
//   L11 a project with a missing IR falls back to a built-in cabinet of a new instance, never to Clean, and keeps its law, also
//       after the IR is found again; Clean picked there is the one of that law;
//   L10 the change under a running tone makes no step above 1.25 x the larger steady one, and process() allocates nothing.
#include "buzzrig/BuzzRigProcessor.h"

#include <CoreFoundation/CoreFoundation.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
std::atomic<int> g_allocs{0};
thread_local bool g_armed = false;
}
void* operator new(std::size_t n) {
    if (g_armed) ++g_allocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
constexpr const char* kMarker = "cabCleanLaw";
constexpr double kSr = 48000.0;
constexpr int kBlock = 256;
using Out = std::vector<float>;

int g_pass = 0, g_fail = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    ++(ok ? g_pass : g_fail);
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
}
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
// Only the cabinets: the same settings on both, one of them on.
void cabOnly(BuzzRigProcessor& p, int cab) {
    for (const char* id : {P::kPitchSecOn, P::kPreFxSecOn, P::kAmpSecOn, P::kEqSecOn, P::kPostFxSecOn, P::kDoublerOn, P::kWowOn,
                           P::kOctOn, P::kOdOn, P::kDrtOn, P::kPhsrOn, P::kChrOn, P::kDlyOn, P::kRevOn, P::kTranspose, P::kChug,
                           P::kCabAPan, P::kCabBPan, P::kCabADelay, P::kCabBDelay, P::kCabALevel, P::kCabBLevel})
        set(p, id, 0.0f);
    set(p, P::kGateThresh, -96.0f);
    set(p, P::kCabSecOn, 1.0f);
    set(p, P::kCabAOn, cab == 0 ? 1.0f : 0.0f);
    set(p, P::kCabBOn, cab == 1 ? 1.0f : 0.0f);
    for (const char* id : {P::kCabAHpf, P::kCabBHpf}) set(p, id, 20.0f);
    for (const char* id : {P::kCabALpf, P::kCabBLpf}) set(p, id, 20000.0f);
    for (const char* id : {P::kCabAMicPos, P::kCabBMicPos, P::kCabAMicDist, P::kCabBMicDist}) set(p, id, 0.3f);
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
juce::MemoryBlock blockOf(const juce::XmlElement& x) {
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(x, m);
    return m;
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) { p.setStateInformation(m.getData(), static_cast<int>(m.getSize())); }
juce::String markerOf(BuzzRigProcessor& p) { return xmlOf(stateOf(p))->getStringAttribute(kMarker, "none"); }
juce::MemoryBlock withMarker(const juce::MemoryBlock& m, bool fit) {
    auto x = xmlOf(m);
    x->removeAttribute(kMarker);
    if (fit) x->setAttribute(kMarker, "fit");
    return blockOf(*x);
}
// A project with the same built-in preset in both cabs, one of them on.
juce::MemoryBlock project(bool fit, int preset, int cab = 0) {
    BuzzRigProcessor p;
    cabOnly(p, cab);
    p.loadBuiltinCab(0, preset);
    p.loadBuiltinCab(1, preset);
    return withMarker(stateOf(p), fit);
}

float impulse(int i) { return i == 2400 ? 0.25f : 0.0f; }
float tone(int i) { return 0.2f * static_cast<float>(std::sin(6.283185307179586 * 197.0 * i / kSr)); }
float pluck(int i) {
    const double t = (i % 9000) / kSr;
    return static_cast<float>(0.1 * std::exp(-6.0 * t) * (std::sin(690.0 * t) + 0.5 * std::sin(6283.0 * t) + 0.3 * std::sin(31415.0 * t)));
}
void run(BuzzRigProcessor& p, Out& out, int samples, float (*in)(int)) {
    juce::AudioBuffer<float> b(2, kBlock);
    juce::MidiBuffer midi;
    for (int left = samples; left > 0; left -= kBlock) {
        const int pos = static_cast<int>(out.size());
        for (int i = 0; i < kBlock; ++i)
            for (int c = 0; c < 2; ++c) b.setSample(c, i, in(pos + i));
        g_armed = true;
        p.processBlock(b, midi);
        g_armed = false;
        out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + kBlock);
    }
}
Out render(BuzzRigProcessor& p, float (*in)(int) = impulse, int samples = 48 * kBlock) {
    p.setPlayConfigDetails(2, 2, kSr, kBlock);
    p.setNonRealtime(true);
    p.prepareToPlay(kSr, kBlock);
    Out out;
    run(p, out, samples, in);
    return out;
}
Out renderState(const juce::MemoryBlock& m, float (*in)(int) = impulse) {
    BuzzRigProcessor p;
    load(p, m);
    return render(p, in, in == pluck ? 188 * kBlock : 48 * kBlock);
}
double levelDb(const Out& v, double hz) {
    double re = 0.0, im = 0.0;
    for (size_t i = 0; i < v.size(); ++i) {
        const double w = 6.283185307179586 * hz * static_cast<double>(i) / kSr;
        re += v[i] * std::cos(w);
        im -= v[i] * std::sin(w);
    }
    return 10.0 * std::log10((re * re + im * im) / (0.25 * 0.25) + 1e-30);
}
double maxStep(const Out& v, size_t from, size_t to) {
    double m = 0.0;
    for (size_t i = from + 1; i < std::min(to, v.size()); ++i) m = std::max(m, static_cast<double>(std::abs(v[i] - v[i - 1])));
    return m;
}
bool pump(BuzzRigProcessor& p, const std::function<bool()>& done) {
    for (int i = 0; i < 5000; ++i) {
        if (done()) return true;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
    }
    return false;
}
bool select(BuzzRigProcessor& p, int side) {
    p.selectAbSide(side);
    return pump(p, [&] { return !p.getAbStatus().busy; }) && p.getAbStatus().active == side;
}
// 1 kHz against 5 kHz of an impulse through Cab A of an instance that goes on playing: no prepareToPlay(), which would
// build every convolution anew. The laws are 13 dB apart here.
double liveTilt(BuzzRigProcessor& p) {
    cabOnly(p, 0);
    for (const char* id : {P::kSecPreFxOn, P::kSecModOn}) set(p, id, 0.0f);
    Out before, hit;
    for (int i = 0; i < 4; ++i) {
        run(p, before, 48 * kBlock, [](int) { return 0.0f; });
        p.performHousekeeping();
    }
    run(p, hit, 48 * kBlock, impulse);
    return levelDb(hit, 1000.0) - levelDb(hit, 5000.0);
}
constexpr double kBands[] = {100.0, 250.0, 460.0, 800.0, 1000.0, 1600.0, 2500.0, 3500.0, 5000.0, 6300.0, 8000.0};
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto oldClean = project(false, 0), newClean = project(true, 0);
    const Out oldIr = renderState(oldClean), newIr = renderState(newClean);

    { // L1
        BuzzRigProcessor p;
        check(markerOf(p) == "fit", "L1 a new instance saves cabCleanLaw=fit", markerOf(p));
        cabOnly(p, 0);
        p.loadBuiltinCab(0, 0);
        const auto y = render(p);
        check(y == newIr, "L1 Clean picked in a new instance = a state with the marker");
        // Heard variant - old cabinet, dB, relative to 250 Hz (11-cln-listen.py, VAR['cln']).
        const std::pair<double, double> heard[] = {{1000.0, -7.28}, {2500.0, -3.37}, {5000.0, 6.09}};
        for (const auto& [hz, want] : heard) {
            const double got = levelDb(y, hz) - levelDb(oldIr, hz) - (levelDb(y, 250.0) - levelDb(oldIr, 250.0));
            check(std::abs(got - want) <= 1.0, "L1 change at " + juce::String(hz, 0) + " Hz", juce::String(got, 2) + " dB, heard " + juce::String(want, 2));
        }
    }
    { // L2
        juce::StringArray levels;
        double worst = 0.0;
        const double golden[] = {-6.409, -7.409, -10.788, -3.650, -4.055, -1.960, -5.543, -6.457, -14.956, -12.084, -18.324};
        for (size_t i = 0; i < std::size(kBands); ++i) {
            const double l = levelDb(oldIr, kBands[i]);
            levels.add(juce::String(l, 3));
            worst = std::max(worst, std::abs(l - golden[i]));
        }
        check(worst <= 0.02, "L2 without the marker: the Clean cabinet of 9aec572", juce::String(worst, 4) + " dB off; " + levels.joinIntoString(", "));
        BuzzRigProcessor p;
        load(p, oldClean);
        const auto once = stateOf(p);
        check(!xmlOf(once)->hasAttribute(kMarker), "L2 saved again without the marker");
        BuzzRigProcessor q;
        load(q, once);
        check(stateOf(q) == once && renderState(once) == oldIr, "L2 save, load, save: same bytes, same samples");
        auto odd = xmlOf(oldClean);
        odd->setAttribute(kMarker, "something else");
        check(renderState(blockOf(*odd)) == oldIr, "L2 an unknown law is the old one");
        p.loadBuiltinCab(1, 0);
        p.loadBuiltinCab(0, 1);
        p.selectCabPreset(0, 0);
        check(render(p) == oldIr, "L2 Clean picked again by hand in an old project stays the old one");
    }
    { // L3
        BuzzRigProcessor p;
        load(p, newClean);
        const auto once = stateOf(p);
        BuzzRigProcessor q;
        load(q, once);
        check(markerOf(p) == "fit" && stateOf(q) == once && renderState(once) == newIr, "L3 with the marker: save, load, save");
        check(newIr != oldIr, "L3 the two laws differ");
    }
    { // L4
        check(renderState(project(false, 0, 1)) == oldIr, "L4 old law: Cab B = Cab A");
        check(renderState(project(true, 0, 1)) == newIr, "L4 new law: Cab B = Cab A");
        for (const bool fit : {false, true}) {
            BuzzRigProcessor p;
            render(p);
            load(p, fit ? oldClean : newClean);
            load(p, fit ? newClean : oldClean);
            cabOnly(p, 1);
            const auto b = render(p);
            cabOnly(p, 0);
            const auto a = render(p);
            check(a == b && a == (fit ? newIr : oldIr), juce::String("L4 live instance ends with the ") + (fit ? "new" : "old") + " law: A = B");
        }
    }
    { // L5 without prepareToPlay() after the change: the convolutions themselves are exchanged
        for (const bool fit : {false, true}) {
            BuzzRigProcessor p;
            load(p, fit ? oldClean : newClean);
            Out out = render(p, tone, 16 * kBlock);
            load(p, fit ? newClean : oldClean);
            run(p, out, 64 * kBlock, [](int) { return 0.0f; });
            const auto start = out.size();
            run(p, out, kBlock, [](int) { return 0.25f; });
            run(p, out, 24 * kBlock, [](int) { return 0.0f; });
            BuzzRigProcessor q;
            load(q, fit ? newClean : oldClean);
            Out want = render(q, [](int) { return 0.0f; }, 80 * kBlock);
            run(q, want, kBlock, [](int) { return 0.25f; });
            run(q, want, 24 * kBlock, [](int) { return 0.0f; });
            double diff = 0.0;
            for (size_t i = start; i < want.size(); ++i) diff = std::max(diff, static_cast<double>(std::abs(out[i] - want[i])));
            check(diff < 1.0e-6, juce::String("L5 ") + (fit ? "new" : "old") + " state over a playing instance = a new instance", juce::String(diff, 9));
        }
    }
    for (int preset = 1; preset < 4; ++preset) // L6
        check(renderState(project(false, preset)) == renderState(project(true, preset)), "L6 preset " + juce::String(preset) + " does not depend on the law");
    { // L7
        BuzzRigProcessor fresh;
        const auto oldProject = [&] {
            auto x = xmlOf(stateOf(fresh));
            for (const char* law : {kMarker, "drtFilterLaw", "odToneLaw", "odClipLaw"}) x->removeAttribute(law);
            return blockOf(*x);
        }();
        for (const int program : {15, 16, 17}) {
            BuzzRigProcessor p, q;
            p.setCurrentProgram(program);
            load(q, oldProject);
            q.setCurrentProgram(program);
            const auto x = xmlOf(stateOf(q));
            const auto want = render(p, pluck, 96 * kBlock), got = render(q, pluck, 96 * kBlock);
            check(got == want && x->getStringAttribute(kMarker) == "fit" && !x->hasAttribute("odToneLaw") && !x->hasAttribute("drtFilterLaw"),
                  "L7 program " + juce::String(program) + " in an old project = in a new instance, the other laws stay");
            check(!q.getProgramStatus().modified, "L7 program " + juce::String(program) + " just selected: not modified");
            // Saved by a build that knew programs but not this cabinet.
            BuzzRigProcessor r;
            load(r, withMarker(stateOf(p), false));
            check(r.getProgramStatus().index == program && r.getProgramStatus().modified, "L7 saved with the old cabinet: modified");
            r.setCurrentProgram(program);
            check(!r.getProgramStatus().modified && render(r, pluck, 96 * kBlock) == want, "L7 selected again: the program as it is now");
        }
        BuzzRigProcessor p, r;
        p.setCurrentProgram(0);
        load(r, withMarker(stateOf(p), false));
        check(r.getProgramStatus().index == 0 && !r.getProgramStatus().modified, "L7 a program without the Clean cabinet: not modified by the law");
        BuzzRigProcessor playing;
        load(playing, oldClean);
        render(playing);
        const double was = liveTilt(playing), oldTilt = levelDb(oldIr, 1000.0) - levelDb(oldIr, 5000.0),
                     newTilt = levelDb(newIr, 1000.0) - levelDb(newIr, 5000.0);
        playing.setCurrentProgram(15);
        const double is = liveTilt(playing);
        check(std::abs(was - oldTilt) < 0.1 && std::abs(is - newTilt) < 0.1, "L7 a program exchanges the Clean cabinet of a playing old project",
              juce::String(was, 2) + " -> " + juce::String(is, 2) + " dB");
        BuzzRigProcessor o;
        load(o, oldClean);
        o.getProgramStatus();
        check(render(o) == oldIr, "L7 looking at programs does not change an old project");
    }
    { // L8
        const juce::TemporaryFile oldFile(".xml"), newFile(".xml");
        for (const bool fit : {false, true}) {
            const auto file = (fit ? newFile : oldFile).getFile();
            BuzzRigProcessor p, q;
            load(p, fit ? newClean : oldClean);
            const auto saved = p.saveUserPreset(file);
            load(q, fit ? oldClean : newClean);
            const auto loaded = q.loadUserPreset(file);
            check(saved.isEmpty() && loaded.isEmpty() && render(q) == (fit ? newIr : oldIr) && markerOf(q) == (fit ? "fit" : "none"),
                  juce::String("L8 a preset with the ") + (fit ? "new" : "old") + " cabinet over a project with the other one", loaded);
        }
    }
    { // L9
        auto x = xmlOf(oldClean);
        auto* ab = x->createNewChildElement("AB_SIDES");
        ab->setAttribute("active", 0);
        ab->addChildElement(xmlOf(newClean).release());
        BuzzRigProcessor p;
        load(p, blockOf(*x));
        check(render(p) == oldIr, "L9 side A: the old cabinet");
        check(select(p, 1) && markerOf(p) == "fit" && render(p) == newIr, "L9 side B differs only in the law: the new cabinet");
        check(select(p, 0) && markerOf(p) == "none" && render(p) == oldIr, "L9 back on A: the old cabinet");
        const double a = liveTilt(p);
        p.selectAbSide(1);
        Out quiet;
        const bool switched = pump(p, [&] { run(p, quiet, kBlock, [](int) { return 0.0f; }); return !p.getAbStatus().busy; });
        const double b = liveTilt(p);
        check(switched && std::abs(a - (levelDb(oldIr, 1000.0) - levelDb(oldIr, 5000.0))) < 0.1
                  && std::abs(b - (levelDb(newIr, 1000.0) - levelDb(newIr, 5000.0))) < 0.1,
              "L9 the side switch exchanges the cabinet while playing", juce::String(a, 2) + " -> " + juce::String(b, 2) + " dB");
        load(p, blockOf(*x));
        const auto saved = stateOf(p);
        BuzzRigProcessor q;
        load(q, saved);
        check(stateOf(q) == saved && select(q, 1) && render(q) == newIr, "L9 both sides survive save and load");
        BuzzRigProcessor c;
        load(c, oldClean);
        c.copyAbSide(0);
        check(select(c, 1) && markerOf(c) == "none" && render(c) == oldIr, "L9 a copy of an old side is old");
        c.setCurrentProgram(15);
        check(markerOf(c) == "fit" && select(c, 0) && markerOf(c) == "none" && render(c) == oldIr, "L9 a program changes the playing side only");
    }
    { // L11
        const juce::File dir = juce::File::createTempFile("cleanlaw");
        const auto here = dir.getChildFile("here"), away = dir.getChildFile("away");
        check(here.createDirectory().wasOk() && away.createDirectory().wasOk(), "L11 folders");
        const auto ir = here.getChildFile("cab.wav");
        {
            juce::AudioBuffer<float> b(1, 256);
            for (int i = 0; i < 256; ++i) b.setSample(0, i, i == 0 ? 0.8f : i == 9 ? -0.4f : 0.0f);
            std::unique_ptr<juce::OutputStream> os(ir.createOutputStream());
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), kSr, 1, 24, {}, 0));
            if (w) { os.release(); w->writeFromAudioSampleBuffer(b, 0, 256); }
        }
        const auto idle = [](BuzzRigProcessor& p) { return pump(p, [&] { return !p.isCabIrLoadPending(0) && !p.isCabIrLoadPending(1); }); };
        for (const bool fit : {false, true}) {
            const juce::String law = fit ? "new" : "old";
            BuzzRigProcessor made;
            load(made, fit ? newClean : oldClean);
            made.loadCabIrFileAsync(0, ir);
            idle(made);
            pump(made, [&] { return made.getCabSlotInfo(0).isCustomIr; });
            const auto withFile = render(made);
            const auto saved = stateOf(made);

            const auto gone = away.getChildFile("cab.wav");
            check(ir.moveFileTo(gone), "L11 the IR is moved away");
            BuzzRigProcessor p;
            load(p, saved);
            idle(p);
            check(p.getMissingFiles().size() == 1 && !p.getCabSlotInfo(0).isCustomIr && p.getCabSlotInfo(0).builtinPreset == 2 && p.getCabSlotInfo(1).builtinPreset == 0,
                  "L11 " + law + " law, IR missing: built-in 2 in A, Clean stays in B");
            check(markerOf(p) == (fit ? "fit" : "none"), "L11 " + law + " law: marker kept while the IR is missing", markerOf(p));
            BuzzRigProcessor q;
            load(q, stateOf(p));
            q.selectCabPreset(0, 0);
            check(render(q) == (fit ? newIr : oldIr), "L11 " + law + " law: Clean picked instead of the missing IR");

            p.startRelink(away, p.getMissingFiles());
            const bool found = pump(p, [&] { return p.getMissingFiles().empty() && p.getCabSlotInfo(0).isCustomIr && !p.isCabIrLoadPending(0); });
            check(found && markerOf(p) == (fit ? "fit" : "none") && render(p) == withFile, "L11 " + law + " law: IR found again, same sound, same marker");
            p.selectCabPreset(0, 0);
            check(render(p) == (fit ? newIr : oldIr), "L11 " + law + " law: Clean after the relink");
            check(gone.moveFileTo(ir), "L11 the IR is back");
        }
        dir.deleteRecursively();
    }
    { // L10
        BuzzRigProcessor p;
        load(p, oldClean);
        Out out = render(p, tone, 96 * kBlock);
        const auto steadyOld = maxStep(out, 48 * kBlock, 96 * kBlock);
        double worst = 0.0, steadyNew = 0.0;
        for (int k = 0; k < 6; ++k) {
            const auto from = out.size();
            load(p, k % 2 == 0 ? newClean : oldClean);
            run(p, out, 48 * kBlock, tone);
            worst = std::max(worst, maxStep(out, from - 1, from + 24 * kBlock));
            if (k == 0) steadyNew = maxStep(out, from + 24 * kBlock, from + 48 * kBlock);
        }
        const double limit = 1.25 * std::max(steadyOld, steadyNew);
        check(worst <= limit, "L10 no click", juce::String(worst, 5) + " <= " + juce::String(limit, 5));
        check(g_allocs.load() == 0, "L10 no allocation in processBlock", juce::String(g_allocs.load()));
    }
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
