/*
 * WifiDisplay.cpp — ApiHTTP's Wi-Fi lines on the display port.
 *
 * The board adapter handles queues, fonts, visibility and rendering; this
 * file only decides which addresses go on which line and when to persist
 * them.
 */

#include "display/WifiDisplay.h"

#include <cstdio>

namespace esp32_firmware_apps_apihttp {

WifiDisplay::WifiDisplay(DisplayPort& display, uint8_t stationIpLine,
                         uint8_t setupApLine)
    : _display(display),
      _key("ip"),
      _stationIpLine(stationIpLine),
      _setupApLine(setupApLine) {}

bool WifiDisplay::begin(const char* nvsNamespace, const char* key) {
    _key = (key && *key) ? key : "ip";

    if (_stationIpLine >= DisplayPort::LINES) {
        Serial.printf("WifiDisplay: invalid station IP line %u; using 0\n",
                      _stationIpLine);
        _stationIpLine = 0;
    }
    if (_setupApLine >= DisplayPort::LINES || _setupApLine == _stationIpLine) {
        Serial.printf("WifiDisplay: invalid setup AP line %u; using 1\n",
                      _setupApLine);
        _setupApLine = (_stationIpLine == 1) ? 0 : 1;
    }

    // Font first, then text: each line gets at most two posts at boot, so
    // the depth-2 line queues cannot fill before the render task drains them.
    _display.setFont(_stationIpLine, DisplayFont::Large);
    _display.setFont(_setupApLine, DisplayFont::Small);

    const bool opened =
        _store.open((nvsNamespace && *nvsNamespace) ? nvsNamespace : "net");
    if (!opened) {
        Serial.println("WifiDisplay: NVS unavailable; stored IP not loaded");
        _display.text(_stationIpLine, "no Wi-Fi");
        return false;
    }

    // Load the stored address before posting the station line. Posting a
    // placeholder first would fill the depth-2 line queue (setFont +
    // placeholder + stored) and the third update could be dropped while the
    // render task is busy.
    String stored;
    if (_store.getString(_key, stored)) {
        stored.trim();
        if (stored.length() > 0 && stored != "0.0.0.0") {
            _storedIp = stored;
            if (_display.text(_stationIpLine, stored.c_str())) {
                _stationIp = stored;
                Serial.printf("WifiDisplay: stored IP %s\n", stored.c_str());
            } else {
                Serial.println("WifiDisplay: stored IP update deferred until connect");
            }
            return true;
        }
    }
    _display.text(_stationIpLine, "no Wi-Fi");
    Serial.println("WifiDisplay: no stored IP yet");
    return true;
}

void WifiDisplay::showStation(const String& ip) {
    String value = ip;
    value.trim();
    if (value.length() == 0 || value == "0.0.0.0") return;
    if (value == _stationIp) return;

    // Only mark the address as shown once the line accepted it, so a dropped
    // update is retried on the next loop pass while Wi-Fi is connected.
    if (!_display.text(_stationIpLine, value.c_str())) return;
    _stationIp = value;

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

    if (value.length() == 0) {
        _display.clear(_setupApLine);
        _apIp = value;
    } else {
        char line[24];
        snprintf(line, sizeof(line), "AP %s", value.c_str());
        if (_display.text(_setupApLine, line)) {
            _apIp = value;
        }
    }
}

String WifiDisplay::shownStation() {
    return _stationIp;
}

} // namespace esp32_firmware_apps_apihttp
