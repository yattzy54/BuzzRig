// 00d-chug-research: three offline prototypes of a palm-mute low-band ducker. Not part of the plugin.
// build: clang++ -O2 -std=c++20 -o proto 00d-chug-research-proto.cpp
// usage: proto in.f32 out.f32 law=static|R|E|S [name=value ...]     mono float32, 48 kHz, zero latency, causal
// All laws share one signal path: y = G*LP2(x) - HP2(x), Linkwitz-Riley 2nd order, allpass when G = 1
// (as ChugShaper Legacy, without its 2-20 Hz high-pass). They differ in how the cut in dB is computed.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

struct Lp1 {                                   // one-pole low-pass, bilinear
    double g = 0, s = 0;
    void set(double fc, double sr) { const double t = std::tan(M_PI * fc / sr); g = t / (1 + t); }
    double operator()(double x) { const double v = (x - s) * g, y = v + s; s = y + v; return y; }
};
struct Hp2 {                                   // two one-pole high-passes
    Lp1 a, b;
    void set(double fc, double sr) { a.set(fc, sr); b.set(fc, sr); }
    double operator()(double x) { const double h = x - a(x); return h - b(h); }
};
static double coef(double ms, double sr) { return ms <= 0 ? 1.0 : 1 - std::exp(-1000.0 / (ms * sr)); }
struct Peak {                                  // instant attack, exponential release
    double r = 0, e = 0;
    double operator()(double x) { const double a = std::abs(x); return e = a > e ? a : e + r * (a - e); }
};
static double db(double a) { return 20 * std::log10(a + 1e-9); }

int main(int argc, char** argv) {
    if (argc < 4) return 1;
    std::map<std::string, std::string> p;
    for (int i = 3; i < argc; ++i) { const std::string a = argv[i]; const auto k = a.find('='); p[a.substr(0, k)] = a.substr(k + 1); }
    auto num = [&](const char* k, double d) { return p.count(k) ? std::stod(p[k]) : d; };
    const std::string law = p["law"];
    const double sr = num("sr", 48000);
    const double depth = num("depth", 18);     // deepest cut, dB
    const double thr = num("thr", 6), range = num("range", 18);   // dB: where the cut starts, where it is full
    const double floorDb = num("floor", -66);  // absolute floor of the detector, dBFS
    const double att = coef(num("att", 1.5), sr), rel = coef(num("rel", 25), sr);
    const double slowA = coef(num("slowA", 60), sr), slowR = coef(num("slowR", 120), sr);
    const double holdN = num("hold", 60) * sr / 1000, gateRel = coef(num("gateRel", 40), sr);

    const double rhold = num("rhold", 0) * sr / 1000;

    Lp1 a, b, c; a.set(num("fc", 226), sr); b = c = a;
    Hp2 det; det.set(num("fdet", 500), sr);
    Peak fast, lowEnv, midEnv;
    fast.r = coef(num("fastR", 8), sr); lowEnv.r = midEnv.r = coef(num("bandR", 25), sr);
    double slow = 0, cut = 0, held = 0, gain = 1, gate = 0, hold = 0;
    const double eps = std::pow(10.0, floorDb / 20);

    FILE* f = std::fopen(argv[1], "rb"); if (!f) return 2;
    std::fseek(f, 0, SEEK_END); std::vector<float> x(static_cast<size_t>(std::ftell(f)) / 4); std::rewind(f);
    if (std::fread(x.data(), 4, x.size(), f) != x.size()) return 2;
    std::fclose(f);
    for (auto& v : x) {
        const double u = v, l0 = a(u), low = b(l0), h = u - l0, high = h - c(h);
        double target = 0;
        if (law == "static") {
            target = depth;
        } else {
            const double d = det(u);
            if (law == "S") {                  // the low band against its own slow envelope
                const double e = lowEnv(low);
                const double rise = db(e + eps) - db(slow + eps);
                slow += (e > slow ? slowA : slowR) * (e - slow);
                target = depth * std::clamp((rise - thr) / range, 0.0, 1.0);
            } else {                           // R and E: attack = rise of the band above fdet over its background
                const double e = fast(d);
                const double rise = db(e + eps) - db(slow + eps);
                slow += (e > slow ? slowA : slowR) * (e - slow);
                if (law == "R") {
                    target = depth * std::clamp((rise - thr) / range, 0.0, 1.0);
                    if (rhold > 0) {           // round 2: the peak of the attack is kept for rhold ms
                        if (target >= held) { held = target; hold = rhold; }
                        else if (hold > 0) hold -= 1;
                        else held = 0;
                        target = std::max(target, held);
                    }
                } else {                       // E: attack opens a window, depth = low band over mid band
                    if (rise > num("onset", 9)) hold = holdN;
                    gate = hold > 0 ? 1.0 : gate + gateRel * (0 - gate);
                    hold = std::max(0.0, hold - 1);
                    const double excess = db(lowEnv(low) + eps) - db(midEnv(d) + eps);
                    target = gate * depth * std::clamp((excess - thr) / range, 0.0, 1.0);
                }
            }
        }
        cut = target > cut ? target : cut + rel * (target - cut);
        const double g = std::pow(10.0, -cut / 20);
        gain = g < gain ? gain + att * (g - gain) : g;
        v = static_cast<float>((law == "static" ? g : gain) * low - high);
    }
    f = std::fopen(argv[2], "wb"); if (!f) return 3;
    std::fwrite(x.data(), 4, x.size(), f); std::fclose(f);
    return 0;
}
