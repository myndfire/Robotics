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

CameraService::Frame::Frame(CameraController& camera, camera_fb_t* fb,
                           CaptureStatus status, AutoLock&& lock)
    : _camera(&camera), _fb(fb), _lock(std::move(lock)), _status(status) {}

CameraService::Frame::Frame(Frame&& other) noexcept
    : _camera(other._camera),
      _fb(other._fb),
      _lock(std::move(other._lock)),
      _status(other._status) {
    // The source must not release the same buffer twice.
    other._camera = nullptr;
    other._fb = nullptr;
    other._status = CaptureStatus::Failed;
}

CameraService::Frame::~Frame() {
    if (_fb && _camera) {
        _camera->release(_fb);   // body runs before the lock unlocks
    }
}

// ── Lifecycle ────────────────────────────────────────────────────────────

bool CameraService::begin() {
    if (!_mutex.begin()) return false;

    if (!_camera.begin()) {
        _ready = false;
        return false;
    }

    _ready = true;
    _settings = _readFromDriver();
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
        _camera.flashOn();
        vTaskDelay(pdMS_TO_TICKS(FLASH_WARMUP_MS));
        // Buffered frames were captured before the LED was lit; only the
        // flush makes the next capture() take a lit frame.
        _camera.discardFrames();
    }

    camera_fb_t* fb = _camera.capture();

    if (oneShotFlash) {
        _camera.flashOff();
    }

    if (!fb) {
        return Frame(CaptureStatus::Failed);
    }

    return Frame(_camera, fb, CaptureStatus::Ok, std::move(lock));
}

// ── Settings ─────────────────────────────────────────────────────────────

bool CameraService::applySettings(const CameraSettings& settings) {
    AutoLock lock(_mutex, pdMS_TO_TICKS(SETTINGS_TIMEOUT_MS));
    if (!lock || !_ready) return false;

    CameraSettings wanted = settings;
    wanted.sanitize();

    bool ok = true;
    if (!_camera.setFrameSize(wanted.size))            ok = false;
    if (!_camera.setJpegQuality(wanted.quality))       ok = false;
    if (!_camera.setBrightness(wanted.brightness))     ok = false;
    if (!_camera.setContrast(wanted.contrast))         ok = false;
    if (!_camera.setSaturation(wanted.saturation))     ok = false;
    if (!_camera.setSpecialEffect(wanted.effect))      ok = false;
    if (!_camera.setVFlip(wanted.vflip))               ok = false;
    if (!_camera.setHFlip(wanted.hflip))               ok = false;
    if (!_camera.setWhiteBalance(wanted.wb))           ok = false;
    // Manual exposure. The OV2640/OV3660 keep AEC and AGC separate, so aec off
    // must disable both auto loops or automatic gain overwrites the manual
    // gain. Writing shutter/gain while auto is on can leave the sensor at zero
    // exposure (black frames), so those registers are only touched in manual
    // mode.
    if (!_applyExposure(wanted.aec, wanted.shutter, wanted.gain)) ok = false;

    // Report what the sensor actually holds, not what was requested. Exposure
    // fields have no driver getters, so seed the read-back with the values we
    // just applied; otherwise they would silently stay at their old values.
    _settings = wanted;
    _settings = _readFromDriver();

    // The driver queues frames captured before this call; drop them so the
    // next capture reflects the settings just applied.
    _camera.discardFrames();
    return ok;
}

bool CameraService::setFlash(bool on, uint32_t timeoutMs) {
    AutoLock lock(_mutex, pdMS_TO_TICKS(timeoutMs));
    if (!lock || !_ready) return false;

    if (on == _flashOn) return true;   // already in the requested state

    if (on) {
        // Remember what to come back to, then use the flash exposure pair.
        _savedAec     = _settings.aec;
        _savedShutter = _settings.shutter;
        _savedGain    = _settings.gain;

        _applyExposure(false, _settings.flashShutter, _settings.flashGain);
        _camera.flashOn();
        _camera.discardFrames();
    } else {
        _camera.flashOff();
        _applyExposure(_savedAec, _savedShutter, _savedGain);
        _camera.discardFrames();
    }

    _flashOn = on;
    return true;
}

CameraSettings CameraService::settings() {
    AutoLock lock(_mutex, pdMS_TO_TICKS(SETTINGS_TIMEOUT_MS));
    if (!lock || !_ready) return _settings;

    _settings = _readFromDriver();
    return _settings;
}

bool CameraService::_applyExposure(bool aec, uint16_t shutter, uint8_t gain) {
    bool ok = true;
    if (!_camera.setAecMode(aec))                 ok = false;
    if (!_camera.setAgcMode(aec))                 ok = false;
    if (!aec) {
        if (!_camera.setAecValue(shutter))        ok = false;
        if (!_camera.setAgcGain(gain))            ok = false;
    }
    return ok;
}

CameraSettings CameraService::_readFromDriver() {
    // Exposure settings have no driver getters, so they are carried over from
    // the last applied state instead of being invented here.
    CameraSettings current = _settings;
    current.size       = _camera.getFrameSize();
    current.quality    = _camera.getJpegQuality();
    current.brightness = _camera.getBrightness();
    current.contrast   = _camera.getContrast();
    current.saturation = _camera.getSaturation();
    current.effect     = static_cast<uint8_t>(_camera.getSpecialEffect());
    current.vflip      = _camera.getVFlip();
    current.hflip      = _camera.getHFlip();
    current.wb         = _camera.getWhiteBalance();
    current.sanitize();
    return current;
}

} // namespace esp32_firmware_apps_apihttp
