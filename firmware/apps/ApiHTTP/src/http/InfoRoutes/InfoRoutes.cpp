/*
 * InfoRoutes.cpp — /info JSON.
 *
 * Built with snprintf because every value is firmware-controlled: a hyphenated
 * ID, a dotted address, a colon-separated MAC, integers and the firmware
 * string, so no escaping is required. The settings routes use ArduinoJson via
 * the shared CameraSettings codec; this small, fixed document does not need it.
 *
 * uptime_ms comes from esp_timer (64-bit microseconds), not millis(), so it
 * keeps counting past 49 days.
 */

#include "http/InfoRoutes/InfoRoutes.h"

#include <ESP.h>
#include <WiFi.h>
#include <esp_timer.h>

#include <CameraSettings.h>

namespace esp32_firmware_apps_apihttp {

/* Reported by GET /info. Bump it when the wire contract changes. */
static const char* FIRMWARE_NAME = "ApiHTTP 1.1.0";

InfoRoutes::InfoRoutes(DeviceIdentity& identity, WifiStation& wifi,
                       CameraService& camera)
    : _identity(identity), _wifi(wifi), _camera(camera) {}

void InfoRoutes::begin(Router& router) {
    router.get("/info", [this](const Request&, HttpReply& reply) {
        _get(reply);
    });
}

void InfoRoutes::_get(HttpReply& reply) {
    const CameraSettings settings = _camera.settings();
    const uint64_t uptimeMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000ULL;

    char body[448];
    snprintf(body, sizeof(body),
             "{\"id\":\"%s\",\"ip\":\"%s\",\"ap_ip\":\"%s\",\"mac\":\"%s\",\"rssi\":%d,"
             "\"channel\":%d,\"ap_clients\":%u,"
             "\"uptime_ms\":%llu,\"free_heap\":%u,\"psram_free\":%u,"
             "\"frame_size\":\"%s\",\"quality\":%u,\"firmware\":\"%s\"}",
             _identity.id().c_str(),
             _wifi.ip().c_str(),
             _wifi.apIp().c_str(),
             WiFi.macAddress().c_str(),
             _wifi.rssi(),
             static_cast<int>(WiFi.channel()),
             static_cast<unsigned>(_wifi.apClients()),
             static_cast<unsigned long long>(uptimeMs),
             static_cast<unsigned>(ESP.getFreeHeap()),
             static_cast<unsigned>(ESP.getFreePsram()),
             CameraSettings::frameSizeName(settings.size),
             static_cast<unsigned>(settings.quality),
             FIRMWARE_NAME);

    reply.json(String(body));
}

} // namespace esp32_firmware_apps_apihttp
