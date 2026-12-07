# Agent conventions

Repository conventions for build, test, and code changes.

## Layout

- `firmware/device_drivers/` — reusable C++ hardware drivers
- `firmware/services/` — reusable C++ protocol/service libraries
- `firmware/apps/` — flashable PlatformIO applications
- `python-libs/` — host-side Python BLE client
- `test/host/` — hardware integration tests
- `camera_agent/` — LLM camera/GPIO agent
- `docs/` — cross-cutting guides

## Build

Install PlatformIO once:

```bash
uv tool install platformio==6.1.19
```

Build the main app and audio demos:

```bash
cd firmware/apps/ApiBLE && pio run
cd ../MicrophoneDemo && pio run
cd ../SpeakerDemo && pio run
```

Flash and monitor:

```bash
pio run --target upload --target monitor
```

## Tests

Python host library unit tests:

```bash
cd python-libs
uv run python -m unittest discover -s tests -v
```

Camera agent unit tests:

```bash
cd camera_agent
uv run python -m unittest discover -s tests -v
```

Hardware integration tests:

```bash
cd test/host
uv sync
uv run python test_api_ble.py --snapshot
uv run python test_api_ble.py --record-ms 3000 --record mic.wav
uv run python test_api_ble.py --speaker-volume 100 --play-wav mic.wav
```

Firmware has no host-side unit-test framework; compile every affected app.

## Code style

- Match the existing C++ style: driver classes end in `Controller`, docs in the
  header, no dynamic allocation in hot paths unless documented.
- Use `StorageController` for NVS persistence.
- Keep BLE protocol changes documented in `firmware/ARCHITECTURE.md`,
  `test/host/README.md`, and `python-libs/README.md`.
- Python targets 3.10+; keep `ApiBleClient` async and do not block the loop.
- Do not commit secrets, `.env` files, WAV captures, or `.pio`/`.venv` output.

## Hardware reservations

- Microphone: GPIO 14, 41, 42 (`I2S_NUM_0`)
- Speaker: GPIO 1, 47, 48 (`I2S_NUM_1`)
- Remaining HC00 pin: GPIO 40 only when the TF card is unused
- See `docs/hardware.md` before changing pin assignments.

## Documentation

When adding a driver, service, app, or BLE characteristic, update:

- the component README,
- `firmware/ARCHITECTURE.md` when the architecture changes,
- `README.md` / `firmware/README.md` / `firmware/apps/README.md` indexes,
- host protocol docs,
- `docs/hardware.md` for wiring or pin changes.
