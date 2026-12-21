# Board support configuration

This guide explains how to make the firmware run on a different board, and how
to add support for a new board. It is written for someone who knows a little
C++ and very little about embedded hardware. Every special word is explained
the first time it appears, and there is a glossary at the end.

The short version: **the application does not change when the board changes.**
You add a small folder of board facts, a small folder of translators, and one
build recipe. That's it.

---

## 1. The big idea

Think about a wall socket and a phone charger.

- The wall socket has a fixed shape. It promises "give me electricity in this
  shape".
- A charger is built to match that shape.
- The phone does not care which charger is plugged in, as long as it fits the
  socket.

The firmware is built the same way.

- The application has **ports**. A port is a job description with no real
  worker attached. For example, "take a photo" or "show some text on a screen".
  In C++, a port is a class made only of pure virtual functions.
- A **board adapter** is the real worker. On the ESP32-S3-CAM, one adapter
  drives the camera chip, another drives the little OLED screen.
- A **Null adapter** is a worker that says "there is nothing here". It lets a
  board with no camera or no screen run the exact same application.

The application only ever asks for the plain job. It never asks "are you an
ESP32-S3-CAM?". That is why a new board can be added without editing the
camera service, the HTTP routes, or `main.cpp`.

Here are the two ports that exist today:

| Port | File | Job |
|---|---|---|
| `CameraPort` | `apps/ApiHTTP/src/core/CameraService/CameraPort.h` | Start a camera, capture a picture, apply settings, use the flash |
| `DisplayPort` | `apps/ApiHTTP/src/display/DisplayPort.h` | Write text to one of four lines on a screen |

And the two Null versions for boards that lack the hardware:

| Null adapter | File |
|---|---|
| `NullCameraPort` | `apps/ApiHTTP/src/core/CameraService/NullCameraPort.h` |
| `NullDisplayPort` | `apps/ApiHTTP/src/display/NullDisplayPort.h` |

---

## 2. The three places that change for a new board

Everything you need to touch lives in these three places:

```
firmware/
├── boards/
│   ├── esp32-s3-cam/                 <-- 1. Board facts (data only)
│   │   ├── board.h
│   │   └── README.md
│   └── esp64-cam/                    <-- your new board goes here
│       ├── board.h
│       └── README.md
└── apps/
    └── ApiHTTP/
        ├── platformio.ini            <-- 3. Build recipe for the board
        └── src/
            └── board/
                ├── Bsp.h             (shared promise, never needs editing)
                ├── esp32-s3-cam/     <-- 2. Translators for this board
                │   ├── Bsp.cpp
                │   ├── CameraAdapter.h/.cpp
                │   └── DisplayAdapter.h/.cpp
                └── esp64-cam/        <-- translators for your new board
                    ├── Bsp.cpp
                    ├── CameraAdapter.h/.cpp
                    └── DisplayAdapter.h/.cpp
```

1. **`firmware/boards/<board-name>/board.h`** is the board's wiring sheet. It
   contains *numbers only*: which pin goes to which camera wire, which pin is
   the screen's data line, which pins must be kept away from the GPIO API, and
   whether the board even has a camera or a screen.
2. **`apps/ApiHTTP/src/board/<board-name>/`** holds the translators. They read
   the wiring sheet and teach the real driver chips to behave like the ports.
   `Bsp.cpp` also builds the board in one step with a function called
   `makeBoard()`.
3. **`apps/ApiHTTP/platformio.ini`** gets one new `[env:...]` section. It tells
   PlatformIO (the build tool) which chip to compile for, how much memory the
   board has, and where to find its `board.h`.

Everything else in `firmware/` stays untouched. You do **not** edit
`main.cpp`, `CameraService`, `WifiDisplay`, the HTTP routes, the settings
store, or the shared drivers.

---

## 3. Words you will see

| Word | Simple meaning |
|---|---|
| **Board** | The physical circuit board, for example the nulllaborg ESP32-S3-CAM. |
| **Pin** | A metal leg (or internal connection point) on a chip. A number in `board.h` names one. |
| **Port / interface** | A list of jobs the application needs, with no real hardware attached. In C++ it is a class with only pure virtual functions. |
| **Adapter** | The class that actually does a port's jobs for one kind of hardware. |
| **Null adapter** | A do-nothing adapter used when the board does not have that hardware. |
| **Dependency injection** | Giving an object the tools it needs through its constructor instead of letting it create the tools itself. |
| **Composition root** | The one place where all objects are created and connected. In ApiHTTP that is `main.cpp`. |
| **BSP** | "Board support package". Here it simply means `Bsp.cpp`: the file with `makeBoard()` for one board. |
| **Build time** | When PlatformIO turns source code into a firmware file. |
| **Environment (`env`)** | One named build configuration in `platformio.ini`. One environment = one board. |
| **Include path** | A folder the compiler is told to search when it sees `#include <board.h>`. |
| **Reserved pin** | A pin the board already uses for camera or screen, so the GPIO feature must not touch it. |

---

## 4. What happens when the firmware starts

Follow the chain from the bottom up.

1. PlatformIO reads the selected environment in `platformio.ini`. That
   environment adds **one** folder to the include path, for example
   `-I ../../boards/esp32-s3-cam`.
2. Any file that writes `#include <board.h>` receives that folder's `board.h`.
   The source code never writes the board name, so the same source compiles
   for every board.
3. `main.cpp` calls `makeBoard()`. That function (in the board's `Bsp.cpp`)
   builds the real adapters or Null adapters and returns them, together with
   the list of reserved pins.
4. `main.cpp` passes the camera port to `CameraService` and the display port
   to `WifiDisplay`. From then on, no other file knows or cares which board is
   underneath.
5. `main.cpp` reserves the pins in the board's reserved-pin list so that the
   `/gpio` feature cannot accidentally reconfigure a camera or screen wire.

Why is the board chosen at build time instead of at runtime? Because pin
wiring, PSRAM (extra memory) and flash size are fixed in hardware and in the
compiled image. You cannot discover them at boot. Choosing the board during
the build is what lets the same readable application code work everywhere.

---

## 5. Step by step: adding another board

Suppose you have another ESP32 camera board called `esp64-cam`. It has the same
type of camera and maybe a screen, but different pin numbers. We will add it
without changing the application.

### Step 1 — Make the wiring sheet

Create the folder and file:

```
firmware/boards/esp64-cam/board.h
```

The file must be **pure data**: constants only, no functions, no classes, no
Arduino includes. Keep the same constant names as the existing board so the
translators can read them without changes. Always use the namespace
`board_profile`.

```cpp
#pragma once

#include <cstdint>

namespace board_profile {

inline constexpr const char* NAME = "esp64-cam";

/* Does this board have a camera / a screen? */
inline constexpr bool HAS_CAMERA  = true;
inline constexpr bool HAS_DISPLAY = true;

/* Camera pins. -1 means "not connected". Numbers below are examples. */
inline constexpr uint8_t CAM_D0    = 5;
inline constexpr uint8_t CAM_D1    = 18;
inline constexpr uint8_t CAM_D2    = 19;
inline constexpr uint8_t CAM_D3    = 21;
inline constexpr uint8_t CAM_D4    = 36;
inline constexpr uint8_t CAM_D5    = 39;
inline constexpr uint8_t CAM_D6    = 34;
inline constexpr uint8_t CAM_D7    = 35;
inline constexpr uint8_t CAM_VSYNC = 25;
inline constexpr uint8_t CAM_HREF  = 23;
inline constexpr uint8_t CAM_PCLK  = 22;
inline constexpr uint8_t CAM_XCLK  = 0;
inline constexpr uint8_t CAM_SDA   = 26;
inline constexpr uint8_t CAM_SCL   = 27;
inline constexpr int8_t  CAM_PWDN  = -1;
inline constexpr int8_t  CAM_RESET = -1;
inline constexpr uint8_t CAM_LED   = 4;

/* Screen. Delete this group if HAS_DISPLAY is false. */
inline constexpr uint8_t DISPLAY_SDA     = 32;
inline constexpr uint8_t DISPLAY_SCL     = 33;
inline constexpr uint8_t DISPLAY_ADDRESS = 0x3C;
inline constexpr uint8_t DISPLAY_HEIGHT  = 64;

/* Pins the board owns, so the GPIO feature must never touch them. */
inline constexpr uint8_t RESERVED_PINS[] = {
    CAM_D0, CAM_D1, CAM_D2, CAM_D3, CAM_D4, CAM_D5, CAM_D6, CAM_D7,
    CAM_VSYNC, CAM_HREF, CAM_PCLK, CAM_XCLK, CAM_SDA, CAM_SCL, CAM_LED,
    DISPLAY_SDA, DISPLAY_SCL,
};

} // namespace board_profile
```

Rules for `board.h`:

- It may only contain compile-time constants (`inline constexpr`).
- It must not include `<Arduino.h>` or any driver header.
- `RESERVED_PINS` must list every pin used by the camera and screen, including
  the flash LED. If you forget one, a GPIO command could later change that pin
  while the camera is using it.
- Add a short `README.md` next to it with the pin table and what the board is.
  That is for humans, not the compiler.

### Step 2 — Make the translators

Create the app folder:

```
apps/ApiHTTP/src/board/esp64-cam/
```

If your board uses the same kind of camera and the same kind of SSD1306 screen
as the ESP32-S3-CAM, the existing adapters already do everything from
`board.h`. Copy these files from `src/board/esp32-s3-cam/`:

- `CameraAdapter.h` and `CameraAdapter.cpp`
- `DisplayAdapter.h` and `DisplayAdapter.cpp`
- `Bsp.cpp`

Then change only the `#include` lines inside the copied `.cpp` files so they
point to the new folder, for example:

```cpp
#include "board/esp64-cam/CameraAdapter.h"
```

`Bsp.cpp` looks almost the same for every board. It creates two static objects
and hands them out:

```cpp
#include "board/Bsp.h"

#include <board.h>

#include "board/esp64-cam/CameraAdapter.h"
#include "board/esp64-cam/DisplayAdapter.h"

namespace esp32_firmware_apps_apihttp {

Board makeBoard() {
    static CameraAdapter  camera;
    static DisplayAdapter display;

    return Board{
        camera,
        display,
        board_profile::RESERVED_PINS,
        static_cast<uint8_t>(sizeof(board_profile::RESERVED_PINS) /
                             sizeof(board_profile::RESERVED_PINS[0])),
    };
}

} // namespace esp32_firmware_apps_apihttp
```

Why "static"? It means the objects are created once and live until the board
is switched off. No memory is reserved with `new`, and no destructor has to
run at shutdown.

If your board has a *different* camera chip, or a different screen controller,
this is where the new code goes: write an adapter in this folder that
implements `CameraPort` or `DisplayPort` for that hardware. The rest of the
application still does not change.

### Step 3 — Add the build recipe

Open `apps/ApiHTTP/platformio.ini` and add an environment for the new board.
Start by copying the existing `[env:esp32-s3-cam]` section, then change the
parts that belong to the board:

```ini
[env:esp64-cam]
platform = https://github.com/pioarduino/platform-espressif32/releases/download/55.03.313/platform-espressif32.zip
board = esp32dev                  ; the board ID your chip uses
framework = arduino
monitor_speed = 921600

lib_extra_dirs =
    ../../device_drivers
    ../../services

build_flags =
    -I ../../boards/esp64-cam     ; <-- the new board's wiring sheet
    ...                           ; memory/USB flags this board needs
```

Also add a **source filter**. PlatformIO normally compiles every `.cpp` file
under `src/`. Once there are two board folders, both `Bsp.cpp` files would be
compiled and both would define `makeBoard()`, which fails. The filter tells
PlatformIO to skip the other board:

```ini
; in [env:esp32-s3-cam]
build_src_filter = +<*> -<board/esp64-cam/>

; in [env:esp64-cam]
build_src_filter = +<*> -<board/esp32-s3-cam/>
```

Read the filter as: "compile everything (`+<*>`), except the other board's
folder (`-<...>`)." When you add a third board, add one exclusion line for it
to every environment.

Important: each environment must add the include path for **only its own**
board. If two `-I .../boards/...` options were present, the compiler could
pick the wrong `board.h`.

### Step 4 — Build and check

PlatformIO needs to know which environment to use when there is more than
one:

```bash
cd firmware/apps/ApiHTTP

pio run -e esp64-cam          # build the new board
pio run -e esp32-s3-cam       # make sure the old board still builds
```

Success: both finish with `[SUCCESS]`. Then flash the new board and run the
hardware tests against it, the same way as for the original board.

Finally, check that you respected the boundary. Only these paths should be new
or edited:

- `firmware/boards/esp64-cam/`
- `apps/ApiHTTP/src/board/esp64-cam/`
- `apps/ApiHTTP/platformio.ini`

If you had to edit `main.cpp`, `CameraService`, `WifiDisplay` or an HTTP route,
stop and look again — something board-specific has leaked upward.

---

## 6. A board with no camera or no screen

Many simple boards, such as a plain ESP32-DevKit, have no camera and no OLED.
For those boards, `board.h` says so:

```cpp
namespace board_profile {

inline constexpr const char* NAME = "esp32-devkit";

inline constexpr bool HAS_CAMERA  = false;
inline constexpr bool HAS_DISPLAY = false;

} // namespace board_profile
```

Its `Bsp.cpp` uses the Null adapters instead of the camera and screen
adapters. If the board reserves no pins at all, return `nullptr` and `0` for
the reserved list, because a C++ array cannot have zero elements:

```cpp
#include "board/Bsp.h"

#include "core/CameraService/NullCameraPort.h"
#include "display/NullDisplayPort.h"

namespace esp32_firmware_apps_apihttp {

Board makeBoard() {
    static NullCameraPort  camera;
    static NullDisplayPort display;

    return Board{camera, display, nullptr, 0};
}

} // namespace esp32_firmware_apps_apihttp
```

What happens on a board like this:

- The firmware boots, joins Wi-Fi, and serves `/info`, `/config`, GPIO and
  reboot normally.
- `CameraService` sees that `begin()` failed, so it reports "not ready".
  `/camera/capture` answers `503 camera_unavailable`.
- `WifiDisplay` still keeps the last address in NVS, but its text goes to the
  Null display and disappears. `main.cpp` sees `present() == false`, so it
  does not print a scary "display failed" warning.
- No application file needed an `if (board == ...)` check.

---

## 7. Why the application code does not change

Here is who knows what, from smallest to largest:

| Layer | Knows about the physical board? |
|---|---|
| `firmware/boards/<name>/board.h` | Yes — it *is* the board's facts, and nothing else |
| `src/board/<name>/` adapters and `Bsp.cpp` | Yes — they include `<board.h>` and real drivers |
| `CameraService`, `WifiDisplay` | No — they only see `CameraPort` / `DisplayPort` |
| HTTP routes, settings store, persistence | No |
| `main.cpp` | Only that it calls `makeBoard()` to get ports; it never names a board |

Two ideas make this work:

- **The interface is the promise, the adapter is the worker.** The application
  is written against the promise. Swapping the worker does not require
  rewriting how the work is requested.
- **The composition root decides.** `main.cpp` builds the object graph once at
  startup and passes each object the tools it needs through constructors
  (`CameraService camera(board.camera);`). No service hunts around for the
  hardware or checks a board macro.

This is also why the Null adapters are ordinary classes, not special cases.
"Nothing here" is simply another worker that fulfils the same promise in a
harmless way. The rest of the program does not need to know it is a Null.

---

## 8. Common mistakes and how to fix them

| What you see | Why it happened | Fix |
|---|---|---|
| `multiple definition of 'makeBoard()'` | PlatformIO compiled both boards' `Bsp.cpp` files | Add `build_src_filter` excluding the other board folder in every environment |
| The compiler uses the wrong pins after you added a board | Two `-I ../../boards/...` paths ended up in one environment | Each env must include only its own board folder |
| A GPIO command breaks the camera | A camera pin is missing from `RESERVED_PINS` | Add every camera pin and the flash LED to the list |
| Compile errors inside `board.h` | Logic, a function, or `#include <Arduino.h>` got into the data header | Keep `board.h` constants only; move code into the adapter |
| `board.h: No such file or directory` | The environment's `build_flags` has no `-I` line, or the path is wrong | Add `-I ../../boards/<board-name>` (relative to the app folder) |
| Editing the app was needed to add a board | A pin or driver detail leaked into `core/`, `http/`, or `main.cpp` | Move that detail into `board.h` or the adapter folder |
| The old board stops building | The new source filter excluded too much | Compare the old env's filter; it should exclude only other board folders |
| `pio run` builds the wrong board | With several environments PlatformIO needs `-e` | Run `pio run -e <env-name>` |

---

## 9. Checklist for adding a board

- [ ] Created `firmware/boards/<name>/board.h` with only `inline constexpr`
      constants in namespace `board_profile`.
- [ ] Filled in `NAME`, `HAS_CAMERA`, `HAS_DISPLAY`, camera pins (or left them
      out if no camera), display pins/address/height (or left them out if no
      screen), and `RESERVED_PINS`.
- [ ] Added a short `firmware/boards/<name>/README.md` with the pin table.
- [ ] Created `apps/ApiHTTP/src/board/<name>/` with `Bsp.cpp` and the needed
      adapters; used `NullCameraPort` / `NullDisplayPort` for missing hardware.
- [ ] Updated copied adapter includes to point at the new board folder.
- [ ] Added `[env:<name>]` to `platformio.ini` with `-I ../../boards/<name>`.
- [ ] Added `build_src_filter` exclusions for all *other* board folders in
      every environment.
- [ ] `pio run -e <name>` succeeds, and every older board environment still
      builds.
- [ ] Flashed the board and ran the hardware tests.
- [ ] Confirmed no file outside `firmware/boards/<name>/`,
      `src/board/<name>/`, and `platformio.ini` changed.

---

## 10. When it is not just a board change

Everything above assumes the new board still has an ESP32-family chip. Those
chips share Wi-Fi, NVS (the small flash storage), FreeRTOS (the task system),
and the Arduino/ESP-IDF toolchain. That shared platform is why
`WifiStation`, `DeviceIdentity`, `StorageService` and the platform services
do not change.

Moving to a completely different chip family (for example an ARM
microcontroller) is a **platform** change, not a board change: the platform
services and every device driver would need new versions too. The board folder
idea still applies, but it would sit on top of a new platform layer.

---

## 11. Glossary

| Term | Meaning |
|---|---|
| Adapter | A class that makes real hardware behave like a port. |
| Board | The physical circuit board the firmware runs on. |
| Board support package (BSP) | Here, the board's `Bsp.cpp` file that defines `makeBoard()`. |
| Build time | When source code is compiled into a firmware image. |
| `board.h` | The pure-data header with one board's pins and facts. |
| Composition root | The single place where objects are created and connected (`main.cpp`). |
| Dependency injection | Passing an object's collaborators into its constructor instead of creating them inside. |
| Environment | A named build configuration in `platformio.ini`; one per board. |
| GPIO | General-purpose input/output: the pins a board can switch or read through code. |
| Include path | A folder the compiler searches for headers named in `#include`. |
| Interface | See **Port**. |
| Null adapter | A harmless adapter used when the board does not have that hardware. |
| Pin | A physical connection point on a chip, identified by a number. |
| Port | A job description made of pure virtual functions, with no hardware attached. |
| Pure data header | A header that contains only constants: no functions, classes, or driver includes. |
| Reserved pin | A pin already used by the board's camera or screen, kept off-limits to the GPIO feature. |
