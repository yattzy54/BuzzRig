#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace buzzrig::finish {
using Rect = juce::Rectangle<float>;
using Point = juce::Point<float>;
using Colour = juce::Colour;

struct Textures {
    juce::Image noiseTile {juce::Image::ARGB, 256, 256, false};
    juce::Image brushedMetalTile {juce::Image::ARGB, 256, 256, false};

    Textures() {
        juce::Random rng(0x51a7c39d);
        juce::Image::BitmapData grain(noiseTile, juce::Image::BitmapData::writeOnly);
        juce::Image::BitmapData metal(brushedMetalTile, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < 256; ++y) {
            const int stripe = 24 + rng.nextInt(208);
            const auto alpha = static_cast<juce::uint8>(8 + rng.nextInt(13));
            for (int x = 0; x < 256; ++x) {
                const auto n = static_cast<juce::uint8>(110 + rng.nextInt(36));
                grain.setPixelColour(x, y, Colour::fromRGBA(n, n, n, static_cast<juce::uint8>(10 + rng.nextInt(13))));
                const auto m = static_cast<juce::uint8>(stripe + rng.nextInt(49) - 24);
                metal.setPixelColour(x, y, Colour::fromRGBA(m, m, m, alpha));
            }
        }
    }
};

inline const Textures& textures() {
    static const Textures tiles;
    return tiles;
}

inline Rect disc(Point c, float r) { return {c.x-r, c.y-r, 2*r, 2*r}; }

inline juce::ColourGradient light(Rect b, Colour top, Colour bottom, bool radial = false) {
    const Point source {-0.6f, -0.8f};
    const float span = radial ? juce::jmin(b.getWidth(), b.getHeight())
                              : 0.6f*b.getWidth() + 0.8f*b.getHeight();
    const auto offset = source * (0.5f * span);
    return {top, b.getCentre() + offset, bottom, b.getCentre() - offset, radial};
}

inline void tile(juce::Graphics& g, Rect b, float radius, const juce::Image& image, float opacity = 1.f) {
    juce::Graphics::ScopedSaveState save(g);
    g.setTiledImageFill(image, juce::roundToInt(b.getX()), juce::roundToInt(b.getY()), opacity);
    if (radius > 0) g.fillRoundedRectangle(b, radius);
    else g.fillRect(b);
}

inline void bevel(juce::Graphics& g, Rect b, float radius, juce::uint8 alpha = 64) {
    if (b.getWidth() <= 1.f || b.getHeight() <= 1.f) return;
    const auto rim = b.reduced(0.5f);
    const auto r = juce::jlimit(0.f, 0.5f * juce::jmin(rim.getWidth(), rim.getHeight()), radius - 0.5f);
    // Split the outline at the tangent where the surface turns away from the light.
    const float a = std::atan2(0.6f, 0.8f);
    const float pi = juce::MathConstants<float>::pi;
    auto edge = [&](float angle, Point start, Point corner, Point end, Colour colour) {
        juce::Path p;
        p.addCentredArc(start.x, start.y, r, r, 0.f, angle-a, angle, true);
        p.addCentredArc(corner.x, corner.y, r, r, 0.f, angle, angle+pi*0.5f);
        p.addCentredArc(end.x, end.y, r, r, 0.f, angle+pi*0.5f, angle+pi-a);
        g.setColour(colour);
        g.strokePath(p, juce::PathStrokeType(1.f));
    };
    const auto centres = rim.reduced(r);
    edge(-pi*0.5f, centres.getBottomLeft(), centres.getTopLeft(), centres.getTopRight(),
         Colour::fromRGBA(255,255,255,alpha));
    edge(pi*0.5f, centres.getTopRight(), centres.getBottomRight(), centres.getBottomLeft(),
         Colour::fromRGBA(0,0,0,140));
}

inline void inner(juce::Graphics& g, Rect b, float radius) {
    juce::Graphics::ScopedSaveState save(g);
    juce::Path clip;
    clip.addRoundedRectangle(b, radius);
    g.reduceClipRegion(clip);
    const float h = juce::jlimit(4.f, 8.f, b.getHeight()*0.35f);
    g.setGradientFill({Colour::fromRGBA(0,0,0,175), b.getTopLeft(),
                       juce::Colours::transparentBlack, b.getTopLeft().translated(0,h), false});
    g.fillRect(b.withHeight(h));
    g.setColour(Colour::fromRGBA(255,255,255,28));
    g.fillRect(b.withTop(b.getBottom()-1.f));
}

inline void shadow(juce::Graphics& g, const juce::Path& path) {
    if (!g.clipRegionIntersects(path.getBounds().expanded(20.f).getSmallestIntegerContainer())) return;
    juce::Path contact(path);
    contact.applyTransform(juce::AffineTransform::translation(1.5f,2.5f));
    juce::DropShadow(Colour::fromRGBA(0,0,0,190), 4, {0,0}).drawForPath(g, contact);
    juce::DropShadow(Colour::fromRGBA(0,0,0,110), 12, {4,7}).drawForPath(g, path);
}

inline void shadow(juce::Graphics& g, Rect b, float r) {
    juce::Path p;
    p.addRoundedRectangle(b, r);
    shadow(g, p);
}

inline void face(juce::Graphics& g, Rect b, float r, Colour colour, bool pressed = false) {
    const auto base = Colour(0xff171a20).overlaidWith(colour);
    g.setGradientFill(light(b, base.brighter(0.19f), base.darker(0.5f)));
    g.fillRoundedRectangle(b, r);
    tile(g, b, r, textures().brushedMetalTile, 0.72f);
    if (pressed) inner(g, b, r);
    else bevel(g, b, r);
}

inline void lens(juce::Graphics& g, Point c, float r, Colour colour) {
    const auto b = disc(c,r);
    g.setGradientFill(light(b, colour.brighter(0.35f), colour.darker(0.65f), true));
    g.fillEllipse(b);
    bevel(g,b,r);
}

inline void halo(juce::Graphics& g, Point c, float r, Colour col) {
    juce::ColourGradient glow(col.withAlpha(juce::uint8(90)), c, col.withAlpha(0.f), c.translated(r,0), true);
    glow.addColour(0.55, col.withAlpha(juce::uint8(30)));
    g.setGradientFill(glow);
    g.fillEllipse(disc(c,r));
}
} // namespace buzzrig::finish
