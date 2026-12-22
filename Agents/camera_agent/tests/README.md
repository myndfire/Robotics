# camera_agent live check

One script that tests the agent's HTTP tools against a **real** ESP32 running
ApiHTTP. No fakes, no mocks, no test framework: it calls the same functions the
agent calls and prints a PASS/FAIL line for each check.

## What you need

- An ESP32-S3 running the ApiHTTP firmware
- The board and your computer on the same Wi-Fi
- The board's address, e.g. `192.168.1.140`, from the serial log's
  `Wi-Fi connected:` line or from `GET /info`
- Python 3.14+ with [uv](https://docs.astral.sh/uv/) (`brew install uv` on macOS)
- The local packages in `pyproject.toml` present on disk:
  `../../python-libs`, `../Observability`, and
  `../../../pydanticai-fluent/agent_harness`

No Bluetooth, no `.env`, no model server, no API key.

> If another component's virtualenv is active, run `deactivate` first. Mixing
> environments is the most common reason this script cannot find its imports.

## Steps

All commands run from `Agents/camera_agent/`.

**1. Install the dependencies** (once; `uv run` also syncs automatically):

```bash
cd Agents/camera_agent
uv sync
```

**2. Confirm the board answers**, using the address from its serial log:

```bash
curl http://192.168.1.140/info
```

Success: one JSON object with `"id"` and `"ip"`. If this fails, fix the
network/firmware before running the check.

**3. Run the check**, passing the same address:

```bash
CAMERA_AGENT_HTTP_HOST=192.168.1.140 uv run python tests/live_check.py
```

If you prefer an exported variable:

```bash
export CAMERA_AGENT_HTTP_HOST=192.168.1.140
uv run python tests/live_check.py
```

**4. Read the result.** Every line starts with `PASS` or `FAIL`; the last line
is `All checks passed.` or `N failed: ...`. Check the exit code with `echo $?`:
`0` means everything passed, `1` means a failure or a missing host.

Success:

```text
Live check against http://192.168.1.140/
PASS  info: id=CAM-4015F0 ip=192.168.1.140
PASS  capture: 2717 bytes at .../live.jpg
PASS  flash capture: 2678 bytes
PASS  gpio high: GPIO 40 set to 1
PASS  gpio read: GPIO 40 = 1
PASS  gpio low: GPIO 40 set to 0
PASS  reserved pin: GPIO 3 write failed: pin_reserved
PASS  settings change: size=qvga, quality=11, ...
PASS  flash on: Flash is ON and stays lit until set_flash_http(on=False).
PASS  flash off: Flash is OFF.
PASS  settings restored: quality=20 aec=false shutter=300 gain=20

All checks passed.
```

Exit code is `0` when every check passed and `1` otherwise, so it can be used
in a shell loop or a pre-demo sanity check.

## What it checks

| Check | Passes when |
|---|---|
| `info` | `GET /info` answers with a camera id |
| `capture` | `take_picture_http` writes a file that starts `FF D8` and ends `FF D9` |
| `flash capture` | `take_picture_with_flash_http` writes a JPEG |
| `gpio high` / `gpio read` / `gpio low` | GPIO 40 goes high, reads back 1, then goes low |
| `reserved pin` | writing GPIO 3 (the flash LED, owned by the camera) answers `pin_reserved` |
| `settings change` | `set_camera_settings_http` changes `quality` and the read-back shows the new value |
| `flash on` / `flash off` | `set_flash_http` holds the LED and releases it |
| `settings restored` | every setting matches the values read before the run |

## What it changes

- **GPIO 40** is driven high, read, then driven low. The script sets it low
  again in a `finally` block, so it is left safe even when a check fails.
- **Camera settings** are restored at the end. Two things change them: a
  capture applies the agent's exposure defaults (`aec`, `shutter`, `gain`), and
  the settings check changes `quality`. The script reads all fourteen values at
  the start and writes them back in a `finally` block, then verifies the
  read-back; `settings restored` reports the result.
- Two temporary JPEGs are written to a temp directory and deleted with it.

GPIO 40 is the free pin on the reference board, and only when the TF card is
unused ([`HARDWARE.md`](../../../firmware/device_drivers/HARDWARE.md)). If it is
not free on yours, pick another exposed pin:

```bash
CAMERA_AGENT_HTTP_HOST=192.168.1.140 \
CAMERA_AGENT_GPIO_TEST_PIN=<free-pin> \
uv run python tests/live_check.py
```

A `pin_reserved` result on the test pin means that pin belongs to the camera or
another peripheral; pick a different one. The camera's own pins (flash LED,
data lines, SCCB) can never be used.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `CAMERA_AGENT_HTTP_HOST is not set` | Export it, or put it on the command line as above |
| `connection: ...` failure | Board off, different IP, or this Mac is not on the same network; check `curl http://<ip>/info` |
| `capture: 0 bytes` or a tool error | Camera not initialised; check the serial log for `Camera ready` |
| The run stops at `connection: ApiHttpError ... 404` | The firmware predates the GPIO routes; reflash `firmware/apps/ApiHTTP` |
| `gpio read: GPIO 40 = 0` after setting high | The pin is being held low by external wiring, or another client changed it |
| `settings change` fails with `bad_value` | The firmware rejected the quality value; check that the board runs the current ApiHTTP build |
| `settings restored` fails | Another client changed the settings mid-run; rerun with nothing else talking to the camera |

## Related hardware suites

This script covers the agent's tool layer end to end. The firmware's own APIs
have their own suites:

| Suite | Covers | Where |
|---|---|---|
| HTTP API shell tests | every ApiHTTP route, settings, GPIO, admin | [`firmware/apps/ApiHTTP/test`](../../../firmware/apps/ApiHTTP/test/README.md) |
| BLE integration | ApiBLE camera, microphone, speaker, GPIO | [`test/host`](../../../test/host/README.md) |
| Client libraries | `ApiHttpClient` / `ApiBleClient` against a fake server | [`python-libs/tests`](../../../python-libs/tests) |
