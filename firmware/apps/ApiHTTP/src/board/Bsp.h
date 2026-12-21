/*
 * Bsp.h — everything that differs between boards, in one struct.
 *
 * The application above this header is board-agnostic. main.cpp calls
 * makeBoard() once and wires the same objects in the same order on every
 * board; what answers each port is decided at build time by the board
 * implementation, not by #ifdefs in core/ or http/.
 *
 * A board is a pure-data header (firmware/boards/<name>/board.h, selected by
 * the PlatformIO environment's include path) plus one Bsp.cpp in the app.
 * It returns references to static objects, so nothing is allocated on the
 * heap and no board object needs a destructor at shutdown.
 *
 * Pins are board data, not part of a port: the reserved list is handed to
 * main so GPIO can avoid the pins the camera and display own. GpioController
 * itself stays in main because every ESP32 board has GPIO.
 */

#pragma once

#include <cstdint>

#include "core/CameraService/CameraPort.h"
#include "display/DisplayPort.h"

namespace esp32_firmware_apps_apihttp {

/* The hardware a board brings. Absent devices are Null ports, never null refs. */
struct Board {
    CameraPort&    camera;
    DisplayPort&   display;
    const uint8_t* reservedPins;   // pins owned by camera / display
    uint8_t        reservedPinCount;
};

/*
 * Defined once per board (src/board/<name>/Bsp.cpp), selected by the
 * PlatformIO environment. esp32-s3-cam wires CameraController and
 * DisplayService; esp32-devkit wires NullCameraPort and NullDisplayPort.
 */
Board makeBoard();

} // namespace esp32_firmware_apps_apihttp
