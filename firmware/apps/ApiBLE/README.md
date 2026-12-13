# ApiBLE

Unified BLE firmware for the **nulllaborg ESP32-S3-CAM**. One BLE server exposes
camera, microphone, speaker, GPIO, and configuration services. It advertises as
**"ApiBLE"**.

## Services and protocol

Five BLE services live on one server: Camera (`ca00`), Microphone (`aa00`),
Speaker (`ab00`), HardwareControl (`ac00`) and Config (`cf00`). The full wire
definition is in [PROTOCOL.md](PROTOCOL.md). This page covers build, wiring and
testing.

## Hardware

Wiring, pin map and power details live in
[HARDWARE.md](../../device_drivers/HARDWARE.md). In short:

| Peripheral | Pins |
|---|---|
| INMP441 microphone (`I2S_NUM_0`) | BCLK=14, WS=41, DIN=42, L/R to GND, 3.3 V only |
| MAX98357A amplifier (`I2S_NUM_1`) | BCLK=47, LRC=48, DIN=1, SD high, GAIN to GND |
| Speaker | Across the amplifier `+/−` outputs (4–8 Ω, BTL) |

- GPIO **1, 14, 41, 42, 47, 48** are reserved for audio. These are the driver
  default pins, reserved at boot from `MicrophoneController` and
  `SpeakerController`. HC00 can only use **GPIO 40**, and only with the TF card
  unused.
- For loud playback use **5 V VIN and a 4 Ω / ≥3 W speaker**.

## Prerequisites

- [uv](https://docs.astral.sh/uv/) package manager (host tests)
- PlatformIO installed once: `brew install platformio`
- Python 3.10+ for host tests
- Bluetooth enabled on the host
- Optional: `ffmpeg` for generating test WAV files

## Build and flash

```bash
cd firmware/apps/ApiBLE
pio run                      # build
pio run --target upload      # flash
pio run --target upload --target monitor
```

Serial monitor baud rate: **921600**.

On boot you should see:

```text
ApiBLE ready:
  Advertising as "ApiBLE"
  Hardware HC00 — JSON GPIO control + timed sets
  Camera   CA00 — snapshot, flash_snapshot, settings, chunked JPEG
  Mic      AA00 — record WAV clips, settings, chunked audio
  Speaker  AB00 — upload WAV clips, playback, async status
  Config   CF00 — extensible typed NVS + Serial CLI
```

## Host setup

```bash
cd test/host
uv sync
```

If `python-libs` changed and the environment is old:

```bash
uv sync --reinstall-package embedded-system-services
```

## Running integration tests

All commands run from `test/host`.

### Camera

```bash
uv run python test_api_ble.py --snapshot photo.jpg
uv run python test_api_ble.py --flash
uv run python test_api_ble.py --stream 3 --delay 0.5
uv run python test_api_ble.py --camera-settings
uv run python test_api_ble.py --set-cam quality=10
```

### Microphone

```bash
uv run python test_api_ble.py --set-mic gain_auto=1,sample_rate=16000
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --mic-settings
uv run python test_api_ble.py --mic-info
```

`record_audio` applies a 100 Hz high-pass filter and digital gain. With
`gain_auto=1` (the default) the clip is captured at unity and scaled once so
its peak sits near −3 dBFS (`MicrophoneBleModule::TARGET_PEAK`), capped at
about +30 dB (`MAX_AUTO_GAIN`). Set `gain_auto=0` to use `gain` (0–800) alone.
Sample-rate changes reinitialize I2S immediately.

### Speaker

```bash
# Generate a known-level test clip
ffmpeg -y -f lavfi -i "aevalsrc=0.9*sin(2*PI*1000*t):s=16000:d=3" \
  -ac 1 -c:a pcm_s16le sample_1khz.wav

uv run python test_api_ble.py --speaker-volume 100
uv run python test_api_ble.py --play-wav sample_1khz.wav
uv run python test_api_ble.py --speaker-status
```

Playback continues after disconnect. Notifications require an active connection;
reconnect and use `--wait-speaker` or `--speaker-status`.

### GPIO and config

```bash
uv run python test_api_ble.py --pin 40:out
uv run python test_api_ble.py --set-pin 40:1
uv run python test_api_ble.py --gpio-state
uv run python test_api_ble.py --config tenant_id=abc
uv run python test_api_ble.py --show-config
```

## Using it from Python

```python
import asyncio
from embedded_system_services import ApiBleClient


async def main():
    api = ApiBleClient(device_name="ApiBLE")
    await api.connect()

    # Camera
    await api.capture("photo.jpg")

    # Microphone
    await api.set_microphone_settings(gain_auto=1, sample_rate=16000)
    info = await api.record_audio("mic.wav", duration_ms=3000)
    print(info)

    # Speaker: upload + play and wait for completion
    await api.play_speaker_wav("mic.wav")

    # Speaker: fire-and-forget; playback continues after disconnect
    await api.set_speaker_settings(volume=100)
    await api.play_speaker_wav("notice.wav", wait=False)

    # GPIO (pin 40 only)
    await api.gpio.set_mode(40, "out")
    await api.gpio.set(40, 1)

    await api.disconnect()


asyncio.run(main())
```

After reconnecting:

```python
status = await api.get_speaker_status()
if status.get("state") == "playing":
    await api.wait_for_speaker()
```

## Protocol

The wire protocol — every UUID, characteristic, payload shape, default, range and
error code — is defined once, in [PROTOCOL.md](PROTOCOL.md). Read it there rather
than here, so the two cannot drift apart.

The short version: five services on one server, all ending in
`-0000-1000-8000-00805f9b34fb`.

| Service | UUID block | Characteristics |
|---|---|---|
| Camera | `ca00` | `ca01` control, `ca02` settings, `ca03` JPEG notify, `ca04` info, `ca05` params |
| Microphone | `aa00` | `aa01` control, `aa02` settings, `aa03` WAV notify, `aa04` info, `aa05` params |
| Speaker | `ab00` | `ab01` control, `ab02` volume, `ab03` WAV upload, `ab04` status, `ab05` params |
| HardwareControl | `ac00` | `ac01` JSON command, `ac02` response/events, `ac03` capabilities |
| Config | `cf00` | `cf01` key/value write, `cf02` state, `cf03` schema |

Note that HardwareControl is *called* HC00 in prose, but its UUID block is
`ac00`. Match on `ac00`.

## Limits

- Microphone clips: default 3 s, maximum 30 s.
- Speaker uploads: maximum 2,000,000 bytes (`MAX_WAV_BYTES`); PCM 16-bit mono or
  stereo, 8–48 kHz.
- Speaker playback continues after BLE disconnect.
- One microphone recording and one speaker upload/playback at a time.
- PSRAM is required for large audio buffers.
- GPIO 40 is shared with the TF-card DAT0 line.

## Troubleshooting

| Symptom | Check |
|---|---|
| Device does not advertise | USB power, firmware flash, serial boot log |
| Camera snapshot times out | Camera ribbon cable, PSRAM, MTU, reflash |
| Mic records zeros | L/R=GND, SD=GPIO42, clocks on 14/41; check `--gpio-state` for conflicts |
| Mic is quiet | Set `gain_auto=1`, speak closer, verify 3.3 V and wiring |
| Mic recorded loud but distorted | `gain_auto=0` and lower `gain`; auto-gain cannot undo clipping |
| Speaker is silent | SD high, GAIN GND, speaker across +/−, VIN present |
| Speaker is very quiet | Use 5 V and a 4 Ω ≥3 W speaker; volume 100; add bulk capacitance |
| `pin_reserved` | GPIO 1/14/41/42/47/48 are audio pins; use GPIO 40 |
| Speaker status missing | Reflash firmware; the AB00 service is optional on older builds |

## Related docs

- [BLE protocol](PROTOCOL.md) — the full wire specification
- [Hardware guide](../../device_drivers/HARDWARE.md) — pin map, wiring, power
- [MicrophoneController](../../device_drivers/MicrophoneController/README.md)
- [SpeakerController](../../device_drivers/SpeakerController/README.md)
- [Host tests](../../../test/host/README.md)
- [Python client](../../../python-libs/README.md)
- [Firmware architecture](../../ARCHITECTURE.md)
