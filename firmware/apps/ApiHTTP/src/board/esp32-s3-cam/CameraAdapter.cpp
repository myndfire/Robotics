/*
 * CameraAdapter.cpp — CameraController wired to the pins in board.h.
 *
 * Settings behaviour is the same as the former CameraService code:
 *   - every setter is attempted, any refusal makes apply() false;
 *   - manual shutter/gain are only written while aec is off, because writing
 *     them with auto-exposure on can leave the sensor at zero exposure;
 *   - read() reports what the sensor holds, carrying exposure from the last
 *     apply() because the sensor has no getters for it.
 */

#include "board/esp32-s3-cam/CameraAdapter.h"

#include <board.h>

namespace esp32_firmware_apps_apihttp {

CameraAdapter::CameraAdapter() : _camera(CameraController::CUSTOM) {
    _camera.setPin(board_profile::CAM_D0, board_profile::CAM_D1,
                   board_profile::CAM_D2, board_profile::CAM_D3,
                   board_profile::CAM_D4, board_profile::CAM_D5,
                   board_profile::CAM_D6, board_profile::CAM_D7,
                   board_profile::CAM_VSYNC, board_profile::CAM_HREF,
                   board_profile::CAM_PCLK, board_profile::CAM_XCLK,
                   board_profile::CAM_SDA, board_profile::CAM_SCL,
                   board_profile::CAM_PWDN, board_profile::CAM_RESET,
                   board_profile::CAM_LED);
}

bool CameraAdapter::begin() {
    return _camera.begin();
}

CameraFrame CameraAdapter::capture() {
    camera_fb_t* fb = _camera.capture();
    if (!fb) return CameraFrame{};

    CameraFrame frame;
    frame.data   = fb->buf;
    frame.length = fb->len;
    frame.width  = static_cast<uint16_t>(fb->width);
    frame.height = static_cast<uint16_t>(fb->height);
    frame.owner  = fb;
    return frame;
}

void CameraAdapter::release(CameraFrame& frame) {
    if (frame.owner) {
        _camera.release(static_cast<camera_fb_t*>(frame.owner));
    }
    frame = CameraFrame{};
}

bool CameraAdapter::apply(const CameraSettings& settings) {
    bool ok = true;
    if (!_camera.setFrameSize(settings.size))        ok = false;
    if (!_camera.setJpegQuality(settings.quality))   ok = false;
    if (!_camera.setBrightness(settings.brightness)) ok = false;
    if (!_camera.setContrast(settings.contrast))     ok = false;
    if (!_camera.setSaturation(settings.saturation)) ok = false;
    if (!_camera.setSpecialEffect(settings.effect))  ok = false;
    if (!_camera.setVFlip(settings.vflip))           ok = false;
    if (!_camera.setHFlip(settings.hflip))           ok = false;
    if (!_camera.setWhiteBalance(settings.wb))       ok = false;

    if (!_camera.setAecMode(settings.aec))           ok = false;
    if (!_camera.setAgcMode(settings.aec))           ok = false;
    if (!settings.aec) {
        if (!_camera.setAecValue(settings.shutter))  ok = false;
        if (!_camera.setAgcGain(settings.gain))      ok = false;
    }

    _aec     = settings.aec;
    _shutter = settings.shutter;
    _gain    = settings.gain;
    return ok;
}

bool CameraAdapter::read(CameraSettings& out) const {
    if (!_camera.isInitialized()) return false;

    out.size       = _camera.getFrameSize();
    out.quality    = _camera.getJpegQuality();
    out.brightness = _camera.getBrightness();
    out.contrast   = _camera.getContrast();
    out.saturation = _camera.getSaturation();
    out.effect     = static_cast<uint8_t>(_camera.getSpecialEffect());
    out.vflip      = _camera.getVFlip();
    out.hflip      = _camera.getHFlip();
    out.wb         = _camera.getWhiteBalance();
    out.aec        = _aec;
    out.shutter    = _shutter;
    out.gain       = _gain;
    out.sanitize();
    return true;
}

void CameraAdapter::setFlash(bool on) {
    if (on) {
        _camera.flashOn();
    } else {
        _camera.flashOff();
    }
}

void CameraAdapter::discardPending() {
    _camera.discardFrames();
}

} // namespace esp32_firmware_apps_apihttp
