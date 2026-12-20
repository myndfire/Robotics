/*
 * main.cpp — ApiHTTP composition root.
 *
 * ApiHTTP turns the nulllaborg ESP32-S3-CAM into a Wi-Fi camera: it joins the
 * network through a captive portal on first boot, then serves JPEG stills and
 * camera settings over HTTP. A host reaches it by IP address, or through the
 * always-on setup access point at 192.168.4.1.
 *
 * Boot order, and why:
 *   0. Wi-Fi station mode — the MAC address is unreadable before this, and the
 *      camera ID is derived from the MAC
 *   1. identity  — the setup access point name and DHCP hostname come from it
 *   2. Wi-Fi     — needs the hostname; also starts the setup access point
 *   3. settings  — the camera-store namespace is opened before any route runs
 *   4. system    — admin routes need the command queue
 *   5. HTTP      — once these are alive the control plane answers
 *   6. camera    — last, because it is the slowest and can fail on its own
 *
 * A camera that fails to initialise still serves /info and /config; only
 * /camera/capture answers 503. Starting HTTP before the camera means a slow or
 * broken sensor cannot make the board unreachable.
 */

#include <Arduino.h>
#include <WiFi.h>

#include "core/CameraService/CameraService.h"
#include "core/DeviceIdentity/DeviceIdentity.h"
#include "core/SystemService/SystemService.h"
#include "core/WifiStation/WifiStation.h"
#include "http/HttpApi/HttpApi.h"
#include <CameraSettingsStore.h>
#include <DisplayService.h>
#include "display/WifiDisplay.h"
#include <GpioController.h>
#include <GpioScheduler.h>
#include "persistence/DeviceIdentityStore/DeviceIdentityStore.h"

namespace app = esp32_firmware_apps_apihttp;

/* Serial console speed; must match monitor_speed in platformio.ini. */
static const uint32_t SERIAL_BAUD = 921600;

/* Long enough for the USB-CDC console to attach before the first log lines. */
static const uint32_t SERIAL_SETTLE_MS = 500;

/* How long to wait for the station MAC after WiFi.mode(). */
static const uint32_t MAC_READY_TIMEOUT_MS = 2000;

/*
 * Block until the station MAC is readable.
 *
 * On a board whose NVS was erased, WiFi.mode(WIFI_STA) returns before the
 * driver has finished initialising and WiFi.macAddress() is all zeros. The
 * camera ID, hostname and setup AP name are derived from that MAC, so without
 * this wait a fresh board calls itself CAM-000000.
 */
static void waitForStationMac() {
    const uint32_t start = millis();
    while (millis() - start < MAC_READY_TIMEOUT_MS) {
        const String mac = WiFi.macAddress();
        if (mac.length() > 0 && mac != "00:00:00:00:00:00") {
            return;
        }
        delay(50);
    }
    Serial.println("WARNING: the station MAC never became readable");
}

GpioScheduler            gpioScheduler;
GpioController           gpio;

// 0.96" 128x64 SSD1306 (SSD1306, addr 0x3C) on SDA 41 / SCL 42. Change the
// pins or height here if your panel is wired differently; the service always
// shows four lines (16 px each on 128x64, 8 px each on 128x32).
DisplayService           display(41, 42, 0x3C, 64);
app::WifiDisplay         wifiDisplay(display);
app::DeviceIdentityStore identityStore;
app::DeviceIdentity      identity;
app::WifiStation         wifi;
app::CameraService       camera;
// The settings schema and its NVS adapter are shared with ApiBLE, so they live
// in firmware/services/CameraSettings and are not in the app namespace.
CameraSettingsStore      cameraStore;
app::SystemService       sysService(wifi);
app::HttpApi             http(identity, wifi, camera, cameraStore, identityStore,
                              sysService, gpio);

void setup() {                       // global: Arduino looks for ::setup
    Serial.begin(SERIAL_BAUD);
    delay(SERIAL_SETTLE_MS);

    // Station mode first: WiFi.macAddress() returns all zeros until the Wi-Fi
    // driver is initialised, and the camera ID is derived from that MAC.
    WiFi.mode(WIFI_STA);
    waitForStationMac();

    if (!identityStore.begin()) {
        Serial.println("WARNING: identity NVS unavailable; using the default prefix");
    }
    identity.begin(identityStore.loadPrefix());

    Serial.printf("ApiHTTP booting as %s\n", identity.id().c_str());

    // Before Wi-Fi: show the address saved on the previous boot, so the panel
    // is useful even when the network is not reachable yet.
    if (!display.begin()) {
        Serial.println("WARNING: display service failed; the OLED stays blank");
    } else if (!wifiDisplay.begin()) {
        Serial.println("WARNING: Wi-Fi display NVS unavailable; stored IP not loaded");
    }

    if (!wifi.begin(identity.id(), identity.hostname())) {
        Serial.println("WARNING: no Wi-Fi connection; the stored network may be gone");
        Serial.println("         join the setup network to enter it again");
    } else {
        Serial.printf("Wi-Fi connected: %s\n", wifi.ip().c_str());
        wifiDisplay.showStation(wifi.ip());
    }

    if (!cameraStore.begin()) {
        Serial.println("WARNING: camera settings NVS unavailable; using defaults");
    }

    // GPIO: reserve every camera line before the GPIO store loads, so a stored
    // mode can never reconfigure a pin the sensor is using.
    if (!gpioScheduler.begin()) {
        Serial.println("WARNING: GPIO timer pool failed; timed sets will not work");
    }
    {
        int pins[20];
        const uint8_t count = camera.presetPins(pins, 20);
        for (uint8_t i = 0; i < count; ++i) {
            gpio.reservePin(static_cast<uint8_t>(pins[i]));
        }
        // The display owns its I2C lines; GPIO commands must not steal them.
        gpio.reservePin(display.sdaPin());
        gpio.reservePin(display.sclPin());
    }
    if (!gpio.begin(&gpioScheduler)) {
        Serial.println("WARNING: GPIO controller failed; /gpio will answer errors");
    }

    if (!sysService.begin()) {
        Serial.println("WARNING: system command queue failed; /reboot will not work");
    }

    // HTTP before the camera: the control plane is useful on its own, and a
    // slow or failing camera init must not make the whole board unreachable.
    // Camera routes answer 503 until the sensor is ready.
    http.begin();

    Serial.println("ApiHTTP ready");
    if (wifi.apReady()) {
        wifiDisplay.showSetupAp(wifi.apIp());
        Serial.printf("  setup:     http://%s/  (network %s%s, password %s)\n",
                      wifi.apIp().c_str(), identity.id().c_str(),
                      app::WifiStation::SETUP_AP_SUFFIX,
                      wifi.apPassword().c_str());
    } else {
        Serial.println("WARNING: the setup access point did not start");
    }
    Serial.printf("  dashboard: http://%s/\n", wifi.ip().c_str());
    Serial.printf("  still:     http://%s/camera/capture\n", wifi.ip().c_str());
    Serial.printf("  info:      http://%s/info\n", wifi.ip().c_str());

    if (!camera.begin()) {
        Serial.println("WARNING: camera init failed; /camera/capture will return 503");
    } else if (!camera.applySettings(cameraStore.load())) {
        Serial.println("WARNING: stored camera settings rejected; sensor values kept");
    } else {
        Serial.println("Camera ready");
    }
}

void loop() {                        // global: Arduino looks for ::loop
    http.handleClient();

    switch (wifi.service()) {
        case app::NetEvent::Connected:
            Serial.printf("Wi-Fi reconnected: %s\n", wifi.ip().c_str());
            break;
        case app::NetEvent::Disconnected:
            Serial.println("Wi-Fi disconnected; retrying");
            break;
        case app::NetEvent::None:
            break;
    }

    // Retry until the lines accept the latest addresses: showStation() and
    // showSetupAp() return immediately once the displayed value matches.
    if (wifi.isConnected()) {
        wifiDisplay.showStation(wifi.ip());
    }
    if (wifi.apReady()) {
        wifiDisplay.showSetupAp(wifi.apIp());
    }

    delay(1);
}
