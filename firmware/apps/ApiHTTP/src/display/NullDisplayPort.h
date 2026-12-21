/*
 * NullDisplayPort.h — the screen of a board that has none.
 *
 * present() and begin() are false, every draw call succeeds and is dropped.
 * WifiDisplay keeps posting text into it, so a devkit runs the same Wi-Fi
 * logic with no display output and no warning about a panel that was never
 * expected to exist.
 */

#pragma once

#include "display/DisplayPort.h"

namespace esp32_firmware_apps_apihttp {

class NullDisplayPort final : public DisplayPort {
public:
    bool present() const override { return false; }
    bool begin() override { return false; }

    bool text(uint8_t, const char*) override { return true; }
    void setFont(uint8_t, DisplayFont) override {}
    void setVisible(uint8_t, bool) override {}
    void clear(uint8_t) override {}
};

} // namespace esp32_firmware_apps_apihttp
