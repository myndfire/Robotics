/*
 * CameraSettings.h — the camera settings value shared by ApiHTTP and ApiBLE.
 *
 * WHAT THIS FILE IS
 * -----------------
 * A plain data object: the fourteen settings a user can change, with the
 * defaults a factory-fresh board uses. It also owns the two things every
 * caller must agree on: the allowed ranges, and the spelling of enum values
 * (frame sizes and white-balance modes).
 *
 * WHAT IT IS NOT
 * --------------
 * It does not know JSON, HTTP, BLE, NVS or the camera driver. Those live in
 * separate, single-purpose files that all compose with this type:
 *
 *   CameraSettingsCodec  — turns this object into JSON or "key=value" text
 *   CameraSettingsSchema — publishes the ranges/defaults as a JSON document
 *   CameraSettingsStore  — reads and writes the object in NVS
 *
 * Keeping the data here is what makes the HTTP and BLE camera APIs agree:
 * there is exactly one definition of a key, a range and a default.
 *
 * EDITING THIS FILE
 * -----------------
 * To add a setting, do all four things:
 *   1. add the field below with a default,
 *   2. add its range constant (or reuse one),
 *   3. teach CameraSettings::sanitize() to repair it,
 *   4. add it to the codec, the schema and the store.
 * The compiler cannot check step 4 for you, which is why the store's README
 * lists the keys in one table.
 */

#pragma once

#include <Arduino.h>

#include <CameraController.h>

class CameraSettings {
public:
    // ── Ranges and defaults, in one place ────────────────────────────────
    // 0 is the best JPEG quality (largest file); 63 is the smallest. These
    // names come from the camera library, not from us.
    static const uint8_t QUALITY_MIN = 0;    // CameraController::JPEG_BEST
    static const uint8_t QUALITY_MAX = 63;   // CameraController::JPEG_WORST

    static const int8_t BRIGHTNESS_MIN = -2;
    static const int8_t BRIGHTNESS_MAX = 2;
    static const int8_t CONTRAST_MIN = -2;
    static const int8_t CONTRAST_MAX = 2;
    static const int8_t SATURATION_MIN = -2;
    static const int8_t SATURATION_MAX = 2;

    static const uint8_t EFFECT_MIN = 0;     // off
    static const uint8_t EFFECT_MAX = 6;     // sepia

    // Manual exposure. "Shutter" is the sensor's exposure time in its own
    // units; "gain" is how much the sensor amplifies the signal.
    static const uint16_t SHUTTER_MIN = 0;
    static const uint16_t SHUTTER_MAX = 1200;
    static const uint8_t GAIN_MIN = 0;
    static const uint8_t GAIN_MAX = 30;

    // Defaults used while the flash is on: bright LED, short exposure.
    static const uint8_t FLASH_GAIN_DEFAULT = 20;
    static const uint16_t FLASH_SHUTTER_DEFAULT = 800;

    // ── The settings themselves ──────────────────────────────────────────
    CameraController::FrameSize    size = CameraController::QVGA;
    uint8_t                        quality = 20;
    int8_t                         brightness = 0;
    int8_t                         contrast = 0;
    int8_t                         saturation = 0;
    uint8_t                        effect = 0;
    bool                           vflip = false;
    bool                           hflip = false;
    CameraController::WhiteBalance wb = CameraController::WB_AUTO;
    bool                           aec = true;
    uint16_t                       shutter = 0;
    uint8_t                        gain = 0;
    uint8_t                        flashGain = FLASH_GAIN_DEFAULT;
    uint16_t                       flashShutter = FLASH_SHUTTER_DEFAULT;

    /*
     * Repair out-of-range values in place.
     *
     * Requests are rejected rather than repaired (a typo should be reported),
     * but data read back from NVS may be old or damaged. This is the one
     * function that guarantees the camera driver never sees a bad value.
     */
    void sanitize();

    // ── Frame size names ─────────────────────────────────────────────────

    /* Wire spelling of a frame size, e.g. QVGA -> "qvga". Never null. */
    static const char* frameSizeName(CameraController::FrameSize size);

    /* Look up a frame size by name, case-insensitively. False when unknown. */
    static bool frameSizeFromName(const String& name, CameraController::FrameSize& out);

    /* How many frame sizes exist, and their names, for the schema document. */
    static uint8_t frameSizeCount();
    static const char* frameSizeNameAt(uint8_t index);

    // ── White-balance names ──────────────────────────────────────────────

    /* Wire spelling of a white-balance mode, e.g. WB_AUTO -> "auto". */
    static const char* whiteBalanceName(CameraController::WhiteBalance wb);

    /* Look up a white-balance mode by name, case-insensitively. */
    static bool whiteBalanceFromName(const String& name, CameraController::WhiteBalance& out);

    /* How many white-balance modes exist, and their names. */
    static uint8_t whiteBalanceCount();
    static const char* whiteBalanceNameAt(uint8_t index);
};
