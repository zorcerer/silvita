// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "silo/playback.hpp"

#include <algorithm>
#include <cmath>

namespace silo {

using json = nlohmann::json;

namespace {

json sdrHdr() {
    return {{"hdr10", false}, {"hdr10_plus", false}, {"hlg", false}, {"dolby_vision_profiles", json::array()}};
}

json textSidecarOnly() {
    return {{"embedded_text", false}, {"sidecar_text", true}, {"ass_styling", false}, {"embedded_bitmap", false},
        {"sidecar_bitmap", false}, {"font_attachments", false}};
}

json delivery(json containers, json features) {
    return {{"enabled", true}, {"supported_on_device", true}, {"containers", std::move(containers)},
        {"video_codecs", {"h264"}}, {"audio_decode_codecs", {"aac", "mp3"}}, {"audio_passthrough_codecs", json::array()},
        {"max_channels", 2}, {"subtitles", textSidecarOnly()}, {"features", std::move(features)},
        {"auth_header_refresh", false}, {"validated_claims", json::array()}, {"transformations", json::array()}};
}

std::string str(const json& j, const char* key) {
    auto it = j.find(key);
    return (it != j.end() && it->is_string()) ? it->get<std::string>() : std::string();
}

double dbl(const json& j, const char* key, double fallback = 0) {
    auto it = j.find(key);
    return (it != j.end() && it->is_number()) ? it->get<double>() : fallback;
}

TrackRef track(const json& j) {
    TrackRef t;
    if (!j.is_object()) return t;
    t.id = str(j, "id");
    auto it = j.find("index");
    if (it != j.end() && it->is_number_integer()) t.index = it->get<int>();
    return t;
}

json trackJson(const TrackRef& t) {
    json j = {{"id", t.id}};
    if (t.index >= 0) j["index"] = t.index;
    return j;
}

// Seconds to milliseconds precision; the server stores doubles.
double clampPosition(double s) {
    if (!std::isfinite(s) || s < 0) return 0;
    return std::round(s * 1000.0) / 1000.0;
}

}  // namespace

// 480p ceiling: on a PS Vita, 720p H.264 decoded unevenly and dropped frames
// (hardware test, 2026-12-01); the screen is 960x544. The server maps "480p"
// to 854x480 (silo-server capabilities_v3.go dimensionsFromResolutionV3).
json buildClientCapabilities() {
    return {
        {"video_evidence", "exact"},
        {"audio_evidence", "declared"},
        {"codecs_video", {"h264"}},
        {"codecs_video_hardware", {"h264"}},
        {"codecs_audio", {"aac", "mp3"}},
        {"containers", {"mp4", "m4v", "mov", "mpegts"}},
        {"max_resolution", "480p"},
        {"hdr", false},
        {"hdr_details", sdrHdr()},
        {"video_decode",
            {{
                {"codec", "h264"},
                {"decoder_name", "sceAvcdec"},
                {"profiles", {"baseline", "main", "high"}},
                {"levels", {41}},
                {"bit_depths", {8}},
                {"max_width", 854},
                {"max_height", 480},
                {"max_frame_rate", 30},
                {"max_bitrate_kbps", 4000},
                {"hardware", true},
            }}},
    };
}

json buildPlaybackContext(const DeviceProfile& d) {
    return {
        {"protocol_version", 3},
        {"form_factor", d.pstv ? "tv" : "handheld"},
        {"app_version", d.appVersion.empty() ? "0" : d.appVersion},
        {"device",
            {{"platform", "psvita"}, {"os_version", d.osVersion}, {"manufacturer", "Sony"}, {"model", d.model},
                {"platform_details", {{"pstv", d.pstv ? "true" : "false"}}}}},
        {"output",
            {{"output_context_id", d.pstv ? "hdmi" : "lcd"}, {"hdr_details", sdrHdr()},
                {"display", {{"hdr_evidence", "exact"}, {"hdr_types", sdrHdr()}}}}},
        {"deliveries",
            {{"original_http", delivery({"mp4", "m4v", "mov"}, json::array())},
                // For the hls class, containers names the stream type ("hls"), not the
        // segment format (server plan_v3.go containerHLSV3; Android sends the
        // same pair). hls_copy_mpegts_v1 picks MPEG-TS segments for remuxes.
        {"hls", delivery({"m3u8", "hls"}, {"hls_copy_mpegts_v1"})}}},
    };
}

json buildClientFeatures() {
    return {"playback_plan_v3", "seek_reanchor_v1", "paused_timeout_v1", "subrip_sidecar_v1"};
}

Decision parseDecision(const json& j, const Client& client) {
    Decision d;
    if (!j.is_object()) throw SiloError(ErrorKind::BadResponse, "playback decision is not an object");
    const std::string outcome = str(j, "outcome");
    if (outcome != "playable") {
        auto t = j.find("terminal");
        if (t != j.end() && t->is_object()) {
            d.terminalReason = str(*t, "reason");
            d.terminalMessage = str(*t, "message");
            d.terminalRetryable = t->value("retryable", false);
        } else {
            d.terminalReason = outcome.empty() ? "unknown" : outcome;
        }
        return d;
    }
    auto pit = j.find("playback_plan");
    if (pit == j.end() || !pit->is_object()) throw SiloError(ErrorKind::BadResponse, "playable decision has no plan");
    const json& p = *pit;
    Plan& plan = d.plan;
    plan.raw = p;
    plan.sessionId = str(j, "session_id");
    if (plan.sessionId.empty()) plan.sessionId = str(p, "session_id");
    plan.planId = str(p, "plan_id");
    plan.planAttemptKey = str(p, "plan_attempt_key");
    plan.planAttemptId = uuid4();
    plan.delivery = str(p, "delivery");
    if (p.contains("stream") && p["stream"].is_object()) {
        const json& s = p["stream"];
        plan.streamUrl = client.resolve(str(s, "url"));
        plan.streamProtocol = str(s, "protocol");
        plan.streamContainer = str(s, "container");
    }
    if (plan.sessionId.empty() || plan.planId.empty() || plan.streamUrl.empty())
        throw SiloError(ErrorKind::BadResponse, "playable plan is missing session, plan id or stream url");
    if (p.contains("timeline") && p["timeline"].is_object()) {
        const json& t = p["timeline"];
        plan.playerStartSeconds = dbl(t, "player_start_seconds");
        plan.timelineOffsetSeconds = dbl(t, "timeline_offset_seconds");
        plan.canSeekAnywhere = t.value("can_seek_anywhere", true);
        plan.seekRestoration = str(t, "seek_restoration");
    }
    if (p.contains("source") && p["source"].is_object()) plan.durationSeconds = dbl(p["source"], "duration_seconds");
    if (p.contains("selected_tracks") && p["selected_tracks"].is_object()) {
        plan.audio = track(p["selected_tracks"].value("audio", json()));
        plan.subtitle = track(p["selected_tracks"].value("subtitle", json()));
    }
    if (p.contains("subtitle") && p["subtitle"].is_object()) {
        const json& s = p["subtitle"];
        plan.subtitleMode = str(s, "mode");
        if (s.contains("artifact") && s["artifact"].is_object())
            plan.subtitleArtifactUrl = client.resolve(str(s["artifact"], "url"));
        if (s.contains("inventory") && s["inventory"].is_array()) {
            for (const auto& e : s["inventory"]) {
                SubtitleOption o;
                o.combinedIndex = e.value("combined_index", -1);
                o.trackId = str(e, "track_id");
                o.label = str(e, "label");
                o.language = str(e, "language");
                std::string url = str(e, "url");
                if (!url.empty()) o.url = client.resolve(url);
                o.forced = e.value("forced", false);
                o.unplayable = e.value("unplayable", false);
                plan.subtitles.push_back(std::move(o));
            }
        }
    }
    if (p.contains("available_qualities") && p["available_qualities"].is_array()) {
        for (const auto& q : p["available_qualities"]) {
            QualityOption o;
            o.label = str(q, "label");
            o.displayName = str(q, "display_name");
            o.height = q.value("height", 0);
            if (!o.label.empty()) plan.qualities.push_back(std::move(o));
        }
    }
    plan.activeQuality = str(p, "active_quality");
    if (p.contains("degradation_warnings") && p["degradation_warnings"].is_array())
        for (const auto& w : p["degradation_warnings"]) plan.warnings.push_back(str(w, "code"));
    d.playable = true;
    return d;
}

PlaybackSession::PlaybackSession(Client& client, DeviceProfile device) : client(client), device(std::move(device)) {}

void PlaybackSession::adopt(const Decision& d) {
    if (!d.playable) return;
    current = d.plan;
    started = true;
}

Decision PlaybackSession::start(const std::string& fileId, std::optional<double> startPosition,
    std::optional<int> audioIndex, std::optional<int> subtitleIndex) {
    PlaybackCapabilities caps = client.playbackCapabilities();
    if (!caps.supportsV3())
        throw SiloError(ErrorKind::UnsupportedServer, "server does not offer playback protocol v3");
    installationId = caps.installationId;
    playbackAttemptId = uuid4();
    stopId = uuid4();
    attemptedKeys.clear();
    attemptCount = 0;
    sequence = 0;
    stopped = false;

    json body = {
        {"protocol_version", 3},
        {"installation_id", installationId},
        {"file_id", fileId},
        {"profile_id", client.session().get().profileId},
        {"playback_attempt_id", playbackAttemptId},
        {"quality_preference", qualityPreference},
        {"subtitle_fidelity_preference", "compatible"},
        {"client_features", buildClientFeatures()},
        {"client_capabilities", buildClientCapabilities()},
        {"client_playback_context", buildPlaybackContext(device)},
    };
    if (startPosition) body["start_position"] = clampPosition(*startPosition);
    if (audioIndex && *audioIndex >= 0) body["audio_track_index"] = *audioIndex;
    if (subtitleIndex && *subtitleIndex >= 0) body["subtitle_track_index"] = *subtitleIndex;

    // A lost response is retried with the identical body: start is idempotent
    // on playback_attempt_id + body digest (playback-api.md "Start").
    json resp;
    for (int tryNo = 0;; ++tryNo) {
        try {
            resp = client.startPlayback(body);
            break;
        } catch (const SiloError& e) {
            bool transient = e.kind == ErrorKind::Network || e.kind == ErrorKind::Timeout ||
                             e.kind == ErrorKind::Unavailable;
            if (!transient || tryNo >= 2) throw;
        }
    }
    Decision d = parseDecision(resp, client);
    if (d.playable) {
        adopt(d);
    } else {
        json ev = {{"protocol_version", 3}, {"installation_id", installationId}, {"event_id", uuid4()},
            {"playback_attempt_id", playbackAttemptId}, {"event", "terminal"},
            {"output_context_id", device.pstv ? "hdmi" : "lcd"},
            {"diagnostics", json::object()}};  // required by the v2 envelope
        client.routeEvent(ev);
    }
    return d;
}

PlaybackSession::ProgressResult PlaybackSession::progress(double playerPosition, bool paused) {
    if (!active()) return ProgressResult::Error;
    json body = {{"installation_id", installationId}, {"sequence", ++sequence},
        {"position", clampPosition(sourcePosition(playerPosition))}, {"is_paused", paused}};
    try {
        client.playbackProgress(current.sessionId, body);
        return ProgressResult::Ok;
    } catch (const SiloError& e) {
        if (e.kind == ErrorKind::NotFound) return ProgressResult::SessionGone;
        if (e.kind == ErrorKind::SessionEnded) return ProgressResult::SessionEnded;
        return ProgressResult::Error;
    }
}

void PlaybackSession::stop(double playerPosition, bool paused) {
    if (!started || stopped) return;
    stopped = true;
    json body = {{"installation_id", installationId}, {"stop_id", stopId}, {"sequence", ++sequence},
        {"position", clampPosition(sourcePosition(playerPosition))}, {"is_paused", paused}};
    // Same body on every retry (playback-api.md "Progress and stop").
    for (int tryNo = 0; tryNo < 3; ++tryNo) {
        try {
            client.stopPlayback(current.sessionId, body);
            return;
        } catch (const SiloError& e) {
            if (e.kind != ErrorKind::Network && e.kind != ErrorKind::Timeout && e.kind != ErrorKind::Unavailable)
                return;  // 404/410: the server already ended it
        }
    }
}

json PlaybackSession::replanBase(const std::string& operation, double sourcePosition) {
    json body = {
        {"protocol_version", 3},
        {"installation_id", installationId},
        {"operation", operation},
        {"playback_attempt_id", playbackAttemptId},
        {"replan_request_id", uuid4()},
        {"failed_plan_id", current.planId},
        {"plan_attempt_id", current.planAttemptId},
        {"plan_attempt_key", current.planAttemptKey},
        {"attempt_count", std::max(1, std::min(8, attemptCount))},
        {"quality_preference", qualityPreference},
        {"position_seconds", clampPosition(sourcePosition)},
        {"client_features", buildClientFeatures()},
        {"client_capabilities", buildClientCapabilities()},
        {"client_playback_context", buildPlaybackContext(device)},
    };
    // The v2 envelope requires both on every replan (OpenAPI replanPlayback).
    body["attempted_plan_keys"] = attemptedKeys;
    json selected = json::object();
    if (current.audio.valid()) selected["audio"] = trackJson(current.audio);
    if (current.subtitle.valid()) selected["subtitle"] = trackJson(current.subtitle);
    body["selected_tracks"] = selected;
    return body;
}

Decision PlaybackSession::doReplan(json body) {
    json resp;
    for (int tryNo = 0;; ++tryNo) {
        try {
            resp = client.replanPlayback(current.sessionId, body);
            break;
        } catch (const SiloError& e) {
            // 503 while queued: nothing was read or written, retry unchanged (2.3).
            bool transient = e.kind == ErrorKind::Network || e.kind == ErrorKind::Timeout ||
                             e.kind == ErrorKind::Unavailable;
            if (!transient || tryNo >= 2) throw;
        }
    }
    Decision d = parseDecision(resp, client);
    adopt(d);
    return d;
}

Decision PlaybackSession::replanFailure(const std::string& classification, double playerPosition,
    const std::string& message) {
    if (!current.planAttemptKey.empty() &&
        std::find(attemptedKeys.begin(), attemptedKeys.end(), current.planAttemptKey) == attemptedKeys.end())
        attemptedKeys.push_back(current.planAttemptKey);
    if (attemptedKeys.size() > 16) attemptedKeys.erase(attemptedKeys.begin(), attemptedKeys.end() - 16);
    ++attemptCount;
    if (attemptCount > 8) {
        Decision d;
        d.terminalReason = "client_retry_limit";
        d.terminalMessage = "Playback failed on every route the server offered.";
        return d;
    }
    event("plan_failed", classification);
    json body = replanBase("failure_recovery", sourcePosition(playerPosition));
    json failure = {{"classification", classification.substr(0, 64)}};
    if (!message.empty()) failure["message"] = message.substr(0, 512);
    body["failure"] = failure;
    return doReplan(std::move(body));
}

Decision PlaybackSession::replanSeek(double sourcePos) {
    if (attemptCount < 1) attemptCount = 1;
    return doReplan(replanBase("seek_reanchor", sourcePos));
}

Decision PlaybackSession::replanTracks(int audioIndex, const TrackRef& audio, int subtitleCombinedIndex,
    const std::string& subtitleTrackId, double playerPosition) {
    if (attemptCount < 1) attemptCount = 1;
    json body = replanBase("track_change", sourcePosition(playerPosition));
    json selected = json::object();
    if (audio.valid()) {
        TrackRef a = audio;
        if (audioIndex >= 0) a.index = audioIndex;
        selected["audio"] = trackJson(a);
    }
    // Omitting the subtitle in a track_change means "subtitles off" (6).
    if (subtitleCombinedIndex >= 0 && !subtitleTrackId.empty())
        selected["subtitle"] = {{"id", subtitleTrackId}, {"index", subtitleCombinedIndex}};
    body["selected_tracks"] = selected;
    return doReplan(std::move(body));
}

Decision PlaybackSession::replanQuality(const std::string& label, double playerPosition) {
    if (attemptCount < 1) attemptCount = 1;
    qualityPreference = label.empty() ? "auto" : label;
    return doReplan(replanBase("quality_change", sourcePosition(playerPosition)));
}

void PlaybackSession::event(const std::string& name, const std::string& classification) {
    if (playbackAttemptId.empty()) return;
    json ev = {{"protocol_version", 3}, {"installation_id", installationId}, {"event_id", uuid4()},
        {"playback_attempt_id", playbackAttemptId}, {"event", name},
        {"output_context_id", device.pstv ? "hdmi" : "lcd"}, {"diagnostics", json::object()}};
    if (!current.sessionId.empty()) {
        ev["session_id"] = current.sessionId;
        ev["plan_id"] = current.planId;
        ev["plan_attempt_id"] = current.planAttemptId;
        ev["plan_attempt_key"] = current.planAttemptKey;
    }
    if (!classification.empty()) ev["failure_classification"] = classification.substr(0, 64);
    client.routeEvent(ev);
}

}  // namespace silo
