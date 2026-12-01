// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
//
// Only the fields Silvita uses. Shapes follow contracts/api/v2/openapi.json at
// the silo-server commit pinned in API_NOTES.md. Unknown fields are ignored and
// optional fields default, as the contract allows (API_NOTES.md section 1).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace silo {

struct SystemInfo {
    int apiMajor = 0;
    std::string serverVersion;
    std::string requestOrigin;
};

struct Account {
    std::string id;
    std::string username;
    std::string role;
    bool passwordChangeRequired = false;
};

struct Profile {
    std::string id;
    std::string name;
    bool hasPin = false;
    bool isPrimary = false;
    bool isChild = false;
    std::string avatarUrl;
};

struct Library {
    std::string id;
    std::string name;
    std::string type;
    std::string posterUrl;
};

struct CatalogItem {
    std::string contentId;
    std::string type;  // movie, series, season, episode, ...
    std::string title;
    int year = 0;
    std::string posterUrl;
    std::string playContentId;
    std::string seriesId;
    std::string seriesTitle;
    int seasonNumber = -1;
    int episodeNumber = -1;
    double positionSeconds = 0;
    double durationSeconds = 0;
    bool played = false;
    int unplayedCount = -1;
    std::string overview;
    int runtimeMinutes = 0;
};

struct Page {
    std::vector<CatalogItem> items;
    bool hasMore = false;
    std::string nextCursor;
    long total = -1;
};

struct AudioTrack {
    int index = -1;
    std::string codec;
    std::string language;
    std::string title;
    int channels = 0;
    bool isDefault = false;
};

struct SubtitleTrack {
    int index = -1;
    std::string codec;
    std::string language;
    std::string title;
    bool external = false;
    bool forced = false;
    bool isDefault = false;
};

struct FileVersion {
    std::string fileId;
    std::string container;
    std::string codecVideo;
    std::string codecAudio;
    std::string resolution;
    long bitrateKbps = 0;
    long durationSeconds = 0;
    std::vector<AudioTrack> audioTracks;
    std::vector<SubtitleTrack> subtitleTracks;
};

struct ItemDetail {
    CatalogItem item;
    std::string backdropUrl;
    std::vector<std::string> genres;
    std::vector<FileVersion> versions;
};

struct Season {
    std::string contentId;
    int number = 0;
    std::string title;
    std::string posterUrl;
};

/// GET /api/v2/watch/{id}: what Play needs.
struct WatchDetail {
    std::string contentId;
    std::string title;
    std::string defaultFileId;
    std::vector<FileVersion> versions;  // flattened over variants and parts
    double positionSeconds = 0;
    double durationSeconds = 0;
};

struct PlaybackCapabilities {
    std::string installationId;
    std::string state;
    bool allowed = false;
    std::vector<int> protocolVersions;
    std::vector<std::string> features;
    bool hasFeature(const std::string& f) const;
    bool supportsV3() const;
};

// Parsers. They throw SiloError(BadResponse) when a required field is missing.
SystemInfo parseSystemInfo(const nlohmann::json& j);
Account parseAccount(const nlohmann::json& j);
std::vector<Profile> parseProfiles(const nlohmann::json& j);
std::vector<Library> parseLibraries(const nlohmann::json& j);
CatalogItem parseCatalogItem(const nlohmann::json& j);
Page parsePage(const nlohmann::json& j);
FileVersion parseFileVersion(const nlohmann::json& j);
ItemDetail parseItemDetail(const nlohmann::json& j);
std::vector<Season> parseSeasons(const nlohmann::json& j);
WatchDetail parseWatchDetail(const nlohmann::json& j);
PlaybackCapabilities parsePlaybackCapabilities(const nlohmann::json& j);

}  // namespace silo
