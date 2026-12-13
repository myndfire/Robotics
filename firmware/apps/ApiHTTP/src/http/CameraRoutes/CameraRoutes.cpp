/*
 * CameraRoutes.cpp — capture, settings, schema and command handlers.
 *
 * See CameraRoutes.h. Two ideas keep this file small:
 *
 *   - Encoding is not done here. CameraSettingsCodec turns the settings
 *     object into JSON, and CameraSettingsSchema turns the limits into the
 *     params document. This file only moves bytes and picks status codes.
 *   - The capture handler keeps the Frame alive until the JPEG has been
 *     written, which protects the camera buffer while the socket is busy.
 */

#include "http/CameraRoutes/CameraRoutes.h"

#include <ArduinoJson.h>

#include <CameraSettingsSchema.h>

namespace esp32_firmware_apps_apihttp {

CameraRoutes::CameraRoutes(CameraService& camera, CameraSettingsStore& store)
    : _camera(camera), _store(store) {}

void CameraRoutes::begin(Router& router) {
    router.get("/camera/capture", [this](const Request& request, HttpReply& reply) {
        _capture(request, reply);
    });
    router.get("/camera/settings", [this](const Request&, HttpReply& reply) {
        _settingsGet(reply);
    });
    router.post("/camera/settings", [this](const Request& request, HttpReply& reply) {
        _settingsPost(request, reply);
    });
    router.post("/camera/factory_settings", [this](const Request&, HttpReply& reply) {
        _factorySettingsPost(reply);
    });
    router.get("/camera/params", [this](const Request&, HttpReply& reply) {
        _paramsGet(reply);
    });
    router.post("/camera/command", [this](const Request& request, HttpReply& reply) {
        _command(request, reply);
    });
}

// ── Capture ──────────────────────────────────────────────────────────────

void CameraRoutes::_captureError(const CameraService::Frame& frame,
                                 HttpReply& reply) {
    switch (frame.status()) {
        case CaptureStatus::Failed:
            reply.error(500, "capture_failed");
            break;
        case CaptureStatus::NotReady:
        case CaptureStatus::Timeout:
        case CaptureStatus::Ok:
        default:
            // A POST that lands while the camera initialises is not a server
            // fault, and the same request works a second later.
            reply.setRetryAfter(1);
            reply.error(503, "camera_unavailable");
            break;
    }
}

void CameraRoutes::_capture(const Request& request, HttpReply& reply) {
    auto frame = _camera.acquire(request.flag("flash"));

    if (!frame) {
        _captureError(frame, reply);
        return;
    }

    reply.jpeg(frame.data(), frame.length());
}

// ── Settings ─────────────────────────────────────────────────────────────

String CameraRoutes::_settingsEnvelope(const CameraSettings& settings) {
    String body;
    body.reserve(320);
    body += "{\"settings\":";
    body += CameraSettingsCodec::toJson(settings);
    body += '}';
    return body;
}

void CameraRoutes::_settingsGet(HttpReply& reply) {
    reply.json(_settingsEnvelope(_camera.settings()));
}

bool CameraRoutes::_parseSettings(const String& body, CameraSettings& settings,
                                  String& error) {
    String text = body;
    text.trim();
    if (text.length() == 0) {
        error = "bad_request";
        return false;
    }

    // JSON is the documented form. The text form stays as a fallback so an
    // older script or a hand-typed curl keeps working.
    if (text[0] != '{') {
        return CameraSettingsCodec::fromText(text, settings, error);
    }

    // A client may send the GET reply back unchanged. Accept that envelope as
    // well as a flat object, so a read-modify-write round trip needs no
    // unwrapping in the client.
    JsonDocument document;
    if (deserializeJson(document, text) != DeserializationError::Ok) {
        error = "bad_request";
        return false;
    }
    if (document["settings"].is<JsonObjectConst>()) {
        String flat;
        serializeJson(document["settings"], flat);
        return CameraSettingsCodec::fromJson(flat, settings, error);
    }
    return CameraSettingsCodec::fromJson(text, settings, error);
}

void CameraRoutes::_settingsPost(const Request& request, HttpReply& reply) {
    CameraSettings next = _camera.settings();

    String error;
    if (!_parseSettings(request.body(), next, error)) {
        reply.error(400, error.c_str());
        return;
    }

    if (!_camera.applySettings(next)) {
        if (!_camera.isReady()) {
            reply.setRetryAfter(1);
            reply.error(503, "camera_unavailable");
            return;
        }
        reply.error(500, "apply_failed");
        return;
    }

    // Always persist, like the BLE side. The sensor already changed at this
    // point, so a refused write is reported, not rolled back.
    if (!_store.save(next)) {
        reply.error(500, "storage_failed");
        return;
    }

    reply.json(_settingsEnvelope(_camera.settings()));
}

void CameraRoutes::_factorySettingsPost(HttpReply& reply) {
    // A default-constructed CameraSettings is the one canonical definition of
    // every factory value; the same object feeds the params schema.
    const CameraSettings factory;

    // Write only. The sensor is deliberately left alone: the caller asked to
    // change what the next boot starts from, not what the camera is doing now.
    if (!_store.save(factory)) {
        reply.error(500, "storage_failed");
        return;
    }

    String body;
    body.reserve(380);
    body += "{\"factory_settings\":";
    body += CameraSettingsCodec::toJson(factory);
    body += ",\"applied\":false,\"reboot_required\":true}";
    reply.json(body);
}

void CameraRoutes::_paramsGet(HttpReply& reply) {
    String body;
    body.reserve(760);
    body += "{\"params\":";
    body += CameraSettingsSchema::paramsJson();
    body += '}';
    reply.json(body);
}

// ── Commands (BLE CA01 parity) ───────────────────────────────────────────

void CameraRoutes::_command(const Request& request, HttpReply& reply) {
    JsonDocument document;
    if (deserializeJson(document, request.body()) != DeserializationError::Ok ||
        !document.is<JsonObjectConst>()) {
        reply.error(400, "bad_request");
        return;
    }

    const String cmd = document["cmd"] | "";

    if (cmd == "snapshot" || cmd == "flash_snapshot") {
        auto frame = _camera.acquire(cmd == "flash_snapshot");
        if (!frame) {
            _captureError(frame, reply);
            return;
        }

        String body;
        body.reserve(120);
        body += "{\"ok\":true,\"frame\":{\"width\":";
        body += String(frame.get()->width);
        body += ",\"height\":";
        body += String(frame.get()->height);
        body += ",\"bytes\":";
        body += String(static_cast<unsigned>(frame.length()));
        body += "}}";
        reply.json(body);
        return;
    }

    if (cmd == "flash_on" || cmd == "flash_off") {
        const bool on = (cmd == "flash_on");
        if (!_camera.setFlash(on)) {
            reply.setRetryAfter(1);
            reply.error(503, "camera_unavailable");
            return;
        }
        reply.json(on ? "{\"ok\":true,\"flash\":true}"
                      : "{\"ok\":true,\"flash\":false}");
        return;
    }

    reply.error(400, "unknown_cmd");
}

} // namespace esp32_firmware_apps_apihttp
