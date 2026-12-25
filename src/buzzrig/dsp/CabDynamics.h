#pragma once

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace buzzrig {

// Speaker colour after the sum of the IRs. Only the nonlinear difference goes
// through the 2x filters: no round trip for the main signal or host PDC change.
//
// Two halves (11-cab-load). excite() is the speaker: its load follows what the
// amp sends into the cabinet, so no microphone knob can change it. process()
// puts that load on what the microphones heard. Whatever else the speaker does
// with its drive (heat, cone travel) belongs into excite().
//
// Cone travel (11-cab-excursion): per volt it follows the resonance of the driver
// in its box, a second-order low-pass, so low notes load the speaker more than
// high ones of the same level. Curves and sources: iterations/11-cab-excursion.md.
class CabDynamics {
public:
    // The cabinet the speaker sits in. A file of the user is none of them: no travel is guessed for it.
    enum class Cabinet { unknown, open2x12, closed4x12, oversized4x12 };
    static constexpr int kCabinets = 3; // the known ones

    // fc and q of the low-pass, static travel relative to the open cabinet. Open: f0 and Qts measured by Yeh et al.
    // (DAFx-08) on an open 1x12. The closed ones are computed from it, nothing measured: alpha = Vas / box volume
    // per driver, fc and q * sqrt(1 + alpha), travel / (1 + alpha).
    struct Motion { double fc, q, travel; };
    static constexpr std::array<Motion, kCabinets> kMotion{{{71.2, 0.64, 1.0}, {100.7, 0.905, 0.50}, {97.8, 0.88, 0.53}}};
    // Weight of the travel against the voltage in the detector. Chosen, not measured.
    static constexpr float kExcursionWeight = 4.0f;
    // The travel lets go a little sooner than the voltage (95 ms): the raised level must not hang on after a mute.
    static constexpr double kTravelRelease = 0.075;
    // The reference scale of the load (11-cab-cal): +-1.0 at the cabinet input on the scale of the load thresholds.
    // It is relative, not volts or watts: nothing measured ties dBFS to a power amp. 11-cab-load set it to the mean
    // load the detector had behind the default cabs. In sine peaks: load 0 below -32 dBFS, 0.5 at -13, 0.82 at 0.
    static constexpr float kDriveScale = 0.46f;

    void prepare(double rate, int maxBlock) {
        const auto step = [rate](double seconds) { return static_cast<float>(-std::expm1(-1.0 / (rate * seconds))); };
        attack_ = step(0.006);
        release_ = step(0.095);
        travelRelease_ = step(kTravelRelease);
        recovery_ = step(0.150);
        shelf_ = step(1.0 / (juce::MathConstants<double>::twoPi * 3200.0));
        dc_ = step(1.0 / (juce::MathConstants<double>::twoPi * 12.0));
        // No travel from a constant offset: a NAM model may have one, a power amp does not pass it.
        subsonic_ = std::exp(-juce::MathConstants<double>::twoPi * 20.0 / rate);
        for (int k = 0; k < kCabinets; ++k) { // bilinear, prewarped at fc
            const auto& m = kMotion[static_cast<size_t>(k)];
            const double w = std::tan(juce::MathConstants<double>::pi * m.fc / rate), a0 = 1.0 + w / m.q + w * w;
            motion_[static_cast<size_t>(k)] = {m.travel * w * w / a0, 2.0 * (w * w - 1.0) / a0, (1.0 - w / m.q + w * w) / a0};
        }
        amount_.reset(rate, 0.010);
        delta_.setSize(2, maxBlock);
        load_.setSize(2, maxBlock); // fast load and its slow average
        os_.initProcessing(static_cast<size_t>(maxBlock));
        reset();
    }

    void reset() noexcept {
        resetLoad();
        resetColour();
    }

    // Gain on the detector only, on top of kDriveScale: brings a source to the reference level.
    void setDrive(float drive) noexcept { drive_ = drive; }

    // Share of each known cabinet among those that play, in the order of Cabinet after unknown. What is missing to 1
    // is unknown and adds no travel. All zero: the load follows the voltage alone.
    void setCabinets(const std::array<float, kCabinets>& share) noexcept { share_ = share; }

    void resetLoad() noexcept {
        env_ = travel_ = average_ = last_ = 0.0f;
        for (auto& c : cone_) c = {};
    }

    // Cone travel of the last excited sample: envelope, in units of the static travel of the open cabinet at the
    // level of the detector. Not millimetres: nothing ties dBFS to volts.
    float excursion() const noexcept { return travel_; }

    // Load of the last excited sample, 0..1, before the Dynamics amount.
    float speakerLoad() const noexcept { return last_; }

    bool active() const noexcept { return amount_.getCurrentValue() > 0.0f; }

    // The cabinet input of one chunk, before any IR or mixer control. Call it
    // before process() for the same count.
    void excite(const juce::AudioBuffer<float>& drive, int offset, int channels, int count) noexcept {
        jassert(count <= load_.getNumSamples() && channels >= 1 && channels <= 2);
        juce::ScopedNoDenormals noDenormals;
        auto* fast = load_.getWritePointer(0);
        auto* slow = load_.getWritePointer(1);
        for (int i = 0; i < count; ++i) {
            float peak = 0.0f, travel = 0.0f;
            for (int c = 0; c < channels; ++c) {
                const float v = drive.getSample(c, offset + i);
                peak = std::max(peak, std::abs(v));
                travel = std::max(travel, std::abs(move(cone_[c], v)));
            }
            peak *= kDriveScale * drive_;
            travel *= kDriveScale * drive_;
            env_ += (peak > env_ ? attack_ : release_) * (peak - env_);
            travel_ += (travel > travel_ ? attack_ : travelRelease_) * (travel - travel_);
            // Root of the sum of squares: the larger of the two leads, and the travel of a low string still counts
            // under louder upper harmonics. A plain maximum never saw it in real playing.
            const float cone = kExcursionWeight * travel_;
            const float excess = std::max(0.0f, (cone > 0.0f ? std::sqrt(env_ * env_ + cone * cone) : env_) - 0.012f);
            last_ = excess / (excess + 0.085f);
            average_ += recovery_ * (last_ - average_);
            fast[i] = last_;
            slow[i] = average_;
        }
    }

    // DualCabIR supplies one prepared scratch chunk, including a short last one.
    void process(juce::AudioBuffer<float>& sum, int channels, int count, float target) noexcept {
        jassert(count <= delta_.getNumSamples() && channels >= 1 && channels <= 2);
        target = std::clamp(target, 0.0f, 1.0f);
        if (!active() && target == 0.0f) return;
        juce::ScopedNoDenormals noDenormals;
        amount_.setTargetValue(target);
        auto block = [channels, count](juce::AudioBuffer<float>& b) {
            return juce::dsp::AudioBlock<float>(b).getSubsetChannelBlock(0, static_cast<size_t>(channels))
                                                 .getSubBlock(0, static_cast<size_t>(count));
        };
        auto high = os_.processSamplesUp(block(sum));
        // Unity small-signal slope. Bound the asymmetric polynomial before
        // its negative branch can turn back on an overloaded input.
        for (int c = 0; c < channels; ++c) {
            auto* p = high.getChannelPointer(static_cast<size_t>(c));
            for (int i = 0; i < 2 * count; ++i) {
                constexpr float drive = 12.0f;
                const float v = std::clamp(p[i] * drive, -4.0f, 4.0f);
                p[i] = std::tanh(v + 0.08f * v * v) / drive - p[i];
            }
        }
        auto delta = block(delta_);
        os_.processSamplesDown(delta);

        for (int i = 0; i < count; ++i) {
            const float a = amount_.getNextValue();
            if (a == 0.0f) {
                resetColour();
                return;
            }
            const float load = load_.getSample(0, i);

            // Slow makeup restores part of sustained loss without cancelling
            // the faster sag. Fade it out with the load on quiet passages.
            const float depth = 0.45f * a * std::sqrt(std::sqrt(a));
            const float gain = 1.0f - depth * (load - 0.76f * std::min(load, load_.getSample(1, i)));
            const float breakup = 0.22f * a * a * load;
            for (int c = 0; c < channels; ++c) {
                auto& s = state_[c];
                const float d = delta_.getSample(c, i);
                s.dc += dc_ * (d - s.dc);
                const float x = sum.getSample(c, i);
                const float y = gain * x + breakup * (d - s.dc);
                s.low += shelf_ * (y - s.low);
                sum.setSample(c, i, y - 0.25f * a * load * (y - s.low));
            }
        }
    }

private:
    // The filters of the sound only: the speaker keeps its load while nothing sounds.
    void resetColour() noexcept {
        amount_.setCurrentAndTargetValue(0.0f);
        for (auto& s : state_) s = {};
        os_.reset();
    }

    struct Coefficients { double b0 = 0, a1 = 0, a2 = 0; }; // low-pass: b1 = 2 b0, b2 = b0
    struct Cone { double in = 0, high = 0; std::array<double, kCabinets> z1{}, z2{}; };

    // All three run whatever plays, so that a change of cabinet finds them in step.
    float move(Cone& s, float v) const noexcept {
        s.high = subsonic_ * s.high + 0.5 * (1.0 + subsonic_) * (v - s.in);
        s.in = v;
        double sum = 0.0;
        for (size_t k = 0; k < motion_.size(); ++k) {
            const auto& m = motion_[k];
            const double x = s.high, y = m.b0 * x + s.z1[k];
            s.z1[k] = 2.0 * m.b0 * x - m.a1 * y + s.z2[k];
            s.z2[k] = m.b0 * x - m.a2 * y;
            sum += share_[k] * y;
        }
        return static_cast<float>(sum);
    }

    struct Channel { float low = 0, dc = 0; } state_[2];
    Cone cone_[2];
    std::array<Coefficients, kCabinets> motion_{};
    std::array<float, kCabinets> share_{};
    double subsonic_{};
    float travel_{}, travelRelease_{};
    float attack_{}, release_{}, recovery_{}, shelf_{}, dc_{}, env_{}, average_{}, last_{}, drive_ = 1.0f;
    juce::LinearSmoothedValue<float> amount_;
    juce::AudioBuffer<float> delta_, load_;
    juce::dsp::Oversampling<float> os_{2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR};
};

} // namespace buzzrig
