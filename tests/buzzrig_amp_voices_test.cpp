// buzzrig_amp_voices_test - v3 cards 11-amp-voices and 11-lead-slo: the built-in amps have their characters, and
// the LEAD law with its state marker ampLeadLaw="singing". Exit 0 = all PASS. The bounds are those of
// iterations/11-amp-voices.md and, for LEAD, 11-lead-slo.md; the signals are synthetic, so no files of the owner are needed.
#include "amp_law_common.h"

namespace {
using namespace amplaw;

// Presence and Depth of RHYTHM against the reference RST (iterations/21-presence-shape.md): the knobs are linear filters
// after the tubes, so one quiet tone gives the action of a knob at its frequency.
double knobDb(Amp& a, int channel, double hz, float presence, float depth) {
    AmpChannelParams p;
    const auto level = [&](float pr, float de) {
        p.presence = pr;
        p.depth = de;
        Out y;
        a.play(y, sine(hz, -60.0, 0.5, a.sr), channel, 5.0f, {512}, p);
        return componentDb(y, y.size() / 2, y.size() / 2, hz, a.sr);
    };
    level(presence, depth); // the knobs glide
    const double moved = level(presence, depth);
    level(5.0f, 5.0f);
    return moved - level(5.0f, 5.0f);
}

void checkRhythmKnobs() {
    static constexpr double hz[] = {100.0, 500.0, 1000.0, 4000.0};
    struct Row { float presence, depth; double rst[4]; };
    static constexpr Row rows[] = {{0, 5, {0.0, -0.3, -0.4, -0.5}}, {2.5f, 5, {0.1, -0.1, -0.2, -0.3}}, {7.5f, 5, {-0.2, 0.7, 1.2, 1.5}}, {8.75f, 5, {-1.0, 1.3, 2.9, 4.7}}, {10, 5, {-2.2, 0.6, 3.1, 8.6}},
                                   {5, 0, {-7.8, -3.4, -2.0, -0.4}}, {5, 2.5f, {-4.1, -0.9, -0.2, 0.0}}, {5, 7.5f, {2.9, 0.0, -0.3, -0.1}}, {5, 10, {4.7, -0.1, -0.4, -0.2}}};
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        Amp a({}, sr);
        for (const auto& r : rows) {
            double worst = 0.0;
            for (int i = 0; i < 4; ++i) worst = std::max(worst, std::abs(knobDb(a, RHYTHM, hz[i], r.presence, r.depth) - r.rst[i]));
            check(worst <= 1.0, "RHYTHM Presence " + num(r.presence) + " Depth " + num(r.depth) + " follows the reference at " + num(sr, 0), num(worst) + " dB off");
        }
    }
    { // A NAM model in the RHYTHM slot keeps the former knobs, those of every other amp.
        const juce::TemporaryFile file(".nam");
        file.getFile().replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":1,\"bias\":false},\"weights\":[1.0],\"sample_rate\":48000.0}");
        Amp a({});
        const auto error = a.e.loadNamModel(RHYTHM, file.getFile());
        check(error.isEmpty(), "a NAM model in the RHYTHM slot", error);
        double nam = 0.0, builtin = 0.0;
        for (const double f : hz) {
            nam = std::max(nam, std::abs(knobDb(a, RHYTHM, f, 10.0f, 5.0f) - knobDb(a, LEAD, f, 10.0f, 5.0f)));
            nam = std::max(nam, std::abs(knobDb(a, RHYTHM, f, 5.0f, 0.0f) - knobDb(a, LEAD, f, 5.0f, 0.0f)));
        }
        a.e.clearNamModel(RHYTHM);
        for (int i = 0; i < 4; ++i) builtin = std::max(builtin, std::abs(knobDb(a, RHYTHM, hz[i], 10.0f, 5.0f) - rows[4].rst[i]));
        check(nam <= 0.05 && builtin <= 1.0, "its Presence and Depth are the former ones, without the model the new ones are back", num(nam, 3) + ", " + num(builtin) + " dB");
    }
    // Presence and Depth thrown from one end to the other on every block. A low note shows the clicks a riff hides.
    for (const bool low : {false, true}) {
        const auto x = low ? sine(82.4, -20.0, 2.0) : riff(48000.0);
        AmpChannelParams p;
        double steady = 0.0, moving = 0.0;
        for (const float k : {0.0f, 5.0f, 10.0f})
            for (const float d : {0.0f, 5.0f, 10.0f}) {
                p.presence = k;
                p.depth = d;
                Amp a({});
                Out y;
                a.play(y, x, RHYTHM, 5.0f, {512}, p);
                steady = std::max(steady, maxStep(y, 4800, y.size()));
            }
        for (const int block : {64, 512}) {
            Amp a({});
            Out y;
            for (size_t at = 0; at + static_cast<size_t>(block) <= x.size(); at += static_cast<size_t>(block)) {
                const bool up = at / static_cast<size_t>(block) % 2 == 0;
                p.presence = up ? 10.0f : 0.0f;
                p.depth = up ? 0.0f : 10.0f;
                a.play(y, Out(x.begin() + static_cast<long>(at), x.begin() + static_cast<long>(at) + block), RHYTHM, 5.0f, {block}, p);
            }
            moving = std::max(moving, maxStep(y, 4800, y.size()));
        }
        check(moving <= 1.1 * steady, juce::String("RHYTHM Presence and Depth turned under ") + (low ? "a low note" : "a riff") + ": no step above the steady ones", num(moving, 4) + " / " + num(steady, 4));
    }
    {
        const auto x = [] { auto r = riff(kSr); r.resize(96 * kBlock); return r; }();
        BuzzRigProcessor p, q;
        ampOnly(p, RHYTHM);
        const auto noon = render(p, x);
        set(p, P::kAmpPresence, 8.75f);
        set(p, P::kAmpDepth, 1.25f);
        const auto want = render(p, x);
        const auto saved = stateOf(p);
        load(q, saved);
        check(want != noon && stateOf(q) == saved && render(q, x) == want, "RHYTHM Presence 8.75 Depth 1.25: save, load, save");
    }
}
// CLEAN after the capture "73 Twin N676 DI" at unity input, Gain 5 (iterations/11-clean-twin.md): the response of the Twin,
// headroom that the Gain knob takes away above 5.
void checkCleanTwin() {
    static constexpr double hz[] = {82.41, 220.0, 1000.0, 2500.0, 6000.0};
    static constexpr double capture[] = {15.62, 6.69, 7.73, 15.37, 18.17}; // dB against 440 Hz
    const Laws fresh{};
    const double at440 = toneLevel(CLEAN, 5.0f, 440.0, -42.0, fresh);
    double worst = 0.0;
    for (int i = 0; i < 5; ++i) worst = std::max(worst, std::abs(toneLevel(CLEAN, 5.0f, hz[i], -42.0, fresh) - at440 - capture[i]));
    check(worst <= 1.0, "CLEAN follows the response of the Twin capture", num(worst) + " dB off");
    // A hot pickup (11-clean-range): the capture squashes a high tone near full scale much harder than the first fit.
    static constexpr double hot[] = {-6.0, -3.0}, squashed[] = {-5.0, -7.9}; // dB against a linear amp, 2.5 kHz
    double off = 0.0;
    for (int i = 0; i < 2; ++i)
        off = std::max(off, std::abs(toneLevel(CLEAN, 5.0f, 2500.0, hot[i], fresh) - toneLevel(CLEAN, 5.0f, 2500.0, -30.0, fresh)
                                     - (hot[i] + 30.0) - squashed[i]));
    check(off <= 1.5, "CLEAN squashes a hot tone as the Twin capture does", num(off) + " dB off");
    const auto squash = [&](float gain) {
        return toneLevel(CLEAN, gain, 1000.0, -42.0, fresh) + 30.0 - toneLevel(CLEAN, gain, 1000.0, -12.0, fresh);
    };
    check(squash(3.0f) <= 1.0 && squash(5.0f) <= 1.0 && squash(8.0f) >= squash(5.0f) + 1.0,
          "CLEAN keeps its headroom up to Gain 5 and breaks up above it",
          num(squash(3.0f)) + ", " + num(squash(5.0f)) + ", " + num(squash(8.0f)) + " dB at Gain 3, 5, 8");
    // The harder clipper of 11-clean-range folds less with its anti-aliasing: here -70 and -74 dB, without it -59 and -64.
    for (const double sr : {44100.0, 48000.0}) {
        const double a = aliasing(CLEAN, 10.0f, 3109.0, fresh, sr);
        check(a <= -67.0, "CLEAN aliasing, 3109 Hz, Gain 10, " + num(sr, 0) + " Hz", num(a, 1) + " dB");
    }
}

// 11-amp-memory: what an overdriven channel played before CLEAN and a long silence must not change the next note.
void checkSagMemory() {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        for (const int channel : {RHYTHM, LEAD, BUZZ}) {
            const auto run = [&](float before) {
                Amp a({}, sr);
                Out lead(static_cast<size_t>(sr * 0.25)), probe(static_cast<size_t>(sr * 0.1)), out;
                for (size_t i = 0; i < lead.size(); ++i) lead[i] = before * static_cast<float>(std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / sr));
                for (size_t i = 0; i < probe.size(); ++i) probe[i] = 0.001f * static_cast<float>(std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / sr));
                a.play(out, lead, BUZZ, 5.0f, {512});
                a.play(out, Out(static_cast<size_t>(sr * 2.0), 0.0f), CLEAN, 5.0f, {512});
                const auto start = out.size();
                a.play(out, probe, channel, 5.0f, {512});
                return Out(out.begin() + static_cast<std::ptrdiff_t>(start), out.end());
            };
            const auto loud = run(0.8f), quiet = run(0.0f);
            double diff = 0.0, ref = 0.0;
            for (size_t i = 0; i < quiet.size(); ++i) {
                diff += std::pow(static_cast<double>(loud[i]) - quiet[i], 2.0);
                ref += std::pow(static_cast<double>(quiet[i]), 2.0);
            }
            const double db = 10.0 * std::log10(diff / ref + 1.0e-30);
            check(db <= -90.0, "no memory of BUZZ through CLEAN into channel " + juce::String(channel) + " at " + num(sr, 0) + " Hz", num(db) + " dB");
        }
    }
}

// RHYTHM after MESA DUAL RECTIFIER 2025 "RHYTHM #3" (R103, iterations/11-rhythm-rectifier.md). The figures of the
// reference were taken from the .nam file once; the test needs no files.
void checkRhythmRectifier() {
    const auto x = riff(48000.0);
    const auto now = amp(x, RHYTHM, 5.0f);
    const Thirds ref{1.724, 5.631, 5.004, 6.650, 4.832, 1.290, 5.510, 3.628, -1.371, -0.928, -1.353, -2.649, -2.051, -2.244, -3.025, -2.794, -1.789, -2.490, -3.989, -4.374, -5.213};
    check(distance(thirds(now), ref) <= 2.0, "RHYTHM riff against the reference", num(distance(thirds(now), ref)) + " dB, the former RHYTHM 3.77");

    // Root, fifth and octave: each note against the RMS of the chord. Clipping stages must not cancel the root.
    struct Chord { double root, want[3]; };
    static constexpr Chord chords[] = {{82.41, {-3.91, -3.82, -2.75}}, {98.0, {-1.1, -5.7, -4.16}}, {110.0, {-1.12, -6.84, -4.36}}};
    for (const auto& c : chords) {
        Out chord(24000);
        double peak = 0.0;
        for (size_t i = 0; i < chord.size(); ++i) {
            const double t = static_cast<double>(i) / 48000.0;
            double v = 0.0;
            for (const double f : {c.root, c.root * 1.4983, c.root * 2.0})
                for (int k = 1; k <= 8; ++k) v += std::sin(2.0 * kPi * f * k * t + k) / k * std::exp(-t * (0.6 + 0.5 * k));
            chord[i] = static_cast<float>(v * std::min(1.0, t / 0.002));
            peak = std::max(peak, std::abs(static_cast<double>(chord[i])));
        }
        for (auto& v : chord) v = static_cast<float>(v / peak * std::pow(10.0, -14.0 / 20.0));
        const auto y = amp(chord, RHYTHM, 5.0f);
        const double whole = rmsDb(y, 2400, 21600);
        const double notes[] = {c.root, c.root * 1.4983, c.root * 2.0};
        double worst = 0.0;
        juce::StringArray figures;
        for (int i = 0; i < 3; ++i) {
            const double level = componentDb(y, 2400, 19200, notes[i], 48000.0) - whole;
            worst = std::max(worst, std::abs(level - c.want[i]));
            figures.add(num(level, 1));
        }
        check(worst <= 4.0, "RHYTHM keeps the notes of a chord on " + num(c.root, 0) + " Hz", num(worst) + " dB off: " + figures.joinIntoString(", "));
    }

    for (const std::vector<int>& blocks : {std::vector<int>{1}, {64}, {4096}, {1, 700, 33, 512, 7, 4096}})
        check(amp(x, RHYTHM, 5.0f, {}, 48000.0, blocks) == now, "RHYTHM same samples in blocks of " + juce::String(blocks.size() > 1 ? -1 : blocks[0]));
    for (const double sr : {44100.0, 96000.0}) {
        const double d = distance(thirds(amp(riff(sr), RHYTHM, 5.0f, {}, sr), sr), thirds(now));
        check(d <= 1.0, "RHYTHM tone at " + num(sr, 0) + " Hz against 48 kHz", num(d) + " dB");
    }
    {
        double last = -300.0, first = 0.0;
        bool grows = true;
        for (int g = 0; g <= 10; ++g) {
            const double level = toneLevel(RHYTHM, static_cast<float>(g), 440.0, -110.0);
            if (g == 0) first = level;
            grows = grows && level > last + 0.5;
            last = level;
        }
        check(grows && last - first >= 20.0, "RHYTHM Gain 0..10 raises a quiet tone at every step", num(last - first, 1) + " dB in all");
    }
    // Aliasing no higher than of the former RHYTHM (39492d5): 997 and 3109 Hz at Gain 5, then at Gain 10.
    static constexpr double former[3][4] = {{-23.0, -18.0, -22.0, -17.7}, {-23.8, -19.3, -22.9, -18.9}, {-31.2, -25.9, -29.2, -25.2}};
    const double rates[] = {44100.0, 48000.0, 96000.0};
    for (int r = 0; r < 3; ++r) {
        int i = 0;
        for (const float gain : {5.0f, 10.0f})
            for (const double hz : {997.0, 3109.0}) {
                const double a = aliasing(RHYTHM, gain, hz, {}, rates[r]);
                check(a <= former[r][i] + 0.5, "RHYTHM aliasing, " + num(hz, 0) + " Hz, Gain " + num(gain, 0) + ", " + num(rates[r], 0) + " Hz", num(former[r][i], 1) + " -> " + num(a, 1) + " dB");
                ++i;
            }
    }
    for (const double sr : rates) { // silence: start, reset, channel
        Amp a({}, sr);
        Out out;
        a.play(out, Out(8192, 0.0f), RHYTHM, 10.0f, {512});
        a.play(out, Out(8192, 0.0f), CLEAN, 10.0f, {64});
        a.play(out, Out(8192, 0.0f), RHYTHM, 10.0f, {64});
        a.e.reset();
        a.play(out, Out(8192, 0.0f), RHYTHM, 10.0f, {1});
        check(toDb(peakOf(out)) <= -90.0, "RHYTHM silent on silence at " + num(sr, 0) + " Hz", num(toDb(peakOf(out)), 1) + " dBFS");
    }
}
// 11-lead-alias, S9 of iterations/11-lead-slo.md: aliasing of LEAD no higher than of the former "singing" LEAD + 0.5 dB.
// The former sound is gone (R96), its figures are those of iterations/11-amp-review.md: -12 dBFS, up to Nyquist;
// 997 and 3109 Hz at Gain 5, then at Gain 10.
void checkLeadAliasing() {
    static constexpr double singing[3][4] = {{-35.44, -25.68, -32.22, -23.07}, {-34.67, -26.81, -31.42, -23.83}, {-45.43, -37.72, -39.96, -33.20}};
    const double rates[] = {44100.0, 48000.0, 96000.0};
    for (int r = 0; r < 3; ++r) {
        int i = 0;
        for (const float gain : {5.0f, 10.0f})
            for (const double hz : {997.0, 3109.0}) {
                const double a = aliasing(LEAD, gain, hz, {}, rates[r]);
                check(a <= singing[r][i] + 0.5, "LEAD aliasing, " + num(hz, 0) + " Hz, Gain " + num(gain, 0) + ", " + num(rates[r], 0) + " Hz", num(singing[r][i]) + " -> " + num(a) + " dB");
                ++i;
            }
    }
}
} // namespace

int main() {
    using namespace amplaw;
    juce::ScopedJuceInitialiser_GUI juceInit;
    const char* names[] = {"CLEAN", "RHYTHM", "LEAD", "BUZZ"};
    const auto x = riff(48000.0);
    const Laws fresh{};

    // Any two of them, at the same Gain and any loudness: 3 dB in the tone, or 2 dB together with other distortion.
    // LEAD and BUZZ: their references (Soldano SLO-100, MZero; R103) are themselves closer, 1.9 dB in the tone and 8.6 dB in
    // the harmonics on this riff, so both must differ: the tone by 1.4 dB and the harmonics by 6 (iterations/11-amp-apart.md).
    const auto apart = [&](int a, int b, float gain, const Laws& laws) {
        const double tone = distance(thirds(amp(x, a, gain, laws)), thirds(amp(x, b, gain, laws)));
        double squash = 0.0, colour = 0.0;
        int n = 0, m = 0;
        for (const double hz : {110.0, 440.0}) {
            for (const double level : {-48.0, -36.0, -24.0}) {
                const auto curve = [&](int c) { return toneLevel(c, gain, hz, level, laws) - toneLevel(c, gain, hz, -12.0, laws); };
                squash += std::pow(curve(a) - curve(b), 2.0);
                ++n;
            }
            for (const double level : {-36.0, -18.0})
                for (int h = 2; h <= 7; ++h, ++m)
                    colour += std::pow(std::max(harmonic(a, gain, hz, level, h, laws), -60.0) - std::max(harmonic(b, gain, hz, level, h, laws), -60.0), 2.0);
        }
        squash = std::sqrt(squash / n);
        colour = std::sqrt(colour / m);
        const bool leadBuzz = a == LEAD && b == BUZZ;
        return std::pair(leadBuzz ? tone >= 1.4 && colour >= 6.0 : tone >= 3.0 || (tone >= 2.0 && (squash >= 3.0 || colour >= 6.0)),
                         num(tone) + " dB tone, " + num(squash) + " compression, " + num(colour) + " harmonics");
    };
    for (const float gain : {3.0f, 5.0f, 8.0f})
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b) {
                const auto [ok, text] = apart(a, b, gain, fresh);
                check(ok, juce::String(names[a]) + " and " + names[b] + " at Gain " + num(gain, 0), text);
            }
    // Roles, Gain 5.
    std::array<Thirds, 4> t;
    for (int c = 0; c < 4; ++c) t[static_cast<size_t>(c)] = thirds(amp(x, c, 5.0f, fresh));
    const auto mid = [&](int c) { return share(t[static_cast<size_t>(c)], 490.0, 1650.0); };
    const auto top = [&](int c) { return share(t[static_cast<size_t>(c)], 4900.0, 8200.0); };
    // The midrange hump and the dull top of the first fit ("Radio", R103) must not come back.
    check(mid(LEAD) <= std::max(mid(RHYTHM), mid(BUZZ)), "LEAD has no midrange hump", num(mid(LEAD)) + " dB, RHYTHM " + num(mid(RHYTHM)) + ", BUZZ " + num(mid(BUZZ)));
    check(top(LEAD) >= top(BUZZ) - 2.0, "LEAD keeps its top", num(top(LEAD)) + " dB, BUZZ " + num(top(BUZZ)));
    const auto squash = [&](int c) { return toneLevel(c, 5.0f, 82.5, -12.0, fresh) - toneLevel(c, 5.0f, 82.5, -48.0, fresh); };
    check(squash(RHYTHM) >= std::max(squash(LEAD), squash(BUZZ)) + 6.0, "RHYTHM follows the hand more than LEAD and BUZZ",
          num(squash(RHYTHM), 1) + " dB, LEAD " + num(squash(LEAD), 1) + ", BUZZ " + num(squash(BUZZ), 1));
    for (const float gain : {3.0f, 5.0f}) {
        double thd = 0.0;
        for (int h = 2; h <= 9; ++h) thd += std::pow(10.0, harmonic(CLEAN, gain, 220.0, -24.0, h) / 10.0);
        const double linear = toneLevel(CLEAN, gain, 220.0, -24.0) - toneLevel(CLEAN, gain, 220.0, -48.0);
        check(10.0 * std::log10(thd) <= -26.0 && std::abs(linear - 24.0) <= 1.5, "CLEAN is clean at Gain " + num(gain, 0),
              num(10.0 * std::log10(thd), 1) + " dB THD at -24 dBFS, 24 dB in give " + num(linear, 1));
    }
    // A dying note, 330 Hz: what is left of it after 1.5 s against 50 ms.
    const auto note = [] {
        Out y(96000);
        for (size_t i = 0; i < y.size(); ++i) {
            const double s = static_cast<double>(i) / 48000.0;
            for (int k = 1; k <= 6; ++k) y[i] += static_cast<float>(0.1 * std::min(1.0, s / 0.002) * std::sin(2.0 * kPi * 330.0 * k * s + k) / k * std::exp(-s * (1.6 + 0.9 * k)));
        }
        return y;
    }();
    const auto held = [&](int c, float gain, const Laws& laws) {
        const auto y = amp(note, c, gain, laws);
        return rmsDb(y, 72000, 73440) - rmsDb(y, 2400, 3840);
    };
    check(held(LEAD, 5.0f, fresh) >= -1.0, "LEAD holds a note for 1.5 s", num(held(LEAD, 5.0f, fresh)) + " dB");
    for (const float gain : {3.0f, 5.0f, 8.0f}) {
        const double lead = held(LEAD, gain, fresh), rhythm = held(RHYTHM, gain, fresh);
        check(lead >= rhythm - 0.1, "LEAD holds it no less than RHYTHM, Gain " + num(gain, 0), num(lead) + " dB, RHYTHM " + num(rhythm));
    }
    // One loudness: the three driven amps on the riff.
    std::array<double, 4> level{};
    for (int c = 0; c < 4; ++c) level[static_cast<size_t>(c)] = rmsDb(amp(x, c, 5.0f, fresh), 0, x.size());
    std::cout << "level: " << level[0] << " " << level[1] << " " << level[2] << " " << level[3] << "\n";

    const Law law{"LEAD", LEAD, {}, {}, "ampLeadLaw", "singing",
                  {-1.803, 0.076, 6.227, 10.581, 10.616, 7.821, 11.190, 8.963, 1.799, 0.843, -0.096, -2.416, -1.769, -1.284, -2.754, -2.837, -4.632, -5.994, -7.792, -10.103, -16.635}, -21.555,
                  {5.091, 4.592, 6.142, 7.169, 5.549, 1.517, 3.630, 1.541, -2.023, 0.014, -0.595, -3.141, -2.613, -0.354, -0.778, -2.649, -2.131, -3.636, -4.750, -5.622, -6.954}, -23.439,
                  {3, 6, 13}};
    checkEngine(law);
    checkState(law);
    checkRhythmKnobs();
    checkCleanTwin();
    checkRhythmRectifier();
    checkLeadAliasing();
    checkSagMemory();
    return finish();
}
