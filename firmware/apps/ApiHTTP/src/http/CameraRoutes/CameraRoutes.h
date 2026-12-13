/*
 * CameraRoutes.h — still capture, settings, schema and commands.
 *
 * The four endpoints mirror the BLE camera service so a client can move
 * between Wi-Fi and Bluetooth without relearning the camera:
 *
 *   GET  /camera/capture    JPEG bytes            (BLE: CA01 + CA03)
 *   GET  /camera/settings   {"settings":{...}}    (BLE: CA02 read)
 *   POST /camera/settings   {"settings":{...}}    (BLE: CA02 write)
 *   POST /camera/factory_settings  save factory values, runtime untouched
 *   GET  /camera/params     {"params":{...}}      (BLE: CA05)
 *   POST /camera/command    {"cmd":"snapshot"}    (BLE: CA01 commands)
 *
 * Every reply is JSON except the capture, which is the image itself. JSON
 * bodies are the documented form; the old "quality=10" text body is still
 * accepted so an older script keeps working.
 *
 * Settings are always written to NVS, exactly like the BLE side, so a change
 * survives a reboot and the other transport sees it immediately.
 *
 * Failure mapping:
 *   400 bad_request / unknown_key / bad_value / unknown_cmd
 *   500 apply_failed   the sensor rejected a value
 *   500 storage_failed the sensor changed but NVS refused the write
 *   500 capture_failed the sensor returned no frame
 *   503 camera_unavailable  not ready, or the capture lock timed out
 */

#pragma once

#include <Arduino.h>

#include <CameraSettingsCodec.h>
#include <CameraSettingsStore.h>

#include "core/CameraService/CameraService.h"
#include "http/HttpReply/HttpReply.h"
#include "http/Router/Router.h"

namespace esp32_firmware_apps_apihttp {

class CameraRoutes {
public:
    CameraRoutes(CameraService& camera, CameraSettingsStore& store);

    /* Register the five routes. */
    void begin(Router& router);

private:
    void _capture(const Request& request, HttpReply& reply);
    void _settingsGet(HttpReply& reply);
    void _settingsPost(const Request& request, HttpReply& reply);
    void _factorySettingsPost(HttpReply& reply);
    void _paramsGet(HttpReply& reply);
    void _command(const Request& request, HttpReply& reply);

    /* Map a failed acquisition to the right status and error code. */
    void _captureError(const CameraService::Frame& frame, HttpReply& reply);

    /* Parse a settings body: JSON object first, text form as a fallback. */
    bool _parseSettings(const String& body, CameraSettings& settings, String& error);

    /* {"settings":{...}} with the given current values. */
    static String _settingsEnvelope(const CameraSettings& settings);

    CameraService&       _camera;
    CameraSettingsStore& _store;
};

} // namespace esp32_firmware_apps_apihttp
