#!/usr/bin/env bash
#
# 45-settings-persist.sh — a settings change survives a reboot.
#
# WHAT IT CHECKS
#   1. The current quality and flash_shutter are read.
#   2. Two different values are posted and echoed back.
#   3. POST /reboot answers {"status":"rebooting"}.
#   4. The board comes back within 60 seconds.
#   5. GET /camera/settings reports the values set before the reboot.
#
# WHY IT MATTERS
#   40-settings-write.sh proves the API works, but a RAM-only implementation
#   would pass it. Only a reboot proves the write reached NVS. This is the one
#   script that tests durability.
#
# WHAT IT CHANGES
#   quality and flash_shutter in RAM and NVS; reboots the board.
#
# PRE-CONDITIONS
#   APIHTTP_ALLOW_DESTRUCTIVE=1. If DHCP gives a new address after the reboot,
#   pass it as the argument or in APIHTTP_BASE.
#
# RUN
#   APIHTTP_ALLOW_DESTRUCTIVE=1 ./45-settings-persist.sh [base-url]
#
# SUCCESS
#   "quality after reboot" and "flash_shutter after reboot" equal the values
#   set before it; 10 passed, 0 failed.
#
# LEAVES BEHIND
#   Those two values. Run 90-factory-settings.sh to restore factory values.
#
# RELATED
#   40-settings-write.sh (the live path), 35-factory-settings.sh.

source "$(dirname "$0")/lib.sh"
init "$@"

echo "45 settings (persist across reboot)"

if [ "${APIHTTP_ALLOW_DESTRUCTIVE:-0}" != "1" ]; then
    skip "destructive checks; set APIHTTP_ALLOW_DESTRUCTIVE=1 to run"
    finish
fi

# ── pick values that differ from the current ones ────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (before)"
quality_now="$(json_deep settings quality)"
shutter_now="$(json_deep settings flash_shutter)"

new_quality=11
[ "$quality_now" = "11" ] && new_quality=13
new_shutter=600
[ "$shutter_now" = "600" ] && new_shutter=700

# ── change them ──────────────────────────────────────────────────────────
req_json POST /camera/settings \
    "{\"quality\":$new_quality,\"flash_shutter\":$new_shutter}"
assert_status 200 "POST the two values"
assert_settings_value quality "$new_quality" "reply quality"
assert_settings_value flash_shutter "$new_shutter" "reply flash_shutter"

# ── reboot ───────────────────────────────────────────────────────────────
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

if [ "$recovered" != "1" ]; then
    fail "the board answers again after the reboot" "no response at $BASE"
    finish
fi
pass "the board answers again after the reboot"

# ── the values came back from NVS ────────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (after the reboot)"
assert_settings_value quality "$new_quality" "quality after reboot"
assert_settings_value flash_shutter "$new_shutter" "flash_shutter after reboot"

finish
