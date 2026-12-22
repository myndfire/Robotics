# Camera Agent

A managed AI agent that controls an ESP32-S3 camera, GPIO pins, and the board's
OLED display using natural language. It talks to the **ApiHTTP** firmware over Wi-Fi, uses a local text
model for tool calling, and a local vision model for image understanding. The
defaults are local Ollama models: `qwen3.5:9b-mlx` for text and
`gemma4:e4b-mlx` for images.

The agent is HTTP-first. A Bluetooth (ApiBLE) path still exists in the package
and can be selected with an environment variable, but it is not the default and
is documented separately: [`README.ApiBLE.md`](README.ApiBLE.md).

## Architecture

### Model design

```
User: "take a picture and describe it"
   │
   ▼
┌─────────────────────────────────────────────────┐
│  Main Agent (CAMERA_AGENT_MODEL)                │
│  Default: qwen3.5:9b-mlx via local Ollama       │
│  • Conversational reasoning                     │
│  • Tool calling (capture, vision, GPIO tools)   │
│  • Answers user questions                       │
└──────────────────┬──────────────────────────────┘
                   │
       ┌───────────┴───────────┐
       │                       │
       ▼                       ▼
┌─────────────────────────┐    ┌─────────────────┐
│ take_picture_http       │    │ describe_picture│
│ take_pictures_http      │    │  (Vision tool)  │
│ take_picture_with_flash │    │                 │
└───────────┬─────────────┘    └────────┬────────┘
            │                           │
            ▼                           ▼
        ApiHTTP                  gemma4:e4b-mlx
      (Wi-Fi device)              (Vision model)
            │                           │
            ▼                           ▼
        snapshot.jpg               Description
        (4-6KB JPEG)          (Text from gemma4:e4b-mlx)
```

The two roles are separate `ManagedAgent` instances, so either model can be
changed without touching the other. The vision model receives the actual JPEG
bytes; the text model only ever sees the description text.

### How a request flows

1. The agent calls a capture tool with `RunContext[HttpDevice]`.
2. The tool sends `POST /camera/settings` to apply exposure/quality, then
   `GET /camera/capture` (or `?flash=1`).
3. The bytes are written to disk and the tool returns a short confirmation.
4. For "describe", the text model calls `describe_picture`, which base64-encodes
   the JPEG and asks the vision model.
5. The text model answers using only the description it received.

`HttpDevice` holds one `ApiHttpClient` and an `asyncio.Lock`. The firmware serves
one request at a time, so the lock keeps a capture and a GPIO write from
overlapping.

### GPIO

GPIO tools speak the HC00 command vocabulary over `POST /gpio/command`, the same
commands the firmware's BLE service uses. ApiHTTP reserves every camera pin, so
a tool that targets one receives `pin_reserved` instead of disturbing the image.

### Display

Over HTTP the agent can write any of the four OLED lines (0-3) through
`POST /display/command`:

- `set_display_line_http(line, text, font="medium")`
- `clear_display_line_http(line)`

There is no line ownership. Lines 0 and 1 are also used by the firmware for
the Wi-Fi station IP and setup AP address and may be overwritten when those
addresses change; lines 2 and 3 are free for custom text. ApiBLE has no OLED,
so the BLE transport exposes no display tools.

## Prerequisites

| Component | Requirement |
|---|---|
| **Hardware** | ESP32-S3 CAM board with an OV2640/OV3660 camera |
| **Firmware** | ApiHTTP, reachable at `CAMERA_AGENT_HTTP_HOST` on the same Wi-Fi |
| **Host OS** | macOS, Linux, or Windows; no Bluetooth needed |
| **Python** | 3.14+ with [uv](https://docs.astral.sh/uv/) |
| **LLM** | Local [Ollama](https://ollama.com/) with `qwen3.5:9b-mlx` (text) and `gemma4:e4b-mlx` (vision), or any OpenAI-compatible server |

For the optional Bluetooth path, see [`README.ApiBLE.md`](README.ApiBLE.md).

## Setup

### 1. Flash the ApiHTTP firmware

Run from the repository root:

```bash
cd firmware/apps/ApiHTTP
pio run --target upload --target monitor
```

This flashes and opens the serial log in one step. The upload ends with a
reset, so the log shows the boot. You should see:

```text
ApiHTTP booting as CAM-4015F0
Wi-Fi connected: 192.168.1.140
ApiHTTP ready
Camera ready
```

Note the address after `Wi-Fi connected:`; it becomes
`CAMERA_AGENT_HTTP_HOST`.

If the log is blank, the monitor attached after boot: see
[If the serial log is blank](README.ApiHTTP.md#if-the-serial-log-is-blank).
Full board setup, including the first-boot Wi-Fi portal, is in
[`firmware/apps/ApiHTTP/README.md`](../../firmware/apps/ApiHTTP/README.md).

### 2. Serve the models with Ollama

```bash
ollama pull qwen3.5:9b-mlx
ollama pull gemma4:e4b-mlx
ollama serve
```

Verify: `curl http://localhost:11434/v1/models`.

`ollama show qwen3.5:9b-mlx` must list `tools`; `ollama show gemma4:e4b-mlx`
must list `vision`.

### 3. Configure the environment

```bash
cd Agents/camera_agent
cp .env.example .env
```

Edit `.env`:

```bash
CAMERA_AGENT_TRANSPORT=http
CAMERA_AGENT_HTTP_HOST=192.168.1.140      # the address printed at boot

CAMERA_AGENT_PROVIDER=ollama
CAMERA_AGENT_MODEL=qwen3.5:9b-mlx
CAMERA_AGENT_BASE_URL=http://localhost:11434/v1
CAMERA_AGENT_API_KEY=ollama
CAMERA_AGENT_VISION_MODEL=gemma4:e4b-mlx

CAMERA_AGENT_GPIO_DEVICES={"motor":{"pin":14,"active_high":true}}
CAMERA_AGENT_DEBUG=0

# Host-side tracing: OTLP gRPC, traces only, enabled by default.
# Set CAMERA_AGENT_OTEL_ENABLED=0 to opt out.
# CAMERA_AGENT_OTEL_ENABLED=1
```

### 4. Install dependencies

```bash
uv sync
```

The local packages (`agent-harness`, `agent-observability`, and
`embedded-system-services`) are editable path dependencies; see
`pyproject.toml`.

### 5. Run the agent

```bash
uv run python -m camera_agent.main
```

The banner shows `Transport: HTTP (ApiHTTP at <host>)`. Wi-Fi is checked on the
first camera or GPIO command.

## Usage

```
> take a photo
Photo saved to snapshot.jpg (5619 bytes)

> the picture needs to be brighter
Brightness raised to 2. Photo saved to snapshot.jpg (6120 bytes)

> take a picture and describe it
The image shows an interior space with a patterned carpet...

> take a picture of something moving fast
Photo saved to snapshot.jpg (6120 bytes)

> take 3 pictures with shutter 100, 200, and 300
Photo saved to shutter-100.jpg (3450 bytes)
Photo saved to shutter-200.jpg (3580 bytes)
Photo saved to shutter-300.jpg (3710 bytes)

> turn the motor on
motor turned on (GPIO 14 = 1)

> turn the motor on for 5 seconds then off
motor turned on for 5s; the device will turn it off afterward (GPIO 14).

> set GPIO 14 low for 2 seconds then high
GPIO 14 set to 0 for 2s; the device will set it to 1 afterward.

> what are the camera settings?
size=qvga, quality=20, brightness=0, ..., flash_shutter=800

> keep the flash on while I take three photos
Flash is ON and stays lit until set_flash_http(on=False).

> exit
```

The model picks `take_picture_http`, `take_pictures_http`,
`take_picture_with_flash_http`, `get_camera_settings_http`,
`set_camera_settings_http`, `reset_camera_settings_http`, `set_flash_http`,
`describe_picture`, the `*_http` GPIO tools, and the `*_http` display tools
(`set_display_line_http` / `clear_display_line_http`).
The user-facing behaviour matches the tool names in the prompts; the exact
argument mapping is in [`README.ApiHTTP.md`](README.ApiHTTP.md#tools).

Each `take_picture_http` call is one shutter press and accepts an optional
`settings` object applied before that capture, for example
`settings={"aec": false, "shutter": 200, "gain": 20}`. For a multi-photo
request with different per-photo settings, the agent calls `take_picture_http`
once per photo with a distinct `output_path` and that shot's `settings` object.

## Configuration

| Variable | Default | Description |
|---|---|---|
| `CAMERA_AGENT_TRANSPORT` | `http` | `http` (ApiHTTP over Wi-Fi) or `ble` (ApiBLE, optional) |
| `CAMERA_AGENT_HTTP_HOST` | — | Camera address, e.g. `192.168.1.140`. Required for HTTP |
| `CAMERA_AGENT_HTTP_PORT` | `80` | HTTP port |
| `CAMERA_AGENT_HTTP_TIMEOUT` | `5` | Per-request timeout in seconds |
| `CAMERA_AGENT_CAMERA_ID` | — | Optional `expected_id` check; a different camera raises an error |
| `CAMERA_AGENT_PROVIDER` | `ollama` | Provider name |
| `CAMERA_AGENT_MODEL` | `qwen3.5:9b-mlx` | Text model for conversation and tool calling |
| `CAMERA_AGENT_BASE_URL` | `http://localhost:11434/v1` | OpenAI-compatible endpoint |
| `CAMERA_AGENT_API_KEY` | `ollama` | Any non-empty value; Ollama ignores it |
| `CAMERA_AGENT_THINKING_LEVEL` | `low` | Thinking/reasoning level for the main model (`minimal`/`low`/`medium`/`high`/`xhigh`, `false` to disable) |
| `CAMERA_AGENT_VISION_MODEL` | `gemma4:e4b-mlx` | Vision model for image description |
| `CAMERA_AGENT_VISION_THINKING_LEVEL` | falls back to `CAMERA_AGENT_THINKING_LEVEL` | Optional thinking level override for the vision model |
| `CAMERA_AGENT_VISION_PROVIDER` | falls back to `CAMERA_AGENT_PROVIDER` | Optional provider override for vision |
| `CAMERA_AGENT_VISION_BASE_URL` | falls back to `CAMERA_AGENT_BASE_URL` | Optional endpoint override for vision |
| `CAMERA_AGENT_VISION_API_KEY` | falls back to `CAMERA_AGENT_API_KEY` | Optional key override for vision |
| `CAMERA_AGENT_GPIO_DEVICES` | `{}` | Named devices for `set_device_http`/`set_device_timed_http`, e.g. `{"motor":{"pin":14,"active_high":true}}` |
| `CAMERA_AGENT_AEC` | unset | Optional capture override for auto-exposure (`on`/`off`). When unset, captures keep the stored NVS value |
| `CAMERA_AGENT_SHUTTER` | unset | Optional capture exposure override (lower = less motion blur, darker). When unset, captures keep the stored NVS value |
| `CAMERA_AGENT_GAIN` | unset | Optional capture gain override (higher = brighter, noisier). When unset, captures keep the stored NVS value |
| `CAMERA_AGENT_DEBUG` | `0` | Tool execution logging (1/true/yes) |
| `CAMERA_AGENT_MEMORY_ENABLED` | `0` | Opt-in short-term conversation memory (1/true/yes). See [Conversation memory](#conversation-memory) |
| `CAMERA_AGENT_OTEL_ENABLED` | `0` | Enable host-side OTLP trace export (1/true/yes). See [OpenTelemetry tracing](#opentelemetry-tracing) |
| `CAMERA_AGENT_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint (`http://`, `https://`, or `host:port`) |
| `CAMERA_AGENT_OTEL_SERVICE_NAME` | `camera-agent` | OTel `service.name` resource attribute |
| `CAMERA_AGENT_OTEL_HEADERS` | `{}` | Optional OTLP gRPC headers as a JSON object |
| `CAMERA_AGENT_OTEL_SAMPLE_RATE` | `1.0` | Trace sampling ratio from `0.0` to `1.0` |
| `CAMERA_AGENT_OTEL_INCLUDE_CONTENT` | `0` | Capture prompt, completion, and tool content in spans (1/true/yes). Stored as plain text in the collector |
| `CAMERA_AGENT_DEVICE` | `ApiBLE` | **BLE mode only** — device name to scan for |
| `CAMERA_AGENT_BLE_MTU` | `517` | **BLE mode only** — local ATT MTU cap |
| `CAMERA_AGENT_CHUNK_DELAY_MS` | `2` | **BLE mode only** — notify chunk delay |

## Conversation memory

By default each prompt starts with fresh history. Set
`CAMERA_AGENT_MEMORY_ENABLED=1` to keep short-term memory across prompts in
the same process under the `camera-session` session ID (and
`camera-<conversation_id>` when the runtime is used as an orchestrator
specialist). Memory is in-process only and is lost when the process exits.
Tool calls and results within the current turn are always kept while that
turn runs, regardless of this flag.

## Debug mode

`CAMERA_AGENT_DEBUG=1` prints each tool call and its timing:

```
> take a photo
🔧  [take_picture_http] start  args={'output_path': 'snapshot.jpg'}
🔧  [take_picture_http] end  success=True  duration=0.412s
Photo saved to snapshot.jpg (5619 bytes)
```

Useful for confirming the model calls tools, seeing the arguments it chooses,
and comparing capture latency with vision latency.

## OpenTelemetry tracing

Host-side tracing is enabled by default (set `CAMERA_AGENT_OTEL_ENABLED=0` to
opt out). When enabled, the camera agent exports
PydanticAI agent, model, and tool spans over OTLP gRPC to a collector (traces
only — no log or metric exporters are configured). Prompt and tool content
capture is off by default (`include_content=False`); set
`CAMERA_AGENT_OTEL_INCLUDE_CONTENT=1` to capture prompts, completions, tool
arguments, and tool results (stored as plain text in the collector). Each agent process builds
its own isolated `TracerProvider`; no global provider is registered, and the
provider is flushed and shut down when the CLI exits or a specialist closes.

The `CAMERA_AGENT_OTEL_*` settings are independent from the relay and
orchestrator tracing settings, so you can enable or sample them separately. The
agent is instrumented under the PydanticAI agent name `camera`.

| Variable | Default | Options / accepted values | Validation | Example |
|---|---|---|---|---|
| `CAMERA_AGENT_OTEL_ENABLED` | `1` (on when unset) | `1`, `true`, `yes` (case-insensitive, trimmed) enable; any other value including `0`, `false`, or empty disables. An unset variable is enabled; set `=0` to opt out | When disabled, the other `CAMERA_AGENT_OTEL_*` variables are not parsed, so malformed values cannot fail startup | `CAMERA_AGENT_OTEL_ENABLED=0` (opt out) |
| `CAMERA_AGENT_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint as `http://host:port`, `https://host:port`, or bare `host:port` (assumes `http://`). Host and explicit port are required; paths, queries, and fragments are rejected. `http://` uses plaintext gRPC; `https://` uses TLS. Surrounding whitespace and a trailing `/` are normalized away | Enabled only. An unsupported scheme, missing host/port, invalid port, or path/query/fragment fails startup with `ValueError` naming the variable. Empty/unset falls back to the default | `CAMERA_AGENT_OTEL_ENDPOINT=localhost:4317` or `CAMERA_AGENT_OTEL_ENDPOINT=https://collector.example.com:4317` |
| `CAMERA_AGENT_OTEL_SERVICE_NAME` | `camera-agent` | Non-empty string (trimmed) used as the OTel resource `service.name` | Enabled only. Empty/whitespace/unset falls back to `camera-agent`; no value is rejected beyond that fallback | `CAMERA_AGENT_OTEL_SERVICE_NAME=camera-agent-dev` |
| `CAMERA_AGENT_OTEL_HEADERS` | `{}` (no headers) | Single-line JSON object mapping header names to values, e.g. authentication metadata. Keys and values are converted to strings | Enabled only. Invalid JSON or a non-object value (array, string, number, null) fails startup with `ValueError` naming the variable. Empty/unset falls back to `{}` | `CAMERA_AGENT_OTEL_HEADERS={"authorization":"Bearer <token>","x-tenant":"demo"}` |
| `CAMERA_AGENT_OTEL_SAMPLE_RATE` | `1.0` (sample all) | Floating-point number from `0.0` to `1.0` inclusive. `0.0` exports no spans, `1.0` exports all, intermediate values sample that fraction with `TraceIdRatioBased` | Enabled only. A non-numeric value, `NaN`, or a value outside `0.0`–`1.0` fails startup with `ValueError` naming the variable. Empty/unset falls back to `1.0` | `CAMERA_AGENT_OTEL_SAMPLE_RATE=0.25` |
| `CAMERA_AGENT_OTEL_INCLUDE_CONTENT` | `0` (off) | `1`, `true`, `yes` (case-insensitive, trimmed) enable prompt, completion, tool argument, and tool result capture (`include_content=True`); any other value including `0`, `false`, or empty disables it. Captured content is stored as plain text in the collector | Enabled only. Falsy or malformed values disable content capture; they do not fail startup | `CAMERA_AGENT_OTEL_INCLUDE_CONTENT=1` |

Example `.env` block for a local OTLP gRPC collector on `localhost:4317`:

```bash
CAMERA_AGENT_OTEL_ENABLED=1
CAMERA_AGENT_OTEL_ENDPOINT=http://localhost:4317
CAMERA_AGENT_OTEL_SERVICE_NAME=camera-agent
CAMERA_AGENT_OTEL_HEADERS={}
CAMERA_AGENT_OTEL_SAMPLE_RATE=1.0
# Optional: capture prompts, completions, and tool arguments/results.
# CAMERA_AGENT_OTEL_INCLUDE_CONTENT=1
```

See [`Agents/Observability/README.md`](../Observability/README.md) for the shared
package, validation rules, and offline checks.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `CAMERA_AGENT_HTTP_HOST is not set` | Set it in `.env` or export it; the agent has no default address |
| Connection error to the camera | Board off, wrong IP, or another network; check `curl http://<ip>/info` |
| `Vision model '...' returned 404` | Model name mismatch; check `ollama list` and the exact tag |
| `Could not reach the model server` | Ollama not running; start `ollama serve` and check `curl http://localhost:11434/v1/models` |
| Agent outputs raw JSON instead of calling tools | The text model lacks tool support; `ollama show qwen3.5:9b-mlx` must list `tools` |
| Agent describes things not in the photo | Text model hallucinating; check the `describe_picture` output in debug mode |
| Agent takes 2+ photos for one request | Prompt ambiguity; keep the request simple and explicit |
| Fast object still blurry | Set `CAMERA_AGENT_SHUTTER` lower (e.g. 150) and raise `CAMERA_AGENT_GAIN`, or pass `shutter`/`gain` to the capture tool |
| `Unknown device 'motor'` | Add it to `CAMERA_AGENT_GPIO_DEVICES` and restart |
| `pin_reserved` | The pin belongs to the camera or another peripheral; use a free pin |
| `GPIO X is not configured` | Call the configure tool with `in`/`ain` before reading |
| Timed final state not observed | The tool returns after the device accepts the timer; it applies the final state later |
| Other commands wait during a series | One request at a time; the shared session lock is held for the series |
| `CAMERA_AGENT_OTEL_*` validation error at startup | Check `CAMERA_AGENT_OTEL_ENDPOINT` (host + port, no path), `..._HEADERS` (JSON object), and `..._SAMPLE_RATE` (`0.0`–`1.0`). To skip tracing entirely, set `CAMERA_AGENT_OTEL_ENABLED=0`; the other variables are then ignored |
| No camera traces appear | Confirm `CAMERA_AGENT_OTEL_ENABLED` is not `0` (unset means on), the collector is listening at `CAMERA_AGENT_OTEL_ENDPOINT`, `CAMERA_AGENT_OTEL_SAMPLE_RATE` is above `0`, and the CLI exited cleanly so spans were flushed |

BLE-specific symptoms are in [`README.ApiBLE.md`](README.ApiBLE.md#troubleshooting).

## Transport documentation

| Transport | Document | Status |
|---|---|---|
| HTTP (ApiHTTP over Wi-Fi) | [`README.ApiHTTP.md`](README.ApiHTTP.md) | **default** |
| BLE (ApiBLE over Bluetooth) | [`README.ApiBLE.md`](README.ApiBLE.md) | optional, kept for a future MCP |

Both tool sets live in the package at the same time; only the selected one is
registered with the model. The `_http` suffix exists so an MCP server can later
expose both and let the model choose.

## Development

### Adding a tool

1. Create the handler in `src/camera_agent/tools/`.
2. Export it from `src/camera_agent/tools/__init__.py`.
3. Register it in `src/camera_agent/agent_factory.py`.

### Live check against the board

```bash
cd Agents/camera_agent
CAMERA_AGENT_HTTP_HOST=192.168.1.140 uv run python tests/live_check.py
```

One plain script, no framework: it captures a normal and a flash photo, drives
GPIO 40 high/low, and checks that a camera pin is reserved. See
[`tests/README.md`](tests/README.md).

### Vision without hardware

```python
from camera_agent.vision import describe_image

with open("existing_photo.jpg", "rb") as f:
    result = await describe_image(f.read(), "What do you see?")
    print(result.description)
```

## Related projects

| Project | Relationship |
|---|---|
| [pydanticai-fluent](https://github.com/myndfire/pydanticai-fluent) | Agent framework (`agent-harness`) |
| [`Agents/Observability`](../Observability/README.md) | Host-side per-agent OpenTelemetry tracing (`agent-observability`) |
| [Robotics/firmware](https://github.com/myndfire/Robotics) | ESP32-S3 firmware (ApiHTTP, ApiBLE, drivers) |
| [Robotics/python-libs](https://github.com/myndfire/Robotics/tree/main/python-libs) | Client libraries (`embedded-system-services`) |

## License

Apache 2.0 — see the [project README](../../README.md#license)
