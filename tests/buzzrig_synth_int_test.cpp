#include "buzzrig/BuzzRigProcessor.h"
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
    check(run(on, {true, true}) && !run(juce::MidiMessage::controllerEvent(1, 1, 64), {true, false}), "stop");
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

static juce::MemoryBlock save(BuzzRigProcessor& rig) {
    juce::MemoryBlock m;
    rig.getStateInformation(m);
    return m;
}

static juce::MemoryBlock stripSynth(const juce::MemoryBlock& full) {
    auto xml = juce::AudioProcessor::getXmlFromBinary(full.getData(), int(full.getSize()));
    int removed = 0;
    for (auto* e = xml->getFirstChildElement(); e;) {
        auto* next = e->getNextElement();
        if (e->getStringAttribute("id").startsWith("synth_")) { xml->removeChildElement(e, true); ++removed; }
        e = next;
    }
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*xml, old);
    check(removed == 13, "old state contains no Synth keys");
    return old;
}

// A state with the original parameter set loaded over an active instance must sound like
// that same state with explicit defaults. Optional argv[1] supplies a real stereo DI.
static void oldProject(const char* wav) {
    Buffer input(2, 48000);
    if (wav) {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(juce::File(wav)));
        if (!reader || std::abs(reader->sampleRate - 48000) > 0.01) { check(false, "48 kHz DI"); return; }
        input.setSize(2, int(std::min<juce::int64>(576000, reader->lengthInSamples)));
        check(reader->read(&input, 0, input.getNumSamples(), 0, true, true), "read DI");
    } else {
        for (int i = 0; i < input.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                input.setSample(c, i, float(0.2 * std::sin(i * 0.03 + c * 0.1)));
    }
    auto original = std::make_unique<BuzzRigProcessor>();
    set(original->getAPVTS(), "chug", 35);
    const auto full = save(*original);
    const auto old = stripSynth(full);
    for (int block : {64, 512}) {
        auto render = [&](const juce::MemoryBlock& state) {
            auto rig = std::make_unique<BuzzRigProcessor>();
            set(rig->getAPVTS(), "synth_bypass", 0);
            rig->setStateInformation(state.getData(), int(state.getSize()));
            rig->setRateAndBufferSizeDetails(48000, block);
            rig->prepareToPlay(48000, block);
            rig->performHousekeeping();
            Buffer x(input);
            Midi empty;
            for (int i = 0; i < x.getNumSamples(); i += block) {
                Buffer part(x.getArrayOfWritePointers(), 2, i, std::min(block, x.getNumSamples() - i));
                rig->processBlock(part, empty);
            }
            return x;
        };
        auto a = render(full), b = render(old);
        for (int c = 0; c < 2; ++c)
            check(std::memcmp(a.getReadPointer(c), b.getReadPointer(c), size_t(a.getNumSamples()) * sizeof(float)) == 0,
                  "old project bitwise");
        std::printf("old project: %d samples, block %d\n", a.getNumSamples(), block);
    }
}

static void stateAndMidi() {
    auto rig = std::make_unique<BuzzRigProcessor>();
    auto& tree = rig->getAPVTS();
    const auto desc = card::synthModuleDesc();
    for (const auto& k : desc.params) {
        auto* p = tree.getParameter("synth_" + juce::String(k.id));
        check(p && p->getVersionHint() == 14 && std::abs(p->convertFrom0to1(p->getDefaultValue())
                - (k.id == "bypass" ? 1 : k.def)) < 0.01, "hint and defaults");
    }
    rig->selectAbSide(1);
    set(tree, "synth_bypass", 0);
    set(tree, "synth_source", 1);
    set(tree, "synth_attack", 198);
    rig->selectAbSide(0);
    check(rig->readSynthParameters().bypass, "A stays off");
    rig->selectAbSide(1);
    check(!rig->readSynthParameters().bypass && rig->readSynthParameters().attackMs > 197, "B restores Synth");
    for (int i = 0; i < rig->getNumPrograms(); ++i) {
        set(tree, "synth_bypass", 0);
        rig->setCurrentProgram(i);
        const bool wantSynth = (i >= 26 && i <= 28); // 24-bank: Synth category programs
        check(rig->readSynthParameters().bypass == !wantSynth, "factory program sets expected Synth bypass state");
    }
    auto a = std::make_unique<BuzzRigProcessor>();
    auto& s = a->getAPVTS();
    set(s, "synth_bypass", 0);
    set(s, "synth_source", 1);
    set(s, "synth_mix", 81);
    const auto saved = save(*a);
    rig->setStateInformation(saved.getData(), int(saved.getSize()));
    check(save(*rig) == saved, "save/load/save");
    rig->setRateAndBufferSizeDetails(48000, 512);
    rig->prepareToPlay(48000, 512);
    auto& learn = rig->getMidiLearn();
    check(!learn.set(1, "synth_mix") && !learn.set(11, "synth_mix") && learn.set(21, "synth_mix"), "protected CCs");
    Buffer b(2, 512);
    for (int cc : {1, 11}) {
        b.clear();
        Midi m;
        m.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 12);
        m.addEvent(juce::MidiMessage::controllerEvent(1, cc, cc + 60), 18);
        m.addEvent(juce::MidiMessage::controllerEvent(1, 21, 127), 25);
        counting = true;
        rig->processBlock(b, m);
        counting = false;
        rig->performHousekeeping();
        check(rig->synthNotes()[0] == 69 && rig->readSynthParameters().mix > 99
            && std::abs(tree.getRawParameterValue(param::kWowPedal)->load() - float(cc + 60) * 100 / 127) < 0.01f,
            "MIDI note, BEND and Learn together");
    }
    rig->setStateInformation(saved.getData(), int(saved.getSize()));
    Midi empty;
    b.clear();
    rig->processBlock(b, empty);
    check(rig->synthNotes()[0] == 0, "load clears held key");
    const auto old = stripSynth(saved);
    rig->setStateInformation(old.getData(), int(old.getSize()));
    const auto restored = rig->readSynthParameters();
    check(restored.bypass && restored.source == GuitarSynth::Source::Audio
        && std::abs(restored.mix - 35) < 0.01f, "pre-Synth state over enabled rig");
    rig->releaseResources();
}

static std::unique_ptr<BuzzRigProcessor> makeRig(int sr, int channels, int hq, int shift, int source) {
    auto rig = std::make_unique<BuzzRigProcessor>();
    if (channels == 1) {
        auto layout = rig->getBusesLayout();
        layout.getChannelSet(true, 0) = juce::AudioChannelSet::mono();
        layout.getChannelSet(false, 0) = juce::AudioChannelSet::mono();
        check(rig->setBusesLayout(layout), "mono");
    }
    auto& s = rig->getAPVTS();
    for (auto* id : {"secDriveOn", "secModOn", "ampSecOn", "cabSecOn", "eqSecOn", "postFxSecOn", "synth_bypass",
                     "synth_osc_wave", "synth_resonance", "synth_env_mod"}) set(s, id, 0);
    set(s, "synth_mix", 100);
    set(s, "synth_sustain", 100);
    set(s, "synth_cutoff", 12000);
    set(s, "synth_source", float(source));
    set(s, "pitchHq", float(hq));
    set(s, "transpose", float(shift));
    set(s, "gateThresh", -96);
    rig->setRateAndBufferSizeDetails(sr, 512);
    rig->prepareToPlay(sr, 512);
    rig->performHousekeeping();
    return rig;
}

static std::vector<float> tone(BuzzRigProcessor& rig, int sr, int n, int block, bool midi) {
    const int channels = rig.getTotalNumOutputChannels();
    std::vector<float> out;
    for (int pos = 0; pos < n;) {
        const int length = std::min(n - pos, block ? block : 1 + (pos * 127 % 4096));
        Buffer b(channels, length);
        b.clear();
        Midi m;
        if (midi) {
            if (!pos) m.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
        } else {
            for (int i = 0; i < length; ++i)
                for (int c = 0; c < channels; ++c)
                    b.setSample(c, i, float(0.2 * std::sin(juce::MathConstants<double>::twoPi * 440 * (pos + i) / sr)));
        }
        counting = true;
        rig.processBlock(b, m);
        counting = false;
        out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + length);
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < length; ++i) check(std::isfinite(b.getSample(c, i)), "finite");
        pos += length;
    }
    return out;
}

static void processor() {
    for (int sr : {44100, 48000, 96000})
        for (int ch : {1, 2}) {
            std::vector<float> ref;
            for (int block : {512, 64, 4096, 1, 0}) {
                auto p = makeRig(sr, ch, 0, 0, 1);
                const auto x = tone(*p, sr, 8192, block, true);
                if (ref.empty()) ref = x;
                check(x == ref && *std::max_element(x.begin(), x.end()) > 0.01f, "processor block independence");
            }
        }
    for (int hq : {0, 1})
        for (int source : {0, 1})
            for (int st : {-12, 0, 12}) {
                auto p = makeRig(48000, 2, hq, st, source);
                const auto x = tone(*p, 48000, 48000, 512, source == 1);
                int first = 0, last = 0, count = 0;
                for (int i = 24000; i < 48000; ++i)
                    if (x[size_t(i - 1)] <= 0 && x[size_t(i)] > 0) {
                        if (!count++) first = i;
                        last = i;
                    }
                const double hz = 48000.0 * (count - 1) / std::max(1, last - first);
                const double cents = 1200 * std::log2(hz / 440) - 100 * st;
                std::printf("HQ %d MIDI %d st %d: %.4f Hz %.4f cents\n", hq, source, st, hz, cents);
                check(std::abs(cents) <= 5, "transpose once");
            }
}

static void clicks() {
    auto p = makeRig(48000, 2, 0, 0, 0);
    auto& s = p->getAPVTS();
    auto x = tone(*p, 48000, 24000, 512, false);
    for (auto [id, value] : {std::pair{"synth_mix", 25}, {"synth_bypass", 1}, {"synth_bypass", 0},
                             {"synth_mode", 1}, {"synth_mode", 0}, {"synth_cutoff", 80}, {"synth_mix", 100}}) {
        set(s, id, float(value));
        auto y = tone(*p, 48000, 12000, 512, false);
        x.insert(x.end(), y.begin(), y.end());
    }
    float steady = 0, change = 0;
    for (size_t i = 12001; i < x.size(); ++i) {
        auto& peak = i < 24000 ? steady : change;
        peak = std::max(peak, std::abs(x[i] - x[i - 1]));
    }
    std::printf("max step steady %.7f, switching %.7f\n", double(steady), double(change));
    check(steady > 0 && change <= 2 * steady, "click limit");
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ScopedNoDenormals noDenormals;
    parity();
    lifecycle();
    stateAndMidi();
    oldProject(argc > 1 ? argv[1] : nullptr);
    processor();
    clicks();
    check(!allocations, "operator new");
    std::printf("allocations %d, failures %d\n", allocations, failures);
    return failures ? 1 : 0;
}
