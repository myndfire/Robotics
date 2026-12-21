# ApiHTTP API contract

This is the HTTP interface of the ApiHTTP firmware: what you can ask the camera
and what it answers. The base URL is `http://<camera-ip>/`, port 80, no
password.

Read [`README.md`](README.md) first if you have not flashed a board yet. Read
[`DESIGN.md`](DESIGN.md) if you are changing the firmware.

The camera speaks two protocols: this HTTP API and the Bluetooth API in
[`../ApiBLE/PROTOCOL.md`](../ApiBLE/PROTOCOL.md). They expose the **same camera
settings and the same four commands**, because both link the shared schema in
`firmware/services/CameraSettings`. A skill learned on one works on the other;
the [last section](#bluetooth-parity) maps them.

## Before you start: five ideas

1. **Every reply is JSON, except a photo.** JSON looks like
   `{"quality":20}`. A photo is binary image data (`image/jpeg`), so it cannot
   be JSON; that is the only exception in this API.
2. **Errors are JSON too:** `{"error":"unknown_key"}`. The HTTP status code
   says what kind of failure it is; the `error` word says exactly which.
3. **A settings change is live and permanent.** The firmware applies it to the
   sensor and writes it to NVS (the board's small permanent memory), exactly
   like the Bluetooth side. It survives a reboot until you change it back.
4. **Send only what you want to change.** `{"quality":10}` changes quality and
   leaves the other thirteen settings alone.
5. **One request at a time.** The board serves one request at a time. Two
   simultaneous requests are handled in sequence, so they feel slower, not
   broken.

## Common behaviour

**Headers on every response**

| Header | Value | Meaning |
|---|---|---|
| `X-Camera-Id` | e.g. `CAM-A1B2C3` | Which camera answered. After a DHCP change an address can belong to another board, so trust this over the IP. |
| `Cache-Control` | `no-store` | Browsers and proxies must not serve an old photo. |

**Request bodies**

JSON objects are the documented form. Send them with
`Content-Type: application/json`:

```bash
curl -X POST -H 'Content-Type: application/json' \
     -d '{"quality":10}' http://192.168.1.16/camera/settings
```

The old text form (`-d 'quality=10'`) is still accepted as a fallback, so older
scripts keep working. New scripts should send JSON.

**Concurrency**

One request is handled at a time. A second request waits for the first to
finish; expect roughly double the response time, not an error. A polling host
should send one request at a time per camera.

## The fourteen camera settings

The same fourteen keys reach both APIs. `CameraSettings` in
`firmware/services/CameraSettings/src/CameraSettings.h` is the single definition
of their names, ranges and defaults.

| Key | What it does, in plain words | Values | Default |
|---|---|---|---|
| `size` | How big each photo is. Bigger sizes show more detail and take longer to send. | `96x96`, `qqvga`, `qcif`, `hqvga`, `240x240`, `qvga`, `cif`, `hvga`, `vga`, `svga`, `xga`, `hd`, `sxga`, `uxga`, `fhd`, `p_hd`, `p_3mp`, `qxga`, `qhd`, `wqxga`, `p_fhd`, `qsxga` | `qvga` |
| `quality` | JPEG compression. **0 is the best picture and the largest file; 63 is the smallest and roughest.** | `0`–`63` | `20` |
| `brightness` | How light or dark the picture is. | `-2`–`2` | `0` |
| `contrast` | Difference between light and dark areas. | `-2`–`2` | `0` |
| `saturation` | Colour strength; low values look grey. | `-2`–`2` | `0` |
| `effect` | Colour filter: `0` off, `1` negative, `2` black and white, `3` red tint, `4` green tint, `5` blue tint, `6` sepia. | `0`–`6` | `0` |
| `vflip` | Turn the picture upside down. | `true`/`false` | `false` |
| `hflip` | Mirror the picture left to right. | `true`/`false` | `false` |
| `wb` | White balance: which light the colours are corrected for. | `auto`, `sunny`, `cloudy`, `office`, `home` | `auto` |
| `aec` | Automatic exposure. On: the camera chooses brightness itself. Off: you choose with `shutter` and `gain`. | `true`/`false` | `true` |
| `shutter` | How long the sensor collects light when `aec` is off. Bigger is brighter but blurrier. | `0`–`1200` | `0` |
| `gain` | How much the sensor amplifies the signal when `aec` is off. Bigger is brighter but noisier. | `0`–`30` | `0` |
| `flash_gain` | The `gain` used while the flash LED is on. | `0`–`30` | `20` |
| `flash_shutter` | The `shutter` used while the flash LED is on. | `0`–`1200` | `800` |

Size names are case-insensitive (`QVGA` works); replies always use lower case.

## GET /camera/settings

Read all current settings.

```bash
curl http://192.168.1.16/camera/settings
```

```json
{
  "settings": {
    "size": "qvga",
    "quality": 20,
    "brightness": 0,
    "contrast": 0,
    "saturation": 0,
    "effect": 0,
    "vflip": false,
    "hflip": false,
    "wb": "auto",
    "aec": true,
    "shutter": 0,
    "gain": 0,
    "flash_gain": 20,
    "flash_shutter": 800
  }
}
```

| | |
|---|---|
| Success | `200`, `application/json` |
| Body | `{"settings":{...}}` with all fourteen keys, in the order above |

## POST /camera/settings

Change any subset of the settings.

```bash
curl -X POST -H 'Content-Type: application/json' \
     -d '{"quality":10,"size":"vga"}' \
     http://192.168.1.16/camera/settings
```

```json
{"settings":{"size":"vga","quality":10,"brightness":0,"contrast":0,"saturation":0,"effect":0,"vflip":false,"hflip":false,"wb":"auto","aec":true,"shutter":0,"gain":0,"flash_gain":20,"flash_shutter":800}}
```

| | |
|---|---|
| Request body | One JSON object with any of the fourteen keys |
| Success | `200`, `application/json`, the complete settings *after* the change |
| Atomic | One unknown key or one bad value rejects the whole request; nothing changes |
| Persistence | The new values are written to NVS (`cam` namespace) before the reply |
| Old form | `-d 'quality=10'` and `?quality=10` are still accepted |
| Round trip | The `{"settings":{...}}` body from `GET` can be posted back unchanged |

Order of operations: apply to the sensor, then write to NVS. Two failures are
possible and have different meanings:

| Reply | Meaning | Is the change alive? |
|---|---|---|
| `500 {"error":"apply_failed"}` | The camera driver rejected a value that passed validation. Nothing was stored. | No |
| `500 {"error":"storage_failed"}` | The sensor accepted the value but NVS refused the write (usually a full partition). | Yes, until the next reboot |

A write that arrives while the camera is still starting answers `503
{"error":"camera_unavailable"}` with `Retry-After: 1`; nothing is stored. That
window ends at the `Camera ready` line in the serial log.

## POST /camera/factory_settings

Save the factory values in NVS without changing what the camera is doing right
now. The name says what it does: these are the values a factory-fresh board
would have, not a new tuning.

```bash
curl -X POST http://192.168.1.16/camera/factory_settings
```

```json
{
  "factory_settings": {
    "size": "qvga", "quality": 20, "brightness": 0, "contrast": 0,
    "saturation": 0, "effect": 0, "vflip": false, "hflip": false,
    "wb": "auto", "aec": true, "shutter": 0, "gain": 0,
    "flash_gain": 20, "flash_shutter": 800
  },
  "applied": false,
  "reboot_required": true
}
```

| | |
|---|---|
| Request body | none |
| Success | `200`, `application/json` |
| Effect now | **None.** The sensor keeps every current value |
| Effect after the next boot | The camera starts on the values in `factory_settings` |

This is the difference from `POST /camera/settings`: that one changes the picture
immediately *and* saves; this one only saves. A common use is "stage a factory
reset" — the camera keeps working on its tuned values until the next planned
restart, then comes back on the factory values.

Where the factory values live: they are compile-time initialisers in
`firmware/services/CameraSettings/src/CameraSettings.h`, not a second NVS
record. This route writes them into the same `cam` namespace that
`POST /camera/settings` uses, which is why they take effect at the next boot.
There is no separate factory area to keep in sync.

A refused NVS write answers `500 {"error":"storage_failed"}` and changes nothing.

## GET /camera/params

The machine-readable schema: what keys exist, their limits and defaults. Use it
to build a form instead of hard-coding the table above.

```bash
curl http://192.168.1.16/camera/params
```

```json
{
  "params": {
    "size": {"type": "enum", "values": ["96x96", "qqvga", "..."], "def": "qvga"},
    "quality": {"min": 0, "max": 63, "def": 20},
    "vflip": {"type": "bool", "def": false},
    "wb": {"type": "enum", "values": ["auto", "sunny", "cloudy", "office", "home"], "def": "auto"}
  }
}
```

This is the same document the Bluetooth characteristic CA05 serves.

## GET /camera/capture

One still photo.

```bash
curl -o photo.jpg 'http://192.168.1.16/camera/capture?flash=1'
```

| Query | Values | Default | Effect |
|---|---|---|---|
| `flash` | `1`, `true`, `on`, `yes` | off | Light the LED, wait 150 ms (`CameraService::FLASH_WARMUP_MS`), capture, turn it off |
| `t` | any | ignored | Cache buster; the dashboard uses it |

| | |
|---|---|
| Success | `200`, `image/jpeg` |
| Body | Raw JPEG, starting `FF D8` and ending `FF D9` |
| `Content-Length` | The exact byte count; the buffer is streamed, not copied |

This is the only non-JSON reply. The commands below take a still too, but they
return the *description* of the frame, not the bytes.

## POST /camera/command

The four Bluetooth camera commands, over HTTP.

```bash
# Take a still with the flash; reply describes the frame
curl -X POST -H 'Content-Type: application/json' \
     -d '{"cmd":"flash_snapshot"}' http://192.168.1.16/camera/command

# Hold the LED on for later captures
curl -X POST -H 'Content-Type: application/json' \
     -d '{"cmd":"flash_on"}' http://192.168.1.16/camera/command
```

| `cmd` | What it does | Reply |
|---|---|---|
| `snapshot` | Capture one frame now | `{"ok":true,"frame":{"width":320,"height":240,"bytes":3150}}` |
| `flash_snapshot` | Same, with the LED lit for this frame | same shape |
| `flash_on` | Light the LED and switch to the flash exposure pair (`flash_gain`, `flash_shutter`) until `flash_off` | `{"ok":true,"flash":true}` |
| `flash_off` | Turn the LED off and restore the exposure you had before | `{"ok":true,"flash":false}` |

An unknown command answers `400 {"error":"unknown_cmd"}`.

While the flash is held on, `GET /camera/capture?flash=1` does not toggle the
LED twice; it simply uses the lit state.

## GPIO

The camera board's free pins are controllable over HTTP with the same command
vocabulary the BLE firmware uses, because both transports share
`firmware/device_drivers/GpioController` and `firmware/services/GpioCommand`.

```bash
# Drive GPIO 40 high
curl -X POST -H 'Content-Type: application/json' \
     -d '{"id":1,"op":"gpio.set","pin":40,"value":1}' \
     http://192.168.1.16/gpio/command

# Read it back
curl -X POST -H 'Content-Type: application/json' \
     -d '{"id":2,"op":"gpio.get","pin":40}' \
     http://192.168.1.16/gpio/command
```

| Command | Fields | Reply |
|---|---|---|
| `gpio.set` | `pin`, `value` (0/1) | `{"id":N,"ok":true}` |
| `gpio.get` | `pin` | `{"id":N,"ok":true,"value":0\|1}` |
| `gpio.set_mode` | `pin`, `mode` (`out`, `in`, `ain`) | `{"id":N,"ok":true}` |
| `gpio.set_timed` | `pin`, `value`, `duration_ms`, `final_value` | `{"id":N,"ok":true}` immediately; the device applies `final_value` later |
| `gpio.state` | — | `{"id":N,"ok":true,"pins":[{"pin","value","mode"},...]}` |

`id` is required and echoed; the firmware only answers non-zero ids.

**Command failures are still HTTP 200.** Check `ok` and `error`, exactly like
the BLE client: `invalid_json`, `missing_id`, `missing_op`, `invalid_pin`,
`invalid_value`, `invalid_mode`, `invalid_args`, `invalid_duration`,
`invalid_final_value`, `unknown_op`, `pin_reserved`, `not_configured`,
`timeout`.

| Endpoint | Response |
|---|---|
| `POST /gpio/command` | the command reply above |
| `GET /gpio/state` | the same shape as `gpio.state` (id is 1) |
| `GET /gpio/capabilities` | `{"protocol":1,"ops":[...]}` — the AC03 document |

**Safety:** every pin the camera preset owns (data, sync, clock, SCCB, flash
LED) is reserved from boot. Writing one answers `pin_reserved` instead of
breaking the camera. Pin modes are stored in NVS namespace `gpio`; **values are
not**, so outputs boot LOW after a reset.

## Display

The optional four-line OLED can be written line by line over HTTP. Any line
0-3 may be used; there is no line ownership. Lines 0 and 1 are also used by
`WifiDisplay` for the station IP and setup AP address, so a custom message
written there can be replaced when those addresses change. Lines 2 and 3 are
untouched by the firmware at boot.

```bash
# Write line 2 in the default medium font
curl -X POST -H 'Content-Type: application/json' \
     -d '{"id":1,"op":"display.set","line":2,"text":"Pump running","font":"medium"}' \
     http://192.168.1.16/display/command

# Blank line 2
curl -X POST -H 'Content-Type: application/json' \
     -d '{"id":2,"op":"display.clear","line":2}' \
     http://192.168.1.16/display/command
```

| Command | Fields | Reply |
|---|---|---|
| `display.set` | `line` (0-3), `text` (max 95 bytes), optional `font` (`small`, `medium`, `large`) | `{"id":N,"ok":true}` |
| `display.clear` | `line` (0-3) | `{"id":N,"ok":true}` |

Command failures are still HTTP 200; check `ok` and `error`: `invalid_json`,
`missing_id`, `missing_op`, `invalid_line`, `invalid_text`, `text_too_long`,
`invalid_font`, `unknown_op`, `display_unavailable`, `display_busy`.

| Endpoint | Response |
|---|---|
| `POST /display/command` | the command reply above |
| `GET /display/capabilities` | `{"protocol":1,"present":true,"lines":4,"fonts":["small","medium","large"],"ops":["display.set","display.clear"]}` |

A board without a screen (the devkit environment) answers
`display_unavailable` and reports `present:false` in capabilities. Line text is
not persisted across reboots; line fonts and visibility are not exposed as
separate commands.

## GET /info

```json
{
  "id": "CAM-A1B2C3",
  "ip": "192.168.1.42",
  "ap_ip": "192.168.4.1",
  "mac": "AA:BB:CC:DD:EE:FF",
  "rssi": -54,
  "channel": 6,
  "ap_clients": 0,
  "uptime_ms": 123456,
  "free_heap": 180000,
  "psram_free": 7000000,
  "frame_size": "qvga",
  "quality": 12,
  "firmware": "ApiHTTP 1.1.0"
}
```

| Field | Meaning |
|---|---|
| `id` | Camera id, same as `X-Camera-Id` |
| `ip` | Address on your network; `0.0.0.0` when not connected |
| `ap_ip` | Setup network address (`192.168.4.1`), or `0.0.0.0` if it did not start |
| `mac` | Wi-Fi MAC address |
| `rssi` | Signal strength in dBm; `-50` strong, `-85` weak |
| `channel` | Wi-Fi channel the camera is on |
| `ap_clients` | Phones joined to the setup network right now |
| `uptime_ms` | Milliseconds since boot; keeps counting past 49 days |
| `free_heap` | Free internal RAM in bytes |
| `psram_free` | Free PSRAM in bytes |
| `frame_size` | Current size setting, as a wire name |
| `quality` | Current quality setting |
| `firmware` | Firmware name and version |

## Identity

| Field | Shape | Example |
|---|---|---|
| prefix | `A-Z`, `0-9`, hyphen; 1–12 characters | `GARAGE` |
| id | prefix, hyphen, last 3 MAC bytes in upper-case hex | `GARAGE-A1B2C3` |
| hostname | lower-case id, used as the DHCP hostname | `garage-a1b2c3` |
| setup network | `<id>-Setup` | `GARAGE-A1B2C3-Setup` |

A prefix cannot start or end with a hyphen. Lower-case input is accepted and
upper-cased.

## GET /config

```bash
curl http://192.168.1.16/config
```

```json
{"id":"CAM-A1B2C3","prefix":"CAM","hostname":"cam-a1b2c3"}
```

## POST /config

```bash
curl -X POST -H 'Content-Type: application/json' \
     -d '{"prefix":"garage"}' http://192.168.1.16/config
```

```json
{"id":"GARAGE-A1B2C3","prefix":"GARAGE","reboot_required":true}
```

| | |
|---|---|
| Request body | `{"prefix":"GARAGE"}`; `?prefix=GARAGE` and `prefix=GARAGE` still work |
| Success | `200`, `application/json` |
| Persistence | Stored in NVS namespace `dev` before the reply |

The new name takes effect after a reboot, because the DHCP hostname is only set
while joining Wi-Fi. The firmware never reboots on its own; send `POST /reboot`
when convenient.

Between the rename and the reboot, `GET /config` reports the new id while the
`X-Camera-Id` header still carries the old one. Update any stored expectation
after the reboot.

## POST /reboot

```json
{"status":"rebooting"}
```

The reply is written before the chip restarts. It waits 250 ms
(`SystemService::REBOOT_GRACE_MS`) so the TCP reply can flush.

## POST /wifi/reset

```json
{"status":"resetting"}
```

Forgets the saved Wi-Fi name and password, then restarts. On the next boot the
`<id>-Setup` network and its setup page appear again. Camera settings are not
touched.

## Portal probes

Five paths exist so a phone opens its sign-in sheet when it joins the setup
network: `/generate_204` (Android), `/hotspot-detect.html` (iOS, macOS),
`/connecttest.txt` and `/ncsi.txt` (Windows), `/success.txt` (Firefox). Each
answers `302` to `http://<Host>/`. These and the dashboard are the only HTML
paths.

## Errors

Every error is JSON: `{"error":"<code>"}`, with the usual `X-Camera-Id` header.

| Status | `error` | When it happens | What to do |
|---|---|---|---|
| `400` | `unknown_key` | A settings key the firmware does not know | Check the key list above; spelling counts |
| `400` | `bad_value` | A value out of range or of the wrong type | Read `GET /camera/params` for the limits |
| `400` | `bad_request` | Body is not a JSON object, is empty, or is malformed | Send a JSON object |
| `400` | `unknown_cmd` | `{"cmd":...}` is not one of the four commands | See the command table |
| `404` | `not_found` | Unknown path, or the right path with the wrong method | Check the path |
| `500` | `capture_failed` | The sensor returned no frame | Retry; reseat the camera cable if it persists |
| `500` | `apply_failed` | The driver rejected a value that passed validation | Retry once; report if it persists |
| `500` | `storage_failed` | NVS refused the write (partition full) | The change is live but will not survive a reboot |
| `503` | `camera_unavailable` | Camera not ready, or another capture holds the lock for over 500 ms | Wait one second and retry |
| `503` | `busy` | The system command queue is full | Wait one second and retry |

Every `503` carries `Retry-After: 1`.

## What survives a reboot

| Thing | Stored where | Survives reboot |
|---|---|---|
| The fourteen camera settings | NVS namespace `cam` | Yes |
| The camera name prefix | NVS namespace `dev` | Yes |
| Wi-Fi name and password | Wi-Fi library's own NVS | Yes, until `POST /wifi/reset` |
| An open `flash_on` | RAM only | No; the LED and exposure reset |
| `uptime_ms`, heap figures | RAM only | No |

## Reaching the camera

The address comes from DHCP, so it can change after a reboot. `GET /info`
reports it as `ip`. Three places show it to a person:

| Where to look | What you see |
|---|---|
| The serial log at boot | `Wi-Fi connected: 192.168.1.16` |
| The router's DHCP client list | the entry named after the hostname, e.g. `cam-a1b2c3` |
| The setup network | `GET http://192.168.4.1/info`; the `ip` field is the site address |

The id never changes, because it comes from the Wi-Fi chip's MAC address. Store
the id, and look the address up again when a camera moves or reboots.

### Setup access point

| Property | Value |
|---|---|
| Network name | `<id>-Setup`, e.g. `CAM-A1B2C3-Setup` |
| Address | `192.168.4.1` |
| Security after setup | WPA2, password = the id in lower case |
| Security on first boot | Open, because the setup page has no password yet |
| Clients | 2 (`WifiStation::AP_MAX_CLIENTS`) |

Station and access point share one radio, so a client joined to the setup
network slows captures down while it is connected.

## Bluetooth parity

| Bluetooth (ApiBLE) | HTTP (ApiHTTP) | Same behaviour |
|---|---|---|
| CA01 `snapshot` | `POST /camera/command {"cmd":"snapshot"}` | One still |
| CA01 `flash_snapshot` | `{"cmd":"flash_snapshot"}` or `GET /camera/capture?flash=1` | One still with the LED |
| CA01 `flash_on` / `flash_off` | `{"cmd":"flash_on"}` / `{"cmd":"flash_off"}` | LED and flash exposure held |
| CA02 read | `GET /camera/settings` | Same fourteen keys, lower-case names |
| CA02 write | `POST /camera/settings` | Same keys, same ranges, saved to NVS |
| CA04 frame info | `{"ok":true,"frame":{...}}` from a command | Width, height, byte count |
| CA05 params | `GET /camera/params` | Same schema, plus BLE-only transport keys |
| CA03 image chunks | `GET /camera/capture` | The JPEG bytes |

The Bluetooth side adds three transport-only keys that HTTP does not use:
`chunk_size`, `chunk_delay_ms`, `ble_mtu`.

## Host client

`python-libs/embedded_system_services/api_http` implements this contract:

```python
from embedded_system_services.api_http import ApiHttpClient

async with ApiHttpClient("192.168.1.42", expected_id="CAM-A1B2C3") as cam:
    info = await cam.info()                  # CameraInfo
    jpeg = await cam.capture(flash=True)     # bytes, JPEG magic checked
    settings = await cam.settings()          # CameraSettings
    await cam.update_settings(quality=10)    # sends {"quality":10}, saves to NVS
    schema = await cam.params()              # the schema document
    frame = await cam.command("flash_snapshot")
    await cam.display.set(2, "Pump running")  # any OLED line 0-3
    await cam.display.clear(2)
    new_id = await cam.rename("GARAGE")      # "GARAGE-A1B2C3"
    await cam.reboot()
    await cam.reset_wifi()
```

Non-2xx replies and an `X-Camera-Id` that does not match `expected_id` raise
`ApiHttpError(status, body)`, where `body` is the error word from the JSON, for
example `"unknown_key"`.
