/*
 * CameraSettingsStore.h — NVS persistence for CameraSettings.
 *
 * ONE JOB
 * -------
 * Copy the settings object into NVS and back. It knows the namespace, the key
 * names and the one-time frame-size migration; it knows nothing about HTTP,
 * BLE or the camera driver. Both apps compose it, so a board flashed with
 * ApiHTTP and then ApiBLE sees the same stored settings.
 *
 * RULES
 * -----
 * - load() starts from a default-constructed CameraSettings, so a key that
 *   was never written keeps its default, then sanitizes, so a damaged value
 *   is repaired instead of reaching the sensor.
 * - save() writes every key and returns true only when all writes succeeded.
 *   A false return means at least one key did NOT persist; the caller reports
 *   that to the user instead of pretending the change is safe.
 * - Writes are user-driven only (one HTTP request or one BLE write), never
 *   periodic.
 *
 * KEYS (NVS namespaces and keys are limited to 15 characters)
 * ----------------------------------------------------------
 *   size, quality, brightness, contrast, saturation, effect,
 *   vflip, hflip, wb, aec, shutter, gain, flash_gain, flash_shutter
 *   size_rev — written with the first save; marks `size` as the current
 *   numbering so a board that stored a size on the Arduino core 2.x build is
 *   migrated exactly once.
 */

#pragma once

#include <StorageController.h>

#include "CameraSettings.h"

class CameraSettingsStore {
public:
    /* NVS namespace shared by ApiHTTP and ApiBLE. */
    static const char* NAMESPACE;

    /* Open the namespace. False when NVS refused it. */
    bool begin();

    /* Read the stored settings, filling missing keys with defaults. */
    CameraSettings load();

    /* Write every key. True only when every write succeeded. */
    bool save(const CameraSettings& settings);

private:
    StorageController _storage;
};
