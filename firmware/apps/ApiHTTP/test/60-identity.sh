#!/usr/bin/env bash
#
# 60-identity.sh — GET /config and POST /config: the naming rules, and the
# reboot that a rename requires.
#
# WHAT IT CHECKS
#   1. GET /config is JSON with id, prefix and hostname.
#   2. The id is PREFIX-XXXXXX and the hostname is the lower-case id.
#   3. Rejected prefixes answer 400: empty, leading/trailing hyphen, too long,
#      underscore, space.
#   4. A valid rename is upper-cased and reports reboot_required true.
#   5. X-Camera-Id keeps the old id until the reboot, as documented.
#   6. The original prefix is restored at the end, and the restore is printed.
#
# WHY IT MATTERS
#   The name is how a person finds a camera in a router list. A wrong prefix
#   rule or a stale header makes a fleet inventory disagree with the hardware.
#
# WHAT IT CHANGES
#   Renames the camera and restores it. The setup network name and DHCP
#   hostname only follow after a reboot.
#
# PRE-CONDITIONS
#   APIHTTP_ALLOW_DESTRUCTIVE=1. Reboot afterwards if you care about the
#   network name following the restored prefix.
#
# RUN
#   APIHTTP_ALLOW_DESTRUCTIVE=1 ./60-identity.sh [base-url]
#
# SUCCESS
#   "original prefix restored" passes; 26 passed, 0 failed.
#
# LEAVES BEHIND
#   Same prefix as before the run; a reboot may still be pending.
#
# RELATED
#   70-admin.sh (the reboot itself).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "60 identity"

if [ "${APIHTTP_ALLOW_DESTRUCTIVE:-0}" != "1" ]; then
    skip "destructive checks; set APIHTTP_ALLOW_DESTRUCTIVE=1 to run"
    finish
fi

# ── read the current identity ────────────────────────────────────────────
req GET /config
assert_status 200 "GET /config"
assert_content_type application/json

current_id="$(json_get id)"
current_prefix="$(json_get prefix)"
current_hostname="$(json_get hostname)"
suffix="${current_id##*-}"

if printf '%s' "$current_id" | grep -Eq '^[A-Z0-9-]+-[0-9A-F]{6}$'; then
    pass "id looks like PREFIX-XXXXXX ($current_id)"
else
    fail "id looks like PREFIX-XXXXXX" "$current_id"
fi

lower_id="$(printf '%s' "$current_id" | tr 'A-Z' 'a-z')"
if [ "$current_hostname" = "$lower_id" ]; then
    pass "hostname is the lower-case id ($current_hostname)"
else
    fail "hostname is the lower-case id" "\"$current_hostname\" vs \"$lower_id\""
fi

if [ -n "$current_prefix" ] && [ "${current_id%-*}" = "$current_prefix" ]; then
    pass "prefix is the part before the suffix ($current_prefix)"
else
    fail "prefix is the part before the suffix" "prefix=\"$current_prefix\" id=\"$current_id\""
fi

# ── rejected prefixes ────────────────────────────────────────────────────
# None of these change anything, so they are safe on any board.
req_json POST /config '{"prefix":""}'
assert_status 400 "an empty prefix"
assert_json_error bad_request

req_json POST /config '{"prefix":"-LEADING"}'
assert_status 400 "a leading hyphen"
assert_json_error bad_value

req_json POST /config '{"prefix":"TRAILING-"}'
assert_status 400 "a trailing hyphen"
assert_json_error bad_value

req_json POST /config '{"prefix":"ABCDEFGHIJKLMN"}'
assert_status 400 "a 14-character prefix (limit is 12)"
assert_json_error bad_value

req_json POST /config '{"prefix":"under_score"}'
assert_status 400 "an underscore"
assert_json_error bad_value

req_json POST /config '{"prefix":"has space"}'
assert_status 400 "a space"
assert_json_error bad_value

# ── a valid rename ───────────────────────────────────────────────────────
req_json POST /config '{"prefix":"garage"}'
assert_status 200 "POST prefix=garage"
assert_json_value id "GARAGE-$suffix"
assert_json_value prefix GARAGE
assert_json_value reboot_required true

# The prefix is normalised to upper case and the suffix never changes.
req GET /config
assert_status 200 "GET /config after the rename"

if [ "$(json_get prefix)" = "GARAGE" ]; then
    pass "prefix was upper-cased (GARAGE)"
else
    fail "prefix was upper-cased" "$(json_get prefix)"
fi

lower_suffix="$(printf '%s' "$suffix" | tr 'A-Z' 'a-z')"
if [ "$(json_get hostname)" = "garage-$lower_suffix" ]; then
    pass "hostname follows the new prefix, lower case"
else
    fail "hostname follows the new prefix" \
         "$(json_get hostname), expected garage-$lower_suffix"
fi

# Documented consequence (API.md, POST /config): until the reboot, the header
# still carries the old id, because the network name only changes on connect.
req GET /info
if [ "$(header 'X-Camera-Id')" = "$current_id" ]; then
    pass "X-Camera-Id still reports the old id until the reboot"
else
    fail "X-Camera-Id still reports the old id until the reboot" \
         "$(header 'X-Camera-Id')"
fi

# ── put the original name back, and say so ───────────────────────────────
req_json POST /config "{\"prefix\":\"$current_prefix\"}"
if [ "$STATUS" = "200" ]; then
    pass "original prefix restored ($current_prefix)"
else
    fail "original prefix restored" "HTTP $STATUS; rename the camera by hand"
fi

finish
