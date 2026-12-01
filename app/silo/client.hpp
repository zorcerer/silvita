// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
//
// Silo native API client (/api/v2). Calls are blocking; run them off the UI
// thread. See API_NOTES.md for every endpoint and its source.
#pragma once

#include <functional>
#include <mutex>
#include <string>

#include <nlohmann/json.hpp>

#include "silo/errors.hpp"
#include "silo/http.hpp"
#include "silo/models.hpp"
#include "silo/store.hpp"

namespace silo {

struct ClientInfo {
    std::string appName = "Silvita";
    std::string appVersion;
    std::string deviceName;      // "PS Vita" or "PlayStation TV"
    std::string devicePlatform;  // "psvita"
};

/// Seconds since the epoch; replaceable in tests.
using Clock = std::function<int64_t()>;

class Client {
public:
    Client(Transport& transport, SessionStore& store, ClientInfo info, Clock clock = nullptr);

    /// "host:port" or a URL without scheme becomes https://...; trailing
    /// slashes and a trailing /api/v2 are removed.
    static std::string normalizeServerUrl(const std::string& input);

    // Discovery (no credentials).
    SystemInfo systemInfo(const std::string& serverUrl);

    // Auth.
    Account login(const std::string& serverUrl, const std::string& username, const std::string& password);
    void logout();
    Account me();

    // Profiles.
    std::vector<Profile> profiles();
    /// Returns the profile token, or throws ProfileLocked on a wrong PIN.
    std::string verifyPin(const std::string& profileId, const std::string& pin);

    // Catalog.
    std::vector<Library> libraries();
    Page browse(const std::string& libraryId, const std::string& cursor, int limit, int posterWidth);
    ItemDetail item(const std::string& contentId, int posterWidth, int backdropWidth);
    std::vector<Season> seasons(const std::string& seriesId, int posterWidth);
    Page episodes(const std::string& seriesId, int seasonNumber, int stillWidth);
    WatchDetail watch(const std::string& contentId);

    // Playback (bodies are built by PlaybackSession).
    PlaybackCapabilities playbackCapabilities();
    nlohmann::json startPlayback(const nlohmann::json& body);
    nlohmann::json replanPlayback(const std::string& sessionId, const nlohmann::json& body);
    nlohmann::json playbackProgress(const std::string& sessionId, const nlohmann::json& body);
    nlohmann::json stopPlayback(const std::string& sessionId, const nlohmann::json& body);
    void routeEvent(const nlohmann::json& body);

    /// Absolute URL for a server-relative reference ("/api/v2/..."); absolute
    /// URLs pass through unchanged.
    std::string resolve(const std::string& ref) const;

    SessionStore& session() { return store; }

    /// Optional sink for one line per API call (method, path without query,
    /// status). Never receives headers or bodies.
    std::function<void(const std::string&)> logger;
    const ClientInfo& clientInfo() const { return info; }

    enum class Auth { None, Account, Profile };

    /// One API call with auth, profile headers, proactive and reactive refresh.
    /// Throws SiloError on any non-2xx answer or transport failure.
    nlohmann::json call(const std::string& method, const std::string& path, const nlohmann::json* body, Auth auth,
        long timeoutSeconds = 20);

private:
    HttpResponse send(const std::string& method, const std::string& url, const nlohmann::json* body, Auth auth,
        const Credentials& creds, long timeoutSeconds);
    /// Refreshes once for all threads that saw the same stale token.
    void refreshIfStale(const std::string& staleAccessToken);
    [[noreturn]] void throwFor(const HttpResponse& r) const;

    Transport& transport;
    SessionStore& store;
    ClientInfo info;
    Clock clock;
    std::mutex refreshMutex;
};

/// Maps a transport failure or a non-2xx response to a SiloError.
SiloError errorFromResponse(const HttpResponse& r);

/// Percent-encodes a query value.
std::string urlEncode(const std::string& s);

}  // namespace silo
