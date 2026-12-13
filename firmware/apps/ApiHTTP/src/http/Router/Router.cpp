/*
 * Router.cpp — route table and request view.
 *
 * See Router.h. WebServer calls one C++ function per registered route, so the
 * table index is captured per route and dispatch is a single array lookup.
 */

#include "http/Router/Router.h"

#include "http/HttpReply/HttpReply.h"

namespace esp32_firmware_apps_apihttp {

// ── Request ──────────────────────────────────────────────────────────────

Request::Request(WebServer& server) : _server(server) {}

bool Request::hasArg(const char* name) const {
    return _server.hasArg(name);
}

String Request::arg(const char* name) const {
    return _server.arg(name);
}

String Request::host() const {
    // WebServer keeps the Host header separately; header() only sees keys
    // registered with collectHeaders(), which this firmware does not use.
    return _server.hostHeader();
}

String Request::body() const {
    // Raw text bodies land in the "plain" argument.
    const String plain = _server.arg("plain");
    if (plain.length() > 0) return plain;

    // Form-encoded bodies are split into arguments by WebServer. Rebuild the
    // original "key=value,key=value" text so one parser serves every client.
    String body;
    const int count = _server.args();
    for (int index = 0; index < count; ++index) {
        const String key = _server.argName(index);
        if (key == "plain") continue;
        if (body.length() > 0) body += ',';
        body += key;
        body += '=';
        body += _server.arg(index);
    }
    return body;
}

bool Request::flag(const char* name) const {
    String value = _server.arg(name);
    value.trim();
    value.toLowerCase();
    return value == "1" || value == "true" || value == "on" || value == "yes";
}

// ── Router ───────────────────────────────────────────────────────────────

Router::Router(WebServer& server, const String& cameraId)
    : _server(server), _cameraId(cameraId) {}

void Router::setCameraId(const String& cameraId) {
    _cameraId = cameraId;
}

bool Router::_add(Method method, const char* path, const Handler& handler) {
    if (_frozen) {
        Serial.printf("[http] route %s rejected: table is frozen\n", path ? path : "(null)");
        return false;
    }
    if (!path || !*path || !handler) return false;

    _routes.push_back(Route{method, String(path), handler});
    return true;
}

bool Router::get(const char* path, Handler handler) {
    return _add(Method::Get, path, handler);
}

bool Router::post(const char* path, Handler handler) {
    return _add(Method::Post, path, handler);
}

void Router::begin() {
    if (_frozen) return;
    _frozen = true;

    for (size_t index = 0; index < _routes.size(); ++index) {
        const HTTPMethod httpMethod =
            (_routes[index].method == Method::Get) ? HTTP_GET : HTTP_POST;
        // Capture the index, not the handler: WebServer stores one function
        // per path and keeps it for the life of the program.
        _server.on(_routes[index].path, httpMethod, [this, index]() {
            _dispatch(index);
        });
    }

    _server.onNotFound([this]() {
        Request request(_server);
        HttpReply reply(_server, _cameraId);
        (void)request;
        reply.error(404, "not_found");
    });
}

void Router::_dispatch(size_t index) {
    if (index >= _routes.size()) return;
    Request request(_server);
    HttpReply reply(_server, _cameraId);
    if (_routes[index].handler) {
        _routes[index].handler(request, reply);
    }
}

} // namespace esp32_firmware_apps_apihttp
