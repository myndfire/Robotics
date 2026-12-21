/*
 * CameraService.h — camera lifecycle and capture concurrency.
 *
 * Composes a CameraPort (the board's camera) and owns the mutex that
 * serialises capture and settings changes. It persists nothing: settings
 * arrive through applySettings() and are stored by the shared
 * CameraSettingsStore service. It knows nothing about the sensor or pins.
 *
 * The important idea is Frame. acquire() returns a Frame that owns the camera
 * buffer AND the capture lock. As long as the Frame is alive, the buffer
 * cannot be returned to the DMA pool and no settings change can run. A route
 * therefore cannot leak a buffer or a lock, even on an early return:
 *
 *   auto frame = _camera.acquire(flash);
 *   if (!frame) { reply.error(...); return; }
 *   reply.jpeg(frame.data(), frame.length());   // Frame dies at end of scope
 *
 * Destruction order inside Frame: the destructor body releases the buffer
 * first, then the AutoLock member unlocks. The buffer is returned while the
 * lock is still held.
 */

#pragma once

#include <Arduino.h>

#include "core/CameraService/CameraPort.h"
#include "platform_services/AutoLock/AutoLock.h"
#include "platform_services/Mutex/Mutex.h"
#include <CameraSettings.h>

namespace esp32_firmware_apps_apihttp {

/* Why acquire() returned no usable frame. Routes map this to an HTTP status. */
enum class CaptureStatus : uint8_t {
    Ok,        // buffer is valid
    NotReady,  // camera never initialised
    Timeout,   // another capture held the lock for longer than allowed
    Failed,    // the sensor returned no frame
};

class CameraService {
public:
    /* How long the flash LED stays on before the capture, in milliseconds. */
    static const uint32_t FLASH_WARMUP_MS = 150;

    /* Default wait for the capture lock, in milliseconds. */
    static const uint32_t CAPTURE_TIMEOUT_MS = 500;

    /* Wait for the settings lock, in milliseconds. */
    static const uint32_t SETTINGS_TIMEOUT_MS = 500;

    class Frame {
    public:
        Frame() = default;

        /* Moving transfers the buffer and the lock; the source becomes empty. */
        Frame(Frame&& other) noexcept;

        Frame(const Frame&) = delete;
        Frame& operator=(const Frame&) = delete;
        Frame& operator=(Frame&&) = delete;

        /* Releases the buffer while still holding the lock, then unlocks. */
        ~Frame();

        /* True when a valid buffer is held. */
        explicit operator bool() const { return static_cast<bool>(_frame); }

        /* JPEG bytes. Null when empty; check operator bool first. */
        const uint8_t* data() const { return _frame.data; }

        /* JPEG length in bytes. Zero when empty. */
        size_t length() const { return _frame.length; }

        /* Frame dimensions in pixels. Zero when empty. */
        uint16_t width() const { return _frame.width; }
        uint16_t height() const { return _frame.height; }

        CaptureStatus status() const { return _status; }

    private:
        friend class CameraService;

        explicit Frame(CaptureStatus status);

        Frame(CameraPort& camera, const CameraFrame& frame,
              CaptureStatus status, AutoLock&& lock);

        CameraPort* _camera{nullptr};
        CameraFrame _frame;
        AutoLock    _lock;
        CaptureStatus _status{CaptureStatus::Failed};
    };

    explicit CameraService(CameraPort& camera);

    /*
     * Start the camera and create the capture mutex. Returns false when the
     * port has no working camera; the app then serves 503 on /camera/capture.
     */
    bool begin();

    /*
     * Capture one frame.
     *
     * flash     — light the flash LED, wait FLASH_WARMUP_MS, capture, LED off.
     * timeoutMs — how long to wait for the capture lock.
     *
     * Returns a Frame whose status() explains a failure. Check the result with
     * `if (!frame)`; on false, status() is never Ok.
     */
    Frame acquire(bool flash = false, uint32_t timeoutMs = CAPTURE_TIMEOUT_MS);

    /* Apply settings to the sensor. False when a setter rejected its value. */
    bool applySettings(const CameraSettings& settings);

    /*
     * Turn the flash LED on or off for longer than one capture.
     *
     * On:  remember the current exposure, switch to the flash exposure pair
     *      (flashGain, flashShutter), then light the LED.
     * Off: darken the LED and restore the remembered exposure.
     *
     * The same mutex guards it, so a capture can never see a half-applied
     * flash state. True when the LED reached the requested state.
     */
    bool setFlash(bool on, uint32_t timeoutMs = SETTINGS_TIMEOUT_MS);

    /* True while the flash LED is being held on by setFlash(true). */
    bool flashOn() const { return _flashOn; }

    /* Current sensor settings, read back from the port. */
    CameraSettings settings();

    /* True when the camera initialised successfully. */
    bool isReady() const { return _ready; }

private:
    CameraPort&    _camera;
    Mutex          _mutex;          // guards capture and settings
    CameraSettings _settings;
    bool           _ready{false};

    // Exposure the user had before setFlash(true), restored by setFlash(false).
    bool     _flashOn{false};
    bool     _savedAec{true};
    uint16_t _savedShutter{0};
    uint8_t  _savedGain{0};
};

} // namespace esp32_firmware_apps_apihttp
