/*
 * SpeakerController.cpp — MAX98357A I2S amplifier driver
 *
 * Uses the ESP-IDF legacy I2S driver bundled with Arduino-ESP32 2.x.
 * The transmitter runs in master mode with 16-bit stereo Philips framing.
 * Mono samples are duplicated to both slots; the MAX98357A selects the
 * left channel when SD is tied high.
 */

#include "SpeakerController.h"

#include <math.h>
#include <string.h>

SpeakerController::SpeakerController(uint8_t bclkPin,
                                     uint8_t lrcPin,
                                     uint8_t dataPin,
                                     i2s_port_t port)
    : _bclkPin(bclkPin)
    , _lrcPin(lrcPin)
    , _dataPin(dataPin)
    , _port(port)
    , _sampleRate(DEFAULT_SAMPLE_RATE)
    , _initialized(false)
    , _volume(DEFAULT_VOLUME)
{
    memset(_stereo, 0, sizeof(_stereo));
}

bool SpeakerController::begin(uint32_t sampleRate) {
    if (_initialized) return true;
    if (sampleRate == 0) {
        Serial.println("SpeakerController: invalid sample rate");
        return false;
    }

    i2s_config_t config = {};
    config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX);
    config.sample_rate = sampleRate;
    config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    config.dma_buf_count = DMA_BUFFER_COUNT;
    config.dma_buf_len = DMA_BUFFER_LEN;
    config.use_apll = false;
    config.tx_desc_auto_clear = true;
    config.fixed_mclk = 0;

    esp_err_t err = i2s_driver_install(_port, &config, 0, nullptr);
    if (err != ESP_OK) {
        Serial.printf("SpeakerController: i2s_driver_install failed: 0x%x\n", err);
        return false;
    }

    i2s_pin_config_t pins = {};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = _bclkPin;
    pins.ws_io_num = _lrcPin;
    pins.data_out_num = _dataPin;
    pins.data_in_num = I2S_PIN_NO_CHANGE;

    err = i2s_set_pin(_port, &pins);
    if (err != ESP_OK) {
        Serial.printf("SpeakerController: i2s_set_pin failed: 0x%x\n", err);
        i2s_driver_uninstall(_port);
        return false;
    }

    i2s_zero_dma_buffer(_port);

    _sampleRate = sampleRate;
    _initialized = true;
    Serial.printf("SpeakerController: I2S%d %lu Hz, BCLK=%u LRC=%u DIN=%u\n",
                  (int)_port, (unsigned long)_sampleRate,
                  _bclkPin, _lrcPin, _dataPin);
    return true;
}

bool SpeakerController::setSampleRate(uint32_t sampleRate) {
    if (sampleRate == 0) {
        Serial.println("SpeakerController: invalid sample rate");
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

void SpeakerController::end() {
    if (!_initialized) return;
    i2s_driver_uninstall(_port);
    _initialized = false;
}

void SpeakerController::setVolume(uint8_t percent) {
    if (percent > 100) percent = 100;
    _volume = percent;
}

bool SpeakerController::_writeFrames(const int16_t* stereo, size_t frames) {
    if (!_initialized || stereo == nullptr || frames == 0) return false;

    const size_t totalBytes = frames * 2 * sizeof(int16_t);
    size_t offset = 0;
    while (offset < totalBytes) {
        size_t written = 0;
        const esp_err_t err = i2s_write(
            _port,
            reinterpret_cast<const uint8_t*>(stereo) + offset,
            totalBytes - offset,
            &written,
            portMAX_DELAY);
        if (err != ESP_OK || written == 0) {
            Serial.printf("SpeakerController: i2s_write failed: 0x%x\n", err);
            return false;
        }
        offset += written;
    }
    return true;
}

size_t SpeakerController::writeMono(const int16_t* samples, size_t count) {
    if (!_initialized || samples == nullptr || count == 0) return 0;

    const int32_t volume = _volume;
    size_t written = 0;

    while (written < count) {
        size_t frames = count - written;
        if (frames > WRITE_BLOCK_FRAMES) frames = WRITE_BLOCK_FRAMES;

        for (size_t i = 0; i < frames; i++) {
            int32_t sample = (int32_t)samples[written + i] * volume / 100;
            if (sample > 32767) sample = 32767;
            if (sample < -32768) sample = -32768;
            const int16_t out = static_cast<int16_t>(sample);
            _stereo[i * 2] = out;
            _stereo[i * 2 + 1] = out;
        }

        if (!_writeFrames(_stereo, frames)) break;
        written += frames;
    }

    return written;
}

size_t SpeakerController::writeStereo(const int16_t* interleaved,
                                      size_t frames) {
    if (!_initialized || interleaved == nullptr || frames == 0) return 0;

    const int32_t volume = _volume;
    size_t written = 0;

    while (written < frames) {
        size_t block = frames - written;
        if (block > WRITE_BLOCK_FRAMES) block = WRITE_BLOCK_FRAMES;

        for (size_t i = 0; i < block * 2; i++) {
            int32_t sample =
                (int32_t)interleaved[written * 2 + i] * volume / 100;
            if (sample > 32767) sample = 32767;
            if (sample < -32768) sample = -32768;
            _stereo[i] = static_cast<int16_t>(sample);
        }

        if (!_writeFrames(_stereo, block)) break;
        written += block;
    }

    return written;
}

bool SpeakerController::playTone(uint16_t frequency, uint32_t durationMs) {
    if (!_initialized || frequency == 0 || durationMs == 0) return false;

    int16_t block[WRITE_BLOCK_FRAMES];
    const double step =
        2.0 * 3.14159265358979323846 * frequency / _sampleRate;
    double phase = 0.0;
    const uint32_t start = millis();

    while ((uint32_t)(millis() - start) < durationMs) {
        for (size_t i = 0; i < WRITE_BLOCK_FRAMES; i++) {
            block[i] = static_cast<int16_t>(sin(phase) * 16000.0);
            phase += step;
            if (phase >= 2.0 * 3.14159265358979323846) {
                phase -= 2.0 * 3.14159265358979323846;
            }
        }
        if (writeMono(block, WRITE_BLOCK_FRAMES) != WRITE_BLOCK_FRAMES) {
            return false;
        }
    }
    return true;
}

void SpeakerController::flush() {
    if (_initialized) i2s_zero_dma_buffer(_port);
}
