#!/usr/bin/env bash
#
# flash_gain.sh — does changing flash_gain change a photo taken with the LED?
#
# WHAT IT CHECKS
#   1. On every iteration all fourteen camera settings are sent explicitly
#      with only flash_gain changed (0, 5, 10, 15, 20, 25, 30). Both the POST
#      reply and GET read-back match the complete requested settings.
#   2. The flash is held on for each capture: flash_on applies the flash
#      exposure pair (fixed flash_shutter and the requested flash_gain) and
#      lights the LED; flash_off restores the previous exposure and LED.
#   3. Each GET /camera/capture returns a complete JPEG.
#   4. The seven JPEGs are saved as flash-gain-0.jpg ... flash-gain-30.jpg
#      next to this script.
#   5. File size, SHA-256 and mean brightness are printed so you can see
#      whether increasing flash_gain brightens the flash-lit picture.
#
# WHY IT MATTERS
#   flash_gain only takes effect while the flash is held on. If the flash is
#   already on, setFlash(true) is a no-op and would not reapply a new
#   flash_gain, so the test turns the flash off before each settings write and
#   turns it back on afterwards. Every other setting is explicitly pinned so
#   the only changed variable is flash_gain.
#
# WHAT IT CHANGES
#   All fourteen camera settings in RAM and NVS while the test runs, plus the
#   LED and exposure while the flash is held on. The original settings are
#   posted back and the flash is turned off when the script exits.
#
# PRE-CONDITIONS
#   ApiHTTP running and the camera ready. Run ../test_setup.sh first when
#   running this script on its own; run_all.sh does not include this folder.
#   The test does not depend on the settings left by test_setup.sh because
#   every setting is sent explicitly.
#
# RUN
#   ./flash_gain.sh [base-url]
#   APIHTTP_BASE=http://192.168.1.16 ./flash_gain.sh
#
# SUCCESS
#   Settings, flash command and capture checks pass; the comparison table
#   shows whether brightness rises from flash_gain 0 to 30. The comparison is
#   printed for inspection, not scored as a pass or fail.
#
# LEAVES BEHIND
#   flash-gain-0.jpg, flash-gain-5.jpg, ..., flash-gain-30.jpg in this folder;
#   camera settings restored to their previous values and flash off.
#
# RELATED
#   ../test_setup.sh, ../shutter/shutter.sh, ../brightness/brightness.sh,
#   ../20-capture.sh, ../40-settings-write.sh.

source "$(dirname "$0")/../lib.sh"
init "$@"

echo "flash_gain test"

OUT="$(cd "$(dirname "$0")" && pwd)"
ORIGINAL_SETTINGS=""

# Always leave the LED off and restore the previous settings, even on failure.
cleanup() {
    req_json POST /camera/command '{"cmd":"flash_off"}' >/dev/null 2>&1 || true
    if [ -n "$ORIGINAL_SETTINGS" ]; then
        req_json POST /camera/settings "$ORIGINAL_SETTINGS" >/dev/null 2>&1 || true
    fi
}

# Complete fourteen-key settings object: only flash_gain varies.
settings_json() {
    cat <<EOF
{"size":"qvga","quality":20,"brightness":0,"contrast":0,"saturation":0,"effect":0,"vflip":true,"hflip":false,"wb":"auto","aec":false,"shutter":200,"gain":20,"flash_gain":$1,"flash_shutter":200}
EOF
}

# ── remember the starting state ──────────────────────────────────────────
req GET /camera/settings
assert_status 200 "GET /camera/settings (before)"
if [ "$STATUS" = "200" ]; then
    ORIGINAL_SETTINGS="$(body)"
fi

# ── one flash-lit photo per flash_gain value ─────────────────────────────
for gain in 0 5 10 15 20 25 30; do
    echo "  -- flash_gain=$gain"
    expected="$(settings_json "$gain")"

    # Ensure the flash is off so flash_on actually reapplies the exposure.
    req_json POST /camera/command '{"cmd":"flash_off"}'
    assert_status 200 "POST flash_off before flash_gain=$gain"
    assert_json_value ok true "flash_off before ok"
    assert_json_value flash false "flash off before capture"

    req_json POST /camera/settings "$expected"
    assert_status 200 "POST flash_gain=$gain with all fourteen settings"
    assert_settings_match "$expected" "POST reply matches all fourteen requested settings"

    req GET /camera/settings
    assert_status 200 "GET /camera/settings (flash_gain=$gain)"
    assert_settings_match "$expected" "GET read-back matches all fourteen requested settings"

    req_json POST /camera/command '{"cmd":"flash_on"}'
    assert_status 200 "POST flash_on (flash_gain=$gain)"
    assert_json_value ok true "flash_on ok"
    assert_json_value flash true "flash is on"

    req GET /camera/capture
    assert_status 200 "GET /camera/capture (flash_gain=$gain)"
    assert_content_type image/jpeg
    assert_jpeg "$TMP/body" "flash_gain=$gain capture"
    if [ "$STATUS" = "200" ]; then
        cp "$TMP/body" "$OUT/flash-gain-$gain.jpg"
    fi

    req_json POST /camera/command '{"cmd":"flash_off"}'
    assert_status 200 "POST flash_off after flash_gain=$gain"
    assert_json_value ok true "flash_off after ok"
    assert_json_value flash false "flash off after capture"
done

# ── compare the seven photos ─────────────────────────────────────────────
echo
echo "  comparison"
python3 - "$OUT/flash-gain-0.jpg" "$OUT/flash-gain-5.jpg" \
          "$OUT/flash-gain-10.jpg" "$OUT/flash-gain-15.jpg" \
          "$OUT/flash-gain-20.jpg" "$OUT/flash-gain-25.jpg" \
          "$OUT/flash-gain-30.jpg" <<'PY'
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile

values = [0, 5, 10, 15, 20, 25, 30]
paths = sys.argv[1:8]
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

print(f"  {'photo':<20} {'gain':>4} {'bytes':>8} {'mean luma':>10}  sha256")
means = []
for value, name, size, luma, digest in rows:
    luma_text = "n/a" if luma is None else f"{luma:.1f}"
    size_text = "n/a" if size is None else str(size)
    digest_text = "n/a" if digest is None else digest
    print(f"  {name:<20} {value:>4} {size_text:>8} {luma_text:>10}  {digest_text}")
    if luma is not None:
        means.append(luma)

if len(means) == len(paths):
    steps = ", ".join(
        f"{values[i]}->{values[i + 1]}: {means[i + 1] - means[i]:+.1f}"
        for i in range(len(values) - 1)
    )
    print(f"  change  {steps}, 0->30: {means[-1] - means[0]:+.1f}")
    if all(means[i] < means[i + 1] for i in range(len(means) - 1)):
        trend = "brightness rises with flash_gain"
    elif all(means[i] > means[i + 1] for i in range(len(means) - 1)):
        trend = "brightness falls with flash_gain"
    else:
        trend = "brightness does not change monotonically with flash_gain"
    print(f"  verdict {trend}")
else:
    print("  note    mean luma unavailable (sips missing or unreadable image)")

print("  hashes  " + ("all different" if len({r[4] for r in rows if r[4]}) == len(paths)
                     else "some photos identical"))
PY

finish
