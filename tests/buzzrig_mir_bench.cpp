// buzzrig_mir_bench - CPU cost of multi-IR cabinet slots and of the whole BuzzRig chain (v3 card 11-mir-cpu).
//
// Not a CTest test. Run it through docs/gojira-measurements/v3/iterations/11-mir-cpu.py, which runs the matrix in
// parts, one after another, on an idle machine. Every cell times each audio callback with a monotonic clock
// (std::chrono::steady_clock) on a thread of QoS class user-interactive and appends one CSV row: percentiles of the
// callback time in percent of the block duration.
//
// Modes:
//   slots     the real buzzrig::DualCabIR with N of its six slots on, a custom IR file in each (since 11-mir-dsp;
//             the 11-mir-cpu numbers come from a copy of the slot with float filters and mic EQ in every slot)
//   switch    six slots, all but the first one going off and on again every half second
//   chain     the whole BuzzRigProcessor with a NAM model and Transpose HQ
//   combo     chain with the Cab section off plus N slots, both inside the same timed callback
//   engine    PolyPitchEngine alone, -5 st, set up as Transpose HQ; variants <ultra|balanced|tight>-<dual|stereo>
//             (dual = the same signal in both channels, stereo = the right channel is the DI 1 s later)
//   selftest  busy wait of a known length (check of the timing itself)

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "dsp/PolyPitchEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

#if defined(__APPLE__)
  #include <mach/mach.h>
  #include <mach/mach_time.h>
  #include <mach/thread_policy.h>
  #include <pthread/qos.h>
  #include <sys/sysctl.h>
#endif

#ifndef BUZZRIG_BENCH_BUILD_TYPE
  #define BUZZRIG_BENCH_BUILD_TYPE "unknown"
#endif

// ---- Allocations made by the measured thread inside timed callbacks ------------------------------------------------
namespace allocprobe {
thread_local bool armed = false;
thread_local long long count = 0;
inline void note() noexcept { if (armed) ++count; }
} // namespace allocprobe

void* operator new(std::size_t n) {
    allocprobe::note();
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, std::align_val_t al) {
    allocprobe::note();
    void* p = nullptr;
    if (posix_memalign(&p, std::max<std::size_t>(static_cast<std::size_t>(al), sizeof(void*)), n == 0 ? 1 : n) != 0)
        throw std::bad_alloc();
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

using Clock = std::chrono::steady_clock;
using buzzrig::CabChannelParams;

[[noreturn]] void fail(const juce::String& what) {
    std::cerr << "ERROR: " << what << "\n";
    std::exit(1);
}

struct Options {
    juce::String mode = "slots";
    std::vector<int> slots{2, 4, 6}, irMs{21, 200, 500}, rates{48000, 96000}, blocks{64, 512};
    juce::StringArray variants{"base"};
    double seconds = 20.0, warmup = 2.0;
    int repeat = 0;
    bool paced = false, noNam = false, ball = false;
    juce::File out, nam, di;
};

struct Cell {
    juce::String mode, variant = "-", conv = "-";
    int slots = 0, irMs = 0, head = 0, sr = 48000, block = 512;
    double irCheckError = -1.0;
    int latency = 0;
};

// ---- Signals ------------------------------------------------------------------------------------------------------
struct Rng {
    juce::uint32 s;
    float next() noexcept { // -1..1
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return static_cast<float>(s >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }
};

// Plucked-string riff (Karplus-Strong), deterministic, peak -12 dBFS, the same signal in both channels.
juce::AudioBuffer<float> makeRiff(double sr, int length) {
    juce::AudioBuffer<float> out(2, length);
    out.clear();
    const double notes[] = {61.74, 61.74, 92.50, 61.74, 82.41, 123.47, 61.74, 110.0}; // drop-B riff
    const int step = static_cast<int>(sr * 0.21);
    Rng rng{0x1234567u};
    std::vector<float> line;
    size_t pos = 0;
    float* x = out.getWritePointer(0);
    for (int i = 0; i < length; ++i) {
        if (i % step == 0) {
            line.assign(static_cast<size_t>(std::lround(sr / notes[(i / step) % 8])), 0.0f);
            for (auto& v : line) v = rng.next();
            pos = 0;
        }
        const size_t nextPos = (pos + 1) % line.size();
        x[i] = line[pos];
        line[pos] = 0.498f * (line[pos] + line[nextPos]);
        pos = nextPos;
    }
    const float peak = out.getMagnitude(0, 0, length);
    out.applyGain(0, 0, length, 0.25f / std::max(peak, 1.0e-9f));
    out.copyFrom(1, 0, out, 0, 0, length);
    return out;
}

// DI recording (channel 0 to both channels), resampled to sr, looped to the requested length.
juce::AudioBuffer<float> loadDi(const juce::File& file, double sr, int length) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (!reader) fail("cannot read DI file " + file.getFullPathName());
    const int inLen = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 48000 * 120));
    juce::AudioBuffer<float> raw(static_cast<int>(reader->numChannels), inLen);
    reader->read(&raw, 0, inLen, 0, true, reader->numChannels > 1);
    const double ratio = reader->sampleRate / sr;
    const int resLen = static_cast<int>(std::floor((inLen - 8) / ratio));
    juce::AudioBuffer<float> res(1, resLen);
    if (std::abs(ratio - 1.0) < 1.0e-9) {
        res.copyFrom(0, 0, raw, 0, 0, resLen);
    } else {
        juce::LagrangeInterpolator interp;
        interp.process(ratio, raw.getReadPointer(0), res.getWritePointer(0), resLen);
    }
    juce::AudioBuffer<float> out(2, length);
    for (int pos = 0; pos < length; pos += resLen)
        for (int c = 0; c < 2; ++c)
            out.copyFrom(c, pos, res, 0, 0, std::min(resLen, length - pos));
    return out;
}

// Decaying stereo noise, -60 dB over its length, unit direct sample.
juce::AudioBuffer<float> makeIr(double sr, int irMs, int slot) {
    const int len = static_cast<int>(std::lround(sr * irMs * 0.001));
    juce::AudioBuffer<float> ir(2, len);
    for (int c = 0; c < 2; ++c) {
        Rng rng{0x9E3779B9u + static_cast<juce::uint32>(slot * 2 + c) * 7919u};
        float* x = ir.getWritePointer(c);
        for (int i = 0; i < len; ++i)
            x[i] = 0.5f * rng.next() * static_cast<float>(std::pow(10.0, -3.0 * i / len));
        x[0] = 1.0f;
    }
    return ir;
}

// ---- The cabinet slots --------------------------------------------------------------------------------------------
CabChannelParams slotParams(int i) {
    CabChannelParams p;
    p.levelDb = 0.0f;
    p.pan = (i % 2 == 0) ? -0.18f : 0.18f;
    p.delayMs = 0.35f * static_cast<float>(i);
    p.hpfHz = (i % 2 == 0) ? 75.0f : 85.0f;
    p.lpfHz = (i % 2 == 0) ? 11500.0f : 9800.0f;
    p.micPos = (i % 2 == 0) ? 0.22f : 0.45f;
    p.micDist = (i % 2 == 0) ? 0.15f : 0.25f;
    return p;
}

// Compares what the slot's convolution holds with the IR (JUCE trims the end below -80 dB and scales by one factor).
// Returns the relative RMS error; proves the IR is installed at its full length before anything is timed.
double checkInstalled(buzzrig::DualCabIR& cab, int slot, const juce::AudioBuffer<float>& ir) {
    juce::AudioBuffer<float> y;
    double sr = 0;
    if (!cab.getConvolvedIr(slot, y, sr) || y.getNumChannels() != 2) fail("no IR in slot " + juce::String(slot));
    const int n = y.getNumSamples();
    if (n > ir.getNumSamples() || n < ir.getNumSamples() * 99 / 100)
        fail("IR not installed: size " + juce::String(n) + ", expected " + juce::String(ir.getNumSamples()));
    double worst = 0.0;
    for (int c = 0; c < 2; ++c) {
        double yh = 0, hh = 0, yy = 0, err = 0;
        for (int i = 0; i < n; ++i) {
            yh += double(y.getSample(c, i)) * ir.getSample(c, i);
            hh += double(ir.getSample(c, i)) * ir.getSample(c, i);
            yy += double(y.getSample(c, i)) * y.getSample(c, i);
        }
        for (int i = 0; i < n; ++i) {
            const double e = y.getSample(c, i) - yh / hh * ir.getSample(c, i);
            err += e * e;
        }
        worst = std::max(worst, yy > 0 ? std::sqrt(err / yy) : 1.0);
    }
    if (worst > 1.0e-3)
        fail("the convolution holds another IR, relative error " + juce::String(worst));
    return worst;
}

struct SlotBank {
    buzzrig::DualCabIR cab;
    buzzrig::DualCabIR::SlotParams params;

    void prepare(Cell& cell) {
        if (cell.slots > buzzrig::DualCabIR::kNumSlots) fail("DualCabIR has 6 slots");
        std::vector<std::unique_ptr<juce::TemporaryFile>> files; // prepare() reads them again
        for (int i = 0; i < buzzrig::DualCabIR::kNumSlots; ++i) {
            auto& p = params[static_cast<size_t>(i)];
            p = slotParams(i);
            p.enabled = i < cell.slots;
            if (!p.enabled) continue;
            const auto& file = *files.emplace_back(std::make_unique<juce::TemporaryFile>(".wav"));
            const auto ir = makeIr(cell.sr, cell.irMs, i);
            auto stream = std::make_unique<juce::FileOutputStream>(file.getFile());
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.get(), cell.sr, 2, 32, {}, 0));
            if (!w) fail("cannot write temporary IR");
            stream.release();
            w->writeFromAudioSampleBuffer(ir, 0, ir.getNumSamples());
            w.reset();
            if (const auto e = cab.loadCustomIR(i, file.getFile()); e.isNotEmpty()) fail(e);
        }
        cab.prepare(cell.sr, cell.block);
        for (int i = 0; i < cell.slots; ++i)
            cell.irCheckError = std::max(cell.irCheckError, checkInstalled(cab, i, makeIr(cell.sr, cell.irMs, i)));
    }

    void process(juce::AudioBuffer<float>& buffer) noexcept { cab.process(buffer, params, true); }
};

// ---- Whole chain ---------------------------------------------------------------------------------------------------
void setParam(juce::AudioProcessorValueTreeState& apvts, const char* id, float plain) {
    auto* p = apvts.getParameter(id);
    if (p == nullptr) fail(juce::String("unknown parameter ") + id);
    p->setValueNotifyingHost(p->convertTo0to1(plain));
    if (std::abs(p->convertFrom0to1(p->getValue()) - plain) > 0.01f) fail(juce::String("parameter not set: ") + id);
}

struct Chain {
    std::unique_ptr<buzzrig::BuzzRigProcessor> proc;
    juce::MidiBuffer midi;

    // Variants: <base|heavy>[-nocab][-nohq][-nonam]; -nohq = live Transpose instead of HQ, -nonam = as --no-nam.
    // base = default state + NAM amp + Transpose HQ -5 st. heavy = base with every
    // effect block on and a second NAM model in the Pedal slot.
    void prepare(Cell& cell, const Options& o) {
        const bool heavy = cell.variant.startsWith("heavy");
        const bool cabOff = cell.variant.contains("-nocab");
        const bool hqOff = cell.variant.contains("-nohq");
        const bool namOff = o.noNam || cell.variant.contains("-nonam");
        proc = std::make_unique<buzzrig::BuzzRigProcessor>();
        auto& apvts = proc->getAPVTS();
        auto waitFor = [](auto pred) {
            const auto t0 = Clock::now();
            while (!pred()) {
                if (Clock::now() - t0 > std::chrono::seconds(30)) fail("NAM load timed out");
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        };
        const auto path = o.nam.getFullPathName();
        auto applyParams = [&] {
            setParam(apvts, "pitchSecOn", 1);
            setParam(apvts, "pitchHq", hqOff ? 0.0f : 1.0f);
            setParam(apvts, "transpose", -5);
            setParam(apvts, "ampChannel", 2);
            setParam(apvts, "ampUseNam", namOff ? 0.0f : 1.0f);
            setParam(apvts, "cabSecOn", cabOff ? 0.0f : 1.0f);
            if (heavy)
                for (const char* id : {"wowOn", "octOn", "compOn", "kgOn", "odOn", "drtOn", "phsrOn", "chrOn", "dlyOn",
                                       "revOn", "shimmerOn", "doublerOn", "tremOn", "rdlOn", "tgOn", "pedalNamOn"})
                    setParam(apvts, id, 1);
        };
        applyParams();
        proc->setPlayConfigDetails(2, 2, cell.sr, cell.block);
        proc->prepareToPlay(cell.sr, cell.block);
        if (!namOff) {
            proc->loadNamFileAsync(2, o.nam, {}, 0, 0, "amp");
            waitFor([&] { const auto i = proc->getNamSlotInfo(2); return i.hasModel && i.filePath == path; });
            if (heavy) {
                proc->loadPedalNamFileAsync(o.nam, {}, 0, 0, {}, false);
                waitFor([&] { const auto i = proc->getPedalNamInfo(); return i.hasModel && i.filePath == path; });
            }
        }
        proc->performHousekeeping();
        applyParams(); // loader side effects must not override the cell's settings
        proc->prepareToPlay(cell.sr, cell.block);
        // Silent blocks with sleeps: pending model / IR swaps install before anything is timed.
        juce::AudioBuffer<float> silent(2, cell.block);
        for (int b = 0; b < 200; ++b) {
            silent.clear();
            proc->processBlock(silent, midi);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        cell.latency = proc->getLatencySamples();
        if (cell.latency <= 0) fail("Transpose HQ is not engaged (latency 0)");
    }

    void process(juce::AudioBuffer<float>& buffer) {
        proc->processBlock(buffer, midi);
    }
};

// ---- Timing --------------------------------------------------------------------------------------------------------
struct Stats {
    int blocks = 0;
    double p50 = 0, p95 = 0, p99 = 0, p995 = 0, max = 0, mean = 0, loadBefore = 0, loadAfter = 0, outRms = 0;
    long long allocs = 0;
    int over = 0; // timed callbacks longer than the block
};

double loadAverage() {
    double v[1] = {-1.0};
    return getloadavg(v, 1) == 1 ? v[0] : -1.0;
}

// Paced cells only: the scheduling class Core Audio gives its IO thread (period = one block, half of it as
// computation). No audio workgroup is joined. Back-to-back cells stay at the user-interactive QoS class: a thread
// that never sleeps would be demoted out of the real-time band.
bool setRealtime(double blockSec) {
#if defined(__APPLE__)
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    const auto ticks = [&](double sec) { return static_cast<uint32_t>(sec * 1.0e9 * tb.denom / tb.numer); };
    thread_time_constraint_policy_data_t policy{ticks(blockSec), ticks(0.5 * blockSec), ticks(blockSec), TRUE};
    return thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                             reinterpret_cast<thread_policy_t>(&policy),
                             THREAD_TIME_CONSTRAINT_POLICY_COUNT) == KERN_SUCCESS;
#else
    juce::ignoreUnused(blockSec);
    return false;
#endif
}

template <typename Fn>
Stats measure(const Cell& cell, const Options& o, const juce::AudioBuffer<float>& input, int warmSamples, Fn&& fn) {
    const int block = cell.block;
    const int warmBlocks = warmSamples / block;
    const int blocks = (input.getNumSamples() - warmSamples) / block;
    std::vector<double> pct(static_cast<size_t>(blocks), 0.0);
    juce::AudioBuffer<float> work(2, block);
    const double blockSec = static_cast<double>(block) / cell.sr;
    const auto period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(blockSec));
    double energy = 0.0;
    Stats st;
    st.blocks = blocks;
    if (o.paced && !setRealtime(blockSec)) fail("cannot set the real-time thread policy for --paced");

    juce::ScopedNoDenormals noDenormals;
    auto deadline = Clock::now();
    allocprobe::count = 0;
    for (int b = 0; b < warmBlocks + blocks; ++b) {
        if (b == warmBlocks) st.loadBefore = loadAverage();
        for (int c = 0; c < 2; ++c) work.copyFrom(c, 0, input, c, b * block, block);
        if (o.paced) {
            deadline = std::max(deadline + period, Clock::now());
            std::this_thread::sleep_until(deadline);
        }
        const bool timed = b >= warmBlocks;
        allocprobe::armed = timed;
        const auto t0 = Clock::now();
        fn(work);
        const auto t1 = Clock::now();
        allocprobe::armed = false;
        if (timed) {
            pct[static_cast<size_t>(b - warmBlocks)] = 100.0 * std::chrono::duration<double>(t1 - t0).count() / blockSec;
            const float r = work.getRMSLevel(0, 0, block);
            energy += double(r) * r;
        }
    }
    st.loadAfter = loadAverage();
    st.allocs = allocprobe::count;
    st.outRms = std::sqrt(energy / std::max(1, blocks));
    for (double v : pct) st.mean += v / blocks;
    std::sort(pct.begin(), pct.end());
    auto rank = [&](double q) { // nearest-rank percentile
        return pct[static_cast<size_t>(std::clamp(static_cast<int>(std::ceil(q * blocks)) - 1, 0, blocks - 1))];
    };
    st.p50 = rank(0.50);
    st.p95 = rank(0.95);
    st.p99 = rank(0.99);
    st.p995 = rank(0.995);
    st.over = static_cast<int>(pct.end() - std::upper_bound(pct.begin(), pct.end(), 100.0));
    st.max = pct.back();
    return st;
}

juce::String cpuName() {
#if defined(__APPLE__)
    char name[256] = {};
    size_t size = sizeof(name);
    if (sysctlbyname("machdep.cpu.brand_string", name, &size, nullptr, 0) == 0) return juce::String(name);
#endif
    return juce::SystemStats::getCpuModel();
}

const char* kHeader = "mode,variant,slots,conv,head,ir_ms,sr,block,paced,repeat,audio_s,blocks,p50,p95,p99,max,mean,"
                      "load_before,load_after,allocs,ir_check_err,latency,out_rms,qos,build,cpu,p995,over";

void report(const Cell& c, const Options& o, const Stats& s, const char* qos) {
    juce::String row;
    row << c.mode << ',' << c.variant << ',' << c.slots << ',' << c.conv << ',' << c.head << ',' << c.irMs << ','
        << c.sr << ',' << c.block << ',' << (o.paced ? 1 : 0) << ',' << o.repeat << ',' << juce::String(o.seconds, 2)
        << ',' << s.blocks << ',' << juce::String(s.p50, 4) << ',' << juce::String(s.p95, 4) << ','
        << juce::String(s.p99, 4) << ',' << juce::String(s.max, 4) << ',' << juce::String(s.mean, 4) << ','
        << juce::String(s.loadBefore, 2) << ',' << juce::String(s.loadAfter, 2) << ',' << juce::String(s.allocs) << ','
        << juce::String(c.irCheckError, 8) << ',' << c.latency << ',' << juce::String(s.outRms, 6) << ',' << (o.paced ? "time-constraint" : qos) << ','
        << BUZZRIG_BENCH_BUILD_TYPE << ',' << cpuName().replaceCharacter(',', ' ') << ',' << juce::String(s.p995, 4) << ','
        << s.over;
    std::cout << row << std::endl;
    if (o.out != juce::File()) {
        const bool fresh = !o.out.existsAsFile();
        o.out.getParentDirectory().createDirectory();
        if (!o.out.appendText((fresh ? juce::String(kHeader) + "\n" : juce::String()) + row + "\n", false, false, "\n"))
            fail("cannot write " + o.out.getFullPathName());
    }
}

std::vector<int> ints(const juce::String& s) {
    std::vector<int> v;
    for (const auto& t : juce::StringArray::fromTokens(s, ",", "")) v.push_back(t.getIntValue());
    return v;
}

Options parse(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const juce::String a(argv[i]);
        if (a == "--paced") { o.paced = true; continue; }
        if (a == "--ball") { o.ball = true; continue; } // slots: the IR ball of 11-ir-sphere, turned in every block
        if (a == "--no-nam") { o.noNam = true; continue; }
        if (i + 1 >= argc) fail("unknown argument or missing value: " + a);
        const juce::String v{juce::CharPointer_UTF8(argv[++i])};
        const auto file = [&] { return juce::File::getCurrentWorkingDirectory().getChildFile(v); };
        if (a == "--mode") o.mode = v;
        else if (a == "--n") o.slots = ints(v);
        else if (a == "--ir") o.irMs = ints(v);
        else if (a == "--sr") o.rates = ints(v);
        else if (a == "--block") o.blocks = ints(v);
        else if (a == "--variant") o.variants = juce::StringArray::fromTokens(v, ",", "");
        else if (a == "--seconds") o.seconds = v.getDoubleValue();
        else if (a == "--warmup") o.warmup = v.getDoubleValue();
        else if (a == "--repeat") o.repeat = v.getIntValue();
        else if (a == "--out") o.out = file();
        else if (a == "--nam") o.nam = file();
        else if (a == "--di") o.di = file();
        else fail("unknown argument: " + a);
    }
    if (o.seconds <= 0) fail("--seconds must be > 0");
    return o;
}

} // namespace

int main(int argc, char** argv) {
    const Options o = parse(argc, argv);
    const bool usesChain = o.mode == "chain" || o.mode == "combo";
    if (o.mode == "engine" && !o.di.existsAsFile()) fail("engine needs --di FILE.wav");
    if (!(usesChain || o.mode == "engine" || o.mode == "slots" || o.mode == "switch" || o.mode == "selftest"))
        fail("--mode slots|switch|chain|combo|engine|selftest");
    if (usesChain && (!o.di.existsAsFile() || (!o.noNam && !o.nam.existsAsFile())))
        fail("chain/combo need --di FILE.wav and --nam FILE.nam");

    juce::ScopedJuceInitialiser_GUI juceInit; // the processor needs a message manager; its loop is never dispatched
    const char* qos = "default";
#if defined(__APPLE__)
    if (pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) == 0) qos = "user-interactive";
#endif

    for (int sr : o.rates)
        for (int block : o.blocks) {
            const int warm = static_cast<int>(o.warmup * sr) / block * block;
            const int length = warm + static_cast<int>(std::ceil(o.seconds * sr / block)) * block;
            const auto input = usesChain || o.mode == "engine" ? loadDi(o.di, sr, length) : makeRiff(sr, length);
            Cell base;
            base.mode = o.mode;
            base.sr = sr;
            base.block = block;

            if (o.mode == "selftest") {
                for (int target : {1, 10, 50}) {
                    Cell cell = base;
                    cell.variant = "busy" + juce::String(target);
                    const auto wait = std::chrono::duration<double>(target * 0.01 * block / sr);
#if defined(__APPLE__)
                    mach_timebase_info_data_t tb;
                    mach_timebase_info(&tb);
                    const auto ticks = static_cast<uint64_t>(wait.count() * 1.0e9 * tb.denom / tb.numer);
                    auto busy = [ticks](juce::AudioBuffer<float>&) {
                        const auto end = mach_absolute_time() + ticks;
                        while (mach_absolute_time() < end) {}
                    };
#else
                    auto busy = [wait](juce::AudioBuffer<float>&) {
                        const auto end = std::chrono::high_resolution_clock::now() + wait;
                        while (std::chrono::high_resolution_clock::now() < end) {}
                    };
#endif
                    report(cell, o, measure(cell, o, input, warm, busy), qos);
                }
            } else if (o.mode == "engine") {
                auto stereo = input;
                for (int i = 0; i < length; ++i)
                    stereo.setSample(1, i, input.getSample(0, (i + sr) % length));
                for (const auto& variant : o.variants) {
                    Cell cell = base;
                    cell.variant = variant;
                    polypitch::EngineParams p;
                    p.semitones = -5.0f;
                    p.formantPreserve = 0.35f;
                    p.transientPreserve = 0.88f;
                    p.mode = variant.startsWith("tight") ? polypitch::QualityMode::Tight
                             : variant.startsWith("balanced") ? polypitch::QualityMode::Balanced
                                                               : polypitch::QualityMode::Ultra;
                    auto engine = std::make_unique<polypitch::PolyPitchEngine>();
                    engine->prepare(sr, 2, p.mode);
                    engine->setParams(p);
                    engine->reset();
                    cell.latency = engine->getLatencySamples();
                    report(cell, o, measure(cell, o, variant.endsWith("-stereo") ? stereo : input, warm, [&](auto& b) {
                               engine->process(b.getArrayOfReadPointers(), b.getArrayOfWritePointers(), 2,
                                               b.getNumSamples());
                           }), qos);
                }
            } else if (o.mode == "chain") {
                for (const auto& variant : o.variants) {
                    Cell cell = base;
                    cell.variant = variant;
                    Chain chain;
                    chain.prepare(cell, o);
                    report(cell, o, measure(cell, o, input, warm, [&](auto& b) { chain.process(b); }), qos);
                }
            } else {
                for (int irMs : o.irMs)
                    for (int n : o.mode == "switch" ? std::vector<int>{buzzrig::DualCabIR::kNumSlots} : o.slots) {
                        Cell cell = base;
                        cell.slots = n;
                        cell.conv = "uniform";
                        if (o.ball) cell.variant = "ball";
                        cell.irMs = irMs;
                        SlotBank bank;
                        bank.prepare(cell);
                        if (o.mode != "combo") {
                            int at = 0;
                            report(cell, o, measure(cell, o, input, warm, [&](auto& b) {
                                       if (o.mode == "switch")
                                           for (int i = 1; i < n; ++i)
                                               bank.params[static_cast<size_t>(i)].enabled = (at / (sr / 2)) % 2 == 0;
                                       at += block;
                                       if (o.ball) bank.cab.setBall({true, static_cast<float>(std::remainder(at * 180.0 / sr, 360.0)), 20.0f, 0.8f});
                                       bank.process(b);
                                   }), qos);
                            continue;
                        }
                        for (const auto& variant : o.variants) {
                            Cell comboCell = cell;
                            comboCell.variant = variant + "-nocab";
                            Chain chain;
                            chain.prepare(comboCell, o);
                            bank.cab.reset();
                            report(comboCell, o, measure(comboCell, o, input, warm, [&](auto& b) {
                                       chain.process(b);
                                       bank.process(b);
                                   }), qos);
                        }
                    }
            }
        }
    return 0;
}
