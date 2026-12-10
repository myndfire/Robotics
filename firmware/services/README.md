# firmware/services

Reusable service **libraries**. A service owns a protocol — BLE, HTTP, Serial,
timed control, a dashboard — and composes hardware drivers from
`firmware/device_drivers/`. Each has a clean C++ API and a `library.json`
manifest so PlatformIO can resolve it.

Services are **not flashable**. They have no `main.cpp` and no `platformio.ini`,
so there is nothing to upload. A service is compiled only into the apps that add
`../../services` to their `lib_extra_dirs`. The default `ApiBLE` app does **not**
link anything from this directory.

## Service index

| Service | Composes | Used by | Description |
|---|---|---|---|
| [CameraWebServer](CameraWebServer/) | CameraController, WiFiManager, WebServer | `CameraWebServerDemo` | WiFi MJPEG camera server with a captive portal, dashboard, snapshot and live stream. |
| [MoistureMonitor](MoistureMonitor/) | MoistureSensorController, DisplayController, StorageController | `MoistureMonitorDemo`, `MoisturePump` | Soil moisture monitoring with DRY/WET/OK status, FreeRTOS tasks, NVS calibration. |
| [TimedCycleController](TimedCycleController/) | RelayController, DisplayController, StorageController | `TimedCycleControllerDemo`, `MoisturePump` | Duty-cycle pump and solenoid control with NVS-saved on/off durations and OLED countdowns. |
| [StatusDashboard](StatusDashboard/) | DisplayController, WiFi | `StatusDashboardDemo`, `StatusPanel` | Scrolling OLED telemetry: uptime, heap, PSRAM, WiFi signal, SDK version. |

## How the layers stack

```
firmware/apps/      ──imports──▶  firmware/services/  ──imports──▶  firmware/device_drivers/
     (flashable apps)                (reusable libraries)               (hardware drivers)
```

## Adding a service to a project

The `lib_extra_dirs` snippet is documented once, in
[`../device_drivers/README.md`](../device_drivers/README.md#using-a-driver-in-code).
From an app it is:

```ini
lib_extra_dirs =
    ../../services
    ../../device_drivers
```

## What a service folder contains

| File | Purpose |
|---|---|
| `src/ServiceName.h` | Public class API, with the documentation in the header |
| `src/ServiceName.cpp` | Implementation |
| `library.json` | PlatformIO manifest: name, version, dependencies |
| `README.md` | API, wiring, expected behaviour |

## Host clients

| Firmware service | Python client | Import |
|---|---|---|
| ApiBLE (app, not a service here) | ApiBleClient | `from embedded_system_services.api_ble import ApiBleClient` |

For host-side usage, set up the canonical environment with `cd test/host && uv sync`.
See [`test/host`](../../test/host/README.md) for examples and
[`python-libs`](../../python-libs/README.md) for the client API.
