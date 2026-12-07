# Hardware guide

This is the central wiring and pin-allocation guide for the ESP32-S3-CAM
firmware. Individual drivers and apps link here for board-level details.

## Supported boards

| Board | Flash | PSRAM | Notes |
|---|---:|---:|---|
| nulllaborg ESP32-S3-CAM | 8 MB | 8 MB | OV2640/OV3660 camera, TF card, USB-C, battery JST |
| ESP32-S3 DevKitC-1 | 8 MB | 8 MB | Used for sensor and display demos |
| DORHEA Mini | 4 MB | 2 MB | Compact board, external NeoPixel |

## ESP32-S3-CAM pin allocation

| Function | GPIO | Notes |
|---|---|---|
| Camera data / clock | 4–13, 15–18 | DVP camera interface |
| Flash LED | 3 | Also a strapping pin |
| USB D− / D+ | 19 / 20 | Native USB-C |
| TF card | 38 / 39 / 40 | CMD / CLK / DAT0 |
| Microphone BCLK | 14 | I2S_NUM_0 |
| Microphone WS | 41 | I2S_NUM_0 |
| Microphone DIN | 42 | I2S_NUM_0 |
| Speaker BCLK | 47 | I2S_NUM_1 |
| Speaker LRC | 48 | I2S_NUM_1 |
| Speaker DIN | 1 | I2S_NUM_1 |
| Remaining HC00 pin | 40 | Only if the TF card is unused |
| BOOT | 0 | Strapping |
| Strapping | 45, 46 | Avoid for external devices |

ApiBLE reserves GPIO **1, 14, 41, 42, 47, 48** for audio. HC00 GPIO commands
for those pins return `pin_reserved`. GPIO **40** is the only remaining pin,
and only when the TF card is not in use.

## I2S buses

| Peripheral | I2S port | Pins |
|---|---|---|
| INMP441 microphone | `I2S_NUM_0` | BCLK=14, WS=41, DIN=42 |
| MAX98357A amplifier | `I2S_NUM_1` | BCLK=47, LRC=48, DIN=1 |

The ports are independent, so recording and playback can coexist.

## INMP441 microphone

| INMP441 | ESP32-S3-CAM |
|---|---|
| VDD | 3.3 V |
| GND | GND |
| L/R | GND (left channel) |
| SCK / BCLK | GPIO 14 |
| WS / LRCLK | GPIO 41 |
| SD / DOUT | GPIO 42 |

- Use **3.3 V only**. The INMP441 is not 5 V tolerant.
- `L/R` must be tied low for left-channel mono.
- GPIO 41/42 double as JTAG pins; do not use JTAG while the mic is connected.
- Keep clock/data wires short and share a solid ground with the ESP32.
- The firmware applies a **100 Hz high-pass filter** and digital gain.
  Quiet recordings usually need `gain=400–800`.

## MAX98357A amplifier

| MAX98357A | ESP32-S3-CAM |
|---|---|
| VIN | 3.3 V (5 V for full output) |
| GND | GND |
| BCLK | GPIO 47 |
| LRC | GPIO 48 |
| DIN | GPIO 1 |
| SD | 3.3 V (enabled; selects left channel) |
| GAIN | GND (12 dB) |
| + / − | Speaker (4–8 Ω) |

- The speaker output is **bridge-tied load (BTL)**. Connect the speaker only
  across `+` and `−`; never connect either lead to GND.
- Add **100 µF + 10 µF + 0.1 µF** near VIN/GND.
- At **3.3 V / 8 Ω** the output is modest. The amplifier’s rated 3 W needs
  **5 V and a 4 Ω speaker rated at least 3 W**.
- A 2 W 8 Ω speaker is safe at 5 V but will not reach 3 W.
- For 15 dB hardware gain, tie GAIN to GND through 100 kΩ.
- SD must be high. Tying it to 3.3 V selects the left channel; the firmware
  duplicates mono audio to both I2S slots.
- Playback continues after the BLE client disconnects. Status notifications
  require an active BLE connection.

## GPIO reservations

`GpioModule` skips reserved pins when loading NVS state and rejects new
commands with `pin_reserved`. The current ApiBLE reservation set is:

```text
Microphone: 14, 41, 42
Speaker:     1, 47, 48
```

If you need HC00 GPIO, use **GPIO 40** with the TF card removed/unused. Pins
used by the camera, USB, flash LED, BOOT strap, and other strapping functions
are not suitable.

## Sample WAV files

Generate known-level test audio on macOS with `ffmpeg`:

```bash
cd test/host

# 3 s, 1 kHz tone, 16 kHz mono, 16-bit PCM
ffmpeg -y -f lavfi -i "aevalsrc=0.9*sin(2*PI*1000*t):s=16000:d=3" \
  -ac 1 -c:a pcm_s16le sample_1khz.wav

# Voice sample
say -o /tmp/sample_voice.aiff "Testing the MAX98357A speaker"
ffmpeg -y -i /tmp/sample_voice.aiff -ar 16000 -ac 1 \
  -c:a pcm_s16le sample_voice.wav
```

Play them with:

```bash
uv run python test_api_ble.py --speaker-volume 100 --play-wav sample_1khz.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav sample_voice.wav
```

## Audio troubleshooting

| Symptom | Check |
|---|---|
| Mic records all zeros | `L/R` to GND, `SD` to GPIO42, clocks on 14/41, GPIO14 not driven by HC00 |
| Mic recording is quiet | Raise `gain` to 800; speak closer; verify 3.3 V and short wiring |
| Mic recording is noisy | Keep wires short, add VDD/GND decoupling, use the 100 Hz high-pass |
| Speaker is silent | SD high, GAIN GND, speaker across +/−, VIN present |
| Speaker is very quiet | Use 5 V VIN, a 4 Ω ≥3 W speaker, GAIN GND, volume 100, add bulk capacitance |
| Speaker is distorted | Lower volume/GAIN; check speaker rating and supply current |
| GPIO command returns `pin_reserved` | Use GPIO 40 or remove the reserved audio pins from the design |

See also:

- [MicrophoneController](../firmware/device_drivers/MicrophoneController/README.md)
- [SpeakerController](../firmware/device_drivers/SpeakerController/README.md)
- [ApiBLE app](../firmware/apps/ApiBLE/README.md)
- [Host tests](../test/host/README.md)
