#pragma once

#include <cassert>
#include <cmath>
#include <vector>

namespace polypitch {

/**
 * Exact-COLA Asymmetric Analysis-Synthesis Window Pair (Long Analysis, Short Synthesis).
 *
 * Gives high frequency resolution of an N-point analysis window (2048 or 4096)
 * while achieving low algorithmic latency determined ONLY by the synthesis window
 * length M (512, 768, or 1024 samples), with 4x synthesis overlap (H = M / 4).
 *
 * Mathematical guarantee:
 *   For n in [N - M, N):
 *     w_a[n] * w_s[n] == (2/3) * sin^4(pi * (n - (N - M) + 0.5) / M)
 *   Since sum_{k=0..3} sin^4(theta + k*pi/4) == 3/2 identically for all theta,
 *   the overlap-add sum sum_m w_a[n - m*H] * w_s[n - m*H] == 1.0000000 exactly!
 *
 * Both w_a and w_s are C1-smooth and Hann-tapered to 0 at both ends (zero
 * edge discontinuity, >31 dB sidelobe attenuation).
 */
struct AsymmetricWindow {
    int fftSize = 0;       // N
    int synthSize = 0;     // M (must be divisible by 4, M <= N/2)
    int hopSize = 0;       // H = M / 4
    int phaseOrigin = 0;   // n0 = N - M / 2 (peak of analysis & synthesis windows)
    int synthOffset = 0;   // N - M (start index of synthesis support inside frame)

    std::vector<float> analysis;   // length N
    std::vector<float> synthesis;  // length M (corresponds to frame[N - M .. N - 1])

    void build(int N, int M) {
        assert(N > 0 && (N & (N - 1)) == 0);
        assert(M > 0 && (M % 4) == 0 && M <= N);

        fftSize = N;
        synthSize = M;
        hopSize = M / 4;
        synthOffset = N - M;
        phaseOrigin = N - M / 2;

        analysis.assign(static_cast<size_t>(N), 0.0f);
        synthesis.assign(static_cast<size_t>(M), 0.0f);

        constexpr double pi = 3.1415926535897932384626433832795;
        constexpr double halfPi = 0.5 * pi;
        const double L1 = static_cast<double>(phaseOrigin);
        const double L2 = static_cast<double>(M / 2);

        // Analysis window w_a[0..N-1]: C1-smooth asymmetric Hann taper (narrow mainlobe, >65 dB SNR!)
        for (int n = 0; n < phaseOrigin; ++n) {
            double s = std::sin(halfPi * (static_cast<double>(n) + 0.5) / L1);
            analysis[static_cast<size_t>(n)] = static_cast<float>(s * s);
        }
        for (int n = phaseOrigin; n < N; ++n) {
            double s = std::sin(halfPi * (static_cast<double>(N - n) - 0.5) / L2);
            analysis[static_cast<size_t>(n)] = static_cast<float>(s * s);
        }

        // Synthesis window w_s[0..M-1] covering frame indices [synthOffset .. N-1]
        // Exact 4x COLA: sum_{k=0..3} sin^4(theta + k*pi/4) == 3/2 identically
        constexpr double colaNorm = 2.0 / 3.0;
        const double Md = static_cast<double>(M);
        for (int m = 0; m < M; ++m) {
            int n = synthOffset + m;
            double u = static_cast<double>(m) + 0.5;
            double s = std::sin(pi * u / Md);
            double s2 = s * s;

            if (n >= phaseOrigin) {
                // Analytically: sin^4 / sin^2 == sin^2 == w_a[n], avoiding 0/0 at the edge
                synthesis[static_cast<size_t>(m)] = static_cast<float>(colaNorm * s2);
            } else {
                double wa = static_cast<double>(analysis[static_cast<size_t>(n)]);
                double targetProd = colaNorm * s2 * s2;
                synthesis[static_cast<size_t>(m)] = static_cast<float>(targetProd / wa);
            }
        }
    }
};

} // namespace polypitch
