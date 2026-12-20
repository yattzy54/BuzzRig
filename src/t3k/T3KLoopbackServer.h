#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>

namespace t3k {

/**
 * Ephemeral loopback HTTP server (127.0.0.1:<port>/callback) for OAuth 2.0 PKCE.
 * Accepts a single callback request, replies with a clean HTML confirmation page,
 * and invokes the callback on the JUCE message thread.
 */
class LoopbackServer : private juce::Thread {
public:
    LoopbackServer();
    ~LoopbackServer() override;

    // Starts listening on an ephemeral local port. Returns redirect URI or empty on failure.
    juce::String startListening(std::function<void(const juce::String& queryString)> onCallback);
    void stopListening();
    bool isListening() const noexcept { return listening_.load(std::memory_order_relaxed); }

private:
    void run() override;

    juce::StreamingSocket serverSocket_;
    std::function<void(const juce::String&)> callback_;
    std::atomic<bool> listening_{false};
};

} // namespace t3k
