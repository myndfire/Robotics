# firmware/device_drivers

Low-level PlatformIO driver libraries for the ESP32-S3. Each folder is a self-contained library with its own `library.json` manifest, header, and source files. These are the hardware abstraction layer — everything else in `firmware/` builds on top of these.

## Library Index

| Library | Description | External Dependencies | Internal Dependencies |
|---|---|---|---|
| [AdcController](AdcController/) | ESP32-S3 ADC wrapper — configurable resolution, attenuation, e-fuse calibrated mV, multi-sample averaging | — (Arduino only) | — |
| [CameraController](CameraController/) | OV2640/OV3660 camera sensor driver — 7 board presets, all sensor settings, frame capture with release/acquire, flash LED control | Arduino-ESP32 `esp_camera` (bundled) | None |
| [DisplayController](DisplayController/) | SSD1306 OLED wrapper — thread-safe, queue-based, multi-producer 4/8-line display with per-line scrolling and fonts | U8g2 (`olikraus/U8g2`), FreeRTOS | — |
| [LedRGBController](LedRGBController/) | WS2812/SK6812 NeoPixel driver — named colors, HSV, application-level semantics | Adafruit NeoPixel (`adafruit/Adafruit NeoPixel`) | — |
| [MicrophoneController](MicrophoneController/) | INMP441 I2S microphone — master RX, 16-bit PCM from 24-bit samples, configurable pins and sample rate | ESP-IDF `driver/i2s.h` (bundled) | — |
| [SpeakerController](SpeakerController/) | MAX98357A I2S amplifier — master TX, 16-bit stereo PCM, mono duplication, digital volume, tone playback | ESP-IDF `driver/i2s.h` (bundled) | — |
| [MoistureSensorController](MoistureSensorController/) | LM393 soil moisture sensor — two-point NVS-persisted calibration, hysteresis thresholds, mutex-protected setters | FreeRTOS | StorageController |
| [RelayController](RelayController/) | GPIO-driven relay/solenoid — AUTO (sensor-driven) and MANUAL (override) modes | — (Arduino only) | — |
| [StorageController](StorageController/) | NVS key-value CRUD store — type-safe get/put for int, float, ulong, bool, String; factory reset; free space monitoring | `Preferences.h` (Arduino), `nvs_flash.h` (ESP-IDF) | — |

## Inter-Library Dependency Graph

```
CameraController ──── used by ──── ApiBLE (app), CameraWebServer (service)

MoistureSensorController ── depends on ──── StorageController

DisplayController ────── depends on ──── U8g2 (external)

LedRGBController ─────── depends on ──── Adafruit NeoPixel (external)

MicrophoneController ──── used by ──── ApiBLE (app), MicrophoneDemo (app)

SpeakerController ─────── used by ──── ApiBLE (app), SpeakerDemo (app)

AdcController, RelayController, StorageController — no internal dependencies
```

## Firmware Services

Drivers are composed into reusable firmware services in [../services/](../services/):

| Service | Composes |
|---|---|
| MoistureMonitor | MoistureSensorController + DisplayController + StorageController |
| TimedCycleController | RelayController + DisplayController + StorageController |
| CameraWebServer | CameraController + WiFiManager + WebServer |
| StatusDashboard | DisplayController + WiFi |

## Setup

No standalone setup is required. Drivers are PlatformIO libraries compiled into
an app image. Add this directory to `lib_extra_dirs` from an app or service
project.

## Using a Driver in Code

From `firmware/apps/<App>/platformio.ini`:

```ini
lib_extra_dirs = ../../device_drivers
```

Then include the driver header:

```cpp
#include <MicrophoneController.h>
#include <SpeakerController.h>
```

See the per-driver READMEs for complete examples:

- [MicrophoneController](MicrophoneController/README.md)
- [SpeakerController](SpeakerController/README.md)
- [CameraController](CameraController/README.md)

## Running Demos and Tests

There is no host-side unit-test framework for firmware drivers. Compile every
affected app and run the hardware demos:

```bash
cd firmware/apps/ApiBLE && pio run
cd ../MicrophoneDemo && pio run --target upload --target monitor
cd ../SpeakerDemo && pio run --target upload --target monitor
```

## Including in Your Project

### Within this repo

From an app under `firmware/apps/<App>`:

```ini
lib_extra_dirs =
    ../../services
    ../../device_drivers
```

From a service under `firmware/services/<Service>`:

```ini
lib_extra_dirs = ../../device_drivers
```

### External project

```bash
git clone https://github.com/yourorg/Robotics.git /path/to/Robotics
```

```ini
lib_extra_dirs = /path/to/Robotics/firmware/device_drivers
```

External dependencies (U8g2, Adafruit NeoPixel, etc.) are resolved automatically
by PlatformIO from each library's `library.json` manifest.

See [docs/hardware.md](../../docs/hardware.md) for the board pin map and audio
wiring.
