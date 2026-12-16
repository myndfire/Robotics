# Shutter test

`shutter.sh` is a standalone hardware experiment that checks whether changing
the manual shutter setting actually changes the captured photo. On every
iteration it sends all fourteen camera settings explicitly with only `shutter`
varying across `100`, `200`, and `300`; captures one JPEG at each value; and
compares file size, SHA-256 hash, and mean brightness.

It is not part of `run_all.sh` and does not use the shared pass/fail assertions
for the brightness result. It is a diagnostic tool for the manual-exposure
path.

## Files

| File | Purpose |
|---|---|
| `shutter.sh` | Captures the three frames and prints the comparison table |
| `shutter-100.jpg` | Created by a run: capture at `shutter=100` |
| `shutter-200.jpg` | Created by a run: capture at `shutter=200` |
| `shutter-300.jpg` | Created by a run: capture at `shutter=300` |
| `README.md` | This document |

The three JPEGs are overwritten on every run. They stay in this folder so they
can be opened and compared by eye.

## Why this test exists

Shutter is only effective when automatic exposure is off. Two firmware
details can make a manual shutter change look ignored or produce captures
that do not match the settings just posted:

1. **Auto-gain runs independently of auto-exposure.** On the OV2640/OV3660,
   `setAecMode(false)` only clears the AEC enable bit. The sensor still has
   automatic gain enabled (`AGC_EN` in `COM8`), so it can overwrite the manual
   gain value. Manual exposure therefore requires both AEC and AGC to be off.
   `CameraController::setAgcMode()` exists for this, and `CameraService`
   applies it alongside AEC.

2. **The capture queue can hold stale frames.** `CameraController` uses
   `fb_count = 2` with `CAMERA_GRAB_WHEN_EMPTY`. In that mode the driver
   keeps up to `fb_count` frames queued and stops grabbing when the queue is
   full, so the first captures after a settings change can be frames taken
   under the old settings. `CameraController::discardFrames()` captures and
   releases `fb_count + 1` frames after a change so the next capture is fresh.
   `CameraService::applySettings()` calls it after applying settings.

`shutter.sh` takes exactly one capture immediately after each settings POST,
so it also catches a regression where either of those fixes is lost.

## What the script does

1. **Saves the current settings.** `GET /camera/settings` is read and stored.
   On exit (normal or failure) the script's `cleanup()` hook posts those
   values back through `POST /camera/settings`, so the camera returns to its
   previous state.

2. **For each shutter value (`100`, `200`, `300`):**
   - `POST /camera/settings` with the complete fourteen-key settings object
     below. Only `shutter` changes; all other settings are fixed.
   - Checks the POST returned HTTP 200 and that the reply matches all fourteen
     requested settings.
   - `GET /camera/settings` and checks the read-back matches all fourteen
     requested settings.
   - `GET /camera/capture` immediately, checks HTTP 200, content type
     `image/jpeg`, and that the body is a complete JPEG (`FF D8` … `FF D9`).
   - Copies the JPEG to `shutter-N.jpg` in this folder.

3. **Compares the three saved photos** with an inline Python script.

## ApiHTTP routes and parameters used

All requests go to the base URL (`http://<camera-ip>`, port 80). The script
uses four routes:

| Method and route | When | Parameters / body | What is checked |
|---|---|---|---|
| `GET /info` | Once during `init` preflight from `../lib.sh` | None | Only that the board answered (status is not `000`); not counted as an assertion |
| `GET /camera/settings` | Once before the loop, and once after each settings POST | None | HTTP `200`; response matches all fourteen requested settings |
| `POST /camera/settings` | Once per shutter value, plus once more during cleanup | JSON body with `Content-Type: application/json` (all fourteen keys, see below) | HTTP `200`; response matches all fourteen requested settings; read-back via `GET /camera/settings` |
| `GET /camera/capture` | Once per shutter value, immediately after the settings POST and read-back | None (no query string; `?flash=1` is supported by the firmware but not used here) | HTTP `200`; `Content-Type: image/jpeg`; body is a complete JPEG (`FF D8` … `FF D9`) |

The settings routes use the `{"settings":{...}}` envelope. `POST /camera/settings`
accepts either a flat object or the GET response envelope unchanged.

### `POST /camera/settings` bodies

During the test loop, each POST sends all fourteen keys explicitly:

```json
{"size":"qvga","quality":20,"brightness":0,"contrast":0,"saturation":0,"effect":0,"vflip":true,"hflip":false,"wb":"auto","aec":false,"shutter":100,"gain":20,"flash_gain":20,"flash_shutter":800}
```

with `shutter` set to `100`, `200`, and `300` in turn.

**Fixed settings used for every capture:** every value below is sent in every
POST and verified in both the POST reply and the GET read-back. Only `shutter`
varies:

| Setting | Value used | Status |
|---|---|---|
| `size` | `"qvga"` | fixed |
| `quality` | `20` | fixed |
| `brightness` | `0` | fixed |
| `contrast` | `0` | fixed |
| `saturation` | `0` | fixed |
| `effect` | `0` | fixed |
| `vflip` | `true` | fixed |
| `hflip` | `false` | fixed |
| `wb` | `"auto"` | fixed |
| `aec` | `false` | fixed |
| `shutter` | `100`, `200`, `300` | **varies** |
| `gain` | `20` | fixed |
| `flash_gain` | `20` | fixed |
| `flash_shutter` | `800` | fixed |

The values are chosen explicitly by this script; it does not rely on defaults
left by `test_setup.sh` or a previous test. Their documented ranges from
`GET /camera/params` are: `quality` `0`–`63`, `brightness`/`contrast`/
`saturation` `-2`–`2`, `effect` `0`–`6`, `shutter`/`flash_shutter` `0`–`1200`,
`gain`/`flash_gain` `0`–`30`. `aec=false` plus the fixed `gain` makes the
exposure manual so brightness differences come from `shutter` only.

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
  JPEG body (written to `shutter-N.jpg`).

The `GET /camera/params` schema route is referenced only as the source of the
ranges and defaults in this document; `shutter.sh` does not call it. The
`X-Camera-Id` response header is not asserted by this script.

### Request/response sequence

```mermaid
sequenceDiagram
    autonumber
    participant S as shutter.sh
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

    loop shutter N = 100, then 200, then 300
        S->>H: POST /camera/settings all 14 keys with shutter=N and aec=false, gain=20, flash_gain=20, flash_shutter=800
        H->>C: applySettings(next): apply all settings, disable AEC and AGC, discard stale frames
        C-->>H: applied
        H-->>S: 200 application/json {"settings":{all 14 keys, shutter=N}}
        S->>H: GET /camera/settings (no parameters)
        H-->>S: 200 application/json {"settings":{all 14 keys, shutter=N}}
        Note over S: Verify all 14 reply and read-back values
        S->>H: GET /camera/capture (no query parameters)
        H->>C: acquire() and capture one JPEG frame
        C-->>H: complete JPEG bytes
        H-->>S: 200 image/jpeg (FF D8 ... FF D9)
        Note over S: Save response body as shutter-N.jpg
    end

    S->>S: Python compares shutter-100/200/300.jpg (bytes, mean luma, sha256)
    S->>S: finish prints summary and exits, then EXIT trap runs cleanup()

    opt ORIGINAL_SETTINGS was captured from the initial GET
        S->>H: POST /camera/settings ORIGINAL_SETTINGS {"settings":{all 14 original values}}
        H-->>S: response ignored and not asserted
    end
```

## Checks and result

A successful run performs 22 assertions:

| Where | Checks | Count |
|---|---|---|
| Before the loop | `GET /camera/settings` returned 200 | 1 |
| Each of 3 iterations | POST status + all-14 reply match + GET settings status + all-14 read-back match + capture status + content type + complete JPEG | 7 × 3 = 21 |
| **Total** | | **22** |

The script exits with code `0` when all assertions pass and `1` if any HTTP,
settings, or JPEG check fails (`77` is used by other scripts for deliberate
skips; this script has no skip path). The comparison table is informational
and does not change the exit code.

Example successful output:

```
  comparison
  photo                 bytes  mean luma  sha256
  shutter-100.jpg        3435       42.5  365fa5db891e
  shutter-200.jpg        3577       66.1  a66560b65273
  shutter-300.jpg        3546       83.2  70c2e5368222
  change 100->200: +23.6, 200->300: +17.1, 100->300: +40.7
  verdict brightness rises with shutter
  hashes  all different

22 passed, 0 failed, 0 skipped
```

### Comparison table columns

- **bytes** — JPEG file size. It correlates with detail and noise but is not a
  brightness measure; the shutter test deliberately ignores it for the
  verdict.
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

The change line reports mean-luma deltas for `100→200`, `200→300`, and
`100→300`. The verdict is chosen as:

- `brightness rises with shutter` when `luma(100) < luma(200) < luma(300)`
- `brightness falls with shutter` when `luma(100) > luma(200) > luma(300)`
- `brightness does not change monotonically with shutter` otherwise

The hashes line reports `all different` if all three photos have distinct
hashes, or `some photos identical` if any hash repeats.

### Interpreting failures

| Observation | Likely meaning |
|---|---|
| First two photos identical or same as before the change | Stale frames from the capture queue; `discardFrames()` is missing or not called after `applySettings()`. |
| All three photos similar brightness despite different settings | Manual shutter not applied, or AGC still running; check `setAecMode`/`setAgcMode` and the sensor callbacks. |
| Brightness changes but is not monotonic | Manual exposure partially applied, or the sensor's DSP AEC (`set_aec2`) needs disabling; also possible if the scene changes or saturates between captures. |
| `some photos identical` with equal luma | Capture returned the same frame each time. |
| Luma values are low overall | Expected at low manual shutter/gain; this is not an error. Absolute luma depends on scene lighting. |

Mean luma and monotonic ordering are scene-dependent: a very dark scene can
clip to black, and a bright scene can saturate to white at higher shutter
values. Treat the table as evidence to inspect alongside the saved JPEGs, not
as a calibrated light meter.

## Running

Preconditions: ApiHTTP is flashed and running, the camera is ready, and the
board is reachable at the given address. `curl` and `python3` are required.

The script sets every setting it needs explicitly, but starting from documented
defaults is still recommended:

```bash
cd firmware/apps/ApiHTTP/test
./test_setup.sh http://192.168.1.140
./shutter/shutter.sh http://192.168.1.140
```

The address can also come from `APIHTTP_BASE`:

```bash
APIHTTP_BASE=http://192.168.1.140 ./shutter/shutter.sh
```

The script accepts the base URL as its first argument, then `APIHTTP_BASE`,
then the example fallback from `../lib.sh`.

If the camera is unreachable, the script follows the same preflight behavior
as the other tests in `../`: it waits briefly for the board to answer and then
exits with network errors.

## What it changes and leaves behind

- **Camera settings:** all fourteen settings in RAM and NVS while the run is in
  progress (only `shutter` varies; the other thirteen are pinned to the fixed
  values above). `POST /camera/settings` persists values, so the script restores
  the original settings snapshot in its `cleanup()` hook. If the initial
  `GET /camera/settings` fails, there is no snapshot to restore.
- **Files:** creates or overwrites `shutter-100.jpg`, `shutter-200.jpg`, and
  `shutter-300.jpg` in this folder. Temporary HTTP response files live in the
  shared temp directory and are deleted on exit.
- **Other state:** nothing else is changed (no identity, GPIO, Wi-Fi, or
  display settings).

## Related firmware and tests

- `../../src/core/CameraService/CameraService.cpp` — `applySettings()`,
  `setFlash()`, and `acquire()` apply AEC/AGC and flush stale frames.
- `../../../../device_drivers/CameraController/src/CameraController.cpp` —
  `setAecMode()`, `setAgcMode()`, `setAecValue()`, `setAgcGain()`, and
  `discardFrames()`.
- `../test_setup.sh` — resets all fourteen camera settings to documented
  defaults before a standalone test.
- `../20-capture.sh` — basic JPEG capture checks.
- `../40-settings-write.sh` — settings write/read-back checks.
