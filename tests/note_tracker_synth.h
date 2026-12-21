#pragma once
// Labelled synthetic guitar-like stimuli for the stage 18 note tracker (M8).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

namespace notesynth {

constexpr double kPi = 3.14159265358979323846;

struct Note {
    double start = 0, end = 0; // seconds
    double midi = 0;
    double slideTo = 0;        // 0 = none
    double vibratoCents = 0;
    bool picked = true;        // false = hammer-on from the previous note
};

struct Timbre {
    const char* name;
    double harmonic[10];
    double inharmonicity;
};

inline const Timbre kTimbres[] = {
    { "full",        { 1.0, 0.6, 0.45, 0.3, 0.22, 0.16, 0.12, 0.08, 0.06, 0.04 }, 0.0 },
    { "weakFund",    { 0.15, 1.0, 0.6, 0.4, 0.25, 0.18, 0.12, 0.08, 0.05, 0.03 }, 0.0 },
    { "veryWeak",    { 0.05, 0.8, 1.0, 0.5, 0.35, 0.2, 0.12, 0.08, 0.05, 0.03 }, 0.0 },
    { "inharmonic",  { 0.5, 1.0, 0.7, 0.5, 0.3, 0.2, 0.15, 0.1, 0.06, 0.04 }, 0.00008 },
};

inline double hz(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

// Pitch of a note at time t (seconds).
inline double midiAt(const Note& n, double t) {
    double m = n.midi;
    if (n.slideTo > 0) { // hold 30 %, slide 40 %, hold 30 %
        const double u = std::clamp(((t - n.start) / (n.end - n.start) - 0.3) / 0.4, 0.0, 1.0);
        m += (n.slideTo - n.midi) * u;
    }
    if (n.vibratoCents > 0 && t > n.start + 0.15)
        m += n.vibratoCents * 0.01 * std::sin(2.0 * kPi * 5.5 * (t - n.start - 0.15));
    return m;
}

inline std::vector<float> render(const std::vector<Note>& notes, const Timbre& timbre, double sr,
                                 double seconds, double peak = 0.3, double noise = 0.0003,
                                 uint32_t seed = 1) {
    std::vector<float> out(static_cast<size_t>(seconds * sr), 0.0f);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> white(-1.0, 1.0);
    double phase = 0.0, env = 0.0;
    double sum = 0.0;
    for (double h : timbre.harmonic) sum += h;
    size_t current = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        while (current + 1 < notes.size() && t >= notes[current + 1].start) ++current;
        const Note& n = notes[current];
        double v = 0.0;
        if (t >= n.start && t < n.end) {
            const double age = t - n.start;
            const double f = hz(midiAt(n, t));
            phase += f / sr;
            double a = 1.0;
            if (n.picked) a = std::min(1.0, age / 0.003) * std::exp(-age / 1.2);
            else a = std::exp(-(t - notes[current - 1].start) / 1.2);
            a *= std::min(1.0, (n.end - t) / 0.005 + (current + 1 < notes.size() && !notes[current + 1].picked ? 1.0 : 0.0));
            env = a;
            for (int h = 0; h < 10; ++h) {
                const double k = h + 1;
                const double stretch = std::sqrt(1.0 + timbre.inharmonicity * k * k);
                if (f * k * stretch < 0.45 * sr)
                    v += timbre.harmonic[h] * std::sin(2.0 * kPi * phase * k * stretch);
            }
            v *= env * 2.2 / sum;
            if (n.picked && age < 0.006) v += 0.5 * white(rng) * (1.0 - age / 0.006); // pick noise
        }
        out[i] = static_cast<float>(peak * v + noise * white(rng));
    }
    return out;
}

} // namespace notesynth
