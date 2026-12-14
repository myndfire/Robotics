/*
 * GpioRoutes.h — HTTP transport for the HC00 GPIO service.
 *
 * The command vocabulary and the replies live in GpioCommand, the same code
 * ApiBLE uses, so a GPIO client can move between Wi-Fi and Bluetooth without
 * changing its parser:
 *
 *   POST /gpio/command      {"id":1,"op":"gpio.set","pin":14,"value":1}
 *   GET  /gpio/state        {"ok":true,"pins":[...]}      (gpio.state)
 *   GET  /gpio/capabilities {"protocol":1,"ops":[...]}    (AC03 document)
 *
 * Command replies are HTTP 200 even when `ok` is false: the failure is part of
 * the protocol (invalid_pin, reserved, ...), not an HTTP transport error. Use
 * the `ok` field, exactly as the BLE client does.
 */

#pragma once

#include <Arduino.h>

#include <GpioController.h>

#include "http/HttpReply/HttpReply.h"
#include "http/Router/Router.h"

namespace esp32_firmware_apps_apihttp {

class GpioRoutes {
public:
    explicit GpioRoutes(GpioController& gpio);

    void begin(Router& router);

private:
    void _command(const Request& request, HttpReply& reply);
    void _state(HttpReply& reply);
    void _capabilities(HttpReply& reply);

    GpioController& _gpio;
};

} // namespace esp32_firmware_apps_apihttp
