# ApiBLE BLE protocol

This is the one place that defines the wire protocol between the ApiBLE firmware
and a host (a laptop, a phone, or the Python client). Everything else that talks
about BLE links here.

The values come from the source files listed under each service. If this page and
the code disagree, the code is right.

## How BLE works, in one paragraph

**BLE** (Bluetooth Low Energy) is the low-power version of Bluetooth. The device
publishes one **server** that holds one or more **services**. Each service has a
**UUID** (a long unique ID) and contains **characteristics**. A characteristic is
a small named value you can write, read, or subscribe to. Subscribing is called
**notify**: the device pushes new data to the host without being asked. The
firmware advertises the name **"ApiBLE"** (`ApiBleManager.cpp`,
`BLEDevice::init("ApiBLE")`), so that is the name a host scans for.

All five services share one server and one connection.

## UUID scheme

Every UUID ends with the same suffix, `-0000-1000-8000-00805f9b34fb`, so the
tables below show only the first block.

| Short name | Service UUID | Purpose |
|---|---|---|
| Camera | `0000ca00` | Snapshots, flash, sensor settings, chunked JPEG |
| Microphone | `0000aa00` | Record WAV clips, settings, chunked audio |
| Speaker | `0000ab00` | Upload and play WAV clips, status events |
| HardwareControl | `0000ac00` | JSON GPIO commands and timed sets |
| Config | `0000cf00` | Typed key/value settings in NVS |

**A note on the "HC00" name.** Documents and code comments call the
HardwareControl service *HC00*, but its real UUID block is `ac00`. The name HC00
is a label only; always match on `0000ac00`. Its characteristics are likewise
`ac01`-`ac03`, not `hc01`. This is a known naming inconsistency in the source
(`HardwareControlModule.cpp`), kept here for compatibility.

## Camera service — `0000ca00`

Source: `CameraBleModule.cpp`.

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| CA01 control | `0000ca01` | Write | `snapshot`, `flash_snapshot`, `flash_on`, `flash_off` |
| CA02 settings | `0000ca02` | Read + Write | Settings as `key=value,key=value` |
| CA03 frame | `0000ca03` | Notify | Chunked JPEG |
| CA04 info | `0000ca04` | Read | `{"size":N,"w":W,"h":H,"q":Q}` |
| CA05 params | `0000ca05` | Read | Valid settings and their ranges, as JSON |

`CA04` reports the size in bytes (`size`), the width and height in pixels (`w`,
`h`), and the JPEG quality used (`q`).

### Settings keys

`CA02` accepts a partial update. Keys not mentioned stay unchanged. The camera
keys are defined once, in `firmware/services/CameraSettings`, and ApiHTTP serves
the same ones as JSON. The camera set is: `size`, `quality`, `brightness`,
`contrast`, `saturation`, `effect`, `vflip`, `hflip`, `wb`, `aec`, `shutter`,
`gain`, `flash_gain`, `flash_shutter`.

Three keys are BLE transport settings and exist only here: `chunk_size`,
`chunk_delay_ms`, `ble_mtu`. A bad camera value is rejected as a whole (the
previous settings stay in force) and logged on the serial console; BLE has no
error reply channel, which is why the HTTP API reports the same rejection as
`400 {"error":"bad_value"}`.

`CA05` advertises the shared camera schema plus the three transport keys:

| Key | Range | Default |
|---|---|---|
| `quality` | 0–63 | 20 |
| `brightness` | −2–2 | 0 |
| `contrast` | −2–2 | 0 |
| `saturation` | −2–2 | 0 |
| `effect` | 0–6 | 0 |
| `vflip` | true/false | true |
| `hflip` | true/false | false |
| `wb` | `auto`, `sunny`, `cloudy`, `office`, `home` | `auto` |
| `aec` | true/false | true |
| `shutter` | 0–1200 | 0 |
| `gain` | 0–30 | 0 |
| `chunk_size` | 0–510, `0` means auto | 0 |
| `chunk_delay_ms` | 0–1000 | 8 |
| `ble_mtu` | 23–517 | 517 |
| `flash_gain` | 0–30 | 20 |
| `flash_shutter` | 0–1200 | 800 |
| `size` | see below | `qvga` |

`size` accepts `96x96`, `qqvga`, `qcif`, `hqvga`, `240x240`, `qvga` (default),
`cif`, `hvga`, `vga`, `svga`, `xga`, `hd`, `sxga`, `uxga`, `fhd`, `p_hd`, `p_3mp`,
`qxga`, `qhd`, `wqxga`, `p_fhd`, `qsxga`. Names are case-insensitive and are
written in lower case, matching the HTTP API.

Most sensor keys take effect immediately. `flash_gain` and `flash_shutter` are
only used by `flash_snapshot` and `flash_on`.

### Settings that are persisted

Camera settings live in the NVS namespace `"cam"` and are written by the same
`CameraSettingsStore` that ApiHTTP uses, so a setting changed over Bluetooth is
visible over HTTP immediately and after a reboot. **NVS** is the chip's small
key/value store that survives a power cut.

The three transport keys are stored separately in the `"camble"` namespace,
because they only mean something over Bluetooth.

## Microphone service — `0000aa00`

Source: `MicrophoneBleModule.cpp`.

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| AA01 control | `0000aa01` | Write | `record`, `record:<ms>`, `stop` |
| AA02 settings | `0000aa02` | Read + Write | Settings as `key=value,key=value` |
| AA03 audio | `0000aa03` | Notify | Chunked WAV |
| AA04 info | `0000aa04` | Read | Last recording metadata |
| AA05 params | `0000aa05` | Read | Valid settings and their ranges |

`record` with no argument uses the saved `duration_ms`. `record:<ms>` overrides
the duration for that one clip, up to the 30 s maximum. `stop` ends the current
clip early.

`AA04` reports:

```json
{"size":N,"rate":R,"duration_ms":D,"peak":P,"rms":X,"dbfs":Y}
```

| Key | Meaning |
|---|---|
| `size` | Clip size in bytes |
| `rate` | Sample rate in Hz |
| `duration_ms` | Clip length in milliseconds |
| `peak` | Highest absolute sample value |
| `rms` | Root-mean-square level |
| `dbfs` | Level in dB relative to full scale, useful for judging loudness |
| `auto_gain` | Auto-gain percent applied to the clip; `100` means none |

### Settings

Values from `MicrophoneBleModule.h` and `MicrophoneBleModule.cpp`:

| Key | Range | Default | Notes |
|---|---|---|---|
| `sample_rate` | 8000–48000 | 16000 | A rate change reinitialises I2S immediately |
| `duration_ms` | 100–30000 | 3000 | 100 ms minimum, 30 s maximum |
| `gain` | 0–800 | 400 | Digital gain in percent; 400 is about 12 dB. Ignored while `gain_auto` is on |
| `gain_auto` | 0–1 | 1 | `1` records at unity and scales the whole clip to about −3 dBFS; `0` uses `gain` only |
| `chunk_size` | 0–510, `0` means auto | 0 | Clamped to 20–510 when non-zero |
| `chunk_delay_ms` | 0–1000 | 8 | Delay between notifications |

The defaults come from `DEFAULT_SAMPLE_RATE`, `DEFAULT_DURATION_MS`,
`DEFAULT_GAIN`, `DEFAULT_AUTO_GAIN`, `MIN_DURATION_MS`, and `MAX_DURATION_MS` in
`MicrophoneBleModule.h`. Auto-gain is capped at `MAX_AUTO_GAIN` (3160%, about
+30 dB) and skipped below `MIN_AUTO_PEAK` so room noise is not amplified
(`MicrophoneBleModule.h`).

Settings live in the NVS namespace `"mic"`.

## Speaker service — `0000ab00`

Source: `SpeakerBleModule.cpp`.

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| AB01 control | `0000ab01` | Write | `play`, `stop`, `clear` |
| AB02 settings | `0000ab02` | Read + Write | `volume=N` |
| AB03 audio | `0000ab03` | Write | Chunked WAV upload |
| AB04 status | `0000ab04` | Read + Notify | State and event JSON |
| AB05 params | `0000ab05` | Read | Valid settings and their ranges |

`volume` ranges 0–100 and defaults to 70
(`SpeakerBleModule::DEFAULT_VOLUME`). Settings live in NVS namespace `"spk"`.

### Upload and play flow

1. Host writes `[4-byte total WAV size, little-endian][first chunk]` to AB03.
2. Host writes the remaining chunks, in order.
3. Firmware sends `upload_started`, then `upload_done` or `upload_error` on AB04.
4. Host writes `play` to AB01.
5. Firmware sends `play_started`, then `play_done`, `stopped`, or `error`.

Uploads are capped at **2,000,000 bytes** (`MAX_WAV_BYTES`). The WAV must be PCM,
16-bit, mono or stereo, 8–48 kHz.

### Status JSON

`AB04` always holds the latest state, and notifies on every change:

```json
{"state":"playing","event":"play_started","size":N,"received":M,
 "rate":R,"channels":C,"bits":B,"duration_ms":D,"volume":V,"error":""}
```

| Field | Values |
|---|---|
| `state` | `empty`, `uploading`, `ready`, `playing`, `error` |
| `event` | `upload_started`, `upload_done`, `upload_error`, `play_started`, `play_done`, `stopped`, `cleared`, `error` |
| `error` | `""`, `busy_playing`, `busy_uploading`, `busy`, `no_clip`, `queue_full`, or a decoder error |

`play` can fail before playback starts and reports `error` with `busy_playing`,
`busy_uploading`, or `no_clip`.

Playback keeps running after the BLE connection drops. Status notifications need
a live connection, so after reconnecting read AB04 to learn the current state.

## HardwareControl service — `0000ac00`

Source: `HardwareControlModule.cpp` for the BLE plumbing,
`firmware/services/GpioCommand` for this command vocabulary, and
`firmware/device_drivers/GpioController` for pins, modes, NVS and timers.

ApiHTTP serves the **same commands and replies** from `POST /gpio/command`
(plus `GET /gpio/state` and `GET /gpio/capabilities`), because both transports
call the same `GpioCommand` adapter. A client can move between Wi-Fi and
Bluetooth without changing its parser.

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| AC01 command | `0000ac01` | Write | One JSON command |
| AC02 response | `0000ac02` | Notify | JSON response and `gpio.final` events |
| AC03 capabilities | `0000ac03` | Read | Protocol version and supported operations |

`AC03` returns exactly:

```json
{"protocol":1,"firmware":"1.0.0",
 "ops":["gpio.set","gpio.get","gpio.set_mode","gpio.set_timed","gpio.state"]}
```

Every command carries an `id` so the host can match a response to its request:

```json
{"id":43,"op":"gpio.set_timed","pin":40,"value":0,"duration_ms":5000,"final_value":1}
```

`gpio.set_timed` needs all fields. The device owns the timer (an `esp_timer`
one-shot) and sends a `gpio.final` event when it applies the final value, so the
host does not have to stay connected and count seconds.

Commands for a pin reserved for audio are rejected with `pin_reserved`. See
[HARDWARE.md](../../device_drivers/HARDWARE.md) for the reserved set and why it
comes from the driver headers.

GPIO state lives in NVS namespace `"gpio"`.

## Config service — `0000cf00`

Source: `ConfigBleModule.cpp`.

| Characteristic | UUID | Properties | Purpose |
|---|---|---|---|
| CF01 control | `0000cf01` | Write | `key=value,key=value` partial update |
| CF02 state | `0000cf02` | Read | Full state, all keys |
| CF03 schema | `0000cf03` | Read | `key:type:default,key2:type2:default2` |

The type of a key is decided on its first write, and cannot change afterwards:

- `true` or `false` becomes a bool
- all digits becomes an int
- digits with a `.` becomes a float
- anything else becomes a string

**There is no fixed key list.** `ConfigBleModule` reads the stored keys from NVS
at boot and registers whatever it finds, so `tenant_id`, `user_id` and any other
name become valid simply by being written once. Do not document a config schema
as if it were a constant; read CF03 from the device to see the real one.

Config lives in NVS namespace `"cfg"`.

## Chunked transfers

Camera frames and microphone clips use the same framing.

**Device to host (notify):**

1. First notification: `[4 bytes total size, little-endian]` then up to
   `chunk_size` bytes of payload.
2. Later notifications: up to `chunk_size` bytes each.
3. The host adds the bytes up until it has `total_size`.

**Host to device (speaker upload, AB03):** the same idea in reverse. The first
write starts with the 4-byte total size, then the payload follows.

### Chunk sizing

- `chunk_size=0` (the default) means auto. The firmware picks
  `negotiated MTU − 3 − 4`: `MTU − 3` is the largest notification payload, and
  the extra `− 4` leaves room for the size header. The result is clamped to
  **20–510**. If the MTU is not known yet, the firmware falls back to
  `CHUNK_SIZE_DEF = 240` (`CameraBleModule.h`, `MicrophoneBleModule.h`).
- A non-zero `chunk_size` is also clamped to **20–510**.
- `chunk_delay_ms` pauses between notifications. Lower means faster transfer,
  but can drop chunks on a weak link.
- `ble_mtu` caps the local ATT MTU at **23–517** and is applied before
  advertising (`ApiBleManager.cpp`).

## Errors

| Error | Meaning |
|---|---|
| `pin_reserved` | The GPIO is reserved for audio. Use GPIO 40 |
| `busy_playing` | A clip is already playing |
| `busy_uploading` | An upload is already in progress |
| `no_clip` | `play` was sent before any WAV was uploaded |
| `queue_full` | The command queue is full; retry |
| `upload_error` | The WAV failed validation; read the `error` field |
| `Microphone unavailable` / `Speaker unavailable` | The firmware build does not expose that service; reflash a current ApiBLE |

## Related

- [ApiBLE README](README.md): build, wire, test
- [Firmware architecture](../../ARCHITECTURE.md): why it is designed this way
- [Hardware guide](../../device_drivers/HARDWARE.md): pins and wiring
- [Python client](../../../python-libs/README.md): how to call all of this from Python
- [Host tests](../../../test/host/README.md): command-line test examples
