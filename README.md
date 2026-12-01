# Silvita

Silvita is a PS Vita and PlayStation TV homebrew app: a client for
[Silo](https://siloserver.org), the self-hosted media server. It talks to
Silo's native `/api/v2` API only.

Silvita is not made by or affiliated with Silo Media L.L.C.

> **Status: untested on hardware.** The app builds, its Silo client layer
> passes host tests, and in Vita3K it browses a live Silo server and gets the
> expected direct-play and transcode decisions. Video decoding cannot run in
> Vita3K, so playback itself is unverified until tested on a Vita. See
> [docs/TEST_PLAN.md](docs/TEST_PLAN.md).

## Features (MVP)

- Server address, username and password sign-in. Tokens are stored in
  `ux0:data/Silvita/session.json`; the password is never stored.
- Profile picker, with PIN entry for locked profiles.
- Video libraries as poster grids (posters resized by the server, cached on
  the memory card, at most 40 textures in memory).
- Movie, series, season and episode pages; Play, Resume, Play from start,
  version picker.
- Playback through Silo's playback protocol v3: the server decides direct
  play, remux or transcode from the Vita's capability profile
  ([docs/CAPABILITY_PROFILE.md](docs/CAPABILITY_PROFILE.md)); failures ask the
  server for another route; progress every 10 seconds and a final stop, so
  watch state follows you to other Silo clients.
- Audio, subtitle and quality switching through the server (Triangle in the
  player).
- Buttons first, touch second. Works on PSTV with a controller.

Not in the MVP: downloads, device sign-in (QR), live TV, music, books,
notifications, WebSocket features.

## Controls in the player

| Button | Action |
| --- | --- |
| Cross | Pause / play |
| Circle | Back (stops and saves position) |
| Left / Right | -10 s / +10 s |
| L / R | -1 min / +1 min |
| Triangle | Audio, subtitles, quality |
| Square or tap | Show / hide controls |

Cross and Circle follow the system's confirm button setting.

## Install

1. Copy `Silvita.vpk` to the Vita and install it with VitaShell.
2. Open Silvita, enter the server address (for example
   `https://silo.example.com`), username and password.

HTTPS works with certificates from public CAs (Let's Encrypt included):
Silvita ships Mozilla's CA bundle because the Vita's own store is outdated.
For a self-signed or private CA, copy the CA certificate (PEM) to
`ux0:data/Silvita/ca.pem` and restart Silvita.

Silvita does not follow HTTP redirects for API calls, so enter the address
the server really answers on (use `https://` if your proxy redirects
`http://`).

## Limitations

- Video decode is hardware H.264 only, up to 1280x720 at 30 fps and 8 Mb/s.
  Everything else (HEVC, 1080p and 4K, HDR, high bitrates, surround audio)
  is transcoded or converted by the server, so the server needs transcoding
  enabled. Starting values; to be tuned on hardware.
- Audio is stereo AAC or MP3; the server downmixes surround tracks.
- Subtitles: text (SRT/WebVTT) as sidecars; image subtitles (PGS, VobSub)
  are burned in by a transcode. ASS styling is not kept.
- Accounts without household profiles cannot start playback if the server
  requires a profile for it.

## Tested Silo version

The API notes and schemas are pinned to silo-server commit
`a292b73f7e1c41de05daf660efd89fee2c1662e5` (2026-11-30). Silo has no
release tags yet. No live server has been tested.

## Build

Requirements: Docker. Everything else runs in the `vitasdk/vitasdk:2026.08`
image.

```sh
git clone --recurse-submodules <this repo> silvita && cd silvita
./tools/build-vita-deps.sh   # once: mbedtls, curl, FFmpeg-vita, mpv (about 15 min)
./tools/build-vita.sh        # build-vita/Silvita.vpk
```

Host tests of the Silo client layer (g++, Python 3; no Vita SDK):

```sh
./tests/run.sh
```

`tests/run.sh` validates the playback request bodies against silo-server's
JSON Schemas; it expects a silo-server checkout at `refs/Silo-Server_silo-server`
or `SILO_SCHEMA_DIR` pointing at `docs/design/schemas/playback-v3/v3`.

UI checks in Vita3K (screens and server traffic only; Vita3K cannot decode
video for this app):

```sh
docker build -t silvita-vita3k -f docker/vita3k.Dockerfile docker
BUILD_DIR=build-vita3k CMAKE_EXTRA=-DSILVITA_VITA3K=ON ./tools/build-vita.sh
# Vita3K Linux build unpacked in ~/code/vita3k/run, firmware installed with
# Vita3K --firmware PSVUPDAT.PUP
TITLE_ID=SLVT00099 VPK=build-vita3k/Silvita.vpk tools/vita3k-run.sh out "wait 40; shot home"
```

CI (`.github/workflows/build.yml`) runs the host tests and builds the VPK on
every push, and attaches the VPK to a release for `v*` tags.

## Documentation

- [API_NOTES.md](API_NOTES.md): the Silo API as Silvita uses it, with sources.
- [docs/CAPABILITY_PROFILE.md](docs/CAPABILITY_PROFILE.md): what the Vita
  tells the server it can play.
- [docs/PLATFORM_NOTES.md](docs/PLATFORM_NOTES.md): Vita toolchain, TLS,
  decoding, limits.
- [docs/PHASE1_DECISION.md](docs/PHASE1_DECISION.md): why Silvita is a new
  app on Switchfin's libraries rather than a fork.
- [docs/TEST_PLAN.md](docs/TEST_PLAN.md): what was tested and the hardware
  test matrix.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE) and [NOTICE](NOTICE). Silvita
reuses Switchfin's Vita library recipes and some of its view code
(Apache-2.0), borealis (Apache-2.0), mpv (GPL), FFmpeg (LGPL) and others
listed in NOTICE. No code from Silo's own repositories is included.
