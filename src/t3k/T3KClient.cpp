#include "T3KClient.h"

#include <juce_cryptography/juce_cryptography.h>

namespace t3k {

namespace {
constexpr juce::int64 kRefreshLeadMs = 60 * 1000;
constexpr const char* kTokenEndpoint = "/api/v1/oauth/token";

juce::String base64Url(const void* data, size_t size) {
    auto encoded = juce::Base64::toBase64(data, size);
    return encoded.replaceCharacter('+', '-').replaceCharacter('/', '_').removeCharacters("=");
}

juce::String randomUrlSafe(int numBytes) {
    juce::Random rng(juce::Random::getSystemRandom().nextInt64() ^ juce::Time::currentTimeMillis());
    juce::MemoryBlock bytes(static_cast<size_t>(numBytes));
    for (size_t i = 0; i < bytes.getSize(); ++i)
        bytes[i] = static_cast<char>(rng.nextInt(256));
    return base64Url(bytes.getData(), bytes.getSize());
}

juce::String formEncode(std::initializer_list<std::pair<juce::String, juce::String>> fields) {
    juce::StringArray parts;
    for (const auto& [k, v] : fields)
        parts.add(juce::URL::addEscapeChars(k, true) + "=" + juce::URL::addEscapeChars(v, true));
    return parts.joinIntoString("&");
}

juce::String pathOf(const juce::URL& url) {
    auto full = url.toString(true);
    auto afterScheme = full.fromFirstOccurrenceOf("://", false, false);
    return afterScheme.contains("/") ? afterScheme.fromFirstOccurrenceOf("/", true, false) : "/";
}

juce::URL relativeUrl(const juce::String& path) {
    return juce::URL("https://x" + path);
}

juce::String sanitizeFilename(const juce::String& name) {
    auto s = name.toLowerCase()
                 .retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789-_ ")
                 .replaceCharacter(' ', '-');
    while (s.contains("--")) s = s.replace("--", "-");
    s = s.trimCharactersAtStart("-").trimCharactersAtEnd("-");
    return s.isEmpty() ? "model" : s;
}

juce::String extractErrorMessage(const juce::var& body) {
    auto desc = body.getProperty("error_description", juce::var());
    if (!desc.isVoid() && !desc.isUndefined())
        return desc.toString();
    auto err = body.getProperty("error", juce::var());
    if (!err.isVoid() && !err.isUndefined())
        return err.toString();
    return {};
}

juce::Array<Tone> parseToneFeed(const juce::var& v) {
    juce::Array<Tone> out;
    if (auto* arr = v.getProperty("data", juce::var()).getArray())
        for (const auto& item : *arr) out.add(Tone::fromVar(item));
    return out;
}
} // namespace

// ============================================================================
// Tokens
// ============================================================================

juce::String Tokens::toJson() const {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("access_token", accessToken);
    obj->setProperty("refresh_token", refreshToken);
    obj->setProperty("expires_at", expiresAtMs);
    return juce::JSON::toString(juce::var(obj), true);
}

Tokens Tokens::fromJson(const juce::String& json) {
    auto v = juce::JSON::parse(json);
    Tokens t;
    t.accessToken  = jsonStr(v, "access_token");
    t.refreshToken = jsonStr(v, "refresh_token");
    t.expiresAtMs  = static_cast<juce::int64>(v.getProperty("expires_at", 0));
    return t;
}

Tokens Tokens::fromTokenResponse(const juce::var& body) {
    Tokens t;
    t.accessToken  = jsonStr(body, "access_token");
    t.refreshToken = jsonStr(body, "refresh_token");
    const double expiresIn = static_cast<double>(body.getProperty("expires_in", 3600.0));
    t.expiresAtMs = juce::Time::currentTimeMillis() + static_cast<juce::int64>(expiresIn * 1000.0);
    return t;
}

// ============================================================================
// Client
// ============================================================================

Client::Client() {
    loadPersistedState();
}

Client::~Client() {
    loopback_.stopListening();
    pool_.removeAllJobs(true, 4000);
}

juce::File Client::appDataDirectory() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("BuzzOuter")
                   .getChildFile("BuzzRig");
    dir.createDirectory();
    return dir;
}

juce::File Client::modelCacheDirectory() {
    auto dir = appDataDirectory().getChildFile("cache").getChildFile("models");
    dir.createDirectory();
    return dir;
}

void Client::loadPersistedState() {
    auto cfgFile = appDataDirectory().getChildFile("config.json");
    if (cfgFile.existsAsFile()) {
        auto v = juce::JSON::parse(cfgFile.loadFileAsString());
        auto key = jsonStr(v, "publishable_key").trim();
        if (key.isNotEmpty())
            publishableKey_ = key;
    }

    auto authFile = appDataDirectory().getChildFile("auth.json");
    if (authFile.existsAsFile()) {
        std::lock_guard<std::mutex> lock(tokenMutex_);
        tokens_ = Tokens::fromJson(authFile.loadFileAsString());
    }
}

void Client::saveConfig() {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("publishable_key", publishableKey_);
    appDataDirectory().getChildFile("config.json").replaceWithText(juce::JSON::toString(juce::var(obj), true));
}

void Client::saveTokensLocked() {
    auto authFile = appDataDirectory().getChildFile("auth.json");
    if (tokens_.isValid())
        authFile.replaceWithText(tokens_.toJson());
    else
        authFile.deleteFile();
}

bool Client::isConnected() const {
    std::lock_guard<std::mutex> lock(tokenMutex_);
    return tokens_.isValid();
}

juce::String Client::getPublishableKey() const {
    std::lock_guard<std::mutex> lock(tokenMutex_);
    return publishableKey_;
}

void Client::setPublishableKey(const juce::String& newKey) {
    {
        std::lock_guard<std::mutex> lock(tokenMutex_);
        publishableKey_ = newKey.trim().isNotEmpty() ? newKey.trim() : juce::String(kCommunityPublishableKey);
    }
    saveConfig();
}

void Client::disconnect() {
    {
        std::lock_guard<std::mutex> lock(tokenMutex_);
        tokens_ = {};
        saveTokensLocked();
    }
    sendChangeMessage();
}

void Client::cancelAuthFlow() {
    loopback_.stopListening();
}

void Client::startAuthFlow(bool promptSelectTone,
                           const juce::String& gearsFilter,
                           const juce::String& formatFilter,
                           std::function<void(bool, int, const juce::String&)> onComplete) {
    const juce::String codeVerifier = randomUrlSafe(32);
    juce::SHA256 sha(codeVerifier.toRawUTF8(), codeVerifier.getNumBytesAsUTF8());
    const auto rawHash = sha.getRawData();
    const juce::String codeChallenge = base64Url(rawHash.getData(), rawHash.getSize());
    const juce::String state = randomUrlSafe(16);

    auto redirectPtr = std::make_shared<juce::String>();
    juce::String redirectUri = loopback_.startListening(
        [this, state, codeVerifier, redirectPtr, onComplete](const juce::String& pathAndQuery) {
            auto cb = OAuthCallback::parse(pathAndQuery);
            if (cb.state != state) {
                if (onComplete) onComplete(false, 0, "OAuth state mismatch.");
                return;
            }
            if (cb.error.isNotEmpty()) {
                if (onComplete) onComplete(false, 0, "Auth error: " + cb.error);
                return;
            }
            const int selectedToneId = cb.toneId.isNotEmpty() ? cb.toneId.getIntValue() : 0;
            if (cb.code.isNotEmpty()) {
                redeemCode(cb.code, codeVerifier, *redirectPtr,
                           [onComplete, selectedToneId, canceled = cb.canceled](bool ok, const juce::String& err) {
                               if (!ok) {
                                   if (onComplete) onComplete(false, 0, err);
                                   return;
                               }
                               if (onComplete)
                                   onComplete(true, canceled ? 0 : selectedToneId,
                                              canceled ? "Connected (selection canceled)" : "Connected to TONE3000!");
                           });
            } else {
                if (onComplete) onComplete(false, 0, cb.canceled ? "Selection canceled." : "No OAuth code returned.");
            }
        });

    if (redirectUri.isEmpty()) {
        if (onComplete) onComplete(false, 0, "Failed to start local OAuth callback listener.");
        return;
    }
    *redirectPtr = redirectUri;

    auto url = juce::URL(origin_ + "/api/v1/oauth/authorize")
                   .withParameter("client_id", getPublishableKey())
                   .withParameter("redirect_uri", redirectUri)
                   .withParameter("response_type", "code")
                   .withParameter("code_challenge", codeChallenge)
                   .withParameter("code_challenge_method", "S256")
                   .withParameter("state", state);

    if (promptSelectTone) {
        url = url.withParameter("prompt", "select_tone")
                 .withParameter("preview", "true");
        if (gearsFilter.isNotEmpty())
            url = url.withParameter("gears", gearsFilter);
        if (formatFilter.isNotEmpty())
            url = url.withParameter("format", formatFilter);
    }

    url.launchInDefaultBrowser();
}

Client::HttpResponse Client::sendHttpSync(const juce::URL& url,
                                          const juce::String& method,
                                          const juce::StringPairArray& headers,
                                          const juce::String& body,
                                          int timeoutMs) {
    HttpResponse res;
    juce::String headerBlock;
    for (const auto& k : headers.getAllKeys())
        headerBlock << k << ": " << headers[k] << "\r\n";

    auto reqUrl = url;
    if (method == "POST" || method == "PUT")
        reqUrl = reqUrl.withPOSTData(body);

    int status = 0;
    juce::StringPairArray responseHeaders;
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                       .withHttpRequestCmd(method)
                       .withExtraHeaders(headerBlock)
                       .withConnectionTimeoutMs(timeoutMs)
                       .withNumRedirectsToFollow(5)
                       .withStatusCode(&status)
                       .withResponseHeaders(&responseHeaders);

    if (auto stream = reqUrl.createInputStream(options)) {
        stream->readIntoMemoryBlock(res.body);
        res.status = status;
    } else {
        res.status = status;
        if (status == 0)
            res.error = "Network error contacting " + url.getDomain();
    }
    return res;
}

void Client::redeemCode(const juce::String& code,
                        const juce::String& codeVerifier,
                        const juce::String& redirectUri,
                        std::function<void(bool, const juce::String&)> done) {
    const auto key = getPublishableKey();
    pool_.addJob([this, code, codeVerifier, redirectUri, key, done] {
        juce::StringPairArray headers;
        headers.set("Content-Type", "application/x-www-form-urlencoded");
        headers.set("Accept", "application/json");

        auto body = formEncode({
            {"grant_type", "authorization_code"},
            {"client_id", key},
            {"code", code},
            {"code_verifier", codeVerifier},
            {"redirect_uri", redirectUri}
        });

        auto res = sendHttpSync(juce::URL(origin_ + kTokenEndpoint), "POST", headers, body);
        if (!res.ok()) {
            auto msg = extractErrorMessage(res.json());
            if (msg.isEmpty()) msg = res.error.isNotEmpty() ? res.error : ("HTTP " + juce::String(res.status));
            juce::MessageManager::callAsync([done, msg] { if (done) done(false, "Token exchange failed: " + msg); });
            return;
        }

        auto parsed = Tokens::fromTokenResponse(res.json());
        if (!parsed.isValid()) {
            juce::MessageManager::callAsync([done] { if (done) done(false, "Invalid token response from TONE3000."); });
            return;
        }

        {
            std::lock_guard<std::mutex> lock(tokenMutex_);
            tokens_ = parsed;
            saveTokensLocked();
        }
        juce::MessageManager::callAsync([this, done] {
            sendChangeMessage();
            if (done) done(true, {});
        });
    });
}

bool Client::refreshTokensNow() {
    std::lock_guard<std::mutex> rlock(refreshMutex_);

    juce::String refreshTok;
    juce::String key;
    {
        std::lock_guard<std::mutex> lock(tokenMutex_);
        if (!tokens_.isValid())
            return false;
        // Another thread may have already refreshed while we waited for refreshMutex_
        if (juce::Time::currentTimeMillis() + kRefreshLeadMs < tokens_.expiresAtMs)
            return true;
        refreshTok = tokens_.refreshToken;
        key = publishableKey_;
    }

    juce::StringPairArray headers;
    headers.set("Content-Type", "application/x-www-form-urlencoded");
    headers.set("Accept", "application/json");

    auto body = formEncode({
        {"grant_type", "refresh_token"},
        {"client_id", key},
        {"refresh_token", refreshTok}
    });

    auto res = sendHttpSync(juce::URL(origin_ + kTokenEndpoint), "POST", headers, body);
    if (res.ok()) {
        auto next = Tokens::fromTokenResponse(res.json());
        if (next.isValid()) {
            std::lock_guard<std::mutex> lock(tokenMutex_);
            tokens_ = next;
            saveTokensLocked();
            return true;
        }
    }

    if (res.status == 400 || res.status == 401) {
        {
            std::lock_guard<std::mutex> lock(tokenMutex_);
            tokens_ = {};
            saveTokensLocked();
        }
        juce::MessageManager::callAsync([this] { sendChangeMessage(); });
    }
    return false;
}

juce::String Client::accessTokenForRequest(bool forceRefresh) {
    bool needsRefresh = forceRefresh;
    juce::String tok;
    {
        std::lock_guard<std::mutex> lock(tokenMutex_);
        if (!tokens_.isValid())
            return {};
        tok = tokens_.accessToken;
        if (juce::Time::currentTimeMillis() + kRefreshLeadMs >= tokens_.expiresAtMs)
            needsRefresh = true;
    }

    if (needsRefresh) {
        if (!refreshTokensNow())
            return {};
        std::lock_guard<std::mutex> lock(tokenMutex_);
        return tokens_.accessToken;
    }
    return tok;
}

Client::AuthHttpResult Client::authenticatedRequest(const juce::String& method,
                                                    const juce::String& pathAndQuery,
                                                    const juce::String& body) {
    AuthHttpResult out;
    auto token = accessTokenForRequest(false);
    if (token.isEmpty()) {
        out.error = {401, "Not connected to TONE3000."};
        return out;
    }

    auto makeReq = [&](const juce::String& bearer) {
        juce::StringPairArray headers;
        headers.set("Authorization", "Bearer " + bearer);
        headers.set("Accept", "application/json");
        if (body.isNotEmpty())
            headers.set("Content-Type", "application/json");
        return sendHttpSync(juce::URL(origin_ + pathAndQuery), method, headers, body);
    };

    out.http = makeReq(token);
    if (out.http.status == 401) {
        auto refreshed = accessTokenForRequest(true);
        if (refreshed.isNotEmpty())
            out.http = makeReq(refreshed);
    }

    if (out.http.status == 0) {
        out.error = {0, out.http.error};
    } else if (!out.http.ok()) {
        out.error = {out.http.status, extractErrorMessage(out.http.json())};
    }
    return out;
}

template <typename T>
void Client::requestJson(const juce::String& method,
                         const juce::String& pathAndQuery,
                         const juce::String& body,
                         std::function<T(const juce::var&)> parser,
                         Callback<T> done) {
    pool_.addJob([this, method, pathAndQuery, body, parser = std::move(parser), done = std::move(done)] {
        auto res = authenticatedRequest(method, pathAndQuery, body);
        Result<T> result = res.failed() ? Result<T>::failure(res.error)
                                        : Result<T>::success(parser(res.http.json()));
        juce::MessageManager::callAsync([done, r = std::move(result)]() mutable {
            if (done) done(std::move(r));
        });
    });
}

void Client::getUser(Callback<UserInfo> done) {
    requestJson<UserInfo>("GET", "/api/v1/user", {}, UserInfo::fromVar, std::move(done));
}

void Client::searchTones(SearchParams p, Callback<Page<Tone>> done) {
    auto url = relativeUrl("/api/v1/tones/search")
                   .withParameter("page", juce::String(std::max(1, p.page)))
                   .withParameter("page_size", juce::String(std::clamp(p.pageSize, 1, 100)));
    if (p.query.isNotEmpty())       url = url.withParameter("query", p.query);
    if (p.sort.isNotEmpty())        url = url.withParameter("sort", p.sort);
    if (!p.gears.isEmpty())         url = url.withParameter("gears", p.gears.joinIntoString("_"));
    if (p.format.isNotEmpty())      url = url.withParameter("format", p.format);
    if (p.architecture.has_value()) url = url.withParameter("architecture", juce::String(*p.architecture));

    requestJson<Page<Tone>>("GET", pathOf(url), {}, Page<Tone>::fromVar, std::move(done));
}

void Client::listTrendingTones(const juce::String& gear, Callback<juce::Array<Tone>> done) {
    auto url = relativeUrl("/api/v1/tones/trending");
    if (gear.isNotEmpty())
        url = url.withParameter("gear", gear);
    requestJson<juce::Array<Tone>>("GET", pathOf(url), {}, parseToneFeed, std::move(done));
}

void Client::listFavoritedTones(int page, const juce::String& gear, const juce::String& query, Callback<Page<Tone>> done) {
    auto url = relativeUrl("/api/v1/tones/favorited")
                   .withParameter("page", juce::String(std::max(1, page)))
                   .withParameter("page_size", "24");
    if (gear.isNotEmpty())  url = url.withParameter("gear", gear);
    if (query.isNotEmpty()) url = url.withParameter("query", query);
    requestJson<Page<Tone>>("GET", pathOf(url), {}, Page<Tone>::fromVar, std::move(done));
}

void Client::listCreatedTones(int page, const juce::String& gear, const juce::String& query, Callback<Page<Tone>> done) {
    auto url = relativeUrl("/api/v1/tones/created")
                   .withParameter("page", juce::String(std::max(1, page)))
                   .withParameter("page_size", "24");
    if (gear.isNotEmpty())  url = url.withParameter("gear", gear);
    if (query.isNotEmpty()) url = url.withParameter("query", query);
    requestJson<Page<Tone>>("GET", pathOf(url), {}, Page<Tone>::fromVar, std::move(done));
}

void Client::listDownloadedTones(int page, const juce::String& gear, const juce::String& query, Callback<Page<Tone>> done) {
    auto url = relativeUrl("/api/v1/tones/downloaded")
                   .withParameter("page", juce::String(std::max(1, page)))
                   .withParameter("page_size", "24");
    if (gear.isNotEmpty())  url = url.withParameter("gear", gear);
    if (query.isNotEmpty()) url = url.withParameter("query", query);
    requestJson<Page<Tone>>("GET", pathOf(url), {}, Page<Tone>::fromVar, std::move(done));
}

void Client::getTone(int id, Callback<Tone> done) {
    auto url = relativeUrl("/api/v1/tones/" + juce::String(id));
    requestJson<Tone>("GET", pathOf(url), {}, Tone::fromVar, std::move(done));
}

void Client::listModels(int toneId, Callback<juce::Array<Model>> done) {
    // Query both A2 and default/A1 models and merge by id so both A1 and A2 captures are loadable!
    pool_.addJob([this, toneId, done = std::move(done)] {
        auto urlA1 = relativeUrl("/api/v1/models")
                         .withParameter("tone_id", juce::String(toneId))
                         .withParameter("page_size", "100");
        auto urlA2 = relativeUrl("/api/v1/models")
                         .withParameter("tone_id", juce::String(toneId))
                         .withParameter("architecture", "2")
                         .withParameter("page_size", "100");

        auto r1 = authenticatedRequest("GET", pathOf(urlA1));
        auto r2 = authenticatedRequest("GET", pathOf(urlA2));

        if (r1.failed() && r2.failed()) {
            auto err = r1.error;
            juce::MessageManager::callAsync([done, err] {
                if (done) done(Result<juce::Array<Model>>::failure(err));
            });
            return;
        }

        juce::Array<Model> merged;
        auto addUnique = [&](const juce::Array<Model>& src) {
            for (const auto& m : src) {
                bool exists = false;
                for (const auto& ex : merged) {
                    if (ex.id == m.id) { exists = true; break; }
                }
                if (!exists) merged.add(m);
            }
        };

        if (!r2.failed()) addUnique(Page<Model>::fromVar(r2.http.json()).data);
        if (!r1.failed()) addUnique(Page<Model>::fromVar(r1.http.json()).data);

        juce::MessageManager::callAsync([done, merged = std::move(merged)]() mutable {
            if (done) done(Result<juce::Array<Model>>::success(std::move(merged)));
        });
    });
}

void Client::getToneWithModels(int id, Callback<ToneWithModels> done) {
    getTone(id, [this, id, done](Result<Tone> toneRes) {
        if (!toneRes.ok()) {
            if (done) done(Result<ToneWithModels>::failure(toneRes.error));
            return;
        }
        listModels(id, [tone = *toneRes, done](Result<juce::Array<Model>> modelsRes) {
            if (!modelsRes.ok()) {
                if (done) done(Result<ToneWithModels>::failure(modelsRes.error));
                return;
            }
            if (done) done(Result<ToneWithModels>::success(ToneWithModels{tone, *modelsRes}));
        });
    });
}

void Client::setFavorite(int toneId, bool fav, Callback<Nothing> done) {
    requestJson<Nothing>(fav ? "PUT" : "DELETE",
                         "/api/v1/tones/" + juce::String(toneId) + "/favorite",
                         {},
                         [](const juce::var&) { return Nothing{}; },
                         std::move(done));
}

void Client::downloadModelFile(const Model& model, Callback<juce::File> done) {
    auto ext = model.extension();
    if (ext.isEmpty()) ext = ".nam";
    auto target = modelCacheDirectory().getChildFile(
        juce::String(model.id) + "-" + sanitizeFilename(model.name) + ext);

    if (target.existsAsFile() && target.getSize() > 0) {
        juce::MessageManager::callAsync([done, target] {
            if (done) done(Result<juce::File>::success(target));
        });
        return;
    }

    auto modelUrl = model.modelUrl;
    pool_.addJob([this, modelUrl, target, done] {
        // Check if modelUrl points to tone3000 origin or external storage (e.g. R2/S3)
        juce::URL parsed(modelUrl);
        AuthHttpResult res;
        if (parsed.getDomain().containsIgnoreCase("tone3000.com")) {
            res = authenticatedRequest("GET", pathOf(parsed));
        } else {
            juce::StringPairArray headers;
            auto tok = accessTokenForRequest(false);
            if (tok.isNotEmpty())
                headers.set("Authorization", "Bearer " + tok);
            res.http = sendHttpSync(parsed, "GET", headers, {}, 30000);
            if (!res.http.ok())
                res.error = {res.http.status, res.http.error.isNotEmpty() ? res.http.error : "Download failed"};
        }

        Result<juce::File> out;
        if (res.failed()) {
            out = Result<juce::File>::failure(res.error);
        } else if (target.getParentDirectory().createDirectory() &&
                   target.replaceWithData(res.http.body.getData(), res.http.body.getSize())) {
            out = Result<juce::File>::success(target);
        } else {
            out = Result<juce::File>::failure({0, "Could not save model file to cache: " + target.getFullPathName()});
        }

        juce::MessageManager::callAsync([done, r = std::move(out)]() mutable {
            if (done) done(std::move(r));
        });
    });
}

} // namespace t3k
