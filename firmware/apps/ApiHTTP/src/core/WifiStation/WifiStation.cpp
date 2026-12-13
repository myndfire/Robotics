/*
 * WifiStation.cpp — WiFiManager setup plus latency-friendly station settings.
 *
 * See WifiStation.h. Three details matter for a camera that is polled over
 * HTTP:
 *
 *   1. setHostname() must run before connecting, otherwise the router never
 *      learns the name.
 *   2. WiFi.setSleep(false) costs standby power but removes the 100-300 ms
 *      wake-up delay that modem sleep adds to every request. Without it, a
 *      polling host sees constant multi-hundred-millisecond jitter.
 *   3. The setup access point must start after autoConnect() returns, because
 *      WiFiManager switches the radio back to station-only as the portal
 *      closes.
 */

#include "core/WifiStation/WifiStation.h"

#include <WiFi.h>

namespace esp32_firmware_apps_apihttp {

const char* WifiStation::SETUP_AP_SUFFIX = "-Setup";
const char* WifiStation::SETUP_AP_IP = "192.168.4.1";

bool WifiStation::begin(const String& cameraId, const String& hostname) {
    WiFi.mode(WIFI_STA);
    if (hostname.length() > 0) {
        WiFi.setHostname(hostname.c_str());
    }
    _registerEvents();

    _bootPortal(cameraId, hostname);

    // Start the access point whether or not the station joined. A board whose
    // saved network is gone has no other way in, and the portal above has
    // already closed by the time autoConnect() returns.
    WiFi.mode(WIFI_AP_STA);
    _apStarted = _startSetupAp(cameraId);

    // Modem sleep adds latency to every request; a polled camera wants it off.
    WiFi.setSleep(false);

    _lastConnected = (WiFi.status() == WL_CONNECTED);
    return _lastConnected;
}

bool WifiStation::_bootPortal(const String& cameraId, const String& hostname) {
    if (hostname.length() > 0) {
        _manager.setHostname(hostname.c_str());
    }
    if (PORTAL_TIMEOUT_S > 0) {
        _manager.setConfigPortalTimeout(PORTAL_TIMEOUT_S);
    }

    const String apName = cameraId + SETUP_AP_SUFFIX;
    return _manager.autoConnect(apName.c_str());
}

bool WifiStation::_startSetupAp(const String& cameraId) {
    const String ssid = cameraId + SETUP_AP_SUFFIX;
    // WPA2 with a password derived from the public ID. It keeps a passer-by
    // from joining by accident; it is not a secret, because the ID is in the
    // SSID. The shortest valid ID is 8 characters (1 prefix + "-" + 6 hex),
    // which is exactly the WPA2 minimum.
    String password = cameraId;
    password.toLowerCase();
    _apPassword = password;

    IPAddress local;
    local.fromString(SETUP_AP_IP);
    WiFi.softAPConfig(local, local, IPAddress(255, 255, 255, 0));

    // In AP+STA mode the station and the access point share one radio, so the
    // ESP-IDF forces the access point onto the station channel and ignores the
    // channel argument below.
    const bool ok = WiFi.softAP(ssid.c_str(), password.c_str(), 1, 0, AP_MAX_CLIENTS);

    // A captive portal needs a resolver. Every name a joined client asks for
    // points back here, so the OS portal probe lands on our HTTP server instead
    // of failing, and the sign-in sheet opens on its own.
    //
    // DNSServer answers from its own AsyncUDP callback, so nothing polls it.
    if (ok && !_dns.start(53, "*", local)) {
        Serial.println("WARNING: portal DNS did not start; open the setup address by hand");
    }
    if (ok) {
        // A client that scans the SSID but cannot associate is usually on a
        // channel it does not allow, or is failing the WPA2 handshake.
        Serial.printf("AP: \"%s\" on channel %d\n", ssid.c_str(), WiFi.channel());
    }
    return ok;
}

void WifiStation::_registerEvents() {
    // Without these lines a client that fails to join leaves no trace at all.
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
        const uint8_t* mac = info.wifi_ap_staconnected.mac;
        Serial.printf("AP: client %02X:%02X:%02X:%02X:%02X:%02X joined (aid=%u)\n",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                      static_cast<unsigned>(info.wifi_ap_staconnected.aid));
    }, ARDUINO_EVENT_WIFI_AP_STACONNECTED);

    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
        const uint8_t* mac = info.wifi_ap_stadisconnected.mac;
        Serial.printf("AP: client %02X:%02X:%02X:%02X:%02X:%02X left (reason=%u)\n",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                      static_cast<unsigned>(info.wifi_ap_stadisconnected.reason));
    }, ARDUINO_EVENT_WIFI_AP_STADISCONNECTED);
}

NetEvent WifiStation::service() {
    const bool connected = (WiFi.status() == WL_CONNECTED);
    if (connected == _lastConnected) {
        return NetEvent::None;
    }
    _lastConnected = connected;
    return connected ? NetEvent::Connected : NetEvent::Disconnected;
}

bool WifiStation::isConnected() const {
    return WiFi.status() == WL_CONNECTED;
}

String WifiStation::ip() const {
    if (!isConnected()) return String("0.0.0.0");
    return WiFi.localIP().toString();
}

String WifiStation::apIp() const {
    if (!_apStarted) return String("0.0.0.0");
    return WiFi.softAPIP().toString();
}

bool WifiStation::apReady() const {
    return _apStarted;
}

String WifiStation::apPassword() const {
    return _apPassword;
}

uint8_t WifiStation::apClients() const {
    if (!_apStarted) return 0;
    return static_cast<uint8_t>(WiFi.softAPgetStationNum());
}

int WifiStation::rssi() const {
    if (!isConnected()) return 0;
    return WiFi.RSSI();
}

void WifiStation::resetCredentials() {
    _manager.resetSettings();
    WiFi.disconnect(true, true);
}

} // namespace esp32_firmware_apps_apihttp
