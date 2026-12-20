#pragma once

#include "T3KLoopbackServer.h"
#include "T3KTypes.h"

#include <juce_events/juce_events.h>

#include <mutex>

namespace t3k {

struct Tokens {
    juce::String accessToken;
    juce::String refreshToken;
    juce::int64 expiresAtMs = 0;

    bool isValid() const { return accessToken.isNotEmpty() && refreshToken.isNotEmpty(); }
    juce::String toJson() const;
    static Tokens fromJson(const juce::String& json);
    static Tokens fromTokenResponse(const juce::var& body);
};

/**
 * Full TONE3000 Cloud API & OAuth 2.0 PKCE client for BuzzRig.
 *
 * - Default community publishable key (can be overridden by user in settings).
 * - Loopback OAuth2 PKCE (S256) flow for one-click sign-in and native Select Tone flow.
 * - Automatic token persistence and proactive refresh.
 * - Local disk model cache for downloaded .nam captures and .wav IRs.
 */
class Client : public juce::ChangeBroadcaster {
public:
    static constexpr const char* kDefaultApiOrigin = "https://www.tone3000.com";
    static constexpr const char* kCommunityPublishableKey = "t3k_pub_Ej7NYu-huVjA5TwLPTb_7xTblnD4ghQG";

    Client();
    ~Client() override;

    bool isConnected() const;
    juce::String getPublishableKey() const;
    void setPublishableKey(const juce::String& newKey);
    juce::String getApiOrigin() const { return origin_; }

    void disconnect();

    // OAuth 2.0 PKCE flows (opens system browser with ephemeral loopback redirect)
    // If promptSelectTone is true, opens TONE3000's tone selector with audio previews
    // and returns the selected toneId (>0) upon completion.
    void startAuthFlow(bool promptSelectTone,
                       const juce::String& gearsFilter,
                       const juce::String& formatFilter,
                       std::function<void(bool ok, int selectedToneId, const juce::String& message)> onComplete);
    void cancelAuthFlow();

    // Authenticated REST API methods (async, callback on message thread)
    void getUser(Callback<UserInfo> done);
    void searchTones(SearchParams params, Callback<Page<Tone>> done);
    void listTrendingTones(const juce::String& gear, Callback<juce::Array<Tone>> done);
    void listFavoritedTones(int page, const juce::String& gear, const juce::String& query, Callback<Page<Tone>> done);
    void listCreatedTones(int page, const juce::String& gear, const juce::String& query, Callback<Page<Tone>> done);
    void listDownloadedTones(int page, const juce::String& gear, const juce::String& query, Callback<Page<Tone>> done);

    void getTone(int id, Callback<Tone> done);
    void listModels(int toneId, Callback<juce::Array<Model>> done);
    void getToneWithModels(int id, Callback<ToneWithModels> done);
    void setFavorite(int toneId, bool fav, Callback<Nothing> done);

    // Downloads a model/IR file with Bearer auth into the local cache directory.
    void downloadModelFile(const Model& model, Callback<juce::File> done);

    static juce::File appDataDirectory();
    static juce::File modelCacheDirectory();

private:
    struct HttpResponse {
        int status = 0;
        juce::MemoryBlock body;
        juce::String error;

        bool ok() const noexcept { return status >= 200 && status < 300; }
        juce::var json() const {
            return juce::JSON::parse(juce::String::fromUTF8(static_cast<const char*>(body.getData()),
                                                            static_cast<int>(body.getSize())));
        }
    };

    struct AuthHttpResult {
        HttpResponse http;
        Error error;
        bool failed() const noexcept { return error.status != 0 || error.message.isNotEmpty(); }
    };

    static HttpResponse sendHttpSync(const juce::URL& url,
                                     const juce::String& method,
                                     const juce::StringPairArray& headers,
                                     const juce::String& body = {},
                                     int timeoutMs = 20000);

    AuthHttpResult authenticatedRequest(const juce::String& method,
                                        const juce::String& pathAndQuery,
                                        const juce::String& body = {});

    juce::String accessTokenForRequest(bool forceRefresh);
    bool refreshTokensNow();

    void redeemCode(const juce::String& code,
                    const juce::String& codeVerifier,
                    const juce::String& redirectUri,
                    std::function<void(bool ok, const juce::String& err)> done);

    void saveTokensLocked();
    void loadPersistedState();
    void saveConfig();

    template <typename T>
    void requestJson(const juce::String& method,
                     const juce::String& pathAndQuery,
                     const juce::String& body,
                     std::function<T(const juce::var&)> parser,
                     Callback<T> done);

    juce::String origin_{kDefaultApiOrigin};
    juce::String publishableKey_{kCommunityPublishableKey};

    mutable std::mutex tokenMutex_;
    std::mutex refreshMutex_;
    Tokens tokens_;

    LoopbackServer loopback_;
    juce::ThreadPool pool_{3};
};

} // namespace t3k
