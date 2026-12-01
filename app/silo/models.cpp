// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "silo/models.hpp"

#include <algorithm>

#include "silo/errors.hpp"

namespace silo {

using json = nlohmann::json;

namespace {

std::string str(const json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return {};
    return it->get<std::string>();
}

std::string requireStr(const json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_string())
        throw SiloError(ErrorKind::BadResponse, std::string("server response is missing ") + key);
    return it->get<std::string>();
}

template <typename T>
T num(const json& j, const char* key, T fallback) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return fallback;
    return it->get<T>();
}

bool flag(const json& j, const char* key, bool fallback = false) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_boolean()) return fallback;
    return it->get<bool>();
}

const json& items(const json& j) {
    static const json empty = json::array();
    auto it = j.find("items");
    if (it == j.end() || !it->is_array()) return empty;
    return *it;
}

}  // namespace

bool PlaybackCapabilities::hasFeature(const std::string& f) const {
    return std::find(features.begin(), features.end(), f) != features.end();
}

bool PlaybackCapabilities::supportsV3() const {
    return allowed && std::find(protocolVersions.begin(), protocolVersions.end(), 3) != protocolVersions.end();
}

SystemInfo parseSystemInfo(const json& j) {
    if (!j.is_object() || !j.contains("api_major"))
        throw SiloError(ErrorKind::NotSilo, "not a Silo server (no api_major in /api/v2/system/info)");
    SystemInfo s;
    s.apiMajor = num(j, "api_major", 0);
    s.serverVersion = str(j, "server_version");
    s.requestOrigin = str(j, "request_origin");
    return s;
}

Account parseAccount(const json& j) {
    Account a;
    a.id = requireStr(j, "id");
    a.username = str(j, "username");
    a.role = str(j, "role");
    a.passwordChangeRequired = flag(j, "password_change_required");
    return a;
}

std::vector<Profile> parseProfiles(const json& j) {
    std::vector<Profile> out;
    for (const auto& p : items(j)) {
        Profile r;
        r.id = requireStr(p, "id");
        r.name = str(p, "name");
        r.hasPin = flag(p, "has_pin");
        r.isPrimary = flag(p, "is_primary");
        r.isChild = flag(p, "is_child");
        r.avatarUrl = str(p, "avatar_url");
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<Library> parseLibraries(const json& j) {
    std::vector<std::pair<long, Library>> sorted;
    for (const auto& l : items(j)) {
        Library r;
        r.id = requireStr(l, "id");
        r.name = str(l, "name");
        r.type = str(l, "type");
        r.posterUrl = str(l, "poster_url");
        sorted.emplace_back(num(l, "sort_order", 0L), std::move(r));
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<Library> out;
    for (auto& s : sorted) out.push_back(std::move(s.second));
    return out;
}

CatalogItem parseCatalogItem(const json& j) {
    CatalogItem c;
    c.contentId = requireStr(j, "content_id");
    c.type = str(j, "type");
    c.title = str(j, "title");
    c.year = num(j, "year", 0);
    c.posterUrl = str(j, "poster_url");
    c.playContentId = str(j, "play_content_id");
    c.seriesId = str(j, "series_id");
    c.seriesTitle = str(j, "series_title");
    c.seasonNumber = num(j, "season_number", -1);
    c.episodeNumber = num(j, "episode_number", -1);
    c.positionSeconds = num(j, "position_seconds", 0.0);
    c.durationSeconds = num(j, "duration_seconds", 0.0);
    c.overview = str(j, "overview");
    c.runtimeMinutes = num(j, "runtime", 0);
    auto us = j.find("user_state");
    if (us != j.end() && us->is_object()) {
        c.played = flag(*us, "played");
        c.unplayedCount = num(*us, "unplayed_count", -1);
    }
    // Episode rows (listSeasonEpisodes) carry still_url and a user_data rollup instead.
    if (c.posterUrl.empty()) c.posterUrl = str(j, "still_url");
    auto ud = j.find("user_data");
    if (ud != j.end() && ud->is_object()) {
        c.played = flag(*ud, "played", c.played);
        if (c.positionSeconds == 0) c.positionSeconds = num(*ud, "position_seconds", 0.0);
        if (c.durationSeconds == 0) c.durationSeconds = num(*ud, "duration_seconds", 0.0);
        c.unplayedCount = num(*ud, "unplayed_count", c.unplayedCount);
    }
    if (c.type.empty() && j.contains("episode_number")) c.type = "episode";
    return c;
}

Page parsePage(const json& j) {
    Page p;
    for (const auto& it : items(j)) p.items.push_back(parseCatalogItem(it));
    auto page = j.find("page");
    if (page != j.end() && page->is_object()) {
        p.hasMore = flag(*page, "has_more");
        p.nextCursor = str(*page, "next_cursor");
    }
    p.total = num(j, "total", -1L);
    return p;
}

FileVersion parseFileVersion(const json& j) {
    FileVersion v;
    v.fileId = requireStr(j, "file_id");
    v.container = str(j, "container");
    v.codecVideo = str(j, "codec_video");
    v.codecAudio = str(j, "codec_audio");
    v.resolution = str(j, "resolution");
    // FileVersion.bitrate is kb/s; WatchFileVersion.bitrate is b/s and has duration_seconds.
    if (j.contains("duration_seconds")) {
        v.bitrateKbps = num(j, "bitrate", 0L) / 1000;
        v.durationSeconds = num(j, "duration_seconds", 0L);
    } else {
        v.bitrateKbps = num(j, "bitrate", 0L);
        v.durationSeconds = num(j, "duration", 0L);
    }
    int audioPos = 0;
    if (j.contains("audio_tracks") && j["audio_tracks"].is_array()) {
        for (const auto& a : j["audio_tracks"]) {
            AudioTrack t;
            t.index = num(a, "index", audioPos);
            t.codec = str(a, "codec");
            t.language = str(a, "language");
            t.title = str(a, "title");
            if (t.title.empty()) t.title = str(a, "embedded_title");
            t.channels = num(a, "channels", 0);
            t.isDefault = flag(a, "default");
            v.audioTracks.push_back(std::move(t));
            ++audioPos;
        }
    }
    if (j.contains("subtitle_tracks") && j["subtitle_tracks"].is_array()) {
        for (const auto& s : j["subtitle_tracks"]) {
            SubtitleTrack t;
            t.index = num(s, "index", -1);
            t.codec = str(s, "codec");
            t.language = str(s, "language");
            t.title = str(s, "title");
            if (t.title.empty()) t.title = str(s, "embedded_title");
            t.external = flag(s, "external");
            t.forced = flag(s, "forced");
            t.isDefault = flag(s, "default");
            v.subtitleTracks.push_back(std::move(t));
        }
    }
    return v;
}

ItemDetail parseItemDetail(const json& j) {
    ItemDetail d;
    d.item = parseCatalogItem(j);
    d.backdropUrl = str(j, "backdrop_url");
    if (j.contains("genres") && j["genres"].is_array())
        for (const auto& g : j["genres"])
            if (g.is_string()) d.genres.push_back(g.get<std::string>());
    if (j.contains("versions") && j["versions"].is_array())
        for (const auto& v : j["versions"]) d.versions.push_back(parseFileVersion(v));
    return d;
}

std::vector<Season> parseSeasons(const json& j) {
    std::vector<Season> out;
    for (const auto& s : items(j)) {
        Season r;
        r.contentId = requireStr(s, "content_id");
        r.number = num(s, "season_number", 0);
        r.title = str(s, "title");
        r.posterUrl = str(s, "poster_url");
        out.push_back(std::move(r));
    }
    return out;
}

WatchDetail parseWatchDetail(const json& j) {
    WatchDetail w;
    w.contentId = requireStr(j, "content_id");
    w.title = str(j, "title");
    if (j.contains("versions") && j["versions"].is_array())
        for (const auto& v : j["versions"]) w.versions.push_back(parseFileVersion(v));
    // The first variant's first part names the default file.
    if (j.contains("playback_variants") && j["playback_variants"].is_array()) {
        for (const auto& variant : j["playback_variants"]) {
            std::string id = str(variant, "default_file_id");
            if (id.empty() && variant.contains("parts") && variant["parts"].is_array() &&
                !variant["parts"].empty())
                id = str(variant["parts"][0], "default_file_id");
            if (!id.empty()) {
                w.defaultFileId = id;
                break;
            }
        }
    }
    if (w.defaultFileId.empty() && !w.versions.empty()) w.defaultFileId = w.versions.front().fileId;
    auto ud = j.find("user_data");
    if (ud != j.end() && ud->is_object()) {
        w.positionSeconds = num(*ud, "position_seconds", 0.0);
        w.durationSeconds = num(*ud, "duration_seconds", 0.0);
    }
    return w;
}

PlaybackCapabilities parsePlaybackCapabilities(const json& j) {
    PlaybackCapabilities c;
    c.installationId = str(j, "installation_id");
    c.state = str(j, "state");
    c.allowed = flag(j, "allowed");
    if (j.contains("protocol_versions") && j["protocol_versions"].is_array())
        for (const auto& v : j["protocol_versions"])
            if (v.is_number_integer()) c.protocolVersions.push_back(v.get<int>());
    if (j.contains("features") && j["features"].is_array())
        for (const auto& f : j["features"])
            if (f.is_string()) c.features.push_back(f.get<std::string>());
    return c;
}

}  // namespace silo
