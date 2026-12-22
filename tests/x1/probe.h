#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <numbers>
#include <vector>

namespace x1 {
constexpr double tau = 2 * std::numbers::pi;
using Audio = std::vector<float>;

inline void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

inline Audio input() {
    Audio x(480000);
    check(std::fread(x.data(), sizeof(float), x.size(), stdin) == x.size(),
          "Expected 10 s mono float32 at 48 kHz on stdin");
    return x;
}

inline void save(const char* name, const Audio& y) {
    for (float v : y) check(std::isfinite(v), "Invalid output");
    auto* f = std::fopen(name, "wb");
    check(f && std::fwrite(y.data(), sizeof(float), y.size(), f) == y.size()
          && std::fclose(f) == 0, "Output failed");
}

template<class Render>
void measure(const Audio& x, Render render) {
    Audio y(x.size());
    render(y);
    auto start = std::clock();
    for (int i = 0; i < 10; ++i) render(y);
    std::printf("mono CPU %.2f ns/sample, last %g\n",
                1e9 * (std::clock() - start) / CLOCKS_PER_SEC / (10 * x.size()), y.back());
}
}
