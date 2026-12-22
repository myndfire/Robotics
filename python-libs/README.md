# embedded-system-services

Host-side Python client library for ESP32-S3 embedded system firmware services. Provides reusable async classes for talking to the firmware over **BLE** (Bluetooth Low Energy) and over **HTTP** on the local network.

## Prerequisites

- Python 3.14+
- `uv` package manager
- Bluetooth enabled on the host (for `api_ble`)
- Wi-Fi on the same network as the camera (for `api_http`)
- An ESP32-S3 running the current ApiBLE or ApiHTTP firmware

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
| `api_http` | HTTP | ApiHTTP | Wi-Fi camera: stills, settings, identity, reboot and Wi-Fi reset |
| `board_hub` | — | — | Shared per-board locks and BLE sessions for multiple agents in one process |

## Shared board coordination

When two specialist agents may talk to the same physical board, create one
`BoardHub` per process and inject it into both:

```python
from embedded_system_services import BoardHub

hub = BoardHub()
# specialists ask hub.lock_for(board_key) and hub.ble_session(device_name)
await hub.close()
```

`BoardHub` returns the same lock for equal board keys (`("http", host, port)`
or `("ble", device_name)`) and one shared BLE session per device name.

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
    await api.set_microphone_settings(gain_auto=1, sample_rate=16000)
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

### Wi-Fi camera (`api_http`)

```python
import asyncio
from embedded_system_services import ApiHttpClient

async def main():
    # expected_id makes an IP that now belongs to another camera an error
    async with ApiHttpClient("192.168.1.42", expected_id="CAM-A1B2C3") as cam:
        info = await cam.info()
        print(info.id, info.ip, info.rssi)

        jpeg = await cam.capture(flash=True)
        open("photo.jpg", "wb").write(jpeg)

        await cam.update_settings(quality=10, size="vga")
        print(await cam.settings())

        print(await cam.rename("GARAGE"))    # GARAGE-A1B2C3, reboot required
        await cam.reboot()

asyncio.run(main())
```

- `capture()` rejects a payload that is not a JPEG (no `FF D8` / `FF D9`).
- `update_settings()` sends only the keys you pass.
- Non-2xx replies, and a `X-Camera-Id` mismatch when `expected_id` is set, raise
  `ApiHttpError(status, body)`.
- The firmware answers one request at a time. Serialise requests to the same
  camera; one host may still poll several cameras concurrently.

#### Finding the camera's address

The camera gets its address from the router (DHCP), so the client must be told
it. Three places show the address:

| Where to look | What you see |
|---|---|
| The serial log at boot | `Wi-Fi connected: 192.168.1.140` |
| The router's DHCP client list | the entry named `cam-a1b2c3` |
| `http://192.168.4.1/info` on the setup network | the `ip` field |

The last one works at any site. Join `CAM-xxxxxx-Setup` (password `cam-xxxxxx`,
the camera ID in lower case) and read the address over the camera's own network.

The ID is a prefix, a hyphen, and the last three MAC address bytes, so it never
changes. Only the prefix is user-editable, with `POST /config`.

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
| `set_microphone_settings(**kwargs)` | `sample_rate, duration_ms, gain, gain_auto, ...` | `None` | Update microphone settings |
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
| `gpio.set(pin, value)` | `pin: int, value: int` | `CommandResult` | Drive a GPIO output (same facade on both clients) |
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

### `ApiHttpClient`

One client talks to one camera. `host` is an IP address; pass `expected_id` when
the host keeps a roster, so a DHCP lease change that points the address at
another camera becomes an error.

| Method | Args | Returns | Description |
|---|---|---|---|
| `ApiHttpClient(host, ...)` | `port=80`, `expected_id=None`, `timeout=5.0`, `transport=None` | client | Create a client; use it as `async with` |
| `info()` | — | `CameraInfo` | Read `/info`: id, address, RSSI, memory, current settings |
| `capture(flash=False)` | `flash: bool` | `bytes` | Download one JPEG; rejects a payload that is not a JPEG |
| `settings()` | — | `CameraSettings` | Read the nine camera settings |
| `update_settings(**changes)` | any setting key | `CameraSettings` | Send only the keys you pass, then return the camera's full settings |
| `rename(prefix)` | `prefix: str` | `str` | Change the name; the new id applies after the next reboot |
| `reboot()` | — | `str` | Restart the board; returns `"rebooting"` |
| `reset_wifi()` | — | `str` | Forget the saved Wi-Fi and restart |
| `aclose()` | — | `None` | Close the connections; `async with` calls it for you |

`CameraInfo` has `id`, `ip`, `ap_ip`, `mac`, `rssi`, `channel`, `ap_clients`,
`uptime_ms`, `free_heap`, `psram_free`, `frame_size`, `quality` and `firmware`.
`CameraSettings` has the nine keys in firmware order; its defaults match the
firmware.

Errors raise `ApiHttpError(status, body)`. That covers a non-2xx reply and a
client-side check, such as `409` for an `expected_id` mismatch or `502` for a
capture that is not a JPEG.

## BLE Protocol

The wire protocol is defined in one place:
[`firmware/apps/ApiBLE/PROTOCOL.md`](../firmware/apps/ApiBLE/PROTOCOL.md).
It lists every service UUID, characteristic, payload shape, default value, range
and error code. Do not copy it here.

What this library adds on top of the raw protocol:

- **Connection** — `ApiBleClient(device_name="ApiBLE")` scans for that advertised
  name, connects, and negotiates an MTU.
- **Chunk reassembly** — camera frames delivered on `ca03` and microphone clips on
  `aa03` are collected until the 4-byte little-endian size header has been
  satisfied, then written to a file.
- **Upload** — the client prepends the 4-byte total size to the first `ab03`
  write and sends the rest in MTU-sized pieces.
- **Event waiting** — the client subscribes to `ab04` notifications instead of
  polling, so `wait_for_speaker()` resolves on `play_done`, `stopped`, or `error`.
- **Typed config** — CF01/CF02 values are converted to and from Python types
  using the same bool/int/float/string rules as the firmware.

### Throughput tuning from Python

Camera transfer speed is dominated by how many notifications the JPEG needs. The
firmware auto-sizes the chunk to the negotiated MTU. Override it, and the delay
between chunks, when you need to:

```python
await api.set_camera_settings(ble_mtu=517, chunk_delay_ms=2)
```

Both values persist in the firmware's NVS namespace `"cam"`, so they survive a
reboot. See [PROTOCOL.md](../firmware/apps/ApiBLE/PROTOCOL.md#chunk-sizing) for
the exact formula and the 20–510 byte clamp.

## HTTP Protocol

The wire contract is defined once in
[`firmware/apps/ApiHTTP/API.md`](../firmware/apps/ApiHTTP/API.md): every route,
field, range and error code. Do not copy it here.

What this library adds on top of the raw contract:

- **ID check** — every reply carries `X-Camera-Id`. With `expected_id` set, a
  different camera raises `ApiHttpError(409, ...)`.
- **Settings codec** — `CameraSettings` maps the JSON settings object to
  attributes in firmware order, with the shared schema's defaults.
- **GPIO facade** — `ApiHttpClient.gpio` speaks the same HC00 commands as the
  BLE client (`set`, `get`, `set_mode`, `set_timed`, `state`) through
  `POST /gpio/command`, and returns the shared `CommandResult`.
- **Partial updates** — `update_settings()` sends only the keys you pass, so it
  cannot reset the others.
- **JPEG check** — `capture()` verifies the `FF D8` / `FF D9` markers.
- **One request at a time** — the firmware serves one request per camera, so
  serialise calls to the same address. Different cameras can run concurrently.

## Testing

Unit tests use only the standard library:

```bash
cd python-libs
uv run python -m unittest discover -s tests -v
```

Hardware integration tests live in `../test/host/` for BLE:

```bash
cd ../test/host
uv sync
uv run python test_api_ble.py --snapshot
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
uv run python test_api_ble.py --gpio-state
```

The HTTP camera is tested with shell scripts beside the app:

```bash
cd ../firmware/apps/ApiHTTP/test
./run_all.sh http://<camera-ip>
```

See [`firmware/apps/ApiHTTP/test/README.md`](../firmware/apps/ApiHTTP/test/README.md)
for the destructive opt-ins and exit codes.

## Troubleshooting

| Symptom | Check |
|---|---|
| `Microphone unavailable` / `Speaker unavailable` | Reflash current ApiBLE firmware; the services are optional |
| `Not connected` | Call `await api.connect()` first |
| Speaker future never completes | Stay connected while waiting, or reconnect and read AB04 |
| Quiet mic recording | Confirm `gain_auto=1`; see [`HARDWARE.md`](../firmware/device_drivers/HARDWARE.md) |
| Quiet speaker | Use 5 V VIN and a 4 Ω ≥3 W speaker; set volume 100 |
| `pin_reserved` | GPIO 1/14/41/42/47/48 are audio pins; use GPIO 40 |
| `ApiHttpError(409, ...)` | The address answered as a different camera. Look the address up again, or drop `expected_id` while testing |
| `ApiHttpError(404, ...)` | Old firmware, or a typo in the path; compare with `firmware/apps/ApiHTTP/API.md` |
| HTTP request times out | The camera is on another network, or the network isolates clients. Try the setup network at `192.168.4.1` |

## Dependencies

- Python >= 3.14
- `bleak` >= 0.22 (BLE client, async)
- `httpx` >= 0.27 (HTTP client for `api_http`, async)

## Related

- [ApiBLE BLE protocol](../firmware/apps/ApiBLE/PROTOCOL.md) — the wire specification this client implements
- [ApiHTTP API contract](../firmware/apps/ApiHTTP/API.md) — the HTTP wire specification
- [ApiHTTP README](../firmware/apps/ApiHTTP/README.md) — camera setup, finding it again, endpoints
- [Hardware guide](../firmware/device_drivers/HARDWARE.md) — pin map, wiring, power, audio troubleshooting
- [ApiBLE README](../firmware/apps/ApiBLE/README.md) — firmware setup, tests, and Python examples
- [camera_agent README](../Agents/camera_agent/README.md) — AI agent that uses this library
- [test/host README](../test/host/README.md) — detailed test documentation
- [Firmware device drivers](../firmware/device_drivers/) — C++ drivers this library talks to
- [Robotics root README](../README.md) — full project overview
