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

Board-specific hardware enters through ports at the bottom of `core` and
`display`; which implementation answers a port is the only thing a board
changes. See [Board boundary](#board-boundary).

## File map

```
src/
├── main.cpp                   composition root: build objects, setup(), loop()
├── board/
│   ├── Bsp.h                  Board aggregate + makeBoard() contract
│   └── esp32-s3-cam/
│       ├── CameraAdapter.*    board.h pins + CameraController -> CameraPort
│       ├── DisplayAdapter.*   board.h pins + DisplayService -> DisplayPort
│       └── Bsp.cpp            makeBoard(): static adapters + reserved pins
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
│   │   ├── CameraPort.h       what the service needs from a camera
│   │   └── NullCameraPort.h   board without a camera
│   ├── DeviceIdentity/        prefix rules, id and hostname
│   ├── SystemService/         reboot and Wi-Fi reset after the reply
│   └── WifiStation/           captive portal DNS, station, setup AP
├── display/
│   ├── DisplayPort.h          four-line text screen contract
│   ├── NullDisplayPort.h      board without a screen
│   ├── DisplayCommand.*       display JSON vocabulary and validation
│   └── WifiDisplay.*          Wi-Fi lines and address persistence
└── http/
    ├── AdminRoutes/           POST /reboot, POST /wifi/reset
    ├── CameraRoutes/          capture and settings endpoints
    ├── DisplayRoutes/         POST /display/command, capabilities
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
dot-dot paths. The PlatformIO environment adds one more include path,
`../../boards/<board-name>`, which supplies `<board.h>`: the selected board's
pure-data header from `firmware/boards/` (see [Board boundary](#board-boundary)).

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

`main.cpp` is the only file that knows a board is involved, and only through
`makeBoard()`. Every other object receives its collaborators as constructor
references and constructs none of its own.

## Board boundary

A board change is not a platform change. A plain ESP32-DevKit and the
ESP32-S3-CAM share Wi-Fi, NVS, FreeRTOS, identity and the HTTP stack; what
differs is which peripherals exist, which pins they use, and how much RAM and
flash the build may assume. Only that second list goes behind the board
boundary.

The program above the boundary is one image with one `main.cpp`. The boundary
is a small set of ports — `CameraPort`, `DisplayPort` — owned by the layer that
consumes them and implemented per board. Each board also has one pure-data
header, `firmware/boards/<name>/board.h`, holding its pins and facts:

```mermaid
flowchart LR
    APP["http + core + persistence"]
    PORTS["CameraPort · DisplayPort"]
    DATA["firmware/boards/&lt;name&gt;/board.h<br/>pins · panel · reserved GPIOs"]
    S3["board esp32-s3-cam<br/>CameraAdapter · DisplayAdapter"]
    DK["board esp32-devkit<br/>NullCameraPort · NullDisplayPort"]

    APP --> PORTS
    S3 -. implements .-> PORTS
    DK -. implements .-> PORTS
    S3 --> DATA
    DK --> DATA
```

Rules:

1. **Ports are owned by the consumer and carry no platform types.**
   `core/CameraService/CameraPort.h` is included by `CameraService` and by every
   board; it includes neither `Arduino.h` nor `esp_camera.h`. A frame is a
   pointer, a length and an opaque owner handle. `CameraSettings` still crosses
   as a reference: the shared schema itself includes `Arduino.h`, which a host
   build would need split into a plain data header and a driver-enum mapping —
   the port header already forward-declares it so the interface does not depend
   on that. Pins never appear on a port: they are static board data and live
   only in that board's `board.h`.
2. **A board is a pure-data header plus an app-local adapter folder.**
   Its `board.h` holds only constants — camera pins, display pins and panel
   facts, capability flags, and the reserved-pin list derived from the same
   names. Every board uses the same header name and namespace
   (`board_profile`), selected by the environment's include path
   (`-I ../../boards/esp32-s3-cam`). Source writes `#include <board.h>` and
   never names a board; adding a board adds a folder, not an `#ifdef`. The
   classes that turn that data into a port stay in the app under
   `src/board/<name>/`, and only its `Bsp.cpp` defines `makeBoard()`:

   ```cpp
   struct Board {
       CameraPort&    camera;
       DisplayPort&   display;
       const uint8_t* reservedPins;   // straight from board.h
       uint8_t        reservedPinCount;
   };

   Board makeBoard();   // one per board, returns references to static objects
   ```

   `main.cpp` calls it once and wires the same objects in the same order on
   every board. No file outside the board folder contains a board `#ifdef` or
   a board name.
3. **Absent hardware is a Null object, not an error path.** A devkit composes
   `NullCameraPort` and `NullDisplayPort`: `present()` is false, `begin()`
   fails, capture returns an empty frame. Routes already map that to
   `503 camera_unavailable`, so the only new behaviour is that `/info` can
   report `camera: false` and a client can hide the capture UI. The wiring,
   not the route, decides whether a camera exists:

   ```cpp
   Board board = makeBoard();
   CameraService camera(board.camera);   // real or Null, same code above
   ```
4. **Interfaces only where a second implementation exists.** `CameraPort` and
   `DisplayPort` have two on day one (real hardware and Null). `GpioController`
   has one — the backend is the same ESP32 driver on both boards, only the
   exported pin list differs — so it stays concrete in `main.cpp`; only the
   reserved pin list is board data.
5. **Cross-cutting behaviour is composed, not added as flags.** A logging,
   retry or locking wrapper is a decorator around `CameraPort`; a class grows a
   new constructor argument only when a genuinely new collaborator appears.

What changes for `esp32-devkit`:

| Part | Devkit |
|---|---|
| `WifiStation`, captive portal, `DeviceIdentity` | unchanged — MAC-derived identity works on any ESP32 |
| `StorageService`, stores, NVS namespaces | unchanged — only the partition table differs |
| `CameraService`, `CameraRoutes` | unchanged code; `makeBoard()` supplies `NullCameraPort` |
| `WifiDisplay` | unchanged code; `NullDisplayPort` drops the output |
| `GpioController` | unchanged in `main.cpp`; reserved pins come from `board.h` |
| `HttpApi`, `SystemService` | unchanged |
| `firmware/boards/esp32-devkit/board.h` + `src/board/esp32-devkit/` + env | new data header and adapters, no PSRAM flags, default partitions |

The check that the boundary is real is mechanical: adding a board touches only
`firmware/boards/<name>/`, `src/board/<name>/` and `platformio.ini`. If a
`core/`, `http/` or `persistence/` file needs an edit, the port is incomplete.
A host `native` environment with fake ports is the same check in CI: if the
services compile without the ESP32 toolchain, nothing platform-specific has
leaked upward.

**Status.** `esp32-s3-cam` is implemented: its data is
`firmware/boards/esp32-s3-cam/board.h` and its adapters are in
`src/board/esp32-s3-cam/`. `CameraService` and `WifiDisplay` take the ports;
`main.cpp` only calls `makeBoard()`. `NullCameraPort` and `NullDisplayPort`
are ready for `esp32-devkit`, whose data header and adapter folder do not
exist yet.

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
| Board behind ports, not `#ifdef`s | One program runs on every board; adding a board touches only `firmware/boards/<name>/`, `src/board/<name>/` and `platformio.ini` |
| Board wiring in `firmware/boards/<name>/board.h` | One pure-data header per board name, selected by include path; no source file names a board or holds a pin |
| Null objects for absent hardware | A devkit has no camera or screen; `503` and a blank display fall out of the same contract without route branches |
| Interfaces only at a real seam | `CameraPort` and `DisplayPort` each have a real and a Null implementation; `GpioController` stays concrete in `main.cpp` |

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
- Board wiring lives only in `firmware/boards/esp32-s3-cam/board.h`: camera
  pins (OV2640; the adapter uses `CameraController::CUSTOM` + `setPin`), flash
  LED GPIO 3, OLED pins SDA 41 / SCL 42 at `0x3C`, height 64, and the
  reserved-pin list. `src/board/esp32-s3-cam/` is the only app code that
  includes `<board.h>`.
- The OLED is drawn by the shared `firmware/services/DisplayService`: four
  lines, each line text posted to its own queue in `DisplayController`, with
  per-line font, visibility and scroll. `DisplayAdapter` configures
  `DisplayService` from `board.h` and exposes it as `DisplayPort`. ApiHTTP's
  app-local `src/display/WifiDisplay` shows the station address on line 0 and
  the setup AP on line 1 by default (the lines are constructor arguments),
  leaves lines 2-3 untouched, and persists the address in NVS `net/ip`
  through the platform `StorageService`. `DisplayCommand` and `DisplayRoutes`
  expose the same `DisplayPort` to HTTP on any line 0-3; there is no line
  ownership, so Wi-Fi updates can overwrite lines 0/1 when the addresses
  change. The app pushes the address (`showStation` on connect, `showSetupAp`
  when the AP is ready) from `loop()`, so nothing reads the Wi-Fi stack from
  the display task; `main.cpp` reserves `Board::reservedPins`, which includes
  GPIO 41/42.
- The settings schema is not defined here. `firmware/services/CameraSettings`
  owns the fourteen keys, their ranges, defaults and codecs, and ApiBLE links
  the same library. The HTTP layer only chooses JSON as its encoding and maps
  failures to status codes.
- Settings are applied to the sensor first, then written to NVS by the shared
  store. A refused write is reported as `storage_failed` rather than rolled
  back, because the sensor cannot be restored to a state the user did not ask
  for; the reply says the change is live but not durable.
- The flash LED is GPIO 3 on this board (`board_profile::CAM_LED`), and the
  flash exposure pair plus all other camera settings are applied by
  `CameraAdapter`; `CameraService` holds no sensor or pin knowledge.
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
