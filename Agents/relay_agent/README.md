# Relay Agent

A managed AI agent that controls relays using natural language. It talks to an
ESP32-S3 board over Wi-Fi (**ApiHTTP**) or, optionally, Bluetooth (**ApiBLE**),
uses a local text model for tool calling, and keeps a relay-focused tool set:
list, set, timed set, and all-off. In HTTP mode it can also write any line of
the board's OLED display.

There is no separate relay controller: a relay is a GPIO output. The firmware's
existing GPIO commands (`gpio.set`, `gpio.set_timed`, `gpio.state`) do the
electrical work, and the agent adds a host-side name → pin + polarity map so the
model never has to guess a pin.

The defaults are local Ollama: `qwen3.5:9b-mlx` for text and tool calling.

## Architecture

### Model design

```
User: "turn the pump on for 5 seconds then off"
   │
   ▼
┌─────────────────────────────────────────────────┐
│  Main Agent (RELAY_AGENT_MODEL)                 │
│  Default: qwen3.5:9b-mlx via local Ollama       │
│  • Conversational reasoning                     │
│  • Tool calling (list, set, timed, all-off)     │
└──────────────────┬──────────────────────────────┘
                   │
                   ▼
        list_relays / set_relay /
        set_relay_timed / all_relays_off
                   │
                   ▼
        ApiHTTP (Wi-Fi) or ApiBLE (Bluetooth)
                   │
                   ▼
        POST /gpio/command (gpio.set, gpio.set_timed)
        GET  /gpio/state   (gpio.state)
                   │
                   ▼
        Relay module on GPIO pin (active-high or active-low)
```

### How a request flows

1. The agent calls a relay tool with `RunContext[HttpSession]` (or
   `RunContext[BleSession]`).
2. The tool looks up the relay name in `RELAY_AGENT_RELAYS`, maps logical
   `on`/`off` to an electrical level using `active_high`, and sends
   `gpio.set` or `gpio.set_timed` over the active transport.
3. The bytes are written to the pin and the tool returns a short confirmation.
4. For "is the pump on?", `list_relays` reads `gpio.state` and maps each level
   back to a logical on/off state.

`HttpSession` holds one `ApiHttpClient` and an `asyncio.Lock`. The firmware
serves one request at a time, so the lock keeps relay commands from
overlapping; `all_relays_off` holds it for the whole series. The relay logic
itself lives once in `operations.py`; HTTP and BLE tools are thin adapters.

### Relays

Relays are configured in `RELAY_AGENT_RELAYS` as JSON:

```bash
RELAY_AGENT_RELAYS='{"pump":{"pin":14,"active_high":true,"description":"Water pump"}}'
```

Each entry needs `pin` (0-255); `active_high` defaults to `true` and
`description` is optional. Configuration is validated at startup: malformed
JSON, an out-of-range pin, a reserved pin, or two relays sharing a pin fails
loudly instead of driving the wrong output.

### Display

In HTTP mode the agent can write any of the four OLED lines (0-3) through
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
| **Hardware** | ESP32-S3 board with a relay module wired to a free GPIO |
| **Firmware** | ApiHTTP (default, Wi-Fi) or ApiBLE (optional, Bluetooth) |
| **Host OS** | macOS, Linux, or Windows; no Bluetooth needed for HTTP |
| **Python** | 3.14+ with [uv](https://docs.astral.sh/uv/) |
| **LLM** | Local [Ollama](https://ollama.com/) with `qwen3.5:9b-mlx`, or any OpenAI-compatible server |

## Setup

### 1. Wire the relay

Connect the relay module's control input to a free GPIO and share GND. Most
modules are active-high; set `"active_high": false` for an active-low module.
Power the relay coil from its own supply if it draws more than the board can
provide, and keep the switched side away from logic wiring.

On an ESP32-S3-CAM running ApiHTTP, GPIO 14 and 1 are clean choices; camera pins
are reserved by the firmware and answer `pin_reserved`. On a bare ESP32-S3, pick
any exposed free GPIO. Pin 0 is BOOT, 3 is a strap/flash pin, 19-20 are USB, and
45-46 are strapping pins; those are rejected at startup by default.

### 2. Flash the firmware

For HTTP (default), from the repository root:

```bash
cd firmware/apps/ApiHTTP
pio run --target upload --target monitor
```

Note the address after `Wi-Fi connected:`; it becomes
`RELAY_AGENT_HTTP_HOST`. For BLE, flash `firmware/apps/ApiBLE` instead.

### 3. Serve the model with Ollama

```bash
ollama pull qwen3.5:9b-mlx
ollama serve
```

Verify: `curl http://localhost:11434/v1/models`.
`ollama show qwen3.5:9b-mlx` must list `tools`.

### 4. Configure the environment

```bash
cd Agents/relay_agent
cp .env.example .env
```

Edit `.env`:

```bash
RELAY_AGENT_TRANSPORT=http
RELAY_AGENT_HTTP_HOST=192.168.1.140      # the address printed at boot

RELAY_AGENT_PROVIDER=ollama
RELAY_AGENT_MODEL=qwen3.5:9b-mlx
RELAY_AGENT_BASE_URL=http://localhost:11434/v1
RELAY_AGENT_API_KEY=ollama

RELAY_AGENT_RELAYS={"pump":{"pin":14,"active_high":true,"description":"Water pump"}}
RELAY_AGENT_DEBUG=0

# Host-side tracing: OTLP gRPC, traces only, enabled by default.
# Set RELAY_AGENT_OTEL_ENABLED=0 to opt out.
# RELAY_AGENT_OTEL_ENABLED=1
```

### 5. Install dependencies

```bash
uv sync
```

The local packages (`agent-harness`, `agent-observability`, and
`embedded-system-services`) are editable path dependencies; see
`pyproject.toml`.

### 6. Run the agent

```bash
uv run python -m relay_agent.main
```

The banner shows `Transport: HTTP (ApiHTTP at <host>)`. Wi-Fi is checked on the
first relay command.

## Usage

```
> what relays do you have?
Relays:
- pump: off (GPIO 14 = 0, active-high) — Water pump

> turn the pump on
pump turned on (GPIO 14 = 1)

> is the pump on?
Relays:
- pump: on (GPIO 14 = 1, active-high) — Water pump

> turn the pump on for 5 seconds then off
pump turned on for 5s; the device will turn it off afterward (GPIO 14).

> turn everything off
All relays turned off: pump (GPIO 14 = 0).

> exit
```

The model picks `list_relays_http`, `set_relay_http`, `set_relay_timed_http`,
`all_relays_off_http`, and in HTTP mode `set_display_line_http` /
`clear_display_line_http` (unsuffixed relay names over BLE). The exact relay
tool set is relay-focused only; raw GPIO tools live in a future separate
`gpio_agent`.

## Configuration

| Variable | Default | Description |
|---|---|---|
| `RELAY_AGENT_TRANSPORT` | `http` | `http` (ApiHTTP over Wi-Fi) or `ble` (ApiBLE, optional) |
| `RELAY_AGENT_HTTP_HOST` | — | Board address, e.g. `192.168.1.140`. Required for HTTP |
| `RELAY_AGENT_HTTP_PORT` | `80` | HTTP port |
| `RELAY_AGENT_HTTP_TIMEOUT` | `5` | Per-request timeout in seconds |
| `RELAY_AGENT_DEVICE_ID` | — | Optional `expected_id` check; a different board raises an error |
| `RELAY_AGENT_RELAYS` | `{}` | Named relays (JSON), e.g. `{"pump":{"pin":14,"active_high":true,"description":"Water pump"}}` |
| `RELAY_AGENT_RESERVED_PINS` | `0,3,19,20,45,46` | Comma-separated pins rejected at startup; setting it replaces the default list |
| `RELAY_AGENT_INIT_RELAYS_OFF` | `0` | Opt-in: turn every configured relay off at startup. Drives hardware at launch and configures each pin so `gpio.state` reports it immediately (`1`/`true`/`yes`) |
| `RELAY_AGENT_PROVIDER` | `ollama` | Provider name |
| `RELAY_AGENT_MODEL` | `qwen3.5:9b-mlx` | Text model for conversation and tool calling |
| `RELAY_AGENT_BASE_URL` | `http://localhost:11434/v1` | OpenAI-compatible endpoint |
| `RELAY_AGENT_API_KEY` | `ollama` | Any non-empty value; Ollama ignores it |
| `RELAY_AGENT_TEMPERATURE` | `0` | Model temperature; 0 = deterministic tool calls |
| `RELAY_AGENT_THINKING_LEVEL` | `low` | Thinking/reasoning level (`minimal`/`low`/`medium`/`high`/`xhigh`, `false` to disable) |
| `RELAY_AGENT_EXTRA_HEADERS` | unset | Extra endpoint headers as a JSON object |
| `RELAY_AGENT_DEBUG` | `0` | Tool execution logging (1/true/yes) |
| `RELAY_AGENT_MEMORY_ENABLED` | `0` | Opt-in short-term conversation memory (1/true/yes). See [Conversation memory](#conversation-memory) |
| `RELAY_AGENT_OTEL_ENABLED` | `0` | Enable host-side OTLP trace export (1/true/yes). See [OpenTelemetry tracing](#opentelemetry-tracing) |
| `RELAY_AGENT_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint (`http://`, `https://`, or `host:port`) |
| `RELAY_AGENT_OTEL_SERVICE_NAME` | `relay-agent` | OTel `service.name` resource attribute |
| `RELAY_AGENT_OTEL_HEADERS` | `{}` | Optional OTLP gRPC headers as a JSON object |
| `RELAY_AGENT_OTEL_SAMPLE_RATE` | `1.0` | Trace sampling ratio from `0.0` to `1.0` |
| `RELAY_AGENT_OTEL_INCLUDE_CONTENT` | `0` | Capture prompt, completion, and tool content in spans (1/true/yes). Stored as plain text in the collector |
| `RELAY_AGENT_DEVICE` | `ApiBLE` | **BLE mode only** — device name to scan for |

## Startup relay initialization

By default the agent does not drive any relay until you ask it to. A relay pin
that has not been driven since boot does not appear in the board's `gpio.state`,
so `list_relays` reports it as `not configured yet` (outputs boot LOW).

Set `RELAY_AGENT_INIT_RELAYS_OFF=1` to make the agent turn every configured
relay off once at startup, before the first prompt. This is deterministic (it
runs in `main.py`, not via the model) and configures each pin, so `gpio.state`
reports it immediately and across reboots. Note that it drives hardware at
launch: "off" is LOW for an active-high relay and HIGH for an active-low relay.

If the board is unreachable at startup, the agent prints a warning and still
starts; later commands will retry.

## Conversation memory

By default each prompt starts with fresh history. Set
`RELAY_AGENT_MEMORY_ENABLED=1` to keep short-term memory across prompts in
the same process under the `relay-session` session ID (and
`relay-<conversation_id>` when the runtime is used as an orchestrator
specialist). Memory is in-process only and is lost when the process exits.
Tool calls and results within the current turn are always kept while that
turn runs, regardless of this flag.

## Debug mode

`RELAY_AGENT_DEBUG=1` prints each tool call and its timing:

```
> turn the pump on
🔧  [set_relay_http] start  args={'name': 'pump', 'on': True}
🔧  [set_relay_http] end  success=True  duration=0.041s
pump turned on (GPIO 14 = 1)
```

## OpenTelemetry tracing

Host-side tracing is enabled by default (set `RELAY_AGENT_OTEL_ENABLED=0` to
opt out). When enabled, the relay agent exports
PydanticAI agent, model, and tool spans over OTLP gRPC to a collector (traces
only — no log or metric exporters are configured). Prompt and tool content
capture is off by default (`include_content=False`); set
`RELAY_AGENT_OTEL_INCLUDE_CONTENT=1` to capture prompts, completions, tool
arguments, and tool results (stored as plain text in the collector). Each agent process builds
its own isolated `TracerProvider`; no global provider is registered, and the
provider is flushed and shut down when the CLI exits or a specialist closes.

The `RELAY_AGENT_OTEL_*` settings are independent from the camera and
orchestrator tracing settings, so you can enable or sample them separately. The
agent is instrumented under the PydanticAI agent name `relay`.

| Variable | Default | Options / accepted values | Validation | Example |
|---|---|---|---|---|
| `RELAY_AGENT_OTEL_ENABLED` | `1` (on when unset) | `1`, `true`, `yes` (case-insensitive, trimmed) enable; any other value including `0`, `false`, or empty disables. An unset variable is enabled; set `=0` to opt out | When disabled, the other `RELAY_AGENT_OTEL_*` variables are not parsed, so malformed values cannot fail startup | `RELAY_AGENT_OTEL_ENABLED=0` (opt out) |
| `RELAY_AGENT_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint as `http://host:port`, `https://host:port`, or bare `host:port` (assumes `http://`). Host and explicit port are required; paths, queries, and fragments are rejected. `http://` uses plaintext gRPC; `https://` uses TLS. Surrounding whitespace and a trailing `/` are normalized away | Enabled only. An unsupported scheme, missing host/port, invalid port, or path/query/fragment fails startup with `ValueError` naming the variable. Empty/unset falls back to the default | `RELAY_AGENT_OTEL_ENDPOINT=localhost:4317` or `RELAY_AGENT_OTEL_ENDPOINT=https://collector.example.com:4317` |
| `RELAY_AGENT_OTEL_SERVICE_NAME` | `relay-agent` | Non-empty string (trimmed) used as the OTel resource `service.name` | Enabled only. Empty/whitespace/unset falls back to `relay-agent`; no value is rejected beyond that fallback | `RELAY_AGENT_OTEL_SERVICE_NAME=relay-agent-dev` |
| `RELAY_AGENT_OTEL_HEADERS` | `{}` (no headers) | Single-line JSON object mapping header names to values, e.g. authentication metadata. Keys and values are converted to strings | Enabled only. Invalid JSON or a non-object value (array, string, number, null) fails startup with `ValueError` naming the variable. Empty/unset falls back to `{}` | `RELAY_AGENT_OTEL_HEADERS={"authorization":"Bearer <token>","x-tenant":"demo"}` |
| `RELAY_AGENT_OTEL_SAMPLE_RATE` | `1.0` (sample all) | Floating-point number from `0.0` to `1.0` inclusive. `0.0` exports no spans, `1.0` exports all, intermediate values sample that fraction with `TraceIdRatioBased` | Enabled only. A non-numeric value, `NaN`, or a value outside `0.0`–`1.0` fails startup with `ValueError` naming the variable. Empty/unset falls back to `1.0` | `RELAY_AGENT_OTEL_SAMPLE_RATE=0.25` |
| `RELAY_AGENT_OTEL_INCLUDE_CONTENT` | `0` (off) | `1`, `true`, `yes` (case-insensitive, trimmed) enable prompt, completion, tool argument, and tool result capture (`include_content=True`); any other value including `0`, `false`, or empty disables it. Captured content is stored as plain text in the collector | Enabled only. Falsy or malformed values disable content capture; they do not fail startup | `RELAY_AGENT_OTEL_INCLUDE_CONTENT=1` |

Example `.env` block for a local OTLP gRPC collector on `localhost:4317`:

```bash
RELAY_AGENT_OTEL_ENABLED=1
RELAY_AGENT_OTEL_ENDPOINT=http://localhost:4317
RELAY_AGENT_OTEL_SERVICE_NAME=relay-agent
RELAY_AGENT_OTEL_HEADERS={}
RELAY_AGENT_OTEL_SAMPLE_RATE=1.0
# Optional: capture prompts, completions, and tool arguments/results.
# RELAY_AGENT_OTEL_INCLUDE_CONTENT=1
```

See [`Agents/Observability/README.md`](../Observability/README.md) for the shared
package, validation rules, and offline checks.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `RELAY_AGENT_HTTP_HOST is not set` | Set it in `.env` or export it; the agent has no default address |
| `Known relays: none configured` | Set `RELAY_AGENT_RELAYS` and restart |
| `RELAY_AGENT_RELAYS is not valid JSON` | Quote the JSON value correctly in `.env` |
| `Unknown relay 'x'` | Use a name from `RELAY_AGENT_RELAYS`; the message lists the configured ones |
| Connection error to the board | Board off, wrong IP, or another network; check `curl http://<ip>/info` |
| `pin_reserved` | The pin belongs to the camera or another peripheral; use a free pin |
| `Relay 'x' uses reserved pin N` | Pick a different pin or set `RELAY_AGENT_RESERVED_PINS` |
| `Relay 'b' reuses GPIO N` | Two relays cannot share a pin; give each its own |
| Timed final state not observed | The tool returns after the device accepts the timer; it applies the final state later. Use `list_relays` to confirm |
| `list_relays` says `not configured yet` | The pin has not been driven since boot, so `gpio.state` omits it. Set the relay once, or enable `RELAY_AGENT_INIT_RELAYS_OFF=1` |
| `list_relays` says `unavailable ... reserved` | That GPIO is owned by the camera or another peripheral; choose a free pin |
| Other commands wait during `all_relays_off` | One request at a time; the shared session lock is held for the series |
| `Could not reach the model server` | Ollama not running; start `ollama serve` and check `curl http://localhost:11434/v1/models` |
| Agent outputs raw JSON instead of calling tools | The text model lacks tool support; `ollama show qwen3.5:9b-mlx` must list `tools` |
| `RELAY_AGENT_OTEL_*` validation error at startup | Check `RELAY_AGENT_OTEL_ENDPOINT` (host + port, no path), `..._HEADERS` (JSON object), and `..._SAMPLE_RATE` (`0.0`–`1.0`). To skip tracing entirely, set `RELAY_AGENT_OTEL_ENABLED=0`; the other variables are then ignored |
| No relay traces appear | Confirm `RELAY_AGENT_OTEL_ENABLED` is not `0` (unset means on), the collector is listening at `RELAY_AGENT_OTEL_ENDPOINT`, `RELAY_AGENT_OTEL_SAMPLE_RATE` is above `0`, and the CLI exited cleanly so spans were flushed |

## Development

### Adding a tool

1. Add or adjust the operation in `src/relay_agent/operations.py` and the
   relay model in `relays.py`.
2. Wrap it in `tools/relays_http.py` / `tools/relays_ble.py` (thin adapters)
   and export it from `src/relay_agent/tools/__init__.py`.
3. Register it in `src/relay_agent/agent_factory.py`.

### Live check against the board

```bash
cd Agents/relay_agent
RELAY_AGENT_HTTP_HOST=192.168.1.140 \
RELAY_AGENT_RELAYS='{"pump":{"pin":14,"active_high":true}}' \
uv run python tests/live_check.py
```

One plain script, no framework: it lists relays, turns the test relay on and
off, pulses it with a timer, runs all-off, and checks that an unknown relay name
is rejected. See [`tests/README.md`](tests/README.md).

## Related projects

| Project | Relationship |
|---|---|
| [pydanticai-fluent](https://github.com/myndfire/pydanticai-fluent) | Agent framework (`agent-harness`) |
| [`Agents/Observability`](../Observability/README.md) | Host-side per-agent OpenTelemetry tracing (`agent-observability`) |
| [Robotics/firmware](https://github.com/myndfire/Robotics) | ESP32-S3 firmware (ApiHTTP, ApiBLE, drivers) |
| [Robotics/python-libs](https://github.com/myndfire/Robotics/tree/main/python-libs) | Client libraries (`embedded-system-services`) |
| [`Agents/camera_agent`](../camera_agent/README.md) | Camera + GPIO agent this package mirrors |

## License

Apache 2.0 — see the [project README](../../README.md#license)
