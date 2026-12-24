// buzzrig_buzz_mzero_test - v3 card 11-buzz-mzero: the built-in BUZZ after the Mezzabarba MZero Overdrive and the state
// marker ampBuzzLaw="mzero". Exit 0 = all PASS. The figures of the reference were measured on the capture MZERO-OVERDRIVE.nam
// of the owner (iterations/11-buzz-mzero.md); the file itself is not in the repository and not needed here.
#include "amp_law_common.h"

int main() {
    using namespace amplaw;
    juce::ScopedJuceInitialiser_GUI juceInit;
    const Laws fresh{Engine::BuzzLaw::mzero, Engine::LeadLaw::legacy}, old{Engine::BuzzLaw::legacy, Engine::LeadLaw::legacy};

    // The reference on the riff of amp_law_common.h, thirds 80 Hz .. 8 kHz without their mean.
    const Thirds mzero{1.25, -0.31, 3.50, 6.76, 6.21, 3.54, 7.06, 5.18, 0.80, 0.51, -1.00, -3.59, -0.19, -0.82, -1.97, -2.13, -2.84, -3.91, -4.91, -5.70, -7.45};
    const auto x = riff(48000.0);
    for (const float gain : {3.0f, 5.0f, 6.0f, 8.0f}) {
        const double was = distance(thirds(amp(x, BUZZ, gain, old)), mzero), now = distance(thirds(amp(x, BUZZ, gain, fresh)), mzero);
        check(now <= (gain < 5.0f ? 2.5 : 1.5), "tone against MZero, Gain " + num(gain, 0), num(was) + " -> " + num(now) + " dB");
    }
    // Steady tones at -24 dBFS, fundamental against the one at 440 Hz, and third harmonics, dB: the law as it is, MZero beside
    // it. The new BUZZ is fitted to playing; on single tones it is up to 3.5 dB away from the capture (see the report).
    struct Figure { double hz, law, mzero; };
    const auto fundamental = [&](double hz) { return componentDb(amp(sine(hz, -24.0, 0.5), BUZZ, 5.0f, fresh), 12000, 12000, hz, 48000.0); };
    for (const auto& f : {Figure{82.0, 8.6, 5.1}, {110.0, 6.8, 4.2}, {220.0, 2.6, 2.9}, {880.0, 1.5, 1.2}, {1760.0, 4.3, 2.4}, {3520.0, 5.2, 3.8}, {7040.0, 4.2, 1.8}}) {
        const double got = fundamental(f.hz) - fundamental(440.0);
        check(std::abs(got - f.law) <= 0.15, "steady tone " + num(f.hz, 0) + " Hz against 440 Hz", num(got, 1) + " dB, MZero " + num(f.mzero, 1));
    }
    for (const auto& f : {Figure{110.0, -16.9, -14.5}, {440.0, -6.3, -7.3}}) {
        const double got = harmonic(BUZZ, 5.0f, f.hz, -24.0, 3, fresh);
        check(std::abs(got - f.law) <= 0.15, "third harmonic of " + num(f.hz, 0) + " Hz", num(got, 1) + " dB, MZero " + num(f.mzero, 1));
    }
    // The capture is saturated at every playing level: the output does not follow the input.
    for (const double hz : {110.0, 440.0}) {
        const double c = toneLevel(BUZZ, 5.0f, hz, -42.0, fresh) - toneLevel(BUZZ, 5.0f, hz, -12.0, fresh);
        check(std::abs(c) <= 1.0, "compression at " + num(hz, 0) + " Hz: -42 against -12 dBFS", num(c) + " dB, MZero 0.1");
    }

    const Law law{"BUZZ", BUZZ, fresh, old, "ampBuzzLaw", "mzero",
                  {-3.094, -0.628, 5.373, 10.450, 10.692, 7.840, 11.336, 9.197, 2.192, 1.842, 1.360, -1.168, -0.797, -0.644, -2.787, -2.916, -5.041, -6.268, -8.227, -11.240, -17.473}, -21.186,
                  {3.377, 1.077, 4.524, 7.091, 6.133, 2.764, 6.258, 4.623, 0.545, 0.160, -1.414, -3.334, -0.073, -1.216, -1.691, -2.100, -3.118, -4.185, -5.426, -6.170, -7.825}, -22.331, {10, 12}};
    checkEngine(law);
    checkState(law);
    return finish();
}
