# firmware

ESP32-S3 firmware for the Robotics project. Organized as reusable driver and service libraries plus flashable applications (PlatformIO projects).

See [`ARCHITECTURE.md`](ARCHITECTURE.md) for the platform layers, app/service composition, and a deep dive into the ApiBLE reference app (BLE services, camera/microphone/speaker pipelines, GPIO, configuration, and concurrency).

```
firmware/
├── apps/            # Flashable PlatformIO apps (main.cpp + platformio.ini)
├── services/        # Service libraries (library.json) — compose drivers & logic
└── device_drivers/  # Hardware driver libraries (library.json)
```

## Layout

| Directory | Kind | Imported via | Flashable? |
|---|---|---|---|
| [`apps/`](apps/) | Applications | — | Yes (upload to ESP32-S3) |
| [`services/`](services/) | Service libraries | `lib_extra_dirs` | No |
| [`device_drivers/`](device_drivers/) | Hardware driver libraries | `lib_extra_dirs` | No |

Apps compose services; services compose device drivers. From an app directory
under `firmware/apps/<App>`, declare dependencies with:

```ini
lib_extra_dirs =
    ../../services          # firmware/services/
    ../../device_drivers    # firmware/device_drivers/
```

## Setup

Install PlatformIO once:

```bash
uv tool install platformio==6.1.19
```

Use the board and USB-C cable described in the app's `platformio.ini`. For audio
wiring and pin reservations, see [docs/hardware.md](../docs/hardware.md).

## Build & Flash

Every app is a standalone PlatformIO project. From the repo root:

```bash
cd firmware/apps/<App>
pio run                                   # build
pio run --target upload                   # flash
pio run --target upload --target monitor  # flash + open serial monitor
```

## Running Tests

Firmware has no host-side unit-test framework; compile the affected app. The
audio demos can be run on hardware:

```bash
cd firmware/apps/MicrophoneDemo && pio run --target upload --target monitor
cd ../SpeakerDemo && pio run --target upload --target monitor
```

Host integration tests live in [`test/host`](../test/host/README.md):

```bash
cd test/host
uv sync
uv run python test_api_ble.py --snapshot
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
```

Python client unit tests:

```bash
cd python-libs
uv run python -m unittest discover -s tests -v
```

## Using Drivers in Code

Add the driver directory to your project's `lib_extra_dirs`, then include the
driver header:

```ini
lib_extra_dirs = ../../device_drivers
```

```cpp
#include <MicrophoneController.h>
#include <SpeakerController.h>
```

See the per-driver READMEs for complete examples:

- [MicrophoneController](device_drivers/MicrophoneController/README.md)
- [SpeakerController](device_drivers/SpeakerController/README.md)
- [CameraController](device_drivers/CameraController/README.md)

## Targets

All firmware targets an **ESP32-S3**. Camera and audio apps use the nulllaborg
ESP32-S3-CAM wiring; sensor and display demos use the DevKitC-1. See each app's
`platformio.ini` for the exact board configuration.

## ApiBLE

The primary unified BLE app is [`apps/ApiBLE`](apps/ApiBLE/). It combines HardwareControl (HC00), Camera (CA00), Microphone (AA00), Speaker (AB00), and Config (CF00) BLE services on a single server, advertising as **"ApiBLE"**, and exposes persisted over-the-air settings — including BLE throughput knobs (`ble_mtu`, `chunk_size`, `chunk_delay_ms`), capture controls (`shutter`, `gain`, `aec`, `size`, `quality`), microphone controls (`sample_rate`, `duration_ms`, `gain`), and speaker volume.

ApiBLE is self-contained: its HardwareControl/Camera/Microphone/Speaker/Config modules live in `apps/ApiBLE/src`, and it does **not** link any library from `services/`.

| App | Services used |
|---|---|
| `ApiBLE` | none (app-local BLE modules) |
| `CameraWebServerDemo` | `CameraWebServer` |
| `MoistureMonitorDemo` | `MoistureMonitor` |
| `TimedCycleControllerDemo` | `TimedCycleController` |
| `StatusDashboardDemo` | `StatusDashboard` |
| `MoisturePump` | `MoistureMonitor`, `TimedCycleController` |
| `StatusPanel` | `StatusDashboard` |
| `MultiSensor` | none (device drivers only) |
| `MicrophoneDemo` | none (device drivers only) |
| `SpeakerDemo` | none (device drivers only) |

See:

- [ApiBLE README](apps/ApiBLE/README.md) — unified app setup, tests, Python usage, troubleshooting
- [MicrophoneDemo](apps/MicrophoneDemo/README.md) and [SpeakerDemo](apps/SpeakerDemo/README.md) — audio hardware demos
- [docs/hardware.md](../docs/hardware.md) — pin map, wiring, power, reserved pins
- [test/host README](../test/host/README.md) — flashing, CLI usage, BLE protocol, throughput tuning, and capturing fast-moving objects
- [python-libs README](../python-libs/README.md) — host-side `ApiBleClient` library
- [root README](../README.md) — project overview
