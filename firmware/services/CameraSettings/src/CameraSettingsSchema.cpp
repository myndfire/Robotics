/*
 * CameraSettingsSchema.cpp — builds the params document from the settings
 * module's own constants. See CameraSettingsSchema.h.
 */

#include "CameraSettingsSchema.h"

#include <ArduinoJson.h>

#include "CameraSettings.h"

namespace {

/* Add "type":"enum","values":[...],"def":"name" for a name-based setting. */
void addEnum(JsonObject entry, uint8_t count, const char* (*nameAt)(uint8_t),
             const char* def) {
    entry["type"] = "enum";
    JsonArray values = entry["values"].to<JsonArray>();
    for (uint8_t i = 0; i < count; ++i) values.add(nameAt(i));
    entry["def"] = def;
}

/* Add "min","max","def" for an integer setting. */
void addRange(JsonObject entry, long low, long high, long def) {
    entry["min"] = low;
    entry["max"] = high;
    entry["def"] = def;
}

/* Add "type":"bool","def" for an on/off setting. */
void addBool(JsonObject entry, bool def) {
    entry["type"] = "bool";
    entry["def"] = def;
}

} // namespace

String CameraSettingsSchema::paramsJson() {
    // A default-constructed object is the single definition of every default.
    const CameraSettings defaults;

    JsonDocument document;

    addEnum(document["size"].to<JsonObject>(), CameraSettings::frameSizeCount(),
            CameraSettings::frameSizeNameAt, CameraSettings::frameSizeName(defaults.size));
    addRange(document["quality"].to<JsonObject>(), CameraSettings::QUALITY_MIN,
             CameraSettings::QUALITY_MAX, defaults.quality);
    addRange(document["brightness"].to<JsonObject>(), CameraSettings::BRIGHTNESS_MIN,
             CameraSettings::BRIGHTNESS_MAX, defaults.brightness);
    addRange(document["contrast"].to<JsonObject>(), CameraSettings::CONTRAST_MIN,
             CameraSettings::CONTRAST_MAX, defaults.contrast);
    addRange(document["saturation"].to<JsonObject>(), CameraSettings::SATURATION_MIN,
             CameraSettings::SATURATION_MAX, defaults.saturation);
    addRange(document["effect"].to<JsonObject>(), CameraSettings::EFFECT_MIN,
             CameraSettings::EFFECT_MAX, defaults.effect);
    addBool(document["vflip"].to<JsonObject>(), defaults.vflip);
    addBool(document["hflip"].to<JsonObject>(), defaults.hflip);
    addEnum(document["wb"].to<JsonObject>(), CameraSettings::whiteBalanceCount(),
            CameraSettings::whiteBalanceNameAt,
            CameraSettings::whiteBalanceName(defaults.wb));
    addBool(document["aec"].to<JsonObject>(), defaults.aec);
    addRange(document["shutter"].to<JsonObject>(), CameraSettings::SHUTTER_MIN,
             CameraSettings::SHUTTER_MAX, defaults.shutter);
    addRange(document["gain"].to<JsonObject>(), CameraSettings::GAIN_MIN,
             CameraSettings::GAIN_MAX, defaults.gain);
    addRange(document["flash_gain"].to<JsonObject>(), CameraSettings::GAIN_MIN,
             CameraSettings::GAIN_MAX, defaults.flashGain);
    addRange(document["flash_shutter"].to<JsonObject>(), CameraSettings::SHUTTER_MIN,
             CameraSettings::SHUTTER_MAX, defaults.flashShutter);

    String out;
    out.reserve(700);
    serializeJson(document, out);
    return out;
}
