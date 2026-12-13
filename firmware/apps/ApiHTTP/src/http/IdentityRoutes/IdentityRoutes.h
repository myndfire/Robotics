/*
 * IdentityRoutes.h — the camera's name.
 *
 *   GET  /config   text/plain "id=...,prefix=...,hostname=..."
 *   POST /config   text/plain "id=...,reboot_required=1"
 *
 * The POST body is "prefix=GARAGE". A query argument prefix=GARAGE works too,
 * so both "curl -d ..." and "curl -X POST /config?prefix=GARAGE" behave the
 * same.
 *
 * A prefix change takes effect after a reboot, because the DHCP hostname is set
 * while connecting to Wi-Fi. The response says so.
 */

#pragma once

#include <Arduino.h>

#include "core/DeviceIdentity/DeviceIdentity.h"
#include "http/HttpReply/HttpReply.h"
#include "http/Router/Router.h"
#include "persistence/DeviceIdentityStore/DeviceIdentityStore.h"

namespace esp32_firmware_apps_apihttp {

class IdentityRoutes {
public:
    IdentityRoutes(DeviceIdentity& identity, DeviceIdentityStore& store);

    /* Register GET /config and POST /config. */
    void begin(Router& router);

private:
    void _get(HttpReply& reply);
    void _post(const Request& request, HttpReply& reply);

    DeviceIdentity&      _identity;
    DeviceIdentityStore& _store;
};

} // namespace esp32_firmware_apps_apihttp
