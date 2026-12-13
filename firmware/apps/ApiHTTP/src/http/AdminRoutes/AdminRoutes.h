/*
 * AdminRoutes.h — destructive actions.
 *
 *   POST /reboot      text/plain "rebooting"
 *   POST /wifi/reset  text/plain "resetting"
 *
 * Both only queue the command. SystemService's worker performs it after
 * REBOOT_GRACE_MS, so the response reaches the client before the chip restarts.
 *
 * When the command queue is full the request is rejected with 503 busy and a
 * Retry-After header, because silently dropping a reboot request would look
 * like success to the client.
 */

#pragma once

#include <Arduino.h>

#include "core/SystemService/SystemService.h"
#include "http/HttpReply/HttpReply.h"
#include "http/Router/Router.h"

namespace esp32_firmware_apps_apihttp {

class AdminRoutes {
public:
    explicit AdminRoutes(SystemService& system);

    /* Register POST /reboot and POST /wifi/reset. */
    void begin(Router& router);

private:
    void _reboot(HttpReply& reply);
    void _wifiReset(HttpReply& reply);
    void _rejectBusy(HttpReply& reply);

    SystemService& _system;
};

} // namespace esp32_firmware_apps_apihttp
