// buzzrig_od_state_test — v3 card 07-od-small-signal: OD law markers in the saved state (processor level, no host). Exit 0 = all PASS.
//  1. a fresh instance writes odToneLaw="bank" + odClipLaw="feedback";
//  2. a session without markers (pre-07-od-tone) loads as the legacy OD, re-saves without markers and renders bit-identically after re-open;
//  3. a session with odToneLaw="bank" only (07-od-tone / 07-od-drive-lf builds) keeps the tanh clipper: re-save writes no odClipLaw, renders
//     differ from the feedback law, repeated save/load is byte-stable;
//  4. loading a session with another law switches the OD at once (state is read back from the processor, not cached), and the three laws
//     give three different OD outputs while OD off stays bit-identical for all of them.
#include "buzzrig/BuzzRigProcessor.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <cstring>
#include <iostream>
#include <string>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.empty() ? "" : "  [" + detail + "]") << "\n";
}
static void setPlain(juce::AudioProcessorValueTreeState& a, const char* id, double v) {
    auto* p = a.getParameter(id);
    if (p == nullptr) { std::cout << "missing parameter " << id << "\n"; ++g_fail; return; }
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v)));
}
static void allOff(juce::AudioProcessorValueTreeState& a) {
    const std::pair<const char*, double> offs[] = {
        {P::kPitchSecOn, 0}, {P::kPreFxSecOn, 0}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0},
        {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
        {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
    };
    for (const auto& [id, v] : offs) setPlain(a, id, v);
}
static void odOn(juce::AudioProcessorValueTreeState& a, bool on) {
    setPlain(a, P::kPreFxSecOn, 1); setPlain(a, P::kOdOn, on ? 1 : 0);
    setPlain(a, P::kOdDrive, 2.0); setPlain(a, P::kOdTone, 5.0); setPlain(a, P::kOdLevel, 5.0);
}
static juce::AudioBuffer<float> input(int n) {
    juce::AudioBuffer<float> b(2, n);
    for (int i = 0; i < n; ++i) {
        const float v = 0.02f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * i / 48000.0) + 0.5 * std::sin(2.0 * M_PI * 1000.0 * i / 48000.0));
        b.setSample(0, i, v); b.setSample(1, i, v);
    }
    return b;
}
static juce::AudioBuffer<float> render(BuzzRigProcessor& p) {
    p.setPlayConfigDetails(2, 2, 48000.0, 256);
    p.setNonRealtime(true);
    p.prepareToPlay(48000.0, 256);
    const auto in = input(48000);
    juce::AudioBuffer<float> out(2, in.getNumSamples());
    juce::MidiBuffer midi;
    for (int pos = 0; pos < in.getNumSamples(); pos += 256) {
        const int n = std::min(256, in.getNumSamples() - pos);
        juce::AudioBuffer<float> w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, n);
        p.processBlock(w, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, w, c, 0, n);
    }
    return out;
}
static bool identical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    return a.getNumSamples() == b.getNumSamples()
        && std::memcmp(a.getReadPointer(0), b.getReadPointer(0), sizeof(float) * static_cast<size_t>(a.getNumSamples())) == 0;
}
static double maxDiff(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    double d = 0.0;
    for (int i = 0; i < a.getNumSamples(); ++i) d = std::max(d, static_cast<double>(std::abs(a.getSample(0, i) - b.getSample(0, i))));
    return d;
}
static std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return BuzzRigProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
// the state of a processor configured with the OD on, with the two markers rewritten as requested ("" = absent)
static juce::MemoryBlock stateWith(bool on, const char* tone, const char* clip) {
    BuzzRigProcessor p; allOff(p.getAPVTS()); odOn(p.getAPVTS(), on); p.performHousekeeping();
    juce::MemoryBlock b; p.getStateInformation(b);
    auto xml = xmlOf(b);
    xml->removeAttribute("odToneLaw"); xml->removeAttribute("odClipLaw");
    if (*tone) xml->setAttribute("odToneLaw", tone);
    if (*clip) xml->setAttribute("odClipLaw", clip);
    juce::MemoryBlock out; juce::AudioProcessor::copyXmlToBinary(*xml, out); return out;
}
static juce::AudioBuffer<float> renderState(const juce::MemoryBlock& s, juce::MemoryBlock* resave = nullptr) {
    BuzzRigProcessor p;
    p.setStateInformation(s.getData(), static_cast<int>(s.getSize()));
    if (resave) p.getStateInformation(*resave);
    return render(p);
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;

    {   // 1. fresh instance
        BuzzRigProcessor p; juce::MemoryBlock b; p.getStateInformation(b); auto x = xmlOf(b);
        check(x && x->getStringAttribute("odToneLaw") == "bank" && x->getStringAttribute("odClipLaw") == "feedback",
              "fresh instance saves odToneLaw=bank and odClipLaw=feedback");
    }
    const auto sLegacy = stateWith(true, "", ""), sBank = stateWith(true, "bank", ""), sSoft = stateWith(true, "bank", "feedback");
    {   // 2. no markers = legacy
        juce::MemoryBlock re; const auto a = renderState(sLegacy, &re); auto x = xmlOf(re);
        check(x && !x->hasAttribute("odToneLaw") && !x->hasAttribute("odClipLaw"), "legacy state re-saves without markers");
        juce::MemoryBlock re2; const auto b = renderState(re, &re2); auto x2 = xmlOf(re2);
        check(identical(a, b) && !x2->hasAttribute("odToneLaw") && !x2->hasAttribute("odClipLaw"), "legacy state re-opened after re-save: bit-identical, still no markers");
        // a clip marker without the tone marker must not select the feedback law (never written by any build)
        const auto c = renderState(stateWith(true, "", "feedback"));
        check(identical(a, c), "odClipLaw alone (no odToneLaw) keeps the legacy OD");
    }
    {   // 3. bank only
        juce::MemoryBlock re; const auto a = renderState(sBank, &re); auto x = xmlOf(re);
        check(x && x->getStringAttribute("odToneLaw") == "bank" && !x->hasAttribute("odClipLaw"), "bank-only state re-saves odToneLaw=bank without odClipLaw");
        juce::MemoryBlock re2; const auto b = renderState(re, &re2);
        check(identical(a, b) && re.getSize() == re2.getSize() && std::memcmp(re.getData(), re2.getData(), re.getSize()) == 0,
              "bank-only state: reopen bit-identical, second re-save byte-stable");
    }
    {   // 4. new law, three laws differ, OD off bit-identical, switching on a live instance
        juce::MemoryBlock re; const auto soft = renderState(sSoft, &re); auto x = xmlOf(re);
        check(x && x->getStringAttribute("odClipLaw") == "feedback" && x->getStringAttribute("odToneLaw") == "bank", "feedback state keeps both markers on re-save");
        juce::MemoryBlock re2; const auto soft2 = renderState(re, &re2);
        check(identical(soft, soft2) && re.getSize() == re2.getSize() && std::memcmp(re.getData(), re2.getData(), re.getSize()) == 0, "feedback state: reopen bit-identical, second re-save byte-stable");
        const auto bank = renderState(sBank), legacy = renderState(sLegacy);
        check(maxDiff(soft, bank) > 1.0e-4 && maxDiff(soft, legacy) > 1.0e-4 && maxDiff(bank, legacy) > 1.0e-4, "three laws render differently",
              std::to_string(maxDiff(soft, bank)) + " " + std::to_string(maxDiff(soft, legacy)) + " " + std::to_string(maxDiff(bank, legacy)));
        BuzzRigProcessor live;
        live.setStateInformation(sSoft.getData(), static_cast<int>(sSoft.getSize()));
        live.setStateInformation(sBank.getData(), static_cast<int>(sBank.getSize()));
        juce::MemoryBlock lb; live.getStateInformation(lb); auto lx = xmlOf(lb);
        check(lx && lx->getStringAttribute("odToneLaw") == "bank" && !lx->hasAttribute("odClipLaw"), "loading a bank state over a feedback instance drops odClipLaw");
        check(identical(render(live), bank), "live instance after law switch renders like a fresh load of that state");
        const auto offS = renderState(stateWith(false, "bank", "feedback")), offB = renderState(stateWith(false, "bank", "")), offL = renderState(stateWith(false, "", ""));
        check(identical(offS, offB) && identical(offB, offL), "OD off: all three laws bit-identical");
    }
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
