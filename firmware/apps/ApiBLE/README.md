# ApiBLE

Unified BLE firmware for the **nulllaborg ESP32-S3-CAM**. One BLE server exposes
camera, microphone, speaker, GPIO, and configuration services. It advertises as
**"ApiBLE"**.

## Services

| Service | UUID prefix | Purpose |
|---|---|---|
| Camera CA00 | `0000CA00-...` | Snapshots, flash, sensor settings, chunked JPEG |
| Microphone AA00 | `0000AA00-...` | Record WAV clips, settings, chunked audio |
| Speaker AB00 | `0000AB00-...` | Upload/play WAV clips, async status events |
| HardwareControl HC00 | `0000AC00-...` | JSON GPIO commands and timed sets |
| Config CF00 | `0000CF00-...` | Typed key/value NVS configuration |

## Hardware

See [docs/hardware.md](../../../docs/hardware.md) for the full pin map.

| Peripheral | Wiring |
|---|---|
| Camera | On-board DVP connector |
| INMP441 | VDD=3.3 V, GND=GND, L/R=GND, BCLK=GPIO14, WS=GPIO41, DIN=GPIO42 |
| MAX98357A | VIN=3.3 V or 5 V, GND=GND, BCLK=GPIO47, LRC=GPIO48, DIN=GPIO1, SD=3.3 V, GAIN=GND |
| Speaker | Across MAX98357A +/− (4–8 Ω, BTL output) |

- Mic: `I2S_NUM_0`; speaker: `I2S_NUM_1`.
- GPIO **1, 14, 41, 42, 47, 48** are reserved for audio. HC00 can only use
  **GPIO 40**, and only when the TF card is unused.
- For speaker loudness, use **5 V VIN and a 4 Ω / ≥3 W speaker**. A 3.3 V /
  8 Ω combination is much quieter.
- Add 100 µF + 10 µF + 0.1 µF near the amplifier VIN/GND.

## Prerequisites

- [uv](https://docs.astral.sh/uv/) package manager
- PlatformIO installed once: `uv tool install platformio==6.1.19`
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
uv run python test_api_ble.py --set-mic gain=800,sample_rate=16000
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --mic-settings
uv run python test_api_ble.py --mic-info
```

`record_audio` applies a 100 Hz high-pass filter and digital gain. If the
recording is quiet, raise `gain` (up to 800). Sample-rate changes reinitialize
I2S immediately.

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
    await api.set_microphone_settings(gain=800, sample_rate=16000)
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

## Protocol summary

Full host protocol details are in
[test/host/README.md](../../../test/host/README.md) and
[python-libs/README.md](../../../python-libs/README.md).

| Service | Characteristics |
|---|---|
| CA00 | CA01 control, CA02 settings, CA03 JPEG notify, CA04 info, CA05 params |
| AA00 | AA01 control, AA02 settings, AA03 WAV notify, AA04 info, AA05 params |
| AB00 | AB01 control, AB02 volume, AB03 WAV upload, AB04 status read/notify, AB05 params |
| HC00 | AC01 JSON command, AC02 response/events, AC03 capabilities |
| CF00 | CF01 key/value write, CF02 state, CF03 schema |

WAV uploads use a 4-byte little-endian total size header on the first AB03
write. JPEG and microphone frames use the same 4-byte header pattern on their
notify characteristics.

## Limits

- Microphone clips: default 3 s, maximum 30 s.
- Speaker uploads: maximum 2 MB; PCM 16-bit mono/stereo, 8–48 kHz.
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
| Mic is quiet | Raise `gain` to 800, speak closer, verify 3.3 V and wiring |
| Speaker is silent | SD high, GAIN GND, speaker across +/−, VIN present |
| Speaker is very quiet | Use 5 V and a 4 Ω ≥3 W speaker; volume 100; add bulk capacitance |
| `pin_reserved` | GPIO 1/14/41/42/47/48 are audio pins; use GPIO 40 |
| Speaker status missing | Reflash firmware; the AB00 service is optional on older builds |

## Related docs

- [Hardware guide](../../../docs/hardware.md)
- [MicrophoneController](../../device_drivers/MicrophoneController/README.md)
- [SpeakerController](../../device_drivers/SpeakerController/README.md)
- [Host tests](../../../test/host/README.md)
- [Python client](../../../python-libs/README.md)
- [Firmware architecture](../../ARCHITECTURE.md)
