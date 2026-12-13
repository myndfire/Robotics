/*
 * CameraSettingsCodec.cpp — JSON and text codecs for CameraSettings.
 *
 * See CameraSettingsCodec.h for the contract. The short version: this file
 * owns both wire formats, and both funnel into applyKey() so the HTTP JSON
 * and the BLE text can never disagree about a key.
 */

#include "CameraSettingsCodec.h"

#include <ArduinoJson.h>

namespace {

/* Clamp is not used here: requests are rejected, not repaired. */

/*
 * Parse a whole decimal integer. Rejects "", "12x", "1.5" and anything that
 * would overflow our small ranges.
 */
bool parseInt(const String& text, long& out) {
    if (text.length() == 0) return false;

    bool negative = false;
    unsigned int index = 0;
    if (text[0] == '-') {
        negative = true;
        index = 1;
        if (text.length() == 1) return false;
    }

    long value = 0;
    for (; index < text.length(); ++index) {
        const char c = text[index];
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
        if (value > 100000) return false;   // far above any real setting
    }

    out = negative ? -value : value;
    return true;
}

/*
 * Booleans are written several ways across the two protocols and their
 * history: JSON true/false, HTTP 1/0, BLE 1/0 or on/off. All are accepted.
 */
bool parseBool(const String& text, bool& out) {
    if (text.equalsIgnoreCase("1") || text.equalsIgnoreCase("true") ||
        text.equalsIgnoreCase("on") || text.equalsIgnoreCase("yes")) {
        out = true;
        return true;
    }
    if (text.equalsIgnoreCase("0") || text.equalsIgnoreCase("false") ||
        text.equalsIgnoreCase("off") || text.equalsIgnoreCase("no")) {
        out = false;
        return true;
    }
    return false;
}

bool inRange(long value, long low, long high) {
    return value >= low && value <= high;
}

/* A copy of `text` with surrounding spaces removed. */
String trimmed(const String& text) {
    String copy = text;
    copy.trim();
    return copy;
}

} // namespace

// ── JSON ──────────────────────────────────────────────────────────────

String CameraSettingsCodec::toJson(const CameraSettings& s) {
    String out;
    out.reserve(300);

    out += "{\"size\":\"";
    out += CameraSettings::frameSizeName(s.size);
    out += "\",\"quality\":";
    out += String(s.quality);
    out += ",\"brightness\":";
    out += String(static_cast<int>(s.brightness));
    out += ",\"contrast\":";
    out += String(static_cast<int>(s.contrast));
    out += ",\"saturation\":";
    out += String(static_cast<int>(s.saturation));
    out += ",\"effect\":";
    out += String(s.effect);
    out += ",\"vflip\":";
    out += (s.vflip ? "true" : "false");
    out += ",\"hflip\":";
    out += (s.hflip ? "true" : "false");
    out += ",\"wb\":\"";
    out += CameraSettings::whiteBalanceName(s.wb);
    out += "\",\"aec\":";
    out += (s.aec ? "true" : "false");
    out += ",\"shutter\":";
    out += String(s.shutter);
    out += ",\"gain\":";
    out += String(s.gain);
    out += ",\"flash_gain\":";
    out += String(s.flashGain);
    out += ",\"flash_shutter\":";
    out += String(s.flashShutter);
    out += '}';

    return out;
}

namespace {

/*
 * Reduce one JSON member to the text a "key=value" body would carry, so the
 * single key table can apply it. Returns false for types we do not support
 * (arrays, objects, floats, null), which the caller reports as bad_value.
 */
bool jsonValueToText(JsonVariantConst value, String& out) {
    if (value.is<const char*>()) {
        out = value.as<const char*>();
        return true;
    }
    if (value.is<bool>()) {
        out = value.as<bool>() ? "1" : "0";
        return true;
    }
    if (value.is<int>()) {
        out = String(value.as<int>());
        return true;
    }
    if (value.is<long>()) {
        out = String(value.as<long>());
        return true;
    }
    return false;
}

} // namespace

bool CameraSettingsCodec::fromJson(const String& json, CameraSettings& settings,
                                   String& error) {
    JsonDocument document;
    if (deserializeJson(document, json) != DeserializationError::Ok) {
        error = "bad_request";
        return false;
    }
    if (!document.is<JsonObjectConst>()) {
        error = "bad_request";
        return false;
    }

    JsonObjectConst root = document.as<JsonObjectConst>();
    if (root.size() == 0) {
        error = "bad_request";
        return false;
    }

    CameraSettings next = settings;   // work on a copy: parsing is atomic
    for (JsonPairConst member : root) {
        String value;
        if (!jsonValueToText(member.value(), value)) {
            error = "bad_value";
            return false;
        }
        if (!applyKey(next, String(member.key().c_str()), value, error)) {
            return false;
        }
    }

    next.sanitize();   // safety net; valid input is already in range
    settings = next;
    return true;
}

// ── Text ──────────────────────────────────────────────────────────────

String CameraSettingsCodec::toText(const CameraSettings& s) {
    String out;
    out.reserve(180);

    out += "size=";
    out += CameraSettings::frameSizeName(s.size);
    out += ",quality=";
    out += String(s.quality);
    out += ",brightness=";
    out += String(static_cast<int>(s.brightness));
    out += ",contrast=";
    out += String(static_cast<int>(s.contrast));
    out += ",saturation=";
    out += String(static_cast<int>(s.saturation));
    out += ",effect=";
    out += String(s.effect);
    out += ",vflip=";
    out += (s.vflip ? '1' : '0');
    out += ",hflip=";
    out += (s.hflip ? '1' : '0');
    out += ",wb=";
    out += CameraSettings::whiteBalanceName(s.wb);
    out += ",aec=";
    out += (s.aec ? "on" : "off");
    out += ",shutter=";
    out += String(s.shutter);
    out += ",gain=";
    out += String(s.gain);
    out += ",flash_gain=";
    out += String(s.flashGain);
    out += ",flash_shutter=";
    out += String(s.flashShutter);

    return out;
}

bool CameraSettingsCodec::fromText(const String& text, CameraSettings& settings,
                                   String& error) {
    if (text.length() == 0) {
        error = "bad_request";
        return false;
    }

    CameraSettings next = settings;   // work on a copy: parsing is atomic

    unsigned int start = 0;
    while (start <= text.length()) {
        const int comma = text.indexOf(',', start);
        String token = (comma < 0) ? text.substring(start)
                                   : text.substring(start, comma);
        token.trim();

        if (token.length() > 0) {
            const int equals = token.indexOf('=');
            if (equals <= 0 || equals == static_cast<int>(token.length()) - 1) {
                error = "bad_request";
                return false;
            }
            if (!applyKey(next, token.substring(0, equals),
                          token.substring(equals + 1), error)) {
                return false;
            }
        }

        if (comma < 0) break;
        start = static_cast<unsigned int>(comma) + 1;
    }

    next.sanitize();
    settings = next;
    return true;
}

// ── The one key table ─────────────────────────────────────────────────

bool CameraSettingsCodec::applyKey(CameraSettings& target, const String& key,
                                   const String& rawValue, String& error) {
    String name = trimmed(key);
    name.toLowerCase();

    const String value = trimmed(rawValue);

    // ── enums ─────────────────────────────────────────────────────────
    if (name == "size") {
        if (!CameraSettings::frameSizeFromName(value, target.size)) {
            error = "bad_value";
            return false;
        }
        return true;
    }
    if (name == "wb") {
        if (!CameraSettings::whiteBalanceFromName(value, target.wb)) {
            error = "bad_value";
            return false;
        }
        return true;
    }

    // ── booleans ──────────────────────────────────────────────────────
    if (name == "vflip" || name == "hflip" || name == "aec") {
        bool flag = false;
        if (!parseBool(value, flag)) {
            error = "bad_value";
            return false;
        }
        if (name == "vflip") target.vflip = flag;
        else if (name == "hflip") target.hflip = flag;
        else target.aec = flag;
        return true;
    }

    // ── integers with a range ─────────────────────────────────────────
    long number = 0;
    if (!parseInt(value, number)) {
        // A known key with a non-numeric value is a bad value, not a bad key.
        if (name == "quality" || name == "brightness" || name == "contrast" ||
            name == "saturation" || name == "effect" || name == "shutter" ||
            name == "gain" || name == "flash_gain" || name == "flash_shutter") {
            error = "bad_value";
            return false;
        }
        error = "unknown_key";
        return false;
    }

    if (name == "quality") {
        if (!inRange(number, CameraSettings::QUALITY_MIN, CameraSettings::QUALITY_MAX)) {
            error = "bad_value";
            return false;
        }
        target.quality = static_cast<uint8_t>(number);
        return true;
    }
    if (name == "brightness" || name == "contrast" || name == "saturation") {
        if (!inRange(number, CameraSettings::BRIGHTNESS_MIN, CameraSettings::BRIGHTNESS_MAX)) {
            error = "bad_value";
            return false;
        }
        if (name == "brightness") target.brightness = static_cast<int8_t>(number);
        else if (name == "contrast") target.contrast = static_cast<int8_t>(number);
        else target.saturation = static_cast<int8_t>(number);
        return true;
    }
    if (name == "effect") {
        if (!inRange(number, CameraSettings::EFFECT_MIN, CameraSettings::EFFECT_MAX)) {
            error = "bad_value";
            return false;
        }
        target.effect = static_cast<uint8_t>(number);
        return true;
    }
    if (name == "shutter" || name == "flash_shutter") {
        if (!inRange(number, CameraSettings::SHUTTER_MIN, CameraSettings::SHUTTER_MAX)) {
            error = "bad_value";
            return false;
        }
        if (name == "shutter") target.shutter = static_cast<uint16_t>(number);
        else target.flashShutter = static_cast<uint16_t>(number);
        return true;
    }
    if (name == "gain" || name == "flash_gain") {
        if (!inRange(number, CameraSettings::GAIN_MIN, CameraSettings::GAIN_MAX)) {
            error = "bad_value";
            return false;
        }
        if (name == "gain") target.gain = static_cast<uint8_t>(number);
        else target.flashGain = static_cast<uint8_t>(number);
        return true;
    }

    error = "unknown_key";
    return false;
}
