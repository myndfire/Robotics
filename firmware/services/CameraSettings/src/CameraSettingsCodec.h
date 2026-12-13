/*
 * CameraSettingsCodec.h — wire formats for CameraSettings.
 *
 * ONE JOB
 * -------
 * Turn a CameraSettings object into JSON (HTTP) or "key=value" text (BLE
 * CA02), and parse either form back. It does not store anything, does not
 * touch hardware, and does not decide HTTP status codes.
 *
 * WHY THE TWO FORMATS SHARE ONE PARSER
 * ------------------------------------
 * A JSON member is first reduced to the same textual value the BLE form
 * would carry, then applied by one key table. So "quality":20 and
 * "quality=20" cannot behave differently, and a new key only has to be
 * taught once.
 *
 * ATOMICITY
 * ---------
 * Both parsers work on a copy and only assign to the caller's object when
 * every key was valid. One typo rejects the whole update, so a client never
 * half-applies a change it cannot see the rest of.
 *
 * ERROR CODES (pass the same strings to the HTTP reply)
 * ----------------------------------------------------
 *   "bad_request" — empty body, or JSON that is not an object
 *   "unknown_key" — a key this firmware does not understand
 *   "bad_value"   — a known key with an unparsable or out-of-range value
 */

#pragma once

#include <Arduino.h>

#include "CameraSettings.h"

class CameraSettingsCodec {
public:
    /* Flat JSON object, e.g. {"size":"qvga","quality":20,...}. */
    static String toJson(const CameraSettings& settings);

    /* Parse a flat JSON object. `error` is set when this returns false. */
    static bool fromJson(const String& json, CameraSettings& settings, String& error);

    /* "size=qvga,quality=20,..." — the BLE CA02 form and the HTTP fallback. */
    static String toText(const CameraSettings& settings);

    /* Parse the text form. Same atomicity and error codes as fromJson. */
    static bool fromText(const String& text, CameraSettings& settings, String& error);

private:
    /*
     * Apply one already-split key/value pair to `target`.
     *
     * Both parsers end up here. The value is trimmed; names are matched
     * case-insensitively. On failure `error` is "unknown_key" or "bad_value"
     * and `target` may be partially changed — callers own a copy.
     */
    static bool applyKey(CameraSettings& target, const String& key,
                         const String& value, String& error);
};
