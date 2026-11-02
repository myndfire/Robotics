/*
 * ApiBLE — Unified BLE firmware for ESP32-S3-CAM
 *
 * BLE services:
 *   - HardwareControl HC00: JSON GPIO control (set/get/mode/timed/state)
 *   - Camera         CA00: snapshot, flash, settings, chunked JPEG
 *   - Config         CF00: extensible typed NVS config + Serial CLI
 *
 * Target: nulllaborg ESP32-S3-CAM
 *   - 8 MB Flash, 8 MB OPI PSRAM
 *   - OV2640/OV3660 camera
 *   - Flash LED on GPIO 3
 *   - USB-C CDC serial
 *   - No onboard NeoPixel
 *   - No OLED
 */

#include <Arduino.h>
#include <BLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "ApiBleManager.h"
#include "CameraBleModule.h"
#include "ConfigBleModule.h"
#include "GpioModule.h"
#include "HardwareControlModule.h"
#include "HardwareScheduler.h"

ApiBleManager         mgr;
HardwareScheduler     scheduler;
CameraBleModule       cam;
GpioModule            gpio;
ConfigBleModule       cfg;
HardwareControlModule hc;
QueueHandle_t         gpioEvents = nullptr;

void setup() {
    Serial.begin(921600);
    delay(500);

    mgr.begin();
    mgr.setMtuCallback([](uint16_t mtu) {
        cam.onMtuChanged(mtu);
        hc.onMtuChanged(mtu);
    });
    mgr.setDisconnectCallback([] {
        cam.onDisconnect();
        hc.onDisconnect();
    });

    cam.begin();
    cam.attach(mgr.server());

    if (!scheduler.begin()) {
        Serial.println("WARNING: HardwareScheduler failed to initialize");
    }

    gpioEvents = xQueueCreate(8, sizeof(GpioModule::Event));
    if (!gpioEvents) {
        Serial.println("WARNING: GPIO event queue creation failed");
    }

    if (!gpio.begin(&scheduler, gpioEvents)) {
        Serial.println("WARNING: GpioModule initialization failed");
    }

    cfg.begin("cfg");
    cfg.attach(mgr.server());

    if (!hc.begin(&gpio, gpioEvents)) {
        Serial.println("WARNING: HardwareControlModule initialization failed");
    }
    hc.attach(mgr.server());

    mgr.startAdvertising();

    Serial.println();
    Serial.println("ApiBLE ready:");
    Serial.println("  Advertising as \"ApiBLE\"");
    Serial.println("  Hardware HC00 — JSON GPIO control + timed sets");
    Serial.println("  Camera   CA00 — snapshot, flash_snapshot, settings, chunked JPEG");
    Serial.println("  Config   CF00 — extensible typed NVS + Serial CLI");
    Serial.println();
    Serial.println("  Serial commands: name <str>, intv <n>, enab 0|1, gain <n.n>,");
    Serial.println("                   cfg key=val, show, list, clear");
    Serial.println();
}

void loop() {
    cfg.handleSerial();
    delay(100);
}
