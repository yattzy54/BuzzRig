#include "card/ModuleCard.h"

#include <cctype>
#include <cmath>

namespace buzzrig::card {

namespace {

ParseResult fail(std::string msg) {
    ParseResult r;
    r.ok = false;
    r.error = std::move(msg);
    return r;
}

// JUCE var: bool is a distinct type (isInt() is false for it), so numbers and bools do not mix.
// juce::var::isObject() is also true for arrays; a real JSON object has a DynamicObject.
bool isJsonObject(const juce::var& v) { return v.getDynamicObject() != nullptr; }

// juce::JSON::parse() stops after the first value and ignores what follows, so check ourselves
// that the top-level object is followed by whitespace only.
bool onlyWhitespaceAfterRootObject(const juce::String& text) {
    const auto s = text.toStdString();
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    if (i >= s.size() || s[i] != '{') return false;
    int depth = 0;
    bool inStr = false, esc = false;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        if (inStr) {
            if (esc) esc = false;
            else if (c == '\\') esc = true;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') inStr = true;
        else if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') { if (--depth == 0) { ++i; break; } }
    }
    if (depth != 0) return false;
    for (; i < s.size(); ++i)
        if (! std::isspace(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

bool isNumber(const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); }

bool isHex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s)
        if (! ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    return true;
}

// Relative, forward-slash, no traversal, no drive/home prefixes.
bool isSafeRelativePath(const std::string& p) {
    if (p.empty() || p.size() > 512) return false;
    if (p.front() == '/' || p.front() == '~') return false;
    if (p.find('\\') != std::string::npos || p.find(':') != std::string::npos) return false;
    if (p.find('\0') != std::string::npos) return false;
    size_t start = 0;
    while (start <= p.size()) {
        const size_t end = p.find('/', start);
        const std::string seg = p.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (seg.empty() || seg == "." || seg == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

bool getString(const juce::var& obj, const char* key, std::string& out) {
    const auto v = obj.getProperty(key, juce::var());
    if (! v.isString()) return false;
    out = v.toString().toStdString();
    return true;
}

} // namespace

Card defaultCard(const ModuleDesc& desc) {
    Card c;
    c.values.reserve(desc.params.size());
    for (const auto& p : desc.params) c.values.push_back(p.def);
    return c;
}

ParseResult parseCard(const juce::String& json, const ModuleDesc& desc) {
    juce::var root;
    if (const auto r = juce::JSON::parse(json, root); r.failed())
        return fail("invalid JSON: " + r.getErrorMessage().toStdString());
    if (! isJsonObject(root)) return fail("root must be an object");
    if (! onlyWhitespaceAfterRootObject(json)) return fail("unexpected data after the JSON object");

    // schemaVersion: integer in [1, desc.schemaVersion]
    const auto sv = root.getProperty("schemaVersion", juce::var());
    if (! (sv.isInt() || sv.isInt64())) return fail("schemaVersion missing or not an integer");
    const auto svi = static_cast<juce::int64>(sv);
    if (svi < 1) return fail("schemaVersion must be >= 1");
    if (svi > desc.schemaVersion)
        return fail("unsupported schemaVersion " + std::to_string(svi) + " (this build reads up to "
                    + std::to_string(desc.schemaVersion) + ")");

    std::string module;
    if (! getString(root, "module", module)) return fail("module missing or not a string");
    if (module != desc.module) return fail("foreign module '" + module + "', expected '" + desc.module + "'");

    ParseResult res;
    res.card = defaultCard(desc);

    // params (optional; missing -> factory defaults)
    const auto params = root.getProperty("params", juce::var());
    if (root.hasProperty("params")) {
        if (! isJsonObject(params)) return fail("params must be an object");
        for (size_t i = 0; i < desc.params.size(); ++i) {
            const auto& p = desc.params[i];
            if (! params.hasProperty(p.id.c_str())) continue;
            const auto v = params.getProperty(p.id.c_str(), juce::var());
            switch (p.kind) {
                case ParamKind::Float:
                case ParamKind::Int: {
                    if (! isNumber(v)) return fail("param '" + p.id + "': number expected");
                    const double d = static_cast<double>(v);
                    if (! std::isfinite(d)) return fail("param '" + p.id + "': not finite");
                    if (d < p.min || d > p.max)
                        return fail("param '" + p.id + "': out of range [" + std::to_string(p.min) + ", "
                                    + std::to_string(p.max) + "]");
                    if (p.kind == ParamKind::Int && d != std::floor(d))
                        return fail("param '" + p.id + "': integer expected");
                    res.card.values[i] = d;
                    break;
                }
                case ParamKind::Bool:
                    if (! v.isBool()) return fail("param '" + p.id + "': boolean expected");
                    res.card.values[i] = static_cast<bool>(v) ? 1.0 : 0.0;
                    break;
                case ParamKind::Enum: {
                    if (! v.isString()) return fail("param '" + p.id + "': enum key (string) expected");
                    const auto key = v.toString().toStdString();
                    size_t idx = p.enumKeys.size();
                    for (size_t k = 0; k < p.enumKeys.size(); ++k)
                        if (p.enumKeys[k] == key || (k < p.oldKeys.size() && p.oldKeys[k] == key)) { idx = k; break; }
                    if (idx == p.enumKeys.size()) return fail("param '" + p.id + "': unknown enum key '" + key + "'");
                    res.card.values[i] = static_cast<double>(idx);
                    break;
                }
            }
        }
    }

    // assets (optional)
    if (root.hasProperty("assets")) {
        const auto assets = root.getProperty("assets", juce::var());
        const auto* arr = assets.getArray();
        if (arr == nullptr) return fail("assets must be an array");
        for (int i = 0; i < arr->size(); ++i) {
            const auto& a = arr->getReference(i);
            const auto tag = "assets[" + std::to_string(i) + "]";
            if (! isJsonObject(a)) return fail(tag + ": object expected");
            AssetRef ref;
            if (! getString(a, "id", ref.id) || ref.id.empty()) return fail(tag + ": id missing");
            if (a.hasProperty("variant") && ! getString(a, "variant", ref.variant))
                return fail(tag + ": variant must be a string");
            if (! getString(a, "path", ref.path) || ! isSafeRelativePath(ref.path))
                return fail(tag + ": path must be a relative path without '..'");
            if (! getString(a, "sha256", ref.sha256) || ! isHex64(ref.sha256))
                return fail(tag + ": sha256 must be 64 hex digits");
            ref.sha256 = juce::String(ref.sha256).toLowerCase().toStdString();
            res.card.assets.push_back(std::move(ref));
        }
    }

    res.ok = true;
    return res;
}

juce::String serializeCard(const Card& card, const ModuleDesc& desc) {
    auto* params = new juce::DynamicObject();
    for (size_t i = 0; i < desc.params.size() && i < card.values.size(); ++i) {
        const auto& p = desc.params[i];
        const double v = card.values[i];
        switch (p.kind) {
            case ParamKind::Float: params->setProperty(juce::String(p.id), v); break;
            case ParamKind::Int:   params->setProperty(juce::String(p.id), static_cast<juce::int64>(v)); break;
            case ParamKind::Bool:  params->setProperty(juce::String(p.id), v != 0.0); break;
            case ParamKind::Enum: {
                const auto idx = static_cast<size_t>(v);
                params->setProperty(juce::String(p.id),
                                    idx < p.enumKeys.size() ? juce::String(p.enumKeys[idx]) : juce::String());
                break;
            }
        }
    }
    juce::Array<juce::var> assets;
    for (const auto& a : card.assets) {
        auto* o = new juce::DynamicObject();
        o->setProperty("id", juce::String(a.id));
        if (! a.variant.empty()) o->setProperty("variant", juce::String(a.variant));
        o->setProperty("path", juce::String(a.path));
        o->setProperty("sha256", juce::String(a.sha256));
        assets.add(juce::var(o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty("schemaVersion", desc.schemaVersion);
    root->setProperty("module", juce::String(desc.module));
    root->setProperty("params", juce::var(params));
    root->setProperty("assets", juce::var(assets));
    return juce::JSON::toString(juce::var(root), true);
}

} // namespace buzzrig::card
