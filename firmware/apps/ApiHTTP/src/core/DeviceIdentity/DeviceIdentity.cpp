/*
 * DeviceIdentity.cpp — prefix validation and MAC-derived naming.
 *
 * See DeviceIdentity.h for the naming scheme and the rules.
 */

#include "core/DeviceIdentity/DeviceIdentity.h"

#include <WiFi.h>

namespace esp32_firmware_apps_apihttp {

const char* DeviceIdentity::PREFIX_DEFAULT = "CAM";

namespace {

/* Normalise a candidate: trim, upper-case. */
String _normalised(const String& prefix) {
    String value = prefix;
    value.trim();
    value.toUpperCase();
    return value;
}

/*
 * Last three bytes of the Wi-Fi MAC as six upper-case hex characters.
 * "AA:BB:CC:DD:EE:FF" becomes "DDEEFF".
 */
String _macSuffix() {
    const String mac = WiFi.macAddress();          // AA:BB:CC:DD:EE:FF
    const int last = mac.lastIndexOf(':');
    const int second = (last > 0) ? mac.lastIndexOf(':', last - 1) : -1;
    const int third = (second > 0) ? mac.lastIndexOf(':', second - 1) : -1;
    String suffix = (third >= 0) ? mac.substring(third + 1) : mac;
    suffix.replace(":", "");
    suffix.toUpperCase();
    return suffix;
}

} // namespace

bool DeviceIdentity::isValidPrefix(const String& prefix, String& error) {
    const String value = _normalised(prefix);

    if (value.length() == 0) {
        error = "bad_request";
        return false;
    }
    if (value.length() > PREFIX_MAX_LEN) {
        error = "bad_value";
        return false;
    }
    if (value[0] == '-' || value[value.length() - 1] == '-') {
        error = "bad_value";
        return false;
    }
    for (uint8_t index = 0; index < value.length(); ++index) {
        const char c = value[index];
        const bool digit = (c >= '0' && c <= '9');
        const bool upper = (c >= 'A' && c <= 'Z');
        if (!digit && !upper && c != '-') {
            error = "bad_value";
            return false;
        }
    }
    return true;
}

void DeviceIdentity::begin(const String& savedPrefix) {
    String error;
    if (isValidPrefix(savedPrefix, error)) {
        _prefix = _normalised(savedPrefix);
    } else {
        _prefix = PREFIX_DEFAULT;
    }
    _rebuild();
}

bool DeviceIdentity::setPrefix(const String& prefix) {
    String error;
    if (!isValidPrefix(prefix, error)) return false;
    _prefix = _normalised(prefix);
    _rebuild();
    return true;
}

void DeviceIdentity::_rebuild() {
    const String suffix = _macSuffix();
    _id = _prefix + "-" + suffix;
    _hostname = _id;
    _hostname.toLowerCase();
}

} // namespace esp32_firmware_apps_apihttp
