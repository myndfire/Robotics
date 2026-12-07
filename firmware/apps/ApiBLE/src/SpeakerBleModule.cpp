#include "SpeakerBleModule.h"

#include <esp_heap_caps.h>
#include <string.h>

// ── UUIDs ────────────────────────────────────────────────────────────────

const char* SpeakerBleModule::SERVICE_UUID =
    "0000ab00-0000-1000-8000-00805f9b34fb";
const char* SpeakerBleModule::CONTROL_CHAR_UUID =
    "0000ab01-0000-1000-8000-00805f9b34fb";
const char* SpeakerBleModule::SETTINGS_CHAR_UUID =
    "0000ab02-0000-1000-8000-00805f9b34fb";
const char* SpeakerBleModule::AUDIO_CHAR_UUID =
    "0000ab03-0000-1000-8000-00805f9b34fb";
const char* SpeakerBleModule::STATUS_CHAR_UUID =
    "0000ab04-0000-1000-8000-00805f9b34fb";
const char* SpeakerBleModule::PARAMS_CHAR_UUID =
    "0000ab05-0000-1000-8000-00805f9b34fb";

// ── Constructor / begin ──────────────────────────────────────────────────

SpeakerBleModule::SpeakerBleModule() {}

void SpeakerBleModule::begin() {
    _loadSettings();
    _speaker.setVolume(_volume);

    _commandQueue = xQueueCreate(COMMAND_QUEUE_DEPTH, sizeof(Command));
    _mutex = xSemaphoreCreateMutex();
    if (!_commandQueue || !_mutex) {
        Serial.println("SPK BLE: command queue/mutex creation failed");
        return;
    }

    xTaskCreatePinnedToCore(_taskEntry, "spk_task", TASK_STACK,
                            this, TASK_PRIO, &_taskHandle, 1);

    Serial.println("SpeakerBleModule: task started");
}

// ── BLE attach ───────────────────────────────────────────────────────────

void SpeakerBleModule::attach(BLEServer* server) {
    _service = server->createService(SERVICE_UUID);

    // AB01 — Control (write)
    _controlChr = _service->createCharacteristic(
        CONTROL_CHAR_UUID, BLECharacteristic::PROPERTY_WRITE);
    {
        class CB : public BLECharacteristicCallbacks {
            SpeakerBleModule* _m;
        public:
            CB(SpeakerBleModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override { (void)c; _m->_onControlWrite(); }
        };
        _controlChr->setCallbacks(new CB(this));
    }

    // AB02 — Settings (write + read)
    _settingsChr = _service->createCharacteristic(
        SETTINGS_CHAR_UUID,
        BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_READ);
    {
        class CB : public BLECharacteristicCallbacks {
            SpeakerBleModule* _m;
        public:
            CB(SpeakerBleModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override {
                _m->_onSettingsWrite(String(c->getValue().c_str()));
            }
            void onRead(BLECharacteristic* c) override { (void)c; _m->_onSettingsRead(); }
        };
        _settingsChr->setCallbacks(new CB(this));
    }
    _settingsChr->setValue(std::string(_buildSettingsString().c_str()));

    // AB03 — Audio upload (write)
    _audioChr = _service->createCharacteristic(
        AUDIO_CHAR_UUID, BLECharacteristic::PROPERTY_WRITE);
    {
        class CB : public BLECharacteristicCallbacks {
            SpeakerBleModule* _m;
        public:
            CB(SpeakerBleModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override { (void)c; _m->_onAudioWrite(); }
        };
        _audioChr->setCallbacks(new CB(this));
    }

    // AB04 — Status (read + notify)
    _statusChr = _service->createCharacteristic(
        STATUS_CHAR_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
    _statusChr->addDescriptor(new BLE2902());

    // AB05 — Params (read)
    _paramsChr = _service->createCharacteristic(
        PARAMS_CHAR_UUID, BLECharacteristic::PROPERTY_READ);
    _paramsChr->setValue(std::string(_buildParamsJson().c_str()));

    _updateStatusValue();

    _service->start();
    Serial.println("SpeakerBleModule: AB00 service attached");
}

void SpeakerBleModule::onDisconnect() {
    // Playback is intentionally independent of the BLE link. Only an
    // incomplete upload is discarded.
    _lock();
    if (_state.load() == State::Uploading) {
        _freeBuffer();
        _state.store(State::Error);
        strncpy(_error, "upload_aborted", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        strncpy(_lastEvent, "upload_error", sizeof(_lastEvent) - 1);
        _lastEvent[sizeof(_lastEvent) - 1] = '\0';
    }
    _unlock();
    _updateStatusValue();
}

// ── Control / settings callbacks ─────────────────────────────────────────

void SpeakerBleModule::_onControlWrite() {
    String cmd = _controlChr->getValue().c_str();
    cmd.trim();
    Serial.printf("SPK BLE: control \"%s\"\n", cmd.c_str());

    const State state = _state.load();

    if (cmd == "play") {
        if (state == State::Ready) {
            _stopRequested.store(false);
            _enqueue(Command::Play);
        } else if (state == State::Playing) {
            _sendEvent("error", "busy_playing");
        } else if (state == State::Uploading) {
            _sendEvent("error", "busy_uploading");
        } else {
            _sendEvent("error", "no_clip");
        }
    } else if (cmd == "stop") {
        _stopRequested.store(true);
        if (state != State::Playing) {
            _sendEvent("stopped");
        }
    } else if (cmd == "clear") {
        if (state == State::Playing || state == State::Uploading) {
            _sendEvent("error", "busy");
        } else {
            _enqueue(Command::Clear);
        }
    }
}

void SpeakerBleModule::_onSettingsWrite(const String& input) {
    _parseSettingsString(input);
    _saveSettings();
    _speaker.setVolume(_volume);
    _settingsChr->setValue(std::string(_buildSettingsString().c_str()));
}

void SpeakerBleModule::_onSettingsRead() {
    _settingsChr->setValue(std::string(_buildSettingsString().c_str()));
}

void SpeakerBleModule::_onAudioWrite() {
    uint8_t* data = _audioChr->getData();
    const size_t len = _audioChr->getLength();
    if (!data || len == 0) return;

    _lock();

    const State state = _state.load();
    if (state == State::Uploading) {
        _appendUpload(data, len);
    } else if (state == State::Playing) {
        _sendEvent("upload_error", "busy_playing");
    } else {
        _startUpload(data, len);
    }

    _unlock();
}

// ── Upload ───────────────────────────────────────────────────────────────

uint8_t* SpeakerBleModule::_alloc(size_t bytes) {
    uint8_t* buffer = static_cast<uint8_t*>(
        heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!buffer) {
        buffer = static_cast<uint8_t*>(
            heap_caps_malloc(bytes, MALLOC_CAP_8BIT));
    }
    return buffer;
}

bool SpeakerBleModule::_startUpload(const uint8_t* data, size_t len) {
    _freeBuffer();

    if (len < 4) {
        _state.store(State::Error);
        strncpy(_error, "bad_upload", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        _sendEvent("upload_error", _error);
        return false;
    }

    const uint32_t total = _readLe32(data);
    if (total == 0 || total > MAX_WAV_BYTES) {
        _state.store(State::Error);
        strncpy(_error, "too_large", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        _sendEvent("upload_error", _error);
        return false;
    }

    _buffer = _alloc(total);
    if (!_buffer) {
        _state.store(State::Error);
        strncpy(_error, "alloc_failed", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        _sendEvent("upload_error", _error);
        return false;
    }

    _total = total;
    _received = 0;
    _state.store(State::Uploading);
    _error[0] = '\0';
    _sendEvent("upload_started");

    return _appendUpload(data + 4, len - 4);
}

bool SpeakerBleModule::_appendUpload(const uint8_t* data, size_t len) {
    if (_state.load() != State::Uploading || !_buffer) return false;

    if (_received + len > _total) {
        _freeBuffer();
        _state.store(State::Error);
        strncpy(_error, "upload_overflow", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        _sendEvent("upload_error", _error);
        return false;
    }

    if (len > 0) {
        memcpy(_buffer + _received, data, len);
        _received += len;
    }

    if (_received == _total) {
        if (_parseWav()) {
            _state.store(State::Ready);
            _error[0] = '\0';
            _sendEvent("upload_done");
        } else {
            char savedError[sizeof(_error)];
            memcpy(savedError, _error, sizeof(savedError));
            _freeBuffer();
            _state.store(State::Error);
            memcpy(_error, savedError, sizeof(_error));
            _sendEvent("upload_error", _error);
        }
    }

    return true;
}

uint16_t SpeakerBleModule::_readLe16(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

uint32_t SpeakerBleModule::_readLe32(const uint8_t* p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

bool SpeakerBleModule::_parseWav() {
    if (!_buffer || _total < 44 ||
        memcmp(_buffer, "RIFF", 4) != 0 ||
        memcmp(_buffer + 8, "WAVE", 4) != 0) {
        strncpy(_error, "not_wav", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        return false;
    }

    bool haveFmt = false;
    bool haveData = false;
    WavInfo info;

    uint32_t offset = 12;
    while (offset + 8 <= _total) {
        const uint8_t* id = _buffer + offset;
        const uint32_t size = _readLe32(_buffer + offset + 4);
        const uint32_t dataOffset = offset + 8;
        if (dataOffset > _total) break;
        const uint32_t available = _total - dataOffset;

        if (memcmp(id, "fmt ", 4) == 0) {
            if (size < 16 || available < 16) {
                strncpy(_error, "bad_fmt", sizeof(_error) - 1);
                _error[sizeof(_error) - 1] = '\0';
                return false;
            }
            const uint16_t format = _readLe16(_buffer + dataOffset);
            const uint16_t channels = _readLe16(_buffer + dataOffset + 2);
            const uint32_t rate = _readLe32(_buffer + dataOffset + 4);
            const uint16_t bits = _readLe16(_buffer + dataOffset + 14);

            if (format != 1) {
                strncpy(_error, "not_pcm", sizeof(_error) - 1);
                _error[sizeof(_error) - 1] = '\0';
                return false;
            }
            if (channels < 1 || channels > 2) {
                strncpy(_error, "bad_channels", sizeof(_error) - 1);
                _error[sizeof(_error) - 1] = '\0';
                return false;
            }
            if (bits != 16) {
                strncpy(_error, "bad_bits", sizeof(_error) - 1);
                _error[sizeof(_error) - 1] = '\0';
                return false;
            }
            if (rate < 8000 || rate > 48000) {
                strncpy(_error, "bad_rate", sizeof(_error) - 1);
                _error[sizeof(_error) - 1] = '\0';
                return false;
            }

            info.rate = rate;
            info.channels = channels;
            info.bits = bits;
            haveFmt = true;

        } else if (memcmp(id, "data", 4) == 0) {
            info.dataOffset = dataOffset;
            info.dataBytes = (size < available) ? size : available;
            haveData = true;
        }

        const uint64_t next = (uint64_t)offset + 8 + size + (size & 1u);
        if (next > _total) break;
        offset = (uint32_t)next;
    }

    if (!haveFmt || !haveData || info.dataBytes == 0 ||
        info.dataBytes < (uint32_t)info.channels * 2) {
        strncpy(_error, "bad_wav", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        return false;
    }

    info.durationMs = (uint32_t)(
        ((uint64_t)info.dataBytes * 1000ULL) /
        ((uint64_t)info.rate * info.channels * 2ULL));

    _wav = info;
    return true;
}

// ── Playback ─────────────────────────────────────────────────────────────

void SpeakerBleModule::_enqueue(Command cmd) {
    if (!_commandQueue) return;
    if (xQueueSend(_commandQueue, &cmd, 0) != pdTRUE) {
        Serial.println("SPK BLE: command queue full");
        _sendEvent("error", "queue_full");
    }
}

bool SpeakerBleModule::_beginPlayback() {
    _lock();
    if (_state.load() != State::Ready || !_buffer || _wav.dataBytes == 0) {
        _sendEvent("error", "no_clip");
        _unlock();
        return false;
    }

    if (_stopRequested.load()) {
        _sendEvent("stopped");
        _unlock();
        return false;
    }

    _state.store(State::Playing);
    _error[0] = '\0';
    _sendEvent("play_started");
    _unlock();
    return true;
}

void SpeakerBleModule::_playClip() {
    if (_speaker.isInitialized()) _speaker.end();

    if (!_speaker.begin(_wav.rate)) {
        _lock();
        _state.store(State::Error);
        strncpy(_error, "i2s_init_failed", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        _sendEvent("error", _error);
        _unlock();
        return;
    }

    _speaker.setVolume(_volume);

    const size_t bytesPerFrame = (size_t)_wav.channels * 2;
    const size_t totalFrames = _wav.dataBytes / bytesPerFrame;
    int16_t stereo[PLAY_BLOCK_FRAMES * 2];
    int16_t mono[PLAY_BLOCK_FRAMES];
    size_t frame = 0;
    bool failed = false;

    while (frame < totalFrames && !_stopRequested.load()) {
        size_t block = totalFrames - frame;
        if (block > PLAY_BLOCK_FRAMES) block = PLAY_BLOCK_FRAMES;

        const uint8_t* src =
            _buffer + _wav.dataOffset + frame * bytesPerFrame;

        if (_wav.channels == 1) {
            memcpy(mono, src, block * sizeof(int16_t));
        } else {
            memcpy(stereo, src, block * 2 * sizeof(int16_t));
            for (size_t i = 0; i < block; i++) {
                mono[i] = (int16_t)(
                    ((int32_t)stereo[i * 2] + stereo[i * 2 + 1]) / 2);
            }
        }

        if (_speaker.writeMono(mono, block) != block) {
            failed = true;
            break;
        }
        frame += block;
    }

    _speaker.end();

    _lock();
    if (failed) {
        _state.store(State::Error);
        strncpy(_error, "i2s_write_failed", sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
        _sendEvent("error", _error);
    } else if (_stopRequested.load()) {
        _state.store(State::Ready);
        _error[0] = '\0';
        _sendEvent("stopped");
    } else {
        _state.store(State::Ready);
        _error[0] = '\0';
        _sendEvent("play_done");
    }
    _unlock();
}

void SpeakerBleModule::_clearClip() {
    _lock();

    const State state = _state.load();
    if (state == State::Playing || state == State::Uploading) {
        _sendEvent("error", "busy");
        _unlock();
        return;
    }

    _freeBuffer();
    _state.store(State::Empty);
    _error[0] = '\0';
    _sendEvent("cleared");

    _unlock();
}

// ── Helpers / status ─────────────────────────────────────────────────────

void SpeakerBleModule::_freeBuffer() {
    if (_buffer) free(_buffer);
    _buffer = nullptr;
    _total = 0;
    _received = 0;
    _wav = WavInfo{};
}

void SpeakerBleModule::_sendEvent(const char* event, const char* error) {
    strncpy(_lastEvent, event, sizeof(_lastEvent) - 1);
    _lastEvent[sizeof(_lastEvent) - 1] = '\0';

    if (error && error[0]) {
        strncpy(_error, error, sizeof(_error) - 1);
        _error[sizeof(_error) - 1] = '\0';
    } else if (strcmp(event, "error") != 0 &&
               strcmp(event, "upload_error") != 0) {
        _error[0] = '\0';
    }

    _updateStatusValue();
    if (_statusChr) _statusChr->notify();

    Serial.printf("SPK BLE: %s\n", event);
}

void SpeakerBleModule::_updateStatusValue() {
    if (!_statusChr) return;
    char buf[256];
    _buildStatusJson(buf, sizeof(buf));
    _statusChr->setValue(buf);
}

void SpeakerBleModule::_buildStatusJson(char* out, size_t len) const {
    snprintf(out, len,
             "{\"state\":\"%s\",\"event\":\"%s\",\"size\":%lu,"
             "\"received\":%lu,\"rate\":%lu,\"channels\":%u,\"bits\":%u,"
             "\"duration_ms\":%lu,\"volume\":%u,\"error\":\"%s\"}",
             _stateName(_state.load()), _lastEvent,
             (unsigned long)_total, (unsigned long)_received,
             (unsigned long)_wav.rate, _wav.channels, _wav.bits,
             (unsigned long)_wav.durationMs, (unsigned)_volume, _error);
}

const char* SpeakerBleModule::_stateName(State state) {
    switch (state) {
        case State::Empty:     return "empty";
        case State::Uploading: return "uploading";
        case State::Ready:     return "ready";
        case State::Playing:   return "playing";
        case State::Error:     return "error";
        default:               return "error";
    }
}

// ── Settings ─────────────────────────────────────────────────────────────

void SpeakerBleModule::_loadSettings() {
    _store.begin("spk");
    _volume = _store.get<int>("volume", _volume);
    _store.end();
    if (_volume > 100) _volume = 100;
}

void SpeakerBleModule::_saveSettings() {
    _store.begin("spk");
    _store.put<int>("volume", (int)_volume);
    _store.end();
}

String SpeakerBleModule::_buildSettingsString() const {
    return "volume=" + String((unsigned int)_volume);
}

void SpeakerBleModule::_parseSettingsString(const String& input) {
    int start = 0;
    while (start < (int)input.length()) {
        int eq = input.indexOf('=', start);
        if (eq < 0 || eq <= start) break;
        int comma = input.indexOf(',', eq);
        if (comma < 0) comma = input.length();
        String key = input.substring(start, eq);
        String val = input.substring(eq + 1, comma);
        key.trim(); val.trim();

        if (key == "volume") {
            const long volume = val.toInt();
            _volume = (uint8_t)(volume < 0 ? 0 : (volume > 100 ? 100 : volume));
        }

        start = comma + 1;
    }
}

String SpeakerBleModule::_buildParamsJson() const {
    return "{\"volume\":{\"type\":\"int\",\"min\":0,\"max\":100,\"def\":70}}";
}

void SpeakerBleModule::_lock() {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
}

void SpeakerBleModule::_unlock() {
    if (_mutex) xSemaphoreGive(_mutex);
}

// ── FreeRTOS task ────────────────────────────────────────────────────────

void SpeakerBleModule::_taskEntry(void* pv) {
    static_cast<SpeakerBleModule*>(pv)->_runTask();
}

void SpeakerBleModule::_runTask() {
    Command cmd;
    for (;;) {
        if (!_commandQueue) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (xQueueReceive(_commandQueue, &cmd, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        switch (cmd) {
            case Command::Play:
                if (_beginPlayback()) _playClip();
                break;
            case Command::Clear:
                _clearClip();
                break;
        }
    }
}
