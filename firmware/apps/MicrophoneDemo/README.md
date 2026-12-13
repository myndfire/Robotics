# MicrophoneDemo

Serial level monitor for the **INMP441** I2S microphone. It reads 100 ms blocks
and prints peak, RMS, and dBFS over USB serial at about 10 Hz.

## Wiring

| INMP441 | ESP32-S3-CAM |
|---|---|
| VDD | 3.3 V |
| GND | GND |
| L/R | GND (left channel) |
| SCK / BCLK | GPIO 14 |
| WS / LRCLK | GPIO 41 |
| SD / DOUT | GPIO 42 |

Use 3.3 V only. GPIO 41/42 double as JTAG pins; do not use JTAG while the mic is
connected. See [HARDWARE.md](../../device_drivers/HARDWARE.md) for the full pin map.

## Build and run

Install PlatformIO once:

```bash
brew install platformio
```

```bash
cd firmware/apps/MicrophoneDemo
pio run
pio run --target upload --target monitor
```

Monitor baud rate: **921600**.

Expected output:

```text
MicrophoneDemo — INMP441 on I2S
  BCLK=GPIO14  WS=GPIO41  DIN=GPIO42  L/R=GND
  16000 Hz, mono, 16-bit PCM
samples=1600 peak=812 rms=103.4 dBFS=-50.0
```

Peak should change when you speak, clap, or tap near the microphone.

## Using the driver in code

```cpp
#include <MicrophoneController.h>

MicrophoneController mic;

void setup() {
    Serial.begin(921600);
    mic.begin(16000);
}

void loop() {
    int16_t samples[320];
    size_t count = mic.read(samples, 320, 100);
    // process count mono samples
}
```

Add the driver path to `platformio.ini`:

```ini
lib_extra_dirs = ../../device_drivers
```

The driver applies a 100 Hz high-pass filter. ApiBLE normalizes each clip to
about −3 dBFS by default (`gain_auto=1`); set `gain_auto=0` there to use a fixed
`gain` instead.

## Troubleshooting

| Symptom | Check |
|---|---|
| All zeros | L/R to GND, SD to GPIO42, clocks on 14/41; verify 3.3 V at the mic |
| Very quiet | Speak closer, increase gain, check wiring length |
| Noisy | Short wires, common ground, VDD/GND decoupling |
| Init fails | I2S port conflict; reboot after changing sample-rate settings |

See [MicrophoneController](../../device_drivers/MicrophoneController/README.md)
and [HARDWARE.md](../../device_drivers/HARDWARE.md).
