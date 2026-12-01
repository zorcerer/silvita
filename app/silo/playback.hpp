// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
//
// Playback protocol v3 bookkeeping: capability payload, start, sequenced
// progress, stop, replan. No player code here; the player activity drives it.
// Spec: docs/architecture/playback-protocol-v3.md and docs/playback-api.md in
// silo-server; payload: docs/CAPABILITY_PROFILE.md.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "silo/client.hpp"

namespace silo {

struct DeviceProfile {
    std::string appVersion;
    std::string osVersion;
    std::string model;  // PCH-1000, PCH-2000, VTE-1000
    bool pstv = false;
};

/// client_capabilities for start and replan (CAPABILITY_PROFILE.md).
nlohmann::json buildClientCapabilities();
/// client_playback_context for start and replan.
nlohmann::json buildPlaybackContext(const DeviceProfile& device);
/// client_features for start and replan.
nlohmann::json buildClientFeatures();

struct TrackRef {
    std::string id;
    int index = -1;
    bool valid() const { return !id.empty(); }
};

struct SubtitleOption {
    int combinedIndex = -1;
    std::string trackId;
    std::string label;
    std::string language;
    std::string url;  // resolved, empty when it plays through burn-in or an HLS rendition
    bool forced = false;
    bool unplayable = false;
};

struct QualityOption {
    std::string label;
    std::string displayName;
    int height = 0;
};

/// The parts of a v3 playback plan the player needs.
struct Plan {
    std::string sessionId;
    std::string planId;
    std::string planAttemptKey;
    std::string planAttemptId;  // client-minted per loaded plan
    std::string delivery;       // original_http, server_remux_hls, server_transcode_hls, ...
    std::string streamUrl;      // absolute
    std::string streamProtocol;
    std::string streamContainer;
    double playerStartSeconds = 0;
    double timelineOffsetSeconds = 0;
    bool canSeekAnywhere = true;
    std::string seekRestoration;  // player_position or source_position
    double durationSeconds = 0;   // source.duration_seconds, 0 when unknown
    TrackRef audio;
    TrackRef subtitle;
    std::string subtitleMode;
    std::string subtitleArtifactUrl;  // resolved sidecar for the selected subtitle
    std::vector<SubtitleOption> subtitles;
    std::vector<QualityOption> qualities;
    std::string activeQuality;
    std::vector<std::string> warnings;
    nlohmann::json raw;  // full playback_plan, for diagnostics
};

struct Decision {
    bool playable = false;
    Plan plan;
    std::string terminalReason;
    std::string terminalMessage;
    bool terminalRetryable = false;
};

/// Parses a DecisionResponseV3; `client` resolves relative URLs.
Decision parseDecision(const nlohmann::json& j, const Client& client);

/// One user-initiated playback (one playback_attempt_id). Not thread-safe:
/// call it from one worker thread at a time.
class PlaybackSession {
public:
    PlaybackSession(Client& client, DeviceProfile device);

    /// POST /playback/start. `startPosition` empty = resume from the profile's
    /// saved point; audio/subtitle empty = profile preference.
    Decision start(const std::string& fileId, std::optional<double> startPosition = std::nullopt,
        std::optional<int> audioIndex = std::nullopt, std::optional<int> subtitleIndex = std::nullopt);

    enum class ProgressResult { Ok, SessionGone, SessionEnded, Error };
    /// POST /playback/{id}/progress. `playerPosition` is the player clock; the
    /// source position (player + timeline offset) is what gets sent.
    ProgressResult progress(double playerPosition, bool paused);

    /// DELETE /playback/{id} with a final sample. Safe to call twice.
    void stop(double playerPosition, bool paused);

    /// The current plan failed on the device.
    Decision replanFailure(const std::string& classification, double playerPosition, const std::string& message = "");
    /// Server-anchored timeline seek (can_seek_anywhere false). `sourcePosition` in source seconds.
    Decision replanSeek(double sourcePosition);
    /// User picked tracks. subtitle < 0 = off.
    Decision replanTracks(int audioIndex, const TrackRef& audio, int subtitleCombinedIndex,
        const std::string& subtitleTrackId, double playerPosition);
    /// User picked a quality rung (or "auto").
    Decision replanQuality(const std::string& label, double playerPosition);

    /// Reports a route event; never throws.
    void event(const std::string& name, const std::string& classification = "");

    bool active() const { return started && !stopped; }
    const Plan& plan() const { return current; }
    const std::string& attemptId() const { return playbackAttemptId; }
    double sourcePosition(double playerPosition) const { return playerPosition + current.timelineOffsetSeconds; }

private:
    nlohmann::json replanBase(const std::string& operation, double sourcePosition);
    Decision doReplan(nlohmann::json body);
    void adopt(const Decision& d);

    Client& client;
    DeviceProfile device;
    std::string installationId;
    std::string playbackAttemptId;
    std::string stopId;
    std::string qualityPreference = "auto";
    Plan current;
    std::vector<std::string> attemptedKeys;
    int attemptCount = 0;
    int64_t sequence = 0;
    bool started = false;
    bool stopped = false;
};

}  // namespace silo
