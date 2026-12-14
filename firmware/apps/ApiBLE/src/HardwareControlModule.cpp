/*
 * HardwareControlModule.cpp — BLE transport for the HC00 GPIO service.
 *
 * The parsing and the reply shapes live in GpioCommand; this file only handles
 * BLE queues, characteristics and notifications, so the HTTP GPIO routes can
 * reuse the exact same behaviour.
 */

#include "HardwareControlModule.h"

#include <GpioCommand.h>

const char* HardwareControlModule::SERVICE_UUID =
    "0000ac00-0000-1000-8000-00805f9b34fb";
const char* HardwareControlModule::COMMAND_CHAR_UUID =
    "0000ac01-0000-1000-8000-00805f9b34fb";
const char* HardwareControlModule::RESPONSE_CHAR_UUID =
    "0000ac02-0000-1000-8000-00805f9b34fb";
const char* HardwareControlModule::CAPABILITIES_CHAR_UUID =
    "0000ac03-0000-1000-8000-00805f9b34fb";

HardwareControlModule::HardwareControlModule() {}

bool HardwareControlModule::begin(GpioController* gpio, QueueHandle_t event_queue) {
    _gpio = gpio;
    _eventQueue = event_queue;
    _commandQueue = xQueueCreate(COMMAND_QUEUE_DEPTH, sizeof(RawCommand));
    if (!_commandQueue) {
        Serial.println("HardwareControlModule: command queue creation failed");
        return false;
    }

    xTaskCreatePinnedToCore(_taskEntry, "hc_task", TASK_STACK,
                            this, TASK_PRIO, &_taskHandle, 1);

    Serial.println("HardwareControlModule: started");
    return true;
}

void HardwareControlModule::attach(BLEServer* server) {
    _service = server->createService(SERVICE_UUID);

    _commandChr = _service->createCharacteristic(
        COMMAND_CHAR_UUID, BLECharacteristic::PROPERTY_WRITE);
    {
        class CB : public BLECharacteristicCallbacks {
            HardwareControlModule* _m;
        public:
            CB(HardwareControlModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override {
                (void)c;
                _m->_onCommandWrite();
            }
        };
        _commandChr->setCallbacks(new CB(this));
    }

    _responseChr = _service->createCharacteristic(
        RESPONSE_CHAR_UUID, BLECharacteristic::PROPERTY_NOTIFY);
    _responseChr->addDescriptor(new BLE2902());

    _capabilitiesChr = _service->createCharacteristic(
        CAPABILITIES_CHAR_UUID, BLECharacteristic::PROPERTY_READ);
    _capabilitiesChr->setValue(String(GpioCommand::capabilitiesJson()));

    _service->start();
    Serial.println("HardwareControlModule: HC00 service attached");
}

void HardwareControlModule::onMtuChanged(uint16_t mtu) {
    _mtu = mtu;
}

void HardwareControlModule::onDisconnect() {
    if (_commandQueue) xQueueReset(_commandQueue);
    if (_eventQueue) xQueueReset(_eventQueue);
    _mtu = 517;
}

void HardwareControlModule::_onCommandWrite() {
    String raw = _commandChr->getValue();
    raw.trim();
    if (raw.length() == 0) return;
    if (raw.length() >= MAX_COMMAND_JSON) {
        Serial.println("HC00: command too large");
        return;
    }

    RawCommand command{};
    strncpy(command.json, raw.c_str(), sizeof(command.json) - 1);
    command.json[sizeof(command.json) - 1] = '\0';

    if (xQueueSend(_commandQueue, &command, 0) != pdTRUE) {
        Serial.println("HC00: command queue full");
    }
}

void HardwareControlModule::_sendRaw(const String& json) {
    if (!_responseChr) return;
    _responseChr->setValue(json);
    _responseChr->notify();
}

void HardwareControlModule::_sendGpioEvent(const GpioController::Event& event) {
    JsonDocument doc;
    doc["event"] = "gpio.final";
    doc["id"] = event.request_id;
    doc["pin"] = event.pin;
    doc["value"] = event.value;

    char buffer[RESPONSE_BUFFER];
    const size_t length = serializeJson(doc, buffer, sizeof(buffer));
    _responseChr->setValue(reinterpret_cast<uint8_t*>(buffer), length);
    _responseChr->notify();
}

void HardwareControlModule::_handleCommand(const char* json) {
    if (!_gpio) {
        _sendRaw("{\"id\":0,\"ok\":false,\"error\":\"not_ready\"}");
        return;
    }
    if (strlen(json) + 3 > _mtu) {
        _sendRaw("{\"id\":0,\"ok\":false,\"error\":\"mtu_too_small\"}");
        return;
    }

    String response;
    GpioCommand::handle(String(json), *_gpio, response);
    if (response.length() > 0) {
        _sendRaw(response);
    }
}

void HardwareControlModule::_taskEntry(void* pv) {
    static_cast<HardwareControlModule*>(pv)->_runTask();
}

void HardwareControlModule::_runTask() {
    RawCommand command;
    GpioController::Event event;

    for (;;) {
        bool didWork = false;

        if (_commandQueue &&
            xQueueReceive(_commandQueue, &command, 0) == pdTRUE) {
            _handleCommand(command.json);
            didWork = true;
        }

        if (_eventQueue) {
            while (xQueueReceive(_eventQueue, &event, 0) == pdTRUE) {
                _sendGpioEvent(event);
                didWork = true;
            }
        }

        if (!didWork) vTaskDelay(pdMS_TO_TICKS(10));
    }
}
