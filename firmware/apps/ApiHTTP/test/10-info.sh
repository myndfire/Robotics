#!/usr/bin/env bash
#
# 10-info.sh — GET /info: every documented field exists and holds a sane value.
#
# WHAT IT CHECKS
#   1. All thirteen fields are present: id, ip, mac, rssi, channel,
#      ap_clients, uptime_ms, free_heap, psram_free, frame_size, quality,
#      firmware (and ap_ip).
#   2. ip is a dotted IPv4 address and mac is colon-separated hex.
#   3. ap_ip is the fixed setup address 192.168.4.1.
#   4. rssi, channel, ap_clients, heap and quality values are inside the
#      ranges the firmware can produce.
#   5. The id in the body matches the X-Camera-Id header.
#   6. uptime_ms still increases one second later, so a reboot detector can
#      rely on it.
#
# WHY IT MATTERS
#   /info is how a host finds a camera whose address changed and how a person
#   checks signal and memory. A field that silently disappears breaks both.
#
# WHAT IT CHANGES
#   Nothing. Read-only.
#
# PRE-CONDITIONS
#   ApiHTTP running; no flags.
#
# RUN
#   ./10-info.sh [base-url]
#   APIHTTP_BASE=http://192.168.1.16 ./10-info.sh
#
# SUCCESS
#   Last line: "28 passed, 0 failed, 0 skipped".
#
# LEAVES BEHIND
#   Nothing changed.
#
# RELATED
#   00-connect.sh (reachability), 30-settings-read.sh (settings values).

source "$(dirname "$0")/lib.sh"
init "$@"

echo "10 info"

req GET /info
assert_status 200 "GET /info"
assert_content_type application/json

for key in id ip mac rssi channel ap_clients uptime_ms free_heap psram_free \
           frame_size quality firmware; do
    assert_json_has "$key"
done

# The id in the body and the id in the header must agree, or a host that
# trusts one and logs the other gets two different answers for one board.
body_id="$(json_get id)"
header_id="$(header 'X-Camera-Id')"
if [ -n "$body_id" ] && [ "$body_id" = "$header_id" ]; then
    pass "id matches X-Camera-Id ($body_id)"
else
    fail "id matches X-Camera-Id" "body=\"$body_id\" header=\"$header_id\""
fi

ip="$(json_get ip)"
if printf '%s' "$ip" | grep -Eq '^[0-9]{1,3}(\.[0-9]{1,3}){3}$'; then
    pass "ip is a dotted IPv4 address ($ip)"
else
    fail "ip is a dotted IPv4 address" "\"$ip\""
fi

# The setup access point is the entry point that works at every site, so its
# address is fixed by WifiStation::SETUP_AP_IP and must not drift.
ap_ip="$(json_get ap_ip)"
if [ "$ap_ip" = "192.168.4.1" ]; then
    pass "ap_ip is the fixed setup address ($ap_ip)"
elif [ -z "$ap_ip" ]; then
    fail "ap_ip is present" "missing; the firmware is older than this test"
else
    fail "ap_ip is the fixed setup address" "$ap_ip, expected 192.168.4.1"
fi

mac="$(json_get mac)"
if printf '%s' "$mac" | grep -Eq '^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$'; then
    pass "mac is colon-separated hex ($mac)"
else
    fail "mac is colon-separated hex" "\"$mac\""
fi

assert_int_in rssi "$(json_get rssi)" -100 0
# The AP follows the station channel. 0 means the radio reports none yet.
assert_int_in channel "$(json_get channel)" 0 14
# WifiStation::AP_MAX_CLIENTS is 2.
assert_int_in ap_clients "$(json_get ap_clients)" 0 2
assert_int_in uptime_ms "$(json_get uptime_ms)" 0 999999999999
assert_int_in free_heap "$(json_get free_heap)" 1 10000000
assert_int_in psram_free "$(json_get psram_free)" 0 10000000
assert_int_in quality "$(json_get quality)" 0 63

assert_one_of frame_size "$(json_get frame_size)" \
    "96x96 qqvga qcif hqvga 240x240 qvga cif hvga vga svga xga hd sxga uxga fhd p_hd p_3mp qxga qhd wqxga p_fhd qsxga"

firmware="$(json_get firmware)"
if [ -n "$firmware" ]; then
    pass "firmware is \"$firmware\""
else
    fail "firmware is not empty" "\"$firmware\""
fi

# uptime_ms must keep moving. A frozen value means the counter is wrong, and
# a host that watches reboots by uptime would miss them.
first_uptime="$(json_get uptime_ms)"
sleep 1
req GET /info
second_uptime="$(json_get uptime_ms)"
if [ -n "$first_uptime" ] && [ -n "$second_uptime" ] \
   && [ "$second_uptime" -gt "$first_uptime" ]; then
    pass "uptime_ms is increasing ($first_uptime -> $second_uptime)"
else
    fail "uptime_ms is increasing" "$first_uptime -> $second_uptime"
fi

finish
