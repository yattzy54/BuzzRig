// splice_unison_test — v3 card 10-wow-heel: SplicePitchEngine coming back to unison (WOW pedal to heel 0 %).
//   * 24 start phases of a 200 Hz sine x five WOW modes x 44.1/48/96 kHz: the level never falls below -3 dB after the pedal
//     has landed (RMS of 5 ms; 10 ms for Sub), no sample step of the return above 1.15 x the steepest slope of the sine, and the head ends
//     on the delay reported to the host (output == delayed input within -80 dB);
//   * the same for a detuned set of notes, a slow stroke, mono and after a return that the pedal has cut short;
//   * a new note picked at any moment of the return: once the head has reached the attack it never goes back in front of it,
//     and the attack is not held up (head position by telemetry, sample by sample);
//   * the return does not depend on the block size, and an engine that stays at unison is an exact delay.
// The pedal law is the one of BuzzRigProcessor: linear, a new setSemitones() every 32 samples. Exit code 0 = all PASS.
#include "dsp/SplicePitchEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kAmp = 0.12589254; // -18 dBFS
constexpr float kModeSt[5] = {24.0f, 12.0f, -12.0f, -24.0f, 7.0f};
const char* const kModeName[5] = {"Blade", "Octave", "Fatso", "Sub", "Fifth"};
constexpr int kPhases = 24;
constexpr double kTail = 0.25; // s after the landing

int gPass = 0, gFail = 0;
void check(bool ok, const std::string& name) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", name.c_str());
    ok ? ++gPass : ++gFail;
}

struct Case { double sr = 48000.0, freq = 200.0, phase = 0.0, stroke = 0.15; int mode = 0, channels = 2; double cutShort = 0.0; std::vector<int> blocks{64}; };
struct Result { double level = 0.0, slope = 0.0, settleMs = 0.0; bool exact = false, finite = true; std::vector<float> y; };

Result run(const Case& c) {
    polypitch::SplicePitchEngine e;
    e.prepare(c.sr, c.channels);
    e.setSemitones(kModeSt[c.mode]);
    e.setMix(1.0f);
    e.reset();
    // cutShort > 0: an earlier return, where the pedal leaves the heel again that many seconds after the landing
    const auto at = [&](double t) { return static_cast<int>(t * c.sr) / 32 * 32; };
    const int start = at(c.cutShort > 0.0 ? 0.9 : 0.25), land = start + static_cast<int>(c.stroke * c.sr);
    const int total = land + static_cast<int>(kTail * c.sr);
    std::vector<float> x(static_cast<size_t>(total)), y(x.size()), r(x.size());
    for (int i = 0; i < total; ++i) x[static_cast<size_t>(i)] = static_cast<float>(kAmp * std::sin(2.0 * kPi * c.freq * i / c.sr + c.phase));
    size_t k = 0;
    for (int pos = 0, left = 0; pos < total;) {
        if (left == 0) left = c.blocks[k++ % c.blocks.size()];
        if (pos % 32 == 0) { // the pedal moves on a fixed grid, whatever the block
            double pedal = std::clamp(static_cast<double>(land - pos) / (land - start), 0.0, 1.0);
            const double t = pos / c.sr - 0.25;
            if (c.cutShort > 0.0 && pos < start)
                pedal = t < 0.15 + c.cutShort ? std::clamp(1.0 - t / 0.15, 0.0, 1.0) : std::min(1.0, (t - 0.15 - c.cutShort) / 0.15);
            e.setSemitones(kModeSt[c.mode] * static_cast<float>(pedal));
        }
        const int n = std::min({left, 32 - pos % 32, total - pos});
        const float* in[2] = {x.data() + pos, x.data() + pos};
        float* out[2] = {y.data() + pos, r.data() + pos};
        e.process(in, out, c.channels, n);
        pos += n;
        left -= n;
    }
    Result res;
    // 5 ms, but at least half a period of the lowest sine
    const int w = static_cast<int>(c.sr * std::max(c.mode == 3 ? 0.010 : 0.005, 0.5 / c.freq));
    const double slope = kAmp * 2.0 * std::sin(kPi * c.freq / c.sr);
    double low = 1e9;
    // Level from 20 ms after the landing (ratio within 2 % of unison). Slope from 45 ms: the return starts once the ratio is
    // within 1e-6 of unison, later than that; before it the head still plays the shifted pitch, a matter of the sweep test.
    const int still = land + static_cast<int>(0.045 * c.sr);
    for (int i = land + static_cast<int>(0.02 * c.sr); i < total; ++i) {
        double s = 0.0;
        if ((i & 7) == 0) {
            for (int j = i - w + 1; j <= i; ++j) s += static_cast<double>(y[static_cast<size_t>(j)]) * y[static_cast<size_t>(j)];
            low = std::min(low, s / w);
        }
        if (i >= still) res.slope = std::max(res.slope, std::abs(static_cast<double>(y[static_cast<size_t>(i)]) - y[static_cast<size_t>(i - 1)]) / slope);
        res.finite = res.finite && std::isfinite(y[static_cast<size_t>(i)]);
    }
    res.level = 10.0 * std::log10(std::max(low, 1e-30) / (0.5 * kAmp * kAmp));
    int lastDiff = land;
    const int lat = e.getLatencySamples();
    for (int i = land; i < total; ++i)
        // the ratio settles exponentially, so the head may rest ~1e-4 samples off the reported delay
        if (std::abs(y[static_cast<size_t>(i)] - x[static_cast<size_t>(i - lat)]) > 1e-4 * kAmp) lastDiff = i;
    res.settleMs = 1000.0 * (lastDiff - land) / c.sr;
    res.exact = lastDiff < total - static_cast<int>(0.1 * c.sr);
    res.y = std::move(y);
    return res;
}

void sweep(const std::string& name, Case c, bool detune = false) {
    int dips = 0, steps = 0;
    double level = 1e9, slope = 0.0, settle = 0.0;
    bool ok = true;
    for (int p = 0; p < kPhases; ++p) {
        Case q = c;
        if (detune) q.freq = c.freq + 0.37 * p;
        else q.phase = 2.0 * kPi * p / kPhases;
        const auto r = run(q);
        dips += r.level < -3.0;
        steps += r.slope > 1.15;
        level = std::min(level, r.level);
        slope = std::max(slope, r.slope);
        settle = std::max(settle, r.settleMs);
        ok = ok && r.exact && r.finite;
    }
    char s[200];
    std::snprintf(s, sizeof s, "%-34s below -3 dB %2d/24, worst %6.2f dB, steps %2d/24, slope x%.3f, on the dry by %.0f ms%s", name.c_str(), dips, level, steps,
                  slope, settle, ok ? "" : ", NOT EXACT");
    check(ok && dips == 0 && steps == 0, s);
}
// A note starts `at` ms after the landing: four times louder (the onset detector sees it), or legato at the same level (it does not).
void newNote(double sr, bool legato) {
    int replays = 0, runs = 0;
    double back = 0.0, late = 0.0;
    const int start = static_cast<int>(0.2 * sr) / 32 * 32, land = start + static_cast<int>(0.15 * sr);
    for (int m = 0; m < 5; ++m)
        for (int p = 0; p < 8; ++p) {
            polypitch::SplicePitchEngine lead; // plays the old note up to the attack; every attack continues from a copy
            lead.prepare(sr, 1);
            lead.setSemitones(kModeSt[m]);
            lead.setMix(1.0f);
            lead.reset();
            auto step = [&](polypitch::SplicePitchEngine& e, int i, double v) {
                if (i % 32 == 0)
                    e.setSemitones(kModeSt[m] * static_cast<float>(std::clamp(static_cast<double>(land - i) / (land - start), 0.0, 1.0)));
                const float x = static_cast<float>(0.5 * v);
                float y = 0.0f;
                const float* in[1] = {&x};
                float* out[1] = {&y};
                e.process(in, out, 1, 1);
            };
            int now = 0;
            for (double at = 40.0; at <= 110.0; at += 2.5) {
                const int attack = land + static_cast<int>(at * 0.001 * sr);
                for (; now < attack; ++now) step(lead, now, 0.25 * std::sin(2.0 * kPi * 200.0 * now / sr + 2.0 * kPi * p / 8));
                auto e = lead;
                bool reached = false, replay = false;
                for (int i = attack; i < attack + static_cast<int>(0.08 * sr); ++i) {
                    const double t = 2.0 * kPi * 330.0 * (i - attack) / sr;
                    step(e, i, legato ? 0.25 * std::sin(t) : std::cos(t));
                    const double ahead = (i - e.getCurrentDelaySamples() - attack) / sr * 1000.0; // ms of the new note already played
                    if (!reached && ahead >= 0.0) { reached = true; late = std::max(late, (i - attack) / sr * 1000.0); }
                    if (reached) { back = std::min(back, ahead); replay = replay || ahead < -0.1; }
                }
                replays += replay || !reached;
                ++runs;
            }
        }
    char s[200];
    std::snprintf(s, sizeof s, "new note during the return, %.0f Hz%s: %d of %d go back in front of the attack (%.2f ms), attack out by %.1f ms", sr,
                  legato ? ", legato" : "", replays, runs, back, late);
    check(replays == 0 && (legato || late <= 3.0), s);
}
} // namespace

int main() {
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int m = 0; m < 5; ++m) {
            Case c;
            c.sr = sr;
            c.mode = m;
            const std::string id = std::string(kModeName[m]) + " " + std::to_string(static_cast<int>(sr));
            sweep(id, c);
            sweep(id + " detuned", c, true);
        }
    for (int m = 0; m < 5; ++m) {
        Case c;
        c.mode = m;
        c.stroke = 2.0;
        sweep(std::string(kModeName[m]) + " slow stroke", c, true);
        c.stroke = 0.15;
        c.channels = 1;
        sweep(std::string(kModeName[m]) + " mono", c, true);
    }
    for (int m = 0; m < 5; ++m)
        for (double cut : {0.075, 0.085}) {
            Case c;
            c.mode = m;
            c.cutShort = cut;
            sweep(std::string(kModeName[m]) + " after a return cut at " + std::to_string(static_cast<int>(1000 * cut)) + " ms", c, true);
        }
    for (int m = 0; m < 5; ++m) {
        Case c;
        c.mode = m;
        bool same = true;
        for (int p = 0; p < kPhases; p += 3) {
            c.phase = 2.0 * kPi * p / kPhases;
            c.blocks = {64};
            const auto ref = run(c).y;
            for (const auto& b : std::vector<std::vector<int>>{{1}, {512}, {4096}, {512, 1, 937, 64, 33, 2048}}) {
                c.blocks = b;
                same = same && run(c).y == ref;
            }
        }
        check(same, std::string(kModeName[m]) + ": same samples at blocks 1/64/512/4096/variable");
    }
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (bool legato : {false, true}) newNote(sr, legato);
    {
        polypitch::SplicePitchEngine e;
        e.prepare(48000.0, 2);
        e.setSemitones(0.0f);
        e.setMix(1.0f);
        e.reset();
        std::vector<float> x(48000), l(x.size()), r(x.size());
        for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(kAmp * std::sin(0.0371 * static_cast<double>(i)));
        const float* in[2] = {x.data(), x.data()};
        float* out[2] = {l.data(), r.data()};
        e.process(in, out, 2, static_cast<int>(x.size()));
        const int lat = e.getLatencySamples();
        bool same = lat == 58;
        for (size_t i = static_cast<size_t>(lat); i < x.size(); ++i) same = same && l[i] == x[i - static_cast<size_t>(lat)] && r[i] == l[i];
        check(same, "constant unison: exact delay of 58 samples");
    }
    std::printf("%d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
