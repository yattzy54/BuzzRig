// IrSlots — the rules of the IR slots A..F on the IR tab and how files get into them (11-mir-ui). Views and rules only: the
// editor reads the processor, fills them and loads the files.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>

#include "buzzrig/dsp/DualCabIR.h"
#include "buzzrig/ui/BuzzRigLookAndFeel.h"

namespace buzzrig {

inline const juce::Colour kIrMuteColour{tokens::status::warning}, kIrSoloColour{0xfff2d34b};

struct IrSlotSwitches { bool on = false, mute = false, solo = false, hasIr = false; };

// Why a slot is heard or not, by the law of DualCabIR::process(): an empty slot counts as off, a Solo counts only where the slot
// is on (muted or not), Mute wins over Solo.
enum class IrSlotSound { Plays, CabOff, Empty, Off, Muted, OtherSolo };

inline std::array<IrSlotSound, DualCabIR::kNumSlots> irSlotSounds(const std::array<IrSlotSwitches, DualCabIR::kNumSlots>& s, bool cabOn) {
    const bool solo = std::any_of(s.begin(), s.end(), [](const auto& x) { return x.on && x.hasIr && x.solo; });
    std::array<IrSlotSound, DualCabIR::kNumSlots> out{};
    for (size_t i = 0; i < s.size(); ++i)
        out[i] = !s[i].hasIr ? IrSlotSound::Empty : !s[i].on ? IrSlotSound::Off : s[i].mute ? IrSlotSound::Muted
               : solo && !s[i].solo ? IrSlotSound::OtherSolo : !cabOn ? IrSlotSound::CabOff : IrSlotSound::Plays;
    return out;
}

// The files a slot takes. The reader itself would open more (mp3), which is no cabinet IR.
inline constexpr const char* kIrFilePattern = "*.wav;*.aif;*.aiff;*.flac";
inline juce::String irFileFault(const juce::StringArray& files) {
    if (files.size() != 1) return "One file at a time, please";
    const juce::File f(files[0]);
    return f.hasFileExtension("wav;aif;aiff;flac") && !f.isDirectory() ? juce::String() : "Not a WAV, AIFF or FLAC file: " + f.getFileName();
}

// The red of a slot that refused a file, light enough for small text.
inline juce::Colour irAlarm() { return juce::Colour{0xffff5c7a}; }

// A file name that fits `width`: the middle of a longer one is left out (its end tells the takes apart).
inline juce::String irCutName(const juce::String& text, const juce::Font& font, int width) {
    const auto fits = [&](const juce::String& t) { return juce::GlyphArrangement::getStringWidth(font, t) <= static_cast<float>(width); };
    if (fits(text)) return text;
    const juce::String dots = juce::String::fromUTF8("\xe2\x80\xa6");
    int n = text.length() - 1;
    const auto cut = [&] { return text.substring(0, n / 2) + dots + text.substring(text.length() - (n - n / 2)); };
    while (n > 2 && !fits(cut())) --n;
    return cut();
}

// The IR tab as a target for files from the Finder. A slot takes the file over its whole place; the place lights up first.
class IrDropArea : public juce::Component, public juce::FileDragAndDropTarget {
public:
    struct Place { int page = 0; juce::Rectangle<int> area; };

    std::function<int()> shownPage;
    std::function<void(int slot, const juce::StringArray& files)> onDrop; // slot -1: beside the slots

    void setPlaces(const std::array<Place, DualCabIR::kNumSlots>& places) { places_ = places; }
    juce::Rectangle<int> place(int slot) const { return places_[static_cast<size_t>(slot)].area; }
    int slotAt(juce::Point<int> at) const {
        for (size_t i = 0; i < places_.size(); ++i)
            if (shownPage && places_[i].page == shownPage() && places_[i].area.contains(at)) return static_cast<int>(i);
        return -1;
    }
    int litSlot() const noexcept { return slot_; }

    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; } // a wrong file is told why
    void fileDragEnter(const juce::StringArray& files, int x, int y) override { fault_ = irFileFault(files); aim(slotAt({x, y})); }
    void fileDragMove(const juce::StringArray&, int x, int y) override { aim(slotAt({x, y})); }
    void fileDragExit(const juce::StringArray&) override { aim(-1); }
    void filesDropped(const juce::StringArray& files, int x, int y) override {
        aim(-1);
        if (onDrop) onDrop(slotAt({x, y}), files);
    }

    void paintOverChildren(juce::Graphics& g) override {
        if (slot_ < 0) return;
        const auto r = place(slot_).toFloat().reduced(2.0f);
        const auto ink = fault_.isEmpty() ? tokens::accent::neonCyan : tokens::status::clipRed;
        g.setColour(ink.withAlpha(0.10f));
        g.fillRoundedRectangle(r, 8.0f);
        g.setColour(ink);
        g.drawRoundedRectangle(r, 8.0f, 2.0f);
        const auto bar = r.withSizeKeepingCentre(juce::jmin(r.getWidth() - 12.0f, 230.0f), 40.0f);
        g.setColour(tokens::surface::bgBase);
        g.fillRoundedRectangle(bar, 4.0f);
        g.setColour(ink);
        g.drawRoundedRectangle(bar, 4.0f, 1.0f);
        g.setFont(tokens::typography::displayFont(15.0f, true, 0.05f));
        g.setColour(tokens::text::primary);
        g.drawFittedText(fault_.isEmpty() ? (slot_ < DualCabIR::kNumCabs ? "LOAD INTO CAB " : "LOAD INTO SLOT ") + DualCabIR::getSlotName(slot_) : fault_, bar.reduced(8.0f, 3.0f).toNearestInt(),
                         juce::Justification::centred, 2, 0.8f);
    }

private:
    void aim(int slot) {
        if (std::exchange(slot_, slot) != slot) repaint();
    }
    std::array<Place, DualCabIR::kNumSlots> places_{};
    int slot_ = -1;
    juce::String fault_;
};

} // namespace buzzrig
