# embedded-system-services

Host-side Python client library for ESP32-S3 embedded system firmware services. Provides a reusable async class for communicating with ESP32-S3 firmware over **BLE** (Bluetooth Low Energy).

## Prerequisites

- Python 3.10+
- `uv` package manager
- Bluetooth enabled on the host
- An ESP32-S3 running the current ApiBLE firmware

## Install

```bash
# From PyPI (when published)
pip install embedded-system-services

# From local checkout (development)
pip install -e /path/to/Robotics/python-libs

# With uv (recommended)
cd /path/to/Robotics/python-libs
uv pip install -e .
```

For the host test environment, use the `test/host` project instead:

```bash
cd /path/to/Robotics/test/host
uv sync
```

## Modules Overview

| Module | Protocol | Firmware Service | What it controls |
|---|---|---|---|
| `api_ble` | BLE GATT | ApiBLE | Unified: HardwareControl + Camera + Microphone + Speaker + Config |

## Usage

### Unified BLE (`api_ble`) — Recommended

```python
import asyncio
from embedded_system_services import ApiBleClient

async def main():
    api = ApiBleClient(device_name="ApiBLE")

    await api.connect()

    # Camera
    await api.capture("photo.jpg")
    await api.set_camera_settings(quality=10)
    await api.capture_with_flash("night.jpg")

    # Microphone (AA00)
    await api.set_microphone_settings(gain=800, sample_rate=16000)
    await api.record_audio("recording.wav", duration_ms=3000)

    # Speaker (AB00)
    await api.set_speaker_settings(volume=100)
    await api.play_speaker_wav("recording.wav")  # waits for play_done
    await api.play_speaker_wav("notice.wav", wait=False)  # keeps playing

    # GPIO (HC00) — GPIO 40 is the only unreserved pin
    await api.gpio.set_mode(40, "out")
    await api.gpio.set(40, 1)
    value = await api.gpio.get(40)
    await api.gpio.set_timed(
        pin=40, value=0, duration_sec=5, final_value=1
    )
    await api.gpio.state()
    print(api.drain_events())

    # Config
    await api.set_config(tenant_id="abc", user_id="xyz")
    cfg = await api.get_config()
    print(cfg)

    await api.disconnect()

asyncio.run(main())
```

### Speaker async workflow

`play_speaker()` is event-driven: it waits for `play_done`, `stopped`, or
`error` on the AB04 notification channel. `wait=False` returns immediately and
playback continues after the client disconnects.

```python
# Fire-and-forget
await api.play_speaker_wav("notice.wav", wait=False)
await api.disconnect()

# Reconnect later and resume monitoring
await api.connect()
status = await api.get_speaker_status()
if status["state"] == "playing":
    result = await api.wait_for_speaker()
    print(result)
```

If the BLE link drops while a playback future is pending, that future fails with
a disconnect error, but the ESP32 keeps playing. Reconnect and use
`get_speaker_status()` / `wait_for_speaker()` to resynchronize.

## API Reference

### `ApiBleClient`

| Method | Args | Returns | Description |
|---|---|---|---|
| `connect(name)` | `name: str = "ApiBLE"` | `None` | Scan and connect |
| `disconnect()` | — | `None` | Disconnect |
| `capture(path)` | `output_path: str` | `dict` | Take photo, save JPEG |
| `capture_with_flash(path)` | `output_path: str` | `dict` | Take photo using the firmware's atomic flash-snapshot command |
| `flash_capture(path)` | `output_path: str` | `dict` | Compatibility alias for `capture_with_flash()` |
| `stream(count, delay, pattern)` | `count: int, delay_sec: float` | `list[dict]` | Capture N photos |
| `get_camera_settings()` | — | `dict` | Read camera settings |
| `set_camera_settings(**kwargs)` | `quality, size, brightness, ...` | `None` | Update camera settings |
| `get_camera_params()` | — | `dict` | Read valid settings schema |
| `record_audio(path, duration_ms)` | `output_path: str`, `duration_ms: int` | `dict` | Record a WAV clip and save it |
| `stop_recording()` | — | `None` | Stop an in-progress recording |
| `get_microphone_settings()` | — | `dict` | Read microphone settings |
| `set_microphone_settings(**kwargs)` | `sample_rate, duration_ms, gain, ...` | `None` | Update microphone settings |
| `get_microphone_params()` | — | `dict` | Read valid microphone settings schema |
| `get_microphone_info()` | — | `dict` | Read last recording metadata |
| `upload_speaker_wav(path)` | `path: str` | `dict` | Upload a PCM WAV clip |
| `play_speaker(wait)` | `wait: bool = True` | `dict` | Play the uploaded clip |
| `play_speaker_wav(path, wait)` | `path: str`, `wait: bool = True` | `dict` | Upload and play |
| `stop_speaker()` | — | `None` | Stop playback |
| `clear_speaker()` | — | `None` | Free the uploaded clip |
| `wait_for_speaker(timeout)` | `timeout: float` | `dict` | Wait for playback completion |
| `get_speaker_status()` | — | `dict` | Read speaker state/events |
| `get_speaker_settings()` / `set_speaker_settings(**kwargs)` | `volume` | `dict` / `None` | Read/update speaker settings |
| `get_speaker_params()` | — | `dict` | Read valid speaker settings schema |
| `gpio.set(pin, value)` | `pin: int, value: int` | `CommandResult` | Drive a GPIO output |
| `gpio.get(pin)` | `pin: int` | `CommandResult` | Read a GPIO pin |
| `gpio.set_mode(pin, mode)` | `pin: int, mode: str` | `CommandResult` | GPIO mode: `"out"`, `"in"`, `"ain"` |
| `gpio.set_timed(pin, value, duration_sec, final_value)` | all required | `CommandResult` | Hold a GPIO level, then drive an explicit final level |
| `gpio.state()` | — | `CommandResult` | Read all configured pins |
| `execute(op, **args)` | `op: str` | `CommandResult` | Raw HC00 JSON command |
| `drain_events()` | — | `list[dict]` | Return and clear `gpio.final` events |
| `get_config()` | — | `dict` | Read all config keys |
| `set_config(**kwargs)` | `key=value` | `None` | Set typed config keys |
| `get_config_schema()` | — | `str` | Read config schema |
| `reset_config()` | — | `None` | Clear all config |

## BLE Protocol Details

### Camera Service (`0000CA00-0000-1000-8000-00805F9B34FB`)

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| Control (CA01) | `...CA01` | Write | Commands: `snapshot`, `flash_snapshot`, `flash_on`, `flash_off` |
| Settings (CA02) | `...CA02` | Write+Read | Key=value pairs: `quality=10,size=QVGA` |
| Frame (CA03) | `...CA03` | Notify | Chunked JPEG delivery (chunk_size-byte chunks) |
| Info (CA04) | `...CA04` | Read | Frame metadata: `{"size":N,"w":W,"h":H,"q":Q}` |
| Params (CA05) | `...CA05` | Read | Valid settings schema |

Frame chunking protocol:
1. First notification: `[4 bytes total_size LE]` + up to `chunk_size` bytes JPEG
2. Subsequent: up to `chunk_size` bytes continuation
3. Client accumulates until `total_size` reached

The firmware auto-sizes `chunk_size` to the negotiated ATT MTU (one notification per chunk) and exposes `ble_mtu`, `chunk_size`, and `chunk_delay_ms` as persisted camera settings (see [BLE Throughput](../test/host/README.md#ble-throughput)). Set them over the air via `set_camera_settings`:

```python
await api.set_camera_settings(ble_mtu=517, chunk_delay_ms=2)
```

### Microphone Service (`0000AA00-0000-1000-8000-00805F9B34FB`)

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| Control (AA01) | `...AA01` | Write | Commands: `record`, `record:<ms>`, `stop` |
| Settings (AA02) | `...AA02` | Write+Read | Key=value pairs: `sample_rate=16000,gain=400` |
| Audio (AA03) | `...AA03` | Notify | Chunked WAV delivery |
| Info (AA04) | `...AA04` | Read | Recording metadata: `{"size":N,"rate":R,"duration_ms":D,...}` |
| Params (AA05) | `...AA05` | Read | Valid settings schema |

WAV chunking uses the same framing as camera frames:

1. First notification: `[4 bytes total_size LE]` + up to `chunk_size` bytes WAV
2. Subsequent: up to `chunk_size` bytes continuation
3. Client accumulates until `total_size` reached

Recording settings are persisted in NVS namespace `"mic"`:

| Setting | Default | Meaning |
|---|---|---|
| `sample_rate` | `16000` | Capture rate in Hz |
| `duration_ms` | `3000` | Default clip duration |
| `gain` | `400` | Digital gain in percent (12 dB) |
| `chunk_size` | `0` | `0` auto-sizes from the negotiated MTU |
| `chunk_delay_ms` | `8` | Delay between audio notifications |

The firmware applies a 100 Hz high-pass filter before sending audio.

### Speaker Service (`0000AB00-0000-1000-8000-00805F9B34FB`)

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| Control (AB01) | `...AB01` | Write | Commands: `play`, `stop`, `clear` |
| Settings (AB02) | `...AB02` | Write+Read | `volume=70` |
| Audio (AB03) | `...AB03` | Write | Chunked WAV upload; first write has a 4-byte LE total size |
| Status (AB04) | `...AB04` | Read+Notify | State/event JSON |
| Params (AB05) | `...AB05` | Read | Valid settings schema |

Upload protocol:

1. Host writes `[4-byte total WAV size][first chunk]` to AB03.
2. Host writes the remaining chunks.
3. Firmware sends `upload_done` or `upload_error` on AB04.
4. Host writes `play` to AB01.
5. Firmware sends `play_started`, then `play_done`, `stopped`, or `error`.

WAV requirements: PCM, 16-bit, mono or stereo, 8–48 kHz, max 2 MB. The client
waits on AB04 notifications rather than polling.

Playback continues after BLE disconnect. Status notifications require an active
connection; reconnect and call `get_speaker_status()` or `wait_for_speaker()`.

### HardwareControl Service (`0000AC00-0000-1000-8000-00805F9B34FB`)

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| Command (AC01) | `...AC01` | Write | JSON command |
| Response (AC02) | `...AC02` | Notify | JSON response and `gpio.final` events |
| Capabilities (AC03) | `...AC03` | Read | JSON protocol version and supported ops |

Example:
```json
{"id":43,"op":"gpio.set_timed","pin":40,"value":0,"duration_ms":5000,"final_value":1}
```

`gpio.set_timed` requires all fields. The device owns the timer and emits a
`gpio.final` event when the final state is applied.

### Config Service (`0000CF00-0000-1000-8000-00805F9B34FB`)

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| Control (CF01) | `...CF01` | Write | `key=val,key=val,...` partial updates |
| State (CF02) | `...CF02` | Read | Full state string |
| Schema (CF03) | `...CF03` | Read | Schema: `key:type:default` |

Type auto-detection on first write:
- `"true"` / `"false"` → bool
- all digits → int
- digits + `.` → float
- else → String

## Testing

Unit tests use only the standard library:

```bash
cd python-libs
uv run python -m unittest discover -s tests -v
```

Hardware integration tests live in `../test/host/`:

```bash
cd ../test/host
uv sync
uv run python test_api_ble.py --snapshot
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
uv run python test_api_ble.py --gpio-state
```

## Troubleshooting

| Symptom | Check |
|---|---|
| `Microphone unavailable` / `Speaker unavailable` | Reflash current ApiBLE firmware; the services are optional |
| `Not connected` | Call `await api.connect()` first |
| Speaker future never completes | Stay connected while waiting, or reconnect and read AB04 |
| Quiet mic recording | Raise `gain` to 800; see `../docs/hardware.md` |
| Quiet speaker | Use 5 V VIN and a 4 Ω ≥3 W speaker; set volume 100 |
| `pin_reserved` | GPIO 1/14/41/42/47/48 are audio pins; use GPIO 40 |

## Dependencies

- Python >= 3.10
- `bleak` >= 0.22 (BLE client, async)

## Related

- [Robotics root README](../README.md) — Full project overview
- [docs/hardware.md](../docs/hardware.md) — Pin map, wiring, power, audio troubleshooting
- [ApiBLE README](../firmware/apps/ApiBLE/README.md) — Firmware setup, tests, and Python examples
- [camera_agent README](../camera_agent/README.md) — AI agent that uses this library
- [test/host README](../test/host/README.md) — Detailed test documentation
- [Firmware device drivers](../firmware/device_drivers/) — C++ drivers this library talks to
