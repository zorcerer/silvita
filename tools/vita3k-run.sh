#!/bin/bash
# Runs Silvita in Vita3K under Xvfb and takes screenshots. UI checks only:
# real networking and hardware decode are tested on a Vita.
#
#   tools/vita3k-run.sh <out_dir> <script>
#
# <script> is a list of steps separated by ';':
#   wait N         sleep N seconds
#   key NAME       press a key (xdotool name). Vita3K default mapping:
#                  Up/Down/Left/Right = d-pad, x = Cross, c = Circle,
#                  z = Square, v = Triangle, q = L, e = R, Return = Start
#   type TEXT      type text (for the IME when it is open)
#   click X Y      left click at X,Y (focuses the IME text field)
#   shot NAME      save <out_dir>/NAME.png
#
# Env: VITA3K_DIR (portable Vita3K with firmware), VPK (to install first),
#      NETWORK (docker network, default host).
set -euo pipefail
OUT=$(realpath -m "$1"); STEPS=$2
VITA3K_DIR=${VITA3K_DIR:-$HOME/code/vita3k/run}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VPK=${VPK:-}
mkdir -p "$OUT"
docker run --rm --user "$(id -u):$(id -g)" --network "${NETWORK:-host}" \
  -v "$VITA3K_DIR:/v3k" -v "$OUT:/out" -v "$ROOT:/src:ro" -e HOME=/v3k/home \
  -e STEPS="$STEPS" -e VPK="$VPK" -e BACKEND="${BACKEND:-OpenGL}" -e TITLE_ID="${TITLE_ID:-SLVT00001}" silvita-vita3k bash -c '
set -u
Xvfb :99 -screen 0 960x544x24 >/dev/null 2>&1 &
sleep 2
export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
if [ -n "$VPK" ]; then
  timeout 120 /v3k/Vita3K --frontend sdl -B OpenGL "/src/$VPK" > /out/install.log 2>&1 &
  sleep 40; pkill -f Vita3K || true; sleep 2
fi
# Log level 2 (info) keeps the log lines of the app but drops the Vita3K
# per-call traces, which grew to several GB per run.
/v3k/Vita3K --frontend sdl -B "${BACKEND:-OpenGL}" -l 2 -r "${TITLE_ID:-SLVT00001}" > /out/run.log 2>&1 &
IFS=";" read -ra parts <<< "$STEPS"
for step in "${parts[@]}"; do
  step=$(echo "$step" | sed "s/^ *//")
  cmd=${step%% *}; arg=${step#* }
  case "$cmd" in
    wait) sleep "$arg" ;;
    key) xdotool search --name Vita3K windowactivate --sync >/dev/null 2>&1 || true
         xdotool keydown "$arg"; sleep 0.15; xdotool keyup "$arg"; sleep 0.4 ;;
    type) xdotool type --delay 80 "$arg" ;;
    click) xdotool mousemove $arg click 1; sleep 0.4 ;;
    shot) import -window root "/out/$arg.png" ;;
  esac
done
pkill -f Vita3K || true
cp /v3k/home/.cache/Vita3K/vita3k.log /out/vita3k.log 2>/dev/null || true
'
ls "$OUT"
