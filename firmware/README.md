# firmware

ESP32-S3 firmware for the Robotics project. It has one layer of flashable apps
and two layers of reusable libraries.

```
firmware/
├── apps/            # Flashable PlatformIO apps (main.cpp + platformio.ini)
├── boards/          # Pure-data board headers: pins, panel, reserved GPIOs
├── services/        # Service libraries (library.json): reusable jobs, no hardware of their own
└── device_drivers/  # Hardware driver libraries (library.json): hardware only
```

## Layout

| Directory | Kind | Imported via | Flashable? |
|---|---|---|---|
| [`apps/`](apps/) | Applications | — | Yes, upload to the ESP32-S3 |
| [`boards/`](boards/) | Board data headers (pins, panel, reserved GPIOs) | `build_flags = -I ../../boards/<name>` | No |
| [`services/`](services/) | Service libraries | `lib_extra_dirs` | No |
| [`device_drivers/`](device_drivers/) | Hardware driver libraries | `lib_extra_dirs` | No |

Only an app becomes a program on the chip. Services and drivers are compiled into
an app at build time. You cannot flash a driver on its own.

`boards/` holds one folder per board name, each with a pure-data `board.h`
(pins and facts only, no code) and a short README. An app's PlatformIO
environment selects one with `-I ../../boards/<name>`; source files include
`<board.h>` and never name a board. Board-specific adapters stay in the app.
For a step-by-step guide to adding a board, see
[`BoardSupportConfiguration.md`](BoardSupportConfiguration.md).

Apps compose services; services compose drivers. From an app directory under
`firmware/apps/<App>`, declare the libraries it uses:

```ini
lib_extra_dirs =
    ../../services          # firmware/services/
    ../../device_drivers    # firmware/device_drivers/
```

Each app's README lists the services and drivers it composes;
[`apps/README.md`](apps/README.md) walks through the first flash of one app.

## Build, flash and test

Every app is a standalone PlatformIO project, and every firmware check is "does
it compile". There is no C++ unit-test framework that runs on your laptop.

Install PlatformIO once:

```bash
brew install platformio
```

Success: `pio --version` prints `6.2.0` or newer.

Then `cd` into the app and run `pio run`; add `--target upload` to flash it, and
`--target monitor` to open the serial console. Each app's README repeats these
steps.

Host integration tests that talk to a real board live in
[`test/host`](../test/host/README.md) for BLE and in
[`apps/ApiHTTP/test`](apps/ApiHTTP/test/README.md) for HTTP.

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

Those five modules live in `apps/ApiBLE/src`. The one library it takes from
`services/` is `CameraSettings`, which it shares with ApiHTTP so both expose
the same camera keys and defaults. Its wire protocol is defined in
[`apps/ApiBLE/PROTOCOL.md`](apps/ApiBLE/PROTOCOL.md).

## The ApiHTTP app

[`apps/ApiHTTP`](apps/ApiHTTP/) is the Wi-Fi sibling: the same camera over HTTP
instead of BLE. It joins a network through a captive portal, serves JPEG stills,
persists camera settings, and keeps a permanent `<id>-Setup` network so it stays
reachable when its address changes.

ApiHTTP keeps its own documentation in its own folder, and it links the same
`services/CameraSettings` library as ApiBLE — that shared schema is what makes
`{"quality":20}` here and `quality=20` over Bluetooth mean the same thing:
[`README.md`](apps/ApiHTTP/README.md) to build and use it,
[`API.md`](apps/ApiHTTP/API.md) for the wire contract, and
[`DESIGN.md`](apps/ApiHTTP/DESIGN.md) for the internals.

## Where to read more

| Document | What is inside |
|---|---|
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | How the layers fit together and how ApiBLE is designed internally |
| [`apps/README.md`](apps/README.md) | Flash ApiHTTP from zero: a guided walkthrough |
| [`boards/esp32-s3-cam/README.md`](boards/esp32-s3-cam/README.md) | ESP32-S3-CAM pin map and board data header |
| [`BoardSupportConfiguration.md`](BoardSupportConfiguration.md) | Plain-English guide to adding a board |
| [`services/README.md`](services/README.md) | Reusable service libraries |
| [`device_drivers/README.md`](device_drivers/README.md) | Hardware driver libraries |
| [`device_drivers/HARDWARE.md`](device_drivers/HARDWARE.md) | Pin map, wiring, power, audio troubleshooting |
| [`apps/ApiBLE/PROTOCOL.md`](apps/ApiBLE/PROTOCOL.md) | The BLE wire protocol |
| [`apps/ApiHTTP/README.md`](apps/ApiHTTP/README.md) | The Wi-Fi camera app: build, flash, set up, use |
| [`apps/ApiHTTP/API.md`](apps/ApiHTTP/API.md) | The HTTP API contract |
| [`apps/ApiHTTP/DESIGN.md`](apps/ApiHTTP/DESIGN.md) | The ApiHTTP internals |
| [`apps/ApiHTTP/test/README.md`](apps/ApiHTTP/test/README.md) | The HTTP hardware test scripts |
| [`../README.md`](../README.md) | Project overview |
