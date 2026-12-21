# ApiHTTP transport (default)

How the camera agent talks to an ESP32-S3 running the **ApiHTTP** firmware over
Wi-Fi. This is the default and only documented way to run the agent; the
Bluetooth path is in [`README.ApiBLE.md`](README.ApiBLE.md).

For the firmware side — captive portal, Wi-Fi setup, the HTTP API itself — read
[`firmware/apps/ApiHTTP/README.md`](../../firmware/apps/ApiHTTP/README.md) and
[`API.md`](../../firmware/apps/ApiHTTP/API.md).

## What you need

- ESP32-S3 CAM board flashed with ApiHTTP
- Board and computer on the same Wi-Fi network
- The board's address from the serial log (`Wi-Fi connected: <ip>`)
- Ollama running locally with `qwen3.5:9b-mlx` and `gemma4:e4b-mlx`
- Python 3.14+ and `uv`

No Bluetooth is involved.

## Flash and verify

Run this from the repository root:

```bash
cd firmware/apps/ApiHTTP
pio run --target upload --target monitor
```

`--target upload --target monitor` flashes the board and opens the serial log in
one step. The upload ends with a reset, so the monitor sees the whole boot.

You should see:

```text
ApiHTTP booting as CAM-4015F0
Wi-Fi connected: 192.168.1.16
ApiHTTP ready
Camera ready
```

`CAM-4015F0` and `192.168.1.16` are examples; yours will differ. Note the
address after `Wi-Fi connected:` — the rest of this page calls it `<ip>`.

Confirm the HTTP side (from any directory):

```bash
curl http://<ip>/info
```

Success: one JSON object with `"id"` and `"ip"`.

### If the serial log is blank

ApiHTTP prints only during boot. A monitor opened afterwards shows nothing, and
that is normal. Pick one row and run both commands exactly as written:

| Goal | Terminal 1 | Terminal 2 |
|---|---|---|
| Reset and watch the log | `cd firmware/apps/ApiHTTP`<br>`pio run --target monitor` | `curl -X POST http://<ip>/reboot` |
| Reset and tail automatically | `cd firmware/apps/ApiHTTP`<br>`./tools/monitor.py` | — |
| Reflash and monitor | `cd firmware/apps/ApiHTTP`<br>`pio run --target upload --target monitor` | — |

Run the `pio` rows in a normal terminal window. `pio` refuses to start its
monitor when stdin or stdout is piped or redirected ("requires an interactive
terminal"), so `pio ... | tee log` and background scripts will not work.

`tools/monitor.py` needs no packages beyond the Python that macOS or Linux
ship. It pulls the port's RTS line to reset the chip, prints each line with an
elapsed time, and exits a few quiet seconds after the boot log ends.

The serial speed is 921600, set by `monitor_speed` in `platformio.ini`; `pio`
passes it for you.

To check that the board is running without serial output:

```bash
curl http://<ip>/info
```

A large `uptime_ms` means it is up and quiet, which is exactly why the log was
empty.

## Configure

```bash
cd Agents/camera_agent
cp .env.example .env
```

```bash
CAMERA_AGENT_TRANSPORT=http
CAMERA_AGENT_HTTP_HOST=192.168.1.16
# CAMERA_AGENT_HTTP_PORT=80
# CAMERA_AGENT_HTTP_TIMEOUT=5
# CAMERA_AGENT_CAMERA_ID=CAM-4015F0

CAMERA_AGENT_PROVIDER=ollama
CAMERA_AGENT_MODEL=qwen3.5:9b-mlx
CAMERA_AGENT_BASE_URL=http://localhost:11434/v1
CAMERA_AGENT_API_KEY=ollama
CAMERA_AGENT_VISION_MODEL=gemma4:e4b-mlx
```

`CAMERA_AGENT_CAMERA_ID` is optional: set it and the client refuses to talk to a
different board that happens to hold the same address.

## Run

```bash
uv run python -m camera_agent.main
```

The banner confirms `Transport: HTTP (ApiHTTP at <host>)`.

## Session

`HttpDevice` (in `src/camera_agent/http.py`) owns one `ApiHttpClient` for the
whole process and an `asyncio.Lock`. Every tool does:

```python
async with ctx.deps.session() as client:
    ...calls...
```

The lock matters because ApiHTTP serves one request at a time: a capture and a
GPIO write must not be in flight together, and a photo series holds the lock
until it finishes. There is no connect step and no reconnect logic; `httpx`
manages sockets, and a dropped request surfaces as an error from the tool.

## Tools

| Tool | Endpoint | Notes |
|---|---|---|
| `take_picture_http` | `POST /camera/settings`, `GET /camera/capture` | One shutter press; applies `aec`/`shutter`/`gain`/`quality` or an explicit `settings` object, saves the JPEG |
| `take_pictures_http` | same, repeated | One settings payload for the whole series; saves `<prefix>1.jpg`, `<prefix>2.jpg`, …; sleeps between captures |
| `take_picture_with_flash_http` | `GET /camera/capture?flash=1` | One flash photo; LED on, 150 ms warm-up, capture, LED off |
| `describe_picture` | none | Reads the file, calls the vision model |
| `configure_pin_http` | `POST /gpio/command` `gpio.set_mode` | `out`, `in`, `ain` |
| `set_pin_http` | `gpio.set` | Configures the pin as an output automatically |
| `read_pin_http` | `gpio.get` | Requires a configured input pin |
| `set_pin_timed_http` | `gpio.set_timed` | Device owns the timer; returns immediately |
| `set_device_http` | `gpio.set` | Named device from `CAMERA_AGENT_GPIO_DEVICES` |
| `set_device_timed_http` | `gpio.set_timed` | Named device, explicit final state |
| `get_camera_settings_http` | `GET /camera/settings` | Read all fourteen values |
| `set_camera_settings_http` | `POST /camera/settings` | Change only the fields given; stored in NVS |
| `reset_camera_settings_http` | `POST /camera/factory_settings`, `POST /camera/settings` | Reset to factory values immediately; applied and stored in NVS |
| `set_flash_http` | `POST /camera/command` `flash_on`/`flash_off` | Hold the LED on across captures, or turn it off |
| `set_display_line_http` | `POST /display/command` `display.set` | Write any OLED line 0-3; optional font `small`/`medium`/`large` |
| `clear_display_line_http` | `POST /display/command` `display.clear` | Blank any OLED line 0-3 |

Settings sent by a capture are persisted to the camera's NVS, exactly like the
BLE path, so they carry across requests and transports. The reserved exposure
keys (`flash_gain`, `flash_shutter`) belong to the firmware's flash sequence.

`take_picture_http` and `take_picture_with_flash_http` accept an optional
`settings` object (the same fourteen setting names as `POST /camera/settings`).
When supplied it is posted exactly as given before the shot and replaces the
individual `aec`/`shutter`/`gain`/`quality` arguments. For photos with
different per-photo settings, call `take_picture_http` once per photo with a
distinct `output_path` and settings object:

```python
await take_picture_http(ctx, "shutter-100.jpg",
                        settings={"aec": False, "shutter": 100, "gain": 20})
await take_picture_http(ctx, "shutter-200.jpg",
                        settings={"aec": False, "shutter": 200, "gain": 20})
```

### Qualitative requests

`set_camera_settings_http` lets the model translate a request like “the picture
needs to be brighter” into actual settings before it captures:

| User says | Settings applied |
|---|---|
| “brighter” / “too dark” | `brightness` 1–2; for dim scenes with motion, `aec=false`, higher `gain` or `shutter` |
| “darker” / “too bright” | `brightness` −1…−2 |
| “sharper” / “more detail” | lower `quality` number (e.g. 12), larger `size` |
| “smaller file” / “faster” | higher `quality` number (e.g. 30), smaller `size` |
| “less motion blur” | `aec=false`, lower `shutter`, higher `gain` |
| “black and white” / “sepia” / “negative” | `effect` 2 / 6 / 1 |
| “warmer” / “indoor” / “daylight” / “overcast” | `wb` home or office / sunny / cloudy |
| “mirror” / “upside down” | `hflip=true` / `vflip=true` |

Relative requests (“brighter”, “sharper”) start from the current value: the
agent reads the settings first, steps from there, and changes course when a
value is already at its limit.

The change is applied and written to NVS before the photo and survives a reboot.
One exception: capture tools apply `aec`/`shutter`/`gain` on every shot (their
fast-motion defaults, or the values you pass to the capture tool). For exposure
changes that must be used for the picture, pass them to the capture tool as
well; brightness, size, quality, `wb`, `effect` and the flips are not touched by
a capture. `reset_camera_settings_http` resets the camera to factory values
immediately: it stages the factory values and applies them to the running
camera, so the next photo uses them.

GPIO rules from the firmware:

- `POST /gpio/command` always answers HTTP 200; the result is in `ok`/`error`.
- A camera pin answers `pin_reserved`.
- Modes persist across reboots; output values do not, and outputs boot LOW.

## Live check

```bash
CAMERA_AGENT_HTTP_HOST=192.168.1.16 uv run python tests/live_check.py
```

It captures a normal and a flash photo, drives GPIO 40 high and low, checks that
GPIO 3 is reserved, changes and restores `quality`, and holds the flash LED on
and off. Every camera setting is restored at the end. See
[`tests/README.md`](tests/README.md).

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| Connection error / timeout | Board off, wrong IP, or the computer is on another network; test `curl http://<ip>/info` |
| `curl` says `No route to host` but a browser works | macOS blocked the terminal's local-network access; enable it under System Settings → Privacy & Security → Local Network |
| `503 camera_unavailable` | The camera is still starting, or another capture holds the lock; wait a second |
| `500 storage_failed` | NVS refused a settings write; the change is live but will not survive a reboot |
| `pin_reserved` on a GPIO tool | The pin belongs to the camera; choose a free pin (GPIO 40 on the reference board) |
| `invalid_pin` / `invalid_mode` / `invalid_value` | Command fields are out of range; see `GET /gpio/capabilities` |
| `GPIO X is not configured` | Configure the pin with `in`/`ain` before reading |
| `expected_id` mismatch error | The address now belongs to another camera; check `GET /info` and update `CAMERA_AGENT_CAMERA_ID` |
| `pio run --target monitor` shows nothing | The monitor attached after boot; ApiHTTP only prints during startup. Reset with `./tools/monitor.py`, `--target upload --target monitor`, or `POST /reboot` while a monitor is open |
| The monitor was blank but `/info` reports a large `uptime_ms` | Not a fault: the board has been running quietly since its last reset |
| Photos are black | Light the scene or use the flash tool; check the camera is not occluded |
| `Camera rejected the settings change: bad_value` | A value is out of range; see `GET /camera/params` for limits |
| Factory reset “did nothing” | `reset_camera_settings_http` now applies factory values immediately; check `get_camera_settings_http` if using an older build |
| LED stays on | It was turned on with `set_flash_http`; turn it off with the same tool (`on=false`) |

## Related firmware checks

The HTTP API has its own shell suite against a real board:

```bash
cd firmware/apps/ApiHTTP
./test/run_all.sh http://192.168.1.16
```

That suite covers every route, settings persistence, GPIO and admin commands.
