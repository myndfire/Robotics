# Firmware Architecture

This document describes how the ESP32-S3 firmware in `firmware/` is structured, how
apps, services, and drivers compose, and how the **ApiBLE** reference application is
designed internally. It is a design document, not an API reference — see
[`README.md`](README.md), [`apps/README.md`](apps/README.md),
[`services/README.md`](services/README.md), and
[`device_drivers/README.md`](device_drivers/README.md) for per-directory usage.
For setup, wiring, and tests, see
[`apps/ApiBLE/README.md`](apps/ApiBLE/README.md),
[`apps/ApiBLE/PROTOCOL.md`](apps/ApiBLE/PROTOCOL.md), and
[`device_drivers/HARDWARE.md`](device_drivers/HARDWARE.md).
The HTTP sibling has its own design: [`apps/ApiHTTP/DESIGN.md`](apps/ApiHTTP/DESIGN.md).

## Contents

1. [Design principles](#design-principles)
2. [Platform layers](#platform-layers)
3. [Build and composition model](#build-and-composition-model)
4. [Execution model](#execution-model)
5. [ApiBLE reference application](#apible-reference-application)
6. [Boot sequence](#boot-sequence)
7. [BLE service map](#ble-service-map)
8. [Camera pipeline](#camera-pipeline)
9. [Microphone pipeline](#microphone-pipeline)
10. [Speaker pipeline](#speaker-pipeline)
11. [GPIO pipeline](#gpio-pipeline)
12. [Configuration pipeline](#configuration-pipeline)
13. [Queueing model](#queueing-model)
14. [Concurrency and resources](#concurrency-and-resources)
15. [Persistence map](#persistence-map)
16. [Constraints and extension points](#constraints-and-extension-points)
17. [Source map](#source-map)

## Design principles

- **One image runs.** Only an app under `firmware/apps/` is flashed and executed.
  Services and device drivers are libraries linked into that image at build time.
- **Layered dependencies.** Apps compose services and drivers; services compose
  drivers; drivers touch hardware.
- **One responsibility per library.** Camera capture, NVS persistence, display,
  ADC, LEDs, relays, and sensors each live in their own driver.
- **Text protocols where possible.** ApiBLE uses CSV-style `key=value` commands
  and JSON metadata so hosts are not tied to a binary wire format.
- **Settings survive resets.** Persistent state lives in ESP32 NVS through
  `StorageController`.
- **BLE-first for the reference app.** ApiBLE exposes camera, GPIO, and generic
  configuration over a single BLE server.

## Platform layers

```mermaid
flowchart TB
    subgraph Host["Host (laptop)"]
        AGENT["camera_agent"]
        TESTS["test/host"]
        LIBS["python-libs<br/>ApiBleClient"]
    end

    subgraph Device["ESP32-S3 — one flashed app image"]
        subgraph Apps["Apps — flashable"]
            MAIN["main.cpp<br/>setup() / loop()"]
        end

        subgraph Services["Service libraries — optional"]
            MM["MoistureMonitor"]
            TCC["TimedCycleController"]
            SD["StatusDashboard"]
        end

        subgraph Drivers["Device drivers — hardware abstraction"]
            CAM["CameraController"]
            MIC["MicrophoneController"]
            SPK["SpeakerController"]
            STO["StorageController"]
            DIS["DisplayController"]
            ADC["AdcController"]
            LED["LedRGBController"]
            MSC["MoistureSensorController"]
            REL["RelayController"]
        end

        HW["Hardware<br/>camera · I2S mic · I2S speaker · GPIO · I2C OLED · relay · sensors"]
    end

    AGENT -->|"BLE"| MAIN
    TESTS -->|"BLE / serial"| MAIN
    LIBS -.->|"BLE / serial"| MAIN

    MAIN -->|"links if used"| Services
    Services -->|"links"| Drivers
    MAIN -->|"links"| Drivers
    Drivers --> HW
```

Only the `Apps` layer is uploaded. The dashed host links are optional clients
used for testing and automation; the firmware is usable without them.

Board wiring data lives outside the libraries, in
`firmware/boards/<name>/board.h`: pure constants for pins, panel and reserved
GPIOs, one folder per board name, selected by an include path in the app's
PlatformIO environment. Drivers stay generic; ApiHTTP's board adapters under
`apps/ApiHTTP/src/board/esp32-s3-cam/` are the only app code that reads the
header (see [`apps/ApiHTTP/DESIGN.md`](apps/ApiHTTP/DESIGN.md)). For a
step-by-step guide to adding a board, see
[`BoardSupportConfiguration.md`](BoardSupportConfiguration.md).

## Build and composition model

Each app is a standalone PlatformIO project. It declares where libraries live
with `lib_extra_dirs`, then imports only what its `main.cpp` needs:

```ini
; firmware/apps/<App>/platformio.ini
lib_extra_dirs =
    ../../services
    ../../device_drivers
```

Both also use the shared settings schema in `services/CameraSettings`, which
keeps the HTTP and BLE camera APIs identical:

```ini
lib_extra_dirs =
    ../../device_drivers
    ../../services
```

`ApiBLE` and `ApiHTTP` are otherwise narrow — they link device drivers only:

```ini
lib_extra_dirs = ../../device_drivers
```

### App → service composition

| App | Services used | Drivers of note |
|---|---|---|
| `ApiBLE` | none (app-local BLE modules) | `CameraController`, `MicrophoneController`, `SpeakerController`, `StorageController` |
| `ApiHTTP` | none (app-local HTTP modules) | `CameraController`, `StorageController` |
| `MoistureMonitorDemo` | `MoistureMonitor` | `MoistureSensorController`, `DisplayController`, `StorageController` |
| `TimedCycleControllerDemo` | `TimedCycleController` | `RelayController`, `DisplayController`, `StorageController` |
| `StatusDashboardDemo` | `StatusDashboard` | `DisplayController` |
| `MoisturePump` | `MoistureMonitor`, `TimedCycleController` | `MoistureSensorController`, `RelayController`, `DisplayController`, `StorageController` |
| `StatusPanel` | `StatusDashboard` | `DisplayController`, `LedRGBController` |
| `MultiSensor` | none | `AdcController`, `DisplayController` |
| `MicrophoneDemo` | none | `MicrophoneController` |
| `SpeakerDemo` | none | `SpeakerController` |

```mermaid
flowchart LR
    subgraph AppLayer["Apps"]
        API["ApiBLE"]
        HTTPAPP["ApiHTTP"]
        MMD["MoistureMonitorDemo"]
        TCD["TimedCycleControllerDemo"]
        SDD["StatusDashboardDemo"]
        MP["MoisturePump"]
        SP["StatusPanel"]
        MS["MultiSensor"]
        MD["MicrophoneDemo"]
        SPD["SpeakerDemo"]
    end

    subgraph SvcLayer["Services"]
        MM["MoistureMonitor"]
        TCC["TimedCycleController"]
        SD["StatusDashboard"]
    end

    subgraph DrvLayer["Device drivers"]
        CAM["CameraController"]
        MIC["MicrophoneController"]
        SPK["SpeakerController"]
        STO["StorageController"]
        DIS["DisplayController"]
        ADC["AdcController"]
        LED["LedRGBController"]
        MSC["MoistureSensorController"]
        REL["RelayController"]
    end

    EXT["External libraries<br/>U8g2 · WiFiManager · Adafruit NeoPixel"]

    API --> CAM
    API --> STO
    HTTPAPP --> CAM
    HTTPAPP --> STO
    MMD --> MM
    TCD --> TCC
    SDD --> SD
    MP --> MM
    MP --> TCC
    SP --> SD
    SP --> LED
    MS --> ADC
    MS --> DIS
    MD --> MIC
    SPD --> SPK

    MM --> MSC
    MM --> DIS
    MM --> STO
    TCC --> REL
    TCC --> DIS
    TCC --> STO
    SD --> DIS

    DIS --> EXT
    LED --> EXT
```

External libraries are resolved by PlatformIO from each library's
`library.json` and from app-level `lib_deps`; they are not vendored in this
repository. ApiHTTP adds `WiFiManager` through `lib_deps`.

## Execution model

- **Runtime:** Arduino-ESP32 framework on the ESP32-S3, with FreeRTOS tasks and
  the `BLEDevice` / `BLEServer` API. Arduino core 3.x implements that API on
  NimBLE; core 2.x used Bluedroid. ApiBLE compiles against both.
- **Entry points:** `setup()` initializes hardware and services; `loop()` runs
  continuously and, in ApiBLE, polls the USB-CDC serial CLI.
- **Libraries:** service and driver code is statically linked into the app
  image. Nothing in `services/` or `device_drivers/` is flashed on its own.
- **Persistence:** NVS partitions are accessed through `StorageController`,
  which wraps `Preferences`.
- **Transport:** ApiBLE uses BLE for network I/O and also exposes a USB-CDC
  serial CLI. Other apps use WiFi (`ApiHTTP`, `StatusDashboard`) or pure
  local I/O (OLED/relay/sensor demos).

## ApiBLE reference application

ApiBLE combines five BLE services on one shared server. HC00 routes structured
GPIO commands to the GPIO backend; CA00 owns camera streaming; AA00 records
WAV clips from the I2S microphone; AB00 uploads and plays WAV clips on the
I2S amplifier; CF00 owns configuration. Each module keeps its persistence
namespace and FreeRTOS tasks.

```mermaid
flowchart TB
    MAIN["main.cpp<br/>setup() / loop()"]
    MGR["ApiBleManager<br/>BLEDevice init · server · MTU · advertising"]

    subgraph Modules["App-local BLE modules"]
        CAM["CameraBleModule<br/>CA00"]
        MIC["MicrophoneBleModule<br/>AA00"]
        SPK["SpeakerBleModule<br/>AB00"]
        HC["HardwareControlModule<br/>HC00"]
        CFG["ConfigBleModule<br/>CF00"]
    end

    subgraph Drivers["Device drivers"]
        CAMDRV["CameraController"]
        MICDRV["MicrophoneController"]
        SPKDRV["SpeakerController"]
        STORE["StorageController"]
    end

    SERIAL["USB-CDC serial CLI"]

    MAIN --> MGR
    MAIN --> CAM
    MAIN --> MIC
    MAIN --> SPK
    MAIN --> HC
    MAIN --> CFG
    MGR -->|"shared BLEServer"| CAM
    MGR -->|"shared BLEServer"| MIC
    MGR -->|"shared BLEServer"| SPK
    MGR -->|"shared BLEServer"| HC
    MGR -->|"shared BLEServer"| CFG
    MGR -->|"MTU callback"| CAM
    MGR -->|"MTU callback"| MIC

    CAM --> CAMDRV
    CAM --> STORE
    MIC --> MICDRV
    MIC --> STORE
    SPK --> SPKDRV
    SPK --> STORE
    HC --> GPIOM["GpioModule<br/>pins + scheduler"]
    GPIOM --> STORE
    CFG --> STORE

    SERIAL --> CFG
```

Module responsibilities:

| Module | BLE service | Responsibility | NVS namespace |
|---|---|---|---|
| `CameraBleModule` | `CA00` | Capture, sensor settings, chunked JPEG delivery | `cam` |
| `MicrophoneBleModule` | `AA00` | WAV clip recording, audio settings, chunked WAV delivery | `mic` |
| `SpeakerBleModule` | `AB00` | WAV clip upload, playback, async status events | `spk` |
| `HardwareControlModule` / `GpioModule` | `HC00` | JSON GPIO control, timed sets, pin state | `gpio` |
| `ConfigBleModule` | `CF00` | Typed key/value configuration + serial CLI | `cfg` |

`ApiBleManager` creates the BLE server and configures advertising; modules
register their services on the shared `BLEServer` via `attach()`.

## Boot sequence

```mermaid
sequenceDiagram
    autonumber
    participant Main as main.cpp setup
    participant Mgr as ApiBleManager
    participant Cam as CameraBleModule
    participant Mic as MicrophoneBleModule
    participant Spk as SpeakerBleModule
    participant HC as HardwareControlModule
    participant Gpio as GpioModule
    participant Cfg as ConfigBleModule
    participant Stack as BLE stack

    Main->>Mgr: begin()
    Mgr->>Stack: BLEDevice::init("ApiBLE")
    Mgr->>Stack: BLEDevice::createServer()
    Mgr->>Stack: BLEDevice::setMTU(517)
    Main->>Mgr: setMtuCallback(cam + mic + hc)

    Main->>Cam: begin()
    Cam->>Cam: camera init, load NVS "cam"
    Cam->>Cam: spawn cam_task and cam_ble task
    Main->>Cam: attach(server)

    Main->>Mic: begin()
    Mic->>Mic: I2S init, load NVS "mic"
    Mic->>Mic: spawn mic_task
    Main->>Mic: attach(server)

    Main->>Spk: begin()
    Spk->>Spk: load NVS "spk", spawn spk_task
    Main->>Spk: attach(server)

    Main->>Gpio: begin(&scheduler, eventQueue)
    Gpio->>Gpio: load NVS "gpio", spawn gpio_task

    Main->>Cfg: begin("cfg")
    Cfg->>Cfg: load registry, spawn cfg_task
    Main->>Cfg: attach(server)

    Main->>HC: begin(&gpio, eventQueue)
    Main->>HC: attach(server)

    Main->>Mgr: startAdvertising()

    loop every 100 ms in loop()
        Main->>Cfg: handleSerial()
    end
```

The `BLEServer*` returned by `BLEDevice::createServer()` is the shared server
used by each module's `attach()`. Advertising is restarted automatically after a
client disconnects (`ApiBleManager.cpp`).

## BLE service map

The wire protocol has one canonical definition:
[`apps/ApiBLE/PROTOCOL.md`](apps/ApiBLE/PROTOCOL.md). It holds every service and
characteristic UUID, the payload shape of each characteristic, the persisted
defaults and their ranges, the chunk-sizing formula and the error codes.

This section keeps only the design reasoning behind that shape.

### Why one server with five services

All five modules attach to a single `BLEDevice` and a single `BLEServer`, so a
host pairs once and talks to everything over one connection. `ApiBleManager`
starts the server, applies the MTU cap before advertising, and restarts
advertising when a client disconnects.

Each module owns one service and registers its own characteristics in `attach()`.
That keeps the BLE wire definitions next to the pipeline that serves them:

| Module | Service UUID block | Responsibility |
|---|---|---|
| `CameraBleModule` | `ca00` | Capture control, sensor settings, JPEG delivery |
| `MicrophoneBleModule` | `aa00` | Record control, capture settings, WAV delivery |
| `SpeakerBleModule` | `ab00` | WAV upload, playback control, status events |
| `HardwareControlModule` | `ac00` | JSON GPIO commands, timed sets |
| `ConfigBleModule` | `cf00` | Typed key/value settings in NVS |

HardwareControl is called *HC00* throughout the prose and in the log banner, but
its real UUID block is `ac00`, and its characteristics are `ac01`-`ac03`. Match on
`ac00`; the HC00 name is a label.

### Why notify instead of read

Camera frames, microphone clips and speaker events are all pushed with BLE
**notifications** rather than polled with reads. A read round-trip per chunk would
add a full connection interval of latency to every chunk, making a 100 KB JPEG
painfully slow. Notifications let the firmware stream at the link rate, and the
host only has to append bytes until the 4-byte size header is satisfied.

### Why text payloads

Commands, settings and metadata are plain text: `key=value` for settings, short
verb commands (`snapshot`, `play`), and JSON for structured replies. A host can
be written in any language without a binary codec, and a problem is visible in a
serial log or a BLE sniffer as readable text.

### Camera settings

The accepted `CA02` keys, their ranges and their defaults are listed in
[`apps/ApiBLE/PROTOCOL.md`](apps/ApiBLE/PROTOCOL.md#camera-service--0000ca00).
Only the behaviour belongs here:

- Most sensor-backed keys take effect immediately.
- `size` is persisted and applied on the next boot, because changing resolution
  reinitialises the sensor and the frame queue.
- `flash_gain` and `flash_shutter` are consumed only by `flash_snapshot` and
  `flash_on`; they are not part of the `CA05` schema.
- `chunk_size`, `chunk_delay_ms` and `ble_mtu` configure delivery, not the sensor.

## Camera pipeline

The camera path is a producer–consumer pipeline designed to keep capture and BLE
delivery independent. The camera task always keeps the most recent frame ready.
A normal host snapshot request triggers delivery; `flash_snapshot` additionally
enables the LED, waits for fresh frames, copies one frame, and disables the LED
before BLE transmission.

```mermaid
flowchart LR
    subgraph Core0["Core 0"]
        CT["cam_task<br/>capture ~20 FPS"]
    end

    subgraph Core1["Core 1"]
        BT["cam_ble task<br/>delivery"]
    end

    FQ["frameQueue<br/>depth 1<br/>latest camera_fb_t*"]
    SQ["commandQueue<br/>depth 4<br/>snapshot / flash_snapshot"]
    MUT["frameMutex"]
    HOST["Host"]
    CA01["CA01 write"]
    CA03["CA03 notify"]
    CA04["CA04 info"]
    HEAP["Heap copy"]

    CA01 -->|"snapshot or flash_snapshot"| SQ
    SQ -->|"dispatch"| BT
    CT -->|"overwrite latest"| FQ
    MUT --- FQ
    FQ -->|"peek"| BT
    BT -->|"malloc + memcpy"| HEAP
    HEAP -->|"first chunk + 4-byte size header"| CA03
    HEAP -->|"remaining chunks"| CA03
    CA03 --> HOST
    BT -->|"update"| CA04
```

```mermaid
sequenceDiagram
    autonumber
    participant Host
    participant CA01 as CA01 control
    participant SQ as commandQueue
    participant BT as cam_ble Core 1
    participant FQ as frameQueue
    participant CT as cam_task Core 0
    participant CA03 as CA03 notify
    participant CA04 as CA04 info

    Host->>CA01: "snapshot" or "flash_snapshot"
    CA01->>SQ: enqueue command
    SQ->>BT: dispatch
    alt flash_snapshot
        BT->>BT: enable flash + apply exposure
        loop 2 fresh frames
            CT->>FQ: overwrite latest frame
        end
        BT->>FQ: peek + copy latest frame
        BT->>BT: disable flash + restore exposure
    else snapshot
        BT->>FQ: peek + copy latest frame
    end
    BT->>CA04: set frame info JSON
    BT->>CA03: notify 4-byte size + first chunk
    loop remaining bytes
        BT->>CA03: notify chunk
    end
    CA03-->>Host: chunks
    Host->>Host: reassemble JPEG
```

Chunk sizing:

- `chunk_size=0` (default) auto-sizes to `mtu - 3 - 4`, using the negotiated MTU
  when known and the local `ble_mtu` cap before negotiation. The `- 4` reserves
  the 4-byte size header on the first notification, and the result stops at 508
  because `BLECharacteristic::setValue()` rejects more than 512 bytes on Arduino
  core 3.x.
- A fixed `chunk_size` is clamped to `20..508` bytes.
- `chunk_delay_ms` inserts a delay between notifications; lower values raise
  throughput but can drop chunks on weak links.
- `ble_mtu` caps the local ATT MTU (`23..517`) and is applied before advertising.

Frame size changes:

- A CA02 write of `size` cannot resize in place. `setFrameSize()` deinitialises
  the camera and reallocates its frame buffers, and those buffers belong to the
  capture loop. The write stores the new size in `_frameSize` and posts it to a
  depth-1 `_resizeQueue` with `xQueueOverwrite`, so the latest request wins.
- `cam_task` drains that queue between captures: it returns the queued frame and
  the retained previous frame to the driver, resets the frame queue, calls
  `setFrameSize()`, and re-applies every sensor setting because a re-init resets
  the registers.
- A snapshot that lands during a resize waits up to
  `FRAME_READY_TIMEOUT_MS` (2000 ms) for a fresh frame instead of failing.
- `size` is persisted by name in the `size_name` key, not as the enum number,
  because those numbers follow the esp32-camera enum and changed in Arduino
  core 3.x.

## Microphone pipeline

AA00 records on demand. An AA01 write of `record` or `record:<ms>` enqueues a
request; `mic_task` allocates a PSRAM buffer, captures 320-sample blocks from
`MicrophoneController`, applies the configured gain or auto-gain
normalization, writes a 44-byte WAV header, updates AA04, and sends the clip
over AA03. `stop` sets an atomic flag checked by the recording loop, so it can
end a clip early while the worker is busy.

```mermaid
flowchart LR
    A["AA01 write<br/>record[:ms]"] --> Q["mic command queue<br/>depth 4"]
    Q --> T["mic_task<br/>Core 1"]
    T --> I["MicrophoneController<br/>I2S RX"]
    I --> B["PSRAM buffer<br/>WAV header + PCM"]
    T --> NVS["NVS namespace 'mic'"]
    B --> S["AA03 notify<br/>chunked WAV"]
    T --> INFO["AA04 info JSON"]
    STOP["AA01 stop"] -.->|"atomic flag"| T
```

Default capture is 16 kHz mono 16-bit PCM with a 100 Hz high-pass filter;
`sample_rate`, `duration_ms`, `gain` (default 400 = 12 dB), and `gain_auto`
(default 1) are persisted settings. With `gain_auto` on, the capture runs at
unity and one factor scales the finished clip to about −3 dBFS
(`MicrophoneBleModule::TARGET_PEAK`), capped at `MAX_AUTO_GAIN` (3160%, about
+30 dB). Clips are capped at 30 s and fully buffered
before transfer, using the same `chunk_size` / `chunk_delay_ms` knobs as the
camera. The I2S bus uses BCLK=GPIO14, WS=GPIO41, DIN=GPIO42, with the INMP441
`L/R` pin tied to GND for the left channel.

## Speaker pipeline

AB00 accepts a WAV file over AB03, stores it in PSRAM, parses the PCM header,
and plays it through `SpeakerController` on I2S_NUM_1. AB01 starts/stops/clears
playback; AB04 notifies state changes asynchronously so the host can await
`upload_done`, `play_done`, `stopped`, or error events. Playback is independent
of the BLE link and continues after a disconnect.

```mermaid
flowchart LR
    U["AB03 write<br/>chunked WAV"] --> B["PSRAM buffer<br/>WAV + PCM"]
    B --> P["AB01 play<br/>spk command queue"]
    P --> T["spk_task<br/>Core 1"]
    T --> S["SpeakerController<br/>I2S TX"]
    T --> NVS["NVS namespace 'spk'"]
    T --> E["AB04 notify<br/>status/events"]
    STOP["AB01 stop"] -.->|"atomic flag"| T
```

Uploads are capped at 2 MB and require PCM 16-bit mono/stereo WAV at
8–48 kHz. Stereo is downmixed to mono, then duplicated to both I2S slots.
Hardware defaults are BCLK=GPIO47, LRC=GPIO48, DIN=GPIO1, SD tied to 3.3 V,
and GAIN tied to GND (12 dB). Volume is digital, persisted in NVS, and
defaults to 70.

## GPIO pipeline

HC00 parses JSON commands and routes them to `GpioModule` through a request
queue. The GPIO task owns pin state, NVS, and the result/event queues. Timed
sets use `HardwareScheduler` (`esp_timer` one-shots); the timer callback only
enqueues an internal final-transition request.

```mermaid
flowchart LR
    W["AC01 write<br/>JSON command"] --> P["HC task<br/>parse + validate"]
    P --> Q["gpio request queue<br/>depth 8"]
    Q --> T["gpio_task<br/>Core 1"]
    T --> NVS["NVS namespace 'gpio'"]
    T --> R["result/event queues"]
    R --> P
    T --> SCH["HardwareScheduler<br/>esp_timer"]
    SCH -->|"final transition"| Q
```

The remaining GPIO pin on the ESP32-S3-CAM build is `40`, which is shared with
TF-card DAT0. GPIO `14`, `41`, and `42` are reserved for the INMP441 I2S bus,
and GPIO `1`, `47`, `48` are reserved for the MAX98357A I2S bus in ApiBLE.
GPIO commands for reserved pins return `pin_reserved`. The ApiBLE app does not
enable NeoPixel support.

## Configuration pipeline

`CF00` is a generic typed key/value store. BLE writes and serial CLI input share
one queue and one worker task. Types are inferred on first write and recorded in
a persisted registry.

```mermaid
flowchart LR
    B["CF01 write"] --> P["Parse key=value"]
    S["USB-CDC serial CLI"] --> P
    P --> Q["cfg cmd queue<br/>depth 8"]
    Q --> T["cfg_task<br/>Core 1"]
    T --> D["Detect type / register key<br/>max 16 keys"]
    D --> NVS["NVS namespace 'cfg'<br/>__registry + values"]
    T --> ST["CF02 state"]
    T --> SC["CF03 schema"]
```

Type inference: `true`/`false` (case-insensitive) → bool, an optionally signed
integer → int, a number with one `.` → float, everything else → String. Serial
commands supported by `ConfigBleModule` are `name`, `intv`, `enab`, `gain`,
`cfg`, `show`, and `clear`.

## Queueing model

ApiBLE uses FreeRTOS queues to move work out of the BLE callback context and into
module-owned worker tasks. Queues are created in each module's `begin()` before
its tasks start, so producers and consumers always have a valid handle. Command
queues copy fixed-size structs by value, which lets the BLE characteristic buffer
be reused as soon as the callback returns.

| Queue | Depth | Semantics | Producer | Consumer | Purpose |
|---|---:|---|---|---|---|
| `commandQueue` | 4 | FIFO; producer drops when full | CA01 BLE callback | `cam_ble` (core 1) | Serialize normal and flash snapshot requests |
| `frameQueue` | 1 | Overwrite under `frameMutex`; newest frame wins | `cam_task` (core 0) | `cam_ble` (core 1) | Keep the latest capture without a backlog |
| `mic command queue` | 4 | FIFO; one recording at a time | AA01 BLE callback | `mic_task` (core 1) | Serialize clip recording requests |
| `spk command queue` | 4 | FIFO; play/clear requests | AB01 BLE callback | `spk_task` (core 1) | Serialize playback and clear operations |
| `gpio request queue` | 8 | FIFO; producer waits when full | HC00 task and timer final transition | `gpio_task` (core 1) | Serialize GPIO commands and NVS writes |
| `gpio result/event queues` | 4 / 8 | FIFO | `gpio_task` | HC00 task | Correlate responses and deliver `gpio.final` events |
| `cfg cmd queue` | 8 | FIFO; producer waits when full | CF01 BLE callback and USB-CDC CLI | `cfg_task` (core 1) | Serialize configuration and NVS writes |

### Latest-value vs command queues

The camera module uses a depth-1 `frameQueue` deliberately: it holds a single
`camera_fb_t*` and is overwritten, so `cam_ble` always works from the newest
capture rather than replaying stale frames. In contrast, `commandQueue` is a
depth-4 FIFO so a `flash_snapshot` request is not silently replaced by a later
`snapshot` request.

The frame pointer is shared, so `cam_task` overwrites it while holding
`frameMutex`, then releases the previous frame after the swap. `cam_ble` takes
the same mutex with a 500 ms timeout, peeks the queue, copies the JPEG and its
metadata into a heap buffer while the frame cannot be released, and drops the
mutex before chunking. There is no direct-capture fallback from the BLE task;
`cam_task` remains the sole owner of the camera frame pool. This bounds the
shared pipeline state to one queued frame plus one in-flight copy.

### Command queues

The microphone uses a depth-4 FIFO but accepts only one recording at a time:
`mic_task` records into a PSRAM buffer and sends the WAV before taking the next
request. `stop` bypasses the queue and sets an atomic flag checked by the
recording loop, so it works while the task is busy.

The speaker uses a depth-4 FIFO for play/clear. WAV uploads are copied directly
into PSRAM from the AB03 callback under a mutex; playback runs in `spk_task`.
`stop` sets an atomic flag checked between 20 ms audio blocks. Playback keeps
running if BLE disconnects; only an incomplete upload is discarded.

GPIO and configuration use depth-8 FIFO queues. Their BLE callbacks enqueue
`Command` values with `xQueueSend(..., portMAX_DELAY)`, so commands are processed
in arrival order and producers apply backpressure instead of silently dropping
work. The tradeoff is that a full queue blocks the producer, including the BLE
callback, until the worker drains an item. With eight slots and short,
user-driven commands, that wait is normally brief.

`gpio_task` blocks on its request queue, applies each command, saves state to
NVS, and posts results/events to the HC00 task. `cfg_task` uses a 100 ms timeout, infers or registers
key types, writes values to NVS, and refreshes CF02/CF03. BLE writes and serial
CLI input share the config queue, so both paths are serialized through one
worker.

### Bypass paths

All HC00 GPIO operations are serialized through the GPIO request queue. CA02
settings, AA02/AB02 settings, and `flash_on`/`flash_off` run directly in the BLE
callback because they are short state updates. `snapshot` and `flash_snapshot`
are enqueued to `cam_ble`; `flash_snapshot` owns the flash-on, warmup,
frame-copy, and flash-off sequence. `record` is enqueued to `mic_task`, while
`stop` sets an atomic flag handled by the recording loop. `play`/`clear` are
enqueued to `spk_task`; AB03 upload writes are copied directly into PSRAM under
a mutex, and `stop` uses an atomic flag handled by the playback loop.
On the serial path, `show` is handled synchronously while `clear` is enqueued.

Worker receive timeouts (10 ms for `cam_ble`, 100 ms for `gpio_task` and
`cfg_task`) let the tasks idle without busy-waiting. `mic_task` and `spk_task`
block on their queues until work arrives. The resulting task/queue topology is
shown in [Concurrency and resources](#concurrency-and-resources).

## Concurrency and resources

| Task | Core | Priority | Stack | Created by | Role |
|---|---:|---:|---:|---|---|
| `cam_task` | 0 | 1 | 4096 B | `CameraBleModule` | Continuous capture (~20 FPS) into a depth-1 queue |
| `cam_ble` | 1 | 2 | 8192 B | `CameraBleModule` | Snapshot + flash-snapshot delivery, chunked BLE notifications |
| `mic_task` | 1 | 2 | 8192 B | `MicrophoneBleModule` | Records WAV clips into PSRAM, updates info, sends chunked audio |
| `spk_task` | 1 | 2 | 8192 B | `SpeakerBleModule` | Plays uploaded WAV clips, sends async status events |
| `gpio_task` | 1 | 2 | 4096 B | `GpioModule` | Drains GPIO requests, persists state, posts results/events |
| `hc_task` | 1 | 2 | 8192 B | `HardwareControlModule` | Parses HC00 JSON, routes GPIO ops, sends responses/events |
| `cfg_task` | 1 | 2 | 4096 B | `ConfigBleModule` | Drains config queue, updates NVS/state/schema |
| Arduino `loop()` | 1 | default | — | framework | Polls `ConfigBleModule::handleSerial()` every 100 ms |

Synchronization:

- `frameQueue` depth 1 + `frameMutex` protect the latest camera frame.
- `commandQueue` depth 4 serializes snapshot and flash-snapshot requests.
- `mic command queue` depth 4 accepts one recording request at a time; `stop`
  uses an atomic flag instead of the queue.
- `spk command queue` depth 4 serializes play/clear; AB03 uploads are copied
  into PSRAM under a mutex, and `stop` uses an atomic flag.
- GPIO and config queues have depth 8 and are drained by their own tasks.
- Most BLE callbacks enqueue work. Snapshot, flash-snapshot, record, and
  play/clear requests are queued; manual flash commands, CA02/AA02/AB02
  settings, and `stop` are applied directly in the callback because those calls
  are fast.

```mermaid
flowchart TB
    subgraph Core0["Core 0"]
        CAMT["cam_task<br/>prio 1 · 4096 B"]
    end

    subgraph Core1["Core 1"]
        BLET["cam_ble<br/>prio 2 · 8192 B"]
        MICT["mic_task<br/>prio 2 · 8192 B"]
        SPKT["spk_task<br/>prio 2 · 8192 B"]
        GPIOT["gpio_task<br/>prio 2 · 4096 B"]
        CFGT["cfg_task<br/>prio 2 · 4096 B"]
        LOOP["loop()<br/>serial poll"]
    end

    FQ["frameQueue (1)"]
    SQ["commandQueue (4)"]
    MQ["mic command queue (4)"]
    SPQ["spk command queue (4)"]
    MUT["frameMutex"]
    GQ["gpio cmd queue (8)"]
    CQ["cfg cmd queue (8)"]
    BLE["BLE callbacks"]
    SER["USB-CDC serial"]

    CAMT --> FQ
    MUT --- FQ
    FQ --> BLET
    BLE --> SQ
    SQ --> BLET
    BLE --> MQ
    MQ --> MICT
    BLE --> SPQ
    SPQ --> SPKT
    BLE --> GQ
    GQ --> GPIOT
    BLE --> CQ
    SER --> LOOP
    LOOP --> CQ
    CQ --> CFGT
    BLET -->|"CA03"| BLE
    MICT -->|"AA03"| BLE
    SPKT -->|"AB04"| BLE
    GPIOT -->|"HC02 via HC task"| BLE
    CFGT -->|"CF02 / CF03"| BLE
```

## Persistence map

The camera, microphone, speaker, GPIO, and config backends use `StorageController` over ESP32 NVS. HC00 itself has no persistence.

| Namespace | Owner | Keys |
|---|---|---|
| `cam` | `CameraBleModule` | `quality`, `brightness`, `contrast`, `saturation`, `effect`, `vflip`, `hflip`, `aec`, `shutter`, `gain`, `flash_gain`, `flash_shutter`, `chunk_size`, `chunk_delay_ms`, `ble_mtu` |
| `mic` | `MicrophoneBleModule` | `sample_rate`, `duration_ms`, `gain`, `gain_auto`, `chunk_size`, `chunk_delay_ms` |
| `spk` | `SpeakerBleModule` | `volume` |
| `gpio` | `GpioModule` | `pins` (serialized `num:mode:value;...`) |
| `cfg` | `ConfigBleModule` | `__registry` (type registry) plus up to 16 user keys |

Settings are loaded during `begin()` and saved on every change, so BLE and serial
configuration survives reset and power loss.

## Constraints and extension points

Known constraints of the reference app:

- ApiBLE exposes BLE for network I/O plus a USB-CDC serial CLI; there is no
  WiFi, OTA, display, or filesystem layer.
- The camera keeps one queued frame at a time; the consumer always sees the
  latest frame, not every frame.
- JPEG delivery copies the whole frame to a heap buffer before chunking.
- `flash_snapshot` waits for two fresh frames (~100 ms at 20 FPS) before
  copying, so flash captures have a small fixed warmup delay.
- Microphone clips are fully buffered in PSRAM and capped at 30 s; only one
  recording runs at a time, and delivery starts after capture completes.
- Speaker WAV uploads are capped at 2 MB and require PCM 16-bit mono/stereo
  at 8–48 kHz. Only one upload/playback runs at a time. Playback continues
  after BLE disconnect; live status notifications require an active connection.
- The config registry is limited to 16 keys, with 15-character names and
  31-character values.
- GPIO command values are limited to short strings; pin support is documented
  for the S3-CAM build, not enforced by a whitelist.
- NeoPixel support requires building with `HAS_NEOPIXEL`.

Adding a BLE module to ApiBLE:

1. Create `FooBleModule` with `begin()` and `attach(BLEServer*)`.
2. Give it its own service UUID and characteristics.
3. Persist state through `StorageController` in a dedicated namespace.
4. Instantiate it in `main.cpp`, call `begin()`, then `attach(mgr.server())`
   before `mgr.startAdvertising()`.

Adding a service library:

1. Create `firmware/services/<Name>/` with `library.json`, `README.md`, and
   `src/`.
2. Compose device drivers; do not touch hardware registers directly.
3. Add `../../services` to an app's `lib_extra_dirs` and include the service.

Adding a flashable app:

1. Create `firmware/apps/<Name>/` with `platformio.ini` and `src/main.cpp`.
2. Pin the same pioarduino platform as the other apps,
   `.../releases/download/55.03.313/platform-espressif32.zip`. Older `55.03.x`
   releases reject the Python 3.14+ that Homebrew's PlatformIO runs on.
3. Declare `lib_extra_dirs` for the services and drivers it needs.
4. Implement `setup()` / `loop()` and document the board in the app README.

## Source map

| File | Role |
|---|---|
| `apps/ApiBLE/platformio.ini` | Board, PSRAM/flash, USB-CDC, library paths |
| `apps/ApiBLE/src/main.cpp` | Object construction, `setup()`, serial poll in `loop()` |
| `apps/ApiBLE/src/ApiBleManager.h/.cpp` | BLE stack init, shared server, MTU, advertising |
| `apps/ApiBLE/src/CameraBleModule.h/.cpp` | CA00 service, camera settings, tasks, chunked JPEG |
| `apps/ApiBLE/src/MicrophoneBleModule.h/.cpp` | AA00 service, audio settings, WAV recording, chunked audio |
| `apps/ApiBLE/src/SpeakerBleModule.h/.cpp` | AB00 service, WAV upload, asynchronous playback status |
| `apps/ApiBLE/src/HardwareControlModule.h/.cpp` | HC00 JSON command/response/capabilities service |
| `apps/ApiBLE/src/GpioModule.h/.cpp` | GPIO backend, pin state, timed sets, GPIO NVS |
| `apps/ApiBLE/src/HardwareScheduler.h/.cpp` | One-shot esp_timer scheduler |
| `apps/ApiBLE/src/ConfigBleModule.h/.cpp` | CF00 service, typed registry, NVS, serial CLI |
| `apps/MicrophoneDemo/src/main.cpp` | INMP441 level monitor over USB serial |
| `apps/SpeakerDemo/src/main.cpp` | MAX98357A tone/sweep test over I2S |
| `boards/` | Pure-data board headers: pins, panel, reserved GPIOs (one folder per board name) |
| `device_drivers/CameraController/` | OV2640/OV3660 capture, sensor settings, frame buffers |
| `device_drivers/MicrophoneController/` | INMP441 I2S RX, 24-bit-to-16-bit PCM conversion |
| `device_drivers/SpeakerController/` | MAX98357A I2S TX, stereo duplication, volume, tones |
| `device_drivers/StorageController/` | NVS key/value CRUD wrapper |
| `services/` | Reusable libraries composed by demo/integration apps |
| `test/host/` | Host-side BLE protocol tests and throughput tooling |
