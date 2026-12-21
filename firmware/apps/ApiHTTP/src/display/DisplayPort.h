/*
 * DisplayPort.h — the four-line text screen that ApiHTTP apps draw on.
 *
 * Owned by src/display, implemented per board. The port is text-only: the
 * panel, its I2C address, queues, fonts and render task stay inside the
 * adapter (DisplayService on the ESP32-S3-CAM). Pins are board data, not part
 * of this interface. No Arduino types cross here.
 *
 * Any line 0..LINES-1 can be used independently; there is no line ownership
 * or reservation. A board without a screen composes NullDisplayPort:
 * present() is false and every call is accepted and dropped, so writers need
 * no board check.
 */

#pragma once

#include <cstdint>

namespace esp32_firmware_apps_apihttp {

enum class DisplayFont : uint8_t {
    Small,
    Medium,
    Large,
};

class DisplayPort {
public:
    static const uint8_t LINES = 4;
    /* Maximum text length per line in bytes, excluding the terminator. */
    static const uint8_t MAX_TEXT = 95;

    virtual ~DisplayPort() = default;

    /* True when this board has a screen at all, before begin() is called. */
    virtual bool present() const = 0;

    /* Start the panel and its render task. False when it did not come up. */
    virtual bool begin() = 0;

    /* Set one line's text in the line's current font. */
    virtual bool text(uint8_t line, const char* value) = 0;

    /* Change one line's font and repaint its cached text. */
    virtual void setFont(uint8_t line, DisplayFont font) = 0;

    /* Blank a line without forgetting its text. */
    virtual void setVisible(uint8_t line, bool visible) = 0;

    /* Blank a line and forget its text. */
    virtual void clear(uint8_t line) = 0;
};

} // namespace esp32_firmware_apps_apihttp
