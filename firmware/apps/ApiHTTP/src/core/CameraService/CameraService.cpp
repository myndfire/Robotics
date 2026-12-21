/*
 * CameraService.cpp — capture with an RAII frame handle.
 *
 * See CameraService.h. The ordering that matters: the Frame destructor body
 * releases the camera buffer before the AutoLock member unlocks, so the buffer
 * is always returned while the capture mutex is held.
 */

#include "core/CameraService/CameraService.h"

#include <utility>

namespace esp32_firmware_apps_apihttp {

// ── Frame ────────────────────────────────────────────────────────────────

CameraService::Frame::Frame(CaptureStatus status) : _status(status) {}

CameraService::Frame::Frame(CameraPort& camera, const CameraFrame& frame,
                           CaptureStatus status, AutoLock&& lock)
    : _camera(&camera), _frame(frame), _lock(std::move(lock)), _status(status) {}

CameraService::Frame::Frame(Frame&& other) noexcept
    : _camera(other._camera),
      _frame(other._frame),
      _lock(std::move(other._lock)),
      _status(other._status) {
    // The source must not release the same buffer twice.
    other._camera = nullptr;
    other._frame = CameraFrame{};
    other._status = CaptureStatus::Failed;
}

CameraService::Frame::~Frame() {
    if (_camera && _frame) {
        _camera->release(_frame);   // body runs before the lock unlocks
    }
}

// ── Lifecycle ────────────────────────────────────────────────────────────

CameraService::CameraService(CameraPort& camera) : _camera(camera) {}

bool CameraService::begin() {
    if (!_mutex.begin()) return false;

    if (!_camera.begin()) {
        _ready = false;
        return false;
    }

    _ready = true;
    CameraSettings current;
    if (_camera.read(current)) {
        _settings = current;
    } else {
        _settings = CameraSettings{};
    }
    return true;
}

// ── Capture ──────────────────────────────────────────────────────────────

CameraService::Frame CameraService::acquire(bool flash, uint32_t timeoutMs) {
    if (!_ready || !_mutex.isReady()) {
        return Frame(CaptureStatus::NotReady);
    }

    AutoLock lock(_mutex, pdMS_TO_TICKS(timeoutMs));
    if (!lock) {
        return Frame(CaptureStatus::Timeout);
    }

    // A flash held on by setFlash(true) is already lit and already has its
    // exposure; only a one-shot flash request toggles the LED here.
    const bool oneShotFlash = flash && !_flashOn;
    if (oneShotFlash) {
        _camera.setFlash(true);
        vTaskDelay(pdMS_TO_TICKS(FLASH_WARMUP_MS));
        // Buffered frames were captured before the LED was lit; only the
        // flush makes the next capture() take a lit frame.
        _camera.discardPending();
    }

    CameraFrame frame = _camera.capture();

    if (oneShotFlash) {
        _camera.setFlash(false);
    }

    if (!frame) {
        return Frame(CaptureStatus::Failed);
    }

    return Frame(_camera, frame, CaptureStatus::Ok, std::move(lock));
}

// ── Settings ─────────────────────────────────────────────────────────────

bool CameraService::applySettings(const CameraSettings& settings) {
    AutoLock lock(_mutex, pdMS_TO_TICKS(SETTINGS_TIMEOUT_MS));
    if (!lock || !_ready) return false;

    CameraSettings wanted = settings;
    wanted.sanitize();

    const bool ok = _camera.apply(wanted);

    // Report what the sensor actually holds, not what was requested. Exposure
    // fields have no driver getters, so the port carries them from apply().
    CameraSettings current = wanted;
    if (_camera.read(current)) {
        _settings = current;
    } else {
        _settings = wanted;
    }

    // The driver queues frames captured before this call; drop them so the
    // next capture reflects the settings just applied.
    _camera.discardPending();
    return ok;
}

bool CameraService::setFlash(bool on, uint32_t timeoutMs) {
    AutoLock lock(_mutex, pdMS_TO_TICKS(timeoutMs));
    if (!lock || !_ready) return false;

    if (on == _flashOn) return true;   // already in the requested state

    CameraSettings wanted = _settings;
    if (on) {
        // Remember what to come back to, then use the flash exposure pair.
        _savedAec     = _settings.aec;
        _savedShutter = _settings.shutter;
        _savedGain    = _settings.gain;

        wanted.aec     = false;
        wanted.shutter = _settings.flashShutter;
        wanted.gain    = _settings.flashGain;
        _camera.apply(wanted);
        _camera.setFlash(true);
        _camera.discardPending();
    } else {
        _camera.setFlash(false);
        wanted.aec     = _savedAec;
        wanted.shutter = _savedShutter;
        wanted.gain    = _savedGain;
        _camera.apply(wanted);
        _camera.discardPending();
    }

    CameraSettings current = wanted;
    if (_camera.read(current)) {
        _settings = current;
    } else {
        _settings = wanted;
    }
    _flashOn = on;
    return true;
}

CameraSettings CameraService::settings() {
    AutoLock lock(_mutex, pdMS_TO_TICKS(SETTINGS_TIMEOUT_MS));
    if (!lock || !_ready) return _settings;

    CameraSettings current = _settings;
    if (_camera.read(current)) {
        _settings = current;
    }
    return _settings;
}

} // namespace esp32_firmware_apps_apihttp
