// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>

namespace silo {

/// What survives an app restart. Never holds the password.
struct Credentials {
    std::string serverUrl;  // normalized, no trailing slash
    std::string username;
    std::string accessToken;
    int64_t accessExpiresAt = 0;  // unix seconds
    std::string refreshToken;
    std::string profileId;
    std::string profileName;
    std::string profileToken;  // X-Profile-Token for a PIN profile, may be empty
};

/// Thread-safe holder of the credentials, persisted as JSON at `path`
/// (ux0:data/Silvita/session.json on the Vita). Writes go to a temp file and
/// are renamed so a crash never leaves half a file.
class SessionStore {
public:
    explicit SessionStore(std::string path);

    bool load();
    Credentials get() const;
    void set(const Credentials& c);
    void updateTokens(const std::string& access, int64_t expiresAt, const std::string& refresh);
    void setProfile(const std::string& id, const std::string& name, const std::string& token);
    /// Sign out: drops tokens and profile, keeps server URL and username.
    void clearSession();
    bool hasSession() const;

    /// Stable per-install device id (X-Silo-Device-Id), kept in a separate file.
    std::string deviceId();

private:
    void saveLocked() const;

    std::string path;
    mutable std::mutex mutex;
    Credentials creds;
    std::string cachedDeviceId;
};

/// Random RFC 4122 version 4 UUID.
std::string uuid4();

}  // namespace silo
