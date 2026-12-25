// buzzrig_pedal_chain_test — v3 card 05-nam-pedal-chain, the engine: four NAM pedals in series, their order apart from their
// contents. argv: [--threads] (N6, N7, N9 only: for TSan), [--bench [model.nam ...]].
// N1 pedal 0 alone is the Pedal NAM there was, bit for bit. N2 2-4 pedals in any order equal separate engines in a row, each
//    pedal with its own trims. N3 pedals that are off or empty change nothing and are not computed.
// N4 on, off, load, clear and a new order under a tone: no step above 1.25 x the largest of dry, before and after, at the
//    output of the pedal that changes; in front of others the change is that of Pedal NAM, sample for sample.
// N5 an order that is not heard is taken at once. N6 all slots change together, no housekeeping: nothing lost, the last pick
//    plays. N7 prepare(), reset() and a pause during a change. N8 delay = sum of the reported ones. N9 picks, orders and
//    housekeeping on threads of their own. Everywhere: 0 allocations and frees on the audio thread.
#include <juce_core/juce_core.h>

#include "buzzrig/dsp/NamAmpEngine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

static thread_local bool gArmed = false;
static std::atomic<long> gAllocs{0}, gLive{0}; // gAllocs: of the armed thread
static void* take(std::size_t n) { if (gArmed) ++gAllocs; ++gLive; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
static void give(void* p) noexcept { if (p == nullptr) return; if (gArmed) ++gAllocs; --gLive; std::free(p); }
void* operator new(std::size_t n) { return take(n); }
void* operator new[](std::size_t n) { return take(n); }
void operator delete(void* p) noexcept { give(p); }
void operator delete[](void* p) noexcept { give(p); }
void operator delete(void* p, std::size_t) noexcept { give(p); }
void operator delete[](void* p, std::size_t) noexcept { give(p); }

using buzzrig::AmpChannelParams;
using buzzrig::NamAmpEngine;
using Order = NamAmpEngine::PedalOrder;
using Params = std::array<NamAmpEngine::PedalParams, NamAmpEngine::kNumPedals>;
using Signal = std::vector<float>;

namespace {
int gFail = 0, gRun = 0;
void check(bool ok, const std::string& what) {
    ++gRun;
    if (!ok) { ++gFail; std::cout << "FAIL  " << what << "\n"; }
}
const juce::File kNone;
juce::File example(const char* name) { return juce::File(BUZZRIG_NAM_MODELS).getChildFile(name); }
juce::File writeLinear(const juce::File& dir, const char* name, const char* weights, int taps, double rate) {
    const auto f = dir.getChildFile(juce::String(name) + ".nam");
    f.replaceWithText("{\"version\":\"0.5.4\",\"architecture\":\"Linear\",\"config\":{\"receptive_field\":" + juce::String(taps)
                      + ",\"bias\":false},\"weights\":[" + weights + "],\"sample_rate\":" + juce::String(rate, 1) + "}");
    return f;
}

float toneAt(size_t n, double sr) { return 0.2f * static_cast<float>(std::sin(6.283185307179586 * 110.0 * static_cast<double>(n) / sr)); }

struct Chain {
    NamAmpEngine e;
    Params p;
    double sr;
    int size;
    bool stereo;
    Signal in[2], out[2];
    size_t pos = 0;
    long heap = 0;
    juce::AudioBuffer<float> buf;
    Chain(double rate, int block, bool st = true) : sr(rate), size(block), stereo(st), buf(2, block) {
        e.prepare(rate, block);
    }
    void put(int pedal, const juce::File& f) {
        if (f == kNone) e.clearPedalModel(pedal);
        else check(e.loadPedalModel(pedal, f).isEmpty(), "load " + f.getFileName().toStdString());
    }
    // A tone, unless `source` holds the two channels. Blocks of `size`, or of `sizes` in turn.
    void play(double seconds, const Signal* source = nullptr, bool oldCall = false, const std::vector<int>& sizes = {}) {
        size_t k = 0;
        for (const auto end = pos + static_cast<size_t>(seconds * sr); pos < end;) {
            const int n = sizes.empty() ? size : sizes[k++ % sizes.size()];
            if (n > buf.getNumSamples()) buf.setSize(2, n);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) {
                    const auto at = pos + static_cast<size_t>(i);
                    buf.setSample(c, i, source == nullptr ? toneAt(at, sr) : at < source[c].size() ? source[c][at] : 0.0f);
                }
            juce::AudioBuffer<float> b(buf.getArrayOfWritePointers(), 2, n);
            const long before = gAllocs;
            gArmed = true;
            if (oldCall) e.processPedal(b, p[0].inputDb, p[0].outputDb, false, stereo, p[0].on);
            else e.processPedals(b, p, false, stereo);
            e.skipped(n);
            gArmed = false;
            heap += gAllocs - before;
            for (int c = 0; c < 2; ++c) out[c].insert(out[c].end(), b.getReadPointer(c), b.getReadPointer(c) + n);
            pos += static_cast<size_t>(n);
        }
    }
    double step(size_t from) const {
        double m = 0.0;
        for (const auto& y : out)
            for (size_t i = std::max<size_t>(from, 1); i < y.size(); ++i)
                m = std::max(m, std::isfinite(y[i]) ? std::abs(double(y[i]) - y[i - 1]) : 1.0e9);
        return m;
    }
};
bool same(const Chain& a, const Chain& b) { return a.out[0] == b.out[0] && a.out[1] == b.out[1]; }
double difference(const Chain& a, const Chain& b, size_t last) {
    double d = 0.0;
    for (int c = 0; c < 2; ++c)
        for (size_t i = 1; i <= last; ++i) d = std::max(d, std::abs(double(a.out[c][a.out[c].size() - i]) - b.out[c][b.out[c].size() - i]));
    return d;
}
double dB(double x) { return 20.0 * std::log10(std::max(x, 1.0e-15)); }

struct Setup {
    std::vector<juce::File> models; // of pedals 0..3
    Order order{0, 1, 2, 3};
    Params p;
};
std::string text(const Order& o) { std::string s; for (int k : o) s += std::to_string(k); return s; }
std::string at(double sr, int block) { return " @ " + std::to_string(static_cast<int>(sr)) + "/" + std::to_string(block); }

Setup standard() {
    Setup s;
    s.models = {example("lstm.nam"), example("wavenet_a1_standard.nam"), example("A2.nam"), example("wavenet.nam")};
    const float in[] = {3.0f, -2.0f, 1.5f, 0.0f}, out[] = {-1.0f, 2.5f, 0.0f, -4.0f};
    for (size_t k = 0; k < 4; ++k) s.p[k] = {in[k], out[k], true};
    return s;
}
void load(Chain& c, const Setup& s) {
    c.p = s.p;
    check(c.e.setPedalOrder(s.order), "order");
    for (int k = 0; k < 4; ++k)
        if (s.models[static_cast<size_t>(k)] != kNone) c.put(k, s.models[static_cast<size_t>(k)]);
}
// The same pedals as engines of their own, one after the other, each only with the slot there has always been.
void cascade(const Setup& s, double sr, int block, bool stereo, double seconds, Signal (&io)[2]) {
    for (int k : s.order) {
        if (s.models[size_t(k)] == kNone || !s.p[size_t(k)].on) continue;
        Chain one(sr, block, stereo);
        one.p[0] = s.p[size_t(k)];
        one.put(0, s.models[size_t(k)]);
        one.play(seconds, io, true);
        for (int c = 0; c < 2; ++c) io[c] = one.out[c];
    }
}

void steady(double sr) {
    const double seconds = 0.4;
    for (const int block : {1, 64, 512, 4096})
        for (const bool stereo : {true, false}) {
            const auto what = at(sr, block) + (stereo ? " stereo" : " mono");
            Signal x[2];
            for (size_t i = 0; i < static_cast<size_t>(sr); ++i) { x[0].push_back(toneAt(i, sr)); x[1].push_back(0.7f * toneAt(i * 3 / 2, sr)); }
            auto s = standard();
            { // N1
                Chain now(sr, block, stereo), then(sr, block, stereo);
                for (auto* c : {&now, &then}) { c->p[0] = s.p[0]; c->put(0, s.models[1]); }
                for (const bool on : {true, false, true}) {
                    now.p[0].on = then.p[0].on = on;
                    now.play(0.1, x);
                    then.play(0.1, x, true);
                }
                now.put(0, s.models[2]); then.put(0, s.models[2]);
                now.play(0.2, x); then.play(0.2, x, true);
                check(same(now, then), "N1 pedal 0 alone" + what);
                check(now.heap == 0 && then.heap == 0, "N1 heap" + what);
            }
            if (block == 1 && sr != 48000.0) continue;
            int variant = 0;
            for (const Order& order : {Order{0, 1, 2, 3}, Order{3, 2, 1, 0}, Order{1, 3, 0, 2}, Order{2, 0, 3, 1}})
                for (const int used : {4, 3, 2}) {
                    auto v = s;
                    v.order = order;
                    if (block == 1 && variant++ >= 3) continue;
                    if (used <= 3) v.p[size_t(variant % 4)].on = false; // N3: off,
                    if (used == 2) v.models[size_t((variant + 1) % 4)] = kNone; // empty
                    if (block != 1) ++variant;
                    Chain all(sr, block, stereo);
                    load(all, v);
                    all.play(seconds, x);
                    Signal io[2] = {x[0], x[1]};
                    cascade(v, sr, block, stereo, seconds, io);
                    double d = 0.0;
                    for (int c = 0; c < 2; ++c)
                        for (size_t i = 0; i < all.out[c].size(); ++i) d = std::max(d, std::abs(double(all.out[c][i]) - io[c][i]));
                    check(dB(d) <= -100.0, "N2 " + std::to_string(used) + " pedals, order " + text(order) + ": " + std::to_string(dB(d)) + " dBFS" + what);
                    check(all.heap == 0, "N2 heap" + what);
                }
        }
    // Host blocks of any length, longer than prepared too: the same sound.
    const auto s = standard();
    Chain a(sr, 512), b(sr, 512);
    load(a, s); load(b, s);
    a.play(0.4); b.play(0.4, nullptr, false, {1, 700, 64, 37, 2048, 5});
    double d = 0.0;
    for (size_t i = 0; i < std::min(a.out[0].size(), b.out[0].size()); ++i) d = std::max(d, std::abs(double(a.out[0][i]) - b.out[0][i]));
    check(dB(d) <= -80.0, "N2 blocks of any length: " + std::to_string(dB(d)) + " dBFS" + at(sr, 512));
    check(b.heap == 0, "N2 heap, blocks of any length");
}

double steadyStep(const Setup& s, double sr) {
    static std::map<std::string, double> cache;
    std::string key = std::to_string(sr) + text(s.order);
    for (size_t k = 0; k < 4; ++k) key += s.p[k].on && s.models[k] != kNone ? s.models[k].getFileName().toStdString() : "-";
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    Chain c(sr, 512, false);
    load(c, s);
    c.play(0.4);
    return cache[key] = c.step(static_cast<size_t>(0.3 * sr));
}
// The same change in the pedals as engines of their own in a row (cascade): how Pedal NAM changes since 05-pedal-swap.
void changedCascade(const Setup& from, const Setup& to, double sr, int block, double before, double after, Signal (&io)[2]) {
    for (int pedal : from.order) {
        const auto k = static_cast<size_t>(pedal);
        Chain one(sr, block);
        one.p[0] = from.p[k];
        if (from.models[k] != kNone) one.put(0, from.models[k]);
        one.play(before, io, true);
        one.p[0] = to.p[k];
        if (to.models[k] != from.models[k]) one.put(0, to.models[k]);
        one.play(after, io, true);
        for (int c = 0; c < 2; ++c) io[c] = one.out[c];
    }
}

double gWorst = 0.0;
std::string gWorstAt;
void changes(double sr, int block) {
    const double dry = 0.2 * 6.283185307179586 * 110.0 / sr;
    const auto s = standard();
    const bool stereo = block == 64;
    // Any pedal, also in front of high-gain ones: the change is, sample for sample, the one of Pedal NAM. What the next pedals make
    // of it is their answer to a new input, as that of an amp is; the step at the end of the chain says nothing about a click then.
    const auto alike = [&](const Setup& from, const Setup& to, const std::string& what) {
        if (block == 512) return; // 64 and 4096 are on either side
        Chain c(sr, block);
        load(c, from);
        c.play(0.15);
        c.p = to.p;
        for (int k = 0; k < 4; ++k)
            if (to.models[size_t(k)] != from.models[size_t(k)]) c.put(k, to.models[size_t(k)]);
        c.play(0.1);
        Signal io[2];
        for (size_t i = 0; i < c.pos; ++i) io[0].push_back(toneAt(i, sr));
        io[1] = io[0];
        changedCascade(from, to, sr, block, 0.15, 0.1, io);
        double d = 0.0;
        for (size_t i = 0; i < c.pos; ++i) d = std::max(d, std::abs(double(c.out[0][i]) - io[0][i]));
        check(dB(d) <= -100.0, "N4 " + what + " as Pedal NAM does it: " + std::to_string(dB(d)) + " dBFS" + at(sr, block));
        check(c.heap == 0, "N4 heap, " + what + at(sr, block));
    };
    const auto one = [&](const Setup& from, const Setup& to, const std::string& what) {
        Chain c(sr, block, stereo);
        load(c, from);
        c.play(0.25);
        const auto start = c.out[0].size();
        c.p = to.p;
        c.e.setPedalOrder(to.order);
        for (int k = 0; k < 4; ++k)
            if (to.models[size_t(k)] != from.models[size_t(k)]) c.put(k, to.models[size_t(k)]);
        c.play(0.2);
        double before = 0.0; // a pedal passes through its own input when its model changes
        if (from.order == to.order) { auto v = from; v.p[size_t(from.order[3])].on = false; before = steadyStep(v, sr); }
        const double ratio = c.step(start) / std::max({dry, steadyStep(from, sr), steadyStep(to, sr), before});
        if (ratio > gWorst) { gWorst = ratio; gWorstAt = what + at(sr, block); }
        check(ratio <= 1.25, "N4 " + what + ": step " + std::to_string(ratio) + " x steady" + at(sr, block));
        check(c.heap == 0, "N4 heap, " + what + at(sr, block));
        // Behind a rate converter the cores take the tone at other instants than in an engine it is compared with, and four in a
        // row make a lot of that: only a new order is judged there, by which of the two orders it is close to.
        if (sr != 48000.0 && from.order == to.order) return;
        c.play(0.3);
        const auto apart = [&](const Setup& s2) {
            Chain ref(sr, block, stereo);
            load(ref, s2);
            while (ref.pos < c.pos) ref.play(0.0001);
            double peak = 0.0;
            for (size_t i = ref.out[0].size() / 2; i < ref.out[0].size(); ++i) peak = std::max(peak, std::abs(double(ref.out[0][i])));
            return difference(c, ref, static_cast<size_t>(0.05 * sr)) / peak;
        };
        const double d = apart(to);
        if (sr == 48000.0) check(d <= 0.03, "N4 " + what + ": plays as if it had always been so (" + std::to_string(d) + ")" + at(sr, block));
        else check(d <= 0.5 * apart(from), "N4 " + what + ": the new order plays (" + std::to_string(d) + ")" + at(sr, block));
    };
    for (size_t k = 0; k < 4; ++k) {
        auto base = s; // the pedal that changes is the last one: the output is its own
        std::rotate(base.order.begin(), base.order.begin() + static_cast<long>(k) + 1, base.order.end());
        const auto off = [&](Setup v) { v.p[k].on = false; return v; };
        const auto with = [&](Setup v, const juce::File& m) { v.models[k] = m; return v; };
        const auto n = std::to_string(k);
        one(base, off(base), "off " + n);
        one(off(base), base, "on " + n);
        one(base, with(base, s.models[(k + 1) % 4]), "load " + n);
        one(base, with(base, kNone), "clear " + n);
        one(with(base, kNone), base, "load into the empty " + n);
        alike(s, off(s), "off " + n);
        alike(s, with(s, s.models[(k + 1) % 4]), "load " + n);
        alike(s, with(s, kNone), "clear " + n);
    }
    { auto v = s; v.models = {s.models[3], s.models[2], s.models[1], s.models[0]}; alike(s, v, "four models at once"); }
    for (const Order& order : {Order{1, 0, 2, 3}, Order{3, 2, 1, 0}, Order{0, 2, 3, 1}, Order{0, 1, 3, 2}}) {
        auto v = s;
        v.order = order;
        one(s, v, "order " + text(order));
        v.models = {s.models[3], s.models[2], s.models[1], s.models[0]};
        one(s, v, "order " + text(order) + " and four models at once");
        v = s;
        v.order = order;
        v.p[1].on = false;
        one(s, v, "order " + text(order) + " and one off");
    }
    // Orders in quick succession, in every phase of the fades, back to the first one among them.
    double limit = dry;
    const std::vector<Order> orders{{0, 1, 2, 3}, {1, 0, 2, 3}, {3, 2, 1, 0}, {0, 1, 2, 3}, {2, 3, 0, 1}};
    for (const auto& o : orders) { auto v = s; v.order = o; limit = std::max(limit, steadyStep(v, sr)); }
    for (const double ms : {1.0, 6.0, 17.0, 23.0, 38.0, 52.0}) {
        Chain c(sr, block);
        load(c, s);
        c.play(0.25);
        const auto start = c.out[0].size();
        for (size_t i = 1; i <= 22; ++i) { c.e.setPedalOrder(orders[i % orders.size()]); c.play(ms * 0.001); }
        c.play(0.1);
        const double ratio = c.step(start) / limit;
        if (ratio > gWorst) { gWorst = ratio; gWorstAt = "quick orders" + at(sr, block); }
        check(ratio <= 1.25, "N4 an order every " + std::to_string(int(ms)) + " ms: step " + std::to_string(ratio) + " x steady" + at(sr, block));
    }
}

void notHeard(double sr, int block) {
    auto s = standard();
    s.p[1].on = false;
    s.models[3] = kNone;
    Chain a(sr, block), b(sr, block);
    load(a, s); load(b, s);
    a.play(0.2); b.play(0.2);
    for (const Order& o : {Order{1, 0, 3, 2}, Order{0, 3, 2, 1}, Order{3, 1, 0, 2}}) {
        a.e.setPedalOrder(o);
        a.play(0.07); b.play(0.07);
    }
    check(same(a, b), "N5 only pedals that are off or empty move" + at(sr, block));
    check(a.e.getPedalOrder() == Order{3, 1, 0, 2}, "N5 the order asked for");
    for (const Order& bad : {Order{0, 0, 1, 2}, Order{0, 1, 2, 4}, Order{-1, 1, 2, 3}}) check(!a.e.setPedalOrder(bad), "N5 a wrong order is refused");
    check(a.e.getPedalOrder() == Order{3, 1, 0, 2}, "N5 a wrong order changes nothing");
    check(a.e.loadPedalModel(4, example("lstm.nam")).isNotEmpty() && a.e.loadPedalModel(-1, example("lstm.nam")).isNotEmpty(), "N5 a wrong pedal is refused");
    a.e.clearPedalModel(7);
    check(!a.e.getPedalInfo(9).hasModel && !a.e.isPedalFading(5) && !a.e.isPedalLoadPending(-2), "N5 a wrong pedal is empty");

    Chain dry(sr, block); // everything off: untouched, and no core runs
    s = standard();
    for (auto& p : s.p) p.on = false;
    load(dry, s);
    dry.play(0.1);
    bool clean = true;
    for (size_t i = 0; i < dry.out[0].size(); ++i) clean = clean && dry.out[0][i] == toneAt(i, sr) && dry.out[1][i] == toneAt(i, sr);
    check(clean, "N3 all off: untouched" + at(sr, block));
}

// The pedals and an amp channel change together, more often than there are places for the old models.
void crowded(const juce::File& dir, double sr) {
    const auto a = writeLinear(dir, "a", "0.8,0.3", 2, 48000.0), b = writeLinear(dir, "b", "-0.7,0.2", 2, 48000.0);
    const auto last = writeLinear(dir, "last", "0.6,0.1", 2, 48000.0);
    { Chain warm(sr, 64); for (int k = 0; k < 4; ++k) warm.put(k, a); warm.play(0.05); }
    const long before = gLive;
    {
        Chain c(sr, 64);
        for (auto& p : c.p) p.on = true;
        AmpChannelParams ap;
        juce::AudioBuffer<float> amp(2, 64);
        const auto both = [&](double seconds) {
            for (const auto end = c.pos + static_cast<size_t>(seconds * sr); c.pos < end;) {
                for (int i = 0; i < 64; ++i) for (int ch = 0; ch < 2; ++ch) { amp.setSample(ch, i, toneAt(c.pos + size_t(i), sr)); }
                juce::AudioBuffer<float> x(2, 64);
                x.makeCopyOf(amp);
                const long heap = gAllocs;
                gArmed = true;
                c.e.processPedals(x, c.p, false, true);
                c.e.process(amp, 0, ap, true);
                gArmed = false;
                c.heap += gAllocs - heap;
                for (int ch = 0; ch < 2; ++ch) c.out[ch].insert(c.out[ch].end(), x.getReadPointer(ch), x.getReadPointer(ch) + 64);
                c.pos += 64;
            }
        };
        const auto all = [&](const juce::File& f) { for (int k = 0; k < 4; ++k) c.put(k, f); check(c.e.loadNamModel(0, f).isEmpty(), "N6 load"); };
        all(a);
        both(0.2);
        const auto start = c.out[0].size();
        for (int i = 0; i < 40; ++i) { all(i % 2 ? a : b); both(i % 3 == 0 ? 0.02 : 0.08); }
        all(last);
        both(0.1);
        const double most = 0.2 * 6.283185307179586 * 110.0 / sr * std::pow(1.1, 4) * 1.25;
        check(c.step(start) <= most, "N6 no click while the places run out: " + std::to_string(c.step(start) / most) + at(sr, 64));
        for (int i = 0; i < 3; ++i) { c.e.collectGarbage(); both(0.1); }
        Chain ref(sr, 64);
        ref.p = c.p;
        for (int k = 0; k < 4; ++k) ref.put(k, last);
        while (ref.pos < c.pos) ref.play(0.0001);
        check(difference(c, ref, 1000) < 1.0e-4, "N6 the last picks play" + at(sr, 64));
        check(c.heap == 0, "N6 heap" + at(sr, 64));
        for (int k = 0; k < 4; ++k) check(c.e.getPedalInfo(k).filePath == last.getFullPathName(), "N6 slot info");
    }
    { // One place is left and two pedals change at once: the second keeps playing its old model and changes when there is a place.
        const auto twin = writeLinear(dir, "twin", "0.5,0.1", 2, 48000.0), one = writeLinear(dir, "one", "0.5,0.1", 2, 48000.0); // alike
        Chain c(sr, 64);
        for (auto& p : c.p) p.on = true;
        for (int k = 0; k < 4; ++k) c.put(k, one);
        c.play(0.1);
        for (int i = 0; i < 63; ++i) { c.put(0, i % 2 ? one : twin); c.play(0.08); }
        const auto loudest = [&](double seconds) { // peak: these pedals turn it down, so it rises while one is in the dry signal
            float m = 0.0f;
            const auto from = c.out[0].size();
            c.play(seconds);
            for (size_t i = from; i < c.out[0].size(); ++i) m = std::max(m, std::abs(c.out[0][i]));
            return m;
        };
        const float full = loudest(0.1);
        c.p[3].on = false;
        c.play(0.1);
        const float dry1 = loudest(0.1) / full; // one pedal in the dry signal
        c.p[3].on = true;
        c.play(0.2);
        c.put(1, twin); c.put(2, twin);
        const float first = loudest(0.3) / full, after = loudest(0.1) / full;
        check(dry1 > 1.3f, "N6 a pedal in the dry signal can be told" + at(sr, 64));
        check(std::abs(first / dry1 - 1.0f) < 0.03f, "N6 the last place: one pedal changes, " + std::to_string(first / dry1) + at(sr, 64));
        check(std::abs(after - 1.0f) < 0.01f, "N6 the last place: all four are heard, " + std::to_string(after) + at(sr, 64));
        c.e.collectGarbage();
        const float second = loudest(0.3) / full;
        check(std::abs(second / dry1 - 1.0f) < 0.03f, "N6 a place again: the other one changes, " + std::to_string(second / dry1) + at(sr, 64));
        check(c.heap == 0, "N6 heap, one place" + at(sr, 64));
    }
    const long left = gLive - before;
    check(left == 0, "N6 everything is freed (" + std::to_string(left) + " left)" + at(sr, 64));
}

void interrupted(double sr, int block) {
    auto to = standard();
    to.order = {2, 3, 1, 0};
    for (const double after : {0.005, 0.030, 0.050})
        for (const int kind : {0, 1}) {
            Chain c(sr, block), ref(sr, block);
            load(c, standard());
            load(ref, to);
            c.play(0.2);
            c.e.setPedalOrder(to.order);
            c.play(after);
            if (kind == 0) c.e.reset(); else c.e.prepare(sr, block);
            c.pos = 0;
            for (auto& y : c.out) y.clear();
            c.play(0.2); ref.play(0.2);
            const double d = difference(c, ref, c.out[0].size());
            check(d <= 1.0e-5, std::string("N7 ") + std::to_string(d) + " " + (kind == 0 ? "reset()" : "prepare()") + " " + std::to_string(after) + " s into a new order: as a new engine" + at(sr, block));
        }
    Chain c(sr, block), ref(sr, block); // the pedals are not called for a while: the new order is there without a change
    load(c, standard()); load(ref, to);
    c.play(0.2);
    for (int i = 0; i < 4; ++i) c.e.skipped(block);
    c.e.setPedalOrder(to.order);
    c.play(0.6); ref.play(0.6);
    while (ref.pos < c.pos) ref.play(0.0001);
    double peak = 0.0;
    for (float y : ref.out[0]) peak = std::max(peak, std::abs(double(y)));
    check(difference(c, ref, 1000) <= 0.03 * peak, "N7 a new order after a pause" + at(sr, block));
}

// Phase of a soft tone behind the chain against the same models at their own rate, where nothing is converted.
void delay(double sr) {
    const double hz = 300.0;
    const auto phase = [&](double rate, double& reported) {
        Chain c(rate, 64, false);
        const char* names[] = {"lstm.nam", "A2.nam", "wavenet.nam", "lstm.nam"};
        for (int k = 0; k < 4; ++k) {
            c.p[size_t(k)] = {0.0f, 0.0f, k != 2}; // the one that is off does not count
            c.put(k, example(names[k]));
            if (k != 2) reported += c.e.getPedalInfo(k).resamplerLatency;
        }
        Signal x[2];
        for (size_t i = 0; i < static_cast<size_t>(rate); ++i) x[0].push_back(0.01f * static_cast<float>(std::sin(6.283185307179586 * hz * double(i) / rate)));
        x[1] = x[0];
        c.play(0.5, x);
        double re = 0.0, im = 0.0;
        for (size_t i = c.pos - static_cast<size_t>(0.1 * rate); i < c.pos; ++i) {
            const double w = 6.283185307179586 * hz * double(i) / rate;
            re += c.out[0][i] * std::cos(w); im += c.out[0][i] * std::sin(w);
        }
        return std::atan2(re, im);
    };
    double none = 0.0, reported = 0.0;
    const double here = phase(sr, reported), own = phase(48000.0, none);
    const double period = sr / hz;
    const double wrapped = std::remainder(own - here, 6.283185307179586) / (6.283185307179586 * hz) * sr;
    const double measured = reported + std::remainder(wrapped - reported, period);
    std::cout << "N8 delay at " << sr << ": " << measured << ", reported " << reported << "\n";
    check(none == 0.0 && std::abs(measured - std::round(reported)) <= 1.0, "N8 delay " + std::to_string(measured) + ", reported " + std::to_string(reported) + at(sr, 64));
}

void threads(const juce::File& dir) {
    const auto a = writeLinear(dir, "ta", "0.8,0.1", 2, 48000.0), b = writeLinear(dir, "tb", "-0.7,0.2", 2, 48000.0), l = example("lstm.nam");
    Chain c(48000.0, 64);
    for (int k = 0; k < 4; ++k) { c.p[size_t(k)].on = true; c.put(k, a); }
    c.play(0.1);
    std::atomic<bool> stop{false};
    std::thread loader([&] {
        for (int i = 0; !stop; ++i) {
            if (i % 9 == 8) c.e.clearPedalModel(i % 4); else c.e.loadPedalModel(i % 4, i % 5 == 0 ? l : i % 2 ? a : b);
            if (i % 7 == 0) c.e.setPedalOrder(i % 2 ? Order{3, 1, 0, 2} : Order{0, 1, 2, 3});
            std::this_thread::sleep_for(std::chrono::milliseconds(1 + i % 5));
        }
    });
    std::thread housekeeping([&] { while (!stop) { c.e.collectGarbage(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); } });
    for (int i = 0; i < 1500; ++i) { c.play(0.001); std::this_thread::sleep_for(std::chrono::microseconds(800)); }
    stop = true;
    loader.join();
    housekeeping.join();
    const double limit = 1.25 * 0.2 * 6.283185307179586 * 110.0 / 48000.0;
    check(c.step(1) <= limit, "N9 threads: step " + std::to_string(c.step(1) / limit) + " of the limit");
    check(c.heap == 0, "N9 heap");
}

void bench(const std::vector<juce::File>& models) {
    std::cout << "block time as % of its budget; mono input (the default) runs one core a model, stereo two; amp = NAM in the amp channel; + N = pedals that are on, four are loaded; change = four pedals and the amp get other models\n";
    for (const bool stereo : {false, true})
    for (const double sr : {48000.0, 96000.0})
        for (const int block : {32, 64, 512})
            for (int pedals = 0; pedals <= 5; ++pedals) { // 5: four while everything changes
                NamAmpEngine e;
                e.prepare(sr, block);
                Params p;
                AmpChannelParams ap;
                const auto file = [&](size_t k) { return models[k % models.size()]; };
                for (int k = 0; k < 4; ++k) { // all loaded: one that is off must cost nothing
                    p[size_t(k)].on = k < pedals;
                    p[size_t(k)].outputDb = -12.0f;
                    check(e.loadPedalModel(k, file(size_t(k))).isEmpty(), "bench load");
                }
                check(e.loadNamModel(0, file(4)).isEmpty(), "bench load");
                juce::AudioBuffer<float> x(2, block);
                size_t pos = 0;
                std::vector<double> times;
                times.reserve(200000);
                const auto run = [&](double seconds, bool keep) {
                    for (const auto end = pos + static_cast<size_t>(seconds * sr); pos < end; pos += static_cast<size_t>(block)) {
                        for (int i = 0; i < block; ++i) for (int c = 0; c < 2; ++c) x.setSample(c, i, toneAt(pos + size_t(i), sr));
                        const auto t = std::chrono::steady_clock::now();
                        { const juce::ScopedNoDenormals off; e.processPedals(x, p, false, stereo); e.process(x, 0, ap, stereo); }
                        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
                        if (keep) times.push_back(took * sr / block * 100.0);
                    }
                };
                run(0.3, false);
                if (pedals < 5) run(3.0, true);
                else for (size_t i = 1; i <= 12; ++i) {
                    for (int k = 0; k < 4; ++k) e.loadPedalModel(k, file(size_t(k) + i));
                    e.loadNamModel(0, file(4 + i));
                    run(0.043, true);
                    run(0.06, false);
                    e.collectGarbage();
                }
                std::sort(times.begin(), times.end());
                const auto q = [&](double f) { return times[static_cast<size_t>(f * static_cast<double>(times.size() - 1))]; };
                std::cout << (stereo ? "stereo " : "mono ") << sr << "/" << block << (pedals < 5 ? " amp + " + std::to_string(pedals) : std::string(" change")) << ": median " << q(0.5) << ", p99 " << q(0.99)
                          << ", max " << times.back() << "\n";
            }
}
} // namespace

int main(int argc, char** argv) {
    std::vector<juce::File> benchModels;
    bool benching = false, shortRun = false;
    for (int i = 1; i < argc; ++i) {
        if (juce::String(argv[i]) == "--bench") benching = true;
        else if (juce::String(argv[i]) == "--threads") shortRun = true;
        else benchModels.push_back(juce::File(juce::String(argv[i])));
    }
    if (benching) {
        bench(benchModels.empty() ? std::vector<juce::File>{example("wavenet_a1_standard.nam")} : benchModels);
        return gFail == 0 ? 0 : 1;
    }
    const auto dir = juce::File::createTempFile("pedal_chain");
    dir.createDirectory();
    if (shortRun) {
        for (const double sr : {44100.0, 48000.0, 96000.0}) crowded(dir, sr);
        interrupted(48000.0, 64);
        threads(dir);
        dir.deleteRecursively();
        std::cout << gRun - gFail << " / " << gRun << "\n";
        return gFail == 0 ? 0 : 1;
    }
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        steady(sr);
        for (const int block : {64, 512}) { notHeard(sr, block); interrupted(sr, block); }
        changes(sr, 64);
        crowded(dir, sr);
        delay(sr);
    }
    changes(96000.0, 512);
    changes(48000.0, 1);
    changes(48000.0, 4096);
    std::cout << "N4 worst step " << gWorst << " x steady: " << gWorstAt << "\n";
    threads(dir);
    dir.deleteRecursively();
    std::cout << gRun - gFail << " / " << gRun << "\n";
    return gFail == 0 ? 0 : 1;
}
