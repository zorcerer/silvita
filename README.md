<p align="center">
  <img src="design/logo/4-orbit-refined.svg" width="160" alt="Silvita logo: a silver ring with a cyan comet around a play button">
</p>

<h1 align="center">Silvita</h1>

<p align="center"><b>A client for <a href="https://siloserver.org">Silo</a>, for the PlayStation Vita.<br>
Yes, the handheld from 2011. Yes, really.</b></p>

> [!WARNING]
> **This is a joke project.** Nobody needs to watch their media server on a
> 5-inch qHD screen with a battery that lasts about as long as one episode.
> Silvita exists because someone asked "could it?" instead of "should it?".
>
> **The joke is that it works.** You sign in, browse your libraries, pick an
> episode, and it plays, with resume and watch state synced to your other
> Silo clients. Please do not build your viewing habits around it, file
> serious bug reports in a serious tone, or ask for 4K HDR.

Silvita is not made by, endorsed by, or affiliated with Silo Media L.L.C.
"Silo" is their trademark and is used here only to say what this app
connects to. Please don't bother the Silo developers about it either; they
have real clients to build.

## What it does (seriously)

- Signs in to your Silo server with server address, username and password.
  Tokens go to `ux0:data/Silvita/session.json`; your password is never stored.
- Lets you pick a household profile, PIN included.
- Shows your video libraries as poster grids. Movies, series, seasons,
  episodes, Resume, Play from start, version picker.
- Plays through Silo's native playback protocol: the Vita tells the server
  what it can handle (H.264 up to 480p, stereo AAC), and the server
  transcodes everything else, which is nearly everything.
- Reports progress every 10 seconds and on stop, so the episode you abandoned
  on the Vita shows up half-watched everywhere else. Accountability.
- Audio, subtitle and quality switching through the server (Triangle).
- Works with buttons first, so it also runs on a PlayStation TV, the other
  device nobody asked about.

It talks only to Silo's native `/api/v2` API. No Jellyfin compatibility layer
was harmed in the making of this app.

## Does it actually work?

Embarrassingly, yes:

| What | Where it was tried | Result |
| --- | --- | --- |
| Install, LiveArea, icon | One PS Vita | Works |
| HTTPS sign-in (Let's Encrypt) | One PS Vita, one real Silo server | Works |
| Browsing, posters, detail pages | One PS Vita and Vita3K | Works |
| Transcoded playback (HEVC + Opus to H.264 + AAC) | One PS Vita | Works, at 480p |
| 720p playback | One PS Vita | Dropped frames, so the cap is 480p |
| Resume and watch-state sync | Vita3K against a test server | Works |
| Leaving the player without crashing | One PS Vita, after a fix | Works now |
| Everything in [docs/TEST_PLAN.md](docs/TEST_PLAN.md) | | Not all of it, yet |

"One PS Vita" is the entire test fleet. Your Vita may disagree.

## Install

1. Have a Vita with HENkaku/Enso and VitaShell.
2. Copy `Silvita.vpk` to it and install with VitaShell.
3. Open Silvita, enter your server address (for example
   `https://silo.example.com`), username and password.

HTTPS works with public certificates (Let's Encrypt included) because
Silvita brings its own CA bundle; the Vita's built-in one stopped aging
gracefully years ago. For a self-signed or private CA, copy its certificate
(PEM) to `ux0:data/Silvita/ca.pem` and restart Silvita.

Silvita does not follow redirects for API calls, so use the address the
server really answers on (`https://` if your proxy redirects).

Your Silo server needs transcoding enabled. Without it, the Vita can play
roughly one file you own.

## Controls in the player

| Button | Action |
| --- | --- |
| Cross | Pause / play |
| Circle | Back (stops and saves your position) |
| Left / Right | -10 s / +10 s |
| L / R | -1 min / +1 min |
| Triangle | Audio, subtitles, quality |
| Square or tap | Show / hide controls |

Cross and Circle follow the system's confirm-button setting.

## Limitations (a non-exhaustive list)

- Video: hardware H.264 only, up to 854x480 at 30 fps and 4 Mb/s. Everything
  else (HEVC, 720p and up, HDR, high bitrates) is transcoded by the server.
- Audio: stereo AAC or MP3. Surround is downmixed by the server. The Vita
  has two speakers and they are doing their best.
- Subtitles: text (SRT/WebVTT) as sidecars; image subtitles (PGS, VobSub)
  are burned in by a transcode; ASS styling is not kept.
- No downloads, live TV, music, books, notifications or device sign-in.
- Seeking and track switching on hardware are lightly tested at best.

## When something breaks

Silvita writes a log to `ux0:data/Silvita/silvita.log` (the previous run is
kept as `silvita.prev.log`). Stream and login tokens are redacted, so the log
is safe to attach to an issue. Put an empty file named `debug` in
`ux0:data/Silvita/` for verbose player logs. Never attach `session.json`: it
holds your login tokens.

## Build

You need Docker. Everything else runs in the `vitasdk/vitasdk:2026.08` image.

```sh
git clone --recurse-submodules https://github.com/<owner>/silvita && cd silvita
./tools/build-vita-deps.sh   # once: mbedtls, curl, FFmpeg-vita, mpv (about 15 min)
./tools/build-vita.sh        # -> build-vita/Silvita.vpk
```

Host tests for the Silo client layer (g++ and Python 3, no Vita SDK):

```sh
./tests/run.sh
```

They need a silo-server checkout at `refs/Silo-Server_silo-server`, or
`SILO_SCHEMA_DIR` and `SILO_OPENAPI` pointing at its playback v3 schemas and
OpenAPI file; every request body is validated against both.

UI checks in Vita3K (screens and server traffic only; Vita3K cannot decode
video for this app):

```sh
docker build -t silvita-vita3k -f docker/vita3k.Dockerfile docker
BUILD_DIR=build-vita3k CMAKE_EXTRA=-DSILVITA_VITA3K=ON ./tools/build-vita.sh
TITLE_ID=SLVT00099 VPK=build-vita3k/Silvita.vpk tools/vita3k-run.sh out "wait 40; shot home"
```

The runner expects a Vita3K Linux build in `~/code/vita3k/run` with the
firmware installed (`Vita3K --firmware PSVUPDAT.PUP`).

CI (`.github/workflows/build.yml`) runs the host tests and builds the VPK on
every push, and attaches the VPK to a release for `v*` tags.

## Things learned the hard way

For anyone else building a Silo client for unusual hardware:

- The native API is `/api/v2`; `/api/v1` is retired.
- For HLS, `containers` in the capability payload means `["m3u8", "hls"]`,
  not the segment format, or the server refuses every transcode.
- Long transcode playlists use `EXT-X-DEFINE` variable substitution. FFmpeg
  6.0 does not support it, so Silvita patches it
  (`scripts/vita/ffmpeg/hls-ext-x-define.patch`).
- The server answers 404 for a segment that is not encoded yet; retry it.

Details, with sources, in [API_NOTES.md](API_NOTES.md),
[docs/CAPABILITY_PROFILE.md](docs/CAPABILITY_PROFILE.md),
[docs/PLATFORM_NOTES.md](docs/PLATFORM_NOTES.md),
[docs/PHASE1_DECISION.md](docs/PHASE1_DECISION.md) and
[docs/TEST_PLAN.md](docs/TEST_PLAN.md).

## Tested against

silo-server commit `a292b73f7e1c41de05daf660efd89fee2c1662e5` (2026-11-30),
plus one real server of unknown vintage that belongs to the only tester.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE) and [NOTICE](NOTICE). Silvita
builds on Switchfin's Vita library recipes and some of its view code
(Apache-2.0), borealis (Apache-2.0), mpv (GPL), FFmpeg (LGPL) and others
listed in NOTICE. No code from Silo's own repositories is included.
