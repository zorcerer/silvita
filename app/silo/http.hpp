// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace silo {

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    long timeoutSeconds = 20;
    /// API calls never follow redirects, so credentials cannot leak to another
    /// origin (api-contract.md "Discovery"). Image downloads may.
    bool followRedirects = false;
    /// Abort responses larger than this (0 = no limit).
    size_t maxBytes = 0;
};

enum class NetError {
    None,
    Network,  // DNS, connect, reset
    Tls,      // certificate not trusted, handshake failed
    Timeout,
};

struct HttpResponse {
    long status = 0;
    std::string body;
    std::map<std::string, std::string> headers;  // names lower-cased
    NetError netError = NetError::None;
    std::string errorText;

    std::string header(const std::string& lowerName) const {
        auto it = headers.find(lowerName);
        return it == headers.end() ? std::string() : it->second;
    }
};

/// Sends one HTTP request. Implementations must be safe to call from several
/// threads at once.
class Transport {
public:
    virtual ~Transport() = default;
    virtual HttpResponse send(const HttpRequest& request) = 0;
};

}  // namespace silo
