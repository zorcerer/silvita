#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Validates request bodies written by test_silo against silo-server's
# playback v3 JSON Schemas. The v2 envelope adds installation_id and sends
# file_id as a string (OpenAPI PlaybackStartBody); the bare v3 schema predates
# that, so both are adapted before validation.
import json
import sys

import jsonschema

out_dir, schema_dir = sys.argv[1], sys.argv[2]
cases = [
    ("start_request", "start-request.schema.json"),
    ("replan_request", "replan-request.schema.json"),
    ("replan_seek_request", "replan-request.schema.json"),
    ("replan_track_request", "replan-request.schema.json"),
    ("route_event", "route-event.schema.json"),
    ("terminal_event", "route-event.schema.json"),
]
bad = 0
for name, schema_file in cases:
    with open(f"{out_dir}/{name}.json") as f:
        body = json.load(f)
    with open(f"{schema_dir}/{schema_file}") as f:
        schema = json.load(f)
    body.pop("installation_id", None)
    if "file_id" in body and isinstance(body["file_id"], str) and body["file_id"].isdigit():
        body["file_id"] = int(body["file_id"])
    errors = list(jsonschema.validators.validator_for(schema)(schema).iter_errors(body))
    for e in errors:
        print(f"{name}: {list(e.path)}: {e.message[:200]}")
    bad += len(errors)
    print(f"{name}: {'ok' if not errors else f'{len(errors)} errors'}")
sys.exit(1 if bad else 0)
