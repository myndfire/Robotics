/*
 * DisplayRoutes.cpp — HTTP transport for the ApiHTTP display commands.
 */

#include "http/DisplayRoutes/DisplayRoutes.h"

#include "display/DisplayCommand.h"

namespace esp32_firmware_apps_apihttp {

DisplayRoutes::DisplayRoutes(DisplayPort& display) : _display(display) {}

void DisplayRoutes::begin(Router& router) {
    router.post("/display/command", [this](const Request& request, HttpReply& reply) {
        _command(request, reply);
    });
    router.get("/display/capabilities", [this](const Request&, HttpReply& reply) {
        _capabilities(reply);
    });
}

void DisplayRoutes::_command(const Request& request, HttpReply& reply) {
    String response;
    DisplayCommand::handle(request.body(), _display, response);

    if (response.length() == 0) {
        reply.error(500, "display_error");
        return;
    }
    reply.json(response);
}

void DisplayRoutes::_capabilities(HttpReply& reply) {
    reply.json(String(DisplayCommand::capabilitiesJson(_display)));
}

} // namespace esp32_firmware_apps_apihttp
