#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>

namespace buzzrig::tokens {

// ============================================================================
// Buzzouter - BuzzRig Industrial Hive Design Tokens
// ============================================================================

namespace surface {
inline const juce::Colour bgBase          {0xff0B0B0D}; // #0B0B0D
inline const juce::Colour bgPanel         {0xff121316}; // #121316
inline const juce::Colour bgPanelElevated {0xff1A1C20}; // #1A1C20
inline const juce::Colour metalBrushed    {0xff2A2D32}; // #2A2D32
inline const juce::Colour metalRust       {0xff3A2C24}; // #3A2C24
inline const juce::Colour metalHot        {0xff1B1615}; // #1B1615
} // namespace surface

namespace accent {
inline const juce::Colour acid {0xffccfa42};
inline const juce::Colour neonCyan       {0xff00F0FF}; // #00F0FF
inline const juce::Colour neonCyanBright {0xff00FFFF}; // #00FFFF
inline const juce::Colour neonPinkGlow   {0xffFF007F}; // #FF007F
inline const juce::Colour rustMuted        {0xff9E3B08}; // #9E3B08
inline const juce::Colour rustOxide        {0xff6E2E14}; // #6E2E14
} // namespace accent

namespace text {
inline const juce::Colour primary   {0xffF2F4F7}; // #F2F4F7
inline const juce::Colour secondary {0xffc1c9d4};
inline const juce::Colour muted     {0xff929baa};
inline const juce::Colour accent    {0xff00FFFF}; // #00FFFF
} // namespace text

namespace border {
inline const juce::Colour subtle {0xff262930}; // #262930
inline const juce::Colour strong {0xff3B404A}; // #3B404A
inline const juce::Colour active {0xff00F0FF}; // #00F0FF
} // namespace border

namespace status {
inline const juce::Colour ledOff  {0xff2A1F1B}; // #2A1F1B
inline const juce::Colour ledOn   {0xff00F0FF}; // #00F0FF
inline const juce::Colour ledGlow {0x8c00f0ff}; // rgba(0, 240, 255, 0.55)

// Functional signal indicators
inline const juce::Colour inTune  {0xff34C76A};
inline const juce::Colour clipRed {0xffE83A2E};
} // namespace status

namespace spacing {
inline constexpr float xs = 4.0f;
inline constexpr float sm = 8.0f;
inline constexpr float md = 16.0f;
inline constexpr float lg = 24.0f;
inline constexpr float xl = 32.0f;
} // namespace spacing

namespace radii {
inline constexpr float sm    = 2.0f;
inline constexpr float md    = 4.0f;
inline constexpr float lg    = 8.0f;
inline constexpr float round = 9999.0f;
} // namespace radii

namespace effects {
inline constexpr float grainOpacity     = 0.06f;
inline constexpr float neonGlowRadius = 12.0f;
inline constexpr float neonGlowAlpha  = 0.50f;
inline constexpr float insetPanelAlpha  = 0.75f;
inline constexpr float knobShadowAlpha  = 0.65f;
} // namespace effects

namespace typography {
inline constexpr float labelTracking = 0.12f;

inline juce::String resolveDisplayTypeface() {
    static const juce::String kName = [] {
        const auto all = juce::Font::findAllTypefaceNames();
        for (const char* candidate : {"Rajdhani", "Barlow Condensed", "DIN Alternate", "Avenir Next Condensed"}) {
            if (all.contains(candidate, true))
                return juce::String(candidate);
        }
        return juce::Font::getDefaultSansSerifFontName();
    }();
    return kName;
}

inline juce::String resolveMonoTypeface() {
    static const juce::String kName = [] {
        const auto all = juce::Font::findAllTypefaceNames();
        for (const char* candidate : {"JetBrains Mono", "Roboto Mono", "SF Mono", "Menlo"}) {
            if (all.contains(candidate, true))
                return juce::String(candidate);
        }
        return juce::Font::getDefaultMonospacedFontName();
    }();
    return kName;
}

inline juce::Font displayFont(float size, bool bold = true, float tracking = 0.0f) {
    auto opts = juce::FontOptions(resolveDisplayTypeface(), size, bold ? juce::Font::bold : juce::Font::plain);
    juce::Font f(opts);
    if (tracking != 0.0f)
        f.setExtraKerningFactor(tracking);
    return f;
}

inline juce::Font monoFont(float size, bool bold = false) {
    auto opts = juce::FontOptions(resolveMonoTypeface(), size, bold ? juce::Font::bold : juce::Font::plain);
    return juce::Font(opts);
}
} // namespace typography

} // namespace buzzrig::tokens
