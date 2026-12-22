# Agent Observability

Host-side OpenTelemetry tracing for the agents in this repository. The package
is imported as `agent_observability` and builds one isolated, traces-only trace
pipeline per agent from that agent's prefixed environment variables.

It is intentionally **host-side only**: nothing in
`python-libs/embedded_system_services`, the firmware, or the local editable
`pydanticai-fluent/agent_harness` package is changed or coupled to this package.
The embedded clients and boards are unaware tracing exists.

## Contents

```
Agents/Observability/
├── pyproject.toml                  # agent-observability package metadata
├── README.md
├── src/agent_observability/
│   ├── __init__.py                 # AgentTracing, OtelSettings exports
│   ├── config.py                   # prefixed OTEL_* environment parsing
│   └── tracing.py                  # per-agent TracerProvider + OTLP gRPC exporter
└── tests/
    ├── README.md
    └── live_check.py               # offline checks; no collector required
```

## Behavior

- **Enabled by default.** `AgentTracing.from_env()` builds a trace pipeline
  unless `<PREFIX>_OTEL_ENABLED` is explicitly falsy (for example `0`). While
  disabled, attachment is skipped and the agent runs as before.
  Set `<PREFIX>_OTEL_ENABLED=0` to opt out.
- **Traces only.** Each enabled agent gets its own `TracerProvider` configured
  with a `service.name` resource and a `TraceIdRatioBased` sampler, a
  `BatchSpanProcessor`, and an `OTLPSpanExporter` speaking OTLP gRPC. No log or
  metric exporters are configured.
- **No global provider.** Providers are never registered globally with
  OpenTelemetry. The orchestrator, camera specialist, and relay specialist in
  one process therefore have independent endpoints, service names, headers, and
  sampling ratios.
- **Content capture off by default.** The attached PydanticAI instrumentation
  uses `Observability(tracer=..., granularity="standard")`, which sets
  `include_content=False`. Prompt, completion, tool argument, and tool result
  content is not captured unless that agent sets
  `<PREFIX>_OTEL_INCLUDE_CONTENT=1`; when enabled, the stack uses
  `granularity="verbose"` and `include_content=True`. Captured content is
  stored as plain text in the collector.
- **PydanticAI spans are the trace.** `OTELTracer` is created with
  `create_spans=False` and `record_failures=True`; the canonical PydanticAI
  span tree (`invoke_agent`, `chat`, `execute_tool`) is what gets exported, and
  failures are recorded as errors.
- **Clean shutdown.** `AgentTracing` registers its provider with
  `Observability.own_providers(provider)`, so `await tracing.shutdown()` flushes
  pending spans and closes the provider/exporter. Shutdown is idempotent.
- **Strict when enabled.** Once an agent is enabled (the default), malformed
  endpoint, headers, or sample-rate values fail startup (or specialist
  construction) with a `ValueError` naming the offending variable. While
  explicitly disabled, the other `<PREFIX>_OTEL_*` variables are not parsed.

## Environment variables

Each agent has its own prefix and default service name:

| Agent | Environment prefix | Default service name | PydanticAI agent name |
|---|---|---|---|
| `camera_agent` | `CAMERA_AGENT` | `camera-agent` | `camera` |
| `relay_agent` | `RELAY_AGENT` | `relay-agent` | `relay` |
| `vision_orchestrator_agent` | `VISION_ORCHESTRATOR` | `vision-orchestrator-agent` | `orchestrator` |

For a prefix `<PREFIX>`, the package reads these six variables:

| Variable | Default | Options / accepted values | Validation | Example |
|---|---|---|---|---|
| `<PREFIX>_OTEL_ENABLED` | `1` (on when unset) | `1`, `true`, `yes` (case-insensitive, trimmed) enable; any other value including `0`, `false`, or empty disables. An unset variable is enabled; set `=0` to opt out | When disabled, the other `<PREFIX>_OTEL_*` variables are not parsed, so invalid values cannot fail startup | `CAMERA_AGENT_OTEL_ENABLED=0` (opt out) |
| `<PREFIX>_OTEL_ENDPOINT` | `http://localhost:4317` | OTLP gRPC collector endpoint as `http://host:port`, `https://host:port`, or bare `host:port` (assumes `http://`). Host and explicit port are required; paths, queries, and fragments are rejected. `http://` uses plaintext gRPC; `https://` uses TLS. Surrounding whitespace and a trailing `/` are normalized away | Enabled only. An unsupported scheme, missing host/port, invalid port, or path/query/fragment fails with `ValueError` naming the variable. Empty/unset falls back to the default | `CAMERA_AGENT_OTEL_ENDPOINT=localhost:4317` or `CAMERA_AGENT_OTEL_ENDPOINT=https://collector.example.com:4317` |
| `<PREFIX>_OTEL_SERVICE_NAME` | Agent-specific default from the table above | Non-empty string (trimmed) used as the OTel resource `service.name` | Enabled only. Empty/whitespace/unset falls back to the agent's default service name; no other value is rejected | `RELAY_AGENT_OTEL_SERVICE_NAME=relay-agent-dev` |
| `<PREFIX>_OTEL_HEADERS` | `{}` (no headers) | Single-line JSON object mapping header names to values, e.g. authentication metadata. Keys and values are converted to strings | Enabled only. Invalid JSON or a non-object value (array, string, number, null) fails with `ValueError` naming the variable. Empty/unset falls back to `{}` | `VISION_ORCHESTRATOR_OTEL_HEADERS={"authorization":"Bearer <token>","x-tenant":"demo"}` |
| `<PREFIX>_OTEL_SAMPLE_RATE` | `1.0` (sample all) | Floating-point number from `0.0` to `1.0` inclusive. `0.0` exports no spans, `1.0` exports all, intermediate values sample that fraction with `TraceIdRatioBased` | Enabled only. A non-numeric value, `NaN`, or a value outside `0.0`–`1.0` fails with `ValueError` naming the variable. Empty/unset falls back to `1.0` | `RELAY_AGENT_OTEL_SAMPLE_RATE=0.25` |
| `<PREFIX>_OTEL_INCLUDE_CONTENT` | `0` (off) | `1`, `true`, `yes` (case-insensitive, trimmed) enable prompt, completion, tool argument, and tool result capture (`include_content=True`); any other value including `0`, `false`, or empty disables it. Captured content is stored as plain text in the collector | Enabled only. Falsy or malformed values disable content capture; they do not fail startup | `RELAY_AGENT_OTEL_INCLUDE_CONTENT=1` |

Each agent's own `.env.example` and `README.md` document its complete variable
set, including the three prefixes present in the orchestrator's environment.

### Collector example

Start any OTLP gRPC collector listening on `localhost:4317`; tracing is then on
by default for all three agents. For example, from
`Agents/vision_orchestrator_agent`:

```bash
uv run python -m vision_orchestrator_agent.main
```

Setting the enable variables explicitly (for example in `.env`) is still
supported and documents intent:

```bash
VISION_ORCHESTRATOR_OTEL_ENABLED=1 \
CAMERA_AGENT_OTEL_ENABLED=1 \
RELAY_AGENT_OTEL_ENABLED=1 \
uv run python -m vision_orchestrator_agent.main
```

To opt an agent out, set its `<PREFIX>_OTEL_ENABLED=0`. Without a collector,
the agents still run, but spans cannot be exported. Or set the variables in
`.env`:

```bash
CAMERA_AGENT_OTEL_ENABLED=1
CAMERA_AGENT_OTEL_ENDPOINT=http://localhost:4317
CAMERA_AGENT_OTEL_SERVICE_NAME=camera-agent
CAMERA_AGENT_OTEL_HEADERS={}
CAMERA_AGENT_OTEL_SAMPLE_RATE=1.0
# Optional: capture prompts, completions, and tool arguments/results.
# CAMERA_AGENT_OTEL_INCLUDE_CONTENT=1
```

Keep `*_OTEL_HEADERS` empty unless your collector requires authentication
metadata; the package does not log header values.

## Python API

```python
from agent_observability import AgentTracing

tracing = AgentTracing.from_env(
    "CAMERA_AGENT",
    default_service_name="camera-agent",
)
try:
    # observability is None when tracing is disabled.
    observability = tracing.observability if tracing is not None else None
    # agent = create_agent(..., observability=observability)
    ...
finally:
    if tracing is not None:
        await tracing.shutdown()
```

- `AgentTracing.from_env(prefix, default_service_name=...)` returns an
  `AgentTracing` or `None`.
- `tracing.settings` is the parsed `OtelSettings`.
- `tracing.service_name` is the resolved `service.name`.
- `tracing.observability` is the `Observability` stack to pass to
  `ManagedAgent.with_observability()` / an agent factory's `observability=`
  argument.
- `await tracing.shutdown()` flushes and closes the owned provider. It is safe
  to call more than once.
- `OtelSettings.from_env(prefix, default_service_name=...)` is available for
  callers that only need to inspect or test the parsed settings.

## Agent integration

| Agent | Where tracing is built | Shutdown owner |
|---|---|---|
| `camera_agent` standalone CLI | `camera_agent/main.py` | `main.py` `finally` block |
| `relay_agent` standalone CLI | `relay_agent/main.py` | `main.py` `finally` block |
| `camera_agent` specialist in an orchestrator | `CameraSpecialist.from_env()` | `CameraSpecialist.close()` |
| `relay_agent` specialist in an orchestrator | `RelaySpecialist.from_env()` | `RelaySpecialist.close()` |
| `vision_orchestrator_agent` | `vision_orchestrator_agent/main.py` | `main.py` `finally` block (after specialists, before the board hub) |

Each agent reads only its own prefix. In the orchestrated process the camera
specialist reads `CAMERA_AGENT_OTEL_*`, the relay specialist reads
`RELAY_AGENT_OTEL_*`, and the orchestrator reads `VISION_ORCHESTRATOR_OTEL_*`.

## Tests

The offline live check uses an in-memory span exporter and needs no collector,
hardware, or model server. With any agent virtualenv active:

```bash
cd Agents/vision_orchestrator_agent
uv run python ../Observability/tests/live_check.py
```

It checks default-on behavior and truthy/falsy parsing, explicit opt-out
no-op behavior,
default/custom settings, malformed-value validation, independent per-agent
pipelines, sampler and exporter construction (http vs https), PydanticAI
instrumentation attachment with `include_content=False` by default and opt-in
per agent, batched export on shutdown, idempotent shutdown, provider isolation,
and that no global OpenTelemetry provider is registered. See
[`tests/README.md`](tests/README.md).

## Related projects

| Project | Relationship |
|---|---|
| [`Agents/camera_agent`](../camera_agent/README.md) | Camera and GPIO agent |
| [`Agents/relay_agent`](../relay_agent/README.md) | Relay agent |
| [`Agents/vision_orchestrator_agent`](../vision_orchestrator_agent/README.md) | Thin orchestrator delegating to both specialists |
| [pydanticai-fluent](https://github.com/myndfire/pydanticai-fluent) | Agent framework (`agent-harness`) |

## License

Apache 2.0 — see the [project README](../../README.md#license).
