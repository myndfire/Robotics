#!/usr/bin/env bash
#
# 80-errors.sh — the 404 contract.
#
# WHAT IT CHECKS
#   1. GET /nope answers 404 with {"error":"not_found"} and the usual headers.
#   2. Right path, wrong method: POST/PUT /info, DELETE /camera/settings and
#      GET /reboot all answer the same 404 (WebServer finds no handler).
#   3. A deeper path (/camera/capture/extra) is not matched by prefix.
#   4. The body is JSON, never a bare "Not found: /info" page, so a host can
#      tell a typo from an unreachable camera.
#
# WHY IT MATTERS
#   Clients parse the body to decide whether to retry, fix the URL, or alert.
#   A bare HTML 404 breaks that logic even though the status code is right.
#
# WHAT IT CHANGES
#   Nothing. Read-only.
#
# PRE-CONDITIONS
#   ApiHTTP running.
#
# RUN
#   ./80-errors.sh [base-url]
#
# SUCCESS
#   Last line: "14 passed, 0 failed, 0 skipped".
#
# LEAVES BEHIND
#   Nothing changed.
#
# RELATED
#   00-connect.sh (headers on success and failure).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "80 errors"

# ── unknown path ─────────────────────────────────────────────────────────
req GET /nope
assert_status 404 "GET /nope"
assert_content_type application/json
assert_json_error not_found
assert_header_present 'X-Camera-Id'

# ── right path, wrong method ─────────────────────────────────────────────
# /info is registered for GET only, so WebServer finds no handler and falls
# through to the 404 handler.
req POST /info
assert_status 404 "POST /info"
assert_json_error not_found

req PUT /info
assert_status 404 "PUT /info"
assert_json_error not_found

req DELETE /camera/settings
assert_status 404 "DELETE /camera/settings"
assert_json_error not_found

# ── right path, wrong method, on a POST-only route ───────────────────────
req GET /reboot
assert_status 404 "GET /reboot"
assert_json_error not_found

# ── deep path ────────────────────────────────────────────────────────────
req GET /camera/capture/extra
assert_status 404 "GET /camera/capture/extra"
assert_json_error not_found

finish
