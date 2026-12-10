# Hardware guide

This page tells you how the ESP32-S3 boards are wired: which pin does what,
how to connect the microphone and the speaker, and what to check when audio
does not work.

Read this before you change a pin. One pin can only do one job at a time. If two
pieces of code both drive the same pin you get garbage data, or you damage the
board.

The values on this page come from the source code. If this page and the code
disagree, the code is right and this page needs fixing. Each default below names
the file it came from so you can check it.

## Supported boards

| Board | Flash | PSRAM | Notes |
|---|---:|---:|---|
| nulllaborg ESP32-S3-CAM | 8 MB | 8 MB | OV2640/OV3660 camera, TF card, USB-C, battery connector |
| ESP32-S3 DevKitC-1 | 8 MB | 8 MB | Used for the sensor and display demos |
| DORHEA Mini | 4 MB | 2 MB | Small board, external NeoPixel LED |

Board references for the nulllaborg ESP32-S3-CAM:

- Design files: <https://github.com/nulllaborg/esp32s3-cam>
- Product listing: <https://www.amazon.com/dp/B0GSYZTJGX>

**Flash** is the chip's built-in storage that keeps your program after power off.
**PSRAM** is extra memory used for large buffers, such as camera frames and audio
clips.

## ESP32-S3-CAM pin allocation

| Function | GPIO | Notes |
|---|---|---|
| Camera data / clock | 4–13, 15–18 | DVP camera interface |
| Flash LED | 3 | Also a boot strapping pin |
| USB D− / D+ | 19 / 20 | Native USB-C |
| TF card | 38 / 39 / 40 | CMD / CLK / DAT0 |
| Microphone BCLK | 14 | `I2S_NUM_0` |
| Microphone WS | 41 | `I2S_NUM_0` |
| Microphone DIN | 42 | `I2S_NUM_0` |
| Speaker BCLK | 47 | `I2S_NUM_1` |
| Speaker LRC | 48 | `I2S_NUM_1` |
| Speaker DIN | 1 | `I2S_NUM_1` |
| Only free pin for GPIO commands | 40 | Only if the TF card is unused |
| BOOT | 0 | Boot strapping pin |
| Boot strapping | 45, 46 | Avoid for external devices |

The audio pin numbers are the defaults in the driver headers:
`MicrophoneController::DEFAULT_BCLK_PIN` (14), `DEFAULT_WS_PIN` (41),
`DEFAULT_DATA_PIN` (42), and `SpeakerController::DEFAULT_BCLK_PIN` (47),
`DEFAULT_LRC_PIN` (48), `DEFAULT_DATA_PIN` (1).

### Which pins are reserved, and why

ApiBLE blocks GPIO commands on the pins it uses for audio. The list is **not**
written into the app. At boot, `main.cpp` asks each audio driver for its default
pins and reserves them:

```cpp
gpio.reservePin(MicrophoneController::DEFAULT_BCLK_PIN);
gpio.reservePin(MicrophoneController::DEFAULT_WS_PIN);
gpio.reservePin(MicrophoneController::DEFAULT_DATA_PIN);
gpio.reservePin(SpeakerController::DEFAULT_BCLK_PIN);
gpio.reservePin(SpeakerController::DEFAULT_LRC_PIN);
gpio.reservePin(SpeakerController::DEFAULT_DATA_PIN);
```

That means the reserved set is **1, 14, 41, 42, 47, 48** today, because those are
the current driver defaults. A GPIO command for one of them is rejected with
`pin_reserved`. To move an audio pin, change the constant in the driver header
first, then update this page. If you only edit this page, nothing changes on the
device.

GPIO **40** is the only pin left for general GPIO commands, and only when the TF
card is not in use, because the card uses GPIO 40 as its data line.

## I2S buses

| Peripheral | I2S port | Pins |
|---|---|---|
| INMP441 microphone | `I2S_NUM_0` | BCLK=14, WS=41, DIN=42 |
| MAX98357A amplifier | `I2S_NUM_1` | BCLK=47, LRC=48, DIN=1 |

`I2S` is a digital audio bus: a standard way to send audio samples between chips.
The ESP32-S3 has more than one I2S port, so recording and playback are separate
and can happen at the same time.

## INMP441 microphone

| INMP441 pin | Connect to ESP32-S3-CAM |
|---|---|
| VDD | 3.3 V |
| GND | GND |
| L/R | GND (selects the left channel) |
| SCK / BCLK | GPIO 14 |
| WS / LRCLK | GPIO 41 |
| SD / DOUT | GPIO 42 |

- Use **3.3 V only**. The INMP441 is not 5 V tolerant.
- Tie `L/R` to GND. The firmware records the left channel as mono.
- GPIO 41 and 42 are also JTAG pins. Do not use JTAG while the microphone is
  connected.
- Keep the clock and data wires short, and share a solid ground with the ESP32.
- The firmware applies a **100 Hz high-pass filter** and **auto-gain**. A high-pass
  filter removes very low frequencies and any DC offset. Auto-gain records at
  unity and scales each clip so its peak sits near −3 dBFS
  (`MicrophoneBleModule::TARGET_PEAK`), capped at about +30 dB
  (`MAX_AUTO_GAIN`). Quiet speech is boosted without tuning a manual value. Set
  `gain_auto=0` to use `gain` alone; the default is 400, about 12 dB
  (`MicrophoneBleModule::DEFAULT_GAIN`).

## MAX98357A amplifier

| MAX98357A pin | Connect to ESP32-S3-CAM |
|---|---|
| VIN | 3.3 V (5 V for full output) |
| GND | GND |
| BCLK | GPIO 47 |
| LRC | GPIO 48 |
| DIN | GPIO 1 |
| SD | 3.3 V (enables the chip and selects the left channel) |
| GAIN | GND (12 dB) |
| + / − | Speaker (4–8 Ω) |

- The speaker output is **bridge-tied load (BTL)**. Connect the speaker only
  across `+` and `−`. Never connect either lead to GND.
- Fit **100 µF + 10 µF + 0.1 µF** capacitors near VIN and GND.
- At **3.3 V with an 8 Ω speaker** the output is quiet. The chip's rated 3 W needs
  **5 V and a 4 Ω speaker rated at least 3 W**.
- A 2 W 8 Ω speaker is safe at 5 V, but it will not reach 3 W.
- For 15 dB hardware gain, connect GAIN to GND through a 100 kΩ resistor.
- `SD` must be high. Tying it to 3.3 V selects the left channel; the firmware
  copies mono audio to both I2S slots.
- Playback keeps running after the BLE client disconnects. Status notifications
  need an active BLE connection.

## GPIO reservations

`GpioModule` skips reserved pins when it loads saved state, and rejects new
commands for them with `pin_reserved`. The current ApiBLE reservation set is:

```text
Microphone: 14, 41, 42
Speaker:     1, 47, 48
```

For a GPIO command, use **GPIO 40** with the TF card removed or unused. Pins used
by the camera, USB, flash LED, BOOT strap, and other strapping functions are not
suitable.

## Sample WAV files

Make a test tone with a known volume, so you can tell "the speaker is quiet" from
"the file was quiet". `ffmpeg` generates it:

```bash
cd test/host

# 3 s, 1 kHz tone, 16 kHz mono, 16-bit PCM
ffmpeg -y -f lavfi -i "aevalsrc=0.9*sin(2*PI*1000*t):s=16000:d=3" \
  -ac 1 -c:a pcm_s16le sample_1khz.wav

# A voice sample on macOS
say -o /tmp/sample_voice.aiff "Testing the MAX98357A speaker"
ffmpeg -y -i /tmp/sample_voice.aiff -ar 16000 -ac 1 \
  -c:a pcm_s16le sample_voice.wav
```

Play them:

```bash
uv run python test_api_ble.py --speaker-volume 100 --play-wav sample_1khz.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav sample_voice.wav
```

## Audio troubleshooting

| Symptom | What to check |
|---|---|
| Microphone records only zeros | `L/R` to GND, `SD` to GPIO 42, clocks on 14 and 41, and GPIO 14 not driven by a GPIO command |
| Recording is quiet | Confirm `gain_auto=1`, speak closer, check 3.3 V and short wiring |
| Recording is noisy | Keep wires short, add decoupling at VDD/GND, rely on the 100 Hz high-pass filter |
| Speaker is silent | `SD` high, `GAIN` to GND, speaker across `+`/`−`, VIN present |
| Speaker is very quiet | Use 5 V VIN, a 4 Ω ≥3 W speaker, `GAIN` to GND, volume 100, and bulk capacitors |
| Speaker is distorted | Lower the volume or the hardware gain, and check the speaker rating and supply current |
| GPIO command returns `pin_reserved` | Use GPIO 40, or stop using a reserved audio pin |

## New to this? Glossary

| Term | Plain meaning |
|---|---|
| **GPIO** | A general-purpose pin. You can use it to switch something on or off, or to read a signal |
| **I2S** | A digital audio bus, used to move audio samples between chips |
| **BCLK / WS / LRC / DIN / SCK** | The individual wires of an I2S connection: bit clock, channel select, and data |
| **BTL** | Bridge-tied load. The amplifier drives both speaker wires, so neither one may touch ground |
| **Boot strapping pin** | A pin the chip reads at power-on to choose a boot mode. Do not pull it around |
| **NVS** | A small key/value store in flash memory that survives power off |
| **PSRAM** | Extra memory on the board, used for large buffers such as audio and images |
| **PCM** | Raw, uncompressed audio samples |
| **High-pass filter** | A filter that removes low frequencies and DC offset |

## See also

- [MicrophoneController](MicrophoneController/README.md)
- [SpeakerController](SpeakerController/README.md)
- [ApiBLE app](../apps/ApiBLE/README.md)
- [BLE protocol](../apps/ApiBLE/PROTOCOL.md)
- [Host tests](../../test/host/README.md)
