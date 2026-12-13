/*
 * CameraSettingsStore.cpp — the NVS adapter. See CameraSettingsStore.h.
 *
 * StorageController is the repository's thin Preferences wrapper: get() takes
 * a default, exists() tells "key missing" apart from "value equals default",
 * and put() returns the real NVS result.
 */

#include "CameraSettingsStore.h"

const char* CameraSettingsStore::NAMESPACE = "cam";

namespace {

/*
 * The Arduino core 2.x esp32-camera enum had no 128x128 or 320x320 frame
 * size, so every name above QQVGA sat lower: QCIF..240x240 by one, CIF and
 * above by two. A board that stored a size before the core 3.x firmware
 * updated holds that numbering, so it needs one shift.
 */
int32_t fromLegacyFrameSize(int32_t value) {
    if (value >= 6) return value + 2;
    if (value >= 2) return value + 1;
    return value;
}

} // namespace

bool CameraSettingsStore::begin() {
    return _storage.begin(NAMESPACE);
}

CameraSettings CameraSettingsStore::load() {
    CameraSettings settings;   // defaults live in CameraSettings.h

    // ── frame size, with the one-time migration ──────────────────────
    const bool sizeMigrated = _storage.exists("size_rev");
    if (_storage.exists("size")) {
        int32_t value = _storage.get<int>("size", static_cast<int>(settings.size));
        if (!sizeMigrated) value = fromLegacyFrameSize(value);
        if (value >= 0 && value <= static_cast<int32_t>(CameraController::QSXGA)) {
            settings.size = static_cast<CameraController::FrameSize>(value);
        }
    }

    // ── everything else ──────────────────────────────────────────────
    if (_storage.exists("quality")) {
        settings.quality = static_cast<uint8_t>(_storage.get<int>("quality", settings.quality));
    }
    if (_storage.exists("brightness")) {
        settings.brightness = static_cast<int8_t>(_storage.get<int>("brightness", settings.brightness));
    }
    if (_storage.exists("contrast")) {
        settings.contrast = static_cast<int8_t>(_storage.get<int>("contrast", settings.contrast));
    }
    if (_storage.exists("saturation")) {
        settings.saturation = static_cast<int8_t>(_storage.get<int>("saturation", settings.saturation));
    }
    if (_storage.exists("effect")) {
        settings.effect = static_cast<uint8_t>(_storage.get<int>("effect", settings.effect));
    }
    if (_storage.exists("vflip")) {
        settings.vflip = _storage.get<bool>("vflip", settings.vflip);
    }
    if (_storage.exists("hflip")) {
        settings.hflip = _storage.get<bool>("hflip", settings.hflip);
    }
    if (_storage.exists("wb")) {
        const int number = _storage.get<int>("wb", static_cast<int>(settings.wb));
        if (number >= 0 && number <= static_cast<int>(CameraController::WB_HOME)) {
            settings.wb = static_cast<CameraController::WhiteBalance>(number);
        }
    }
    if (_storage.exists("aec")) {
        settings.aec = _storage.get<bool>("aec", settings.aec);
    }
    if (_storage.exists("shutter")) {
        settings.shutter = static_cast<uint16_t>(_storage.get<int>("shutter", settings.shutter));
    }
    if (_storage.exists("gain")) {
        settings.gain = static_cast<uint8_t>(_storage.get<int>("gain", settings.gain));
    }
    if (_storage.exists("flash_gain")) {
        settings.flashGain = static_cast<uint8_t>(_storage.get<int>("flash_gain", settings.flashGain));
    }
    if (_storage.exists("flash_shutter")) {
        settings.flashShutter = static_cast<uint16_t>(
            _storage.get<int>("flash_shutter", settings.flashShutter));
    }

    settings.sanitize();   // stored data is repaired, never trusted
    return settings;
}

bool CameraSettingsStore::save(const CameraSettings& settings) {
    CameraSettings safe = settings;
    safe.sanitize();

    bool ok = true;

    // The && order matters: every write runs, and one failure cannot hide a
    // later one. `ok` stays false if anything refused.
    ok = _storage.put<int>("size", static_cast<int>(safe.size)) && ok;
    ok = _storage.put<int>("size_rev", 1) && ok;
    ok = _storage.put<int>("quality", safe.quality) && ok;
    ok = _storage.put<int>("brightness", safe.brightness) && ok;
    ok = _storage.put<int>("contrast", safe.contrast) && ok;
    ok = _storage.put<int>("saturation", safe.saturation) && ok;
    ok = _storage.put<int>("effect", safe.effect) && ok;
    ok = _storage.put<bool>("vflip", safe.vflip) && ok;
    ok = _storage.put<bool>("hflip", safe.hflip) && ok;
    ok = _storage.put<int>("wb", static_cast<int>(safe.wb)) && ok;
    ok = _storage.put<bool>("aec", safe.aec) && ok;
    ok = _storage.put<int>("shutter", safe.shutter) && ok;
    ok = _storage.put<int>("gain", safe.gain) && ok;
    ok = _storage.put<int>("flash_gain", safe.flashGain) && ok;
    ok = _storage.put<int>("flash_shutter", safe.flashShutter) && ok;

    return ok;
}
