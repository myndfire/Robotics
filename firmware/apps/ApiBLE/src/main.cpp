/*
 * ApiBLE — Unified BLE firmware for ESP32-S3-CAM
 *
 * BLE services:
 *   - HardwareControl HC00: JSON GPIO control (set/get/mode/timed/state)
 *   - Camera         CA00: snapshot, flash, settings, chunked JPEG
 *   - Microphone     AA00: record WAV clips, settings, chunked audio
 *   - Speaker        AB00: upload WAV clips, playback, async status
 *   - Config         CF00: extensible typed NVS config + Serial CLI
 *
 * Target: nulllaborg ESP32-S3-CAM
 *   - 8 MB Flash, 8 MB OPI PSRAM
 *   - OV2640/OV3660 camera
 *   - INMP441 I2S microphone (BCLK=GPIO14, WS=GPIO41, DIN=GPIO42)
 *   - MAX98357A I2S amplifier (BCLK=GPIO47, LRC=GPIO48, DIN=GPIO1)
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
#include <GpioController.h>
#include <GpioScheduler.h>
#include "HardwareControlModule.h"
#include "MicrophoneBleModule.h"
#include "SpeakerBleModule.h"

ApiBleManager         mgr;
GpioScheduler         scheduler;
CameraBleModule       cam;
MicrophoneBleModule   mic;
SpeakerBleModule      spk;
GpioController        gpio;
ConfigBleModule       cfg;
HardwareControlModule hc;
QueueHandle_t         gpioEvents = nullptr;

void setup() {
    Serial.begin(921600);
    delay(500);

    mgr.begin();
    mgr.setMtuCallback([](uint16_t mtu) {
        cam.onMtuChanged(mtu);
        mic.onMtuChanged(mtu);
        hc.onMtuChanged(mtu);
    });
    mgr.setDisconnectCallback([] {
        cam.onDisconnect();
        mic.onDisconnect();
        spk.onDisconnect();
        hc.onDisconnect();
    });

    cam.begin();
    cam.attach(mgr.server());

    mic.begin();
    mic.attach(mgr.server());

    spk.begin();
    spk.attach(mgr.server());

    if (!scheduler.begin()) {
        Serial.println("WARNING: HardwareScheduler failed to initialize");
    }

    gpioEvents = xQueueCreate(8, sizeof(GpioController::Event));
    if (!gpioEvents) {
        Serial.println("WARNING: GPIO event queue creation failed");
    }

    gpio.reservePin(MicrophoneController::DEFAULT_BCLK_PIN);
    gpio.reservePin(MicrophoneController::DEFAULT_WS_PIN);
    gpio.reservePin(MicrophoneController::DEFAULT_DATA_PIN);
    gpio.reservePin(SpeakerController::DEFAULT_BCLK_PIN);
    gpio.reservePin(SpeakerController::DEFAULT_LRC_PIN);
    gpio.reservePin(SpeakerController::DEFAULT_DATA_PIN);

    // One completion callback: BLE turns it into a notification, HTTP ignores it.
    if (!gpio.begin(&scheduler, [](const GpioController::Event& event) {
            if (gpioEvents) xQueueSend(gpioEvents, &event, 0);
        })) {
        Serial.println("WARNING: GpioController initialization failed");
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
    Serial.println("  Mic      AA00 — record WAV clips, settings, chunked audio");
    Serial.println("  Speaker  AB00 — upload WAV clips, playback, async status");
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
