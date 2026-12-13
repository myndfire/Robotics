/*
 * InfoRoutes.h — GET /info, the machine-readable status of one camera.
 *
 * Everything a host needs to identify and poll a device in a fleet: stable ID,
 * address, MAC, signal, memory, current capture settings and firmware version.
 */

#pragma once

#include <Arduino.h>

#include "core/CameraService/CameraService.h"
#include "core/DeviceIdentity/DeviceIdentity.h"
#include "core/WifiStation/WifiStation.h"
#include "http/HttpReply/HttpReply.h"
#include "http/Router/Router.h"

namespace esp32_firmware_apps_apihttp {

class InfoRoutes {
public:
    InfoRoutes(DeviceIdentity& identity, WifiStation& wifi, CameraService& camera);

    /* Register GET /info. */
    void begin(Router& router);

private:
    void _get(HttpReply& reply);

    DeviceIdentity& _identity;
    WifiStation&    _wifi;
    CameraService&  _camera;
};

} // namespace esp32_firmware_apps_apihttp
