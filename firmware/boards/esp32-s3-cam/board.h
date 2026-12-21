/*
 * board.h — pure data for the nulllaborg ESP32-S3-CAM.
 *
 * This is the only file that knows the wiring of this board. It contains
 * constants only: no classes, no functions, no Arduino or driver headers.
 *
 * An app selects this board by adding its folder to the include path:
 *
 *   build_flags = -I ../../boards/esp32-s3-cam
 *
 * Source files write `#include <board.h>` and `board_profile::DISPLAY_SDA`.
 * A different board has its own folder and its own board.h with the same
 * names, so no source file outside this folder mentions a board name.
 */

#pragma once

#include <cstdint>

namespace board_profile {

inline constexpr const char* NAME = "esp32-s3-cam";

/* Which peripherals the board wires up. */
inline constexpr bool HAS_CAMERA  = true;
inline constexpr bool HAS_DISPLAY = true;

/* Camera: OV2640 on the S3-CAM header. -1 means not connected. */
inline constexpr uint8_t CAM_D0    = 11;
inline constexpr uint8_t CAM_D1    = 9;
inline constexpr uint8_t CAM_D2    = 8;
inline constexpr uint8_t CAM_D3    = 10;
inline constexpr uint8_t CAM_D4    = 12;
inline constexpr uint8_t CAM_D5    = 18;
inline constexpr uint8_t CAM_D6    = 17;
inline constexpr uint8_t CAM_D7    = 16;
inline constexpr uint8_t CAM_VSYNC = 6;
inline constexpr uint8_t CAM_HREF  = 7;
inline constexpr uint8_t CAM_PCLK  = 13;
inline constexpr uint8_t CAM_XCLK  = 15;
inline constexpr uint8_t CAM_SDA   = 4;
inline constexpr uint8_t CAM_SCL   = 5;
inline constexpr int8_t  CAM_PWDN  = -1;
inline constexpr int8_t  CAM_RESET = -1;
inline constexpr uint8_t CAM_LED   = 3;

/* Display: 0.96" 128x64 SSD1306 on I2C. */
inline constexpr uint8_t DISPLAY_SDA     = 41;
inline constexpr uint8_t DISPLAY_SCL     = 42;
inline constexpr uint8_t DISPLAY_ADDRESS = 0x3C;
inline constexpr uint8_t DISPLAY_HEIGHT  = 64;

/*
 * Every GPIO this board wires to a peripheral. The app reserves these before
 * a GPIO command can touch them, so no pin appears in two places.
 */
inline constexpr uint8_t RESERVED_PINS[] = {
    CAM_D0, CAM_D1, CAM_D2, CAM_D3, CAM_D4, CAM_D5, CAM_D6, CAM_D7,
    CAM_VSYNC, CAM_HREF, CAM_PCLK, CAM_XCLK, CAM_SDA, CAM_SCL, CAM_LED,
    DISPLAY_SDA, DISPLAY_SCL,
};

} // namespace board_profile
