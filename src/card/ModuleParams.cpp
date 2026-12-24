#include "card/ModuleParams.h"

#include "buzzrig/dsp/ChugLimits.h"

#include <cmath>
#include <set>

namespace buzzrig::card {

std::string hostParamId(const RegisterOptions& opt, const ParamDesc& p) { return opt.idPrefix + p.id; }

namespace {
// Smallest d such that step * 10^d is an integer.
int stepDecimals(double step) {
    int decimals = 0;
    while (decimals < 9 && std::abs(step * std::pow(10.0, decimals) - std::round(step * std::pow(10.0, decimals))) > 1e-9)
        ++decimals;
    return decimals;
}

bool fail(std::string& e, const std::string& m) { e = m; return false; }
} // namespace

bool appendModuleParams(ParamList& list, const ModuleDesc& desc, const RegisterOptions& opt, std::string& error) {
    error.clear();
    if (opt.versionHint < 1) return fail(error, "versionHint must be >= 1");
    if (opt.info.size() != desc.params.size())
        return fail(error, "info size " + std::to_string(opt.info.size()) + " != params " + std::to_string(desc.params.size()));

    std::set<std::string> used;
    for (const auto& q : list) used.insert(q->getParameterID().toStdString());

    ParamList staged;   // atomic: nothing reaches `list` unless every param is valid
    for (size_t i = 0; i < desc.params.size(); ++i) {
        const auto& p = desc.params[i];
        const auto& hi = opt.info[i];
        const std::string id = hostParamId(opt, p);
        if (id.empty() || hi.name.empty()) return fail(error, "empty id/name at index " + std::to_string(i));
        if (!used.insert(id).second) return fail(error, "duplicate parameter id: " + id);

        const juce::ParameterID pid{id, opt.versionHint};
        const juce::String name(hi.name);
        switch (p.kind) {
        case ParamKind::Float: {
            if (!(std::isfinite(p.min) && std::isfinite(p.max) && p.min < p.max && p.def >= p.min && p.def <= p.max))
                return fail(error, "bad float range: " + id);
            if (!(hi.skew > 0.0) || !(hi.step >= 0.0)) return fail(error, "bad skew/step: " + id);
            juce::NormalisableRange<float> r(static_cast<float>(p.min), static_cast<float>(p.max), static_cast<float>(hi.step));
            if (std::abs(hi.skew - 1.0) > 1e-9) r.skew = static_cast<float>(hi.skew);
            auto attributes = juce::AudioParameterFloatAttributes().withLabel(hi.unit);
            if (std::isfinite(hi.textMax)) {   // only the text is limited, the value and its parsing are not
                const int decimals = stepDecimals(hi.step);
                const auto textMax = static_cast<float>(hi.textMax);
                attributes = attributes.withStringFromValueFunction([decimals, textMax](float v, int length) {
                    const juce::String text(std::min(v, textMax), decimals);
                    return length > 0 ? text.substring(0, length) : text;
                });
            }
            if (hi.toText)
                attributes = attributes.withStringFromValueFunction([toText = hi.toText](float v, int length) {
                    const auto text = toText(v);
                    return length > 0 ? text.substring(0, length) : text;
                });
            if (hi.fromText) attributes = attributes.withValueFromStringFunction(hi.fromText);
            staged.push_back(std::make_unique<juce::AudioParameterFloat>(pid, name, r, static_cast<float>(p.def), attributes));
            break;
        }
        case ParamKind::Int: {
            if (!(p.min < p.max) || p.def < p.min || p.def > p.max || std::floor(p.min) != p.min || std::floor(p.max) != p.max ||
                std::floor(p.def) != p.def)
                return fail(error, "bad int range: " + id);
            staged.push_back(std::make_unique<juce::AudioParameterInt>(
                pid, name, static_cast<int>(p.min), static_cast<int>(p.max), static_cast<int>(p.def),
                juce::AudioParameterIntAttributes().withLabel(hi.unit)));
            break;
        }
        case ParamKind::Bool:
            staged.push_back(std::make_unique<juce::AudioParameterBool>(pid, name, p.def >= 0.5));
            break;
        case ParamKind::Enum: {
            if (p.enumKeys.size() < 2) return fail(error, "enum needs >= 2 keys: " + id);
            const int di = static_cast<int>(p.def);
            if (di < 0 || di >= static_cast<int>(p.enumKeys.size())) return fail(error, "enum default out of range: " + id);
            juce::StringArray ch, old;
            for (const auto& k : p.enumKeys) ch.add(k);
            for (const auto& k : p.oldKeys) old.add(k);
            staged.push_back(std::make_unique<juce::AudioParameterChoice>(pid, name, ch, di, readsOldNames(ch, old)));
            break;
        }
        }
    }
    for (auto& s : staged) list.push_back(std::move(s));
    return true;
}

juce::AudioParameterChoiceAttributes readsOldNames(const juce::StringArray& now, const juce::StringArray& old) {
    juce::AudioParameterChoiceAttributes attributes;
    if (old.isEmpty()) return attributes;
    return attributes.withValueFromStringFunction([now, old](const juce::String& text) {
        const int i = now.indexOf(text);
        return i >= 0 ? i : old.indexOf(text);
    });
}

float cardValueToNormalised(const juce::RangedAudioParameter& host, double value) {
    return host.convertTo0to1(static_cast<float>(value));
}
double normalisedToCardValue(const juce::RangedAudioParameter& host, float normalised) {
    return static_cast<double>(host.convertFrom0to1(normalised));
}

double hostRawToCardValue(const ParamDesc& desc, const ParamHostInfo& info, float raw) {
    double v = static_cast<double>(raw);
    switch (desc.kind) {
    case ParamKind::Bool:  return v >= 0.5 ? 1.0 : 0.0;
    case ParamKind::Int:
    case ParamKind::Enum:  return std::round(v);
    case ParamKind::Float: break;
    }
    if (info.step > 0.0) {
        const int decimals = stepDecimals(info.step);
        const double scale = std::pow(10.0, decimals);
        v = std::round(std::round((v - desc.min) / info.step) * info.step * scale + desc.min * scale) / scale;
    }
    return std::min(std::max(v, desc.min), desc.max);
}

ModuleDesc chugModuleDesc() {
    ModuleDesc d;
    d.module = "chug";
    d.schemaVersion = 1;
    d.params = {
        {"chug",       ParamKind::Float, 0,   100, 50,  {}},
        {"low_cut",    ParamKind::Float, 40,  250, 85,  {}},
        {"focus_freq", ParamKind::Float, 80,  300, 145, {}},
        {"out_trim",   ParamKind::Float, -12, 12,  0,   {}},
        {"mode",       ParamKind::Enum,  0,   1,   0,   {"Tight", "Wide"}},
        {"bypass",     ParamKind::Bool,  0,   1,   0,   {}},
        {"sub_mix",    ParamKind::Float, 0,   100, 0,   {}},   // 04-sub: appended last, 0 % = no lower octave
    };
    return d;
}

RegisterOptions chugRegisterOptions(const std::string& idPrefix, int versionHint) {
    RegisterOptions o;
    o.idPrefix = idPrefix;
    o.versionHint = versionHint;
    o.info = {
        {"Chug",       "%",  1.0, 1.0},
        {"Low Cut",    "Hz", 1.0, 1.0},
        {"Focus Freq", "Hz", 1.0, 1.0},
        {"Out Trim",   "dB", 0.1, 1.0},
        {"Mode",       "",   0.0, 1.0},
        {"Bypass",     "",   0.0, 1.0},
        {"Sub Mix",    "%",  1.0, 1.0, kChugSubMixMaxPct},
    };
    return o;
}

} // namespace buzzrig::card
