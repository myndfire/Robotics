/*
 * Router.h — a small route table over Arduino's WebServer.
 *
 * Exact paths only. WebServer already splits the query string into arguments
 * and decodes form-encoded POST bodies, so the router does not parse URLs.
 *
 * Routes are stored in a growable list: adding an endpoint needs no constant
 * to bump and no pre-sized array to keep in step. begin() freezes the list and
 * hands it to WebServer, so dispatch never allocates and a late registration
 * is reported instead of silently ignored.
 */

#pragma once

#include <Arduino.h>
#include <WebServer.h>
#include <functional>
#include <vector>

namespace esp32_firmware_apps_apihttp {

class HttpReply;

enum class Method : uint8_t { Get, Post };

/*
 * Read-only view over the request being handled.
 *
 * Argument lookup covers both the query string (GET) and form-encoded POST
 * bodies. body() additionally understands raw text bodies, which is what
 * "curl -d 'quality=10,size=vga'" and "curl -d 'prefix=GARAGE'" produce.
 */
class Request {
public:
    explicit Request(WebServer& server);

    /* True when the argument is present, even if its value is empty. */
    bool hasArg(const char* name) const;

    /* Argument value, or "" when absent. */
    String arg(const char* name) const;

    /*
     * Body text in "key=value,key=value" form, whatever the client sent.
     *
     * - A raw text body (Content-Type without a form encoding) is returned
     *   unchanged.
     * - A form-encoded body is rebuilt from the decoded arguments, so
     *   "curl -d 'quality=10,size=vga'" returns "quality=10,size=vga".
     *
     * Returns "" when the request has no body.
     */
    String body() const;

    /* Boolean argument: "1", "true", "on" or "yes" (any case) is true. */
    bool flag(const char* name) const;

    /* Request Host header (address the client used), or "" when absent. */
    String host() const;

private:
    WebServer& _server;
};

using Handler = std::function<void(const Request&, HttpReply&)>;

class Router {
public:
    Router(WebServer& server, const String& cameraId);

    /*
     * Update the camera ID used for the X-Camera-Id header.
     *
     * The composition root builds objects before the identity is known, so the
     * real ID is applied from HttpApi::begin().
     */
    void setCameraId(const String& cameraId);

    /* Register a handler. False when it is already frozen or invalid. */
    bool get(const char* path, Handler handler);
    bool post(const char* path, Handler handler);

    /*
     * Freeze the table, attach the routes to the WebServer, and install the
     * 404 handler that replies error=not_found.
     */
    void begin();

private:
    struct Route {
        Method  method;
        String  path;
        Handler handler;
    };

    bool _add(Method method, const char* path, const Handler& handler);
    void _dispatch(size_t index);

    // One entry per endpoint. Grows while routes are registered, then only
    // read after begin(): dispatch never reallocates or mutates it.
    std::vector<Route> _routes;
    bool               _frozen{false};
    WebServer& _server;
    String     _cameraId;
};

} // namespace esp32_firmware_apps_apihttp
