#!/usr/bin/env bash
#
# 20-capture.sh — GET /camera/capture returns a real JPEG, with and without
# the flash, and two overlapping captures both complete.
#
# WHAT IT CHECKS
#   1. The response is image/jpeg and starts FF D8 / ends FF D9.
#   2. Content-Length matches the bytes received exactly (the firmware streams
#      the camera buffer, so a mismatch truncates the file).
#   3. The dashboard's cache-buster (?t=...) is ignored, not rejected.
#   4. ?flash=1 captures after the 150 ms LED warm-up.
#   5. An unknown query argument is ignored, not rejected.
#   6. Two simultaneous requests both return complete JPEGs.
#
# WHY IT MATTERS
#   This is the product: a photo. It also exercises the buffer and lock
#   ownership rules that keep two clients from corrupting each other.
#
# WHAT IT CHANGES
#   Nothing persisted. Two frames of light are emitted by the flash test.
#
# PRE-CONDITIONS
#   Camera ready (serial log says "Camera ready"); otherwise expect 503.
#
# RUN
#   ./20-capture.sh [base-url]
#
# SUCCESS
#   Last line: "12 passed, 0 failed, 0 skipped".
#
# LEAVES BEHIND
#   Nothing changed.
#
# RELATED
#   POST /camera/command's snapshot is covered by the client tests and docs.

source "$(dirname "$0")/lib.sh"
init "$@"

echo "20 capture"

# ── one still ────────────────────────────────────────────────────────────
req GET /camera/capture
assert_status 200 "GET /camera/capture"
assert_content_type image/jpeg
assert_jpeg "$TMP/body" "capture"

# Content-Length must describe the JPEG exactly, because the firmware streams
# the camera buffer straight to the socket. A mismatch truncates the file.
declared="$(header 'Content-Length')"
actual="$(body_bytes)"
if [ -n "$declared" ] && [ "$declared" = "$actual" ]; then
    pass "Content-Length matches the body ($actual bytes)"
else
    fail "Content-Length matches the body" "declared=\"$declared\" actual=$actual"
fi

# ── the cache-buster the dashboard appends ───────────────────────────────
req GET '/camera/capture?t=1234567890'
assert_status 200 "GET /camera/capture?t=..."
assert_jpeg "$TMP/body" "cache-busted capture"

# ── flash ────────────────────────────────────────────────────────────────
# The LED stays on for CameraService::FLASH_WARMUP_MS (150 ms) first, so this
# also proves the delay path does not break the frame.
req GET '/camera/capture?flash=1'
assert_status 200 "GET /camera/capture?flash=1"
assert_jpeg "$TMP/body" "flash capture"

# An unknown query argument must be ignored, not rejected. The dashboard
# relies on that.
req GET '/camera/capture?flash=1&nonsense=whatever'
assert_status 200 "GET /camera/capture with an unknown argument"
assert_jpeg "$TMP/body" "capture with unknown argument"

# ── two at once ──────────────────────────────────────────────────────────
# The server handles one request at a time and the second capture waits for
# the capture mutex. Both must still return a complete JPEG, which is what
# the Frame ownership rules exist to guarantee.
curl -sS --connect-timeout 3 --max-time 20 \
     -o "$TMP/par1.jpg" "$BASE/camera/capture" &
pid1=$!
curl -sS --connect-timeout 3 --max-time 20 \
     -o "$TMP/par2.jpg" "$BASE/camera/capture" &
pid2=$!

wait "$pid1" || true
wait "$pid2" || true

assert_jpeg "$TMP/par1.jpg" "first of two parallel captures"
assert_jpeg "$TMP/par2.jpg" "second of two parallel captures"

finish
