/*
 * Bsp.cpp — ESP32-S3-CAM board: adapters over the shared drivers.
 *
 * This is the only app file that includes <board.h>. The static objects live
 * for the life of the firmware; makeBoard() hands out references and the
 * reserved-pin list straight from the board data.
 */

#include "board/Bsp.h"

#include <board.h>

#include "board/esp32-s3-cam/CameraAdapter.h"
#include "board/esp32-s3-cam/DisplayAdapter.h"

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
