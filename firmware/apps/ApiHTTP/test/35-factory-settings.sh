#!/usr/bin/env bash
#
# 35-factory-settings.sh — POST /camera/factory_settings writes the factory
# values to NVS without changing the running camera.
#
# WHAT IT CHECKS
#   1. A non-default quality is applied first, so "unchanged" means something.
#   2. POST /camera/factory_settings answers 200 with
#      {"factory_settings":{...},"applied":false,"reboot_required":true}.
#   3. The factory record contains the documented values (quality 20, ...).
#   4. The running camera still reports the non-default quality afterwards.
#   5. Optional, with APIHTTP_ALLOW_DESTRUCTIVE=1: after a reboot the camera
#      reports the factory values, proving they reached NVS.
#
# WHY IT MATTERS
#   90-factory-settings.sh applies factory values immediately; this route only
#   stages them. A field technician can queue a factory reset during a normal
#   session and have it take effect at the next planned restart.
#
# WHAT IT CHANGES
#   NVS "cam" becomes the factory record. Runtime values stay as they were.
#   With the destructive flag, the board also reboots.
#
# PRE-CONDITIONS
#   ApiHTTP running. Destructive flag only for the reboot proof.
#
# RUN
#   ./35-factory-settings.sh [base-url]
#   APIHTTP_ALLOW_DESTRUCTIVE=1 ./35-factory-settings.sh [base-url]
#
# SUCCESS
#   200 and "runtime quality after the call" equal to the value set in step 1;
#   10 passed, 1 skipped (or 15 passed with the flag).
#
# LEAVES BEHIND
#   Runtime keeps the temporary quality; NVS holds factory values. Run
#   90-factory-settings.sh when you want the runtime back on them.
#
# RELATED
#   90-factory-settings.sh (applies factory values now).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "35 factory settings (store only, no apply)"

# ── make the live value differ from the default ──────────────────────────
# Without this the "runtime unchanged" check would pass even if the route
# wrongly applied the defaults.
req GET /camera/settings
assert_status 200 "GET /camera/settings (before)"
quality_now="$(json_deep settings quality)"
live_quality=55
[ "$quality_now" = "55" ] && live_quality=54

req_json POST "/camera/settings" "{\"quality\":$live_quality}"
assert_status 200 "POST a non-default quality ($live_quality)"
assert_settings_value quality "$live_quality" "live quality"

# ── store the factory values ─────────────────────────────────────────────
req POST /camera/factory_settings
assert_status 200 "POST /camera/factory_settings"
assert_content_type application/json

assert_json_value applied false "applied"
assert_json_value reboot_required true "reboot_required"

stored_quality="$(json_deep factory_settings quality)"
if [ "$stored_quality" = "20" ]; then
    pass "factory quality: 20"
else
    fail "factory quality: 20" "$(body)"
fi

# ── the camera was not disturbed ─────────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (after)"
assert_settings_value quality "$live_quality" "runtime quality after the call"

# ── optional proof that the next boot reads the stored defaults ──────────
if [ "${APIHTTP_ALLOW_DESTRUCTIVE:-0}" != "1" ]; then
    skip "reboot proof; set APIHTTP_ALLOW_DESTRUCTIVE=1 to reboot and check"
    echo "  note  runtime still reports quality=$live_quality; NVS now holds the factory settings"
    finish
fi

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

req GET /camera/settings
assert_status 200 "GET /camera/settings (after the reboot)"
assert_settings_value quality 20 "quality after reboot"

finish
