#include "T3KLoopbackServer.h"

namespace t3k {

namespace {
const char* kSuccessHtml =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "Connection: close\r\n\r\n"
    "<!doctype html><html><head><meta charset='utf-8'>"
    "<title>BuzzRig — Connected</title>"
    "<style>"
    "body{margin:0;background:#0d0f14;color:#eef2f8;font-family:-apple-system,BlinkMacSystemFont,sans-serif;"
    "display:flex;align-items:center;justify-content:center;height:100vh;}"
    ".card{background:#151a24;border:1px solid #2b3446;border-radius:12px;padding:32px 40px;text-align:center;"
    "box-shadow:0 20px 50px rgba(0,0,0,.5);max-width:420px;}"
    "h1{margin:0 0 10px;font-size:20px;color:#38d9f5;letter-spacing:.04em;}"
    "p{margin:0;color:#9aa6bc;font-size:14px;line-height:1.5;}"
    "</style></head><body><div class='card'>"
    "<h1>BUZZRIG CONNECTED</h1>"
    "<p>TONE3000 authorization succeeded. You can close this browser tab and return to your DAW.</p>"
    "</div></body></html>";
} // namespace

LoopbackServer::LoopbackServer() : juce::Thread("T3KLoopbackServer") {}

LoopbackServer::~LoopbackServer() {
    stopListening();
}

juce::String LoopbackServer::startListening(std::function<void(const juce::String&)> onCallback) {
    stopListening();
    callback_ = std::move(onCallback);

    // Bind to an ephemeral port on 127.0.0.1 (port 0 lets OS choose a free port)
    if (!serverSocket_.createListener(0, "127.0.0.1")) {
        // Fallback scan if port 0 fails
        bool bound = false;
        for (int port = 49152; port < 49200; ++port) {
            if (serverSocket_.createListener(port, "127.0.0.1")) {
                bound = true;
                break;
            }
        }
        if (!bound)
            return {};
    }

    const int boundPort = serverSocket_.getBoundPort();
    if (boundPort <= 0) {
        serverSocket_.close();
        return {};
    }

    listening_.store(true, std::memory_order_relaxed);
    startThread();
    return "http://127.0.0.1:" + juce::String(boundPort) + "/callback";
}

void LoopbackServer::stopListening() {
    listening_.store(false, std::memory_order_relaxed);
    signalThreadShouldExit();
    serverSocket_.close();
    if (isThreadRunning())
        stopThread(1500);
}

void LoopbackServer::run() {
    while (!threadShouldExit() && listening_.load(std::memory_order_relaxed)) {
        if (serverSocket_.waitUntilReady(true, 250) != 1)
            continue;

        std::unique_ptr<juce::StreamingSocket> client(serverSocket_.waitForNextConnection());
        if (!client)
            continue;

        char buffer[4096] = {};
        if (client->waitUntilReady(true, 1000) == 1) {
            const int bytesRead = client->read(buffer, sizeof(buffer) - 1, false);
            if (bytesRead > 0) {
                juce::String req(buffer, static_cast<size_t>(bytesRead));
                auto firstLine = req.upToFirstOccurrenceOf("\r\n", false, false);
                auto pathAndQuery = firstLine.fromFirstOccurrenceOf(" ", false, false)
                                             .upToFirstOccurrenceOf(" ", false, false);

                // Ignore browser favicon requests
                if (pathAndQuery.startsWith("/favicon")) {
                    const char* notFound = "HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n";
                    client->write(notFound, static_cast<int>(std::strlen(notFound)));
                    client->close();
                    continue;
                }

                client->write(kSuccessHtml, static_cast<int>(std::strlen(kSuccessHtml)));
                client->close();

                auto cb = callback_;
                listening_.store(false, std::memory_order_relaxed);
                serverSocket_.close();

                if (cb) {
                    juce::MessageManager::callAsync([cb, pathAndQuery] { cb(pathAndQuery); });
                }
                break;
            }
        }
        client->close();
    }
    listening_.store(false, std::memory_order_relaxed);
}

} // namespace t3k
