/*
 * HttpApi.h — owns the WebServer and wires the route modules together.
 *
 * Declaration order matters: WebServer must be constructed before the Router
 * that attaches to it, and the Router before the modules that register routes.
 *
 * main.cpp calls begin() once and handleClient() from loop().
 */

#pragma once

#include <Arduino.h>
#include <WebServer.h>

#include "core/CameraService/CameraService.h"
#include "core/DeviceIdentity/DeviceIdentity.h"
#include "core/SystemService/SystemService.h"
#include "core/WifiStation/WifiStation.h"
#include "display/DisplayPort.h"
#include "http/AdminRoutes/AdminRoutes.h"
#include <GpioController.h>

#include "http/CameraRoutes/CameraRoutes.h"
#include "http/DisplayRoutes/DisplayRoutes.h"
#include "http/GpioRoutes/GpioRoutes.h"
#include "http/IdentityRoutes/IdentityRoutes.h"
#include "http/InfoRoutes/InfoRoutes.h"
#include "http/PortalRoutes/PortalRoutes.h"
#include "http/Router/Router.h"
#include <CameraSettingsStore.h>
#include "persistence/DeviceIdentityStore/DeviceIdentityStore.h"

namespace esp32_firmware_apps_apihttp {

class HttpApi {
public:
    /* HTTP port. Standard 80, so hosts need no port in the URL. */
    static const uint16_t PORT = 80;

    HttpApi(DeviceIdentity& identity, WifiStation& wifi, CameraService& camera,
            CameraSettingsStore& cameraStore, DeviceIdentityStore& identityStore,
            SystemService& system, GpioController& gpio, DisplayPort& display);

    /* Register every route and start listening. */
    void begin();

    /* Service one client. Call from loop(). */
    void handleClient();

private:
    DeviceIdentity& _identity;         // declared before _router: used by begin()
    WebServer      _server{PORT};      // declared before _router
    Router         _router;
    CameraRoutes   _cameraRoutes;
    GpioRoutes     _gpioRoutes;
    DisplayRoutes  _displayRoutes;
    InfoRoutes     _infoRoutes;
    IdentityRoutes _identityRoutes;
    AdminRoutes    _adminRoutes;
    PortalRoutes   _portalRoutes;
};

} // namespace esp32_firmware_apps_apihttp
