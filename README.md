# Robotics

Firmware, host libraries and AI tooling for the Espressif **ESP32-S3**
microcontroller. One repository, from the C++ that runs on the chip to the Python
that talks to it over Bluetooth.

## What is this?

A complete stack for small robotics and sensor projects:

- **Firmware (C++)**: hardware drivers, reusable services, and flashable apps.
- **Python libraries**: BLE and HTTP clients that let a laptop talk to the
  firmware.
- **Tests**: scripts that drive real hardware over Bluetooth or Wi-Fi.
- **AI agent**: natural-language control, using an LLM that calls the BLE client
  as a tool.

The flow is: you speak English, the agent calls Python, Python speaks Bluetooth,
the firmware moves a pin or takes a photo.

## Repository structure

```
Robotics/
├── README.md
├── firmware/
│   ├── device_drivers/        ← one folder per piece of hardware
│   │   ├── CameraController/    OV2640 camera
│   │   ├── MicrophoneController/ INMP441 I2S microphone
│   │   ├── SpeakerController/   MAX98357A I2S amplifier
│   │   ├── StorageController/   NVS settings storage
│   │   ├── DisplayController/   OLED display
│   │   ├── LedRGBController/    NeoPixel LEDs
│   │   ├── AdcController/       analog inputs
│   │   ├── RelayController/     relays and solenoids
│   │   ├── MoistureSensorController/ soil moisture sensor
│   │   └── HARDWARE.md          pin map, wiring, power
│   ├── services/              ← reusable libraries (sensors, control, dashboard)
│   └── apps/                  ← flashable programs
│       ├── ApiBLE/              the main app: BLE camera + mic + speaker + GPIO
│       ├── ApiHTTP/             Wi-Fi camera over HTTP: stills, settings, setup AP
│       ├── MicrophoneDemo/      microphone level monitor
│       ├── SpeakerDemo/         amplifier tone test
│       └── ...
├── python-libs/               ← host-side Python clients (ApiBleClient, ApiHttpClient)
├── test/host/                 ← hardware integration tests
└── Agents/
    ├── Observability/         ← host-side per-agent OpenTelemetry tracing
    ├── camera_agent/          ← LLM agent with camera and GPIO tools
    ├── relay_agent/           ← LLM agent with relay-only tools
    └── vision_orchestrator_agent/ ← thin orchestrator delegating to both agents
```

## Prerequisites

- **uv**: the Python package and tool manager the host tests use (`brew install uv` on macOS)
- **PlatformIO**: the firmware build tool (`brew install platformio`, step 1 below)
- **Python 3.14+** for the host tests
- **Bluetooth** enabled on the laptop
- **Wi-Fi** on the laptop, for the ApiHTTP camera
- An **ESP32-S3 board** and a **USB-C data cable** (not a charge-only cable)
- Optional: **ffmpeg**, for generating test WAV files

## Quick start

Each block starts from the repository root. There is no Python environment at the
root: every component has its own `pyproject.toml`, and `uv run` picks up the one
in the folder you are in. If another virtualenv is active, run `deactivate` first.

**1. Clone and install the build tool**

```bash
git clone https://github.com/myndfire/Robotics.git
cd Robotics
brew install platformio
```

Success: `pio --version` prints `6.2.0` or newer.

**2. Flash the main app**

```bash
cd firmware/apps/ApiBLE
pio run --target upload
```

The board then advertises as **"ApiBLE"**.

**3. Talk to it from the laptop**

```bash
cd test/host
uv sync
uv run python test_api_ble.py --snapshot
```

You should get a JPEG. For the audio loopback, GPIO and config commands, and for
the full flag list, see [`test/host/README.md`](test/host/README.md).

**4. Run the AI camera agent** (optional)

```bash
cd Agents/camera_agent
cp .env.example .env      # then set the device name and your model endpoint
uv sync
uv run python -m camera_agent.main
```

## Tiers

| Tier | Language | Location | Runs on | What it does |
|---|---|---|---|---|
| **Device drivers** | C++ | `firmware/device_drivers/` | Linked into an app | Hardware abstraction: camera, mic, speaker, GPIO, LED, storage, display |
| **Services** | C++ | `firmware/services/` | Linked into an app | Reusable libraries: sensor monitoring, timed control, dashboards |
| **Apps** | C++ | `firmware/apps/` | ESP32-S3 | Complete flashable programs |
| **Host library** | Python | `python-libs/` | Laptop | BLE and HTTP clients for the firmware |
| **Host tests** | Python | `test/host/` | Laptop | Integration tests against real hardware |
| **Observability** | Python | `Agents/Observability/` | Laptop | Host-side OpenTelemetry tracing helpers for the agents |
| **AI agent** | Python | `Agents/camera_agent/` | Laptop | LLM camera and GPIO control in natural language |
| **AI agent** | Python | `Agents/relay_agent/` | Laptop | LLM relay control in natural language |
| **AI agent** | Python | `Agents/vision_orchestrator_agent/` | Laptop | Thin orchestrator delegating camera and relay tasks to the two specialist agents |

Only an **app** becomes a program on the chip. Drivers and services are libraries
compiled into an app at build time; you never flash them on their own.

`ApiBLE` is self-contained: its HardwareControl, Camera, Microphone, Speaker and
Config modules live in `firmware/apps/ApiBLE/src`, and it links nothing from
`firmware/services/`. It is the reference for how the pieces fit together.
`ApiHTTP` follows the same pattern for the Wi-Fi camera, with all of its
documentation inside its own folder. It keeps a permanent setup network and
reports its address over HTTP, so a camera installed at a site you do not
control needs no remembered address.

## Hardware

Three boards are supported; see
[`HARDWARE.md`](firmware/device_drivers/HARDWARE.md) for the full pin map, wiring
and power notes.

| Board | Flash | PSRAM | Notes |
|---|---:|---:|---|
| ESP32-S3 DevKitC-1 | 8 MB | 8 MB | NeoPixel on GPIO 48 |
| nulllaborg ESP32-S3-CAM | 8 MB | 8 MB | OV2640/OV3660 camera |
| DORHEA Mini | 4 MB | 2 MB | Compact, external NeoPixel |

Audio parts: **INMP441** microphone on GPIO 14/41/42 and **MAX98357A** amplifier on
GPIO 1/47/48. GPIO **40** is the only pin left for GPIO commands, and only when the
TF card is unused.

## Documentation

| Document | What is inside |
|---|---|
| [`firmware/ARCHITECTURE.md`](firmware/ARCHITECTURE.md) | How the firmware layers fit together, and how ApiBLE works internally |
| [`firmware/device_drivers/HARDWARE.md`](firmware/device_drivers/HARDWARE.md) | Pin map, wiring, power, reserved pins, audio troubleshooting |
| [`firmware/apps/ApiBLE/PROTOCOL.md`](firmware/apps/ApiBLE/PROTOCOL.md) | The BLE wire protocol, in full |
| [`firmware/apps/ApiBLE/README.md`](firmware/apps/ApiBLE/README.md) | Building, flashing and testing the main app |
| [`firmware/apps/ApiHTTP/README.md`](firmware/apps/ApiHTTP/README.md) | The Wi-Fi camera: build, flash, Wi-Fi setup, finding it again, endpoints |
| [`firmware/apps/ApiHTTP/API.md`](firmware/apps/ApiHTTP/API.md) | The HTTP API contract, reaching the camera, settings and error codes |
| [`firmware/apps/ApiHTTP/DESIGN.md`](firmware/apps/ApiHTTP/DESIGN.md) | How the ApiHTTP firmware is built internally |
| [`firmware/apps/ApiHTTP/test/README.md`](firmware/apps/ApiHTTP/test/README.md) | The HTTP hardware test scripts and their options |
| [`firmware/apps/README.md`](firmware/apps/README.md) | Flash ApiHTTP from zero: a guided walkthrough |
| [`firmware/services/README.md`](firmware/services/README.md) | Reusable service libraries |
| [`firmware/device_drivers/README.md`](firmware/device_drivers/README.md) | Hardware driver libraries |
| [`python-libs/README.md`](python-libs/README.md) | The Python clients: install, async usage, API reference |
| [`test/host/README.md`](test/host/README.md) | Integration tests for the BLE apps |
| [`Agents/Observability/README.md`](Agents/Observability/README.md) | Host-side per-agent OpenTelemetry tracing: configuration, lifecycle, tests |
| [`Agents/camera_agent/README.md`](Agents/camera_agent/README.md) | The camera AI agent: setup, tools, troubleshooting |
| [`Agents/relay_agent/README.md`](Agents/relay_agent/README.md) | The relay AI agent: setup, tools, troubleshooting |
| [`Agents/vision_orchestrator_agent/README.md`](Agents/vision_orchestrator_agent/README.md) | The vision orchestrator: delegation, board topology, setup |

## Using this repository elsewhere

As firmware libraries, point PlatformIO at the driver folder:

```ini
lib_extra_dirs = /path/to/Robotics/firmware/device_drivers
```

As a Python library:

```bash
pip install -e /path/to/Robotics/python-libs
```

```python
from embedded_system_services import ApiBleClient
```

## License

Apache 2.0
