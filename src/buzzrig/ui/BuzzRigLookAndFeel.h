#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "DesignTokens.h"
#include "HardwareFinish.h"
#include "BuzzRigAssets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace buzzrig {

// Legacy palette names mapped 1:1 to BuzzRig Industrial Hive tokens
namespace palette {
inline const juce::Colour kBgObsidian   = tokens::surface::bgBase;
inline const juce::Colour kBgChassis    = tokens::surface::bgPanel;
inline const juce::Colour kBgPanel      = tokens::surface::bgPanel;
inline const juce::Colour kBgCard       = tokens::surface::bgPanelElevated;
inline const juce::Colour kBorder       = tokens::border::subtle;
inline const juce::Colour kTextPrimary  = tokens::text::primary;
inline const juce::Colour kTextSecondary= tokens::text::secondary;
inline const juce::Colour kTextMuted    = tokens::text::muted;

inline const juce::Colour kCyan         = tokens::accent::neonCyanBright;
inline const juce::Colour kAmber        = tokens::accent::neonCyanBright;
inline const juce::Colour kCrimson      = tokens::status::clipRed;
inline const juce::Colour kEmerald      = tokens::status::inTune;
inline const juce::Colour kViolet       = tokens::accent::neonCyan;
inline const juce::Colour kTeal         = tokens::accent::neonCyanBright;
inline const juce::Colour kGold         = tokens::accent::neonCyanBright;
inline const juce::Colour kChug         = tokens::accent::neonCyan;

inline const juce::Colour kBuzzYellow   = tokens::accent::neonCyanBright;
inline const juce::Colour kBuzzRed      = tokens::status::clipRed;
inline const juce::Colour kBuzzOrange   = tokens::accent::neonCyan;
inline const juce::Colour kBuzzGreen    = tokens::status::inTune;
inline const juce::Colour kBuzzBlue     = tokens::accent::neonCyanBright;
} // namespace palette

// ============================================================================
// Embedded Industrial Hive Seamless Hex Mesh & Procedural Textures
// ============================================================================

inline const juce::Image& getHiveHexMeshImage() {
    static juce::Image mesh = [] {
        return juce::ImageCache::getFromMemory(
            buzzrig_assets::hive_hex_mesh_jpg,
            buzzrig_assets::hive_hex_mesh_jpgSize);
    }();
    return mesh;
}

inline const juce::Image& getChannelPlate(int ch) {
    static juce::Image imgs[4] = {
        juce::ImageCache::getFromMemory(buzzrig_assets::plate_clean_png, buzzrig_assets::plate_clean_pngSize),
        juce::ImageCache::getFromMemory(buzzrig_assets::plate_rust_png,  buzzrig_assets::plate_rust_pngSize),
        juce::ImageCache::getFromMemory(buzzrig_assets::plate_hot_png,   buzzrig_assets::plate_hot_pngSize),
        juce::ImageCache::getFromMemory(buzzrig_assets::plate_buzz_png,  buzzrig_assets::plate_buzz_pngSize)
    };
    return imgs[std::clamp(ch, 0, 3)];
}
inline const juce::Image& getAmpBuzzHead() {
    static juce::Image img = juce::ImageCache::getFromMemory(buzzrig_assets::amp_buzz_head_jpg, buzzrig_assets::amp_buzz_head_jpgSize);
    return img;
}
inline const juce::Image& getAmpGrille(int ch) {
    static juce::Image imgs[3] = {
        juce::ImageCache::getFromMemory(buzzrig_assets::amp_clean_grille_jpg, buzzrig_assets::amp_clean_grille_jpgSize),
        juce::ImageCache::getFromMemory(buzzrig_assets::amp_rust_grille_jpg,  buzzrig_assets::amp_rust_grille_jpgSize),
        juce::ImageCache::getFromMemory(buzzrig_assets::amp_hot_grille_jpg,   buzzrig_assets::amp_hot_grille_jpgSize)
    };
    return imgs[std::clamp(ch, 0, 2)];
}
inline const juce::Image& getAmpBadgeBand(int ch) {
    static juce::Image imgs[3] = {
        juce::ImageCache::getFromMemory(buzzrig_assets::amp_clean_badge_band_jpg, buzzrig_assets::amp_clean_badge_band_jpgSize),
        juce::ImageCache::getFromMemory(buzzrig_assets::amp_rust_badge_band_jpg,  buzzrig_assets::amp_rust_badge_band_jpgSize),
        juce::ImageCache::getFromMemory(buzzrig_assets::amp_hot_badge_band_jpg,   buzzrig_assets::amp_hot_badge_band_jpgSize)
    };
    return imgs[std::clamp(ch, 0, 2)];
}
inline const juce::Image& getEqHeaderBadge() {
    static juce::Image img = juce::ImageCache::getFromMemory(buzzrig_assets::eq_header_badge_png, buzzrig_assets::eq_header_badge_pngSize);
    return img;
}
inline const juce::Image& getEqRackEarL() {
    static juce::Image img = juce::ImageCache::getFromMemory(buzzrig_assets::eq_rack_ear_l_png, buzzrig_assets::eq_rack_ear_l_pngSize);
    return img;
}
inline const juce::Image& getEqRackEarR() {
    static juce::Image img = juce::ImageCache::getFromMemory(buzzrig_assets::eq_rack_ear_r_png, buzzrig_assets::eq_rack_ear_r_pngSize);
    return img;
}
inline const juce::Image& getPedalWowTreadle() {
    static juce::Image img = juce::ImageCache::getFromMemory(buzzrig_assets::pedal_wow_treadle_png, buzzrig_assets::pedal_wow_treadle_pngSize);
    return img;
}
inline const juce::Image& getPedalDrtWindow() {
    static juce::Image img = juce::ImageCache::getFromMemory(buzzrig_assets::pedal_drt_window_png, buzzrig_assets::pedal_drt_window_pngSize);
    return img;
}

inline juce::Path makeHexagonPath(juce::Point<float> c, float r, float angleOffset = 0.0f) {
    juce::Path hex;
    for (int i = 0; i < 6; ++i) {
        const float a = angleOffset + static_cast<float>(i) * (juce::MathConstants<float>::twoPi / 6.0f);
        const float px = c.x + std::cos(a) * r;
        const float py = c.y + std::sin(a) * r;
        if (i == 0) hex.startNewSubPath(px, py);
        else hex.lineTo(px, py);
    }
    hex.closeSubPath();
    return hex;
}

inline void drawNeonGlowRect(juce::Graphics& g, juce::Rectangle<float> bounds,
                               float cornerR, float intensity = 1.0f,
                               juce::Colour glowCol = tokens::accent::neonCyan) {
    if (intensity <= 0.01f)
        return;
    const float a = tokens::effects::neonGlowAlpha * intensity;
    for (int i = 3; i >= 1; --i) {
        const float t = static_cast<float>(i);
        g.setColour(glowCol.withAlpha(a * (0.28f / t)));
        g.drawRoundedRectangle(bounds.expanded(t * 2.2f), cornerR + t * 1.4f, t * 1.6f);
    }
}

inline void drawNeonGlowEllipse(juce::Graphics& g, juce::Point<float> c,
                                  float radius, float intensity = 1.0f) {
    if (intensity <= 0.01f)
        return;
    const float a = tokens::effects::neonGlowAlpha * intensity;
    juce::ColourGradient grad(tokens::accent::neonCyan.withAlpha(a * 0.65f), c.x, c.y,
                              juce::Colours::transparentBlack, c.x + radius, c.y, true);
    g.setGradientFill(grad);
    g.fillEllipse(c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
}

inline void drawHexMeshFill(juce::Graphics& g, juce::Rectangle<float> bounds,
                            float cornerR, float tileSize = 180.0f,
                            float opacity = 0.88f, float backlightAlpha = 0.0f,
                            juce::Colour backlightCol = tokens::accent::neonCyan) {
    juce::Path clip;
    clip.addRoundedRectangle(bounds, cornerR);

    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(clip);

    g.setGradientFill(finish::light(bounds, tokens::surface::bgPanel, tokens::surface::bgBase));
    g.fillRect(bounds);

    if (backlightAlpha > 0.005f) {
        juce::ColourGradient bg(backlightCol.withAlpha(backlightAlpha),
                                bounds.getCentreX(), bounds.getCentreY(),
                                juce::Colours::transparentBlack,
                                bounds.getX(), bounds.getY(), true);
        g.setGradientFill(bg);
        g.fillRect(bounds);
    }

    const auto& mesh = getHiveHexMeshImage();
    if (mesh.isValid() && tileSize >= 16.0f) {
        g.setOpacity(opacity);
        const int step = static_cast<int>(tileSize);
        for (int ty = static_cast<int>(bounds.getY()); ty < static_cast<int>(bounds.getBottom()); ty += step) {
            for (int tx = static_cast<int>(bounds.getX()); tx < static_cast<int>(bounds.getRight()); tx += step) {
                g.drawImage(mesh,
                            tx, ty, step, step,
                            0, 0, mesh.getWidth(), mesh.getHeight());
            }
        }
        g.setOpacity(1.0f);
    }

    finish::inner(g, bounds, cornerR);
}

inline void drawInsetPanel(juce::Graphics& g, juce::Rectangle<float> bounds,
                           float cornerR,
                           juce::Colour fillCol = tokens::surface::bgBase,
                           juce::Colour borderCol = tokens::border::subtle,
                           bool activeGlow = false) {
    if (activeGlow)
        drawNeonGlowRect(g, bounds, cornerR, 0.75f);

    g.setGradientFill(finish::light(bounds, fillCol.darker(0.52f), fillCol.brighter(0.08f)));
    g.fillRoundedRectangle(bounds, cornerR);
    finish::tile(g, bounds, cornerR, finish::textures().noiseTile, 0.45f);
    finish::inner(g, bounds.reduced(1.f), cornerR);

    g.setColour(activeGlow ? tokens::border::active : borderCol);
    g.drawRoundedRectangle(bounds.reduced(0.5f), cornerR, activeGlow ? 1.2f : 1.0f);
}

inline void drawHexBolt(juce::Graphics& g, juce::Point<float> c, float r = 3.8f) {
    g.setColour(juce::Colours::black.withAlpha(0.68f));
    g.fillEllipse(c.x - r, c.y - r + 0.8f, r * 2.0f, r * 2.0f);
    juce::ColourGradient grad(juce::Colour{0xff595e68}, c.x - r * 0.5f, c.y - r * 0.5f,
                              juce::Colour{0xff1c1e22}, c.x + r * 0.5f, c.y + r * 0.5f, false);
    g.setGradientFill(grad);
    g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    g.setColour(juce::Colours::black.withAlpha(0.65f));
    g.fillPath(makeHexagonPath(c, r * 0.46f));
    finish::inner(g, finish::disc(c,r),r);
}

inline void drawSocketScrew(juce::Graphics& g, juce::Point<float> c, float r = 4.2f) {
    // Countersink recess
    g.setColour(juce::Colours::black.withAlpha(0.72f));
    g.fillEllipse(c.x - r * 1.18f, c.y - r * 1.18f, r * 2.36f, r * 2.36f);
    g.setColour(juce::Colours::white.withAlpha(0.10f));
    g.drawEllipse(c.x - r * 1.12f, c.y - r * 1.12f + 0.4f, r * 2.24f, r * 2.24f, 0.7f);

    // Beveled machined steel screw head
    juce::ColourGradient head(juce::Colour{0xff767c87}, c.x - r * 0.5f, c.y - r * 0.6f,
                              juce::Colour{0xff1f2228}, c.x + r * 0.5f, c.y + r * 0.6f, false);
    g.setGradientFill(head);
    g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);

    finish::inner(g, finish::disc(c,r*1.18f), r*1.18f);
    // Subtle top-left rim specular arc
    juce::Path rim;
    rim.addCentredArc(c.x, c.y, r - 0.5f, r - 0.5f, 0.0f, -2.5f, -0.4f, true);
    g.setColour(juce::Colours::white.withAlpha(0.32f));
    g.strokePath(rim, juce::PathStrokeType(0.8f));

    // Deep hexagonal Allen socket
    g.setColour(juce::Colour{0xff08090c});
    g.fillPath(makeHexagonPath(c, r * 0.48f, 0.25f));
    g.setColour(juce::Colours::white.withAlpha(0.12f));
    g.strokePath(makeHexagonPath(c, r * 0.48f, 0.25f), juce::PathStrokeType(0.55f));
}

inline void drawQuarterInchJack(juce::Graphics& g, juce::Point<float> c, float r = 11.5f, bool brassTint = false) {
    // Grounding shadow
    g.setColour(juce::Colours::black.withAlpha(0.68f));
    g.fillEllipse(c.x - r * 1.15f, c.y - r * 1.05f + 1.5f, r * 2.3f, r * 2.3f);

    // Chamfered 6-sided hex mounting nut
    const auto nut = makeHexagonPath(c, r * 1.12f, juce::MathConstants<float>::pi / 6.0f);
    const juce::Colour nutTop = brassTint ? juce::Colour{0xffb98b52} : juce::Colour{0xff8a919e};
    const juce::Colour nutBot = brassTint ? juce::Colour{0xff47311a} : juce::Colour{0xff282c34};
    juce::ColourGradient nutGrad(nutTop, c.x - r, c.y - r, nutBot, c.x + r, c.y + r, false);
    g.setGradientFill(nutGrad);
    g.fillPath(nut);
    g.setColour(juce::Colours::white.withAlpha(0.20f));
    g.strokePath(nut, juce::PathStrokeType(0.8f));

    // Machined washer ring
    const float wr = r * 0.80f;
    juce::ColourGradient wGrad(nutBot.brighter(0.22f), c.x - wr, c.y - wr,
                               nutTop.brighter(0.10f), c.x + wr, c.y + wr, false);
    g.setGradientFill(wGrad);
    g.fillEllipse(c.x - wr, c.y - wr, wr * 2.0f, wr * 2.0f);

    // Inner threaded collar
    const float cr = r * 0.56f;
    g.setColour(juce::Colour{0xff191b20});
    g.fillEllipse(c.x - cr, c.y - cr, cr * 2.0f, cr * 2.0f);
    g.setColour(nutTop.withAlpha(0.55f));
    g.drawEllipse(c.x - cr, c.y - cr, cr * 2.0f, cr * 2.0f, 1.0f);

    // Deep black 1/4" bore
    const float br = r * 0.42f;
    g.setColour(juce::Colour{0xff040406});
    g.fillEllipse(finish::disc(c,br));
    finish::inner(g, finish::disc(c,br),br);
}

inline void drawLouverVents(juce::Graphics& g, juce::Rectangle<float> bounds,
                            int count = 6, bool vertical = true,
                            juce::Colour glowCol = tokens::accent::neonCyan,
                            float glowAlpha = 0.0f) {
    if (count <= 0 || bounds.isEmpty())
        return;

    for (int i = 0; i < count; ++i) {
        const float t0 = (static_cast<float>(i) + 0.18f) / static_cast<float>(count);
        const float t1 = (static_cast<float>(i) + 0.68f) / static_cast<float>(count);
        juce::Rectangle<float> slot;
        if (vertical) {
            const float x0 = bounds.getX() + bounds.getWidth() * t0;
            const float x1 = bounds.getX() + bounds.getWidth() * t1;
            slot = juce::Rectangle<float>(x0, bounds.getY(), std::max(2.0f, x1 - x0), bounds.getHeight());
        } else {
            const float y0 = bounds.getY() + bounds.getHeight() * t0;
            const float y1 = bounds.getY() + bounds.getHeight() * t1;
            slot = juce::Rectangle<float>(bounds.getX(), y0, bounds.getWidth(), std::max(2.0f, y1 - y0));
        }

        const float sr = std::min(slot.getWidth(), slot.getHeight()) * 0.45f;
        g.setGradientFill(finish::light(slot, juce::Colour(0xff040506), juce::Colour(0xff1a1d21)));
        g.fillRoundedRectangle(slot, sr);
        finish::inner(g, slot, sr);

        if (glowAlpha > 0.01f) {
            juce::ColourGradient gg(glowCol.withAlpha(glowAlpha), slot.getCentreX(), slot.getBottom() - 2.0f,
                                    juce::Colours::transparentBlack, slot.getCentreX(), slot.getY(), false);
            g.setGradientFill(gg);
            g.fillRoundedRectangle(slot.reduced(0.8f), sr);
        }

        // Bottom/right lip highlight
        g.setColour(juce::Colours::white.withAlpha(0.11f));
        g.drawRoundedRectangle(slot.expanded(0.3f), sr, 0.7f);
    }
}

inline void drawIndustrialNameplate(juce::Graphics& g, juce::Rectangle<float> bounds,
                                    const juce::String& text, bool isOn = true,
                                    const juce::String& subtext = {}) {
    const float cr = 2.5f;
    // Recessed dark base plate
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(bounds.translated(0.0f, 1.0f), cr);
    juce::ColourGradient plate(juce::Colour{0xff22252b}, bounds.getX(), bounds.getY(),
                               juce::Colour{0xff101114}, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(plate);
    g.fillRoundedRectangle(bounds, cr);
    finish::tile(g, bounds, cr, finish::textures().brushedMetalTile);
    finish::inner(g, bounds.reduced(1.f), cr);
    g.setColour((isOn ? tokens::accent::neonCyan : tokens::border::strong).withAlpha(isOn ? 0.55f : 0.45f));
    g.drawRoundedRectangle(bounds.reduced(0.4f), cr, 0.9f);

    // 2 micro-rivets
    const float ry = bounds.getCentreY();
    for (float rx : {bounds.getX() + 7.0f, bounds.getRight() - 7.0f}) {
        g.setColour(juce::Colour{0xff595e68});
        g.fillEllipse(rx - 1.8f, ry - 1.8f, 3.6f, 3.6f);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.fillEllipse(rx - 0.7f, ry - 0.7f, 1.4f, 1.4f);
    }

    const auto textArea = bounds.reduced(14.0f, 0.0f);
    if (subtext.isNotEmpty()) {
        g.setColour(isOn ? tokens::text::primary : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(11.5f, true, tokens::typography::labelTracking));
        g.drawText(text, textArea.withWidth(textArea.getWidth() * 0.44f), juce::Justification::centredLeft);
        g.setColour(isOn ? tokens::accent::neonCyanBright.withAlpha(0.90f) : tokens::text::muted);
        g.setFont(tokens::typography::monoFont(8.5f, true));
        g.drawText(subtext, textArea.withTrimmedLeft(textArea.getWidth() * 0.40f), juce::Justification::centredRight);
    } else {
        g.setColour(isOn ? tokens::text::primary : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(11.5f, true, tokens::typography::labelTracking));
        g.drawText(text, textArea, juce::Justification::centred);
    }
}

inline void drawRustPatina(juce::Graphics& g, juce::Rectangle<float> bounds, uint32_t seed = 0x9E3B08u);

inline void drawStompboxChassis(juce::Graphics& g, juce::Rectangle<float> bounds,
                                juce::Colour topCol, juce::Colour botCol,
                                float cornerR = 10.0f,
                                bool isRust = false,
                                bool showJacks = true) {
    // Side 1/4" jack nut hints
    if (showJacks) {
        const float jy = bounds.getY() + bounds.getHeight() * 0.24f;
        g.setGradientFill(finish::light({bounds.getX(),jy-8.f,bounds.getWidth(),16.f},
                                       juce::Colour(0xff6e7682),juce::Colour(0xff252930)));
        g.fillRoundedRectangle(bounds.getX() - 4.0f, jy - 8.0f, 5.0f, 16.0f, 1.5f);
        g.fillRoundedRectangle(bounds.getRight() - 1.0f, jy - 8.0f, 5.0f, 16.0f, 1.5f);
    }

    finish::shadow(g, bounds, cornerR);

    // Outer die-cast bevel wall
    {
        juce::Graphics::ScopedSaveState ss(g);
        juce::Path clip;
        clip.addRoundedRectangle(bounds, cornerR);
        g.reduceClipRegion(clip);

        g.setGradientFill(finish::light(bounds, topCol.brighter(0.24f), botCol.darker(0.5f)));
        g.fillRect(bounds);

        // Deep bottom lip edge
        g.setColour(juce::Colours::black.withAlpha(0.62f));
        g.fillRect(bounds.getX(), bounds.getBottom() - 6.0f, bounds.getWidth(), 6.0f);
    }

    // Inner deck plate
    const auto deck = bounds.reduced(3.5f, 3.5f).withTrimmedBottom(2.5f);
    const float deckR = std::max(3.0f, cornerR - 2.5f);
    {
        juce::Graphics::ScopedSaveState ss(g);
        juce::Path clip;
        clip.addRoundedRectangle(deck, deckR);
        g.reduceClipRegion(clip);

        g.setGradientFill(finish::light(deck, topCol, botCol));
        g.fillRect(deck);
        finish::tile(g, deck, deckR, finish::textures().noiseTile);
        finish::tile(g, deck, deckR, finish::textures().brushedMetalTile, 0.55f);

        if (isRust)
            drawRustPatina(g, deck, 0x7A2F11u);
    }
    finish::bevel(g, bounds, cornerR, 76);
    finish::bevel(g, deck, deckR, 52);

    // 4 Corner socket-head screws
    const float inset = std::max(10.5f, cornerR * 1.05f);
    drawSocketScrew(g, {deck.getX() + inset, deck.getY() + inset}, 3.9f);
    drawSocketScrew(g, {deck.getRight() - inset, deck.getY() + inset}, 3.9f);
    drawSocketScrew(g, {deck.getX() + inset, deck.getBottom() - inset}, 3.9f);
    drawSocketScrew(g, {deck.getRight() - inset, deck.getBottom() - inset}, 3.9f);
}

inline void drawIndustrialChassis(juce::Graphics& g, juce::Rectangle<float> bounds,
                                  juce::Colour baseTop, juce::Colour baseBot,
                                  float cornerR,
                                  float grainAlpha = tokens::effects::grainOpacity,
                                  bool drawBolts = true) {
    finish::shadow(g, bounds, cornerR);
    juce::Path clip;
    clip.addRoundedRectangle(bounds, cornerR);

    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(clip);

        g.setGradientFill(finish::light(bounds, baseTop, baseBot));
        g.fillRect(bounds);
        finish::tile(g, bounds, cornerR, finish::textures().brushedMetalTile,
                     juce::jlimit(0.f, 1.f, grainAlpha / tokens::effects::grainOpacity));
        // Bottom edge shade
        g.setColour(juce::Colours::black.withAlpha(0.48f));
        g.fillRect(bounds.getX(), bounds.getBottom() - 4.0f, bounds.getWidth(), 4.0f);
    }

    finish::bevel(g, bounds, cornerR);

    if (drawBolts && bounds.getWidth() > 48.0f && bounds.getHeight() > 48.0f) {
        const float inset = std::max(9.0f, cornerR * 0.9f);
        drawHexBolt(g, {bounds.getX() + inset, bounds.getY() + inset});
        drawHexBolt(g, {bounds.getRight() - inset, bounds.getY() + inset});
        drawHexBolt(g, {bounds.getX() + inset, bounds.getBottom() - inset});
        drawHexBolt(g, {bounds.getRight() - inset, bounds.getBottom() - inset});
    }
}

// Backwards-compatible helper name
inline void drawBrushedMetalPanel(juce::Graphics& g, juce::Rectangle<float> bounds,
                                  juce::Colour baseTop, juce::Colour baseBot,
                                  float cornerR, float scratchAlpha = tokens::effects::grainOpacity) {
    drawIndustrialChassis(g, bounds, baseTop, baseBot, cornerR, scratchAlpha, false);
}

inline void drawRustPatina(juce::Graphics& g, juce::Rectangle<float> bounds, uint32_t seed) {
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(bounds.toNearestInt());

    auto nextRand = [&seed]() noexcept -> float {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>((seed >> 8) & 0xFFFFu) / 65535.0f;
    };

    for (int i = 0; i < 28; ++i) {
        const float x = bounds.getX() + nextRand() * bounds.getWidth();
        const float y = bounds.getY() + nextRand() * bounds.getHeight();
        const float r = 10.0f + nextRand() * 36.0f;
        const auto col = (i % 2 == 0) ? tokens::accent::neonCyanBright : tokens::accent::cyberPurple;
        juce::ColourGradient rg(col.withAlpha(0.10f + nextRand() * 0.14f), x, y,
                                juce::Colours::transparentBlack, x + r, y, true);
        g.setGradientFill(rg);
        g.fillEllipse(x - r, y - r, r * 2.0f, r * 2.0f);
    }
}

inline void drawGlowingTubeRow(juce::Graphics& g, juce::Rectangle<float> grille,
                               int numTubes = 4, float intensity = 0.85f,
                               juce::Colour glowCol = tokens::accent::neonCyan) {
    if (numTubes <= 0 || intensity <= 0.01f)
        return;

    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(grille.toNearestInt());

    const float spanW = grille.getWidth() * 0.72f;
    const float startX = grille.getCentreX() - spanW * 0.5f;
    const float step = (numTubes > 1) ? spanW / static_cast<float>(numTubes - 1) : 0.0f;
    const float tubeH = grille.getHeight() * 0.62f;
    const float tubeW = std::clamp(grille.getHeight() * 0.22f, 22.0f, 44.0f);
    const float topY = grille.getBottom() - tubeH - 8.0f;

    for (int i = 0; i < numTubes; ++i) {
        const float cx = (numTubes > 1) ? (startX + static_cast<float>(i) * step) : grille.getCentreX();
        const auto tube = juce::Rectangle<float>(cx - tubeW * 0.5f, topY, tubeW, tubeH);

        // Soft ambient tube bloom
        drawNeonGlowEllipse(g, {cx, tube.getCentreY() + tubeH * 0.14f}, tubeW * 1.9f, intensity * 0.75f);

        // Glass envelope silhouette
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.fillRoundedRectangle(tube, tubeW * 0.45f);
        g.setColour(glowCol.withAlpha(0.22f * intensity));
        g.drawRoundedRectangle(tube, tubeW * 0.45f, 1.0f);

        // Glowing heater filament core
        const float fH = tubeH * 0.44f;
        const float fY = tube.getCentreY() - fH * 0.3f;
        juce::ColourGradient fil(tokens::accent::neonCyanBright.withAlpha(0.85f * intensity), cx, fY,
                                 glowCol.withAlpha(0.32f * intensity), cx, fY + fH, false);
        g.setGradientFill(fil);
        g.fillRoundedRectangle(cx - 2.6f, fY, 5.2f, fH, 2.0f);
        g.setColour(juce::Colour{0xffffdfc0}.withAlpha(0.55f * intensity));
        g.fillRoundedRectangle(cx - 1.0f, fY + 3.0f, 2.0f, fH - 6.0f, 1.0f);
    }
}

inline void drawLedJewel(juce::Graphics& g, juce::Point<float> c, float radius,
                         bool isOn, juce::Colour onCol = tokens::status::ledOn) {
    finish::lens(g, c, radius+1.6f, juce::Colour(0xff282d35));
    if (isOn) finish::halo(g, c, radius*3.6f, onCol);
    const auto col = isOn ? onCol : tokens::status::ledOff;
    juce::ColourGradient jewel(isOn ? col.interpolatedWith(juce::Colours::white,0.8f) : col.brighter(0.15f),
                               c, col.darker(0.45f), c.translated(radius,0), true);
    jewel.addColour(0.62, col);
    g.setGradientFill(jewel);
    g.fillEllipse(finish::disc(c,radius));
    g.setColour(juce::Colours::white.withAlpha(isOn ? 0.88f : 0.22f));
    g.fillEllipse(finish::disc(c.translated(-0.3f*radius,-0.4f*radius),radius*0.2f));
}

// 24-names: the pictures of amp channels 1 and 2 carry their old names. Until 16-amp-glass brings new pictures, an opaque plate
// with the present name covers the old one. `area` is the part of the picture to cover.
inline void drawAmpNamePlate(juce::Graphics& g, juce::Rectangle<float> area, int channelIdx, float fontSize, float brightness) {
    const auto col = channelIdx == 1 ? juce::Colour{0xff2ec5ff} : juce::Colour{0xffb04dff};
    const float cr = std::min(4.0f, area.getHeight() * 0.15f);
    g.setColour(juce::Colour{0xff080a10});
    g.fillRoundedRectangle(area, cr);
    g.setColour(col.withAlpha(0.28f * brightness));
    g.drawRoundedRectangle(area.reduced(0.5f), cr, 0.8f);
    g.setColour(col.withMultipliedAlpha(brightness));
    g.setFont(tokens::typography::displayFont(fontSize, true, tokens::typography::labelTracking));
    g.drawText(channelIdx == 1 ? "RHYTHM" : "SOLO", area, juce::Justification::centred, false);
}
// `band`: where the whole badge band of the head is drawn.
inline void drawAmpBandName(juce::Graphics& g, juce::Rectangle<float> band, int channelIdx) {
    drawAmpNamePlate(g, {band.getX() + band.getWidth() * 0.306f, band.getY() + band.getHeight() * 0.13f,
                         band.getWidth() * 0.41f, band.getHeight() * 0.72f}, channelIdx, 19.0f, 1.0f);
}

inline void drawChannelPlateBadge(juce::Graphics& g, juce::Rectangle<float> bounds,
                                  const juce::String& label, int channelIdx,
                                  bool isActive, bool isHovered = false) {
    const float cr = tokens::radii::md;
    const juce::Colour chCol = (channelIdx == 0) ? tokens::accent::neonCyanBright
                             : (channelIdx == 1) ? juce::Colour{0xff1b88ff}
                             : (channelIdx == 2) ? tokens::accent::cyberPurple
                                                 : tokens::accent::neonCyan;
    if (isActive)
        drawNeonGlowRect(g, bounds, cr, channelIdx == 3 ? 1.15f : 0.85f, chCol);

    const auto& plateImg = getChannelPlate(channelIdx);
    if (plateImg.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.setOpacity(isActive ? 1.0f : (isHovered ? 0.88f : 0.65f));
        g.drawImage(plateImg, bounds, juce::RectanglePlacement::stretchToFit);
        g.setOpacity(1.0f);
        if (channelIdx == 1 || channelIdx == 2)
            drawAmpNamePlate(g, bounds.withSizeKeepingCentre(bounds.getWidth() * 0.84f, bounds.getHeight() * 0.66f), channelIdx,
                             std::min(14.0f, bounds.getHeight() * 0.42f), isActive ? 1.0f : (isHovered ? 0.88f : 0.65f));
    } else {
        drawHexMeshFill(g, bounds.reduced(1.5f), cr, 64.0f, 0.75f, isActive ? 0.5f : 0.1f, chCol);
    }

    if (isActive) {
        g.setColour(chCol.withAlpha(0.92f));
        g.drawRoundedRectangle(bounds.reduced(0.6f), cr, 1.5f);
    } else if (isHovered) {
        g.setColour(chCol.withAlpha(0.50f));
        g.drawRoundedRectangle(bounds.reduced(0.6f), cr, 1.0f);
    }

    if (!plateImg.isValid() && label.isNotEmpty()) {
        g.setColour(isActive ? tokens::text::primary : tokens::text::secondary);
        g.setFont(tokens::typography::displayFont(12.5f, true, tokens::typography::labelTracking));
        g.drawText(label, bounds, juce::Justification::centred);
    }
}

// ============================================================================
// BuzzRig Industrial Hive LookAndFeel
// ============================================================================

class BuzzRigLookAndFeel : public juce::LookAndFeel_V4 {
public:
    BuzzRigLookAndFeel() {
        (void) finish::textures();
        setColour(juce::ComboBox::backgroundColourId, tokens::surface::bgPanelElevated);
        setColour(juce::ComboBox::outlineColourId, tokens::border::subtle);
        setColour(juce::ComboBox::textColourId, tokens::text::primary);
        setColour(juce::ComboBox::arrowColourId, tokens::text::secondary);
        setColour(juce::PopupMenu::backgroundColourId, tokens::surface::bgPanel);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, tokens::surface::metalBrushed);
        setColour(juce::PopupMenu::textColourId, tokens::text::primary);
        setColour(juce::PopupMenu::highlightedTextColourId, tokens::accent::neonCyanBright);
        setColour(juce::TextEditor::backgroundColourId, tokens::surface::bgBase);
        setColour(juce::TextEditor::outlineColourId, tokens::border::subtle);
        setColour(juce::TextEditor::focusedOutlineColourId, tokens::border::active);
        setColour(juce::TextEditor::textColourId, tokens::text::primary);
        setColour(juce::ListBox::backgroundColourId, tokens::surface::bgBase);
        setColour(juce::ListBox::outlineColourId, tokens::border::subtle);
        setColour(juce::ScrollBar::thumbColourId, tokens::border::strong);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override {
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height)).reduced(2.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();

        auto style = slider.getProperties().getWithDefault("knobStyle", "apiStepped").toString();
        if (style == "hardware" || style == "buzz") style = "hexGain";
        else if (style == "studio") style = "apiStepped";

        const bool isBipolar = static_cast<bool>(slider.getProperties().getWithDefault("bipolar", false));
        const bool glowArc   = static_cast<bool>(slider.getProperties().getWithDefault("glowArc", false));
        const bool dimmed    = static_cast<bool>(slider.getProperties().getWithDefault("dimmed", false));
        const float alphaM   = dimmed ? 0.34f : 1.0f;

        const float angle    = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
        const float midAngle = 0.5f * (rotaryStartAngle + rotaryEndAngle);

        auto drawActiveArc = [&](float arcR, float thick) {
            juce::Path valArc;
            if (isBipolar) {
                const float a0 = std::min(midAngle, angle);
                const float a1 = std::max(midAngle, angle);
                if (a1 - a0 > 0.01f)
                    valArc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, a0, a1, true);
            } else if (angle - rotaryStartAngle > 0.01f) {
                valArc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, rotaryStartAngle, angle, true);
            }
            if (!valArc.isEmpty()) {
                if (glowArc) {
                    g.setColour(tokens::accent::neonCyan.withAlpha(0.32f * alphaM));
                    g.strokePath(valArc, juce::PathStrokeType(thick * 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                g.setColour(tokens::accent::neonCyan.withAlpha(0.95f * alphaM));
                g.strokePath(valArc, juce::PathStrokeType(thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        };

        auto drawTickRing = [&](int numTicks, float innerR, float outerR, float thick) {
            for (int i = 0; i < numTicks; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(std::max(1, numTicks - 1));
                const float a = rotaryStartAngle + t * (rotaryEndAngle - rotaryStartAngle);
                const bool active = isBipolar
                    ? ((t >= 0.5f && t <= sliderPosProportional + 0.01f) || (t <= 0.5f && t >= sliderPosProportional - 0.01f))
                    : (t <= sliderPosProportional + 0.01f);
                const float x0 = centre.x + std::sin(a) * innerR;
                const float y0 = centre.y - std::cos(a) * innerR;
                const float x1 = centre.x + std::sin(a) * outerR;
                const float y1 = centre.y - std::cos(a) * outerR;
                g.setColour((active ? tokens::accent::neonCyan : tokens::border::strong).withAlpha((active ? 0.92f : 0.72f) * alphaM));
                g.drawLine(x0, y0, x1, y1, (i == 0 || i == numTicks - 1 || (isBipolar && i == numTicks / 2)) ? thick * 1.25f : thick);
            }
        };

        if (radius < 4.f) return;

        // Authentic API 550B Fluted Gain / Output Knob
        if (style == "apiFluted") {
            const auto accentCol = juce::Colour::fromString(
                slider.getProperties().getWithDefault("accent", "ff5ba4f5").toString());
            const float bodyR = radius * 0.78f;
            const auto body = finish::disc(centre, bodyR);
            finish::shadow(g, body, bodyR);

            // Outer bipolar tick marks (0, ±2, ±4, ±6, ±9, ±12 dB)
            static constexpr float kTickNorms[11] = {
                0.0f, 3.0f/24.0f, 6.0f/24.0f, 8.0f/24.0f, 10.0f/24.0f,
                0.5f,
                14.0f/24.0f, 16.0f/24.0f, 18.0f/24.0f, 21.0f/24.0f, 1.0f
            };
            for (int i = 0; i < 11; ++i) {
                const float a = rotaryStartAngle + kTickNorms[i] * (rotaryEndAngle - rotaryStartAngle);
                const bool isMid = (i == 5);
                const float inner = radius * (isMid ? 0.84f : 0.87f);
                const float outer = radius * 0.99f;
                g.setColour((isMid ? juce::Colour{0xffffffff} : juce::Colour{0xffb9c8d8}).withAlpha(isMid ? 0.9f : 0.65f));
                g.drawLine(centre.x + std::sin(a) * inner, centre.y - std::cos(a) * inner,
                           centre.x + std::sin(a) * outer, centre.y - std::cos(a) * outer,
                           isMid ? 1.6f : 1.0f);
            }

            // Subtle active arc
            juce::Path valArc;
            const float a0 = std::min(midAngle, angle);
            const float a1 = std::max(midAngle, angle);
            if (isBipolar && a1 - a0 > 0.01f) {
                valArc.addCentredArc(centre.x, centre.y, radius * 0.83f, radius * 0.83f, 0.0f, a0, a1, true);
                g.setColour(accentCol.withAlpha(0.9f));
                g.strokePath(valArc, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // Scalloped 12-flute dark charcoal bakelite body
            juce::Path flutes;
            constexpr int kFlutes = 12;
            for (int i = 0; i < kFlutes * 4; ++i) {
                const float theta = angle + static_cast<float>(i) * (juce::MathConstants<float>::twoPi / static_cast<float>(kFlutes * 4));
                const float rr = bodyR * (0.91f + 0.09f * std::cos(static_cast<float>(i) * (juce::MathConstants<float>::twoPi / 4.0f)));
                const float px = centre.x + std::sin(theta) * rr;
                const float py = centre.y - std::cos(theta) * rr;
                if (i == 0) flutes.startNewSubPath(px, py);
                else flutes.lineTo(px, py);
            }
            flutes.closeSubPath();
            g.setGradientFill(finish::light(body, juce::Colour{0xff353942}, juce::Colour{0xff0e1014}, true));
            g.fillPath(flutes);
            g.setColour(juce::Colours::white.withAlpha(0.16f));
            g.strokePath(flutes, juce::PathStrokeType(0.8f));

            // Machined silver center cap
            const float capR = bodyR * 0.48f;
            const auto cap = finish::disc(centre, capR);
            g.setGradientFill(finish::light(cap, juce::Colour{0xffd2dae2}, juce::Colour{0xff6c7682}));
            g.fillEllipse(cap);
            g.setColour(juce::Colours::black.withAlpha(0.45f));
            g.drawEllipse(cap, 0.8f);

            // Crisp white pointer bar from cap to edge
            const auto p0 = centre.getPointOnCircumference(capR * 0.25f, angle);
            const auto p1 = centre.getPointOnCircumference(bodyR * 0.94f, angle);
            g.setColour(juce::Colour{0xfff6f8fb});
            g.drawLine(juce::Line<float>(p0, p1), juce::jlimit(2.0f, 3.2f, radius * 0.09f));
            return;
        }

        // Authentic API 550B 7-Step Frequency Selector Dial
        if (style == "apiFreq") {
            const float ringR = radius * 0.86f;
            const auto ring = finish::disc(centre, ringR);
            finish::shadow(g, ring, ringR);

            // Brushed machined-silver skirt ring
            g.setGradientFill(finish::light(ring, juce::Colour{0xffc6d0da}, juce::Colour{0xff5c6774}));
            g.fillEllipse(ring);
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.drawEllipse(ring, 1.0f);

            // 7 detent dots around the silver skirt
            for (int i = 0; i < 7; ++i) {
                const float t = static_cast<float>(i) / 6.0f;
                const float a = rotaryStartAngle + t * (rotaryEndAngle - rotaryStartAngle);
                const bool active = (std::abs(t - sliderPosProportional) < 0.08f);
                const auto dotC = centre.getPointOnCircumference(radius * 0.72f, a);
                const float dr = active ? 2.6f : 1.7f;
                g.setColour(active ? juce::Colour{0xff5ba4f5} : juce::Colour{0xff1b2128}.withAlpha(0.75f));
                g.fillEllipse(finish::disc(dotC, dr));
            }

            // Dark charcoal center boss
            const float bossR = radius * 0.56f;
            const auto boss = finish::disc(centre, bossR);
            g.setGradientFill(finish::light(boss, juce::Colour{0xff3a404a}, juce::Colour{0xff121519}));
            g.fillEllipse(boss);
            finish::bevel(g, boss, bossR, 64);

            // Crisp white pointer arrow snapping to step
            const auto p0 = centre.getPointOnCircumference(bossR * 0.25f, angle);
            const auto p1 = centre.getPointOnCircumference(bossR * 0.92f, angle);
            g.setColour(juce::Colour{0xffffffff});
            g.drawLine(juce::Line<float>(p0, p1), juce::jlimit(1.8f, 2.8f, radius * 0.08f));
            return;
        }

        // Authentic SSL 4000 E/G Color-Coded Console Knobs
        if (style.startsWith("ssl") || style.startsWith("neve")) {
            juce::Colour capCol{0xff8a929e};
            if      (style == "neveRed")  capCol = juce::Colour{0xffb8322b};
            else if (style == "neveBlue") capCol = juce::Colour{0xff3b6a9c};
            else if (style == "neveGrey") capCol = juce::Colour{0xff9aa2ab};
            if      (style == "sslBlack") capCol = juce::Colour{0xff22252b};
            else if (style == "sslPink")  capCol = juce::Colour{0xffd64b8a};
            else if (style == "sslBlue")  capCol = juce::Colour{0xff2d74c4};
            else if (style == "sslGreen") capCol = juce::Colour{0xff2f995b};
            else if (style == "sslRed")   capCol = juce::Colour{0xffc83d3d};
            else if (style == "sslGrey")  capCol = juce::Colour{0xff8a929e};

            const bool isDisabled = !slider.isEnabled() || dimmed;
            if (isDisabled) g.beginTransparencyLayer(0.45f);

            // Technical thin tick ring
            const int numTicks = std::max(2, static_cast<int>(slider.getProperties().getWithDefault("steps", isBipolar ? 11 : 9)));
            for (int i = 0; i < numTicks; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(numTicks - 1);
                const float a = rotaryStartAngle + t * (rotaryEndAngle - rotaryStartAngle);
                const bool isEnd = (i == 0 || i == numTicks - 1);
                const bool isMid = isBipolar && (i == numTicks / 2);
                const float inner = radius * (isMid ? 0.85f : 0.88f);
                const float outer = radius * 0.99f;
                g.setColour((isMid ? capCol.brighter(0.4f) : juce::Colour{0xffdce2ea}).withAlpha(isMid || isEnd ? 0.9f : 0.45f));
                g.drawLine(centre.x + std::sin(a) * inner, centre.y - std::cos(a) * inner,
                           centre.x + std::sin(a) * outer, centre.y - std::cos(a) * outer,
                           isMid ? 1.5f : 0.9f);
            }

            // Color-matched active value arc
            juce::Path valArc;
            if (isBipolar) {
                const float a0 = std::min(midAngle, angle);
                const float a1 = std::max(midAngle, angle);
                if (a1 - a0 > 0.01f)
                    valArc.addCentredArc(centre.x, centre.y, radius * 0.83f, radius * 0.83f, 0.0f, a0, a1, true);
            } else if (angle - rotaryStartAngle > 0.01f) {
                valArc.addCentredArc(centre.x, centre.y, radius * 0.83f, radius * 0.83f, 0.0f, rotaryStartAngle, angle, true);
            }
            if (!valArc.isEmpty()) {
                g.setColour(capCol.brighter(0.28f).withAlpha(0.95f));
                g.strokePath(valArc, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // Dark matte fluted skirt cylinder
            const float bodyR = radius * 0.76f;
            const auto body = finish::disc(centre, bodyR);
            finish::shadow(g, body, bodyR);
            g.setGradientFill(finish::light(body, juce::Colour{0xff353942}, juce::Colour{0xff0f1115}, true));
            g.fillEllipse(body);
            for (int i = 0; i < 24; ++i) {
                const float a = angle + juce::degreesToRadians(15.0f * static_cast<float>(i));
                const auto v = juce::Point<float>(std::sin(a), -std::cos(a));
                g.setColour(juce::Colours::black.withAlpha(0.65f));
                g.drawLine({centre + v * (bodyR * 0.72f), centre + v * (bodyR - 0.5f)}, 0.8f);
            }
            finish::bevel(g, body, bodyR, 60);

            // Domed color-coded SSL cap
            const float capR = bodyR * 0.70f;
            const auto cap = finish::disc(centre, capR);
            g.setGradientFill(finish::light(cap, capCol.brighter(0.28f), capCol.darker(0.38f), true));
            g.fillEllipse(cap);
            g.setColour(juce::Colours::black.withAlpha(0.42f));
            g.drawEllipse(cap, 0.8f);
            g.setColour(juce::Colours::white.withAlpha(0.24f));
            g.drawEllipse(cap.reduced(1.2f), 0.7f);

            // High-contrast white pointer stripe across cap
            const auto p0 = centre.getPointOnCircumference(capR * 0.12f, angle);
            const auto p1 = centre.getPointOnCircumference(bodyR * 0.90f, angle);
            g.setColour(juce::Colour{0xffffffff});
            g.drawLine(juce::Line<float>(p0, p1), juce::jlimit(1.7f, 2.8f, radius * 0.085f));

            if (isDisabled) g.endTransparencyLayer();
            return;
        }

        const float bodyR = radius * 0.73f;
        const auto body = finish::disc(centre, bodyR);
        if (dimmed) g.beginTransparencyLayer(0.48f);
        finish::shadow(g, body, bodyR);

        const float ringR = radius * 0.84f;
        const auto ring = finish::disc(centre,ringR);
        g.setGradientFill(finish::light(ring, juce::Colour(0xff101216), juce::Colour(0xff343840)));
        g.fillEllipse(ring);
        finish::inner(g,ring,ringR);
        const float arcR = radius * 0.81f;
        juce::Path track;
        track.addCentredArc(centre.x,centre.y,arcR,arcR,0.f,rotaryStartAngle,rotaryEndAngle,true);
        const float thickness = juce::jlimit(1.35f, 2.6f, radius*0.075f);
        g.setColour(juce::Colours::black.withAlpha(0.72f));
        g.strokePath(track, juce::PathStrokeType(thickness+1.4f));
        g.setColour(juce::Colour(0xff424751));
        g.strokePath(track, juce::PathStrokeType(thickness), juce::AffineTransform::translation(0,0.5f));
        drawActiveArc(arcR,thickness);
        const int ticks = style == "hexGain" ? 17 : style == "hexBezel" ? 15 : style == "miniTrim" ? 9 : 11;
        drawTickRing(ticks, radius*0.89f, radius, 1.f);

        g.setGradientFill(finish::light(body, juce::Colour(0xff3a3f47), juce::Colour(0xff16191e), true));
        g.fillEllipse(body);
        finish::tile(g,body,bodyR,finish::textures().brushedMetalTile,0.65f);
        finish::bevel(g,body,bodyR,76);
        for (int i = 0; i < 60; ++i) {
            const float a = angle + juce::degreesToRadians(6.f * static_cast<float>(i));
            const auto v = juce::Point<float>(std::sin(a),-std::cos(a));
            const auto from = centre + v*(bodyR*0.79f);
            const auto to = centre + v*(bodyR-0.8f);
            g.setColour(juce::Colours::black.withAlpha(0.8f));
            g.drawLine({from,to},0.85f);
            g.setColour(juce::Colours::white.withAlpha(0.17f));
            g.drawLine({from.translated(-0.45f,-0.6f),to.translated(-0.45f,-0.6f)},0.65f);
        }

        const float capR = bodyR*0.76f;
        const auto cap = finish::disc(centre,capR);
        g.setGradientFill(finish::light(cap,juce::Colour(0xff505660),juce::Colour(0xff1a1d23)));
        g.fillEllipse(cap);
        finish::tile(g,cap,capR,finish::textures().noiseTile,0.55f);
        finish::bevel(g,cap,capR,50);
        const juce::Line<float> pointer(centre,centre.getPointOnCircumference(bodyR*0.93f,angle));
        const float w = juce::jlimit(1.4f,3.2f,bodyR*0.12f);
        for (int i = 5; i > 0; --i) {
            g.setColour(tokens::accent::neonCyan.withAlpha(0.19f/static_cast<float>(i)));
            g.drawLine(pointer,w+2.f*static_cast<float>(i));
        }
        g.setColour(juce::Colour(0xffffefcf));
        g.drawLine(pointer,w);
        if (dimmed) g.endTransparencyLayer();
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float /*minSliderPos*/, float /*maxSliderPos*/,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override {
        if (style == juce::Slider::LinearVertical) {
            const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
            const float top = static_cast<float>(y) + 8.0f;
            const float bot = static_cast<float>(y + height) - 8.0f;

            // API 560-HIVE horizontal tick ladders on both sides
            for (int i = 0; i <= 10; ++i) {
                const float ty = top + (bot - top) * (static_cast<float>(i) / 10.0f);
                const bool isMid = (i == 5);
                const bool isEnd = (i == 0 || i == 10);
                const float tickLen = isMid ? 8.0f : 4.5f;
                g.setColour((isMid || isEnd) ? tokens::accent::neonCyan.withAlpha(isMid ? 0.90f : 0.60f)
                                             : tokens::border::strong.withAlpha(0.75f));
                g.drawHorizontalLine(static_cast<int>(ty), cx - 10.5f - tickLen, cx - 10.5f);
                g.drawHorizontalLine(static_cast<int>(ty), cx + 10.5f, cx + 10.5f + tickLen);
            }

            // Recessed track slot
            const float midY = (top + bot) * 0.5f;
            drawInsetPanel(g, {cx-3.2f,top,6.4f,bot-top},3.f);
            if (std::abs(sliderPos - midY) > 1.5f) {
                const float fy0 = std::min(sliderPos, midY);
                const float fh = std::abs(sliderPos - midY);
                g.setColour(tokens::accent::neonCyan.withAlpha(0.75f));
                g.fillRoundedRectangle(cx - 1.6f, fy0, 3.2f, fh, 1.5f);
            }
            g.setColour(tokens::border::subtle);
            g.drawRoundedRectangle(cx - 3.2f, top, 6.4f, bot - top, 3.0f, 0.8f);

            // Machined gunmetal fader cap (28x22)
            const auto cap = juce::Rectangle<float>(cx - 14.0f, sliderPos - 11.0f, 28.0f, 22.0f);
            finish::shadow(g,cap,2.5f);
            juce::ColourGradient capGrad(juce::Colour{0xff595e68}, cap.getX(), cap.getY(),
                                         juce::Colour{0xff181a1f}, cap.getX(), cap.getBottom(), false);
            capGrad.addColour(0.22, juce::Colour{0xff353942});
            capGrad.addColour(0.50, juce::Colour{0xff22252b});
            capGrad.addColour(0.78, juce::Colour{0xff353942});
            g.setGradientFill(capGrad);
            g.fillRoundedRectangle(cap, 2.5f);

            // 3 milled horizontal grip grooves above and below center
            for (float dy : {-7.5f, -5.0f, -2.5f, 2.5f, 5.0f, 7.5f}) {
                g.setColour(juce::Colours::black.withAlpha(0.55f));
                g.drawHorizontalLine(static_cast<int>(sliderPos + dy), cap.getX() + 3.0f, cap.getRight() - 3.0f);
                g.setColour(juce::Colours::white.withAlpha(0.10f));
                g.drawHorizontalLine(static_cast<int>(sliderPos + dy + 1.0f), cap.getX() + 3.0f, cap.getRight() - 3.0f);
            }

            // Glowing inlaid Hive Orange center hairline
            g.setColour(tokens::accent::neonCyan.withAlpha(0.35f));
            g.fillRect(cap.getX() + 2.0f, sliderPos - 2.4f, cap.getWidth() - 4.0f, 4.8f);
            g.setColour(tokens::accent::neonCyanBright);
            g.fillRect(cap.getX() + 2.0f, sliderPos - 1.1f, cap.getWidth() - 4.0f, 2.2f);

            finish::bevel(g,cap,2.5f);
        } else {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
        }
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& /*backgroundColour*/,
                              bool isHighlighted, bool isDown) override {
        const auto style = button.getProperties().getWithDefault("btnStyle", "").toString();
        const auto r = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool toggled = button.getToggleState();

        if (style == "channelPlate") {
            const int chIdx = static_cast<int>(button.getProperties().getWithDefault("channelIdx", 0));
            drawChannelPlateBadge(g, r, button.getButtonText(), chIdx, toggled, isHighlighted);
            finish::bevel(g,r,tokens::radii::md);
            return;
        }

        if (style == "pill") {
            const float ph = std::min(r.getHeight(), 12.0f);
            const float pw = std::min(r.getWidth(), 24.0f);
            const auto pr = juce::Rectangle<float>(r.getCentreX() - pw * 0.5f, r.getCentreY() - ph * 0.5f, pw, ph);
            drawInsetPanel(g,pr,3.f,toggled ? tokens::accent::neonCyan : tokens::surface::bgBase,
                           isHighlighted ? tokens::text::primary : tokens::border::strong);
            const auto thumb = pr.reduced(1.f).withWidth(10.f).translated(toggled ? pw-12.f : 0.f,0.f);
            finish::shadow(g,thumb,2.f);
            finish::face(g,thumb,2.f,toggled ? tokens::surface::metalBrushed : tokens::text::secondary,isDown);
            return;
        }

        if (style == "apiPush") {
            const auto accent = juce::Colour::fromString(
                button.getProperties().getWithDefault("accent", "ff5ba4f5").toString());
            // Recessed black bezel
            finish::face(g, r, 3.0f, juce::Colour{0xff0e1116}, true);
            const auto cap = r.reduced(2.0f);
            if (toggled) {
                g.setColour(accent.withAlpha(0.35f));
                g.fillRoundedRectangle(r.expanded(1.0f), 3.5f);
                g.setGradientFill(finish::light(cap, accent.brighter(0.32f), accent.darker(0.28f)));
                g.fillRoundedRectangle(cap, 2.0f);
                g.setColour(juce::Colours::white.withAlpha(0.38f));
                g.drawRoundedRectangle(cap.reduced(0.5f), 2.0f, 1.0f);
            } else {
                g.setGradientFill(finish::light(cap, juce::Colour{0xff2f3640}, juce::Colour{0xff1b2028}));
                g.fillRoundedRectangle(cap, 2.0f);
                g.setColour(juce::Colour{0xff48515e});
                g.drawRoundedRectangle(cap.reduced(0.5f), 2.0f, 0.8f);
            }
            return;
        }

        if (style == "sslPush") {
            const auto accent = juce::Colour::fromString(
                button.getProperties().getWithDefault("accent", "fff2c94c").toString());
            const bool isDisabled = !button.isEnabled();
            if (isDisabled) g.beginTransparencyLayer(0.40f);
            finish::face(g, r, 2.5f, juce::Colour{0xff101318}, true);
            const auto cap = r.reduced(1.5f);
            if (toggled) {
                g.setGradientFill(finish::light(cap, accent.brighter(0.24f), accent.darker(0.36f)));
                g.fillRoundedRectangle(cap, 2.0f);
                g.setColour(accent.brighter(0.55f));
                g.fillRect(cap.getX() + 4.0f, cap.getY() + 1.5f, cap.getWidth() - 8.0f, 2.0f);
                g.setColour(juce::Colours::white.withAlpha(0.30f));
                g.drawRoundedRectangle(cap.reduced(0.5f), 2.0f, 0.8f);
            } else {
                g.setGradientFill(finish::light(cap, juce::Colour{0xff31363f}, juce::Colour{0xff20242b}));
                g.fillRoundedRectangle(cap, 2.0f);
                g.setColour(juce::Colour{0xff454c57});
                g.drawRoundedRectangle(cap.reduced(0.5f), 2.0f, 0.8f);
            }
            if (isDisabled) g.endTransparencyLayer();
            return;
        }

        if (style == "hiveOutline") {
            const auto ink = toggled ? tokens::accent::neonCyan : tokens::accent::neonCyanBright;
            finish::face(g,r,2.f,isDown ? ink.darker(0.65f) : isHighlighted ? ink.darker(0.8f) : tokens::surface::bgPanelElevated,isDown);
            g.setColour(ink);
            g.drawRoundedRectangle(r, 2.f, 1.f);
            if (toggled) g.fillRect(r.withWidth(4.f));
            return;
        }

        if (style == "iconPower") {
            finish::face(g,r,tokens::radii::md,tokens::surface::bgPanelElevated.brighter(isDown ? 0.14f : (isHighlighted ? 0.08f : 0.0f)),isDown);
            g.setColour(toggled ? tokens::border::active : tokens::border::subtle);
            g.drawRoundedRectangle(r, tokens::radii::md, 1.0f);

            const auto c = r.getCentre();
            const float pr = 6.0f;
            juce::Path arc;
            arc.addCentredArc(c.x, c.y + 0.5f, pr, pr, 0.0f, 0.58f, juce::MathConstants<float>::twoPi - 0.58f, true);
            g.setColour(toggled ? tokens::accent::neonCyanBright : tokens::text::muted);
            g.strokePath(arc, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.drawLine(c.x, c.y - pr - 1.0f, c.x, c.y - 0.5f, 1.5f);
            return;
        }

        if (style == "footswitch") {
            const auto c = r.getCentre();
            const float pressY = isDown ? 1.4f : 0.0f;
            const float wellR = 21.f;
            const auto ring = finish::disc(c,wellR);
            finish::shadow(g,ring,wellR);
            auto steel = finish::light(ring,juce::Colour(0xff6e7682),juce::Colour(0xff525862));
            steel.addColour(0.56,juce::Colour(0xff252930));
            g.setGradientFill(steel);
            g.fillEllipse(ring);
            finish::tile(g,ring,wellR,finish::textures().brushedMetalTile);
            finish::bevel(g,ring,wellR,80);
            g.setColour(toggled ? tokens::accent::neonCyan : isHighlighted ? tokens::text::primary : tokens::border::strong);
            g.drawEllipse(ring.reduced(2.f),1.6f);
            const auto cup = ring.reduced(4.f);
            g.setGradientFill(finish::light(cup,juce::Colour(0xff050609),juce::Colour(0xff252932)));
            g.fillEllipse(cup);
            finish::inner(g,cup,17.f);
            const auto pc = c.translated(0,pressY);
            finish::shadow(g,finish::disc(pc,12.f),12.f);
            finish::lens(g,pc,12.f,isDown ? juce::Colour(0xff686e79) : juce::Colour(0xffa4afbd));
            finish::tile(g,finish::disc(pc,11.f),11.f,finish::textures().brushedMetalTile);

            const auto ledPos = button.getProperties().getWithDefault("ledPos", "right").toString();
            const juce::Point<float> led = (ledPos == "top")
                                               ? juce::Point<float>(c.x, c.y - 25.5f)
                                               : juce::Point<float>(c.x + juce::jmin(29.f,r.getWidth()*0.5f-5.5f), c.y - 1.0f);
            drawLedJewel(g, led, 3.8f, toggled, tokens::accent::neonCyan);
            return;
        }

        if (style == "metalToggle") {
            const auto c = r.getCentre();
            // Chamfered hex nut base
            const auto nut = makeHexagonPath(c, 12.0f, juce::MathConstants<float>::pi / 6.0f);
            finish::shadow(g,nut);
            juce::ColourGradient nutGrad(juce::Colour{0xff8a919e}, c.x - 10.0f, c.y - 10.0f,
                                         juce::Colour{0xff282c34}, c.x + 10.0f, c.y + 10.0f, false);
            g.setGradientFill(nutGrad);
            g.fillPath(nut);
            g.setColour(juce::Colours::white.withAlpha(0.24f));
            g.strokePath(nut, juce::PathStrokeType(0.8f));

            // Deep dark socket recess
            g.setColour(juce::Colour{0xff08090c});
            g.fillEllipse(finish::disc(c,7.5f));
            finish::inner(g,finish::disc(c,7.5f),7.5f);

            // Tiny orange pip when UP/ON
            if (toggled) drawLedJewel(g,c.translated(0,10.f),1.7f,true);

            // Tapered steel bat lever
            const float tipY = toggled ? (c.y - 14.5f) : (c.y + 14.5f);
            const float tipR = 4.6f;
            const float baseR = 2.6f;
            juce::Path bat;
            bat.startNewSubPath(c.x - baseR, c.y);
            bat.lineTo(c.x - tipR, tipY);
            bat.lineTo(c.x + tipR, tipY);
            bat.lineTo(c.x + baseR, c.y);
            bat.closeSubPath();
            finish::shadow(g,bat);
            g.setGradientFill(finish::light(bat.getBounds(),juce::Colour(0xffdce1ea),juce::Colour(0xff383c46)));
            g.fillPath(bat);
            finish::lens(g,{c.x,tipY},tipR,juce::Colour(0xffaab2be));
            g.setColour(juce::Colours::white.withAlpha(0.60f));
            g.fillEllipse(c.x - tipR * 0.55f, tipY - tipR * 0.65f, tipR * 0.65f, tipR * 0.65f);
            return;
        }

        if (style == "phase") {
            juce::Colour fill = toggled ? tokens::accent::neonCyan.withAlpha(0.20f) : tokens::surface::bgPanel;
            if (isDown) fill = fill.brighter(0.14f);
            else if (isHighlighted) fill = fill.brighter(0.08f);
            finish::face(g,r,tokens::radii::md,fill,isDown);
            g.setColour(toggled ? tokens::border::active : tokens::border::subtle);
            g.drawRoundedRectangle(r, tokens::radii::md, 1.0f);
            return;
        }

        // Default Industrial Hive button
        juce::Colour fill = toggled ? tokens::accent::neonCyan.withAlpha(0.20f) : tokens::surface::bgPanelElevated;
        if (isDown) fill = fill.brighter(0.14f);
        else if (isHighlighted) fill = fill.brighter(0.08f);

        if (toggled)
            drawNeonGlowRect(g, r, tokens::radii::md, 0.45f);
        finish::face(g,r,tokens::radii::md,fill,isDown);
        g.setColour(toggled ? tokens::border::active : tokens::border::subtle);
        g.drawRoundedRectangle(r, tokens::radii::md, toggled ? 1.2f : 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool /*isMouseOverButton*/, bool /*isButtonDown*/) override {
        const auto style = button.getProperties().getWithDefault("btnStyle", "").toString();
        if (style == "pill" || style == "iconPower" || style == "footswitch" ||
            style == "metalToggle" || style == "channelPlate")
            return;

        const bool toggled = button.getToggleState();
        if (style == "phase") {
            const auto r = button.getLocalBounds().toFloat();
            const auto col = toggled ? tokens::accent::neonCyanBright : tokens::text::secondary;
            g.setColour(col);
            g.setFont(tokens::typography::displayFont(11.0f, true, tokens::typography::labelTracking));
            g.drawText("PHASE", r.withTrimmedRight(16.0f), juce::Justification::centred);
            const float ox = r.getCentreX() + 28.0f;
            const float oy = r.getCentreY();
            g.drawEllipse(ox - 4.5f, oy - 4.5f, 9.0f, 9.0f, 1.2f);
            g.drawLine(ox - 4.5f, oy + 4.5f, ox + 4.5f, oy - 4.5f, 1.2f);
            return;
        }

        const auto textCol = (style == "apiPush" || style == "sslPush")
            ? (toggled ? juce::Colour{0xff0b0d10} : juce::Colour{0xffdfe5ec})
            : button.findColour(toggled ? juce::TextButton::textColourOnId
                                        : juce::TextButton::textColourOffId);
        g.setColour(textCol.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.45f));
        if (style == "mini") { // 14 px buttons of the top bar whose word must stay readable
            g.setFont(tokens::typography::displayFont(10.0f, true, 0.02f));
            g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(1, 0),
                             juce::Justification::centred, 1, 0.8f);
            return;
        }
        g.setFont(tokens::typography::displayFont(
            (style == "apiPush" || style == "sslPush") ? 10.0f : (style == "ghost" ? 11.5f : 12.0f),
            true, 0.08f));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(4, 1),
                         juce::Justification::centred, 1);
    }

    // A box may ask for lower rows ("menuRowHeight"), so that a long list needs no scrolling.
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label) override {
        const auto options = juce::LookAndFeel_V4::getOptionsForComboBoxPopupMenu(box, label);
        const int rows = box.getProperties().getWithDefault("menuRowHeight", 0);
        return rows > 0 ? options.withStandardItemHeight(rows) : options;
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isDown,
                      int buttonX, int, int buttonW, int, juce::ComboBox& box) override {
        const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
        finish::face(g,r,tokens::radii::md,tokens::surface::bgPanelElevated,isDown);
        g.setColour(box.hasKeyboardFocus(true) ? tokens::border::active : tokens::border::strong);
        g.drawRoundedRectangle(r, tokens::radii::md, 1.0f);

        juce::Path arrow;
        const float cx = static_cast<float>(buttonX) + static_cast<float>(buttonW) * 0.5f;
        const float cy = static_cast<float>(height) * 0.5f;
        arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
        arrow.lineTo(cx, cy + 2.5f);
        arrow.lineTo(cx + 4.0f, cy - 2.0f);
        g.setColour(tokens::accent::neonCyanBright);
        g.strokePath(arrow, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};

} // namespace buzzrig
