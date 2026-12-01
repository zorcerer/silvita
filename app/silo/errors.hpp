// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <stdexcept>
#include <string>

namespace silo {

/// What the UI should do about a failure. Mapped from transport errors and
/// RFC 9457 problem documents (API_NOTES.md section 1).
enum class ErrorKind {
    Network,                 // no network, DNS, connection refused
    Tls,                     // certificate not trusted
    Timeout,
    NotSilo,                 // URL does not answer /api/v2/system/info like a Silo v2 server
    UnsupportedServer,       // Silo, but no playback protocol v3 or api_major != 2
    InvalidCredentials,      // login refused
    SessionExpired,          // refresh refused: sign in again
    PasswordChangeRequired,  // temporary password, change it on the web
    ProfileLocked,           // PIN proof missing or wrong
    RateLimited,             // 429, see retryAfterSeconds
    Forbidden,
    NotFound,
    SessionGone,             // playback 404: session ended, may start a new attempt
    SessionEnded,            // playback 410: ended by admin or paused timeout, leave the player
    Conflict,
    Validation,
    Unavailable,             // 503, keep tokens and retry later
    Server,                  // other 5xx
    BadResponse,             // body was not what the contract says
};

class SiloError : public std::runtime_error {
public:
    SiloError(ErrorKind kind, std::string message, long status = 0, std::string problemType = "",
        int retryAfterSeconds = 0)
        : std::runtime_error(std::move(message)),
          kind(kind),
          status(status),
          problemType(std::move(problemType)),
          retryAfterSeconds(retryAfterSeconds) {}

    ErrorKind kind;
    long status;
    /// Last path segment of the problem `type`, e.g. "session_expired".
    std::string problemType;
    int retryAfterSeconds;
};

/// Short English message for the UI.
const char* describe(ErrorKind kind);

}  // namespace silo
