// buzzrig_crush_stage_test — v3 card 26-crush: the Bitcrusher as a ready module (BitcrusherDesc.h, BitcrusherStage.h,
// BitcrusherCard.h) without BuzzRigProcessor. The core has its own test, buzzrig_bitcrusher_test.
//   buzzrig_crush_stage_test                       all checks, exit code 1 on any failure
//   buzzrig_crush_stage_test --png DIR             the same, and pictures of the card
//   buzzrig_crush_stage_test --report FILE.wav...  the same, then loudness and note decay on renders of the rig (no bounds)
//
// Acceptance bounds, fixed before the first run:
//   * parameters: on, bits, rate, mix with the prefix crush_, off by default; read() gives the exact step at every host value;
//   * off, or Mix 0: the buffer bit for bit; switched off while playing: the dry signal bit for bit after 15 ms;
//   * Bits >= 8: Mix 100 = the core bit for bit, any Mix within 1e-6 of it; Bits < 8: the core times makeupDb within 1e-6;
//   * 44.1 / 48 / 96 kHz: blocks 1 / 64 / 512 / 4096 / uneven give the same bits, mono = the left channel;
//   * on / off, Bits, Rate, Mix on a held note: largest step <= 1.25 x the largest steady one of the settings passed;
//   * impulse at once (latency 0); after reset() as new; back on silence: silence; bad values: finite; 0 allocations.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "buzzrig/ui/BitcrusherCard.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

using buzzrig::Bitcrusher;
using buzzrig::BitcrusherStage;
using buzzrig::EffectCard;
namespace card = buzzrig::card;
using Params = BitcrusherStage::Params;
using Buf = std::vector<float>;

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
int g_pass = 0, g_fail = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::printf("%s  %s%s\n", ok ? "PASS" : "FAIL", name.toRawUTF8(), detail.isEmpty() ? "" : ("  [" + detail + "]").toRawUTF8());
    ok ? ++g_pass : ++g_fail;
}

Buf notes(double sr, double seconds, double hz) {
    Buf v(static_cast<std::size_t>(sr * seconds));
    for (std::size_t i = 0; i < v.size(); ++i) {
        const double t = std::fmod(static_cast<double>(i) / sr, 0.25), w = juce::MathConstants<double>::twoPi * hz;
        v[i] = static_cast<float>(0.5 * std::exp(-t * 9.0) * (std::sin(w * t) + 0.4 * std::sin(5.0 * w * t)));
    }
    return v;
}
Buf held(double sr, double seconds, double hz, double phase = 0.0) {
    Buf v(static_cast<std::size_t>(sr * seconds));
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = static_cast<float>(0.3 * std::sin(juce::MathConstants<double>::twoPi * hz * static_cast<double>(i) / sr + phase));
    return v;
}

// block 0: uneven lengths
void run(BitcrusherStage& s, Buf& l, Buf* r, const Params& p, int block, std::size_t from = 0, std::size_t to = std::numeric_limits<std::size_t>::max()) {
    static constexpr int kUneven[] = {37, 512, 1, 200, 700, 64, 333};
    to = std::min(to, l.size());
    for (std::size_t at = from, k = 0; at < to; ++k) {
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block > 0 ? block : kUneven[k % 7]), to - at));
        g_armed = true;
        s.process(l.data() + at, r != nullptr ? r->data() + at : nullptr, n, p);
        g_armed = false;
        at += static_cast<std::size_t>(n);
    }
}
double maxStep(const Buf& v, std::size_t from, std::size_t to) {
    double m = 0.0;
    for (std::size_t i = std::max<std::size_t>(1, from); i < to; ++i) m = std::max(m, std::abs(static_cast<double>(v[i]) - static_cast<double>(v[i - 1])));
    return m;
}
double maxDiff(const Buf& a, const Buf& b, double gain = 1.0) {
    double m = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(static_cast<double>(a[i]) - gain * static_cast<double>(b[i])));
    return m;
}

void testParameters() {
    const auto desc = card::bitcrusherModuleDesc();
    const auto options = card::bitcrusherRegisterOptions(buzzrig::crush::kPrefix, 1);
    card::ParamList list;
    std::string error;
    const bool ok = card::appendModuleParams(list, desc, options, error);
    check(ok && list.size() == 4, "P1 four parameters are registered", error);
    if (!ok || list.size() != 4) return;
    const struct { const char* id; float lo, hi, def; } expected[] = {{buzzrig::crush::kOn, 0, 1, 0}, {buzzrig::crush::kBits, 4, 16, 8},
                                                                      {buzzrig::crush::kRate, 500, 48000, 12000}, {buzzrig::crush::kMix, 0, 100, 100}};
    juce::StringArray wrong;
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& p = *list[i];
        const auto& e = expected[i];
        if (p.paramID != e.id || std::abs(p.convertFrom0to1(0.0f) - e.lo) > 1e-3f || std::abs(p.convertFrom0to1(1.0f) - e.hi) > 1e-2f
            || std::abs(p.convertFrom0to1(p.getDefaultValue()) - e.def) > 0.01f)
            wrong.add(p.paramID);
    }
    check(wrong.isEmpty(), "P2 IDs crush_on, crush_bits, crush_rate, crush_mix; ranges; off, 8 bits, 12 kHz, 100 %", wrong.joinIntoString(" "));

    auto raw = [&](float norm) {
        return [&list, norm](const char* id) {
            for (const auto& p : list) if (p->paramID == id) return p->convertFrom0to1(norm);
            return -1.0f;
        };
    };
    bool exact = true;
    for (int i = 0; i <= 2000; ++i) {
        const auto p = BitcrusherStage::read(raw(static_cast<float>(i) / 2000.0f));
        exact = exact && p.bits == std::round(p.bits * 10.0f) / 10.0f && p.rateHz == std::round(p.rateHz) && p.mix == std::round(p.mix)
                && p.bits >= 4.0f && p.bits <= 16.0f && p.rateHz >= 500.0f && p.rateHz <= 48000.0f && p.on == (i >= 1000);
    }
    check(exact, "P3 read() gives whole steps inside the ranges at every host value");
    const float centre = list[2]->convertFrom0to1(0.5f);
    check(centre > 3500.0f && centre < 7000.0f, "P4 the centre of RATE is near 5 kHz", juce::String(centre, 0));
}

void testSound() {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const juce::String at = " @ " + juce::String(sr / 1000.0, 1) + " kHz";
        const Buf l = notes(sr, 0.7, 82.41), r = notes(sr, 0.7, 110.0);
        juce::StringArray wrong;
        for (const int block : {1, 64, 512, 4096, 0})
            for (const bool off : {true, false}) {
                BitcrusherStage s;
                s.prepare(sr);
                Buf a = l, b = r;
                run(s, a, &b, off ? Params{false, 4.0f, 500.0f, 100.0f} : Params{true, 4.0f, 500.0f, 0.0f}, block);
                if (std::memcmp(a.data(), l.data(), a.size() * sizeof(float)) != 0 || std::memcmp(b.data(), r.data(), b.size() * sizeof(float)) != 0
                    || s.isRunning() == off)
                    wrong.add(juce::String(off ? "off " : "mix 0 ") + juce::String(block));
            }
        check(wrong.isEmpty(), "S1 off or Mix 0: the buffer bit for bit" + at, wrong.joinIntoString("; "));

        juce::StringArray parity, blocks, mono;
        for (const float bits : {4.0f, 4.3f, 5.0f, 6.7f, 8.0f, 11.5f, 16.0f})
            for (const float rate : {500.0f, 7000.0f, 48000.0f})
                for (const float mix : {100.0f, 37.0f}) {
                    const Params p{true, bits, rate, mix};
                    BitcrusherStage s;
                    s.prepare(sr);
                    Buf a = l, b = r;
                    run(s, a, &b, p, 512);
                    Bitcrusher core;
                    core.prepare(sr);
                    Buf ca = l, cb = r;
                    core.process(ca.data(), cb.data(), static_cast<int>(ca.size()), {true, bits, rate, 100.0f});
                    const double g = std::pow(10.0, BitcrusherStage::makeupDb(static_cast<double>(bits)) / 20.0);
                    if (mix < 100.0f)
                        for (auto [c, x] : {std::pair{&ca, &l}, std::pair{&cb, &r}})
                            for (std::size_t i = 0; i < c->size(); ++i)
                                (*c)[i] = static_cast<float>((1.0 - 0.37) * static_cast<double>((*x)[i]) + 0.37 * g * static_cast<double>((*c)[i]));
                    const bool same = bits >= 8.0f && mix == 100.0f ? a == ca && b == cb
                                                                    : std::max(maxDiff(a, ca, mix < 100.0f ? 1.0 : g), maxDiff(b, cb, mix < 100.0f ? 1.0 : g)) <= 1e-6;
                    const juce::String name = juce::String(bits) + "/" + juce::String(rate) + "/" + juce::String(mix);
                    if (!same) parity.add(name);
                    for (const int block : {1, 64, 4096, 0}) {
                        BitcrusherStage t;
                        t.prepare(sr);
                        Buf x = l, y = r;
                        run(t, x, &y, p, block);
                        if (x != a || y != b) blocks.add(name + " " + juce::String(block));
                    }
                    BitcrusherStage m;
                    m.prepare(sr);
                    Buf x = l;
                    run(m, x, nullptr, p, 0);
                    if (x != a) mono.add(name);
                }
        check(parity.isEmpty(), "S2 the core, times the level correction below 8 bits" + at, parity.joinIntoString("; "));
        check(blocks.isEmpty(), "S3 blocks 1 / 64 / 512 / 4096 / uneven: the same bits" + at, blocks.joinIntoString("; "));
        check(mono.isEmpty(), "S4 mono = the left channel" + at, mono.joinIntoString("; "));

        { // switched off while it plays, then on again on silence
            BitcrusherStage s;
            s.prepare(sr);
            const auto n = l.size(), off = n / 2;
            Buf a = l, b = r;
            run(s, a, &b, {true, 5.0f, 3000.0f, 100.0f}, 64, 0, off);
            run(s, a, &b, {false, 5.0f, 3000.0f, 100.0f}, 64, off);
            const auto dry = off + static_cast<std::size_t>(std::ceil(0.015 * sr)) + 1;
            const bool back = std::equal(a.begin() + static_cast<std::ptrdiff_t>(dry), a.end(), l.begin() + static_cast<std::ptrdiff_t>(dry));
            Buf z(static_cast<std::size_t>(sr * 0.1), 0.0f), z2 = z;
            run(s, z, &z2, {true, 5.0f, 3000.0f, 100.0f}, 64);
            const bool silent = std::all_of(z.begin(), z.end(), [](float v) { return v == 0.0f; });
            check(back && silent, "S5 off: the dry signal bit for bit after 15 ms; back on silence: silence" + at);

            s.reset();
            BitcrusherStage fresh;
            fresh.prepare(sr);
            Buf x = l, y = l;
            run(s, x, nullptr, {true, 6.3f, 5000.0f, 80.0f}, 0);
            run(fresh, y, nullptr, {true, 6.3f, 5000.0f, 80.0f}, 0);
            check(x == y, "S6 after reset(): as a new one" + at);

            Buf impulse(256, 0.0f);
            impulse[0] = 0.9f;
            fresh.reset();
            run(fresh, impulse, nullptr, {true, 16.0f, 48000.0f, 100.0f}, 0);
            check(std::abs(impulse[0] - 0.9f) < 1e-3f && fresh.latencySamples() == 0, "S7 an impulse comes out at once" + at);
        }

        { // switching on a held note
            const struct { const char* name; Params a, b; } moves[] = {
                {"on / off", {true, 5.0f, 4000.0f, 100.0f}, {false, 5.0f, 4000.0f, 100.0f}}, {"Bits 16 to 4", {true, 16.0f, 48000.0f, 100.0f}, {true, 4.0f, 48000.0f, 100.0f}},
                {"Bits 8 to 4.5", {true, 8.0f, 12000.0f, 100.0f}, {true, 4.5f, 12000.0f, 100.0f}}, {"Rate 48000 to 500", {true, 8.0f, 48000.0f, 100.0f}, {true, 8.0f, 500.0f, 100.0f}},
                {"Mix 100 to 0", {true, 5.0f, 4000.0f, 100.0f}, {true, 5.0f, 4000.0f, 0.0f}}};
            for (const auto& m : moves) {
                double worst = 0.0;
                for (int phase = 0; phase < 6; ++phase) {
                    const Buf in = held(sr, 0.6, 197.0, phase);
                    const auto q = in.size() / 3;
                    auto steady = [&](Params p) {
                        BitcrusherStage s;
                        s.prepare(sr);
                        Buf v = in;
                        run(s, v, nullptr, p, 64);
                        return maxStep(v, q, v.size());
                    };
                    double limit = 0.0; // the settings the knob passes on its way
                    for (int k = 0; k <= 12; ++k) {
                        Params p = m.a;
                        const float t = static_cast<float>(k) / 12.0f;
                        p.bits += t * (m.b.bits - m.a.bits);
                        p.rateHz *= std::pow(m.b.rateHz / m.a.rateHz, t);
                        p.mix += t * (m.b.mix - m.a.mix);
                        limit = std::max(limit, steady(p));
                    }
                    BitcrusherStage s;
                    s.prepare(sr);
                    Buf v = in;
                    run(s, v, nullptr, m.a, 64, 0, q);
                    run(s, v, nullptr, m.b, 64, q, 2 * q);
                    run(s, v, nullptr, m.a, 64, 2 * q);
                    worst = std::max(worst, maxStep(v, q, v.size()) / limit);
                }
                check(worst <= 1.25, juce::String("S8 no click: ") + m.name + at, juce::String(worst, 3) + " x steady");
            }
        }
    }

    { // bad values
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        bool finite = true;
        BitcrusherStage s;
        s.prepare(48000.0);
        juce::Random random(5);
        for (int k = 0; k < 400; ++k) {
            const float bad[] = {nan, inf, -inf, 0.0f, 1.0e9f, -5.0f};
            Buf a(static_cast<std::size_t>(1 + random.nextInt(300))), b = a;
            for (auto* ch : {&a, &b})
                for (auto& v : *ch) v = random.nextInt(20) == 0 ? bad[random.nextInt(5)] : random.nextFloat() * 4.0f - 2.0f;
            const Buf in = a; // at Mix 0 the buffer is not touched, whatever is in it
            run(s, a, k % 3 ? &b : nullptr, {random.nextInt(4) > 0, bad[random.nextInt(6)], bad[random.nextInt(6)], k % 2 ? 100.0f : bad[random.nextInt(6)]}, 0);
            if (s.isRunning())
                for (std::size_t i = 0; i < a.size(); ++i) finite = finite && (std::isfinite(a[i]) || (k % 2 == 0 && !std::isfinite(in[i])));
        }
        check(finite, "S9 bad settings and samples: the output is finite, except what passes at Mix 0");
        double worst = 0.0;
        for (double b = 4.0; b < 16.0; b += 0.001) worst = std::max(worst, std::abs(BitcrusherStage::makeupDb(b + 0.001) - BitcrusherStage::makeupDb(b)));
        check(worst < 0.01 && BitcrusherStage::makeupDb(8.0) == 0.0 && BitcrusherStage::makeupDb(16.0) == 0.0, "S10 the level correction has no jumps, 0 dB from 8 bits up");
    }
    check(g_allocs.load() == 0, "S11 no operator new in process()", juce::String(g_allocs.load()));
}

void testCard(const juce::File& png) {
    buzzrig::BuzzRigLookAndFeel look;
    juce::Component host;
    host.setLookAndFeel(&look);
    host.setSize(400, 528);
    host.setVisible(true);
    EffectCard c(buzzrig::bitcrusherCardSpec());
    c.setBox({24, 24, 352, 480});
    host.addAndMakeVisible(c);
    const auto desc = card::bitcrusherModuleDesc();
    juce::StringArray wrong;
    for (const auto& p : desc.params) {
        auto* k = c.control(p.id);
        if (p.kind == card::ParamKind::Bool) {
            auto* b = dynamic_cast<juce::Button*>(k);
            if (b == nullptr || b->getToggleState()) wrong.add(p.id);
        } else {
            auto* s = dynamic_cast<juce::Slider*>(k);
            if (s == nullptr || s->getMinimum() != p.min || s->getMaximum() != p.max || std::abs(s->getValue() - p.def) > 1e-6
                || std::min(s->getWidth(), s->getHeight() - s->getTextBoxHeight()) < 44)
                wrong.add(p.id);
        }
    }
    check(wrong.isEmpty() && c.spec().controls.size() == desc.params.size() + 1, "C1 one control for every parameter, its range and default, knobs of 44 px or more", wrong.joinIntoString(" "));

    std::vector<juce::Rectangle<int>> taken;
    juce::StringArray clash;
    for (const auto& k : c.spec().controls) {
        auto area = c.control(k.id)->getBounds();
        if (auto* title = c.caption(k.id)) area = area.getUnion(title->getBounds());
        if (!c.getLocalBounds().reduced(EffectCard::kMargin).contains(area)) clash.add(k.id + " leaves the card");
        for (const auto& t : taken) if (t.intersects(area)) clash.add(k.id + " overlaps");
        taken.push_back(area);
    }
    check(clash.isEmpty(), "C2 nothing overlaps or leaves the card", clash.joinIntoString("; "));

    auto* curve = dynamic_cast<buzzrig::CrushCurve*>(c.control("steps"));
    check(curve != nullptr && curve->shows(8.0f, 12000.0f) && curve->text() == "SILENT BELOW -48 dB", "C3 the picture starts from the defaults", curve != nullptr ? curve->text() : juce::String());
    if (png == juce::File() || curve == nullptr) return;
    auto shot = [&](const juce::String& name) {
        juce::PNGImageFormat format;
        for (const float scale : {1.0f, 2.0f}) {
            const auto file = png.getChildFile("bitcrusher-" + name + (scale > 1.0f ? "-200.png" : "-100.png"));
            file.deleteFile();
            juce::FileOutputStream out(file);
            format.writeImageToStream(host.createComponentSnapshot(host.getLocalBounds(), true, scale), out);
        }
    };
    shot("not-connected");
    c.setState(EffectCard::State::Working);
    dynamic_cast<juce::Button*>(c.control("on"))->setToggleState(true, juce::dontSendNotification);
    curve->set(4.5f, 4000.0f);
    dynamic_cast<juce::Slider*>(c.control("bits"))->setValue(4.5, juce::dontSendNotification);
    dynamic_cast<juce::Slider*>(c.control("rate"))->setValue(4000.0, juce::dontSendNotification);
    shot("on");
}

// ---------------------------------------------------------------------------------------------- report on recordings
// BS.1770-4 integrated loudness of a stereo signal.
double lufs(const std::vector<Buf>& c, double sr) {
    const double pi = juce::MathConstants<double>::pi;
    const double k = std::tan(pi * 1681.974450955533 / sr), q = 0.7071752369554196, vh = std::pow(10.0, 3.999843853973347 / 20.0), vb = std::pow(vh, 0.4996667741545416);
    const double a0 = 1 + k / q + k * k, b0 = (vh + vb * k / q + k * k) / a0, b1 = 2 * (k * k - vh) / a0, b2 = (vh - vb * k / q + k * k) / a0;
    const double a1 = 2 * (k * k - 1) / a0, a2 = (1 - k / q + k * k) / a0;
    const double h = std::tan(pi * 38.13547087602444 / sr), qh = 0.5003270373238773, d = 1 + h / qh + h * h, c1 = 2 * (h * h - 1) / d, c2 = (1 - h / qh + h * h) / d;
    std::vector<double> z(c[0].size());
    for (const auto& ch : c) {
        double s1 = 0, s2 = 0, t1 = 0, t2 = 0;
        for (std::size_t i = 0; i < ch.size(); ++i) {
            const double x = static_cast<double>(ch[i]), y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            const double u = y + t1;
            t1 = -2 * y - c1 * u + t2;
            t2 = y - c2 * u;
            z[i] += u * u;
        }
    }
    std::vector<double> e;
    const auto w = static_cast<std::size_t>(0.4 * sr), hop = static_cast<std::size_t>(0.1 * sr);
    for (std::size_t i = 0; i + w <= z.size(); i += hop) {
        double s = 0;
        for (std::size_t j = i; j < i + w; ++j) s += z[j];
        e.push_back(s / static_cast<double>(w));
    }
    auto level = [](double v) { return -0.691 + 10.0 * std::log10(v + 1e-30); };
    auto mean = [&](double gate) {
        double s = 0;
        int n = 0;
        for (double v : e) if (level(v) > gate) { s += v; ++n; }
        return n > 0 ? s / n : 0.0;
    };
    const double m = mean(-70.0);
    return m > 0 ? level(mean(level(m) - 10.0)) : -200.0;
}

struct Clip { juce::String name; double sr = 0; std::vector<Buf> c; };
std::vector<Buf> crushed(const Clip& clip, const Params& p, bool makeup) {
    auto v = clip.c;
    if (makeup) {
        BitcrusherStage s;
        s.prepare(clip.sr);
        s.process(v[0].data(), v[1].data(), static_cast<int>(v[0].size()), p);
    } else {
        Bitcrusher s;
        s.prepare(clip.sr);
        s.process(v[0].data(), v[1].data(), static_cast<int>(v[0].size()), p);
    }
    return v;
}
double rmsDb(const Buf& v, std::size_t from, std::size_t n) {
    double s = 0;
    for (std::size_t i = from; i < from + n; ++i) s += static_cast<double>(v[i]) * static_cast<double>(v[i]);
    return 10.0 * std::log10(s / static_cast<double>(n) + 1e-30);
}

void report(const std::vector<Clip>& clips) {
    std::vector<double> dry;
    for (const auto& c : clips) dry.push_back(lufs(c.c, c.sr));
    std::printf("\nLoudness change, LUFS, over %zu files: core alone / with the level correction (median, min, max)\n", clips.size());
    auto line = [&](const Params& p) {
        std::printf("  bits %4.1f rate %5.0f", static_cast<double>(p.bits), static_cast<double>(p.rateHz));
        for (const bool makeup : {false, true}) {
            std::vector<double> d;
            for (std::size_t i = 0; i < clips.size(); ++i) d.push_back(lufs(crushed(clips[i], p, makeup), clips[i].sr) - dry[i]);
            std::sort(d.begin(), d.end());
            std::printf("  %+5.2f (%+5.1f .. %+4.1f)", 0.5 * (d[(d.size() - 1) / 2] + d[d.size() / 2]), d.front(), d.back());
        }
        std::printf("\n");
    };
    for (const float bits : {4.0f, 4.5f, 5.0f, 6.0f, 8.0f}) line({true, bits, 48000.0f, 100.0f});
    line({true, 4.5f, 6000.0f, 100.0f});
    line({true, 8.0f, 1000.0f, 100.0f});

    // the slowest fall without a new attack: most windows of 100 ms between -25 and -65 dB
    const Clip* best = nullptr;
    std::size_t bestFrom = 0, bestCount = 0;
    int bestSlow = 0;
    for (const auto& c : clips) {
        const auto w = static_cast<std::size_t>(0.1 * c.sr);
        std::vector<double> e;
        for (std::size_t i = 0; i + w <= c.c[0].size(); i += w) e.push_back(rmsDb(c.c[0], i, w));
        for (std::size_t i = 0; i < e.size(); ++i) {
            std::size_t j = i;
            while (j + 1 < e.size() && e[j + 1] <= e[j] + 0.5 && e[j + 1] > -75.0) ++j;
            int slow = 0;
            for (std::size_t k = i + 1; k <= j; ++k) slow += e[k] < -25.0 && e[k] > -65.0 && e[k - 1] - e[k] < 6.0 && e[k - 1] - e[k] > 0.3 ? 1 : 0;
            if (e[i] > -26.0 && slow > bestSlow) { bestSlow = slow; best = &c; bestFrom = i * w; bestCount = j - i + 1; }
        }
    }
    if (best == nullptr) return;
    std::printf("\nDecay of one note: %s from %.1f s, dB RMS in 100 ms, with the level correction, Rate 48 kHz\n   ms     dry  8 bits  6 bits  5 bits  4 bits\n",
                best->name.toRawUTF8(), static_cast<double>(bestFrom) / best->sr);
    std::vector<std::vector<Buf>> wet;
    for (const float bits : {8.0f, 6.0f, 5.0f, 4.0f}) wet.push_back(crushed(*best, {true, bits, 48000.0f, 100.0f}, true));
    const auto w = static_cast<std::size_t>(0.1 * best->sr);
    for (std::size_t k = 0; k < bestCount; ++k) {
        std::printf("  %4zu  %6.1f", k * 100, rmsDb(best->c[0], bestFrom + k * w, w));
        for (const auto& v : wet) {
            const double e = rmsDb(v[0], bestFrom + k * w, w);
            if (e < -200.0) std::printf("     off"); else std::printf("  %6.1f", e);
        }
        std::printf("\n");
    }
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String mode = argc > 2 ? argv[1] : "";
    testParameters();
    testSound();
    testCard(mode == "--png" ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File());
    std::printf("%d PASS, %d FAIL\n", g_pass, g_fail);
    if (mode == "--report") {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::vector<Clip> clips;
        for (int i = 2; i < argc; ++i) {
            const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(argv[i]);
            std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(file));
            if (r == nullptr) { std::printf("cannot read %s\n", argv[i]); return 1; }
            juce::AudioBuffer<float> b(2, static_cast<int>(r->lengthInSamples));
            r->read(&b, 0, b.getNumSamples(), 0, true, true);
            Clip c{file.getFileNameWithoutExtension(), r->sampleRate, {}};
            for (int ch = 0; ch < 2; ++ch) c.c.emplace_back(b.getReadPointer(ch), b.getReadPointer(ch) + b.getNumSamples());
            clips.push_back(std::move(c));
        }
        report(clips);
    }
    return g_fail == 0 ? 0 : 1;
}
