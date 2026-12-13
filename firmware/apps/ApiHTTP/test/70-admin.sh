#!/usr/bin/env bash
#
# 70-admin.sh — POST /reboot and POST /wifi/reset.
#
# WHAT IT CHECKS
#   1. POST /reboot answers 200 {"status":"rebooting"} before the chip stops.
#   2. The board answers again within 60 seconds.
#   3. uptime_ms restarted, proving it really rebooted rather than retried.
#   4. Optional, with APIHTTP_ALLOW_WIFI_RESET=1: POST /wifi/reset answers
#      {"status":"resetting"} and the board returns to its setup portal.
#
# WHY IT MATTERS
#   Rebooting is how a rename takes effect; a granted grace period that is too
#   short truncates the reply and leaves the client believing it failed. The
#   Wi-Fi reset is the only recovery path for a camera with stale credentials.
#
# WHAT IT CHANGES
#   Reboot: nothing persistent, but the address may change.
#   Wi-Fi reset: erases the saved SSID/password and restarts into the portal.
#
# PRE-CONDITIONS
#   APIHTTP_ALLOW_DESTRUCTIVE=1 (reboot); add APIHTTP_ALLOW_WIFI_RESET=1 only
#   when you are ready to re-enter the Wi-Fi details.
#
# RUN
#   APIHTTP_ALLOW_DESTRUCTIVE=1 ./70-admin.sh [base-url]
#   APIHTTP_ALLOW_DESTRUCTIVE=1 APIHTTP_ALLOW_WIFI_RESET=1 ./70-admin.sh
#
# SUCCESS
#   "uptime_ms restarted" passes; 5 passed, 1 skipped without the Wi-Fi flag.
#
# LEAVES BEHIND
#   A rebooted board on the same address (usually), or the setup portal after
#   a Wi-Fi reset.
#
# RELATED
#   60-identity.sh (rename), 45-settings-persist.sh (other reboot test).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "70 admin"

if [ "${APIHTTP_ALLOW_DESTRUCTIVE:-0}" != "1" ]; then
    skip "destructive checks; set APIHTTP_ALLOW_DESTRUCTIVE=1 to run"
    finish
fi

# ── remember the uptime, to prove the restart ─────────────────────────────
req GET /info
assert_status 200 "GET /info (before the reboot)"
uptime_before="$(json_get uptime_ms)"

# ── reboot ───────────────────────────────────────────────────────────────
# The reply is written before the chip restarts: SystemService waits
# REBOOT_GRACE_MS (250 ms) so the socket can flush. A dropped connection here
# means that grace period is too short.
req POST /reboot
assert_status 200 "POST /reboot"
assert_json_value status rebooting

echo "  ....  waiting for the board to come back"
recovered=0
attempt=0
while [ "$attempt" -lt 30 ]; do
    attempt=$((attempt + 1))
    sleep 2
    code="$(curl -sS -o /dev/null -w '%{http_code}' \
                 --connect-timeout 2 --max-time 3 "$BASE/info" 2>/dev/null || true)"
    if [ "$code" = "200" ]; then
        recovered=1
        break
    fi
done

if [ "$recovered" = "1" ]; then
    pass "the board answers again after the reboot"
else
    fail "the board answers again after the reboot" \
         "no response at $BASE after 60 s; the IP may have changed"
fi

if [ "$recovered" = "1" ]; then
    req GET /info
    uptime_after="$(json_get uptime_ms)"
    if [ -n "$uptime_after" ] && [ "$uptime_after" -lt "$uptime_before" ]; then
        pass "uptime_ms restarted ($uptime_before -> $uptime_after)"
    else
        fail "uptime_ms restarted" "$uptime_before -> $uptime_after"
    fi
fi

# ── Wi-Fi reset ──────────────────────────────────────────────────────────
if [ "${APIHTTP_ALLOW_WIFI_RESET:-0}" != "1" ]; then
    skip "POST /wifi/reset; set APIHTTP_ALLOW_WIFI_RESET=1 to run"
    finish
fi

req POST /wifi/reset
assert_status 200 "POST /wifi/reset"
assert_json_value status resetting

echo
echo "The board is restarting into its setup network."
echo "Reconnect to it as described in README.md, Step 2, then run 00-connect.sh"
echo "with the IP it prints on the serial console."

finish
