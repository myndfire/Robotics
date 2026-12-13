# SpeakerDemo

Tone and sweep test for the **MAX98357A** I2S class-D amplifier. It plays
440 Hz, 660 Hz, and 880 Hz tones, then a 200–2000 Hz sweep, over USB serial.

## Wiring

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

- Connect the speaker only across `+` and `−`; the output is BTL.
- Add 100 µF + 10 µF + 0.1 µF near VIN/GND.
- 3.3 V / 8 Ω is quiet. For the rated 3 W use **5 V and a 4 Ω / ≥3 W speaker**.
- See [HARDWARE.md](../../device_drivers/HARDWARE.md).

## Build and run

Install PlatformIO once:

```bash
brew install platformio
```

```bash
cd firmware/apps/SpeakerDemo
pio run
pio run --target upload --target monitor
```

Monitor baud rate: **921600**.

Expected serial output:

```text
SpeakerDemo — MAX98357A on I2S
  BCLK=GPIO47  LRC=GPIO48  DIN=GPIO1
  SD=3.3V  GAIN=GND  VIN=3.3V
Playing 440 Hz
Playing 660 Hz
Playing 880 Hz
Sweep 200–2000 Hz
```

## Testing with a WAV through ApiBLE

Generate a known-level WAV and play it with the ApiBLE firmware:

```bash
cd test/host
ffmpeg -y -f lavfi -i "aevalsrc=0.9*sin(2*PI*1000*t):s=16000:d=3" \
  -ac 1 -c:a pcm_s16le sample_1khz.wav

uv run python test_api_ble.py --speaker-volume 100
uv run python test_api_ble.py --play-wav sample_1khz.wav
```

## Using the driver in code

```cpp
#include <SpeakerController.h>

SpeakerController speaker;

void setup() {
    speaker.begin(16000);
    speaker.setVolume(80);
    speaker.playTone(1000, 500);
}

void loop() {
    int16_t mono[160];
    // fill mono with 16-bit PCM
    speaker.writeMono(mono, 160);
}
```

Add the driver path:

```ini
lib_extra_dirs = ../../device_drivers
```

## Troubleshooting

| Symptom | Check |
|---|---|
| Silent | SD high, GAIN GND, speaker across +/−, VIN present |
| Very quiet | Use 5 V VIN, 4 Ω ≥3 W speaker, GAIN GND, volume 100, add bulk capacitance |
| Distorted | Lower volume/GAIN, check speaker rating and supply current |
| Only one channel | Mono is duplicated to both I2S slots; verify LRC/BCLK wiring |
| Works from `sample_voice.wav` but quiet from mic recording | The mic source is quieter; enable `gain_auto=1` in ApiBLE and re-record |

See [SpeakerController](../../device_drivers/SpeakerController/README.md),
[ApiBLE](../ApiBLE/README.md), and
[HARDWARE.md](../../device_drivers/HARDWARE.md).
