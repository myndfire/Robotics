# firmware/apps

Firmware applications that compose device drivers and, optionally, service libraries. Each app is a standalone PlatformIO project — build and flash directly to an ESP32-S3.

## Apps

| App | Hardware | Services used | Description |
|---|---|---|---|
| [ApiBLE](ApiBLE/) | nulllaborg ESP32-S3 CAM | none (app-local BLE modules) | Unified BLE app: HardwareControl + Camera + Microphone + Speaker + Config. Advertises as ApiBLE. |
| [CameraWebServerDemo](CameraWebServerDemo/) | nulllaborg ESP32-S3 CAM | `CameraWebServer` | WiFi-connected MJPEG web server with captive portal. |
| [MoistureMonitorDemo](MoistureMonitorDemo/) | DevKitC-1, OLED, LM393 sensor | `MoistureMonitor` | Soil moisture monitor with DRY/WET/OK status on OLED. |
| [TimedCycleControllerDemo](TimedCycleControllerDemo/) | DevKitC-1, OLED, relay | `TimedCycleController` | Duty-cycle pump controller with live countdown timers. |
| [StatusDashboardDemo](StatusDashboardDemo/) | DevKitC-1, OLED | `StatusDashboard` | Multi-task system telemetry dashboard with scrolling OLED. |
| [MoisturePump](MoisturePump/) | DevKitC-1, OLED, LM393, relay | `MoistureMonitor`, `TimedCycleController` | Irrigation: MoistureMonitor + TimedCycleController. |
| [StatusPanel](StatusPanel/) | DevKitC-1, OLED, NeoPixel | `StatusDashboard` | System health: StatusDashboard + LedRGBController. |
| [MultiSensor](MultiSensor/) | DevKitC-1, OLED, 3 sensors | none (device drivers only) | 3-channel analog sensor monitor. |
| [MicrophoneDemo](MicrophoneDemo/) | nulllaborg ESP32-S3 CAM, INMP441 | none (device drivers only) | I2S microphone level monitor over USB serial. |
| [SpeakerDemo](SpeakerDemo/) | nulllaborg ESP32-S3 CAM, MAX98357A | none (device drivers only) | I2S amplifier tone/sweep test. |

`ApiBLE`'s HardwareControl (HC00), Camera (CA00), Microphone (AA00), Speaker (AB00), and Config (CF00) modules are implemented in `apps/ApiBLE/src` — they are **not** libraries from `firmware/services/`.

See [ApiBLE](ApiBLE/README.md), [MicrophoneDemo](MicrophoneDemo/README.md), and
[SpeakerDemo](SpeakerDemo/README.md) for wiring, setup, tests, and code usage.

## Setup

Install PlatformIO once, then work from the repo root:

```bash
uv tool install platformio==6.1.19
```

For audio wiring, power, and reserved pins, see
[docs/hardware.md](../../docs/hardware.md).

## Build and flash

```bash
cd firmware/apps/<App>
pio run                                   # build
pio run --target upload                   # flash
pio run --target upload --target monitor  # flash + serial monitor
```

Monitor baud rate is **921600** for ApiBLE, MicrophoneDemo, and SpeakerDemo.

## Running demos and tests

Audio demos:

```bash
cd firmware/apps/MicrophoneDemo
pio run --target upload --target monitor

cd ../SpeakerDemo
pio run --target upload --target monitor
```

Host integration tests for ApiBLE live in
[test/host/README.md](../../test/host/README.md):

```bash
cd test/host
uv sync
uv run python test_api_ble.py --snapshot
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
```

## Import Pattern

Apps import from the two directories above them:

```ini
lib_extra_dirs =
    ../../services          # firmware/services/ — service libraries
    ../../device_drivers    # firmware/device_drivers/ — hardware drivers
```

## Relationship to Services

Apps are **flashable** — they have `main.cpp` + `platformio.ini` and get uploaded to the ESP32.

Services are **libraries only** — they have `library.json` and are imported via `lib_extra_dirs`. They cannot be flashed directly.

Each Demo app exercises a single service, except MultiSensor, MicrophoneDemo, and SpeakerDemo (drivers only). Integration apps compose multiple pieces: MoisturePump uses two services, StatusPanel uses a service plus a driver, and MultiSensor uses multiple drivers.
