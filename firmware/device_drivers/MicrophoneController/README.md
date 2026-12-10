# MicrophoneController

INMP441 I2S microphone driver for the ESP32-S3. Wraps the ESP-IDF legacy I2S
receiver and returns signed 16-bit mono PCM with a 100 Hz high-pass filter.

## Wiring

| INMP441 | ESP32-S3-CAM |
|---|---|
| VDD | 3.3 V |
| GND | GND |
| L/R | GND (left channel) |
| SCK / BCLK | GPIO 14 |
| WS / LRCLK | GPIO 41 |
| SD / DOUT | GPIO 42 |

- Use **3.3 V only**. The INMP441 is not 5 V tolerant.
- Tie `L/R` to GND for the left channel, or to VDD for the right channel.
- GPIO 41/42 double as JTAG pins. They work at runtime, but do not use JTAG
  debugging while the microphone is connected.
- ApiBLE reserves GPIO 14/41/42, so HC00 GPIO commands cannot reconfigure the
  I2S bus.
- Keep the clock and data wires short and share a solid ground.

## Setup

Add the driver directory to your app's `platformio.ini`:

```ini
lib_extra_dirs = ../../device_drivers
```

Then include the header:

```cpp
#include <MicrophoneController.h>
```

The driver uses `I2S_NUM_0` by default. The INMP441 needs 32-bit slots; the
driver converts the 24-bit left-justified data to int16.

## Running the demo and tests

Flash `MicrophoneDemo` and open the serial monitor:

```bash
cd firmware/apps/MicrophoneDemo
pio run --target upload --target monitor
```

It prints `peak`, `rms`, and `dBFS` every 100 ms. With ApiBLE, record a WAV and
inspect the metadata:

```bash
cd test/host
uv run python test_api_ble.py --set-mic gain_auto=1,sample_rate=16000
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --mic-info
```

The ApiBLE microphone service normalizes each clip to about −3 dBFS by default
(`MicrophoneBleModule::TARGET_PEAK`), so quiet speech needs no manual tuning.
Sample-rate changes reinstall the I2S driver immediately, so no reboot is
required.

## Using it in code

```cpp
#include <MicrophoneController.h>

MicrophoneController mic;   // BCLK=14, WS=41, DIN=42, left
// MicrophoneController mic(14, 41, 42, I2S_NUM_0,
//                          MicrophoneController::RIGHT);

void setup() {
    Serial.begin(921600);
    if (!mic.begin(16000)) {
        Serial.println("Microphone init failed");
    }
}

void loop() {
    int16_t samples[320];   // 20 ms at 16 kHz
    size_t count = mic.read(samples, 320, 100);
    if (count > 0) {
        int16_t peak = 0;
        for (size_t i = 0; i < count; i++) {
            int16_t a = samples[i] < 0 ? -samples[i] : samples[i];
            if (a > peak) peak = a;
        }
        Serial.printf("peak=%d samples=%u\n", peak, (unsigned)count);
    }
}
```

| Method | Description |
|---|---|
| `begin(sampleRate)` | Install and start the I2S receiver (default 16 kHz) |
| `setSampleRate(sampleRate)` | Change the capture rate; reinstalls the driver |
| `end()` | Stop and uninstall the receiver |
| `read(out, samples, timeoutMs)` | Read mono int16 PCM; returns samples written |
| `flush()` | Discard audio buffered in DMA memory and reset the filter |
| `isInitialized()` | Whether the receiver is running |
| `getSampleRate()` | Configured sample rate |
| `getBclkPin()` / `getWsPin()` / `getDataPin()` | Configured pins |
| `getChannel()` | Left or right slot |

## Format

- Default: 16 kHz, mono, signed 16-bit PCM.
- The INMP441 produces 24-bit samples in 32-bit slots, left-justified.
  `read()` shifts each raw word right by 16 to produce int16 PCM.
- A 100 Hz high-pass filter removes DC drift and low-frequency rumble.
- `read()` may return fewer samples than requested if the timeout expires.

## Troubleshooting

| Symptom | Check |
|---|---|
| All samples are zero | `L/R` must be GND for left; verify `SD` goes to GPIO42; check clocks on 14/41; ensure GPIO14 is not driven by HC00 |
| Very quiet | Confirm `gain_auto=1` in ApiBLE; speak closer; verify 3.3 V at the mic |
| Noise or rumble | Use short wires, common ground, VDD/GND decoupling, and the built-in high-pass |
| Wrong pitch/speed after sample-rate change | Update to current firmware; sample-rate changes reinstall I2S |
| `i2s_driver_install failed` | Another peripheral owns that I2S port; pass a different port |
| Init fails on GPIO 41/42 | Disconnect JTAG or choose other pins |

See [MicrophoneDemo](../../apps/MicrophoneDemo/README.md),
[ApiBLE](../../apps/ApiBLE/README.md), and
[HARDWARE.md](../HARDWARE.md).
