# Agent conventions

Repository conventions for build, test and code changes.

The code is the source of truth. If a document disagrees with a constant, a clamp,
a `platformio.ini` setting or a UUID in the source, the document is wrong.

## Layout

- `firmware/device_drivers/`: reusable C++ hardware drivers, one per device
- `firmware/services/`: reusable C++ protocol libraries (BLE, HTTP, dashboards)
- `firmware/apps/`: flashable PlatformIO applications
- `python-libs/`: host-side Python BLE client
- `test/host/`: hardware integration tests
- `camera_agent/`: LLM camera and GPIO agent

## Build

Install PlatformIO once:

```bash
uv tool install platformio==6.1.19
```

Compile every affected app. A driver or service change reaches several apps, so
build all of the ones that use it:

```bash
cd firmware/apps/ApiBLE && pio run
cd ../MicrophoneDemo && pio run
cd ../SpeakerDemo && pio run
```

Flash, then open the serial console:

```bash
pio run --target upload --target monitor
```

The serial baud rate is in the app's `platformio.ini`.

## Tests

Python host library unit tests (no hardware needed):

```bash
cd python-libs
uv run python -m unittest discover -s tests -v
```

Camera agent unit tests (no hardware needed):

```bash
cd camera_agent
uv run python -m unittest discover -s tests -v
```

Hardware integration tests (board flashed, powered and in range):

```bash
cd test/host
uv sync
uv run python test_api_ble.py --snapshot
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
```

Firmware has no host-side unit-test framework. Compiling every affected app **is**
the firmware test.

## Code style

- Match the existing C++ style: driver classes end in `Controller`, documentation
  goes in the header, no dynamic allocation in hot paths unless documented.
- Use `StorageController` for NVS persistence; do not call the raw `nvs_*` API.
- Python targets 3.10+. Keep `ApiBleClient` async, and never block the event
  loop: use `await asyncio.sleep()`, not `time.sleep()`.
- Do not commit secrets, `.env` files, WAV captures, or `.pio`/`.venv` output.

## Hardware reservations

The pin map, wiring and reserved pins are in
`firmware/device_drivers/HARDWARE.md`. Read it before changing any pin.

Reserved pins come from the driver header constants, not from the app:
`MicrophoneController::DEFAULT_BCLK_PIN` (14), `DEFAULT_WS_PIN` (41),
`DEFAULT_DATA_PIN` (42), and `SpeakerController::DEFAULT_BCLK_PIN` (47),
`DEFAULT_LRC_PIN` (48), `DEFAULT_DATA_PIN` (1). `main.cpp` reserves them at boot.
To move a pin, change the driver constant first, then `HARDWARE.md`.

GPIO 40 is the only remaining pin for GPIO commands, and only when the TF card is
unused.

## Documentation

One topic, one canonical file. Everything else links to it.

- New or changed BLE characteristic: `firmware/apps/ApiBLE/PROTOCOL.md`
- Pin or wiring change: `firmware/device_drivers/HARDWARE.md`
- Architecture change: `firmware/ARCHITECTURE.md`
- New driver, service or app: that component's `README.md`
- New component at all: add it to `README.md`, `firmware/README.md` and
  `firmware/apps/README.md`

Do not copy protocol tables or pin tables into a second file.

### Record where each value comes from

The code decides. When a document and the code disagree, fix the document. If the
code is internally inconsistent, do not invent a value and do not document the
inconsistency as intended behaviour: report it and leave the code alone.

That rule governs documentation work. When you are asked to fix a bug, fix the
code.

When you state a default or a limit, name its source so drift is visible:

```
Default volume is 70 (`SpeakerBleModule::DEFAULT_VOLUME`).
chunk_size is clamped to 20-510; 0 means auto (`CameraBleModule.cpp`).
```

Never write a bare number with no source. Never copy a value from one README to
another; grep the source instead.

Precedence, highest first:

1. Header constants (`static const` / `constexpr` in `*.h`)
2. Runtime clamps and validation in `*.cpp`
3. Device config (`platformio.ini`)
4. JSON schema strings served over BLE (`ca05`, `aa05`, `ab05`, `ac03`, `cf03`)
5. Host client defaults (`python-libs/embedded_system_services/api_ble/`)
6. `README.md` and `ARCHITECTURE.md`

Note that Config (`cf00`) has no fixed key list. `ConfigBleModule` registers the
keys it finds in NVS at boot, so never document a config schema as a constant.

### Write for beginners

Assume the reader has never used an ESP32 or Bluetooth.

- Define every term and acronym the first time it appears in a document, inline:
  "GPIO (a general-purpose pin that can read a sensor or drive a motor)".
- Second person, active voice, present tense. One idea per sentence, under about
  25 words.
- Numbered, copy-pasteable steps, each with one line saying what success looks
  like.
- Put the "why" right after the "what".
- Never write simply, just, obviously, or of course.
- Use tables for reference data; use prose for procedures and reasoning.
- Name the symptom when warning about a common trap.
- Keep a short "New to this?" glossary at the bottom of `HARDWARE.md` and
  `PROTOCOL.md`. Do not add a separate glossary file.
