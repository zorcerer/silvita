#!/bin/bash
# Builds the Vita libraries Silvita links (mbedtls, curl, ffmpeg-vita, mpv) as
# vdpm packages inside the vitasdk image. Output: scripts/vita/*/*.pkg.tar.xz
# Recipes come from Switchfin (Apache-2.0); see NOTICE.
set -euo pipefail
IMAGE=${VITASDK_IMAGE:-vitasdk/vitasdk:2026.08}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
docker run --rm -v "$ROOT/scripts/vita:/work" "$IMAGE" bash -euc '
  apt-get update -qq && apt-get install -y -qq meson >/dev/null
  chown -R vitasdk:vitasdk /work
  su -p vitasdk -s /bin/bash -c "
    set -e
    export PATH=\$VITASDK/bin:\$PATH PACMAN=\$VITASDK/libexec/vdpm/pacman
    cd /work
    for pkg in mbedtls ffmpeg mpv curl; do
      (cd \$pkg && vita-makepkg -siCf --noconfirm)
    done
  "
  chown -R '"$(id -u):$(id -g)"' /work
'
