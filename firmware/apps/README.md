# firmware/apps

Flashable firmware applications. Each one is a standalone PlatformIO project with
its own `main.cpp` and `platformio.ini`, and each one gets uploaded to an ESP32-S3.

An app composes device drivers and, optionally, service libraries. It is the only
kind of firmware that runs on the chip.

## Apps

This table is the single list of which app uses which service.

| App | Hardware | Services used | Description |
|---|---|---|---|
| [ApiBLE](ApiBLE/) | nulllaborg ESP32-S3 CAM | none (app-local BLE modules) | Unified BLE app: HardwareControl + Camera + Microphone + Speaker + Config. Advertises as "ApiBLE". |
| [CameraWebServerDemo](CameraWebServerDemo/) | nulllaborg ESP32-S3 CAM | `CameraWebServer` | WiFi MJPEG web server with a captive portal. |
| [MoistureMonitorDemo](MoistureMonitorDemo/) | DevKitC-1, OLED, LM393 sensor | `MoistureMonitor` | Soil moisture monitor showing DRY/WET/OK on an OLED. |
| [TimedCycleControllerDemo](TimedCycleControllerDemo/) | DevKitC-1, OLED, relay | `TimedCycleController` | Duty-cycle pump controller with live countdowns. |
| [StatusDashboardDemo](StatusDashboardDemo/) | DevKitC-1, OLED | `StatusDashboard` | Multi-task system telemetry on a scrolling OLED. |
| [MoisturePump](MoisturePump/) | DevKitC-1, OLED, LM393, relay | `MoistureMonitor`, `TimedCycleController` | Irrigation: moisture plus timed pumping. |
| [StatusPanel](StatusPanel/) | DevKitC-1, OLED, NeoPixel | `StatusDashboard` | System health on an OLED plus an RGB LED. |
| [MultiSensor](MultiSensor/) | DevKitC-1, OLED, 3 sensors | none (device drivers only) | Three-channel analog sensor monitor. |
| [MicrophoneDemo](MicrophoneDemo/) | nulllaborg ESP32-S3 CAM, INMP441 | none (device drivers only) | I2S microphone level monitor over USB serial. |
| [SpeakerDemo](SpeakerDemo/) | nulllaborg ESP32-S3 CAM, MAX98357A | none (device drivers only) | I2S amplifier tone and sweep test. |

ApiBLE's HardwareControl (`ac00`), Camera (`ca00`), Microphone (`aa00`), Speaker
(`ab00`) and Config (`cf00`) modules are implemented in `apps/ApiBLE/src`. They
are **not** libraries from `firmware/services/`.

## Build and flash

Commands are in one place: [`AGENTS.md`](../../AGENTS.md#build). From the repo
root:

```bash
cd firmware/apps/<App>
pio run                                   # compile only
pio run --target upload                   # compile and flash
pio run --target upload --target monitor  # flash, then open the serial console
```

The serial baud rate comes from the app's `platformio.ini`
(`monitor_speed = 921600` for ApiBLE, MicrophoneDemo and SpeakerDemo). When in
doubt, read that file.

## Wiring and tests

- Pins, wiring, power and audio troubleshooting:
  [`device_drivers/HARDWARE.md`](../device_drivers/HARDWARE.md)
- Host integration tests: [`test/host/README.md`](../../test/host/README.md)
- BLE wire protocol: [`ApiBLE/PROTOCOL.md`](ApiBLE/PROTOCOL.md)

## Import pattern

An app imports the two library directories above it:

```ini
lib_extra_dirs =
    ../../services          # firmware/services/
    ../../device_drivers    # firmware/device_drivers/
```

## Apps versus services

- **Apps are flashable.** They have `main.cpp` and `platformio.ini`.
- **Services are libraries only.** They have `library.json`, are imported with
  `lib_extra_dirs`, and cannot be flashed.

Each Demo app exercises one service, except MultiSensor, MicrophoneDemo and
SpeakerDemo, which use drivers only. Integrated apps combine several pieces:
MoisturePump uses two services, and StatusPanel uses a service plus a driver.
