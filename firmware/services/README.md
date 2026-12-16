# firmware/services

Reusable service **libraries**. A service owns a job — sensor monitoring, timed
control, a dashboard — and composes hardware drivers from
`firmware/device_drivers/`. Each has a clean C++ API and a `library.json`
manifest so PlatformIO can resolve it.

Services are **not flashable**. They have no `main.cpp` and no `platformio.ini`,
so there is nothing to upload. A service is compiled only into the apps that add
`../../services` to their `lib_extra_dirs`. `ApiHTTP` and `ApiBLE` both link
`CameraSettings`, which is what keeps their camera APIs in step; the other apps
link only the services they need.

## Service index

| Service | Composes | Used by | Description |
|---|---|---|---|
| [MoistureMonitor](MoistureMonitor/) | MoistureSensorController, DisplayController, StorageController | `MoistureMonitorDemo`, `MoisturePump` | Soil moisture monitoring with DRY/WET/OK status, FreeRTOS tasks, NVS calibration. |
| [TimedCycleController](TimedCycleController/) | RelayController, DisplayController, StorageController | `TimedCycleControllerDemo`, `MoisturePump` | Duty-cycle pump and solenoid control with NVS-saved on/off durations and OLED countdowns. |
| [StatusDashboard](StatusDashboard/) | DisplayController, WiFi | `StatusDashboardDemo`, `StatusPanel` | Scrolling OLED telemetry: uptime, heap, PSRAM, WiFi signal, SDK version. |
| [DisplayService](DisplayService/) | DisplayController | `ApiHTTP` | Four-line OLED screen: each line is a handle with text posted to its own queue, plus per-line font, visibility and scrolling. |
| [GpioCommand](GpioCommand/) | GpioController | `ApiHTTP`, `ApiBLE` | The HC00 JSON command vocabulary (`gpio.set/get/set_mode/set_timed/state`), shared so the BLE and HTTP GPIO APIs accept identical commands and errors. |
| [CameraSettings](CameraSettings/) | CameraController, StorageController | `ApiHTTP`, `ApiBLE` | The one camera settings schema: keys, ranges, defaults, JSON and text codecs, the params document, and NVS persistence. Keeps the HTTP and BLE camera APIs identical. |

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
| ApiHTTP (app, not a service here) | ApiHttpClient | `from embedded_system_services.api_http import ApiHttpClient` |

For host-side usage, set up the canonical environment with `cd test/host && uv sync`.
See [`test/host`](../../test/host/README.md) for examples and
[`python-libs`](../../python-libs/README.md) for the client API.
