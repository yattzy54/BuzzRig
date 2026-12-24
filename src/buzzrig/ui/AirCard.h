// AirCard — the Air Mix card of the PITCH tab as data (25-air): one knob, 0 % = off. The control id is the parameter id.
// The twin of the SUB card: the same box size and the same place of the knob.
#pragma once

#include "buzzrig/ui/CardBuilder.h"
#include "card/modules/AirDesc.h"

namespace buzzrig {

struct AirCard {
    static constexpr int kBoxW = 188, kBoxH = 368;
    static juce::Rectangle<int> knobBounds() { return {50, 180, 88, 88}; }

    static EffectCard::Spec spec() {
        const ModuleBuilder m{card::airModuleDesc(), card::airRegisterOptions(card::kAirPrefix, 1)};
        auto knob = m.make("Mix", EffectCard::Kind::Knob, "AIR", knobBounds());
        knob.id = "airMix";
        return {"card.air", "AIR", "PITCH", {knob}};
    }
};

} // namespace buzzrig
