# Vision Orchestrator Agent

A thin AI orchestrator that delegates to two specialists:

- **Camera specialist** (`camera_agent`) — photos, vision descriptions,
  camera settings, GPIO reads, OLED display.
- **Relay specialist** (`relay_agent`) — list, switch, timed actions, all-off.

The orchestrator has exactly two tools, `ask_camera_agent` and
`ask_relay_agent`. Camera and relay prompts, tools and message histories stay
inside the specialists and never enter the orchestrator's turn. The
orchestrator only sees each specialist's final text report.

Each specialist can talk to its own board, or both can share one.

## Architecture

```
User
 │
 ▼
┌─────────────────────────────────────────────┐
│ Vision Orchestrator Agent                    │
│  prompt: delegation rules only               │
│  tools:  ask_camera_agent, ask_relay_agent   │
│  history: optional memory (off by default)   │
└───────────────┬─────────────────┬───────────┘
                │                 │
                ▼                 ▼
   ┌────────────────────┐  ┌────────────────────┐
   │ Camera specialist  │  │ Relay specialist   │
   │ (camera_agent)     │  │ (relay_agent)      │
   │ full camera tools  │  │ relay tools        │
   │ memory (opt-in)    │  │ memory (opt-in)    │
   │ own board config   │  │ own board config   │
   └─────────┬──────────┘  └─────────┬──────────┘
             └──────────┬────────────┘
                        ▼
              BoardHub (shared lock +
              shared BLE session per board)
                 │                 │
                 ▼                 ▼
          Camera board         Relay board
          (may be the same board, or different boards/transports)
```

### Why delegation

- **Context isolation.** The orchestrator never carries camera setting names,
  pin maps, or specialist tool schemas. Each specialist owns its own context;
  when that specialist's memory flag is enabled, it remembers its own prior
  actions under `camera-<conversation>` / `relay-<conversation>`.
- **Full specialist surface.** Delegation reaches everything the camera and
  relay agents can do; nothing is narrowed or duplicated.
- **Independent boards.** Camera and relay can use different hosts, or even
  different transports (HTTP vs BLE).

### Board sharing

| Camera | Relay | Behaviour |
|---|---|---|
| Different boards | Different boards | Separate sessions and locks; fully independent |
| Same HTTP board | Same HTTP board | Separate clients, **one shared lock** (firmware serves one request at a time) |
| Same BLE device | Same BLE device | **One shared session object** and one shared lock |

Each specialist resolves its own endpoint from its own environment variables
and asks the process-wide `BoardHub` for shared access using its board key
(`("http", host, port)` or `("ble", device_name)`). The composition root in
`main.py` creates one `BoardHub` and passes it to both specialist runtimes. The
orchestrator agent and its tools never see board definitions, sessions, locks,
or specialist histories.

### Tracing

Tracing is host-side only and enabled by default. Each of the three agents
(orchestrator, camera specialist, relay specialist) reads its own prefixed
OTEL environment variables and builds its own isolated OpenTelemetry
`TracerProvider` with an OTLP gRPC exporter. Set an agent's `*_OTEL_ENABLED=0`
to opt it out. No global provider is registered,
so the agents can independently enable tracing, choose an endpoint, service
name, headers, and sampling ratio, and can even target different collectors.

Only traces are exported: no log or metric exporters are configured, and
prompt/tool content capture is off (`include_content=False`). The PydanticAI
agents are named `orchestrator`, `camera`, and `relay`. Each specialist owns
and shuts down its tracing in `close()`; the composition root owns the
orchestrator's tracing and shuts it down after the specialists and before the
shared board hub.

## Package layout

```
src/vision_orchestrator_agent/
├── config.py         # VISION_ORCHESTRATOR_* → ModelSettings, conversation id
├── deps.py           # OrchestratorDeps (two specialist handles, conversation id)
├── agent_factory.py  # thin ManagedAgent with the two delegation tools
├── main.py           # CLI composition root and resource lifecycle
└── tools/
    ├── delegate.py   # ask_camera_agent, ask_relay_agent
    └── _debug.py     # optional tool-call logging
```

Shared/specialist-side pieces:

- `camera_agent/specialist.py` — `CameraSpecialist` owns its agent, optional
  private memory, endpoint config, session, and `ask(task, conversation_id)`.
- `relay_agent/specialist.py` — `RelaySpecialist` does the same for relays.
- `embedded_system_services/board_hub.py` — `BoardEndpoint`, `BoardHub`, and
  `SharedBleSession` own the cross-specialist board coordination.
- `Agents/Observability/` — shared host-side tracing helpers
  (`agent_observability`) used by the orchestrator and both specialists.

## Prerequisites

| Component | Requirement |
|---|---|
| **Hardware** | ESP32-S3 camera board and relay board (may be one board) |
| **Firmware** | ApiHTTP (default, Wi-Fi) or ApiBLE (optional) |
| **Python** | 3.14+ with `uv` |
| **LLM** | Local Ollama with `qwen3.5:9b-mlx` and `gemma4:e4b-mlx`, or any OpenAI-compatible server |

## Setup

```bash
cd Agents/vision_orchestrator_agent
cp .env.example .env
# edit the camera and relay endpoints in .env
uv sync
uv run python -m vision_orchestrator_agent.main
```

The banner reports both endpoints and whether they share a board:

```
Vision Orchestrator Agent
  Camera: HTTP at http://192.168.1.16
  Relay:  HTTP at http://192.168.1.16
  Board:  shared
  Type 'exit' or 'quit' to stop.
```

## Usage

```
> what does the camera see?
… [orchestrator delegates to the camera specialist] …

> if the plant looks dry, run the pump for 3 seconds then off
… [orchestrator observes via camera specialist, then acts via relay specialist] …

> turn everything off
… [relay specialist] …
```

The orchestrator decides which specialist to call and in what order; it never
operates hardware directly.

## Configuration

All settings are environment variables loaded from `.env` at startup (or
exported in the shell). They are split by owner:

- `VISION_ORCHESTRATOR_*` — read by the orchestrator for its own model,
  conversation scope, tool logging, and `VISION_ORCHESTRATOR_OTEL_*` tracing.
- `CAMERA_AGENT_*` — read by the camera specialist runtime for its board
  endpoint, its model, vision, capture and GPIO settings, and
  `CAMERA_AGENT_OTEL_*` tracing.
- `RELAY_AGENT_*` — read by the relay specialist runtime for its board
  endpoint, its model, relay and logging settings, and `RELAY_AGENT_OTEL_*`
  tracing.

Restart the process after changing board, model or relay settings. Camera
capture overrides are read when the camera specialist is built.

### Conventions

- **Provider names** (`*_PROVIDER`): `ollama` (default), `openai`,
  `anthropic`, `google`, `groq`, `mistral`, `bedrock`, `cohere`,
  `huggingface`, `openrouter`, `grok`, `deepseek`, `cerebras`, `fireworks`,
  `together`, `azure`, `vercel`, `moonshotai`, `github`, `heroku`.
  An unsupported provider name fails when the agent is built.
- **Thinking levels** (`*_THINKING_LEVEL`): `minimal`, `low` (default),
  `medium`, `high`, `xhigh`, or `false` to disable thinking. Available levels
  depend on the provider and model. Empty/unset uses the documented default
  or fallback.
- **Temperatures** (`*_TEMPERATURE`): floating-point value, default `0`. `0`
  keeps tool-calling choices deterministic; higher values add variation.
  Most providers reject values outside their supported range (commonly 0–2).
- **Booleans** (`VISION_ORCHESTRATOR_DEBUG`, `CAMERA_AGENT_DEBUG`,
  `RELAY_AGENT_DEBUG`, `RELAY_AGENT_INIT_RELAYS_OFF`, each `*_MEMORY_ENABLED`,
  each `*_OTEL_ENABLED`, and each `*_OTEL_INCLUDE_CONTENT`): `1`, `true` or
  `yes` (case-insensitive, trimmed) enable; any other explicit value disables.
  `*_OTEL_ENABLED` defaults to on when unset; set `=0` to opt out.
  `*_MEMORY_ENABLED` and `*_OTEL_INCLUDE_CONTENT` default to off.
- **JSON values** (`*_EXTRA_HEADERS`, `*_OTEL_HEADERS`,
  `CAMERA_AGENT_GPIO_DEVICES`, `RELAY_AGENT_RELAYS`): a single-line JSON
  object. Invalid JSON, a non-object value, or a malformed entry fails startup.
  A prefix's `*_OTEL_HEADERS` is only parsed when that agent's
  `*_OTEL_ENABLED` is on.
- **Board identity:** an HTTP board is identified by `(host, port)`; a BLE
  board by its device name. Equal keys mean one shared physical board (one
  lock; one shared BLE session). HTTP-only variables are ignored for BLE
  endpoints and BLE-only variables are ignored for HTTP endpoints.

### Orchestrator

| Variable | Default | Options / accepted values | Description |
|---|---|---|---|
| `VISION_ORCHESTRATOR_PROVIDER` | `ollama` | A provider name (see Conventions) | LLM provider for the orchestrator's own text model. Does not change the specialists' providers. |
| `VISION_ORCHESTRATOR_MODEL` | `qwen3.5:9b-mlx` | Model ID supported by the chosen provider; must support tool calling | Text model that chooses which specialist to call and composes the final answer. Give the model name without a `provider:` prefix. |
| `VISION_ORCHESTRATOR_BASE_URL` | `http://localhost:11434/v1` | OpenAI-compatible endpoint URL | API endpoint for the orchestrator model. Defaults to local Ollama; set it to your provider's URL when not using Ollama. Empty falls back to the default. |
| `VISION_ORCHESTRATOR_API_KEY` | `ollama` | Non-empty string | API key for the orchestrator model endpoint. Ollama ignores the value but the SDK requires it non-empty; use a real key for hosted providers. Empty falls back to `ollama`. |
| `VISION_ORCHESTRATOR_TEMPERATURE` | `0` | Floating-point number (e.g. `0`, `0.2`, `0.7`) | Sampling temperature for the orchestrator. `0` makes delegation choices deterministic; higher values allow more varied phrasing and choices. A non-numeric value fails startup. |
| `VISION_ORCHESTRATOR_THINKING_LEVEL` | `low` | `minimal`, `low`, `medium`, `high`, `xhigh`, `false` | Reasoning effort used by the orchestrator model before replies and tool calls. `false` disables thinking where the model supports it. Empty/whitespace falls back to `low`. |
| `VISION_ORCHESTRATOR_EXTRA_HEADERS` | unset | JSON object of HTTP headers, e.g. `{"X-Example":"value"}` | Extra headers sent with orchestrator model requests. Keys and values are converted to strings. Unset sends no extra headers. |
| `VISION_ORCHESTRATOR_CONVERSATION_ID` | `default` | Non-empty string (trimmed) | Scopes the in-process session IDs `orchestrator-<id>`, `camera-<id>`, and `relay-<id>` used when memory is enabled. Keep it stable to continue one conversation; change it to isolate memories. Empty/whitespace falls back to `default`. |
| `VISION_ORCHESTRATOR_MEMORY_ENABLED` | `0` (off) | `1`, `true`, `yes` enable; anything else disables | Persists the orchestrator's own prompts, delegation calls, and specialist reports across turns in this process under `orchestrator-<conversation>`. Does not enable specialist memory. See [Conversation memory](#conversation-memory). |
| `VISION_ORCHESTRATOR_DEBUG` | `0` (off) | `1`, `true`, `yes` enable; anything else disables | Enables structured logging of delegation tool calls: arguments, duration, and result/error preview. When off, the decorator adds no logging. |

### Camera board endpoint

| Variable | Default | Options / accepted values | Description |
|---|---|---|---|
| `CAMERA_AGENT_TRANSPORT` | `http` | `http` or `ble` (case-insensitive, trimmed) | Transport for the camera specialist. `http` speaks ApiHTTP over Wi-Fi; `ble` speaks ApiBLE over Bluetooth. Any other value fails startup. |
| `CAMERA_AGENT_HTTP_HOST` | unset (required for HTTP) | IPv4 address or hostname, without a scheme, e.g. `192.168.1.140` | Address of the camera board. Required when `CAMERA_AGENT_TRANSPORT=http`; whitespace is trimmed and a missing/empty value fails startup. Ignored for `ble`. |
| `CAMERA_AGENT_HTTP_PORT` | `80` | Integer `1`–`65535` | HTTP port of the camera board. Part of the HTTP board identity, so camera and relay share one lock only when both host and port match. Ignored for `ble`. Empty or non-integer fails startup. |
| `CAMERA_AGENT_HTTP_TIMEOUT` | `5` | Positive number of seconds (e.g. `2.5`) | Per-request timeout for camera board HTTP calls. Raise it for slow Wi-Fi; lower values fail fast. Ignored for `ble`. Empty or non-numeric fails startup. |
| `CAMERA_AGENT_CAMERA_ID` | unset | Board ID string returned by `GET /info`, e.g. `CAM-A1B2C3` | Optional expected-ID check. If the responding board reports a different ID, requests fail with a mismatch error; unset disables the check. Ignored for `ble`. |
| `CAMERA_AGENT_DEVICE` | `ApiBLE` | BLE device name advertised by the board | Device name the camera specialist scans for and connects to. BLE only; ignored for `http`. Using the same name as `RELAY_AGENT_DEVICE` makes the two specialists share one BLE session and one lock. |
| `CAMERA_AGENT_BLE_MTU` | `517` | Integer `23`–`517` | Local ATT MTU cap used for BLE camera captures. Larger values transfer faster when the device supports them. BLE only; ignored for `http`. Empty or non-integer fails when the camera tools load. |
| `CAMERA_AGENT_CHUNK_DELAY_MS` | `2` | Non-negative integer milliseconds | Pause between BLE notify chunks during capture. Lower is faster; higher is safer on slow or flaky links. BLE only; ignored for `http`. Empty or non-integer fails when the camera tools load. |

### Camera specialist model, vision, capture and GPIO

| Variable | Default | Options / accepted values | Description |
|---|---|---|---|
| `CAMERA_AGENT_PROVIDER` | `ollama` | A provider name (see Conventions) | LLM provider for the camera specialist's text model (conversation and tool calling). Also the fallback provider for the vision model. |
| `CAMERA_AGENT_MODEL` | `qwen3.5:9b-mlx` | Model ID supported by the provider; must support tool calling | Text model that chooses and calls the camera, GPIO and display tools. |
| `CAMERA_AGENT_BASE_URL` | `http://localhost:11434/v1` | OpenAI-compatible endpoint URL | API endpoint for the camera text model. Also the fallback endpoint for the vision model. Empty falls back to the default. |
| `CAMERA_AGENT_API_KEY` | `ollama` | Non-empty string | API key for the camera text model endpoint; Ollama accepts any non-empty value. Also the fallback key for the vision model. Empty falls back to `ollama`. |
| `CAMERA_AGENT_TEMPERATURE` | `0` | Floating-point number (e.g. `0`, `0.2`) | Sampling temperature for the camera text model. `0` makes tool calls deterministic; higher values add variation. Non-numeric fails startup. |
| `CAMERA_AGENT_THINKING_LEVEL` | `low` | `minimal`, `low`, `medium`, `high`, `xhigh`, `false` | Reasoning effort for the camera text model. `false` disables thinking where supported. Also the fallback thinking level for the vision model. Empty/whitespace falls back to `low`. |
| `CAMERA_AGENT_EXTRA_HEADERS` | unset | JSON object of HTTP headers, e.g. `{"X-Example":"value"}` | Extra headers sent with camera text model requests. Also the fallback headers for the vision model. Unset sends no extra headers. |
| `CAMERA_AGENT_VISION_MODEL` | `gemma4:e4b-mlx` | Image-capable model ID available on the vision endpoint | Model used by `describe_picture` to describe captured JPEGs. Must accept image input. |
| `CAMERA_AGENT_VISION_PROVIDER` | falls back to `CAMERA_AGENT_PROVIDER`, then `ollama` | A provider name (see Conventions) | Provider override for the vision model, allowing it to be hosted separately from the camera text model. |
| `CAMERA_AGENT_VISION_BASE_URL` | falls back to `CAMERA_AGENT_BASE_URL`, then `http://localhost:11434/v1` | OpenAI-compatible endpoint URL | Endpoint override for the vision model. |
| `CAMERA_AGENT_VISION_API_KEY` | falls back to `CAMERA_AGENT_API_KEY`; if neither is set, no key is sent | Non-empty string | API key override for the vision endpoint. |
| `CAMERA_AGENT_VISION_THINKING_LEVEL` | falls back to `CAMERA_AGENT_THINKING_LEVEL`, then `low` | `minimal`, `low`, `medium`, `high`, `xhigh`, `false` | Thinking level override for the vision model. |
| `CAMERA_AGENT_VISION_EXTRA_HEADERS` | falls back to `CAMERA_AGENT_EXTRA_HEADERS`, else unset | JSON object of HTTP headers | Extra header override for the vision endpoint. Invalid JSON fails startup. |
| `CAMERA_AGENT_GPIO_DEVICES` | `{}` (unset/empty = none) | JSON object: `{"name":{"pin":0-255,"active_high":true,"description":"..."}}` | Named GPIO devices for the camera specialist's `set_device` / `set_device_timed` helpers, so requests like "turn motor on" map to a known pin. `pin` is required (integer `0`–`255`); `active_high` is optional (boolean, default `true`); `description` is optional (string). Pins reserved for BOOT, flash LED, camera, USB, TF card or straps (`0`, `3`, `4`–`13`, `15`–`20`, `38`–`40`, `45`, `46`) are rejected. Malformed JSON or entries fail startup. |
| `CAMERA_AGENT_AEC` | unset | `on` or `off` (case-insensitive, trimmed). On HTTP captures, `1`, `true`, `yes` also mean `on` and any other value means `off` | Default auto-exposure override applied when capture tools take a photo. Unset/empty leaves the board's stored NVS value unchanged. Set `off` when using manual `shutter`/`gain` for motion-blur or brightness control. When set, the value is sent with captures and saved to board NVS. |
| `CAMERA_AGENT_SHUTTER` | unset | Integer exposure value (firmware units) | Default exposure override for captures. Lower = shorter exposure = less motion blur but darker (`150` is a common starting point); higher = brighter with more blur. Unset leaves the stored NVS value. Empty or non-integer fails startup. When set, the value is applied and saved to board NVS by capture tools. |
| `CAMERA_AGENT_GAIN` | unset | Integer sensor gain value | Default gain override for captures. Higher = brighter but noisier (`20` is a common starting point when paired with a lower shutter); lower = darker and cleaner. Unset leaves the stored NVS value. Empty or non-integer fails startup. When set, the value is applied and saved to board NVS by capture tools. |
| `CAMERA_AGENT_DEBUG` | `0` (off) | `1`, `true`, `yes` enable; anything else disables | Enables logging of each camera specialist tool call with start/end, arguments, duration, and result/error preview. |
| `CAMERA_AGENT_MEMORY_ENABLED` | `0` (off) | `1`, `true`, `yes` enable; anything else disables | Persists camera specialist prompts and tool results across delegation calls under `camera-<conversation>`. Disabled starts every delegation with fresh history. |

### Relay board endpoint

| Variable | Default | Options / accepted values | Description |
|---|---|---|---|
| `RELAY_AGENT_TRANSPORT` | `http` | `http` or `ble` (case-insensitive, trimmed) | Transport for the relay specialist. `http` speaks ApiHTTP over Wi-Fi; `ble` speaks ApiBLE over Bluetooth. Any other value fails startup. |
| `RELAY_AGENT_HTTP_HOST` | unset (required for HTTP) | IPv4 address or hostname, without a scheme, e.g. `192.168.1.140` | Address of the relay board. Required when `RELAY_AGENT_TRANSPORT=http`; whitespace is trimmed and a missing/empty value fails startup. Ignored for `ble`. |
| `RELAY_AGENT_HTTP_PORT` | `80` | Integer `1`–`65535` | HTTP port of the relay board. Part of the HTTP board identity, so camera and relay share one lock only when both host and port match. Ignored for `ble`. Empty or non-integer fails startup. |
| `RELAY_AGENT_HTTP_TIMEOUT` | `5` | Positive number of seconds (e.g. `2.5`) | Per-request timeout for relay board HTTP calls. Ignored for `ble`. Empty or non-numeric fails startup. |
| `RELAY_AGENT_DEVICE_ID` | unset | Board ID string returned by `GET /info`, e.g. `CAM-A1B2C3` | Optional expected-ID check. If the responding board reports a different ID, requests fail with a mismatch error; unset disables the check. Ignored for `ble`. |
| `RELAY_AGENT_DEVICE` | `ApiBLE` | BLE device name advertised by the board | Device name the relay specialist scans for and connects to. BLE only; ignored for `http`. Using the same name as `CAMERA_AGENT_DEVICE` makes the two specialists share one BLE session and one lock. |

### Relay specialist model, relays and logging

| Variable | Default | Options / accepted values | Description |
|---|---|---|---|
| `RELAY_AGENT_RELAYS` | `{}` (unset/empty = none) | JSON object mapping a non-empty relay name to `{"pin":0-255,"active_high":true,"description":"..."}` | Defines the named relays the relay specialist can list and switch, e.g. `{"pump":{"pin":14,"active_high":true,"description":"Water pump"}}`. `pin` is required (integer `0`–`255`, unique across relays); `active_high` is optional (boolean, default `true`); `description` is optional (string). Pins in `RELAY_AGENT_RESERVED_PINS`, duplicate pins, invalid JSON or malformed entries fail startup. With no relays configured, relay tools report that none are configured. |
| `RELAY_AGENT_RESERVED_PINS` | `0,3,19,20,45,46` | Comma-separated integers `0`–`255`; blank entries are ignored | GPIO pins rejected when validating `RELAY_AGENT_RELAYS`. Setting this variable replaces the default list rather than appending to it. Non-integer or out-of-range entries fail startup when relays are configured. The firmware still enforces its own reserved pins at runtime. |
| `RELAY_AGENT_INIT_RELAYS_OFF` | `0` (off) | `1`, `true`, `yes` enable; anything else disables | Opt-in startup action in the standalone `relay_agent` CLI: turns every configured relay off at launch and configures each pin so `gpio.state` reports it immediately (drives hardware at startup). **The orchestrator does not run the standalone startup hook, so this variable has no effect in `vision_orchestrator_agent`.** |
| `RELAY_AGENT_PROVIDER` | `ollama` | A provider name (see Conventions) | LLM provider for the relay specialist's text model. |
| `RELAY_AGENT_MODEL` | `qwen3.5:9b-mlx` | Model ID supported by the provider; must support tool calling | Text model that chooses and calls the relay tools. |
| `RELAY_AGENT_BASE_URL` | `http://localhost:11434/v1` | OpenAI-compatible endpoint URL | API endpoint for the relay text model. Empty falls back to the default. |
| `RELAY_AGENT_API_KEY` | `ollama` | Non-empty string | API key for the relay model endpoint; Ollama accepts any non-empty value. Empty falls back to `ollama`. |
| `RELAY_AGENT_TEMPERATURE` | `0` | Floating-point number (e.g. `0`, `0.2`) | Sampling temperature for the relay text model. `0` makes relay tool calls deterministic; higher values add variation. Non-numeric fails startup. |
| `RELAY_AGENT_THINKING_LEVEL` | `low` | `minimal`, `low`, `medium`, `high`, `xhigh`, `false` | Reasoning effort for the relay text model. `false` disables thinking where supported. Empty/whitespace falls back to `low`. |
| `RELAY_AGENT_EXTRA_HEADERS` | unset | JSON object of HTTP headers, e.g. `{"X-Example":"value"}` | Extra headers sent with relay model requests. Unset sends no extra headers. |
| `RELAY_AGENT_DEBUG` | `0` (off) | `1`, `true`, `yes` enable; anything else disables | Enables logging of each relay specialist tool call with start/end, arguments, duration, and result/error preview. |
| `RELAY_AGENT_MEMORY_ENABLED` | `0` (off) | `1`, `true`, `yes` enable; anything else disables | Persists relay specialist prompts and tool results across delegation calls under `relay-<conversation>`. Disabled starts every delegation with fresh history. |

### Conversation memory

Each agent keeps short-term memory off by default, so every new prompt starts
with a fresh transcript. Enable memory independently per agent:

```dotenv
VISION_ORCHESTRATOR_MEMORY_ENABLED=1  # orchestrator remembers prior prompts
CAMERA_AGENT_MEMORY_ENABLED=1         # camera specialist remembers its calls
RELAY_AGENT_MEMORY_ENABLED=1          # relay specialist remembers its calls
```

When a flag is enabled, history is stored in memory for the current process
and keyed by `orchestrator-<conversation>` / `camera-<conversation>` /
`relay-<conversation>`. Restarting the process clears it, and changing
`VISION_ORCHESTRATOR_CONVERSATION_ID` isolates a new conversation. Tool calls
and results inside a single turn are always preserved regardless of these
flags; the flags control persistence across separate turns.

### OpenTelemetry tracing

Each of the three agents builds its own isolated host-side trace pipeline from
its own prefixed environment variables and is enabled by default (set the
agent's `*_OTEL_ENABLED=0` to opt out). When enabled, it exports PydanticAI
agent, model, and tool spans over OTLP gRPC to a collector; no log or metric
exporters are configured, and prompt/tool content capture is off by default
(`include_content=False`). Set an agent's `*_OTEL_INCLUDE_CONTENT=1` to capture
its prompts, completions, tool arguments, and tool results (stored as plain
text in the collector). No global OpenTelemetry provider is registered, so
the orchestrator, camera specialist, and relay specialist can independently
enable tracing, use different endpoints, service names, headers, and sample
rates, and even target different collectors. See
[`Agents/Observability/README.md`](../Observability/README.md) for the shared
package.

Disabled tracing (`*_OTEL_ENABLED=0`) is a no-op. When an agent's
`*_OTEL_ENABLED` is on, malformed
endpoint, headers, or sample-rate values fail startup (or specialist
construction) with `ValueError`; while it is off, that prefix's other OTEL
variables are not parsed. On shutdown, the composition root closes both
specialists (flushing their trace providers), flushes the orchestrator trace
provider, and then closes the shared board hub.

#### Orchestrator (`VISION_ORCHESTRATOR_OTEL_*`)

The orchestrator agent is instrumented under the PydanticAI agent name
`orchestrator`.

| Variable | Default | Options / accepted values | Validation | Example |
|---|---|---|---|---|
| `VISION_ORCHESTRATOR_OTEL_ENABLED` | `1` (on when unset) | `1`, `true`, `yes` (case-insensitive, trimmed) enable; any other value including `0`, `false`, or empty disables. Unset is enabled; set `=0` to opt out | When disabled, the other `VISION_ORCHESTRATOR_OTEL_*` variables are not parsed, so malformed values cannot fail startup or specialist construction | `VISION_ORCHESTRATOR_OTEL_ENABLED=0` (opt out) |
| `VISION_ORCHESTRATOR_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint as `http://host:port`, `https://host:port`, or bare `host:port` (assumes `http://`). Host and explicit port are required; paths, queries, and fragments are rejected. `http://` uses plaintext gRPC; `https://` uses TLS. Surrounding whitespace and a trailing `/` are normalized away | Enabled only. An unsupported scheme, missing host/port, invalid port, or path/query/fragment fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to the default | `VISION_ORCHESTRATOR_OTEL_ENDPOINT=localhost:4317` or `VISION_ORCHESTRATOR_OTEL_ENDPOINT=https://collector.example.com:4317` |
| `VISION_ORCHESTRATOR_OTEL_SERVICE_NAME` | `vision-orchestrator-agent` | Non-empty string (trimmed) used as the OTel resource `service.name` | Enabled only. Empty/whitespace/unset falls back to `vision-orchestrator-agent`; no value is rejected beyond that fallback | `VISION_ORCHESTRATOR_OTEL_SERVICE_NAME=vision-orchestrator-agent-dev` |
| `VISION_ORCHESTRATOR_OTEL_HEADERS` | `{}` (no headers) | Single-line JSON object mapping header names to values, e.g. authentication metadata. Keys and values are converted to strings | Enabled only. Invalid JSON or a non-object value (array, string, number, null) fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to `{}` | `VISION_ORCHESTRATOR_OTEL_HEADERS={"authorization":"Bearer <token>","x-tenant":"demo"}` |
| `VISION_ORCHESTRATOR_OTEL_SAMPLE_RATE` | `1.0` (sample all) | Floating-point number from `0.0` to `1.0` inclusive. `0.0` exports no spans, `1.0` exports all, intermediate values sample that fraction with `TraceIdRatioBased` | Enabled only. A non-numeric value, `NaN`, or a value outside `0.0`–`1.0` fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to `1.0` | `VISION_ORCHESTRATOR_OTEL_SAMPLE_RATE=0.25` |
| `VISION_ORCHESTRATOR_OTEL_INCLUDE_CONTENT` | `0` (off) | `1`, `true`, `yes` (case-insensitive, trimmed) enable prompt, completion, tool argument, and tool result capture (`include_content=True`); any other value including `0`, `false`, or empty disables it. Captured content is stored as plain text in the collector | Enabled only. Falsy or malformed values disable content capture; they do not fail startup | `VISION_ORCHESTRATOR_OTEL_INCLUDE_CONTENT=1` |

#### Camera specialist (`CAMERA_AGENT_OTEL_*`)

The camera specialist agent is instrumented under the PydanticAI agent name
`camera`.

| Variable | Default | Options / accepted values | Validation | Example |
|---|---|---|---|---|
| `CAMERA_AGENT_OTEL_ENABLED` | `1` (on when unset) | `1`, `true`, `yes` (case-insensitive, trimmed) enable; any other value including `0`, `false`, or empty disables. Unset is enabled; set `=0` to opt out | When disabled, the other `CAMERA_AGENT_OTEL_*` variables are not parsed, so malformed values cannot fail startup or specialist construction | `CAMERA_AGENT_OTEL_ENABLED=0` (opt out) |
| `CAMERA_AGENT_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint as `http://host:port`, `https://host:port`, or bare `host:port` (assumes `http://`). Host and explicit port are required; paths, queries, and fragments are rejected. `http://` uses plaintext gRPC; `https://` uses TLS. Surrounding whitespace and a trailing `/` are normalized away | Enabled only. An unsupported scheme, missing host/port, invalid port, or path/query/fragment fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to the default | `CAMERA_AGENT_OTEL_ENDPOINT=localhost:4317` or `CAMERA_AGENT_OTEL_ENDPOINT=https://collector.example.com:4317` |
| `CAMERA_AGENT_OTEL_SERVICE_NAME` | `camera-agent` | Non-empty string (trimmed) used as the OTel resource `service.name` | Enabled only. Empty/whitespace/unset falls back to `camera-agent`; no value is rejected beyond that fallback | `CAMERA_AGENT_OTEL_SERVICE_NAME=camera-agent-dev` |
| `CAMERA_AGENT_OTEL_HEADERS` | `{}` (no headers) | Single-line JSON object mapping header names to values, e.g. authentication metadata. Keys and values are converted to strings | Enabled only. Invalid JSON or a non-object value (array, string, number, null) fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to `{}` | `CAMERA_AGENT_OTEL_HEADERS={"authorization":"Bearer <token>","x-tenant":"demo"}` |
| `CAMERA_AGENT_OTEL_SAMPLE_RATE` | `1.0` (sample all) | Floating-point number from `0.0` to `1.0` inclusive. `0.0` exports no spans, `1.0` exports all, intermediate values sample that fraction with `TraceIdRatioBased` | Enabled only. A non-numeric value, `NaN`, or a value outside `0.0`–`1.0` fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to `1.0` | `CAMERA_AGENT_OTEL_SAMPLE_RATE=0.25` |
| `CAMERA_AGENT_OTEL_INCLUDE_CONTENT` | `0` (off) | `1`, `true`, `yes` (case-insensitive, trimmed) enable prompt, completion, tool argument, and tool result capture (`include_content=True`); any other value including `0`, `false`, or empty disables it. Captured content is stored as plain text in the collector | Enabled only. Falsy or malformed values disable content capture; they do not fail startup | `CAMERA_AGENT_OTEL_INCLUDE_CONTENT=1` |

#### Relay specialist (`RELAY_AGENT_OTEL_*`)

The relay specialist agent is instrumented under the PydanticAI agent name
`relay`.

| Variable | Default | Options / accepted values | Validation | Example |
|---|---|---|---|---|
| `RELAY_AGENT_OTEL_ENABLED` | `1` (on when unset) | `1`, `true`, `yes` (case-insensitive, trimmed) enable; any other value including `0`, `false`, or empty disables. Unset is enabled; set `=0` to opt out | When disabled, the other `RELAY_AGENT_OTEL_*` variables are not parsed, so malformed values cannot fail startup or specialist construction | `RELAY_AGENT_OTEL_ENABLED=0` (opt out) |
| `RELAY_AGENT_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint as `http://host:port`, `https://host:port`, or bare `host:port` (assumes `http://`). Host and explicit port are required; paths, queries, and fragments are rejected. `http://` uses plaintext gRPC; `https://` uses TLS. Surrounding whitespace and a trailing `/` are normalized away | Enabled only. An unsupported scheme, missing host/port, invalid port, or path/query/fragment fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to the default | `RELAY_AGENT_OTEL_ENDPOINT=localhost:4317` or `RELAY_AGENT_OTEL_ENDPOINT=https://collector.example.com:4317` |
| `RELAY_AGENT_OTEL_SERVICE_NAME` | `relay-agent` | Non-empty string (trimmed) used as the OTel resource `service.name` | Enabled only. Empty/whitespace/unset falls back to `relay-agent`; no value is rejected beyond that fallback | `RELAY_AGENT_OTEL_SERVICE_NAME=relay-agent-dev` |
| `RELAY_AGENT_OTEL_HEADERS` | `{}` (no headers) | Single-line JSON object mapping header names to values, e.g. authentication metadata. Keys and values are converted to strings | Enabled only. Invalid JSON or a non-object value (array, string, number, null) fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to `{}` | `RELAY_AGENT_OTEL_HEADERS={"authorization":"Bearer <token>","x-tenant":"demo"}` |
| `RELAY_AGENT_OTEL_SAMPLE_RATE` | `1.0` (sample all) | Floating-point number from `0.0` to `1.0` inclusive. `0.0` exports no spans, `1.0` exports all, intermediate values sample that fraction with `TraceIdRatioBased` | Enabled only. A non-numeric value, `NaN`, or a value outside `0.0`–`1.0` fails startup (or specialist construction) with `ValueError` naming the variable. Empty/unset falls back to `1.0` | `RELAY_AGENT_OTEL_SAMPLE_RATE=0.25` |
| `RELAY_AGENT_OTEL_INCLUDE_CONTENT` | `0` (off) | `1`, `true`, `yes` (case-insensitive, trimmed) enable prompt, completion, tool argument, and tool result capture (`include_content=True`); any other value including `0`, `false`, or empty disables it. Captured content is stored as plain text in the collector | Enabled only. Falsy or malformed values disable content capture; they do not fail startup | `RELAY_AGENT_OTEL_INCLUDE_CONTENT=1` |

All three agents are traced by default against a local collector on
`localhost:4317`. The same settings can be written explicitly in `.env`; set
any agent's `*_OTEL_ENABLED=0` to opt it out:

```bash
VISION_ORCHESTRATOR_OTEL_ENABLED=1
VISION_ORCHESTRATOR_OTEL_ENDPOINT=http://localhost:4317
VISION_ORCHESTRATOR_OTEL_SERVICE_NAME=vision-orchestrator-agent
VISION_ORCHESTRATOR_OTEL_HEADERS={}
VISION_ORCHESTRATOR_OTEL_SAMPLE_RATE=1.0

CAMERA_AGENT_OTEL_ENABLED=1
CAMERA_AGENT_OTEL_ENDPOINT=http://localhost:4317
CAMERA_AGENT_OTEL_SERVICE_NAME=camera-agent
CAMERA_AGENT_OTEL_HEADERS={}
CAMERA_AGENT_OTEL_SAMPLE_RATE=1.0

RELAY_AGENT_OTEL_ENABLED=1
RELAY_AGENT_OTEL_ENDPOINT=http://localhost:4317
RELAY_AGENT_OTEL_SERVICE_NAME=relay-agent
RELAY_AGENT_OTEL_HEADERS={}
RELAY_AGENT_OTEL_SAMPLE_RATE=1.0
# Optional per agent: capture prompts, completions, and tool content.
# RELAY_AGENT_OTEL_INCLUDE_CONTENT=1
```

To use one shared board, set both HTTP hosts (and ports) to the same address or
both BLE device names to the same name. To use different boards, give them
different hosts/devices or even different transports.

## Testing

```bash
cd Agents/vision_orchestrator_agent
uv run python tests/live_check.py
```

Wiring checks (shared locks, shared BLE sessions, thin delegation, the
two-tool surface, per-agent memory flags, and per-agent tracing attachment)
run with no hardware, no model, and no collector. Board pings run when
endpoints resolve.

`VISION_ORCHESTRATOR_TEST_PROMPT` is test-only: unset or empty skips the
model-backed check; set it to any non-empty prompt string to run one
end-to-end orchestration turn against the model server. See
[`tests/README.md`](tests/README.md).

## Related projects

| Project | Relationship |
|---|---|
| [`Agents/camera_agent`](../camera_agent/README.md) | Camera specialist |
| [`Agents/relay_agent`](../relay_agent/README.md) | Relay specialist |
| [`Agents/Observability`](../Observability/README.md) | Host-side per-agent OpenTelemetry tracing (`agent-observability`) |
| [pydanticai-fluent](https://github.com/myndfire/pydanticai-fluent) | Agent framework (`agent-harness`) |
| [Robotics/firmware](https://github.com/myndfire/Robotics) | ESP32-S3 firmware |

## License

Apache 2.0 — see the [project README](../../README.md#license).
