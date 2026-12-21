#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "DesignTokens.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace buzzrig::buzz {

// Industrial Hive branding accents (mapped to DesignTokens)
inline const juce::Colour kBuzzYellow = tokens::accent::neonCyanBright;
inline const juce::Colour kBuzzRed    = tokens::status::clipRed;
inline const juce::Colour kBuzzOrange = tokens::accent::neonCyan;
inline const juce::Colour kBuzzGreen  = tokens::status::inTune;
inline const juce::Colour kBuzzBlue   = tokens::accent::neonCyanBright;

inline const juce::Path& getLogoPath() {
    static const juce::Path kPath = [] {
        static constexpr const char* kPaths[11] = {
            "M245.288 184.474C238.621 223.6 231.392 262.706 222.951 301.492C220.815 310.059 220.043 319.517 214.118 326.511C212.323 328.635 210.027 329.697 207.25 329.697C202.488 329.697 200.383 324.737 200.383 320.619C200.383 310.169 203.35 299.588 205.787 289.458C213.286 253.468 228.365 181.518 228.365 181.518L187.87 185.446C180.702 228.259 171.188 270.782 165.052 313.746C164.24 320.549 162.846 327.503 162.846 334.356C162.846 352.251 178.797 364.284 195.731 364.284C212.664 364.284 230.279 356.629 242.11 343.674C248.978 335.989 254.051 325.439 257.329 312.032C267.375 269.029 274.463 225.394 282.604 182.009L245.298 184.464L245.288 184.474Z",
            "M811.895 301.492C809.759 310.059 808.987 319.517 803.062 326.511C801.267 328.635 798.972 329.697 796.194 329.697C791.432 329.697 789.327 324.737 789.327 320.619C789.327 310.169 792.294 299.588 794.731 289.458C802.23 253.468 817.309 181.518 817.309 181.518L776.815 185.446C769.646 228.259 760.132 270.782 753.996 313.746C753.184 320.549 751.79 327.503 751.79 334.356C751.79 352.251 767.741 364.284 784.675 364.284C801.608 364.284 819.224 356.629 831.054 343.674C837.922 335.989 842.995 325.439 846.273 312.032C856.319 269.029 863.407 225.394 871.548 182.009L834.242 184.464C827.575 223.59 820.347 262.696 811.915 301.482L811.895 301.492Z",
            "M390.59 215.464V186.438L290.222 193.552L285.56 232.067L331.94 226.917L262.24 321.862V357.672L366.549 350.067V312.784L317.212 315.479L390.59 215.464Z",
            "M969.288 181.044L878.495 184.231L877.342 219.149L900.331 217.596L874.314 360.124L918.498 353.26L935.451 214.85L961.518 214.339L969.288 181.044Z",
            "M997.342 280.397L1030.48 279.175C1031.95 270.187 1033.11 261.2 1034.41 252.192L1000.78 253.415L1009.37 209.499L1045.7 208.768L1052.81 179.08L975.265 185.703L943.112 360.123L1022.38 347.859L1024.83 319.894L989 325.535L997.342 280.397Z",
            "M1143.81 188.648C1128.12 169.471 1075.91 182.917 1056.2 189.139C1056.2 189.139 1037.09 303.512 1025.76 360.123L1065.53 349.823L1077.3 287.752L1080.5 286.77L1099.63 355.954L1137.66 342.709L1108.71 274.506C1135.26 260.659 1167.38 216.413 1143.8 188.648H1143.81ZM1083.43 253.655L1091.29 214.649C1091.29 214.649 1121.55 205.932 1121.55 217.414C1121.55 232.414 1095.44 252.323 1083.43 253.655Z",
            "M735.163 56.9691L712.848 87.5067L762.084 123.44L784.399 92.9025L735.163 56.9691Z",
            "M662.601 97.6134C587.959 97.914 532.887 158.783 506.68 228.959C470.667 325.397 485.044 439.41 582.044 437.987C749.634 435.502 839.826 96.932 662.601 97.6134ZM665.588 358.352C641.486 385.144 613.966 399.752 585.583 400.163C569.221 400.414 558.764 395.935 551.565 390.103C543.956 383.941 537.228 373.972 532.747 359.203C530.732 352.55 529.278 345.246 528.416 337.451L689.891 324.846C682.722 337.05 674.561 348.372 665.588 358.342V358.352ZM716.89 257.796C714.665 267.094 711.847 276.372 708.499 285.47L528.526 299.517C530.05 284.728 533.248 269.208 538.181 253.658L720.419 240.011C719.517 245.792 718.344 251.734 716.89 257.796ZM554.503 214.521C579.878 166.438 618.979 135.607 662.771 135.437C678.742 135.377 689.359 139.074 696.598 143.733C703.857 148.412 709.922 155.476 714.494 165.646C718.926 175.495 721.693 187.819 722.525 201.937L554.513 214.521H554.503Z",
            "M502.378 211.887V186.438L402.01 193.552L397.348 232.067L443.727 226.917L374.028 321.862V357.672L478.326 350.067V312.784L428.999 315.479L502.378 211.887Z",
            "M622.929 83.6556L605.675 50L551.435 77.8042H551.425L568.68 111.46L622.929 83.6556Z",
            "M139.535 262.484C163.026 253.507 187.93 214.11 167.507 191.345C159.777 182.077 146.864 178.34 135.114 178.34C116.626 178.34 101.317 181.145 83.2707 184.963L48 359.393C82.1879 365.805 129.169 354.073 150.333 325.046C164.159 306.239 162.244 273.846 139.535 262.484ZM96.1037 311.309L102.971 272.794C113.318 272.794 131.334 277.443 131.334 291.34C131.334 308.303 109.578 309.967 96.0937 311.309H96.1037ZM108.616 242.375L114.02 213.428C114.02 213.428 139.545 208.569 139.545 219.46C139.545 231.714 118.421 240.481 108.626 242.375H108.616Z"
        };

        juce::Path combined;
        combined.setUsingNonZeroWinding(false); // SVG uses fill-rule="evenodd"
        for (const char* d : kPaths) {
            combined.addPath(juce::Drawable::parseSVGPath(juce::String(d)));
        }
        return combined;
    }();
    return kPath;
}

inline const juce::Path& getSignPath() {
    static const juce::Path kPath = [] {
        static constexpr const char* kPaths[3] = {
            "M348.558 57.0051L326.149 87.7L375.591 123.819L398 93.1236L348.558 57.0051Z",
            "M275.691 97.8588C200.735 98.1609 145.432 159.343 119.115 229.882C82.9508 326.817 97.3881 441.417 194.795 439.987C363.09 437.489 453.661 97.174 275.691 97.8588ZM278.691 359.941C254.488 386.871 226.851 401.555 198.349 401.968C181.918 402.22 171.417 397.718 164.189 391.857C156.547 385.663 149.792 375.642 145.291 360.797C143.268 354.11 141.808 346.768 140.942 338.933L303.095 326.263C295.897 338.53 287.702 349.91 278.691 359.931V359.941ZM330.208 258.867C327.973 268.213 325.144 277.539 321.781 286.683L141.053 300.803C142.583 285.938 145.795 270.338 150.748 254.707L333.752 240.99C332.846 246.801 331.668 252.774 330.208 258.867ZM167.139 215.369C192.62 167.038 231.885 136.049 275.862 135.877C291.9 135.817 302.562 139.533 309.831 144.216C317.12 148.92 323.211 156.02 327.802 166.242C332.252 176.142 335.031 188.53 335.866 202.72L167.149 215.369H167.139Z",
            "M235.852 83.8291L218.526 50L164.058 77.9475H164.048L181.375 111.777L235.852 83.8291Z"
        };

        juce::Path combined;
        combined.setUsingNonZeroWinding(false); // SVG uses fill-rule="evenodd"
        for (const char* d : kPaths) {
            combined.addPath(juce::Drawable::parseSVGPath(juce::String(d)));
        }
        return combined;
    }();
    return kPath;
}

inline void drawTransformedPath(juce::Graphics& g,
                                const juce::Path& src,
                                juce::Rectangle<float> target,
                                juce::Colour fillCol,
                                bool neonBacklight) {
    const auto pb = src.getBounds();
    if (pb.isEmpty() || target.isEmpty())
        return;

    const float scale = std::min(target.getWidth() / pb.getWidth(),
                                 target.getHeight() / pb.getHeight());
    const float tx = target.getCentreX() - pb.getCentreX() * scale;
    const float ty = target.getCentreY() - pb.getCentreY() * scale;
    const auto xf = juce::AffineTransform::scale(scale).translated(tx, ty);

    juce::Path mapped(src);
    mapped.applyTransform(xf);
    mapped.setUsingNonZeroWinding(false);

    if (neonBacklight) {
        const float glowW = std::clamp(target.getHeight() * 0.09f, 2.0f, 10.0f);
        // Grounding drop shadow
        g.setColour(juce::Colours::black.withAlpha(0.68f));
        g.fillPath(mapped, juce::AffineTransform::translation(0.0f, 2.5f));
        // Multi-pass Industrial Hive orange bloom
        g.setColour(tokens::accent::neonCyan.withAlpha(0.18f));
        g.strokePath(mapped, juce::PathStrokeType(glowW * 1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(tokens::accent::neonCyan.withAlpha(0.32f));
        g.strokePath(mapped, juce::PathStrokeType(glowW * 0.72f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setColour(fillCol);
    g.fillPath(mapped);

    if (neonBacklight) {
        g.setColour(tokens::accent::neonCyanBright.withAlpha(0.42f));
        g.strokePath(mapped, juce::PathStrokeType(0.9f));
    }
}

inline void drawLogo(juce::Graphics& g,
                     juce::Rectangle<float> target,
                     juce::Colour fillCol = tokens::accent::neonCyanBright,
                     bool neonBacklight = true) {
    drawTransformedPath(g, getLogoPath(), target, fillCol, neonBacklight);
}

inline void drawSign(juce::Graphics& g,
                     juce::Rectangle<float> target,
                     juce::Colour fillCol = tokens::accent::neonCyanBright,
                     bool neonBacklight = true) {
    drawTransformedPath(g, getSignPath(), target, fillCol, neonBacklight);
}

inline void drawHiveClusterIcon(juce::Graphics& g,
                                juce::Point<float> centre,
                                float radius,
                                juce::Colour col = tokens::accent::neonCyan) {
    auto hexAt = [](juce::Point<float> c, float r) {
        juce::Path p;
        for (int i = 0; i < 6; ++i) {
            const float a = static_cast<float>(i) * (juce::MathConstants<float>::pi / 3.0f)
                          + juce::MathConstants<float>::pi / 6.0f;
            const float px = c.x + std::cos(a) * r;
            const float py = c.y + std::sin(a) * r;
            if (i == 0) p.startNewSubPath(px, py);
            else p.lineTo(px, py);
        }
        p.closeSubPath();
        return p;
    };

    const float hr = radius * 0.42f;
    const float dx = hr * 1.85f;
    const float dy = hr * 1.60f;
    const std::array<juce::Point<float>, 3> offsets = {{
        {0.0f, -dy * 0.55f},
        {-dx * 0.5f, dy * 0.35f},
        {dx * 0.5f, dy * 0.35f}
    }};

    for (const auto& off : offsets) {
        const auto h = hexAt(centre + off, hr);
        g.setColour(col.withAlpha(0.24f));
        g.strokePath(h, juce::PathStrokeType(3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(col.withAlpha(0.85f));
        g.strokePath(h, juce::PathStrokeType(1.3f));
    }
}

/**
 * Draws BuzzÖuter's signature CRT / VHS horizontal chromatic spectrum glitch wings
 * tearing in from the left & right edges toward a dark high-contrast center portal.
 */
inline void drawCrtGlitchHorizon(juce::Graphics& g,
                                 juce::Rectangle<float> bounds,
                                 float intensity = 1.0f,
                                 float animPhase = 0.0f) {
    if (bounds.isEmpty() || intensity <= 0.01f)
        return;

    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(bounds.toNearestInt());

    static const std::array<juce::Colour, 5> kSpectrum = {
        kBuzzRed, kBuzzOrange, kBuzzYellow, kBuzzGreen, kBuzzBlue
    };

    const float top = bounds.getY();
    const float bot = bounds.getBottom();
    const float H = std::max(1.0f, bounds.getHeight());
    const float W = bounds.getWidth();
    const float stepY = H > 120.0f ? 4.0f : 3.0f;

    uint32_t seed = 0xB0220E7Du;
    auto nextRand = [&seed]() noexcept -> float {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>((seed >> 8) & 0xFFFFu) / 65535.0f;
    };

    const float pulse = 0.88f + 0.12f * std::sin(animPhase);

    for (float y = top; y < bot; y += stepY) {
        const float ny = (y - top) / H; // 0..1
        // Smooth vertical spectrum progression like Hold Me Up / Buzz Of Us covers
        const float sPos = ny * static_cast<float>(kSpectrum.size() - 1);
        const int idx0 = std::clamp(static_cast<int>(sPos), 0, static_cast<int>(kSpectrum.size()) - 2);
        const float frac = sPos - static_cast<float>(idx0);
        const auto rowCol = kSpectrum[static_cast<size_t>(idx0)].interpolatedWith(kSpectrum[static_cast<size_t>(idx0 + 1)], frac);

        const float rL = nextRand();
        const float rR = nextRand();
        const float barAlpha = (0.14f + 0.28f * rL) * intensity * pulse;

        // Wing reach tapers near center so logo stays crisp and legible
        const float leftW = W * (0.14f + 0.26f * rL * rL);
        const float rightW = W * (0.14f + 0.26f * rR * rR);

        juce::ColourGradient gradL(rowCol.withAlpha(barAlpha), bounds.getX(), y,
                                   juce::Colours::transparentBlack, bounds.getX() + leftW, y, false);
        g.setGradientFill(gradL);
        g.fillRect(bounds.getX(), y, leftW, stepY * 0.56f);

        juce::ColourGradient gradR(rowCol.withAlpha(barAlpha), bounds.getRight(), y,
                                   juce::Colours::transparentBlack, bounds.getRight() - rightW, y, false);
        g.setGradientFill(gradR);
        g.fillRect(bounds.getRight() - rightW, y, rightW, stepY * 0.56f);

        // Occasional thin scanline streak
        if (rL > 0.86f && rR > 0.55f) {
            g.setColour(rowCol.withAlpha(0.11f * intensity));
            g.fillRect(bounds.getX(), y, W, 1.0f);
        }
    }

    // Subtle dark CRT scanline overlay across entire region
    g.setColour(juce::Colours::black.withAlpha(0.28f * std::min(1.0f, intensity)));
    for (float y = top + stepY * 0.5f; y < bot; y += stepY) {
        g.fillRect(bounds.getX(), y, W, 1.2f);
    }
}

inline void drawSpectrumHairline(juce::Graphics& g, juce::Rectangle<float> bar) {
    if (bar.isEmpty())
        return;

    juce::ColourGradient grad(kBuzzRed, bar.getX(), bar.getY(),
                              kBuzzBlue, bar.getRight(), bar.getY(), false);
    grad.addColour(0.25, kBuzzOrange);
    grad.addColour(0.50, kBuzzYellow);
    grad.addColour(0.75, kBuzzGreen);
    g.setGradientFill(grad);
    g.fillRect(bar);
}

inline void drawHazardTrim(juce::Graphics& g,
                           juce::Rectangle<float> strip,
                           juce::Colour yellowCol,
                           juce::Colour darkCol,
                           float alpha = 0.7f) {
    if (strip.isEmpty())
        return;

    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(strip.toNearestInt());

    g.setColour(darkCol.withAlpha(alpha));
    g.fillRect(strip);

    g.setColour(yellowCol.withAlpha(alpha));
    const float stripeH = 8.0f;
    const float w = strip.getWidth();
    for (float y = strip.getY() - stripeH; y < strip.getBottom() + w * 0.85f + stripeH; y += stripeH * 2.2f) {
        juce::Path p;
        p.startNewSubPath(strip.getX() - 1.0f, y);
        p.lineTo(strip.getRight() + 1.0f, y - w * 0.85f);
        p.lineTo(strip.getRight() + 1.0f, y - w * 0.85f + stripeH);
        p.lineTo(strip.getX() - 1.0f, y + stripeH);
        p.closeSubPath();
        g.fillPath(p);
    }
}

} // namespace buzzrig::buzz
