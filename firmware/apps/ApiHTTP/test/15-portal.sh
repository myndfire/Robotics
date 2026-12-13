#!/usr/bin/env bash
#
# 15-portal.sh — the captive-portal probes redirect to the dashboard.
#
# WHAT IT CHECKS
#   1. The five operating-system probes (/generate_204, /hotspot-detect.html,
#      /connecttest.txt, /ncsi.txt, /success.txt) answer 302.
#   2. Each Location is http://<Host>/ — the address the client actually used,
#      so the sign-in sheet opens on the setup network and on the LAN alike.
#   3. GET / still serves the HTML dashboard.
#   4. An unknown path still answers 404 with the JSON error body.
#
# WHY IT MATTERS
#   A phone joins the setup network to configure the camera. If the probe
#   answers something other than a redirect, the phone says "no internet" and
#   never opens the setup page.
#
# WHAT IT CHANGES
#   Nothing. Read-only.
#
# PRE-CONDITIONS
#   ApiHTTP running. The probes can be checked over the LAN; joining
#   <id>-Setup and using http://192.168.4.1 checks the portal path itself.
#
# RUN
#   ./15-portal.sh [base-url]
#
# SUCCESS
#   Last line: "19 passed, 0 failed, 0 skipped".
#
# LEAVES BEHIND
#   Nothing changed.
#
# RELATED
#   00-connect.sh, 80-errors.sh (404 contract).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "15 portal"

# The Host header this script used, so the expected Location is exact.
host="${BASE#http://}"
host="${host%%/*}"

for path in /generate_204 /hotspot-detect.html /connecttest.txt /ncsi.txt \
            /success.txt; do
    echo "  -- $path"
    req GET "$path"
    assert_status 302 "GET $path"
    assert_header 'Location' "http://$host/"
    # The same identity header as every other reply, so a host can tell which
    # camera answered the probe.
    assert_header_present 'X-Camera-Id'
done

# The probes must not swallow the routes around them.
req GET /
assert_status 200 "GET /"
assert_content_type text/html

req GET /this-path-does-not-exist
assert_status 404 "GET /this-path-does-not-exist"
assert_json_error not_found "unknown path body"

finish
