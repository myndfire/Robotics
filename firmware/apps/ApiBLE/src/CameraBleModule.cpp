#include "CameraBleModule.h"
#include <BLEDevice.h>
#include <ArduinoJson.h>

// ── UUIDs ────────────────────────────────────────────────────────────────

const char* CameraBleModule::CAMERA_SERVICE_UUID = "0000ca00-0000-1000-8000-00805f9b34fb";
const char* CameraBleModule::CONTROL_CHAR_UUID   = "0000ca01-0000-1000-8000-00805f9b34fb";
const char* CameraBleModule::SETTINGS_CHAR_UUID  = "0000ca02-0000-1000-8000-00805f9b34fb";
const char* CameraBleModule::FRAME_CHAR_UUID       = "0000ca03-0000-1000-8000-00805f9b34fb";
const char* CameraBleModule::INFO_CHAR_UUID        = "0000ca04-0000-1000-8000-00805f9b34fb";
const char* CameraBleModule::PARAMS_CHAR_UUID      = "0000ca05-0000-1000-8000-00805f9b34fb";

// ── Constructor / begin ──────────────────────────────────────────────────

CameraBleModule::CameraBleModule() {}

void CameraBleModule::begin() {
    _setupCamera();
    _loadSettings();

    // Apply persisted local MTU cap (23..517) before advertising
    BLEDevice::setMTU(_bleMtu);

    // Command queue is FIFO; frame queue is depth-1 (latest frame wins).
    _commandQueue = xQueueCreate(COMMAND_QUEUE_DEPTH, sizeof(CameraCommand));
    _frameQueue   = xQueueCreate(1, sizeof(camera_fb_t*));
    _frameMutex   = xSemaphoreCreateMutex();

    xTaskCreatePinnedToCore(_cameraTaskEntry, "cam_task", CAM_TASK_STACK,
                            this, CAM_TASK_PRIO, &_camTaskHandle, 0);
    xTaskCreatePinnedToCore(_bleTaskEntry,    "cam_ble",  BLE_TASK_STACK,
                            this, BLE_TASK_PRIO, &_bleTaskHandle, 1);

    Serial.println("CameraBleModule: tasks started");
}

// ── BLE attach ───────────────────────────────────────────────────────────

void CameraBleModule::attach(BLEServer* server) {
    _cameraService = server->createService(CAMERA_SERVICE_UUID);

    // CA01 — Control (write)
    _controlChr = _cameraService->createCharacteristic(
        CONTROL_CHAR_UUID, BLECharacteristic::PROPERTY_WRITE);
    {
        class CB : public BLECharacteristicCallbacks {
            CameraBleModule* _m;
        public:
            CB(CameraBleModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override { (void)c; _m->_onControlWrite(); }
        };
        _controlChr->setCallbacks(new CB(this));
    }

    // CA02 — Settings (write + read)
    _settingsChr = _cameraService->createCharacteristic(
        SETTINGS_CHAR_UUID,
        BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_READ);
    {
        class CB : public BLECharacteristicCallbacks {
            CameraBleModule* _m;
        public:
            CB(CameraBleModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override {
                _m->_onSettingsWrite(String(c->getValue().c_str()));
            }
            void onRead(BLECharacteristic* c) override { (void)c; _m->_onSettingsRead(); }
        };
        _settingsChr->setCallbacks(new CB(this));
    }
    _settingsChr->setValue(String(_buildSettingsString()));

    // CA03 — Frame (notify) + CCCD descriptor
    _frameChr = _cameraService->createCharacteristic(
        FRAME_CHAR_UUID, BLECharacteristic::PROPERTY_NOTIFY);
    _frameChr->addDescriptor(new BLE2902());

    // CA04 — Info (read)
    _infoChr = _cameraService->createCharacteristic(
        INFO_CHAR_UUID, BLECharacteristic::PROPERTY_READ);
    _infoChr->setValue("{\"size\":0,\"w\":0,\"h\":0,\"q\":0}");

    // CA05 — Params (read)
    _paramsChr = _cameraService->createCharacteristic(
        PARAMS_CHAR_UUID, BLECharacteristic::PROPERTY_READ);
    _paramsChr->setValue(String(_buildParamsJson()));

    _cameraService->start();
    Serial.println("CameraBleModule: CA00 service attached");
}

void CameraBleModule::onMtuChanged(uint16_t mtu) {
    _negotiatedMtu = mtu;
    _applyChunkConfig();
    Serial.printf("CAM BLE: negotiated MTU=%u chunk_size=%u delay_ms=%u\n",
                  mtu, _chunkSize, _chunkDelayMs);
}

void CameraBleModule::_applyChunkConfig() {
    if (_chunkSizeOverride > 0) {
        _chunkSize = _chunkSizeOverride;
        if (_chunkSize < 20) _chunkSize = 20;
        if (_chunkSize > 510) _chunkSize = 510;  // fits chunk[521] buffer
        return;
    }
    // Use the peer-negotiated MTU when known, else the local cap.
    uint16_t mtu = _negotiatedMtu ? _negotiatedMtu : _bleMtu;
    if (mtu >= MTU_MIN) {
        // One notification carries at most mtu - 3 bytes; the first chunk
        // also carries the 4-byte size header.
        uint16_t maxPayload = mtu - 3;
        _chunkSize = (maxPayload >= 4) ? (maxPayload - 4) : CHUNK_SIZE_DEF;
        if (_chunkSize < 20) _chunkSize = 20;
    }
}

// ── Camera setup ─────────────────────────────────────────────────────────

void CameraBleModule::_setupCamera() {
    _cam.setFbCount(4);
    _cam.setFrameSize(_settings.size);
    if (!_cam.begin()) {
        Serial.println("Camera: init FAILED — check ribbon cable");
        return;
    }
    _cam.setJpegQuality(_settings.quality);
    _cam.setVFlip(_settings.vflip);
    _cam.setHFlip(_settings.hflip);
    _cam.setBrightness(_settings.brightness);
    _cam.setContrast(_settings.contrast);
    _cam.setSaturation(_settings.saturation);
    _cam.setSpecialEffect(_settings.effect);
    _cam.setWhiteBalance(_settings.wb);
    Serial.println("Camera: initialized");
}

// ── NVS settings ─────────────────────────────────────────────────────────

void CameraBleModule::_loadSettings() {
    // Camera keys: shared store, so ApiHTTP and ApiBLE see the same values.
    _cameraStore.begin();
    _settings = _cameraStore.load();

    // BLE transport keys are this app's business only, so they live in their
    // own namespace and never appear in the HTTP API or the CA05 schema.
    _store.begin("camble");
    _chunkSizeOverride = _store.get<int>("chunk_size", _chunkSizeOverride);
    _chunkDelayMs      = _store.get<int>("chunk_delay_ms", _chunkDelayMs);
    _bleMtu            = _store.get<int>("ble_mtu", _bleMtu);
    _store.end();

    _applyChunkConfig();
}

void CameraBleModule::_saveSettings() {
    _cameraStore.save(_settings);

    _store.begin("camble");
    _store.put<int>("chunk_size", _chunkSizeOverride);
    _store.put<int>("chunk_delay_ms", _chunkDelayMs);
    _store.put<int>("ble_mtu", _bleMtu);
    _store.end();

    _applyChunkConfig();
    BLEDevice::setMTU(_bleMtu);
}

// ── BLE callbacks ──────────────────────────────────────────────────────

void CameraBleModule::_onControlWrite() {
    String cmd = _controlChr->getValue().c_str();
    cmd.trim();
    Serial.printf("CAM BLE: control \"%s\"\n", cmd.c_str());

    if (cmd == "snapshot") {
        _enqueueCommand(CameraCommand::Snapshot);
    }
    else if (cmd == "flash_snapshot") {
        _enqueueCommand(CameraCommand::FlashSnapshot);
    }
    else if (cmd == "flash_on") {
        _enableFlash();
    }
    else if (cmd == "flash_off") {
        _disableFlash();
    }
}

void CameraBleModule::_enqueueCommand(CameraCommand cmd) {
    if (!_commandQueue) return;
    if (xQueueSend(_commandQueue, &cmd, 0) != pdTRUE) {
        Serial.println("CAM BLE: command queue full");
    }
}

void CameraBleModule::onDisconnect() {
    // The flash capture sequence owns cleanup while it is running.
    if (_flashOn && !_flashCaptureInProgress) {
        _disableFlash();
    }
}

// ── Flash state ──────────────────────────────────────────────────────────

void CameraBleModule::_enableFlash() {
    if (_flashOn) return;
    _saveExposureState();
    _applyFlashExposure();
    _cam.flashOn();
    _flashOn = true;
}

void CameraBleModule::_disableFlash() {
    _cam.flashOff();
    if (_flashOn) {
        _restoreExposureState();
        _flashOn = false;
    }
}

void CameraBleModule::_saveExposureState() {
    _savedAecOn = _settings.aec;
    _savedShutter = _settings.shutter;
    _savedGain = _settings.gain;
}

void CameraBleModule::_restoreExposureState() {
    _cam.setAecMode(_savedAecOn);
    _cam.setAgcMode(_savedAecOn);
    _cam.setAecValue(_savedShutter);
    _cam.setAgcGain(_savedGain);
}

void CameraBleModule::_applyFlashExposure() {
    _cam.setAecMode(false);
    _cam.setAgcMode(false);
    _cam.setAecValue(_settings.flashShutter);
    _cam.setAgcGain(_settings.flashGain);
}

void CameraBleModule::_onSettingsWrite(const String& input) {
    _parseSettingsString(input);
    _saveSettings();
    _settingsChr->setValue(String(_buildSettingsString()));
}

void CameraBleModule::_onSettingsRead() {
    _settingsChr->setValue(String(_buildSettingsString()));
}

// ── Frame delivery ───────────────────────────────────────────────────────

void CameraBleModule::_sendSnapshot() {
    FrameCopy frame;
    if (!_copyLatestFrame(frame)) {
        Serial.println("CAM BLE: no frame available");
        _clearFrameInfo();
        return;
    }
    _updateFrameInfo(frame);
    _sendFrameCopy(frame);
}

void CameraBleModule::_sendFlashSnapshot() {
    FrameCopy frame;
    if (!_acquireFlashFrame(frame)) {
        Serial.println("CAM BLE: no flash frame available");
        _clearFrameInfo();
        return;
    }
    _updateFrameInfo(frame);
    _sendFrameCopy(frame);
}

bool CameraBleModule::_acquireFlashFrame(FrameCopy& out) {
    _flashCaptureInProgress = true;
    _enableFlash();
    _waitForFreshFrames(FLASH_WARMUP_FRAMES);
    bool copied = _copyLatestFrame(out);
    _disableFlash();
    _flashCaptureInProgress = false;
    return copied;
}

bool CameraBleModule::_waitForFreshFrames(uint8_t count) {
    if (count == 0) return true;
    uint32_t startSeq = _frameSequence;
    uint32_t targetSeq = startSeq + count;
    uint32_t startMs = millis();

    while ((int32_t)(_frameSequence - targetSeq) < 0) {
        if ((uint32_t)(millis() - startMs) >= FLASH_WARMUP_TIMEOUT_MS) {
            Serial.println("CAM BLE: flash warmup timed out");
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}

bool CameraBleModule::_copyLatestFrame(FrameCopy& out) {
    if (!_frameQueue || !_frameMutex) return false;

    if (xSemaphoreTake(_frameMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
        Serial.println("CAM BLE: frame mutex timeout");
        return false;
    }

    camera_fb_t* fb = nullptr;
    if (xQueuePeek(_frameQueue, &fb, 0) != pdTRUE || !fb || fb->len == 0) {
        xSemaphoreGive(_frameMutex);
        return false;
    }

    FrameCopy copy;
    copy.len = fb->len;
    copy.width = fb->width;
    copy.height = fb->height;
    copy.buf = (uint8_t*)malloc(copy.len);
    if (!copy.buf) {
        xSemaphoreGive(_frameMutex);
        Serial.println("CAM BLE: malloc failed");
        return false;
    }

    memcpy(copy.buf, fb->buf, copy.len);
    xSemaphoreGive(_frameMutex);
    out = copy;
    return true;
}

void CameraBleModule::_updateFrameInfo(const FrameCopy& frame) {
    if (!_infoChr) return;
    char infoBuf[96];
    snprintf(infoBuf, sizeof(infoBuf),
             "{\"size\":%lu,\"w\":%lu,\"h\":%lu,\"q\":%d}",
             (unsigned long)frame.len, (unsigned long)frame.width,
             (unsigned long)frame.height, _settings.quality);
    _infoChr->setValue(infoBuf);
}

void CameraBleModule::_clearFrameInfo() {
    if (_infoChr) _infoChr->setValue("{\"size\":0,\"w\":0,\"h\":0,\"q\":0}");
}

void CameraBleModule::_sendFrameCopy(FrameCopy& frame) {
    if (!_frameChr || !frame.buf || frame.len == 0) {
        _freeFrameCopy(frame);
        return;
    }

    uint32_t totalSize = frame.len;
    uint32_t chunkSize = _chunkSize;
    if (chunkSize == 0) chunkSize = CHUNK_SIZE_DEF;
    if (chunkSize > 510) chunkSize = 510;

    uint8_t chunk[521];  // max local MTU (517) - 3 + 4-byte header
    uint32_t header = totalSize;
    memcpy(chunk, &header, 4);

    uint32_t offset = 0;
    uint32_t dataLen = (totalSize < chunkSize) ? totalSize : chunkSize;
    memcpy(chunk + 4, frame.buf, dataLen);
    _frameChr->setValue(chunk, dataLen + 4);
    _frameChr->notify();
    offset += dataLen;
    vTaskDelay(pdMS_TO_TICKS(_chunkDelayMs));

    while (offset < totalSize) {
        dataLen = totalSize - offset;
        if (dataLen > chunkSize) dataLen = chunkSize;
        _frameChr->setValue(frame.buf + offset, dataLen);
        _frameChr->notify();
        offset += dataLen;
        vTaskDelay(pdMS_TO_TICKS(_chunkDelayMs));
    }

    Serial.printf("CAM BLE: sent %lu bytes\n", (unsigned long)totalSize);
    _freeFrameCopy(frame);
}

void CameraBleModule::_freeFrameCopy(FrameCopy& frame) {
    if (frame.buf) free(frame.buf);
    frame.buf = nullptr;
    frame.len = 0;
    frame.width = 0;
    frame.height = 0;
}

// ── Settings helpers ─────────────────────────────────────────────────────

String CameraBleModule::_buildSettingsString() const {
    // The camera half comes from the shared codec, so this string always
    // matches what ApiHTTP writes. The transport knobs are appended here
    // because they only mean something over BLE.
    String s = CameraSettingsCodec::toText(_settings);
    s += ",chunk_size=" + String(_chunkSizeOverride);
    s += ",chunk_delay_ms=" + String(_chunkDelayMs);
    s += ",ble_mtu=" + String(_bleMtu);
    return s;
}

void CameraBleModule::_parseSettingsString(const String& input) {
    // BLE has no reply channel, so a bad value is logged and the previous
    // settings stay in force. The parsing itself is the shared, atomic codec.
    String cameraText;
    int start = 0;
    while (start < (int)input.length()) {
        int eq = input.indexOf('=', start);
        if (eq < 0) break;
        int comma = input.indexOf(',', eq);
        if (comma < 0) comma = input.length();
        String key = input.substring(start, eq);
        String val = input.substring(eq + 1, comma);
        key.trim(); val.trim();

        // Transport knobs are handled here; everything else goes to the codec.
        if (key == "chunk_size") {
            _chunkSizeOverride = (uint16_t)val.toInt();
            if (_chunkSizeOverride < 20 && _chunkSizeOverride != 0) _chunkSizeOverride = 20;
            if (_chunkSizeOverride > 510) _chunkSizeOverride = 510;
        } else if (key == "chunk_delay_ms") {
            _chunkDelayMs = (uint16_t)val.toInt();
        } else if (key == "ble_mtu") {
            _bleMtu = (uint16_t)val.toInt();
            if (_bleMtu < 23) _bleMtu = 23;
            if (_bleMtu > 517) _bleMtu = 517;
        } else {
            if (cameraText.length() > 0) cameraText += ',';
            cameraText += key + '=' + val;
        }

        start = comma + 1;
    }

    String error;
    CameraSettings parsed = _settings;
    if (!CameraSettingsCodec::fromText(cameraText, parsed, error)) {
        Serial.printf("CAM BLE: settings rejected (%s)\n", error.c_str());
        _applyChunkConfig();
        return;
    }
    _settings = parsed;

    _applyChunkConfig();
    _cam.setJpegQuality(_settings.quality);
    _cam.setBrightness(_settings.brightness);
    _cam.setContrast(_settings.contrast);
    _cam.setSaturation(_settings.saturation);
    _cam.setSpecialEffect(_settings.effect);
    _cam.setVFlip(_settings.vflip);
    _cam.setHFlip(_settings.hflip);
    _cam.setWhiteBalance(_settings.wb);
    _cam.setAecMode(_settings.aec);
    _cam.setAgcMode(_settings.aec);
    _cam.setAecValue(_settings.shutter);
    _cam.setAgcGain(_settings.gain);
}

String CameraBleModule::_buildParamsJson() const {
    // Shared camera schema first, then the BLE-only knobs, so a BLE client
    // sees one document with everything it can set.
    JsonDocument document;
    deserializeJson(document, CameraSettingsSchema::paramsJson());

    JsonObject chunkSize = document["chunk_size"].to<JsonObject>();
    chunkSize["type"] = "int";
    chunkSize["min"] = 0;
    chunkSize["max"] = 510;
    chunkSize["def"] = 0;
    chunkSize["hint"] = "0=auto from MTU";

    document["chunk_delay_ms"]["type"] = "int";
    document["chunk_delay_ms"]["min"] = 0;
    document["chunk_delay_ms"]["max"] = 1000;
    document["chunk_delay_ms"]["def"] = 8;

    document["ble_mtu"]["type"] = "int";
    document["ble_mtu"]["min"] = 23;
    document["ble_mtu"]["max"] = 517;
    document["ble_mtu"]["def"] = 517;

    String out;
    out.reserve(900);
    serializeJson(document, out);
    return out;
}

// ── FreeRTOS tasks ───────────────────────────────────────────────────────

void CameraBleModule::_cameraTaskEntry(void* pv) {
    static_cast<CameraBleModule*>(pv)->_cameraTask();
}

void CameraBleModule::_bleTaskEntry(void* pv) {
    static_cast<CameraBleModule*>(pv)->_bleTask();
}

void CameraBleModule::_cameraTask() {
    camera_fb_t* oldFb = nullptr;
    for (;;) {
        camera_fb_t* fb = _cam.capture();
        if (fb && _frameQueue && _frameMutex) {
            xSemaphoreTake(_frameMutex, portMAX_DELAY);
            xQueueOverwrite(_frameQueue, &fb);
            _frameSequence++;
            xSemaphoreGive(_frameMutex);
            if (oldFb) _cam.release(oldFb);
            oldFb = fb;
        }
        vTaskDelay(pdMS_TO_TICKS(50));  // ~20 FPS
    }
}

void CameraBleModule::_bleTask() {
    for (;;) {
        CameraCommand cmd;
        if (_commandQueue && xQueueReceive(_commandQueue, &cmd, pdMS_TO_TICKS(10)) == pdTRUE) {
            switch (cmd) {
                case CameraCommand::Snapshot:
                    _sendSnapshot();
                    break;
                case CameraCommand::FlashSnapshot:
                    _sendFlashSnapshot();
                    break;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
