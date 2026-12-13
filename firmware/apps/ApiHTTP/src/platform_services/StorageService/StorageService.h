/*
 * StorageService.h — the only place ApiHTTP touches NVS.
 *
 * One job: open a namespace, then read or write typed values and tell the
 * truth about what happened. It sits on top of StorageController (the shared
 * device driver) and never calls Preferences or nvs_* directly.
 *
 * Why it exists:
 *   - StorageController::get(key, default) cannot tell "key missing" from
 *     "stored value happens to equal the default". Those getters return false
 *     on a missing key, so defaults live with the domain code that owns them.
 *   - Setters return the real NVS result, so a full partition is reported to
 *     the HTTP client as storage_failed instead of being swallowed.
 *   - Namespace and key length are checked before NVS silently truncates them.
 *
 * Namespace and key limits below are the NVS limits (15 characters each).
 */

#pragma once

#include <Arduino.h>

#include <StorageController.h>

namespace esp32_firmware_apps_apihttp {

class StorageService {
public:
    static const uint8_t MAX_NAMESPACE_LEN = 15;   // NVS limit, characters
    static const uint8_t MAX_KEY_LEN       = 15;   // NVS limit, characters

    /*
     * Open a namespace. Returns false for a null, empty or over-long name, and
     * when NVS refuses to open it. Safe to call again with another name.
     */
    bool open(const char* namespaceName);

    /* True while a namespace is open and usable. */
    bool isOpen() const;

    /* Close the namespace. Every following operation fails until open(). */
    void close();

    /* True only when the key is present. */
    bool has(const char* key);

    /*
     * Getters return false when the key is missing (or storage is closed), so
     * the caller keeps its own default. They return true only on a real read.
     */
    bool getString(const char* key, String& out);
    bool getInt(const char* key, int32_t& out);
    bool getBool(const char* key, bool& out);
    bool getFloat(const char* key, float& out);

    /* Setters return true only when NVS accepted the write. */
    bool setString(const char* key, const String& value);
    bool setInt(const char* key, int32_t value);
    bool setBool(const char* key, bool value);
    bool setFloat(const char* key, float value);

    /* Delete one key. True only when the key existed and was removed. */
    bool remove(const char* key);

    /* Delete every key in the open namespace. */
    bool clear();

private:
    /* A null, empty or over-long name would be silently truncated by NVS. */
    static bool _validName(const char* name, uint8_t maxLen);

    StorageController _store;
};

} // namespace esp32_firmware_apps_apihttp
