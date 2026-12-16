#!/usr/bin/env bash
#
# brightness.sh — does changing the brightness setting change the photo?
#
# WHAT IT CHECKS
#   1. POST /camera/settings accepts all fourteen settings explicitly on every
#      iteration with only brightness changed (-2, -1, 0, 1, 2), and both the
#      POST reply and GET read-back match the complete requested settings.
#   2. Each GET /camera/capture returns a complete JPEG.
#   3. The five JPEGs are saved next to this script as brightness-minus2.jpg,
#      brightness-minus1.jpg, brightness-zero.jpg, brightness-plus1.jpg and
#      brightness-plus2.jpg.
#   4. File size, SHA-256 and mean brightness are printed so you can see
#      whether increasing the brightness setting brightens the picture.
#
# WHY IT MATTERS
#   Brightness is a sensor image control, not an exposure control. With AEC
#   and AGC off and fixed gain/shutter, the exposure cannot compensate for the
#   setting, so a bug in applying brightness, or a stale queued frame, shows
#   up as a picture that does not get brighter.
#
# WHAT IT CHANGES
#   brightness, aec, gain and shutter in RAM and NVS while the test runs. The
#   original settings are posted back when the script exits.
#
# PRE-CONDITIONS
#   ApiHTTP running and the camera ready. Run ../test_setup.sh first when
#   running this script on its own; run_all.sh does not include this folder.
#
# RUN
#   ./brightness.sh [base-url]
#   APIHTTP_BASE=http://192.168.1.16 ./brightness.sh
#
# SUCCESS
#   Settings and capture checks pass; the comparison table shows whether
#   brightness rises from -2 to 2. The comparison is printed for inspection,
#   not scored as a pass or fail.
#
# LEAVES BEHIND
#   brightness-minus2.jpg, brightness-minus1.jpg, brightness-zero.jpg,
#   brightness-plus1.jpg, brightness-plus2.jpg in this folder; camera settings
#   restored to their previous values.
#
# RELATED
#   ../test_setup.sh, shutter/shutter.sh, ../20-capture.sh,
#   ../40-settings-write.sh.

source "$(dirname "$0")/../lib.sh"
init "$@"

echo "brightness test"

OUT="$(cd "$(dirname "$0")" && pwd)"
FIXED_GAIN=20
FIXED_SHUTTER=200
ORIGINAL_SETTINGS=""

# Restore whatever the camera had before this script, even on failure.
cleanup() {
    if [ -n "$ORIGINAL_SETTINGS" ]; then
        req_json POST /camera/settings "$ORIGINAL_SETTINGS" >/dev/null 2>&1 || true
    fi
}

# ── remember the starting state ──────────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (before)"
if [ "$STATUS" = "200" ]; then
    ORIGINAL_SETTINGS="$(body)"
fi

# Complete fourteen-key settings object: only brightness varies.
settings_json() {
    cat <<EOF
{"size":"qvga","quality":20,"brightness":$1,"contrast":0,"saturation":0,"effect":0,"vflip":true,"hflip":false,"wb":"auto","aec":false,"shutter":$FIXED_SHUTTER,"gain":$FIXED_GAIN,"flash_gain":20,"flash_shutter":800}
EOF
}

# ── one photo per brightness value ───────────────────────────────────────
for brightness in -2 -1 0 1 2; do
    case "$brightness" in
        -2) suffix="minus2" ;;
        -1) suffix="minus1" ;;
         0) suffix="zero" ;;
         1) suffix="plus1" ;;
         2) suffix="plus2" ;;
    esac
    echo "  -- brightness=$brightness"
    expected="$(settings_json "$brightness")"

    req_json POST /camera/settings "$expected"
    assert_status 200 "POST brightness=$brightness with all fourteen settings"
    assert_settings_match "$expected" "POST reply matches all fourteen requested settings"

    req GET /camera/settings
    assert_status 200 "GET /camera/settings (brightness=$brightness)"
    assert_settings_match "$expected" "GET read-back matches all fourteen requested settings"

    req GET /camera/capture
    assert_status 200 "GET /camera/capture (brightness=$brightness)"
    assert_content_type image/jpeg
    assert_jpeg "$TMP/body" "brightness=$brightness capture"
    if [ "$STATUS" = "200" ]; then
        cp "$TMP/body" "$OUT/brightness-$suffix.jpg"
    fi
done

# ── compare the five photos ──────────────────────────────────────────────
echo
echo "  comparison"
python3 - "$OUT/brightness-minus2.jpg" "$OUT/brightness-minus1.jpg" \
          "$OUT/brightness-zero.jpg" "$OUT/brightness-plus1.jpg" \
          "$OUT/brightness-plus2.jpg" <<'PY'
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile

values = [-2, -1, 0, 1, 2]
paths = sys.argv[1:6]
rows = []

def mean_luma(path):
    if not shutil.which("sips"):
        return None
    with tempfile.TemporaryDirectory() as tmp:
        bmp = os.path.join(tmp, "frame.bmp")
        try:
            subprocess.run(
                ["sips", "-s", "format", "bmp", path, "--out", bmp],
                check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            )
            data = open(bmp, "rb").read()
        except Exception:
            return None
    offset = struct.unpack_from("<I", data, 10)[0]
    width = struct.unpack_from("<i", data, 18)[0]
    height = abs(struct.unpack_from("<i", data, 22)[0])
    bpp = struct.unpack_from("<H", data, 28)[0]
    if width <= 0 or height <= 0 or bpp not in (24, 32):
        return None
    step = bpp // 8
    row_size = ((bpp * width + 31) // 32) * 4
    total = 0.0
    count = width * height
    for y in range(height):
        row = data[offset + y * row_size:offset + y * row_size + row_size]
        for x in range(width):
            b = row[x * step]
            g = row[x * step + 1]
            r = row[x * step + 2]
            total += 0.299 * r + 0.587 * g + 0.114 * b
    return total / count if count else None

for value, path in zip(values, paths):
    if not os.path.exists(path):
        rows.append((value, os.path.basename(path), None, None, None))
        continue
    data = open(path, "rb").read()
    digest = hashlib.sha256(data).hexdigest()[:12]
    rows.append((value, os.path.basename(path), len(data), mean_luma(path), digest))

print(f"  {'photo':<22} {'value':>5} {'bytes':>8} {'mean luma':>10}  sha256")
means = []
for value, name, size, luma, digest in rows:
    luma_text = "n/a" if luma is None else f"{luma:.1f}"
    size_text = "n/a" if size is None else str(size)
    digest_text = "n/a" if digest is None else digest
    print(f"  {name:<22} {value:>5} {size_text:>8} {luma_text:>10}  {digest_text}")
    if luma is not None:
        means.append(luma)

if len(means) == len(paths):
    steps = ", ".join(
        f"{values[i]:+d}->{values[i + 1]:+d}: {means[i + 1] - means[i]:+.1f}"
        .replace("+0", "0")
        for i in range(len(values) - 1)
    )
    print(f"  change  {steps}, -2->+2: {means[-1] - means[0]:+.1f}")
    if all(means[i] < means[i + 1] for i in range(len(means) - 1)):
        trend = "brightness rises with brightness setting"
    elif all(means[i] > means[i + 1] for i in range(len(means) - 1)):
        trend = "brightness falls with brightness setting"
    else:
        trend = "brightness does not change monotonically with brightness setting"
    print(f"  verdict {trend}")
else:
    print("  note    mean luma unavailable (sips missing or unreadable image)")

print("  hashes  " + ("all different" if len({r[4] for r in rows if r[4]}) == len(paths)
                     else "some photos identical"))
PY

finish
