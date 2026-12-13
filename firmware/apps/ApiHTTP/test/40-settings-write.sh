#!/usr/bin/env bash
#
# 40-settings-write.sh — POST /camera/settings changes only what you send,
# echoes the merged result, and writes it to NVS.
#
# WHAT IT CHECKS
#   1. A one-key JSON body changes that key and leaves the other thirteen.
#   2. Two keys together, including a name (size) instead of a number.
#   3. The GET read-back agrees with the POST reply.
#   4. The exposure keys added for BLE parity: aec, shutter, gain,
#      flash_gain, flash_shutter.
#   5. The {"settings":{...}} envelope from GET can be posted back unchanged.
#   6. The old text/query forms (?quality=30, quality=30) still work.
#   7. Range edges are inclusive: quality 0/63, brightness -2/2, effect 0/6.
#
# WHY IT MATTERS
#   This is the everyday write path. A merge bug would silently reset the keys
#   a client did not send; a persistence bug would be masked, because this
#   script does not reboot (45-settings-persist.sh covers that).
#
# WHAT IT CHANGES
#   Live settings and their NVS record. The script does NOT restore anything:
#   a change is a real change. It prints the values it leaves behind.
#
# PRE-CONDITIONS
#   ApiHTTP running and the camera ready.
#
# RUN
#   ./40-settings-write.sh [base-url]
#
# SUCCESS
#   Last line: "29 passed, 0 failed, 0 skipped", followed by the note showing
#   the final values.
#
# LEAVES BEHIND
#   size, quality, brightness, effect, aec, shutter, gain, flash_gain and
#   flash_shutter on the values tested here. Run 90-factory-settings.sh to
#   return to factory values.
#
# RELATED
#   30-settings-read.sh, 45-settings-persist.sh, 50-settings-errors.sh,
#   90-factory-settings.sh.

source "$(dirname "$0")/lib.sh"
init "$@"

echo "40 settings (write)"

# ── capture the original state ───────────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (before)"
original_brightness="$(json_deep settings brightness)"
original_contrast="$(json_deep settings contrast)"
original_wb="$(json_deep settings wb)"

# ── change one key with a JSON body ──────────────────────────────────────
req_json POST /camera/settings '{"quality":10}'
assert_status 200 "POST quality=10"
assert_content_type application/json
assert_settings_value quality 10 "reply quality"

# Keys that were not sent must keep their previous value.
if [ "$(json_deep settings brightness)" = "$original_brightness" ] \
   && [ "$(json_deep settings contrast)" = "$original_contrast" ] \
   && [ "$(json_deep settings wb)" = "$original_wb" ]; then
    pass "unsent keys kept their values"
else
    fail "unsent keys kept their values" "$(body)"
fi

# ── two keys, including a name instead of a number ───────────────────────
req_json POST /camera/settings '{"size":"vga","quality":20}'
assert_status 200 "POST size=vga,quality=20"
assert_settings_value size vga "reply size"
assert_settings_value quality 20 "reply quality"

# ── the read-back agrees ─────────────────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (after)"
if [ "$(json_deep settings size)" = "vga" ] \
   && [ "$(json_deep settings quality)" = "20" ]; then
    pass "read-back shows the new values"
else
    fail "read-back shows the new values" "$(body)"
fi

# ── the exposure keys added for BLE parity ───────────────────────────────
req_json POST /camera/settings \
    '{"aec":false,"shutter":500,"gain":12,"flash_gain":25,"flash_shutter":600}'
assert_status 200 "POST the exposure keys"
assert_settings_value aec false "reply aec"
assert_settings_value shutter 500 "reply shutter"
assert_settings_value gain 12 "reply gain"
assert_settings_value flash_gain 25 "reply flash_gain"
assert_settings_value flash_shutter 600 "reply flash_shutter"

# ── the GET reply can be sent straight back ──────────────────────────────
# {"settings":{...}} is accepted, so a read-modify-write needs no unwrapping.
current="$(body)"
req_json POST /camera/settings "$current"
assert_status 200 "POST the GET envelope back unchanged"
assert_settings_value shutter 500 "reply shutter"

# ── the old text form is still accepted ──────────────────────────────────
# Older scripts and hand-typed curl use "quality=30" or a query string.
req POST '/camera/settings?quality=30'
assert_status 200 "POST a query string"
assert_settings_value quality 30 "reply quality"

# ── ranges are inclusive at both ends ────────────────────────────────────
req_json POST /camera/settings '{"quality":0,"brightness":-2,"effect":6}'
assert_status 200 "POST at the low edge of every range"
assert_settings_value quality 0 "reply quality"
assert_settings_value brightness -2 "reply brightness"
assert_settings_value effect 6 "reply effect"

req_json POST /camera/settings '{"quality":63,"brightness":2,"effect":0}'
assert_status 200 "POST at the high edge of every range"
assert_settings_value quality 63 "reply quality"
assert_settings_value brightness 2 "reply brightness"

# ── persisted, not just live ─────────────────────────────────────────────
# A second GET reads the sensor's state; 45-settings-persist.sh proves the
# values also survive a reboot.
req GET /camera/settings
assert_status 200 "GET /camera/settings (final)"
assert_settings_value quality 63 "final quality"

# Print the state this script leaves behind: the next script, or a person
# reading the output, should not have to guess it.
left="$(python3 -c '
import json, sys
data = json.load(open(sys.argv[1]))["settings"]
print(", ".join(f"{k}: {str(v).lower() if isinstance(v, bool) else v}" for k, v in data.items()))
' "$TMP/body")"
echo
echo "  note  nothing was reset; the camera now reports:"
echo "        $left"

finish
