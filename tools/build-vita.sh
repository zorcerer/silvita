#!/bin/bash
# Builds Silvita.vpk inside the vitasdk image. Needs the packages from
# tools/build-vita-deps.sh (scripts/vita/*/*.pkg.tar.xz).
#   BUILD_DIR    output directory (default build-vita)
#   CMAKE_EXTRA  extra CMake arguments, e.g. -DSILVITA_VITA3K=ON
set -euo pipefail
IMAGE=${VITASDK_IMAGE:-vitasdk/vitasdk:2026.08}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD_DIR=${BUILD_DIR:-build-vita}
docker run --rm -v "$ROOT:/src" -w /src \
  -e BUILD_DIR="$BUILD_DIR" -e CMAKE_EXTRA="${CMAKE_EXTRA:-}" -e BUILD_TYPE="${BUILD_TYPE:-Release}" \
  -e OWNER="$(id -u):$(id -g)" "$IMAGE" bash -euc '
  for p in mbedtls curl ffmpeg mpv; do
    # Newest package only; older pkgrels stay in the folder after a rebuild.
    vdpm pacman --noconfirm -U "$(ls -t scripts/vita/$p/*.pkg.tar.xz | head -1)" >/dev/null
  done
  vdpm libwebp >/dev/null
  cmake -B "$BUILD_DIR" -G Ninja -DPLATFORM_PSV=ON -DUSE_GXM=ON -DUSE_VITA_SHARK=OFF \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" $CMAKE_EXTRA >/dev/null
  cmake --build "$BUILD_DIR"
  chown -R "$OWNER" "$BUILD_DIR"
'
ls -la "$ROOT/$BUILD_DIR/Silvita.vpk"
