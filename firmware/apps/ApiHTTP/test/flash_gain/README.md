# Flash gain test

`flash_gain.sh` is a standalone hardware experiment that checks whether changing
the `flash_gain` setting changes a photo taken with the flash LED. On every
iteration it sends all fourteen camera settings explicitly with only
`flash_gain` varying across `0`, `5`, `10`, `15`, `20`, `25`, and `30`; turns
the flash on for the capture; and compares file size, SHA-256 hash, and mean
brightness.

It is not part of `run_all.sh` and does not use the shared pass/fail assertions
for the brightness result. It is a diagnostic tool for the flash exposure
path.

## Files

| File | Purpose |
|---|---|
| `flash_gain.sh` | Captures the seven flash-lit frames and prints the comparison table |
| `flash-gain-0.jpg` | Created by a run: capture at `flash_gain=0` |
| `flash-gain-5.jpg` | Created by a run: capture at `flash_gain=5` |
| `flash-gain-10.jpg` | Created by a run: capture at `flash_gain=10` |
| `flash-gain-15.jpg` | Created by a run: capture at `flash_gain=15` |
| `flash-gain-20.jpg` | Created by a run: capture at `flash_gain=20` |
| `flash-gain-25.jpg` | Created by a run: capture at `flash_gain=25` |
| `flash-gain-30.jpg` | Created by a run: capture at `flash_gain=30` |
| `README.md` | This document |

The seven JPEGs are overwritten on every run. They stay in this folder so they
can be opened and compared by eye.

## Why this test exists

`flash_gain` (`0`–`30`, default `20`) is the manual analog gain used while the
flash LED is held on. The API also has `flash_shutter`, the exposure time used
with it. Three firmware details shape the test:

1. **The flash must be held on.** `POST /camera/command {"cmd":"flash_off"}`
   while already off is a no-op, and `setFlash(true)` while already on returns
   early without reapplying a new exposure. So every iteration must ensure the
   flash is off before changing `flash_gain`, then turn it on with
   `{"cmd":"flash_on"}`. While on, the firmware forces AEC and AGC off and uses
   the flash exposure pair (`flash_shutter`, `flash_gain`).

2. **Every other setting is pinned.** The script sends all fourteen keys on
   every iteration. Only `flash_gain` changes, so brightness differences come
   from flash gain alone and not from accidental leftovers from another test.

3. **The capture queue can hold stale frames.** `CameraController` uses
   `fb_count = 2` with `CAMERA_GRAB_WHEN_EMPTY`. `setFlash(true)` calls
   `discardFrames()` after changing exposure and lighting the LED, so the next
   capture is taken with the new flash state rather than a queued old frame.

## What the script does

1. **Saves the current settings.** `GET /camera/settings` is read and stored.
   On exit (normal or failure) the script's `cleanup()` hook turns the flash
   off and posts those values back through `POST /camera/settings`, so the
   camera returns to its previous state. The initial snapshot is used only for
   cleanup; it is never used as test input.

2. **For each `flash_gain` value (`0`, `5`, `10`, `15`, `20`, `25`, `30`):**
   - `POST /camera/command {"cmd":"flash_off"}`. Checks HTTP 200 and
     `ok:true`, `flash:false`.
   - `POST /camera/settings` with the complete fourteen-key settings object
     below, only `flash_gain` changing. Checks HTTP 200 and that the reply
     matches all fourteen requested settings.
   - `GET /camera/settings` and checks the read-back matches all fourteen
     requested settings.
   - `POST /camera/command {"cmd":"flash_on"}`. Checks HTTP 200 and
     `ok:true`, `flash:true`.
   - `GET /camera/capture` immediately, checks HTTP 200, content type
     `image/jpeg`, and that the body is a complete JPEG (`FF D8` … `FF D9`).
     Copies the JPEG to `flash-gain-N.jpg` in this folder.
   - `POST /camera/command {"cmd":"flash_off"}`. Checks HTTP 200 and
     `ok:true`, `flash:false`.

3. **Compares the seven saved photos** with an inline Python script.

## ApiHTTP routes and parameters used

All requests go to the base URL (`http://<camera-ip>`, port 80). The script
uses five routes:

| Method and route | When | Parameters / body | What is checked |
|---|---|---|---|
| `GET /info` | Once during `init` preflight from `../lib.sh` | None | Only that the board answered (status is not `000`); not counted as an assertion |
| `GET /camera/settings` | Once before the loop, and once after each settings POST | None | Before loop: HTTP `200`, body saved for cleanup. In loop: HTTP `200`; response matches all fourteen requested settings |
| `POST /camera/settings` | Once per flash gain value, plus once more during cleanup | JSON body with `Content-Type: application/json` (all fourteen keys, see below) | HTTP `200`; response matches all fourteen requested settings; read-back via `GET /camera/settings` |
| `POST /camera/command` | `flash_off` before and after each capture, `flash_on` before each capture, and `flash_off` during cleanup | JSON `{"cmd":"flash_off"}` or `{"cmd":"flash_on"}` with `Content-Type: application/json` | HTTP `200`; `ok:true`; `flash:false` for off, `flash:true` for on |
| `GET /camera/capture` | Once per flash gain value, immediately after `flash_on` | None (`?flash=1` is supported by the firmware but not used here; the LED is already held on) | HTTP `200`; `Content-Type: image/jpeg`; body is a complete JPEG (`FF D8` … `FF D9`) |

The settings routes use the `{"settings":{...}}` envelope. `POST /camera/settings`
accepts either a flat object or the GET response envelope unchanged.

### `POST /camera/settings` bodies

During the test loop, each POST sends all fourteen keys explicitly:

```json
{"size":"qvga","quality":20,"brightness":0,"contrast":0,"saturation":0,"effect":0,"vflip":true,"hflip":false,"wb":"auto","aec":false,"shutter":200,"gain":20,"flash_gain":0,"flash_shutter":200}
```

with `flash_gain` set to `0`, `5`, `10`, `15`, `20`, `25`, and `30` in turn.

**Fixed settings used for every capture:** every value below is sent in every
POST and verified in both the POST reply and the GET read-back. Only
`flash_gain` varies:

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
| `shutter` | `200` | fixed |
| `gain` | `20` | fixed |
| `flash_gain` | `0`, `5`, `10`, `15`, `20`, `25`, `30` | **varies** |
| `flash_shutter` | `200` | fixed |

The values are chosen explicitly by this script; it does not rely on defaults
left by `test_setup.sh` or a previous test. Their documented ranges from
`GET /camera/params` are: `quality` `0`–`63`, `brightness`/`contrast`/
`saturation` `-2`–`2`, `effect` `0`–`6`, `shutter`/`flash_shutter` `0`–`1200`,
`gain`/`flash_gain` `0`–`30`. While the flash is on, the firmware temporarily
uses `flash_shutter` and `flash_gain` with AEC and AGC off; `flash_off`
restores `aec`, `shutter`, and `gain` from the pinned values.

In `cleanup()`, the script posts back the full `{"settings":{...}}` body saved
from the initial `GET /camera/settings`, restoring all fourteen settings to
their pre-test values, after turning the flash off. These cleanup requests are
not checked and failures are ignored so a failed restore cannot mask the test
result.

### Response fields read

- `POST /camera/command` reply: `ok` and `flash` (top-level booleans).
- `GET /camera/settings` before the loop: the entire body is saved for cleanup;
  only HTTP `200` is asserted at that point.
- `POST /camera/settings` reply: all fourteen `settings.*` keys must equal the
  requested object.
- `GET /camera/settings` read-back: all fourteen `settings.*` keys must equal
  the requested object.
- `GET /camera/capture` reply: HTTP status, `Content-Type` header, and the raw
  JPEG body (written to `flash-gain-N.jpg`).

The `GET /camera/params` schema route is referenced only as the source of the
ranges and defaults in this document; `flash_gain.sh` does not call it. The
`X-Camera-Id` response header is not asserted by this script.

### Request/response sequence

```mermaid
sequenceDiagram
    autonumber
    participant S as flash_gain.sh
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

    loop flash_gain N = 0, 5, 10, 15, 20, 25, 30
        S->>H: POST /camera/command {"cmd":"flash_off"}
        H-->>S: 200 application/json {"ok":true,"flash":false}
        S->>H: POST /camera/settings all 14 keys with flash_gain=N and aec=false, shutter=200, gain=20, flash_shutter=200
        H->>C: applySettings(next): apply all settings, discard stale frames
        C-->>H: applied
        H-->>S: 200 application/json {"settings":{all 14 keys, flash_gain=N}}
        S->>H: GET /camera/settings (no parameters)
        H-->>S: 200 application/json {"settings":{all 14 keys, flash_gain=N}}
        Note over S: Verify all 14 reply and read-back values
        S->>H: POST /camera/command {"cmd":"flash_on"}
        H->>C: setFlash(true): force AEC/AGC off, set flash_shutter and flash_gain, LED on, discard stale frames
        C-->>H: applied
        H-->>S: 200 application/json {"ok":true,"flash":true}
        S->>H: GET /camera/capture (no query parameters)
        H->>C: acquire() and capture one JPEG frame with LED lit
        C-->>H: complete JPEG bytes
        H-->>S: 200 image/jpeg (FF D8 ... FF D9)
        Note over S: Save response body as flash-gain-N.jpg
        S->>H: POST /camera/command {"cmd":"flash_off"}
        H->>C: setFlash(false): LED off, restore aec/shutter/gain, discard stale frames
        C-->>H: restored
        H-->>S: 200 application/json {"ok":true,"flash":false}
    end

    S->>S: Python compares the seven flash-gain-*.jpg files (bytes, mean luma, sha256)
    S->>S: finish prints summary and exits, then EXIT trap runs cleanup()

    opt ORIGINAL_SETTINGS was captured from the initial GET
        S->>H: POST /camera/command {"cmd":"flash_off"}
        H-->>S: response ignored and not asserted
        S->>H: POST /camera/settings ORIGINAL_SETTINGS {"settings":{all 14 original values}}
        H-->>S: response ignored and not asserted
    end
```

## Checks and result

A successful run performs 113 assertions:

| Where | Checks | Count |
|---|---|---|
| Before the loop | `GET /camera/settings` returned 200 | 1 |
| Each of 7 iterations | `flash_off` before status + `ok` + `flash` (3), POST settings status + all-14 reply match (2), GET settings status + all-14 read-back match (2), `flash_on` status + `ok` + `flash` (3), capture status + content type + complete JPEG (3), `flash_off` after status + `ok` + `flash` (3) | 16 × 7 = 112 |
| **Total** | | **113** |

The script exits with code `0` when all assertions pass and `1` if any HTTP,
settings, flash command, or JPEG check fails (`77` is used by other scripts for
deliberate skips; this script has no skip path). The comparison table is
informational and does not change the exit code.

Example output shape (luma values depend on the scene and LED):

```
  comparison
  photo                gain    bytes  mean luma  sha256
  flash-gain-0.jpg        0     3320       31.2  111111111111
  flash-gain-5.jpg        5     3410       42.5  222222222222
  flash-gain-10.jpg      10     3540       55.1  333333333333
  flash-gain-15.jpg      15     3680       67.4  444444444444
  flash-gain-20.jpg      20     3820       78.8  555555555555
  flash-gain-25.jpg      25     3950       88.0  666666666666
  flash-gain-30.jpg      30     4010       94.3  777777777777
  change  0->5: +11.3, 5->10: +12.6, 10->15: +12.3, 15->20: +11.4, 20->25: +9.2, 25->30: +6.3, 0->30: +63.1
  verdict brightness rises with flash_gain
  hashes  all different

113 passed, 0 failed, 0 skipped
```

### Comparison table columns

- **gain** — the `flash_gain` setting applied for that capture.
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

The change line reports mean-luma deltas for each adjacent step (`0→5`,
`5→10`, `10→15`, `15→20`, `20→25`, `25→30`) and from `0` to `30`. The verdict
is chosen as:

- `brightness rises with flash_gain` when luma strictly increases across all
  seven values
- `brightness falls with flash_gain` when luma strictly decreases across all
  seven values
- `brightness does not change monotonically with flash_gain` otherwise

The hashes line reports `all different` if all seven photos have distinct
hashes, or `some photos identical` if any hash repeats.

### Interpreting failures

| Observation | Likely meaning |
|---|---|
| First photo same as a later one, or photos do not change with `flash_gain` | Flash was already on and `flash_on` did not reapply the new exposure, or `flash_on` failed. Check the `flash_off`/`flash_on` command assertions. |
| Photos differ but brightness barely changes | The LED is not lighting the scene or the scene is already very bright; point the LED at a mid-tone subject in dim light. |
| Brightness plateaus or clips near 255 at high gain | Fixed `flash_shutter=200` is too bright for the scene at high gain. The test still checks monotonic increase; inspect the JPEGs by eye. |
| Brightness changes but is not monotonic | Sensor gain steps are non-linear, the scene changed between captures, or the flash LED changed brightness/settled. Check the saved JPEGs. |
| `some photos identical` with equal luma | Capture returned the same frame each time, or the flash LED did not turn on. |
| `mean luma n/a` | `sips` is unavailable or the JPEG could not be converted; the settings, flash, and capture assertions still run. |

Mean luma and ordering are scene-dependent: a very dark scene can clip to
black and a bright scene with the LED close to the subject can clip to white.
Treat the table as evidence to inspect alongside the saved JPEGs, not as a
calibrated light meter.

## Running

Preconditions: ApiHTTP is flashed and running, the camera is ready, the board
has a flash LED, and the board is reachable at the given address. `curl` and
`python3` are required.

The script sets every setting it needs explicitly, but starting from documented
defaults is still recommended:

```bash
cd firmware/apps/ApiHTTP/test
./test_setup.sh http://192.168.1.140
./flash_gain/flash_gain.sh http://192.168.1.140
```

The address can also come from `APIHTTP_BASE`:

```bash
APIHTTP_BASE=http://192.168.1.140 ./flash_gain/flash_gain.sh
```

The script accepts the base URL as its first argument, then `APIHTTP_BASE`,
then the example fallback from `../lib.sh`.

If the camera is unreachable, the script follows the same preflight behavior
as the other tests in `../`: it waits briefly for the board to answer and then
exits with network errors.

## What it changes and leaves behind

- **Camera settings:** all fourteen settings in RAM and NVS while the run is in
  progress (only `flash_gain` varies; the other thirteen are pinned to the
  fixed values above). `POST /camera/settings` persists values, so the script
  restores the original settings snapshot in its `cleanup()` hook. If the
  initial `GET /camera/settings` fails, there is no snapshot to restore.
- **Flash and exposure:** the LED is turned on for each capture and turned off
  again immediately after. While on, the sensor uses `flash_shutter` and
  `flash_gain`; `flash_off` restores the pinned `aec`, `shutter`, and `gain`.
  `cleanup()` always sends `flash_off` before restoring settings.
- **Files:** creates or overwrites `flash-gain-0.jpg`, `flash-gain-5.jpg`,
  `flash-gain-10.jpg`, `flash-gain-15.jpg`, `flash-gain-20.jpg`,
  `flash-gain-25.jpg`, and `flash-gain-30.jpg` in this folder. Temporary HTTP
  response files live in the shared temp directory and are deleted on exit.
- **Other state:** nothing else is changed (no identity, GPIO, Wi-Fi, or
  display settings).

## Related firmware and tests

- `../../src/core/CameraService/CameraService.cpp` — `applySettings()` applies
  `flash_gain`/`flash_shutter`, `setFlash()` switches the LED and exposure
  pair, and `discardFrames()` drops stale frames.
- `../../../../device_drivers/CameraController/src/CameraController.cpp` —
  `setAgcGain()`, `setAecValue()`, `flashOn()`/`flashOff()`, and
  `discardFrames()`.
- `../../API.md` — `POST /camera/command` flash commands and `flash_gain` /
  `flash_shutter` ranges.
- `../test_setup.sh` — resets all fourteen camera settings to documented
  defaults before a standalone test.
- `../shutter/shutter.sh` — the same experiment for the manual `shutter`
  setting.
- `../brightness/brightness.sh` — the same experiment for the `brightness`
  setting.
- `../20-capture.sh` — basic JPEG capture checks.
- `../40-settings-write.sh` — settings write/read-back checks.
