/*
 * WifiStation.h — joins the shared Wi-Fi network through a captive portal.
 *
 * On first boot, or after POST /wifi/reset, there are no saved credentials, so
 * WiFiManager starts an access point named "<ID>-Setup". A phone or laptop
 * joins it, a setup page opens, and the credentials are typed there. They are
 * stored by WiFiManager in its own NVS namespace, not by this app.
 *
 * The portal has no timeout on purpose. A device that cannot join Wi-Fi has no
 * other job to do, and a timeout turns one failed boot into a restart loop.
 *
 * Once the station is up, the same access point is started again and left
 * running at SETUP_AP_IP. The station address comes from DHCP and can change
 * between sites, so the fixed setup address is the one entry point that works
 * at every premises. Station and access point share one radio, so a laptop
 * joined to the setup network slows a capture down while it is connected.
 *
 * This class never reboots. When a caller needs a restart it asks
 * SystemService, so the HTTP response is written first.
 */

#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WiFiManager.h>

namespace esp32_firmware_apps_apihttp {

/* What changed on the station interface since the last service() call. */
enum class NetEvent : uint8_t {
    None,         // no change
    Connected,    // the station just obtained an address
    Disconnected  // the station just lost its address
};

class WifiStation {
public:
    /* 0 keeps the setup portal open until credentials are saved. */
    static const uint16_t PORTAL_TIMEOUT_S = 0;

    /* Suffix appended to the camera ID for the setup access point name. */
    static const char* SETUP_AP_SUFFIX;   // "-Setup"

    /* Fixed address of the setup access point, on every network. */
    static const char* SETUP_AP_IP;       // "192.168.4.1"

    /* Setup clients. One laptop is enough; more only steals radio time. */
    static const uint8_t AP_MAX_CLIENTS = 2;

    /*
     * Connect using stored credentials, starting the captive portal when none
     * are saved, then start the always-on setup access point.
     *
     * cameraId — used for the setup access point name, e.g. CAM-A1B2C3-Setup.
     * hostname — sent to the DHCP server so the router lists the device.
     *
     * Returns false when the station did not connect. The access point is up
     * either way, so a board with stale credentials stays reachable.
     */
    bool begin(const String& cameraId, const String& hostname);

    /*
     * Poll the station state. Call from loop(); this only reads WiFi.status().
     *
     * The camera prints its address once at boot, so without this a reconnect
     * after a router restart would stay silent and the old address would look
     * like a dead camera.
     */
    NetEvent service();

    /* True while the station has an IP address. */
    bool isConnected() const;

    /* Dotted IPv4 address, or "0.0.0.0" when not connected. */
    String ip() const;

    /* Setup access point address, or "0.0.0.0" when it did not start. */
    String apIp() const;

    /* WPA2 password of the setup access point: the camera ID in lower case. */
    String apPassword() const;

    /* Clients currently joined to the setup access point. */
    uint8_t apClients() const;

    /* True when the setup access point is running. */
    bool apReady() const;

    /* Signal strength in dBm; 0 when not connected. */
    int rssi() const;

    /* Forget the saved network. Does not reboot; SystemService does. */
    void resetCredentials();

private:
    bool _bootPortal(const String& cameraId, const String& hostname);
    bool _startSetupAp(const String& cameraId);
    void _registerEvents();

    WiFiManager _manager;
    DNSServer   _dns;
    String      _apPassword;
    bool        _apStarted{false};
    bool        _lastConnected{false};
};

} // namespace esp32_firmware_apps_apihttp
