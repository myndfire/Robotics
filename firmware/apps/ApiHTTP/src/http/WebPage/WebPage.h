/*
 * WebPage.h — the dashboard served at GET /.
 *
 * The page refreshes the still every two seconds by appending a cache-busting
 * query string, so browsers cannot serve a stale image. The query is ignored by
 * the capture route, which keeps the firmware simple.
 */

#pragma once

namespace esp32_firmware_apps_apihttp {

class WebPage {
public:
    /* Static HTML, stored in flash-friendly form in WebPage.cpp. */
    static const char* INDEX_HTML;
};

} // namespace esp32_firmware_apps_apihttp
