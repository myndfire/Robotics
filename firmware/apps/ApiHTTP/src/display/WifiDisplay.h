#pragma once

#include <Arduino.h>

#include "display/DisplayPort.h"
#include "platform_services/StorageService/StorageService.h"

namespace esp32_firmware_apps_apihttp {

/*
 * WifiDisplay — what ApiHTTP shows on the four-line screen.
 *
 * DisplayPort (src/display) is the board's screen; on the ESP32-S3-CAM the
 * adapter wraps DisplayService, which owns the panel, line queues and render
 * task. A board without a screen supplies a no-op port. This class is the app
 * policy and knows nothing about either:
 *
 *   line 0   Wi-Fi IP                  (title, Medium)
 *   line 1   192.168.1.16              (station address, Large)
 *   line 2   AP 192.168.4.1            (setup access point, Small)
 *   line 3   (blank, spare)
 *
 * The station address is persisted in NVS (namespace "net", key "ip") only
 * when it changes, so the panel can show it on the next boot before Wi-Fi is
 * up without wearing the flash on every reconnect.
 *
 * main.cpp pushes the addresses from loop(): showStation() on connect and
 * reconnect, showSetupAp() once the setup access point is ready.  The class
 * never reads the Wi-Fi stack itself.
 */

class WifiDisplay {
public:
    explicit WifiDisplay(DisplayPort& display);

    /*
     * Configure the four lines and load the stored address.
     * Returns false when NVS could not be opened; the display still works.
     */
    bool begin(const char* nvsNamespace = "net", const char* key = "ip");

    /* Show the station address; saves it when it changed. */
    void showStation(const String& ip);

    /* Show the setup access point address (line 2). Not persisted. */
    void showSetupAp(const String& ip);

    /* Last station address shown, or "" before the first one. */
    String shownStation();

private:
    static const uint8_t TITLE_LINE = 0;
    static const uint8_t IP_LINE    = 1;
    static const uint8_t AP_LINE    = 2;
    static const uint8_t SPARE_LINE = 3;

    DisplayPort&   _display;
    StorageService _store;
    const char*    _key;

    String _stationIp;   // currently shown
    String _storedIp;    // last value written to NVS
    String _apIp;
};

} // namespace esp32_firmware_apps_apihttp
