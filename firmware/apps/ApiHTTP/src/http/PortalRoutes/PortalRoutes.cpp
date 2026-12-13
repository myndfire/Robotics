/*
 * PortalRoutes.cpp — redirect the OS connectivity probes to the dashboard.
 *
 * See PortalRoutes.h. The redirect target is the Host the client used, so the
 * sheet opens on the address the client can actually reach: 192.168.4.1 from
 * the setup network, or the DHCP address when the check comes from the LAN.
 */

#include "http/PortalRoutes/PortalRoutes.h"

#include "http/HttpReply/HttpReply.h"

namespace esp32_firmware_apps_apihttp {

namespace {

/* Probe paths, one per operating system. */
const char* const PROBE_PATHS[] = {
    "/generate_204",        // Android
    "/hotspot-detect.html", // iOS and macOS
    "/connecttest.txt",     // Windows
    "/ncsi.txt",            // Windows, older builds
    "/success.txt",         // Firefox
};

} // namespace

PortalRoutes::PortalRoutes(WifiStation& wifi) : _wifi(wifi) {}

void PortalRoutes::begin(Router& router) {
    for (const char* path : PROBE_PATHS) {
        router.get(path, [this](const Request& request, HttpReply& reply) {
            String host = request.host();
            if (host.length() == 0) {
                host = _wifi.apIp();
            }
            reply.redirect("http://" + host + "/");
        });
    }
}

} // namespace esp32_firmware_apps_apihttp
