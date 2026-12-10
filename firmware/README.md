# firmware

ESP32-S3 firmware for the Robotics project. It has one layer of flashable apps
and two layers of reusable libraries.

```
firmware/
├── apps/            # Flashable PlatformIO apps (main.cpp + platformio.ini)
├── services/        # Service libraries (library.json): protocols, no hardware
└── device_drivers/  # Hardware driver libraries (library.json): hardware only
```

## Layout

| Directory | Kind | Imported via | Flashable? |
|---|---|---|---|
| [`apps/`](apps/) | Applications | — | Yes, upload to the ESP32-S3 |
| [`services/`](services/) | Service libraries | `lib_extra_dirs` | No |
| [`device_drivers/`](device_drivers/) | Hardware driver libraries | `lib_extra_dirs` | No |

Only an app becomes a program on the chip. Services and drivers are compiled into
an app at build time. You cannot flash a driver on its own.

Apps compose services; services compose drivers. From an app directory under
`firmware/apps/<App>`, declare the libraries it uses:

```ini
lib_extra_dirs =
    ../../services          # firmware/services/
    ../../device_drivers    # firmware/device_drivers/
```

Which app uses which service is listed in
[`apps/README.md`](apps/README.md#apps).

## Build, flash and test

Every app is a standalone PlatformIO project, and every firmware check is "does
it compile". There is no C++ unit-test framework that runs on your laptop.

The exact commands live in one place:
[`AGENTS.md`](../AGENTS.md#build). In short, `cd` into the app and run `pio run`;
add `--target upload` to flash it, and `--target monitor` to open the serial
console.

Host integration tests that talk to a real board live in
[`test/host`](../test/host/README.md).

## Targets

All firmware targets an **ESP32-S3**. Camera and audio apps use the nulllaborg
ESP32-S3-CAM wiring; sensor and display demos use the DevKitC-1. Each app's
`platformio.ini` has the exact board definition and memory settings — that file
is the source of truth, not this page.

For the pin map, wiring, power and reserved pins, see
[`device_drivers/HARDWARE.md`](device_drivers/HARDWARE.md).

## The ApiBLE app

[`apps/ApiBLE`](apps/ApiBLE/) is the main application. It exposes one BLE server
with five services — HardwareControl, Camera, Microphone, Speaker and Config —
and advertises as **"ApiBLE"**.

ApiBLE is self-contained: those five modules live in `apps/ApiBLE/src`, and the
app does not link any library from `services/`. Its wire protocol is defined in
[`apps/ApiBLE/PROTOCOL.md`](apps/ApiBLE/PROTOCOL.md).

## Where to read more

| Document | What is inside |
|---|---|
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | How the layers fit together and how ApiBLE is designed internally |
| [`apps/README.md`](apps/README.md) | Every flashable app, and which services each one uses |
| [`services/README.md`](services/README.md) | Reusable service libraries |
| [`device_drivers/README.md`](device_drivers/README.md) | Hardware driver libraries |
| [`device_drivers/HARDWARE.md`](device_drivers/HARDWARE.md) | Pin map, wiring, power, audio troubleshooting |
| [`apps/ApiBLE/PROTOCOL.md`](apps/ApiBLE/PROTOCOL.md) | The BLE wire protocol |
| [`../AGENTS.md`](../AGENTS.md) | Build commands, test commands, code style |
| [`../README.md`](../README.md) | Project overview |
