#include "buzzrig/dsp/SynthStage.h"
#include "satellite/SynthSatelliteProcessor.h"

#include <cstdio>
#include <cstdlib>

using namespace buzzrig;
using Buffer = juce::AudioBuffer<float>;
using Midi = juce::MidiBuffer;

static thread_local bool counting = false;
static thread_local int allocations = 0;
void* operator new(size_t size) {
    if (counting) ++allocations;
    if (auto* ptr = std::malloc(size ? size : 1)) return ptr;
    throw std::bad_alloc();
}
void operator delete(void* ptr) noexcept { std::free(ptr); }
void operator delete(void* ptr, size_t) noexcept { std::free(ptr); }

static int failures = 0;
static void check(bool ok, const char* label) {
    if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
}

static void set(juce::AudioProcessorValueTreeState& tree, const char* id, float value) {
    auto* p = tree.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

static void parity() {
    card::ParamList list;
    std::string error;
    check(SynthStage::append(list, "synth_", 1, error) && list.size() == 13, "registration");
    const auto desc = card::synthModuleDesc();
    auto read = [&](const char* id) {
        for (auto& p : list)
            if (p->paramID == id) return p->convertFrom0to1(p->getDefaultValue());
        ++failures;
        return -1.0f;
    };
    for (const auto& k : desc.params)
        check(std::abs(read(("synth_" + k.id).c_str()) - (k.id == "bypass" ? 1 : k.def)) < 0.01, "default");
    auto p = SynthStage::snapshot(read);
    check(p.bypass, "initially bypassed");
    auto stage = std::make_unique<SynthStage>();
    auto sat = std::make_unique<satellite::SynthSatelliteProcessor>();
    float worst = 0;
    for (int sr : {44100, 48000, 96000})
        for (int ch : {1, 2})
            for (int source : {0, 1})
                for (int mode : {0, 1, 2}) {
                    sat->setPlayConfigDetails(ch, ch, sr, 512);
                    set(sat->getValueTreeState(), "source", float(source));
                    set(sat->getValueTreeState(), "mode", float(mode));
                    sat->prepareToPlay(sr, 512);
                    p.source = static_cast<GuitarSynth::Source>(source);
                    p.mode = static_cast<GuitarSynth::Mode>(mode);
                    p.bypass = false;
                    Buffer input(ch, 16000);
                    for (int c = 0; c < ch; ++c)
                        for (int i = 0; i < input.getNumSamples(); ++i)
                            input.setSample(c, i, float(0.25 * std::sin(juce::MathConstants<double>::twoPi * 220 * i / sr + c * 0.3)));
                    Midi events;
                    events.addEvent(juce::MidiMessage::noteOn(1, 69, 0.8f), 37);
                    events.addEvent(juce::MidiMessage::noteOn(1, 76, 0.7f), 37);
                    events.addEvent(juce::MidiMessage::noteOff(1, 76), 3096);
                    events.addEvent(juce::MidiMessage::allNotesOff(1), 13999);
                    Buffer reference(input);
                    sat->processBlock(reference, events);
                    for (int block : {1, 64, 512, 4096, 0}) {
                        stage->prepare(sr, 64, 4096);
                        Buffer out(input);
                        for (int pos = 0; pos < input.getNumSamples();) {
                            int n = std::min(block ? block : 1 + (pos * 117 % 4096), input.getNumSamples() - pos);
                            Buffer part(out.getArrayOfWritePointers(), ch, pos, n);
                            Midi m;
                            m.addEvents(events, pos, n, -pos);
                            counting = true;
                            stage->capture(part, m, p, {});
                            stage->process(part, 0);
                            counting = false;
                            pos += n;
                        }
                        for (int c = 0; c < ch; ++c)
                            for (int i = 0; i < input.getNumSamples(); ++i) {
                                float d = std::abs(out.getSample(c, i) - reference.getSample(c, i));
                                worst = std::isfinite(d) ? std::max(worst, d) : 999;
                            }
                    }
                }
    std::printf("180 satellite comparisons, max error %.9g\n", double(worst));
    check(worst <= 1e-6f, "satellite parity");
}

static void lifecycle() {
    auto stage = std::make_unique<SynthStage>();
    stage->prepare(48000, 64, 2048);
    SynthStage::Params p;
    p.source = GuitarSynth::Source::Midi;
    p.wave = 0;
    p.mix = 100;
    p.bypass = true;
    Buffer b(1, 1024);
    auto run = [&](juce::MidiMessage msg, SynthStage::Transport t = {}) {
        Midi m;
        m.addEvent(msg, 0);
        stage->capture(b, m, p, t);
        stage->process(b, 58);
        return stage->notes()[0];
    };
    const auto on = juce::MidiMessage::noteOn(1, 69, 1.0f);
    const auto off = juce::MidiMessage::noteOff(1, 69);
    b.clear();
    b.setSample(0, 0, 1);
    check(!run(on) && b.getSample(0, 0) == 1 && b.getMagnitude(1, 1023) == 0 && !stage->latencySamples(), "bypass impulse");
    p.bypass = false;
    b.clear();
    check(run(on) == 69 && b.getMagnitude(0, 58) == 0 && b.getMagnitude(58, 966) > 0, "aligned onset");
    check(run(juce::MidiMessage::controllerEvent(1, 64, 127)) && run(off) == 69, "sustain");
    check(!run(juce::MidiMessage::controllerEvent(1, 64, 0)), "pedal up");
    check(run(on) && !run(juce::MidiMessage::allNotesOff(1)), "all notes off");
    check(run(on, {true, true}) && !run(off, {true, false}), "stop");
    check(run(on, {true, true}) && !run(juce::MidiMessage::controllerEvent(1, 11, 64)), "lost transport");
    check(run(on) && !run(off), "note off");
    run(on);
    p.bypass = true;
    run(on);
    p.bypass = false;
    b.clear();
    check(!run(off) && b.getMagnitude(0, 1024) == 0, "no stale audio on re-enable");
    run(on);
    stage->reset();
    b.clear();
    check(!run(off) && b.getMagnitude(0, 1024) == 0, "reset clears history");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ScopedNoDenormals noDenormals;
    parity();
    lifecycle();
    check(!allocations, "operator new");
    std::printf("allocations %d, failures %d\n", allocations, failures);
    return failures ? 1 : 0;
}
