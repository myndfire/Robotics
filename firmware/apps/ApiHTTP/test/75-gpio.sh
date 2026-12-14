#!/usr/bin/env bash
#
# 75-gpio.sh — the GPIO routes, which mirror the BLE HC00 service.
#
# WHAT IT CHECKS
#   1. GET /gpio/capabilities returns the same protocol document as AC03.
#   2. GET /gpio/state answers ok with a pins array.
#   3. POST /gpio/command validates input: missing id, bad pin, bad mode.
#   4. Camera pins are reserved: writing GPIO 3 answers pin_reserved.
#   5. A free pin can be set, read back, and driven with a timed set.
#
# WHY IT MATTERS
#   The agent can drive GPIO over Wi-Fi only if these routes behave exactly
#   like the BLE ones. The reservation check is the safety net: a client must
#   not be able to steal a pin the camera is using.
#
# WHAT IT CHANGES
#   Drives one free pin high/low and runs one 100 ms timed pulse on it.
#   The pin is returned to LOW at the end. Modes are stored in NVS.
#
# PRE-CONDITIONS
#   ApiHTTP running. The pin defaults to GPIO 40 (the only free pin on the
#   reference board); override with APIHTTP_GPIO_TEST_PIN. If the chosen pin is
#   reserved, the write checks are skipped instead of failing.
#
# RUN
#   ./75-gpio.sh [base-url]
#   APIHTTP_GPIO_TEST_PIN=48 ./75-gpio.sh
#
# SUCCESS
#   Capabilities, state, validation and the reserved-pin check pass; the
#   free-pin checks pass or are skipped with a clear reason.
#
# LEAVES BEHIND
#   GPIO 40 configured as an output, driven LOW. No other pin is touched.
#
# RELATED
#   00-connect.sh, 80-errors.sh, firmware/apps/ApiBLE/PROTOCOL.md (HC00).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "75 gpio"

TEST_PIN="${APIHTTP_GPIO_TEST_PIN:-40}"

# ── capabilities ─────────────────────────────────────────────────────────
req GET /gpio/capabilities
assert_status 200 "GET /gpio/capabilities"
assert_content_type application/json
assert_json_value protocol 1 "protocol"

python3 -c '
import json, sys
data = json.load(open(sys.argv[1]))
ops = set(data.get("ops", []))
required = {"gpio.set", "gpio.get", "gpio.set_mode", "gpio.set_timed", "gpio.state"}
sys.exit(0 if required <= ops else 1)
' "$TMP/body" 2>/dev/null \
    && pass "capabilities lists all five gpio ops" \
    || fail "capabilities lists all five gpio ops" "$(body)"

# ── state ────────────────────────────────────────────────────────────────
req GET /gpio/state
assert_status 200 "GET /gpio/state"
assert_json_value ok true "state ok"
python3 -c '
import json, sys
data = json.load(open(sys.argv[1]))
sys.exit(0 if isinstance(data.get("pins"), list) else 1)
' "$TMP/body" 2>/dev/null \
    && pass "state has a pins array" \
    || fail "state has a pins array" "$(body)"

# ── validation ───────────────────────────────────────────────────────────
req_json POST /gpio/command '{"op":"gpio.state"}'
assert_status 200 "POST without an id"
assert_json_error missing_id

req_json POST /gpio/command '{"id":1,"op":"gpio.get","pin":999}'
assert_status 200 "pin out of range"
assert_json_error invalid_pin

req_json POST /gpio/command '{"id":2,"op":"gpio.set_mode","pin":40,"mode":"sideways"}'
assert_json_error invalid_mode

req_json POST /gpio/command '{"id":3,"op":"gpio.set","pin":3,"value":1}'
assert_status 200 "write to a camera pin"
assert_json_error pin_reserved

# ── a free pin ───────────────────────────────────────────────────────────
req_json POST /gpio/command "{\"id\":10,\"op\":\"gpio.set_mode\",\"pin\":$TEST_PIN,\"mode\":\"out\"}"
if [ "$(json_get error)" = "pin_reserved" ]; then
    skip "free pin $TEST_PIN is reserved here; set APIHTTP_GPIO_TEST_PIN"
    finish
fi
assert_status 200 "configure the test pin"
assert_json_value ok true "configure ok"

req_json POST /gpio/command "{\"id\":11,\"op\":\"gpio.set\",\"pin\":$TEST_PIN,\"value\":1}"
assert_status 200 "drive the pin high"
assert_json_value ok true "set ok"

req_json POST /gpio/command "{\"id\":12,\"op\":\"gpio.get\",\"pin\":$TEST_PIN}"
assert_status 200 "read the pin"
assert_json_value value 1 "read back"

req_json POST /gpio/command "{\"id\":13,\"op\":\"gpio.set_timed\",\"pin\":$TEST_PIN,\"value\":1,\"duration_ms\":100,\"final_value\":0}"
assert_status 200 "timed set"
assert_json_value ok true "timed ok"

sleep 0.4
req_json POST /gpio/command "{\"id\":14,\"op\":\"gpio.get\",\"pin\":$TEST_PIN}"
assert_json_value value 0 "final value after the timer"

req_json POST /gpio/command "{\"id\":15,\"op\":\"gpio.set\",\"pin\":$TEST_PIN,\"value\":0}"
assert_json_value ok true "pin returned to LOW"

finish
