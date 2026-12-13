/*
 * DeviceIdentityStore.h — persists the human-chosen identity prefix in NVS
 * namespace "dev".
 *
 * Only the prefix is stored. The camera ID and the hostname are derived from
 * the prefix plus the Wi-Fi MAC by core/DeviceIdentity, so they are never
 * duplicated in NVS and can never disagree with the hardware.
 *
 * Key:
 *   prefix — String, e.g. GARAGE. Absent means "never set".
 */

#pragma once

#include <Arduino.h>

#include "platform_services/StorageService/StorageService.h"

namespace esp32_firmware_apps_apihttp {

class DeviceIdentityStore {
public:
    static const char* NAMESPACE;   // "dev"

    /* Open the namespace. False when NVS refused it. */
    bool begin();

    /* Return the stored prefix, or "" when the user never set one. */
    String loadPrefix();

    /* Persist the prefix. True only when NVS accepted the write. */
    bool savePrefix(const String& prefix);

private:
    StorageService _storage;
};

} // namespace esp32_firmware_apps_apihttp
