#!/bin/bash
# Builds Silvita.vpk inside the vitasdk image. Needs the packages from
# tools/build-vita-deps.sh (scripts/vita/*/*.pkg.tar.xz).
set -euo pipefail
IMAGE=${VITASDK_IMAGE:-vitasdk/vitasdk:2026.08}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD_TYPE=${BUILD_TYPE:-Release}
docker run --rm -v "$ROOT:/src" -w /src "$IMAGE" bash -euc '
  for p in mbedtls curl ffmpeg mpv; do
    vdpm pacman --noconfirm -U scripts/vita/$p/*.pkg.tar.xz >/dev/null
  done
  vdpm libwebp >/dev/null
  vdpm libass >/dev/null || true
  cmake -B build-vita -G Ninja -DPLATFORM_PSV=ON -DUSE_GXM=ON -DUSE_VITA_SHARK=OFF \
    -DCMAKE_BUILD_TYPE='"$BUILD_TYPE"' >/dev/null
  cmake --build build-vita
  chown -R '"$(id -u):$(id -g)"' build-vita
'
ls -la "$ROOT/build-vita/Silvita.vpk"
