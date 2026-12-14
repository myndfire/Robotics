/*
 * GpioCommand.cpp — HC00 JSON parsing and replies.
 *
 * The command set and the error words are the ones PROTOCOL.md documents:
 *
 *   gpio.set        {"id","op","pin","value"}
 *   gpio.get        {"id","op","pin"}
 *   gpio.set_mode   {"id","op","pin","mode":"out"|"in"|"ain"}
 *   gpio.set_timed  {"id","op","pin","value","duration_ms","final_value"}
 *   gpio.state      {"id","op"}
 *
 * Replies are identical over BLE and HTTP, so a client can move between the
 * two transports without changing its parser.
 */

#include "GpioCommand.h"

#include <ArduinoJson.h>

namespace {

const char* pinModeName(uint8_t mode) {
    switch (mode) {
        case 1: return "out";
        case 2: return "in";
        case 3: return "ain";
        default: return "none";
    }
}

void replyError(String& response, uint32_t id, const char* error) {
    response = "{\"id\":";
    response += String(id);
    response += ",\"ok\":false,\"error\":\"";
    response += error;
    response += "\"}";
}

}  // namespace

const char* GpioCommand::capabilitiesJson() {
    return "{\"protocol\":1,\"firmware\":\"1.0.0\",\"ops\":["
           "\"gpio.set\",\"gpio.get\",\"gpio.set_mode\","
           "\"gpio.set_timed\",\"gpio.state\"]}";
}

bool GpioCommand::handle(const String& json, GpioController& gpio,
                         String& response) {
    response.reserve(256);
    response = "";

    JsonDocument doc;
    if (deserializeJson(doc, json) != DeserializationError::Ok) {
        replyError(response, 0, "invalid_json");
        return true;
    }

    if (!doc["id"].is<uint32_t>()) {
        replyError(response, 0, "missing_id");
        return true;
    }
    const uint32_t id = doc["id"].as<uint32_t>();

    const char* op = doc["op"].as<const char*>();
    if (!op || op[0] == '\0') {
        replyError(response, id, "missing_op");
        return true;
    }

    GpioController::Request request{};
    request.request_id = id;

    if (strcmp(op, "gpio.state") == 0) {
        request.op = GpioController::Op::State;
    } else {
        if (!doc["pin"].is<int>()) {
            replyError(response, id, "invalid_pin");
            return true;
        }
        const int pin = doc["pin"].as<int>();
        if (pin < 0 || pin > 255) {
            replyError(response, id, "invalid_pin");
            return true;
        }
        request.pin = static_cast<uint8_t>(pin);

        if (strcmp(op, "gpio.set") == 0) {
            if (!doc["value"].is<int>()) {
                replyError(response, id, "invalid_value");
                return true;
            }
            const int value = doc["value"].as<int>();
            if (value != 0 && value != 1) {
                replyError(response, id, "invalid_value");
                return true;
            }
            request.op = GpioController::Op::Set;
            request.value = value;

        } else if (strcmp(op, "gpio.get") == 0) {
            request.op = GpioController::Op::Get;

        } else if (strcmp(op, "gpio.set_mode") == 0) {
            const char* mode = doc["mode"].as<const char*>();
            if (!mode) {
                replyError(response, id, "invalid_mode");
                return true;
            }
            request.op = GpioController::Op::SetMode;
            strncpy(request.mode, mode, sizeof(request.mode) - 1);
            request.mode[sizeof(request.mode) - 1] = '\0';

        } else if (strcmp(op, "gpio.set_timed") == 0) {
            if (!doc["value"].is<int>() || !doc["duration_ms"].is<uint32_t>() ||
                !doc["final_value"].is<int>()) {
                replyError(response, id, "invalid_args");
                return true;
            }
            const int value = doc["value"].as<int>();
            const uint32_t duration = doc["duration_ms"].as<uint32_t>();
            const int finalValue = doc["final_value"].as<int>();
            if (value != 0 && value != 1) {
                replyError(response, id, "invalid_value");
                return true;
            }
            if (duration == 0) {
                replyError(response, id, "invalid_duration");
                return true;
            }
            if (finalValue != 0 && finalValue != 1) {
                replyError(response, id, "invalid_final_value");
                return true;
            }
            request.op = GpioController::Op::SetTimed;
            request.value = value;
            request.duration_ms = duration;
            request.final_value = finalValue;

        } else {
            replyError(response, id, "unknown_op");
            return true;
        }
    }

    GpioController::Result result;
    const bool answered = gpio.execute(request, result, TIMEOUT_MS);
    if (!answered) {
        replyError(response, id, "timeout");
        return false;
    }

    JsonDocument reply;
    reply["id"] = id;
    reply["ok"] = result.ok;
    if (!result.ok) {
        reply["error"] = result.error[0] != '\0' ? result.error : "unknown_error";
    }
    if (result.has_value) {
        reply["value"] = result.value;
    }
    if (request.op == GpioController::Op::State && result.ok) {
        JsonArray pins = reply["pins"].to<JsonArray>();
        for (uint8_t i = 0; i < result.pin_count; i++) {
            JsonObject pin = pins.add<JsonObject>();
            pin["pin"] = result.pins[i].pin;
            pin["value"] = result.pins[i].value;
            pin["mode"] = pinModeName(result.pins[i].mode);
        }
    }

    serializeJson(reply, response);
    return true;
}
