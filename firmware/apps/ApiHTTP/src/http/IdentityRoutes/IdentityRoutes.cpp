/*
 * IdentityRoutes.cpp — read and change the camera's name.
 *
 * See IdentityRoutes.h. The prefix is the only user-editable part of the
 * identity; the MAC suffix always comes from the hardware.
 *
 * Both replies are JSON, like every other ApiHTTP API endpoint:
 *
 *   GET  /config  {"id":"CAM-4015F0","prefix":"CAM","hostname":"cam-4015f0"}
 *   POST /config  {"prefix":"GARAGE"}  →  {"id":"GARAGE-A1B2C3",
 *                                          "prefix":"GARAGE",
 *                                          "reboot_required":true}
 */

#include "http/IdentityRoutes/IdentityRoutes.h"

#include <ArduinoJson.h>

namespace esp32_firmware_apps_apihttp {

IdentityRoutes::IdentityRoutes(DeviceIdentity& identity, DeviceIdentityStore& store)
    : _identity(identity), _store(store) {}

void IdentityRoutes::begin(Router& router) {
    router.get("/config", [this](const Request&, HttpReply& reply) {
        _get(reply);
    });
    router.post("/config", [this](const Request& request, HttpReply& reply) {
        _post(request, reply);
    });
}

void IdentityRoutes::_get(HttpReply& reply) {
    String body = "{\"id\":\"" + _identity.id() + "\",";
    body += "\"prefix\":\"" + _identity.prefix() + "\",";
    body += "\"hostname\":\"" + _identity.hostname() + "\"}";
    reply.json(body);
}

/* Read the prefix from a JSON body, a form field, or a bare value. */
static String prefixFromRequest(const Request& request) {
    if (request.hasArg("prefix")) {
        return request.arg("prefix");
    }

    String body = request.body();
    body.trim();

    if (body.startsWith("{")) {
        JsonDocument document;
        if (deserializeJson(document, body) == DeserializationError::Ok) {
            return String(document["prefix"] | "");
        }
        return String();
    }

    // Old forms: "prefix=GARAGE" or a bare "GARAGE".
    const int equals = body.indexOf('=');
    if (equals >= 0) body = body.substring(equals + 1);
    return body;
}

void IdentityRoutes::_post(const Request& request, HttpReply& reply) {
    String prefix = prefixFromRequest(request);
    prefix.trim();
    while (prefix.endsWith(",")) {
        prefix.remove(prefix.length() - 1);
        prefix.trim();
    }

    String error;
    if (!DeviceIdentity::isValidPrefix(prefix, error)) {
        reply.error(400, error.c_str());
        return;
    }

    if (!_store.savePrefix(prefix)) {
        reply.error(500, "storage_failed");
        return;
    }

    _identity.setPrefix(prefix);

    String body = "{\"id\":\"" + _identity.id() + "\",";
    body += "\"prefix\":\"" + _identity.prefix() + "\",";
    body += "\"reboot_required\":true}";
    reply.json(body);
}

} // namespace esp32_firmware_apps_apihttp
