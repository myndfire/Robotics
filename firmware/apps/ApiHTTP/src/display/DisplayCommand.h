/*
 * DisplayCommand.h — JSON command vocabulary for the ApiHTTP display.
 *
 * Turns one JSON command into calls on a DisplayPort and returns the same
 * {"id":N,"ok":...} reply shape the GPIO commands use. Transport independent:
 * DisplayRoutes is the HTTP adapter.
 *
 * Commands:
 *   display.set    {"id","op","line","text","font"?}
 *   display.clear  {"id","op","line"}
 */

#pragma once

#include <Arduino.h>

#include "display/DisplayPort.h"

namespace esp32_firmware_apps_apihttp {

class DisplayCommand {
public:
    /* The GET /display/capabilities document. */
    static const char* capabilitiesJson(const DisplayPort& display);

    /*
     * Run one JSON command.
     *
     * `response` receives the complete JSON reply. Returns false only when the
     * display could not accept the update; the reply still explains why.
     */
    static bool handle(const String& json, DisplayPort& display,
                       String& response);
};

} // namespace esp32_firmware_apps_apihttp
