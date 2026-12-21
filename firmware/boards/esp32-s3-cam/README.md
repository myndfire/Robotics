# esp32-s3-cam

Pure data for the nulllaborg ESP32-S3-CAM. [`board.h`](board.h) is the only
file that knows this board's wiring: camera pins (OV2640), the SSD1306 OLED
pins and address, which peripherals exist, and the list of reserved GPIOs.
It has no code and no Arduino or driver includes.

## Pin map

| Function | Pins |
|---|---|
| Camera data D0–D7 | 11, 9, 8, 10, 12, 18, 17, 16 |
| Camera sync/clock | VSYNC 6, HREF 7, PCLK 13, XCLK 15 |
| Camera SCCB (I2C) | SDA 4, SCL 5 |
| Camera flash LED | 3 |
| OLED I2C | SDA 41, SCL 42 (SSD1306 at `0x3C`, 128×64) |

PWDN and RESET are not connected (`-1`).

## Using it

Add the folder to an app's PlatformIO environment:

```ini
[env:esp32-s3-cam]
build_flags =
    ...
    -I ../../boards/esp32-s3-cam
```

Source code includes `<board.h>` and reads `board_profile::...`; it never
names the board. A new board is a new folder with its own `board.h` using the
same constant names, selected by that environment's include path.

Board-specific classes (adapters and `makeBoard()`) stay in the app, under
`apps/ApiHTTP/src/board/esp32-s3-cam/`, because they depend on the app's
ports. Build settings that PlatformIO itself needs (PSRAM, flash size,
partitions, monitor speed) remain in the app's `platformio.ini` environment.

To add another board, follow
[`../../BoardSupportConfiguration.md`](../../BoardSupportConfiguration.md).
