/*
 * AdminRoutes.cpp — reboot and Wi-Fi reset handlers.
 *
 * See AdminRoutes.h. The reply is written after the command is queued, never
 * after the action runs.
 */

#include "http/AdminRoutes/AdminRoutes.h"

namespace esp32_firmware_apps_apihttp {

AdminRoutes::AdminRoutes(SystemService& system) : _system(system) {}

void AdminRoutes::begin(Router& router) {
    router.post("/reboot", [this](const Request&, HttpReply& reply) {
        _reboot(reply);
    });
    router.post("/wifi/reset", [this](const Request&, HttpReply& reply) {
        _wifiReset(reply);
    });
}

void AdminRoutes::_rejectBusy(HttpReply& reply) {
    reply.setRetryAfter(1);
    reply.error(503, "busy");
}

void AdminRoutes::_reboot(HttpReply& reply) {
    if (!_system.requestReboot()) {
        _rejectBusy(reply);
        return;
    }
    reply.json("{\"status\":\"rebooting\"}");
}

void AdminRoutes::_wifiReset(HttpReply& reply) {
    if (!_system.requestWifiReset()) {
        _rejectBusy(reply);
        return;
    }
    reply.json("{\"status\":\"resetting\"}");
}

} // namespace esp32_firmware_apps_apihttp
