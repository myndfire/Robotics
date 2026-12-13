#!/usr/bin/env bash
#
# 30-settings-read.sh — GET /camera/settings: the JSON envelope, all fourteen
# keys, and values inside the ranges the firmware accepts.
#
# WHAT IT CHECKS
#   1. The reply is application/json with a {"settings":{...}} envelope.
#   2. Exactly fourteen keys, in firmware order:
#      size, quality, brightness, contrast, saturation, effect, vflip, hflip,
#      wb, aec, shutter, gain, flash_gain, flash_shutter.
#   3. Every value is inside the range or enum the schema allows.
#   4. GET /camera/params describes the same fourteen keys.
#
# WHY IT MATTERS
#   30 is the structural check. It passes whatever values are live, so it can
#   be run before, between and after the scripts that change settings.
#
# WHAT IT CHANGES
#   Nothing. Read-only.
#
# PRE-CONDITIONS
#   ApiHTTP running.
#
# RUN
#   ./30-settings-read.sh [base-url]
#
# SUCCESS
#   Last line: "20 passed, 0 failed, 0 skipped".
#
# LEAVES BEHIND
#   Nothing changed; reports whatever values are current.
#
# RELATED
#   40-settings-write.sh (changes values), 90-factory-settings.sh (restores).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "30 settings (read)"

req GET /camera/settings
assert_status 200 "GET /camera/settings"
assert_content_type application/json

# ── the envelope and the key list ────────────────────────────────────────
# Order matters: it is the order the firmware writes, so scripts and humans
# read the same text every time.
actual_keys="$(python3 -c '
import json, sys
data = json.load(open(sys.argv[1]))
print(",".join(data.get("settings", {}).keys()))
' "$TMP/body" 2>/dev/null)"
expected_keys="size,quality,brightness,contrast,saturation,effect,vflip,hflip,wb,aec,shutter,gain,flash_gain,flash_shutter"

if [ "$actual_keys" = "$expected_keys" ]; then
    pass "settings has exactly the fourteen keys, in firmware order"
else
    fail "settings has exactly the fourteen keys, in firmware order" "$actual_keys"
fi

# ── values ───────────────────────────────────────────────────────────────
assert_one_of size "$(json_deep settings size)" \
    "96x96 qqvga qcif hqvga 240x240 qvga cif hvga vga svga xga hd sxga uxga fhd p_hd p_3mp qxga qhd wqxga p_fhd qsxga"
assert_int_in quality "$(json_deep settings quality)" 0 63
assert_int_in brightness "$(json_deep settings brightness)" -2 2
assert_int_in contrast "$(json_deep settings contrast)" -2 2
assert_int_in saturation "$(json_deep settings saturation)" -2 2
assert_int_in effect "$(json_deep settings effect)" 0 6
assert_one_of vflip "$(json_deep settings vflip)" "true false"
assert_one_of hflip "$(json_deep settings hflip)" "true false"
assert_one_of wb "$(json_deep settings wb)" "auto sunny cloudy office home"
assert_one_of aec "$(json_deep settings aec)" "true false"
assert_int_in shutter "$(json_deep settings shutter)" 0 1200
assert_int_in gain "$(json_deep settings gain)" 0 30
assert_int_in flash_gain "$(json_deep settings flash_gain)" 0 30
assert_int_in flash_shutter "$(json_deep settings flash_shutter)" 0 1200

# ── the schema document ──────────────────────────────────────────────────
# GET /camera/params is what a client reads to build a form; it must describe
# the same fourteen keys.
req GET /camera/params
assert_status 200 "GET /camera/params"
assert_content_type application/json

params_keys="$(python3 -c '
import json, sys
data = json.load(open(sys.argv[1]))
print(",".join(data.get("params", {}).keys()))
' "$TMP/body" 2>/dev/null)"

if [ "$params_keys" = "$expected_keys" ]; then
    pass "params describes the same fourteen keys"
else
    fail "params describes the same fourteen keys" "$params_keys"
fi

finish
