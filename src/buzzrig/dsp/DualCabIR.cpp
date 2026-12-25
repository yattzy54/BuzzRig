#include "DualCabIR.h"

#if __has_include("BuzzRigAssets.h") // only in targets that link BuzzRigAssets
 #include "BuzzRigAssets.h"
 #define BUZZRIG_CAB_MICS 1
#endif

#include <algorithm>
#include <cmath>
#include <complex>
#include <utility>

namespace buzzrig {

namespace {
constexpr double kPi = 3.14159265358979323846;

inline float dbToGain(float db) noexcept {
    return std::pow(10.0f, db * 0.05f);
}

void applyRamp(juce::AudioBuffer<float>& stereo, juce::LinearSmoothedValue<float>& gain, int count) noexcept {
    float* x[2] = {stereo.getWritePointer(0), stereo.getWritePointer(1)};
    for (int i = 0; i < count; ++i) {
        const float g = gain.getNextValue();
        x[0][i] *= g;
        x[1][i] *= g;
    }
}
} // namespace

// ============================================================================
// Biquad helpers
// ============================================================================

template <typename Sample>
void DualCabIR::BiquadOf<Sample>::setHPF(double sr, double freq, double q) {
    const double w0 = 2.0 * kPi * std::clamp(freq, 15.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double a0 = 1.0 + alpha;
    b0 = static_cast<Sample>(((1.0 + cw) * 0.5) / a0);
    b1 = static_cast<Sample>((-(1.0 + cw)) / a0);
    b2 = static_cast<Sample>(((1.0 + cw) * 0.5) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha) / a0);
}

template <typename Sample>
void DualCabIR::BiquadOf<Sample>::setLPF(double sr, double freq, double q) {
    const double w0 = 2.0 * kPi * std::clamp(freq, 200.0, sr * 0.48) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double a0 = 1.0 + alpha;
    b0 = static_cast<Sample>(((1.0 - cw) * 0.5) / a0);
    b1 = static_cast<Sample>((1.0 - cw) / a0);
    b2 = static_cast<Sample>(((1.0 - cw) * 0.5) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha) / a0);
}

template <typename Sample>
void DualCabIR::BiquadOf<Sample>::setLowShelf(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double sA = 2.0 * std::sqrt(A) * alpha;
    const double a0 = (A + 1.0) + (A - 1.0) * cw + sA;
    b0 = static_cast<Sample>((A * ((A + 1.0) - (A - 1.0) * cw + sA)) / a0);
    b1 = static_cast<Sample>((2.0 * A * ((A - 1.0) - (A + 1.0) * cw)) / a0);
    b2 = static_cast<Sample>((A * ((A + 1.0) - (A - 1.0) * cw - sA)) / a0);
    a1 = static_cast<Sample>((-2.0 * ((A - 1.0) + (A + 1.0) * cw)) / a0);
    a2 = static_cast<Sample>(((A + 1.0) + (A - 1.0) * cw - sA) / a0);
}

template <typename Sample>
void DualCabIR::BiquadOf<Sample>::setHighShelf(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 200.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double sA = 2.0 * std::sqrt(A) * alpha;
    const double a0 = (A + 1.0) - (A - 1.0) * cw + sA;
    b0 = static_cast<Sample>((A * ((A + 1.0) + (A - 1.0) * cw + sA)) / a0);
    b1 = static_cast<Sample>((-2.0 * A * ((A - 1.0) + (A + 1.0) * cw)) / a0);
    b2 = static_cast<Sample>((A * ((A + 1.0) + (A - 1.0) * cw - sA)) / a0);
    a1 = static_cast<Sample>((2.0 * ((A - 1.0) - (A + 1.0) * cw)) / a0);
    a2 = static_cast<Sample>(((A + 1.0) - (A - 1.0) * cw - sA) / a0);
}

template <typename Sample>
void DualCabIR::BiquadOf<Sample>::setPeak(double sr, double freq, double q, double gainDb) {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * std::max(0.2, q));
    const double a0 = 1.0 + alpha / A;
    b0 = static_cast<Sample>((1.0 + alpha * A) / a0);
    b1 = static_cast<Sample>((-2.0 * cw) / a0);
    b2 = static_cast<Sample>((1.0 - alpha * A) / a0);
    a1 = static_cast<Sample>((-2.0 * cw) / a0);
    a2 = static_cast<Sample>((1.0 - alpha / A) / a0);
}

DualCabIR::MicLaw DualCabIR::micLawOf(int voicing) noexcept {
    if (voicing == kComputed)
        return {};
    if (voicing == kOwnFile)
        return {0.0f, 1.0f, 0.0f};
    return {0.0f, 0.0f, 1.0f};
}

// ============================================================================
// Built-in Studio Cabinet IR Synthesis
// ============================================================================

juce::String DualCabIR::getBuiltinName(int idx) {
    switch (std::clamp(idx, 0, kNumBuiltinPresets - 1)) {
        case 0: return "Built-in: Clean 2x12 Open (Dynamic 57)";
        case 1: return "Built-in: 4x12 Modern (Dynamic 57 + 421)";
        case 2: return "Built-in: 4x12 Oversized";
        case 4: return "Built-in: 4x12 Closed (Dynamic Classic)";
        case 5: return "Built-in: 4x12 Closed (Dynamic Bright)";
        case 6: return "Built-in: 4x12 Closed (Dynamic Full)";
        case 7: return "Built-in: 4x12 Closed (Dynamic Even)";
        case 8: return "Built-in: 4x12 Closed (Condenser Smooth)";
        case 9: return "Built-in: 4x12 Closed (Ribbon Dark)";
        default: return "Built-in: BUZZ 4x12 (load a .wav IR)";
    }
}

namespace {
// Power behind an IR of a noise that falls like a guitar, 6 dB per octave from 80 Hz to 5 kHz (relative; comparable
// between sample rates).
double guitarBandPower(const juce::AudioBuffer<float>& ir, double sampleRate) {
    double sum = 0.0;
    for (int c = 0; c < ir.getNumChannels(); ++c) {
        const float* h = ir.getReadPointer(c);
        for (int k = 0; k < 72; ++k) { // 12 to the octave, each as wide as its frequency
            const double octaves = k / 12.0;
            const auto step = std::polar(1.0, -2.0 * kPi * 80.0 * std::exp2(octaves) / sampleRate);
            std::complex<double> response = 0.0;
            for (int i = ir.getNumSamples(); --i >= 0;)
                response = response * step + static_cast<double>(h[i]);
            sum += std::norm(response) * std::exp2(-octaves);
        }
    }
    return sum;
}

double energyOf(const juce::AudioBuffer<float>& ir) {
    double sum = 0.0;
    for (int i = 0; i < ir.getNumSamples(); ++i)
        sum += static_cast<double>(ir.getSample(0, i)) * static_cast<double>(ir.getSample(0, i));
    return sum;
}

// By ear a microphone is to be as loud as the mean of the computed cabinets (R102). Equal energy leaves the warm ones louder, more
// so on CLEAN than on a driven amp: each trim is the middle between the amps, measured on seven DI (11-cab-mics, and again
// with the grid at the default knobs, 11-cab-positions).
constexpr std::array<double, DualCabIR::kNumBuiltinPresets - DualCabIR::kNumComputedPresets> kMicrophoneTrimDb{-1.1, -0.6, -0.7, -1.6, -2.4, -3.0};

// The computed cabinets arrive as late as the microphone cabinets do: without it their mono sum lost up to 17 dB around
// 6.5 kHz (11-cab-phase). In the order of the presets, so that they also fit each other better.
constexpr std::array<double, DualCabIR::kNumComputedPresets> kComputedDelayMs{0.060, 0.077, 0.050, 0.060};

double builtinTarget() { return 0.38 * std::pow(10.0, static_cast<double>(DualCabIR::kBuiltinLevelTrimDb) / 20.0); }

// The microphone cabinets in the order of getBuiltinName(), as exported at 96 kHz: down from there the engine changes the
// response least. place, cm: a node of MicGrid.
std::unique_ptr<juce::AudioFormatReader> microphoneFile([[maybe_unused]] int index, [[maybe_unused]] int place = MicGrid::kReferencePlace,
                                                        [[maybe_unused]] int cm = MicGrid::kReferenceCm) {
#ifdef BUZZRIG_CAB_MICS
    static constexpr const char* kMics[] = {"SM57", "e906", "MD421", "RE20", "U87", "RIBB"};
    static_assert(std::size(kMics) == DualCabIR::kNumBuiltinPresets - DualCabIR::kNumComputedPresets);
    const auto name = juce::String(kMics[index]) + "x" + juce::String(juce::roundToInt(100.0f * MicGrid::kPlaces[static_cast<size_t>(place)]))
                    + "d" + juce::String(juce::roundToInt(MicGrid::kCm[static_cast<size_t>(cm)])) + "_wav";
    int size = 0;
    const char* data = buzzrig_assets::getNamedResource(name.toRawUTF8(), size);
    if (data == nullptr)
        return {};
    return std::unique_ptr<juce::AudioFormatReader>(juce::WavAudioFormat().createReaderFor(
        new juce::MemoryInputStream(data, static_cast<size_t>(size), false), true));
#else
    return {};
#endif
}

// The first channel of ir at another rate, as juce::dsp::Convolution brings a file to the host rate; silence after its end.
void resampleInto(std::vector<float>& out, juce::AudioBuffer<float>& ir, double from, double to) {
    if (juce::exactlyEqual(from, to)) {
        std::copy_n(ir.getReadPointer(0), std::min(ir.getNumSamples(), static_cast<int>(out.size())), out.begin());
        return;
    }
    juce::MemoryAudioSource source(ir, false);
    juce::ResamplingAudioSource resampled(&source, false, ir.getNumChannels());
    resampled.setResamplingRatio(from / to);
    resampled.prepareToPlay(static_cast<int>(out.size()), from);
    juce::AudioBuffer<float> made(ir.getNumChannels(), static_cast<int>(out.size()));
    resampled.getNextAudioBlock({&made, 0, made.getNumSamples()});
    std::copy_n(made.getReadPointer(0), out.size(), out.begin());
}

// Moves the nodes of a MicGrid onto its reference and gives them its power from 80 Hz to 5 kHz, every octave alike: a
// driven amp fills them about evenly, and with the 6 dB per octave of guitarBandPower() the knobs would move its
// loudness twice as much (11-cab-positions). How far a node is behind, to a fraction of a sample: from the cross-correlation, 150 Hz to 6 kHz.
class NodeFitter {
public:
    NodeFitter(const std::vector<float>& reference, double sampleRate)
        : size_(2 * juce::nextPowerOfTwo(static_cast<int>(reference.size()))), rate_(sampleRate),
          fft_(juce::roundToInt(std::log2(size_))), r_(static_cast<size_t>(2 * size_), 0.0f) {
        std::copy(reference.begin(), reference.end(), r_.begin());
        fft_.performRealOnlyForwardTransform(r_.data(), true);
        power_ = bandPower(r_);
    }

    void fit(std::vector<float>& h) const {
        std::vector<float> x(r_.size(), 0.0f), c(r_.size(), 0.0f);
        std::copy(h.begin(), h.end(), x.begin());
        fft_.performRealOnlyForwardTransform(x.data(), true);
        const int first = static_cast<int>(std::ceil(150.0 * size_ / rate_)), last = static_cast<int>(6000.0 * size_ / rate_);
        for (int k = first; k <= last; ++k) {
            const auto i = static_cast<size_t>(2 * k);
            c[i] = x[i] * r_[i] + x[i + 1] * r_[i + 1];
            c[i + 1] = x[i + 1] * r_[i] - x[i] * r_[i + 1];
        }
        fft_.performRealOnlyInverseTransform(c.data());
        const int top = static_cast<int>(std::max_element(c.begin(), c.begin() + size_) - c.begin());
        const double a = c[static_cast<size_t>((top + size_ - 1) % size_)], b = c[static_cast<size_t>(top)], d = c[static_cast<size_t>((top + 1) % size_)];
        const double curve = a - 2.0 * b + d;
        double lag = top + (curve < 0.0 ? 0.5 * (a - d) / curve : 0.0);
        if (lag > size_ / 2)
            lag -= size_;

        const double own = bandPower(x);
        const double gain = own > 0.0 ? std::sqrt(power_ / own) : 1.0;
        const auto step = std::polar(1.0, 2.0 * kPi * lag / size_);
        std::complex<double> turn = gain;
        for (int k = 0; k <= size_ / 2; ++k, turn *= step) {
            const auto i = static_cast<size_t>(2 * k);
            const auto turned = std::complex<double>(x[i], x[i + 1]) * turn;
            x[i] = static_cast<float>(turned.real());
            x[i + 1] = k == 0 || k == size_ / 2 ? 0.0f : static_cast<float>(turned.imag());
        }
        fft_.performRealOnlyInverseTransform(x.data());
        std::copy_n(x.begin(), h.size(), h.begin());
    }

private:
    double bandPower(const std::vector<float>& spectrum) const {
        const int first = static_cast<int>(std::ceil(80.0 * size_ / rate_)), last = static_cast<int>(5000.0 * size_ / rate_);
        double sum = 0.0;
        for (int k = first; k <= last; ++k) {
            const double re = spectrum[static_cast<size_t>(2 * k)], im = spectrum[static_cast<size_t>(2 * k + 1)];
            sum += (re * re + im * im) / k;
        }
        return sum;
    }

    const int size_;
    const double rate_;
    juce::dsp::FFT fft_;
    std::vector<float> r_; // spectrum of the reference
    double power_ = 0.0;
};
} // namespace

juce::AudioBuffer<float> DualCabIR::synthesizeCabinetIR(int presetIndex, double sampleRate, CleanLaw cleanLaw, LevelLaw levelLaw) {
    // Match reference IR decay duration (~21 ms)
    const int irLen = std::max(512, static_cast<int>(std::lround(sampleRate * 0.021)));
    juce::AudioBuffer<float> ir(1, irLen);
    ir.clear();

    // Unit impulse + subtle realistic early reflections from cabinet grille / studio floor
    ir.setSample(0, 0, 1.0f);
    const int d1 = std::clamp(static_cast<int>(sampleRate * 0.00042), 4, irLen - 1);
    const int d2 = std::clamp(static_cast<int>(sampleRate * 0.00115), 8, irLen - 1);
    const int d3 = std::clamp(static_cast<int>(sampleRate * 0.00260), 16, irLen - 1);
    const int d4 = std::clamp(static_cast<int>(sampleRate * 0.00490), 24, irLen - 1);
    ir.setSample(0, d1, -0.22f);
    ir.setSample(0, d2,  0.14f);
    ir.setSample(0, d3, -0.07f);
    ir.setSample(0, d4,  0.035f);

    // Diffuse cabinet tail: deterministic noise (tau 8 ms, from 0.3 ms, 4th-order HPF 300 Hz so it adds no low-end
    // ringing), shaped by the same cab filters below. Keeps the response above -60 dB re. peak up to the ~21 ms
    // truncation for every Mic Position / Distance, as the reference cabs do (a hard-truncated ~21 ms FIR whose tail
    // sits at -40..-50 dB at 20 ms). Level scaled by sqrt(48k/sr): same in-band tail density at any sample rate.
    {
        float* x = ir.getWritePointer(0);
        const double tailAmp = 0.01 * std::sqrt(48000.0 / sampleRate) * std::sqrt(3.0);
        const double tauSamples = sampleRate * 0.008;
        const int tailStart = static_cast<int>(std::ceil(sampleRate * 0.0003));
        IrBiquad nh1, nh2;
        nh1.setHPF(sampleRate, 300.0, 0.707);
        nh2.setHPF(sampleRate, 300.0, 0.707);
        juce::uint32 rng = 0x9E3779B9u + static_cast<juce::uint32>(presetIndex) * 7919u;
        for (int i = 0; i < irLen; ++i) {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            double v = 0.0;
            if (i >= tailStart) {
                const double u = static_cast<double>(rng >> 8) * (1.0 / 16777216.0) * 2.0 - 1.0;
                v = tailAmp * u * std::exp(-static_cast<double>(i) / tauSamples);
            }
            x[i] += nh2.process(nh1.process(static_cast<float>(v)));
        }
    }

    // Filter cascade modeling realistic 12" guitar speaker + closed/open cab acoustics:
    //  - 4th-order HPF (box cutoff)
    //  - Low resonance thump peak (95-115 Hz)
    //  - Mid-scoop / woody cab dip (380-520 Hz)
    //  - British-style upper-mid bite (2.1-3.1 kHz)
    //  - Cone breakup notch (4.2-4.8 kHz)
    //  - 4th-order LPF (paper cone roll-off 5.2-6.8 kHz)
    IrBiquad hpf1, hpf2, lpf1, lpf2, lowRes, midDip, bitePeak, notch1, airCut;

    if (presetIndex == 0 && cleanLaw == CleanLaw::fit) {
        // Clean 2x12 for new projects (v3 11-cln-cab): within 0.3 dB (80 Hz-6.3 kHz) of the variant that won the blind
        // test, without its +10.6 dB bite against two low LPFs. bitePeak is not used.
        hpf1.setHPF(sampleRate, 72.0, 0.72);
        hpf2.setHPF(sampleRate, 72.0, 0.72);
        lowRes.setPeak(sampleRate, 118.0, 1.8, 3.2);
        midDip.setPeak(sampleRate, 1040.0, 1.06, -7.7);
        notch1.setPeak(sampleRate, 3510.0, 3.85, -9.5);
        airCut.setHighShelf(sampleRate, 8800.0, 0.8, -15.0);
        lpf1.setLPF(sampleRate, 4850.0, 1.25);
        lpf2.setLPF(sampleRate, 4850.0, 1.25);
    } else if (presetIndex == 0) {
        // Clean 2x12 Open Back: airy, smooth mids, sparkling top
        hpf1.setHPF(sampleRate, 72.0, 0.72);
        hpf2.setHPF(sampleRate, 72.0, 0.72);
        lowRes.setPeak(sampleRate, 118.0, 1.8, 3.2);
        midDip.setPeak(sampleRate, 460.0, 1.2, -3.5);
        bitePeak.setPeak(sampleRate, 2400.0, 1.5, 3.8);
        notch1.setPeak(sampleRate, 4300.0, 3.0, -5.0);
        airCut.setHighShelf(sampleRate, 5600.0, 0.8, -6.0);
        lpf1.setLPF(sampleRate, 6800.0, 0.75);
        lpf2.setLPF(sampleRate, 7400.0, 0.70);
    } else if (presetIndex == 1) {
        // Rust 4x12 Modern. Fitted 20.12 to reference RST Dynamic 57 (S1, pos 0.3; fixes/pedal-rust-cab.md): was
        // -4...-7 dB at 40-63 Hz, -2...-6 dB at 160-400 Hz, +4...+7 dB at 0.8-2.5 kHz, -4...-7 dB at 4-8 kHz;
        // now within +-1.5 dB (1.6 kHz +2) from 50 Hz to 8 kHz.
        hpf1.setHPF(sampleRate, 74.0, 0.81);
        hpf2.setHPF(sampleRate, 77.0, 0.67);
        lowRes.setPeak(sampleRate, 112.0, 2.3, 3.6);
        midDip.setPeak(sampleRate, 985.0, 0.96, -8.8);
        bitePeak.setPeak(sampleRate, 3490.0, 2.05, 7.3);
        notch1.setPeak(sampleRate, 3160.0, 3.57, -7.3);
        airCut.setHighShelf(sampleRate, 5160.0, 0.78, -8.5);
        lpf1.setLPF(sampleRate, 6070.0, 0.83);
        lpf2.setLPF(sampleRate, 6260.0, 0.66);
    } else if (presetIndex == 3) {
        // BuzzOuter 4x12 Custom fallback: tight alt-metal punch, aggressive 2.55 kHz bark
        hpf1.setHPF(sampleRate, 88.0, 0.88);
        hpf2.setHPF(sampleRate, 82.0, 0.72);
        lowRes.setPeak(sampleRate, 114.0, 2.2, 5.0);
        midDip.setPeak(sampleRate, 420.0, 1.2, -4.8);
        bitePeak.setPeak(sampleRate, 2550.0, 1.8, 6.5);
        notch1.setPeak(sampleRate, 4350.0, 3.2, -8.0);
        airCut.setHighShelf(sampleRate, 5400.0, 0.8, -8.5);
        lpf1.setLPF(sampleRate, 5900.0, 0.85);
        lpf2.setLPF(sampleRate, 6300.0, 0.70);
    } else {
        // Hot 4x12 Oversized (BuzzRig Modern Metal): tight sub thump, surgical mid bite, zero fizz
        hpf1.setHPF(sampleRate, 86.0, 0.90);
        hpf2.setHPF(sampleRate, 78.0, 0.70);
        lowRes.setPeak(sampleRate, 102.0, 2.4, 5.8);
        midDip.setPeak(sampleRate, 360.0, 1.25, -6.2);
        bitePeak.setPeak(sampleRate, 2850.0, 1.9, 6.8);
        notch1.setPeak(sampleRate, 4450.0, 3.8, -9.0);
        airCut.setHighShelf(sampleRate, 4900.0, 0.8, -11.0);
        lpf1.setLPF(sampleRate, 5350.0, 0.90);
        lpf2.setLPF(sampleRate, 5800.0, 0.70);
    }

    // A delay of whole samples and a first-order all-pass for the rest (0.5..1.5 samples): the magnitude response stays.
    const double delay = sampleRate * 0.001 * kComputedDelayMs[static_cast<size_t>(std::clamp(presetIndex, 0, kNumComputedPresets - 1))];
    const int wholeDelay = std::max(0, static_cast<int>(delay - 0.5));
    const double allPass = (1.0 - (delay - wholeDelay)) / (1.0 + (delay - wholeDelay));
    std::vector<float> line(static_cast<size_t>(wholeDelay + 1), 0.0f); // a ring of the last wholeDelay + 1 samples
    double lastIn = 0.0, lastOut = 0.0;

    float* data = ir.getWritePointer(0);
    const int fadeLen = std::max(16, static_cast<int>(std::lround(sampleRate * (128.0 / 48000.0))));
    for (int i = 0; i < irLen; ++i) {
        float x = data[i];
        x = hpf1.process(x);
        x = hpf2.process(x);
        x = lowRes.process(x);
        x = midDip.process(x);
        x = bitePeak.process(x);
        x = notch1.process(x);
        x = airCut.process(x);
        x = lpf1.process(x);
        x = lpf2.process(x);
        line[static_cast<size_t>(i) % line.size()] = x;
        const double in = line[static_cast<size_t>(i + 1) % line.size()]; // wholeDelay samples ago
        lastOut = allPass * (in - lastOut) + lastIn;
        lastIn = in;
        x = static_cast<float>(lastOut);
        // Short (2.7 ms) raised-cosine fade at the end: near-hard truncation like the reference FIR cabs
        if (i > irLen - 1 - fadeLen) {
            const double t = static_cast<double>(irLen - 1 - i) / static_cast<double>(fadeLen);
            x *= static_cast<float>(0.5 - 0.5 * std::cos(kPi * t));
        }
        data[i] = x;
    }

    // Remove the DC and first-moment residue left by truncating the filter cascade (projection onto a Hann bump
    // and a Hann-weighted ramp). Otherwise the post HPF (Cab HPF / mic EQ) rings for 5-10 ms after the IR ends,
    // stretching the -60 dB length to ~28 ms at dark positions. Changes only < 70 Hz (below the cab's own HPF).
    {
        const double n = static_cast<double>(irLen);
        double m00 = 0.0, m01 = 0.0, m10 = 0.0, m11 = 0.0, r0 = 0.0, r1 = 0.0;
        for (int i = 0; i < irLen; ++i) {
            const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / (n - 1.0));
            const double u = (static_cast<double>(i) - 0.5 * n) / n;
            m00 += w;         m01 += w * u;
            m10 += w * u;     m11 += w * u * u;
            r0 += data[i];    r1 += u * data[i];
        }
        const double det = m00 * m11 - m01 * m10;
        if (std::abs(det) > 1e-12) {
            const double c0 = (r0 * m11 - m01 * r1) / det;
            const double c1 = (m00 * r1 - m10 * r0) / det;
            for (int i = 0; i < irLen; ++i) {
                const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / (n - 1.0));
                const double u = (static_cast<double>(i) - 0.5 * n) / n;
                data[i] -= static_cast<float>(c0 * w + c1 * w * u);
            }
        }
    }

    double energy = 0.0;
    for (int i = 0; i < irLen; ++i)
        energy += static_cast<double>(data[i]) * static_cast<double>(data[i]);

    // Normalize RMS energy for consistent cab loudness
    double target = builtinTarget();
    if (presetIndex == 0 && cleanLaw == CleanLaw::fit)
        target *= std::pow(10.0, -0.2 / 20.0); // the clean chain stays within 1 LU of the old cabinet (DI A03, B02)
    double gain = (energy > 1e-9) ? target / std::sqrt(energy) : 1.0;
    // The energy says how loud an IR is at one rate only: that of the same response falls as the rate grows. So the gain in
    // the guitar band decides. sqrt(48000 / rate) alone left Clean up to 0.37 LU too loud: the diffuse tail differs with the rate.
    if (levelLaw == LevelLaw::rate && levelLawMatters(sampleRate)) {
        const double band = guitarBandPower(ir, sampleRate);
        if (band > 0.0)
            gain = std::sqrt(guitarBandPower(synthesizeCabinetIR(presetIndex, 48000.0, cleanLaw, levelLaw), 48000.0) / band);
    }
    const float norm = static_cast<float>(gain);
    for (int i = 0; i < irLen; ++i)
        data[i] *= norm;

    return ir;
}

// ============================================================================
// DualCabIR
// ============================================================================

struct DualCabIR::IrRequest {
    // Written once by requestCustomIR(), then read-only.
    int cabIndex = 0;
    juce::File file;
    juce::String displayName;
    int toneId = 0;
    int modelId = 0;
    juce::uint64 seq = 0;
    bool restored = false; // announced, see requestCustomIR()
    // Guarded by the cab's loadMutex.
    bool done = false;
    bool superseded = false;
    juce::String error;
};

DualCabIR::DualCabIR() {
    cabs_[0].info.builtinPreset = 2; // Default Cab A: Hot 4x12 Oversized
    cabs_[0].info.displayName = getBuiltinName(2);
    cabs_[1].info.builtinPreset = 1; // Default Cab B: Rust 4x12 Modern
    cabs_[1].info.displayName = getBuiltinName(1);
    for (int i = 0; i < kNumSlots; ++i) {
        cabs_[static_cast<size_t>(i)].hasIr = !isOptional(i);
        cabs_[static_cast<size_t>(i)].info.isEmpty = isOptional(i);
    }
}

juce::String DualCabIR::getSlotName(int cabIndex) {
    return juce::String::charToString(static_cast<juce::juce_wchar>('A' + std::clamp(cabIndex, 0, kNumSlots - 1)));
}

DualCabIR::~DualCabIR() {
    for (auto& cab : cabs_) {
        destroy(cab.incoming.exchange(nullptr));
        destroy(cab.active.release());
        destroy(cab.fading.release());
    }
    collectGarbage();
}

void DualCabIR::prepare(double sampleRate, int maxBlockSize) {
    // Held throughout: no loader thread may publish a convolution (or read sampleRate_) while we re-prepare.
    // Nothing else holds two of them, so any order will do.
    std::array<std::unique_lock<std::mutex>, kNumSlots> loadLocks;
    for (size_t i = 0; i < loadLocks.size(); ++i)
        loadLocks[i] = std::unique_lock<std::mutex>(cabs_[i].loadMutex);

    sampleRate_ = std::max(8000.0, sampleRate);
    maxBlockSize_ = std::max(64, maxBlockSize);
    paramSmoothCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate_ * 0.015));
    filterGlideCoef_ = 1.0f - std::exp(-static_cast<float>(kFilterUpdateInterval) / static_cast<float>(sampleRate_ * 0.015));

    fadeScratch_.setSize(2, maxBlockSize_, false, true, true);
    slotScratch_.setSize(2, maxBlockSize_, false, true, true);
    sum_.setSize(2, maxBlockSize_, false, true, true);
    dynamics_.prepare(sampleRate_, maxBlockSize_);
    dryGain_.reset(sampleRate_, kSwitchFadeSeconds);
    snap_ = true;

    // Delay line for up to 25 ms phase alignment (power-of-2 ring buffer)
    int needed = static_cast<int>(std::ceil(sampleRate_ * 0.025)) + 16;
    int ringSize = 1;
    while (ringSize < needed) ringSize <<= 1;

    // Until the convolutions below are built, a load only records its IR.
    prepared_ = false;

    for (auto& cab : cabs_) {
        // process() is not running: the convolution goes straight in, without a fade.
        loadActiveLocked(cab);
        destroy(cab.incoming.exchange(nullptr));
        destroy(cab.fading.release());
        destroy(cab.active.release());
        if (cab.source.fromFile)
            cab.source.levelLaw = levelLaw_.load(); // it may be an IR read before the law changed, its file gone since
        if (cab.hasIr)
            cab.active = build(cab.source, maxBlockSize_);
        cab.fade.reset(sampleRate_, 0.05);
        cab.inGain.reset(sampleRate_, kSwitchFadeSeconds);
        cab.outGain.reset(sampleRate_, kSwitchFadeSeconds);
        cab.running = false;
        cab.delayMask = ringSize - 1;
        cab.delayWritePos = 0;
        for (auto& line : cab.delayLine)
            line.resize(static_cast<size_t>(ringSize));
        clearSignal(cab);
        cab.coeffsValid = false;
    }
    collectGarbage();
    forget_ = false;
    prepared_ = true;
}

// The newest queued pick that can be read; otherwise the current choice again, for the new sample rate.
void DualCabIR::loadActiveLocked(CabUnit& cab) {
    while (!cab.pending.empty()) {
        const auto request = cab.pending.back();
        IrData data;
        auto error = readIr(request->file, data);
        bool overtaken = false; // a newer pick is already in: fall through and reload that one
        if (applyRequestLocked(request, std::move(data), std::move(error), &overtaken).isEmpty() && !overtaken) {
            for (auto& older : cab.pending)
                older->done = older->superseded = true;
            cab.pending.clear();
            return;
        }
    }

    CabSlotInfo info;
    {
        std::lock_guard<std::mutex> lock(cab.infoMutex);
        info = cab.info;
    }
    if (info.isCustomIr && info.filePath.isNotEmpty() && juce::File(info.filePath).existsAsFile()) {
        IrData data;
        if (readIr(juce::File(info.filePath), data).isEmpty()) {
            publishLocked(cab, std::move(data)); // unreadable: the IR read before stays
            std::lock_guard<std::mutex> lock(cab.infoMutex);
            cab.info.isEmpty = false; // a file missing until now
            cab.info.error.clear();
        }
    } else if (info.isEmpty || (info.isCustomIr && isOptional(static_cast<int>(&cab - cabs_.data())))) {
        // C..F: nothing to play, or a file deleted since: the IR read before stays
    } else {
        loadBuiltinLocked(cab, info.builtinPreset);
        publishLocked(cab, builtinCabinet(info.builtinPreset)); // at the new rate
    }
}

void DualCabIR::reset() {
    // Convolution::reset() pushes into the shared queue.
    const juce::SpinLock::ScopedLockType queueLock(queueLock_);
    forget_.store(false, std::memory_order_relaxed);
    clearAllLocked();
}

// No allocation and no lock of its own: also for the audio thread.
void DualCabIR::clearAllLocked() noexcept {
    dynamics_.reset();
    for (auto& cab : cabs_) {
        if (cab.fading != nullptr) {
            cab.fade.setCurrentAndTargetValue(0.0f);
            retireFading(cab);
        }
        if (cab.active != nullptr && cab.active->grid != nullptr)
            cab.active->grid->reset();
        else if (cab.active != nullptr)
            cab.active->fixed->reset(); // pushes into the shared queue: the caller holds queueLock_
        clearSignal(cab);
        cab.running = false;
        cab.flushLeft = 0;
    }
    snap_ = true;
}

// Everything of a slot but its convolution, as before the first block. No allocation: also for the audio thread.
void DualCabIR::clearSignal(CabUnit& cab) noexcept {
    for (size_t c = 0; c < 2; ++c) {
        std::fill(cab.delayLine[c].begin(), cab.delayLine[c].end(), 0.0f);
        cab.hpf[c].reset();
        cab.lpf[c].reset();
        cab.micAxisShelf[c].reset();
        cab.micConeDip[c].reset();
        cab.micProxShelf[c].reset();
    }
    cab.delayWritePos = 0;
    cab.smoothInit = false;
    cab.filterGlideInit = false;
}

juce::String DualCabIR::readIr(const juce::File& irFile, IrData& out) {
    if (!irFile.existsAsFile())
        return "IR file does not exist: " + irFile.getFullPathName();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(irFile));
    if (!reader || !readIr(*reader, out))
        return "Unsupported or corrupt IR audio file.";
    return {};
}

bool DualCabIR::readIr(juce::AudioFormatReader& reader, IrData& out) {
    if (reader.lengthInSamples <= 0)
        return false;
    const int maxSamples = static_cast<int>(std::min<juce::int64>(reader.lengthInSamples, 65536));
    const int numCh = std::clamp(static_cast<int>(reader.numChannels), 1, 2);
    out.buffer.setSize(numCh, maxSamples);
    reader.read(&out.buffer, 0, maxSamples, 0, true, numCh > 1);
    out.sampleRate = reader.sampleRate;
    out.fromFile = true;
    out.voicing = kOwnFile;
    return true;
}

DualCabIR::IrData DualCabIR::builtinIr(int builtinPresetIndex) {
    const auto clean = cleanLaw_.load();
    const auto level = levelLaw_.load();
    if (builtinPresetIndex >= kNumComputedPresets) {
        IrData file;
        if (const auto reader = microphoneFile(builtinPresetIndex - kNumComputedPresets); reader != nullptr && readIr(*reader, file))
            return {microphoneIr(file, sampleRate_, kMicrophoneTrimDb[static_cast<size_t>(builtinPresetIndex - kNumComputedPresets)]), sampleRate_, false, clean, level, builtinPresetIndex - kNumComputedPresets};
        builtinPresetIndex = kNumComputedPresets - 1;
    }
    return {synthesizeCabinetIR(builtinPresetIndex, sampleRate_, clean, level), sampleRate_, false, clean, level};
}

DualCabIR::IrData DualCabIR::builtinCabinet(int builtinPresetIndex) {
    auto ir = builtinIr(builtinPresetIndex);
    ir.cabinet = cabinetOf(builtinPresetIndex);
    return ir;
}

// Trimmed and brought to the rate like any other IR file, then given the energy of the computed ones and the trim, both at
// 48 kHz. At the other rates it is as loud as there.
juce::AudioBuffer<float> DualCabIR::microphoneIr(const IrData& file, double sampleRate, double trimDb) {
    constexpr int kBlock = 1024;
    auto ir = readOut(convolve(file, sampleRate, kBlock), 1, kBlock);
    const double gain = juce::exactlyEqual(sampleRate, 48000.0)
        ? builtinTarget() * std::pow(10.0, trimDb / 20.0) / std::sqrt(energyOf(ir))
        : std::sqrt(guitarBandPower(microphoneIr(file, 48000.0, trimDb), 48000.0) / guitarBandPower(ir, sampleRate));
    ir.applyGain(static_cast<float>(gain));
    return ir;
}

// Every node brought to the rate, moved onto the reference in time and given its power in the guitar band: Position and
// Distance change the colour of a cabinet, neither its loudness nor its delay. The reference node is the IR as it was.
std::shared_ptr<const MicGrid> DualCabIR::micGrid(int mic, const juce::AudioBuffer<float>& reference) {
    std::lock_guard<std::mutex> lock(gridMutex_);
    if (!juce::exactlyEqual(gridRate_, sampleRate_)) {
        grids_ = {};
        gridRate_ = sampleRate_;
    }
    auto& cached = grids_[static_cast<size_t>(mic)];
    if (cached != nullptr)
        return cached;

    auto grid = std::make_shared<MicGrid>();
    grid->block = 64 << std::max(0, juce::roundToInt(std::log2(sampleRate_ / 48000.0)));
    // All 100 ms of the files: the reference was cut below -80 dBFS, another node may still ring there.
    grid->length = std::max(reference.getNumSamples(), juce::roundToInt(0.1 * sampleRate_));
    std::vector<float> ref(static_cast<size_t>(grid->length), 0.0f);
    std::copy_n(reference.getReadPointer(0), reference.getNumSamples(), ref.begin());
    const NodeFitter fitter(ref, sampleRate_);
    for (int place = 0; place < static_cast<int>(MicGrid::kPlaces.size()); ++place)
        for (int cm = 0; cm < static_cast<int>(MicGrid::kCm.size()); ++cm) {
            auto& node = grid->ir[static_cast<size_t>(MicGrid::nodeAt(place, cm))];
            node = ref;
            if (place == MicGrid::kReferencePlace && cm == MicGrid::kReferenceCm)
                continue;
            IrData file;
            const auto reader = microphoneFile(mic, place, cm);
            if (reader == nullptr || !readIr(*reader, file)) {
                jassertfalse; // a node missing from BuzzRigAssets plays the reference
                continue;
            }
            std::vector<float> h(ref.size(), 0.0f); // no trim, no gain of its own: the node is moved and levelled here
            resampleInto(h, file.buffer, file.sampleRate, sampleRate_);
            fitter.fit(h);
            node = std::move(h);
        }
    grid->finish();
    cached = std::move(grid);
    return cached;
}

std::unique_ptr<DualCabIR::Engine> DualCabIR::build(const IrData& ir, int blockSize) {
    auto engine = std::make_unique<Engine>();
    if (!ir.fromFile && ir.voicing >= 0) { // a microphone cabinet: ir.buffer is its reference node at this rate
        engine->grid = std::make_unique<PositionalConvolver>(micGrid(ir.voicing, ir.buffer), sampleRate_);
        live_.fetch_add(1);
    } else {
        engine->fixed = buildFixed(ir, blockSize);
    }
    engine->voicing = ir.voicing;
    engine->cabinet = ir.cabinet;
    return engine;
}

void DualCabIR::Engine::process(juce::AudioBuffer<float>& buffer, int count, float position, float distance) noexcept {
    if (grid != nullptr) {
        grid->process(buffer.getWritePointer(0), buffer.getWritePointer(1), count, position, distance);
        return;
    }
    juce::dsp::AudioBlock<float> block(buffer.getArrayOfWritePointers(), 2, static_cast<size_t>(count));
    juce::dsp::ProcessContextReplacing<float> context(block);
    fixed->process(context);
}

// JUCE normalises the energy of a file at the host rate, like the built-in IRs of the old law. Above 48 kHz the new law
// takes what JUCE has made of the file, trimmed and resampled, and gives it the gain it has at 48 kHz.
std::unique_ptr<juce::dsp::Convolution> DualCabIR::buildFixed(const IrData& ir, int blockSize) {
    if (ir.fromFile && ir.levelLaw == LevelLaw::rate && levelLawMatters(sampleRate_)) {
        constexpr int kProbeBlock = 1024; // the fastest for IRs of 40 to 500 ms
        const int numChannels = std::min(ir.buffer.getNumChannels(), 2);
        IrData made;
        made.buffer = readOut(convolve(ir, sampleRate_, kProbeBlock), numChannels, kProbeBlock);
        made.sampleRate = sampleRate_; // not a file any more: no trim, no other gain
        const double band = guitarBandPower(made.buffer, sampleRate_);
        const double want = guitarBandPower(readOut(convolve(ir, 48000.0, kProbeBlock), numChannels, kProbeBlock), 48000.0);
        if (band > 0.0 && want > 0.0)
            made.buffer.applyGain(static_cast<float>(std::sqrt(want / band)));
        return convolve(made, sampleRate_, blockSize);
    }
    return convolve(ir, sampleRate_, blockSize);
}

// A new convolution with its engine already in: Convolution::prepare() builds it from the IR loaded just before,
// so it never needs the queue again and pushes nothing from process().
std::unique_ptr<juce::dsp::Convolution> DualCabIR::convolve(const IrData& ir, double sampleRate, int blockSize) {
    auto convolution = std::make_unique<juce::dsp::Convolution>(queue_);
    live_.fetch_add(1);

    juce::AudioBuffer<float> copy(ir.buffer);
    const auto stereo = copy.getNumChannels() > 1 ? juce::dsp::Convolution::Stereo::yes
                                                  : juce::dsp::Convolution::Stereo::no;
    {
        const juce::SpinLock::ScopedLockType queueLock(queueLock_);
        convolution->loadImpulseResponse(std::move(copy),
                                         ir.sampleRate,
                                         stereo,
                                         ir.fromFile ? juce::dsp::Convolution::Trim::yes : juce::dsp::Convolution::Trim::no,
                                         ir.fromFile ? juce::dsp::Convolution::Normalise::yes : juce::dsp::Convolution::Normalise::no);
    }
    convolution->prepare({sampleRate, static_cast<juce::uint32>(blockSize), 2});
    return convolution;
}

// The IR a convolution holds, and the end of that convolution. blockSize: the one it was prepared with.
juce::AudioBuffer<float> DualCabIR::readOut(std::unique_ptr<juce::dsp::Convolution> convolution, int numChannels, int blockSize) {
    const int length = convolution->getCurrentIRSize();
    juce::AudioBuffer<float> response(2, length);
    response.clear();
    for (int c = 0; c < 2; ++c)
        response.setSample(c, 0, 1.0f);
    for (int pos = 0; pos < length; pos += blockSize) {
        auto block = juce::dsp::AudioBlock<float>(response).getSubBlock(static_cast<size_t>(pos),
                                                                       static_cast<size_t>(std::min(blockSize, length - pos)));
        convolution->process(juce::dsp::ProcessContextReplacing<float>(block));
    }
    destroy(convolution.release());

    juce::AudioBuffer<float> ir(numChannels, length);
    for (int c = 0; c < numChannels; ++c)
        ir.copyFrom(c, 0, response, c, 0, length);
    return ir;
}

void DualCabIR::publishLocked(CabUnit& cab, IrData&& data) {
    cab.source = std::move(data);
    if (cab.source.fromFile)
        cab.source.levelLaw = levelLaw_.load(); // under loadMutex, like those of a built-in IR
    cab.voicing.store(cab.source.voicing, std::memory_order_relaxed);
    if (!prepared_) {
        cab.hasIr = true;
        return; // prepare() builds it
    }
    collectGarbage(); // hosts without a message loop have no housekeeping
    auto next = build(cab.source, maxBlockSize_);
    destroy(cab.incoming.exchange(next.release(), std::memory_order_acq_rel)); // process() never saw that one
    cab.hasIr.store(true, std::memory_order_release);
}

// C..F: process() fades the slot out. What it still holds goes with the next IR or prepare().
void DualCabIR::emptyLocked(CabUnit& cab) {
    cab.hasIr.store(false, std::memory_order_release);
    cab.source = {};
    ++cab.revision;
}

// C..F: a restored file that is not there. The slot is silent and keeps the link to it.
void DualCabIR::missingLocked(CabUnit& cab, const IrRequest& request) {
    emptyLocked(cab);
    std::lock_guard<std::mutex> lock(cab.infoMutex);
    cab.info = customInfo(cab.info, request);
    cab.info.isEmpty = true;
    cab.info.error = request.error;
}

void DualCabIR::destroy(juce::dsp::Convolution* convolution) {
    if (convolution != nullptr) {
        delete convolution;
        live_.fetch_sub(1);
    }
}

void DualCabIR::destroy(Engine* engine) {
    if (engine == nullptr)
        return;
    if (engine->fixed != nullptr)
        destroy(engine->fixed.release());
    else
        live_.fetch_sub(1);
    delete engine;
}

void DualCabIR::collectGarbage() {
    for (auto& cab : cabs_)
        for (auto& slot : cab.retired)
            destroy(slot.exchange(nullptr, std::memory_order_acq_rel));
}

// Audio thread: starts the crossfade to a published convolution, once the previous fade is over and there is room
// to retire the one it replaces (only this thread fills the slots, so the room stays).
void DualCabIR::takeIncoming(CabUnit& cab) noexcept {
    if (cab.fading != nullptr || cab.incoming.load(std::memory_order_relaxed) == nullptr)
        return;
    if (std::none_of(cab.retired.begin(), cab.retired.end(),
                     [](const auto& slot) { return slot.load(std::memory_order_relaxed) == nullptr; }))
        return;
    if (auto* next = cab.incoming.exchange(nullptr, std::memory_order_acq_rel)) {
        cab.fading = std::move(cab.active);
        cab.active.reset(next);
        cab.fade.setCurrentAndTargetValue(1.0f);
        cab.fade.setTargetValue(0.0f);
    }
}

// Audio thread, for a slot that is not running: no fade needed. Without room to retire the old one it waits.
void DualCabIR::takeIncomingSilently(CabUnit& cab) noexcept {
    if (cab.incoming.load(std::memory_order_relaxed) == nullptr)
        return;
    for (auto& slot : cab.retired)
        if (cab.active == nullptr || slot.load(std::memory_order_relaxed) == nullptr) {
            if (auto* next = cab.incoming.exchange(nullptr, std::memory_order_acq_rel)) {
                if (cab.active != nullptr)
                    slot.store(cab.active.release(), std::memory_order_release);
                cab.active.reset(next);
            }
            return;
        }
}

void DualCabIR::retireFading(CabUnit& cab) noexcept {
    for (auto& slot : cab.retired)
        if (slot.load(std::memory_order_relaxed) == nullptr) {
            slot.store(cab.fading.release(), std::memory_order_release);
            return;
        }
}

CabSlotInfo DualCabIR::customInfo(CabSlotInfo info, const IrRequest& request) {
    info.isCustomIr = true;
    info.builtinPreset = 3; // Custom IRs are associated with the 4th BuzzOuter cab slot
    info.toneId = request.toneId;
    info.modelId = request.modelId;
    info.displayName = request.displayName.isNotEmpty() ? request.displayName : request.file.getFileNameWithoutExtension();
    info.filePath = request.file.getFullPathName();
    info.lastCustomIrPath = info.filePath;
    info.lastCustomIrName = info.displayName;
    info.lastCustomToneId = request.toneId;
    info.lastCustomModelId = request.modelId;
    info.isEmpty = false;
    info.error.clear();
    return info;
}

DualCabIR::IrTicket DualCabIR::requestCustomIR(int cabIndex,
                                               const juce::File& irFile,
                                               const juce::String& displayName,
                                               int toneId,
                                               int modelId,
                                               bool announce) {
    auto request = std::make_shared<IrRequest>();
    request->cabIndex = cabIndex;
    request->file = irFile;
    request->displayName = displayName;
    request->toneId = toneId;
    request->modelId = modelId;

    // A pick that cannot be loaded at all is not registered, so it cannot take anything over.
    if (cabIndex < 0 || cabIndex >= kNumSlots)
        request->error = "Invalid cabinet slot index.";
    else if (!irFile.existsAsFile())
        request->error = "IR file does not exist: " + irFile.getFullPathName();
    if (request->error.isNotEmpty()) {
        request->done = true;
        if (announce && isOptional(cabIndex) && cabIndex < kNumSlots) {
            auto& cab = cabs_[static_cast<size_t>(cabIndex)];
            std::lock_guard<std::mutex> loadLock(cab.loadMutex);
            supersedeAllLocked(cab);
            missingLocked(cab, *request);
        }
        return request;
    }
    request->restored = announce;

    auto& cab = cabs_[static_cast<size_t>(cabIndex)];
    std::lock_guard<std::mutex> loadLock(cab.loadMutex);
    request->seq = ++cab.lastSeq;
    cab.pending.push_back(request);
    if (announce) {
        std::lock_guard<std::mutex> lock(cab.infoMutex);
        cab.announced = customInfo(cab.info, *request);
        cab.announcedSeq = request->seq;
    }
    return request;
}

juce::String DualCabIR::completeRequest(const IrTicket& request, bool* superseded) {
    if (superseded != nullptr)
        *superseded = false;
    if (request->cabIndex < 0 || request->cabIndex >= kNumSlots)
        return request->error;

    auto& cab = cabs_[static_cast<size_t>(request->cabIndex)];
    IrData data;
    juce::String error;
    bool needRead = false;
    {
        std::lock_guard<std::mutex> loadLock(cab.loadMutex);
        needRead = !request->done;
    }
    if (needRead)
        error = readIr(request->file, data); // outside the lock: prepare() and picks do not wait for this read

    std::lock_guard<std::mutex> loadLock(cab.loadMutex);
    if (request->done) { // prepare() took it, or a built-in pick replaced it
        if (superseded != nullptr)
            *superseded = request->superseded;
        return request->error;
    }
    return applyRequestLocked(request, std::move(data), std::move(error), superseded);
}

juce::String DualCabIR::applyRequestLocked(const IrTicket& request, IrData&& data, juce::String error, bool* superseded) {
    auto& cab = cabs_[static_cast<size_t>(request->cabIndex)];
    request->done = true;
    cab.pending.erase(std::remove(cab.pending.begin(), cab.pending.end(), request), cab.pending.end());

    const bool overtaken = request->seq < cab.appliedSeq;
    if (overtaken) {
        request->superseded = true;
        error.clear();
    } else if (error.isEmpty()) {
        cab.appliedSeq = request->seq;
        publishLocked(cab, std::move(data));
        ++cab.revision;
    }
    request->error = error;
    if (superseded != nullptr)
        *superseded = overtaken;
    if (!overtaken && error.isNotEmpty() && request->restored && isOptional(request->cabIndex)
        && request->seq == cab.lastSeq)
        missingLocked(cab, *request);

    std::lock_guard<std::mutex> lock(cab.infoMutex);
    if (!overtaken && error.isEmpty())
        cab.info = customInfo(cab.info, *request);
    if (cab.announced && (cab.announcedSeq == request->seq || cab.announcedSeq <= cab.appliedSeq))
        cab.announced.reset();
    return error;
}

bool DualCabIR::isLoadPending(int cabIndex) const {
    if (cabIndex < 0 || cabIndex >= kNumSlots)
        return false;
    const auto& cab = cabs_[static_cast<size_t>(cabIndex)];
    std::lock_guard<std::mutex> loadLock(cab.loadMutex);
    return !cab.pending.empty();
}

juce::String DualCabIR::loadCustomIR(int cabIndex,
                                     const juce::File& irFile,
                                     const juce::String& displayName,
                                     int toneId,
                                     int modelId) {
    return completeRequest(requestCustomIR(cabIndex, irFile, displayName, toneId, modelId, false));
}

void DualCabIR::loadBuiltinIR(int cabIndex, int builtinPresetIndex) {
    if (cabIndex < 0 || cabIndex >= kNumSlots)
        return;

    auto& cab = cabs_[static_cast<size_t>(cabIndex)];
    std::lock_guard<std::mutex> loadLock(cab.loadMutex);
    loadBuiltinLocked(cab, builtinPresetIndex);
    ++cab.revision;
}

// Every slot reads the laws under its loadMutex: a pick made at the same time is either seen here or built with them.
void DualCabIR::applyLaws() {
    for (auto& cab : cabs_) {
        std::lock_guard<std::mutex> loadLock(cab.loadMutex);
        if (!prepared_ || cab.source.buffer.getNumSamples() == 0)
            continue; // before prepare(): it builds everything itself
        const bool sameLevel = !levelLawMatters(sampleRate_) || cab.source.levelLaw == levelLaw_.load();
        if (cab.source.fromFile) {
            if (sameLevel)
                continue;
            publishLocked(cab, IrData(cab.source));
        } else {
            const int preset = [&cab] {
                std::lock_guard<std::mutex> lock(cab.infoMutex);
                return cab.info.builtinPreset;
            }();
            if (sameLevel && (preset != 0 || cab.source.cleanLaw == cleanLaw_.load()))
                continue;
            publishLocked(cab, builtinCabinet(preset));
        }
        ++cab.revision;
    }
}

// A pick without a file is the newest one: files still queued for this slot must not land on top of it.
void DualCabIR::supersedeAllLocked(CabUnit& cab) {
    cab.appliedSeq = ++cab.lastSeq;
    for (auto& older : cab.pending)
        older->done = older->superseded = true;
    cab.pending.clear();
    std::lock_guard<std::mutex> lock(cab.infoMutex);
    cab.announced.reset();
}

void DualCabIR::loadBuiltinLocked(CabUnit& cab, int builtinPresetIndex) {
    const int clamped = std::clamp(builtinPresetIndex, 0, kNumBuiltinPresets - 1);

    supersedeAllLocked(cab);
    if (prepared_)
        publishLocked(cab, builtinCabinet(clamped));
    else if (isOptional(static_cast<int>(&cab - cabs_.data())))
        cab.hasIr = true; // prepare() makes it

    std::lock_guard<std::mutex> lock(cab.infoMutex);
    cab.info.isEmpty = false;
    cab.info.error.clear();
    cab.info.isCustomIr = false;
    cab.info.builtinPreset = clamped;
    cab.info.toneId = 0;
    cab.info.modelId = 0;
    cab.info.displayName = getBuiltinName(clamped);
    cab.info.filePath.clear();
    // Preserve lastCustomIrPath / Name / ToneId / ModelId so switching back to slot 3 restores it
}

void DualCabIR::clearCustomIR(int cabIndex) {
    if (cabIndex < 0 || cabIndex >= kNumSlots)
        return;

    {
        auto& cab = cabs_[static_cast<size_t>(cabIndex)];
        std::lock_guard<std::mutex> lock(cab.infoMutex);
        cab.info.lastCustomIrPath.clear();
        cab.info.lastCustomIrName.clear();
        cab.info.lastCustomToneId = 0;
        cab.info.lastCustomModelId = 0;
    }
    if (!isOptional(cabIndex)) {
        loadBuiltinIR(cabIndex, 3);
        return;
    }
    auto& cab = cabs_[static_cast<size_t>(cabIndex)];
    std::lock_guard<std::mutex> loadLock(cab.loadMutex);
    supersedeAllLocked(cab);
    emptyLocked(cab);
    std::lock_guard<std::mutex> lock(cab.infoMutex);
    cab.info = {};
    cab.info.isEmpty = true;
}

void DualCabIR::setRememberedCustomIR(int cabIndex,
                                      const juce::String& path,
                                      const juce::String& name,
                                      int toneId,
                                      int modelId) {
    if (cabIndex < 0 || cabIndex >= kNumSlots)
        return;
    auto& cab = cabs_[static_cast<size_t>(cabIndex)];
    std::lock_guard<std::mutex> lock(cab.infoMutex);
    cab.info.lastCustomIrPath = path;
    cab.info.lastCustomIrName = name;
    cab.info.lastCustomToneId = toneId;
    cab.info.lastCustomModelId = modelId;
}

bool DualCabIR::getConvolvedIr(int cabIndex, juce::AudioBuffer<float>& ir, double& sampleRate) {
    if (cabIndex < 0 || cabIndex >= kNumSlots)
        return false;

    auto& cab = cabs_[static_cast<size_t>(cabIndex)];
    std::unique_ptr<Engine> engine;
    int numChannels = 0;
    const int blockSize = 4096; // the IR does not depend on it, and long IRs are read out fast
    {
        std::lock_guard<std::mutex> loadLock(cab.loadMutex);
        if (!prepared_ || cab.source.buffer.getNumSamples() == 0)
            return false;
        engine = build(cab.source, blockSize);
        numChannels = std::min(cab.source.buffer.getNumChannels(), 2);
        sampleRate = sampleRate_;
    }
    if (engine->grid != nullptr) {
        const auto at = engine->grid->grid().impulse(cab.heardPos.load(), cab.heardDist.load());
        ir.setSize(1, static_cast<int>(at.size()));
        ir.copyFrom(0, 0, at.data(), static_cast<int>(at.size()));
        destroy(engine.release());
    } else {
        ir = readOut(std::move(engine->fixed), numChannels, blockSize);
    }
    return true;
}

CabSlotInfo DualCabIR::getSlotInfo(int cabIndex) const {
    if (cabIndex < 0 || cabIndex >= kNumSlots)
        return {};
    const auto& cab = cabs_[static_cast<size_t>(cabIndex)];
    std::lock_guard<std::mutex> lock(cab.infoMutex);
    return cab.announced ? *cab.announced : cab.info;
}

void DualCabIR::updateCabFilters(CabUnit& cab, float hpfHz, float lpfHz, float pos, float dist, const MicLaw& law) {
    if (cab.coeffsValid &&
        cab.lastSampleRate == sampleRate_ &&
        cab.lastHpfHz == hpfHz &&
        cab.lastLpfHz == lpfHz &&
        cab.lastMicPos == pos &&
        cab.lastMicDist == dist &&
        cab.lastLaw.generic == law.generic && cab.lastLaw.own == law.own && cab.lastLaw.positional == law.positional) {
        return;
    }

    // Calibrated to reference positions.csv:
    //  - Position 0->1 darkens strongly (rst: ~2984->1547 Hz)
    //  - Distance 0->1 tightens low end / adds air so centroid rises (rst: ~2984->3272 Hz)
    // Distance as said there is the law of the computed cabinets (generic). A microphone cabinet has Position and
    // Distance in its IR (positional), and a file of the user has its distance in it: with `own` both shelves are flat at
    // Position 0.25.
    const double own = law.own, eq = 1.0 - static_cast<double>(law.positional);
    const double axisShelfDb = eq * ((0.25 - static_cast<double>(pos)) * 18.0 - static_cast<double>(pos) * 4.0) + own
                             + static_cast<double>(law.generic) * static_cast<double>(dist) * 3.5;
    const double coneDipDb   = -eq * static_cast<double>(pos) * 7.5 + own * 1.875;
    const double proxDb      = static_cast<double>(law.generic) * (0.20 - static_cast<double>(dist)) * 10.0;

    for (int c = 0; c < 2; ++c) {
        cab.hpf[static_cast<size_t>(c)].setHPF(sampleRate_, hpfHz);
        cab.lpf[static_cast<size_t>(c)].setLPF(sampleRate_, lpfHz);
        cab.micAxisShelf[static_cast<size_t>(c)].setHighShelf(sampleRate_, 2200.0, 0.70, axisShelfDb);
        cab.micConeDip[static_cast<size_t>(c)].setPeak(sampleRate_, 3500.0, 1.4, coneDipDb);
        cab.micProxShelf[static_cast<size_t>(c)].setLowShelf(sampleRate_, 210.0, 0.70, proxDb);
    }

    cab.coeffsValid = true;
    cab.lastSampleRate = sampleRate_;
    cab.lastHpfHz = hpfHz;
    cab.lastLpfHz = lpfHz;
    cab.lastMicPos = pos;
    cab.lastMicDist = dist;
    cab.lastLaw = law;
}

// Adds a signal to sum_. A steady gain goes through addFrom(): the pair A + B has to stay bit-exact.
void DualCabIR::mix(const juce::AudioBuffer<float>& from, int offset, juce::LinearSmoothedValue<float>& gain, int numCh, int count) {
    if (gain.isSmoothing()) {
        for (int i = 0; i < count; ++i) {
            const float g = gain.getNextValue();
            for (int c = 0; c < numCh; ++c)
                sum_.addSample(c, i, from.getSample(c, offset + i) * g);
        }
    } else if (const float g = gain.getTargetValue(); g > 0.0f) {
        for (int c = 0; c < numCh; ++c)
            sum_.addFrom(c, 0, from, c, offset, count, g);
    }
}

// One slot into slotScratch_: input gate, convolution, filters, delay, gain and pan.
void DualCabIR::runSlot(int index, const CabChannelParams& p, const juce::AudioBuffer<float>& input, int offset, int count) {
    auto& cab = cabs_[static_cast<size_t>(index)];
    auto& dst = slotScratch_;
    const bool micEq = !isOptional(index);
    if (cab.flushLeft > 0) {
        dst.clear(0, count);
    } else {
        for (int c = 0; c < 2; ++c)
            dst.copyFrom(c, 0, input, std::min(c, input.getNumChannels() - 1), offset, count);
        if (cab.inGain.isSmoothing())
            applyRamp(dst, cab.inGain, count);
    }

    runs_.store(runs_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    const bool fading = cab.fading != nullptr;
    if (fading) {
        // The old convolution fades out at its output, the new one fades in at its input: it has no history, and an input that
        // starts in the middle of a wave would put a step into its output (11-slot-click).
        auto fade = cab.fade; // the same ramp again below, for the old one
        for (int c = 0; c < 2; ++c)
            fadeScratch_.copyFrom(c, 0, dst, c, 0, count);
        float* in[2] = {dst.getWritePointer(0), dst.getWritePointer(1)};
        for (int i = 0; i < count; ++i) {
            const float g = 1.0f - fade.getNextValue();
            in[0][i] *= g;
            in[1][i] *= g;
        }
    }

    const float heardPos = std::clamp(p.micPos, 0.0f, 1.0f), heardDist = std::clamp(p.micDist, 0.0f, 1.0f);
    cab.heardPos.store(heardPos, std::memory_order_relaxed);
    cab.heardDist.store(heardDist, std::memory_order_relaxed);
    cab.active->process(dst, count, heardPos, heardDist);

    if (fading) {
        cab.fading->process(fadeScratch_, count, heardPos, heardDist);
        float* out[2] = {dst.getWritePointer(0), dst.getWritePointer(1)};
        const float* prev[2] = {fadeScratch_.getReadPointer(0), fadeScratch_.getReadPointer(1)};
        for (int i = 0; i < count; ++i) {
            const float g = cab.fade.getNextValue();
            for (int c = 0; c < 2; ++c)
                out[c][i] += prev[c][i] * g;
        }
        if (!cab.fade.isSmoothing())
            retireFading(cab);
    }

    // Filter / mic-EQ targets (glided below, anti-zipper)
    const float tgtLog2Hpf = std::log2(std::clamp(p.hpfHz, 15.0f, 24000.0f));
    const float tgtLog2Lpf = std::log2(std::clamp(p.lpfHz, 200.0f, 24000.0f));
    const float tgtPos = std::clamp(p.micPos, 0.0f, 1.0f);
    const float tgtDist = std::clamp(p.micDist, 0.0f, 1.0f);
    const MicLaw tgtLaw = micLawOf(cab.active->voicing); // glided to, about as the IR fades
    if (!cab.filterGlideInit) {
        cab.curLog2Hpf = tgtLog2Hpf;
        cab.curLog2Lpf = tgtLog2Lpf;
        cab.curMicPos = tgtPos;
        cab.curMicDist = tgtDist;
        cab.curLaw = tgtLaw;
        cab.filterGlideInit = true;
    }

    const float targetDelaySamples = std::clamp(p.delayMs, 0.0f, 20.0f) * 0.001f * static_cast<float>(sampleRate_);
    const float gain = dbToGain(p.levelDb) * (p.phaseInvert ? -1.0f : 1.0f);
    const float panAngle = (std::clamp(p.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * static_cast<float>(kPi);
    const float targetGainL = gain * std::cos(panAngle) * 1.41421356f;
    const float targetGainR = gain * std::sin(panAngle) * 1.41421356f;

    if (!cab.smoothInit) {
        cab.smoothedGainL = targetGainL;
        cab.smoothedGainR = targetGainR;
        cab.smoothedDelaySamples = targetDelaySamples;
        cab.smoothInit = true;
    }

    const float coef = paramSmoothCoef_;
    const float gcoef = filterGlideCoef_;
    // Snap a glided value once it is within eps of its target (then coefficients stop being recomputed)
    auto glide = [gcoef](float& cur, float tgt, float eps) {
        if (cur == tgt)
            return;
        cur += gcoef * (tgt - cur);
        if (std::abs(tgt - cur) < eps)
            cur = tgt;
    };

    for (int start = 0; start < count; start += kFilterUpdateInterval) {
        const int len = std::min(kFilterUpdateInterval, count - start);

        glide(cab.curLog2Hpf, tgtLog2Hpf, 1.0e-4f);   // ~0.007 % in frequency
        glide(cab.curLog2Lpf, tgtLog2Lpf, 1.0e-4f);
        glide(cab.curMicPos, tgtPos, 1.0e-5f);
        glide(cab.curMicDist, tgtDist, 1.0e-5f);
        glide(cab.curLaw.generic, tgtLaw.generic, 1.0e-5f);
        glide(cab.curLaw.own, tgtLaw.own, 1.0e-5f);
        glide(cab.curLaw.positional, tgtLaw.positional, 1.0e-5f);
        const float hpfHz = (cab.curLog2Hpf == tgtLog2Hpf) ? p.hpfHz : std::exp2(cab.curLog2Hpf);
        const float lpfHz = (cab.curLog2Lpf == tgtLog2Lpf) ? p.lpfHz : std::exp2(cab.curLog2Lpf);
        updateCabFilters(cab, hpfHz, lpfHz, cab.curMicPos, cab.curMicDist, cab.curLaw);

        const float startDelay = cab.smoothedDelaySamples;
        const int startWp = cab.delayWritePos;

        for (int c = 0; c < 2; ++c) {
            float* ptr = dst.getWritePointer(c) + start;
            auto& dl = cab.delayLine[static_cast<size_t>(c)];
            const int mask = cab.delayMask;
            int wp = startWp;
            float curGain = (c == 0) ? cab.smoothedGainL : cab.smoothedGainR;
            const float targetGain = (c == 0) ? targetGainL : targetGainR;
            float curDelay = startDelay;

            for (int i = 0; i < len; ++i) {
                curGain += coef * (targetGain - curGain);
                curDelay += coef * (targetDelaySamples - curDelay);
                const int dInt = static_cast<int>(curDelay);
                const float dFrac = curDelay - static_cast<float>(dInt);

                double s = static_cast<double>(ptr[i]);
                s = cab.hpf[static_cast<size_t>(c)].process(s);
                s = cab.lpf[static_cast<size_t>(c)].process(s);
                if (micEq) {
                    s = cab.micAxisShelf[static_cast<size_t>(c)].process(s);
                    s = cab.micConeDip[static_cast<size_t>(c)].process(s);
                    s = cab.micProxShelf[static_cast<size_t>(c)].process(s);
                }

                dl[static_cast<size_t>(wp)] = static_cast<float>(s);
                const int r0 = (wp - dInt) & mask;
                const int r1 = (wp - dInt - 1) & mask;
                const float delayed = dl[static_cast<size_t>(r0)] * (1.0f - dFrac) + dl[static_cast<size_t>(r1)] * dFrac;
                wp = (wp + 1) & mask;

                ptr[i] = delayed * curGain;
            }
            if (c == 0) {
                cab.smoothedGainL = curGain;
            } else {
                cab.smoothedGainR = curGain;
                cab.smoothedDelaySamples = curDelay;
                cab.delayWritePos = wp;
            }
        }
    }
}

DualCabIR::SlotMask DualCabIR::slotsWithIr() const noexcept {
    SlotMask out{};
    for (size_t i = 0; i < out.size(); ++i) out[i] = cabs_[i].hasIr.load(std::memory_order_acquire);
    return out;
}

DualCabIR::SlotMask DualCabIR::sounding(const SlotParams& slots, const SlotMask& hasIr) noexcept {
    SlotMask on{};
    bool anySolo = false;
    for (size_t i = 0; i < on.size(); ++i) {
        on[i] = slots[i].enabled && hasIr[i];
        anySolo = anySolo || (on[i] && slots[i].solo);
    }
    for (size_t i = 0; i < on.size(); ++i) on[i] = on[i] && !slots[i].mute && (!anySolo || slots[i].solo);
    return on;
}

void DualCabIR::process(juce::AudioBuffer<float>& buffer,
                        const CabChannelParams& cabA,
                        const CabChannelParams& cabB,
                        bool cabSectionEnabled) {
    SlotParams slots;
    for (auto& slot : slots)
        slot.enabled = false;
    slots[0] = cabA;
    slots[1] = cabB;
    process(buffer, slots, cabSectionEnabled);
}

void DualCabIR::process(juce::AudioBuffer<float>& buffer, const SlotParams& slots, bool cabSectionEnabled) {
    if (!cabSectionEnabled || !prepared_) {
        dynamics_.reset();
        forget(); // bypassed: what the slots hold belongs to the time before
        return;
    }

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    const int maxScratch = slotScratch_.getNumSamples();
    if (numSamples <= 0 || numCh <= 0 || maxScratch <= 0)
        return;

    if (forget_.load(std::memory_order_acquire)) {
        // Never waits: a loader holds the lock only while it hands over an IR. Until then nothing old may be heard.
        const juce::SpinLock::ScopedTryLockType queueLock(queueLock_);
        if (!queueLock.isLocked()) {
            buffer.clear();
            return;
        }
        forget_.store(false, std::memory_order_relaxed);
        clearAllLocked();
    }

    // Who sounds. An empty slot is off, whatever its switches say.
    const auto hasIr = slotsWithIr();
    const auto sounds = sounding(slots, hasIr);
    bool anyOn = false;
    for (size_t i = 0; i < slots.size(); ++i) anyOn = anyOn || (slots[i].enabled && hasIr[i]);
    const auto numSounding = static_cast<int>(std::count(sounds.begin(), sounds.end(), true));
    // 1 and 0.70710678 are the law the pair A + B has always had.
    const float scale = numSounding <= 1 ? 1.0f : numSounding == 2 ? 0.70710678f
                                                                   : 1.0f / std::sqrt(static_cast<float>(numSounding));

    std::array<float, kNumSlots> slotGain;
    slotGain.fill(scale);
    const bool ball = ball_.on && numSounding > 0;
    if (ball) {
        const auto share = IrSphere::weights(sounds, ball_.rotationDeg, ball_.tiltDeg, ball_.focus);
        for (size_t i = 0; i < share.size(); ++i) slotGain[i] = scale * static_cast<float>(numSounding) * share[i];
    }

    const bool snap = std::exchange(snap_, false);
    const auto aim = [snap](juce::LinearSmoothedValue<float>& gain, float target) {
        if (snap) gain.setCurrentAndTargetValue(target);
        else      gain.setTargetValue(target);
    };

    aim(dryGain_, anyOn ? 0.0f : 1.0f);
    bool anyRunning = false;
    for (size_t i = 0; i < slots.size(); ++i) {
        auto& cab = cabs_[i];
        if (!cab.running && (!snap || cab.active == nullptr))
            takeIncomingSilently(cab);
        if (sounds[i] && cab.active != nullptr) {
            if (!cab.running || cab.flushLeft > 0)
                cab.inGain.setCurrentAndTargetValue(0.0f);
            // With the ball the others make room in a straight line: the new slot comes in at its input alone, or both fades
            // together would leave a hole. One that still rings out keeps both, its old sound must not jump up.
            if (!cab.running)
                cab.outGain.setCurrentAndTargetValue(ball ? slotGain[i] : 0.0f);
            cab.running = true;
            cab.flushLeft = 0;
            aim(cab.inGain, 1.0f);
            aim(cab.outGain, slotGain[i]);
        } else if (cab.running) {
            aim(cab.outGain, 0.0f);
        }
        anyRunning = anyRunning || cab.running;
    }

    if (!anyRunning && !anyOn && !dryGain_.isSmoothing()) {
        dynamics_.reset(); // no cabinet, no speaker
        return;            // passes through untouched
    }

    // Process in chunks <= prepared scratch size (zero allocations on audio thread)
    for (int offset = 0; offset < numSamples; offset += maxScratch) {
        const int count = std::min(maxScratch, numSamples - offset);

        for (int c = 0; c < numCh; ++c)
            sum_.clear(c, 0, count);
        // Preserve the original order of additions at zero. During switching
        // the dry fade must never feed the speaker detector or waveshaper.
        const float amount = numSounding > 0 ? dynamicsAmount_ : 0.0f;
        const bool colour = amount > 0.0f || dynamics_.active();
        if (!colour) mix(buffer, offset, dryGain_, numCh, count);
        // A new convolution first: what belongs to it counts from here on.
        for (auto& cab : cabs_)
            if (cab.running)
                takeIncoming(cab);
        // Which speakers hang on it: every slot that is on counts once, whatever its mixer says (11-cab-excursion).
        std::array<float, CabDynamics::kCabinets> share{};
        int slotsOn = 0;
        for (size_t i = 0; i < slots.size(); ++i) {
            if (!slots[i].enabled || !hasIr[i]) continue;
            ++slotsOn;
            if (const auto* engine = cabs_[i].active.get(); engine != nullptr && engine->cabinet != CabDynamics::Cabinet::unknown)
                share[static_cast<size_t>(engine->cabinet) - 1] += 1.0f;
        }
        for (auto& part : share) part /= static_cast<float>(std::max(1, slotsOn));
        dynamics_.setCabinets(share);
        // The speaker hangs on the amp, not on the microphones: excited by the input, before it is overwritten below,
        // also while every slot is muted (11-cab-load). The dry pass-through is never coloured.
        if (dynamics_.active() || (anyOn && dynamicsAmount_ > 0.0f))
            dynamics_.excite(buffer, offset, numCh, count);
        else
            dynamics_.resetLoad();

        for (int i = 0; i < kNumSlots; ++i) {
            auto& cab = cabs_[static_cast<size_t>(i)];
            if (!cab.running)
                continue;
            runSlot(i, slots[static_cast<size_t>(i)], buffer, offset, count);
            if (cab.flushLeft > 0) {
                cab.flushLeft = std::max(1, cab.flushLeft - count);
                if (cab.flushLeft == 1 && cab.fading == nullptr) {
                    cab.running = false;
                    cab.flushLeft = 0;
                    clearSignal(cab);
                }
                continue;
            }
            mix(slotScratch_, 0, cab.outGain, numCh, count);
            if (!cab.outGain.isSmoothing() && juce::exactlyEqual(cab.outGain.getTargetValue(), 0.0f))
                // The convolution forgets an input after its IR plus the partitions the input is held in.
                cab.flushLeft = cab.active->irSize() + std::max(1024, 4 * juce::nextPowerOfTwo(maxBlockSize_));
        }

        if (colour) {
            dynamics_.process(sum_, numCh, count, amount);
            mix(buffer, offset, dryGain_, numCh, count);
        }
        for (int c = 0; c < numCh; ++c)
            buffer.copyFrom(c, offset, sum_, c, 0, count);
    }
}

} // namespace buzzrig
