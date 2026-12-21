# ApiBLE transport (optional)

How the camera agent talks to an ESP32-S3 running the **ApiBLE** firmware over
Bluetooth.

> **Status: not the default.** The agent runs against ApiHTTP unless you set
> `CAMERA_AGENT_TRANSPORT=ble`. The BLE tools are kept in the package so a
> future MCP server can expose both transports and let the model choose. Until
> then, this path is documented for completeness and for anyone still running
> the BLE firmware.

The default, Wi-Fi path is in [`README.ApiHTTP.md`](README.ApiHTTP.md). The
agent overview is in [`README.md`](README.md).

## What you need

- ESP32-S3 CAM board flashed with ApiBLE
- Bluetooth enabled on the computer
- Ollama running locally with `qwen3.5:9b-mlx` and `gemma4:e4b-mlx`
- Python 3.14+ and `uv`

## Flash and verify

Run from the repository root:

```bash
cd firmware/apps/ApiBLE
pio run --target upload --target monitor
```

The upload ends with a reset, so the monitor sees the boot. You should see:

```text
Advertising as ApiBLE
```

The device name must match `CAMERA_AGENT_DEVICE` (default `ApiBLE`).

If the log is blank, the monitor attached after boot. Rerun the same command
(it reflashes), or keep the monitor open and press the board's RST button.
ApiBLE has no `tools/monitor.py`; ApiHTTP's helper only works for that app's
port usage.

## Configure

```bash
cd Agents/camera_agent
cp .env.example .env
```

```bash
CAMERA_AGENT_TRANSPORT=ble
CAMERA_AGENT_DEVICE=ApiBLE

CAMERA_AGENT_PROVIDER=ollama
CAMERA_AGENT_MODEL=qwen3.5:9b-mlx
CAMERA_AGENT_BASE_URL=http://localhost:11434/v1
CAMERA_AGENT_API_KEY=ollama
CAMERA_AGENT_VISION_MODEL=gemma4:e4b-mlx
```

Optional throughput knobs, applied on every capture and persisted in the
firmware's NVS:

| Variable | Default | Effect |
|---|---|---|
| `CAMERA_AGENT_BLE_MTU` | `517` | Local ATT MTU cap; higher sends larger chunks |
| `CAMERA_AGENT_CHUNK_DELAY_MS` | `2` | Delay between notify chunks; lower is faster |

## Run

```bash
uv run python -m camera_agent.main
```

The banner confirms `Transport: BLE (ApiBLE)`. The agent connects lazily on the
first hardware command; scanning and connecting appear in debug output.

## Session

`BleSession` (in `src/camera_agent/ble.py`) holds one `ApiBleClient` for the
whole process:

- the first hardware call connects; later calls reuse the connection
- an `asyncio.Lock` serialises operations, because Pydantic AI can schedule
  tool calls concurrently and the notification state is shared
- an exception drops the connection, so the next call reconnects cleanly
- `close()` disconnects when the CLI exits

## Tools

| Tool | Endpoint | Notes |
|---|---|---|
| `take_picture` | CA01 `snapshot`, CA03 frame | Applies exposure/quality and BLE throughput settings, saves the JPEG |
| `take_pictures` | CA01 `snapshot` repeatedly | Saves `<prefix>1.jpg`, `<prefix>2.jpg`, … |
| `take_picture_with_flash` | CA01 `flash_snapshot` | Firmware owns the LED/exposure sequence |
| `describe_picture` | none | Reads the file, calls the vision model |
| `configure_pin` | AC01 `gpio.set_mode` | `out`, `in`, `ain` |
| `set_pin` | AC01 `gpio.set` | Also configures the pin as an output |
| `read_pin` | AC01 `gpio.get` | Input pin must be configured |
| `set_pin_timed` | AC01 `gpio.set_timed` | Device owns the timer |
| `set_device` / `set_device_timed` | AC01 | Named devices from `CAMERA_AGENT_GPIO_DEVICES` |

Protocol details: [`firmware/apps/ApiBLE/PROTOCOL.md`](../../firmware/apps/ApiBLE/PROTOCOL.md).
The camera service is CA00, the GPIO/HC00 service is AC00.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `Device 'ApiBLE' not found` | Board not powered or not advertising; check USB, press RST, reflash |
| Flash capture times out | Firmware predates `flash_snapshot`; reflash the current ApiBLE firmware |
| Board connects but no image arrives | Missing CCCD/notification setup on CA03; verify the firmware's BLE descriptors |
| `BLE MTU too small for command` | Negotiated MTU too small; reconnect so a larger MTU is negotiated |
| `HardwareControl service unavailable` | Firmware does not expose AC00; reflash `firmware/apps/ApiBLE` |
| `Firmware does not support 'gpio.set_timed'` | Old ApiBLE firmware; reflash |
| `invalid_json` / `unknown_op` | Host and firmware protocols disagree; reflash both |
| BLE scans/connects on every command | Old per-call session code; restart with the current agent |
| Timed final state never observed | The tool returns after the device accepts the timer; events are not surfaced to the chat |
| Other commands wait during a series | The shared BLE lock is held for the whole series; expected |

## Hardware tests

The BLE firmware has integration tests that need a real board:

```bash
cd test/host
uv run python test_api_ble.py --snapshot
```

See [`test/host/README.md`](../../test/host/README.md).
