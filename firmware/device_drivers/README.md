# firmware/device_drivers

Low-level driver libraries for the ESP32-S3. Each folder is a self-contained
PlatformIO library with its own `library.json`, header and source files.

These are the hardware abstraction layer. Everything else in `firmware/` is built
on top of them. A driver owns one piece of hardware and nothing else.

## Library index

| Library | Description | External dependencies | Internal dependencies |
|---|---|---|---|
| [AdcController](AdcController/) | ADC wrapper: configurable resolution and attenuation, calibrated millivolts, multi-sample averaging | — (Arduino only) | — |
| [CameraController](CameraController/) | OV2640/OV3660 sensor driver: board presets, sensor settings, frame capture and release, flash LED | Arduino-ESP32 `esp_camera` (bundled) | — |
| [DisplayController](DisplayController/) | SSD1306 OLED wrapper: thread-safe, queue-based, multi-producer, per-line scrolling | U8g2 | — |
| [LedRGBController](LedRGBController/) | WS2812/SK6812 NeoPixel driver: named colours, HSV | Adafruit NeoPixel | — |
| [MicrophoneController](MicrophoneController/) | INMP441 I2S microphone: master RX, 16-bit PCM from 24-bit samples | ESP-IDF `driver/i2s.h` (bundled) | — |
| [SpeakerController](SpeakerController/) | MAX98357A I2S amplifier: master TX, 16-bit stereo PCM, digital volume | ESP-IDF `driver/i2s.h` (bundled) | — |
| [MoistureSensorController](MoistureSensorController/) | LM393 soil moisture sensor: two-point NVS calibration, hysteresis thresholds | FreeRTOS | StorageController |
| [RelayController](RelayController/) | GPIO relay or solenoid: AUTO (sensor-driven) and MANUAL (override) modes | — (Arduino only) | — |
| [GpioController](GpioController/) | Raw GPIO: modes, NVS-stored configuration, one-shot timed sets, pin reservation | — (Arduino only) | `GpioCommand` for the HC00 JSON vocabulary |
| [StorageController](StorageController/) | NVS key/value store: type-safe get and put, factory reset, free-space reporting | `Preferences.h`, `nvs_flash.h` | — |

## How the libraries depend on each other

```
CameraController ──── used by ──── ApiBLE (app), ApiHTTP (app)

MoistureSensorController ── depends on ──── StorageController

DisplayController ────── depends on ──── U8g2 (external)

LedRGBController ─────── depends on ──── Adafruit NeoPixel (external)

MicrophoneController ──── used by ──── ApiBLE (app), MicrophoneDemo (app)

SpeakerController ─────── used by ──── ApiBLE (app), SpeakerDemo (app)

AdcController, RelayController, StorageController — no internal dependencies
```

## Using a driver in code

From `firmware/apps/<App>/platformio.ini`:

```ini
lib_extra_dirs = ../../device_drivers
```

Then include the header:

```cpp
#include <MicrophoneController.h>
#include <SpeakerController.h>
```

From a service under `firmware/services/<Service>`, use the same idea one level
shallower:

```ini
lib_extra_dirs = ../../device_drivers
```

External dependencies such as U8g2 and Adafruit NeoPixel are resolved
automatically by PlatformIO from each library's `library.json`.

From an external project, point `lib_extra_dirs` at this folder by absolute path:

```ini
lib_extra_dirs = /path/to/Robotics/firmware/device_drivers
```

No standalone setup is needed. Drivers are compiled into an app image; they are
never flashed on their own.

## Testing

There is no host-side unit-test framework for firmware. Compiling and running on
real hardware is the test. Install PlatformIO once with
`brew install platformio`; the hardware demos are the way to exercise a driver:

```bash
cd firmware/apps/MicrophoneDemo && pio run --target upload --target monitor
cd ../SpeakerDemo && pio run --target upload --target monitor
```

## Pins and wiring

The board pin map, wiring diagrams, power notes and reserved pins are in
[`HARDWARE.md`](HARDWARE.md). That page is the authority for pin numbers; the
defaults in each driver header are what the firmware actually reserves.

## Per-driver documentation

Each driver's README covers its API, usage example and troubleshooting:

- [MicrophoneController](MicrophoneController/README.md)
- [SpeakerController](SpeakerController/README.md)
- [CameraController](CameraController/README.md)
- [StorageController](StorageController/README.md)
- [DisplayController](DisplayController/README.md)
- [LedRGBController](LedRGBController/README.md)
- [AdcController](AdcController/README.md)
- [RelayController](RelayController/README.md)
- [MoistureSensorController](MoistureSensorController/README.md)

Drivers are composed into services in [`../services/`](../services/).
