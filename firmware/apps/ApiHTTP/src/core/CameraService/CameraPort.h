/*
 * CameraPort.h — what CameraService needs from a camera, and nothing else.
 *
 * A port, not a driver: the interface is owned by the layer that consumes it
 * (core/CameraService) and implemented by boards. It contains no Arduino,
 * esp_camera or driver types, so the real adapter, NullCameraPort and a host
 * fake all implement the same small contract.
 *
 * Frame ownership is unchanged from CameraService: capture() hands back a
 * frame whose buffer the camera pool still holds; the caller must pass that
 * same CameraFrame to release() exactly once. CameraService does it from its
 * Frame destructor while the capture lock is held.
 *
 * Boards without a camera return NullCameraPort. Callers already treat an
 * empty frame as "no picture" (503 on /camera/capture), so no route needs to
 * know which board it runs on.
 */

#pragma once

#include <cstddef>
#include <cstdint>

class CameraSettings;

namespace esp32_firmware_apps_apihttp {

/* One captured frame. `owner` is a driver-private handle, opaque to callers. */
struct CameraFrame {
    const uint8_t* data{nullptr};
    size_t         length{0};
    uint16_t       width{0};
    uint16_t       height{0};
    void*          owner{nullptr};

    explicit operator bool() const { return data != nullptr && length > 0; }
};

class CameraPort {
public:
    virtual ~CameraPort() = default;

    /* True when this board has a camera at all, before begin() is called. */
    virtual bool present() const = 0;

    /* Power and configure the sensor. False when absent, unpowered or failed. */
    virtual bool begin() = 0;

    /* One frame. An empty frame means the sensor returned nothing. */
    virtual CameraFrame capture() = 0;

    /* Return the frame's buffer and clear the handle. Safe on an empty frame. */
    virtual void release(CameraFrame& frame) = 0;

    /*
     * Apply user settings. False when any setter refused a value.
     * The adapter translates CameraSettings into its sensor's registers;
     * CameraService never sees a driver enum.
     */
    virtual bool apply(const CameraSettings& settings) = 0;

    /*
     * Read back what the sensor holds. False when nothing is readable.
     * Fields a sensor has no getter for are carried over by the adapter from
     * its last apply(), so the result describes the next frame.
     */
    virtual bool read(CameraSettings& out) const = 0;

    /* Light or darken the board's flash LED. No-op on boards without one. */
    virtual void setFlash(bool on) = 0;

    /* Drop frames the driver queued before the latest settings change. */
    virtual void discardPending() = 0;
};

} // namespace esp32_firmware_apps_apihttp
