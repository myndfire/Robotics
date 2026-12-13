/*
 * HttpReply.h — writes a response while the handler still owns its data.
 *
 * Active writer, not a builder: the JPEG is sent inside the handler, so the
 * CameraService::Frame that owns the camera buffer stays alive until the socket
 * has the bytes. Nothing is copied.
 *
 * Every response carries X-Camera-Id and Cache-Control: no-store. A host that
 * keeps a roster uses the header to prove it reached the camera it expected:
 * after a DHCP lease change an address may belong to a different device.
 */

#pragma once

#include <Arduino.h>
#include <WebServer.h>

namespace esp32_firmware_apps_apihttp {

class HttpReply {
public:
    HttpReply(WebServer& server, const String& cameraId);

    /*
     * Send a JPEG without copying it. The buffer must stay valid until this
     * call returns, which is why the Frame lives in the caller's scope.
     */
    void jpeg(const uint8_t* data, size_t length);

    /* Send text/plain. Used for the settings and identity text formats. */
    void text(const String& body);

    /* Send application/json. */
    void json(const String& body);

    /* Send text/html. The pointer must be a static string literal. */
    void html(const char* body);

    /*
     * Send a failure as text/plain "error=<code>".
     *
     * Call setRetryAfter() first for a 503, so a host knows how long to wait
     * before asking again.
     */
    void error(int status, const char* code);

    /* Add "Retry-After: <seconds>" to the next response. */
    void setRetryAfter(uint16_t seconds) { _retryAfter = seconds; }

    /*
     * Send 302 with a Location header.
     *
     * Used by the captive-portal probes: an OS that sees a redirect instead of
     * its "internet is fine" page opens the sign-in sheet.
     */
    void redirect(const String& location);

private:
    void _commonHeaders();

    WebServer& _server;
    String     _cameraId;
    uint16_t   _retryAfter{0};
};

} // namespace esp32_firmware_apps_apihttp
