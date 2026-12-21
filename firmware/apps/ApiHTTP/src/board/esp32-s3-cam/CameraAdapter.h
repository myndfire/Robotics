/*
 * CameraAdapter.h — the ESP32-S3-CAM camera as a CameraPort.
 *
 * Wraps CameraController configured with the pins from board.h (CUSTOM model,
 * setPin() from board_profile::CAM_*), and translates CameraSettings to and
 * from the sensor. Exposure values have no sensor getters, so the adapter
 * remembers the last applied aec/shutter/gain for readback, as the old
 * CameraService did.
 */

#pragma once

#include <CameraController.h>
#include <CameraSettings.h>

#include "core/CameraService/CameraPort.h"

namespace esp32_firmware_apps_apihttp {

class CameraAdapter final : public CameraPort {
public:
    CameraAdapter();

    bool present() const override { return true; }
    bool begin() override;

    CameraFrame capture() override;
    void release(CameraFrame& frame) override;

    bool apply(const CameraSettings& settings) override;
    bool read(CameraSettings& out) const override;

    void setFlash(bool on) override;
    void discardPending() override;

private:
    CameraController _camera;

    // Exposure has no driver getters; carried from the last apply() to read().
    bool     _aec{true};
    uint16_t _shutter{0};
    uint8_t  _gain{0};
};

} // namespace esp32_firmware_apps_apihttp
