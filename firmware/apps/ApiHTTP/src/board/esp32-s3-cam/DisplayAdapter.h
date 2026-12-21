/*
 * DisplayAdapter.h — the OLED of the ESP32-S3-CAM as a DisplayPort.
 *
 * Owns the shared DisplayService, configured with the panel pins, address
 * and height from board.h. Maps the port's line operations onto the service's
 * four lines and its fonts. Nothing above this class sees DisplayService.
 */

#pragma once

#include <DisplayService.h>

#include "display/DisplayPort.h"

namespace esp32_firmware_apps_apihttp {

class DisplayAdapter final : public DisplayPort {
public:
    DisplayAdapter();

    bool present() const override { return true; }
    bool begin() override;

    bool text(uint8_t line, const char* value) override;
    void setFont(uint8_t line, DisplayFont font) override;
    void setVisible(uint8_t line, bool visible) override;
    void clear(uint8_t line) override;

private:
    DisplayService _display;
};

} // namespace esp32_firmware_apps_apihttp
