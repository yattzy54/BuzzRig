// 04-chug-idle.py prepends the shell test helpers from the pinned baseline.
// Only static Sub 0 or a single 0 -> 50 transition on a fresh instance.
#include <cstring>
bool skipZeroMixVoice = false;
using Core = buzzrig::ChugShaper;
using Buffer = juce::AudioBuffer<float>;
enum class Layer { core, satellite, rig };
enum class Mode { bypass, legacy, advanced, idle, sub50, warm, cold };
static constexpr const char* layers[] = {"core", "satellite", "rig"};
static constexpr const char* modes[] = {"bypass", "legacy", "advanced", "idle", "sub50", "warm", "cold"};

struct Result {
    Buffer out;
    int latency = 0;
};

static Result measure(const Buffer& input, double sr, int block, Layer layer, Mode mode, int rep) {
    skipZeroMixVoice = mode == Mode::idle || mode == Mode::cold;
    const bool legacy = mode == Mode::legacy;
    const bool switching = mode == Mode::warm || mode == Mode::cold;
    const int n = input.getNumSamples();
    Result result {Buffer(2, n)};
    for (int c = 0; c < 2; ++c) result.out.copyFrom(c, 0, input, 0, 0, n);
    Core core;
    Core::ModuleValues v;
    Card card;
    card.bypass = mode == Mode::bypass ? 1.f : 0.f;
    card.sub = mode == Mode::sub50 ? 50.f : 0.f;
    v.bypass = card.bypass != 0;
    v.subMixPct = card.sub;
    std::unique_ptr<BuzzRigProcessor> rig;
    std::unique_ptr<ChugSatelliteProcessor> sat;
    if (layer == Layer::rig) {
        rig = std::make_unique<BuzzRigProcessor>();
        prepare(*rig, sr, block);
        auto& a = rig->getAPVTS();
        allOff(a);
        setPlain(a, P::kChug, 50);
        applyCardBuzz(a, card);
        setPlain(a, P::kChugAdvEngine, legacy ? 0 : 1);
        rig->performHousekeeping();
        result.latency = rig->getLatencySamples();
    } else if (layer == Layer::satellite) {
        sat = std::make_unique<ChugSatelliteProcessor>();
        prepare(*sat, sr, block);
        applyCardSat(sat->getValueTreeState(), card);
        result.latency = sat->getLatencySamples();
    } else {
        core.prepare(sr, legacy ? Core::Topology::Legacy : Core::Topology::Advanced);
        result.latency = core.latencySamples();
    }
    std::vector<double> times;
    times.reserve(static_cast<size_t>(n / block + 1));
    juce::MidiBuffer midi;
    for (int pos = 0; pos < n; pos += block) {
        Buffer w(result.out.getArrayOfWritePointers(), 2, pos, std::min(n - pos, block));
        if (switching && pos == static_cast<int>(sr / 2)) {
            v.subMixPct = 50;
            if (sat) setPlain(sat->getValueTreeState(), "sub_mix", 50);
            if (rig) setPlain(rig->getAPVTS(), P::kChugAdvSubMix, 50);
        }
        std::chrono::steady_clock::time_point start;
        if (rep) start = std::chrono::steady_clock::now();
        if (rig) rig->processBlock(w, midi);
        else if (sat) sat->processBlock(w, midi);
        else if (legacy) core.process(w, 0.5f);
        else core.processModule(w, v);
        if (rep) times.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    }
    if (rig) rig->performHousekeeping();
    if ((rig && result.latency != rig->getLatencySamples()) || (sat && result.latency != sat->getLatencySamples()))
        throw std::runtime_error("PDC changed");
    if (rep > 0) {
        std::sort(times.begin(), times.end());
        const double budget = 1.e6 * block / sr;
        std::cout << rep << ',' << static_cast<int>(sr) << ',' << block << ',' << layers[int(layer)] << ','
                  << modes[int(mode)] << ',' << result.latency << ',' << times.size() << ',' << budget << ','
                  << times[(99 * (times.size() - 1)) / 100] << ',' << times.back() << ','
                  << times.end() - std::upper_bound(times.begin(), times.end(), budget) << std::endl;
    }
    return result;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::ScopedNoDenormals noDenormals;
    const bool verify = argc == 4 && std::string(argv[3]) == "--verify";
    if (argc != 3 && !verify) return 2; // mono A01 float WAV + block size (0 = switch only at 48 kHz)
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(juce::File(argv[1])));
    if (!reader || reader->numChannels != 1) return 2;
    const double sr = reader->sampleRate;
    const int block = std::stoi(argv[2]);
    if (block < 0 || (block == 0 && sr != 48000)) return 2;
    Buffer input(1, block ? static_cast<int>(reader->lengthInSamples) : 48000);
    if (!reader->read(&input, 0, input.getNumSamples(), block ? 0 : 914880, true, false)) return 2;
    std::cout << std::fixed << std::setprecision(3);
    for (int rep = verify ? 0 : 1; rep <= (verify ? 0 : block ? 3 : 1); ++rep) {
        for (auto layer : {Layer::core, Layer::satellite, Layer::rig}) {
            if (!block) {
                const auto zero = measure(input, sr, 64, layer, Mode::advanced, 0);
                const auto warm = measure(input, sr, 64, layer, Mode::warm, 0);
                const auto cold = measure(input, sr, 64, layer, Mode::cold, 0);
                if (maxAbsDiff(warm.out, 0, cold.out, 0, 24000) != 0 || warm.latency != cold.latency) return 3;
                for (int ms : {0, 5, 15, 50}) {
                    const int pos = 24000 + ms * 48;
                    const int count = 48 * (ms == 0 ? 5 : ms == 5 ? 10 : ms == 15 ? 35 : 50);
                    auto peak = [&](const Result& a, const Result& b) {
                        return toDb(maxAbsDiff(a.out, pos, b.out, pos, count));
                    };
                    std::cout << layers[int(layer)] << ',' << ms << ',' << peak(warm, zero) << ','
                              << peak(cold, zero) << ',' << peak(warm, cold) << std::endl;
                }
                continue;
            }
            if (!verify) measure(input, sr, block, layer, Mode::bypass, rep);
            if (!verify && layer != Layer::satellite) measure(input, sr, block, layer, Mode::legacy, rep);
            const auto stock = measure(input, sr, block, layer, Mode::advanced, rep);
            const auto idle = measure(input, sr, block, layer, Mode::idle, rep);
            if (stock.latency != idle.latency) return 3;
            for (int c = 0; c < 2; ++c)
                if (std::memcmp(stock.out.getReadPointer(c), idle.out.getReadPointer(c),
                                sizeof(float) * static_cast<size_t>(input.getNumSamples()))) return 4;
            if (verify)
                std::cout << layers[int(layer)] << ',' << static_cast<int>(sr) << ',' << block << ','
                          << stock.latency << ",bitwise PASS" << std::endl;
            else measure(input, sr, block, layer, Mode::sub50, rep);
        }
    }
    return g_fail ? 1 : 0;
}
