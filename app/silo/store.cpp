// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "silo/store.hpp"

#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>

#include <nlohmann/json.hpp>

namespace silo {

std::string uuid4() {
    static std::mutex m;
    static std::mt19937_64 rng{std::random_device{}() ^ (uint64_t)time(nullptr)};
    uint64_t a, b;
    {
        std::lock_guard<std::mutex> lock(m);
        a = rng();
        b = rng();
    }
    a = (a & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;  // version 4
    b = (b & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;  // variant 10
    char out[37];
    snprintf(out, sizeof(out), "%08x-%04x-%04x-%04x-%012llx", (unsigned)(a >> 32), (unsigned)((a >> 16) & 0xFFFF),
        (unsigned)(a & 0xFFFF), (unsigned)(b >> 48), (unsigned long long)(b & 0xFFFFFFFFFFFFULL));
    return out;
}

static bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

static bool writeFileAtomic(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << data;
        if (!f.good()) return false;
    }
    // The Vita's rename does not replace an existing file.
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

SessionStore::SessionStore(std::string path) : path(std::move(path)) {}

bool SessionStore::load() {
    std::string text;
    if (!readFile(path, text)) return false;
    auto j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;
    std::lock_guard<std::mutex> lock(mutex);
    creds.serverUrl = j.value("server_url", "");
    creds.username = j.value("username", "");
    creds.accessToken = j.value("access_token", "");
    creds.accessExpiresAt = j.value("access_expires_at", (int64_t)0);
    creds.refreshToken = j.value("refresh_token", "");
    creds.profileId = j.value("profile_id", "");
    creds.profileName = j.value("profile_name", "");
    creds.profileToken = j.value("profile_token", "");
    return true;
}

void SessionStore::saveLocked() const {
    nlohmann::json j = {
        {"server_url", creds.serverUrl},
        {"username", creds.username},
        {"access_token", creds.accessToken},
        {"access_expires_at", creds.accessExpiresAt},
        {"refresh_token", creds.refreshToken},
        {"profile_id", creds.profileId},
        {"profile_name", creds.profileName},
        {"profile_token", creds.profileToken},
    };
    writeFileAtomic(path, j.dump(2));
}

Credentials SessionStore::get() const {
    std::lock_guard<std::mutex> lock(mutex);
    return creds;
}

void SessionStore::set(const Credentials& c) {
    std::lock_guard<std::mutex> lock(mutex);
    creds = c;
    saveLocked();
}

void SessionStore::updateTokens(const std::string& access, int64_t expiresAt, const std::string& refresh) {
    std::lock_guard<std::mutex> lock(mutex);
    creds.accessToken = access;
    creds.accessExpiresAt = expiresAt;
    creds.refreshToken = refresh;
    saveLocked();
}

void SessionStore::setProfile(const std::string& id, const std::string& name, const std::string& token) {
    std::lock_guard<std::mutex> lock(mutex);
    creds.profileId = id;
    creds.profileName = name;
    creds.profileToken = token;
    saveLocked();
}

void SessionStore::clearSession() {
    std::lock_guard<std::mutex> lock(mutex);
    creds.accessToken.clear();
    creds.accessExpiresAt = 0;
    creds.refreshToken.clear();
    creds.profileId.clear();
    creds.profileName.clear();
    creds.profileToken.clear();
    saveLocked();
}

bool SessionStore::hasSession() const {
    std::lock_guard<std::mutex> lock(mutex);
    return !creds.serverUrl.empty() && !creds.refreshToken.empty();
}

std::string SessionStore::deviceId() {
    std::lock_guard<std::mutex> lock(mutex);
    if (!cachedDeviceId.empty()) return cachedDeviceId;
    const std::string idPath = path + ".device";
    std::string text;
    if (readFile(idPath, text) && text.size() == 36) {
        cachedDeviceId = text;
    } else {
        cachedDeviceId = uuid4();
        writeFileAtomic(idPath, cachedDeviceId);
    }
    return cachedDeviceId;
}

}  // namespace silo
