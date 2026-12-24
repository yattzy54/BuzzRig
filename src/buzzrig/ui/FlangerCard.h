// FlangerCard — the card of the Flanger on the MOD tab as data (25-flanger). Control ids are the parameter ids of
// src/card/modules/FlangerDesc.h; ranges, defaults and units are read from there. Size of the box: 319 x 396, as PRE-EQ.
#pragma once

#include "buzzrig/ui/CardBuilder.h"
#include "card/modules/FlangerDesc.h"

namespace buzzrig {

inline EffectCard::Spec flangerCardSpec() {
    const ModuleBuilder b{card::flangerModuleDesc(), card::flangerRegisterOptions({}, 1)};
    using Kind = EffectCard::Kind;
    return {"card.flanger", "FLANGER", {},
            {b.make("rate", Kind::Knob, "RATE", {50, 124, 84, 80}), b.make("depth", Kind::Knob, "DEPTH", {185, 124, 84, 80}),
             b.make("feedback", Kind::Knob, "FEEDBACK", {50, 232, 84, 80}), b.make("mix", Kind::Knob, "MIX", {185, 232, 84, 80}),
             b.make("on", Kind::Button, "FLANGER ON", {100, 332, 119, 26})}};
}

} // namespace buzzrig
