# MicrophoneController

INMP441 I2S microphone driver for the ESP32-S3. Wraps the ESP-IDF legacy I2S
receiver and returns signed 16-bit mono PCM.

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
- ApiBLE reserves GPIO 14/41/42 in `GpioModule`, so HC00 GPIO commands cannot
  reconfigure the I2S bus.
- Keep the clock and data wires short to reduce noise.

## API

```cpp
#include <MicrophoneController.h>

MicrophoneController mic;                 // BCLK=14, WS=41, DIN=42, left
// MicrophoneController mic(14, 41, 42, I2S_NUM_0, MicrophoneController::RIGHT);

void setup() {
    Serial.begin(921600);
    if (!mic.begin(16000)) {
        Serial.println("Microphone init failed");
    }
}

void loop() {
    int16_t samples[320];                 // 20 ms at 16 kHz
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
| `setSampleRate(sampleRate)` | Change the capture rate; reinstalls the I2S driver |
| `end()` | Stop and uninstall the receiver |
| `read(out, samples, timeoutMs)` | Read mono int16 PCM; returns samples written |
| `flush()` | Discard audio buffered in DMA memory |
| `isInitialized()` | Whether the receiver is running |
| `getSampleRate()` | Configured sample rate |
| `getBclkPin()` / `getWsPin()` / `getDataPin()` | Configured pins |
| `getChannel()` | Left or right slot |

## Format

- 16 kHz, mono, signed 16-bit PCM by default.
- The INMP441 produces 24-bit samples in 32-bit slots, left-justified.
  `read()` shifts each raw word right by 16 to produce int16 PCM.
- A 100 Hz high-pass filter removes DC drift and low-frequency rumble.
- `read()` may return fewer samples than requested if the timeout expires.

## Troubleshooting

| Symptom | Check |
|---|---|
| All samples are zero | `L/R` must be tied to GND for left channel; verify `SD` goes to ESP32 DIN; confirm GPIO14/41/42 are not configured as GPIO outputs |
| Noise or clipping | Use 3.3 V, short wires, a common ground, and VDD/GND decoupling |
| `i2s_driver_install failed` | Another peripheral already owns that I2S port; pass a different port |
| Init fails on GPIO 41/42 | Disconnect JTAG or choose other pins |
