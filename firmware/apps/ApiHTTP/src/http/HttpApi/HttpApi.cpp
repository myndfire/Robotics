/*
 * HttpApi.cpp — route registration.
 *
 * See HttpApi.h. Twenty-two routes: the dashboard, five portal probes, six
 * camera endpoints, three GPIO endpoints, two display endpoints, info, two
 * config endpoints and two admin endpoints.
 */

#include "http/HttpApi/HttpApi.h"

#include "http/WebPage/WebPage.h"

namespace esp32_firmware_apps_apihttp {

HttpApi::HttpApi(DeviceIdentity& identity, WifiStation& wifi, CameraService& camera,
                 CameraSettingsStore& cameraStore, DeviceIdentityStore& identityStore,
                 SystemService& system, GpioController& gpio, DisplayPort& display)
    : _identity(identity),
      _router(_server, identity.id()),
      _cameraRoutes(camera, cameraStore),
      _gpioRoutes(gpio),
      _displayRoutes(display),
      _infoRoutes(identity, wifi, camera),
      _identityRoutes(identity, identityStore),
      _adminRoutes(system),
      _portalRoutes(wifi) {}

void HttpApi::begin() {
    // The object graph is built before identity.begin() runs, so apply the real
    // camera ID now that the MAC suffix is known.
    _router.setCameraId(_identity.id());

    _router.get("/", [](const Request&, HttpReply& reply) {
        reply.html(WebPage::INDEX_HTML);
    });

    _cameraRoutes.begin(_router);
    _gpioRoutes.begin(_router);
    _displayRoutes.begin(_router);
    _infoRoutes.begin(_router);
    _identityRoutes.begin(_router);
    _adminRoutes.begin(_router);
    _portalRoutes.begin(_router);

    _router.begin();
    _server.begin();
}

void HttpApi::handleClient() {
    _server.handleClient();
}

} // namespace esp32_firmware_apps_apihttp
