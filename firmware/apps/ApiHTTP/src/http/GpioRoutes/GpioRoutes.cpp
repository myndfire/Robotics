/*
 * GpioRoutes.cpp — HTTP transport for the HC00 GPIO service.
 *
 * See GpioRoutes.h. Every handler delegates to GpioCommand, so the HTTP route
 * cannot behave differently from the BLE characteristic it mirrors.
 */

#include "http/GpioRoutes/GpioRoutes.h"

#include <GpioCommand.h>

namespace esp32_firmware_apps_apihttp {

GpioRoutes::GpioRoutes(GpioController& gpio) : _gpio(gpio) {}

void GpioRoutes::begin(Router& router) {
    router.post("/gpio/command", [this](const Request& request, HttpReply& reply) {
        _command(request, reply);
    });
    router.get("/gpio/state", [this](const Request&, HttpReply& reply) {
        _state(reply);
    });
    router.get("/gpio/capabilities", [this](const Request&, HttpReply& reply) {
        _capabilities(reply);
    });
}

void GpioRoutes::_command(const Request& request, HttpReply& reply) {
    String response;
    GpioCommand::handle(request.body(), _gpio, response);

    if (response.length() == 0) {
        reply.error(500, "gpio_error");
        return;
    }
    reply.json(response);
}

void GpioRoutes::_state(HttpReply& reply) {
    // The same command the BLE client sends for gpio.state, so the shape of
    // the pins array is identical on both transports.
    String response;
    // id 1, not 0: the controller only posts a result for non-zero ids.
    GpioCommand::handle("{\"id\":1,\"op\":\"gpio.state\"}", _gpio, response);
    if (response.length() == 0) {
        reply.error(500, "gpio_error");
        return;
    }
    reply.json(response);
}

void GpioRoutes::_capabilities(HttpReply& reply) {
    reply.json(GpioCommand::capabilitiesJson());
}

} // namespace esp32_firmware_apps_apihttp
