#pragma once

#include <Arduino.h>
#include <atomic>
#include <BLE2902.h>
#include <BLECharacteristic.h>
#include <BLEServer.h>
#include <MicrophoneController.h>
#include <StorageController.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

/*
 * MicrophoneBleModule — BLE microphone service (AA00).
 *
 * Records fixed-duration mono WAV clips on demand and delivers them to
 * the host using the same chunked-notification pattern as the camera.
 *
 * BLE Service 0000AA00:
 *   AA01 Write      — record, record:<ms>, stop
 *   AA02 Write+Read — settings string
 *   AA03 Notify     — chunked WAV (4-byte LE total size on first chunk)
 *   AA04 Read       — recording info JSON
 *   AA05 Read       — settings params schema
 *
 * Settings are persisted to NVS namespace "mic":
 *   sample_rate, duration_ms, gain, gain_auto, chunk_size, chunk_delay_ms
 *
 * The worker task records into a PSRAM buffer, builds a 44-byte WAV
 * header, updates AA04, then sends the clip over AA03.
 */

class MicrophoneBleModule {
public:
    MicrophoneBleModule();

    /* Load settings, start the microphone, create the worker task. */
    void begin();

    /* Register AA00 service + characteristics on the shared server. */
    void attach(BLEServer* server);

    /* Called when the peer negotiates a new ATT MTU. */
    void onMtuChanged(uint16_t mtu);

    /* Called after the peer disconnects. */
    void onDisconnect();

private:
    static const char* SERVICE_UUID;
    static const char* CONTROL_CHAR_UUID;
    static const char* SETTINGS_CHAR_UUID;
    static const char* AUDIO_CHAR_UUID;
    static const char* INFO_CHAR_UUID;
    static const char* PARAMS_CHAR_UUID;

    static const uint16_t TASK_STACK = 8192;
    static const uint8_t  TASK_PRIO = 2;
    static const uint8_t  COMMAND_QUEUE_DEPTH = 4;
    static const size_t   RECORD_BLOCK_SAMPLES = 320;
    static const size_t   WAV_HEADER_SIZE = 44;
    static const uint32_t MIN_DURATION_MS = 100;
    static const uint32_t MAX_DURATION_MS = 30000;
    static const uint32_t DEFAULT_SAMPLE_RATE = 16000;
    static const uint32_t DEFAULT_DURATION_MS = 3000;
    static const uint16_t DEFAULT_GAIN = 400;
    static const uint16_t TARGET_PEAK = 22937; // -3 dBFS
    static const uint16_t MAX_AUTO_GAIN = 3160; // +30 dB
    static const uint16_t MIN_AUTO_GAIN = 25;   // -12 dB trim
    static const uint16_t MIN_AUTO_PEAK = 16;   // noise guard
    static const uint16_t DEFAULT_AUTO_GAIN = 1; // auto on
    static const uint16_t DEFAULT_APPLIED_GAIN = 100;
    static const uint16_t CHUNK_SIZE_DEF = 240;
    static const uint16_t MTU_MIN = 23;

    void _loadSettings();
    void _saveSettings();
    void _applyChunkConfig();
    void _applySampleRate();

    void _onControlWrite();
    void _onSettingsWrite(const String& input);
    void _onSettingsRead();

    void _enqueueRecord(uint32_t durationMs);
    void _recordAndSend(uint32_t durationMs);
    void _sendWav(const uint8_t* data, size_t total);
    void _updateInfo(size_t size, size_t samples, int32_t peak, int64_t sumSquares);
    void _setErrorInfo(const char* error);
    void _writeWavHeader(uint8_t* header, uint32_t dataBytes) const;

    String _buildSettingsString() const;
    void   _parseSettingsString(const String& input);
    String _buildParamsJson() const;

    static void _taskEntry(void* pv);
    void _runTask();

    MicrophoneController _mic;
    StorageController    _store;

    QueueHandle_t        _commandQueue{nullptr};
    TaskHandle_t         _taskHandle{nullptr};
    std::atomic<bool>    _recording{false};
    std::atomic<bool>    _stopRequested{false};

    BLEService*          _service{nullptr};
    BLECharacteristic*   _controlChr{nullptr};
    BLECharacteristic*   _settingsChr{nullptr};
    BLECharacteristic*   _audioChr{nullptr};
    BLECharacteristic*   _infoChr{nullptr};
    BLECharacteristic*   _paramsChr{nullptr};

    uint32_t _sampleRate{DEFAULT_SAMPLE_RATE};
    uint32_t _durationMs{DEFAULT_DURATION_MS};
    uint16_t _gain{DEFAULT_GAIN};
    uint16_t _chunkSize{CHUNK_SIZE_DEF};
    uint16_t _chunkSizeOverride{0};
    uint16_t _chunkDelayMs{8};
    uint16_t _autoGain{DEFAULT_AUTO_GAIN};
    uint16_t _appliedGain{DEFAULT_APPLIED_GAIN};
    uint16_t _negotiatedMtu{0};
};
