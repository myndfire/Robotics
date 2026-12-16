/*
 * WifiDisplay.cpp — ApiHTTP's Wi-Fi lines on the shared display service.
 *
 * The service handles queues, fonts, visibility and rendering; this file only
 * decides which addresses go on which line and when to persist them.
 */

#include "display/WifiDisplay.h"

namespace esp32_firmware_apps_apihttp {

WifiDisplay::WifiDisplay(::DisplayService& display)
    : _display(display), _key("ip") {}

bool WifiDisplay::begin(const char* nvsNamespace, const char* key) {
    _key = (key && *key) ? key : "ip";

    // Font first, then text: each line gets at most two posts at boot, so
    // the depth-2 line queues cannot fill before the render task drains them.
    _display.line(TITLE_LINE).setFont(::DisplayService::Font::Medium);
    _display.line(TITLE_LINE).text("Wi-Fi IP");

    _display.line(IP_LINE).setFont(::DisplayService::Font::Large);
    _display.line(IP_LINE).text("no Wi-Fi");

    _display.line(AP_LINE).setFont(::DisplayService::Font::Small);
    _display.line(SPARE_LINE).setVisible(false);

    const bool opened =
        _store.open((nvsNamespace && *nvsNamespace) ? nvsNamespace : "net");
    if (!opened) {
        Serial.println("WifiDisplay: NVS unavailable; stored IP not loaded");
        return false;
    }

    String stored;
    if (_store.getString(_key, stored)) {
        stored.trim();
        if (stored.length() > 0) {
            _stationIp = stored;
            _storedIp  = stored;
            _display.line(IP_LINE).text("%s", stored.c_str());
            Serial.printf("WifiDisplay: stored IP %s\n", stored.c_str());
            return true;
        }
    }
    Serial.println("WifiDisplay: no stored IP yet");
    return true;
}

void WifiDisplay::showStation(const String& ip) {
    String value = ip;
    value.trim();
    if (value.length() == 0) return;
    if (value == _stationIp) return;

    _stationIp = value;
    _display.line(IP_LINE).text("%s", value.c_str());

    // Persist only on change: a steady DHCP lease must not wear the flash, and
    // the next boot can show the address before Wi-Fi connects.
    if (_store.isOpen() && value != _storedIp) {
        if (_store.setString(_key, value)) {
            _storedIp = value;
        }
    }
}

void WifiDisplay::showSetupAp(const String& ip) {
    String value = ip;
    value.trim();
    if (value == _apIp) return;

    _apIp = value;
    if (value.length() == 0) {
        _display.line(AP_LINE).clear();
    } else {
        _display.line(AP_LINE).text("AP %s", value.c_str());
    }
}

String WifiDisplay::shownStation() {
    return _stationIp;
}

} // namespace esp32_firmware_apps_apihttp
