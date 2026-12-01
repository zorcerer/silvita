// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <string>

#include "silo/http.hpp"

namespace silo {

/// libcurl transport with one easy handle per thread (connection reuse).
class CurlTransport : public Transport {
public:
    /// `caFile`: PEM bundle used instead of the Vita's outdated system store
    /// (docs/PLATFORM_NOTES.md "Networking and TLS").
    CurlTransport(std::string caFile, std::string userAgent);
    ~CurlTransport() override;

    HttpResponse send(const HttpRequest& request) override;

    static void globalInit();

private:
    std::string caFile;
    std::string userAgent;
};

}  // namespace silo
