/*
 * WebPage.cpp — dashboard markup.
 *
 * See WebPage.h. Kept dependency-free: one fetch for /info, one image whose
 * source is refreshed on a timer.
 */

#include "http/WebPage/WebPage.h"

namespace esp32_firmware_apps_apihttp {

const char* WebPage::INDEX_HTML = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ApiHTTP Camera</title>
<style>
  body { font-family: system-ui, -apple-system, sans-serif; margin: 1.5rem; }
  h1 { font-size: 1.25rem; margin: 0 0 .25rem; }
  #id { color: #555; margin: 0 0 1rem; }
  img { max-width: 100%; height: auto; border-radius: 6px; background: #111; }
  nav { margin-top: 1rem; font-size: .9rem; }
  nav a { margin-right: 1rem; }
</style>
</head>
<body>
  <h1>ApiHTTP Camera</h1>
  <p id="id">loading...</p>
  <img id="snap" src="/camera/capture" alt="snapshot">
  <nav><a href="/info">info</a> <a href="/camera/settings">settings</a> <a href="/config">config</a></nav>
  <script>
    fetch('/info').then(function (r) { return r.json(); }).then(function (i) {
      document.getElementById('id').textContent = i.id + ' · ' + i.ip;
    }).catch(function () {
      document.getElementById('id').textContent = 'offline';
    });
    setInterval(function () {
      document.getElementById('snap').src = '/camera/capture?t=' + Date.now();
    }, 2000);
  </script>
</body>
</html>
)rawliteral";

} // namespace esp32_firmware_apps_apihttp
