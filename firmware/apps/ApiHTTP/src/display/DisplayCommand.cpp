/*
 * DisplayCommand.cpp — ApiHTTP display JSON parsing and replies.
 *
 * The command set is:
 *
 *   display.set    {"id","op","line","text","font"?}
 *   display.clear  {"id","op","line"}
 *
 * `line` is 0..DisplayPort::LINES-1. `font` is optional and one of
 * "small", "medium", "large"; `text` is at most DisplayPort::MAX_TEXT bytes.
 */

#include "display/DisplayCommand.h"

#include <ArduinoJson.h>
#include <string.h>

namespace esp32_firmware_apps_apihttp {

namespace {

void replyError(String& response, uint32_t id, const char* error) {
    response = "{\"id\":";
    response += String(id);
    response += ",\"ok\":false,\"error\":\"";
    response += error;
    response += "\"}";
}

bool parseFont(const char* name, DisplayFont& font) {
    if (strcmp(name, "small") == 0) {
        font = DisplayFont::Small;
        return true;
    }
    if (strcmp(name, "medium") == 0) {
        font = DisplayFont::Medium;
        return true;
    }
    if (strcmp(name, "large") == 0) {
        font = DisplayFont::Large;
        return true;
    }
    return false;
}

} // namespace

const char* DisplayCommand::capabilitiesJson(const DisplayPort& display) {
    return display.present()
               ? "{\"protocol\":1,\"present\":true,\"lines\":4,"
                 "\"fonts\":[\"small\",\"medium\",\"large\"],"
                 "\"ops\":[\"display.set\",\"display.clear\"]}"
               : "{\"protocol\":1,\"present\":false,\"lines\":0,"
                 "\"fonts\":[],\"ops\":[]}";
}

bool DisplayCommand::handle(const String& json, DisplayPort& display,
                            String& response) {
    response.reserve(128);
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

    const bool isSet = strcmp(op, "display.set") == 0;
    const bool isClear = strcmp(op, "display.clear") == 0;
    if (!isSet && !isClear) {
        replyError(response, id, "unknown_op");
        return true;
    }

    if (!display.present()) {
        replyError(response, id, "display_unavailable");
        return true;
    }

    if (!doc["line"].is<int>()) {
        replyError(response, id, "invalid_line");
        return true;
    }
    const int lineValue = doc["line"].as<int>();
    if (lineValue < 0 || lineValue >= DisplayPort::LINES) {
        replyError(response, id, "invalid_line");
        return true;
    }
    const uint8_t line = static_cast<uint8_t>(lineValue);

    if (isClear) {
        display.clear(line);
        response = "{\"id\":";
        response += String(id);
        response += ",\"ok\":true}";
        return true;
    }

    if (!doc["text"].is<const char*>()) {
        replyError(response, id, "invalid_text");
        return true;
    }
    const char* text = doc["text"].as<const char*>();
    if (strlen(text) > DisplayPort::MAX_TEXT) {
        replyError(response, id, "text_too_long");
        return true;
    }

    if (!doc["font"].isNull()) {
        if (!doc["font"].is<const char*>()) {
            replyError(response, id, "invalid_font");
            return true;
        }
        DisplayFont font;
        if (!parseFont(doc["font"].as<const char*>(), font)) {
            replyError(response, id, "invalid_font");
            return true;
        }
        display.setFont(line, font);
    }

    if (!display.text(line, text)) {
        replyError(response, id, "display_busy");
        return false;
    }

    response = "{\"id\":";
    response += String(id);
    response += ",\"ok\":true}";
    return true;
}

} // namespace esp32_firmware_apps_apihttp
