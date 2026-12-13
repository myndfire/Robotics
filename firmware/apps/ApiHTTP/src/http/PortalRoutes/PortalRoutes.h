/*
 * PortalRoutes.h — captive-portal probes.
 *
 * A phone or laptop joined to the setup access point checks whether the
 * network has internet before it treats it as usable. Each operating system
 * asks a well-known URL. This firmware resolves every name to the board
 * (WifiStation's DNS server), so the probe arrives here; answering with a
 * redirect makes the OS open its sign-in sheet, which then loads the
 * dashboard.
 *
 * Only these paths redirect. Every other path keeps its normal response, so
 * the 404 contract in API.md still holds.
 *
 * Source: the probes below are the URLs each OS has used for years; they are
 * not part of this firmware's API and may change with an OS release.
 */

#pragma once

#include <Arduino.h>

#include "http/Router/Router.h"
#include "core/WifiStation/WifiStation.h"

namespace esp32_firmware_apps_apihttp {

class PortalRoutes {
public:
    explicit PortalRoutes(WifiStation& wifi);

    void begin(Router& router);

private:
    WifiStation& _wifi;
};

} // namespace esp32_firmware_apps_apihttp
