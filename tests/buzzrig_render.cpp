// buzzrig_render — offline command-line renderer for buzzrig::BuzzRigProcessor.
//
// Runs the full plugin processor (no GUI, no host) over a WAV file block by block and writes a
// 32-bit float stereo WAV. Used to compare every block of the plugin against reference renders.
// Documentation: RENDERER.md

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <iostream>
#include <iomanip>
#include <limits>
#include <memory>
#include <thread>
#include <new>
#include <vector>

// ---- Optional allocation checker (--alloc-check) ------------------------------------------
// Counts global operator new calls made on the render thread while processBlock() runs.
namespace allocprobe {
std::atomic<bool> armed{false};
std::atomic<long long> count{0};
thread_local bool isRenderThread = false;
inline void note() noexcept {
    if (isRenderThread && armed.load(std::memory_order_relaxed))
        count.fetch_add(1, std::memory_order_relaxed);
}
} // namespace allocprobe

void* operator new(std::size_t n) {
    allocprobe::note();
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    allocprobe::note();
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t n, std::align_val_t al) {
    allocprobe::note();
    const auto a = std::max<std::size_t>(static_cast<std::size_t>(al), sizeof(void*));
    void* p = nullptr;
    if (posix_memalign(&p, a, n == 0 ? 1 : n) != 0) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n, std::align_val_t al) { return operator new(n, al); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }

namespace {

struct Options {
    juce::File inFile, outFile, paramsFile;
    juce::File fixtureIn, fixtureOut;
    bool housekeepingDuringRestore = false; // emulates the open editor / processor timer
    bool fixtureAfterLoad = false;          // restore --fixture-in on a live instance after explicit --nam/--ir loads
    std::vector<juce::String> sets;            // "id=value"
    std::vector<std::pair<int, juce::File>> namLoads;
    std::vector<std::pair<int, juce::File>> irLoads;
    std::vector<std::pair<int, int>> cabPresets; // (cabIndex 0..5, builtinPreset 0..3)
    juce::String namGear = "amp";
    juce::File pedalNam;                    // 05-pedal-nam: --pedal-nam FILE (turn it on with --set pedalNamOn=on)
    int blockSize = 512;
    int prepareBlockSize = 0;
    double tailSec = 0.0;
    double warmupSec = 1.0;
    int program = -1;
    bool allOff = false;
    juce::File keyFile;                        // --key: enable the optional Key bus and feed this WAV into it
    bool srCheck = false;
    bool printParams = false;
    bool printLatency = false;
    bool printState = false;
    bool printRawState = false;
    bool compensateLatency = false;
    bool quiet = false;
    bool allocCheck = false;
    bool stateCheck = false;
    struct EnvPoint { double t = 0.0, v = 0.0; bool hold = false; };
    struct Automation {
        juce::String id; double from = 0.0, to = 0.0;
        std::vector<EnvPoint> env;                // --automate-env: breakpoint envelope (seconds, plain)
        double at(double tSec) const {            // envelope value at time t (REAPER shapes: linear / square)
            if (tSec <= env.front().t) return env.front().v;
            for (size_t k = 0; k + 1 < env.size(); ++k)
                if (tSec < env[k + 1].t) {
                    const auto& a = env[k]; const auto& b = env[k + 1];
                    return (a.hold || b.t <= a.t) ? a.v : a.v + (b.v - a.v) * (tSec - a.t) / (b.t - a.t);
                }
            return env.back().v;
        }
    };
    std::vector<Automation> automations;      // --automate id=from:to (plain units, linear per block)
    double bpm = 0.0;                          // > 0: host tempo reported by a play head
};

void printUsage() {
    std::cerr <<
        "Usage: buzzrig_render --in in.wav --out out.wav [options]\n"
        "       buzzrig_render --print-params\n"
        "Options:\n"
        "  --params FILE.json      {\"id\": value, ...} in plain units (or {\"params\": {...}})\n"
        "  --set id=value          set one parameter in plain units (repeatable; applied last)\n"
        "  --key FILE.wav          enable the External Key bus (mono or stereo WAV, same rate/length handling as --in)\n"
        "  --all-off               disable every section/pedal (OD, gate, transpose, chug, doubler too)\n"
        "  --program N             apply factory preset N before --all-off/--params/--set\n"
        "  --block N               processing block size (default 512)\n"
        "  --prepare-block N       block size reported to prepareToPlay (default: --block)\n"
        "  --tail-sec S            append S seconds of silence (default 0)\n"
        "  --warmup-sec S          silent warm-up before render, then DSP reset (default 1.0; 0 = off)\n"
        "  --compensate-latency    trim getLatencySamples() from the start of the output\n"
        "  --nam CH=FILE.nam       load NAM model into amp channel CH (0..3), blocking\n"
        "  --nam-gear amp|amp-cab  gear tag passed to the NAM loader (default amp)\n"
        "  --pedal-nam FILE.nam    load the Pedal NAM slot, blocking (does not switch it on: --set pedalNamOn=on)\n"
        "  --ir A..F=FILE.wav      load custom cab IR into cab slot A..F, blocking\n"
        "  --cab-preset A..F=0..9  load built-in cab IR preset (0=Clean, 1=Rust, 2=Hot, 3=BuzzOuter, 4..9=six microphones)\n"
        "  --sr-check              print sample-rate diagnostics and verify the written file\n"
        "  --print-params          dump all parameters as TSV to stdout and exit (if no --in)\n"
        "  --print-state           dump effective parameter values (TSV) to stderr before render\n"
        "  --print-raw-state       dump exact APVTS values read by DSP to stderr\n"
        "  --print-latency         print the reported latency to stdout\n"
        "  --alloc-check           count operator-new calls inside processBlock during the render\n"
        "  --bpm B                 report host tempo B (playing, 4/4) via an AudioPlayHead (default: no play head)\n"
        "  --automate id=A:B       ramp a parameter linearly from A to B (plain units) over the render,\n"
        "                          set once per block before processBlock (as host automation); repeatable\n"
        "  --automate-env id=t:v[:h],t:v[:h],...  breakpoint envelope (seconds, plain units; h=1 holds the\n"
        "                          value until the next point, else linear), set once per block; repeatable\n"
        "  --state-check           save state, restore it into a 2nd processor, compare params/slots/latency\n"
        "  --fixture-in FILE.xml   restore a host-state XML fixture and wait for saved NAM/IR assets\n"
        "  --housekeeping-during-restore  call performHousekeeping() on every poll while assets load and\n"
        "                          on every warm-up block (open-editor / timer emulation)\n"
        "  --fixture-after-load    restore --fixture-in AFTER the explicit --nam/--ir loads, on the live instance,\n"
        "                          with no performHousekeeping() in between (host reopens a project while a\n"
        "                          loader override is still pending)\n"
        "  --fixture-out FILE.xml  save effective host-state XML before rendering\n"
        "  --quiet                 less logging\n";
}

bool parseArgs(int argc, char** argv, Options& o) {
    auto need = [&](int& i) -> juce::String {
        if (i + 1 >= argc) {
            std::cerr << "Missing value for " << argv[i] << "\n";
            std::exit(2);
        }
        return juce::String(juce::CharPointer_UTF8(argv[++i]));
    };
    auto cabSlotOf = [](const juce::String& key) { // A..F or 0..5, else -1
        for (int i = 0; i < buzzrig::DualCabIR::kNumSlots; ++i)
            if (key.equalsIgnoreCase(buzzrig::DualCabIR::getSlotName(i)) || key == juce::String(i)) return i;
        return -1;
    };
    auto parseSlot = [cabSlotOf](const juce::String& s, bool cab, int& idx, juce::File& f) -> bool {
        const auto key = s.upToFirstOccurrenceOf("=", false, false).trim();
        const auto path = s.fromFirstOccurrenceOf("=", false, false).trim();
        if (key.isEmpty() || path.isEmpty())
            return false;
        if (cab) {
            idx = cabSlotOf(key);
            if (idx < 0) return false;
        } else {
            idx = key.getIntValue();
            if (idx < 0 || idx > 3 || !key.containsOnly("0123456789")) return false;
        }
        f = juce::File::getCurrentWorkingDirectory().getChildFile(path);
        return true;
    };

    for (int i = 1; i < argc; ++i) {
        const juce::String a(argv[i]);
        if (a == "--in") o.inFile = juce::File::getCurrentWorkingDirectory().getChildFile(need(i));
        else if (a == "--out") o.outFile = juce::File::getCurrentWorkingDirectory().getChildFile(need(i));
        else if (a == "--params") o.paramsFile = juce::File::getCurrentWorkingDirectory().getChildFile(need(i));
        else if (a == "--housekeeping-during-restore") o.housekeepingDuringRestore = true;
        else if (a == "--fixture-after-load") o.fixtureAfterLoad = true;
        else if (a == "--fixture-in") o.fixtureIn = juce::File::getCurrentWorkingDirectory().getChildFile(need(i));
        else if (a == "--fixture-out") o.fixtureOut = juce::File::getCurrentWorkingDirectory().getChildFile(need(i));
        else if (a == "--set") o.sets.push_back(need(i));
        else if (a == "--prepare-block") {
            o.prepareBlockSize = need(i).getIntValue();
            if (o.prepareBlockSize < 1 || o.prepareBlockSize > 65536) {
                std::cerr << "--prepare-block must be in 1..65536\n";
                return false;
            }
        }
        else if (a == "--block") o.blockSize = need(i).getIntValue();
        else if (a == "--tail-sec") o.tailSec = need(i).getDoubleValue();
        else if (a == "--warmup-sec") o.warmupSec = need(i).getDoubleValue();
        else if (a == "--program") o.program = need(i).getIntValue();
        else if (a == "--all-off") o.allOff = true;
        else if (a == "--key") o.keyFile = juce::File::getCurrentWorkingDirectory().getChildFile(need(i));
        else if (a == "--sr-check") o.srCheck = true;
        else if (a == "--print-params") o.printParams = true;
        else if (a == "--print-latency") o.printLatency = true;
        else if (a == "--print-state") o.printState = true;
        else if (a == "--print-raw-state") o.printRawState = true;
        else if (a == "--compensate-latency") o.compensateLatency = true;
        else if (a == "--quiet") o.quiet = true;
        else if (a == "--alloc-check") o.allocCheck = true;
        else if (a == "--state-check") o.stateCheck = true;
        else if (a == "--automate") {
            const juce::String v = need(i);
            const auto id = v.upToFirstOccurrenceOf("=", false, false).trim();
            const auto range = v.fromFirstOccurrenceOf("=", false, false);
            if (id.isEmpty() || !range.containsChar(':')) {
                std::cerr << "ERROR: --automate expects id=from:to, got '" << v << "'\n";
                return false;
            }
            o.automations.push_back({id, range.upToFirstOccurrenceOf(":", false, false).getDoubleValue(),
                                     range.fromFirstOccurrenceOf(":", false, false).getDoubleValue()});
        }
        else if (a == "--automate-env") {
            // id=t0:v0[:h],t1:v1[:h],...  (seconds, plain units; h=1: hold until the next point, else linear)
            const juce::String v = need(i);
            Options::Automation au;
            au.id = v.upToFirstOccurrenceOf("=", false, false).trim();
            juce::StringArray pts;
            pts.addTokens(v.fromFirstOccurrenceOf("=", false, false), ",", "");
            for (const auto& p : pts) {
                juce::StringArray f;
                f.addTokens(p, ":", "");
                if (f.size() < 2) { std::cerr << "ERROR: --automate-env point '" << p << "' (expected t:v[:h])\n"; return false; }
                au.env.push_back({f[0].getDoubleValue(), f[1].getDoubleValue(), f.size() > 2 && f[2].getIntValue() == 1});
            }
            if (au.id.isEmpty() || au.env.empty()) {
                std::cerr << "ERROR: --automate-env expects id=t:v[:h],..., got '" << v << "'\n";
                return false;
            }
            o.automations.push_back(au);
        }
        else if (a == "--bpm") o.bpm = need(i).getDoubleValue();
        else if (a == "--nam-gear") o.namGear = need(i);
        else if (a == "--pedal-nam") o.pedalNam = juce::File(need(i));
        else if (a == "--nam" || a == "--ir") {
            const bool cab = (a == "--ir");
            int idx = 0;
            juce::File f;
            if (!parseSlot(need(i), cab, idx, f)) {
                std::cerr << "Bad " << a << " argument (expected " << (cab ? "A..F=FILE" : "CH=FILE") << ")\n";
                return false;
            }
            (cab ? o.irLoads : o.namLoads).emplace_back(idx, f);
        } else if (a == "--cab-preset") {
            const auto s = need(i);
            const auto key = s.upToFirstOccurrenceOf("=", false, false).trim();
            const auto val = s.fromFirstOccurrenceOf("=", false, false).trim();
            const int idx = cabSlotOf(key);
            const int preset = val.getIntValue();
            if (idx < 0 || !val.containsOnly("0123456789") || preset < 0 || preset >= buzzrig::DualCabIR::kNumBuiltinPresets) {
                std::cerr << "Bad --cab-preset argument (expected A..F=0.." << (buzzrig::DualCabIR::kNumBuiltinPresets - 1) << ")\n";
                return false;
            }
            o.cabPresets.emplace_back(idx, preset);
        } else if (a == "-h" || a == "--help") {
            printUsage();
            std::exit(0);
        } else {
            std::cerr << "Unknown argument: " << a << "\n";
            return false;
        }
    }
    if (o.blockSize < 1 || o.blockSize > 65536) {
        std::cerr << "--block must be in 1..65536\n";
        return false;
    }
    if (o.bpm < 0.0 || o.bpm > 999.0) {
        std::cerr << "--bpm must be in 0..999 (0 = no play head)\n";
        return false;
    }
    if (o.tailSec < 0.0 || o.warmupSec < 0.0) {
        std::cerr << "--tail-sec / --warmup-sec must be >= 0\n";
        return false;
    }
    return true;
}

// Minimal host play head for --bpm: constant tempo, 4/4, playing, position advanced per block.
struct FixedTempoPlayHead final : juce::AudioPlayHead {
    double bpm = 120.0, sampleRate = 48000.0;
    juce::int64 samplePos = 0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setTimeSignature(TimeSignature{4, 4});
        info.setIsPlaying(true);
        info.setTimeInSamples(samplePos);
        info.setTimeInSeconds(static_cast<double>(samplePos) / sampleRate);
        info.setPpqPosition(static_cast<double>(samplePos) / sampleRate * bpm / 60.0);
        return info;
    }
};

juce::String typeOf(juce::AudioProcessorParameter* p) {
    if (dynamic_cast<juce::AudioParameterBool*>(p)) return "bool";
    if (dynamic_cast<juce::AudioParameterChoice*>(p)) return "choice";
    if (dynamic_cast<juce::AudioParameterInt*>(p)) return "int";
    return "float";
}

juce::String fmt(double v) {
    // Compact, locale-independent number formatting
    juce::String s(v, 6);
    if (s.containsChar('.')) {
        s = s.trimCharactersAtEnd("0");
        if (s.endsWithChar('.')) s = s.dropLastCharacters(1);
    }
    if (s == "-0") s = "0";
    return s;
}

void printParamsTsv(juce::AudioProcessor& proc) {
    std::cout << "id\tname\ttype\tmin\tmax\tstep\tskew\tdefault\tunit\tchoices\n";
    for (auto* base : proc.getParameters()) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(base);
        if (p == nullptr) continue;
        const auto& r = p->getNormalisableRange();
        const auto type = typeOf(p);
        juce::String choices;
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p)) {
            juce::StringArray items;
            for (int i = 0; i < c->choices.size(); ++i)
                items.add(juce::String(i) + "=" + c->choices[i]);
            choices = items.joinIntoString("; ");
        } else if (type == "bool") {
            choices = "0=off; 1=on";
        }
        const double def = p->convertFrom0to1(p->getDefaultValue());
        std::cout << p->getParameterID() << '\t' << p->getName(128) << '\t' << type << '\t'
                  << fmt(r.start) << '\t' << fmt(r.end) << '\t' << fmt(r.interval) << '\t'
                  << fmt(r.skew) << '\t' << fmt(def) << '\t' << p->getLabel() << '\t' << choices << '\n';
    }
}

void printState(juce::AudioProcessor& proc) {
    std::cerr << "# effective parameter state (plain units)\n";
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(base))
            std::cerr << p->getParameterID() << '\t' << fmt(p->convertFrom0to1(p->getValue())) << '\n';
}

// Set a parameter by ID in plain (denormalised) units. Value may be numeric, bool word or choice name.
bool setParamPlain(juce::AudioProcessorValueTreeState& apvts, const juce::String& id,
                   const juce::var& value, bool quiet) {
    auto* p = apvts.getParameter(id);
    if (p == nullptr) {
        std::cerr << "ERROR: unknown parameter ID '" << id << "' (see --print-params)\n";
        return false;
    }

    double plain = 0.0;
    const auto type = typeOf(p);
    if (value.isBool()) {
        plain = static_cast<bool>(value) ? 1.0 : 0.0;
    } else if (value.isInt() || value.isInt64() || value.isDouble()) {
        plain = static_cast<double>(value);
    } else {
        const auto s = value.toString().trim();
        const bool numeric = s.isNotEmpty() && s.containsOnly("+-.0123456789eE");
        if (numeric) {
            plain = s.getDoubleValue();
        } else if (type == "bool") {
            if (s.equalsIgnoreCase("on") || s.equalsIgnoreCase("true") || s.equalsIgnoreCase("yes")) plain = 1.0;
            else if (s.equalsIgnoreCase("off") || s.equalsIgnoreCase("false") || s.equalsIgnoreCase("no")) plain = 0.0;
            else { std::cerr << "ERROR: bad bool value '" << s << "' for " << id << "\n"; return false; }
        } else if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p)) {
            int found = -1;
            for (int i = 0; i < c->choices.size() && found < 0; ++i)
                if (c->choices[i].equalsIgnoreCase(s)) found = i;
            const auto old = buzzrig::BuzzRigProcessor::getOldChoiceNames(id); // scripts written before 24-names
            if (found < 0) found = old.indexOf(s, true);
            for (const auto& names : {c->choices, old})
                for (int i = 0; i < names.size() && found < 0; ++i)
                    if (names[i].startsWithIgnoreCase(s)) found = i;
            if (found < 0) { std::cerr << "ERROR: unknown choice '" << s << "' for " << id << "\n"; return false; }
            plain = found;
        } else {
            std::cerr << "ERROR: non-numeric value '" << s << "' for " << id << "\n";
            return false;
        }
    }

    const auto& r = p->getNormalisableRange();
    if (plain < r.start - 1e-9 || plain > r.end + 1e-9)
        std::cerr << "WARNING: " << id << "=" << plain << " outside [" << r.start << ", " << r.end << "], clamped\n";

    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(plain)));
    const double actual = p->convertFrom0to1(p->getValue());
    if (std::abs(actual - plain) > 1e-4 && !quiet)
        std::cerr << "NOTE: " << id << " requested " << plain << " -> snapped to " << actual << "\n";
    return true;
}

bool applySetString(juce::AudioProcessorValueTreeState& apvts, const juce::String& kv, bool quiet) {
    if (!kv.containsChar('=')) {
        std::cerr << "ERROR: --set expects id=value, got '" << kv << "'\n";
        return false;
    }
    return setParamPlain(apvts, kv.upToFirstOccurrenceOf("=", false, false).trim(),
                         juce::var(kv.fromFirstOccurrenceOf("=", false, false).trim()), quiet);
}

bool applyAllOff(juce::AudioProcessorValueTreeState& apvts) {
    using namespace buzzrig::param;
    const std::pair<const char*, double> offs[] = {
        {kSecPreFxOn, 0}, {kSecPitchOn, 0}, {kSecDriveOn, 0}, {kSecModOn, 0}, {kAmpSecOn, 0}, {kEqSecOn, 0}, {kCabSecOn, 0}, {kPostFxSecOn, 0},
        {kWowOn, 0}, {kOctOn, 0},
        {kOdOn, 0}, {kDrtOn, 0}, {kPhsrOn, 0}, {kChrOn, 0},
        {kDlyOn, 0}, {kRevOn, 0}, {kShimmerOn, 0},
        {kGateThresh, -96.0}, {kTranspose, 0}, {kChug, 0}, {kDoublerOn, 0}, {kTunerMute, 0},
        {kInputGain, 0}, {kOutputGain, 0},
    };
    bool ok = true;
    for (const auto& [id, v] : offs)
        ok &= setParamPlain(apvts, id, juce::var(v), true);
    return ok;
}

bool applyParamsJson(juce::AudioProcessorValueTreeState& apvts, const juce::File& f, bool quiet) {
    if (!f.existsAsFile()) {
        std::cerr << "ERROR: params file not found: " << f.getFullPathName() << "\n";
        return false;
    }
    juce::var root;
    const auto res = juce::JSON::parse(f.loadFileAsString(), root);
    if (res.failed()) {
        std::cerr << "ERROR: params JSON parse error: " << res.getErrorMessage() << "\n";
        return false;
    }
    if (auto* obj = root.getDynamicObject()) {
        if (obj->hasProperty("params") && obj->getProperty("params").getDynamicObject() != nullptr)
            obj = obj->getProperty("params").getDynamicObject();
        bool ok = true;
        for (const auto& prop : obj->getProperties()) {
            const auto key = prop.name.toString();
            if (key.startsWithChar('_') || key == "comment") continue; // allow annotations
            ok &= setParamPlain(apvts, key, prop.value, quiet);
        }
        return ok;
    }
    std::cerr << "ERROR: params JSON must be an object\n";
    return false;
}

template <typename Pred>
bool waitFor(Pred pred, int timeoutMs) {
    const auto t0 = std::chrono::steady_clock::now();
    while (!pred()) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(timeoutMs))
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parseArgs(argc, argv, opt)) {
        printUsage();
        return 2;
    }
    if (!opt.printParams && (opt.inFile == juce::File() || opt.outFile == juce::File())) {
        printUsage();
        return 2;
    }

    // Message manager is needed by APVTS (timer) and by the processor's async loaders (callAsync).
    // Note: the message loop is never dispatched, so callAsync callbacks of the loaders never run.
    juce::ScopedJuceInitialiser_GUI juceInit;

    auto proc = std::make_unique<buzzrig::BuzzRigProcessor>();
    auto& apvts = proc->getAPVTS();

    if (opt.printParams) {
        printParamsTsv(*proc);
        if (opt.inFile == juce::File())
            return 0;
    }

    // ---- Read input ------------------------------------------------------------------------
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(opt.inFile));
    if (!reader) {
        std::cerr << "ERROR: cannot read input: " << opt.inFile.getFullPathName() << "\n";
        return 1;
    }
    const double sr = reader->sampleRate;
    const int inCh = static_cast<int>(reader->numChannels);
    const auto inLen64 = reader->lengthInSamples;
    if (inLen64 <= 0 || inLen64 > (juce::int64{1} << 30)) {
        std::cerr << "ERROR: bad input length\n";
        return 1;
    }
    const int inLen = static_cast<int>(inLen64);

    juce::AudioBuffer<float> input(2, inLen);
    {
        juce::AudioBuffer<float> raw(std::max(1, inCh), inLen);
        reader->read(&raw, 0, inLen, 0, true, inCh > 1);
        input.copyFrom(0, 0, raw, 0, 0, inLen);
        input.copyFrom(1, 0, raw, inCh > 1 ? 1 : 0, 0, inLen); // mono -> duplicated to both channels
        if (inCh > 2 && !opt.quiet)
            std::cerr << "NOTE: input has " << inCh << " channels; only the first 2 are used\n";
    }

    // Optional External Key (08-key-host): same sample rate, mono or stereo, zero-padded / truncated to the input.
    int keyCh = 0;
    juce::AudioBuffer<float> keyIn;
    if (opt.keyFile != juce::File{}) {
        std::unique_ptr<juce::AudioFormatReader> kr(fm.createReaderFor(opt.keyFile));
        if (!kr || std::abs(kr->sampleRate - sr) > 0.5) {
            std::cerr << "ERROR: cannot read key (or its sample rate differs): " << opt.keyFile.getFullPathName() << "\n";
            return 1;
        }
        keyCh = kr->numChannels >= 2 ? 2 : 1;
        const int kLen = static_cast<int>(std::min<juce::int64>(kr->lengthInSamples, inLen));
        keyIn.setSize(keyCh, inLen);
        keyIn.clear();
        juce::AudioBuffer<float> raw(static_cast<int>(kr->numChannels), kLen);
        kr->read(&raw, 0, kLen, 0, true, kr->numChannels > 1);
        for (int c = 0; c < keyCh; ++c)
            keyIn.copyFrom(c, 0, raw, c, 0, kLen);
    }
    const int hostCh = 2 + keyCh;

    // ---- Parameters -------------------------------------------------------------------------
    bool ok = true;
    // Restores --fixture-in (host-state XML) into the processor and waits for its saved NAM/IR assets.
    // Returns 0 on success, else the process exit code.
    auto restoreFixture = [&]() -> int {
        auto xml = juce::XmlDocument::parse(opt.fixtureIn);
        if (!xml || !xml->hasTagName(apvts.state.getType())) {
            std::cerr << "ERROR: invalid host-state XML fixture\n";
            return 2;
        }
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary(*xml, state);
        proc->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        // Finish restoring assets before prepareToPlay can reprepare their engines.
        for (const auto* tag : {"NAM_SLOTS", "CAB_SLOTS"}) {
            const bool nam = juce::String(tag) == "NAM_SLOTS";
            if (const auto* slots = xml->getChildByName(tag)) {
                for (const auto* slot : slots->getChildIterator()) {
                    if (!slot->getBoolAttribute(nam ? "hasModel" : "isCustomIr")) continue;
                    const int index = slot->getIntAttribute(nam ? "channel" : "index", -1);
                    const auto path = slot->getStringAttribute("filePath");
                    if (index < 0 || index >= (nam ? 4 : buzzrig::DualCabIR::kNumSlots) || !juce::File(path).existsAsFile()) {
                        std::cerr << "ERROR: invalid or missing fixture asset: " << path << "\n";
                        return 2;
                    }
                    if (!waitFor([&] {
                        if (opt.housekeepingDuringRestore) proc->performHousekeeping();
                        if (nam) {
                            const auto info = proc->getNamSlotInfo(index);
                            return info.hasModel && info.filePath == path && !proc->isNamLoadPending(index);
                        }
                        const auto info = proc->getCabSlotInfo(index);
                        return info.isCustomIr && info.filePath == path && !proc->isCabIrLoadPending(index);
                    }, 30000)) {
                        std::cerr << "ERROR: fixture asset load timed out: " << path << "\n";
                        return 1;
                    }
                }
            }
        }
        proc->performHousekeeping();
        return 0;
    };
    if (opt.fixtureIn != juce::File() && ! opt.fixtureAfterLoad)
        if (const int rc = restoreFixture()) return rc;
    if (opt.program >= 0) {
        if (opt.program >= proc->getNumPrograms()) {
            std::cerr << "ERROR: --program out of range (0.." << proc->getNumPrograms() - 1 << ")\n";
            return 2;
        }
        proc->setCurrentProgram(opt.program);
    }
    if (opt.allOff) ok &= applyAllOff(apvts);
    if (opt.paramsFile != juce::File()) ok &= applyParamsJson(apvts, opt.paramsFile, opt.quiet);
    for (const auto& kv : opt.sets) ok &= applySetString(apvts, kv, opt.quiet);
    for (const auto& au : opt.automations)
        if (apvts.getParameter(au.id) == nullptr) {
            std::cerr << "ERROR: unknown parameter ID '" << au.id << "' in --automate\n";
            ok = false;
        }
    if (!ok) return 2;

    // ---- Prepare ----------------------------------------------------------------------------
    const int block = opt.blockSize;
    const int prepareBlock = opt.prepareBlockSize > 0 ? opt.prepareBlockSize : block;
    FixedTempoPlayHead playHead;
    if (opt.bpm > 0.0) {
        playHead.bpm = opt.bpm;
        playHead.sampleRate = sr;
        proc->setPlayHead(&playHead);
    }
    if (keyCh > 0) {
        auto layout = proc->getBusesLayout();
        layout.inputBuses.getReference(1) = keyCh == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        if (!proc->setBusesLayout(layout)) {
            std::cerr << "ERROR: processor rejected the Key bus layout\n";
            return 1;
        }
    }
    if (keyCh > 0)
        proc->setRateAndBufferSizeDetails(sr, prepareBlock);   // setPlayConfigDetails would rebuild the bus layout
    else
        proc->setPlayConfigDetails(2, 2, sr, prepareBlock);
    proc->setNonRealtime(true);
    proc->prepareToPlay(sr, prepareBlock);

    // Blocking model/IR loads (the processor loads them on its worker pool)
    for (const auto& [ch, f] : opt.namLoads) {
        if (!f.existsAsFile()) { std::cerr << "ERROR: NAM file not found: " << f.getFullPathName() << "\n"; return 1; }
        proc->loadNamFileAsync(ch, f, {}, 0, 0, opt.namGear);
        const auto path = f.getFullPathName();
        if (!waitFor([&] { auto i = proc->getNamSlotInfo(ch); return i.hasModel && i.filePath == path && !proc->isNamLoadPending(ch); }, 30000)) {
            std::cerr << "ERROR: NAM load failed/timed out: " << path << " (" << proc->getLastStatusMessage() << ")\n";
            return 1;
        }
        if (!opt.quiet) std::cerr << "Loaded NAM into channel " << ch << ": " << path << "\n";
    }
    if (opt.pedalNam != juce::File()) {
        if (!opt.pedalNam.existsAsFile()) { std::cerr << "ERROR: pedal NAM file not found: " << opt.pedalNam.getFullPathName() << "\n"; return 1; }
        proc->loadPedalNamFileAsync(opt.pedalNam, {}, 0, 0, {}, /*applySideEffects*/ false);
        const auto path = opt.pedalNam.getFullPathName();
        if (!waitFor([&] { auto i = proc->getPedalNamInfo(); return i.hasModel && i.filePath == path && !proc->isPedalNamLoadPending(); }, 30000)) {
            std::cerr << "ERROR: pedal NAM load failed/timed out: " << path << " (" << proc->getLastStatusMessage() << ")\n";
            return 1;
        }
        if (!opt.quiet) std::cerr << "Loaded Pedal NAM: " << path << "\n";
    }
    for (const auto& [idx, preset] : opt.cabPresets) {
        proc->loadBuiltinCab(idx, preset);
        if (!opt.quiet)
            std::cerr << "Loaded built-in cab preset " << preset << " into cab " << buzzrig::DualCabIR::getSlotName(idx) << "\n";
    }
    for (const auto& [idx, f] : opt.irLoads) {
        if (!f.existsAsFile()) { std::cerr << "ERROR: IR file not found: " << f.getFullPathName() << "\n"; return 1; }
        proc->loadCabIrFileAsync(idx, f);
        const auto path = f.getFullPathName();
        if (!waitFor([&] { auto i = proc->getCabSlotInfo(idx); return i.isCustomIr && i.filePath == path; }, 30000)) {
            std::cerr << "ERROR: IR load failed/timed out: " << path << " (" << proc->getLastStatusMessage() << ")\n";
            return 1;
        }
        if (!opt.quiet) std::cerr << "Loaded IR into cab " << buzzrig::DualCabIR::getSlotName(idx) << ": " << path << "\n";
    }

    // Stage 9: publish the loaders' side-effects (ampUseNam / cabSecOn / cabA/BOn) to APVTS. The message
    // loop is never dispatched here, so the processor timer and the loaders' callAsync never run; this
    // thread is the message thread. Then re-apply --all-off/--params/--set: explicit options win over the
    // loader defaults (same parameter values as before 19.12.2026, when the side-effects never applied).
    if (opt.fixtureAfterLoad) {
        if (opt.fixtureIn == juce::File()) { std::cerr << "ERROR: --fixture-after-load needs --fixture-in\n"; return 2; }
        // Explicit loads left their side-effect overrides pending (no housekeeping yet); the restore must win.
        std::this_thread::sleep_for(std::chrono::milliseconds(100)); // let the loader workers publish them
        if (const int rc = restoreFixture()) return rc; // ends with performHousekeeping()
    } else if (!opt.namLoads.empty() || !opt.irLoads.empty() || opt.pedalNam != juce::File()) {
        proc->performHousekeeping();
        if (opt.allOff) applyAllOff(apvts);
        if (opt.paramsFile != juce::File()) applyParamsJson(apvts, opt.paramsFile, true);
        for (const auto& kv : opt.sets) applySetString(apvts, kv, true);
    }

    juce::AudioBuffer<float> work(hostCh, block);
    juce::MidiBuffer midi;

    // ---- Warm-up ----------------------------------------------------------------------------
    // juce::dsp::Convolution (cab IRs) and NAM model swaps are installed asynchronously / on the
    // next processBlock. A fixed number of silent blocks (with small wall-clock sleeps so the
    // background IR loader can finish) followed by releaseResources() (= reset of all DSP state)
    // makes renders deterministic and independent of loader timing.
    if (opt.warmupSec > 0.0) {
        const int warmBlocks = static_cast<int>(std::ceil(opt.warmupSec * sr / block));
        for (int b = 0; b < warmBlocks; ++b) {
            work.clear();
            proc->processBlock(work, midi);
            midi.clear();
            if (opt.housekeepingDuringRestore) proc->performHousekeeping();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        proc->releaseResources();
    }

    const int latency = proc->getLatencySamples();
    if (opt.printLatency)
        std::cout << "latency_samples\t" << latency << "\nlatency_ms\t" << fmt(1000.0 * latency / sr) << "\n";
    if (opt.printState)
        printState(*proc);
    if (opt.printRawState) {
        const auto precision = std::cerr.precision();
        std::cerr << std::setprecision(std::numeric_limits<float>::max_digits10);
        for (auto* base : proc->getParameters()) {
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(base))
                if (auto* raw = apvts.getRawParameterValue(p->getParameterID()))
                    std::cerr << "raw:" << p->getParameterID() << '\t' << raw->load(std::memory_order_relaxed) << '\n';
        }
        std::cerr.precision(precision);
    }

    if (opt.fixtureOut != juce::File()) {
        juce::MemoryBlock state;
        proc->getStateInformation(state);
        auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
        if (!xml || !xml->writeTo(opt.fixtureOut)) {
            std::cerr << "ERROR: cannot save host-state XML fixture\n";
            return 1;
        }
    }

    // ---- State round-trip check (--state-check) --------------------------------------------
    if (opt.stateCheck) {
        juce::MemoryBlock mb;
        proc->getStateInformation(mb);
        auto p2 = std::make_unique<buzzrig::BuzzRigProcessor>();
        std::cout << "state_check_latency_ctor\t" << p2->getLatencySamples() << "\n";
        p2->setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        std::cout << "state_check_latency_after_setstate\t" << p2->getLatencySamples() << "\n";
        int slotMismatch = 0;
        for (int ch = 0; ch < 4; ++ch) {
            const auto a = proc->getNamSlotInfo(ch);
            if (!a.hasModel) continue;
            if (!waitFor([&] { auto i = p2->getNamSlotInfo(ch); return i.hasModel && i.filePath == a.filePath && !p2->isNamLoadPending(ch); }, 30000))
                ++slotMismatch;
        }
        if (const auto a = proc->getPedalNamInfo(); a.hasModel)   // 05-pedal-nam
            if (!waitFor([&] { auto i = p2->getPedalNamInfo(); return i.hasModel && i.filePath == a.filePath && !p2->isPedalNamLoadPending(); }, 30000))
                ++slotMismatch;
        for (int c = 0; c < buzzrig::DualCabIR::kNumSlots; ++c) {
            const auto a = proc->getCabSlotInfo(c);
            if (!a.isCustomIr) continue;
            if (!waitFor([&] { auto i = p2->getCabSlotInfo(c); return i.isCustomIr && i.filePath == a.filePath && !p2->isCabIrLoadPending(c); }, 30000))
                ++slotMismatch;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p2->performHousekeeping(); // restored loads must not override restored params
        int mismatch = 0;
        const auto& ps1 = proc->getParameters();
        const auto& ps2 = p2->getParameters();
        for (int i = 0; i < ps1.size() && i < ps2.size(); ++i) {
            if (std::abs(ps1[i]->getValue() - ps2[i]->getValue()) > 1e-6f) {
                ++mismatch;
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(ps1[i]))
                    std::cerr << "state_check: MISMATCH " << r->getParameterID() << " " << ps1[i]->getValue()
                              << " vs " << ps2[i]->getValue() << "\n";
            }
        }
        p2->setPlayConfigDetails(2, 2, sr, prepareBlock);
        p2->prepareToPlay(sr, prepareBlock);
        std::cout << "state_check_params\t" << ps1.size() << "\nstate_check_param_mismatch\t" << mismatch
                  << "\nstate_check_slot_mismatch\t" << slotMismatch
                  << "\nstate_check_latency_after_prepare\t" << p2->getLatencySamples()
                  << "\nstate_check_latency_expected\t" << latency << "\n";
        p2->releaseResources();
        if (mismatch != 0 || slotMismatch != 0 || p2->getLatencySamples() != latency)
            std::cerr << "state_check: FAIL\n";
    }

    if (opt.srCheck) {
        std::cerr << "sr_check: input_sr=" << sr << " channels=" << inCh << " length=" << inLen
                  << " prepare_sr=" << proc->getSampleRate() << " block=" << proc->getBlockSize() << "\n";
        if (sr < 44100.0 || sr > 192000.0)
            std::cerr << "sr_check: WARNING: sample rate outside the tested range 44.1..192 kHz\n";
    }

    // ---- Render -----------------------------------------------------------------------------
    const int trim = opt.compensateLatency ? latency : 0;
    const int tailLen = static_cast<int>(std::llround(opt.tailSec * sr));
    const int outLen = inLen + tailLen;
    const int totalLen = outLen + trim;
    juce::AudioBuffer<float> output(2, outLen);
    output.clear();

    juce::int64 clippedSamples = 0;
    allocprobe::isRenderThread = true;
    long long allocBlocks = 0;
    if (opt.allocCheck) {
        // Self-test: make sure the operator-new replacement is really active in this binary.
        allocprobe::armed = true;
        auto probe = std::make_unique<std::vector<float>>(16);
        allocprobe::armed = false;
        const bool active = allocprobe::count.exchange(0) > 0;
        std::cout << "alloc_check_probe_active\t" << (active ? 1 : 0) << "\n";
    }
    for (int pos = 0; pos < totalLen; pos += block) {
        const int n = std::min(block, totalLen - pos);
        work.clear();
        const int avail = std::max(0, std::min(n, inLen - pos));
        for (int c = 0; c < 2; ++c)
            if (avail > 0) work.copyFrom(c, 0, input, c, pos, avail);

        for (int c = 0; c < keyCh; ++c)
            if (avail > 0) work.copyFrom(2 + c, 0, keyIn, c, pos, avail);

        juce::AudioBuffer<float> view(work.getArrayOfWritePointers(), hostCh, n); // no allocation
        for (const auto& au : opt.automations) {
            if (auto* p = apvts.getParameter(au.id)) {
                const double frac = totalLen > 1 ? static_cast<double>(pos) / static_cast<double>(totalLen - 1) : 0.0;
                const double val = au.env.empty() ? au.from + (au.to - au.from) * frac : au.at(pos / sr);
                p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(val)));
            }
        }
        const auto before = allocprobe::count.load();
        allocprobe::armed = opt.allocCheck;
        playHead.samplePos = pos;
        proc->processBlock(view, midi);
        allocprobe::armed = false;
        if (allocprobe::count.load() != before) ++allocBlocks;
        midi.clear();

        // Copy to output, dropping the first `trim` samples
        const int dstStart = pos - trim;
        const int skip = std::max(0, -dstStart);
        const int count = std::min(n - skip, outLen - std::max(0, dstStart));
        if (count > 0) {
            for (int c = 0; c < 2; ++c)
                output.copyFrom(c, std::max(0, dstStart), view, c, skip, count);
        }
    }
    for (int c = 0; c < 2; ++c) {
        const float* p = output.getReadPointer(c);
        for (int i = 0; i < outLen; ++i)
            if (!std::isfinite(p[i]) || std::abs(p[i]) > 1.0f) ++clippedSamples;
    }

    if (opt.allocCheck)
        std::cout << "alloc_check_new_calls\t" << allocprobe::count.load() << "\nalloc_check_blocks_with_alloc\t"
                  << allocBlocks << "\nalloc_check_blocks_total\t" << (totalLen + block - 1) / block << "\n";

    proc->releaseResources();

    // ---- Write ------------------------------------------------------------------------------
    opt.outFile.getParentDirectory().createDirectory();
    opt.outFile.deleteFile();
    {
        auto stream = std::make_unique<juce::FileOutputStream>(opt.outFile);
        if (!stream->openedOk()) {
            std::cerr << "ERROR: cannot open output: " << opt.outFile.getFullPathName() << "\n";
            return 1;
        }
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), sr, 2, 32, {}, 0));
        if (!writer) {
            std::cerr << "ERROR: cannot create WAV writer\n";
            return 1;
        }
        stream.release(); // owned by writer now
        if (!writer->writeFromAudioSampleBuffer(output, 0, outLen)) {
            std::cerr << "ERROR: write failed\n";
            return 1;
        }
    }

    if (opt.srCheck) {
        std::unique_ptr<juce::AudioFormatReader> check(fm.createReaderFor(opt.outFile));
        const bool good = check && std::abs(check->sampleRate - sr) < 0.5 && check->numChannels == 2
                          && check->bitsPerSample == 32 && check->usesFloatingPointData
                          && check->lengthInSamples == outLen;
        std::cerr << "sr_check: output " << (good ? "OK" : "MISMATCH")
                  << " sr=" << (check ? check->sampleRate : 0.0)
                  << " ch=" << (check ? check->numChannels : 0u)
                  << " bits=" << (check ? check->bitsPerSample : 0u)
                  << " float=" << (check ? int(check->usesFloatingPointData) : 0)
                  << " len=" << (check ? check->lengthInSamples : 0) << "\n";
        if (!good) return 1;
    }

    if (!opt.quiet) {
        std::cerr << "Rendered " << outLen << " samples @ " << sr << " Hz, block " << block
                  << ", latency " << latency << (trim > 0 ? " (compensated)" : "")
                  << " -> " << opt.outFile.getFullPathName() << "\n";
        if (clippedSamples > 0)
            std::cerr << "NOTE: " << clippedSamples << " output samples are non-finite or |x|>1\n";
    }
    return 0;
}
