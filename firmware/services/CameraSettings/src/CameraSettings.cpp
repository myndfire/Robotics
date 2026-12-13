/*
 * CameraSettings.cpp — name tables and range repair for CameraSettings.
 *
 * The two tables below are the only place where a CameraController enum is
 * paired with its wire name. Everything else (JSON, text, the schema
 * document) asks these functions, so the spellings cannot drift.
 */

#include "CameraSettings.h"

namespace {

/* One frame size and the name clients see. Order is the schema order. */
struct FrameSizeEntry {
    CameraController::FrameSize value;
    const char* name;
};

const FrameSizeEntry kFrameSizes[] = {
    { CameraController::SIZE_96X96,   "96x96" },
    { CameraController::QQVGA,        "qqvga" },
    { CameraController::QCIF,         "qcif" },
    { CameraController::HQVGA,        "hqvga" },
    { CameraController::SIZE_240X240, "240x240" },
    { CameraController::QVGA,         "qvga" },
    { CameraController::CIF,          "cif" },
    { CameraController::HVGA,         "hvga" },
    { CameraController::VGA,          "vga" },
    { CameraController::SVGA,         "svga" },
    { CameraController::XGA,          "xga" },
    { CameraController::HD,           "hd" },
    { CameraController::SXGA,         "sxga" },
    { CameraController::UXGA,         "uxga" },
    { CameraController::FHD,          "fhd" },
    { CameraController::P_HD,         "p_hd" },
    { CameraController::P_3MP,        "p_3mp" },
    { CameraController::QXGA,         "qxga" },
    { CameraController::QHD,          "qhd" },
    { CameraController::WQXGA,        "wqxga" },
    { CameraController::P_FHD,        "p_fhd" },
    { CameraController::QSXGA,        "qsxga" },
};

const uint8_t kFrameSizeCount = sizeof(kFrameSizes) / sizeof(kFrameSizes[0]);

struct WhiteBalanceEntry {
    CameraController::WhiteBalance value;
    const char* name;
};

const WhiteBalanceEntry kWhiteBalances[] = {
    { CameraController::WB_AUTO,   "auto" },
    { CameraController::WB_SUNNY,  "sunny" },
    { CameraController::WB_CLOUDY, "cloudy" },
    { CameraController::WB_OFFICE, "office" },
    { CameraController::WB_HOME,   "home" },
};

const uint8_t kWhiteBalanceCount = sizeof(kWhiteBalances) / sizeof(kWhiteBalances[0]);

/* Clamp an integer into [low, high]. */
int clampInt(int value, int low, int high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

} // namespace

const char* CameraSettings::frameSizeName(CameraController::FrameSize size) {
    for (uint8_t i = 0; i < kFrameSizeCount; ++i) {
        if (kFrameSizes[i].value == size) return kFrameSizes[i].name;
    }
    return "qvga";   // safe default; only reachable for an invalid enum
}

bool CameraSettings::frameSizeFromName(const String& name,
                                       CameraController::FrameSize& out) {
    for (uint8_t i = 0; i < kFrameSizeCount; ++i) {
        if (name.equalsIgnoreCase(kFrameSizes[i].name)) {
            out = kFrameSizes[i].value;
            return true;
        }
    }
    return false;
}

uint8_t CameraSettings::frameSizeCount() { return kFrameSizeCount; }

const char* CameraSettings::frameSizeNameAt(uint8_t index) {
    return (index < kFrameSizeCount) ? kFrameSizes[index].name : "";
}

const char* CameraSettings::whiteBalanceName(CameraController::WhiteBalance wb) {
    for (uint8_t i = 0; i < kWhiteBalanceCount; ++i) {
        if (kWhiteBalances[i].value == wb) return kWhiteBalances[i].name;
    }
    return "auto";
}

bool CameraSettings::whiteBalanceFromName(const String& name,
                                          CameraController::WhiteBalance& out) {
    for (uint8_t i = 0; i < kWhiteBalanceCount; ++i) {
        if (name.equalsIgnoreCase(kWhiteBalances[i].name)) {
            out = kWhiteBalances[i].value;
            return true;
        }
    }
    return false;
}

uint8_t CameraSettings::whiteBalanceCount() { return kWhiteBalanceCount; }

const char* CameraSettings::whiteBalanceNameAt(uint8_t index) {
    return (index < kWhiteBalanceCount) ? kWhiteBalances[index].name : "";
}

void CameraSettings::sanitize() {
    if (size >= CameraController::INVALID) size = CameraController::QVGA;

    quality    = static_cast<uint8_t>(clampInt(quality, QUALITY_MIN, QUALITY_MAX));
    brightness = static_cast<int8_t>(clampInt(brightness, BRIGHTNESS_MIN, BRIGHTNESS_MAX));
    contrast   = static_cast<int8_t>(clampInt(contrast, CONTRAST_MIN, CONTRAST_MAX));
    saturation = static_cast<int8_t>(clampInt(saturation, SATURATION_MIN, SATURATION_MAX));
    effect     = static_cast<uint8_t>(clampInt(effect, EFFECT_MIN, EFFECT_MAX));
    shutter    = static_cast<uint16_t>(clampInt(shutter, SHUTTER_MIN, SHUTTER_MAX));
    gain       = static_cast<uint8_t>(clampInt(gain, GAIN_MIN, GAIN_MAX));
    flashGain  = static_cast<uint8_t>(clampInt(flashGain, GAIN_MIN, GAIN_MAX));
    flashShutter = static_cast<uint16_t>(clampInt(flashShutter, SHUTTER_MIN, SHUTTER_MAX));

    // Enum repair: an unknown value falls back to the default.
    if (wb > CameraController::WB_HOME) wb = CameraController::WB_AUTO;
}
