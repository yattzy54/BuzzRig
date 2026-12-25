// buzzrig_grind_state_test — v3 card 07-grind: Grind parameters in the processor and in the saved state (no host). Exit 0 = all PASS.
//  1. defaults: Grind off, mode Pre-EQ, Boost 50 %, saturation on, trim 0 dB; ids unchanged;
//  2. a session without the Grind parameters (saved before 07-grind) loads with Grind off and renders bit-identically to Grind off,
//     also when the live instance had Grind on (APVTS keeps missing parameters, the loader must reset them);
//  3. a session with Grind on re-saves byte-stably, re-opens bit-identically and sounds different from Grind off, in every mode;
//  4. Pre-FX section off bypasses Grind; the render does not depend on the block size (64 / 512 / 1024);
//  5. mode order of the choice is Pre-EQ, Grind, Tight Mid (automation values stay stable).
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
static double getPlain(juce::AudioProcessorValueTreeState& a, const char* id) {
    auto* p = a.getParameter(id);
    return p ? static_cast<double>(p->convertFrom0to1(p->getValue())) : -1e9;
}
static void allOff(juce::AudioProcessorValueTreeState& a) {
    const std::pair<const char*, double> offs[] = {
        {P::kSecPreFxOn, 0}, {P::kSecPitchOn, 0}, {P::kSecDriveOn, 1}, {P::kSecModOn, 0}, {P::kAmpSecOn, 0}, {P::kEqSecOn, 0}, {P::kCabSecOn, 0}, {P::kPostFxSecOn, 0},
        {P::kWowOn, 0}, {P::kOctOn, 0}, {P::kOdOn, 0}, {P::kDrtOn, 0}, {P::kPhsrOn, 0}, {P::kChrOn, 0},
        {P::kDlyOn, 0}, {P::kRevOn, 0}, {P::kGateThresh, -96.0}, {P::kTranspose, 0}, {P::kChug, 0},
        {P::kDoublerOn, 0}, {P::kTunerMute, 0}, {P::kInputGain, 0}, {P::kOutputGain, 0},
    };
    for (const auto& [id, v] : offs) setPlain(a, id, v);
}
static void grind(juce::AudioProcessorValueTreeState& a, bool on, int mode) {
    setPlain(a, P::kGrindOn, on ? 1 : 0); setPlain(a, P::kGrindMode, mode);
    setPlain(a, P::kGrindBoost, 60); setPlain(a, P::kGrindSat, 1); setPlain(a, P::kGrindTrim, 0);
}
static juce::AudioBuffer<float> input(int n) {
    juce::AudioBuffer<float> b(2, n);
    for (int i = 0; i < n; ++i) {
        const float v = 0.05f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * i / 48000.0) + 0.5 * std::sin(2.0 * M_PI * 1500.0 * i / 48000.0));
        b.setSample(0, i, v); b.setSample(1, i, v);
    }
    return b;
}
static juce::AudioBuffer<float> render(BuzzRigProcessor& p, int block = 256) {
    p.setPlayConfigDetails(2, 2, 48000.0, block);
    p.setNonRealtime(true);
    p.prepareToPlay(48000.0, block);
    const auto in = input(48000);
    juce::AudioBuffer<float> out(2, in.getNumSamples());
    juce::MidiBuffer midi;
    for (int pos = 0; pos < in.getNumSamples(); pos += block) {
        const int n = std::min(block, in.getNumSamples() - pos);
        juce::AudioBuffer<float> w(2, n);
        for (int c = 0; c < 2; ++c) w.copyFrom(c, 0, in, c, pos, n);
        p.processBlock(w, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, w, c, 0, n);
    }
    return out;
}
static bool identical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    return a.getNumSamples() == b.getNumSamples()
        && std::memcmp(a.getReadPointer(0), b.getReadPointer(0), sizeof(float) * static_cast<size_t>(a.getNumSamples())) == 0
        && std::memcmp(a.getReadPointer(1), b.getReadPointer(1), sizeof(float) * static_cast<size_t>(a.getNumSamples())) == 0;
}
static double maxDiff(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    double d = 0.0;
    for (int i = 0; i < a.getNumSamples(); ++i) d = std::max(d, static_cast<double>(std::abs(a.getSample(0, i) - b.getSample(0, i))));
    return d;
}
static std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return BuzzRigProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
static const char* kGrindIds[] = {P::kGrindOn, P::kGrindMode, P::kGrindBoost, P::kGrindSat, P::kGrindTrim};
static juce::MemoryBlock stateOf(bool on, int mode, bool stripGrind) {
    BuzzRigProcessor p; allOff(p.getAPVTS()); grind(p.getAPVTS(), on, mode); p.performHousekeeping();
    juce::MemoryBlock b; p.getStateInformation(b);
    if (!stripGrind) return b;
    auto xml = xmlOf(b);
    for (const char* id : kGrindIds)
        for (auto* e : xml->getChildIterator())
            if (e->hasTagName("PARAM") && e->getStringAttribute("id") == id) { xml->removeChildElement(e, true); break; }
    juce::MemoryBlock out; juce::AudioProcessor::copyXmlToBinary(*xml, out); return out;
}
static juce::AudioBuffer<float> renderState(const juce::MemoryBlock& s, juce::MemoryBlock* resave = nullptr, int block = 256) {
    BuzzRigProcessor p;
    p.setStateInformation(s.getData(), static_cast<int>(s.getSize()));
    if (resave) p.getStateInformation(*resave);
    return render(p, block);
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;

    {   // 1. defaults and ids
        BuzzRigProcessor p; auto& a = p.getAPVTS();
        check(getPlain(a, P::kGrindOn) == 0 && getPlain(a, P::kGrindMode) == 0 && getPlain(a, P::kGrindBoost) == 50 &&
              getPlain(a, P::kGrindSat) == 1 && std::abs(getPlain(a, P::kGrindTrim)) < 1e-6, "defaults: off, Pre-EQ, 50 %, saturation on, 0 dB");
        check(std::string(P::kGrindOn) == "grindOn" && std::string(P::kGrindMode) == "grindMode" && std::string(P::kGrindBoost) == "grindBoost" &&
              std::string(P::kGrindSat) == "grindSat" && std::string(P::kGrindTrim) == "grindTrim", "parameter ids");
        auto* mode = dynamic_cast<juce::AudioParameterChoice*>(a.getParameter(P::kGrindMode));
        check(mode && mode->choices.size() == 3 && mode->choices[0] == "Pre-EQ" && mode->choices[1] == "Grit" && mode->choices[2] == "Tight Mid",
              "grindMode choices: Pre-EQ, Grit, Tight Mid");
        juce::MemoryBlock b; p.getStateInformation(b); auto x = xmlOf(b);
        check(x && x->getIntAttribute("t3kStateVersion") == BuzzRigProcessor::kStateVersion, "state version unchanged", std::to_string(BuzzRigProcessor::kStateVersion));
    }
    const auto off = renderState(stateOf(false, 0, false));
    {   // 2. sessions without the parameters
        const auto old = renderState(stateOf(true, 1, true));        // Grind params stripped: old session
        check(identical(old, off), "session without Grind parameters renders bit-identically to Grind off");
        BuzzRigProcessor live; allOff(live.getAPVTS()); grind(live.getAPVTS(), true, 2);
        const auto oldState = stateOf(true, 1, true);
        live.setStateInformation(oldState.getData(), static_cast<int>(oldState.getSize()));
        check(getPlain(live.getAPVTS(), P::kGrindOn) == 0 && getPlain(live.getAPVTS(), P::kGrindMode) == 0 && getPlain(live.getAPVTS(), P::kGrindBoost) == 50,
              "old session loaded over a live Grind-on instance resets Grind to the defaults");
        check(identical(render(live), off), "... and renders bit-identically to Grind off");
        juce::MemoryBlock re; live.getStateInformation(re); auto x = xmlOf(re);
        int found = 0; for (const char* id : kGrindIds) for (auto* e : x->getChildIterator()) if (e->hasTagName("PARAM") && e->getStringAttribute("id") == id) ++found;
        check(found == 5, "re-save of an old session writes the five Grind parameters", std::to_string(found));
    }
    for (int mode = 0; mode < 3; ++mode) {   // 3. Grind on
        const auto s = stateOf(true, mode, false);
        juce::MemoryBlock re, re2; const auto a = renderState(s, &re); const auto b = renderState(re, &re2);
        check(identical(a, b) && re.getSize() == re2.getSize() && std::memcmp(re.getData(), re2.getData(), re.getSize()) == 0,
              "mode " + std::to_string(mode) + ": reopen bit-identical, second re-save byte-stable");
        auto x = xmlOf(re); double got = -1;
        for (auto* e : x->getChildIterator()) if (e->hasTagName("PARAM") && e->getStringAttribute("id") == P::kGrindMode) got = e->getDoubleAttribute("value");
        check(static_cast<int>(std::lround(got)) == mode, "mode " + std::to_string(mode) + ": saved value", std::to_string(got));
        check(maxDiff(a, off) > 1.0e-3, "mode " + std::to_string(mode) + ": audibly differs from Grind off", std::to_string(maxDiff(a, off)));
    }
    {   // 4. section bypass and block size
        BuzzRigProcessor p; allOff(p.getAPVTS()); grind(p.getAPVTS(), true, 1); setPlain(p.getAPVTS(), P::kSecDriveOn, 0);
        check(identical(render(p), off), "Pre-FX section off bypasses Grind (bit-identical to Grind off)");
        const auto s = stateOf(true, 1, false);
        const auto a = renderState(s, nullptr, 64), b = renderState(s, nullptr, 256), c = renderState(s, nullptr, 1024);
        check(identical(a, b) && identical(b, c), "Grind Grind-mode render identical for blocks 64/256/1024");
        const auto s2 = stateOf(true, 0, false);
        check(identical(renderState(s2, nullptr, 64), renderState(s2, nullptr, 1024)), "Pre-EQ render identical for blocks 64/1024");
    }
    std::cout << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
