// CardBuilder — what the card descriptions share: controls read from a module description (src/card/), so ranges,
// defaults, units and choices are written once, and read-out entries.
#pragma once

#include "buzzrig/ui/EffectCard.h"
#include "card/ModuleParams.h"

namespace buzzrig {

struct ModuleBuilder {
    card::ModuleDesc desc;
    card::RegisterOptions options;

    size_t index(const char* id) const {
        for (size_t i = 0; i < desc.params.size(); ++i)
            if (desc.params[i].id == id) return i;
        jassertfalse; // not a parameter of this module
        return 0;
    }
    EffectCard::Control make(const char* id, EffectCard::Kind kind, const char* label, juce::Rectangle<int> bounds) const {
        const auto i = index(id);
        const auto& p = desc.params[i];
        const auto& info = options.info[i];
        EffectCard::Control c{id, kind, label, bounds};
        for (const auto& key : p.enumKeys)
            c.options.add(kind == EffectCard::Kind::Switch ? juce::String(key).toUpperCase() : juce::String(key));
        c.range.value = p.def;
        if (p.kind == card::ParamKind::Float || p.kind == card::ParamKind::Int) {
            c.range.min = p.min;
            c.range.max = p.max;
            c.range.interval = p.kind == card::ParamKind::Int ? 1.0 : info.step;
            c.range.skew = info.skew;
            c.range.unit = info.unit;
        }
        return c;
    }
};

template <class View>
EffectCard::Control readout(const char* id, const char* label, juce::Rectangle<int> bounds, std::function<void(View&)> init) {
    EffectCard::Control c{id, EffectCard::Kind::Readout, label, bounds};
    c.make = [init] {
        auto view = std::make_unique<View>();
        init(*view);
        return std::unique_ptr<juce::Component>(std::move(view));
    };
    return c;
}

} // namespace buzzrig
