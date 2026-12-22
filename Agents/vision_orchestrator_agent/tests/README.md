# vision_orchestrator_agent live check

One plain script, no test framework. It checks wiring first (no hardware, no
model), then optionally pings the configured boards and runs one end-to-end
orchestration turn.

## Run

From `Agents/vision_orchestrator_agent/`:

```bash
uv sync
uv run python tests/live_check.py
```

With endpoints configured in `.env` or the environment, the board pings run.
With `VISION_ORCHESTRATOR_TEST_PROMPT` set, the model-backed prompt check runs
too:

```bash
VISION_ORCHESTRATOR_TEST_PROMPT="what does the camera see?" \
    uv run python tests/live_check.py
```

## What it checks

| Check | Passes when |
|---|---|
| `locks: different boards` | Different HTTP endpoints get different `asyncio.Lock`s |
| `locks: same HTTP board` | Equal HTTP endpoints share one lock |
| `locks: same BLE device` | Equal BLE device names share one lock |
| `sessions: shared BLE device` | One BLE device gets one shared session object |
| `sessions: separate BLE devices` | Two BLE devices get independent sessions |
| `sessions: close` | Shared BLE sessions close cleanly |
| `delegate camera` / `delegate relay` | Orchestrator tools pass the task and conversation id to the specialist handles |
| `orchestrator tools` | The orchestrator exposes exactly `ask_camera_agent` and `ask_relay_agent` |
| `memory flags` | Each `*_MEMORY_ENABLED` flag defaults off and enables only for `1`/`true`/`yes` |
| `specialist memory wiring` | Specialists attach no memory provider when disabled and an `InMemoryProvider` when enabled |
| `tracing wiring: camera` / `relay` / `orchestrator` | Each agent factory sets its PydanticAI agent name, attaches the supplied observability stack, and defaults to `include_content=False` (opt-in via `*_OTEL_INCLUDE_CONTENT=1`) |
| `endpoints` | `CAMERA_AGENT_*` and `RELAY_AGENT_*` resolve |
| `camera board` / `relay board` | Each HTTP board answers `GET /info` |
| `orchestrator prompt` | The orchestrator produces a non-empty answer |

Exit code is `0` when every check passed and `1` otherwise.
