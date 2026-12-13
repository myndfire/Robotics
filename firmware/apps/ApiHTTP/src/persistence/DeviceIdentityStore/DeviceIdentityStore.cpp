/*
 * DeviceIdentityStore.cpp — NVS adapter for the identity prefix.
 *
 * See DeviceIdentityStore.h. Validation belongs to DeviceIdentity, so this
 * file stores whatever it is given and reports the real NVS result.
 */

#include "persistence/DeviceIdentityStore/DeviceIdentityStore.h"

namespace esp32_firmware_apps_apihttp {

const char* DeviceIdentityStore::NAMESPACE = "dev";

bool DeviceIdentityStore::begin() {
    return _storage.open(NAMESPACE);
}

String DeviceIdentityStore::loadPrefix() {
    String prefix;
    if (!_storage.getString("prefix", prefix)) return String();
    return prefix;
}

bool DeviceIdentityStore::savePrefix(const String& prefix) {
    return _storage.setString("prefix", prefix);
}

} // namespace esp32_firmware_apps_apihttp
