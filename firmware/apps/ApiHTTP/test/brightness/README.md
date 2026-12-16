# Brightness test

`brightness.sh` is a standalone hardware experiment that checks whether changing
the `brightness` setting actually changes the captured photo. On every
iteration it sends all fourteen camera settings explicitly with only
`brightness` varying across `-2`, `-1`, `0`, `1`, and `2`; captures one JPEG at
each value; and compares file size, SHA-256 hash, and mean brightness.

It is not part of `run_all.sh` and does not use the shared pass/fail assertions
for the brightness result. It is a diagnostic tool for the brightness control
path.

## Files

| File | Purpose |
|---|---|
| `brightness.sh` | Captures the five frames and prints the comparison table |
| `brightness-minus2.jpg` | Created by a run: capture at `brightness=-2` |
| `brightness-minus1.jpg` | Created by a run: capture at `brightness=-1` |
| `brightness-zero.jpg` | Created by a run: capture at `brightness=0` |
| `brightness-plus1.jpg` | Created by a run: capture at `brightness=1` |
| `brightness-plus2.jpg` | Created by a run: capture at `brightness=2` |
| `README.md` | This document |

The five JPEGs are overwritten on every run. They stay in this folder so they
can be opened and compared by eye.

## Why this test exists

`brightness` is an image control (`-2`–`2`, default `0`), not an exposure
control. It should make the image darker or lighter while the exposure stays
the same. Two details can hide whether the setting works:

1. **Automatic exposure can compensate.** With `aec=true` the sensor changes
   shutter and gain to keep average brightness near its target, so the effect
   of the `brightness` register can be cancelled out. The script pins
   `aec=false`, `gain=20`, and `shutter=200` so exposure cannot move between
   captures.

2. **The capture queue can hold stale frames.** `CameraController` uses
   `fb_count = 2` with `CAMERA_GRAB_WHEN_EMPTY`. In that mode the driver keeps
   up to `fb_count` frames queued, so the first captures after a settings
   change can be frames taken under the old settings.
   `CameraController::discardFrames()` is called by
   `CameraService::applySettings()` after applying settings so the next capture
   is fresh.

`brightness.sh` takes exactly one capture immediately after each settings POST,
so it also catches a regression where either the setting or the stale-frame fix
is lost.

## What the script does

1. **Saves the current settings.** `GET /camera/settings` is read and stored.
   On exit (normal or failure) the script's `cleanup()` hook posts those
   values back through `POST /camera/settings`, so the camera returns to its
   previous state.

2. **For each brightness value (`-2`, `-1`, `0`, `1`, `2`):**
   - `POST /camera/settings` with the complete fourteen-key settings object
     below. Only `brightness` changes; all other settings are fixed.
   - Checks the POST returned HTTP 200 and that the reply matches all fourteen
     requested settings.
   - `GET /camera/settings` and checks the read-back matches all fourteen
     requested settings.
   - `GET /camera/capture` immediately, checks HTTP 200, content type
     `image/jpeg`, and that the body is a complete JPEG (`FF D8` … `FF D9`).
   - Copies the JPEG to the matching `brightness-*.jpg` file in this folder.

3. **Compares the five saved photos** with an inline Python script.

## ApiHTTP routes and parameters used

All requests go to the base URL (`http://<camera-ip>`, port 80). The script
uses four routes:

| Method and route | When | Parameters / body | What is checked |
|---|---|---|---|
| `GET /info` | Once during `init` preflight from `../lib.sh` | None | Only that the board answered (status is not `000`); not counted as an assertion |
| `GET /camera/settings` | Once before the loop, and once after each settings POST | None | HTTP `200`; response matches all fourteen requested settings |
| `POST /camera/settings` | Once per brightness value, plus once more during cleanup | JSON body with `Content-Type: application/json` (all fourteen keys, see below) | HTTP `200`; response matches all fourteen requested settings; read-back via `GET /camera/settings` |
| `GET /camera/capture` | Once per brightness value, immediately after the settings POST and read-back | None (no query string; `?flash=1` is supported by the firmware but not used here) | HTTP `200`; `Content-Type: image/jpeg`; body is a complete JPEG (`FF D8` … `FF D9`) |

The settings routes use the `{"settings":{...}}` envelope. `POST /camera/settings`
accepts either a flat object or the GET response envelope unchanged.

### `POST /camera/settings` bodies

During the test loop, each POST sends all fourteen keys explicitly:

```json
{"size":"qvga","quality":20,"brightness":-2,"contrast":0,"saturation":0,"effect":0,"vflip":true,"hflip":false,"wb":"auto","aec":false,"shutter":200,"gain":20,"flash_gain":20,"flash_shutter":800}
```

with `brightness` set to `-2`, `-1`, `0`, `1`, and `2` in turn.

**Fixed settings used for every capture:** every value below is sent in every
POST and verified in both the POST reply and the GET read-back. Only
`brightness` varies:

| Setting | Value used | Status |
|---|---|---|
| `size` | `"qvga"` | fixed |
| `quality` | `20` | fixed |
| `brightness` | `-2`, `-1`, `0`, `1`, `2` | **varies** |
| `contrast` | `0` | fixed |
| `saturation` | `0` | fixed |
| `effect` | `0` | fixed |
| `vflip` | `true` | fixed |
| `hflip` | `false` | fixed |
| `wb` | `"auto"` | fixed |
| `aec` | `false` | fixed |
| `shutter` | `200` | fixed |
| `gain` | `20` | fixed |
| `flash_gain` | `20` | fixed |
| `flash_shutter` | `800` | fixed |

The values are chosen explicitly by this script; it does not rely on defaults
left by `test_setup.sh` or a previous test. Their documented ranges from
`GET /camera/params` are: `quality` `0`–`63`, `brightness`/`contrast`/
`saturation` `-2`–`2`, `effect` `0`–`6`, `shutter`/`flash_shutter` `0`–`1200`,
`gain`/`flash_gain` `0`–`30`. `aec=false` plus the fixed `gain` and `shutter`
keeps exposure constant so brightness differences come from `brightness` only.

In `cleanup()`, the script posts back the full `{"settings":{...}}` body saved
from the initial `GET /camera/settings`, restoring all fourteen settings
(`size`, `quality`, `brightness`, `contrast`, `saturation`, `effect`, `vflip`,
`hflip`, `wb`, `aec`, `shutter`, `gain`, `flash_gain`, `flash_shutter`) to
their pre-test values. This POST is not checked and failures are ignored so a
failed restore cannot mask the test result.

### Response fields read

- `GET /camera/settings` before the loop: the entire body is saved for cleanup;
  only HTTP `200` is asserted at that point.
- `POST /camera/settings` reply: all fourteen `settings.*` keys must equal the
  requested object.
- `GET /camera/settings` read-back: all fourteen `settings.*` keys must equal
  the requested object.
- `GET /camera/capture` reply: HTTP status, `Content-Type` header, and the raw
  JPEG body (written to `brightness-*.jpg`).

The `GET /camera/params` schema route is referenced only as the source of the
ranges and defaults in this document; `brightness.sh` does not call it. The
`X-Camera-Id` response header is not asserted by this script.

### Request/response sequence

```mermaid
sequenceDiagram
    autonumber
    participant S as brightness.sh
    participant L as lib.sh init/preflight
    participant H as ApiHTTP HTTP server
    participant C as CameraService / sensor

    Note over S,L: init "$@" reads address, creates TMP, installs EXIT trap
    loop Up to 6 attempts, 2 s apart
        L->>H: GET /info (no parameters)
        H-->>L: HTTP status (any status other than 000 proves reachability)
    end

    S->>H: GET /camera/settings (no parameters)
    H->>C: settings()
    C-->>H: current CameraSettings
    H-->>S: 200 application/json {"settings":{all 14 keys}}
    Note over S: Save full body as ORIGINAL_SETTINGS for cleanup

    loop brightness N = -2, -1, 0, 1, 2
        S->>H: POST /camera/settings all 14 keys with brightness=N and aec=false, shutter=200, gain=20, flash_gain=20, flash_shutter=800
        H->>C: applySettings(next): apply all settings, set brightness, disable AEC and AGC, discard stale frames
        C-->>H: applied
        H-->>S: 200 application/json {"settings":{all 14 keys, brightness=N}}
        S->>H: GET /camera/settings (no parameters)
        H-->>S: 200 application/json {"settings":{all 14 keys, brightness=N}}
        Note over S: Verify all 14 reply and read-back values
        S->>H: GET /camera/capture (no query parameters)
        H->>C: acquire() and capture one JPEG frame
        C-->>H: complete JPEG bytes
        H-->>S: 200 image/jpeg (FF D8 ... FF D9)
        Note over S: Save response body as brightness-SUFFIX.jpg
    end

    S->>S: Python compares the five brightness-*.jpg files (bytes, mean luma, sha256)
    S->>S: finish prints summary and exits, then EXIT trap runs cleanup()

    opt ORIGINAL_SETTINGS was captured from the initial GET
        S->>H: POST /camera/settings ORIGINAL_SETTINGS {"settings":{all 14 original values}}
        H-->>S: response ignored and not asserted
    end
```

## Checks and result

A successful run performs 36 assertions:

| Where | Checks | Count |
|---|---|---|
| Before the loop | `GET /camera/settings` returned 200 | 1 |
| Each of 5 iterations | POST status + all-14 reply match + GET settings status + all-14 read-back match + capture status + content type + complete JPEG | 7 × 5 = 35 |
| **Total** | | **36** |

The script exits with code `0` when all assertions pass and `1` if any HTTP,
settings, or JPEG check fails (`77` is used by other scripts for deliberate
skips; this script has no skip path). The comparison table is informational
and does not change the exit code.

Example output shape (luma values depend on the scene):

```
  comparison
  photo                   value    bytes  mean luma  sha256
  brightness-minus2.jpg      -2     3420       38.4  111111111111
  brightness-minus1.jpg      -1     3460       47.2  222222222222
  brightness-zero.jpg         0     3500       56.8  333333333333
  brightness-plus1.jpg        1     3545       65.7  444444444444
  brightness-plus2.jpg        2     3590       74.1  555555555555
  change  -2->-1: +8.8, -1->0: +9.6, 0->+1: +8.9, +1->+2: +8.4, -2->+2: +35.7
  verdict brightness rises with brightness setting
  hashes  all different

36 passed, 0 failed, 0 skipped
```

### Comparison table columns

- **value** — the `brightness` setting applied for that capture.
- **bytes** — JPEG file size. It correlates with detail and noise but is not a
  brightness measure; the test deliberately ignores it for the verdict.
- **mean luma** — average perceived brightness over all pixels, printed with
  one decimal place. The calculation is:
  1. On macOS, `sips -s format bmp` converts the saved JPEG to an uncompressed
     BMP. If `sips` is unavailable or conversion fails, the value is `n/a` and
     the change/verdict lines are replaced by a note.
  2. Python parses the BMP header manually: pixel data offset, width, positive
     height, 24- or 32-bit depth, 4-byte scanline padding, and B/G/R byte order.
  3. For every pixel it computes Rec. 601 luma
     `0.299*R + 0.587*G + 0.114*B` and averages over all `width × height`
     pixels.

  The result is roughly 0–255 (0 black, 255 white), calculated on the JPEG's
  decoded 8-bit RGB values without gamma linearization. It is a practical
  comparison metric, not a calibrated luminance measurement.
- **sha256** — first 12 hexadecimal characters of the file's SHA-256 hash.
  Different hashes confirm the captures are different images, not the same
  frame returned repeatedly.

The change line reports mean-luma deltas for each adjacent step (`-2→-1`,
`-1→0`, `0→+1`, `+1→+2`) and from `-2` to `+2`. The verdict is chosen as:

- `brightness rises with brightness setting` when luma strictly increases
  across `-2 < -1 < 0 < 1 < 2`
- `brightness falls with brightness setting` when luma strictly decreases
  across `-2 > -1 > 0 > 1 > 2`
- `brightness does not change monotonically with brightness setting` otherwise

The hashes line reports `all different` if all five photos have distinct
hashes, or `some photos identical` if any hash repeats.

### Interpreting failures

| Observation | Likely meaning |
|---|---|
| All photos identical or same as before the change | Stale frames from the capture queue; `discardFrames()` is missing or not called after `applySettings()`. |
| All five photos similar brightness despite different settings | `brightness` is not applied or the sensor ignores the value; check `setBrightness` and the sensor callback. |
| Brightness changes but is not monotonic | Sensor brightness control is stepwise or non-linear, or the scene changed between captures. Check the saved JPEGs by eye. |
| `some photos identical` with equal luma | Capture returned the same frame each time. |
| Luma clamps near 0 or 255 | Scene is too dark or bright for the fixed exposure; pick a scene with mid-tones. |
| `mean luma n/a` | `sips` is unavailable or the JPEG could not be converted; the settings and capture assertions still run. |

Mean luma and ordering are scene-dependent: a very dark scene can clip to
black and a bright scene can clip to white. Treat the table as evidence to
inspect alongside the saved JPEGs, not as a calibrated light meter.

## Running

Preconditions: ApiHTTP is flashed and running, the camera is ready, and the
board is reachable at the given address. `curl` and `python3` are required.

The script sets every setting it needs explicitly, but starting from documented
defaults is still recommended:

```bash
cd firmware/apps/ApiHTTP/test
./test_setup.sh http://192.168.1.140
./brightness/brightness.sh http://192.168.1.140
```

The address can also come from `APIHTTP_BASE`:

```bash
APIHTTP_BASE=http://192.168.1.140 ./brightness/brightness.sh
```

The script accepts the base URL as its first argument, then `APIHTTP_BASE`,
then the example fallback from `../lib.sh`.

If the camera is unreachable, the script follows the same preflight behavior
as the other tests in `../`: it waits briefly for the board to answer and then
exits with network errors.

## What it changes and leaves behind

- **Camera settings:** all fourteen settings in RAM and NVS while the run is in
  progress (only `brightness` varies; the other thirteen are pinned to the
  fixed values above). `POST /camera/settings` persists values, so the script
  restores the original settings snapshot in its `cleanup()` hook. If the
  initial `GET /camera/settings` fails, there is no snapshot to restore.
- **Files:** creates or overwrites `brightness-minus2.jpg`,
  `brightness-minus1.jpg`, `brightness-zero.jpg`, `brightness-plus1.jpg`, and
  `brightness-plus2.jpg` in this folder. Temporary HTTP response files live in
  the shared temp directory and are deleted on exit.
- **Other state:** nothing else is changed (no identity, GPIO, Wi-Fi, or
  display settings).

## Related firmware and tests

- `../../src/core/CameraService/CameraService.cpp` — `applySettings()` applies
  `brightness` and calls `discardFrames()` after a settings change.
- `../../../../device_drivers/CameraController/src/CameraController.cpp` —
  `setBrightness()` and `discardFrames()`.
- `../test_setup.sh` — resets all fourteen camera settings to documented
  defaults before a standalone test.
- `../shutter/shutter.sh` — the same experiment for the manual `shutter`
  setting.
- `../20-capture.sh` — basic JPEG capture checks.
- `../40-settings-write.sh` — settings write/read-back checks.
