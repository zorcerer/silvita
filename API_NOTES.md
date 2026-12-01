# Silo native API notes (for the Vita client)

Written against:

| Item | Value |
| --- | --- |
| silo-server commit | `a292b73f7e1c41de05daf660efd89fee2c1662e5` (2026-11-30) |
| OpenAPI artifact | `contracts/api/v2/openapi.json`, sha256 `27f157db7a126c117c4cdf3e5f6cb7f856cd1bc2a2234e821ec3353dbb352154` (826 paths) |
| silo-android commit (reference only) | `be26d2e2e5f079cf4dd519f7f9da93b880e95697` (2026-11-30) |
| Server releases | None. The repo has no release tags yet; images are `build-N` / commit SHA (`docs/release-versioning.md:5-8`) |

Paths below are relative to the silo-server checkout unless prefixed `android:`.
`openapi:<operationId>` means the operation in `contracts/api/v2/openapi.json`;
the Go registration line is given next to it.

## 0. Corrections to the task brief

1. **The native API is `/api/v2`, not `/api/v1`.** `/api/v1` was retired on
   2026-10-27 (issue #886). Every `/api/v1/*` route except `/api/v1/health` and
   `/api/v1/ready` answers a tombstone (`internal/api/router.go:3546-3551`,
   `docs/architecture/api-contract.md:11-20,1329`). The Android client also calls
   `/api/v2/...` (android: `shared/.../network/AuthInterceptorImpl.kt:206`).
2. **There is a published OpenAPI spec.** `contracts/api/v2/openapi.json` is the
   committed contract, and every server serves it (`links.openapi` in
   `getSystemInfo`; `docs/api-docs.md`). Per-area docs live in `docs/*-api.md`,
   and playback has a normative spec plus JSON Schemas
   (`docs/architecture/playback-protocol-v3.md`,
   `docs/design/schemas/playback-v3/v3/*.json`). The spec says a third-party
   client should be implementable from it alone
   (`playback-protocol-v3.md:13-15`). Handlers and the Android client were used
   only to confirm details.
3. Two places where the v3 JSON Schemas and the v2 envelope disagree; Silvita
   follows the v2 envelope and the Android client:
   - `file_id` is an integer in `start-request.schema.json` but a string in
     the OpenAPI `PlaybackStartBody`. Silvita sends the string the catalog
     returned.
   - `plan_attempt_id` is described as "server-minted" in
     `replan-request.schema.json` (`opaque_plan_token`), but no decision
     response carries it. The Android client mints a UUID per loaded plan
     (android: `android-shared/.../player/PlaybackSessionManager.kt:998,1078`),
     and the server only echoes it into route events
     (`internal/api/handlers/playback_v3.go:6676`). Silvita mints a UUID v4
     per plan it loads.
4. The v2 envelope requires fields the bare v3 schemas leave optional
   (OpenAPI request bodies, confirmed by 422s from a live server):
   `attempted_plan_keys`, `position_seconds` and `selected_tracks` on every
   replan, and `diagnostics` on every route event. `tests/run.sh` now checks
   each body against the OpenAPI schema as well as the v3 schema.
5. Image URLs: `poster_url` can be JSON `null` (unmatched items), not only
   absent.
6. The brief calls the Android class `PlaybackV2Api`; it exists
   (android: `shared/.../network/apiv2/PlaybackV2Api.kt`) and speaks playback
   protocol **v3** inside the `/api/v2` envelope. Both names are correct.

## 1. Conventions that apply everywhere

| Topic | Rule | Source |
| --- | --- | --- |
| Errors | RFC 9457 `application/problem+json`; branch on `status` + last path segment of `type`, never on `detail` | `docs/architecture/api-contract.md:481-541` |
| IDs | Every ID is an opaque string. Send back exactly what the server gave | `api-contract.md:576-583` |
| Collections | `{"items": [...], "page": {"has_more", "next_cursor"}}`; `limit` default 50, max 200; opaque `cursor` | `api-contract.md:549-553,622-631` |
| Request bodies | `Content-Type: application/json` required; 1 MiB cap | `api-contract.md:639-655` |
| Instants | RFC 3339 UTC with ms | `api-contract.md:585` |
| Retry on 503 | `dependency_unavailable` + `Retry-After`: keep tokens, wait, retry. Never sign out on 503 | `docs/auth-api.md:439-466` |
| Unknown enums | Response enums are additive; keep a fallback | `api-contract.md:601-608` |
| Capability docs | `state` in `available/disabled/not_configured/unsupported`; unknown state = unavailable | `api-contract.md:870-877` |

### Headers the client sends

| Header | When | Source |
| --- | --- | --- |
| `Authorization: Bearer <access_token>` | Every authenticated call | `openapi` `bearerAuth` |
| `X-Profile-Id: <profile id>` | Every profile-scoped call once a profile is chosen (required by catalog, playback) | `api-contract.md:715-738`; `playback-protocol-v3.md:72-88` |
| `X-Profile-Token: <token>` | Only for a PIN-locked profile, after `verifyProfilePIN` | `docs/auth-api.md:718-730` |
| `X-Silo-Device-Id`, `X-Silo-Device-Name`, `X-Silo-Device-Platform` | Login and playback start (device registry) | `openapi:login`, `openapi:startPlayback`; `docs/playback-api.md:206-213` |
| `X-Silo-Client`, `X-Silo-Client-Version` | Client identity, sent on every request by first-party clients | `openapi:startPlayback` params; android: `AuthInterceptorImpl.kt:909-921` |

## 2. Discovery and version check

### `GET /api/v2/system/info` (`getSystemInfo`, public) `internal/apiv2/system.go:73`
Response `SystemInfo`: `api_major` (int, expect `2`), `server_version` (string,
diagnostic only), `contract_digest` (sha256 hex of the served OpenAPI),
`links {capabilities, identity, openapi}`, `request_origin`.
Use: confirm the URL is a Silo v2 server before sending a password; compare
`request_origin` with the configured origin to avoid sending credentials after
a redirect (`api-contract.md:830-857`). **Server version mismatch error** =
request fails / 404 / `api_major != 2`. A v1-only alpha server has no such route.

### `GET /api/v2/playback/capabilities` (`getPlaybackCapabilities`) `internal/apiv2/playback.go:25`
Response: `installation_id`, `revision`, `state`, `allowed`,
`protocol_versions` (expect `[3]`), `features[]`, `deliveries[]`,
optional `bandwidth_probe_url` and probe schedule. `installation_id` must be
echoed on every playback mutation; a mismatch is `409 installation_changed`
(`docs/playback-api.md:25-60`, `playback-protocol-v3.md:84-88`).
Refuse to play (clear "server too old/new" error) if `3` is not in
`protocol_versions`.

## 3. Auth

Token defaults: access token 8 h, refresh token 30 d
(`internal/config/config.go:649-650`); always use `expires_in` from the
response, not these constants.

### `POST /api/v2/auth/login` (`login`, public, non-retryable) `internal/apiv2/auth.go:120`
Request `LoginInputBody`: `{"username": str, "password": str, "provider"?: str}`.
Omit `provider` for local accounts; explicit `null` is 422
(`docs/auth-api.md:1121-1124`). Do not auto-retry after an uncertain response
(`auth-api.md:1096-1098`).
Response `TokenPair`: `access_token`, `expires_in` (s), `refresh_token`,
`user` (`Account`: `id`, `username`, `role`, `email`, `permissions[]`,
`download_allowed`, `password_change_required`).
If `password_change_required` is true the session can only read the account,
change the password or log out (other calls answer
`403 password_change_required`). MVP: show "change your password on the web
first" and stop.

### `POST /api/v2/auth/refresh` (`refreshSession`, public) `internal/apiv2/auth_sessions.go:211`
Request `{"refresh_token": str}` → `RefreshedTokens {access_token, expires_in, refresh_token}`.
The refresh token rotates: persist the new one atomically before using the new
access token.

Refresh policy (from `docs/auth-api.md:425-466` and android
`AuthInterceptorImpl.kt:19-25,90-96,141-300,898-901`):
- Refresh proactively when the access token is within 60 s of expiry.
- On 401 from an authenticated call (`invalid_token`, `session_expired`,
  `token_refresh_required`): single-flight refresh (one mutex, re-check the
  token after acquiring it), then retry the request once.
- Refresh answered 400/401/403: session is over, clear tokens, go to login.
- Refresh answered 503 / network error: keep tokens, retry later. Never sign
  out on these.

### `POST /api/v2/auth/logout` (`logout`) `internal/apiv2/auth.go:166`
No body. 204. Then delete stored tokens.

### `GET /api/v2/account/me` (`getCurrentUser`) `internal/apiv2/account.go:76`
Returns `Account`. Used to validate a stored session at startup.

### Profiles
`GET /api/v2/profiles` (`listProfiles`) `internal/apiv2/profiles.go:198`
→ `ProfileCollection { items: Profile[], ... }`. Relevant `Profile` fields:
`id`, `name`, `has_pin`, `is_primary`, `is_child`, `avatar_url`,
`max_playback_quality` (`""`, `1080p`, `2160p`), `language`,
`subtitle_language`, `subtitle_mode`.

Selection rule: one profile → use it silently; several → show picker.
A profile with `has_pin: true` needs
`POST /api/v2/profiles/{id}/verify-pin` (`verifyProfilePIN`, non-retryable)
`internal/apiv2/profiles.go:286`, body `{"pin": str}`, response
`{valid, profile_token?, expires_at}`. Wrong PIN = 200 `valid:false`. Five
wrong tries lock it for 5 min (429 + `Retry-After`)
(`docs/auth-api.md:735-760`). Store `profile_token` with the session; send as
`X-Profile-Token`. Never auto-retry this call.

When the household has any restricted or PIN profile, profile-optional reads
without `X-Profile-Id` fail with 422 at `header.x-profile-id`
(`api-contract.md:715-738`). So the client always sends `X-Profile-Id` after
selection.

## 4. Catalog

### Libraries: `GET /api/v2/user/libraries` (`listUserLibraries`) `internal/apiv2/user_libraries.go:54`
→ `{ items: UserLibrary[] }`, each `{id, name, type, poster_url?, sort_order, box_sets_enabled}`.
`type` is a free string (movies, shows, music, books, ...). The MVP shows
video library types and hides the rest.

### Browse grid: `GET /api/v2/catalog` (`listCatalogItems`) `internal/apiv2/catalog_items.go:621`
Query used by the Vita:
`library_id=<id>&limit=60&cursor=<opaque>&sort=title&poster_width=<px>&skip_total=true`
(+ `type=movie|series` if needed). `X-Profile-Id` required.
Response `CatalogBrowseCollection`: `items: CatalogItem[]`, `page`, `total`,
`total_exact`, `effective_sort`.
`CatalogItem` fields the UI needs: `content_id`, `type`, `title`, `year`,
`poster_url` (presigned, short-lived), `poster_thumbhash`,
`play_content_id` (what to play for a series/season card),
`position_seconds` + `duration_seconds` (progress bar),
`user_state.played`, `user_state.unplayed_count`.

### Item detail: `GET /api/v2/catalog/items/{id}` (`getCatalogItem`) `internal/apiv2/catalog_items.go:664`
Params: `poster_width`, `backdrop_width`, optional `file_id`, `library_id`.
Response `CatalogItemDetail` includes `versions: FileVersion[]` with per-file
`file_id`, `container`, `codec_video`, `codec_audio`, `resolution`, `bitrate`,
`duration`, `audio_tracks[]`, `subtitle_tracks[]`, `video_tracks[]`
(source schema dump: `notes-raw/ops.txt`, regenerate with `tools/opdump.py`).

### Series: `GET /api/v2/catalog/series/{id}/seasons` (`listSeriesSeasons`) and `.../seasons/{num}/episodes` (`listSeasonEpisodes`)
`internal/apiv2/catalog_items.go:672,676`. Episodes are `CatalogItem`s;
episode files that ffprobe rejected carry `unreadable: true`
(`docs/playback-api.md:233-238`).

### Play-ready detail: `GET /api/v2/watch/{id}` (`getWatchState`) `internal/apiv2/watch.go:270`
For a movie/episode: `playback_variants[].parts[].versions[]` (with
`file_id`), `default_file_id`, `intro`/`credits` markers, resume position,
effective subtitle preference. This is the call to make before Play.

### Resume list: `GET /api/v2/progress` (`listProgress`) `internal/apiv2/progress.go:133`
`items: {media_item_id, position_seconds, duration_seconds, completed, updated_at}`.
Not needed to resume: `startPlayback` without `start_position` uses the saved
resume point (section 5).

### Artwork
- Every image URL in catalog responses is presigned and short-lived
  (`openapi` `poster_url` description). Local artwork is
  `/api/v2/artwork/{key}?exp=..&sig=..` (`getArtwork`, **public, no auth
  header**, `internal/apiv2/artwork.go:45`); S3 storage gives absolute URLs on
  another host (`docs/images-api.md:130-140`).
- URLs may be root-relative: resolve against the server base URL.
- Size: send `poster_width=<device px>`; the server returns the narrowest
  cached rung at least that wide. Rungs today: poster 300/500/1000/original,
  backdrop 300/1920/2560/original (`docs/images-api.md:101-114`); read
  `GET /api/v2/images/capabilities` (`getImageCapabilities`,
  `internal/apiv2/operational_discovery.go:67`) instead of hardcoding.
- **Format is WebP** (`docs/images-api.md:117-119`). The Vita needs libwebp
  (available in vitasdk packages).
- Cache key: for revisioned URLs (`w500.<revision>.webp`) the path identifies
  the bytes and the query only authorizes, so key the disk cache by path
  (`docs/images-api.md:138-142`). Non-revisioned URLs change every 15 min.

## 5. Playback (protocol v3 in the /api/v2 envelope)

Normative: `docs/architecture/playback-protocol-v3.md`,
`docs/playback-api.md`, schemas in `docs/design/schemas/playback-v3/v3/`.

All endpoints need `Authorization` + `X-Profile-Id`
(+ `X-Profile-Token` for a PIN profile).

### Start: `POST /api/v2/playback/start` (`startPlayback`) `internal/apiv2/playback.go:26`
Body = v3 `StartRequestV3` plus `installation_id`
(`docs/playback-api.md:200-205`). Required: `protocol_version: 3`,
`client_features[]`, `file_id` (**string** in the v2 envelope; the bare v3
schema says integer, the OpenAPI `PlaybackStartBody` says string and wins),
`profile_id` (= `X-Profile-Id`), `playback_attempt_id` (fresh per user Play),
`quality_preference` (`auto`), `subtitle_fidelity_preference`
(`compatible`), `client_capabilities`, `client_playback_context`,
`installation_id`. The exact Vita payload is in `docs/CAPABILITY_PROFILE.md`.

Resume: **omit `start_position`** and the server uses the profile's saved
resume point; send `0` to start over (`playback-protocol-v3.md:218-232`).
Audio track: omit both audio fields to get the profile's preferred track.

Response: **201 for every outcome** (`playback-protocol-v3.md:58-62`).
`DecisionResponseV3`: `outcome` = `playable` (with `playback_plan`,
`session_id`) or `adaptation_unavailable` (with `terminal {reason, message,
retryable}`). Terminal reasons registry: `playback-protocol-v3.md` §7.3.

Key plan fields:
| Field | Use |
| --- | --- |
| `delivery` | `original_http`, `server_remux_progressive`, `server_remux_hls`, `server_transcode_hls` |
| `stream.url` | URL to open, replay byte-for-byte (may be relative to the API root); carries the signed `st` token |
| `stream.protocol`, `stream.container`, `stream.mime_type` | Which demuxer path to take |
| `stream.headers` | Extra headers to send with media requests (empty with `st`) |
| `timeline.player_start_seconds` | Seek here after load |
| `timeline.timeline_offset_seconds` | Add to player position to get source position |
| `timeline.can_seek_anywhere`, `seek_restoration` | `false`/`source_position` means seeks go through a `seek_reanchor` replan |
| `source.duration_seconds` | The runtime; never use the demuxer's duration (`playback-protocol-v3.md:1274-1287`) |
| `plan_id`, `plan_attempt_key`, `session_id` | Echo in replan / events |
| `selected_tracks`, `subtitle` (`mode`, `artifact.url`, `inventory[]`) | Current tracks and the subtitle menu |
| `available_qualities[]`, `active_quality` | Quality menu (`quality_change` replan) |

HLS playlists the server builds itself (encoded transcodes, copy-remux
keyframe playlists, subtitle renditions) carry the signed query once through
**`EXT-X-DEFINE` variable substitution** for every client once that saves
64 KiB (`internal/playback/manifest_variables.go`,
`minManifestQuerySubstitutionSavings`), i.e. on any title longer than a few
minutes. The player must support `EXT-X-DEFINE`; Silvita patches FFmpeg 6.0 for
it (`scripts/vita/ffmpeg/hls-ext-x-define.patch`).

Effective segment containers: an encoded transcode is **MPEG-TS** segments;
a copy remux is fMP4, or MPEG-TS when the client lists `hls_copy_mpegts_v1`
in `deliveries.hls.features` (`internal/playback/transcode.go:1156-1170`,
`playback-protocol-v3.md:1222-1236`).

### Stream auth
The plan's media URLs carry a signed stream reference `st`. Without an
`Authorization` header, `st` alone authorizes the media, HLS playlist, segment
and subtitle requests of that one session, while it is live, bound to the
login session that started it, 24 h max (`docs/playback-api.md:404-422`,
`api-contract.md:754-770`). So the Vita's FFmpeg player opens the URL as
given and adds no header. Do **not** negotiate
`header_authenticated_media_v1`. A client sends its account token to no
absolute URL (`playback-protocol-v3.md:1069-1071`).

Delivery routes (`docs/playback-api.md:388-396`):
`GET /api/v2/stream/{session_id}` (original/progressive),
`GET /api/v2/playback/transcode/{session_id}/master.m3u8` and
`.../segment/{name}` (HLS), `GET /api/v2/stream/{session_id}/subtitles/{track}` (sidecar).

### Progress: `POST /api/v2/playback/{session_id}/progress` (`updatePlaybackProgress`) `internal/apiv2/playback.go:27`
Body `{installation_id, sequence, position, is_paused}`; `sequence` is a
positive int64 the client increments per sample; `position` is the **source**
position = player position + `timeline_offset_seconds`
(`docs/playback-api.md:285-307`, `playback-protocol-v3.md:432-436`).
Every **10 s**, playing or paused (`playback-protocol-v3.md:403-409`).
Receipt `outcome`: `applied`, `stale_sample`, `replayed`. 404 = session gone
(start a new attempt if still watching); 410 = ended by admin / paused
timeout (leave the player).
Sessions with no activity for 45 s (30 min when last report said paused)
are ended (`playback-protocol-v3.md:344-352`).

### Stop: `DELETE /api/v2/playback/{session_id}` (`stopPlayback`) `internal/apiv2/playback.go:28`
Body `{installation_id, stop_id (client UUID, reused on retries), sequence?, position?, is_paused?}`
→ `200 {outcome: "stopped"|"replayed", stop_id, accepted?, history_id?}`
(`docs/playback-api.md:316-330`). Final sample here is what makes watch state
sync. Retry with the same body.

### Replan: `POST /api/v2/playback/{session_id}/replan` (`replanPlayback`) `internal/apiv2/playback.go:29`
Body = v3 `ReplanRequestV3` + `installation_id`. Required:
`protocol_version`, `playback_attempt_id`, `replan_request_id` (new per
replan, reused on retry), `failed_plan_id` (current `plan_id`),
`plan_attempt_id`, `plan_attempt_key`, `attempt_count` (1-8),
`client_capabilities`, `client_playback_context`
(`replan-request.schema.json` `required`). `operation`
(`playback-protocol-v3.md:1293-1302`):
- `failure_recovery` + `failure.classification` (free string up to 64 chars,
  e.g. `direct_play_failed`, `decoder_failed`, `network_error`) and
  `attempted_plan_keys[]` (every key tried, up to 16) on playback failure.
- `seek_reanchor` + `position_seconds` when `can_seek_anywhere` is false.
- `track_change` + `selected_tracks` for audio/subtitle switch (omitted
  subtitle = subtitles off).
- `quality_change` + `quality_preference` = a rung label.
Response 200 `DecisionResponseV3`. 404 = session gone, 410 = ended, 409 =
stale plan / reused id. 503 while queued = safe to retry unchanged.
The new plan may reuse the same session; reopen `stream.url`.

### Route events (optional): `POST /api/v2/playback/route-events` (`reportPlaybackRouteEvent`) `internal/apiv2/playback.go:30`
Diagnostics only; 429 means drop. MVP sends `first_frame`, `plan_failed`
and the terminal event for a terminal start (`playback-protocol-v3.md:292-331`).

### Watched state
`POST /api/v2/watched/{id}` / `DELETE` (`markWatched`/`unmarkWatched`) for a
manual toggle (not MVP). Normal sync happens through progress + stop.

## 6. WebSocket

Sockets exist for events (`/api/v2/events/ws`), the playback control socket
(`/api/v2/playback/sessions/{id}/control/ws`) and Watch Together
(`docs/realtime-api.md`). The playback control socket is optional and "adds to
progress reports and does not replace them" (`playback-protocol-v3.md:461-470`);
admin stop/terminate also surface as 410 on the next progress call.
Without `plan_invalidated_v1` a withdrawn plan stops the session instead of
asking for a replan (`playback-protocol-v3.md` feature table). **MVP needs no
WebSocket.**

## 7. Quotas worth knowing
Per-session request quota defaults to log-only; `/api/v2/stream` and
`/api/v2/playback` are exempt (`docs/auth-api.md:670-700`).
