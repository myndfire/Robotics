/*
 * SpeakerController.h — MAX98357A I2S amplifier driver
 *
 * Wraps the ESP-IDF legacy I2S TX driver and sends 16-bit stereo PCM to a
 * MAX98357A class-D amplifier. Mono input is duplicated to both I2S slots,
 * so the amplifier works regardless of its SD_MODE channel selection.
 *
 * ==================== MAX98357A Wiring ====================
 *
 *   MAX98357A      ESP32-S3
 *   ─────────      ────────
 *   VIN            3.3 V            (5 V gives more output power)
 *   GND            GND
 *   BCLK           GPIO 47          (default)
 *   LRC            GPIO 48          (default)
 *   DIN            GPIO 1           (default)
 *   SD             3.3 V            (enabled; selects left channel)
 *   GAIN           GND              (12 dB hardware gain)
 *   + / -          4–8 Ω speaker    (BTL output; do NOT ground either lead)
 *
 * Connect 10 µF + 0.1 µF between VIN and GND near the module. At 3.3 V the
 * amplifier delivers roughly 1.4 W into 4 Ω; 3 W requires a 5 V supply.
 *
 * ==================== Usage Example ====================
 *
 *   #include <SpeakerController.h>
 *
 *   SpeakerController speaker;
 *
 *   void setup() {
 *       speaker.begin(16000);
 *       speaker.setVolume(70);
 *       speaker.playTone(440, 500);
 *   }
 *
 * ==================== Resource Notes ====================
 *
 * The driver uses I2S_NUM_1 by default so it can coexist with the INMP441
 * microphone on I2S_NUM_0. Only one instance may own a given port at a time.
 * playTone() and the write methods are blocking; call them from a worker task
 * when feeding audio continuously.
 */

#pragma once

#include <Arduino.h>
#include <driver/i2s.h>

class SpeakerController {
public:
    static constexpr uint32_t DEFAULT_SAMPLE_RATE = 16000;
    static constexpr uint8_t  DEFAULT_BCLK_PIN    = 47;
    static constexpr uint8_t  DEFAULT_LRC_PIN     = 48;
    static constexpr uint8_t  DEFAULT_DATA_PIN    = 1;
    static constexpr uint8_t  DEFAULT_VOLUME      = 70;

    static constexpr uint8_t  DMA_BUFFER_COUNT    = 8;
    static constexpr uint16_t DMA_BUFFER_LEN      = 256;
    static constexpr size_t   WRITE_BLOCK_FRAMES  = 256;

    /*
     * Constructor.
     *
     * bclkPin — I2S bit clock output (BCLK on the MAX98357A).
     * lrcPin  — I2S word-select output (LRC on the MAX98357A).
     * dataPin — I2S data output (DIN on the MAX98357A).
     * port    — ESP-IDF I2S port; I2S_NUM_1 by default.
     */
    SpeakerController(uint8_t bclkPin = DEFAULT_BCLK_PIN,
                      uint8_t lrcPin = DEFAULT_LRC_PIN,
                      uint8_t dataPin = DEFAULT_DATA_PIN,
                      i2s_port_t port = I2S_NUM_1);

    /*
     * Install and start the I2S transmitter.
     *
     * sampleRate — playback rate in Hz. Defaults to 16 kHz.
     * Returns true on success.
     */
    bool begin(uint32_t sampleRate = DEFAULT_SAMPLE_RATE);

    /*
     * Change the playback sample rate. Reinstalls the I2S driver when it is
     * already running. Returns true on success.
     */
    bool setSampleRate(uint32_t sampleRate);

    /*
     * Stop and uninstall the I2S transmitter. Safe to call when not
     * initialized.
     */
    void end();

    /*
     * Write mono PCM. Samples are duplicated into left and right slots.
     * Returns the number of input samples written.
     */
    size_t writeMono(const int16_t* samples, size_t count);

    /*
     * Write interleaved stereo PCM. Returns the number of frames written.
     */
    size_t writeStereo(const int16_t* interleaved, size_t frames);

    /*
     * Generate and play a sine tone. Blocks for durationMs.
     */
    bool playTone(uint16_t frequency, uint32_t durationMs);

    /*
     * Digital volume, 0–100 (percent). Applied before the I2S write.
     */
    void setVolume(uint8_t percent);
    uint8_t getVolume() const { return _volume; }

    /*
     * Discard audio currently buffered in DMA memory.
     */
    void flush();

    bool     isInitialized() const { return _initialized; }
    uint32_t getSampleRate() const { return _sampleRate; }
    uint8_t  getBclkPin()    const { return _bclkPin; }
    uint8_t  getLrcPin()     const { return _lrcPin; }
    uint8_t  getDataPin()    const { return _dataPin; }
    i2s_port_t getPort()     const { return _port; }

private:
    bool _writeFrames(const int16_t* stereo, size_t frames);

    uint8_t     _bclkPin;
    uint8_t     _lrcPin;
    uint8_t     _dataPin;
    i2s_port_t  _port;
    uint32_t    _sampleRate;
    bool        _initialized;
    volatile uint8_t _volume;
    int16_t     _stereo[WRITE_BLOCK_FRAMES * 2];
};
