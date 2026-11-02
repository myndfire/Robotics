#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <BLE2902.h>
#include <BLECharacteristic.h>
#include <BLEServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "GpioModule.h"

/*
 * HardwareControlModule — structured HC00 JSON command service.
 *
 * HC01 Write  — JSON command
 * HC02 Notify — JSON response and async events
 * HC03 Read   — JSON capabilities
 */
class HardwareControlModule {
public:
    HardwareControlModule();

    bool begin(GpioModule* gpio, QueueHandle_t event_queue);
    void attach(BLEServer* server);
    void onMtuChanged(uint16_t mtu);
    void onDisconnect();

private:
    static const char* SERVICE_UUID;
    static const char* COMMAND_CHAR_UUID;
    static const char* RESPONSE_CHAR_UUID;
    static const char* CAPABILITIES_CHAR_UUID;

    static const uint16_t TASK_STACK = 8192;
    static const uint8_t TASK_PRIO = 2;
    static const uint8_t COMMAND_QUEUE_DEPTH = 8;
    static const uint16_t MAX_COMMAND_JSON = 256;
    static const uint16_t RESPONSE_BUFFER = 256;
    static const uint32_t GPIO_TIMEOUT_MS = 1000;

    struct RawCommand {
        char json[MAX_COMMAND_JSON];
    };

    GpioModule* _gpio{nullptr};
    QueueHandle_t _commandQueue{nullptr};
    QueueHandle_t _eventQueue{nullptr};
    TaskHandle_t _taskHandle{nullptr};
    uint16_t _mtu{517};

    BLEService* _service{nullptr};
    BLECharacteristic* _commandChr{nullptr};
    BLECharacteristic* _responseChr{nullptr};
    BLECharacteristic* _capabilitiesChr{nullptr};

    void _onCommandWrite();
    void _handleCommand(const char* json);
    void _send(JsonDocument& doc);
    void _sendError(uint32_t id, const char* error);
    void _sendGpioEvent(const GpioModule::Event& event);

    static void _taskEntry(void* pv);
    void _runTask();
};
