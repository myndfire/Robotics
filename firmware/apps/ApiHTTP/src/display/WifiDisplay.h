#pragma once

#include <Arduino.h>

#include "display/DisplayPort.h"
#include "platform_services/StorageService/StorageService.h"

namespace esp32_firmware_apps_apihttp {

/*
 * WifiDisplay — what ApiHTTP shows on the screen for Wi-Fi.
 *
 * DisplayPort (src/display) is the board's screen; on the ESP32-S3-CAM the
 * adapter wraps DisplayService, which owns the panel, line queues and render
 * task. A board without a screen supplies a no-op port. This class is the app
 * policy and knows nothing about either:
 *
 *   line 0   192.168.1.16              (station address, Large)
 *   line 1   AP 192.168.4.1            (setup access point, Small)
 *   line 2   (untouched, available)
 *   line 3   (untouched, available)
 *
 * The station and setup AP lines can be chosen at construction time; the
 * defaults are line 0 and line 1. Lines not used by WifiDisplay are left alone
 * so other writers can use them.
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
    explicit WifiDisplay(DisplayPort& display,
                         uint8_t stationIpLine = 0,
                         uint8_t setupApLine = 1);

    /*
     * Configure the Wi-Fi lines and load the stored address.
     * Returns false when NVS could not be opened; the display still works.
     */
    bool begin(const char* nvsNamespace = "net", const char* key = "ip");

    /* Show the station address; saves it when it changed. */
    void showStation(const String& ip);

    /* Show the setup access point address. Not persisted. */
    void showSetupAp(const String& ip);

    /* Last station address shown, or "" before the first one. */
    String shownStation();

private:
    DisplayPort&   _display;
    StorageService _store;
    const char*    _key;
    uint8_t        _stationIpLine;
    uint8_t        _setupApLine;

    String _stationIp;   // currently shown
    String _storedIp;    // last value written to NVS
    String _apIp;
};

} // namespace esp32_firmware_apps_apihttp
