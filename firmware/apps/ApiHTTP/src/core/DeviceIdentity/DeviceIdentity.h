/*
 * DeviceIdentity.h — the camera's name, derived from a user prefix and its own
 * MAC address.
 *
 * Pure logic: no NVS, no network calls. The stored prefix arrives through
 * begin(), and the MAC comes from the Wi-Fi driver, which is the only source
 * of uniqueness. The prefix is the only part a user can change.
 *
 *   prefix   CAM            stored in NVS namespace "dev"
 *   suffix   A1B2C3         last 3 bytes of WiFi.macAddress()
 *   id       CAM-A1B2C3     sent in every response as X-Camera-Id
 *   hostname cam-a1b2c3     lower-case id, used for DHCP
 *
 * Prefix rules: letters A-Z, digits 0-9 and hyphen; 1 to PREFIX_MAX_LEN
 * characters; must not start or end with a hyphen; lower-case input is
 * upper-cased. Anything else is rejected with an error code.
 *
 * Changing the prefix takes effect after a reboot, because the DHCP hostname is
 * set while the board joins Wi-Fi, and POST /config says so with
 * reboot_required=1.
 */

#pragma once

#include <Arduino.h>

namespace esp32_firmware_apps_apihttp {

class DeviceIdentity {
public:
    /* Longest prefix accepted. NVS and DNS labels both tolerate this. */
    static const uint8_t PREFIX_MAX_LEN = 12;

    /* Prefix used when the user never set one. */
    static const char* PREFIX_DEFAULT;   // "CAM"

    /*
     * Build the identity from the stored prefix. An empty prefix falls back to
     * PREFIX_DEFAULT; a stored prefix that fails validation also falls back, so
     * a corrupt NVS value cannot produce an unusable hostname.
     */
    void begin(const String& savedPrefix);

    /* Validate and apply a prefix. False when the prefix is not acceptable. */
    bool setPrefix(const String& prefix);

    /* Current prefix, always valid after begin(). */
    const String& prefix() const { return _prefix; }

    /* PREFIX-SUFFIX, e.g. CAM-A1B2C3. */
    const String& id() const { return _id; }

    /* Lower-case id, e.g. cam-a1b2c3. Used as the DHCP hostname. */
    const String& hostname() const { return _hostname; }

    /*
     * Check a candidate prefix without changing anything.
     *
     * On false, error holds "bad_request" for an empty value or "bad_value" for
     * a value with illegal characters, bad length, or a leading/trailing
     * hyphen.
     */
    static bool isValidPrefix(const String& prefix, String& error);

private:
    /* Recompute _id and _hostname from _prefix. */
    void _rebuild();

    String _prefix;
    String _id;
    String _hostname;
};

} // namespace esp32_firmware_apps_apihttp
