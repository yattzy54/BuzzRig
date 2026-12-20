// TC-09 prototype of a crossover low-band ducker (fit against Thall G traces).
// usage: ducker in.f32 out.f32 chug(0..1) p1=v p2=v ...   (mono float32 raw, 48 kHz)
// Writes per-1ms mean of G (float32). Parameters, see defaults below.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
int main(int argc, char** argv) {
    if (argc < 4) return 1;
    std::map<std::string, double> P = {
        {"fc", 226}, {"fdet", 226},          // crossover, detector HPF (LR2 high band)
        {"tf", 0.002}, {"tsa", 0.010}, {"tsr", 0.100}, // fast env release, slow env attack/release (s)
        {"k", 1.0},                          // metric = ef - k*es
        {"th", -50}, {"rg", 17},             // s = clamp((dB(m) - th)/rg, 0, 1)
        {"dpp", 0.88}, {"t0", 0.025}, {"lam", 46}, // depth dB per %, release time T0*exp(c/lam)
        {"tsm", 0.010},                      // GR release smoothing (s)
        {"tatk", 0.0002},                    // GR attack smoothing (s)
        {"tga", 0.0},                        // linear-domain attack smoothing of G (s); 0 = off
        {"audio", 0},                        // 1: write y = G*LP2 - HP2 per sample instead of G per ms
        {"mode", 0},                         // 0: m = ef - k*es (abs dB); 1: ratio dB(ef/es) x abs gate
        {"thr", 6}, {"rgr", 6}, {"eps", 1e-5}, {"tha", -60}, {"rga", 10},
        {"tsa2", 0.015}, {"tsr2", 0.08}, {"supth", -30}, {"suprg", 25}, {"supfloor", 0.1}
    };
    for (int i = 4; i < argc; ++i) { char* e = strchr(argv[i], '='); if (!e) continue; *e = 0; P[argv[i]] = atof(e + 1); }
    const double sr = 48000, c = atof(argv[3]) * 100.0;
    FILE* f = fopen(argv[1], "rb"); std::vector<float> x; float b[4096]; size_t n;
    while ((n = fread(b, 4, 4096, f)) > 0) x.insert(x.end(), b, b + n); fclose(f);
    auto onepole = [&](double fc) { return std::exp(-2 * M_PI * fc / sr); };
    auto tc = [&](double s) { return 1.0 - std::exp(-1.0 / std::max(1.0, s * sr)); };
    // detector HPF: two 1st-order HP (bilinear)
    const double wd = std::tan(M_PI * P["fdet"] / sr), ad = (1 - wd) / (1 + wd), bd = 1 / (1 + wd);
    double h1x = 0, h1y = 0, h2x = 0, h2y = 0;
    double ef = 0, es = 0, L = 0, gr = 0, e2 = 0;
    const double c2a = tc(P["tsa2"]), c2r = tc(P["tsr2"]);
    const double cf = tc(P["tf"]), csa = tc(P["tsa"]), csr = tc(P["tsr"]);
    const double D = P["dpp"] * c, T = P["t0"] * std::exp(c / P["lam"]);
    const double dec = 1.0 / (T * sr), csm = tc(P["tsm"]), cat = tc(P["tatk"]);
    std::vector<float> out; double acc = 0; int cnt = 0;
    const double wx = std::tan(M_PI * P["fc"] / sr), ax = (1 - wx) / (1 + wx), bx = wx / (1 + wx);
    double l1 = 0, l2 = 0, l1x = 0, l2x = 0; const bool audio = P["audio"] > 0.5;
    const double cga = P["tga"] > 0 ? tc(P["tga"]) : 1.0; double Gs = 1.0;
    (void)onepole;
    for (size_t i = 0; i < x.size(); ++i) {
        double v = x[i];
        double y1 = bd * (v - h1x) + ad * h1y; h1x = v; h1y = y1;
        double y2 = bd * (y1 - h2x) + ad * h2y; h2x = y1; h2y = y2;
        double a = std::fabs(y2);
        ef = a > ef ? a : ef + cf * (a - ef);
        es += (a > es ? csa : csr) * (a - es);
        double s;
        if (P["mode"] < 0.5) {
            double m = ef - P["k"] * es;
            s = m > 1e-9 ? (20 * std::log10(m) - P["th"]) / P["rg"] : 0;
            s = s < 0 ? 0 : (s > 1 ? 1 : s);
        } else {
            double r = (20 * std::log10((ef + P["eps"]) / (es + P["eps"])) - P["thr"]) / P["rgr"];
            double g = (20 * std::log10(ef + 1e-12) - P["tha"]) / P["rga"];
            r = r < 0 ? 0 : (r > 1 ? 1 : r); g = g < 0 ? 0 : (g > 1 ? 1 : g);
            s = r * g;
            if (P["mode"] > 1.5) {
                double sup = (P["supth"] - 20 * std::log10(e2 + 1e-12)) / P["suprg"];
                sup = sup < 0 ? 0 : (sup > 1 ? 1 : sup);
                s *= P["supfloor"] + (1 - P["supfloor"]) * sup;
            }
        }
        e2 += (a > e2 ? c2a : c2r) * (a - e2);
        L = std::max(s, L - dec);
        double tgt = D * L;
        gr += (tgt > gr ? cat : csm) * (tgt - gr);
        const double Gt = std::pow(10.0, -gr / 20);
        Gs += (Gt < Gs ? cga : 1.0) * (Gt - Gs);
        const double G = Gs;
        if (audio) {
            // LR2: two bilinear one-pole LPs; HP2 = (1-LP1)^2 applied as cascade of x - LP1.
            double a1 = bx * (v + l1x) + ax * l1; l1x = v; l1 = a1;           // LP1(x)
            double a2 = bx * (a1 + l2x) + ax * l2; l2x = a1; l2 = a2;         // LP1(LP1(x))
            static double m1 = 0, m1x = 0; double hp1 = v - a1;                // HP1(x)
            double b1 = bx * (hp1 + m1x) + ax * m1; m1x = hp1; m1 = b1;      // LP1(HP1(x))
            double hp2 = hp1 - b1;                                            // HP1(HP1(x))
            out.push_back(static_cast<float>(G * a2 - hp2));
        } else {
            acc += G; if (++cnt == 48) { out.push_back(acc / 48); acc = 0; cnt = 0; }
        }
    }
    FILE* o = fopen(argv[2], "wb"); fwrite(out.data(), 4, out.size(), o); fclose(o);
}
