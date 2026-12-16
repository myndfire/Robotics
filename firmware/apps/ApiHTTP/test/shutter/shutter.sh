#!/usr/bin/env bash
#
# shutter.sh — does changing the manual shutter setting change the photo?
#
# WHAT IT CHECKS
#   1. POST /camera/settings accepts all fourteen settings explicitly on every
#      iteration with only shutter changed (100, then 200, then 300), and both
#      the POST reply and GET read-back match the complete requested settings.
#   2. Each GET /camera/capture returns a complete JPEG.
#   3. The three JPEGs are saved as shutter-100.jpg, shutter-200.jpg and
#      shutter-300.jpg next to this script.
#   4. File size, SHA-256 and mean brightness are printed so you can see
#      whether increasing the shutter brightens the picture.
#
# WHY IT MATTERS
#   Shutter is only effective when AEC is off. A bug in applying the setting,
#   or a command that is silently ignored, looks like a normal photo until the
#   three frames are compared side by side.
#
# WHAT IT CHANGES
#   aec, gain and shutter in RAM and NVS while the test runs. The original
#   settings are posted back when the script exits.
#
# PRE-CONDITIONS
#   ApiHTTP running and the camera ready. Run ../test_setup.sh first when
#   running this script on its own; run_all.sh does not include this folder.
#
# RUN
#   ./shutter.sh [base-url]
#   APIHTTP_BASE=http://192.168.1.16 ./shutter.sh
#
# SUCCESS
#   Settings and capture checks pass; the comparison table shows whether
#   brightness rises from 100 to 200 to 300. The comparison is printed for
#   inspection, not scored as a pass or fail.
#
# LEAVES BEHIND
#   shutter-100.jpg, shutter-200.jpg, shutter-300.jpg in this folder; camera
#   settings restored to their previous values.
#
# RELATED
#   ../test_setup.sh, ../20-capture.sh, ../40-settings-write.sh.

source "$(dirname "$0")/../lib.sh"
init "$@"

echo "shutter test"

OUT="$(cd "$(dirname "$0")" && pwd)"
FIXED_GAIN=20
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

# Complete fourteen-key settings object: only shutter varies.
settings_json() {
    cat <<EOF
{"size":"qvga","quality":20,"brightness":0,"contrast":0,"saturation":0,"effect":0,"vflip":true,"hflip":false,"wb":"auto","aec":false,"shutter":$1,"gain":$FIXED_GAIN,"flash_gain":20,"flash_shutter":800}
EOF
}

# ── one photo per shutter value ──────────────────────────────────────────
for shutter in 100 200 300; do
    echo "  -- shutter=$shutter"
    expected="$(settings_json "$shutter")"

    req_json POST /camera/settings "$expected"
    assert_status 200 "POST shutter=$shutter with all fourteen settings"
    assert_settings_match "$expected" "POST reply matches all fourteen requested settings"

    req GET /camera/settings
    assert_status 200 "GET /camera/settings (shutter=$shutter)"
    assert_settings_match "$expected" "GET read-back matches all fourteen requested settings"

    req GET /camera/capture
    assert_status 200 "GET /camera/capture (shutter=$shutter)"
    assert_content_type image/jpeg
    assert_jpeg "$TMP/body" "shutter=$shutter capture"
    if [ "$STATUS" = "200" ]; then
        cp "$TMP/body" "$OUT/shutter-$shutter.jpg"
    fi
done

# ── compare the three photos ─────────────────────────────────────────────
echo
echo "  comparison"
python3 - "$OUT/shutter-100.jpg" "$OUT/shutter-200.jpg" \
          "$OUT/shutter-300.jpg" <<'PY'
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile

paths = sys.argv[1:4]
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

for path in paths:
    if not os.path.exists(path):
        rows.append((path, None, None, None))
        continue
    data = open(path, "rb").read()
    digest = hashlib.sha256(data).hexdigest()[:12]
    rows.append((os.path.basename(path), len(data), mean_luma(path), digest))

print(f"  {'photo':<18} {'bytes':>8} {'mean luma':>10}  sha256")
means = []
for name, size, luma, digest in rows:
    luma_text = "n/a" if luma is None else f"{luma:.1f}"
    size_text = "n/a" if size is None else str(size)
    digest_text = "n/a" if digest is None else digest
    print(f"  {name:<18} {size_text:>8} {luma_text:>10}  {digest_text}")
    if luma is not None:
        means.append(luma)

if len(means) == len(paths):
    print(f"  change 100->200: {means[1] - means[0]:+.1f}, "
          f"200->300: {means[2] - means[1]:+.1f}, "
          f"100->300: {means[2] - means[0]:+.1f}")
    if means[0] < means[1] < means[2]:
        trend = "brightness rises with shutter"
    elif means[0] > means[1] > means[2]:
        trend = "brightness falls with shutter"
    else:
        trend = "brightness does not change monotonically with shutter"
    print(f"  verdict {trend}")
else:
    print("  note    mean luma unavailable (sips missing or unreadable image)")

print("  hashes  " + ("all different" if len({r[3] for r in rows if r[3]}) == len(paths)
                     else "some photos identical"))
PY

finish
