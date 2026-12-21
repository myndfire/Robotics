/*
 * NullCameraPort.h — the camera of a board that has none.
 *
 * Same contract as CameraPort, no hardware: present() and begin() are false,
 * capture() returns an empty frame, every setter is a no-op. Composing it
 * keeps one wiring for every board: CameraService still reports NotReady,
 * /camera/capture still answers 503, and /info can report present() == false
 * without any route containing a board check.
 */

#pragma once

#include "core/CameraService/CameraPort.h"

namespace esp32_firmware_apps_apihttp {

class NullCameraPort final : public CameraPort {
public:
    bool present() const override { return false; }
    bool begin() override { return false; }

    CameraFrame capture() override { return {}; }
    void release(CameraFrame& frame) override { frame = CameraFrame{}; }

    bool apply(const CameraSettings&) override { return false; }
    bool read(CameraSettings&) const override { return false; }

    void setFlash(bool) override {}
    void discardPending() override {}
};

} // namespace esp32_firmware_apps_apihttp
