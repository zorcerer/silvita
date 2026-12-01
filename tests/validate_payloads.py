#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Validates request bodies written by test_silo against silo-server's
# contracts:
#  1. the /api/v2 OpenAPI request schemas (what the server enforces), and
#  2. the bare playback v3 JSON Schemas. The v2 envelope adds installation_id
#     and sends file_id as a string, so those are adapted for (2).
#   validate_payloads.py <out_dir> <schema_dir> <openapi.json>
import json
import sys

import jsonschema

out_dir, schema_dir, openapi_path = sys.argv[1], sys.argv[2], sys.argv[3]
with open(openapi_path) as f:
    spec = json.load(f)


def openapi_body_schema(operation_id):
    for item in spec["paths"].values():
        for op in item.values():
            if isinstance(op, dict) and op.get("operationId") == operation_id:
                schema = op["requestBody"]["content"]["application/json"]["schema"]
                return {"$schema": "https://json-schema.org/draft/2020-12/schema", **schema,
                        "components": spec["components"]}
    raise SystemExit(f"operation {operation_id} not in OpenAPI")


cases = [
    ("start_request", "startPlayback", "start-request.schema.json"),
    ("replan_request", "replanPlayback", "replan-request.schema.json"),
    ("replan_seek_request", "replanPlayback", "replan-request.schema.json"),
    ("replan_track_request", "replanPlayback", "replan-request.schema.json"),
    ("replan_quality_request", "replanPlayback", "replan-request.schema.json"),
    ("progress_request", "updatePlaybackProgress", None),
    ("stop_request", "stopPlayback", None),
    ("route_event", "reportPlaybackRouteEvent", "route-event.schema.json"),
    ("terminal_event", "reportPlaybackRouteEvent", "route-event.schema.json"),
]
bad = 0


def check(label, schema, body):
    global bad
    validator = jsonschema.validators.validator_for(schema)(schema)
    errors = list(validator.iter_errors(body))
    for e in errors:
        print(f"  {label}: {list(e.path)}: {e.message[:200]}")
    bad += len(errors)
    return not errors


for name, operation, v3_file in cases:
    with open(f"{out_dir}/{name}.json") as f:
        body = json.load(f)
    ok = check(f"{name} (openapi {operation})", openapi_body_schema(operation), body)
    if v3_file:
        with open(f"{schema_dir}/{v3_file}") as f:
            v3 = json.load(f)
        bare = dict(body)
        bare.pop("installation_id", None)
        if isinstance(bare.get("file_id"), str) and bare["file_id"].isdigit():
            bare["file_id"] = int(bare["file_id"])
        ok = check(f"{name} (v3 {v3_file})", v3, bare) and ok
    print(f"{name}: {'ok' if ok else 'INVALID'}")
sys.exit(1 if bad else 0)
