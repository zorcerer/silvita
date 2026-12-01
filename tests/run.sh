#!/bin/bash
# Builds and runs the host-side tests of the Silo client layer (no Vita SDK
# needed), then validates the captured request bodies against silo-server's
# playback v3 schemas.
#   SILO_SCHEMA_DIR: silo-server docs/design/schemas/playback-v3/v3
#   SILO_OPENAPI:    silo-server contracts/api/v2/openapi.json
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SCHEMA_DIR=${SILO_SCHEMA_DIR:-$ROOT/refs/Silo-Server_silo-server/docs/design/schemas/playback-v3/v3}
OPENAPI=${SILO_OPENAPI:-$ROOT/refs/Silo-Server_silo-server/contracts/api/v2/openapi.json}
BUILD=${BUILD_DIR:-$ROOT/build-tests}
mkdir -p "$BUILD"
${CXX:-g++} -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter \
  -fsanitize=address,undefined \
  -DSILO_SCHEMA_DIR="\"$SCHEMA_DIR\"" \
  -I "$ROOT/app" -I "$ROOT/library/borealis/library/include/borealis/extern" \
  "$ROOT"/tests/test_silo.cpp "$ROOT"/app/silo/{store,models,client,playback}.cpp \
  -o "$BUILD/test_silo" -lpthread
out=$("$BUILD/test_silo")
echo "$out"
dir=$(echo "$out" | sed -n 's/^SILVITA_TEST_OUT=//p')

PY=python3
if ! $PY -c 'import jsonschema' 2>/dev/null; then
  VENV="$BUILD/venv"
  [ -x "$VENV/bin/python" ] || { python3 -m venv "$VENV" && "$VENV/bin/pip" -q install jsonschema; }
  PY="$VENV/bin/python"
fi
$PY -I "$ROOT/tests/validate_payloads.py" "$dir" "$SCHEMA_DIR" "$OPENAPI"
