# embedded-system-services

Host-side Python client library for ESP32-S3 embedded system firmware services. Provides a reusable async class for communicating with ESP32-S3 firmware over **BLE** (Bluetooth Low Energy).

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

## Modules Overview

| Module | Protocol | Firmware Service | What it controls |
|---|---|---|---|
| `api_ble` | BLE GATT | ApiBLE | Unified: HardwareControl + Camera + Microphone + Config |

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
    await api.record_audio("recording.wav", duration_ms=3000)
    await api.set_microphone_settings(gain=200)

    # GPIO (HC00)
    await api.gpio.set_mode(1, "out")
    await api.gpio.set(1, 1)
    value = await api.gpio.get(14)
    await api.gpio.set_timed(
        pin=14, value=0, duration_sec=5, final_value=1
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

### HardwareControl Service (`0000AC00-0000-1000-8000-00805F9B34FB`)

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| Command (AC01) | `...AC01` | Write | JSON command |
| Response (AC02) | `...AC02` | Notify | JSON response and `gpio.final` events |
| Capabilities (AC03) | `...AC03` | Read | JSON protocol version and supported ops |

Example:
```json
{"id":43,"op":"gpio.set_timed","pin":14,"value":0,"duration_ms":5000,"final_value":1}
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

See `../test/host/` for integration tests:

```bash
cd ../test/host
uv sync
uv run python test_api_ble.py --snapshot
uv run python test_api_ble.py --stream 3
uv run python test_api_ble.py --config tenant_id=abc
```

## Dependencies

- Python >= 3.11
- `bleak` >= 0.22 (BLE client, async)

## Related

- [Robotics root README](../README.md) — Full project overview
- [camera_agent README](../camera_agent/README.md) — AI agent that uses this library
- [test/host README](../test/host/README.md) — Detailed test documentation
- [Firmware device drivers](../firmware/device_drivers/) — C++ drivers this library talks to
