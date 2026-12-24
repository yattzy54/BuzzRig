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
    const auto squash = [&](float gain) {
        return toneLevel(CLEAN, gain, 1000.0, -42.0, fresh) + 30.0 - toneLevel(CLEAN, gain, 1000.0, -12.0, fresh);
    };
    check(squash(3.0f) <= 1.0 && squash(5.0f) <= 1.0 && squash(8.0f) >= squash(5.0f) + 1.0,
          "CLEAN keeps its headroom up to Gain 5 and breaks up above it",
          num(squash(3.0f)) + ", " + num(squash(5.0f)) + ", " + num(squash(8.0f)) + " dB at Gain 3, 5, 8");
}
} // namespace

int main() {
    using namespace amplaw;
    juce::ScopedJuceInitialiser_GUI juceInit;
    const char* names[] = {"CLEAN", "RHYTHM", "LEAD", "BUZZ"};
    const auto x = riff(48000.0);
    const Laws fresh{};

    // Any two of them, at the same Gain and any loudness: 3 dB in the tone, or 2 dB together with other distortion.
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
        return std::pair(tone >= 3.0 || (tone >= 2.0 && (squash >= 3.0 || colour >= 6.0)),
                         num(tone) + " dB tone, " + num(squash) + " compression, " + num(colour) + " harmonics");
    };
    for (const float gain : {3.0f, 5.0f, 8.0f})
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b) {
                // LEAD and BUZZ: LEAD follows the Soldano SLO-100 (R103), which is itself closer to BUZZ than that bound.
                if (a == LEAD && b == BUZZ) continue;
                const auto [ok, text] = apart(a, b, gain, fresh);
                check(ok, juce::String(names[a]) + " and " + names[b] + " at Gain " + num(gain, 0), text);
            }
    {
        const auto [ok, text] = apart(LEAD, BUZZ, 5.0f, {Engine::BuzzLaw::legacy, Engine::LeadLaw::legacy});
        check(!ok, "the bound tells the old LEAD and BUZZ apart from different amps", text);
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
        const double lead = held(LEAD, gain, fresh), was = held(LEAD, gain, {Engine::BuzzLaw::legacy, Engine::LeadLaw::legacy}), rhythm = held(RHYTHM, gain, fresh);
        check(lead >= std::max(was, rhythm) - 0.1, "LEAD holds it no less than before and than RHYTHM, Gain " + num(gain, 0), num(lead) + " dB, before " + num(was) + ", RHYTHM " + num(rhythm));
    }
    // One loudness: the three driven amps on the riff.
    std::array<double, 4> level{};
    for (int c = 0; c < 4; ++c) level[static_cast<size_t>(c)] = rmsDb(amp(x, c, 5.0f, fresh), 0, x.size());
    std::cout << "level: " << level[0] << " " << level[1] << " " << level[2] << " " << level[3] << "\n";

    const Law law{"LEAD", LEAD, {Engine::BuzzLaw::mzero, Engine::LeadLaw::singing}, {Engine::BuzzLaw::mzero, Engine::LeadLaw::legacy}, "ampLeadLaw", "singing",
                  {-1.803, 0.076, 6.227, 10.581, 10.616, 7.821, 11.190, 8.963, 1.799, 0.843, -0.096, -2.416, -1.769, -1.284, -2.754, -2.837, -4.632, -5.994, -7.792, -10.103, -16.635}, -21.555,
                  {5.091, 4.592, 6.142, 7.169, 5.549, 1.517, 3.630, 1.541, -2.023, 0.014, -0.595, -3.141, -2.613, -0.354, -0.778, -2.649, -2.131, -3.636, -4.750, -5.622, -6.954}, -23.439,
                  {3, 6, 13}};
    checkEngine(law);
    checkState(law);
    checkRhythmKnobs();
    checkCleanTwin();
    return finish();
}
