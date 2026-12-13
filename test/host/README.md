# test/host

Host-side integration tests that communicate with ESP32-S3 firmware over BLE.
These are hardware tests, not unit tests. Python-library unit tests live in
[`python-libs/tests`](../../python-libs/tests).

Wi-Fi cameras are tested over HTTP instead, with shell scripts in
[`firmware/apps/ApiHTTP/test`](../../firmware/apps/ApiHTTP/test/). Those live
with the app so its documentation stays in one place; this folder stays
BLE-only.

## Prerequisites

- **Python 3.14+** with [uv](https://docs.astral.sh/uv/) package manager
- **ESP32-S3 hardware** with USB-C cable for flashing
- **Bluetooth enabled** on your laptop (System Settings > Bluetooth > On)
- **PlatformIO** installed once: `brew install platformio`
- Optional: **ffmpeg** for generating known-level WAV test files
- Audio wiring from
  [HARDWARE.md](../../firmware/device_drivers/HARDWARE.md) for mic/speaker tests

## Quick Start

Host-test commands run from this directory (`test/host`). Firmware commands run in the firmware app directory. Each block starts from the repo root.

If another component's virtualenv is active, run `deactivate` first.

Install PlatformIO once:

```bash
brew install platformio
```

Flash ApiBLE (from the repo root):

```bash
cd firmware/apps/ApiBLE
pio run --target upload
```

Install host dependencies and run a test (from the repo root):

```bash
cd test/host
uv sync
uv run python test_api_ble.py --snapshot
```

Audio loopback check:

```bash
uv run python test_api_ble.py --set-mic gain_auto=1,sample_rate=16000
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
```

Python-library unit tests:

```bash
cd ../../python-libs
uv run python -m unittest discover -s tests -v
```

If this environment was created before `python-libs` was made editable, refresh it once:

```bash
uv sync --reinstall-package embedded-system-services
```

> **Photo speed:** The default BLE scan timeout is **3s** (override with `--timeout N`). Snapshot throughput is dominated by the JPEG-over-BLE transfer — see [BLE Throughput](#ble-throughput) below to tune it.

---

## ApiBLE Test Script (`test_api_ble.py`)

Unified test client for the **ApiBLE** firmware app. Communicates with a **nulllaborg ESP32-S3 CAM** board running the unified BLE firmware that combines HardwareControl (HC00), Camera (CA00), Microphone (AA00), Speaker (AB00), and Config (CF00) services.

The ESP32 advertises as **"ApiBLE"**.

### Flash the Firmware

From the repo root:

```bash
cd firmware/apps/ApiBLE
pio run --target upload
pio run --target upload --target monitor
```

### Python Test Client

All commands below run from `test/host`.

```bash
# Camera
uv run python test_api_ble.py --snapshot              # single snapshot
uv run python test_api_ble.py --snapshot photo.jpg    # custom filename
uv run python test_api_ble.py --stream 5 --delay 0.5  # 5 captures, 0.5s apart
uv run python test_api_ble.py --flash                 # atomic flash photo
uv run python test_api_ble.py --camera-settings       # read camera settings
uv run python test_api_ble.py --set-cam quality=10    # change setting
uv run python test_api_ble.py --cam-params            # valid settings schema

# BLE throughput tuning (persisted in firmware NVS)
uv run python test_api_ble.py --chunk-delay-ms 2      # ms between JPEG notify chunks
uv run python test_api_ble.py --chunk-size 240        # fixed chunk bytes; 0 = auto from MTU
uv run python test_api_ble.py --ble-mtu 517           # local ATT MTU cap (23-517)

# Microphone (AA00)
uv run python test_api_ble.py --record test.wav        # record using firmware duration
uv run python test_api_ble.py --record-ms 2000 --record test.wav
uv run python test_api_ble.py --mic-settings           # read microphone settings
uv run python test_api_ble.py --set-mic gain_auto=1      # change microphone setting
uv run python test_api_ble.py --mic-params             # valid microphone schema
uv run python test_api_ble.py --mic-info               # last recording metadata

# Speaker (AB00)
uv run python test_api_ble.py --play-wav test.wav      # upload + play, wait
uv run python test_api_ble.py --play-wav test.wav --no-wait
uv run python test_api_ble.py --upload-wav test.wav    # upload only
uv run python test_api_ble.py --play-speaker           # play uploaded clip
uv run python test_api_ble.py --stop-speaker
uv run python test_api_ble.py --wait-speaker           # reconnect and wait
uv run python test_api_ble.py --clear-speaker
uv run python test_api_ble.py --speaker-volume 80      # set volume
uv run python test_api_ble.py --speaker-settings
uv run python test_api_ble.py --set-speaker volume=80
uv run python test_api_ble.py --speaker-status
uv run python test_api_ble.py --speaker-params

# GPIO (HC00)
uv run python test_api_ble.py --pin 40:out            # configure pin 40 as output
uv run python test_api_ble.py --set-pin 40:1          # pin 40 HIGH
uv run python test_api_ble.py --get-pin 40            # read pin 40
uv run python test_api_ble.py --gpio-state            # read full GPIO state
uv run python test_api_ble.py --gpio-timed 40:0:5000:1 --wait 6  # low 5s then high

# Config
uv run python test_api_ble.py --config tenant_id=abc,user_id=xyz
uv run python test_api_ble.py --show-config           # read all config
uv run python test_api_ble.py --schema                # read config schema
uv run python test_api_ble.py --clear-config          # clear all config
```

### BLE protocol

The full wire protocol — every UUID, characteristic, payload, default, range and
error code — lives in one place:
[`firmware/apps/ApiBLE/PROTOCOL.md`](../../firmware/apps/ApiBLE/PROTOCOL.md).
Do not copy it here.

This directory adds the command-line way to exercise the protocol. The flags above
map onto the characteristics like this:

| Flags | Service | Characteristics |
|---|---|---|
| `--snapshot`, `--flash`, `--stream`, `--set-cam`, `--cam-params` | Camera `ca00` | `ca01`–`ca05` |
| `--record`, `--mic-settings`, `--set-mic`, `--mic-info` | Microphone `aa00` | `aa01`–`aa05` |
| `--play-wav`, `--upload-wav`, `--speaker-status`, `--set-speaker` | Speaker `ab00` | `ab01`–`ab05` |
| `--pin`, `--set-pin`, `--get-pin`, `--gpio-timed`, `--gpio-state` | HardwareControl `ac00` | `ac01`–`ac03` |
| `--config`, `--show-config`, `--schema` | Config `cf00` | `cf01`–`cf03` |

GPIO **40** is the only pin available for GPIO commands, and only when the TF card
is unused. Audio pins are reserved and answer `pin_reserved`; see
[`HARDWARE.md`](../../firmware/device_drivers/HARDWARE.md) for the reserved set and
why it comes from the driver headers.

HC00 needs a negotiated MTU large enough to carry the JSON command. If the
firmware does not expose the service, the client prints
`HardwareControl unavailable`.

### BLE Throughput

Photo speed over BLE is dominated by the JPEG transfer, not the capture: the
firmware pre-captures continuously at about 20 FPS into a buffered queue.

Three firmware settings control transfer speed. They persist in the NVS namespace
`"cam"` and are explained in full in
[PROTOCOL.md](../../firmware/apps/ApiBLE/PROTOCOL.md#chunk-sizing):

| Setting | Default | Range | Meaning |
|---|---|---|---|
| `ble_mtu` | 517 | 23–517 | Local ATT MTU cap, applied before advertising. Each host still negotiates its own. |
| `chunk_size` | 0 (auto) | 0–508 | Bytes per notification. `0` sizes it from the MTU. |
| `chunk_delay_ms` | 8 | 0–1000 | Pause between notifications. Lower is faster but can drop chunks. |

Try a large MTU with no inter-chunk delay:

```bash
uv run python test_api_ble.py --ble-mtu 517 --chunk-delay-ms 2
```

The client logs the negotiated ATT MTU on connect (`Connected: ... (ATT MTU: 247)`), and the firmware prints the computed chunk size to serial (`CAM BLE: negotiated MTU=... chunk_size=...`). Audio transfers use the same MTU and print `MIC BLE: negotiated MTU=... chunk_size=...`.

Microphone clips have their own persisted `chunk_size` and `chunk_delay_ms` in the NVS `"mic"` namespace. Tune them with `--set-mic chunk_delay_ms=2` or `--set-mic chunk_size=240`.

Compare snapshot timing before/after:

```bash
time uv run python test_api_ble.py --snapshot
```

---

## Capturing a Fast-Moving Object

To freeze a fast-moving object you want a **short exposure** (low `shutter`) with enough light/sensitivity, then transfer the resulting frame over BLE quickly. The relevant camera settings (all persisted via NVS `"cam"`):

| Setting | For fast motion: | Notes |
|---|---|---|
| `aec` | `off` | Disable auto-exposure so manual `shutter`/`gain` take effect. |
| `shutter` | low (e.g. `200`–`600`) | Exposure in sensor units. Lower = shorter exposure = less motion blur, but darker. |
| `gain` | higher (e.g. `10`–`30`) | Sensor gain/ISO to compensate for the short exposure. Watch for noise. |
| `quality` | mid-range (e.g. `10`–`20`) | JPEG quality. Lower = smaller/ faster transfer; higher = more detail. |
| `size` | as needed | Larger = more captured detail but longer transfer; smaller = faster. |

You can also reduce transfer time with the throughput knobs above:
```bash
uv run python test_api_ble.py --ble-mtu 517 --chunk-delay-ms 2
```

### Recommended burst-capture command

Set a short exposure and burst files, saving each to its own JPEG:

```bash
# configure exposure once (persisted), then burst 10 frames as fast as allowed
uv run python test_api_ble.py \
  --set-cam aec=off,shutter=300,gain=20,quality=15 \
  --stream 10 --delay 0 --ble-mtu 517 --chunk-delay-ms 2
```

Notes:
- `--delay 0` captures as quickly as the transfer allows. A smaller `size`/`quality` and lower `chunk-delay-ms` make each frame finish faster, so the burst clears quicker between shots.
- A single "fast object, well-lit" shot needs only the `--set-cam` exposure plus a `--snapshot`:
  ```bash
  uv run python test_api_ble.py \
    --set-cam aec=off,shutter=200,gain=20,quality=12 --snapshot fast.jpg
  ```
- If motion blur persists, lower `shutter` further (e.g. `150`) and raise `gain`; if the shot is too dark/noisy, raise `gain` or `shutter` slightly.

Valid `size` values: `96x96`, `QQVGA`, `QCIF`, `HQVGA`, `240x240`, `QVGA` (default), `CIF`, `HVGA`, `VGA`, `SVGA`, `XGA`, `HD`, `SXGA`, `UXGA`, `FHD`, `QXGA`. Smaller sizes (e.g. `QVGA`/`VGA`) transfer fastest — best for high-speed bursts.

## Troubleshooting

| Symptom | Check |
|---|---|
| `Microphone unavailable` | Reflash current ApiBLE; check AA00 service |
| Mic recording all zeros | L/R=GND, SD=GPIO42, clocks on 14/41, no HC00 conflict |
| Mic recording is quiet | Confirm `gain_auto=1`, speak closer, verify 3.3 V |
| Speaker unavailable | Reflash current ApiBLE; check AB00 service |
| Speaker is silent | SD high, GAIN GND, speaker across +/−, VIN present |
| Speaker is very quiet | Use 5 V VIN and a 4 Ω ≥3 W speaker; volume 100; bulk capacitance |
| `pin_reserved` | GPIO 1/14/41/42/47/48 are audio pins; use GPIO 40 |
| Playback stops on disconnect | Playback is firmware-side; check you are running current ApiBLE |
| Notifications stall | Stay connected while awaiting; reconnect and read AB04 |

### Architecture

```
Host Python (test_api_ble.py)
    └─ ApiBleClient ── bleak ── BLE radio
         └─ ApiBLE firmware (ESP32-S3)
              ├─ CameraBleModule      → CameraController → OV2640 sensor
              ├─ MicrophoneBleModule  → MicrophoneController → INMP441
              ├─ SpeakerBleModule     → SpeakerController → MAX98357A
              ├─ HardwareControlModule → GpioModule → HardwareScheduler → GPIO pins
              └─ ConfigBleModule      → StorageController → NVS
```
