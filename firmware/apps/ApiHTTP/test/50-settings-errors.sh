#!/usr/bin/env bash
#
# 50-settings-errors.sh — the rejection rules of POST /camera/settings.
#
# WHAT IT CHECKS
#   1. Unknown keys answer 400 {"error":"unknown_key"}.
#   2. Out-of-range values answer 400 bad_value: quality 999, brightness -9,
#      shutter 5000, and a non-numeric quality.
#   3. Unknown enum names answer bad_value: size "huge", wb "fluorescent".
#   4. Malformed bodies answer 400 bad_request: text without '=', broken JSON,
#      an empty body.
#   5. Atomicity: a valid key beside an invalid one changes nothing.
#
# WHY IT MATTERS
#   A client that half-applies an update cannot know which half worked. The
#   codec parses into a copy precisely so one typo rejects the whole request.
#   This is the rule most likely to regress when a new key is added.
#
# WHAT IT CHANGES
#   Nothing: every request in this script is rejected, so no cleanup is needed.
#
# PRE-CONDITIONS
#   ApiHTTP running.
#
# RUN
#   ./50-settings-errors.sh [base-url]
#
# SUCCESS
#   Last line: "26 passed, 0 failed, 0 skipped".
#
# LEAVES BEHIND
#   Nothing changed.
#
# RELATED
#   30-settings-read.sh, 40-settings-write.sh.

source "$(dirname "$0")/lib.sh"
init "$@"

echo "50 settings (errors)"

req GET /camera/settings
assert_status 200 "GET /camera/settings (before)"
ORIGINAL="$(body)"

# ── an unknown key ───────────────────────────────────────────────────────
req_json POST /camera/settings '{"exposure":3}'
assert_status 400 "POST an unknown key"
assert_content_type application/json
assert_json_error unknown_key

# ── a value out of range, in both directions ─────────────────────────────
req_json POST /camera/settings '{"quality":999}'
assert_status 400 "quality above 63"
assert_json_error bad_value

req_json POST /camera/settings '{"brightness":-9}'
assert_status 400 "brightness below -2"
assert_json_error bad_value

req_json POST /camera/settings '{"shutter":5000}'
assert_status 400 "shutter above 1200"
assert_json_error bad_value

# ── a value that is not a number ─────────────────────────────────────────
req_json POST /camera/settings '{"quality":"abc"}'
assert_status 400 "quality is not a number"
assert_json_error bad_value

# ── a size or white balance the firmware does not know ───────────────────
req_json POST /camera/settings '{"size":"huge"}'
assert_status 400 "unknown size name"
assert_json_error bad_value

req_json POST /camera/settings '{"wb":"fluorescent"}'
assert_status 400 "unknown white balance"
assert_json_error bad_value

# ── bodies that are not a settings object at all ─────────────────────────
req_raw POST /camera/settings 'malformed'
assert_status 400 "a text token with no equals sign"
assert_json_error bad_request

req_json POST /camera/settings '{"quality":}'
assert_status 400 "JSON that does not parse"
assert_json_error bad_request

req POST /camera/settings
assert_status 400 "an empty body"
assert_json_error bad_request

# ── atomicity ────────────────────────────────────────────────────────────
# A valid key next to an invalid one must not be applied.
req_json POST /camera/settings '{"quality":1,"exposure":3}'
assert_status 400 "a valid key beside an invalid one"
assert_json_error unknown_key

req GET /camera/settings
assert_status 200 "GET /camera/settings (after the rejected updates)"

if [ "$(body)" = "$ORIGINAL" ]; then
    pass "settings are unchanged after every rejected request"
else
    fail "settings are unchanged after every rejected request" \
         "was: $ORIGINAL now: $(body)"
fi

finish
