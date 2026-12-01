// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <string>

namespace applog {

/// Replaces the values of credential query parameters (st, token, dl,
/// api_key) and bearer tokens with "REDACTED", so logs can be shared.
inline std::string redact(const std::string& text) {
    static const char* keys[] = {"st=", "token=", "dl=", "api_key=", "Bearer "};
    std::string out = text;
    for (const char* key : keys) {
        const std::string k = key;
        size_t pos = 0;
        while ((pos = out.find(k, pos)) != std::string::npos) {
            // Query keys must start a parameter; "Bearer " can appear anywhere.
            bool boundary = k == "Bearer " || pos == 0 || out[pos - 1] == '?' || out[pos - 1] == '&' ||
                            out[pos - 1] == ' ' || out[pos - 1] == '\'' || out[pos - 1] == '"';
            size_t start = pos + k.size();
            if (!boundary) {
                pos = start;
                continue;
            }
            size_t end = start;
            while (end < out.size() && out[end] != '&' && out[end] != ' ' && out[end] != '\'' &&
                   out[end] != '"' && out[end] != '\n' && out[end] != ',')
                ++end;
            out.replace(start, end - start, "REDACTED");
            pos = start + 8;
        }
    }
    return out;
}

}  // namespace applog
