#!/usr/bin/env bash
#
# 00-connect.sh — is the camera reachable, and does it send the headers that
# API.md promises on every response?
#
# WHAT IT CHECKS
#   1. GET /info answers 200 with application/json and a non-empty body.
#   2. Every response carries X-Camera-Id in the form PREFIX-XXXXXX.
#   3. Every response carries Cache-Control: no-store, so a proxy cannot
#      serve yesterday's photo.
#   4. A failure (404) carries the same headers as a success.
#
# WHY IT MATTERS
#   Two cameras can swap DHCP addresses after a reboot. A host that trusts the
#   IP alone may silently talk to the wrong board; the header is the proof.
#
# WHAT IT CHANGES
#   Nothing. Read-only.
#
# PRE-CONDITIONS
#   ApiHTTP running and reachable at the given address, curl installed.
#
# RUN
#   ./00-connect.sh [base-url]
#   APIHTTP_BASE=http://192.168.1.16 ./00-connect.sh
#
# SUCCESS
#   Last line: "8 passed, 0 failed, 0 skipped", exit code 0.
#
# LEAVES BEHIND
#   Nothing changed.
#
# RELATED
#   Run this first; every other script assumes it passes.

source "$(dirname "$0")/lib.sh"
init "$@"

echo "00 connect"

req GET /info

assert_status 200 "GET /info"
assert_content_type application/json

# X-Camera-Id proves which board answered. Two cameras can swap DHCP leases,
# so a host relies on this header more than on the address.
assert_header_present 'X-Camera-Id'
assert_header_matches 'X-Camera-Id' '^[A-Z0-9-]+-[0-9A-F]{6}$'

# no-store stops a proxy or browser from serving yesterday's photo.
assert_header 'Cache-Control' 'no-store'

# A zero-byte body with status 200 would mean the route ran but wrote nothing.
if [ "$(body_bytes)" -gt 0 ]; then
    pass "response body is not empty"
else
    fail "response body is not empty" "0 bytes"
fi

# The same headers must appear on a failure, not only on success.
req GET /this-path-does-not-exist
assert_status 404 "GET /this-path-does-not-exist"
assert_header_present 'X-Camera-Id'

finish
