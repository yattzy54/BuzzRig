#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <BuzzRigFonts.h>

#include <array>

namespace buzzrig::tokens {

// ============================================================================
// Buzzouter - BuzzRig Industrial Hive Design Tokens
// ============================================================================

namespace surface {
inline const juce::Colour bgBase          {0xff08080B}; // #08080B
inline const juce::Colour bgPanel         {0xff101115}; // #101115
inline const juce::Colour bgPanelElevated {0xff181A20}; // #181A20
inline const juce::Colour metalBrushed    {0xff262831}; // #262831
inline const juce::Colour metalGunmetal   {0xff1C1E26}; // #1C1E26
inline const juce::Colour metalDark       {0xff121318}; // #121318
} // namespace surface

namespace accent {
inline const juce::Colour neonCyan       {0xff00F0FF}; // #00F0FF
inline const juce::Colour neonCyanBright {0xff00FFFF}; // #00FFFF
inline const juce::Colour cyberPurple    {0xffB026FF}; // #B026FF
inline const juce::Colour electricBlue   {0xff0B52FF}; // #0B52FF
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
inline const juce::Colour ledOff  {0xff16181F}; // #16181F
inline const juce::Colour ledOn   {0xff00F0FF}; // #00F0FF
inline const juce::Colour ledGlow {0x8c00f0ff}; // rgba(0, 240, 255, 0.55)

// Functional signal indicators
inline const juce::Colour inTune  {0xff00FF66};
inline const juce::Colour clipRed {0xffFF003C};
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

// Embedded faces (BuzzRigFonts in CMakeLists.txt): the look does not depend on the fonts of the system. Barlow Condensed has
// no Cyrillic; characters a face lacks still come from a system font.
// The plain mono face is the variable file: without axis settings it is its default instance, Regular 400.
enum class Face { displayPlain, displayBold, monoPlain, monoBold };

// The faces live as long as JUCE: deleted with its other singletons when the last window or processor of this binary is gone,
// loaded again for the next one. Not a plain static: that would be released while the library is unloaded, after JUCE.
class EmbeddedFaces : private juce::DeletedAtShutdown {
public:
    ~EmbeddedFaces() override { clearSingletonInstance(); }
    juce::Typeface::Ptr get(Face face) const { return faces_[static_cast<size_t>(face)]; }

    JUCE_DECLARE_SINGLETON_INLINE(EmbeddedFaces, false)

private:
    EmbeddedFaces() = default;
    static juce::Typeface::Ptr load(const char* data, int size) {
        return juce::Typeface::createSystemTypefaceFor(data, static_cast<size_t>(size));
    }
    const std::array<juce::Typeface::Ptr, 4> faces_ {
        load(buzzrig_fonts::BarlowCondensedMedium_ttf, buzzrig_fonts::BarlowCondensedMedium_ttfSize),
        load(buzzrig_fonts::BarlowCondensedSemiBold_ttf, buzzrig_fonts::BarlowCondensedSemiBold_ttfSize),
        load(buzzrig_fonts::JetBrainsMonowght_ttf, buzzrig_fonts::JetBrainsMonowght_ttfSize),
        load(buzzrig_fonts::JetBrainsMonoBold_ttf, buzzrig_fonts::JetBrainsMonoBold_ttfSize),
    };
};
inline juce::Typeface::Ptr typeface(Face face) { return EmbeddedFaces::getInstance()->get(face); }

// `size` is the JUCE height of a line, not the em size: 1.2 em for Barlow Condensed, 1.32 em for JetBrains Mono.
inline juce::Font displayFont(float size, bool bold = true, float tracking = 0.0f) {
    return juce::Font(juce::FontOptions(typeface(bold ? Face::displayBold : Face::displayPlain))
                          .withHeight(size)
                          .withKerningFactor(tracking));
}

inline juce::Font monoFont(float size, bool bold = false) {
    return juce::Font(juce::FontOptions(typeface(bold ? Face::monoBold : Face::monoPlain)).withHeight(size));
}
} // namespace typography

} // namespace buzzrig::tokens
