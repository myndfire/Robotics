#pragma once

#include <Arduino.h>
#include <atomic>
#include <BLE2902.h>
#include <BLECharacteristic.h>
#include <BLEServer.h>
#include <SpeakerController.h>
#include <StorageController.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

/*
 * SpeakerBleModule — BLE speaker service (AB00).
 *
 * Host uploads a WAV clip over AB03, then sends "play" over AB01.
 * The firmware stores the clip in PSRAM, parses it, and plays it through
 * SpeakerController. AB04 is readable and notifies state changes so the
 * host can wait asynchronously for upload/playback completion or errors.
 *
 * BLE Service 0000AB00:
 *   AB01 Write      — play, stop, clear
 *   AB02 Write+Read — volume=0..100 (persisted in NVS "spk")
 *   AB03 Write      — chunked WAV upload (first write has 4-byte LE total size)
 *   AB04 Read+Notify— status/event JSON
 *   AB05 Read       — settings schema JSON
 *
 * Playback continues if the BLE client disconnects. An incomplete upload is
 * discarded on disconnect.
 */

class SpeakerBleModule {
public:
    SpeakerBleModule();

    /* Load settings, create the playback task. Does NOT initialize I2S. */
    void begin();

    /* Register AB00 service + characteristics on the shared server. */
    void attach(BLEServer* server);

    /* Called after the peer disconnects. Playback is not stopped. */
    void onDisconnect();

private:
    static const char* SERVICE_UUID;
    static const char* CONTROL_CHAR_UUID;
    static const char* SETTINGS_CHAR_UUID;
    static const char* AUDIO_CHAR_UUID;
    static const char* STATUS_CHAR_UUID;
    static const char* PARAMS_CHAR_UUID;

    static const uint16_t TASK_STACK = 8192;
    static const uint8_t  TASK_PRIO = 2;
    static const uint8_t  COMMAND_QUEUE_DEPTH = 4;
    static const size_t   MAX_WAV_BYTES = 2000000;
    static const size_t   PLAY_BLOCK_FRAMES = 256;
    static const uint16_t DEFAULT_VOLUME = 70;

    enum class State : uint8_t {
        Empty,
        Uploading,
        Ready,
        Playing,
        Error,
    };

    enum class Command : uint8_t {
        Play,
        Clear,
    };

    struct WavInfo {
        uint32_t rate{0};
        uint16_t channels{0};
        uint16_t bits{0};
        uint32_t dataOffset{0};
        uint32_t dataBytes{0};
        uint32_t durationMs{0};
    };

    void _loadSettings();
    void _saveSettings();

    void _onControlWrite();
    void _onSettingsWrite(const String& input);
    void _onSettingsRead();
    void _onAudioWrite();

    bool _startUpload(const uint8_t* data, size_t len);
    bool _appendUpload(const uint8_t* data, size_t len);
    bool _parseWav();

    void _enqueue(Command cmd);
    bool _beginPlayback();
    void _playClip();
    void _clearClip();

    void _freeBuffer();
    uint8_t* _alloc(size_t bytes);
    static uint16_t _readLe16(const uint8_t* p);
    static uint32_t _readLe32(const uint8_t* p);

    void _sendEvent(const char* event, const char* error = nullptr);
    void _updateStatusValue();
    void _buildStatusJson(char* out, size_t len) const;
    static const char* _stateName(State state);

    String _buildSettingsString() const;
    void   _parseSettingsString(const String& input);
    String _buildParamsJson() const;

    static void _taskEntry(void* pv);
    void _runTask();

    void _lock();
    void _unlock();

    SpeakerController _speaker;
    StorageController _store;

    QueueHandle_t     _commandQueue{nullptr};
    TaskHandle_t      _taskHandle{nullptr};
    SemaphoreHandle_t _mutex{nullptr};

    std::atomic<State> _state{State::Empty};
    std::atomic<bool>  _stopRequested{false};

    uint8_t* _buffer{nullptr};
    size_t   _total{0};
    size_t   _received{0};
    WavInfo  _wav{};

    volatile uint8_t _volume{DEFAULT_VOLUME};
    char _error[24]{0};
    char _lastEvent[20]{0};

    BLEService*        _service{nullptr};
    BLECharacteristic* _controlChr{nullptr};
    BLECharacteristic* _settingsChr{nullptr};
    BLECharacteristic* _audioChr{nullptr};
    BLECharacteristic* _statusChr{nullptr};
    BLECharacteristic* _paramsChr{nullptr};
};
