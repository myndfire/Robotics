/*
 * HttpReply.cpp — response writing.
 *
 * See HttpReply.h. WebServer buffers extra headers in _responseHeaders and
 * emits them from _prepareHeader, so sendHeader() must run before send().
 */

#include "http/HttpReply/HttpReply.h"

namespace esp32_firmware_apps_apihttp {

HttpReply::HttpReply(WebServer& server, const String& cameraId)
    : _server(server), _cameraId(cameraId) {}

void HttpReply::_commonHeaders() {
    _server.sendHeader("X-Camera-Id", _cameraId);
    _server.sendHeader("Cache-Control", "no-store");
    if (_retryAfter > 0) {
        char value[8];
        snprintf(value, sizeof(value), "%u", static_cast<unsigned>(_retryAfter));
        _server.sendHeader("Retry-After", value);
    }
}

void HttpReply::jpeg(const uint8_t* data, size_t length) {
    _commonHeaders();
    // Declare the length, then stream the buffer straight to the socket. The
    // empty body argument is intentional: the bytes follow through sendContent.
    _server.setContentLength(length);
    _server.send(200, "image/jpeg", "");
    if (data && length > 0) {
        _server.sendContent(reinterpret_cast<const char*>(data), length);
    }
}

void HttpReply::text(const String& body) {
    _commonHeaders();
    _server.send(200, "text/plain", body);
}

void HttpReply::json(const String& body) {
    _commonHeaders();
    _server.send(200, "application/json", body);
}

void HttpReply::html(const char* body) {
    _commonHeaders();
    _server.send(200, "text/html", body ? body : "");
}

void HttpReply::error(int status, const char* code) {
    _commonHeaders();
    // One error shape for every endpoint: {"error":"code"}. A client can parse
    // the body the same way whether the status is 400, 500 or 503.
    String body = "{\"error\":\"";
    body += (code && *code) ? code : "unknown";
    body += "\"}";
    _server.send(status, "application/json", body);
}

void HttpReply::redirect(const String& location) {
    _commonHeaders();
    _server.sendHeader("Location", location);
    // The body is only a fallback for a client that ignores Location.
    String body = "moved to ";
    body += location;
    _server.send(302, "text/plain", body);
}

} // namespace esp32_firmware_apps_apihttp
