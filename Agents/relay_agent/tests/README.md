# relay_agent live check

One script that tests the agent's HTTP relay tools against a **real** ESP32
running ApiHTTP with at least one relay wired. No fakes, no mocks, no test
framework: it calls the same functions the agent calls and prints a PASS/FAIL
line for each check.

## What you need

- An ESP32-S3 running the ApiHTTP firmware with a relay module wired to a free
  GPIO (for example GPIO 14 on an ESP32-S3-CAM)
- The board and your computer on the same Wi-Fi
- The board's address, e.g. `192.168.1.140`, from the serial log's
  `Wi-Fi connected:` line or from `GET /info`
- Python 3.14+ with [uv](https://docs.astral.sh/uv/) (`brew install uv` on macOS)
- The local packages in `pyproject.toml` present on disk:
  `../../python-libs`, `../Observability`, and
  `../../../pydanticai-fluent/agent_harness`
- `RELAY_AGENT_RELAYS` set in your environment or `.env`, matching the relay
  wiring (pin and polarity)

No Bluetooth, no model server, no API key.

> If another component's virtualenv is active, run `deactivate` first. Mixing
> environments is the most common reason this script cannot find its imports.

## Steps

All commands run from `Agents/relay_agent/`.

**1. Install the dependencies** (once; `uv run` also syncs automatically):

```bash
cd Agents/relay_agent
uv sync
```

**2. Confirm the board answers**, using the address from its serial log:

```bash
curl http://192.168.1.140/info
```

Success: one JSON object with `"id"` and `"ip"`. If this fails, fix the
network/firmware before running the check.

**3. Run the check**, passing the same address and your relay map:

```bash
RELAY_AGENT_HTTP_HOST=192.168.1.140 \
RELAY_AGENT_RELAYS='{"pump":{"pin":14,"active_high":true}}' \
uv run python tests/live_check.py
```

If you prefer an exported variable or a `.env` file, set `RELAY_AGENT_RELAYS`
and `RELAY_AGENT_HTTP_HOST` there and run:

```bash
uv run python tests/live_check.py
```

**4. Read the result.** Every line starts with `PASS` or `FAIL`; the last line
is `All checks passed.` or `N failed: ...`. Check the exit code with `echo $?`:
`0` means everything passed, `1` means a failure or missing configuration.

Success:

```text
Live check against http://192.168.1.140/
PASS  connection: id=CAM-4015F0 ip=192.168.1.140
PASS  list relays: Relays: | - pump: off (GPIO 14 = 0, active-high)
PASS  relay on: pump turned on (GPIO 14 = 1)
PASS  list on: Relays: | - pump: on (GPIO 14 = 1, active-high)
PASS  relay off: pump turned off (GPIO 14 = 0)
PASS  list off: Relays: | - pump: off (GPIO 14 = 0, active-high)
PASS  timed set: pump turned on for 0.3s; the device will turn it off afterward (GPIO 14).
PASS  timed final state: Relays: | - pump: off (GPIO 14 = 0, active-high)
PASS  all relays off: All relays turned off: pump (GPIO 14 = 0).
PASS  unknown relay: Unknown relay '__no_such_relay__'. Known relays: pump.
Test relay: pump (GPIO 14)

All checks passed.
```

## What it checks

| Check | Passes when |
|---|---|
| `connection` | `GET /info` answers with a device id |
| `list relays` | `list_relays_http` includes the test relay |
| `relay on` / `list on` | `set_relay_http(on=True)` succeeds and the state read-back shows `on` |
| `relay off` / `list off` | `set_relay_http(on=False)` succeeds and the state read-back shows `off` |
| `timed set` / `timed final state` | the timed call is accepted, then after the delay `list_relays_http` shows `off` |
| `all relays off` | `all_relays_off_http` turns every configured relay off |
| `unknown relay` | `set_relay_http` rejects an unknown name without touching a pin |

## What it changes

- The **test relay** is switched on, off, and pulsed for 0.3 s. Every
  configured relay is turned off in a `finally` block, so the board is left
  safe even when a check fails.
- Choose which relay is tested with `RELAY_AGENT_TEST_RELAY`; by default the
  first configured relay in sorted order is used:

```bash
RELAY_AGENT_HTTP_HOST=192.168.1.140 \
RELAY_AGENT_TEST_RELAY=valve \
uv run python tests/live_check.py
```

A `pin_reserved` result means that pin belongs to the camera or another
peripheral; pick a different free pin in `RELAY_AGENT_RELAYS`.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `RELAY_AGENT_HTTP_HOST is not set` | Export it, or put it on the command line as above |
| `RELAY_AGENT_RELAYS is empty` | Set the relay map; see `.env.example` |
| `list_relays` says `not configured yet` | Expected for a pin never driven since boot; set the relay once or enable `RELAY_AGENT_INIT_RELAYS_OFF=1` |
| `connection: ...` failure | Board off, different IP, or this Mac is not on the same network; check `curl http://<ip>/info` |
| `pin_reserved` in a tool result | That GPIO is owned by the camera or another peripheral; choose a free pin |
| `pin_reserved` at startup | The pin is in the default reserved list; choose another pin or set `RELAY_AGENT_RESERVED_PINS` |
| `timed final state` fails | The relay is being held by external wiring, or another client changed it mid-run |

## Related hardware suites

This script covers the agent's tool layer end to end. The firmware's own APIs
have their own suites:

| Suite | Covers | Where |
|---|---|---|
| HTTP API shell tests | every ApiHTTP route, settings, GPIO, admin | [`firmware/apps/ApiHTTP/test`](../../../firmware/apps/ApiHTTP/test/README.md) |
| BLE integration | ApiBLE camera, microphone, speaker, GPIO | [`test/host`](../../../test/host/README.md) |
| Client libraries | `ApiHttpClient` / `ApiBleClient` against a fake server | [`python-libs/tests`](../../../python-libs/tests) |
