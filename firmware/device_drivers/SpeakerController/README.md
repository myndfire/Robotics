# SpeakerController

MAX98357A I2S class-D amplifier driver for the ESP32-S3. Sends 16-bit stereo
PCM, duplicates mono to both slots, applies digital volume, and can generate
blocking test tones.

## Wiring

| MAX98357A | ESP32-S3-CAM |
|---|---|
| VIN | 3.3 V (5 V gives full output power) |
| GND | GND |
| BCLK | GPIO 47 |
| LRC | GPIO 48 |
| DIN | GPIO 1 |
| SD | 3.3 V (enabled; selects left channel) |
| GAIN | GND (12 dB) |
| + / − | 4–8 Ω speaker |

- The speaker output is **bridge-tied load (BTL)**. Connect the speaker only
  across `+` and `−`; never connect either lead to GND.
- Add **100 µF + 10 µF + 0.1 µF** near VIN/GND.
- At **3.3 V / 8 Ω** the amplifier is voltage-limited and quiet. The rated 3 W
  needs **5 V and a 4 Ω speaker rated at least 3 W**.
- A 2 W 8 Ω speaker is safe at 5 V but will not reach 3 W.
- For 15 dB hardware gain, tie GAIN to GND through 100 kΩ.
- ApiBLE reserves GPIO 1/47/48 and uses `I2S_NUM_1`; the microphone uses
  `I2S_NUM_0`.

## Setup

Add the driver directory to your app's `platformio.ini`:

```ini
lib_extra_dirs = ../../device_drivers
```

Then include the header:

```cpp
#include <SpeakerController.h>
```

## Running the demo and tests

Flash `SpeakerDemo` and open the serial monitor:

```bash
cd firmware/apps/SpeakerDemo
pio run --target upload --target monitor
```

It plays 440/660/880 Hz tones and a sweep. With ApiBLE, generate a known-level
WAV and play it over BLE:

```bash
cd test/host
ffmpeg -y -f lavfi -i "aevalsrc=0.9*sin(2*PI*1000*t):s=16000:d=3" \
  -ac 1 -c:a pcm_s16le sample_1khz.wav

uv run python test_api_ble.py --speaker-volume 100
uv run python test_api_ble.py --play-wav sample_1khz.wav
```

ApiBLE playback continues after BLE disconnect. Live status notifications
require an active connection; reconnect and use `--wait-speaker` or
`--speaker-status`.

## Using it in code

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

| Method | Description |
|---|---|
| `begin(sampleRate)` | Install and start the I2S transmitter (default 16 kHz) |
| `setSampleRate(sampleRate)` | Change playback rate; reinstalls the driver |
| `end()` | Stop and uninstall the transmitter |
| `writeMono(samples, count)` | Write mono PCM; duplicates to left/right |
| `writeStereo(interleaved, frames)` | Write interleaved stereo PCM |
| `playTone(frequency, durationMs)` | Generate and play a blocking sine tone |
| `setVolume(percent)` | Digital volume, 0–100 |
| `flush()` | Discard buffered DMA audio |
| `isInitialized()` | Whether the transmitter is running |

## Format

- Default: 16 kHz, 16-bit stereo I2S.
- Mono writes are duplicated into both slots. The MAX98357A with `SD` high
  outputs the left channel, so mono and stereo inputs both produce audio.
- Sample rates of 8–48 kHz are supported.
- Use a 4 Ω or 8 Ω speaker. Never connect the speaker outputs to ground.

## Troubleshooting

| Symptom | Check |
|---|---|
| No sound | Verify VIN, common GND, SD high, GAIN GND, and speaker across +/− |
| Very quiet | Use 5 V VIN and a 4 Ω ≥3 W speaker; set volume 100; add bulk capacitance |
| Quiet only for microphone recordings | The source is lower than a generated voice/tone; raise microphone gain and re-record |
| Distorted | Lower volume/GAIN; check speaker rating and supply current |
| `i2s_driver_install failed` | Another peripheral owns that I2S port; choose a different port |
| GPIO 1/47/48 unavailable via HC00 | They are reserved for the speaker in ApiBLE |

See [SpeakerDemo](../../apps/SpeakerDemo/README.md),
[ApiBLE](../../apps/ApiBLE/README.md), and
[docs/hardware.md](../../../docs/hardware.md).
