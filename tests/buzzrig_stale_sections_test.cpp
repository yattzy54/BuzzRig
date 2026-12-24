// buzzrig_stale_sections_test — v3 card 07-od-stale and 24-mute-stale: an effect that was switched off, muted for the tuner or left out by
// the other DRIVE layout in the middle of a note must not play the rest of it when it returns on silence. The real processor, one effect at a time, every switch that acts on it.
//   (no arguments)    the checks; exit 0 = all PASS
//   --table           peak on return for every case, dBFS, no verdict on the exit code
//   --extra           the same for a change of driveSel
//   --layout [dir]    driveLayout there and back under a sine: largest sample step over 16 phases, raw float dumps of phase 0
//   --mute-bench      cost of the block that mutes for the tuner, everything on, against the blocks around it
//   --jump [dir]      return under a steady 110 Hz sine: largest sample step over 16 phases; dir = raw float dumps of phase 0
//   --bench           cost of a block with the pair off, and of the block that switches it off
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"
#include "buzzrig/dsp/NamAmpEngine.h"

#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
std::atomic<long long> g_allocs{0};
thread_local bool g_armed = false;
}
void* operator new(std::size_t n) {
    if (g_armed) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
constexpr double kLimitDb = -90.0;
int g_pass = 0, g_fail = 0;
void check(bool ok, const std::string& name, const std::string& detail = {}) {
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s%s%s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : "  [", detail.c_str(), detail.empty() ? "" : "]");
}
double db(double v) { return v > 1.0e-15 ? 20.0 * std::log10(v) : -300.0; }
std::string num(double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }

using Settings = std::vector<std::pair<std::string, float>>;
struct Way { std::string name; std::string id; float on = 1.0f, off = 0.0f; };
struct Case {
    std::string name;
    Settings knobs;            // everything the effect needs besides its own switch
    std::string onId; float on = 1.0f, off = 0.0f;
    std::vector<Way> ways;     // besides its own switch
    bool ownSwitch = true;     // false: only the section switches it (Amp, EQ, Cab)
    bool old = false;          // a project from before 10-eq-bypass and 13-fx-tails: the Pre-EQ goes off with MOD, OFF cuts the tails
};

std::vector<Case> cases() {
    const Way pre{"preFxSecOn", P::kPreFxSecOn}, pitch{"pitchSecOn", P::kPitchSecOn}, post{"postFxSecOn", P::kPostFxSecOn};
    const Way drive{"secDriveOn", P::kSecDriveOn}, mod{"secModOn", P::kSecModOn}, sPre{"secPreFxOn", P::kSecPreFxOn}, sPitch{"secPitchOn", P::kSecPitchOn};
    std::vector<Case> c;
    c.push_back({"OD", {{P::kOdDrive, 5.0f}}, P::kOdOn, 1, 0, {drive, pre}});
    c.push_back({"DRT", {}, P::kDrtOn, 1, 0, {drive, pre}});
    c.push_back({"Grind Pre-EQ", {{P::kGrindMode, 0.0f}}, P::kGrindOn, 1, 0, {drive, pre}});
    c.push_back({"Grind", {{P::kGrindMode, 1.0f}}, P::kGrindOn, 1, 0, {drive, pre}});
    c.push_back({"Grind Tight Mid", {{P::kGrindMode, 2.0f}}, P::kGrindOn, 1, 0, {drive, pre}});
    const Settings studio{{P::kDriveLayout, 1.0f}};
    auto sel = [&](float k) { auto s = studio; s.push_back({P::kDriveSel, k}); return s; };
    c.push_back({"OD, Studio", sel(0), P::kOdOn, 1, 0, {drive, pre}});
    c.push_back({"DRT, Studio", sel(1), P::kDrtOn, 1, 0, {drive, pre}});
    c.push_back({"Grind, Studio", sel(2), P::kGrindOn, 1, 0, {drive, pre}});
    c.push_back({"Fuzz, Studio", sel(3), P::kFuzzOn, 1, 0, {drive, pre}});
    c.push_back({"HM-2, Studio", studio, P::kHm2On, 1, 0, {drive, pre}});
    c.push_back({"Phaser", {{P::kPhsrFb, 8.0f}}, P::kPhsrOn, 1, 0, {mod, pre}});
    c.push_back({"Flanger", {{P::kFlangerFeedback, 100.0f}, {P::kFlangerMix, 100.0f}}, P::kFlangerOn, 1, 0, {mod, pre}});
    c.push_back({"Chorus", {{P::kChrFb, 6.0f}}, P::kChrOn, 1, 0, {mod, pre}});
    c.push_back({"Pre-EQ", {{P::kPreEqGain[0], 12.0f}, {P::kPreEqQ[0], 8.0f}, {P::kPreEqGain[1], 12.0f}}, P::kPreEqOn, 1, 0, {}});
    c.push_back({"Pre-EQ, old project", c.back().knobs, P::kPreEqOn, 1, 0, {mod, pre}, true, true});
    c.push_back({"WOW", {{P::kWowPedal, 60.0f}}, P::kWowOn, 1, 0, {sPitch, pitch}});
    c.push_back({"OCT", {}, P::kOctOn, 1, 0, {sPitch, pitch}});
    c.push_back({"SUB", {}, P::kSubLevel, 100, 0, {sPitch, pitch}});
    c.push_back({"AIR", {}, P::kAirMix, 100, 0, {sPitch, pitch}});
    c.push_back({"Compressor VCA", {{P::kCompThresh, -40.0f}, {P::kCompMix, 100.0f}}, P::kCompOn, 1, 0, {sPre, pitch}});
    c.push_back({"Compressor Opt", {{P::kCompMode, 1.0f}, {P::kCompThresh, -40.0f}, {P::kCompMix, 100.0f}}, P::kCompOn, 1, 0, {sPre, pitch}});
    Settings tg{{P::kTgTrigger, 1.0f}, {P::kTgMix, 100.0f}};
    for (int k = 1; k < 32; k += 2) tg.push_back({P::kTgStep[k], 0.0f});
    c.push_back({"Trance Gate", tg, P::kTgOn, 1, 0, {sPre, pitch}});
    const char* amps[4] = {"Amp CLEAN", "Amp RUST", "Amp HOT", "Amp BUZZ"};
    for (int k = 0; k < 4; ++k)
        c.push_back({amps[k], {{P::kAmpChannel, static_cast<float>(k)}}, P::kAmpSecOn, 1, 0, {{"ampSecOn", P::kAmpSecOn}}, false});
    const char* eqs[4] = {"EQ Classic", "EQ API", "EQ SSL", "EQ Neve"};
    const Settings eqKnobs[4] = {{{P::kEqBand[1], 12.0f}, {P::kEqBand[4], 9.0f}}, {{P::kApiLfGain, 12.0f}, {P::kApiHmfGain, 9.0f}},
                                 {{P::kSslLfGain, 12.0f}, {P::kSslHmfGain, 9.0f}}, {{P::kNeveLfGain, 12.0f}, {P::kNeveInput, 12.0f}}};
    for (int k = 0; k < 4; ++k)
        for (int end = 0; end < 2; ++end) {
            auto s = eqKnobs[k];
            s.push_back({P::kEqMode, static_cast<float>(k)});
            s.push_back({P::kEqPosition, static_cast<float>(end)});
            c.push_back({std::string(eqs[k]) + (end ? ", end" : ", pre-cab"), s, P::kEqSecOn, 1, 0, {{"eqSecOn", P::kEqSecOn}}, false});
        }
    c.push_back({"Cab A+B", {}, P::kCabSecOn, 1, 0, {{"cabSecOn", P::kCabSecOn}}, false});
    c.push_back({"Cab A, 20 ms", {{P::kCabBOn, 0.0f}, {P::kCabADelay, 20.0f}, {P::kCabSecOn, 1.0f}}, P::kCabAOn, 1, 0, {{"cabSecOn", P::kCabSecOn}}});
    c.push_back({"Glitch", {{P::kGlitchMode, 1.0f}, {P::kGlitchChaos, 100.0f}}, P::kGlitchBypass, 0, 1, {}});
    c.push_back({"Grain Cloud", {{P::kCloudDensity, 80.0f}, {P::kCloudSpread, 100.0f}, {P::kCloudMix, 100.0f}}, P::kCloudOn, 1, 0, {}});
    c.push_back({"Bitcrusher", {{P::kCrushBits, 5.0f}, {P::kCrushRate, 2000.0f}}, P::kCrushOn, 1, 0, {}});
    c.push_back({"Radio", {}, P::kRadioBypass, 0, 1, {}});
    c.push_back({"Multivoicer, POST", {}, P::kMvBypass, 0, 1, {}});
    c.push_back({"Multivoicer, PRE", {{P::kMvPosition, 0.0f}}, P::kMvBypass, 0, 1, {}});
    c.push_back({"Doubler", {}, P::kDoublerOn, 1, 0, {}});
    c.push_back({"Doubler, Studio", {{P::kDoublerLayout, 1.0f}}, P::kDoublerOn, 1, 0, {}});
    c.push_back({"Tremolo Harmonic", {{P::kTremMode, 1.0f}, {P::kTremDepth, 100.0f}}, P::kTremOn, 1, 0, {post}});
    const Case ringing[] = {{"Reverse Delay", {{P::kRdlFb, 60.0f}, {P::kRdlMix, 100.0f}, {P::kRdlTime, 200.0f}}, P::kRdlOn, 1, 0, {post}},
                            {"Delay (02a)", {{P::kDlyFb, 70.0f}, {P::kDlyMix, 60.0f}, {P::kDlyTime, 300.0f}}, P::kDlyOn, 1, 0, {post}},
                            {"Reverb", {{P::kRevMix, 60.0f}, {P::kRevDecay, 8.0f}}, P::kRevOn, 1, 0, {post}},
                            {"Shimmer", {{P::kShimmerMix, 60.0f}}, P::kShimmerOn, 1, 0, {post}}};
    for (const auto& x : ringing) {
        c.push_back({x.name + ", old project", x.knobs, x.onId, 1, 0, x.ways, true, true});
        c.push_back({x.name, x.knobs, x.onId, 1, 0, {}, false}); // rings out after OFF (buzzrig_fx_tails_connect_test); the mute still ends it
    }
    c.push_back({"Transpose", {}, P::kTranspose, -5, 0, {}});
    c.push_back({"Transpose HQ", {{P::kPitchHq, 1.0f}}, P::kTranspose, -5, 0, {}});
    c.push_back({"Transpose HQ, 0 st", {}, P::kPitchHq, 1, 0, {}});
    c.push_back({"Chug", {}, P::kChug, 100, 0, {}, false}); // a knob, no switch: at 0 it goes on fading with the time
    c.push_back({"Chug Advanced", {{P::kChugAdvChug, 100.0f}, {P::kChugAdvSubMix, 100.0f}}, P::kChugAdvEngine, 1, 0, {}});
    c.push_back({"Whole rig: OD, HOT, Cab", {{P::kAmpSecOn, 1.0f}, {P::kCabSecOn, 1.0f}, {P::kEqSecOn, 1.0f}}, P::kOdOn, 1, 0, {drive, pre}});
    for (auto& x : c) {
        const bool studioCase = std::any_of(x.knobs.begin(), x.knobs.end(), [](const auto& k) { return k.first == P::kDriveLayout; });
        if (studioCase) {
            x.ways.push_back({"driveLayout", P::kDriveLayout, 1.0f, 0.0f});
        } else if (x.name == "OD" || x.name == "DRT" || x.name.rfind("Grind", 0) == 0) {
            x.knobs.push_back({P::kDriveSel, 3.0f}); // Studio plays the (switched off) Fuzz meanwhile
            x.ways.push_back({"driveLayout", P::kDriveLayout, 0.0f, 1.0f});
        }
        x.ways.push_back({"tunerMute", P::kTunerMute, 0.0f, 1.0f});
    }
    return c;
}

struct Rig {
    double sr;
    int block;
    BuzzRigProcessor p;
    long long pos = 0;
    std::vector<float> out; // both channels, interleaved

    Rig(double rate, int n, const Settings& knobs) : sr(rate), block(n) {
        for (auto* id : {P::kAmpSecOn, P::kCabSecOn, P::kEqSecOn, P::kDoublerOn, P::kOdOn}) set(id, 0.0f);
        set(P::kGateThresh, -96.0f);
        for (const auto& [id, v] : knobs) set(id, v);
    }
    void set(const std::string& id, float v) {
        auto* prm = p.getAPVTS().getParameter(id);
        if (prm == nullptr) { check(false, "parameter " + id); return; }
        prm->setValueNotifyingHost(prm->convertTo0to1(v));
    }
    void makeOld() {
        juce::MemoryBlock m;
        p.getStateInformation(m);
        auto xml = juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
        xml->removeAttribute("preEqLaw");
        xml->removeAttribute("fxTailLaw");
        juce::AudioProcessor::copyXmlToBinary(*xml, m);
        p.setStateInformation(m.getData(), static_cast<int>(m.getSize()));
    }
    void start() {
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        p.performHousekeeping();
    }
    template <typename In>
    void run(double seconds, In&& in) { // whole blocks: every switch falls on a block start
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        for (int left = static_cast<int>(std::lround(seconds * sr / block)); left > 0; --left) {
            for (int i = 0; i < block; ++i) {
                const float v = in(static_cast<double>(pos + i) / sr);
                buf.setSample(0, i, v);
                buf.setSample(1, i, v);
            }
            g_armed = true;
            p.processBlock(buf, midi);
            g_armed = false;
            for (int i = 0; i < block; ++i) { out.push_back(buf.getSample(0, i)); out.push_back(buf.getSample(1, i)); }
            pos += block;
        }
    }
    double peak(std::size_t from) const {
        double m = 0.0;
        for (std::size_t i = from; i < out.size(); ++i) m = std::isfinite(out[i]) ? std::max(m, static_cast<double>(std::abs(out[i]))) : 1.0e9;
        return m;
    }
};
float silence(double) { return 0.0f; }
float note(double t) {
    return static_cast<float>(0.35 * std::exp(-1.5 * t) * (std::sin(2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                                                          + 0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 987.0 * t)));
}

struct Result { double back = 0.0; std::vector<float> played; };
// note, off in the middle of it, silence, on again, silence
Result once(const Case& c, const Way& w, double sr, int block, double pause, bool withEffect = true, bool withNote = true) {
    Rig r(sr, block, c.knobs);
    r.set(c.onId, withEffect ? c.on : c.off);
    if (c.old) r.makeOld();
    r.start();
    withNote ? r.run(0.7, note) : r.run(0.7, silence);
    Result res;
    res.played = r.out;
    if (withEffect || w.id != c.onId) r.set(w.id, w.off);
    r.run(pause, silence);
    const auto from = r.out.size();
    if (withEffect || w.id != c.onId) r.set(w.id, w.on);
    r.run(0.6, silence);
    res.back = db(r.peak(from));
    return res;
}

std::vector<Way> waysOf(const Case& c) {
    auto w = c.ways;
    if (c.ownSwitch) w.insert(w.begin(), Way{"own", c.onId, c.on, c.off});
    return w;
}

void table(bool checks) {
    const double rates[] = {44100.0, 48000.0, 96000.0};
    const int blocks[] = {64, 512};
    const double pauses[] = {0.5, 2.0};
    for (const auto& c : cases()) {
        for (const auto& w : waysOf(c)) {
            double worst[2] = {-300.0, -300.0};
            for (int k = 0; k < 2; ++k)
                for (double sr : rates)
                    for (int b : blocks)
                        if (k == 0 || b == 512) worst[k] = std::max(worst[k], once(c, w, sr, b, pauses[k]).back);
            const auto with = once(c, w, 48000.0, 512, 0.5), without = once(c, w, 48000.0, 512, 0.5, false), mute = once(c, w, 48000.0, 512, 0.5, true, false);
            double diff = 0.0;
            for (std::size_t i = 0; i < with.played.size(); ++i) diff = std::max(diff, static_cast<double>(std::abs(with.played[i] - without.played[i])));
            const std::string detail = num(worst[0]) + " / " + num(worst[1]) + " dBFS; heard " + num(db(diff)) + "; without it " + num(without.back) + "; no note " + num(mute.back);
            const std::string name = c.name + " | " + w.name;
            if (!checks) { std::printf("%s | %s\n", name.c_str(), detail.c_str()); std::fflush(stdout); continue; }
            check(std::max(worst[0], worst[1]) <= kLimitDb, name, detail);
            check(diff > 1.0e-3 && without.back <= kLimitDb && mute.back <= kLimitDb, name + ": the test hears this effect and only it", detail);
        }
        if (g_allocs.exchange(0) != 0) check(false, c.name + ": no operator new in processBlock");
    }
}

void extra() {
    for (const auto& c : cases())
        for (const auto& [id, mine] : c.knobs)
            if (id == P::kDriveSel && c.name.find("Studio") != std::string::npos)
                std::printf("%s | driveSel | %s dBFS\n", c.name.c_str(), num(once(c, {"driveSel", P::kDriveSel, mine, mine > 0 ? 0.0f : 1.0f}, 48000.0, 512, 0.5).back).c_str());
}

const Case& find(const std::vector<Case>& all, const std::string& name) {
    return *std::find_if(all.begin(), all.end(), [&](const Case& c) { return c.name == name; });
}

// Nothing is switched: the state must not be touched, whatever the block length.
void steady() {
    const auto all = cases();
    for (const char* name : {"OD", "DRT", "Grind", "OD, Studio", "Fuzz, Studio", "HM-2, Studio", "Phaser", "Chorus"}) {
        const auto& c = find(all, name);
        std::vector<float> got[2];
        for (int k = 0; k < 2; ++k) {
            Rig r(48000.0, k ? 512 : 64, c.knobs);
            r.set(c.onId, 1.0f);
            r.start();
            r.run(0.512, note);
            got[k] = r.out;
        }
        double d = 0.0;
        for (std::size_t i = 0; i < got[0].size(); ++i) d = std::max(d, static_cast<double>(std::abs(got[0][i] - got[1][i])));
        check(got[0].size() == got[1].size() && db(d) <= kLimitDb, c.name + ": nothing switched, blocks of 64 and 512 sound the same", num(db(d)));
    }
}

// Models: the amp and the pedal clean themselves off the audio thread, given the pause of the card.
double g_clockMs = 0.0;
void models() {
    const auto file = juce::File::createTempFile(".nam");
    juce::File(BUZZRIG_NAM_EXAMPLE_MODEL).copyFileTo(file);
    auto* const clock = buzzrig::NamAmpEngine::wallClockMs;
    buzzrig::NamAmpEngine::wallClockMs = []() noexcept { return g_clockMs; };
    for (bool pedal : {false, true})
        for (double sr : {44100.0, 48000.0, 96000.0})
            for (int block : {64, 512})
                for (double pause : {0.5, 2.0}) {
                    std::vector<float> back[2]; // [1]: without the note. A pedal model has its own constant level (05-pedal-dc)
                    double heard = 0.0;
                    for (int k = 0; k < 2; ++k) {
                        Rig r(sr, block, {{pedal ? P::kPedalNamOn : P::kAmpSecOn, 1.0f}, {P::kAmpUseNam, 1.0f}, {P::kAmpChannel, 0.0f}});
                        std::atomic<bool> done{false};
                        auto onDone = [&done](const juce::String&) { done = true; };
                        if (pedal) r.p.loadPedalNamFileAsync(file, {}, 0, 0, onDone);
                        else r.p.loadNamFileAsync(0, file, {}, 0, 0, "amp", onDone);
                        for (int i = 0; i < 5000 && !done; ++i) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
                        r.start();
                        auto run = [&](double seconds, float (*in)(double)) {
                            for (double t = 0.0; t < seconds - 1.0e-6; t += 0.05) { // the 20 Hz housekeeping
                                r.run(0.05, in);
                                g_clockMs += 50.0;
                                r.p.performHousekeeping();
                            }
                        };
                        run(0.7, k ? silence : note);
                        if (k == 0) heard = r.peak(0);
                        r.set(P::kTunerMute, 1.0f);
                        run(pause, silence);
                        const auto from = r.out.size();
                        r.set(P::kTunerMute, 0.0f);
                        run(0.6, silence);
                        back[k].assign(r.out.begin() + static_cast<std::ptrdiff_t>(from), r.out.end());
                    }
                    double left = 0.0, quiet = 0.0;
                    for (std::size_t i = 0; i < back[0].size(); ++i) {
                        left = std::max(left, static_cast<double>(std::abs(back[0][i] - back[1][i])));
                        quiet = std::max(quiet, static_cast<double>(std::abs(back[1][i])));
                    }
                    check(db(left) <= kLimitDb && heard > 1.0e-3 && (pedal || db(quiet) <= kLimitDb), std::string(pedal ? "NAM pedal" : "NAM amp") + " | tunerMute | " + num(sr) + " / " + std::to_string(block) + " / " + num(pause) + " s",
                          "of the note " + num(db(left)) + " dBFS; without a note " + num(db(quiet)) + "; heard " + num(db(heard)));
                }
    buzzrig::NamAmpEngine::wallClockMs = clock;
    file.deleteFile();
}

// The largest step of the guitar on the way there and back, and what is left of a held note afterwards.
void layout(const char* dir) {
    const double w = 2.0 * juce::MathConstants<double>::pi * 110.0;
    for (const auto& c : cases())
        for (const auto& way : c.ways) {
            if (way.name != "driveLayout" && way.name != "tunerMute") continue;
            double there = 0.0, back = 0.0, plain = 0.0;
            for (int phase = 0; phase < 16; ++phase) {
                auto sine = [&](double t) { return static_cast<float>(0.3 * std::sin(w * t + phase * juce::MathConstants<double>::pi / 8.0)); };
                Rig r(48000.0, 64, c.knobs);
                r.set(c.onId, c.on);
                r.start();
                r.run(0.5, sine);
                auto step = [&](std::size_t from) {
                    double m = 0.0;
                    for (std::size_t i = std::max<std::size_t>(from, 2); i < r.out.size(); ++i) m = std::max(m, static_cast<double>(std::abs(r.out[i] - r.out[i - 2])));
                    return m;
                };
                plain = std::max(plain, step(r.out.size() * 3 / 5));
                auto from = r.out.size();
                r.set(way.id, way.off);
                r.run(0.5, sine);
                there = std::max(there, step(from));
                from = r.out.size();
                r.set(way.id, way.on);
                r.run(0.5, sine);
                back = std::max(back, step(from));
                if (phase == 0 && dir != nullptr) {
                    auto name = c.name + "_" + way.name;
                    for (auto& ch : name) if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
                    if (auto* f = std::fopen((std::string(dir) + "/" + name + ".f32").c_str(), "wb")) {
                        std::fwrite(r.out.data(), sizeof(float), r.out.size(), f);
                        std::fclose(f);
                    }
                }
            }
            std::printf("%s | %s | steady %.4f | there %.4f | back %.4f\n", c.name.c_str(), way.name.c_str(), plain, there, back);
            std::fflush(stdout);
        }
}

void muteBench() {
    for (bool hq : {false, true})
        for (double sr : {48000.0, 96000.0})
            for (int block : {64, 512}) {
                Rig r(sr, block, {{P::kPitchHq, hq ? 1.0f : 0.0f}, {P::kTranspose, -5.0f}, {P::kChug, 60.0f}, {P::kSubLevel, 60.0f}, {P::kCompOn, 1.0f},
                                  {P::kWowOn, 1.0f}, {P::kWowPedal, 60.0f}, {P::kOctOn, 1.0f}, {P::kOct2, 50.0f}, {P::kOdOn, 1.0f}, {P::kDrtOn, 1.0f}, {P::kGrindOn, 1.0f},
                                  {P::kPhsrOn, 1.0f}, {P::kChrOn, 1.0f}, {P::kPreEqOn, 1.0f}, {P::kAmpSecOn, 1.0f}, {P::kEqSecOn, 1.0f}, {P::kCabSecOn, 1.0f},
                                  {P::kDoublerOn, 1.0f}, {P::kTremOn, 1.0f}, {P::kDlyOn, 1.0f}, {P::kRdlOn, 1.0f}, {P::kRevOn, 1.0f}, {P::kShimmerOn, 1.0f}, {P::kLimOn, 1.0f}});
                r.start();
                juce::AudioBuffer<float> buf(2, block);
                juce::MidiBuffer midi;
                auto timed = [&] {
                    for (int i = 0; i < block; ++i) { const float v = note(0.001 * i); buf.setSample(0, i, v); buf.setSample(1, i, v); }
                    const auto a = std::chrono::steady_clock::now();
                    r.p.processBlock(buf, midi);
                    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count();
                };
                std::vector<double> play, edge, muted;
                for (int k = 0; k < 60; ++k) {
                    r.set(P::kTunerMute, 0.0f);
                    for (int i = 0; i < 24000 / block; ++i) play.push_back(timed());
                    r.set(P::kTunerMute, 1.0f);
                    edge.push_back(timed());
                    for (int i = 0; i < 12000 / block; ++i) muted.push_back(timed());
                }
                for (auto* v : {&play, &edge, &muted}) std::sort(v->begin(), v->end());
                auto at = [](const std::vector<double>& v, double q) { return v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))]; };
                std::printf("%s | %.0f / %d | budget %.0f us | playing: median %.1f p99 %.1f | the block that mutes: median %.1f p90 %.1f | muted: median %.1f p99 %.1f\n",
                            hq ? "HQ" : "live", sr, block, 1.0e6 * block / sr, at(play, 0.5), at(play, 0.99), at(edge, 0.5), at(edge, 0.9), at(muted, 0.5), at(muted, 0.99));
                std::fflush(stdout);
            }
}

// HM-2 belongs to the Studio layout: in Legacy its switch must change nothing.
void hm2Legacy() {
    Case c{"HM-2, Legacy", {}, P::kHm2On, 1, 0, {}};
    const auto a = once(c, {"preFxSecOn", P::kPreFxSecOn}, 48000.0, 512, 0.5), b = once(c, {"preFxSecOn", P::kPreFxSecOn}, 48000.0, 512, 0.5, false);
    check(a.played == b.played && a.back <= kLimitDb, "HM-2 does not run in Legacy, nothing to return", num(a.back));
}

// Off is still a hard bypass: from the first sample the output is that of the pair being off all the time.
void hardBypass() {
    for (const char* which : {"OD", "OD, Studio", "Chorus"}) {
        for (const auto& c : cases()) {
            if (c.name != which) continue;
            std::vector<float> got[2];
            for (int k = 0; k < 2; ++k) {
                Rig r(48000.0, 512, c.knobs);
                r.set(c.onId, 1.0f);
                if (k) r.set(P::kPreFxSecOn, 0.0f);
                r.start();
                r.run(0.3, note);
                r.set(P::kPreFxSecOn, 0.0f);
                const auto from = static_cast<std::ptrdiff_t>(r.out.size());
                r.run(0.3, note);
                got[k].assign(r.out.begin() + from, r.out.end());
            }
            check(got[0] == got[1], c.name + ": preFxSecOn off bypasses from the first sample, bit for bit");
        }
    }
}

void jump(const char* dir) {
    const double w = 2.0 * juce::MathConstants<double>::pi * 110.0;
    for (const auto& c : cases())
        for (const auto& way : waysOf(c)) {
            if (way.name != "preFxSecOn" && way.name != "cabSecOn") continue;
            for (double sr : {44100.0, 48000.0}) {
                double steady = 0.0, back = 0.0;
                for (int phase = 0; phase < 16; ++phase) {
                    auto sine = [&](double t) { return static_cast<float>(0.3 * std::sin(w * t + phase * juce::MathConstants<double>::pi / 8.0)); };
                    Rig r(sr, 64, c.knobs);
                    r.set(c.onId, c.on);
                    r.start();
                    r.run(0.5, sine);
                    auto step = [&](std::size_t from) {
                        double m = 0.0;
                        for (std::size_t i = std::max<std::size_t>(from, 2); i < r.out.size(); ++i) m = std::max(m, static_cast<double>(std::abs(r.out[i] - r.out[i - 2])));
                        return m;
                    };
                    steady = std::max(steady, step(r.out.size() * 3 / 5));
                    r.set(way.id, way.off);
                    r.run(0.5, sine);
                    const auto from = r.out.size();
                    r.set(way.id, way.on);
                    r.run(0.2, sine);
                    back = std::max(back, step(from));
                    if (phase == 0 && dir != nullptr) {
                        auto name = c.name + "_" + way.name + "_" + num(sr);
                        for (auto& ch : name) if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
                        if (auto* f = std::fopen((std::string(dir) + "/" + name + ".f32").c_str(), "wb")) {
                            std::fwrite(r.out.data() + from, sizeof(float), r.out.size() - from, f);
                            std::fclose(f);
                        }
                    }
                }
                std::printf("%s | %s | %.0f | steady %.4f | back %.4f\n", c.name.c_str(), way.name.c_str(), sr, steady, back);
                std::fflush(stdout);
            }
        }
}

void bench() {
    for (const char* which : {"OD", "OD, Studio", "Chorus", "Cab A+B"})
        for (const auto& c : cases()) {
            if (c.name != which) continue;
            const std::string id = c.onId == P::kCabSecOn ? P::kCabSecOn : P::kPreFxSecOn;
            for (double sr : {48000.0, 96000.0}) {
                Rig r(sr, 64, c.knobs);
                r.set(c.onId, 1.0f);
                r.start();
                r.run(0.3, note);
                juce::AudioBuffer<float> buf(2, 64);
                juce::MidiBuffer midi;
                auto timed = [&] {
                    for (int i = 0; i < 64; ++i) { const float v = note(0.001 * i); buf.setSample(0, i, v); buf.setSample(1, i, v); }
                    const auto a = std::chrono::steady_clock::now();
                    r.p.processBlock(buf, midi);
                    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count();
                };
                std::vector<double> off, edge;
                for (int k = 0; k < 40; ++k) {
                    r.set(id, 1.0f);
                    for (int i = 0; i < 20; ++i) timed();
                    r.set(id, 0.0f);
                    edge.push_back(timed());
                    for (int i = 0; i < 300; ++i) timed();
                    for (int i = 0; i < 500; ++i) off.push_back(timed());
                }
                std::sort(off.begin(), off.end());
                std::sort(edge.begin(), edge.end());
                std::printf("%s | %.0f | off: median %.3f p99 %.3f us | the block that switches off: median %.3f max %.3f us\n",
                            c.name.c_str(), sr, off[off.size() / 2], off[off.size() * 99 / 100], edge[edge.size() / 2], edge.back());
            }
        }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--table") { table(false); return 0; }
    if (mode == "--extra") { extra(); return 0; }
    if (mode == "--layout") { layout(argc > 2 ? argv[2] : nullptr); return 0; }
    if (mode == "--mute-bench") { muteBench(); return 0; }
    if (mode == "--jump") { jump(argc > 2 ? argv[2] : nullptr); return 0; }
    if (mode == "--bench") { bench(); return 0; }
    table(true);
    steady();
    models();
    hm2Legacy();
    hardBypass();
    check(g_allocs.load() == 0, "no operator new in processBlock");
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
