#!/usr/bin/env bash
#
# lib.sh — shared helpers for the ApiHTTP hardware tests.
#
# Every test script is a small program built from this file:
#
#   source "$(dirname "$0")/lib.sh"   # load the helpers
#   init "$@"                         # pick the address, wait for the board
#   ... checks ...                    # req / assert_* calls
#   finish                            # print the summary and set the exit code
#
# WHAT IS INSIDE
#
#   Lifecycle
#     init [base-url]        Choose the address: argument, then $APIHTTP_BASE,
#                            then the example default. Creates $TMP, installs
#                            the EXIT trap, and waits for the board to answer.
#     preflight              Six tries, two seconds apart, before giving up with
#                            a checklist. Called by init; not used directly.
#     finish                 Prints "N passed, N failed, N skipped" and exits
#                            0 (all good), 1 (a check failed) or 77 (skipped).
#     cleanup                Optional: a script may define cleanup() and the
#                            EXIT trap calls it to undo a change.
#
#   Requests
#     req METHOD PATH [DATA]        Form/text body. Fills STATUS, $TMP/body,
#                                   $TMP/headers and CURL_EXIT.
#     req_json METHOD PATH [JSON]   JSON body with Content-Type set.
#     req_raw METHOD PATH [DATA]    Raw text body (text/plain), for malformed
#                                   input tests.
#     A failed connection becomes STATUS=000 and is retried once, so one Wi-Fi
#     hiccup is not reported as a firmware failure.
#
#   Conversation
#     body / body_bytes      The response body, or its size.
#     header NAME            First value of a response header.
#
#   JSON
#     json_get KEY           Top-level value; booleans print as true/false.
#     json_deep MEMBER KEY   Value inside an envelope, e.g. settings.quality.
#     json_has KEY           True when the key exists and the body is valid.
#
#   Assertions (each prints PASS or FAIL and counts it)
#     pass / fail / skip
#     assert_status              HTTP status
#     assert_content_type        exact MIME type
#     assert_header / assert_header_present / assert_header_matches
#     assert_body_is / assert_body_has / assert_body_no
#     assert_jpeg                FF D8 ... FF D9
#     assert_int_in              integer inside a range
#     assert_one_of              value from a space-separated list
#     assert_json_error          {"error":"code"}
#     assert_json_value          top-level JSON value
#     assert_settings_value      value inside the {"settings":{...}} envelope
#     assert_settings_match      all keys inside {"settings":{...}} match an object
#     assert_json_has            a key exists in a JSON object
#
# TESTING CONVENTIONS
#   - A script never aborts on a network error. It reports FAIL and carries on,
#     so one broken request does not hide the rest of the run.
#   - Address order: first argument, then $APIHTTP_BASE, then the example
#     default below. The default is a placeholder, not your camera.
#   - Temporary files live in $TMP and are removed by the EXIT trap.
#   - Scripts document themselves with the same sections: WHAT IT CHECKS,
#     WHY IT MATTERS, WHAT IT CHANGES, PRE-CONDITIONS, RUN, SUCCESS,
#     LEAVES BEHIND, RELATED. Keep that style when adding a script.
#   - Exit codes: 0 all passed, 1 a check failed, 2 curl missing,
#     77 skipped on purpose (destructive tests without their flag).
#

DEFAULT_BASE="http://192.168.1.42"

BASE=""
TMP=""
STATUS=""
CURL_EXIT=0
BASE_EXPLICIT=0
NETWORK_ERRORS=0
PASS_COUNT=0
FAIL_COUNT=0
SKIP_COUNT=0

# ── lifecycle ────────────────────────────────────────────────────────────

init() {
    if [ -n "${1-}" ]; then
        BASE="$1"
        BASE_EXPLICIT=1
    elif [ -n "${APIHTTP_BASE-}" ]; then
        BASE="$APIHTTP_BASE"
        BASE_EXPLICIT=1
    else
        BASE="$DEFAULT_BASE"
    fi
    BASE="${BASE%/}"

    TMP="$(mktemp -d)"
    trap _cleanup EXIT

    if ! command -v curl >/dev/null 2>&1; then
        echo "curl is required but was not found in PATH" >&2
        exit 2
    fi

    if [ "$BASE_EXPLICIT" = "1" ]; then
        echo "ApiHTTP tests against $BASE"
    else
        echo "ApiHTTP tests against $BASE  (default address)"
        echo "Pass your camera's own address to change it:"
        echo "  $0 http://<camera-ip>"
    fi
    echo

    preflight
}

# One boot takes about seven seconds from reset to "ApiHTTP ready", so a test
# started right after an upload waits that long before giving up. Port 80
# refuses connections during that window, which curl reports as status 000.
preflight() {
    local attempt=1
    while [ "$attempt" -le 6 ]; do
        STATUS="$(curl -sS -o /dev/null -w '%{http_code}' \
                      --connect-timeout 2 --max-time 4 "$BASE/info" 2>/dev/null)" \
            || STATUS="000"
        if [ "$STATUS" != "000" ]; then
            return 0
        fi
        if [ "$attempt" = 2 ]; then
            echo "  ....  nothing yet; the board may still be booting" >&2
        fi
        [ "$attempt" -lt 6 ] && sleep 2
        attempt=$((attempt + 1))
    done

    cat >&2 <<EOF
Nothing answered at $BASE after six tries.

EOF
    if [ "$BASE_EXPLICIT" = "0" ]; then
        cat >&2 <<EOF
- That is the example address, not necessarily your camera. Pass yours:
  $0 http://<camera-ip>

EOF
    fi
    cat >&2 <<EOF
- Is the board running ApiHTTP? Only this app opens port 80. ApiBLE and the
  demo apps do not, so a board flashed with one of them refuses the connection.
- Did it just restart? The serial log prints "ApiHTTP ready" once the server is
  listening; the Wi-Fi address appears earlier, while port 80 is still closed.
- Is the address current? The serial log prints it at boot, and the router's
  DHCP client list shows it.
EOF
    exit 1
}

_cleanup() {
    # A test script may define cleanup() to undo a destructive change.
    if declare -f cleanup >/dev/null 2>&1; then
        cleanup
    fi
    [ -n "$TMP" ] && rm -rf "$TMP"
}

# ── requests ─────────────────────────────────────────────────────────────

# req METHOD PATH [DATA]
#
# Runs one request and fills STATUS, $TMP/body and $TMP/headers.
# DATA is sent as a form-encoded body, which the firmware accepts.
req() {
    local method="$1" path="$2" data="${3-}"
    local -a args
    args=(-sS -X "$method" -o "$TMP/body" -D "$TMP/headers"
          -w '%{http_code}' --connect-timeout 3 --max-time 15)

    if [ -n "$data" ]; then
        args+=(-d "$data")
    fi

    : >"$TMP/body"
    : >"$TMP/headers"

    CURL_EXIT=0
    STATUS="$(curl "${args[@]}" "$BASE$path" 2>"$TMP/err")" || CURL_EXIT=$?
    [ -n "$STATUS" ] || STATUS="000"
    # One retry, so a single Wi-Fi hiccup does not read as a firmware failure.
    if [ "$STATUS" = "000" ] && { [ "$CURL_EXIT" = 7 ] || [ "$CURL_EXIT" = 28 ]; }; then
        sleep 0.5
        CURL_EXIT=0
        STATUS="$(curl "${args[@]}" "$BASE$path" 2>"$TMP/err")" || CURL_EXIT=$?
        [ -n "$STATUS" ] || STATUS="000"
    fi
    if [ "$STATUS" = "000" ]; then
        NETWORK_ERRORS=$((NETWORK_ERRORS + 1))
    fi
}

# req_raw METHOD PATH [BODY] — same as req(), but the body is sent as
# text/plain, which makes the firmware read it as one raw blob.
req_raw() {
    local method="$1" path="$2" data="${3-}"
    local -a args
    args=(-sS -X "$method" -o "$TMP/body" -D "$TMP/headers"
          -w '%{http_code}' --connect-timeout 3 --max-time 15
          -H 'Content-Type: text/plain')

    if [ -n "$data" ]; then
        args+=(--data-binary "$data")
    fi

    : >"$TMP/body"
    : >"$TMP/headers"

    CURL_EXIT=0
    STATUS="$(curl "${args[@]}" "$BASE$path" 2>"$TMP/err")" || CURL_EXIT=$?
    [ -n "$STATUS" ] || STATUS="000"
    # One retry, so a single Wi-Fi hiccup does not read as a firmware failure.
    if [ "$STATUS" = "000" ] && { [ "$CURL_EXIT" = 7 ] || [ "$CURL_EXIT" = 28 ]; }; then
        sleep 0.5
        CURL_EXIT=0
        STATUS="$(curl "${args[@]}" "$BASE$path" 2>"$TMP/err")" || CURL_EXIT=$?
        [ -n "$STATUS" ] || STATUS="000"
    fi
    if [ "$STATUS" = "000" ]; then
        NETWORK_ERRORS=$((NETWORK_ERRORS + 1))
    fi
}

body()  { cat "$TMP/body"; }
body_bytes() { wc -c <"$TMP/body" | tr -d ' '; }

# req_json METHOD PATH [JSON]
#
# The documented request form: one JSON object body. Same result variables as
# req(), and the same one-retry rule for a dropped connection.
req_json() {
    local method="$1" path="$2" data="${3-}"
    local -a args
    args=(-sS -X "$method" -o "$TMP/body" -D "$TMP/headers"
          -w '%{http_code}' --connect-timeout 3 --max-time 15
          -H 'Content-Type: application/json')

    if [ -n "$data" ]; then
        args+=(--data-binary "$data")
    fi

    : >"$TMP/body"
    : >"$TMP/headers"

    CURL_EXIT=0
    STATUS="$(curl "${args[@]}" "$BASE$path" 2>"$TMP/err")" || CURL_EXIT=$?
    [ -n "$STATUS" ] || STATUS="000"
    if [ "$STATUS" = "000" ] && { [ "$CURL_EXIT" = 7 ] || [ "$CURL_EXIT" = 28 ]; }; then
        sleep 0.5
        CURL_EXIT=0
        STATUS="$(curl "${args[@]}" "$BASE$path" 2>"$TMP/err")" || CURL_EXIT=$?
        [ -n "$STATUS" ] || STATUS="000"
    fi
    if [ "$STATUS" = "000" ]; then
        NETWORK_ERRORS=$((NETWORK_ERRORS + 1))
    fi
}

# header NAME — first value of that response header, or ""
header() {
    sed -n "s/^[[:space:]]*$1:[[:space:]]*//p" "$TMP/headers" \
        | tr -d '\r' | head -1
}

# Why curl could not finish, in words a reader can act on.
_network_reason() {
    case "$CURL_EXIT" in
        6)  echo "host name not found" ;;
        7)  echo "could not connect: no device at that address, or it is off" ;;
        28) echo "timed out: wrong address, or the network isolates clients" ;;
        52) echo "the server closed the connection without replying" ;;
        *)  echo "curl exit $CURL_EXIT" ;;
    esac
}

# ── assertions ───────────────────────────────────────────────────────────

pass() {
    PASS_COUNT=$((PASS_COUNT + 1))
    echo "  PASS  $1"
}

fail() {
    FAIL_COUNT=$((FAIL_COUNT + 1))
    echo "  FAIL  $1"
    if [ -n "${2-}" ]; then
        echo "        got: $2"
    fi
}

skip() {
    SKIP_COUNT=$((SKIP_COUNT + 1))
    echo "  SKIP  $1"
}

assert_status() {
    local want="$1" what="${2:-status}"
    if [ "$STATUS" = "$want" ]; then
        pass "$what: $want"
    elif [ "$STATUS" = "000" ]; then
        fail "$what" "no response from $BASE ($(_network_reason))"
    else
        fail "$what" "HTTP $STATUS, expected $want"
    fi
}

assert_body_is() {
    local want="$1" what="${2:-body}"
    local got
    got="$(body)"
    if [ "$got" = "$want" ]; then
        pass "$what: $want"
    else
        fail "$what" "$got"
    fi
}

assert_body_has() {
    local want="$1" what="${2:-body}"
    if grep -Fq -- "$want" "$TMP/body"; then
        pass "$what: contains \"$want\""
    else
        fail "$what" "$(body)"
    fi
}

assert_body_no() {
    local unwanted="$1" what="${2:-body}"
    if grep -Fq -- "$unwanted" "$TMP/body"; then
        fail "$what must not contain \"$unwanted\"" "$(body)"
    else
        pass "$what: omits \"$unwanted\""
    fi
}

# assert_header NAME EXPECTED — exact match, case-insensitive name.
assert_header() {
    local name="$1" want="$2" got
    got="$(header "$name")"
    if [ "$got" = "$want" ]; then
        pass "$name: $want"
    else
        fail "$name" "\"$got\", expected \"$want\""
    fi
}

# assert_header_matches NAME REGEX
assert_header_matches() {
    local name="$1" regex="$2" got
    got="$(header "$name")"
    if printf '%s' "$got" | grep -Eq "$regex"; then
        pass "$name: matches $regex"
    else
        fail "$name" "\"$got\" does not match $regex"
    fi
}

# assert_header_present NAME
assert_header_present() {
    local name="$1" got
    got="$(header "$name")"
    if [ -n "$got" ]; then
        pass "$name: $got"
    else
        fail "$name" "header missing"
    fi
}

assert_content_type() {
    local want="$1" got
    got="$(header 'Content-Type')"
    case "$got" in
        "$want"|"$want"';'*) pass "Content-Type: $want" ;;
        *) fail "Content-Type" "\"$got\", expected \"$want\"" ;;
    esac
}

# assert_jpeg FILE — a real JPEG starts FF D8 and ends FF D9.
assert_jpeg() {
    local file="$1" what="${2:-payload}" first last
    first="$(od -An -tx1 -N2 "$file" | tr -d ' \n')"
    last="$(tail -c 2 "$file" | od -An -tx1 | tr -d ' \n')"
    if [ "$first" = "ffd8" ] && [ "$last" = "ffd9" ]; then
        pass "$what: JPEG ($(wc -c <"$file" | tr -d ' ') bytes)"
    else
        fail "$what is not a JPEG" "first=$first last=$last"
    fi
}

# assert_int_in NAME VALUE LOW HIGH
assert_int_in() {
    local name="$1" value="$2" low="$3" high="$4"
    case "$value" in
        ''|*[!0-9-]*) fail "$name is an integer" "\"$value\""; return ;;
    esac
    if [ "$value" -ge "$low" ] && [ "$value" -le "$high" ]; then
        pass "$name: $value (allowed $low..$high)"
    else
        fail "$name is in range $low..$high" "$value"
    fi
}

# assert_one_of NAME VALUE ALLOWED... — ALLOWED is a space-separated list.
assert_one_of() {
    local name="$1" value="$2" allowed="$3" candidate
    for candidate in $allowed; do
        if [ "$value" = "$candidate" ]; then
            pass "$name: $value"
            return
        fi
    done
    fail "$name is a known value" "\"$value\", allowed: $allowed"
}

# ── JSON ─────────────────────────────────────────────────────────────────

# json_get KEY — prints the value, or "" when the key is missing.
json_get() {
    python3 -c '
import json, sys
try:
    with open(sys.argv[1]) as handle:
        data = json.load(handle)
except Exception:
    sys.exit(1)
value = data.get(sys.argv[2], "")
# Booleans print as the JSON words true/false so a shell test can compare
# them with the same spellings the API uses.
print("true" if value is True else "false" if value is False else value)
' "$TMP/body" "$1" 2>/dev/null
}

# json_has KEY — true when the key exists and the body is valid JSON.
json_has() {
    python3 -c '
import json, sys
try:
    with open(sys.argv[1]) as handle:
        data = json.load(handle)
except Exception:
    sys.exit(1)
sys.exit(0 if sys.argv[2] in data else 1)
' "$TMP/body" "$1" 2>/dev/null
}

assert_json_has() {
    local key="$1"
    if json_has "$key"; then
        pass "$key: present"
    else
        fail "/info has $key" "missing, or the body is not valid JSON: $(body)"
    fi
}

# json_deep MEMBER KEY — value of KEY inside the object stored under MEMBER.
#
# Used for the JSON envelopes ApiHTTP returns now, e.g.
# {"settings":{...}} and {"params":{...}}. Prints "" when either level is
# missing, so a broken shape fails the assertion instead of the script.
json_deep() {
    python3 -c '
import json, sys
try:
    with open(sys.argv[1]) as handle:
        data = json.load(handle)
except Exception:
    sys.exit(1)
node = data.get(sys.argv[2])
value = node.get(sys.argv[3], "") if isinstance(node, dict) else ""
print("true" if value is True else "false" if value is False else value)
' "$TMP/body" "$1" "$2" 2>/dev/null
}

# assert_json_error CODE [WHAT] — the body is {"error":"CODE"}.
assert_json_error() {
    local want="$1" what="${2:-error code}" got
    got="$(json_get error)"
    if [ "$got" = "$want" ]; then
        pass "$what: $want"
    else
        fail "$what" "\"$got\", expected \"$want\": $(body)"
    fi
}

# assert_json_value KEY WANT [WHAT] — top-level JSON value.
assert_json_value() {
    local key="$1" want="$2" what="${3:-$1}" got
    got="$(json_get "$key")"
    if [ "$got" = "$want" ]; then
        pass "$what: $want"
    else
        fail "$what" "\"$got\", expected \"$want\""
    fi
}

# assert_settings_value KEY WANT [WHAT] — inside the {"settings":{...}} envelope.
assert_settings_value() {
    local key="$1" want="$2" what="${3:-settings.$1}" got
    got="$(json_deep settings "$key")"
    if [ "$got" = "$want" ]; then
        pass "$what: $want"
    else
        fail "$what" "\"$got\", expected \"$want\""
    fi
}

# assert_settings_match JSON [WHAT]
# Every key in the JSON object must equal the matching key inside the
# {"settings":{...}} envelope of the current response body. Extra settings in
# the response are ignored so a partial request can be checked.
assert_settings_match() {
    local want="$1" what="${2:-settings match}" detail
    if detail="$(python3 -c '
import json, sys
want = json.loads(sys.argv[1])
got = json.load(open(sys.argv[2])).get("settings", {})
bad = [f"{k}: got {got.get(k)!r}, expected {v!r}"
       for k, v in want.items() if got.get(k) != v]
if bad:
    print("; ".join(bad))
    sys.exit(1)
' "$want" "$TMP/body" 2>/dev/null)"; then
        pass "$what"
    else
        fail "$what" "${detail:-$(body)}"
    fi
}

# ── summary ──────────────────────────────────────────────────────────────

finish() {
    echo
    printf '%d passed, %d failed, %d skipped\n' \
        "$PASS_COUNT" "$FAIL_COUNT" "$SKIP_COUNT"

    if [ "$NETWORK_ERRORS" -gt 0 ]; then
        echo
        echo "Nothing answered at $BASE."
        if [ "$BASE_EXPLICIT" = "0" ]; then
            echo "That is the example address, not necessarily your camera."
            echo "Read the IP from the serial log, then run:"
            echo "  $0 http://<camera-ip>"
        else
            echo "Check the address, that the board is powered, and that both"
            echo "devices are on the same network."
        fi
    fi

    if [ "$FAIL_COUNT" -gt 0 ]; then
        exit 1
    elif [ "$PASS_COUNT" -eq 0 ] && [ "$SKIP_COUNT" -gt 0 ]; then
        exit 77
    fi
    exit 0
}
