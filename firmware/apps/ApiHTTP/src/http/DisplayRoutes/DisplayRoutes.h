/*
 * DisplayRoutes.h — HTTP transport for the ApiHTTP display commands.
 *
 *   POST /display/command      {"id":1,"op":"display.set","line":2,"text":"Hi"}
 *   GET  /display/capabilities {"protocol":1,"present":true,"lines":4,...}
 *
 * Command replies are HTTP 200 even when `ok` is false: the failure is part
 * of the protocol, exactly like the GPIO routes.
 */

#pragma once

#include <Arduino.h>

#include "display/DisplayPort.h"
#include "http/HttpReply/HttpReply.h"
#include "http/Router/Router.h"

namespace esp32_firmware_apps_apihttp {

class DisplayRoutes {
public:
    explicit DisplayRoutes(DisplayPort& display);

    void begin(Router& router);

private:
    void _command(const Request& request, HttpReply& reply);
    void _capabilities(HttpReply& reply);

    DisplayPort& _display;
};

} // namespace esp32_firmware_apps_apihttp
