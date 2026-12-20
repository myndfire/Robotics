# DisplayService

A four-line text screen on an SSD1306 OLED. An app decides what goes on each
line, and can control each line's font, visibility and scrolling. The service
composes `DisplayController` and hides I²C, U8g2 and FreeRTOS queues from app
code.

## Dependencies

| Library | Source |
|---|---|
| DisplayController | `firmware/device_drivers/` |
| U8g2 | External (`olikraus/U8g2`) |

## Setup

This is a library, not a flashable project. Add it to an app's
`platformio.ini`:

```ini
lib_extra_dirs =
    ../../device_drivers
    ../../services
lib_deps =
    olikraus/U8g2
```

## Wiring

| OLED pin | ESP32-S3 |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO 41 |
| SCL | GPIO 42 |

## What it shows

Always **four lines**, split evenly by panel height:

| Panel height | Line height | Fonts (`Small` / `Medium` / `Large`) |
|---|---|---|
| 128×64 | 16 px | `helvR08` (10 px) / `helvB08` (10 px bold) / `helvB10` (14 px bold) |
| 128×32 | 8 px | `5x7` / `5x8` / `5x8` |

Each line starts as `Medium` and visible, with no text. The font names are
picked from a small enum, so app code never uses U8g2 symbols.

## API

```cpp
#include <DisplayService.h>

DisplayService display(41, 42, 0x3C, 64);   // SDA, SCL, address, height
if (!display.begin()) {
    // the panel or the render task could not start
}

// Each line is a handle; text is posted to that line's own queue.
display.line(0).text("Wi-Fi IP");
display.line(0).setFont(DisplayService::Font::Medium);
display.line(1).text("%s", "192.168.1.140");
display.line(1).setFont(DisplayService::Font::Large);
display.line(2).text("AP 192.168.4.1");
display.line(2).setFont(DisplayService::Font::Small);
display.line(3).setVisible(false);          // spare line, hidden
```

`display.line(n)` returns line 0–3 (an out-of-range number is clamped to line
3). Its methods are:

| Call | Effect |
|---|---|
| `text(fmt, ...)` | printf-style text; posts it to this line's queue and returns false if it timed out |
| `clear()` | blanks the line and forgets its text |
| `setFont(Font::Small\|Medium\|Large)` | changes the font and repaints the line |
| `setVisible(false)` | blanks the line but remembers its text; `true` brings it back |
| `setScroll(true, msPerStep)` | horizontal marquee for text wider than 128 px |

Other methods: `begin()`, `sdaPin()`, `sclPin()`, `lineHeight()`.
Constants: `DisplayService::LINES` (4), `DisplayService::Font`.

## How the queues work

Every line has its own FreeRTOS queue inside `DisplayController` (depth 2).
`line(n).text(...)` posts to queue `n`; nothing uses a shared screen queue.
One render task created by `begin()` waits on the driver's queue set and
redraws the frame when any line has a message, so different tasks can update
different lines without locking each other. Style changes (`setFont`,
`setVisible`, `setScroll`) update the line's cached text and repost it to the
same queue, so the render task repaints the change.

The service keeps one mutex around its per-line cache; app code does not need
to call any FreeRTOS API. Each line queue holds 2 pending updates; `text()`
waits up to about 250 ms when a queue is full (one I2C frame takes ~25 ms) and
returns false if the update still could not be queued. Callers can retry on
failure; style changes use a shorter 20 ms wait.

## Notes

- `begin()` must be called once before using any line.
- Text longer than 95 characters is truncated to fit the driver's buffer.
- Scrolling only advances while a line's text is wider than the screen.
- Passing the wrong panel height is the usual reason text looks squeezed or
  garbled; match the height to the module (most 0.96" panels are 128×64).
