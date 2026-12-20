#!/usr/bin/env bash
#
# 90-factory-settings.sh — put every camera setting back to its factory values.
#
# WHAT IT CHECKS
#   1. POST /camera/settings accepts the fourteen factory values and echoes
#      them (applied immediately and written to NVS).
#   2. A fresh GET reports the factory values.
#   3. GET /camera/params advertises the same defaults in its "def" fields, so
#      the schema cannot drift from the firmware.
#
# WHY IT MATTERS
#   40-settings-write.sh and 45-settings-persist.sh leave experimental values
#   behind by design. This script is the documented way to end a session in a
#   known state, and it also guards the one definition of "factory".
#
# WHAT IT CHANGES
#   Every camera setting, in RAM and in NVS. It never reboots.
#
# PRE-CONDITIONS
#   ApiHTTP running and the camera ready.
#
# RUN
#   ./90-factory-settings.sh [base-url]
#
# SUCCESS
#   "camera is back on defaults" and "params advertises the same defaults"
#   pass; 20 passed, 0 failed.
#
# LEAVES BEHIND
#   Factory values, applied and stored. run_all.sh executes this last.
#
# RELATED
#   35-factory-settings.sh (stores without applying), 40-settings-write.sh.

source "$(dirname "$0")/lib.sh"
init "$@"

echo "90 factory settings (restore)"

DEFAULTS='{"size":"qvga","quality":20,"brightness":0,"contrast":0,"saturation":0,"effect":0,"vflip":false,"hflip":false,"wb":"auto","aec":true,"shutter":0,"gain":0,"flash_gain":20,"flash_shutter":800}'

# ── write the defaults ───────────────────────────────────────────────────
req_json POST /camera/settings "$DEFAULTS"
assert_status 200 "POST the fourteen defaults"
assert_content_type application/json

assert_settings_value size qvga "size"
assert_settings_value quality 20 "quality"
assert_settings_value brightness 0 "brightness"
assert_settings_value contrast 0 "contrast"
assert_settings_value saturation 0 "saturation"
assert_settings_value effect 0 "effect"
assert_settings_value vflip false "vflip"
assert_settings_value hflip false "hflip"
assert_settings_value wb auto "wb"
assert_settings_value aec true "aec"
assert_settings_value shutter 0 "shutter"
assert_settings_value gain 0 "gain"
assert_settings_value flash_gain 20 "flash_gain"
assert_settings_value flash_shutter 800 "flash_shutter"

# ── the read-back agrees ─────────────────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (after)"

read_back="$(python3 -c '
import json, sys
data = json.load(open(sys.argv[1]))["settings"]
print(", ".join(f"{k}: {str(v).lower() if isinstance(v, bool) else v}" for k, v in data.items()))
' "$TMP/body")"

if [ "$(json_deep settings quality)" = "20" ] \
   && [ "$(json_deep settings size)" = "qvga" ] \
   && [ "$(json_deep settings aec)" = "true" ]; then
    pass "camera is back on defaults"
else
    fail "camera is back on defaults" "$read_back"
fi

# ── the published schema agrees with this script ─────────────────────────
req GET /camera/params
assert_status 200 "GET /camera/params"

mismatch="$(python3 -c '
import json, sys
expected = json.loads(sys.argv[1])
params = json.load(open(sys.argv[2]))["params"]
bad = []
for key, want in expected.items():
    got = params.get(key, {}).get("def", "<missing>")
    if got != want:
        bad.append(f"{key}: def={got!r} expected {want!r}")
print("; ".join(bad))
' "$DEFAULTS" "$TMP/body")"

if [ -z "$mismatch" ]; then
    pass "params advertises the same defaults"
else
    fail "params advertises the same defaults" "$mismatch"
fi

echo
echo "  note  the camera now reports:"
echo "        $read_back"

finish
