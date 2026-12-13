/*
 * StorageService.cpp — NVS access with truthful results.
 *
 * See StorageService.h for the contract. The short version: getters return
 * false when a key is absent, setters return false when NVS refused the write,
 * and names are validated before NVS can truncate them.
 */

#include "platform_services/StorageService/StorageService.h"

namespace esp32_firmware_apps_apihttp {

bool StorageService::_validName(const char* name, uint8_t maxLen) {
    if (!name || !*name) return false;
    return strlen(name) <= maxLen;
}

bool StorageService::open(const char* namespaceName) {
    if (!_validName(namespaceName, MAX_NAMESPACE_LEN)) {
        close();
        return false;
    }
    if (!_store.begin(namespaceName)) {
        return false;
    }
    return true;
}

bool StorageService::isOpen() const {
    return _store.isOpen();
}

void StorageService::close() {
    _store.end();
}

bool StorageService::has(const char* key) {
    if (!_store.isOpen() || !_validName(key, MAX_KEY_LEN)) return false;
    return _store.exists(key);
}

bool StorageService::getString(const char* key, String& out) {
    if (!has(key)) return false;
    out = _store.get<String>(key, String());
    return true;
}

bool StorageService::getInt(const char* key, int32_t& out) {
    if (!has(key)) return false;
    out = _store.get<int>(key, 0);
    return true;
}

bool StorageService::getBool(const char* key, bool& out) {
    if (!has(key)) return false;
    out = _store.get<bool>(key, false);
    return true;
}

bool StorageService::getFloat(const char* key, float& out) {
    if (!has(key)) return false;
    out = _store.get<float>(key, 0.0f);
    return true;
}

bool StorageService::setString(const char* key, const String& value) {
    if (!_store.isOpen() || !_validName(key, MAX_KEY_LEN)) return false;
    return _store.put<String>(key, value);
}

bool StorageService::setInt(const char* key, int32_t value) {
    if (!_store.isOpen() || !_validName(key, MAX_KEY_LEN)) return false;
    return _store.put<int>(key, static_cast<int>(value));
}

bool StorageService::setBool(const char* key, bool value) {
    if (!_store.isOpen() || !_validName(key, MAX_KEY_LEN)) return false;
    return _store.put<bool>(key, value);
}

bool StorageService::setFloat(const char* key, float value) {
    if (!_store.isOpen() || !_validName(key, MAX_KEY_LEN)) return false;
    return _store.put<float>(key, value);
}

bool StorageService::remove(const char* key) {
    if (!_store.isOpen() || !_validName(key, MAX_KEY_LEN)) return false;
    return _store.remove(key);
}

bool StorageService::clear() {
    if (!_store.isOpen()) return false;
    return _store.clear();
}

} // namespace esp32_firmware_apps_apihttp
