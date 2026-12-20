#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>
#include <utility>

namespace t3k {

namespace gear {
inline constexpr const char* kAmp          = "amp";
inline constexpr const char* kAmpCab       = "amp-cab";
inline constexpr const char* kPedal        = "pedal";
inline constexpr const char* kOutboard     = "outboard";
inline constexpr const char* kCab          = "cab";
inline constexpr const char* kSpace        = "space";
inline constexpr const char* kExperimental = "experimental";
} // namespace gear

namespace format {
inline constexpr const char* kNam = "nam";
inline constexpr const char* kIr  = "ir";
} // namespace format

struct Error {
    int status = 0;
    juce::String message;

    juce::String describe(const juce::String& context = {}) const {
        if (status == 429) return "Rate limit reached on TONE3000. Wait a moment and retry.";
        if (status == 401) return "TONE3000 session expired. Please reconnect.";
        if (status == 0)   return message.isNotEmpty() ? message : "Could not reach TONE3000.";
        auto what = context.isNotEmpty() ? context : juce::String("Request");
        return what + " failed (HTTP " + juce::String(status) + ")"
               + (message.isNotEmpty() ? ": " + message : "");
    }
};

struct Nothing {};

template <typename T>
struct Result {
    std::optional<T> value;
    Error error;

    bool ok() const noexcept { return value.has_value(); }
    const T& operator*() const { return *value; }
    T& operator*() { return *value; }
    const T* operator->() const { return &(*value); }
    T* operator->() { return &(*value); }

    static Result success(T v) {
        Result r;
        r.value = std::move(v);
        return r;
    }

    static Result failure(Error e) {
        Result r;
        r.error = std::move(e);
        return r;
    }
};

template <typename T>
using Callback = std::function<void(Result<T>)>;

inline juce::String jsonStr(const juce::var& v, const char* key) {
    auto prop = v.getProperty(key, juce::var());
    return prop.isVoid() || prop.isUndefined() ? juce::String() : prop.toString();
}

inline int jsonInt(const juce::var& v, const char* key) {
    auto prop = v.getProperty(key, juce::var());
    return prop.isVoid() || prop.isUndefined() ? 0 : static_cast<int>(prop);
}

struct UserInfo {
    int id = 0;
    juce::String username;
    juce::String displayName;
    juce::String avatarUrl;
    bool isVerified = false;

    juce::String creatorName() const {
        return displayName.isNotEmpty() ? displayName : username;
    }

    static UserInfo fromVar(const juce::var& v) {
        UserInfo u;
        u.id          = jsonInt(v, "id");
        u.username    = jsonStr(v, "username");
        u.displayName = jsonStr(v, "display_name");
        u.avatarUrl   = jsonStr(v, "avatar_url");
        u.isVerified  = static_cast<bool>(v.getProperty("is_verified", false));
        return u;
    }
};

struct Taxonomy {
    int id = 0;
    juce::String name;

    static Taxonomy fromVar(const juce::var& v) {
        Taxonomy t;
        t.id   = jsonInt(v, "id");
        t.name = jsonStr(v, "name");
        return t;
    }
};

struct Tone {
    int id = 0;
    UserInfo user;
    juce::String title;
    juce::String description;
    juce::String gear;
    juce::String format;
    juce::String url;
    juce::Array<Taxonomy> makes;
    juce::Array<Taxonomy> tags;
    int modelsCount    = 0;
    int irsCount       = 0;
    int downloadsCount = 0;
    int favoritesCount = 0;
    bool isFavorite    = false;

    juce::String gearLabel() const {
        if (gear == gear::kAmp)      return "AMP HEAD";
        if (gear == gear::kAmpCab)   return "AMP + CAB";
        if (gear == gear::kCab)      return "CAB / IR";
        if (gear == gear::kPedal)    return "PEDAL";
        if (gear == gear::kOutboard) return "OUTBOARD";
        if (gear == gear::kSpace)    return "SPACE";
        return gear.toUpperCase();
    }

    juce::String countLabel() const {
        if (format == format::kIr)
            return juce::String(irsCount) + (irsCount == 1 ? " IR" : " IRs");
        return juce::String(modelsCount) + (modelsCount == 1 ? " model" : " models");
    }

    static Tone fromVar(const juce::var& v) {
        Tone t;
        t.id             = jsonInt(v, "id");
        t.user           = UserInfo::fromVar(v.getProperty("user", juce::var()));
        t.title          = jsonStr(v, "title");
        t.description    = jsonStr(v, "description");
        t.gear           = jsonStr(v, "gear");
        t.format         = jsonStr(v, "format");
        t.url            = jsonStr(v, "url");
        t.modelsCount    = jsonInt(v, "models_count");
        t.irsCount       = jsonInt(v, "irs_count");
        t.downloadsCount = jsonInt(v, "downloads_count");
        t.favoritesCount = jsonInt(v, "favorites_count");
        t.isFavorite     = static_cast<bool>(v.getProperty("is_favorite", false));

        if (auto* arr = v.getProperty("makes", juce::var()).getArray())
            for (const auto& m : *arr) t.makes.add(Taxonomy::fromVar(m));
        if (auto* arr = v.getProperty("tags", juce::var()).getArray())
            for (const auto& m : *arr) t.tags.add(Taxonomy::fromVar(m));
        return t;
    }
};

struct Model {
    int id = 0;
    int toneId = 0;
    juce::String name;
    juce::String modelUrl;
    juce::String size;
    juce::String architectureVersion;

    juce::String extension() const {
        auto path = juce::URL(modelUrl).getSubPath();
        auto file = path.fromLastOccurrenceOf("/", false, false);
        if (file.contains("."))
            return "." + file.fromLastOccurrenceOf(".", false, false).toLowerCase();
        return {};
    }

    bool isIR() const {
        auto ext = extension();
        return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac";
    }

    bool isNAM() const {
        return extension() == ".nam";
    }

    static Model fromVar(const juce::var& v) {
        Model m;
        m.id                  = jsonInt(v, "id");
        m.toneId              = jsonInt(v, "tone_id");
        m.name                = jsonStr(v, "name");
        m.modelUrl            = jsonStr(v, "model_url");
        m.size                = jsonStr(v, "size");
        m.architectureVersion = jsonStr(v, "architecture_version");
        return m;
    }
};

struct ToneWithModels {
    Tone tone;
    juce::Array<Model> models;
};

template <typename T>
struct Page {
    juce::Array<T> data;
    int total = 0;
    int page = 1;
    int pageSize = 20;

    static Page fromVar(const juce::var& v) {
        Page p;
        p.total    = jsonInt(v, "total");
        p.page     = std::max(1, jsonInt(v, "page"));
        p.pageSize = std::max(1, jsonInt(v, "page_size"));
        if (auto* arr = v.getProperty("data", juce::var()).getArray())
            for (const auto& item : *arr) p.data.add(T::fromVar(item));
        return p;
    }
};

struct SearchParams {
    juce::String query;
    juce::String sort = "trending"; // best-match, newest, trending, downloads-all-time
    juce::StringArray gears;        // amp, amp-cab, cab, pedal, ...
    juce::String format;            // nam or ir
    int page = 1;
    int pageSize = 24;
    std::optional<int> architecture; // 1 or 2, or nullopt for default
};

struct OAuthCallback {
    juce::String code;
    juce::String state;
    juce::String error;
    juce::String toneId;
    bool canceled = false;

    static OAuthCallback parse(const juce::String& queryOrUrl) {
        auto q = queryOrUrl.contains("?") ? queryOrUrl.fromFirstOccurrenceOf("?", false, false) : queryOrUrl;
        q = q.upToFirstOccurrenceOf("#", false, false);
        OAuthCallback cb;
        for (const auto& pair : juce::StringArray::fromTokens(q, "&", {})) {
            auto key = juce::URL::removeEscapeChars(pair.upToFirstOccurrenceOf("=", false, false));
            auto val = juce::URL::removeEscapeChars(
                pair.fromFirstOccurrenceOf("=", false, false).replaceCharacter('+', ' '));
            if (key == "code")          cb.code = val;
            else if (key == "state")    cb.state = val;
            else if (key == "error")    cb.error = val;
            else if (key == "tone_id")  cb.toneId = val;
            else if (key == "canceled") cb.canceled = (val == "true");
        }
        return cb;
    }
};

} // namespace t3k
