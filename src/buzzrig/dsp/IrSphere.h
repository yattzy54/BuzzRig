#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace buzzrig {

/**
 * The IR ball (v3 card 11-ir-sphere): how much of each cabinet slot is heard. No JUCE, no audio, no state, no allocation.
 *
 * The playing slots stand evenly on a ball: two at opposite points, then a triangle, a tetrahedron, a double pyramid and an
 * octahedron. The nearer a slot is to the viewer, the more of it is heard. Which place a slot takes depends only on its order
 * among the playing ones.
 *
 * Angles are in degrees and periodic, tilt included: past the pole the ball simply turns on. More rotation turns the side
 * that faces the viewer to the right, more tilt turns it down. At 0 / 0 no point hides another.
 *
 * The result jumps when a slot joins or leaves: smooth the six weights (not the angles, they wrap round) over 10-20 ms.
 */
class IrSphere {
public:
    static constexpr int kSlots = 6;
    using Weights = std::array<float, kSlots>;
    struct Vec {
        double x = 0.0, y = 0.0, z = 0.0; // right, up, towards the viewer
        double dot(const Vec& o) const noexcept { return x * o.x + y * o.y + z * o.z; }
    };
    struct Places {
        std::array<Vec, kSlots> at{};
        int count = 0;
    };

    // Difference of two weights at FOCUS 100 %: exp(kSharpest * difference in depth).
    static constexpr double kSharpest = 6.0;

    // Where `count` slots stand while rotation and tilt are 0.
    static Places places(int count) noexcept {
        constexpr double h = 0.70710678118654752; // 1 / sqrt 2
        constexpr double t = 0.57735026918962576; // 1 / sqrt 3
        constexpr double s = 0.40824829046386302; // 1 / sqrt 6
        constexpr double r = 0.86602540378443865; // sqrt 3 / 2
        constexpr double c = 0.90630778703664996, n = 0.42261826174069944; // cos and sin of 25 degrees
        Places p;
        p.count = std::clamp(count, 0, kSlots);
        switch (p.count) {
            case 1: p.at = {{{0, 0, 1}}}; break;
            case 2: p.at = {{{-h, h, 0}, {h, -h, 0}}}; break;
            case 3: p.at = {{{0, 1, 0}, {r, -0.5, 0}, {-r, -0.5, 0}}}; break;
            case 4: p.at = {{{-t, t, t}, {t, -t, t}, {t, t, -t}, {-t, -t, -t}}}; break;
            // The poles, then the triangle between them; the axis leans 25 degrees towards the viewer.
            case 5: p.at = {{{0, c, n}, {r, -0.5 * n, 0.5 * c}, {-r, -0.5 * n, 0.5 * c}, {0, n, -c}, {0, -c, -n}}}; break;
            // Seen along the middle of a face: three near, three far, each opposite the one three letters on.
            case 6: p.at = {{{0, 2 * s, t}, {h, -s, t}, {-h, -s, t}, {0, -2 * s, -t}, {-h, s, -t}, {h, s, -t}}}; break;
            default: break;
        }
        return p;
    }

    // A point of the ball as the viewer sees it. z = 1 is the nearest point, z = -1 the farthest.
    static Vec turned(const Vec& p, double rotationDeg, double tiltDeg) noexcept {
        const double a = radians(rotationDeg), b = radians(tiltDeg);
        const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        const double x = ca * p.x + sa * p.z, z = ca * p.z - sa * p.x;
        return {x, cb * p.y - sb * z, sb * p.y + cb * z};
    }

    // What the level of each slot is multiplied by: 0..1, their sum is 1 (all 0 if nothing plays), so these are the percentages
    // too. The plain sum keeps the loudness of aligned IRs, they add up in phase: measured, see iterations/11-ir-sphere.md.
    // focus 0..1; a value that is not a number counts as 0.
    static Weights weights(const std::array<bool, kSlots>& playing, double rotationDeg, double tiltDeg, double focus) noexcept {
        const auto p = places(static_cast<int>(std::count(playing.begin(), playing.end(), true)));
        const double f = std::isfinite(focus) ? std::clamp(focus, 0.0, 1.0) : 0.0;
        const double k = kSharpest * f * f; // squared: about half for the nearest of six in the middle of the travel
        std::array<double, kSlots> e{};
        double sum = 0.0;
        for (size_t i = 0, n = 0; i < e.size(); ++i)
            if (playing[i]) sum += e[i] = std::exp(k * turned(p.at[n++], rotationDeg, tiltDeg).z);
        Weights out{};
        if (p.count > 0)
            for (size_t i = 0; i < e.size(); ++i) out[i] = static_cast<float>(e[i] / sum);
        return out;
    }

private:
    static double radians(double degrees) noexcept {
        return std::isfinite(degrees) ? std::remainder(degrees, 360.0) * (3.14159265358979323846 / 180.0) : 0.0;
    }
};

} // namespace buzzrig
