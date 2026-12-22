# agent_observability live check

One plain script, no test framework, no collector, no hardware, and no model
server. It replaces the OTLP gRPC exporter with an in-memory exporter so the
full per-agent pipeline can be exercised offline.

## Run

`Agents/Observability` has no virtualenv of its own; run the check with any
agent's virtualenv (the package is installed there as an editable dependency).

From `Agents/vision_orchestrator_agent/`:

```bash
uv sync
uv run python ../Observability/tests/live_check.py
```

The same command works from `Agents/camera_agent/` or `Agents/relay_agent/`.
Every line starts with `PASS` or `FAIL`, and the exit code is `0` only when all
checks pass.

## What it checks

| Area | Passes when |
|---|---|
| `enabled by default` | No prefixed variables means all three agents resolve enabled defaults |
| `disabled ignores invalid values` | Malformed endpoint/headers/sample rate are not parsed while `*_OTEL_ENABLED=0` |
| `enabled truthy/falsy forms` | `1`/`true`/`yes` enable and other values disable |
| `content capture truthy/falsy forms` | `1`/`true`/`yes` enable `<PREFIX>_OTEL_INCLUDE_CONTENT` and other values disable it |
| `enabled defaults` | Enabling alone yields `http://localhost:4317`, the supplied default service name, `{}` headers, sample rate `1.0`, and content capture off |
| `custom values parsed` | Endpoint normalization (`host:port` and trailing slash), service name trimming, JSON header string conversion, sample rate parsing, and content capture opt-in |
| `https endpoint normalized` | An `https://host:port` endpoint is preserved with its trailing slash removed |
| `service name fallback` | Empty/unset service name falls back to the agent default |
| `validation ...` | Unsupported schemes, missing/invalid ports, paths/queries, invalid/non-object headers, and out-of-range/non-numeric/NaN sample rates raise `ValueError` naming the variable |
| `independent enablement` / `independent settings` | Camera and relay can have different enabled states, services, headers, and rates while the orchestrator stays off |
| `separate providers` / `provider resources and samplers` | Each enabled agent gets its own `TracerProvider`, resource `service.name`, and sampler ratio |
| `pydanticai instrumentation attached` | `InstrumentationSettings` is built with `include_content=False` by default and `include_content=True` for an agent that opted in |
| `tracer mode` | `granularity=standard` (or `verbose` when content capture is enabled), `create_spans=False`, and `record_failures=True` |
| `exporter construction` | OTLP exporter receives the parsed endpoint and headers; `http://` uses insecure/plaintext gRPC and `https://` uses TLS |
| `shutdown flushes spans` | A span emitted before shutdown is exported by the in-memory exporter when `await tracing.shutdown()` runs |
| `instrumentation exports to per-agent provider` | A span started from the PydanticAI instrumentation tracer reaches that agent's exporter |
| `exported resource service name` | Exported spans carry the configured `service.name` resource |
| `shutdown idempotent` | Calling `shutdown()` again is safe and does not re-export spans |
| `provider isolation` | The relay exporter does not receive the camera's spans |
| `no global provider registration` | The OpenTelemetry global tracer provider is unchanged after building and shutting down per-agent stacks |
