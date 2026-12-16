#!/usr/bin/env bash
#
# test_setup.sh — put every camera setting back on its documented default.
#
# WHAT IT CHECKS
#   1. GET /camera/params advertises a default ("def") for all fourteen keys.
#   2. POST /camera/settings accepts those defaults and echoes JSON.
#   3. GET /camera/settings reads back exactly the same values.
#
# WHY IT MATTERS
#   Tests that change settings leave them in NVS. Running every test from the
#   documented defaults means a failure is the test's fault, not the previous
#   test's leftovers. Reading the defaults from /camera/params keeps this
#   script aligned with the firmware schema instead of a second hard-coded
#   copy.
#
# WHAT IT CHANGES
#   All fourteen camera settings, live and in NVS. Nothing else is touched
#   (no GPIO modes, identity, or Wi-Fi settings). Never reboots.
#
# PRE-CONDITIONS
#   ApiHTTP running and the camera ready.
#
# RUN
#   ./test_setup.sh [base-url]
#   APIHTTP_BASE=http://192.168.1.16 ./test_setup.sh
#
# SUCCESS
#   Last line: "3 passed, 0 failed, 0 skipped", exit code 0.
#
# LEAVES BEHIND
#   The camera on documented default settings. run_all.sh runs this before
#   every test script; run it yourself before a standalone test.
#
# RELATED
#   run_all.sh, 90-factory-settings.sh (verifies the published schema).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "test setup (camera settings to defaults)"

# ── read the defaults out of the schema ──────────────────────────────────
req GET /camera/params
assert_status 200 "GET /camera/params"
assert_content_type application/json

defaults="$(python3 -c '
import json, sys
params = json.load(open(sys.argv[1])).get("params", {})
keys = ["size", "quality", "brightness", "contrast", "saturation", "effect",
        "vflip", "hflip", "wb", "aec", "shutter", "gain", "flash_gain",
        "flash_shutter"]
missing = [k for k in keys if k not in params or "def" not in params[k]]
if missing:
    sys.exit(1)
print(json.dumps({k: params[k]["def"] for k in keys}, separators=(",", ":")))
' "$TMP/body" 2>/dev/null)"

if [ -n "$defaults" ]; then
    pass "params describes a default for all fourteen keys"
else
    fail "params describes a default for all fourteen keys" "$(body)"
    finish
fi

# ── apply them ───────────────────────────────────────────────────────────
req_json POST /camera/settings "$defaults"
assert_status 200 "POST the fourteen defaults"
assert_content_type application/json

# ── confirm what the camera reports ──────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings"

if python3 -c '
import json, sys
want = json.loads(sys.argv[1])
got = json.load(open(sys.argv[2])).get("settings", {})
sys.exit(0 if all(got.get(k) == v for k, v in want.items()) else 1)
' "$defaults" "$TMP/body" 2>/dev/null; then
    pass "camera settings read back as defaults"
else
    fail "camera settings read back as defaults" "$(body)"
fi

finish
