/*
 * MicrophoneController.cpp — INMP441 I2S microphone driver
 *
 * Uses the ESP-IDF legacy I2S driver bundled with Arduino-ESP32 2.x.
 * The receiver runs in master mode with Philips-standard framing.
 *
 * The INMP441 outputs 24-bit two's-complement samples in 32-bit slots,
 * left-justified with the low 8 bits zero.  read() therefore drops the
 * lower 16 bits of each raw word, yielding signed 16-bit PCM.
 */

#include "MicrophoneController.h"

MicrophoneController::MicrophoneController(uint8_t bclkPin,
                                           uint8_t wsPin,
                                           uint8_t dataPin,
                                           i2s_port_t port,
                                           Channel channel)
    : _bclkPin(bclkPin)
    , _wsPin(wsPin)
    , _dataPin(dataPin)
    , _port(port)
    , _channel(channel)
    , _sampleRate(DEFAULT_SAMPLE_RATE)
    , _initialized(false)
    , _hpAlpha(1.0f)
    , _hpPrevInput(0.0f)
    , _hpPrevOutput(0.0f)
{
    memset(_raw, 0, sizeof(_raw));
}

bool MicrophoneController::begin(uint32_t sampleRate) {
    if (_initialized) return true;
    if (sampleRate == 0) {
        Serial.println("MicrophoneController: invalid sample rate");
        return false;
    }

    i2s_config_t config = {};
    config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX);
    config.sample_rate = sampleRate;
    config.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
    config.channel_format = (_channel == LEFT)
                                ? I2S_CHANNEL_FMT_ONLY_LEFT
                                : I2S_CHANNEL_FMT_ONLY_RIGHT;
    config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    config.dma_buf_count = DMA_BUFFER_COUNT;
    config.dma_buf_len = DMA_BUFFER_LEN;
    config.use_apll = false;
    config.tx_desc_auto_clear = false;
    config.fixed_mclk = 0;

    esp_err_t err = i2s_driver_install(_port, &config, 0, nullptr);
    if (err != ESP_OK) {
        Serial.printf("MicrophoneController: i2s_driver_install failed: 0x%x\n", err);
        return false;
    }

    i2s_pin_config_t pins = {};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = _bclkPin;
    pins.ws_io_num = _wsPin;
    pins.data_out_num = I2S_PIN_NO_CHANGE;
    pins.data_in_num = _dataPin;

    err = i2s_set_pin(_port, &pins);
    if (err != ESP_OK) {
        Serial.printf("MicrophoneController: i2s_set_pin failed: 0x%x\n", err);
        i2s_driver_uninstall(_port);
        return false;
    }

    i2s_zero_dma_buffer(_port);

    const float dt = 1.0f / sampleRate;
    const float rc = 1.0f / (2.0f * 3.14159265f * HIGH_PASS_HZ);
    _hpAlpha = rc / (rc + dt);
    _hpPrevInput = 0.0f;
    _hpPrevOutput = 0.0f;

    _sampleRate = sampleRate;
    _initialized = true;
    Serial.printf("MicrophoneController: I2S%d %lu Hz, BCLK=%u WS=%u DIN=%u (%s)\n",
                  (int)_port, (unsigned long)_sampleRate,
                  _bclkPin, _wsPin, _dataPin,
                  _channel == LEFT ? "left" : "right");
    return true;
}

bool MicrophoneController::setSampleRate(uint32_t sampleRate) {
    if (sampleRate == 0) {
        Serial.println("MicrophoneController: invalid sample rate");
        return false;
    }
    if (!_initialized) {
        _sampleRate = sampleRate;
        return true;
    }
    if (sampleRate == _sampleRate) return true;

    const uint32_t oldRate = _sampleRate;
    end();
    if (!begin(sampleRate)) {
        _sampleRate = oldRate;
        begin(oldRate);
        return false;
    }
    return true;
}

void MicrophoneController::end() {
    if (!_initialized) return;
    i2s_driver_uninstall(_port);
    _initialized = false;
}

size_t MicrophoneController::read(int16_t* out, size_t samples,
                                  uint32_t timeoutMs) {
    if (!_initialized || out == nullptr || samples == 0) return 0;

    const uint32_t started = millis();
    size_t total = 0;

    while (total < samples) {
        const size_t want = min(samples - total, READ_CHUNK_FRAMES);

        TickType_t wait = 0;
        if (timeoutMs > 0) {
            const uint32_t elapsed = millis() - started;
            if (elapsed >= timeoutMs) break;
            wait = pdMS_TO_TICKS(timeoutMs - elapsed);
            if (wait == 0) wait = 1;
        }

        size_t bytesRead = 0;
        const esp_err_t err = i2s_read(_port, _raw,
                                       want * sizeof(int32_t),
                                       &bytesRead, wait);
        if (err != ESP_OK) {
            Serial.printf("MicrophoneController: i2s_read failed: 0x%x\n", err);
            break;
        }

        const size_t frames = bytesRead / sizeof(int32_t);
        for (size_t i = 0; i < frames; i++) {
            const float input = static_cast<float>(_raw[i] >> 16);
            float output = _hpAlpha * (_hpPrevOutput + input - _hpPrevInput);
            _hpPrevInput = input;
            _hpPrevOutput = output;

            int32_t value = static_cast<int32_t>(output);
            if (value > 32767) value = 32767;
            if (value < -32768) value = -32768;
            out[total + i] = static_cast<int16_t>(value);
        }
        total += frames;

        if (frames == 0) break;
    }

    return total;
}

void MicrophoneController::flush() {
    if (!_initialized) return;
    i2s_zero_dma_buffer(_port);
    _hpPrevInput = 0.0f;
    _hpPrevOutput = 0.0f;
}
