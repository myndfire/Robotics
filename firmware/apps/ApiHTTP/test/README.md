# ApiHTTP hardware tests

Shell scripts that exercise a **running** camera over HTTP (Hypertext Transfer
Protocol, the request/response protocol your browser uses). They check the
promises in [`../API.md`](../API.md) against real hardware, so they catch the
problems a compiler cannot: a route that returns the wrong status, a header
that went missing, or a settings update that half-applies.

These are not C++ unit tests. PlatformIO's `pio test` does not run them, and
compiling the app is still required before flashing.

Only this app answers on port 80 (`HttpApi::PORT`). If the board is flashed
with ApiBLE, MicrophoneDemo or SpeakerDemo, every script here fails exactly as
it would against a board that is switched off. Flash ApiHTTP first.

## Before you start

- A board flashed with this app, powered, and connected to the same network as
  your computer.
- The camera's IP (Internet Protocol) address. The serial log prints it at
  boot, the router's DHCP (Dynamic Host Configuration Protocol) client list
  shows it, and the setup network reports it: join `CAM-xxxxxx-Setup` and open
  `http://192.168.4.1/info`.
- `curl`, which macOS ships.
- `python3`, used to parse the `/info` JSON (JavaScript Object Notation).
  macOS ships it.

Do not use `ping` to check the camera. The board does not answer ICMP (Internet
Control Message Protocol, the message `ping` sends), so it reports
`100.0% packet loss` even when the camera is working. Use `curl` instead.

## Steps

Follow these in order. Each step says what success looks like.

**1. Flash the app**

```bash
cd firmware/apps/ApiHTTP
pio run --target upload
```

Success: the last line reads `[SUCCESS]`, the board resets, and the serial log
reaches `ApiHTTP ready`. Port 80 is open from that line on; `Camera ready`
follows once the sensor has initialised.

**2. Find the camera's address**

Read it from the serial log at boot. Without a serial console, use the router's
DHCP client list, or join `CAM-xxxxxx-Setup` (password `cam-xxxxxx`, the camera
id in lower case) and open `http://192.168.4.1/info`. If the serial monitor
looks empty, `../tools/monitor.py` resets the board and replays the boot log.

Success: `curl http://<address>/info` prints one JSON object that starts with
`{"id":"CAM-`.

**3. Confirm the camera answers**

Substitute the address you found in step 2:

```bash
cd firmware/apps/ApiHTTP/test
./00-connect.sh http://192.168.1.140
```

Success: the last line reports `0 failed, 0 skipped`. If it does not, stop and
read [When nothing answers](#when-nothing-answers). The other scripts only add
noise while the camera is unreachable.

**4. Set the address once (optional)**

```bash
export APIHTTP_BASE=http://192.168.1.140
```

Each script takes the address as its first argument, then `APIHTTP_BASE`, then
the fallback `DEFAULT_BASE` from `lib.sh` (`http://192.168.1.42`). That fallback
is an example address, not your camera.

**5. Run the read-only suite**

```bash
./run_all.sh
```

Success: `11 scripts passed, 0 failed, 3 skipped`. The skipped scripts are the
destructive ones you opt into in step 6. The run ends with `90-factory-settings.sh`, so
the camera is back on factory settings when it finishes.

Before every test, `run_all.sh` runs `test_setup.sh`, which puts all fourteen
camera settings back on their documented defaults. To run one test script on
its own, do the same first so it starts from a known state:

```bash
./test_setup.sh http://192.168.1.140
```

**6. Opt into the destructive scripts**

Use the same address here:

```bash
APIHTTP_ALLOW_DESTRUCTIVE=1 ./60-identity.sh http://192.168.1.140
APIHTTP_ALLOW_DESTRUCTIVE=1 ./70-admin.sh    http://192.168.1.140
```

Success: `45-settings-persist.sh`, `60-identity.sh` and `70-admin.sh` end with
`0 failed, 0 skipped`; `70-admin.sh` ends with `1 skipped` unless you also set
`APIHTTP_ALLOW_WIFI_RESET=1`. Read [Destructive scripts](#destructive-scripts)
before you run any of them.

`40-settings-write.sh` does **not** restore anything: it leaves the camera on
the values it last set, and prints a note saying so. That is deliberate. A
setting change is a real change, and pretending otherwise hides what the
firmware does. Set anything you care about back with another `POST`, or look at
`GET /camera/settings` to see the current values.

`50-settings-errors.sh` changes nothing (every request in it is rejected), and
`60-identity.sh` puts the original name back and says so. The scripts write no
files outside a temporary directory.

## Reading the output

| Line | Meaning |
|---|---|
| `PASS` | the camera answered and the check held |
| `FAIL` | the camera answered, but the status or value was wrong |
| `SKIP` | the script needed an opt-in flag you did not set |
| `X passed, Y failed, Z skipped` | summary line, always last |

A request that never reaches the camera becomes status `000` (`lib.sh`, `req`).
`init()` checks reachability first and stops with one message, so an unreachable
camera does not print a page of failures. A request that fails in the middle of
a run is retried once, then reported as a normal `FAIL`.

## How these scripts are written

Every script opens with the same header sections, so you can read one file and
know what it does without opening the firmware:

| Section | Answers |
|---|---|
| WHAT IT CHECKS | the numbered behaviours, in plain English |
| WHY IT MATTERS | the real-world failure it would catch |
| WHAT IT CHANGES | nothing, live settings, NVS, or a reboot |
| PRE-CONDITIONS | board reachable, flags required |
| RUN | both invocation forms (argument and `APIHTTP_BASE`) |
| SUCCESS | the expected last line and exit code |
| LEAVES BEHIND | the state the next script starts from |
| RELATED | which scripts to run before or after |

`lib.sh` starts with a helper index: lifecycle, requests, JSON helpers and
assertions. Keep both conventions when you add a script — they are the reason a
failure reads like a sentence instead of a stack trace.

## What each script covers

| Script | Checks | Changes the camera |
|---|---|---|
| `test_setup.sh` | Reads the defaults from `/camera/params`, applies all fourteen settings, verifies the read-back | **resets all camera settings** |
| `00-connect.sh` | Reachability, `X-Camera-Id`, `Cache-Control: no-store`, headers on a 404 | no |
| `10-info.sh` | All thirteen `/info` fields, ranges, `ap_ip` is the fixed setup address, id matches the header, `uptime_ms` advances | no |
| `15-portal.sh` | The five captive-portal probes redirect to the dashboard, `/` still HTML, unknown paths still 404 | no |
| `20-capture.sh` | JPEG magic bytes, `Content-Length`, cache-buster, flash, two captures at once | no |
| `30-settings-read.sh` | The JSON envelope, fourteen keys in firmware order, values in range, matching params schema | no |
| `35-factory-settings.sh` | `POST /camera/factory_settings` stores factory values, leaves runtime values untouched; optional reboot proof | **changes the stored factory values** |
| `40-settings-write.sh` | JSON one key, two keys, exposure keys, round-trip body, text fallback, range edges | **keeps the new settings** |
| `45-settings-persist.sh` | A change survives a reboot, proving NVS persistence | **reboots the board** |
| `50-settings-errors.sh` | `unknown_key`, `bad_value`, `bad_request`, and atomicity | no |
| `60-identity.sh` | `/config`, prefix rules, upper-casing, reboot flag | renames, then restores |
| `70-admin.sh` | `POST /reboot`, recovery, uptime reset, `POST /wifi/reset` | **reboots the board** |
| `75-gpio.sh` | GPIO capabilities, state, validation, camera-pin reservation, set/get/timed on a free pin | drives one free pin |
| `80-errors.sh` | 404 for unknown paths, wrong methods and deep paths | no |
| `90-factory-settings.sh` | Every setting back to its factory value, and the params schema advertises the same values | **sets all settings** |

`shutter/shutter.sh` is a standalone experiment, not part of `run_all.sh`. It
turns AEC off, captures at shutter 100, 200 and 300, and saves
`shutter-100.jpg`, `shutter-200.jpg` and `shutter-300.jpg` in `shutter/` with a
brightness comparison. Run `./test_setup.sh <url>` first, then:

```bash
./shutter/shutter.sh http://192.168.1.140
```

`brightness/brightness.sh` is the same kind of standalone experiment for the
`brightness` setting. It keeps manual exposure fixed, captures at brightness
`-2`, `-1`, `0`, `1`, and `2`, and saves `brightness-*.jpg` in `brightness/`
with a brightness comparison and its own README. Run `./test_setup.sh <url>`
first, then:

```bash
./brightness/brightness.sh http://192.168.1.140
```

`flash_gain/flash_gain.sh` tests the flash exposure path: it pins all fourteen
settings with only `flash_gain` varying (`0` through `30`), turns the flash on
for each capture, saves `flash-gain-*.jpg` in `flash_gain/`, and prints the
same comparison table. Run `./test_setup.sh <url>` first, then:

```bash
./flash_gain/flash_gain.sh http://192.168.1.140
```

Each standalone experiment sends and verifies all fourteen settings explicitly,
so it does not depend on values left by an earlier test, and its README lists
the exact fixed values and the one variable it changes.

`90-factory-settings.sh` runs last, so a full suite leaves the camera on its documented
defaults. Run it on its own any time a previous session left odd values:

```bash
./90-factory-settings.sh http://192.168.1.140
```

Run one script alone when you are chasing a single failure:

```bash
./20-capture.sh http://192.168.1.140
```

## When nothing answers

The script stops before its first check, prints `Nothing answered at
<address> after six tries`, and exits `1`. Work through these in order,
cheapest first.

**1. Is the board running ApiHTTP?** Only this app opens port 80. ApiBLE and
the demo apps do not, so a board flashed with one of them refuses the
connection like an unplugged board. That includes a board flashed for BLE work:
reflash ApiHTTP with step 1 of [Steps](#steps).

**2. Did the board just restart?** An upload resets the chip. The serial log
prints `Wi-Fi connected: <ip>` before the HTTP server starts, so the address
alone is too early: wait for `ApiHTTP ready` (`src/main.cpp`), which is printed
after `http.begin()`. Until then port 80 refuses the connection within a
millisecond, which `curl` reports as `Couldn't connect to server`. Each script
keeps trying for about ten seconds, which covers a reboot.

**3. Is the address still current?** A restart can change the DHCP lease. Check
which device holds the address:

```bash
arp -an | grep 192.168.1.140
```

The camera's MAC (Media Access Control) address ends with the id suffix, so
`CAM-4015F0` belongs to a MAC ending `40:15:f0`. No entry means the address is
free, or belongs to another device.

**4. Is it on this network?** Join `CAM-xxxxxx-Setup` and open
`http://192.168.4.1/info`. If that answers, the board is alive but holds a
different address, or the two networks are separate — guest Wi-Fi usually
isolates its clients from each other.

**5. Is your terminal allowed on the local network?** macOS grants local network
access per app: a browser you allowed months ago keeps working while `curl` in
a new terminal is blocked, failing with `No route to host` even though
`curl http://127.0.0.1` still answers. Enable your terminal under System
Settings → Privacy & Security → Local Network, then quit and reopen it.

**6. Is the link strong?** `/info` reports `rssi` (received signal strength) in
dBm; a large negative value means a weak signal, and weak links drop requests.
Move the board closer to the router, and check its power supply. The camera
module draws 200–400 mA
([`CameraController/README.md`](../../../device_drivers/CameraController/README.md)),
so a marginal USB port can brown out in the middle of a request.

The serial log is the fastest evidence: it prints the address at boot and again
whenever Wi-Fi reconnects. If the monitor shows nothing because it attached
after boot, `../tools/monitor.py` resets the board and prints the boot log again.

## Destructive scripts

`45-settings-persist.sh`, `60-identity.sh` and `70-admin.sh` are skipped unless
you opt in, because they reboot the board or change its name:

```bash
# Prove a settings change survives a reboot
APIHTTP_ALLOW_DESTRUCTIVE=1 ./45-settings-persist.sh http://192.168.1.140

# Rename the camera and change it back
APIHTTP_ALLOW_DESTRUCTIVE=1 ./60-identity.sh http://192.168.1.140

# Reboot, then confirm it comes back
APIHTTP_ALLOW_DESTRUCTIVE=1 ./70-admin.sh http://192.168.1.140

# Also erase the Wi-Fi credentials; the board restarts into the setup portal
APIHTTP_ALLOW_DESTRUCTIVE=1 APIHTTP_ALLOW_WIFI_RESET=1 \
    ./70-admin.sh http://192.168.1.140
```

Do not set `APIHTTP_ALLOW_WIFI_RESET=1` casually. It erases the saved Wi-Fi
credentials, and the board comes back as `CAM-xxxxxx-Setup` until you enter
them again.

## When the address changes

`POST /reboot` and `POST /wifi/reset` restart the board, and the router may
hand out a different address. If `70-admin.sh` reports that the board did not
come back, read the new address from the serial log and rerun with it:

```bash
APIHTTP_ALLOW_DESTRUCTIVE=1 ./70-admin.sh http://192.168.1.20
```

If the monitor was attached too late to capture the boot line, `../tools/monitor.py`
resets the board and prints it again.

## Exit codes

| Code | Meaning |
|---|---|
| `0` | every check passed |
| `1` | at least one check failed |
| `2` | `curl` is missing from `PATH` |
| `77` | skipped on purpose (destructive) |

`run_all.sh` returns `1` if any script failed, and lists which ones.
