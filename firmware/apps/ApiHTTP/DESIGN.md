# ApiHTTP design

How the firmware is put together and why. [`README.md`](README.md) is the user
guide; [`API.md`](API.md) is the wire contract.

## Layers

```
http               routes, request parsing, response writing
  -> core          camera, identity, Wi-Fi, system commands
  -> persistence   domain-specific NVS adapters
    -> platform_services   mutex, lock guard, queue, task, storage
      -> device_drivers  CameraController, StorageController
        -> hardware
```

`core` and `persistence` sit side by side, not in a chain: `persistence`
depends on `core` value types such as `CameraSettings`, and never the reverse.
A file belongs in `core` if it would still make sense with a different
transport and a different storage.

Dependencies otherwise point one way only. A layer may use the layer below it
and must never reach back up. That is what keeps the camera service free of
HTTP types and the route modules free of NVS calls.

## File map

```
src/
├── main.cpp                   composition root: build objects, setup(), loop()
├── platform_services/
│   ├── AutoLock/              scope guard; moved-from is inert
│   ├── MessageQueue/          fixed-capacity FreeRTOS queue, POD only
│   ├── Mutex/                 one FreeRTOS mutex
│   ├── StorageService/        the only NVS entry point
│   └── WorkerTask/            one FreeRTOS task
├── persistence/
│   ├── CameraSettingsStore/   namespace "cam"
│   └── DeviceIdentityStore/   namespace "dev"
├── core/
│   ├── CameraSettings/        value type, text codec, clamping
│   ├── CameraService/         capture, settings, RAII Frame
│   ├── DeviceIdentity/        prefix rules, id and hostname
│   ├── SystemService/         reboot and Wi-Fi reset after the reply
│   └── WifiStation/           captive portal DNS, station, setup AP
└── http/
    ├── AdminRoutes/           POST /reboot, POST /wifi/reset
    ├── CameraRoutes/          capture and settings endpoints
    ├── HttpApi/               owns WebServer, wires every module
    ├── HttpReply/             response writing, common headers
    ├── IdentityRoutes/        GET/POST /config
    ├── InfoRoutes/            GET /info
    ├── PortalRoutes/          redirect the OS connectivity probes
    ├── Router/                fixed route table, Request view
    └── WebPage/               dashboard HTML
```

Include paths are rooted at `src/`, so a file says
`#include "core/CameraService/CameraService.h"` rather than using relative
dot-dot paths.

## Composition

```mermaid
flowchart TB
    MAIN["main.cpp — setup() / loop()"]
    HTTP["HttpApi"]
    ROUTER["Router + HttpReply"]

    subgraph Routes
        CAMR["CameraRoutes"]
        INFOR["InfoRoutes"]
        IDR["IdentityRoutes"]
        ADMR["AdminRoutes"]
    end

    subgraph Core
        CAM["CameraService"]
        CAMSET["CameraSettings"]
        ID["DeviceIdentity"]
        WIFI["WifiStation"]
        SYS["SystemService"]
    end

    subgraph Persistence
        CSS["CameraSettingsStore"]
        DIS["DeviceIdentityStore"]
    end

    subgraph Platform
        MUT["Mutex + AutoLock"]
        MQ["MessageQueue"]
        WT["WorkerTask"]
        SS["StorageService"]
    end

    DRV["CameraController"]
    STORE["StorageController"]

    MAIN --> HTTP
    MAIN --> ID
    MAIN --> WIFI
    MAIN --> CAM
    MAIN --> CSS
    MAIN --> DIS
    MAIN --> SYS

    HTTP --> ROUTER
    HTTP --> CAMR
    HTTP --> INFOR
    HTTP --> IDR
    HTTP --> ADMR

    CAMR --> CAM
    CAMR --> CSS
    INFOR --> CAM
    INFOR --> WIFI
    INFOR --> ID
    IDR --> ID
    IDR --> DIS
    ADMR --> SYS

    CAM --> CAMSET
    CAM --> MUT
    CAM --> DRV
    SYS --> MQ
    SYS --> WT
    CSS --> SS
    DIS --> SS
    SS --> STORE
```

## Capture pipeline

The one rule that makes stills safe: **a camera buffer is only released by the
object that owns it, and that object also holds the capture mutex.**

```mermaid
sequenceDiagram
    participant Host
    participant CameraRoutes
    participant CameraService
    participant Driver as CameraController
    participant Reply as HttpReply

    Host->>CameraRoutes: GET /camera/capture?flash=1
    CameraRoutes->>CameraService: acquire(flash=true)
    CameraService->>CameraService: AutoLock(mutex, 500 ms)
    CameraService->>Driver: flashOn(), wait 150 ms
    CameraService->>Driver: capture()
    CameraService->>Driver: flashOff()
    CameraService-->>CameraRoutes: Frame (buffer + lock)
    CameraRoutes->>Reply: jpeg(frame.data(), frame.length())
    Reply-->>Host: 200 image/jpeg (straight from PSRAM)
    CameraRoutes->>CameraService: Frame destroyed
    CameraService->>Driver: release(buffer)
    CameraService->>CameraService: unlock
```

Consequences, in order of importance:

1. **No copy of the JPEG.** `HttpReply::jpeg()` sets `Content-Length` and streams
   the camera buffer to the socket.
2. **A route cannot leak.** Early return, error path or client disconnect all
   destroy the `Frame`, which releases the buffer and then unlocks. The
   destructor body runs before member destructors, so the buffer is returned
   while the lock is still held.
3. **Settings cannot race a capture.** `applySettings()` takes the same mutex,
   so a resolution change waits for an in-flight transfer.
4. **A slow client holds the lock.** Acceptable for stills; a video stream needs
   a separate task and a different ownership model.

`acquire()` reports why it failed instead of returning a null pointer:
`NotReady` (camera never initialised), `Timeout` (lock not available in 500 ms,
`CameraService::CAPTURE_TIMEOUT_MS`) and `Failed` (the sensor returned nothing).
Routes map the first two to `503 camera_unavailable` and the last to
`500 capture_failed`.

## Reboot pipeline

```mermaid
sequenceDiagram
    participant Host
    participant AdminRoutes
    participant SystemService
    participant Queue as MessageQueue
    participant Worker as WorkerTask
    participant Chip as ESP32

    Host->>AdminRoutes: POST /reboot
    AdminRoutes->>SystemService: requestReboot()
    SystemService->>Queue: push(Reboot, wait=0)
    AdminRoutes-->>Host: 200 "rebooting"
    Queue->>Worker: pop()
    Worker->>Worker: wait 250 ms (let TCP flush)
    Worker->>Chip: ESP.restart()
```

`POST /wifi/reset` uses the same path with `SystemCommand::WifiReset`, which
calls `WifiStation::resetCredentials()` before restarting.

A full queue makes `push` return false, and the route answers `503 busy` with
`Retry-After: 1`. Silently dropping a reboot request would look like success.

## Why a queue instead of `delay(); ESP.restart();`

The handler would block the HTTP worker for the whole grace period and the
client would usually see a dropped connection instead of `rebooting`. The queue
also gives the app one place to add OTA and factory reset later.

## Platform services

These are app-local wrappers, not `firmware/services/` libraries: they are
generic, have no domain knowledge and no `library.json`.

| Type | Job | Notable rule |
|---|---|---|
| `Mutex` | one FreeRTOS mutex | `lock(wait)` returns false on timeout |
| `AutoLock` | scope guard | move-only; a moved-from or timed-out guard owns nothing |
| `MessageQueue<T>` | fixed queue of plain values | `static_assert` rejects types with destructors, which prevents double frees from byte copies |
| `WorkerTask` | one pinned task | `stop()` deletes the task unless it is the caller |
| `StorageService` | typed NVS reads and writes | getters return false on a missing key; setters return the real NVS result |

`AutoLock` matters most. A moved-from guard that still unlocked would release a
mutex it does not own, so the move constructor nulls the source, and a guard
whose `lock()` timed out is inert by construction.

## Storage

`StorageService` validates names before NVS can truncate them (15 characters for
both namespace and key) and composes `StorageController`. It exists because
`StorageController::get(key, default)` cannot distinguish a missing key from a
stored default, and because a failed write must be reportable as
`500 storage_failed` instead of disappearing.

| Namespace | Owner | Keys |
|---|---|---|
| `cam` | `CameraSettingsStore` | `size`, `quality`, `brightness`, `contrast`, `saturation`, `effect`, `vflip`, `hflip`, `wb` |
| `dev` | `DeviceIdentityStore` | `prefix` |

Wi-Fi credentials are stored by `WiFiManager` in its own namespace. Nothing else
is persisted: no frames, no logs, no schema version (add one inside the owning
store if a key format ever changes).

`CameraSettingsStore::load()` starts from a default-constructed `CameraSettings`,
reads only the keys that exist, and then calls `sanitize()`. A missing key keeps
its default; a corrupt value is clamped, not applied.

## Identity

```mermaid
flowchart LR
    P["prefix (NVS 'dev', default CAM)"] --> ID["id = PREFIX-SUFFIX"]
    M["WiFi.macAddress() last 3 bytes"] --> ID
    ID --> H["hostname = lower-case id"]
    H --> D["DHCP hostname"]
    ID --> X["X-Camera-Id header"]
```

The MAC is the only source of uniqueness, so two boards can never collide. Only
the prefix is user-editable, which is why `POST /config` requires a reboot: the
hostname is set while connecting.

## Boot order

`main.cpp` builds objects in dependency order and calls:

0. `WiFi.mode(WIFI_STA)` — the MAC address reads as all zeros until the Wi-Fi
   driver is initialised, and the camera ID is derived from that MAC
1. `identityStore.begin()` then `identity.begin(loadPrefix())`
2. `wifi.begin(id, hostname)` — the setup portal runs here on first boot, then
   the always-on setup access point starts
3. `cameraStore.begin()` — opens the NVS namespace every camera route uses
4. `system.begin()` — the admin routes need its command queue
5. `http.begin()` — which also refreshes the camera ID used by the router.
   The log line `ApiHTTP ready` is printed here, after `_server.begin()`
6. `camera.begin()`, then `camera.applySettings(load())`; the log line
   `Camera ready` follows

HTTP starts before the camera on purpose. The control plane is useful on its
own, and a slow, hung or failed sensor init must not make the whole board
unreachable. A camera failure is not fatal: `/info`, `/config` and `/reboot`
keep working and only `/camera/capture` answers `503`. During the brief window
while the sensor initialises, `/camera/settings` reads the stored values and a
write answers `503 camera_unavailable`, which is retryable.

## Reaching the camera

The station address comes from DHCP, so it is decided per site and can change
after a reboot. The firmware therefore keeps a second way in: the always-on
setup access point at `WifiStation::SETUP_AP_IP` (192.168.4.1).

### Why the access point stays on

The board cannot rely on the site network at all: a guest network may isolate
clients, a router may be locked, and nobody may be able to reserve an address.
The setup network is the one entry point that needs nothing from the site, so it
starts after `autoConnect()` returns and stays up for the life of the process.

Starting it only on first boot would not help, because the failure that matters
is a camera that *did* join once and now has an unknown address.

The cost is radio time. Station and access point share one transceiver, so a
connected client cuts capture throughput and the access point follows the
station's channel.

### Why the setup network is a captive portal

Joining a network is not the same as using it. A phone checks for internet
before it treats a network as connected: it asks a fixed name such as
`captive.apple.com` and expects a known page back. With no resolver on the
setup network that check simply fails, and the phone shows "no internet" with
nothing to tap.

Two pieces make it work:

1. `WifiStation` starts a `DNSServer` when the access point starts, answering
   every name with `SETUP_AP_IP`. The phone's probe therefore reaches the board.
2. `PortalRoutes` answers the five probe paths with `302` and
   `Location: http://<request Host>/`, which is the signal every OS interprets
   as "sign in here". The sheet opens the dashboard.

Only those five paths change behaviour; unknown paths still return 404, so the
error contract in `API.md` is unchanged.

The board logs AP client joins and leaves with the 802.11 reason code, and the
channel the access point inherited:

```
AP: "CAM-4015F0-Setup" on channel 11
AP: client AA:BB:CC:DD:EE:FF joined (aid=1)
AP: client AA:BB:CC:DD:EE:FF left (reason=15)
```

Reason `15` is a four-way handshake timeout, which means the password was wrong
or the radio gave up. `/info` exposes the same state as `ap_clients` and
`channel`.

### Why `ap_ip` is in `/info`

The setup address is a constant in the firmware, but a board whose access point
failed to start must not advertise `192.168.4.1` as if it worked. `/info`
reports the real `WiFi.softAPIP()`, or `0.0.0.0` when the access point did not
start, so a host can tell "not started" from "not reachable".

Where the site network blocks client-to-client traffic, the setup access point
or a DHCP reservation is the only way in.

## Decisions

| Decision | Reason |
|---|---|
| `key=value` text, not JSON | No JSON library in firmware, ~120-byte bodies, one parser for settings and identity |
| No ArduinoJson | Nine flat fields fit in one `snprintf` |
| Plain `WebServer`, not an async server | One lock, one writer, and the RAII frame guarantee stays simple |
| On-demand capture, no background task | Stills only; a policy of "always keep the newest frame" would need its own buffer lifetime rules |
| `HttpReply` writes inside the handler | Keeps the owning `Frame` alive exactly as long as the socket needs it |
| Portal without a timeout | A camera that cannot join has no other job; a timeout turns one bad boot into a restart loop |
| Portal DNS on the setup AP | A joined device asks its connectivity-check name before it opens a sign-in sheet; resolving every name to `SETUP_AP_IP` makes that check reach the board, and `PortalRoutes` turns it into a redirect |
| `WiFi.setSleep(false)` | Removes 100–300 ms of per-request latency that modem sleep adds |
| No authentication | Trusted local network in v1. `X-Camera-Id` is identity, not security |
| Always-on setup access point | The station address is assigned per site, so `192.168.4.1` is the only entry point that needs nothing from the network |
| Access point password from the id | Printable on a label and stored nowhere; it stops an accidental join, not a deliberate one |
| Reconnect logging in `loop()` | The address was printed once at boot, so a silent reconnect left a stale address looking like a dead camera |
| No MJPEG streaming | One worker cannot serve stills while a stream handler loops; streaming needs a dedicated task |

## Known limits

- One request at a time. A second capture waits; total time is roughly double.
- A capture blocks the HTTP worker for about 100–300 ms.
- `GET /camera/capture` with `flash=1` blocks for an extra
  `CameraService::FLASH_WARMUP_MS` (150 ms).
- Settings are written to NVS on every successful `POST`, so they are
  user-driven, not periodic.
- The camera needs PSRAM (`qio_opi` + `opi` in `platformio.ini`).
- The pioarduino platform is pinned to `55.03.313`: the newest Arduino 3.3.x
  release, and the first that accepts the Python 3.14/3.15 that Homebrew's
  PlatformIO runs on. Older `55.03.x` releases stop at Python 3.13, which is
  why the whole repository moved to this pin.
- The OLED is drawn by the shared `firmware/services/DisplayService`: four
  lines, each line text posted to its own queue in `DisplayController`, with
  per-line font, visibility and scroll. ApiHTTP's app-local
  `src/display/WifiDisplay` decides which lines show the title, station
  address and setup AP and persists the address in NVS `net/ip` through the
  platform `StorageService`. The app pushes the address (`showStation` on
  connect, `showSetupAp` when the AP is ready) from `loop()`, so nothing reads
  the Wi-Fi stack from the display task; main reserves GPIO 41/42.
- The settings schema is not defined here. `firmware/services/CameraSettings`
  owns the fourteen keys, their ranges, defaults and codecs, and ApiBLE links
  the same library. The HTTP layer only chooses JSON as its encoding and maps
  failures to status codes.
- Settings are applied to the sensor first, then written to NVS by the shared
  store. A refused write is reported as `storage_failed` rather than rolled
  back, because the sensor cannot be restored to a state the user did not ask
  for; the reply says the change is live but not durable.
- The flash LED is GPIO 3 on this board, from the `NULLLAB_ESP32S3_CAM` preset.
- `size` is stored as a `CameraController::FrameSize` number. Arduino core 3.x
  inserted two sizes into the esp32-camera enum, so `CameraSettingsStore` shifts
  a value written by the core 2.x build once and records that in `size_rev`.
  Everything else is stored by name or by an unchanged value.
- Station and setup access point share one radio, so captures slow down while a
  client is joined to `<id>-Setup`.
- The address comes from DHCP, so a host must read it from the serial log, the
  router's client list, or `http://192.168.4.1/info` after joining `<id>-Setup`.

## Extending

- **New endpoint:** add a routes class under `http/`, register it in
  `HttpApi::begin()`. `Router` keeps routes in a growable vector and freezes it
  after `begin()`, so there is no slot count to maintain; a route registered
  too late is logged and rejected.
- **New setting:** add the field to the shared `CameraSettings` with its default,
  then teach the codec (`applyKey`, both encoders), `sanitize()` and
  `CameraSettingsStore::save()`. ApiBLE gets it for free.
- **New persisted value:** add a store under `persistence/` that owns its
  namespace. Do not put raw NVS calls in a route or a service.
- **OTA or factory reset:** add a `SystemCommand` value and handle it in
  `SystemService::_run()`.
