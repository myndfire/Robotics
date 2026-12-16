#!/usr/bin/env bash
#
# run_all.sh — run every ApiHTTP test script and print one summary.
#
# Destructive scripts (reboot or rename) are skipped unless
# APIHTTP_ALLOW_DESTRUCTIVE=1, and the
# Wi-Fi reset inside 70-admin.sh needs APIHTTP_ALLOW_WIFI_RESET=1 as well.
#
# Run:  ./run_all.sh [base-url]

set -u

DIR="$(cd "$(dirname "$0")" && pwd)"
BASE="${1:-${APIHTTP_BASE:-http://192.168.1.42}}"

TOTAL_PASS=0
TOTAL_FAIL=0
TOTAL_SKIP=0
FAILED_SCRIPTS=""
SKIPPED_SCRIPTS=""
LINES=""

echo "ApiHTTP test suite against $BASE"
echo

for script in "$DIR"/[0-9][0-9]-*.sh; do
    [ -x "$script" ] || chmod +x "$script"
    name="$(basename "$script" .sh)"
    line=""

    case "$name" in
        45-*|60-*|70-*)
            if [ "${APIHTTP_ALLOW_DESTRUCTIVE:-0}" != "1" ]; then
                line="SKIP  destructive (set APIHTTP_ALLOW_DESTRUCTIVE=1)"
                SKIPPED_SCRIPTS="$SKIPPED_SCRIPTS $name"
                TOTAL_SKIP=$((TOTAL_SKIP + 1))
                printf -v row '%-22s %s\n' "$name" "$line"
                LINES="$LINES$row"
                echo "$name: $line"
                continue
            fi
            ;;
    esac

    echo "── $name ──"

    # Every test starts from the documented default camera settings.
    setup_out="$("$DIR/test_setup.sh" "$BASE" 2>&1)"
    setup_code=$?
    if [ "$setup_code" -ne 0 ]; then
        printf '%s\n' "$setup_out"
        echo "  setup failed (exit $setup_code); test not run"
        echo
        TOTAL_FAIL=$((TOTAL_FAIL + 1))
        line="FAIL  setup exit $setup_code"
        FAILED_SCRIPTS="$FAILED_SCRIPTS $name"
        printf -v row '%-22s %s\n' "$name" "$line"
        LINES="$LINES$row"
        echo "$name: $line"
        continue
    fi

    "$script" "$BASE"
    code=$?
    echo

    case "$code" in
        0)  TOTAL_PASS=$((TOTAL_PASS + 1))
            line="PASS" ;;
        77) TOTAL_SKIP=$((TOTAL_SKIP + 1))
            line="SKIP  no checks ran"
            SKIPPED_SCRIPTS="$SKIPPED_SCRIPTS $name" ;;
        *)  TOTAL_FAIL=$((TOTAL_FAIL + 1))
            line="FAIL  exit $code"
            FAILED_SCRIPTS="$FAILED_SCRIPTS $name" ;;
    esac

    printf -v row '%-22s %s\n' "$name" "$line"
    LINES="$LINES$row"
done

echo "════════════════════════════════════════════════════════════"
echo "Summary"
echo "════════════════════════════════════════════════════════════"
printf '%s' "$LINES"
echo
printf '%d scripts passed, %d failed, %d skipped\n' \
    "$TOTAL_PASS" "$TOTAL_FAIL" "$TOTAL_SKIP"

if [ -n "$FAILED_SCRIPTS" ]; then
    echo "Failed:$FAILED_SCRIPTS"
    exit 1
fi

exit 0
