# Robotics

Robotics and Embedded Systems — firmware drivers, services, apps, and host-side tools for the Espressif ESP32-S3 platform.

## What is this?

A complete embedded-to-cloud stack for ESP32-S3 projects:

- **Firmware** (C++) — hardware drivers, reusable services, flashable apps
- **Python Libraries** — host-side BLE/Serial clients that talk to the firmware
- **Tests** — host-side integration tests against real hardware
- **AI Agent** — natural language control via LLM + BLE

## Repository Structure

```
Robotics/
├── README.md
├── AGENTS.md                  ← Agent-focused conventions and build notes
├── firmware/                  ← Firmware libraries and flashable apps
│   ├── device_drivers/        ← Hardware abstraction libraries
│   │   ├── CameraController/    → OV2640 camera, DMA, JPEG encoding
│   │   ├── MicrophoneController/ → INMP441 I2S microphone, 16-bit PCM
│   │   ├── SpeakerController/  → MAX98357A I2S amplifier, 16-bit stereo PCM
│   │   ├── StorageController/  → NVS flash persistence
│   │   ├── LedRGBController/   → NeoPixel LED control
│   │   ├── DisplayController/  → OLED display (U8g2)
│   │   ├── AdcController/      → ADC pin modes and calibrated reads
│   │   ├── RelayController/    → Relay / solenoid control
│   │   └── ...
│   ├── services/              ← Reusable service libraries (linked into apps)
│   │   ├── CameraWebServer/   → WiFi HTTP camera server
│   │   └── ...
│   └── apps/                  ← Flashable firmware images
│       ├── ApiBLE/            → Unified BLE app: HardwareControl + Camera + Microphone + Speaker + Config
│       ├── MicrophoneDemo/    → INMP441 I2S microphone level monitor
│       ├── SpeakerDemo/       → MAX98357A I2S amplifier tone test
│       └── ...
│
├── docs/
│   └── hardware.md            → Pin map, wiring, power, audio troubleshooting
│
├── python-libs/               ← Host-side Python library
│   └── embedded_system_services/
│       └── api_ble/           → ApiBleClient (BLE, unified HardwareControl + Camera + Microphone + Speaker + Config)
│
├── test/
│   └── host/                  ← Integration tests
│       └── test_api_ble.py    → Unified ApiBLE tests
│
└── camera_agent/              ← AI agent (natural language control)
    ├── src/camera_agent/
    │   ├── main.py            → CLI entry point
    │   ├── agent_factory.py   → ManagedAgent with camera + GPIO tools
    │   ├── ble.py             → Persistent BleSession (lazy connect + reconnect)
    │   ├── tools/             → Agent tools (capture, describe, GPIO)
    │   │   ├── _debug.py      → Shared logging decorator
    │   │   ├── capture.py     → BLE camera capture tool
    │   │   ├── describe.py    → Vision model description tool
    │   │   └── gpio.py        → GPIO pin/device control + timed-set tools
    │   └── vision.py          → Vision agent (Qwen3-VL via ManagedAgent)
    ├── README.md
    └── .env.example
```

## Prerequisites

- **uv** package manager (`brew install uv` on macOS, or use the official uv installer)
- **PlatformIO** installed once as a uv tool
- **Python 3.10+** for host tests
- **Bluetooth enabled** on the host
- Optional: **ffmpeg** for generating test WAV files
- ESP32-S3-CAM hardware and a USB-C data cable

## Quick Start

Each block starts from the repository root. There is no root Python environment.

If another component's virtualenv is active, run `deactivate` first. `uv run` uses the `pyproject.toml` in the folder you enter.

### 1. Clone the repository

```bash
git clone https://github.com/myndfire/Robotics.git
cd Robotics
```

### 2. Install PlatformIO once

```bash
uv tool install platformio==6.1.19
```

### 3. Flash firmware

```bash
# Unified BLE app: HardwareControl + Camera + Microphone + Speaker + Config
cd firmware/apps/ApiBLE
pio run                      # build
pio run --target upload      # flash
```

See [ApiBLE README](firmware/apps/ApiBLE/README.md) and
[hardware guide](docs/hardware.md) for wiring and power details.

### 4. Run host tests

```bash
cd test/host
uv sync

# Camera
uv run python test_api_ble.py --snapshot

# Microphone -> speaker loopback
uv run python test_api_ble.py --set-mic gain=800,sample_rate=16000
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav

# GPIO and config
uv run python test_api_ble.py --gpio-state
uv run python test_api_ble.py --config tenant_id=abc
```

Python-library unit tests:

```bash
cd python-libs
uv run python -m unittest discover -s tests -v
```

### 5. Run the AI camera agent

```bash
cd camera_agent
cp .env.example .env
# Edit .env: set CAMERA_AGENT_DEVICE and the vLLM endpoint/model
uv sync
uv run python -m camera_agent.main
```

## Audio Quick Start

Wire the INMP441 and MAX98357A as shown in [docs/hardware.md](docs/hardware.md),
then generate a known-level test clip:

```bash
cd test/host
ffmpeg -y -f lavfi -i "aevalsrc=0.9*sin(2*PI*1000*t):s=16000:d=3" \
  -ac 1 -c:a pcm_s16le sample_1khz.wav
```

Record and play back through the device:

```bash
uv run python test_api_ble.py --set-mic gain=800,sample_rate=16000
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
```

If the recording is quiet, raise the microphone gain. If speaker playback is
quiet, use 5 V VIN and a 4 Ω / ≥3 W speaker; 3.3 V / 8 Ω is much quieter.

## Tiers

| Tier | Language | Location | Runs on | What it does |
|---|---|---|---|---|
| **Device drivers** | C++ | `firmware/device_drivers/` | Linked into an app image | Hardware abstraction (camera, microphone, speaker, GPIO, LED, storage, display) |
| **Services** | C++ | `firmware/services/` | Linked into an app image | Reusable protocols (BLE, HTTP, Serial, NVS settings) |
| **Apps** | C++ | `firmware/apps/` | ESP32-S3 | Complete flashable applications |
| **Host library** | Python | `python-libs/` | Laptop | BLE/Serial clients for firmware services |
| **Host tests** | Python | `test/host/` | Laptop | Integration tests against real hardware |
| **AI Agent** | Python | `camera_agent/` | Laptop | LLM-powered natural language control |

Only an **app image** runs on the device. Drivers and services are libraries compiled into an app at build time — they are never flashed or run standalone. The default `ApiBLE` app is self-contained: its HardwareControl (HC00), Camera (CA00), Microphone (AA00), Speaker (AB00), and Config (CF00) modules live in `firmware/apps/ApiBLE/src`, and it does not link any library from `firmware/services/`.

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

## Component Relationships

```
camera_agent (Python)
    └─ camera_agent.tools.take_picture / take_pictures
         └─ ApiBleClient
              └─ bleak (BLE GATT)
                   └─ ApiBLE (ESP32 firmware)
                        ├─ CameraBleModule → CameraController → OV2640 sensor
                        ├─ MicrophoneBleModule → MicrophoneController → INMP441
                        ├─ SpeakerBleModule → SpeakerController → MAX98357A
                        ├─ HardwareControlModule → GpioModule → HardwareScheduler → GPIO pins
                        └─ ConfigBleModule → StorageController → NVS
                        
camera_agent (Python)
    └─ camera_agent.tools.describe_picture
         └─ camera_agent.vision.describe_image
              └─ ManagedAgent + Qwen3-VL (vLLM)

camera_agent (Python)
    └─ camera_agent.tools.set_pin_timed / set_device_timed / set_device / configure_pin / set_pin / read_pin
         └─ ApiBleClient (HC00 HardwareControl)
              └─ bleak (BLE GATT)
                   └─ ApiBLE → HardwareControlModule → GpioModule → HardwareScheduler → GPIO pins → motor/relay
              
test/host/test_api_ble.py (Python)
    └─ ApiBleClient
         └─ bleak (BLE GATT)
              └─ ApiBLE (ESP32 firmware)
                   ├─ CameraBleModule → CameraController → OV2640
                   ├─ MicrophoneBleModule → MicrophoneController → INMP441
                   ├─ SpeakerBleModule → SpeakerController → MAX98357A
                   ├─ HardwareControlModule → GpioModule → GPIO pins
                   └─ ConfigBleModule → StorageController → NVS
```

## Hardware

| Board | Flash | PSRAM | Special Features |
|---|---|---|---|
| **ESP32-S3 DevKitC-1** | 8 MB | 8 MB | Built-in NeoPixel (GPIO 48) |
| **nulllaborg ESP32-S3 CAM** | 8 MB | 8 MB | OV2640/OV3660 camera, flash LED (GPIO 3) |
| **DORHEA Mini** | 4 MB | 2 MB | External NeoPixel (GPIO 21), compact |

Audio hardware:

- **INMP441** I2S microphone on GPIO 14/41/42 (`I2S_NUM_0`)
- **MAX98357A** I2S amplifier on GPIO 47/48/1 (`I2S_NUM_1`)
- GPIO **40** is the only remaining HC00 pin, and only when the TF card is unused

See [docs/hardware.md](docs/hardware.md) for wiring, power, and troubleshooting.

## Key Design Decisions

### Why two agents in camera_agent?

The conversational agent decides when to capture/describe and calls tools. A separate vision agent receives the JPEG pixels, so image descriptions never depend on the text model guessing. Both roles default to the multimodal `Qwen3-VL-4B-Instruct-4bit` served by vLLM, but the vision agent can be pointed at a different endpoint or model via `CAMERA_AGENT_VISION_*`.

### Why a persistent BLE session?

The CLI creates one `BleSession` and passes it to every agent run as dependencies. Camera and GPIO tools share one connection, so commands do not rescan or reconnect per call. A lock serializes BLE operations, tool calls run sequentially, and the session reconnects after a drop or closes on exit.

### Why no separate GPIO agent?

GPIO control is deterministic BLE commands plus validation, so the conversational agent calls `set_device`, `set_device_timed`, `set_pin`, `set_pin_timed`, `configure_pin`, and `read_pin` directly. Timed actions are executed by the ESP32 with `esp_timer`; the host schedules and returns. A specialist agent would add an LLM round-trip and another failure point without adding capability. Named devices such as `motor` are mapped to pins in `CAMERA_AGENT_GPIO_DEVICES`.

### Why separate device drivers and services?

Drivers own hardware (single responsibility). Services own protocols (BLE, HTTP, Serial). Apps compose both. This makes drivers reusable across different apps (e.g., `CameraController` used by both `ApiBLE` and `CameraWebServer`).

### Why Python host libraries?

The firmware exposes standard protocols (BLE GATT, HTTP, Serial). Python clients let you test, script, and build agents without writing C++. The `camera_agent` is an example of what's possible.

## External Project Usage

### As firmware dependencies

```ini
; platformio.ini
lib_extra_dirs =
    /path/to/Robotics/firmware/device_drivers
    /path/to/Robotics/firmware/services
```

### As Python library

```bash
pip install -e /path/to/Robotics/python-libs
```

```python
from embedded_system_services import ApiBleClient
```

## More Documentation

| Document | What's inside |
|---|---|
| [`docs/hardware.md`](docs/hardware.md) | Pin map, audio/mic/speaker wiring, power, GPIO reservations, troubleshooting |
| [`camera_agent/README.md`](camera_agent/README.md) | Natural language camera agent: architecture, setup, usage, testing, troubleshooting |
| [`test/host/README.md`](test/host/README.md) | Integration tests for all firmware services: BLE camera, microphone, speaker, GPIO, serial config |
| [`firmware/ARCHITECTURE.md`](firmware/ARCHITECTURE.md) | Firmware platform architecture and ApiBLE design (BLE, camera, microphone, speaker, GPIO, config) |
| [`firmware/apps/ApiBLE/README.md`](firmware/apps/ApiBLE/README.md) | Unified BLE app: setup, wiring, tests, Python usage, troubleshooting |
| [`firmware/apps/MicrophoneDemo/README.md`](firmware/apps/MicrophoneDemo/README.md) | INMP441 demo: wiring, build, expected serial output |
| [`firmware/apps/SpeakerDemo/README.md`](firmware/apps/SpeakerDemo/README.md) | MAX98357A demo: wiring, power, build, expected tones |
| [`firmware/apps/README.md`](firmware/apps/README.md) | All flashable firmware apps |
| [`firmware/services/README.md`](firmware/services/README.md) | Reusable firmware services |
| [`firmware/device_drivers/MicrophoneController/README.md`](firmware/device_drivers/MicrophoneController/README.md) | INMP441 driver API, wiring, code usage, troubleshooting |
| [`firmware/device_drivers/SpeakerController/README.md`](firmware/device_drivers/SpeakerController/README.md) | MAX98357A driver API, wiring, code usage, troubleshooting |
| [`python-libs/README.md`](python-libs/README.md) | Host Python client: install, async usage, API reference, tests |
| [`AGENTS.md`](AGENTS.md) | Agent conventions: build steps, test procedures, code style |

## License

Apache 2.0
