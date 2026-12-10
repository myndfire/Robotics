#include "MicrophoneBleModule.h"

#include <esp_heap_caps.h>
#include <math.h>

// ── UUIDs ────────────────────────────────────────────────────────────────

const char* MicrophoneBleModule::SERVICE_UUID =
    "0000aa00-0000-1000-8000-00805f9b34fb";
const char* MicrophoneBleModule::CONTROL_CHAR_UUID =
    "0000aa01-0000-1000-8000-00805f9b34fb";
const char* MicrophoneBleModule::SETTINGS_CHAR_UUID =
    "0000aa02-0000-1000-8000-00805f9b34fb";
const char* MicrophoneBleModule::AUDIO_CHAR_UUID =
    "0000aa03-0000-1000-8000-00805f9b34fb";
const char* MicrophoneBleModule::INFO_CHAR_UUID =
    "0000aa04-0000-1000-8000-00805f9b34fb";
const char* MicrophoneBleModule::PARAMS_CHAR_UUID =
    "0000aa05-0000-1000-8000-00805f9b34fb";

namespace {

void put16(uint8_t* dst, uint16_t value) {
    dst[0] = static_cast<uint8_t>(value & 0xff);
    dst[1] = static_cast<uint8_t>((value >> 8) & 0xff);
}

void put32(uint8_t* dst, uint32_t value) {
    dst[0] = static_cast<uint8_t>(value & 0xff);
    dst[1] = static_cast<uint8_t>((value >> 8) & 0xff);
    dst[2] = static_cast<uint8_t>((value >> 16) & 0xff);
    dst[3] = static_cast<uint8_t>((value >> 24) & 0xff);
}

uint8_t* allocAudioBuffer(size_t bytes) {
    uint8_t* buffer = static_cast<uint8_t*>(
        heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!buffer) {
        buffer = static_cast<uint8_t*>(
            heap_caps_malloc(bytes, MALLOC_CAP_8BIT));
    }
    return buffer;
}

}  // namespace

// ── Constructor / begin ──────────────────────────────────────────────────

MicrophoneBleModule::MicrophoneBleModule() {}

void MicrophoneBleModule::begin() {
    _loadSettings();

    if (!_mic.begin(_sampleRate)) {
        Serial.println("MIC BLE: microphone init FAILED — check wiring");
    }

    _commandQueue = xQueueCreate(COMMAND_QUEUE_DEPTH, sizeof(uint32_t));
    if (!_commandQueue) {
        Serial.println("MIC BLE: command queue creation failed");
        return;
    }

    xTaskCreatePinnedToCore(_taskEntry, "mic_task", TASK_STACK,
                            this, TASK_PRIO, &_taskHandle, 1);

    Serial.println("MicrophoneBleModule: task started");
}

// ── BLE attach ───────────────────────────────────────────────────────────

void MicrophoneBleModule::attach(BLEServer* server) {
    _service = server->createService(SERVICE_UUID);

    // AA01 — Control (write)
    _controlChr = _service->createCharacteristic(
        CONTROL_CHAR_UUID, BLECharacteristic::PROPERTY_WRITE);
    {
        class CB : public BLECharacteristicCallbacks {
            MicrophoneBleModule* _m;
        public:
            CB(MicrophoneBleModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override { (void)c; _m->_onControlWrite(); }
        };
        _controlChr->setCallbacks(new CB(this));
    }

    // AA02 — Settings (write + read)
    _settingsChr = _service->createCharacteristic(
        SETTINGS_CHAR_UUID,
        BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_READ);
    {
        class CB : public BLECharacteristicCallbacks {
            MicrophoneBleModule* _m;
        public:
            CB(MicrophoneBleModule* m) : _m(m) {}
            void onWrite(BLECharacteristic* c) override {
                _m->_onSettingsWrite(String(c->getValue().c_str()));
            }
            void onRead(BLECharacteristic* c) override { (void)c; _m->_onSettingsRead(); }
        };
        _settingsChr->setCallbacks(new CB(this));
    }
    _settingsChr->setValue(std::string(_buildSettingsString().c_str()));

    // AA03 — Audio (notify) + CCCD descriptor
    _audioChr = _service->createCharacteristic(
        AUDIO_CHAR_UUID, BLECharacteristic::PROPERTY_NOTIFY);
    _audioChr->addDescriptor(new BLE2902());

    // AA04 — Info (read)
    _infoChr = _service->createCharacteristic(
        INFO_CHAR_UUID, BLECharacteristic::PROPERTY_READ);
    _infoChr->setValue("{\"size\":0}");

    // AA05 — Params (read)
    _paramsChr = _service->createCharacteristic(
        PARAMS_CHAR_UUID, BLECharacteristic::PROPERTY_READ);
    _paramsChr->setValue(std::string(_buildParamsJson().c_str()));

    _service->start();
    Serial.println("MicrophoneBleModule: AA00 service attached");
}

void MicrophoneBleModule::onMtuChanged(uint16_t mtu) {
    _negotiatedMtu = mtu;
    _applyChunkConfig();
    Serial.printf("MIC BLE: negotiated MTU=%u chunk_size=%u delay_ms=%u\n",
                  mtu, _chunkSize, _chunkDelayMs);
}

void MicrophoneBleModule::onDisconnect() {
    _stopRequested.store(true);
    if (_commandQueue) xQueueReset(_commandQueue);
}

// ── Settings ─────────────────────────────────────────────────────────────

void MicrophoneBleModule::_loadSettings() {
    _store.begin("mic");
    _sampleRate = _store.get<int>("sample_rate", _sampleRate);
    _durationMs = _store.get<int>("duration_ms", _durationMs);
    _gain = _store.get<int>("gain", _gain);
    _autoGain = _store.get<int>("gain_auto", _autoGain);
    if (_autoGain > 1) _autoGain = 1;
    _chunkSizeOverride = _store.get<int>("chunk_size", _chunkSizeOverride);
    _chunkDelayMs = _store.get<int>("chunk_delay_ms", _chunkDelayMs);
    _store.end();

    if (_sampleRate < 8000) _sampleRate = 8000;
    if (_sampleRate > 48000) _sampleRate = 48000;
    if (_durationMs < MIN_DURATION_MS) _durationMs = MIN_DURATION_MS;
    if (_durationMs > MAX_DURATION_MS) _durationMs = MAX_DURATION_MS;
    if (_gain > 800) _gain = 800;
    if (_chunkSizeOverride != 0) {
        if (_chunkSizeOverride < 20) _chunkSizeOverride = 20;
        if (_chunkSizeOverride > 510) _chunkSizeOverride = 510;
    }
    if (_chunkDelayMs > 1000) _chunkDelayMs = 1000;

    _applyChunkConfig();
}

void MicrophoneBleModule::_saveSettings() {
    _store.begin("mic");
    _store.put<int>("sample_rate", (int)_sampleRate);
    _store.put<int>("duration_ms", (int)_durationMs);
    _store.put<int>("gain", (int)_gain);
    _store.put<int>("gain_auto", (int)_autoGain);
    _store.put<int>("chunk_size", (int)_chunkSizeOverride);
    _store.put<int>("chunk_delay_ms", (int)_chunkDelayMs);
    _store.end();
    _applyChunkConfig();
}

void MicrophoneBleModule::_applyChunkConfig() {
    if (_chunkSizeOverride > 0) {
        _chunkSize = _chunkSizeOverride;
        if (_chunkSize < 20) _chunkSize = 20;
        if (_chunkSize > 510) _chunkSize = 510;
        return;
    }

    uint16_t mtu = _negotiatedMtu ? _negotiatedMtu : MTU_MIN;
    if (mtu < MTU_MIN) mtu = MTU_MIN;
    const uint16_t maxPayload = mtu - 3;
    _chunkSize = (maxPayload > 4) ? (maxPayload - 4) : 1;
    if (_chunkSize > 510) _chunkSize = 510;
}

void MicrophoneBleModule::_applySampleRate() {
    if (_mic.isInitialized() && !_mic.setSampleRate(_sampleRate)) {
        Serial.println("MIC BLE: sample rate update failed");
    }
}

void MicrophoneBleModule::_onControlWrite() {
    String cmd = _controlChr->getValue().c_str();
    cmd.trim();
    Serial.printf("MIC BLE: control \"%s\"\n", cmd.c_str());

    if (cmd == "record") {
        _enqueueRecord(_durationMs);
    } else if (cmd.startsWith("record:")) {
        const long ms = cmd.substring(7).toInt();
        if (ms > 0) {
            _enqueueRecord((uint32_t)ms);
        } else {
            Serial.println("MIC BLE: invalid record duration");
        }
    } else if (cmd == "stop") {
        _stopRequested.store(true);
    }
}

void MicrophoneBleModule::_enqueueRecord(uint32_t durationMs) {
    if (!_commandQueue) return;
    if (_recording.load() || uxQueueMessagesWaiting(_commandQueue) > 0) {
        Serial.println("MIC BLE: already recording");
        return;
    }

    if (durationMs < MIN_DURATION_MS) durationMs = MIN_DURATION_MS;
    if (durationMs > MAX_DURATION_MS) durationMs = MAX_DURATION_MS;

    _stopRequested.store(false);
    if (xQueueSend(_commandQueue, &durationMs, 0) != pdTRUE) {
        Serial.println("MIC BLE: command queue full");
    }
}

void MicrophoneBleModule::_onSettingsWrite(const String& input) {
    if (_recording.load()) {
        Serial.println("MIC BLE: settings locked while recording");
        return;
    }

    const uint32_t oldRate = _sampleRate;
    _parseSettingsString(input);
    _saveSettings();

    if (_sampleRate != oldRate) {
        if (!_mic.setSampleRate(_sampleRate)) {
            _sampleRate = oldRate;
            _saveSettings();
        }
    }

    _settingsChr->setValue(std::string(_buildSettingsString().c_str()));
}

void MicrophoneBleModule::_onSettingsRead() {
    _settingsChr->setValue(std::string(_buildSettingsString().c_str()));
}

String MicrophoneBleModule::_buildSettingsString() const {
    String s;
    s += "sample_rate=" + String((unsigned long)_sampleRate) + ",";
    s += "duration_ms=" + String((unsigned long)_durationMs) + ",";
    s += "gain=" + String((unsigned int)_gain) + ",";
    s += "gain_auto=" + String((unsigned int)_autoGain) + ",";
    s += "chunk_size=" + String((unsigned int)_chunkSizeOverride) + ",";
    s += "chunk_delay_ms=" + String((unsigned int)_chunkDelayMs);
    return s;
}

void MicrophoneBleModule::_parseSettingsString(const String& input) {
    int start = 0;
    while (start < (int)input.length()) {
        int eq = input.indexOf('=', start);
        if (eq < 0 || eq <= start) break;
        int comma = input.indexOf(',', eq);
        if (comma < 0) comma = input.length();
        String key = input.substring(start, eq);
        String val = input.substring(eq + 1, comma);
        key.trim(); val.trim();

        if (key == "sample_rate") {
            const long rate = val.toInt();
            if (rate >= 8000 && rate <= 48000) _sampleRate = (uint32_t)rate;
        } else if (key == "duration_ms") {
            _durationMs = (uint32_t)val.toInt();
            if (_durationMs < MIN_DURATION_MS) _durationMs = MIN_DURATION_MS;
            if (_durationMs > MAX_DURATION_MS) _durationMs = MAX_DURATION_MS;
        } else if (key == "gain") {
            const long gain = val.toInt();
            _gain = (uint16_t)(gain < 0 ? 0 : (gain > 800 ? 800 : gain));
        } else if (key == "gain_auto") {
            const long ga = val.toInt();
            _autoGain = (uint16_t)(ga < 0 ? 0 : (ga > 1 ? 1 : ga));
        } else if (key == "chunk_size") {
            _chunkSizeOverride = (uint16_t)val.toInt();
            if (_chunkSizeOverride < 20 && _chunkSizeOverride != 0) _chunkSizeOverride = 20;
            if (_chunkSizeOverride > 510) _chunkSizeOverride = 510;
        } else if (key == "chunk_delay_ms") {
            const long delay = val.toInt();
            _chunkDelayMs = (uint16_t)(delay < 0 ? 0 : (delay > 1000 ? 1000 : delay));
        }

        start = comma + 1;
    }
}

String MicrophoneBleModule::_buildParamsJson() const {
    return "{\"sample_rate\":{\"type\":\"int\",\"min\":8000,\"max\":48000,\"def\":16000},"
           "\"duration_ms\":{\"type\":\"int\",\"min\":100,\"max\":30000,\"def\":3000},"
           "\"gain\":{\"type\":\"int\",\"min\":0,\"max\":800,\"def\":400},"
           "\"gain_auto\":{\"type\":\"int\",\"min\":0,\"max\":1,\"def\":1},"
           "\"chunk_size\":{\"type\":\"int\",\"min\":0,\"max\":510,\"def\":0,\"hint\":\"0=auto from MTU\"},"
           "\"chunk_delay_ms\":{\"type\":\"int\",\"min\":0,\"max\":1000,\"def\":8}}";
}

// ── Recording ────────────────────────────────────────────────────────────

void MicrophoneBleModule::_recordAndSend(uint32_t durationMs) {
    if (!_mic.isInitialized()) {
        _setErrorInfo("mic_not_initialized");
        return;
    }

    if (durationMs < MIN_DURATION_MS) durationMs = MIN_DURATION_MS;
    if (durationMs > MAX_DURATION_MS) durationMs = MAX_DURATION_MS;

    const uint64_t sampleCount64 =
        (uint64_t)_sampleRate * (uint64_t)durationMs / 1000ULL;
    size_t maxSamples = (size_t)sampleCount64;
    if (maxSamples == 0) maxSamples = 1;

    const size_t pcmBytes = maxSamples * sizeof(int16_t);
    const size_t capacity = WAV_HEADER_SIZE + pcmBytes;

    uint8_t* buffer = allocAudioBuffer(capacity);
    if (!buffer) {
        Serial.printf("MIC BLE: allocation failed (%u bytes)\n",
                      (unsigned)capacity);
        _setErrorInfo("alloc_failed");
        return;
    }

    int16_t* pcm = reinterpret_cast<int16_t*>(buffer + WAV_HEADER_SIZE);
    size_t recorded = 0;
    int32_t peak = 0;
    int64_t sumSquares = 0;
    int16_t block[RECORD_BLOCK_SAMPLES];
    // Auto gain records at unity and normalizes once after capture, so a loud
    // room cannot clip the samples before the factor is known.
    const uint16_t captureGain = _autoGain ? 100 : _gain;

    Serial.printf("MIC BLE: recording %lu ms at %lu Hz\n",
                  (unsigned long)durationMs, (unsigned long)_sampleRate);

    _mic.flush();

    while (recorded < maxSamples && !_stopRequested.load()) {
        size_t want = maxSamples - recorded;
        if (want > RECORD_BLOCK_SAMPLES) want = RECORD_BLOCK_SAMPLES;

        const size_t got = _mic.read(block, want, 500);
        if (got == 0) {
            Serial.println("MIC BLE: no samples received");
            break;
        }

        for (size_t i = 0; i < got; i++) {
            int32_t value = (int32_t)block[i] * captureGain / 100;
            if (value > 32767) value = 32767;
            if (value < -32768) value = -32768;

            const int16_t sample = (int16_t)value;
            pcm[recorded + i] = sample;

            const int32_t magnitude = sample < 0 ? -sample : sample;
            if (magnitude > peak) peak = magnitude;
            sumSquares += (int64_t)sample * sample;
        }

        recorded += got;
        if (got < want) break;
    }

    if (recorded == 0) {
        Serial.println("MIC BLE: recording produced no samples");
        _setErrorInfo("no_samples");
        free(buffer);
        return;
    }

    // One factor for the whole clip keeps the level consistent and avoids the
    // pumping an adaptive AGC would add. Quiet room noise is left alone.
    const int32_t rawPeak = peak;
    uint16_t appliedGain = DEFAULT_APPLIED_GAIN;
    if (_autoGain && peak > 0 && peak >= (int32_t)MIN_AUTO_PEAK) {
        int32_t factor = (int32_t)TARGET_PEAK * 100 / peak;
        if (factor < (int32_t)MIN_AUTO_GAIN) factor = MIN_AUTO_GAIN;
        if (factor > (int32_t)MAX_AUTO_GAIN) factor = MAX_AUTO_GAIN;

        if (factor != 100) {
            int32_t scaledPeak = 0;
            int64_t scaledSumSquares = 0;
            for (size_t i = 0; i < recorded; i++) {
                int32_t value = (int32_t)pcm[i] * factor / 100;
                if (value > 32767) value = 32767;
                if (value < -32768) value = -32768;

                const int16_t sample = (int16_t)value;
                pcm[i] = sample;

                const int32_t magnitude = sample < 0 ? -sample : sample;
                if (magnitude > scaledPeak) scaledPeak = magnitude;
                scaledSumSquares += (int64_t)sample * sample;
            }
            peak = scaledPeak;
            sumSquares = scaledSumSquares;
            appliedGain = (uint16_t)factor;
        }
    }
    _appliedGain = appliedGain;
    Serial.printf("MIC BLE: auto_gain=%u raw_peak=%ld final_peak=%ld\n",
                  (unsigned)appliedGain, (long)rawPeak, (long)peak);

    const uint32_t dataBytes = (uint32_t)(recorded * sizeof(int16_t));
    _writeWavHeader(buffer, dataBytes);
    const size_t total = WAV_HEADER_SIZE + dataBytes;

    _updateInfo(total, recorded, peak, sumSquares);
    _sendWav(buffer, total);
    free(buffer);
}

void MicrophoneBleModule::_sendWav(const uint8_t* data, size_t total) {
    if (!_audioChr || !data || total == 0) return;

    uint32_t chunkSize = _chunkSize;
    if (chunkSize == 0) chunkSize = CHUNK_SIZE_DEF;
    if (chunkSize > 510) chunkSize = 510;
    if (chunkSize < 1) chunkSize = 1;

    uint8_t chunk[521];
    const uint32_t header = (uint32_t)total;
    memcpy(chunk, &header, 4);

    size_t offset = 0;
    size_t dataLen = (total < chunkSize) ? total : chunkSize;
    memcpy(chunk + 4, data, dataLen);
    _audioChr->setValue(chunk, dataLen + 4);
    _audioChr->notify();
    offset += dataLen;
    vTaskDelay(pdMS_TO_TICKS(_chunkDelayMs));

    while (offset < total) {
        dataLen = total - offset;
        if (dataLen > chunkSize) dataLen = chunkSize;
        _audioChr->setValue(const_cast<uint8_t*>(data + offset), dataLen);
        _audioChr->notify();
        offset += dataLen;
        vTaskDelay(pdMS_TO_TICKS(_chunkDelayMs));
    }

    Serial.printf("MIC BLE: sent %lu bytes\n", (unsigned long)total);
}

void MicrophoneBleModule::_writeWavHeader(uint8_t* header,
                                          uint32_t dataBytes) const {
    memcpy(header, "RIFF", 4);
    put32(header + 4, 36 + dataBytes);
    memcpy(header + 8, "WAVE", 4);
    memcpy(header + 12, "fmt ", 4);
    put32(header + 16, 16);
    put16(header + 20, 1);                 // PCM
    put16(header + 22, 1);                 // mono
    put32(header + 24, _sampleRate);
    put32(header + 28, _sampleRate * 2);   // byte rate
    put16(header + 32, 2);                 // block align
    put16(header + 34, 16);                // bits per sample
    memcpy(header + 36, "data", 4);
    put32(header + 40, dataBytes);
}

void MicrophoneBleModule::_updateInfo(size_t size, size_t samples,
                                      int32_t peak, int64_t sumSquares) {
    if (!_infoChr) return;

    const double rms = samples
        ? sqrt((double)sumSquares / (double)samples)
        : 0.0;
    const double dbfs = rms > 0.0 ? 20.0 * log10(rms / 32768.0) : -120.0;
    const uint32_t durationMs = _sampleRate
        ? (uint32_t)((uint64_t)samples * 1000ULL / _sampleRate)
        : 0;

    char infoBuf[192];
    snprintf(infoBuf, sizeof(infoBuf),
             "{\"size\":%lu,\"rate\":%lu,\"duration_ms\":%lu,"
             "\"peak\":%ld,\"rms\":%.1f,\"dbfs\":%.1f,\"auto_gain\":%u}",
             (unsigned long)size, (unsigned long)_sampleRate,
             (unsigned long)durationMs, (long)peak, rms, dbfs,
             (unsigned)_appliedGain);
    _infoChr->setValue(infoBuf);
}

void MicrophoneBleModule::_setErrorInfo(const char* error) {
    if (!_infoChr) return;
    char infoBuf[96];
    snprintf(infoBuf, sizeof(infoBuf),
             "{\"size\":0,\"error\":\"%s\"}", error);
    _infoChr->setValue(infoBuf);
}

// ── FreeRTOS task ────────────────────────────────────────────────────────

void MicrophoneBleModule::_taskEntry(void* pv) {
    static_cast<MicrophoneBleModule*>(pv)->_runTask();
}

void MicrophoneBleModule::_runTask() {
    uint32_t durationMs = 0;

    for (;;) {
        if (_commandQueue &&
            xQueueReceive(_commandQueue, &durationMs, portMAX_DELAY) == pdTRUE) {
            _recording.store(true);
            _recordAndSend(durationMs);
            _recording.store(false);
        }
    }
}
