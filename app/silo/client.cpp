// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "silo/client.hpp"

#include <cctype>
#include <ctime>

namespace silo {

using json = nlohmann::json;

namespace {

constexpr const char* kApi = "/api/v2";
// Refresh when the access token is this close to expiry (android
// AuthInterceptorImpl.kt PROACTIVE_REFRESH_MARGIN_MS = 60 s).
constexpr int64_t kRefreshMarginSeconds = 60;

std::string problemTypeOf(const json& j) {
    if (!j.is_object()) return {};
    std::string type = j.value("type", "");
    auto slash = type.find_last_of('/');
    return slash == std::string::npos ? type : type.substr(slash + 1);
}

}  // namespace

const char* describe(ErrorKind kind) {
    switch (kind) {
    case ErrorKind::Network: return "Cannot reach the server. Check Wi-Fi and the server address.";
    case ErrorKind::Tls: return "The server's certificate is not trusted.";
    case ErrorKind::Timeout: return "The server did not answer in time.";
    case ErrorKind::NotSilo: return "This address is not a Silo server.";
    case ErrorKind::UnsupportedServer: return "This Silo server version is not supported.";
    case ErrorKind::InvalidCredentials: return "Wrong username or password.";
    case ErrorKind::SessionExpired: return "Your session has expired. Please sign in again.";
    case ErrorKind::PasswordChangeRequired: return "This account must change its password in the Silo web app first.";
    case ErrorKind::ProfileLocked: return "This profile needs its PIN.";
    case ErrorKind::RateLimited: return "Too many attempts. Try again later.";
    case ErrorKind::Forbidden: return "You do not have access to this.";
    case ErrorKind::NotFound: return "Not found.";
    case ErrorKind::SessionGone: return "The playback session ended.";
    case ErrorKind::SessionEnded: return "Playback was stopped by the server.";
    case ErrorKind::Conflict: return "The server reported a conflict.";
    case ErrorKind::Validation: return "The server rejected the request.";
    case ErrorKind::Unavailable: return "The server is busy. Try again shortly.";
    case ErrorKind::Server: return "The server had an error.";
    case ErrorKind::BadResponse: return "The server sent an unexpected response.";
    }
    return "Unknown error.";
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

SiloError errorFromResponse(const HttpResponse& r) {
    switch (r.netError) {
    case NetError::Tls: return SiloError(ErrorKind::Tls, r.errorText);
    case NetError::Timeout: return SiloError(ErrorKind::Timeout, r.errorText);
    case NetError::Network: return SiloError(ErrorKind::Network, r.errorText);
    case NetError::None: break;
    }
    json j = json::parse(r.body, nullptr, false);
    std::string type = problemTypeOf(j);
    std::string detail = (j.is_object() && j.contains("detail") && j["detail"].is_string())
                             ? j["detail"].get<std::string>()
                             : ("HTTP " + std::to_string(r.status));
    int retryAfter = 0;
    try {
        std::string ra = r.header("retry-after");
        if (!ra.empty()) retryAfter = std::stoi(ra);
    } catch (...) {
    }
    ErrorKind kind;
    switch (r.status) {
    case 401: kind = ErrorKind::SessionExpired; break;
    case 403:
        if (type == "profile_verification_required")
            kind = ErrorKind::ProfileLocked;
        else if (type == "password_change_required")
            kind = ErrorKind::PasswordChangeRequired;
        else
            kind = ErrorKind::Forbidden;
        break;
    case 404: kind = ErrorKind::NotFound; break;
    case 409: kind = ErrorKind::Conflict; break;
    case 410: kind = ErrorKind::SessionEnded; break;
    case 400:
    case 422: kind = ErrorKind::Validation; break;
    case 429: kind = ErrorKind::RateLimited; break;
    case 503: kind = ErrorKind::Unavailable; break;
    default: kind = r.status >= 500 ? ErrorKind::Server : ErrorKind::BadResponse;
    }
    return SiloError(kind, detail, r.status, type, retryAfter);
}

Client::Client(Transport& transport, SessionStore& store, ClientInfo info, Clock clock)
    : transport(transport), store(store), info(std::move(info)), clock(std::move(clock)) {
    if (!this->clock) this->clock = [] { return (int64_t)std::time(nullptr); };
}

std::string Client::normalizeServerUrl(const std::string& input) {
    std::string s;
    for (char c : input)
        if (!std::isspace((unsigned char)c)) s += c;
    if (s.find("://") == std::string::npos) s = "https://" + s;
    while (!s.empty() && s.back() == '/') s.pop_back();
    const std::string api = kApi;
    if (s.size() > api.size() && s.compare(s.size() - api.size(), api.size(), api) == 0)
        s.erase(s.size() - api.size());
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

std::string Client::resolve(const std::string& ref) const {
    if (ref.rfind("http://", 0) == 0 || ref.rfind("https://", 0) == 0) return ref;
    std::string base = store.get().serverUrl;
    if (ref.rfind("/api/", 0) == 0) return base + ref;
    // Plan URLs are relative to the API root (playback-api.md "Delivery").
    if (!ref.empty() && ref[0] == '/') return base + kApi + ref;
    return base + kApi + "/" + ref;
}

HttpResponse Client::send(const std::string& method, const std::string& url, const json* body, Auth auth,
    const Credentials& creds, long timeoutSeconds) {
    HttpRequest req;
    req.method = method;
    req.url = url;
    req.timeoutSeconds = timeoutSeconds;
    req.headers.emplace_back("Accept", "application/json");
    req.headers.emplace_back("X-Silo-Client", info.appName);
    if (!info.appVersion.empty()) req.headers.emplace_back("X-Silo-Client-Version", info.appVersion);
    req.headers.emplace_back("X-Silo-Device-Id", store.deviceId());
    if (!info.deviceName.empty()) req.headers.emplace_back("X-Silo-Device-Name", info.deviceName);
    if (!info.devicePlatform.empty()) req.headers.emplace_back("X-Silo-Device-Platform", info.devicePlatform);
    if (auth != Auth::None && !creds.accessToken.empty())
        req.headers.emplace_back("Authorization", "Bearer " + creds.accessToken);
    if (auth == Auth::Profile && !creds.profileId.empty()) {
        req.headers.emplace_back("X-Profile-Id", creds.profileId);
        if (!creds.profileToken.empty()) req.headers.emplace_back("X-Profile-Token", creds.profileToken);
    }
    if (body) {
        req.headers.emplace_back("Content-Type", "application/json");
        // Replace invalid UTF-8 instead of throwing: one bad byte in a device
        // string must not abort a request.
        req.body = body->dump(-1, ' ', false, json::error_handler_t::replace);
    }
    return transport.send(req);
}

void Client::refreshIfStale(const std::string& staleAccessToken) {
    std::lock_guard<std::mutex> lock(refreshMutex);
    Credentials c = store.get();
    // Another thread already refreshed while this one waited.
    if (c.accessToken != staleAccessToken && !c.accessToken.empty()) return;
    if (c.refreshToken.empty()) throw SiloError(ErrorKind::SessionExpired, "no refresh token");

    json body = {{"refresh_token", c.refreshToken}};
    HttpResponse r = send("POST", c.serverUrl + kApi + "/auth/refresh", &body, Auth::None, c, 20);
    if (r.netError == NetError::None && r.status == 200) {
        json j = json::parse(r.body, nullptr, false);
        if (!j.is_object() || !j.contains("access_token") || !j.contains("refresh_token"))
            throw SiloError(ErrorKind::BadResponse, "refresh response is missing tokens");
        // The refresh token rotates: persist before anyone uses the new access token.
        store.updateTokens(j["access_token"].get<std::string>(), clock() + j.value("expires_in", (int64_t)3600),
            j["refresh_token"].get<std::string>());
        return;
    }
    // Only an auth refusal ends the session; 503 and network errors keep tokens
    // (auth-api.md "When the server cannot check a session").
    if (r.netError == NetError::None && (r.status == 400 || r.status == 401 || r.status == 403)) {
        store.clearSession();
        throw SiloError(ErrorKind::SessionExpired, "session expired", r.status, "session_expired");
    }
    throw errorFromResponse(r);
}

void Client::throwFor(const HttpResponse& r) const { throw errorFromResponse(r); }

json Client::call(const std::string& method, const std::string& path, const json* body, Auth auth,
    long timeoutSeconds) {
    Credentials c = store.get();
    if (c.serverUrl.empty()) throw SiloError(ErrorKind::SessionExpired, "no server configured");
    const std::string url = c.serverUrl + kApi + path;

    if (auth != Auth::None) {
        if (c.refreshToken.empty() && c.accessToken.empty())
            throw SiloError(ErrorKind::SessionExpired, "not signed in");
        if (c.accessToken.empty() || c.accessExpiresAt - clock() < kRefreshMarginSeconds) {
            refreshIfStale(c.accessToken);
            c = store.get();
        }
    }

    HttpResponse r = send(method, url, body, auth, c, timeoutSeconds);
    if (auth != Auth::None && r.netError == NetError::None && r.status == 401) {
        // invalid_token, session_expired, token_refresh_required: refresh once, retry once.
        refreshIfStale(c.accessToken);
        c = store.get();
        r = send(method, url, body, auth, c, timeoutSeconds);
        if (r.netError == NetError::None && r.status == 401) {
            store.clearSession();
            throw SiloError(ErrorKind::SessionExpired, "session expired", 401, problemTypeOf(json::parse(r.body, nullptr, false)));
        }
    }
    if (logger) logger(method + " " + path.substr(0, path.find('?')) + " -> " +
                       (r.netError != NetError::None ? "network error: " + r.errorText : std::to_string(r.status)));
    if (r.netError != NetError::None || r.status < 200 || r.status >= 300) throwFor(r);
    if (r.status == 204 || r.body.empty()) return json::object();
    json j = json::parse(r.body, nullptr, false);
    if (j.is_discarded()) throw SiloError(ErrorKind::BadResponse, "response is not JSON", r.status);
    return j;
}

SystemInfo Client::systemInfo(const std::string& serverUrl) {
    Credentials c;
    HttpResponse r = send("GET", serverUrl + kApi + "/system/info", nullptr, Auth::None, c, 15);
    if (r.netError != NetError::None) throwFor(r);
    if (r.status == 404 || r.status == 410)
        throw SiloError(ErrorKind::NotSilo, "no /api/v2 at this address", r.status);
    if (r.status != 200) throwFor(r);
    json j = json::parse(r.body, nullptr, false);
    if (j.is_discarded()) throw SiloError(ErrorKind::NotSilo, "answer is not JSON", r.status);
    SystemInfo s = parseSystemInfo(j);
    if (s.apiMajor != 2)
        throw SiloError(ErrorKind::UnsupportedServer, "server API major " + std::to_string(s.apiMajor) + ", need 2");
    return s;
}

Account Client::login(const std::string& serverUrl, const std::string& username, const std::string& password) {
    systemInfo(serverUrl);
    json body = {{"username", username}, {"password", password}};
    Credentials none;
    HttpResponse r = send("POST", serverUrl + kApi + "/auth/login", &body, Auth::None, none, 30);
    if (r.netError == NetError::None && (r.status == 401 || r.status == 403 || r.status == 422)) {
        SiloError e = errorFromResponse(r);
        throw SiloError(ErrorKind::InvalidCredentials, e.what(), r.status, e.problemType);
    }
    if (r.netError != NetError::None || r.status != 200) throwFor(r);
    json j = json::parse(r.body, nullptr, false);
    if (!j.is_object() || !j.contains("access_token") || !j.contains("refresh_token") || !j.contains("user"))
        throw SiloError(ErrorKind::BadResponse, "login response is missing tokens");
    Account account = parseAccount(j["user"]);

    Credentials c;
    c.serverUrl = serverUrl;
    c.username = username;
    c.accessToken = j["access_token"].get<std::string>();
    c.accessExpiresAt = clock() + j.value("expires_in", (int64_t)3600);
    c.refreshToken = j["refresh_token"].get<std::string>();
    store.set(c);
    if (account.passwordChangeRequired) {
        try {
            logout();
        } catch (...) {
        }
        throw SiloError(ErrorKind::PasswordChangeRequired, describe(ErrorKind::PasswordChangeRequired));
    }
    return account;
}

void Client::logout() {
    try {
        call("POST", "/auth/logout", nullptr, Auth::Account, 10);
    } catch (...) {
        // Signing out locally must work offline.
    }
    store.clearSession();
}

Account Client::me() { return parseAccount(call("GET", "/account/me", nullptr, Auth::Account)); }

std::vector<Profile> Client::profiles() { return parseProfiles(call("GET", "/profiles", nullptr, Auth::Account)); }

std::string Client::verifyPin(const std::string& profileId, const std::string& pin) {
    json body = {{"pin", pin}};
    json j = call("POST", "/profiles/" + urlEncode(profileId) + "/verify-pin", &body, Auth::Account);
    if (!j.value("valid", false)) throw SiloError(ErrorKind::ProfileLocked, "Incorrect PIN.");
    return j.value("profile_token", "");
}

std::vector<Library> Client::libraries() {
    return parseLibraries(call("GET", "/user/libraries", nullptr, Auth::Profile));
}

Page Client::browse(const std::string& libraryId, const std::string& cursor, int limit, int posterWidth) {
    std::string q = "/catalog?library_id=" + urlEncode(libraryId) + "&limit=" + std::to_string(limit) +
                    "&poster_width=" + std::to_string(posterWidth) + "&sort=title&skip_total=true";
    if (!cursor.empty()) q += "&cursor=" + urlEncode(cursor);
    return parsePage(call("GET", q, nullptr, Auth::Profile));
}

ItemDetail Client::item(const std::string& contentId, int posterWidth, int backdropWidth) {
    return parseItemDetail(call("GET",
        "/catalog/items/" + urlEncode(contentId) + "?poster_width=" + std::to_string(posterWidth) +
            "&backdrop_width=" + std::to_string(backdropWidth),
        nullptr, Auth::Profile));
}

std::vector<Season> Client::seasons(const std::string& seriesId, int posterWidth) {
    return parseSeasons(call("GET",
        "/catalog/series/" + urlEncode(seriesId) + "/seasons?poster_width=" + std::to_string(posterWidth), nullptr,
        Auth::Profile));
}

Page Client::episodes(const std::string& seriesId, int seasonNumber, int stillWidth) {
    return parsePage(call("GET",
        "/catalog/series/" + urlEncode(seriesId) + "/seasons/" + std::to_string(seasonNumber) +
            "/episodes?still_width=" + std::to_string(stillWidth) + "&poster_width=" + std::to_string(stillWidth),
        nullptr, Auth::Profile));
}

WatchDetail Client::watch(const std::string& contentId) {
    return parseWatchDetail(call("GET", "/watch/" + urlEncode(contentId), nullptr, Auth::Profile));
}

PlaybackCapabilities Client::playbackCapabilities() {
    return parsePlaybackCapabilities(call("GET", "/playback/capabilities", nullptr, Auth::Profile));
}

json Client::startPlayback(const json& body) { return call("POST", "/playback/start", &body, Auth::Profile, 60); }

json Client::replanPlayback(const std::string& sessionId, const json& body) {
    return call("POST", "/playback/" + urlEncode(sessionId) + "/replan", &body, Auth::Profile, 60);
}

json Client::playbackProgress(const std::string& sessionId, const json& body) {
    return call("POST", "/playback/" + urlEncode(sessionId) + "/progress", &body, Auth::Profile, 10);
}

json Client::stopPlayback(const std::string& sessionId, const json& body) {
    return call("DELETE", "/playback/" + urlEncode(sessionId), &body, Auth::Profile, 15);
}

void Client::routeEvent(const json& body) {
    try {
        call("POST", "/playback/route-events", &body, Auth::Profile, 10);
    } catch (const SiloError&) {
        // Diagnostics only; a 429 or 403 means drop (playback-protocol-v3.md 2.4).
    }
}

}  // namespace silo
