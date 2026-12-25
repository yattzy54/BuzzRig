// 11-cab-motor: offline prototype of the motor and suspension of the speaker in front of the IR. Not part of the plugin.
//
// Voltage-driven electrodynamic driver with position-dependent Bl(x), Kms(x), L(x). The IR was taken from the same
// driver moving as a linear one, so the output is the voltage that would give the LINEAR driver the motion of the
// nonlinear one, minus the input. No inverse filter; exactly zero when the three curves are flat.
//
//   i      = u - b q / Qes - tau d(l i)/dt
//   q'     = w0 (-q / Qms - k p + b i + r)        p = x / g,  q = x' / (w0 g),  r = reluctance force
//   p'     = w0 q
//   u_eq   = (1 + tau d/dt) (b i + r - (k - 1) p) + q / Qes
//
// Build: c++ -std=c++17 -O3 -shared -fPIC 11-cab-motor.cpp -o motor.dylib
#include <algorithm>
#include <cmath>

namespace {
// Curves read by eye off the plots in Klippel's paper (about 10 %), x in mm, minus = coil inwards. One driver, not
// a Vintage 30. Held beyond the measured +-4.8 mm.
constexpr double kRange = 4.8;

struct Curves { double k[5], b2, l[4]; };

// Gaussian elimination, only for the two small fits below.
template <int N> void solve(double (&a)[N][N + 1], double* out) {
    for (int c = 0; c < N; ++c) {
        int best = c;
        for (int r = c + 1; r < N; ++r) if (std::abs(a[r][c]) > std::abs(a[best][c])) best = r;
        for (int j = 0; j <= N; ++j) std::swap(a[c][j], a[best][j]);
        for (int r = 0; r < N; ++r) if (r != c) {
            const double f = a[r][c] / a[c][c];
            for (int j = c; j <= N; ++j) a[r][j] -= f * a[c][j];
        }
    }
    for (int r = 0; r < N; ++r) out[r] = a[r][N] / a[r][r];
}

Curves fit() {
    Curves f{};
    // Kms / Kms(0): 19/4 at -4.8, 7.7/4 at +4.8, minimum 3.8/4 at +0.5 mm.
    double k[4][5]{};
    const auto row = [&k](int r, double x, double value, bool slope) {
        for (int n = 1; n <= 4; ++n) k[r][n - 1] = slope ? n * std::pow(x, n - 1) : std::pow(x, n);
        k[r][4] = value;
    };
    row(0, -4.8, 4.75 - 1, false);
    row(1, 4.8, 1.925 - 1, false);
    row(2, 0.5, 0.95 - 1, false);
    row(3, 0.5, 0.0, true);
    f.k[0] = 1;
    solve<4>(k, f.k + 1);
    f.b2 = (1 - 9.0 / 15.3) / (4.5 * 4.5); // Bl: 15.3 N/A at rest, 9 at +-4.5 mm, taken as symmetric
    // L / L(0): 0.75 at -5, 0.92 at -1.5, 0.50 at +5 mm (0.87 mH at rest).
    double l[3][4]{};
    const double at[3] = {-5, -1.5, 5}, value[3] = {0.75 / 0.87, 0.92 / 0.87, 0.50 / 0.87};
    for (int r = 0; r < 3; ++r) {
        for (int n = 1; n <= 3; ++n) l[r][n - 1] = std::pow(at[r], n);
        l[r][3] = value[r] - 1;
    }
    f.l[0] = 1;
    solve<3>(l, f.l + 1);
    return f;
}
} // namespace

// u: cabinet input. delta: what to add to it. travel: cone position in mm (may be null).
// g: mm of static travel per unit of u. alpha: stiffness of the air in a closed box against the suspension
// (f0 and qts are those of the driver IN the box, g its travel there). parts: 1 Kms, 2 Bl, 4 L.
extern "C" void motor(const float* u, float* delta, float* travel, int n, double rate, double g, double f0, double qts,
                      double alpha, int parts) {
    static const Curves f = fit();
    constexpr double pi = 3.14159265358979323846;
    constexpr double qmsFree = 8.0;            // assumed: Yeh gives Qts only
    constexpr double re = 6.5, l0 = 0.87e-3;   // Re assumed; L0 off Klippel's plot
    constexpr double bl0 = 15.3, mmPerVolt = 0.136;
    const double qms = qmsFree * std::sqrt(1 + alpha), qes = 1.0 / (1.0 / qts - 1.0 / qms);
    const double w0 = 2 * pi * f0, step = w0 / rate;
    const double tau = (parts & 4) ? l0 / re * rate : 0.0; // in samples
    const double amps = g * (1 + alpha) / mmPerVolt / re;  // per unit of current
    const double dcStep = -std::expm1(-2 * pi * 5.0 / rate);
    double p = 0, q = 0, li = 0, eqBefore = 0, dc = 0;
    for (int s = 0; s < n; ++s) {
        const double x = std::max(-kRange, std::min(kRange, g * p));
        double k = 1, b = 1, l = 1, slope = 0;
        if (parts & 1) k = (f.k[0] + x * (f.k[1] + x * (f.k[2] + x * (f.k[3] + x * f.k[4]))) + alpha) / (1 + alpha);
        if (parts & 2) b = 1 - f.b2 * x * x;
        if (parts & 4) {
            l = f.l[0] + x * (f.l[1] + x * (f.l[2] + x * f.l[3]));
            slope = f.l[1] + x * (2 * f.l[2] + x * 3 * f.l[3]); // per mm
        }
        const double i = (u[s] - b * q / qes + tau * li) / (1 + tau * l);
        li = l * i;
        const double r = 0.5 * i * i * amps * l0 * slope * 1000.0 / bl0;
        const double eq = b * i + r - (k - 1) * p;
        const double d = eq + tau * (eq - eqBefore) + q / qes - u[s];
        eqBefore = eq;
        dc += dcStep * (d - dc);
        delta[s] = static_cast<float>(d - dc);
        if (travel != nullptr) travel[s] = static_cast<float>(g * p);
        q += step * (-q / qms - k * p + b * i + r);
        p += step * q;
    }
}
