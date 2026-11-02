#include "HardwareControlModule.h"

namespace {

const char* pinModeName(uint8_t mode) {
    switch (mode) {
        case 1: return "out";
        case 2: return "in";
        case 3: return "ain";
        default: return "none";
    }
}

const char* CAPABILITIES_JSON =
    "{\"protocol\":1,\"firmware\":\"1.0.0\",\"ops\":["
    "\"gpio.set\",\"gpio.get\",\"gpio.set_mode\","
    "\"gpio.set_timed\",\"gpio.state\"]}";

}  // namespace

const char* HardwareControlModule::SERVICE_UUID =
    "0000ac00-0000-1000-8000-00805f9b34fb";
const char* HardwareControlModule::COMMAND_CHAR_UUID =
    "0000ac01-0000-1000-8000-00805f9b34fb";
const char* HardwareControlModule::RESPONSE_CHAR_UUID =
    "0000ac02-0000-1000-8000-00805f9b34fb";
const char* HardwareControlModule::CAPABILITIES_CHAR_UUID =
    "0000ac03-0000-1000-8000-00805f9b34fb";

HardwareControlModule::HardwareControlModule() {}

bool HardwareControlModule::begin(GpioModule* gpio, QueueHandle_t event_queue) {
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
    _capabilitiesChr->setValue(CAPABILITIES_JSON);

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
    String raw = _commandChr->getValue().c_str();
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

void HardwareControlModule::_send(JsonDocument& doc) {
    if (!_responseChr) return;

    char buffer[RESPONSE_BUFFER];
    const size_t length = serializeJson(doc, buffer, sizeof(buffer));
    if (length == 0) {
        Serial.println("HC00: response serialization failed");
        return;
    }
    if (length + 3 > _mtu) {
        Serial.printf("HC00: response %u bytes does not fit MTU %u\n",
                      (unsigned)length, _mtu);
        return;
    }

    _responseChr->setValue(reinterpret_cast<uint8_t*>(buffer), length);
    _responseChr->notify();
}

void HardwareControlModule::_sendError(uint32_t id, const char* error) {
    JsonDocument doc;
    doc["id"] = id;
    doc["ok"] = false;
    doc["error"] = error;
    _send(doc);
}

void HardwareControlModule::_sendGpioEvent(const GpioModule::Event& event) {
    JsonDocument doc;
    doc["event"] = "gpio.final";
    doc["id"] = event.request_id;
    doc["pin"] = event.pin;
    doc["value"] = event.value;
    _send(doc);
}

void HardwareControlModule::_handleCommand(const char* json) {
    if (!_gpio) {
        _sendError(0, "not_ready");
        return;
    }
    if (strlen(json) + 3 > _mtu) {
        _sendError(0, "mtu_too_small");
        return;
    }

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, json);
    if (error) {
        _sendError(0, "invalid_json");
        return;
    }

    if (!doc["id"].is<uint32_t>()) {
        _sendError(0, "missing_id");
        return;
    }
    const uint32_t id = doc["id"].as<uint32_t>();
    const char* op = doc["op"].as<const char*>();
    if (!op || op[0] == '\0') {
        _sendError(id, "missing_op");
        return;
    }

    GpioModule::Request request{};
    request.request_id = id;

    if (strcmp(op, "gpio.state") == 0) {
        request.op = GpioModule::Op::State;
    } else {
        if (!doc["pin"].is<int>()) {
            _sendError(id, "invalid_pin");
            return;
        }
        const int pin = doc["pin"].as<int>();
        if (pin < 0 || pin > 255) {
            _sendError(id, "invalid_pin");
            return;
        }
        request.pin = static_cast<uint8_t>(pin);

        if (strcmp(op, "gpio.set") == 0) {
            if (!doc["value"].is<int>()) {
                _sendError(id, "invalid_value");
                return;
            }
            const int value = doc["value"].as<int>();
            if (value != 0 && value != 1) {
                _sendError(id, "invalid_value");
                return;
            }
            request.op = GpioModule::Op::Set;
            request.value = value;

        } else if (strcmp(op, "gpio.get") == 0) {
            request.op = GpioModule::Op::Get;

        } else if (strcmp(op, "gpio.set_mode") == 0) {
            const char* mode = doc["mode"].as<const char*>();
            if (!mode) {
                _sendError(id, "invalid_mode");
                return;
            }
            request.op = GpioModule::Op::SetMode;
            strncpy(request.mode, mode, sizeof(request.mode) - 1);
            request.mode[sizeof(request.mode) - 1] = '\0';

        } else if (strcmp(op, "gpio.set_timed") == 0) {
            if (!doc["value"].is<int>() ||
                !doc["duration_ms"].is<uint32_t>() ||
                !doc["final_value"].is<int>()) {
                _sendError(id, "invalid_args");
                return;
            }
            const int value = doc["value"].as<int>();
            const uint32_t duration = doc["duration_ms"].as<uint32_t>();
            const int final_value = doc["final_value"].as<int>();
            if (value != 0 && value != 1) {
                _sendError(id, "invalid_value");
                return;
            }
            if (duration == 0) {
                _sendError(id, "invalid_duration");
                return;
            }
            if (final_value != 0 && final_value != 1) {
                _sendError(id, "invalid_final_value");
                return;
            }
            request.op = GpioModule::Op::SetTimed;
            request.value = value;
            request.duration_ms = duration;
            request.final_value = final_value;

        } else {
            _sendError(id, "unknown_op");
            return;
        }
    }

    GpioModule::Result result;
    if (!_gpio->execute(request, result, GPIO_TIMEOUT_MS)) {
        _sendError(id, "timeout");
        return;
    }

    JsonDocument response;
    response["id"] = id;
    response["ok"] = result.ok;
    if (!result.ok) {
        response["error"] =
            result.error[0] != '\0' ? result.error : "unknown_error";
    }
    if (result.has_value) {
        response["value"] = result.value;
    }
    if (strcmp(op, "gpio.state") == 0 && result.ok) {
        JsonArray pins = response["pins"].to<JsonArray>();
        for (uint8_t i = 0; i < result.pin_count; i++) {
            JsonObject pin = pins.add<JsonObject>();
            pin["pin"] = result.pins[i].pin;
            pin["value"] = result.pins[i].value;
            pin["mode"] = pinModeName(result.pins[i].mode);
        }
    }

    _send(response);
}

void HardwareControlModule::_taskEntry(void* pv) {
    static_cast<HardwareControlModule*>(pv)->_runTask();
}

void HardwareControlModule::_runTask() {
    RawCommand command;
    GpioModule::Event event;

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
